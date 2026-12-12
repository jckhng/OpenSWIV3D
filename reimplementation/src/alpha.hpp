#pragma once

#include "overlay_surface.hpp"

namespace swiv3d::detail {

enum class AlphaIntensity { full, half };

class AlphaPresenter {
public:
    AlphaPresenter(std::vector<std::uint8_t>& pixels, const std::vector<std::uint8_t>& table,
                   AlphaDestination destination = AlphaDestination::ram, FrameSize size = {},
                   RasterScene* raster = nullptr, OverlayTransform transform = {});
    void draw(const std::vector<std::uint8_t>& image, int x, int y, std::uint32_t frame,
              AlphaIntensity intensity = AlphaIntensity::full) const;
    void blend(int x, int y, std::uint8_t code) const;
    void put(int x, int y, std::uint8_t colour) const;
    // Menu boxes include the right edge and exclude the bottom edge.
    void blend_box(int left, int top, int right, int bottom, std::uint8_t code) const;

private:
    void blend_planar(std::size_t destination, std::uint8_t code, int origin_x, int origin_y) const;
    OverlaySurface surface_;
    const std::vector<std::uint8_t>& table_;
    AlphaDestination destination_;
    bool local_origin_;
};

}
