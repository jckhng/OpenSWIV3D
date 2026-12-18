#include "native_options.hpp"
#include "swiv3d/frontend.hpp"
#include "atomic_file.hpp"
#include "edition.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>

namespace swiv3d::host {
namespace {

constexpr int separate_trigger_version = 9;
constexpr int native_pause_version = 17;
constexpr int options_version = 18;
constexpr std::array gameplay_names{"classic", "modern", "arcade"};
constexpr std::array replay_lengths{"recent", "mission", "automatic"};
constexpr std::array helicopter_names{"standard", "camera"};
constexpr std::array ground_names{"classic", "drive", "aim", "vehicle"};
constexpr std::array stick_names{"pilot", "twin"};
constexpr int maximum_window_extent = std::numeric_limits<short>::max();

// The menus and settings use the same zero-based option order.
constexpr std::array scaling_names{"aspect", "stretch"};
constexpr std::array renderer_names{"software", "gles"};
constexpr std::array motion_names{"original", "smooth"};
constexpr std::array resolution_names{"original", "640x480", "1280x960", "1280x720"};
constexpr std::array draw_distance_names{"original", "extended", "maximum"};
constexpr std::array quality_names{"original", "low", "high"};
constexpr std::array lighting_names{"off", "low", "high"};
constexpr std::array fog_names{"off", "on", "haze"};
constexpr std::array filter_names{"point", "bilinear", "mipmapped"};

template <class Option, std::size_t N>
void read_choice(Option& option, const std::array<const char*, N>& names,
                 const std::string& key, const std::string& value) {
    const auto found = std::find(names.begin(), names.end(), value);
    if (found == names.end()) {
        throw std::runtime_error("Invalid native setting: " + key);
    }
    option = static_cast<Option>(found - names.begin());
}

template <class Option, std::size_t N>
void validate_choice(Option option, const std::array<const char*, N>& names, const char* key) {
    if (static_cast<std::size_t>(option) >= names.size()) {
        throw std::runtime_error(std::string("Invalid native setting: ") + key);
    }
}

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) { return {}; }
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

int number(const std::string& text) {
    int value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        throw std::runtime_error("Invalid number in native settings");
    }
    return value;
}

bool switch_value(const std::string& value) {
    const auto enabled = number(value);
    if (enabled != 0 && enabled != 1) {
        throw std::runtime_error("Native switch must be 0 or 1");
    }
    return enabled != 0;
}
}

void set_gameplay(NativeOptions& options, GameplayMode mode) {
    options.gameplay = mode;
    const bool assists = mode != GameplayMode::classic;
    options.presentation.repair_guide = assists;
    options.presentation.pickup_markers = assists;
    options.presentation.objective_guide = assists;
}

void validate_native_options(const NativeOptions& options) {
    validate_choice(options.gameplay, gameplay_names, "gameplay");
    if (options.game_language && *options.game_language >= maximum_languages) {
        throw std::runtime_error("Invalid game language");
    }
    const auto& hud = options.presentation;
    if (options.gameplay == GameplayMode::classic && (hud.repair_guide || hud.pickup_markers || hud.objective_guide)) {
        throw std::runtime_error("HUD assists require Modern or Arcade");
    }
    detail::validate_output_levels(options.audio);
    validate_controller_options(options.controller);
    validate_presentation_options(options.presentation);
    render_size(options.resolution);
    draw_limits(options.draw_distance);
    validate_choice(options.controller.layout, stick_names, "pad_layout");
    validate_choice(options.controller.helicopter, helicopter_names, "pad_helicopter");
    validate_choice(options.controller.ground, ground_names, "pad_ground");
    validate_choice(options.scaling, scaling_names, "scaling");
    validate_choice(options.renderer, renderer_names, "renderer");
    validate_choice(options.replay_length, replay_lengths, "replay_length");
    validate_choice(options.motion, motion_names, "motion");
    validate_choice(options.scenery, quality_names, "scenery");
    validate_choice(options.lighting, lighting_names, "lighting");
    validate_choice(options.combat_effects, quality_names, "combat_effects");
    validate_choice(options.fog, fog_names, "distance_fog");
    validate_choice(options.terrain_filter, filter_names, "terrain_filter");
    if (options.mode != WindowMode::windowed && options.mode != WindowMode::borderless) {
        throw std::runtime_error("Invalid native window mode");
    }
    if (options.window_width <= 0 || options.window_height <= 0 ||
        options.window_width > maximum_window_extent || options.window_height > maximum_window_extent) {
        throw std::runtime_error("Native window dimensions are outside the supported range");
    }
}

void MenuPointer::point(int client_x, int client_y, int width, int height, DisplayScaling scaling) {
    if (click) { return; }
    const auto view = display_viewport({}, width, height, scaling);
    const int dx = client_x - view.x, dy = client_y - view.y;
    if (dx < 0 || dy < 0 || dx >= view.width || dy >= view.height) {
        x = y = -1;
        return;
    }
    x = dx * image_width / view.width;
    y = dy * image_height / view.height;
}

