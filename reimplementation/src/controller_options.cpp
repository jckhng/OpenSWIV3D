#include "controller_options.hpp"
#include <algorithm>
#include <stdexcept>

namespace swiv3d::host {
namespace {
constexpr std::array<const char*, pad_control_count> tokens{"none", "a",     "b",    "x",     "y",    "l1",
                                                            "r1",   "start", "left", "right", "up",   "down",
                                                            "l2",   "r2",    "l3",   "r3",    "a_r2", "b_l2", "a_triggers"};
constexpr std::array<const char*, pad_control_count> names{
    "None",    "A",    "B",      "X",  "Y",  "L1", "R1", "Start", "D-left",
    "D-right", "D-up", "D-down", "LT", "RT", "L3", "R3", "A/RT",  "B/LT", "A/LT/RT"};
int stick(int raw, int deadzone) {
    const int value = std::clamp(raw, minimum_stick, maximum_stick);
    if (value >= -deadzone && value <= deadzone) {
        return 0;
    }
    const int extent = value < 0 ? -minimum_stick : maximum_stick;
    const int magnitude = value < 0 ? -value : value;
    const int result = (magnitude - deadzone) * normalized_axis_limit / (extent - deadzone);
    return value < 0 ? -result : result;
}
}

void set_stick_layout(ControllerOptions& options, StickLayout layout) {
    auto& left = options.bindings[pad_strafe_left];
    auto& right = options.bindings[pad_strafe_right];
    auto& previous = options.bindings[pad_previous_weapon];
    auto& next = options.bindings[pad_next_weapon];
    // Swap the two stock pairs together, leaving custom button assignments alone.
    const bool pilot = left == PadControl::l1 && right == PadControl::r1 &&
                       previous == PadControl::x && next == PadControl::y;
    const bool twin = left == PadControl::x && right == PadControl::y &&
                      previous == PadControl::l1 && next == PadControl::r1;
    if ((layout == StickLayout::twin && pilot) || (layout == StickLayout::pilot && twin)) {
        std::swap(left, previous);
        std::swap(right, next);
    }
    options.layout = layout;
}

void validate_controller_options(const ControllerOptions& options) {
    if (options.left_deadzone < 0 || options.left_deadzone > maximum_deadzone || options.right_deadzone < 0 ||
        options.right_deadzone > maximum_deadzone) {
        throw std::runtime_error("Controller deadzone is outside the supported range");
    }
    for (auto binding : options.bindings) {
        pad_control_token(binding);
    }
}
const char* pad_control_token(PadControl control) {
    return tokens.at(static_cast<std::size_t>(control));
}
const char* pad_control_name(PadControl control) {
    return names.at(static_cast<std::size_t>(control));
}
PadControl parse_pad_control(const std::string& token) {
    const auto found = std::find(tokens.begin(), tokens.end(), token);
    if (found == tokens.end()) {
        throw std::runtime_error("Unsupported controller binding");
    }
    return static_cast<PadControl>(found - tokens.begin());
}
bool pad_control_held(PadControl control, const std::array<bool, pad_control_count>& physical) {
    if (control == PadControl::none) {
        return false;
    }
    if (control == PadControl::a_triggers) {
        return physical[static_cast<std::size_t>(PadControl::l2)] || pad_control_held(PadControl::a_r2, physical);
    }
    if (control == PadControl::a_r2) {
        return physical[static_cast<std::size_t>(PadControl::a)] ||
               physical[static_cast<std::size_t>(PadControl::r2)];
    }
    if (control == PadControl::b_l2) {
        return physical[static_cast<std::size_t>(PadControl::b)] ||
               physical[static_cast<std::size_t>(PadControl::l2)];
    }
    return physical.at(static_cast<std::size_t>(control));
}
TurretInput turret_input(int forward, bool clicked, const ControllerOptions& options) {
    if (options.layout != StickLayout::twin ||
        (options.ground != GroundControls::drive && options.ground != GroundControls::vehicle &&
         options.helicopter != HelicopterControls::camera)) { return {}; }
    const auto& bindings = options.bindings;
    return {stick(forward, options.right_deadzone) * (options.invert_right_y ? -1 : 1),
            clicked && std::find(bindings.begin(), bindings.end(), PadControl::r3) == bindings.end(), options.helicopter};
}

std::array<int, 3> controller_axes(const std::array<int, 3>& raw, const ControllerOptions& options) {
    validate_controller_options(options);
    return {{stick(raw[0], options.left_deadzone) * (options.invert_x ? -1 : 1),
             stick(raw[1], options.left_deadzone) * (options.invert_y ? 1 : -1),
             stick(raw[2], options.right_deadzone) * (options.invert_right_x ? -1 : 1)}};
}

}
