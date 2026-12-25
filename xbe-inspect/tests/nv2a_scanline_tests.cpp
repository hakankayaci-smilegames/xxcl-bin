#include "../src/kernel/nv2a_raster.hpp"

#include <array>
#include <bit>
#include <cstdlib>
#include <iostream>

using namespace xbe::kernel;

namespace {
void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void raster(const Nv2aTexture& texture, unsigned tail, unsigned reference,
            uint32_t mask, bool blend, bool depth_write, uint32_t tint = UINT32_MAX) {
    constexpr unsigned height = 16, pitch = 71, z_pitch = 73;
    const unsigned width = 65 + tail;
    alignas(16) std::array<uint32_t, 1 + pitch * height> color;
    alignas(16) std::array<uint32_t, 1 + z_pitch * height> depth;
    for (unsigned i = 0; i < color.size(); ++i) color[i] = i * 0x9e3779b9u;
    // Alternate failures, ties and passes at Z=0.5 with varying stencil.
    for (unsigned i = 0; i < depth.size(); ++i)
        depth[i] = (0x7fffff00u + ((i % 3) << 8)) | (i & 255);
    auto expected = color;
    auto expected_depth = depth;
    const Nv2aRasterState state{
        {std::span(color).subspan(1), width, height, pitch},
        {std::span(depth).subspan(1), width, height, z_pitch},
        mask, 0x206, reference, 0x203, depth_write, blend};

    // Clip a 128-pixel quad to 64..67 pixels. Sample the whole texture
    // across its first 64 pixels, then clamp the trailing samples.
    constexpr auto f = [](float value) { return std::bit_cast<uint32_t>(value); };
    const auto u = f(texture.pitched() ? 2.f * texture.width : 2.f);
    const auto v = f(texture.pitched() ? float(texture.height) : 1.f);
    const std::array<uint32_t, 28> words{
        f(1),   0,         f(.5f), f(1), tint, 0, 0,
        f(129), 0,         f(.5f), f(1), tint, u, 0,
        f(129), f(height), f(.5f), f(1), tint, u, v,
        f(1),   f(height), f(.5f), f(1), tint, 0, v};
    check(nv2a_draw_quads(state, words, {}, texture), "scanline quad rejected");
    for (unsigned y = 0; y < height; ++y) {
        const auto row = nv2a_tap((y + .5f) * texture.height / height, texture.height, texture.bilinear);
        for (unsigned x = 1; x < width; ++x) {
            const auto col = nv2a_tap((x - .5f) * texture.width / 64, texture.width, texture.bilinear);
            auto src = nv2a_sample(col, row, [&](unsigned tx, unsigned ty) { return texture.texel(tx, ty); });
            src = nv2a_channels(src, tint, [](unsigned a, unsigned b) { return (a * b + 127) / 255; });
            const unsigned alpha = src >> 24;
            auto& depth_word = expected_depth[1 + y * z_pitch + x];
            if (alpha < reference || (depth_word >> 8) < 0x800000) continue;
            if (depth_write) depth_word = 0x80000000 | (depth_word & 255);
            auto& dst = expected[1 + y * pitch + x];
            if (blend) src = nv2a_channels(src, dst, [alpha](unsigned a, unsigned b) {
                return (a * alpha + b * (255 - alpha) + 127) / 255;
            });
            dst = (src & mask) | (dst & ~mask);
        }
    }
    check(color == expected, "scanline color or padding differs from scalar blend");
    check(depth == expected_depth, "scanline depth, stencil or padding changed unexpectedly");
}

void overlapping_texture() {
    // A one-pixel shift in the same buffer must read the preceding write.
    std::array<uint32_t, 64 * 4 + 1> pixels{};
    pixels.front() = UINT32_MAX;
    Nv2aRasterState state{{std::span(pixels).subspan(1), 64, 4, 64}, {},
                          UINT32_MAX, 0x207, 0, 0, false, false};
    constexpr auto f = [](float value) { return std::bit_cast<uint32_t>(value); };
    constexpr uint32_t white = UINT32_MAX;
    std::array<uint32_t, 28> words{
        0,     0,    0, f(1), white, 0,     0,
        f(64), 0,    0, f(1), white, f(64), 0,
        f(64), f(4), 0, f(1), white, f(64), f(4),
        0,     f(4), 0, f(1), white, 0,     f(4)};
    Nv2aTexture texture{TextureFormat::linear_argb, 64, 4, pixels, false, 64};
    check(nv2a_draw_quads(state, words, {}, texture) && pixels.back() == white,
          "overlapping texture was sampled from a stale row");

    // A 1x1 source can change during a draw if the first fragment tints it.
    texture = {TextureFormat::argb, 1, 1, std::span(pixels).subspan(1, 1), false};
    for (size_t i = 4; i < words.size(); i += 7) words[i] = 0x80808080;
    check(nv2a_draw_quads(state, words, {}, texture) &&
          pixels[1] == 0x80808080 && pixels.back() == 0x40404040,
          "overlapping solid texture was sampled only once");
}

void clipped_blit() {
    alignas(16) std::array<uint32_t, 1 + 19 * 4> src;
    alignas(16) std::array<uint32_t, 1 + 15 * 8> dst;
    for (unsigned i = 0; i < src.size(); ++i) src[i] = i * 0x79b1d34du;
    dst.fill(0xabadcafe);
    auto expected = dst;
    const std::array<Nv2aVertex, 4> vertices{{
        {-2.5f, -1.5f, 0, 0}, {13.5f, -1.5f, 16, 0},
        {-2.5f,  6.5f, 0, 4}, {13.5f,  6.5f, 16, 4}}};
    check(nv2a_blit({std::span(src).subspan(1), 16, 4, 19},
                    {std::span(dst).subspan(1), 11, 8, 15}, vertices, UINT32_MAX, true),
          "clipped vertical blit rejected");
    for (unsigned y = 0; y < 7; ++y) {
        const auto row = nv2a_tap((y + 1.5f) / 2, 4, true);
        for (unsigned x = 0; x < 11; ++x) {
            const auto read = [&](unsigned ty) { return src[1 + ty * 19 + x + 2]; };
            expected[1 + y * 15 + x] = nv2a_mix(read(row.first), read(row.second), row.weight);
        }
    }
    check(dst == expected, "clipped blit or padding differs from scalar interpolation");
}
} // namespace

