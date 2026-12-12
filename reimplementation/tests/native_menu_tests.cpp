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
void run() {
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
    require(press(0xcd) == NativeMenuChange::settings && options.resolution == RenderResolution::r640x480 &&
                options.motion == MotionMode::smooth,
            "H700 preset failed");
    press(0xcb);
    require(options.resolution == RenderResolution::original && options.motion == MotionMode::original,
            "Original preset failed");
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
    for (unsigned row = 0; row < 13; ++row) {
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
    for (unsigned row = 0; row < 8; ++row) {
        press(0xd0);
    }
    press(0xcd);
    require(options.controller.bindings[6] != PadControl::a_r2, "Controller submenu binding failed");
    for (unsigned row = 0; row < 7; ++row) {
        press(0xd0);
    }
    press(0x1c);
    require(options.controller.left_deadzone == 7849 && !options.controller.invert_y &&
                options.controller.bindings[6] == PadControl::a_r2,
            "Controller reset failed");
    press(0x01);
    require(menu.active(), "Controller submenu cancellation closed native options");
    require(press(0x01) == NativeMenuChange::closed && !menu.active(), "Menu cancellation failed");
    menu.open();
    menu.session_actions({true, true});
    for (unsigned row = 0; row < 15; ++row) {
        press(0xd0);
    }
    press(0x1c);
    require(press(0x1c) == NativeMenuChange::suspend, "Native suspend action was lost");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::resume, "Native resume action was lost");
    press(0x01);
    press(0x01);
    menu.open();
    for (unsigned row = 0; row < 14; ++row) {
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
