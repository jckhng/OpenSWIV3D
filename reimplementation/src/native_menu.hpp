#pragma once

#include "native_options.hpp"
#include "swiv3d/mission.hpp"
#include <utility>

namespace swiv3d::host {

enum class NativeMenuChange { none, settings, closed, suspend, resume };
struct SessionActions {
    bool suspend = false, resume = false;
};

class NativeMenu {
public:
    void open();
    void session_actions(SessionActions actions) {
        actions_ = actions;
    }
    void notice(std::string message) {
        notice_ = std::move(message);
    }
    void close();
    bool active() const { return active_; }
    NativeMenuChange update(const KeyboardState& keys, NativeOptions& options);
    void filter_devices(DeviceInput& devices);
    MissionFrame render(const Archive& globals, const NativeOptions& options);

private:
    enum class Row {
        preset,
        master,
        music,
        effects,
        fullscreen,
        scaling,
        motion,
        resolution,
        distance,
        fog,
        combat_effects,
        lighting,
        scenery,
        controller,
        accessibility,
        session,
        back,
        count
    };
    bool adjust(int direction, NativeOptions& options);
    enum class Page { display, controller, accessibility, session };
    std::size_t count() const;
    bool adjust_accessibility(int direction, NativeOptions& options);
    bool adjust_controller(int direction, NativeOptions& options);
    SessionActions actions_;
    std::string notice_;
    Page page_ = Page::display;
    std::size_t selection_ = 0;
    static constexpr auto row_count = static_cast<std::size_t>(Row::count);
    bool active_ = false, block_buttons_ = false;
    KeyboardState previous_{};
    std::vector<std::uint8_t> font_, widths_, alpha_;
};

}
