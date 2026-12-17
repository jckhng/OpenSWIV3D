#include "device_input.hpp"
#include "sdl_runtime.hpp"
#include <algorithm>

namespace swiv3d::host {
class DeviceInputHost::Impl {
public:
    Impl() {
        char* base = SDL_GetBasePath();
        if (base) {
            const std::string path = std::string(base) + "gamecontrollerdb.txt";
            SDL_GameControllerAddMappingsFromFile(path.c_str());
            SDL_free(base);
        }
    }
    ~Impl() { close(); }
    void impact(int strength) {
#if SDL_VERSION_ATLEAST(2, 0, 9)
        if (!joystick_ || strength < 25 || !SDL_JoystickGetAttached(joystick_)) {
            return;
        }
        const auto now = SDL_GetTicks();
        constexpr Uint32 cooldown_ms = 125, duration_ms = 65;
        if (rumbling_ && now - last_impact_ < cooldown_ms) {
            return;
        }
        last_impact_ = now;
        constexpr int max_low_motor = 11000;
        const auto low = static_cast<Uint16>(max_low_motor * std::min(strength, 100) / 100);
        rumbling_ = SDL_JoystickRumble(joystick_, low, low / 4, duration_ms) == 0;
#else
        (void)strength;
#endif
    }
    DeviceInput poll(InputFocus focus, PointerMode pointer, const ControllerOptions& options) {
        DeviceInput result;
        if (joystick_ && !SDL_JoystickGetAttached(joystick_)) {
            close();
            next_probe_ = 0;
        }
        const auto frequency = SDL_GetPerformanceFrequency(), counter = SDL_GetPerformanceCounter();
        const auto now = counter / frequency * 1000 + counter % frequency * 1000 / frequency;
        if (!joystick_ && now >= next_probe_) {
            for (int index = 0; index < SDL_NumJoysticks(); ++index) {
                if (SDL_IsGameController(index)) {
                    controller_ = SDL_GameControllerOpen(index);
                    if (controller_) {
                        joystick_ = SDL_GameControllerGetJoystick(controller_);
                    }
                } else {
                    joystick_ = SDL_JoystickOpen(index);
                }
                if (joystick_) {
                    break;
                }
            }
            next_probe_ = now + 1000;
        }
        SDL_GameControllerUpdate();
        SDL_JoystickUpdate();
        result.joystick_connected = joystick_ != nullptr;
        const bool foreground = focus == InputFocus::foreground;
#if SDL_VERSION_ATLEAST(2, 0, 9)
        if (!foreground && joystick_ && rumbling_) {
            SDL_JoystickRumble(joystick_, 0, 0, 0);
            rumbling_ = false;
        }
#endif
        if (foreground && joystick_) {
            if (controller_) {
                result.joystick =
                    controller_axes({{SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_LEFTX),
                                      SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_LEFTY),
                                      SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_RIGHTX)}},
                                    options);
                const auto button = [&](SDL_GameControllerButton value) {
                    return SDL_GameControllerGetButton(controller_, value) != 0;
                };
                result.stick_layout = options.layout;
                result.ground = options.ground;
                result.turret = turret_input(SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_RIGHTY),
                                             button(SDL_CONTROLLER_BUTTON_RIGHTSTICK), options);
                // Normalize before reversing SDL's asymmetric signed range.
                result.turret.forward = -result.turret.forward;
                // Twin stick receives D-pad actions through the pilot's digital bindings.
                if (options.layout == StickLayout::pilot) {
                    if (button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) {
                        result.joystick[0] = -128;
                    }
                    if (button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) {
                        result.joystick[0] = 128;
                    }
                    if (button(SDL_CONTROLLER_BUTTON_DPAD_UP)) {
                        result.joystick[1] = 128;
                    }
                    if (button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) {
                        result.joystick[1] = -128;
                    }
                }
                result.joystick_buttons = {
                    {button(SDL_CONTROLLER_BUTTON_A) ||
                         SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > trigger_threshold,
                     button(SDL_CONTROLLER_BUTTON_B) ||
                         SDL_GameControllerGetAxis(controller_, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > trigger_threshold,
                     button(SDL_CONTROLLER_BUTTON_X), button(SDL_CONTROLLER_BUTTON_Y)}};
            } else {
                const auto axis = [&](int index) {
                    return index < SDL_JoystickNumAxes(joystick_) ? SDL_JoystickGetAxis(joystick_, index) : 0;
                };
                result.joystick = controller_axes({{axis(0), axis(1), axis(2)}}, options);
                const auto hat =
                    SDL_JoystickNumHats(joystick_) > 0 ? SDL_JoystickGetHat(joystick_, 0) : SDL_HAT_CENTERED;
                if ((hat & SDL_HAT_LEFT) != 0) {
                    result.joystick[0] = -128;
                }
                if ((hat & SDL_HAT_RIGHT) != 0) {
                    result.joystick[0] = 128;
                }
                if ((hat & SDL_HAT_UP) != 0) {
                    result.joystick[1] = 128;
                }
                if ((hat & SDL_HAT_DOWN) != 0) {
                    result.joystick[1] = -128;
                }
                for (int index = 0; index < std::min(4, SDL_JoystickNumButtons(joystick_)); ++index) {
                    result.joystick_buttons[index] = SDL_JoystickGetButton(joystick_, index) != 0;
                }
            }
        }
        const bool relative = foreground && pointer == PointerMode::relative;
        if (relative != relative_) {
            if (SDL_SetRelativeMouseMode(relative ? SDL_TRUE : SDL_FALSE) != 0 && relative) {
                throw sdl_error("Cannot enable relative mouse input");
            }
            relative_ = relative;
            SDL_GetRelativeMouseState(nullptr, nullptr);
        }
        int x = 0, y = 0;
        const auto buttons = SDL_GetRelativeMouseState(&x, &y);
        if (relative) {
            result.mouse = {std::clamp(x, -128, 128), std::clamp(-y, -128, 128), 0};
        }
        if (foreground) {
            result.mouse_buttons = {{(buttons & SDL_BUTTON_LMASK) != 0, (buttons & SDL_BUTTON_RMASK) != 0,
                                     (buttons & SDL_BUTTON_MMASK) != 0}};
        }
        return result;
    }

private:
    void close() {
        if (controller_) {
            SDL_GameControllerClose(controller_);
        } else if (joystick_) {
            SDL_JoystickClose(joystick_);
        }
        rumbling_ = false;
        controller_ = nullptr;
        joystick_ = nullptr;
    }
    SdlSubsystem runtime_{SDL_INIT_GAMECONTROLLER};
    SDL_GameController* controller_ = nullptr;
    SDL_Joystick* joystick_ = nullptr;
    std::uint64_t next_probe_ = 0;
    bool relative_ = false;
    bool rumbling_ = false;
    Uint32 last_impact_ = 0;
};
DeviceInputHost::DeviceInputHost() : impl_(std::make_unique<Impl>()) {}
DeviceInputHost::~DeviceInputHost() = default;
void DeviceInputHost::impact(int strength) { impl_->impact(strength); }
DeviceInput DeviceInputHost::poll(InputFocus focus, PointerMode pointer, const ControllerOptions& options) {
    return impl_->poll(focus, pointer, options);
}
}