int main() {
    for (unsigned alpha = 0; alpha < 256; ++alpha) {
        const uint32_t pixel = (alpha << 24) | 0x00ff9500;
        raster({TextureFormat::argb, 1, 1, {&pixel, 1}, true}, alpha % 4, alpha, UINT32_MAX, true, true);
    }
    std::array<uint32_t, 35 * 8> pixels;
    for (unsigned i = 0; i < pixels.size(); ++i) pixels[i] = i * 0x93de3e87u;
    for (auto texture : {
             Nv2aTexture{TextureFormat::argb, 32, 8, pixels, true},
             Nv2aTexture{TextureFormat::xrgb, 8, 32, pixels, true},
             Nv2aTexture{TextureFormat::dxt1, 32, 8, pixels, true},
             Nv2aTexture{TextureFormat::dxt3, 32, 8, pixels, true},
             Nv2aTexture{TextureFormat::dxt5, 32, 8, pixels, true},
             Nv2aTexture{TextureFormat::dxt5, 1, 2, pixels, true},
             Nv2aTexture{TextureFormat::alpha8, 32, 8, pixels, true},
             Nv2aTexture{TextureFormat::linear_xrgb, 19, 6, pixels, true, 35},
             Nv2aTexture{TextureFormat::linear_argb, 29, 7, pixels, true, 35}}) {
        texture.data = texture.data.first(texture.word_count());
        for (unsigned tail = 0; tail < 4; ++tail) {
            raster(texture, tail, 0, UINT32_MAX, true, true);
            raster(texture, tail, 119, 0xff00ff00, true, false);
            raster(texture, tail, 128, 0x00ffffff, false, true);
        }
        for (bool bilinear : {true, false}) {
            texture.bilinear = bilinear;
            raster(texture, 3, 1, UINT32_MAX, true, true, 0xc97c8133);
            raster(texture, 2, 0, UINT32_MAX, false, true, 0x0080ffff);
            raster(texture, 1, 1, UINT32_MAX, false, true, 0x0080ffff);
        }
    }
    overlapping_texture();
    clipped_blit();
}
