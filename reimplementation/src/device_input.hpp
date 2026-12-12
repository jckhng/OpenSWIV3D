#pragma once

#include "swiv3d/controller.hpp"
#include <memory>
#ifdef SWIV3D_SDL_HOST
#include "controller_options.hpp"
#endif

namespace swiv3d::host {

enum class InputFocus { background, foreground };
enum class PointerMode { free, relative };

class DeviceInputHost {
public:
#ifdef SWIV3D_SDL_HOST
    DeviceInputHost();
    ~DeviceInputHost();
#endif
#ifdef SWIV3D_SDL_HOST
    DeviceInput poll(InputFocus focus, PointerMode pointer, const ControllerOptions& options = {});
#else
    DeviceInput poll(InputFocus focus, PointerMode pointer);
#endif

private:
#ifdef SWIV3D_SDL_HOST
    class Impl;
    std::unique_ptr<Impl> impl_;
#else
    int controller_ = -1;
    std::uint64_t next_probe_ = 0;
    bool mouse_control_ = false;
    int mouse_x_ = 0, mouse_y_ = 0;
#endif
};

}
