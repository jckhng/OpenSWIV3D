#include "../src/native_options.hpp"
#include "../src/edition.hpp"

#include <mutex>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

void require(bool value, const char* message) {
    if (!value) { throw std::runtime_error(message); }
}

template<class Operation>
void rejects(Operation operation) {
    bool rejected = false;
    try { operation(); }
    catch (const std::exception&) { rejected = true; }
    require(rejected, "Invalid native setting was accepted");
}

std::string bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

void test_options(const std::filesystem::path& directory) {
    using namespace swiv3d::host;
    MenuPointer pointer;
    pointer.point(640, 360, 1280, 720, DisplayScaling::aspect);
    require(pointer.x == 160 && pointer.y == 200, "Pointer missed the menu center");
    pointer.point(10, 360, 1280, 720, DisplayScaling::aspect);
    require(pointer.x == -1, "Letterbox clicked a menu item");
    const auto install = directory / "Profile/installation.txt";
    const auto game = directory / "Game & Music (test)";
    const auto cue = game / "disc 1.cue";
    std::filesystem::create_directories(game);
    std::ofstream(game / "GLOBAL.BD") << "test";
    std::ofstream(cue) << "disc";
    save_installation(install, {game, cue});
    const auto location = load_installation(install);
    require(location.game == game && location.cue == cue, "Game and cue paths did not round trip");
    rejects([&] { save_installation(cue, {game, cue}); });
    rejects([&] { save_installation(install, {game, game / "missing.cue"}); });
    require(load_installation(install).cue == cue, "Invalid launch replaced a good location");
    const auto other = directory / "Second game";
    std::filesystem::create_directories(other);
    std::ofstream(other / "GLOBAL.BD") << "other";
    save_installation(install, {game, cue}, {other, {}});
    Installation alternate;
    require(load_installation(install, &alternate).cue == cue && alternate.game == other, "Lost alternate game");
    rejects([&] { save_installation(install, {game, cue}, {other, other / "absent.cue"}); });
    require(load_installation(install, &alternate).game == game && alternate.game == other, "Bad setup replaced good paths");
    save_installation(install, {game, cue});
    load_installation(install, &alternate);
    require(alternate.game.empty(), "Legacy config retained a stale alternate");
    std::filesystem::remove(cue);
    rejects([&] { load_installation(install); });
    save_installation(install, {game, {}});
    require(load_installation(install).cue.empty(), "Explicit game-only launch retained CD music");
    std::ofstream(install) << "relative\n\n";
    rejects([&] { load_installation(install); });
    const auto disc = directory / "Assault Disc";
    const auto data = disc / "GAMEDATA";
    std::filesystem::create_directories(data);
    std::filesystem::create_directory(disc / "ANIMS");
    std::ofstream(data / "GLOBAL.BD") << "archive";
    std::ofstream(data / "SWIV.CFG") << "original";
    using swiv3d::detail::animation_directory;
    using swiv3d::detail::game_data_directory;
    require(game_data_directory(disc) == data && game_data_directory(data) == data,
            "Disc and data folders selected different archives");
    require(animation_directory(data / ".") == disc / "ANIMS", "Missing sibling disc movies");
    require(animation_directory(game) == game / "ANIMS", "Unrelated installation used sibling movies");
    std::filesystem::create_directory(data / "ANIMS");
    require(animation_directory(data) == data / "ANIMS", "Local movies must take precedence");
    save_installation(install, {disc, {}});
    require(load_installation(install).game == disc, "Split installation did not round trip");
    rejects([&] { save_installation(data / "SWIV.CFG", {disc, {}}); });
    require(bytes(data / "SWIV.CFG") == "original", "Installation paths overwrote the disc profile");
    std::ofstream(disc / "GLOBAL.BD") << "installed";
    require(game_data_directory(disc) == disc, "Nested data took precedence over installed archives");
    const auto path = directory / "Preferences With Spaces/settings.ini";
    const auto protected_file = directory / "Pilot Data/SWIV.CFG";
    validate_native_options_destination(path, {protected_file, {}});
    rejects([&] { validate_native_options_destination(protected_file, {protected_file}); });
    rejects([&] { validate_native_options_destination(directory / "Pilot Data/../Pilot Data/SWIV.CFG", {protected_file}); });
#ifdef _WIN32
    rejects([&] { validate_native_options_destination(directory / "pilot data/swiv.cfg", {protected_file}); });
#endif
    const auto defaults = load_native_options(path);
    require(defaults.audio.master == 100 && defaults.audio.music == 10 && defaults.audio.effects == 100 &&
            defaults.resolution == swiv3d::RenderResolution::original && defaults.draw_distance == swiv3d::DrawDistance::original &&
            defaults.mode == WindowMode::windowed && defaults.motion == MotionMode::original && defaults.scaling == DisplayScaling::aspect &&
            defaults.window_width == 960 && defaults.window_height == 720 && !defaults.position,
            "Unexpected native audio, graphics or window defaults");
    save_native_options(path, defaults);
    const auto linked = directory / "Same File With Another Name.ini";
    std::filesystem::create_hard_link(path, linked);
    rejects([&] { validate_native_options_destination(linked, {path}); });
    std::filesystem::remove(linked);
    const auto original = bytes(path);
    auto options = defaults;
    options.audio = {90, 40, 70};
    options.presentation = {125, 150, 50, 25};
    set_gameplay(options, GameplayMode::arcade);
    options.presentation.pickup_markers = false;
    options.replay_length = ReplayLength::mission;
    set_stick_layout(options.controller, swiv3d::StickLayout::pilot);
    options.controller.ground = swiv3d::GroundControls::aim;
    options.controller.left_deadzone = 12000;
    options.controller.right_deadzone = 0;
    options.controller.invert_y = true;
    options.controller.invert_right_y = true;
    options.controller.bindings[6] = PadControl::y;
    options.game_language = 1;
    options.controller.bindings[pad_pause_action] = PadControl::r3;
    options.mode = WindowMode::borderless;
    options.scaling = DisplayScaling::stretch;
    options.motion = MotionMode::smooth;
    options.renderer = RenderBackend::gles;
    options.resolution = swiv3d::RenderResolution::r640x480;
    options.terrain_filter = swiv3d::TerrainFilter::mipmapped;
    options.draw_distance = swiv3d::DrawDistance::maximum;
    options.window_width = 1280;
    options.window_height = 800;
    options.position = WindowPosition{-1280, 120};
    save_native_options(path, options);
    const auto loaded = load_native_options(path);
    require(loaded.game_language == 1, "Lost game language");
    require(loaded.audio.master == 90 && loaded.audio.music == 40 && loaded.audio.effects == 70 &&
            loaded.mode == WindowMode::borderless && loaded.scaling == DisplayScaling::stretch &&
            loaded.terrain_filter == swiv3d::TerrainFilter::mipmapped &&
            loaded.resolution == swiv3d::RenderResolution::r640x480 && loaded.draw_distance == swiv3d::DrawDistance::maximum &&
            loaded.renderer == RenderBackend::gles && loaded.motion == MotionMode::smooth && loaded.window_width == 1280 && loaded.window_height == 800 && loaded.position &&
            loaded.position->x == -1280 && loaded.position->y == 120, "Native preferences lost values on reload");
    require(loaded.controller.layout == swiv3d::StickLayout::pilot &&
                loaded.controller.ground == swiv3d::GroundControls::aim &&
                loaded.controller.left_deadzone == 12000 && loaded.controller.right_deadzone == 0 &&
                loaded.controller.invert_y && loaded.controller.invert_right_y &&
                loaded.controller.bindings[6] == PadControl::y &&
                loaded.controller.bindings[pad_pause_action] == PadControl::r3,
            "Controller preferences failed to reload");
    require(loaded.gameplay == GameplayMode::arcade && !loaded.presentation.pickup_markers &&
                loaded.presentation.repair_guide && loaded.presentation.objective_guide &&
                loaded.replay_length == ReplayLength::mission && loaded.presentation.hud_scale == 125 && loaded.presentation.text_scale == 150 &&
                loaded.presentation.camera_motion == 50 && loaded.presentation.flashes == 25,
            "Presentation preferences failed to reload");
    auto fog = options;
    fog.fog = swiv3d::DistanceFog::on;
    save_native_options(path, fog);
    require(load_native_options(path).fog == swiv3d::DistanceFog::on, "Distance fog failed to persist");
    save_native_options(path, options);
    for (auto quality : {swiv3d::CombatEffectQuality::original, swiv3d::CombatEffectQuality::low,
                         swiv3d::CombatEffectQuality::high}) {
        auto effects = options;
        effects.combat_effects = quality;
        save_native_options(path, effects);
        require(load_native_options(path).combat_effects == quality,
                "Combat effects quality failed to reload");
    }
    save_native_options(path, options);
    const auto saved = bytes(path);
    for (auto quality :
         {swiv3d::LightingQuality::off, swiv3d::LightingQuality::low, swiv3d::LightingQuality::high}) {
        auto lighting = defaults;
        lighting.lighting = quality;
        save_native_options(path, lighting);
        require(load_native_options(path).lighting == quality, "Lighting preference failed to round-trip");
    }
    save_native_options(path, options);
    for (auto quality :
         {swiv3d::SceneryQuality::original, swiv3d::SceneryQuality::low, swiv3d::SceneryQuality::high}) {
        auto scenery = options;
        scenery.scenery = quality;
        save_native_options(path, scenery);
        require(load_native_options(path).scenery == quality, "Scenery preference failed to round-trip");
    }
    save_native_options(path, options);
    const auto modes_path = directory / "Rendering Modes/settings.ini";
    for (auto resolution : {swiv3d::RenderResolution::original, swiv3d::RenderResolution::r640x480,
                            swiv3d::RenderResolution::r1280x960, swiv3d::RenderResolution::r1280x720}) {
        for (auto distance : {swiv3d::DrawDistance::original,swiv3d::DrawDistance::extended,swiv3d::DrawDistance::maximum}) {
            auto mode = defaults;
            mode.resolution = resolution;
            mode.draw_distance = distance;
            save_native_options(modes_path,mode);
            const auto restored = load_native_options(modes_path);
            require(restored.resolution == resolution && restored.draw_distance == distance,
                    "A supported resolution/distance combination failed to reload");
        }
    }
    auto invalid_quality = options;
    invalid_quality.scenery = static_cast<swiv3d::SceneryQuality>(-1);
    rejects([&] { save_native_options(path, invalid_quality); });
    require(bytes(path) == saved, "Invalid scenery replaced valid settings");
    for (int invalid : {-1, 101}) {
        options.audio.master = invalid;
        rejects([&] { save_native_options(path, options); });
        require(bytes(path) == saved, "Rejected preference save replaced the prior file");
    }
    for (const auto* malformed : {"pad_left_deadzone=-1",
                                  "pad_right_deadzone=32767",
                                  "pad_invert_y=2",
                                  "pad_invert_right_y=2",
                                  "pad_bind_fire=unknown",
                                  "pad_bind_missing=a",
                                  "music_volume=-1",
                                  "effects_volume=101",
                                  "window_width=0",
                                  "fullscreen=2",
                                  "renderer=unknown",
                                  "scaling=unknown",
                                  "motion=unknown",
                                  "resolution=1920x1080",
                                  "draw_distance=unknown",
                                  "window_x=1",
                                  "version=19", "game_language=-1", "game_language=15", "experience=invalid", "gameplay=invalid", "repair_guide=2", "replay_length=unknown",
                                  "terrain_filter=bad",
                                  "pad_ground=invalid", "pad_helicopter=unknown",
                                  "pad_layout=invalid",
                                  "combat_effects=invalid",
                                  "lighting=invalid",
                                  "scenery=invalid",
                                  "distance_fog=invalid",
                                  "hud_scale=99",
                                  "text_scale=151",
                                  "camera_motion=-1",
                                  "flash_intensity=101",
                                  "music_volume=50garbage",
                                  "music_volume=40\nmusic_volume=50",
                                  "unknown=1",
                                  "missing-equals"}) {
        { std::ofstream output(path); output << malformed << '\n'; }
        rejects([&] { load_native_options(path); });
    }
    {
        std::ofstream output(path, std::ios::binary);
        output << "\xef\xbb\xbf# Native preferences\r\nversion=1\r\n music_volume = 30 \r\n";
    }
    require(load_native_options(path).controller.left_deadzone == 7849 &&
                load_native_options(path).controller.bindings[6] == PadControl::a_r2,
            "Legacy settings lost controller defaults");
    require(load_native_options(path).audio.music == 30, "Native settings rejected BOM, comments or CRLF");
    {
        std::ofstream output(path);
        output << "version=2\npad_bind_fire=y\n";
    }
    require(original_presentation(load_native_options(path).presentation) &&
                load_native_options(path).controller.bindings[6] == PadControl::y,
            "Version 2 settings lost controller mappings or original presentation defaults");
    {
        std::ofstream output(path);
        output << "version=3\nmotion=smooth\n";
    }
    require(load_native_options(path).fog == swiv3d::DistanceFog::off,
            "Legacy settings enabled distance fog");
    {
        std::ofstream output(path);
        output << "version=4\ndistance_fog=on\n";
    }
    require(load_native_options(path).combat_effects == swiv3d::CombatEffectQuality::original &&
                load_native_options(path).fog == swiv3d::DistanceFog::on,
            "Legacy settings lost fog or enabled combat effects");
    {
        std::ofstream output(path);
        output << "version=5\ncombat_effects=high\n";
    }
    require(load_native_options(path).lighting == swiv3d::LightingQuality::off &&
                load_native_options(path).combat_effects == swiv3d::CombatEffectQuality::high,
            "Version-5 preferences lost effects or enabled lighting");
    {
        std::ofstream output(path);
        output << "version=6\nlighting=high\n";
    }
    require(load_native_options(path).scenery == swiv3d::SceneryQuality::original &&
                load_native_options(path).lighting == swiv3d::LightingQuality::high,
            "Legacy preferences lost lighting or enabled replacement scenery");
    {
        std::ofstream output(path);
        output << "version=7\npad_bind_fire=a_r2\npad_bind_special=b_l2\nmusic_volume=10\n";
    }
    auto migrated = load_native_options(path);
    require(migrated.controller.layout == swiv3d::StickLayout::twin &&
                migrated.controller.bindings[pad_fire_action] == PadControl::a_r2 &&
                migrated.controller.bindings[pad_special_action] == PadControl::b_l2 && migrated.audio.music == 10,
            "Previous default layout did not upgrade to twin stick");
    {
        std::ofstream output(path);
        output << "version=8\npad_layout=twin\npad_bind_fire=a_triggers\npad_bind_special=b\n"
                  "pad_bind_strafe_left=l1\npad_bind_strafe_right=r1\npad_bind_previous_weapon=x\n"
                  "pad_bind_next_weapon=y\nmusic_volume=10\n";
    }
    migrated = load_native_options(path);
    require(migrated.controller.bindings == defaults.controller.bindings && migrated.audio.music == 10,
            "Version 8 twin stick retained old trigger or shoulder defaults");
    {
        std::ofstream output(path);
        output << "version=8\npad_layout=twin\npad_bind_fire=r3\npad_bind_special=b\npad_bind_next_weapon=l3\n";
    }
    migrated = load_native_options(path);
    require(migrated.controller.bindings[pad_fire_action] == PadControl::r3 &&
                migrated.controller.bindings[pad_next_weapon] == PadControl::l3 &&
                migrated.controller.bindings[pad_strafe_left] == PadControl::l1,
            "Updating old twin stick settings replaced custom mappings");
    migrated.controller.bindings[pad_fire_action] = PadControl::x;
    set_stick_layout(migrated.controller, swiv3d::StickLayout::pilot);
    require(migrated.controller.bindings[pad_fire_action] == PadControl::x &&
                migrated.controller.bindings[pad_special_action] == PadControl::b,
            "Changing stick layout replaced custom actions");
    {
        std::ofstream output(path);
        output << "version=9\npad_layout=twin\npad_bind_fire=r3\npad_bind_special=l3\nmusic_volume=17\n";
    }
    migrated = load_native_options(path);
    require(migrated.controller.ground == swiv3d::GroundControls::drive &&
                migrated.controller.bindings[pad_fire_action] == PadControl::r3 &&
                migrated.controller.bindings[pad_special_action] == PadControl::l3 && migrated.audio.music == 17,
            "Ground defaults replaced existing twin-stick bindings or volume");
    {
        std::ofstream output(path);
        output << "version=11\nresolution=1280x720\nmotion=smooth\n";
    }
    migrated = load_native_options(path);
    require(migrated.gameplay == GameplayMode::classic && !migrated.presentation.repair_guide &&
                migrated.replay_length == ReplayLength::recent && migrated.motion == MotionMode::smooth,
            "Legacy settings enabled repair guidance or longer recordings");
    {
        std::ofstream output(path);
        output << "version=12\nexperience=reimagined\n";
    }
    migrated = load_native_options(path);
    require(migrated.gameplay == GameplayMode::modern && migrated.presentation.repair_guide,
            "Lost previous repair guide preference");
    using swiv3d::GroundControls;
    using swiv3d::HelicopterControls;
    require(helicopter_controls(migrated) == HelicopterControls::standard, "Migration enabled camera flight");
    require(!migrated.controller.invert_right_y, "Migration inverted the camera");
    migrated.controller.helicopter = HelicopterControls::camera;
    for (auto mode : {GameplayMode::modern, GameplayMode::arcade}) {
        set_gameplay(migrated, mode);
        require(helicopter_controls(migrated) == HelicopterControls::camera, "Camera flight disabled");
        require(ground_controls(migrated) == GroundControls::camera, "Drive missed camera steering");
    }
    migrated.controller.ground = GroundControls::vehicle;
    save_native_options(path, migrated);
    require(helicopter_controls(load_native_options(path)) == HelicopterControls::camera, "Camera flight lost");
    require(ground_controls(load_native_options(path)) == GroundControls::vehicle, "Vehicle steering was lost");
    set_gameplay(migrated, GameplayMode::classic);
    require(helicopter_controls(migrated) == HelicopterControls::standard, "Classic enabled camera flight");
    require(ground_controls(migrated) == GroundControls::drive, "Classic enabled orbit controls");
    {
        std::ofstream output(path);
        output << "version=16\npad_bind_pause=none\npad_bind_abort=start\n";
    }
    const auto migrated_pad = load_native_options(path).controller;
    require(migrated_pad.bindings[pad_pause_action] == PadControl::start &&
            migrated_pad.bindings[pad_abort_action] == PadControl::none, "Start still aborts after migration");
    const auto unicode = directory / std::filesystem::u8path(u8"Preferences \u00e9\u4fdd") / "settings.ini";
    save_native_options(unicode, defaults);
    require(load_native_options(unicode).audio.effects == 100, "Native preferences lost a Unicode path");
    const auto blocked = directory / "Destination Is A Directory";
    std::filesystem::create_directory(blocked);
    rejects([&] { save_native_options(blocked, defaults); });
    require(std::filesystem::is_directory(blocked), "Failed replacement removed its destination");
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        require(entry.path().filename().u8string().find(".tmp.") == std::string::npos,
                "Failed settings save left an owned temporary file");
    }
    save_native_options(path, defaults);
    require(bytes(path) == original, "Returning to default settings changed their serialization");
}

