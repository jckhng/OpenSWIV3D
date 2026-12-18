#include "../src/window.hpp"
#include "../src/audio_output.hpp"
#include "../src/device_audio.hpp"
#include "../src/device_input.hpp"
#include <SDL.h>
#include <iostream>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
void key(SDL_Scancode scan, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.keysym.scancode = scan;
    require(SDL_PushEvent(&event) == 1, "Cannot inject keyboard event");
}
void button(SDL_GameControllerButton button, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    event.cbutton.button = button;
    require(SDL_PushEvent(&event) == 1, "Cannot inject controller event");
}
void run() {
    using namespace swiv3d;
    using namespace swiv3d::host;
    NativeOptions options;
    options.window_width = 640;
    options.window_height = 480;
    Window window(options);
    window.escape_action(EscapeAction::forward);
    require(window.poll(), "SDL2 window closed during initialization");
    window.input_mode(InputMode::gameplay);
    key(SDL_SCANCODE_SPACE, true);
    key(SDL_SCANCODE_SPACE, false);
    window.poll();
    require(window.keys()[0x39], "A short fire tap disappeared within one poll");
    window.dispatched();
    window.dispatched();
    key(SDL_SCANCODE_UP, true);
    key(SDL_SCANCODE_A, true);
    require(window.poll() && window.keys()[0xc8] && window.keys()[0x1e], "SDL2 DOS scancode translation failed");
    window.dispatched();
    key(SDL_SCANCODE_UP, false);
    key(SDL_SCANCODE_A, false);
    window.poll();
    require(!window.keys()[0xc8] && !window.keys()[0x1e], "SDL2 key release was lost");
    window.input_mode(InputMode::menu);
    button(SDL_CONTROLLER_BUTTON_A, true);
    window.poll();
    require(window.keys()[0x1c], "Controller menu confirm failed");
    window.dispatched();
    button(SDL_CONTROLLER_BUTTON_A, false);
    window.poll();
    window.input_mode(InputMode::gameplay);
    button(SDL_CONTROLLER_BUTTON_A, true);
    button(SDL_CONTROLLER_BUTTON_DPAD_UP, true);
    window.poll();
    require(window.keys()[0x39] && window.keys()[0xc8], "D-pad-only gameplay controls failed");
    button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true);
    window.poll();
    require(window.keys()[0xc9] && !window.keys()[0x33], "LB failed to select the previous weapon");
    window.dispatched();
    button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false);
    button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true);
    window.poll();
    require(window.keys()[0xd1] && !window.keys()[0x34] && !window.keys()[0xc9],
            "RB failed to select the next weapon");
    window.dispatched();
    button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, false);
    window.poll();
    SDL_Event axis{};
    axis.type = SDL_JOYAXISMOTION;
    axis.jaxis.which = -1;
    axis.jaxis.axis = 0;
    axis.jaxis.value = -32768;
    SDL_PushEvent(&axis);
    window.poll();
    require(window.keys()[0xcb], "Raw joystick menu/gameplay navigation failed");
    window.dispatched();
    axis.jaxis.value = 0;
    SDL_PushEvent(&axis);
    window.poll();
    require(!window.keys()[0xcb], "Raw joystick navigation release failed");
    button(SDL_CONTROLLER_BUTTON_A, false);
    button(SDL_CONTROLLER_BUTTON_DPAD_UP, false);
    window.poll();
    window.input_mode(InputMode::text);
    button(SDL_CONTROLLER_BUTTON_A, true);
    window.poll();
    require(window.keys()[0x1e] && !window.keys()[0x39], "D-pad name entry failed");
    window.dispatched();
    require(!window.keys()[0x1e], "Text input did not emit a release edge");
    window.dispatched();
    button(SDL_CONTROLLER_BUTTON_DPAD_UP, true);
    window.poll();
    require(window.keys()[0x0e], "Name wheel did not replace its previous letter");
    window.dispatched();
    require(window.keys()[0x30], "Name wheel did not advance to the next letter");
    window.dispatched();
    window.dispatched();
    button(SDL_CONTROLLER_BUTTON_START, true);
    window.poll();
    require(window.keys()[0x1c], "Controller name confirmation failed");
    SDL_Event event{};
    event.type = SDL_WINDOWEVENT;
    event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    SDL_PushEvent(&event);
    window.poll();
    require(!window.focused() && window.keys() == KeyboardState{} && window.take_time_reset(),
            "Focus loss left controls held");
    event.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
    SDL_PushEvent(&event);
    window.poll();
    require(window.focused(), "Focus regain failed");
    button(SDL_CONTROLLER_BUTTON_BACK,true); window.poll();
    require(window.take_native_menu_request() && !window.keys()[0x01],"Select leaked into game cancellation");
    require(!window.take_native_menu_request(),"Native menu request was retained twice");
    button(SDL_CONTROLLER_BUTTON_BACK,false); window.poll();
    window.escape_action(EscapeAction::native_menu);
    key(SDL_SCANCODE_ESCAPE, true);
    require(window.poll() && window.take_native_menu_request() && !window.keys()[0x01],
            "Escape reached the DOS abort prompt instead of the native menu");
    window.escape_action(EscapeAction::forward);
    SDL_Event repeat{};
    repeat.type = SDL_KEYDOWN;
    repeat.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
    repeat.key.repeat = 1;
    SDL_PushEvent(&repeat);
    require(window.poll() && !window.take_native_menu_request() && !window.keys()[0x01],
            "Held Escape dismissed the native menu");
    key(SDL_SCANCODE_ESCAPE, false);
    window.poll();
    key(SDL_SCANCODE_ESCAPE,true); window.poll(); window.release_input();
    key(SDL_SCANCODE_ESCAPE,true); window.poll();
    require(!window.keys()[0x01],"Held close key leaked after native menu dismissal");
    key(SDL_SCANCODE_ESCAPE,false); window.poll();
    key(SDL_SCANCODE_ESCAPE,true); window.poll();
    require(window.keys()[0x01],"Released close key did not become available again");
    key(SDL_SCANCODE_ESCAPE,false); window.poll();
    SDL_Event shortcut{};
    shortcut.type=SDL_KEYDOWN; shortcut.key.keysym.scancode=SDL_SCANCODE_N; shortcut.key.keysym.mod=KMOD_ALT;
    SDL_PushEvent(&shortcut); window.poll();
    require(window.take_native_menu_request() && !window.keys()[0x31],"Alt+N leaked into pilot typing");
    auto configured=window.options();
    configured.audio.music=60; configured.motion=MotionMode::smooth;
    configured.resolution=RenderResolution::r640x480; configured.draw_distance=DrawDistance::extended;
    window.configure(configured);
    const auto applied=window.options();
    require(applied.audio.music==60 && applied.motion==MotionMode::smooth && applied.resolution==RenderResolution::r640x480 &&
            applied.draw_distance==DrawDistance::extended,"Native menu settings did not reach the live window");
    window.release_input();
    window.input_mode(InputMode::gameplay);
    key(SDL_SCANCODE_SPACE, true);
    key(SDL_SCANCODE_SPACE, false);
    key(SDL_SCANCODE_SPACE, true);
    key(SDL_SCANCODE_SPACE, false);
    window.poll();
    for (bool expected : {true, false, true, false}) {
        require(window.keys()[0x39] == expected, "Repeated coalesced fire taps lost edges");
        window.dispatched();
    }
    auto mapping = window.options();
    mapping.controller.bindings[6] = PadControl::y;
    window.configure(mapping);
    std::array<std::uint32_t, 11> bindings{
        {0xcb, 0xcd, 0xc8, 0xd0, 0x33, 0x34, 0x25, 0x32, 0xc9, 0xd1, 0x1d}};
    window.gameplay_bindings(bindings);
    button(SDL_CONTROLLER_BUTTON_A, true);
    button(SDL_CONTROLLER_BUTTON_A, false);
    window.poll();
    require(!window.keys()[0x25] && !window.keys()[0x39], "Old fire binding remained active");
    button(SDL_CONTROLLER_BUTTON_Y, true);
    button(SDL_CONTROLLER_BUTTON_Y, false);
    window.poll();
    require(window.keys()[0x25] && !window.keys()[0x39],
            "Custom controller action ignored the retained pilot binding");
    window.dispatched();
    window.dispatched();
    mapping.controller.bindings[6] = PadControl::a_r2;
    window.configure(mapping);
    for (auto trigger : {SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT}) {
        SDL_Event pull{};
        pull.type = SDL_CONTROLLERAXISMOTION;
        pull.caxis.axis = trigger;
        pull.caxis.value = 32767;
        SDL_PushEvent(&pull);
        window.poll();
        require(window.keys()[0x25] == (trigger == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) &&
                    window.keys()[0x32] == (trigger == SDL_CONTROLLER_AXIS_TRIGGERLEFT),
                "Trigger action ignored pilot remap");
        window.dispatched();
        pull.caxis.value = 0;
        SDL_PushEvent(&pull);
        window.poll();
        require(!window.keys()[0x25] && !window.keys()[0x32], "Released trigger remained active");
        window.dispatched();
    }
    window.input_mode(InputMode::menu);
    key(SDL_SCANCODE_A, true);
    key(SDL_SCANCODE_A, false);
    key(SDL_SCANCODE_B, true);
    key(SDL_SCANCODE_B, false);
    window.poll();
    require(window.keys()[0x1e] && !window.keys()[0x30], "Coalesced name keys merged");
    window.dispatched();
    require(!window.keys()[0x1e] && window.keys()[0x30], "A queued name key disappeared");
    window.dispatched();
    window.dispatched();
    SDL_Event lost{};
    lost.type = SDL_WINDOWEVENT;
    lost.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    SDL_PushEvent(&lost);
    key(SDL_SCANCODE_SPACE, true);
    key(SDL_SCANCODE_SPACE, false);
    lost.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
    SDL_PushEvent(&lost);
    window.poll();
    require(window.keys() == KeyboardState{}, "Background input leaked after focus regain");
    window.input_mode(InputMode::gameplay);
    button(SDL_CONTROLLER_BUTTON_A, true);
    window.poll();
    require(window.keys()[0x25], "Controller press was lost before removal");
    SDL_Event removed{};
    removed.type = SDL_CONTROLLERDEVICEREMOVED;
    SDL_PushEvent(&removed);
    window.poll();
    require(window.keys() == KeyboardState{}, "Controller removal left queued or held input");
    button(SDL_CONTROLLER_BUTTON_A, true);
    button(SDL_CONTROLLER_BUTTON_A, false);
    window.poll();
    require(window.keys()[0x25], "A reconnected controller did not accept a fresh press");
    window.dispatched();
    window.dispatched();
    MissionFrame frame;
    frame.pixels.resize(static_cast<std::size_t>(frame.size.width) * frame.size.height, 1);
    frame.palette[3] = 63;
    window.present(frame);
    DeviceInputHost devices;
