#include "native_menu.hpp"
#include "alpha.hpp"
#include "combat_math.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace swiv3d::host {
namespace {
constexpr int volume_step = 10;
constexpr int presentation_step = 25;
constexpr std::size_t accessibility_row_count = 6;
constexpr int deadzone_step = maximum_stick / 20;
constexpr std::size_t controller_setting_count = 5;
constexpr std::size_t controller_reset_row = controller_setting_count + pad_action_count;
constexpr std::size_t controller_row_count = controller_reset_row + 2;
constexpr int font_resource = 507, widths_resource = 508;
constexpr unsigned alpha_levels = 15;

constexpr std::array<const char*, 4> resolutions{"Original", "640x480", "1280x960", "1280x720 (16:9)"};

constexpr std::array<const char*, 3> distances{"Original", "1.5x", "2x"};

enum class Preset { original, h700, custom };

Preset preset(const NativeOptions& options) {
    if (options.draw_distance != DrawDistance::original || options.fog != DistanceFog::off ||
        options.combat_effects != CombatEffectQuality::original || options.lighting != LightingQuality::off ||
        options.scenery != SceneryQuality::original) {
        return Preset::custom;
    }
    if (options.resolution == RenderResolution::original && options.motion == MotionMode::original) {
        return Preset::original;
    }
    if (options.resolution == RenderResolution::r640x480 && options.motion == MotionMode::smooth) {
        return Preset::h700;
    }
    return Preset::custom;
}

bool volume(int& value, int direction) {
    const auto next = std::clamp(value + direction * volume_step, 0, detail::full_output_volume);
    const bool changed = next != value;
    value = next;
    return changed;
}

int cycle(int value, int count, int direction) {
    return (value + count + direction) % count;
}
}

void NativeMenu::open() {
    active_ = true;
    notice_.clear();
    page_ = Page::display;
    selection_ = 0;
    block_buttons_ = true;
    previous_.fill(false);
}
void NativeMenu::close() {
    active_ = false;
    block_buttons_ = true;
    previous_.fill(false);
}

void NativeMenu::filter_devices(DeviceInput& devices) {
    if (!block_buttons_) {
        return;
    }
    block_buttons_ =
        std::any_of(devices.joystick_buttons.begin(), devices.joystick_buttons.end(), [](bool held) { return held; }) ||
        std::any_of(devices.mouse_buttons.begin(), devices.mouse_buttons.end(), [](bool held) { return held; });
    devices.joystick_buttons.fill(false);
    devices.mouse_buttons.fill(false);
}

NativeMenuChange NativeMenu::update(const KeyboardState& keys, NativeOptions& options) {
    const auto pressed = [&](unsigned scan) { return keys[scan] && !previous_[scan]; };
    if (!active_) {
        previous_ = keys;
        return NativeMenuChange::none;
    }
    validate_native_options(options);
    const bool cancel = pressed(0x01);
    const bool accept = pressed(0x1c) || pressed(0x9c);
    const int move = pressed(0xc8) ? -1 : pressed(0xd0) ? 1 : 0;
    const int direction = pressed(0xcb) ? -1 : pressed(0xcd) ? 1 : 0;
    previous_ = keys;
    if (cancel || (accept && selection_ == count() - 1)) {
        if (page_ != Page::display) {
            selection_ = static_cast<std::size_t>(page_ == Page::controller      ? Row::controller
                                                  : page_ == Page::accessibility ? Row::accessibility
                                                                                 : Row::session);
            page_ = Page::display;
            return NativeMenuChange::none;
        }
        close();
        return NativeMenuChange::closed;
    }
    if (page_ == Page::session && accept) {
        if (selection_ == 0 && actions_.suspend) {
            return NativeMenuChange::suspend;
        }
        if (selection_ == 1 && actions_.resume) {
            return NativeMenuChange::resume;
        }
        return NativeMenuChange::none;
    }
    selection_ =
        static_cast<std::size_t>(cycle(static_cast<int>(selection_), static_cast<int>(count()), move));
    if ((direction != 0 || accept) && adjust(direction == 0 ? 1 : direction, options)) {
        return NativeMenuChange::settings;
    }
    return NativeMenuChange::none;
}