void test_concurrent_save(const std::filesystem::path& directory) {
    using namespace swiv3d::host;
    const auto path = directory / "Concurrent Settings/settings.ini";
    NativeOptions a, b;
    a.audio = {10, 20, 30};
    b.audio = {80, 70, 60};
    save_native_options(path, a);
    std::mutex failure_mutex;
    std::string failure;
    const auto write = [&](const NativeOptions& options) {
        try {
            for (int run = 0; run < 20; ++run) { save_native_options(path, options); }
        } catch (const std::exception& error) {
            std::lock_guard<std::mutex> lock(failure_mutex);
            failure = error.what();
        }
    };
    std::thread first(write, a), second(write, b);
    first.join();
    second.join();
    require(failure.empty(), ("Concurrent native preferences save failed - " + failure).c_str());
    const auto loaded = load_native_options(path);
    const bool first_won = loaded.audio.master == 10 && loaded.audio.music == 20 && loaded.audio.effects == 30;
    const bool second_won = loaded.audio.master == 80 && loaded.audio.music == 70 && loaded.audio.effects == 60;
    require(first_won || second_won, "Concurrent saves mixed separate native settings records");
}

}

int main() {
    const auto parent = std::filesystem::temp_directory_path();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = parent / ("OpenSWIV3D-native-options-" + std::to_string(stamp));
    try {
        require(std::filesystem::equivalent(directory.parent_path(), parent) && std::filesystem::create_directory(directory),
                "Cannot create owned test directory");
        test_options(directory);
        test_concurrent_save(directory);
        std::filesystem::remove_all(directory);
        std::cout << "Native defaults, parsing, reload, failed replacement and concurrent saves passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
