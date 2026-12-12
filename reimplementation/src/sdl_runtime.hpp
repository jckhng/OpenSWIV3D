#pragma once
#include <SDL.h>
#include <stdexcept>
#include <string>

namespace swiv3d::host {
inline std::runtime_error sdl_error(const char* action) {
    return std::runtime_error(std::string(action) + " - " + SDL_GetError());
}
class SdlSubsystem {
public:
    explicit SdlSubsystem(Uint32 flags) : flags_(flags) {
        SDL_SetMainReady();
        if (SDL_InitSubSystem(flags) != 0) {
            throw sdl_error("Cannot initialize SDL2");
        }
    }
    ~SdlSubsystem() { SDL_QuitSubSystem(flags_); }
    SdlSubsystem(const SdlSubsystem&) = delete;
    SdlSubsystem& operator=(const SdlSubsystem&) = delete;

private:
    Uint32 flags_;
};
}
