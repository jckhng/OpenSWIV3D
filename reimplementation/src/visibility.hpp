#pragma once
#include "swiv3d/assets.hpp"
#include "swiv3d/render_options.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <vector>

namespace swiv3d::detail {
constexpr int fog_levels = 16;
constexpr int depth_scale = 256;
struct FogRange {
    int start, end;
};
inline FogRange fog_range(int far_depth, DistanceFog mode) {
    if (mode == DistanceFog::haze) {
        return {std::min(far_depth / 3, original_draw_depth / 2), far_depth * 19 / 20};
    }
    return {far_depth / 2, far_depth * 9 / 10};
}
inline FogRange fog_range(DrawDistance distance) {
    return fog_range(draw_limits(distance).depth, DistanceFog::on);
}
inline int fog_intensity(int depth, FogRange range) {
    if (depth <= range.start) {
        return 0;
    }
    if (depth >= range.end) {
        return depth_scale;
    }
    const int t = (depth - range.start) * depth_scale / (range.end - range.start);
    const int smooth = t * t * (3 * depth_scale - 2 * t) / (depth_scale * depth_scale);
    return smooth;
}
inline int fog_level(int depth, FogRange range, int x, int y) {
    constexpr std::array<int, 16> bayer{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return (fog_intensity(depth, range) + bayer[(y & 3) * 4 + (x & 3)]) / fog_levels;
}
inline std::vector<std::uint8_t> make_blend_palette(const std::array<std::uint8_t, palette_bytes>& palette,
                                                    const std::array<int, 3>& destination,
                                                    std::uint8_t solid) {
    std::vector<std::uint8_t> table((fog_levels + 1) * 256);
    for (int colour = 0; colour < 256; ++colour) {
        table[colour] = static_cast<std::uint8_t>(colour);
        for (int level = 1; level < fog_levels; ++level) {
            std::array<int, 3> target{};
            for (unsigned channel = 0; channel < 3; ++channel) {
                target[channel] = (palette[colour * 3 + channel] * (fog_levels - level) +
                                   destination[channel] * level + fog_levels / 2) /
                                  fog_levels;
            }
            int best = 0, error = std::numeric_limits<int>::max();
            for (int candidate = 0; candidate < 256; ++candidate) {
                int distance = 0;
                for (unsigned channel = 0; channel < 3; ++channel) {
                    const int difference = target[channel] - palette[candidate * 3 + channel];
                    distance += difference * difference;
                }
                if (distance < error) {
                    error = distance;
                    best = candidate;
                }
            }
            table[level * 256 + colour] = static_cast<std::uint8_t>(best);
        }
        table[fog_levels * 256 + colour] = solid;
    }
    return table;
}
inline std::vector<std::uint8_t> make_fog_palette(const std::array<std::uint8_t, palette_bytes>& palette) {
    return make_blend_palette(palette, {palette[0], palette[1], palette[2]}, 0);
}
}
