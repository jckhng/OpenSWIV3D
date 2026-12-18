#pragma once

#include "swiv3d/raster.hpp"
#include <algorithm>
#include <cmath>

namespace swiv3d::detail {
struct ShadowVertex {
    double x, y, u, v, depth = 0;
};

template <class Draw>
void shadow_columns(std::array<ShadowVertex, 3> vertices, RasterRect clip, Draw draw) {
    std::sort(vertices.begin(), vertices.end(), [](auto a, auto b) { return a.x < b.x; });
    const auto& left = vertices[0];
    const auto& middle = vertices[1];
    const auto& right = vertices[2];
    // Adjacent faces must agree on the shared edge. Sample at pixel centres and
    // exclude the right and bottom edges because each write darkens the background.
    const auto first = [](double edge) { return static_cast<int>(std::ceil(edge - 0.5)); };
    const auto edge = [](const ShadowVertex& a, const ShadowVertex& b, double x) {
        const double t = (x - a.x) / (b.x - a.x);
        return ShadowVertex{x, a.y + (b.y - a.y) * t, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t,
                            a.depth + (b.depth - a.depth) * t};
    };
    const int end = std::min(first(right.x), clip.x + clip.width);
    for (int x = std::max(first(left.x), clip.x); x < end; ++x) {
        const double centre = x + 0.5;
        auto top = edge(left, right, centre);
        auto bottom = centre < middle.x ? edge(left, middle, centre) : edge(middle, right, centre);
        if (top.y > bottom.y) {
            std::swap(top, bottom);
        }
        const int start = std::max(first(top.y), clip.y);
        const int stop = std::min(first(bottom.y), clip.y + clip.height);
        if (start >= stop) {
            continue;
        }
        const double offset = start + 0.5 - top.y;
        const double du = (bottom.u - top.u) / (bottom.y - top.y);
        const double dv = (bottom.v - top.v) / (bottom.y - top.y);
        constexpr int texel = 256;
        RasterSpan span;
        span.operation = RasterOp::shadow;
        span.x = x;
        span.y = start;
        span.height = stop - start;
        span.u = static_cast<int>(std::floor((top.u + du * offset) * texel));
        span.v = static_cast<int>(std::floor((top.v + dv * offset) * texel));
        if (span.height > 1) {
            span.du = static_cast<int>(std::round(du * texel));
            span.dv = static_cast<int>(std::round(dv * texel));
        }
        draw(span, std::min(top.depth, bottom.depth));
    }
}
}
