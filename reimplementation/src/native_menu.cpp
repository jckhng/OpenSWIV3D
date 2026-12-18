#include "native_menu.hpp"
#include "alpha.hpp"
#include "combat_math.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>

namespace swiv3d::host {
namespace {
constexpr std::array medal_names{"Bronze", "Silver", "Gold"};

std::string completion_time(unsigned ticks) {
    const unsigned seconds = ticks / mission_tick_rate;
    return std::to_string(seconds / 60) + (seconds % 60 < 10 ? ":0" : ":") + std::to_string(seconds % 60);
}

constexpr int volume_step = 10;
constexpr int presentation_step = 25;
constexpr std::size_t accessibility_row_count = 6;
constexpr int deadzone_step = maximum_stick / 20;
constexpr std::size_t first_inversion_row = 2;
constexpr std::array inversion_flags{&ControllerOptions::invert_x, &ControllerOptions::invert_y,
                                     &ControllerOptions::invert_right_x, &ControllerOptions::invert_right_y};
constexpr std::size_t layout_row = first_inversion_row + inversion_flags.size();
constexpr std::size_t ground_row = layout_row + 1, helicopter_row = ground_row + 1;
constexpr std::size_t controller_setting_count = helicopter_row + 1;
constexpr std::array gameplay_labels{"Classic", "Modern", "Arcade"};
constexpr std::array replay_labels{"Last clip", "Mission", "Auto full"};
constexpr std::array ground_labels{"Classic", "Drive", "Drive + aim", "Vehicle", "Camera"};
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
    {"Handheld", RenderResolution::r640x480, MotionMode::smooth}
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

void backdrop(MissionFrame& target, const MissionFrame& scene) {
    if (scene.pixels.size() != image_width * image_height) { return; }
    // The first 64 indices hold the UI. Grade the scene in three muted colour ramps.
    constexpr int levels = 64;
    for (int i = 0; i < levels; ++i) {
        const auto tint = [&](int ramp, int r, int g, int b) {
            const auto index = (ramp * levels + i) * 3;
            target.palette[index] = r * i / levels;
            target.palette[index + 1] = 3 + g * i / levels;
            target.palette[index + 2] = 6 + b * i / levels;
        };
        tint(1, 23, 39, 49);
        tint(2, 21, 40, 33);
        tint(3, 42, 34, 25);
    }
    std::array<unsigned, 256> shades{};
    for (unsigned i = 0; i < shades.size(); ++i) {
        const int r = scene.palette[i * 3], g = scene.palette[i * 3 + 1], b = scene.palette[i * 3 + 2];
        const auto ramp = r > b + 4 && r > g ? 3 : g > b + 3 ? 2 : 1;
        shades[i] = ramp * levels + std::min(levels - 1, (r * 2 + g * 3 + b) / 6);
    }
    for (unsigned y = 0; y < image_height; ++y) {
        for (unsigned x = 0; x < image_width; ++x) {
            const auto i = y * image_width + x;
            if (target.pixels[i] != 6) { continue; }
            auto shade = shades[scene.pixels[i]];
            const bool panel = x >= 16 && x < image_width - 16 && y > 63 && y < 329;
            if (panel) { shade -= (shade % levels) / 3; }
            target.pixels[i] = static_cast<std::uint8_t>(shade);
        }
    }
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

std::size_t language_row(const SessionActions& actions, const NativeOptions& options) {
    for (std::size_t index = 0; index < actions.languages.size(); ++index) {
        if (actions.languages[index].id == options.game_language) { return index + 1; }
    }
    return 0;
}

int cycle(int value, int count, int direction) {
    return (value + count + direction) % count;
}
}

void NativeMenu::open(SessionActions actions) {
    map_.reset();
    actions_ = std::move(actions);
    parents_.clear();
    sound_ = 0;
    choice_ = 0;
    slot_ = 0;
    preview_requested_ = false;
    pending_ = NativeMenuChange::none;
    preview_ = {};
    active_ = true;
    notice_.clear();
    layout_ = {};
    page_ = actions_.defeat ? Page::defeat : actions_.home ? Page::home : actions_.restart ? Page::pause : Page::display;
    selection_ = 0;
    block_buttons_ = true;
    previous_.fill(false);
}

void NativeMenu::refresh_home(SessionActions actions) {
    // A new edition may have different translations and fonts for the same language.
    language_.reset();
    font_.clear();
    // Keep the cursor, navigation stack and held keys across a pilot reload.
    actions_ = std::move(actions);
    slot_ = 0;
    preview_requested_ = false;
    preview_ = {};
    caption_.clear();
}

void NativeMenu::select_slot(std::size_t slot) {
    slot_ = slot;
    caption_.clear();
    preview_ = {};
    preview_requested_ = actions_.occupied[slot_];
}

void NativeMenu::show_slots(NativeMenuChange initial) {
    enter(Page::session);
    if (initial == NativeMenuChange::resume) {
        selection_ = actions_.home ? 1 : 2;
    } else if (initial == NativeMenuChange::suspend && !actions_.home) {
        selection_ = 3;
    }
    select_slot(slot_);
}

void NativeMenu::preview(std::string caption, MissionFrame frame) {
    caption_ = std::move(caption);
    preview_ = std::move(frame);
}

void NativeMenu::show_map(TacticalMap map) {
    map_ = std::move(map);
    enter(Page::map);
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
    devices.turret.reset = false;
    devices.joystick_buttons.fill(false);
    devices.mouse_buttons.fill(false);
}

void NativeMenu::enter(Page page) {
    layout_ = {};
    parents_.emplace_back(page_, selection_);
    page_ = page;
    selection_ = 0;
}

void NativeMenu::error(const std::string& message, const std::string& fallback) {
    std::cerr << message << '\n';
    notice(!language_.value_or(0) || strings_.contains(message) ? message : fallback);
}

void NativeMenu::saved() {
    actions_.occupied.at(slot_) = true;
    select_slot(slot_);
    notice("Mission saved");
}

NativeMenuChange NativeMenu::back() {
    layout_ = {};
    if (page_ == Page::map) { map_.reset(); }
    if (page_ == Page::session) { preview_requested_ = false; }
    pending_ = NativeMenuChange::none;
    if (!parents_.empty()) {
        page_ = parents_.back().first;
        selection_ = parents_.back().second;
        parents_.pop_back();
        return NativeMenuChange::none;
    }
    if (page_ == Page::home) { return confirm(NativeMenuChange::quit); }
    close();
    return NativeMenuChange::closed;
}

std::size_t NativeMenu::mode_count() const {
    // Only the main menu can change pilot directories.
    return actions_.home ? gameplay_labels.size() : static_cast<std::size_t>(GameplayMode::arcade);
}

bool NativeMenu::show_mode(GameplayMode mode) const {
    return actions_.home || mode != GameplayMode::arcade;
}

NativeMenuChange NativeMenu::change_mode(int direction, NativeOptions& options) {
    if (page_ != Page::mode && !direction) {
        enter(Page::mode);
        selection_ = static_cast<std::size_t>(options.gameplay);
        return NativeMenuChange::none;
    }
    const auto next = page_ == Page::mode ? static_cast<GameplayMode>(selection_) :
        static_cast<GameplayMode>(cycle(static_cast<int>(options.gameplay), static_cast<int>(mode_count()), direction));
    if (next == options.gameplay) { return back(); }
    const bool reload_pilots = next == GameplayMode::arcade || options.gameplay == GameplayMode::arcade;
    if (page_ == Page::mode) { back(); }
    set_gameplay(options, next);
    return reload_pilots ? NativeMenuChange::switch_campaign : NativeMenuChange::settings;
}

NativeMenuChange NativeMenu::confirm(NativeMenuChange action) {
    pending_ = action;
    enter(Page::confirm);
    selection_ = 1; // Cancel is the default.
    return NativeMenuChange::none;
}

namespace {
constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890";
constexpr int key_columns = 9, key_width = 30, key_left = 25, key_rows = 4;
constexpr int letter_scan[] = {
    0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
    0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c,
    2,3,4,5,6,7,8,9,10,11
};
static_assert(std::size(letter_scan) == sizeof(alphabet) - 1);
}

NativeMenuChange NativeMenu::edit_name(const KeyboardState& taps, int direction, bool accept) {
    const auto append = [&](char letter) {
        notice_.clear();
        if (name_.size() < pilot_name_limit) { name_ += letter; }
        else { notice("Name full"); }
    };
    if (direction) { column_ = cycle(static_cast<int>(column_), key_columns, direction); }
    for (std::size_t i = 0; i < std::size(letter_scan); ++i) {
        if (taps[letter_scan[i]]) { append(alphabet[i]); }
    }
    if (taps[0x0e] || (accept && selection_ == key_rows + 2)) {
        if (!name_.empty()) { name_.pop_back(); notice_.clear(); }
    } else if (taps[0x39] || (accept && selection_ == key_rows + 1)) {
        append(' ');
    } else if (accept && selection_ == 0) {
        if (name_.find_first_not_of(' ') == std::string::npos) { notice("Enter a pilot name"); }
        else { return original_name_.empty() ? NativeMenuChange::new_campaign : NativeMenuChange::rename_pilot; }
    } else if (accept && selection_ <= key_rows) {
        append(alphabet[(selection_ - 1) * key_columns + column_]);
    }
    return NativeMenuChange::none;
}

NativeMenuChange NativeMenu::update(const KeyboardState& keys, NativeOptions& options, MenuPointer pointer) {
    const auto pressed = [&](unsigned scan) { return keys[scan] && !previous_[scan]; };
    if (!active_) {
        previous_ = keys;
        return NativeMenuChange::none;
    }
    validate_native_options(options);
    bool click = false;
    if (layout_.height && pointer.y >= layout_.top && pointer.x >= 16 && pointer.x < 304) {
        const auto row = layout_.first + (pointer.y - layout_.top) / layout_.height;
        if (row < layout_.end) {
            selection_ = row;
            click = pointer.click;
            if (page_ == Page::name && row > 0 && row <= key_rows) {
                column_ = std::clamp((pointer.x - key_left) / key_width, 0, key_columns - 1);
            }
        }
    }
    KeyboardState taps{};
    if (page_ == Page::name) {
        for (unsigned scan = 0; scan < keys.size(); ++scan) { taps[scan] = pressed(scan); }
    }
    const bool cancel = pressed(0x01) || pointer.back;
    const int move = pressed(0xc8) || pointer.wheel > 0 ? -1 : pressed(0xd0) || pointer.wheel < 0 ? 1 : 0;
    const int direction = pressed(0xcb) ? -1 : pressed(0xcd) ? 1 : 0;
    const bool accept = !move && !direction && (pressed(0x1c) || pressed(0x9c) || click);
    previous_ = keys;
    if (cancel || accept || move != 0 || direction != 0) {
        sound_ = cancel || accept ? menu_action_sound : move ? menu_move_sound : menu_slider_sound;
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
    if (cancel) { return back(); }
    const auto rows = count(options.gameplay);
    if (move) {
        selection_ = static_cast<std::size_t>(cycle(static_cast<int>(selection_), static_cast<int>(rows), move));
        return NativeMenuChange::none;
    }
    if (accept && page_ != Page::pause && page_ != Page::home && selection_ == rows - 1) {
        return back();
    }
    if (page_ == Page::confirm) {
        if (accept) {
            const auto action = pending_;
            back();
            return action;
        }
        return NativeMenuChange::none;
    }
    using Change = NativeMenuChange;
    if (page_ == Page::defeat) {
        if (!accept) { return Change::none; }
        if (actions_.retry && selection_ == 0) { return Change::retry; }
        return selection_ == rows - 3 ? Change::restart : Change::home;
    }
    if (page_ == Page::name) { return edit_name(taps, direction, accept); }
    if (page_ == Page::roster && accept) {
        const auto& pilot = actions_.roster.at(selection_);
        choice_ = pilot.id;
        original_name_ = pilot.label;
        enter(Page::pilot);
        return Change::none;
    }
    if (page_ == Page::pilot && accept) {
        if (selection_ == 1) { return confirm(Change::delete_pilot); }
        name_ = original_name_;
        column_ = 0;
        enter(Page::name);
        return Change::none;
    }
    if (page_ == Page::mode) {
        if (selection_ == mode_count()) { return Change::none; }
        if (direction) {
            selection_ = static_cast<std::size_t>(cycle(static_cast<int>(selection_), static_cast<int>(mode_count()), direction));
        }
        return accept ? change_mode(0, options) : Change::none;
    }
    if (page_ == Page::home) {
        if (selection_ == 3 && (direction || accept)) { return change_mode(direction, options); }
        if (selection_ == 4 && (direction || accept)) {
            if (actions_.alternate.empty()) {
                if (actions_.setup && accept) { return Change::setup; }
                notice("No second campaign configured");
                return Change::none;
            }
            return Change::edition;
        }
        if (!accept) { return Change::none; }
        switch (selection_) {
        case 0: enter(Page::pilots); break;
        case 1:
            name_.clear();
            original_name_.clear();
            column_ = 0;
            enter(Page::name);
            break;
        case 2: enter(Page::practice); break;
        case 5: return Change::pilots;
        case 6: enter(Page::settings); break;
        case 7: enter(Page::library); break;
        case 8: enter(Page::roster); break;
        case 9: show_slots(); break;
        case 10:
            if (actions_.setup) { return Change::setup; }
            enter(Page::records);
            break;
        case 11:
            if (!actions_.setup) { return confirm(Change::quit); }
            enter(Page::records);
            break;
        case 12: return confirm(Change::quit);
        }
        return Change::none;
    }
    if (page_ == Page::records) {
        if (accept) {
            choice_ = std::next(actions_.records.begin(), selection_)->first;
            enter(Page::record);
        }
        return Change::none;
    }
    if (page_ == Page::record) { return accept ? Change::repeat_mission : Change::none; }
    if (page_ == Page::practice || page_ == Page::pilots || page_ == Page::library) {
        if (!accept) { return Change::none; }
        if (page_ == Page::pilots && selection_ == actions_.pilots.size()) {
            show_slots();
            return Change::none;
        }
        const auto& choices = page_ == Page::practice ? actions_.vehicles :
                              page_ == Page::library ? actions_.recordings : actions_.pilots;
        choice_ = choices.at(selection_).id;
        return page_ == Page::practice ? Change::practice :
               page_ == Page::library ? Change::replay_file : Change::continue_campaign;
    }
    if (page_ == Page::settings && selection_ == rows - 2 && (accept || direction)) {
        const auto row = cycle(static_cast<int>(language_row(actions_, options)),
                               static_cast<int>(actions_.languages.size()) + 1, direction ? direction : 1);
        if (row == 0) { options.game_language.reset(); }
        else { options.game_language = actions_.languages.at(row - 1).id; }
        return Change::settings;
    }
    if (page_ == Page::pause || page_ == Page::settings) {
        if (!accept) { return Change::none; }
        constexpr std::array categories{Page::controller, Page::graphics, Page::audio, Page::gameplay, Page::accessibility};
        if (page_ == Page::settings) {
            enter(categories.at(selection_));
            return Change::none;
        }
        switch (selection_) {
        case 0: return back();
        case 1: return confirm(Change::restart);
        case 2: return Change::map;
        case 3:
            if (actions_.practice) { notice("Saving disabled in practice"); }
            else { show_slots(); }
            break;
        case 9: enter(Page::replays); break;
        case 10: return confirm(Change::home);
        case 11: return confirm(Change::quit);
        default: enter(categories.at(selection_ - 4)); break;
        }
        return Change::none;
    }
    if (direction && page_ == Page::display) {
        const auto row = display_row(selection_);
        if (row == Row::controller || row == Row::gameplay || row == Row::accessibility || row == Row::session) {
            return Change::none;
        }
    }
    if (direction && (selection_ == rows - 1 ||
                      (page_ == Page::controller && selection_ == controller_reset_row) ||
                      (page_ == Page::accessibility && selection_ == accessibility_row_count - 2))) {
        return Change::none;
    }
    if (page_ == Page::replays) {
        if (direction != 0) {
            options.replay_length = static_cast<ReplayLength>(
                cycle(static_cast<int>(options.replay_length), replay_labels.size(), direction));
            return Change::settings;
        }
        if (accept) { return selection_ == 0 ? Change::save_replay : Change::watch_replay; }
        return Change::none;
    }
    if (page_ == Page::session) {
        if (selection_ == 0 && (accept || direction != 0)) {
            const int count = suspend_slot_count + (options.gameplay == GameplayMode::arcade ? 1 : 0);
            select_slot(cycle(static_cast<int>(slot_), count, direction == 0 ? 1 : direction));
        } else if (actions_.home) {
            if (accept && selection_ == 1 && actions_.occupied[slot_]) { return Change::resume; }
        } else if (accept && (selection_ == 1 || selection_ == 3) && actions_.suspend && slot_ != checkpoint_slot) {
            const auto action = selection_ == 1 ? Change::save : Change::suspend;
            return actions_.occupied[slot_] ? confirm(action) : action;
        } else if (accept && selection_ == 2 && actions_.occupied[slot_]) {
            return actions_.suspend ? confirm(NativeMenuChange::resume) : NativeMenuChange::resume;
        }
        return NativeMenuChange::none;
    }
    if (page_ == Page::gameplay && (direction || accept)) {
        const std::size_t first_assist = show_mode(options.gameplay) ? 1 : 0;
        if (selection_ < first_assist) { return change_mode(direction, options); }
        if (options.gameplay == GameplayMode::classic) { options.gameplay = GameplayMode::modern; }
        auto& hud = options.presentation;
        std::array<bool*, 3> flags{&hud.repair_guide, &hud.pickup_markers, &hud.objective_guide};
        auto& flag = *flags.at(selection_ - first_assist);
        flag = !flag;
        return NativeMenuChange::settings;
    }
    if ((direction != 0 || accept) && adjust(direction == 0 ? 1 : direction, options)) {
        return NativeMenuChange::settings;
    }
    return NativeMenuChange::none;
}

std::size_t NativeMenu::count(GameplayMode mode) const {
    if (page_ == Page::confirm) {
        return 2;
    }
    if (page_ == Page::pause) { return 12; }
    if (page_ == Page::home) { return actions_.setup ? 13 : 12; }
    if (page_ == Page::records) { return actions_.records.size() + 1; }
    if (page_ == Page::record) { return 2; }
    if (page_ == Page::roster) { return actions_.roster.size() + 1; }
    if (page_ == Page::pilot) { return 3; }
    if (page_ == Page::name) { return key_rows + 4; }
    if (page_ == Page::defeat) { return actions_.retry ? 4 : 3; }
    if (page_ == Page::mode) { return mode_count() + 1; }
    if (page_ == Page::settings) { return 7; }
    if (page_ == Page::practice) { return actions_.vehicles.size() + 1; }
    if (page_ == Page::pilots) { return actions_.pilots.size() + 2; }
    if (page_ == Page::library) { return actions_.recordings.size() + 1; }
    if (page_ == Page::graphics) { return 12; }
    if (page_ == Page::audio) { return 5; }
    if (page_ == Page::session) { return actions_.home ? 3 : 5; }
    if (page_ == Page::replays) { return 3; }
    if (page_ == Page::gameplay) { return show_mode(mode) ? 5 : 4; }
    return page_ == Page::display      ? row_count
           : page_ == Page::controller ? controller_row_count
                                       : accessibility_row_count;
}

bool NativeMenu::adjust_controller(int direction, NativeOptions& options) {
    auto& controls = options.controller;
    if (selection_ < first_inversion_row) {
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
    if (selection_ == helicopter_row) {
        if (options.gameplay == GameplayMode::classic || controls.layout != StickLayout::twin) {
            notice_ = options.gameplay == GameplayMode::classic ? "Select Modern or Arcade" : "Select Twin stick first";
            return false;
        }
        controls.helicopter = controls.helicopter == HelicopterControls::standard
                                  ? HelicopterControls::camera : HelicopterControls::standard;
        return true;
    }
    if (selection_ == ground_row) {
        if (controls.layout != StickLayout::twin) {
            notice_ = "Select Twin stick first";
            return false;
        }
        const bool classic = options.gameplay == GameplayMode::classic;
        const auto current = classic ? ground_controls(options) : controls.ground;
        const auto limit = classic ? GroundControls::vehicle : GroundControls::camera;
        controls.ground = static_cast<GroundControls>(cycle(static_cast<int>(current), static_cast<int>(limit), direction));
        return true;
    }
    if (selection_ < layout_row) {
        auto& value = controls.*inversion_flags[selection_ - first_inversion_row];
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
        settings.hud_scale = settings.text_scale = full_presentation_intensity;
        settings.camera_motion = settings.flashes = full_presentation_intensity;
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

NativeMenu::Row NativeMenu::display_row(std::size_t index) const {
    if (page_ == Page::audio) {
        constexpr std::array rows{Row::mix, Row::master, Row::music, Row::effects, Row::back};
        return rows.at(index);
    }
    if (page_ == Page::graphics) {
        constexpr std::array rows{Row::preset, Row::fullscreen, Row::scaling, Row::motion, Row::resolution,
                                  Row::distance, Row::fog, Row::combat_effects, Row::lighting, Row::scenery,
                                  Row::terrain_filter, Row::back};
        return rows.at(index);
    }
    return static_cast<Row>(index);
}

bool NativeMenu::adjust(int direction, NativeOptions& options) {
    if (page_ == Page::accessibility) {
        return adjust_accessibility(direction, options);
    }
    if (page_ == Page::controller) {
        return adjust_controller(direction, options);
    }
    switch (display_row(selection_)) {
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
    case Row::gameplay:
        enter(Page::gameplay);
        return false;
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
        enter(Page::accessibility);
        return false;
    case Row::controller:
        enter(Page::controller);
        return false;
    default:
        return false;
    }
}

MissionFrame NativeMenu::render(const Archive& globals, const NativeOptions& options, const MissionFrame* background) {
    validate_native_options(options);
    const auto language = options.game_language.value_or(actions_.pilot_language);
    if (language_ != language) {
        strings_.select(language, &globals);
        language_ = language;
    }
    const auto tr = [&](const std::string& key) { return strings_.label(key); };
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
    constexpr int accent = 20;
    frame.palette[accent * 3] = 63;
    frame.palette[accent * 3 + 1] = 44;
    frame.palette[accent * 3 + 2] = 11;
    const auto rule = [&](int y) {
        std::fill_n(frame.pixels.begin() + y * image_width + 16, image_width - 32, std::uint8_t{116});
    };
    rule(63);
    rule(329);
    const auto width = [&](const std::string& text) {
        int result = 0;
        for (unsigned char character : text) {
            result += detail::combat_math::word(widths_, strings_.glyph(character) * 4);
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
            const auto glyph = strings_.glyph(character);
            presenter.draw(font_, x, y, glyph);
            x += detail::combat_math::word(widths_, glyph * 4);
        }
    };
    const auto centered_value = [&](const std::string& value, int y) {
        constexpr int available = image_width - 16;
        const int extent = width(value) * text_scale(value, available) / full_presentation_intensity;
        text(value, (static_cast<int>(image_width) - extent) / 2, y, available);
    };
    const auto centered = [&](const std::string& key, int y) { centered_value(tr(key), y); };
    if (page_ == Page::map) {
        centered("Tactical map", 18);
        constexpr const char* labels[]{"You", "Objective", "Pickup", "Ground vehicle", "Helicopter"};
        for (int i = 0; i < 5; ++i) {
            text(tr(labels[i]), 188, 83 + i * 35, 122);
        }
        text(tr("Cleared") + "  " + map_->progress(), 172, 262, 138);
        text(tr("Zoom") + "  " + std::to_string(zoom_) + "x", 172, 295, 138);
        centered(stations_ == StationView::all ? "Up / Down   Stations   All" : "Up / Down   Stations   Seen", 333);
        centered("Left / Right zoom    B / Esc back", 365);
        for (auto& pixel : frame.pixels) {
            pixel >>= 2;
        }
        map_->draw(frame, zoom_, stations_);
        return frame;
    }
    const auto award = [](const MissionRecord& best) {
        return best.ticks ? medal_names.at(static_cast<unsigned>(best.medal)) : "Completed";
    };
    const auto mission_title = [&](unsigned level) {
        return tr("Mission") + " " + std::to_string(level + 1) + " / " + actions_.levels.at(level);
    };
    const int selected = preset(options);
    std::vector<std::pair<std::string, std::string>> rows;
    if (page_ == Page::display || page_ == Page::graphics || page_ == Page::audio) {
        const std::array<const char*, row_count> labels{
            page_ == Page::graphics ? "Preset" : "Graphics", "Gameplay", "Audio mix", "Master volume", "Music volume", "Effects volume", "Fullscreen",
            "Scaling",        "Motion",        "Resolution",   "Draw distance",  "Distance fog",
            "Combat effects", "Lighting",      "Scenery",      "Terrain filter", "Controller",     "Accessibility",
            "Session",        "Back"};
        const std::array<std::string, row_count> values{
            {selected < 0 ? "Custom" : presets[selected].name,
             gameplay_labels.at(static_cast<std::size_t>(options.gameplay)), mix_name(options.audio),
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
        for (std::size_t index = 0; index < count(options.gameplay); ++index) {
            const auto row = static_cast<std::size_t>(display_row(index));
            rows.emplace_back(labels[row], values[row]);
        }
    } else if (page_ == Page::mode) {
        for (std::size_t i = 0; i < mode_count(); ++i) {
            rows.emplace_back(gameplay_labels[i], i == static_cast<std::size_t>(options.gameplay) ? "Current" : "");
        }
        rows.emplace_back("Back", "");
        constexpr std::array descriptions{"DOS rules and controls", "Camera controls and HUD aids", "Aim assist, retries, own pilots"};
        if (selection_ < mode_count()) { centered(descriptions[selection_], 257); }
    } else if (page_ == Page::gameplay) {
        const auto& hud = options.presentation;
        rows = {{"Repair guide", hud.repair_guide ? "On" : "Off"},
                {"Pickup markers", hud.pickup_markers ? "On" : "Off"},
                {"Objective guide", hud.objective_guide ? "On" : "Off"}, {"Back", ""}};
        if (show_mode(options.gameplay)) {
            rows.emplace(rows.begin(), "Game mode", gameplay_labels.at(static_cast<std::size_t>(options.gameplay)));
        }
        const bool arcade = options.gameplay == GameplayMode::arcade;
        if (actions_.home) {
            centered(arcade ? "Arcade has separate pilots" : "Classic and Modern share pilots", 257);
        } else {
            centered(arcade ? "Switch modes at main menu" : "Choose Arcade at main menu", 257);
        }
    } else if (page_ == Page::pause || page_ == Page::settings) {
        if (page_ == Page::pause) {
            rows = {{"Resume", ""}, {"Restart mission", ""}, {"Tactical map", ""},
                    {"Save / Load", actions_.practice ? "Practice" : ""}};
        }
        for (const auto* category : {"Controls", "Graphics", "Audio", "Gameplay", "Accessibility"}) {
            rows.emplace_back(category, "");
        }
        if (page_ == Page::pause) {
            rows.emplace_back("Replays", "");
            rows.emplace_back("Main menu", "");
            rows.emplace_back("Quit game", "");
        } else {
            const auto row = language_row(actions_, options);
            rows.emplace_back("Game language", row ? (language < menu_language_count ? tr("English") : actions_.languages[row - 1].label) : "Pilot default");
            rows.emplace_back("Back", "");
            if (selection_ == rows.size() - 2 && notice_.empty() && options.presentation.text_scale == full_presentation_intensity) {
                centered("Next campaign or practice", 283);
            }
        }
    } else if (page_ == Page::home) {
        rows = {{"Continue", ""}, {"New campaign", ""}, {"Practice", ""},
                {"Game mode", gameplay_labels.at(static_cast<std::size_t>(options.gameplay))},
                {"Campaign", actions_.campaign}, {"Original DOS menu", ""}, {"Settings", ""},
                {"Replays", ""}, {"Manage pilots", ""}, {"Load save slot", ""}};
        if (actions_.setup) { rows.emplace_back("Game folders", ""); }
        rows.emplace_back("Mission records", "");
        rows.emplace_back("Quit game", "");
    } else if (page_ == Page::records) {
        for (const auto& [level, best] : actions_.records) {
            rows.emplace_back(mission_title(level), award(best));
        }
        if (actions_.records.empty()) { centered("Complete a mission to unlock replay", 190); }
        rows.emplace_back("Back", "");
    } else if (page_ == Page::record) {
        const auto& best = actions_.records.at(choice_);
        rows = {{"Replay mission", award(best)}, {"Back", ""}};
        if (best.ticks) {
            rows.emplace_back("Best score", std::to_string(best.score));
            rows.emplace_back("Best time", completion_time(best.ticks));
            rows.emplace_back("Destruction", std::to_string(best.destruction) + "%");
            rows.emplace_back("Enemies eliminated", std::to_string(best.enemies));
            rows.emplace_back("Secrets found", std::to_string(best.secrets) + "/" + std::to_string(best.available));
            rows.emplace_back("Longest chain", std::to_string(best.chain));
        }
    } else if (page_ == Page::defeat) {
        if (actions_.retry) { rows.emplace_back("Retry checkpoint", ""); }
        rows.emplace_back("Restart mission", "");
        rows.emplace_back("Main menu", "");
        rows.emplace_back("View results", "");
    } else if (page_ == Page::roster) {
        for (const auto& pilot : actions_.roster) { rows.emplace_back(pilot.label, pilot.detail); }
        rows.emplace_back("Back", "");
        if (actions_.roster.empty()) { centered("Use New campaign to add a pilot", 180); }
    } else if (page_ == Page::pilot) {
        rows = {{"Rename", ""}, {"Delete pilot", ""}, {"Back", ""}};
        centered("Save slots are separate", 245);
    } else if (page_ == Page::name) {
        rows.emplace_back(original_name_.empty() ? "Start" : "Save", name_ + "_");
        for (int i = 0; i < key_rows; ++i) { rows.emplace_back("", ""); }
        rows.emplace_back("Space", "");
        rows.emplace_back("Backspace", "X");
        rows.emplace_back("Cancel", "B");
    } else if (page_ == Page::practice || page_ == Page::pilots || page_ == Page::library) {
        const auto& choices = page_ == Page::practice ? actions_.vehicles :
                              page_ == Page::library ? actions_.recordings : actions_.pilots;
        for (const auto& option : choices) { rows.emplace_back(option.label, option.detail); }
        if (page_ == Page::pilots) { rows.emplace_back("Load save slot", ""); }
        else if (choices.empty()) { centered("Nothing available", 190); }
        rows.emplace_back("Back", "");
    } else if (page_ == Page::replays) {
        const auto length = replay_labels.at(static_cast<std::size_t>(options.replay_length));
        rows = {{"Save replay", length}, {"Watch replay", length}, {"Back", ""}};
    } else if (page_ == Page::confirm) {
        if (actions_.restart && (pending_ == NativeMenuChange::home || pending_ == NativeMenuChange::quit ||
                                 pending_ == NativeMenuChange::restart)) {
            centered("Unsaved progress will be lost", 210);
        }
        rows = {{pending_ == NativeMenuChange::delete_pilot ? tr("Delete") + " " + original_name_ + "?" :
                 pending_ == NativeMenuChange::home ? "Return to main menu" :
                 pending_ == NativeMenuChange::quit ? "Quit game" :
                 pending_ == NativeMenuChange::restart ? "Restart mission" :
                 pending_ == NativeMenuChange::suspend || pending_ == NativeMenuChange::save ? "Overwrite save" : "Replace current mission", ""},
                {"Cancel", ""}};
    } else if (page_ == Page::session) {
        const auto label = slot_ == checkpoint_slot ? "Retry" : std::to_string(slot_ + 1);
        const auto can_save = actions_.suspend && slot_ != checkpoint_slot;
        rows.emplace_back("Slot", tr(label) + "  " + tr(actions_.occupied[slot_] ? "Saved" : "Empty"));
        if (!actions_.home) { rows.emplace_back("Save mission", can_save ? "" : "Unavailable"); }
        rows.emplace_back("Load mission", actions_.occupied[slot_] ? "" : "Unavailable");
        if (!actions_.home) { rows.emplace_back("Suspend and quit", can_save ? "" : "Unavailable"); }
        rows.emplace_back("Back", "");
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
                {"Invert look Y", controls.invert_right_y ? "On" : "Off"},
                {"Stick layout", controls.layout == StickLayout::twin ? "Twin stick" : "Pilot"},
                {"Ground", controls.layout == StickLayout::twin
                               ? ground_labels.at(static_cast<std::size_t>(ground_controls(options))) : "Pilot"},
                {"Heli + hover", helicopter_controls(options) == HelicopterControls::camera ? "Camera" : "Standard"}};
        for (std::size_t action = 0; action < controls.bindings.size(); ++action) {
            rows.emplace_back(pad_action_names[action], pad_control_name(controls.bindings[action]));
        }
        rows.emplace_back("Reset controls", "");
        rows.emplace_back("Back", "");
    }
    if (page_ == Page::record) {
        centered_value(mission_title(choice_), 30);
    } else if (page_ == Page::pilot) {
        centered_value(original_name_, 30);
    } else {
        centered(page_ == Page::home            ? "OpenSWIV3D"
             : page_ == Page::roster        ? "Manage pilots"
             : page_ == Page::name          ? "Pilot name"
             : page_ == Page::defeat        ? "Mission failed"
             : page_ == Page::pilots        ? "Continue"
             : page_ == Page::records       ? "Mission records"
             : page_ == Page::practice      ? "Vehicle practice"
             : page_ == Page::graphics      ? "Graphics"
             : page_ == Page::audio         ? "Audio"
             : page_ == Page::settings      ? "Settings"
             : page_ == Page::replays || page_ == Page::library ? "Replays"
             : page_ == Page::display         ? "Native Options"
             : page_ == Page::gameplay      ? (show_mode(options.gameplay) ? "Gameplay" : "Arcade gameplay")
             : page_ == Page::mode          ? "Game mode"
             : page_ == Page::pause         ? "Mission paused"
             : page_ == Page::confirm       ? "Are you sure?"
             : page_ == Page::controller    ? "Controls"
             : page_ == Page::accessibility ? "Accessibility"
                                            : "Save slots",
             30);
    }
    constexpr int left = 24, right = 296;
    const bool compact = (page_ == Page::pause || page_ == Page::graphics || page_ == Page::home) && notice_.empty() &&
                         options.presentation.text_scale == full_presentation_intensity;
    const int first_row = compact ? 70 : 80;
    const int text_height = 19 * options.presentation.text_scale / full_presentation_intensity;
    const int row_height = text_height + (compact ? 2 : 4);
    const int available_height = page_ == Page::record ? 264 : compact ? 252 : notice_.empty() ? 230 : 216;
    const auto visible_rows = static_cast<std::size_t>(available_height / row_height);
    const auto first = selection_ >= visible_rows ? selection_ - visible_rows + 1 : 0;
    layout_ = {first_row, row_height, first, page_ == Page::record ? 2u : std::min(rows.size(), first + visible_rows)};
    if (first != 0) {
        text("^", right - 8, 30);
    }
    if (first + visible_rows < rows.size()) {
        text("v", right + 5, 300);
    }
    for (std::size_t index = first; index < std::min(rows.size(), first + visible_rows); ++index) {
        const int y = first_row + static_cast<int>(index - first) * row_height;
        if (index == selection_) {
            for (int row = y - 2; row < y + text_height; ++row) {
                std::fill_n(frame.pixels.begin() + row * image_width + left - 8, right - left + 16,
                            std::uint8_t{76});
                std::fill_n(frame.pixels.begin() + row * image_width + left - 8, 3, std::uint8_t{accent * 4});
            }
        }
        if (page_ == Page::name && index > 0 && index <= key_rows) {
            for (int col = 0; col < key_columns; ++col) {
                const std::string letter(1, alphabet[(index - 1) * key_columns + col]);
                const bool selected_key = selection_ == index && column_ == static_cast<std::size_t>(col);
                text(selected_key ? "[" + letter + "]" : letter, key_left + col * key_width + (selected_key ? 0 : 8), y, key_width);
            }
            continue;
        }
        auto& [label, value] = rows[index];
        const bool pilot = (page_ == Page::roster && index < actions_.roster.size()) ||
                           (page_ == Page::pilots && index < actions_.pilots.size());
        const bool recording = page_ == Page::library && index < actions_.recordings.size();
        if (!pilot && !recording) { label = tr(label); }
        if (pilot && value.rfind("Mission ", 0) == 0) {
            value = tr("Mission") + value.substr(7);
        } else if (!(page_ == Page::controller && value == "Start")) {
            value = tr(value);
        }
        // Reserve space for both columns even with long translations and large text.
        const int label_width = width(label), value_extent = width(value);
        const int available = right - left - 8;
        const int share = available * value_extent / std::max(1, label_width + value_extent);
        const int value_width = value_extent * text_scale(value, share) / full_presentation_intensity;
        text(label, left, y, available - value_width);
        text(value, right - value_width, y, share);
    }
    if (page_ == Page::session && notice_.empty()) {
        if (preview_requested_) { centered("Checking disc...", 299); }
        else if (!caption_.empty()) { centered(caption_, 299); }
    }
    if (!notice_.empty()) {
        if (notice_.rfind("Saved ", 0) == 0) { centered_value(tr("Saved") + notice_.substr(5), 297); }
        else { centered(notice_, 297); }
    }
    if (page_ == Page::home && selection_ == 4 && !actions_.alternate.empty()) {
        centered_value(tr("Switch to") + " " + tr(actions_.alternate), 335);
    } else {
        centered(page_ == Page::name ? "Type or D-pad / A    X erase" : "Arrows / D-pad    Enter / A", 335);
    }
    centered(actions_.home ? "Esc / B back" : "Esc / B back    Alt+N close", std::max(360, 335 + text_height + 5));
    for (auto& pixel : frame.pixels) {
        pixel >>= 2;
    }
    if (background && page_ != Page::session) { backdrop(frame, *background); }
    if (page_ == Page::session && !preview_.pixels.empty()) {
        thumbnail(frame, preview_, first_row + static_cast<int>(rows.size()) * row_height + 5);
    }
    return frame;
}

}
