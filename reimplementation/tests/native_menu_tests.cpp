#include "../src/native_menu.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
void test_map() {
    using namespace swiv3d;
    using namespace swiv3d::host;
    MapSurvey survey;
    survey.observe({0, 0});
    require(survey.known(491, 0) && !survey.known(100, 0), "Survey failed at the map seam");
    MissionState state;
    state.player = 0;
    state.entities.resize(6);
    const auto actor = [&](int slot, int tile, Behavior kind, int phase = 0) {
        auto& entity = state.entities[slot];
        entity.slot = slot;
        entity.words[1] = 1;
        entity.words[7] = tile << 14;
        entity.words[20] = phase;
        entity.words[26] = static_cast<int>(kind);
    };
    actor(0, 0, Behavior::ground_buggy);
    actor(1, 491, Behavior::change_station, 5);
    actor(2, 30, Behavior::pickup);
    actor(3, 100, Behavior::ski_station);
    actor(4, 128, Behavior::tank);
    actor(5, 0, Behavior::ski_station, 4);
    state.entities[4].words[1] |= 0x2000;
    state.objective_targets.push_back({4, 1});
    const std::vector<std::uint8_t> tiles(map_side * map_side, 0);
    TacticalMap map(state, tiles, tiles, survey);
    MissionFrame frame;
    frame.pixels.resize(image_width * image_height);
    const auto contains = [&](int colour) {
        for (int row = 0; row < static_cast<int>(image_height); ++row) {
            const auto start = frame.pixels.begin() + row * image_width;
            if (std::find(start, start + 162, colour) != start + 162) { return true; }
        }
        return false;
    };
    map.draw(frame, 1, StationView::discovered);
    require(contains(192) && contains(193) && contains(194) && !contains(195) && contains(196),
            "Incorrect tactical map markers");
    map.draw(frame, 1, StationView::all);
    require(contains(195), "Station toggle did not reveal available exchanges");
    map.draw(frame, 4, StationView::all);
    require(!contains(193) && contains(194) && contains(196), "Zoom lost a nearby marker or kept a distant target");
    NativeMenu menu;
    NativeOptions options;
    menu.open({true, true});
    menu.show_map(std::move(map));
    KeyboardState keys{};
    keys[0x01] = true;
    require(menu.update(keys, options) == NativeMenuChange::none && menu.active(), "Map back closed pause");
    keys = {};
    keys[0x1c] = true;
    require(menu.update(keys, options) == NativeMenuChange::map, "Map did not restore pause selection");
}

