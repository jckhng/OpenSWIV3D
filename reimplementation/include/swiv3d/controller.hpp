#pragma once

#include <array>
#include <cstdint>

namespace swiv3d {

enum class StickLayout { pilot, twin };
enum class HelicopterControls { standard, camera };
enum class GroundControls { classic, drive, aim, vehicle, camera };

enum class ControllerKind : std::uint32_t { keyboard = 1, mouse, joystick, gamepad, direct_input, creative };

struct DeviceCapabilities {
    bool mouse = true;
    bool joystick = false;
};

// Earlier recordings only applied camera controls to the buggy and helicopter.
enum class CameraScope { all, buggy_and_helicopter };

struct TurretInput {
    int forward = 0;
    bool reset = false;
    HelicopterControls helicopter = HelicopterControls::standard;
    CameraScope scope = CameraScope::all;
};

// Original AXIS coordinates. Positive Y moves forward. Buttons use the original
// mouse (0x90..0x92) and joystick (0x93..0x96) virtual scan codes.
struct DeviceInput {
    std::array<int, 3> mouse{};
    std::array<int, 3> joystick{};
    std::array<bool, 3> mouse_buttons{};
    std::array<bool, 4> joystick_buttons{};
    bool joystick_connected = false;
    StickLayout stick_layout = StickLayout::pilot;
    GroundControls ground = GroundControls::classic;
    TurretInput turret;
};

}
