#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <Xinput.h>

#include "device_input.hpp"

#include <algorithm>

namespace swiv3d::host {
namespace {
constexpr std::uint64_t probe_interval_ms = 1000;
constexpr unsigned controller_count = 4;

}
PadSample DeviceInputHost::sample_controller() {
    XINPUT_STATE state{};
    if (controller_ >= 0 && XInputGetState(controller_,&state) != ERROR_SUCCESS) {
        controller_ = -1;
        next_probe_ = 0;
    }
    const auto now = GetTickCount64();
    if (controller_ < 0 && now >= next_probe_) {
        for (unsigned index = 0; index < controller_count; ++index) {
            if (XInputGetState(index,&state) == ERROR_SUCCESS) { controller_ = static_cast<int>(index); break; }
        }
        next_probe_ = now + probe_interval_ms;
    }
    sampled_ = true;
    pad_ = {};
    if (controller_ < 0) {
        return pad_;
    }
    const auto& pad = state.Gamepad;
    axes_ = {pad.sThumbLX, pad.sThumbLY, pad.sThumbRX};
    right_y_ = pad.sThumbRY;
    pad_.connected = true;
    pad_.back = (pad.wButtons & XINPUT_GAMEPAD_BACK) != 0;
    const auto set = [&](PadControl key, bool down) { pad_.held[static_cast<std::size_t>(key)] = down; };
    set(PadControl::a, (pad.wButtons & XINPUT_GAMEPAD_A) != 0);
    set(PadControl::b, (pad.wButtons & XINPUT_GAMEPAD_B) != 0);
    set(PadControl::x, (pad.wButtons & XINPUT_GAMEPAD_X) != 0);
    set(PadControl::y, (pad.wButtons & XINPUT_GAMEPAD_Y) != 0);
    set(PadControl::l1, (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
    set(PadControl::r1, (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    set(PadControl::start, (pad.wButtons & XINPUT_GAMEPAD_START) != 0);
    set(PadControl::l3, (pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) != 0);
    set(PadControl::r3, (pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
    set(PadControl::left, (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0);
    set(PadControl::right, (pad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0);
    set(PadControl::up, (pad.wButtons & XINPUT_GAMEPAD_DPAD_UP) != 0);
    set(PadControl::down, (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0);
    set(PadControl::l2, pad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
    set(PadControl::r2, pad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
    return pad_;
}

DeviceInput DeviceInputHost::poll(InputFocus focus, PointerMode pointer_mode, const ControllerOptions& options) {
    const bool focused = focus == InputFocus::foreground;
    const bool mouse_control = pointer_mode == PointerMode::relative;
    if (!sampled_) {
        sample_controller();
    }
    sampled_ = false;
    DeviceInput result;
    result.joystick_connected = pad_.connected;
    if (focused && result.joystick_connected) {
        // XInput's positive Y points up. The shared adapter expects SDL's opposite orientation.
        auto settings = options;
        settings.invert_y = !settings.invert_y;
        result.stick_layout = options.layout;
        result.ground = options.ground;
        result.joystick = controller_axes(axes_, settings);
        result.turret = turret_input(right_y_, pad_control_held(PadControl::r3, pad_.held), options);
        result.joystick_buttons = {{pad_control_held(PadControl::a_r2, pad_.held),
                                    pad_control_held(PadControl::b_l2, pad_.held),
                                    pad_control_held(PadControl::x, pad_.held),
                                    pad_control_held(PadControl::y, pad_.held)}};
    }
    POINT point{};
    if (focused && mouse_control && GetCursorPos(&point)) {
        if (mouse_control_) {
            result.mouse = {std::clamp(static_cast<int>(point.x) - mouse_x_,-128,128),
                            std::clamp(mouse_y_ - static_cast<int>(point.y),-128,128),0};
        }
        mouse_control_ = false;
        RECT area{};
        const auto handle = GetForegroundWindow();
        if (GetClientRect(handle,&area)) {
            POINT centre{area.right / 2,area.bottom / 2};
            if (ClientToScreen(handle,&centre) && SetCursorPos(centre.x,centre.y)) {
                mouse_x_ = centre.x; mouse_y_ = centre.y; mouse_control_ = true;
            }
        }
    } else { mouse_control_ = false; }
    if (focused) {
        result.mouse_buttons = {{(GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0,
                                 (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0,
                                 (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0}};
    }
    return result;
}
}
