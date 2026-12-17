#pragma once

#include "swiv3d/controller.hpp"
#include <memory>
#include "controller_options.hpp"

namespace swiv3d::host {

enum class InputFocus { background, foreground };
enum class PointerMode { free, relative };

class DeviceInputHost {
public:
#ifdef SWIV3D_SDL_HOST
    DeviceInputHost();
    ~DeviceInputHost();
    void impact(int strength);
#else
    PadSample sample_controller();
#endif
    DeviceInput poll(InputFocus focus, PointerMode pointer, const ControllerOptions& options = {});

private:
#ifdef SWIV3D_SDL_HOST
    class Impl;
    std::unique_ptr<Impl> impl_;
#else
    PadSample pad_{};
    std::array<int, 3> axes_{};
    int right_y_ = 0;
    bool sampled_ = false;
    int controller_ = -1;
    std::uint64_t next_probe_ = 0;
    bool mouse_control_ = false;
    int mouse_x_ = 0, mouse_y_ = 0;
#endif
};

}
