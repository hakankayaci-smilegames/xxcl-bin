#include "nv2a_raster.hpp"
#include "nv2a_scanline.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace xbe::kernel {
namespace {

bool compare(uint32_t function, uint32_t a, uint32_t b) {
    switch (function) {
    case 0x200: return false;
    case 0x201: return a < b;
    case 0x202: return a == b;
    case 0x203: return a <= b;
    case 0x204: return a > b;
    case 0x205: return a != b;
    case 0x206: return a >= b;
    case 0x207: return true;
    default: return false;
    }
}

struct Vertex {
    float x, y, z, w;
    uint32_t color;
    float u, v;
};

Vertex read_vertex(const uint32_t* data, bool specular) {
    return {std::bit_cast<float>(data[0]), std::bit_cast<float>(data[1]),
            std::bit_cast<float>(data[2]), std::bit_cast<float>(data[3]), data[4],
            std::bit_cast<float>(data[5 + specular]), std::bit_cast<float>(data[6 + specular])};
}

void fragment(const Nv2aRasterState& state, unsigned x, unsigned y, uint32_t z, uint32_t source) {
    const uint32_t alpha = source >> 24;
    if (!compare(state.alpha_function, alpha, state.alpha_reference)) return;
    if (!state.depth.pixels.empty()) {
        auto& depth = state.depth.pixels[y * state.depth.stride + x];
        if (!compare(state.depth_function, z, depth >> 8)) return;
        if (state.depth_write) depth = (z << 8) | (depth & 255);
    }
    if (state.blend && !alpha) return;
    auto& dest = state.color.pixels[y * state.color.stride + x];
    if (state.add_rgb) {
        source = nv2a_channels(source, state.add_rgb, [](unsigned a, unsigned b) {
            return std::min(255u, a+b);
        });
    }
    if (state.additive) {
        source = nv2a_channels(source, dest, [alpha](unsigned a, unsigned b) {
            return std::min(255u, b + (a * alpha + 127) / 255);
        });
    } else if (state.blend && alpha != 255) {
        source = nv2a_channels(source, dest, [alpha](unsigned a, unsigned b) {
            return (a * alpha + b * (255 - alpha) + 127) / 255;
        });
    }
    dest = (source & state.write_mask) | (dest & ~state.write_mask);
}

// Equivalent to (product + 127) / 255 for 0..255 * 255.
__m128i rounded_channel(__m128i product) {
    return _mm_mulhi_epu16(_mm_add_epi16(product, _mm_set1_epi16(128)), _mm_set1_epi16(257));
}

__m128i tint_four(__m128i pixels, uint32_t color) {
    const auto zero = _mm_setzero_si128();
    const auto tint = _mm_unpacklo_epi8(_mm_set1_epi32(color), zero);
    return _mm_packus_epi16(rounded_channel(_mm_mullo_epi16(_mm_unpacklo_epi8(pixels, zero), tint)),
                            rounded_channel(_mm_mullo_epi16(_mm_unpackhi_epi8(pixels, zero), tint)));
}

// Exact source-alpha blending, including destination alpha.
__m128i blend_four(__m128i source, __m128i dest) {
    const auto combine = [](__m128i s, __m128i d) {
        const auto alpha = _mm_shufflehi_epi16(_mm_shufflelo_epi16(s, 255), 255);
        const auto inverse = _mm_sub_epi16(_mm_set1_epi16(255), alpha);
        const auto sum = _mm_add_epi16(_mm_mullo_epi16(s, alpha), _mm_mullo_epi16(d, inverse));
        return rounded_channel(sum);
    };
    const auto zero = _mm_setzero_si128();
    return _mm_packus_epi16(combine(_mm_unpacklo_epi8(source, zero), _mm_unpacklo_epi8(dest, zero)),
                            combine(_mm_unpackhi_epi8(source, zero), _mm_unpackhi_epi8(dest, zero)));
}

// Fast path for GEQUAL/ALWAYS alpha and LEQUAL Z24S8. The caller validates
// all surfaces and rejects overlapping color/depth views before batching.
template<class Read>
int shade_row(const Nv2aRasterState& state, int left, int right, int y, uint32_t z, Read read) {
    auto* color = state.color.pixels.data() + y * state.color.stride;
    auto* depth = state.depth.pixels.empty() ? nullptr : state.depth.pixels.data() + y * state.depth.stride;
    const auto ref = _mm_set1_epi32(state.alpha_function == 0x207 ? -1 : int(state.alpha_reference)-1);
    const auto z_min = _mm_set1_epi32(int(z)-1);
    const auto z_bits = _mm_set1_epi32(z << 8);
    const auto mask = _mm_set1_epi32(state.write_mask);
    int x = left;
    for (; x + 4 <= right; x += 4) {
        auto src = read(x-left);
        const auto alpha = _mm_srli_epi32(src, 24);
        auto pass = _mm_cmpgt_epi32(alpha, ref);
        if (depth) {
            const auto old = scanline::load(depth+x);
            pass = _mm_and_si128(pass, _mm_cmpgt_epi32(_mm_srli_epi32(old, 8), z_min));
            if (state.depth_write) {
                const auto z_mask = _mm_and_si128(pass, _mm_set1_epi32(0xffffff00));
                scanline::store(depth+x, scanline::select(z_mask, z_bits, old));
            }
        }
        const auto dst = scanline::load(color+x);
        if (state.blend && _mm_movemask_epi8(_mm_cmpeq_epi32(alpha, _mm_set1_epi32(255))) != 0xffff)
            src = blend_four(src, dst);
        scanline::store(color+x, scanline::select(_mm_and_si128(pass, mask), src, dst));
    }
    return x;
}

// The full batch has already been validated for equal W, Z and diffuse
// color. Resolve each half independently, including collapsed edges.
template<class Tint>
void triangle(const Nv2aRasterState& state, const Nv2aTexture& texture,
              Vertex a, Vertex b, Vertex c, uint32_t z, Tint tint) {
    const auto edge = [](Vertex p, Vertex q, double x, double y) {
        return (double(q.x)-p.x)*(y-p.y) - (double(q.y)-p.y)*(x-p.x);
    };
    const double area = edge(a,b,c.x,c.y);
    if (area == 0) return;
    if (area < 0) std::swap(b,c);
    const auto inside = [](double value, Vertex p, Vertex q) {
        return value > 0 || (value == 0 && (q.y < p.y || (q.y == p.y && q.x > p.x)));
    };
    const int left = std::max(0, int(std::floor(std::min({a.x,b.x,c.x}))));
    const int right = std::min(int(state.color.width), int(std::ceil(std::max({a.x,b.x,c.x}))));
    const int top = std::max(0, int(std::floor(std::min({a.y,b.y,c.y}))));
    const int bottom = std::min(int(state.color.height), int(std::ceil(std::max({a.y,b.y,c.y}))));
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            const double wa = edge(b,c,x+.5,y+.5), wb = edge(c,a,x+.5,y+.5), wc = edge(a,b,x+.5,y+.5);
            if (!inside(wa,b,c) || !inside(wb,c,a) || !inside(wc,a,b)) continue;
            const auto tap = [&](float p, float q, float r, unsigned extent) {
                const float pos = float((p*wa + q*wb + r*wc) / std::abs(area));
                return nv2a_tap(texture.pitched() ? pos : pos * extent, extent, texture.bilinear);
            };
            const auto u = tap(a.u,b.u,c.u,texture.width);
            const auto v = tap(a.v,b.v,c.v,texture.height);
            const auto pixel = nv2a_sample(u,v,[&](unsigned tx, unsigned ty) { return texture.texel(tx,ty); });
            fragment(state,x,y,z,tint(pixel));
        }
    }
}

} // namespace