#if SDL_VERSION_ATLEAST(2, 0, 14)
    if (SDL_NumJoysticks() == 0) {
#if SDL_VERSION_ATLEAST(2, 24, 0)
        Uint16 motor = 0;
        SDL_VirtualJoystickDesc desc{};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.naxes = SDL_CONTROLLER_AXIS_MAX;
        desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        desc.userdata = &motor;
        desc.Rumble = [](void* target, Uint16 low, Uint16) {
            *static_cast<Uint16*>(target) = low;
            return 0;
        };
        const int index = SDL_JoystickAttachVirtualEx(&desc);
#else
        const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                                    SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
#endif
        require(index >= 0, "Could not attach virtual controller");
        auto* pad = SDL_JoystickOpen(index);
        require(pad && SDL_IsGameController(index), "Virtual gamepad did not map to SDL2");
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTX, -32768);
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTY, -32768);
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX, 32767);
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY, -32768);
        SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSTICK, 1);
        const auto sticks = devices.poll(InputFocus::foreground, PointerMode::free);
        require(sticks.turret.forward == 128 && sticks.turret.reset, "SDL2 turret input lost");
        ControllerOptions custom;
        custom.helicopter = HelicopterControls::camera;
        custom.ground = GroundControls::aim;
        custom.bindings[pad_fire_action] = PadControl::r3;
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY, 32767);
        const auto rear = devices.poll(InputFocus::foreground, PointerMode::free, custom);
        require(rear.turret.helicopter == HelicopterControls::camera, "Camera flight depended on ground controls");
        require(rear.turret.forward == -128 && !rear.turret.reset, "Rear aim or custom R3 binding lost");
        custom.invert_right_y = true;
        const auto inverted = devices.poll(InputFocus::foreground, PointerMode::free, custom);
        require(inverted.turret.forward == 128 && !inverted.turret.reset && inverted.joystick == rear.joystick,
                "SDL2 inverted look affected movement, pan or R3");
        SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY, -32768);
        require(devices.poll(InputFocus::foreground, PointerMode::free, custom).turret.forward == -128,
                "SDL2 inverted look lost the negative endpoint");
        require(sticks.stick_layout == StickLayout::twin && sticks.ground == GroundControls::drive &&
                    sticks.joystick == std::array<int, 3>{-128, 128, 128},
                "SDL2 twin-stick axis order, range or orientation changed");
