#include "mission_render.hpp"
#include <algorithm>
#include <stdexcept>

namespace swiv3d::detail {

// Terrain texels index the shade table, not the display palette. Build blends
// at a common daylight shade, then let each fragment apply its actual lighting.
std::shared_ptr<const RasterAssets> filtered_assets(const RasterAssets& base,
                                                    const std::array<std::uint8_t, palette_bytes>& palette) {
    constexpr int banks = 32, side = 64, daylight = 100;
    if (base.water < 0x8000 || base.level.size() < std::size_t(base.water) + banks * side * side) {
        throw std::runtime_error("Incomplete terrain texture bank");
    }
    auto result = std::make_shared<RasterAssets>(base);
    using Colour = std::array<int, 3>;
    std::array<Colour, 256> colours{};
    const auto filter = base.water - 0x8000 + daylight * 256;
    for (int i = 0; i < 256; ++i) {
        const auto index = base.level[filter + i] * 3;
        for (int c = 0; c < 3; ++c) {
            colours[i][c] = std::min<int>(63, palette[index + c]);
        }
    }
    std::array<std::uint8_t, 32 * 32 * 32> cube{};
    for (int cell = 0; cell < static_cast<int>(cube.size()); ++cell) {
        int best = INT32_MAX;
        for (int i = 0; i < 256; ++i) {
            int error = 0;
            for (int c = 0; c < 3; ++c) {
                const int delta = colours[i][c] - ((cell >> (5 * c)) & 31) * 2;
                error += delta * delta;
            }
            if (error < best) {
                best = error;
                cube[cell] = static_cast<std::uint8_t>(i);
            }
        }
    }
    auto& data = result->extra;
    result->terrain_blends = static_cast<int>(data.size());
    for (int weight = 1; weight < 8; ++weight) {
        for (int a = 0; a < 256; ++a) {
            for (int b = 0; b < 256; ++b) {
                int cell = 0;
                for (int c = 0; c < 3; ++c) {
                    const int mixed = colours[a][c] * (8 - weight) + colours[b][c] * weight;
                    cell |= std::min(31, (mixed + 8) / 16) << (5 * c);
                }
                data.push_back(a == b ? static_cast<std::uint8_t>(a) : cube[cell]);
            }
        }
    }
    // Each successive group of 32 tiles occupies a quarter of the previous one.
    result->terrain_mips = static_cast<int>(data.size());
    std::vector<Colour> pixels;
    pixels.reserve(banks * side * side);
    for (int i = 0; i < banks * side * side; ++i) {
        pixels.push_back(colours[base.level[base.water + i]]);
    }
    for (int size : {32, 16, 8}) {
        for (int tile = 0; tile < banks; ++tile) {
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    const int source = ((tile * size + y) * size * 2 + x) * 2;
                    auto& out = pixels[(tile * size + y) * size + x];
                    int cell = 0;
                    for (int c = 0; c < 3; ++c) {
                        const auto next = source + size * 2;
                        const int sum = pixels[source][c] + pixels[source + 1][c] +
                                        pixels[next][c] + pixels[next + 1][c];
                        out[c] = (sum + 2) / 4;
                        cell |= std::min(31, (sum + 4) / 8) << (5 * c);
                    }
                    data.push_back(cube[cell]);
                }
            }
        }
    }
    return result;
}
}
