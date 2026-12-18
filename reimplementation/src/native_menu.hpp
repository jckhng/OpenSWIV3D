#pragma once

#include "native_options.hpp"
#include "menu_text.hpp"
#include "mission_records.hpp"
#include "swiv3d/mission.hpp"
#include "tactical_map.hpp"
#include <optional>
#include <utility>

namespace swiv3d::host {

enum class NativeMenuChange {
    none, settings, closed, suspend, save, resume, restart, map, save_replay, watch_replay, switch_campaign,
    home, quit, pilots, new_campaign, continue_campaign, practice, repeat_mission, edition, replay_file,
    setup, rename_pilot, delete_pilot, retry
};

struct MenuChoice {
    std::string label;
    std::string detail;
    unsigned id = 0;
};
constexpr std::size_t suspend_slot_count = 3;
constexpr std::size_t checkpoint_slot = suspend_slot_count;
struct SessionActions {
    bool suspend = false, restart = false;
    std::array<bool, suspend_slot_count + 1> occupied{};
    bool home = false, practice = false;
    bool setup = false, defeat = false, retry = false;
    std::string campaign;
    std::string alternate;
    std::vector<MenuChoice> pilots, vehicles, recordings, roster;
    MissionRecords records;
    std::vector<std::string> levels;
    std::vector<GameLanguage> languages;
    unsigned pilot_language = 0;
};

class NativeMenu {
public:
    void open(SessionActions actions = {});
    void refresh_home(SessionActions actions);
    void show_map(TacticalMap map);
    void show_slots(NativeMenuChange initial = NativeMenuChange::none);
    const std::string& pilot_name() const { return name_; }
    unsigned choice() const { return choice_; }
    bool at_home() const { return actions_.home; }
    void saved();
    std::size_t slot() const { return slot_; }
    bool take_preview_request() { return std::exchange(preview_requested_, false); }
    void preview(std::string caption, MissionFrame frame);
    void error(const std::string& message, const std::string& fallback);
    void notice(std::string message) {
        notice_ = std::move(message);
    }
    void close();
    bool active() const { return active_; }
    NativeMenuChange update(const KeyboardState& keys, NativeOptions& options, MenuPointer pointer = {});
    void filter_devices(DeviceInput& devices);
    int take_sound() { return std::exchange(sound_, 0); }
    MissionFrame render(const Archive& globals, const NativeOptions& options, const MissionFrame* background = nullptr);

private:
    enum class Row {
        preset,
        gameplay,
        mix,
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
        terrain_filter,
        controller,
        accessibility,
        session,
        back,
        count
    };
    bool adjust(int direction, NativeOptions& options);
    enum class Page {
        display, gameplay, controller, accessibility, session, pause, confirm, map, graphics, audio, replays,
        home, practice, records, record, pilots, library, settings, mode, roster, pilot, name, defeat
    };
    void enter(Page page);
    NativeMenuChange edit_name(const KeyboardState& keys, int direction, bool accept);
    std::string name_, original_name_;
    std::size_t column_ = 0;
    struct Layout {
        int top = 0, height = 0;
        std::size_t first = 0, end = 0;
    } layout_;
    Row display_row(std::size_t index) const;
    NativeMenuChange change_mode(int direction, NativeOptions& options);
    int sound_ = 0;
    unsigned choice_ = 0;
    std::optional<TacticalMap> map_;
    int zoom_ = 1;
    StationView stations_ = StationView::discovered;
    NativeMenuChange back();
    NativeMenuChange confirm(NativeMenuChange action);
    void select_slot(std::size_t slot);
    NativeMenuChange pending_ = NativeMenuChange::none;
    std::vector<std::pair<Page, std::size_t>> parents_;
    std::size_t slot_ = 0;
    bool preview_requested_ = false;
    std::string caption_;
    MissionFrame preview_;
    std::size_t mode_count() const;
    bool show_mode(GameplayMode mode) const;
    std::size_t count(GameplayMode mode) const;
    bool adjust_accessibility(int direction, NativeOptions& options);
    bool adjust_controller(int direction, NativeOptions& options);
    SessionActions actions_;
    std::string notice_;
    MenuText strings_;
    std::optional<unsigned> language_;
    Page page_ = Page::display;
    std::size_t selection_ = 0;
    static constexpr auto row_count = static_cast<std::size_t>(Row::count);
    bool active_ = false, block_buttons_ = false;
    KeyboardState previous_{};
    std::vector<std::uint8_t> font_, widths_, alpha_;
};

}
