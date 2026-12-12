#include "../src/window.hpp"
#include "../src/audio_output.hpp"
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
    require(window.keys()[0x33], "Controller strafe failed");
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
    const auto input = devices.poll(InputFocus::background, PointerMode::free);
    require(input.joystick == std::array<int, 3>{} && input.joystick_buttons == std::array<bool, 4>{},
            "Background device input was active");
    AudioOutput audio;
    audio.playback(AudioPlayback::paused);
    audio.submit(std::vector<std::int16_t>(2400));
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
