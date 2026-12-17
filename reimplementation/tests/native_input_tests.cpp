#include "../src/pad_input.hpp"
#include "../src/native_input.hpp"
#include "../src/controller_options.hpp"
#include <iostream>
#include <climits>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
void test_queue() {
    using namespace swiv3d::host;
    NativeInput input;
    for (unsigned tap = 0; tap < 2; ++tap) {
        input.push(InputSource::keyboard, 0x39, true);
        input.push(InputSource::keyboard, 0x39, false);
    }
    for (bool expected : {true, false, true, false}) {
        require(input.keys(InputDelivery::gameplay)[0x39] == expected,
                "Queued taps lost a press/release edge");
        require(input.keys(InputDelivery::gameplay)[0x39] == expected, "Peeking consumed input");
        input.dispatched(InputDelivery::gameplay);
    }
    input.push(InputSource::keyboard, 0x2a, true);
    input.push(InputSource::keyboard, 0x1e, true);
    input.push(InputSource::keyboard, 0x1e, false);
    input.push(InputSource::keyboard, 0x2a, false);
    input.push(InputSource::keyboard, 0x30, true);
    input.push(InputSource::keyboard, 0x30, false);
    auto keys = input.keys(InputDelivery::menu);
    require(keys[0x2a] && keys[0x1e] && !keys[0x30],
            "Menu input lost modifier ordering or merged two characters");
    input.dispatched(InputDelivery::menu);
    keys = input.keys(InputDelivery::menu);
    require(!keys[0x2a] && !keys[0x1e] && keys[0x30],
            "Second queued character did not reach the next dispatch");
    input.dispatched(InputDelivery::menu);
    input.dispatched(InputDelivery::menu);
    input.push(InputSource::keyboard, 0x39, true);
    input.push(InputSource::controller, 0x39, true);
    input.push(InputSource::keyboard, 0x39, false);
    input.dispatched(InputDelivery::gameplay);
    require(input.keys(InputDelivery::gameplay)[0x39], "One source released another source's held key");
    input.reset(InputReset::wait_for_release);
    input.push(InputSource::controller, 0x39, true);
    require(!input.keys(InputDelivery::gameplay)[0x39], "A held key escaped reset suppression");
    input.push(InputSource::controller, 0x39, false);
    input.push(InputSource::controller, 0x39, true);
    require(input.keys(InputDelivery::gameplay)[0x39], "A fresh press stayed suppressed");
    input.reset(InputReset::discard);
    input.push(InputSource::keyboard, 0x1e, true);
    input.push(InputSource::controller, 0x1c, true);
    input.reset(InputSource::controller, InputReset::wait_for_release);
    require(input.keys(InputDelivery::menu)[0x1e] && !input.keys(InputDelivery::menu)[0x1c],
            "A context change lost keyboard type-ahead");
}
void test_pause() {
    using namespace swiv3d::host;
    NativeInput input;
    ControllerOptions options;
    PadInput pad(input, options);
    pad.input_mode(InputMode::gameplay);
    pad.control(PadControl::start, true);
    require(pad.take_pause() && !pad.take_pause() && !pad.keys()[0x01], "Start missed pause or requested abort");
    pad.release_input();
    pad.input_mode(InputMode::menu);
    require(!pad.keys()[0x1c], "Start accepted a menu item while held");
    pad.control(PadControl::start, false);
    pad.control(PadControl::start, true);
    require(pad.keys()[0x1c] && !pad.take_pause(), "Start lost menu confirmation");
    pad.clear();
    pad.input_mode(InputMode::gameplay);
    options.bindings[pad_pause_action] = PadControl::b_l2;
    pad.control(PadControl::l2, true);
    require(pad.take_pause(), "Combined pause binding missed its trigger");
    pad.control(PadControl::b, true);
    require(!pad.take_pause(), "Held pause binding fired twice");
}

void test_axes() {
    using namespace swiv3d::host;
    ControllerOptions settings;
    require(controller_axes({{7849, -7849, 8689}}, settings) == std::array<int, 3>{},
            "Default deadzone boundaries changed");
    require(controller_axes({{INT_MAX, INT_MIN, INT_MAX}}, settings) == std::array<int, 3>{128, 128, 128},
            "Axis endpoints or clipping failed");
    for (auto trigger : {PadControl::l2, PadControl::r2}) {
        std::array<bool, pad_control_count> pressed{};
        pressed[static_cast<std::size_t>(trigger)] = true;
        require(pad_control_held(settings.bindings[pad_fire_action], pressed) == (trigger == PadControl::r2) &&
                    pad_control_held(settings.bindings[pad_special_action], pressed) == (trigger == PadControl::l2),
                "LT should activate special and RT should fire independently");
    }
    settings.invert_x = settings.invert_y = settings.invert_right_x = true;
    require(controller_axes({{32767, -32768, 32767}}, settings) == std::array<int, 3>{-128, -128, -128},
            "Axis inversion failed");
    settings.left_deadzone = maximum_deadzone;
    require(controller_axes({{maximum_deadzone, 0, 0}}, settings)[0] == 0, "Custom deadzone failed");
    std::array<bool, pad_control_count> buttons{};
    buttons[static_cast<std::size_t>(PadControl::r2)] = true;
    require(pad_control_held(PadControl::a_r2, buttons) && !pad_control_held(PadControl::a, buttons),
            "Default trigger alias failed");
    for (std::size_t value = 0; value < pad_control_count; ++value) {
        const auto control = static_cast<PadControl>(value);
        require(parse_pad_control(pad_control_token(control)) == control,
                "Controller token round trip failed");
    }
}
}
int main() {
    try {
        test_queue();
        test_axes();
        test_pause();
        std::cout << "Native input tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
