#pragma once

#include "swiv3d/render_options.hpp"
#include "swiv3d/raster.hpp"
#include <algorithm>

namespace swiv3d::detail {

enum class AlphaDestination { ram, video };

enum class OverlayLayout { centered, anchored };

struct OverlayTransform {
    int scale = full_presentation_intensity;
    int anchor_x = 0, anchor_y = 0;
    int offset_x = 0, offset_y = 0;
    OverlayLayout layout = OverlayLayout::centered;
};

// Original artwork uses logical 320x400 coordinates over any world resolution.
class OverlaySurface {
public:
    OverlaySurface(std::vector<std::uint8_t>& pixels, FrameSize size = {}, RasterScene* raster = nullptr,
                   OverlayTransform transform = {})
        : pixels_(pixels), size_(size), raster_(raster), transform_(transform) {
        if (transform.scale <= 0 || transform.scale > maximum_overlay_scale || size.width <= 0 ||
            size.height <= 0 ||
            (!raster && pixels.size() != static_cast<std::size_t>(size.width) * size.height)) {
            throw std::runtime_error("Invalid overlay surface dimensions");
        }
    }

    template<class Operation>
    void transform(int x, int y, Operation operation) const {
        if (raster_) { throw std::runtime_error("Raster surfaces require indexed drawing operations"); }
        if (!inside(x, y)) {
            return;
        }
        const auto bounds = rectangle(x, y);
        for (int row = bounds.top; row < bounds.bottom; ++row) {
            for (int column = bounds.left; column < bounds.right; ++column) {
                auto& pixel = pixels_[static_cast<std::size_t>(row) * size_.width + column];
                pixel = operation(pixel);
            }
        }
    }

    void put(int x, int y, std::uint8_t colour) const {
        if (raster_) {
            if (inside(x,y)) { const auto r = rectangle(x,y); raster_->solid({r.left,r.top,r.right-r.left,r.bottom-r.top},colour); }
            return;
        }
        transform(x, y, [colour](std::uint8_t) { return colour; });
    }

    void blend(int x, int y, std::uint8_t code, const std::vector<std::uint8_t>& table,
               AlphaDestination destination) const {
        if (raster_) {
            if (inside(x,y)) {
                const auto r = rectangle(x,y);
                const auto read = destination == AlphaDestination::video ? std::optional<int>(rectangle(x & ~3,y).left) : std::nullopt;
                raster_->lookup({r.left,r.top,r.right-r.left,r.bottom-r.top},code,raster_->assets()->alpha,read);
            }
            return;
        }
        if (destination == AlphaDestination::ram) {
            transform(x, y, [&](std::uint8_t background) { return table[code * 256 + background]; });
            return;
        }
        if (!inside(x, y)) {
            return;
        }
        const auto bounds = rectangle(x, y);
        const auto source = rectangle(x & ~3, y);
        for (int row = bounds.top; row < bounds.bottom; ++row) {
            const auto base = static_cast<std::size_t>(row) * size_.width;
            for (int column = bounds.left; column < bounds.right; ++column) {
                const auto background = pixels_[base + source.left + column - bounds.left];
                pixels_[base + column] = table[code * 256 + background];
            }
        }
    }

    void blend_box(int left, int top, int right, int bottom, std::uint8_t code, const std::vector<std::uint8_t>& table,
                   AlphaDestination destination) const {
        if (identity()) {
            left = std::max(left, 0);
            top = std::max(top, 0);
            right = std::min(right, static_cast<int>(image_width) - 1);
            bottom = std::min(bottom, static_cast<int>(image_height));
        }
        if (left > right || top >= bottom) {
            return;
        }
        if (raster_ && destination == AlphaDestination::ram) {
            const auto first = rectangle(left, top), last = rectangle(right, bottom - 1);
            raster_->lookup({first.left, first.top, last.right - first.left, last.bottom - first.top}, code,
                            raster_->assets()->alpha);
            return;
        }
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                blend(x, y, code, table, destination);
            }
        }
    }

    void indexed_lookup(int x, int y, std::uint8_t code, int table) const {
        if (!raster_) { throw std::runtime_error("Indexed lookup requires a raster surface"); }
        if (!inside(x,y)) { return; }
        const auto r = rectangle(x,y);
        raster_->lookup({r.left,r.top,r.right-r.left,r.bottom-r.top},code,table);
    }

private:
    bool identity() const {
        return artwork_width(size_) == size_.width && transform_.scale == full_presentation_intensity &&
               transform_.offset_x == 0 && transform_.offset_y == 0;
    }
    bool inside(int x,int y) const {
        if (identity()) {
            return x >= 0 && x < static_cast<int>(image_width) && y >= 0 &&
                   y < static_cast<int>(image_height);
        }
        const auto bounds = rectangle(x, y);
        return bounds.left < bounds.right && bounds.top < bounds.bottom;
    }
    struct Rectangle { int left, top, right, bottom; };

    Rectangle rectangle(int x, int y) const {
        if (identity()) {
            return {x * size_.width / static_cast<int>(image_width),
                    y * size_.height / static_cast<int>(image_height),
                    (x + 1) * size_.width / static_cast<int>(image_width),
                    (y + 1) * size_.height / static_cast<int>(image_height)};
        }
        const auto coordinate = [&](int value, int anchor, int offset, int logical, int extent, int origin,
                                    int limit) {
            const auto numerator = (std::int64_t{anchor} + offset) * full_presentation_intensity +
                                   (std::int64_t{value} - anchor) * transform_.scale;
            const auto scaled = numerator * extent;
            const auto divisor = std::int64_t{logical} * full_presentation_intensity;
            const auto result = scaled >= 0 ? scaled / divisor : -((-scaled + divisor - 1) / divisor);
            return static_cast<int>(std::clamp(result + origin, std::int64_t{0}, std::int64_t{limit}));
        };
        const int width = artwork_width(size_);
        const int margin = size_.width - width;
        const int origin = transform_.layout == OverlayLayout::anchored
                               ? margin * transform_.anchor_x / static_cast<int>(image_width)
                               : margin / 2;
        return {
            coordinate(x, transform_.anchor_x, transform_.offset_x, image_width, width, origin, size_.width),
            coordinate(y, transform_.anchor_y, transform_.offset_y, image_height, size_.height, 0,
                       size_.height),
            coordinate(x + 1, transform_.anchor_x, transform_.offset_x, image_width, width, origin,
                       size_.width),
            coordinate(y + 1, transform_.anchor_y, transform_.offset_y, image_height, size_.height, 0,
                       size_.height)};
    }

    std::vector<std::uint8_t>& pixels_;
    FrameSize size_;
    RasterScene* raster_;
    OverlayTransform transform_;
};

}