#if SDL_VERSION_ATLEAST(2, 24, 0)
        devices.impact(10);
        require(motor == 0, "Distant impact moved the controller");
        devices.impact(100);
        require(motor > 0 && motor < 12000, "Missing or excessive impact rumble");
        devices.poll(InputFocus::background, PointerMode::free);
        require(motor == 0, "Rumble persisted in the background");
#endif
        SDL_JoystickClose(pad);
        SDL_JoystickDetachVirtual(index);
        require(!devices.poll(InputFocus::foreground, PointerMode::free).joystick_connected,
                "Detached controller still supplies movement");
    }
#endif
    const auto input = devices.poll(InputFocus::background, PointerMode::free);
    require(input.joystick == std::array<int, 3>{} && input.joystick_buttons == std::array<bool, 4>{},
            "Background device input was active");
    AudioOutput audio;
    audio.playback(AudioPlayback::paused);
    // A loading stall can leave more than 250 ms of audio due at once. The next
    // submission must complete even when the device is not draining its queue.
    constexpr auto stereo_rate = detail::device_audio_rate * 2;
    audio.submit(std::vector<std::int16_t>(stereo_rate / 2));
    audio.submit(std::vector<std::int16_t>(stereo_rate / mission_tick_rate));
    audio.clear();
    for (unsigned tick = 0; tick < mission_tick_rate; ++tick) {
        audio.submit(std::vector<std::int16_t>(stereo_rate / mission_tick_rate));
    }
    audio.playback(AudioPlayback::playing);
    event = {};
    event.type = SDL_QUIT;
    SDL_PushEvent(&event);
    require(!window.poll(), "SDL2 quit was ignored");
}
}
int main() {
    try {
        run();
        std::cout << "SDL2 injected host checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