bool nv2a_draw_quads(const Nv2aRasterState& state, std::span<const uint32_t> words,
                     Nv2aInlineLayout layout, const Nv2aTexture& texture) {
    const size_t stride = layout.specular ? 8 : 7;
    const size_t group = 4 * stride;
    if (words.empty() || words.size() % group || (layout.strip && words.size() != group) ||
        !state.color.valid() || !texture.word_count() || texture.data.size() < texture.word_count() ||
        state.alpha_function < 0x200 || state.alpha_function > 0x207 ||
        (!state.depth.pixels.empty() && (!state.depth.valid() ||
            state.depth_function < 0x200 || state.depth_function > 0x207 ||
            state.depth.width != state.color.width || state.depth.height != state.color.height))) return false;

    // Validate the whole draw before touching a target. A strip's fourth
    // vertex is diagonally opposite the first, a quad's third vertex is.
    const auto vertex = [&](size_t i) { return read_vertex(&words[i], layout.specular); };
    const size_t opposite = (layout.strip ? 3 : 2) * stride;
    std::vector<size_t> split;
    for (size_t i = 0; i < words.size(); i += group) {
        const auto a = vertex(i), c = vertex(i + opposite);
        if (a.z < 0 || a.z > 1 ||
            !std::isfinite(a.w) || a.w <= 0) return false;
        unsigned corners = 0;
        bool rectangle = a.x != c.x && a.y != c.y;
        for (size_t j = i; j < i + group; j += stride) {
            const auto v = vertex(j);
            if (v.w != a.w || v.z != a.z || v.color != a.color ||
                (layout.specular && (words[j + 5] & 0xFFFFFF))) return false;
            for (float f : {v.x, v.y, v.u, v.v}) if (!std::isfinite(f) || std::abs(f) > 65536) return false;
            if ((v.x != a.x && v.x != c.x) || (v.y != a.y && v.y != c.y) ||
                v.u != (v.x == a.x ? a.u : c.u) || v.v != (v.y == a.y ? a.v : c.v)) rectangle = false;
            corners |= 1u << ((v.x == a.x ? 1 : 0) | (v.y == a.y ? 2 : 0));
        }
        if (!rectangle || corners != 15) {
            split.push_back(i);
        }
    }

    auto next_split = split.begin();
    std::vector<Nv2aTap> columns;
    std::vector<uint32_t> rows[2], band;
    const auto overlaps = [](std::span<const uint32_t> a, std::span<const uint32_t> b) {
        if (a.empty() || b.empty()) return false;
        const auto start = reinterpret_cast<uintptr_t>(a.data());
        const auto base = reinterpret_cast<uintptr_t>(b.data());
        return start < uint64_t{base} + b.size_bytes() && base < uint64_t{start} + a.size_bytes();
    };
    const bool reusable = !overlaps(texture.data, state.color.pixels) &&
                          !overlaps(texture.data, state.depth.pixels);
    const bool solid = reusable && texture.width == 1 && texture.height == 1;
    const bool batch = !state.add_rgb && !state.additive &&
                       (state.alpha_function == 0x207 || (state.alpha_function == 0x206 && state.alpha_reference <= 255)) &&
                       (state.depth.pixels.empty() || (state.depth_function == 0x203 &&
                        !overlaps(state.color.pixels, state.depth.pixels)));
    for (size_t i = 0; i < words.size(); i += group) {
        const auto a = vertex(i), c = vertex(i + opposite);
        const uint32_t z = std::lround(a.z * 0xFFFFFF);
        const auto tint = [&](uint32_t pixel) {
            return a.color == 0xFFFFFFFF ? pixel : nv2a_channels(pixel, a.color, [](unsigned p, unsigned q) {
                return (p * q + 127) / 255;
            });
        };
        if (next_split != split.end() && *next_split == i) {
            ++next_split;
            const auto b = vertex(i + stride), third = vertex(i + 2 * stride);
            const auto d = vertex(i + 3 * stride);
            triangle(state, texture, a, b, third, z, tint);
            if (layout.strip) triangle(state, texture, third, b, d, z, tint);
            else triangle(state, texture, a, third, d, z, tint);
            continue;
        }
        const int left = std::max(0, int(std::ceil(std::min(a.x, c.x))));
        const int right = std::min(int(state.color.width), int(std::ceil(std::max(a.x, c.x))));
        const int top = std::max(0, int(std::ceil(std::min(a.y, c.y))));
        const int bottom = std::min(int(state.color.height), int(std::ceil(std::max(a.y, c.y))));
        if (left >= right || top >= bottom) continue;
        // Modulating by zero alpha guarantees rejection before any depth
        // write when the alpha test excludes zero.
        if (!(a.color >> 24) && !compare(state.alpha_function, 0, state.alpha_reference)) continue;
        if (solid) {
            const auto source = tint(texture.texel(0, 0));
            if (!compare(state.alpha_function, source >> 24, state.alpha_reference)) continue;
            const auto constant = _mm_set1_epi32(source);
            for (int y = top; y < bottom; ++y) {
                int x = batch ? shade_row(state, left, right, y, z, [constant](int) { return constant; }) : left;
                for (; x < right; ++x) fragment(state, x, y, z, source);
            }
            continue;
        }
        // Interpolate UV at pixel centers. The bilinear tap then subtracts
        // half a texel to locate the first neighbor.
        columns.resize(right - left);
        for (int x = left; x < right; ++x) {
            const float u = std::lerp(a.u, c.u, (x + 0.5f - a.x) / (c.x - a.x));
            columns[x - left] = nv2a_tap(texture.pitched() ? u : u * texture.width, texture.width, texture.bilinear);
        }
        // Batch wide rows only on disjoint read/write surfaces. Reuse
        // horizontal filtering and decode each compressed block just once
        // when stepping through adjacent rows in either direction.
        const bool cache = reusable && right - left >= 64 && bottom - top >= 4;
        const bool swizzled = cache && (texture.format == TextureFormat::argb || texture.format == TextureFormat::xrgb);
        const bool compressed = cache && texture.width <= 2 * columns.size() &&
            (texture.format == TextureFormat::dxt1 || texture.format == TextureFormat::dxt3 ||
             texture.format == TextureFormat::dxt5);
        uint32_t band_y = texture.height;
        if (compressed) band.resize(texture.width * std::min(texture.height, 4u));
        const uint32_t side = std::min(texture.width, texture.height);
        if (swizzled) {
            for (auto& tap : columns) {
                tap.first = nv2a_swizzle_axis(tap.first, side, false);
                tap.second = nv2a_swizzle_axis(tap.second, side, false);
            }
        }
        uint32_t tags[2] = {texture.height, texture.height};
        const auto fetch = [&](unsigned ty) {
            auto& tag = tags[ty & 1];
            auto& pixels = rows[ty & 1];
            if (tag != ty) {
                tag = ty;
                pixels.resize(columns.size());
                const auto filter = [&](auto read) {
                    if (!texture.bilinear) {
                        for (size_t j = 0; j < columns.size(); ++j)
                            pixels[j] = read(columns[j].first);
                        return;
                    }
                    for (size_t j = 0; j < columns.size(); ++j) {
                        const auto& tap = columns[j];
                        const auto p = read(tap.first);
                        pixels[j] = tap.weight ? nv2a_mix(p, read(tap.second), tap.weight) : p;
                    }
                };
                if (swizzled) {
                    // word_count() validated the full power-of-two image.
                    const auto* row = texture.data.data() + nv2a_swizzle_axis(ty, side, true);
                    const uint32_t alpha = texture.format == TextureFormat::xrgb ? 0xff000000 : 0;
                    filter([&](unsigned offset) { return row[offset] | alpha; });
                } else if (texture.pitched()) {
                    const auto* row = texture.data.data() + ty * texture.stride;
                    const uint32_t alpha = texture.format == TextureFormat::linear_xrgb ? 0xff000000 : 0;
                    filter([&](unsigned x) { return row[x] | alpha; });
                } else if (compressed && (band_y == ty / 4 || texture.decode_band(ty, band))) {
                    band_y = ty / 4;
                    const auto* row = band.data() + ty % 4 * texture.width;
                    filter([&](unsigned x) { return row[x]; });
                } else {
                    filter([&](unsigned tx) { return texture.texel(tx, ty); });
                }
            }
            return pixels.data();
        };
        for (int y = top; y < bottom; ++y) {
            const float v = std::lerp(a.v, c.v, (y + 0.5f - a.y) / (c.y - a.y));
            const auto row = nv2a_tap(texture.pitched() ? v : v * texture.height, texture.height, texture.bilinear);
            if (cache) {
                const auto* first = fetch(row.first);
                const auto* second = row.weight ? fetch(row.second) : nullptr;
                int x = left;
                if (batch) {
                    x = shade_row(state, left, right, y, z, [&](int j) {
                        auto p = scanline::load(first + j);
                        if (second) p = scanline::mix(p, scanline::load(second + j), row.weight);
                        return a.color == UINT32_MAX ? p : tint_four(p, a.color);
                    });
                }
                for (; x < right; ++x) {
                    const auto j = x - left;
                    const auto p = second ? nv2a_mix(first[j], second[j], row.weight) : first[j];
                    fragment(state, x, y, z, tint(p));
                }
                continue;
            }
            for (int x = left; x < right; ++x) {
                const auto pixel = nv2a_sample(columns[x - left], row, [&](unsigned tx, unsigned ty) {
                    return texture.texel(tx, ty);
                });
                fragment(state, x, y, z, tint(pixel));
            }
        }
    }
    return true;
}

} // namespace xbe::kernel