std::size_t NativeMenu::count() const {
    if (page_ == Page::session) {
        return 3;
    }
    return page_ == Page::display      ? row_count
           : page_ == Page::controller ? controller_row_count
                                       : accessibility_row_count;
}

bool NativeMenu::adjust_controller(int direction, NativeOptions& options) {
    auto& controls = options.controller;
    if (selection_ < 2) {
        auto& value = selection_ == 0 ? controls.left_deadzone : controls.right_deadzone;
        const auto next = std::clamp(value + direction * deadzone_step, 0, maximum_deadzone);
        const bool changed = next != value;
        value = next;
        return changed;
    }
    if (selection_ < controller_setting_count) {
        auto& value = selection_ == 2   ? controls.invert_x
                      : selection_ == 3 ? controls.invert_y
                                        : controls.invert_right_x;
        value = !value;
        return true;
    }
    if (selection_ < controller_reset_row) {
        auto& value = controls.bindings[selection_ - controller_setting_count];
        value = static_cast<PadControl>(
            cycle(static_cast<int>(value), static_cast<int>(pad_control_count), direction));
        return true;
    }
    if (selection_ == controller_reset_row) {
        controls = {};
        return true;
    }
    return false;
}

bool NativeMenu::adjust_accessibility(int direction, NativeOptions& options) {
    auto& settings = options.presentation;
    if (selection_ == accessibility_row_count - 2) {
        settings = {};
        return true;
    }
    std::array<int*, 4> values{
        {&settings.hud_scale, &settings.text_scale, &settings.camera_motion, &settings.flashes}};
    if (selection_ >= values.size()) {
        return false;
    }
    auto& value = *values[selection_];
    const bool scale = selection_ < 2;
    const int next =
        std::clamp(value + direction * presentation_step, scale ? full_presentation_intensity : 0,
                   scale ? maximum_overlay_scale : full_presentation_intensity);
    const bool changed = value != next;
    value = next;
    return changed;
}

bool NativeMenu::adjust(int direction, NativeOptions& options) {
    if (page_ == Page::accessibility) {
        return adjust_accessibility(direction, options);
    }
    if (page_ == Page::controller) {
        return adjust_controller(direction, options);
    }
    switch (static_cast<Row>(selection_)) {
    case Row::preset: {
        const auto current = preset(options);
        const bool handheld = current == Preset::original || (current == Preset::custom && direction > 0);
        options.resolution = handheld ? RenderResolution::r640x480 : RenderResolution::original;
        options.motion = handheld ? MotionMode::smooth : MotionMode::original;
        options.draw_distance = DrawDistance::original;
        options.fog = DistanceFog::off;
        options.combat_effects = CombatEffectQuality::original;
        options.lighting = LightingQuality::off;
        options.scenery = SceneryQuality::original;
        return true;
    }
    case Row::master:
        return volume(options.audio.master, direction);
    case Row::music:
        return volume(options.audio.music, direction);
    case Row::effects:
        return volume(options.audio.effects, direction);
    case Row::fullscreen:
        options.mode = options.mode == WindowMode::windowed ? WindowMode::borderless : WindowMode::windowed;
        return true;
    case Row::scaling:
        options.scaling = options.scaling == DisplayScaling::aspect ? DisplayScaling::stretch : DisplayScaling::aspect;
        return true;
    case Row::motion:
        options.motion = options.motion == MotionMode::original ? MotionMode::smooth : MotionMode::original;
        return true;
    case Row::resolution:
        options.resolution =
            static_cast<RenderResolution>(cycle(static_cast<int>(options.resolution), resolutions.size(), direction));
        return true;
    case Row::distance:
        options.draw_distance = static_cast<DrawDistance>(cycle(static_cast<int>(options.draw_distance), distances.size(), direction));
        return true;
    case Row::scenery:
        options.scenery = static_cast<SceneryQuality>(cycle(static_cast<int>(options.scenery), 3, direction));
        return true;
    case Row::lighting:
        options.lighting =
            static_cast<LightingQuality>(cycle(static_cast<int>(options.lighting), 3, direction));
        return true;
    case Row::combat_effects:
        options.combat_effects =
            static_cast<CombatEffectQuality>(cycle(static_cast<int>(options.combat_effects), 3, direction));
        return true;
    case Row::fog:
        options.fog = options.fog == DistanceFog::off ? DistanceFog::on : DistanceFog::off;
        return true;
    case Row::session:
        page_ = Page::session;
        selection_ = 0;
        return false;
    case Row::accessibility:
        page_ = Page::accessibility;
        selection_ = 0;
        return false;
    case Row::controller:
        page_ = Page::controller;
        selection_ = 0;
        return false;
    default:
        return false;
    }
}