Installation load_installation(const std::filesystem::path& path, Installation* alternate) {
    constexpr auto maximum_bytes = 256 * 1024;
    if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) > maximum_bytes) {
        throw std::runtime_error("Supply the original game folder to the launcher");
    }
    std::ifstream input(path, std::ios::binary);
    const auto read = [&]() {
        std::string game, cue;
        if (!std::getline(input, game) || !std::getline(input, cue) ||
            game.find_first_of("\r\0", 0, 2) != std::string::npos || cue.find_first_of("\r\0", 0, 2) != std::string::npos) {
            throw std::runtime_error("Invalid installation paths. Supply the game folder again");
        }
        Installation result{std::filesystem::u8path(game), std::filesystem::u8path(cue)};
        if (!result.game.is_absolute() || !std::filesystem::is_regular_file(detail::game_data_directory(result.game) / "GLOBAL.BD") ||
            (!cue.empty() && (!result.cue.is_absolute() || !std::filesystem::is_regular_file(result.cue)))) {
            throw std::runtime_error("Saved data or CD location unavailable. Supply the game folder again");
        }
        return result;
    };
    auto result = read();
    Installation second;
    if (input.peek() != EOF) {
        second = read();
        if (input.peek() != EOF) { throw std::runtime_error("Unexpected installation data"); }
    }
    if (alternate) { *alternate = std::move(second); }
    return result;
}

void save_installation(const std::filesystem::path& path, const Installation& primary,
                       const Installation& alternate) {
    const auto encode = [](const std::filesystem::path& value) {
        const auto text = value.empty() ? std::string{} : std::filesystem::absolute(value).u8string();
        if (text.find_first_of("\r\n\0", 0, 3) != std::string::npos) {
            throw std::runtime_error("Invalid installation path");
        }
        return text + "\n";
    };
    const auto pair = [&](const Installation& installation) {
        const auto data = detail::game_data_directory(installation.game);
        if (!std::filesystem::is_regular_file(data / "GLOBAL.BD") ||
            (!installation.cue.empty() && !std::filesystem::is_regular_file(installation.cue))) {
            throw std::runtime_error("Cannot remember missing installation");
        }
        detail::validate_atomic_destination(path, {data / "SWIV.CFG", installation.cue});
        return encode(installation.game) + encode(installation.cue);
    };
    auto text = pair(primary);
    if (!alternate.game.empty()) { text += pair(alternate); }
    else if (!alternate.cue.empty()) { throw std::runtime_error("CD music needs a second game"); }
    detail::save_atomic_file(path, {text.begin(), text.end()});
}

std::filesystem::path default_native_options_path() {
#ifdef _WIN32
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (length == 0) { throw std::runtime_error("LOCALAPPDATA is unavailable for native settings"); }
    std::wstring directory(length, L'\0');
    const auto copied = GetEnvironmentVariableW(L"LOCALAPPDATA", directory.data(), length);
    if (copied == 0 || copied >= length) { throw std::runtime_error("Cannot read LOCALAPPDATA for native settings"); }
    directory.resize(copied);
    return std::filesystem::path(directory) / "OpenSWIV3D/settings.ini";
#else
    const auto xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) { return std::filesystem::path(xdg) / "OpenSWIV3D/settings.ini"; }
    const auto home_directory = std::getenv("HOME");
    if (home_directory && *home_directory) { return std::filesystem::path(home_directory) / ".config/OpenSWIV3D/settings.ini"; }
    throw std::runtime_error("No user configuration directory is available for native settings");
#endif
}

void validate_native_options_destination(const std::filesystem::path& path,
                                         std::initializer_list<std::filesystem::path> protected_files) {
    detail::validate_atomic_destination(path, protected_files);
}

