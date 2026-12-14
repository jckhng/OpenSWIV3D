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
constexpr std::size_t layout_row = 5, ground_row = layout_row + 1, controller_setting_count = ground_row + 1;
constexpr std::array ground_labels{"Classic", "Drive", "Drive + aim"};
constexpr std::size_t controller_reset_row = controller_setting_count + pad_action_count;
constexpr std::size_t controller_row_count = controller_reset_row + 2;
constexpr int font_resource = 507, widths_resource = 508;
constexpr unsigned alpha_levels = 15;

constexpr std::array<const char*, 4> resolutions{"Original", "640x480", "1280x960", "1280x720 (16:9)"};

constexpr std::array<const char*, 3> distances{"Original", "1.5x", "2x"};

constexpr std::array fog_labels{"Off", "On", "Haze"};
constexpr std::array filter_labels{"Point", "Bilinear", "Mipmapped"};

struct GraphicsPreset {
    const char* name;
    RenderResolution resolution;
    MotionMode motion;
    DrawDistance distance = DrawDistance::original;
    DistanceFog fog = DistanceFog::off;
    CombatEffectQuality effects = CombatEffectQuality::original;
    LightingQuality lighting = LightingQuality::off;
    SceneryQuality scenery = SceneryQuality::original;
    TerrainFilter filter = TerrainFilter::point;
};
constexpr std::array<GraphicsPreset, 4> presets{{
    {"Original", RenderResolution::original, MotionMode::original},
    {"Enhanced", RenderResolution::r1280x720, MotionMode::smooth, DrawDistance::extended,
     DistanceFog::on, CombatEffectQuality::low, LightingQuality::low, SceneryQuality::low},
    {"Enhanced Plus", RenderResolution::r1280x720, MotionMode::smooth, DrawDistance::maximum,
     DistanceFog::haze, CombatEffectQuality::high, LightingQuality::high, SceneryQuality::high, TerrainFilter::mipmapped},
    {"H700", RenderResolution::r640x480, MotionMode::smooth}
}};

int preset(const NativeOptions& options) {
    const auto match = std::find_if(presets.begin(), presets.end(), [&](const GraphicsPreset& p) {
        return options.resolution == p.resolution && options.motion == p.motion &&
               options.draw_distance == p.distance && options.fog == p.fog &&
               options.combat_effects == p.effects && options.lighting == p.lighting &&
               options.scenery == p.scenery && options.terrain_filter == p.filter;
    });
    return match == presets.end() ? -1 : static_cast<int>(match - presets.begin());
}

const char* mix_name(const detail::OutputLevels& levels) {
    if (levels.effects == detail::full_output_volume) {
        if (levels.music == balanced_music) {
            return "Balanced";
        }
        if (levels.music == detail::full_output_volume) {
            return "Original";
        }
    }
    return "Custom";
}

