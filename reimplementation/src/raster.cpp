#include "swiv3d/raster.hpp"

#include <algorithm>

namespace swiv3d::detail {
namespace {
bool reads_background(RasterOp operation) {
    return operation == RasterOp::rotor || operation == RasterOp::flame || operation == RasterOp::shadow ||
           operation == RasterOp::sprite || operation == RasterOp::sprite_scaled ||
           operation == RasterOp::lookup || operation == RasterOp::fog ||
           operation == RasterOp::particle_sprite || operation == RasterOp::particle_solid;
}
}

RasterScene::RasterScene(FrameSize size, std::shared_ptr<const RasterAssets> assets, RasterDepthMode depth,
                         RasterLightMode lighting, std::shared_ptr<RasterScene> previous)
    : light_mode_(lighting), depth_mode_(depth), size_(size), assets_(std::move(assets)) {
    if (size.width <= 0 || size.height <= 0 || !assets_) {
        throw std::runtime_error("Invalid raster scene");
    }
    // Retained captures must stay immutable. Reuse only an unobserved frame's allocations.
    if (previous && previous.use_count() == 1) {
        previous->finish();
        spans_.swap(previous->spans_);
        depths_.swap(previous->depths_);
        lights_.swap(previous->lights_);
        batches_.swap(previous->batches_);
        spans_.clear();
        depths_.clear();
        lights_.clear();
        batches_.clear();
        written_.swap(previous->written_);
        generation_ = previous->generation_;
    }
    written_.resize(static_cast<std::size_t>(size.width) * size.height);
    // Open terrain at maximum range can exceed 100,000 spans at 720p.
    const std::size_t spans_per_column = size.width >= 1280 ? 96 : 48;
    const auto capacity = size.width * spans_per_column;
    spans_.reserve(capacity);
    if (depth_mode_ == RasterDepthMode::camera) {
        depths_.reserve(capacity);
    }
    if (light_mode_ == RasterLightMode::warm) {
        lights_.reserve(capacity);
    }
}

RasterRect RasterScene::clipped(RasterRect rectangle) const {
    const int right = std::clamp(rectangle.x + rectangle.width, 0, size_.width);
    const int bottom = std::clamp(rectangle.y + rectangle.height, 0, size_.height);
    rectangle.x = std::clamp(rectangle.x, 0, size_.width);
    rectangle.y = std::clamp(rectangle.y, 0, size_.height);
    rectangle.width = std::max(0, right - rectangle.x);
    rectangle.height = std::max(0, bottom - rectangle.y);
    return rectangle;
}

bool RasterScene::overlaps(RasterRect rectangle) const {
    for (int y = rectangle.y; y < rectangle.y + rectangle.height; ++y) {
        for (int x = rectangle.x; x < rectangle.x + rectangle.width; ++x) {
            if (written_[static_cast<std::size_t>(y) * size_.width + x] == generation_) {
                return true;
            }
        }
    }
    return false;
}

void RasterScene::mark(RasterRect rectangle) {
    for (int y = rectangle.y; y < rectangle.y + rectangle.height; ++y) {
        std::fill_n(written_.begin() + static_cast<std::size_t>(y) * size_.width + rectangle.x, rectangle.width,
                    generation_);
    }
}

void RasterScene::include(RasterRect rectangle) {
    if (rectangle.width == 0 || rectangle.height == 0) {
        return;
    }
    if (pending_.bounds.width == 0) {
        pending_.bounds = rectangle;
        return;
    }
    const int right = std::max(pending_.bounds.x + pending_.bounds.width, rectangle.x + rectangle.width);
    const int bottom = std::max(pending_.bounds.y + pending_.bounds.height, rectangle.y + rectangle.height);
    pending_.bounds.x = std::min(pending_.bounds.x, rectangle.x);
    pending_.bounds.y = std::min(pending_.bounds.y, rectangle.y);
    pending_.bounds.width = right - pending_.bounds.x;
    pending_.bounds.height = bottom - pending_.bounds.y;
}

void RasterScene::finish() {
    if (pending_.count == 0) {
        return;
    }
    batches_.push_back(pending_);
    pending_ = {};
    pending_.first = spans_.size();
    if (++generation_ == 0) {
        std::fill(written_.begin(), written_.end(), std::uint16_t{0});
        generation_ = 1;
    }
}

void RasterScene::append(RasterSpan span, RasterDepth depth, RasterLight light) {
    if (span.width <= 0 || span.height <= 0) {
        return;
    }
    // The original filtered triangle edge can alias the next row.
    if (span.x == size_.width && span.width == 1) {
        span.x = 0;
        ++span.y;
    }
    const RasterRect destination{span.x, span.y, span.width, span.height};
    const auto area = clipped(destination);
    if (area.width == 0 || area.height == 0) {
        return;
    }
    const bool background =
        reads_background(span.operation) || (depth_mode_ == RasterDepthMode::camera && depth.value == 0);
    const bool separate_source = (span.flags & raster_video_group) != 0 && span.u != span.x;
    const auto source = separate_source ? clipped({span.u, span.y, span.width, span.height}) : area;
    if (pending_.count != 0 &&
        (pending_.background != background ||
         ((spans_[pending_.first].flags ^ span.flags) & raster_depth_test) != 0 ||
         (background && (overlaps(area) || (separate_source && overlaps(source)))))) {
        finish();
    }
    pending_.background = background;
    include(area);
    if (background) {
        if (separate_source) {
            include(source);
        }
        mark(area);
    }
    spans_.push_back(span);
    if (light_mode_ == RasterLightMode::warm) {
        lights_.push_back(light);
    }
    if (depth_mode_ == RasterDepthMode::camera) {
        depths_.push_back(depth);
    }
    ++pending_.count;
}

void RasterScene::append_terrain(const TerrainBatch& batch, int left, int right) {
    const auto count = batch.spans.size();
    if (count == 0) {
        return;
    }
    if ((depth_mode_ == RasterDepthMode::camera && batch.depths.size() != count) ||
        (!batch.lights.empty() && batch.lights.size() != count)) {
        throw std::runtime_error("Misaligned terrain commands");
    }
    if (pending_.count && (pending_.background || !(spans_[pending_.first].flags & raster_depth_test))) {
        finish();
    }
    // Only background reads need tight copy bounds. These columns are disjoint.
    include({left, 0, right - left, size_.height});
    spans_.insert(spans_.end(), batch.spans.begin(), batch.spans.end());
    if (depth_mode_ == RasterDepthMode::camera) {
        depths_.insert(depths_.end(), batch.depths.begin(), batch.depths.end());
    }
    if (light_mode_ == RasterLightMode::warm) {
        if (batch.lights.empty()) {
            lights_.resize(lights_.size() + count);
        } else {
            lights_.insert(lights_.end(), batch.lights.begin(), batch.lights.end());
        }
    }
    pending_.count += count;
}

void RasterScene::solid(RasterRect bounds, std::uint8_t colour) {
    RasterSpan span;
    span.x = bounds.x;
    span.y = bounds.y;
    span.width = bounds.width;
    span.height = bounds.height;
    span.source = colour;
    append(span);
}

void RasterScene::lookup(RasterRect bounds, std::uint8_t code, int table, std::optional<int> source_x) {
    RasterSpan span;
    span.x = bounds.x;
    span.y = bounds.y;
    span.width = bounds.width;
    span.height = bounds.height;
    span.operation = RasterOp::lookup;
    span.source = code;
    span.table = table;
    if (source_x) {
        span.flags = raster_video_group;
        span.u = *source_x;
    }
    append(span);
}

}
