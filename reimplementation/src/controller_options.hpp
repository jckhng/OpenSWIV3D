#pragma once

#include "swiv3d/controller.hpp"
#include <array>
#include <cstddef>
#include <string>

namespace swiv3d::host {

enum class PadControl {
    none,
    a,
    b,
    x,
    y,
    l1,
    r1,
    start,
    left,
    right,
    up,
    down,
    l2,
    r2,
    l3,
    r3,
    a_r2,
    b_l2,
    a_triggers,
    count
};
constexpr auto pad_control_count = static_cast<std::size_t>(PadControl::count);
constexpr std::size_t retained_binding_count = 11;
constexpr std::size_t pad_action_count = retained_binding_count + 2;
constexpr std::size_t pad_strafe_left = 4, pad_strafe_right = 5;
constexpr std::size_t pad_fire_action = 6, pad_special_action = 7;
constexpr std::size_t pad_previous_weapon = 8, pad_next_weapon = 9;
constexpr std::size_t pad_pause_action = retained_binding_count,
                      pad_abort_action = retained_binding_count + 1;
constexpr int maximum_stick = 32767, minimum_stick = -32768, maximum_deadzone = 30000;
constexpr int trigger_threshold = 3855;
constexpr int normalized_axis_limit = 128;
constexpr std::array<const char*, pad_action_count> pad_action_keys{
    "left",    "right",           "forward",     "backward", "strafe_left", "strafe_right", "fire",
    "special", "previous_weapon", "next_weapon", "slide",    "pause",       "abort"};
constexpr std::array<const char*, pad_action_count> pad_action_names{
    "Turn left", "Turn right",      "Forward",     "Backward", "Strafe L / Brake", "Strafe right", "Fire",
    "Special",   "Previous weapon", "Next weapon", "Slide / Brake", "Pause",       "Abort"};

struct PadSample {
    std::array<bool, pad_control_count> held{};
    bool back = false;
    bool connected = false;
};

struct ControllerOptions {
    StickLayout layout = StickLayout::twin;
    HelicopterControls helicopter = HelicopterControls::standard;
    GroundControls ground = GroundControls::drive;
    int left_deadzone = 7849, right_deadzone = 8689;
    bool invert_x = false, invert_y = false, invert_right_x = false, invert_right_y = false;
    std::array<PadControl, pad_action_count> bindings{
        {PadControl::left, PadControl::right, PadControl::up, PadControl::down, PadControl::x,
         PadControl::y, PadControl::a_r2, PadControl::b_l2, PadControl::l1, PadControl::r1, PadControl::none,
         PadControl::start, PadControl::none}};
};

void set_stick_layout(ControllerOptions& options, StickLayout layout);
void validate_controller_options(const ControllerOptions& options);
const char* pad_control_token(PadControl control);
const char* pad_control_name(PadControl control);
PadControl parse_pad_control(const std::string& token);
bool pad_control_held(PadControl control, const std::array<bool, pad_control_count>& physical);
TurretInput turret_input(int forward, bool clicked, const ControllerOptions& options);
std::array<int, 3> controller_axes(const std::array<int, 3>& raw, const ControllerOptions& options);

}