NativeOptions load_native_options(const std::filesystem::path& path) {
    NativeOptions options;
    if (!std::filesystem::exists(path)) { return options; }
    std::ifstream input(path);
    if (!input) { throw std::runtime_error("Cannot read native settings"); }
    std::map<std::string, std::string> values;
    std::string line;
    bool first_line = true;
    while (std::getline(input, line)) {
        if (first_line && line.compare(0, 3, "\xef\xbb\xbf") == 0) { line.erase(0, 3); }
        first_line = false;
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';') { continue; }
        const auto equal = line.find('=');
        if (equal == std::string::npos || !values.emplace(trim(line.substr(0, equal)), trim(line.substr(equal + 1))).second) {
            throw std::runtime_error("Malformed or duplicate native setting");
        }
    }
    if (input.bad()) { throw std::runtime_error("Cannot finish reading native settings"); }
    const int version = values.count("version") ? number(values.at("version")) : 1;
    if (version < 1 || version > options_version) {
        throw std::runtime_error("Unsupported native settings version");
    }
    if (values.count("gameplay")) {
        auto mode = GameplayMode::classic;
        read_choice(mode, gameplay_names, "gameplay", values.at("gameplay"));
        set_gameplay(options, mode);
    }
    auto layout = StickLayout::twin;
    if (values.count("pad_layout")) {
        read_choice(layout, stick_names, "pad_layout", values.at("pad_layout"));
    }
    // Older files use the Pilot shoulder assignments as their baseline.
    set_stick_layout(options.controller, version < separate_trigger_version ? StickLayout::pilot : layout);
    std::optional<int> x, y;
    for (const auto& entry : values) {
        const auto& key = entry.first;
        const auto& value = entry.second;
        if (key == "version" || key == "pad_layout") {
            continue;
        } else if (key == "game_language") {
            options.game_language = static_cast<unsigned>(number(value));
        } else if (key == "gameplay") {
            continue;
        } else if (key == "experience" && version == 12 && !values.count("gameplay")) {
            if (value == "reimagined") {
                options.gameplay = GameplayMode::modern;
                options.presentation.repair_guide = true;
            } else if (value != "standard") {
                throw std::runtime_error("Invalid legacy experience");
            }
        } else if (key == "repair_guide") {
            options.presentation.repair_guide = switch_value(value);
        } else if (key == "pickup_markers") {
            options.presentation.pickup_markers = switch_value(value);
        } else if (key == "objective_guide") {
            options.presentation.objective_guide = switch_value(value);
        } else if (key == "replay_length") {
            read_choice(options.replay_length, replay_lengths, key, value);
        } else if (key == "hud_scale") {
            options.presentation.hud_scale = number(value);
        } else if (key == "text_scale") {
            options.presentation.text_scale = number(value);
        } else if (key == "camera_motion") {
            options.presentation.camera_motion = number(value);
        } else if (key == "flash_intensity") {
            options.presentation.flashes = number(value);
        } else if (key == "pad_helicopter") {
            read_choice(options.controller.helicopter, helicopter_names, "pad_helicopter", value);
        } else if (key == "pad_ground") {
            read_choice(options.controller.ground, ground_names, "pad_ground", value);
        } else if (key == "pad_left_deadzone") {
            options.controller.left_deadzone = number(value);
        } else if (key == "pad_right_deadzone") {
            options.controller.right_deadzone = number(value);
        } else if (key == "pad_invert_x") {
            options.controller.invert_x = switch_value(value);
        } else if (key == "pad_invert_y") {
            options.controller.invert_y = switch_value(value);
        } else if (key == "pad_invert_right_x") {
            options.controller.invert_right_x = switch_value(value);
        } else if (key == "pad_invert_right_y") {
            options.controller.invert_right_y = switch_value(value);
        } else if (key.compare(0, 9, "pad_bind_") == 0) {
            const auto found = std::find(pad_action_keys.begin(), pad_action_keys.end(), key.substr(9));
            if (found == pad_action_keys.end()) {
                throw std::runtime_error("Unknown controller action");
            }
            options.controller.bindings[found - pad_action_keys.begin()] = parse_pad_control(value);
        } else if (key == "master_volume") {
            options.audio.master = number(value);
        } else if (key == "music_volume") {
            options.audio.music = number(value);
        } else if (key == "effects_volume") {
            options.audio.effects = number(value);
        } else if (key == "window_width") {
            options.window_width = number(value);
        } else if (key == "window_height") {
            options.window_height = number(value);
        } else if (key == "window_x") {
            if (value != "auto") {
                x = number(value);
            }
        } else if (key == "window_y") {
            if (value != "auto") {
                y = number(value);
            }
        } else if (key == "fullscreen") {
            options.mode = switch_value(value) ? WindowMode::borderless : WindowMode::windowed;
        } else if (key == "scaling") {
            read_choice(options.scaling, scaling_names, key, value);
        } else if (key == "renderer") {
            read_choice(options.renderer, renderer_names, key, value);
        } else if (key == "motion") {
            read_choice(options.motion, motion_names, key, value);
        } else if (key == "resolution") {
            read_choice(options.resolution, resolution_names, key, value);
        } else if (key == "terrain_filter") {
            read_choice(options.terrain_filter, filter_names, key, value);
        } else if (key == "draw_distance") {
            read_choice(options.draw_distance, draw_distance_names, key, value);
        } else if (key == "scenery") {
            read_choice(options.scenery, quality_names, key, value);
        } else if (key == "lighting") {
            read_choice(options.lighting, lighting_names, key, value);
        } else if (key == "combat_effects") {
            read_choice(options.combat_effects, quality_names, key, value);
        } else if (key == "distance_fog") {
            read_choice(options.fog, fog_names, key, value);
        } else {
            throw std::runtime_error("Unknown native setting: " + key);
        }
    }
    if (version < separate_trigger_version && layout == StickLayout::twin) {
        auto& bindings = options.controller.bindings;
        if (bindings[pad_fire_action] == PadControl::a_triggers && bindings[pad_special_action] == PadControl::b) {
            bindings[pad_fire_action] = PadControl::a_r2;
            bindings[pad_special_action] = PadControl::b_l2;
        }
        set_stick_layout(options.controller, StickLayout::twin);
    }
    auto& buttons = options.controller.bindings;
    if (version < native_pause_version && buttons[pad_pause_action] == PadControl::none &&
        buttons[pad_abort_action] == PadControl::start) {
        std::swap(buttons[pad_pause_action], buttons[pad_abort_action]);
    }
    if (x.has_value() != y.has_value()) { throw std::runtime_error("Native window position requires both coordinates"); }
    if (x) { options.position = WindowPosition{*x, *y}; }
    validate_native_options(options);
    return options;
}

