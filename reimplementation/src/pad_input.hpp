#pragma once

#include "native_input.hpp"
#include <utility>
#include "controller_options.hpp"

namespace swiv3d::host {

enum class InputMode { menu, gameplay, text, capture };
constexpr unsigned letter_scans[]{0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                  0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c};

class PadInput {
public:
    PadInput(NativeInput& inputs, const ControllerOptions& options) : inputs_(inputs), options_(options) {}
    void clear();
    void release_input();
    void block_controls();
    void input_mode(InputMode mode);
    void gameplay_bindings(const std::array<std::uint32_t, retained_binding_count>& bindings);
    void control(PadControl button, bool down);
    KeyboardState keys() const;
    void dispatched();
    bool take_pause() { return std::exchange(pause_requested_, false); }

private:
    void rebuild_pad();
    void queue(unsigned scan);
    unsigned selected_letter() const;
    InputDelivery delivery() const;
    NativeInput& inputs_;
    const ControllerOptions& options_;
    InputMode input_mode_ = InputMode::menu;
    bool pause_requested_ = false, pause_held_ = false;
    bool wheel_ = false;
    int character_ = 0;
    std::array<bool, pad_control_count> controls_{}, blocked_controls_{};
    std::array<std::uint32_t, retained_binding_count> gameplay_bindings_{
        {0xcb, 0xcd, 0xc8, 0xd0, 0x33, 0x34, 0x39, 0x32, 0xc9, 0xd1, 0x1d}};
};
}
