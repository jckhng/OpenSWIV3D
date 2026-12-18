#pragma once

#include "output_levels.hpp"
#include "controller_options.hpp"
#include "swiv3d/render_options.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>

namespace swiv3d::host {

enum class WindowMode { windowed, borderless };
enum class DisplayScaling { aspect, stretch };
enum class RenderBackend { software, gles };
enum class GameplayMode { classic, modern, arcade };
enum class ReplayLength { recent, mission, automatic };
enum class MotionMode { original, smooth };

struct MenuPointer {
    int x = -1, y = -1, wheel = 0;
    bool click = false, back = false;
    void point(int client_x, int client_y, int width, int height, DisplayScaling scaling);
};

struct DisplayViewport {
    int x, y, width, height;
};

inline DisplayViewport display_viewport(FrameSize frame, int width, int height, DisplayScaling scaling) {
    if (width <= 0 || height <= 0) {
        return {0, 0, 0, 0};
    }
    if (scaling == DisplayScaling::stretch) {
        return {0, 0, width, height};
    }
    const auto aspect = display_aspect(frame);
    // Compute only the constrained dimension to avoid rounding the other one twice.
    const auto scaled_width = static_cast<std::int64_t>(height) * aspect.width;
    const auto scaled_height = static_cast<std::int64_t>(width) * aspect.height;
    if (scaled_width < scaled_height) {
        const int fitted = std::max(1, static_cast<int>(scaled_width / aspect.height));
        return {(width - fitted) / 2, 0, fitted, height};
    }
    const int fitted = std::max(1, static_cast<int>(scaled_height / aspect.width));
    return {0, (height - fitted) / 2, width, fitted};
}

struct WindowPosition {
    int x = 0, y = 0;
};

constexpr int balanced_music = 10;

struct NativeOptions {
    detail::OutputLevels audio{detail::full_output_volume, balanced_music, detail::full_output_volume};
    ControllerOptions controller;
    PresentationOptions presentation;
    GameplayMode gameplay = GameplayMode::classic;
    std::optional<unsigned> game_language;
    ReplayLength replay_length = ReplayLength::recent;
    WindowMode mode = WindowMode::windowed;
    DisplayScaling scaling = DisplayScaling::aspect;
    RenderBackend renderer = RenderBackend::software;
    MotionMode motion = MotionMode::original;
    RenderResolution resolution = RenderResolution::original;
    DrawDistance draw_distance = DrawDistance::original;
    DistanceFog fog = DistanceFog::off;
    TerrainFilter terrain_filter = TerrainFilter::point;
    CombatEffectQuality combat_effects = CombatEffectQuality::original;
    LightingQuality lighting = LightingQuality::off;
    SceneryQuality scenery = SceneryQuality::original;
    int window_width = 960, window_height = 720;
    std::optional<WindowPosition> position;
};

inline HelicopterControls helicopter_controls(const NativeOptions& options) {
    if (options.gameplay == GameplayMode::classic || options.controller.layout != StickLayout::twin) {
        return HelicopterControls::standard;
    }
    return options.controller.helicopter;
}

// Resolve Drive when sampling input so recordings keep the steering used at the time.
inline GroundControls ground_controls(const NativeOptions& options) {
    const auto ground = options.controller.ground;
    if (options.gameplay == GameplayMode::classic) {
        return ground == GroundControls::vehicle ? GroundControls::drive : ground;
    }
    return ground == GroundControls::drive ? GroundControls::camera : ground;
}

void set_gameplay(NativeOptions& options, GameplayMode mode);

struct Installation {
    std::filesystem::path game, cue;
};
Installation load_installation(const std::filesystem::path& path, Installation* alternate = nullptr);
void save_installation(const std::filesystem::path& path, const Installation& installation,
                       const Installation& alternate = {});

void validate_native_options(const NativeOptions& options);
void validate_native_options_destination(const std::filesystem::path& path,
                                         std::initializer_list<std::filesystem::path> protected_files);
std::filesystem::path default_native_options_path();
NativeOptions load_native_options(const std::filesystem::path& path);
void save_native_options(const std::filesystem::path& path, const NativeOptions& options);

}
