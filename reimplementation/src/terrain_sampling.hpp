#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
namespace swiv3d::detail {
constexpr int terrain_reciprocal_scale = 1 << 24;
constexpr int terrain_uv_fraction = 4;
inline int terrain_quotient(int value, int divisor) {
    // Floor division for a positive divisor, including INT_MIN without widening.
    return value >= 0 ? value / divisor : -1 - ((-1 - value) / divisor);
}
inline int terrain_address(int u, int v, int material, int reciprocal) {
    const int x = terrain_quotient(u, reciprocal * terrain_uv_fraction);
    const int y = terrain_quotient(v, reciprocal * terrain_uv_fraction);
    const int tile = std::clamp(material / reciprocal, 0, 2047);
    return ((tile << 6) & 0x1f000) + (x & 63) + ((y & 63) << 6);
}
inline int terrain_depth(int reciprocal) {
    return std::clamp(terrain_reciprocal_scale / reciprocal, 1, 65535);
}
}
