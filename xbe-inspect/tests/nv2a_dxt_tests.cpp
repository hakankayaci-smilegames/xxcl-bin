#include "../src/kernel/nv2a_texture.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace xbe::kernel;

namespace {
void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void compare_bands(TextureFormat format, unsigned width, unsigned height) {
    Nv2aTexture texture{format, width, height, {}, true};
    std::vector<uint32_t> data(texture.word_count());
    uint32_t value = width * 101 + height;
    for (auto& word : data) word = value = 1664525u * value + 1013904223u;
    texture.data = data;
    const unsigned rows = std::min(4u, height);
    std::vector<uint32_t> expected(width * rows + 2, 0xdeadbeef);
    for (unsigned y = 0; y < height; ++y) {
        auto actual = std::vector<uint32_t>(expected.size(), 0xdeadbeef);
        for (unsigned row = 0; row < rows; ++row)
            for (unsigned x = 0; x < width; ++x)
                expected[1 + row * width + x] = texture.texel(x, (y & ~3u) + row);
        check(texture.decode_band(y, std::span(actual).subspan(1, width * rows)),
              "valid DXT band rejected");
        check(actual == expected, "DXT band differs from scalar samples or touched a guard");
    }
}

void palettes() {
    // Blue before red selects three colors plus transparency only in DXT1.
    std::array<uint32_t, 4> data{0x76543210, 0xfedcba98, 0xf800001f, 0xe4e4e4e4};
    std::array<uint32_t, 16> pixels{};
    Nv2aTexture texture{TextureFormat::dxt1, 4, 4, std::span(data).last(2), true};
    check(texture.decode_band(3, pixels) && pixels[2] == 0xff7f007f && !pixels[3],
          "DXT1 transparent palette");
    data[2] = 0x001f001f;
    check(texture.decode_band(2, pixels) && pixels[2] == 0xff0000ff && !pixels[3],
          "DXT1 equal endpoints");
    data[2] = 0xf800001f;
    texture = {TextureFormat::dxt3, 4, 4, data, true};
    check(texture.decode_band(1, pixels) && pixels[2] == 0x225500aa && pixels[3] == 0x33aa0055,
          "DXT3 four-color palette");
    for (unsigned i = 0; i < 16; ++i) check((pixels[i] >> 24) == i * 17, "DXT3 explicit alpha");

    texture.format = TextureFormat::dxt5;
    data[1] = 0xfac688fa; // Alpha selectors 0..7 twice, split across both words.
    const auto alpha = [&](uint32_t endpoints, std::array<unsigned, 8> expected) {
        data[0] = 0xc6880000 | endpoints;
        check(texture.decode_band(0, pixels), "DXT5 palette rejected");
        for (unsigned i = 0; i < 16; ++i)
            check((pixels[i] >> 24) == expected[i % 8], "DXT5 interpolated alpha");
    };
    alpha(0xdc14, {20, 220, 60, 100, 140, 180, 0, 255});
    alpha(0x0adc, {220, 10, 190, 160, 130, 100, 70, 40});
    alpha(0x2020, {32, 32, 32, 32, 32, 32, 0, 255});
}

void invalid() {
    std::array<uint32_t, 32> data{}, output{};
    output.fill(0xdeadbeef);
    const auto expected = output;
    Nv2aTexture texture{TextureFormat::dxt1, 8, 8, data, true};
    check(!texture.decode_band(8, output) && !texture.decode_band(0, std::span(output).first(31)),
          "invalid band geometry accepted");
    check(!texture.decode_band(0, data), "aliased DXT output accepted");
    texture.data = std::span(data).first(7);
    check(!texture.decode_band(0, output), "truncated later band accepted");
    texture = {TextureFormat::dxt5, 3, 4, data, true};
    check(!texture.decode_band(0, output), "non-power-of-two DXT accepted");
    texture = {TextureFormat::argb, 4, 4, data, true};
    check(!texture.decode_band(0, output), "uncompressed texture accepted");
    check(output == expected, "invalid DXT band touched output");
}
} // namespace

int main() {
    for (auto format : {TextureFormat::dxt1, TextureFormat::dxt3, TextureFormat::dxt5})
        for (unsigned width : {1, 2, 4, 8, 32, 4096})
            for (unsigned height : {1, 2, 4, 8, 16})
                compare_bands(format, width, height);
    palettes();
    invalid();
}