void run() {
    test_map();
    using namespace swiv3d;
    using namespace swiv3d::host;
    NativeMenu menu;
    NativeOptions options;
    const auto press = [&](unsigned scan) {
        KeyboardState keys{};
        keys[scan] = true;
        const auto result = menu.update(keys, options);
        menu.update({}, options);
        return result;
    };
    menu.open();
    options.audio.music = 35;
    options.presentation.flashes = 75;
    require(press(0xcd) == NativeMenuChange::settings &&
                options.resolution == RenderResolution::r1280x720 && options.motion == MotionMode::smooth &&
                options.draw_distance == DrawDistance::extended && options.fog == DistanceFog::on &&
                options.combat_effects == CombatEffectQuality::low && options.lighting == LightingQuality::low &&
                options.scenery == SceneryQuality::low, "Enhanced preset failed");
    press(0xcd);
    require(options.draw_distance == DrawDistance::maximum && options.scenery == SceneryQuality::high &&
                options.terrain_filter == TerrainFilter::mipmapped && options.fog == DistanceFog::haze &&
                options.combat_effects == CombatEffectQuality::high && options.lighting == LightingQuality::high &&
                options.audio.music == 35 && options.presentation.flashes == 75,
            "Enhanced Plus lost independent user preferences");
    require(press(0xcd) == NativeMenuChange::settings && options.resolution == RenderResolution::r640x480 &&
                options.motion == MotionMode::smooth,
            "H700 preset failed");
    press(0xcd);
    require(options.resolution == RenderResolution::original && options.motion == MotionMode::original,
            "Original preset failed");
    press(0xd0);
    require(press(0xcd) == NativeMenuChange::settings && options.audio.music == 10 &&
                options.audio.effects == 100 && options.audio.master == 100, "Balanced mix failed");
    press(0xcb);
    require(options.audio.music == 100, "Original mix failed");
    options.presentation = {};
    press(0xd0);
    KeyboardState held{};
    held[0xcb] = true;
    menu.update(held, options);
    menu.update(held, options);
    require(options.audio.master == 90, "Held menu input repeated without a fresh edge");
    menu.update({}, options);
    for (int repeat = 0; repeat < 20; ++repeat) {
        press(0xcb);
    }
    require(options.audio.master == 0, "Native volume lower bound failed");
    for (int repeat = 0; repeat < 20; ++repeat) {
        press(0xcd);
    }
    require(options.audio.master == 100, "Native volume upper bound failed");
    press(0xd0);
    press(0xcb);
    require(options.audio.music == 90, "Music adjustment failed");
    press(0xd0);
    press(0xcb);
    require(options.audio.effects == 90, "Effects adjustment failed");
    press(0xd0);
    press(0x1c);
    require(options.mode == WindowMode::borderless, "Fullscreen adjustment failed");
    press(0xd0);
    press(0x1c);
    require(options.scaling == DisplayScaling::stretch, "Scaling adjustment failed");
    press(0xd0);
    press(0x1c);
    require(options.motion == MotionMode::smooth, "Motion adjustment failed");
    press(0xd0);
    press(0xcb);
    require(options.resolution == RenderResolution::r1280x720, "Resolution wrap failed");
    press(0xd0);
    press(0xcb);
    require(options.draw_distance == DrawDistance::maximum, "Distance wrap failed");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.fog == DistanceFog::on,
            "Distance fog control failed");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.combat_effects == CombatEffectQuality::low,
            "Combat effects control failed");
    press(0xcd);
    require(options.combat_effects == CombatEffectQuality::high, "High effects quality was unreachable");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.lighting == LightingQuality::low,
            "Low lighting was unreachable");
    press(0xcd);
    require(options.lighting == LightingQuality::high, "High lighting was unreachable");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.scenery == SceneryQuality::low,
            "Low scenery was unreachable");
    press(0xcd);
    require(options.scenery == SceneryQuality::high, "High scenery was unreachable");
    press(0xd0);
    press(0xcb);
    require(options.terrain_filter == TerrainFilter::mipmapped, "Terrain filter wrap failed");
    press(0xd0);
    press(0xd0);
    press(0xd0);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::closed && !menu.active(), "Back selection failed");
    DeviceInput held_device;
    held_device.joystick_buttons[1] = true;
    menu.filter_devices(held_device);
    require(!held_device.joystick_buttons[1], "Held device button leaked after closing native options");
    held_device.mouse_buttons[0] = true;
    menu.filter_devices(held_device);
    require(!held_device.mouse_buttons[0], "Held mouse button leaked after closing native options");
    menu.filter_devices(held_device);
    held_device.joystick_buttons[1] = true;
    menu.filter_devices(held_device);
    require(held_device.joystick_buttons[1], "Fresh device button was suppressed after release");
    menu.open();
    for (unsigned row = 0; row < 15; ++row) {
        press(0xd0);
    }
    press(0x1c);
    press(0xcd);
    require(options.controller.left_deadzone > 7849, "Controller submenu deadzone failed");
    for (unsigned row = 0; row < 3; ++row) {
        press(0xd0);
    }
    press(0x1c);
    require(options.controller.invert_y, "Controller submenu inversion failed");
    press(0xd0);
    press(0xd0);
    press(0xcd);
    require(options.controller.layout == StickLayout::pilot &&
                options.controller.bindings[pad_fire_action] == PadControl::a_r2 &&
                options.controller.bindings[pad_special_action] == PadControl::b_l2 &&
                options.controller.bindings[pad_previous_weapon] == PadControl::x &&
                options.controller.bindings[pad_next_weapon] == PadControl::y,
            "Pilot layout lost original triggers or cycling");
    press(0xcb);
    press(0xd0);
    press(0xcd);
    require(options.controller.ground == GroundControls::aim, "Ground control selector failed");
    for (unsigned row = 0; row < 7; ++row) {
        press(0xd0);
    }
    press(0xcd);
    require(options.controller.bindings[pad_fire_action] != PadControl::a_r2, "Controller submenu binding failed");
    for (unsigned row = 0; row < 7; ++row) {
        press(0xd0);
    }
    press(0x1c);
    require(options.controller.left_deadzone == 7849 && !options.controller.invert_y &&
                options.controller.layout == StickLayout::twin &&
                options.controller.bindings[pad_fire_action] == PadControl::a_r2 &&
                options.controller.bindings[pad_special_action] == PadControl::b_l2 &&
                options.controller.bindings[pad_previous_weapon] == PadControl::l1 &&
                options.controller.bindings[pad_next_weapon] == PadControl::r1,
            "Controller reset failed");
    press(0x01);
    require(menu.active(), "Controller submenu cancellation closed native options");
    require(press(0x01) == NativeMenuChange::closed && !menu.active(), "Menu cancellation failed");
    menu.open({true, true, {true, false, false}});
    press(0xc8);
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::map, "Pause menu did not request the tactical map");
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::watch_replay, "Pause menu replay playback failed");
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::save_replay, "Pause menu replay export failed");
    menu.open({true, true, {true, false, false}});
    press(0xd0);
    press(0x1c);
    require(menu.take_preview_request() && !menu.take_preview_request(), "Missing or repeated slot preview");
    press(0xcd);
    require(menu.slot() == 1 && !menu.take_preview_request(), "Empty second slot lost");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::suspend, "Suspend to empty slot lost");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none, "Empty slot was loadable");
    press(0xc8);
    press(0xc8);
    press(0xcb);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none && press(0x1c) == NativeMenuChange::none,
            "Overwriting an occupied slot did not default to Cancel");
    press(0xd0);
    press(0x1c);
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::resume, "Confirmed load lost");
    press(0x01);
    press(0xd0);
    press(0x1c);
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::restart, "Confirmed restart lost");
    require(press(0x01) == NativeMenuChange::closed, "Pause did not resume gameplay");
    menu.open({false, false, {true, false, false}});
    press(0xc8);
    press(0xc8);
    press(0x1c);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none, "Frontend allowed suspend");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::resume, "Frontend load lost");
    menu.close();
    menu.open();
    for (unsigned row = 0; row < 16; ++row) {
        press(0xd0);
    }
    press(0x1c);
    press(0xcd);
    require(options.presentation.hud_scale == 125, "HUD size control failed");
    press(0xd0);
    press(0xcd);
    press(0xcd);
    require(options.presentation.text_scale == 150, "Text size control failed");
    press(0xd0);
    press(0xcb);
    require(options.presentation.camera_motion == 75, "Camera motion control failed");
    press(0xd0);
    press(0xcb);
    require(options.presentation.flashes == 75, "Flash control failed");
    press(0xd0);
    press(0x1c);
    require(original_presentation(options.presentation), "Accessibility reset failed");
    press(0x01);
    require(menu.active(), "Accessibility Back closed the root menu");
    press(0x01);
    require(!menu.active(), "Accessibility return did not close the menu");
}
}
int main(int argc, char** argv) {
    try {
        run();
        if (argc == 4 && std::string(argv[1]) == "--resources") {
            using namespace swiv3d;
            const auto globals = Archive::open(std::filesystem::path(argv[2]) / "GLOBAL.BD");
            host::NativeMenu menu;
            menu.open();
            host::NativeOptions options;
            KeyboardState keys{};
            keys[0xcd] = true;
            menu.update(keys, options);
            const auto frame = menu.render(globals, options);
            require(frame.pixels.size() == image_width * image_height &&
                        std::count(frame.pixels.begin(), frame.pixels.end(), std::uint8_t{24}) <
                            static_cast<int>(frame.pixels.size()),
                    "Native menu resource rendering is empty");
            menu.open({true, true, {true, false, false}});
            menu.show_slots();
            auto preview = frame;
            std::fill(preview.pixels.begin(), preview.pixels.end(), 63);
            menu.preview("Mission 1", std::move(preview));
            options.presentation.text_scale = maximum_overlay_scale;
            const auto slots = menu.render(globals, options);
            require(slots.pixels.at(250 * image_width + image_width / 2) == 255,
                    "Slot thumbnail missing with enlarged text");
            const auto empty = menu.update(keys, options);
            const auto blank = menu.render(globals, options);
            require(empty == host::NativeMenuChange::none && menu.slot() == 1 &&
                        *std::max_element(blank.pixels.begin(), blank.pixels.end()) < 64,
                    "Empty slot retained a stale preview");
            const std::filesystem::path output = argv[3];
            require(!std::filesystem::exists(output), "Native menu output must be fresh");
            std::ofstream ppm(output, std::ios::binary);
            ppm << "P6\n" << image_width << ' ' << image_height << "\n255\n";
            for (auto pixel : frame.pixels) {
                for (unsigned channel = 0; channel < 3; ++channel) {
                    const auto value = frame.palette[pixel * 3 + channel];
                    ppm.put(static_cast<char>((value << 2) | (value >> 4)));
                }
            }
            require(static_cast<bool>(ppm), "Cannot write native menu test frame");
        } else {
            require(argc == 1, "Expected --resources GAME OUTPUT.ppm");
        }
        std::cout << "Native menu tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