void thumbnail(MissionFrame& target, const MissionFrame& saved, int top) {
    // Menu ink occupies the first 64 indices. Reserve a 6 x 8 x 4 cube for the saved scene.
    constexpr int base = 64, red = 6, green = 8, blue = 4;
    static_assert(base + red * green * blue == palette_bytes / 3);
    constexpr int dac_max = 63;
    for (int index = 0; index < red * green * blue; ++index) {
        const int offset = (base + index) * 3;
        target.palette[offset] = index / (green * blue) * dac_max / (red - 1);
        target.palette[offset + 1] = index / blue % green * dac_max / (green - 1);
        target.palette[offset + 2] = index % blue * dac_max / (blue - 1);
    }
    const auto channel = [=](int value, int levels) {
        return (value * (levels - 1) + dac_max / 2) / dac_max;
    };
    constexpr int bottom = 296;
    const int height = bottom - top;
    const int width = height * image_width / image_height;
    const int left = (static_cast<int>(image_width) - width) / 2;
    for (int y = 0; y < height; ++y) {
        const auto source = y * saved.size.height / height * saved.size.width;
        for (int x = 0; x < width; ++x) {
            const auto offset = saved.pixels[source + x * saved.size.width / width] * 3;
            const auto colour = channel(saved.palette[offset], red) * green * blue +
                                channel(saved.palette[offset + 1], green) * blue +
                                channel(saved.palette[offset + 2], blue);
            target.pixels[(top + y) * image_width + left + x] = static_cast<std::uint8_t>(base + colour);
        }
    }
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

void NativeMenu::open(SessionActions actions) {
    map_.reset();
    actions_ = actions;
    slot_ = 0;
    preview_requested_ = false;
    pending_ = NativeMenuChange::none;
    preview_ = {};
    active_ = true;
    notice_.clear();
    page_ = actions.restart ? Page::pause : Page::display;
    selection_ = 0;
    block_buttons_ = true;
    previous_.fill(false);
}
void NativeMenu::select_slot(std::size_t slot) {
    slot_ = slot;
    caption_.clear();
    preview_ = {};
    preview_requested_ = actions_.occupied[slot_];
}

void NativeMenu::show_slots(NativeMenuChange initial) {
    parent_ = page_;
    page_ = Page::session;
    selection_ = initial == NativeMenuChange::suspend ? 1 : initial == NativeMenuChange::resume ? 2 : 0;
    select_slot(slot_);
}

void NativeMenu::preview(std::string caption, MissionFrame frame) {
    caption_ = std::move(caption);
    preview_ = std::move(frame);
}

void NativeMenu::show_map(TacticalMap map) {
    map_ = std::move(map);
    page_ = Page::map;
    zoom_ = 1;
}

void NativeMenu::close() {
    map_.reset();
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

NativeMenuChange NativeMenu::back() {
    if (page_ == Page::map) {
        map_.reset();
        page_ = Page::pause;
        selection_ = 5;
    } else if (page_ == Page::confirm) {
        page_ = pending_ == NativeMenuChange::restart ? Page::pause : Page::session;
        selection_ = pending_ == NativeMenuChange::suspend ? 1 : 2;
        pending_ = NativeMenuChange::none;
    } else if (page_ == Page::session) {
        page_ = parent_;
        selection_ = parent_ == Page::pause ? 1 : static_cast<std::size_t>(Row::session);
    } else if (page_ == Page::controller || page_ == Page::accessibility) {
        selection_ = static_cast<std::size_t>(page_ == Page::controller ? Row::controller : Row::accessibility);
        page_ = Page::display;
    } else if (page_ == Page::display && actions_.restart) {
        page_ = Page::pause;
        selection_ = 0;
    } else {
        close();
        return NativeMenuChange::closed;
    }
    return NativeMenuChange::none;
}

NativeMenuChange NativeMenu::confirm(NativeMenuChange action) {
    pending_ = action;
    page_ = Page::confirm;
    selection_ = 1; // Cancel is the default.
    return NativeMenuChange::none;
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
    if (cancel || accept || move != 0 || direction != 0) {
        notice_.clear();
    }
    if (page_ == Page::map) {
        if (cancel) { return back(); }
        if (move != 0) {
            stations_ = stations_ == StationView::all ? StationView::discovered : StationView::all;
        }
        if (direction < 0) {
            zoom_ = zoom_ == 1 ? 4 : zoom_ / 2;
        } else if (direction > 0 || accept) {
            zoom_ = zoom_ == 4 ? 1 : zoom_ * 2;
        }
        return NativeMenuChange::none;
    }
    if (cancel || (accept && selection_ == count() - 1)) {
        return back();
    }
    selection_ = static_cast<std::size_t>(cycle(static_cast<int>(selection_), static_cast<int>(count()), move));
    if (page_ == Page::confirm) {
        if (accept) {
            const auto action = pending_;
            back();
            return action;
        }
        return NativeMenuChange::none;
    }
    if (page_ == Page::pause) {
        if (accept && selection_ == 0) {
            page_ = Page::display;
        } else if (accept && selection_ == 1) {
            show_slots();
        } else if (accept && selection_ == 2) {
            return confirm(NativeMenuChange::restart);
        } else if (accept && selection_ == 3) {
            return NativeMenuChange::save_replay;
        } else if (accept && selection_ == 4) {
            return NativeMenuChange::watch_replay;
        } else if (accept && selection_ == 5) {
            return NativeMenuChange::map;
        }
        return NativeMenuChange::none;
    }
    if (page_ == Page::session) {
        if (selection_ == 0 && (accept || direction != 0)) {
            select_slot(cycle(static_cast<int>(slot_), suspend_slot_count, direction == 0 ? 1 : direction));
        } else if (accept && selection_ == 1 && actions_.suspend) {
            return actions_.occupied[slot_] ? confirm(NativeMenuChange::suspend) : NativeMenuChange::suspend;
        } else if (accept && selection_ == 2 && actions_.occupied[slot_]) {
            return actions_.suspend ? confirm(NativeMenuChange::resume) : NativeMenuChange::resume;
        }
        return NativeMenuChange::none;
    }
    if ((direction != 0 || accept) && adjust(direction == 0 ? 1 : direction, options)) {
        return NativeMenuChange::settings;
    }
    return NativeMenuChange::none;
}

std::size_t NativeMenu::count() const {
    if (page_ == Page::confirm) {
        return 2;
    }
    if (page_ == Page::pause) {
        return 7;
    }
    if (page_ == Page::session) {
        return 4;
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
    if (selection_ == layout_row) {
        set_stick_layout(controls, controls.layout == StickLayout::twin ? StickLayout::pilot : StickLayout::twin);
        return true;
    }
    if (selection_ == ground_row) {
        if (controls.layout != StickLayout::twin) {
            notice_ = "Select Twin stick first";
            return false;
        }
        controls.ground = static_cast<GroundControls>(
            cycle(static_cast<int>(controls.ground), static_cast<int>(ground_labels.size()), direction));
        return true;
    }
    if (selection_ < layout_row) {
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
        const int current = preset(options);
        const auto& selected = presets[cycle(std::max(current, 0), presets.size(), direction)];
        options.resolution = selected.resolution;
        options.motion = selected.motion;
        options.draw_distance = selected.distance;
        options.fog = selected.fog;
        options.combat_effects = selected.effects;
        options.lighting = selected.lighting;
        options.scenery = selected.scenery;
        options.terrain_filter = selected.filter;
        return true;
    }
    case Row::mix: {
        auto& audio = options.audio;
        const bool original = audio.effects == detail::full_output_volume && audio.music == detail::full_output_volume;
        const bool balanced = audio.effects == detail::full_output_volume && audio.music == balanced_music;
        audio.music = original || (!balanced && direction > 0) ? balanced_music : detail::full_output_volume;
        audio.effects = detail::full_output_volume;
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
        options.fog = static_cast<DistanceFog>(cycle(static_cast<int>(options.fog), fog_labels.size(), direction));
        return true;
    case Row::terrain_filter:
        options.terrain_filter = static_cast<TerrainFilter>(
            cycle(static_cast<int>(options.terrain_filter), filter_labels.size(), direction));
        return true;
    case Row::session:
        show_slots();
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
    for (int level = 0; level < 64; ++level) {
        frame.palette[level * 3] = level * level / 63;
        frame.palette[level * 3 + 1] = level;
        frame.palette[level * 3 + 2] = std::min(63, level + 6);
    }
    const auto rule = [&](int y) {
        std::fill_n(frame.pixels.begin() + y * image_width + 16, image_width - 32, std::uint8_t{116});
    };
    rule(63);
    rule(329);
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
    if (page_ == Page::map) {
        centered("Tactical map", 18);
        constexpr const char* labels[]{"You", "Objective", "Pickup", "Ground vehicle", "Helicopter"};
        for (int i = 0; i < 5; ++i) {
            text(labels[i], 188, 83 + i * 35, 122);
        }
        text("Cleared  " + map_->progress(), 172, 262, 138);
        text("Zoom  " + std::to_string(zoom_) + "x", 172, 295, 138);
        centered(stations_ == StationView::all ? "Up / Down   Stations   All" : "Up / Down   Stations   Seen", 333);
        centered("Left / Right zoom    B / Esc back", 365);
        for (auto& pixel : frame.pixels) {
            pixel >>= 2;
        }
        map_->draw(frame, zoom_, stations_);
        return frame;
    }
    const int selected = preset(options);
    std::vector<std::pair<std::string, std::string>> rows;
    if (page_ == Page::display) {
        const std::array<const char*, row_count> labels{
            "Graphics", "Audio mix", "Master volume", "Music volume", "Effects volume", "Fullscreen",
            "Scaling",        "Motion",        "Resolution",   "Draw distance",  "Distance fog",
            "Combat effects", "Lighting",      "Scenery",      "Terrain filter", "Controller",     "Accessibility",
            "Session",        "Back"};
        const std::array<std::string, row_count> values{
            {selected < 0 ? "Custom" : presets[selected].name, mix_name(options.audio),
             std::to_string(options.audio.master) + "%",
             std::to_string(options.audio.music) + "%", std::to_string(options.audio.effects) + "%",
             options.mode == WindowMode::borderless ? "On" : "Off",
             options.scaling == DisplayScaling::aspect ? "Aspect" : "Stretch",
             options.motion == MotionMode::smooth ? "Smooth" : "Original",
             resolutions[static_cast<int>(options.resolution)],
             distances[static_cast<int>(options.draw_distance)],
             fog_labels.at(static_cast<std::size_t>(options.fog)),
             options.combat_effects == CombatEffectQuality::original ? "Original"
             : options.combat_effects == CombatEffectQuality::low    ? "Low"
                                                                     : "High",
             options.lighting == LightingQuality::off   ? "Off"
             : options.lighting == LightingQuality::low ? "Low"
                                                        : "High",
             options.scenery == SceneryQuality::original ? "Original"
             : options.scenery == SceneryQuality::low    ? "Low"
                                                         : "High",
             filter_labels.at(static_cast<std::size_t>(options.terrain_filter)), "", "", "", ""}};
        for (std::size_t index = 0; index < labels.size(); ++index) {
            rows.emplace_back(labels[index], values[index]);
        }
    } else if (page_ == Page::pause) {
        rows = {{"Settings", ""}, {"Save slots", ""}, {"Restart mission", ""},
                {"Save replay", "Last clip"}, {"Watch replay", ""},
                {"Tactical map", ""}, {"Return to game", ""}};
    } else if (page_ == Page::confirm) {
        rows = {{pending_ == NativeMenuChange::restart ? "Restart mission" :
                 pending_ == NativeMenuChange::suspend ? "Overwrite save" : "Replace current mission", ""},
                {"Cancel", ""}};
    } else if (page_ == Page::session) {
        rows = {{"Slot", std::to_string(slot_ + 1) + (actions_.occupied[slot_] ? "  Saved" : "  Empty")},
                {"Suspend and quit", actions_.suspend ? "" : "Unavailable"},
                {"Load mission", actions_.occupied[slot_] ? "" : "Unavailable"},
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
                {"Invert right X", controls.invert_right_x ? "On" : "Off"},
                {"Stick layout", controls.layout == StickLayout::twin ? "Twin stick" : "Pilot"},
                {"Ground", controls.layout == StickLayout::twin
                               ? ground_labels.at(static_cast<std::size_t>(controls.ground)) : "Pilot"}};
        for (std::size_t action = 0; action < controls.bindings.size(); ++action) {
            rows.emplace_back(pad_action_names[action], pad_control_name(controls.bindings[action]));
        }
        rows.emplace_back("Reset controls", "");
        rows.emplace_back("Back", "");
    }
    centered(page_ == Page::display         ? "Native Options"
             : page_ == Page::pause         ? "Mission paused"
             : page_ == Page::confirm       ? "Are you sure?"
             : page_ == Page::controller    ? "Controller"
             : page_ == Page::accessibility ? "Accessibility"
                                            : "Save slots",
             30);
    constexpr int first_row = 80, left = 24, right = 296;
    const int text_height = 19 * options.presentation.text_scale / full_presentation_intensity;
    const int row_height = text_height + 4;
    const int available_height = notice_.empty() ? 230 : 216;
    const auto visible_rows = static_cast<std::size_t>(available_height / row_height);
    const auto first = selection_ >= visible_rows ? selection_ - visible_rows + 1 : 0;
    if (first != 0) {
        text("^", right - 8, 30);
    }
    if (first + visible_rows < rows.size()) {
        text("v", right - 8, 300);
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
    if (page_ == Page::session && !caption_.empty() && notice_.empty()) {
        centered(caption_, 299);
    }
    if (!notice_.empty()) {
        centered(notice_, 297);
    }
    centered("Arrows / D-pad    Enter / A", 335);
    centered("Esc / B back    Alt+N close", std::max(360, 335 + text_height + 5));
    for (auto& pixel : frame.pixels) {
        pixel >>= 2;
    }
    if (page_ == Page::session && !preview_.pixels.empty()) {
        thumbnail(frame, preview_, first_row + static_cast<int>(rows.size()) * row_height + 5);
    }
    return frame;
}

}