void save_native_options(const std::filesystem::path& path, const NativeOptions& options) {
    validate_native_options(options);
    if (path.empty()) { throw std::runtime_error("Native settings path is empty"); }
    std::ostringstream output;
    output << "version=" << options_version << '\n'
           << "master_volume=" << options.audio.master << '\n'
           << "music_volume=" << options.audio.music << '\n'
           << "effects_volume=" << options.audio.effects << '\n'
           << "fullscreen=" << (options.mode == WindowMode::borderless ? 1 : 0) << '\n'
           << "scaling=" << scaling_names[static_cast<std::size_t>(options.scaling)] << '\n'
           << "renderer=" << renderer_names[static_cast<std::size_t>(options.renderer)] << '\n'
           << "motion=" << motion_names[static_cast<std::size_t>(options.motion)] << '\n'
           << "resolution=" << resolution_names[static_cast<std::size_t>(options.resolution)] << '\n'
           << "terrain_filter=" << filter_names[static_cast<std::size_t>(options.terrain_filter)] << '\n'
           << "draw_distance=" << draw_distance_names[static_cast<std::size_t>(options.draw_distance)] << '\n'
           << "scenery=" << quality_names[static_cast<std::size_t>(options.scenery)] << '\n'
           << "lighting=" << lighting_names[static_cast<std::size_t>(options.lighting)] << '\n'
           << "combat_effects=" << quality_names[static_cast<std::size_t>(options.combat_effects)] << '\n'
           << "distance_fog=" << fog_names[static_cast<std::size_t>(options.fog)] << '\n'
           << "window_width=" << options.window_width << '\n'
           << "window_height=" << options.window_height << '\n'
           << "window_x=" << (options.position ? std::to_string(options.position->x) : "auto") << '\n'
           << "window_y=" << (options.position ? std::to_string(options.position->y) : "auto") << '\n';
    if (options.game_language) { output << "game_language=" << *options.game_language << '\n'; }
    output << "gameplay=" << gameplay_names[static_cast<std::size_t>(options.gameplay)] << '\n'
           << "repair_guide=" << options.presentation.repair_guide << '\n'
           << "pickup_markers=" << options.presentation.pickup_markers << '\n'
           << "objective_guide=" << options.presentation.objective_guide << '\n'
           << "replay_length=" << replay_lengths[static_cast<std::size_t>(options.replay_length)] << '\n'
           << "hud_scale=" << options.presentation.hud_scale << '\n'
           << "text_scale=" << options.presentation.text_scale << '\n'
           << "camera_motion=" << options.presentation.camera_motion << '\n'
           << "flash_intensity=" << options.presentation.flashes << '\n';
    output << "pad_layout=" << stick_names[static_cast<std::size_t>(options.controller.layout)] << '\n'
           << "pad_left_deadzone=" << options.controller.left_deadzone << '\n'
           << "pad_right_deadzone=" << options.controller.right_deadzone << '\n'
           << "pad_invert_x=" << options.controller.invert_x << '\n'
           << "pad_invert_y=" << options.controller.invert_y << '\n'
           << "pad_helicopter=" << helicopter_names[static_cast<std::size_t>(options.controller.helicopter)] << '\n'
           << "pad_ground=" << ground_names[static_cast<std::size_t>(options.controller.ground)] << '\n'
           << "pad_invert_right_x=" << options.controller.invert_right_x << '\n'
           << "pad_invert_right_y=" << options.controller.invert_right_y << '\n';
    for (std::size_t action = 0; action < options.controller.bindings.size(); ++action) {
        output << "pad_bind_" << pad_action_keys[action] << '='
               << pad_control_token(options.controller.bindings[action]) << '\n';
    }
    const auto bytes = output.str();
    detail::save_atomic_file(path, {bytes.begin(), bytes.end()});
}

}