MissionFrame NativeMenu::render(const Archive& globals, const NativeOptions& options) {
    validate_native_options(options);
    if (font_.empty()) {
        auto font = globals.load(font_resource);
        auto widths = globals.load(widths_resource);
        std::vector<std::uint8_t> alpha(256 * 256);
        for (unsigned code = 0; code < 256; ++code) {
            const auto coverage = code & alpha_levels;
            for (unsigned background = 0; background < 256; ++background) {
                alpha[code * 256 + background] =
                    static_cast<std::uint8_t>((background * (alpha_levels - coverage) + 255 * coverage) / alpha_levels);
            }
        }
        font_ = std::move(font);
        widths_ = std::move(widths);
        alpha_ = std::move(alpha);
    }
    MissionFrame frame;
    frame.pixels.resize(image_width * image_height, 24);
    for (unsigned colour = 0; colour < 256; ++colour) {
        const auto level = static_cast<std::uint8_t>((colour * 63 + 127) / 255);
        for (unsigned channel = 0; channel < 3; ++channel) {
            frame.palette[colour * 3 + channel] = level;
        }
    }
    const auto width = [&](const std::string& text) {
        int result = 0;
        for (unsigned char character : text) {
            result += detail::combat_math::word(widths_, character * 4);
        }
        return result;
    };
    const auto text_scale = [&](const std::string& value, int available) {
        return std::min(options.presentation.text_scale,
                        available * full_presentation_intensity / std::max(1, width(value)));
    };
    const auto text = [&](const std::string& value, int x, int y, int available = 272) {
        const int scale = std::max(1, text_scale(value, available));
        detail::AlphaPresenter presenter(frame.pixels, alpha_, detail::AlphaDestination::ram, {}, nullptr,
                                         {scale, x, y});
        for (unsigned char character : value) {
            presenter.draw(font_, x, y, character);
            x += detail::combat_math::word(widths_, character * 4);
        }
    };
    const auto centered = [&](const std::string& value, int y) {
        constexpr int available = image_width - 16;
        const int extent = width(value) * text_scale(value, available) / full_presentation_intensity;
        text(value, (static_cast<int>(image_width) - extent) / 2, y, available);
    };
    const std::array<const char*, 3> presets{"Original", "H700", "Custom"};
    std::vector<std::pair<std::string, std::string>> rows;
    if (page_ == Page::display) {
        const std::array<const char*, row_count> labels{
            "Preset",         "Master volume", "Music volume", "Effects volume", "Fullscreen",
            "Scaling",        "Motion",        "Resolution",   "Draw distance",  "Distance fog",
            "Combat effects", "Lighting",      "Scenery",      "Controller",     "Accessibility",
            "Session",        "Back"};
        const std::array<std::string, row_count> values{
            {presets[static_cast<int>(preset(options))], std::to_string(options.audio.master) + "%",
             std::to_string(options.audio.music) + "%", std::to_string(options.audio.effects) + "%",
             options.mode == WindowMode::borderless ? "On" : "Off",
             options.scaling == DisplayScaling::aspect ? "Aspect" : "Stretch",
             options.motion == MotionMode::smooth ? "Smooth" : "Original",
             resolutions[static_cast<int>(options.resolution)],
             distances[static_cast<int>(options.draw_distance)],
             options.fog == DistanceFog::on ? "On" : "Off",
             options.combat_effects == CombatEffectQuality::original ? "Original"
             : options.combat_effects == CombatEffectQuality::low    ? "Low"
                                                                     : "High",
             options.lighting == LightingQuality::off   ? "Off"
             : options.lighting == LightingQuality::low ? "Low"
                                                        : "High",
             options.scenery == SceneryQuality::original ? "Original"
             : options.scenery == SceneryQuality::low    ? "Low"
                                                         : "High",
             "", "", "", ""}};
        for (std::size_t index = 0; index < labels.size(); ++index) {
            rows.emplace_back(labels[index], values[index]);
        }
    } else if (page_ == Page::session) {
        rows = {{"Suspend and quit", actions_.suspend ? "" : "Unavailable"},
                {"Resume mission", actions_.resume ? "Saved" : "Unavailable"},
                {"Back", ""}};
    } else if (page_ == Page::accessibility) {
        const auto percent = [](int value) { return std::to_string(value) + "%"; };
        const auto& settings = options.presentation;
        rows = {{"HUD size", percent(settings.hud_scale)},
                {"Text size", percent(settings.text_scale)},
                {"Camera motion", percent(settings.camera_motion)},
                {"Flashes", percent(settings.flashes)},
                {"Reset accessibility", ""},
                {"Back", ""}};
    } else {
        const auto percent = [](int deadzone) {
            return std::to_string((deadzone * 100 + maximum_stick / 2) / maximum_stick) + "%";
        };
        const auto& controls = options.controller;
        rows = {{"Left deadzone", percent(controls.left_deadzone)},
                {"Right deadzone", percent(controls.right_deadzone)},
                {"Invert left X", controls.invert_x ? "On" : "Off"},
                {"Invert left Y", controls.invert_y ? "On" : "Off"},
                {"Invert right X", controls.invert_right_x ? "On" : "Off"}};
        for (std::size_t action = 0; action < controls.bindings.size(); ++action) {
            rows.emplace_back(pad_action_names[action], pad_control_name(controls.bindings[action]));
        }
        rows.emplace_back("Reset controls", "");
        rows.emplace_back("Back", "");
    }
    centered(page_ == Page::display         ? "Native Options"
             : page_ == Page::controller    ? "Controller"
             : page_ == Page::accessibility ? "Accessibility"
                                            : "Session",
             30);
    constexpr int first_row = 80, left = 24, right = 296;
    const int text_height = 19 * options.presentation.text_scale / full_presentation_intensity;
    const int row_height = text_height + 4;
    const auto visible_rows = static_cast<std::size_t>(230 / row_height);
    const auto first = selection_ >= visible_rows ? selection_ - visible_rows + 1 : 0;
    if (first != 0) {
        text("^", right - 8, 58);
    }
    if (first + visible_rows < rows.size()) {
        text("v", right - 8, 312);
    }
    for (std::size_t index = first; index < std::min(rows.size(), first + visible_rows); ++index) {
        const int y = first_row + static_cast<int>(index - first) * row_height;
        if (index == selection_) {
            for (int row = y - 2; row < y + text_height; ++row) {
                std::fill_n(frame.pixels.begin() + row * image_width + left - 8, right - left + 16,
                            std::uint8_t{80});
            }
        }
        const int value_width = width(rows[index].second) * text_scale(rows[index].second, right - left) /
                                full_presentation_intensity;
        text(rows[index].first, left, y, right - left - value_width - 8);
        text(rows[index].second, right - value_width, y);
    }
    if (!notice_.empty()) {
        centered(notice_, 300);
    }
    centered("D-pad change   A select   B back", 335);
    centered("Select / Alt+N", std::max(360, 335 + text_height + 5));
    return frame;
}

}
