#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
namespace swiv3d::detail {
constexpr int terrain_reciprocal_scale = 1 << 24;
constexpr int terrain_uv_fraction = 4;
inline int terrain_quotient(int value, int divisor) {
    return value >= 0 ? value / divisor : -static_cast<int>((-std::int64_t{value} + divisor - 1) / divisor);
}
struct TerrainSample {
    int address, depth;
};
inline TerrainSample terrain_sample(int u, int v, int material, int reciprocal) {
    reciprocal = std::max(reciprocal, 1);
    const int x = terrain_quotient(u, reciprocal * terrain_uv_fraction);
    const int y = terrain_quotient(v, reciprocal * terrain_uv_fraction);
    const int tile = std::clamp(material / reciprocal, 0, 2047);
    return {((tile << 6) & 0x1f000) + (x & 63) + ((y & 63) << 6),
            std::clamp(terrain_reciprocal_scale / reciprocal, 1, 65535)};
}
}
