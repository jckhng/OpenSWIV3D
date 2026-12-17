#include "pad_input.hpp"
#include <stdexcept>

namespace swiv3d::host {

InputDelivery PadInput::delivery() const {
    return input_mode_ == InputMode::gameplay ? InputDelivery::gameplay : InputDelivery::menu;
}
KeyboardState PadInput::keys() const {
    return inputs_.keys(delivery());
}
void PadInput::release_input() {
    pause_requested_ = pause_held_ = false;
    inputs_.reset(InputReset::wait_for_release);
    for (std::size_t index = 0; index < controls_.size(); ++index) {
        blocked_controls_[index] = blocked_controls_[index] || controls_[index];
    }
    wheel_ = false;
}
void PadInput::gameplay_bindings(const std::array<std::uint32_t, retained_binding_count>& bindings) {
    if (bindings == gameplay_bindings_) {
        return;
    }
    for (auto scan : bindings) {
        if (scan >= KeyboardState{}.size()) {
            throw std::runtime_error("Controller binding exceeds keyboard state");
        }
    }
    block_controls();
    gameplay_bindings_ = bindings;
}
void PadInput::input_mode(InputMode mode) {
    if (mode == input_mode_) {
        return;
    }
    block_controls();
    input_mode_ = mode;
    inputs_.reset(InputSource::text, InputReset::discard);
    wheel_ = false;
}
void PadInput::dispatched() {
    inputs_.dispatched(delivery());
}

void PadInput::clear() {
    inputs_.reset(InputReset::discard);
    pause_requested_ = pause_held_ = false;
    controls_.fill(false);
    blocked_controls_.fill(false);
    wheel_ = false;
}
void PadInput::block_controls() {
    pause_requested_ = pause_held_ = false;
    for (std::size_t index = 0; index < controls_.size(); ++index) {
        blocked_controls_[index] = blocked_controls_[index] || controls_[index];
    }
    inputs_.reset(InputSource::controller, InputReset::discard);
}
void PadInput::queue(unsigned scan) {
    inputs_.push(InputSource::text, scan, true);
    inputs_.push(InputSource::text, scan, false);
}
unsigned PadInput::selected_letter() const {
    return character_ < 26 ? letter_scans[character_] : character_ == 35 ? 0x0b : 0x02 + character_ - 26;
}
void PadInput::control(PadControl button, bool down) {
    const auto index = static_cast<std::size_t>(button);
    if (controls_[index] == down) {
        return;
    }
    controls_[index] = down;
    if (!down) {
        blocked_controls_[index] = false;
    }
    if (blocked_controls_[index]) {
        return;
    }
    if (input_mode_ == InputMode::text) {
        if (!down) {
            return;
        }
        if (button == PadControl::up || button == PadControl::down) {
            if (wheel_) {
                queue(0x0e);
            }
            const int direction = button == PadControl::up ? 1 : -1;
            character_ = wheel_ ? (character_ + direction + 36) % 36 : 0;
            queue(selected_letter());
            wheel_ = true;
        } else if (button == PadControl::a || button == PadControl::right) {
            character_ = 0;
            queue(selected_letter());
            wheel_ = true;
        } else if (button == PadControl::x || button == PadControl::left) {
            queue(0x0e);
            wheel_ = false;
        } else if (button == PadControl::start) {
            queue(0x1c);
        } else if (button == PadControl::b) {
            queue(0x01);
        }
        return;
    }
    rebuild_pad();
}
void PadInput::rebuild_pad() {
    auto physical = controls_;
    for (std::size_t index = 0; index < physical.size(); ++index) {
        physical[index] = physical[index] && !blocked_controls_[index];
    }
    KeyboardState keys{};
    const auto held = [&](PadControl source) { return pad_control_held(source, physical); };
    const auto put = [&](unsigned scan, bool down) {
        if (scan != 0 && down) {
            keys.at(scan) = true;
        }
    };
    if (input_mode_ == InputMode::gameplay) {
        for (std::size_t action = 0; action < retained_binding_count; ++action) {
            put(gameplay_bindings_[action], held(options_.bindings[action]));
        }
        const bool pause = held(options_.bindings[pad_pause_action]);
        if (pause && !pause_held_) { pause_requested_ = true; }
        pause_held_ = pause;
        put(0x01, held(options_.bindings[pad_abort_action]));
    } else if (input_mode_ != InputMode::text) {
        put(0x1c, held(PadControl::start));
        put(0x01, held(PadControl::b));
        if (input_mode_ != InputMode::capture) {
            put(0xc8, held(PadControl::up));
            put(0xd0, held(PadControl::down));
            put(0xcb, held(PadControl::left));
            put(0xcd, held(PadControl::right));
            put(0x1c, held(PadControl::a));
            put(0x0e, held(PadControl::x));
        }
    }
    for (unsigned scan = 0; scan < keys.size(); ++scan) {
        inputs_.push(InputSource::controller, scan, keys[scan]);
    }
}

}
