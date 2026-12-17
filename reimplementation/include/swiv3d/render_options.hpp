#pragma once

#include "swiv3d/assets.hpp"
#include <stdexcept>
#include <algorithm>

namespace swiv3d {

enum class RenderResolution { original, r640x480, r1280x960, r1280x720 };
enum class DrawDistance { original, extended, maximum };
enum class DistanceFog { off, on, haze };
enum class TerrainFilter { point, bilinear, mipmapped };
enum class CombatEffectQuality { original, low, high };
enum class LightingQuality { off, low, high };
enum class SceneryQuality { original, low, high };

struct FrameSize {
    int width = static_cast<int>(image_width);
    int height = static_cast<int>(image_height);
};

inline FrameSize render_size(RenderResolution resolution) {
    switch (resolution) {
    case RenderResolution::original: return {};
    case RenderResolution::r640x480: return {640, 480};
    case RenderResolution::r1280x960: return {1280, 960};
    case RenderResolution::r1280x720:
        return {1280, 720};
    }
    throw std::runtime_error("Invalid render resolution");
}

inline FrameSize display_aspect(FrameSize size) {
    if (size.width <= 0 || size.height <= 0 ||
        (size.width == static_cast<int>(image_width) && size.height == static_cast<int>(image_height))) {
        return {4, 3};
    }
    return size;
}

inline int artwork_width(FrameSize size) {
    return std::min(size.width, size.height * 4 / 3);
}

constexpr int full_presentation_intensity = 100;
constexpr int maximum_overlay_scale = 150;

struct PresentationOptions {
    int hud_scale = full_presentation_intensity;
    int text_scale = full_presentation_intensity;
    int camera_motion = full_presentation_intensity;
    int flashes = full_presentation_intensity;
    bool repair_guide = false, pickup_markers = false, objective_guide = false;
};

inline void validate_presentation_options(const PresentationOptions& options) {
    if (options.hud_scale < full_presentation_intensity || options.hud_scale > maximum_overlay_scale ||
        options.text_scale < full_presentation_intensity || options.text_scale > maximum_overlay_scale ||
        options.camera_motion < 0 || options.camera_motion > full_presentation_intensity ||
        options.flashes < 0 || options.flashes > full_presentation_intensity) {
        throw std::runtime_error("Presentation setting is outside the supported range");
    }
}

inline bool original_presentation(const PresentationOptions& options) {
    return !options.repair_guide && !options.pickup_markers && !options.objective_guide && options.hud_scale == full_presentation_intensity &&
           options.text_scale == full_presentation_intensity &&
           options.camera_motion == full_presentation_intensity &&
           options.flashes == full_presentation_intensity;
}

constexpr int original_draw_depth = 2000;

struct DrawLimits {
    int depth;
    int object_radius;
};

inline DrawLimits draw_limits(DrawDistance distance) {
    switch (distance) {
    case DrawDistance::original: return {original_draw_depth, 3};
    case DrawDistance::extended: return {original_draw_depth * 3 / 2, 5};
    case DrawDistance::maximum: return {original_draw_depth * 2, 7};
    }
    throw std::runtime_error("Invalid draw distance");
}

}
