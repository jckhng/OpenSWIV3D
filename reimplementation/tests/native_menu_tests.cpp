#include "../src/native_campaign.hpp"
#include "../src/pad_input.hpp"
#include "../src/menu_scene.hpp"
#include "../src/menu_sounds.hpp"
#include "../src/input_script.hpp"
#include <algorithm>
#include "../src/menu_text.hpp"
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
void test_map() {
    using namespace swiv3d;
    using namespace swiv3d::host;
    MapSurvey survey;
    survey.observe({0, 0});
    require(survey.known(491, 0) && !survey.known(100, 0), "Survey failed at the map seam");
    MissionState state;
    state.player = 0;
    state.entities.resize(6);
    const auto actor = [&](int slot, int tile, Behavior kind, int phase = 0) {
        auto& entity = state.entities[slot];
        entity.slot = slot;
        entity.words[1] = 1;
        entity.words[7] = tile << 14;
        entity.words[20] = phase;
        entity.words[26] = static_cast<int>(kind);
    };
    actor(0, 0, Behavior::ground_buggy);
    actor(1, 491, Behavior::change_station, 5);
    actor(2, 30, Behavior::pickup);
    actor(3, 100, Behavior::ski_station);
    actor(4, 128, Behavior::tank);
    actor(5, 0, Behavior::ski_station, 4);
    state.entities[4].words[1] |= 0x2000;
    state.objective_targets.push_back({4, 1});
    const std::vector<std::uint8_t> tiles(map_side * map_side, 0);
    TacticalMap map(state, tiles, tiles, survey);
    MissionFrame frame;
    frame.pixels.resize(image_width * image_height);
    const auto contains = [&](int colour) {
        for (int row = 0; row < static_cast<int>(image_height); ++row) {
            const auto start = frame.pixels.begin() + row * image_width;
            if (std::find(start, start + 162, colour) != start + 162) { return true; }
        }
        return false;
    };
    map.draw(frame, 1, StationView::discovered);
    require(contains(192) && contains(193) && contains(194) && !contains(195) && contains(196),
            "Incorrect tactical map markers");
    map.draw(frame, 1, StationView::all);
    require(contains(195), "Station toggle did not reveal available exchanges");
    map.draw(frame, 4, StationView::all);
    require(!contains(193) && contains(194) && contains(196), "Zoom lost a nearby marker or kept a distant target");
    NativeMenu menu;
    NativeOptions options;
    menu.open({true, true});
    for (int row = 0; row < 2; ++row) {
        KeyboardState down{};
        down[0xd0] = true;
        menu.update(down, options);
        menu.update({}, options);
    }
    menu.show_map(std::move(map));
    KeyboardState keys{};
    keys[0x01] = true;
    require(menu.update(keys, options) == NativeMenuChange::none && menu.active(), "Map back closed pause");
    keys = {};
    keys[0x1c] = true;
    require(menu.update(keys, options) == NativeMenuChange::map, "Map did not restore pause selection");
}

void test_records() {
    using namespace swiv3d;
    using namespace swiv3d::host;
    const auto path = std::filesystem::temp_directory_path() /
        ("swiv3d-records-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".txt");
    require(!std::filesystem::exists(path), "Records test needs a fresh path");
    MissionState state;
    FrontendState request;
    request.level = 2;
    MissionResult result{MissionOutcome::completed};
    result.elapsed_updates = 400;
    result.level_score = 750;
    const auto save = [&] { save_record(path, "campaign", 3, request, state, result); };
    state.phase = MissionPhase::failed;
    save();
    state.phase = MissionPhase::completed;
    request.cheat_mode = true;
    save();
    require(!std::filesystem::exists(path), "Cheat or loss unlocked replay");
    request.cheat_mode = false;
    state.statistics.structures = 4;
    state.statistics.credit(true, 1);
    state.statistics.credit(false, 2);
    state.statistics.credit(false, 3);
    state.statistics.credit(false, 3 + ArcadeState::window);
    require(state.statistics.chain == 1, "Destruction chain did not reset");
    save();
    require(read_records(path, "campaign", 3).at(2).medal == Medal::silver, "Missing chain medal");
    result.level_score = 400;
    result.elapsed_updates = 320;
    state.secrets = state.weapons.secrets = 1;
    save();
    const auto record = read_records(path, "campaign", 3).at(2);
    require(record.score == 750 && record.ticks == 320 && record.medal == Medal::gold &&
            record.chain == 3 && record.destruction == 25 && record.enemies == 3 && record.secrets == 1,
            "Independent bests, enemies or medal were lost");
    bool rejected = false;
    try { read_records(path, "other", 3); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Records crossed campaigns");
    std::ofstream(path, std::ios::app) << "broken";
    rejected = false;
    try { save(); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Corrupt records overwritten");
    std::filesystem::remove(path);
}

swiv3d::host::PadControl menu_button(unsigned scan) {
    using swiv3d::host::PadControl;
    switch (scan) {
    case 0xc8: return PadControl::up;
    case 0xd0: return PadControl::down;
    case 0xcb: return PadControl::left;
    case 0xcd: return PadControl::right;
    case 0x1c: return PadControl::a;
    case 0x01: return PadControl::b;
    case 0x0e: return PadControl::x;
    default: throw std::runtime_error("Unknown menu button");
    }
}

struct MenuTap {
    swiv3d::host::NativeMenu& menu;
    swiv3d::host::NativeOptions& options;
    swiv3d::host::InputSource source;
    swiv3d::host::NativeInput input{};
    swiv3d::host::PadInput pad{input, options.controller};

    swiv3d::host::NativeMenuChange operator()(unsigned scan) {
        using namespace swiv3d::host;
        // Queue the entire tap before dispatch, as on a low frame rate host.
        if (source == InputSource::controller) {
            const auto button = menu_button(scan);
            pad.control(button, true);
            pad.control(button, false);
        } else {
            input.push(source, scan, true);
            input.push(source, scan, false);
        }
        const auto result = menu.update(pad.keys(), options);
        pad.dispatched();
        require(menu.update(pad.keys(), options) == NativeMenuChange::none, "Release triggered another menu action");
        pad.dispatched();
        return result;
    }
};

void test_navigation(swiv3d::host::InputSource source) {
    using namespace swiv3d;
    using namespace swiv3d::host;
    using Change = NativeMenuChange;
    NativeMenu menu;
    NativeOptions options;
    MenuTap press{menu, options, source};
    const auto down = [&](int rows) {
        for (int i = 0; i < rows; ++i) { press(0xd0); }
    };
    constexpr unsigned accept = 0x1c, cancel = 0x01, up = 0xc8, left = 0xcb, right = 0xcd;
    SessionActions home;
    home.home = true;
    home.pilots = {{"Pilot", "Mission 3", 6}};
    home.vehicles = {{"Buggy", "Terran 3", 2}, {"Ski", "Arctic 1", 5}};
    home.recordings = {{"last", "Practice", 8}};
    home.records.emplace(2, MissionRecord{});
    home.levels = {"A", "B", "C"};
    menu.open(home);
    press(up);
    press(up);
    press(accept);
    press(accept);
    require(press(accept) == Change::repeat_mission && menu.choice() == 2, "Record opened the wrong mission");
    press(cancel);
    press(cancel);
    menu.open(home);
    press(accept);
    require(press(accept) == Change::continue_campaign && menu.choice() == 6, "Continue used the row as a pilot ID");
    press(cancel);
    down(1);
    press(accept);
    require(press(accept) == Change::none, "Empty name started a campaign");
    if (source == InputSource::controller) {
        down(1);
        press(accept);
        press(up);
    } else {
        press(0x1e);
    }
    require(press(accept) == Change::new_campaign && menu.pilot_name() == "A", "New campaign name unavailable");
    press(cancel);
    down(1);
    press(accept);
    down(1);
    require(press(accept) == Change::practice && menu.choice() == 5, "Practice used the row as a level ID");
    press(cancel);
    down(1);
    require(press(accept) == Change::none && options.gameplay == GameplayMode::classic,
            "Opening the game mode list changed the current mode");
    down(1);
    press(cancel);
    require(options.gameplay == GameplayMode::classic, "Browsing game modes applied a change");
    press(accept);
    down(1);
    require(press(accept) == Change::settings && options.gameplay == GameplayMode::modern,
            "Could not select Modern directly");
    options.presentation.repair_guide = false;
    press(accept);
    require(press(accept) == Change::none && !options.presentation.repair_guide,
            "Accepting the current mode reset custom assists");
    press(accept);
    press(up);
    require(press(accept) == Change::settings && options.gameplay == GameplayMode::classic,
            "The game mode list did not start on Modern");
    require(press(right) == Change::settings && options.gameplay == GameplayMode::modern, "Live mode switch failed");
    KeyboardState held{};
    held[right] = true;
    require(menu.update(held, options) == Change::switch_campaign && options.gameplay == GameplayMode::arcade,
            "Right from Modern should switch straight to Arcade");
    auto arcade = home;
    arcade.pilots = {{"Arcade pilot", "Mission 1", 2}};
    menu.refresh_home(arcade);
    require(menu.update(held, options) == Change::none && options.gameplay == GameplayMode::arcade,
            "Held direction skipped a mode after loading pilots");
    menu.update({}, options);
    require(press(right) == Change::switch_campaign && options.gameplay == GameplayMode::classic,
            "Right from Arcade should wrap to Classic");
    menu.refresh_home(home);
    require(press(left) == Change::switch_campaign && options.gameplay == GameplayMode::arcade,
            "Left from Classic should wrap to Arcade");
    menu.refresh_home(arcade);
    require(press(left) == Change::switch_campaign && options.gameplay == GameplayMode::modern,
            "Left from Arcade should switch straight to Modern");
    menu.refresh_home(home);
    require(press(left) == Change::settings && options.gameplay == GameplayMode::classic,
            "Left from Modern should return to Classic");
    press(accept);
    press(left);
    require(options.gameplay == GameplayMode::classic && press(accept) == Change::switch_campaign &&
                options.gameplay == GameplayMode::arcade, "Mode list did not wrap left or needed extra confirmation");
    menu.refresh_home(arcade);
    press(up);
    press(up);
    press(up);
    press(accept);
    require(press(accept) == Change::continue_campaign && menu.choice() == 2, "Continue retained shared pilots");
    press(cancel);
    down(3);
    press(accept);
    press(right);
    require(press(accept) == Change::switch_campaign && options.gameplay == GameplayMode::classic,
            "Mode list did not wrap right or needed extra confirmation");
    menu.refresh_home(home);
    down(1);
    require(press(accept) == Change::none, "Offered an absent campaign");
    down(2);
    press(accept);
    down(3);
    press(accept);
    require(press(left) == Change::switch_campaign && options.gameplay == GameplayMode::arcade,
            "Gameplay settings prompted at home");
    menu.refresh_home(arcade);
    require(press(right) == Change::switch_campaign && options.gameplay == GameplayMode::classic,
            "Pilot reload lost the nested Mode row");
    menu.refresh_home(home);
    press(cancel);
    press(cancel);
    press(up);
    require(press(accept) == Change::pilots, "Pilot reload lost the Settings parent");
    // A direction and a button can arrive in the same poll.
    menu.open(home);
    KeyboardState chord{};
    chord[0xd0] = chord[accept] = true;
    require(menu.update(chord, options) == Change::none, "A direction also started a campaign");
    menu.update({}, options);
    press(accept);
    if (source == InputSource::controller) {
        down(1);
        press(right);
        press(accept);
        press(up);
    } else {
        press(0x30);
    }
    require(press(accept) == Change::new_campaign && menu.pilot_name() == "B", "Combined input lost navigation");
    home.setup = true;
    menu.open(home);
    down(10);
    require(press(accept) == Change::setup, "Cannot edit installed campaigns");
    menu.open(home);
    down(1);
    press(accept);
    down(1);
    press(right);
    press(accept);
    press(up);
    require(press(accept) == Change::new_campaign && menu.pilot_name() == "B", "On-screen pilot entry failed");
    home.roster = home.pilots;
    menu.open(home);
    down(8);
    press(accept);
    press(accept);
    press(accept);
    press(0x0e);
    require(press(accept) == Change::rename_pilot && menu.choice() == 6 && menu.pilot_name() == "Pilo",
            "Rename selected the wrong record");
    press(cancel);
    down(1);
    press(accept);
    require(press(accept) == Change::none, "Pilot deletion was not cancelled by default");
    press(accept);
    press(up);
    require(press(accept) == Change::delete_pilot && menu.choice() == 6, "Wrong pilot deleted");
    SessionActions defeat;
    defeat.defeat = true;
    menu.open(defeat);
    require(press(accept) == Change::restart, "Early defeat offered an old retry");
    defeat.retry = true;
    menu.open(defeat);
    require(press(accept) == Change::retry, "Current checkpoint unavailable");
    down(2);
    require(press(accept) == Change::home, "Defeat cannot return home");
    menu.open(home);
    press(up);
    press(accept);
    chord = {};
    chord[up] = chord[accept] = true;
    require(menu.update(chord, options) == Change::none, "Combined input confirmed Quit");
    menu.update({}, options);
    require(press(accept) == Change::quit, "Quit confirmation lost its selection");
    home.occupied[0] = true;
    menu.open(home);
    press(accept);
    down(1);
    press(accept);
    down(1);
    require(press(accept) == Change::resume, "Home slot list offered a disabled save action");
    down(1);
    press(accept);
    press(up);
    require(press(accept) == Change::continue_campaign && menu.choice() == 6,
            "Back from load slots did not restore Continue");
    home.languages = {{0, "English"}, {3, "Other"}};
    menu.open(home);
    down(6);
    press(accept);
    down(5);
    require(menu.take_sound() == menu_move_sound, "No movement cue");
    require(press(right) == Change::settings && options.game_language == 0, "English selection lost");
    require(menu.take_sound() == menu_slider_sound && !menu.take_sound(), "Adjustment cue repeated or missing");
    require(press(right) == Change::settings && options.game_language == 3, "Non-contiguous language ID lost");
    require(press(accept) == Change::settings && !options.game_language, "Pilot default lost");
    home.alternate = "Other edition";
    menu.open(home);
    down(4);
    require(press(right) == Change::edition, "Campaign selection failed");
    down(3);
    press(accept);
    require(press(accept) == Change::replay_file && menu.choice() == 8, "Replay selection failed");
    press(cancel);
    press(cancel);
    require(press(accept) == Change::none && menu.active(), "Home quit was not cancelled by default");

    menu.open({true, true});
    down(4);
    press(accept);
    down(5);
    require(press(right) == Change::settings && options.controller.invert_right_y, "Pause lost look inversion");
    press(cancel);
    down(3);
    press(accept);
    press(up);
    require(press(right) == Change::none, "Gameplay Back changed an assist");
    press(cancel);
    down(3);
    press(accept);
    press(up);
    require(press(accept) == Change::home, "Nested settings lost the pause selection");
}

void test_practice(const std::filesystem::path& game) {
    using namespace swiv3d;
    const auto source = host::campaign_source({game, {}}, "settings.ini", "test-profile.cfg");
    require(!source.vehicles.empty(), "No practice missions found");
    const host::MenuSounds sounds(Archive::open(game / "SOUNDS.BD"));
    for (auto id : {menu_move_sound, menu_action_sound, menu_slider_sound}) {
        const auto clip = sounds.samples(id, {});
        require(std::any_of(clip.begin(), clip.end(), [](int sample) { return std::abs(sample) > 256; }),
                "Inaudible menu cue");
        const auto muted = sounds.samples(id, {100, 100, 0});
        require(std::all_of(muted.begin(), muted.end(), [](int sample) { return sample == 0; }),
                "Menu sound ignored effects volume");
    }
    auto lobby = detail::start_lobby(game, {});
    host::MenuScene scene;
    scene.open(lobby, true);
    const auto now = std::chrono::steady_clock::now();
    host::NativeOptions options;
    const auto initial = scene.demo(lobby, options, now).pixels;
    for (int frame = 1; frame <= 20; ++frame) {
        scene.demo(lobby, options, now + std::chrono::milliseconds(frame * 25));
    }
    require(!initial.empty() && initial != scene.still().pixels, "Home demo did not move");
    options.presentation.camera_motion = 0;
    const auto paused = scene.still().pixels;
    require(paused == scene.demo(lobby, options, now + std::chrono::seconds(1)).pixels,
            "Home demo ignored reduced motion");
    const auto shared = host::pilot_path(source.profile, host::GameplayMode::classic);
    require(host::pilot_path(source.profile, host::GameplayMode::modern) == shared &&
            host::pilot_path(source.profile, host::GameplayMode::arcade) != shared,
            "Incorrect pilot separation");
    for (unsigned level = 0; level < source.levels.size(); ++level) {
        auto attempt = detail::start_practice(game, level, RuleSet::original);
        const auto request = attempt.mission->request();
        require(attempt.profile.empty() && request.level == level &&
                    request.level_file == source.levels.at(level) + ".slv",
                "Mission replay picked another level or attached a persistent pilot");
        if (level == 2) {
            host::SessionActions imported;
            imported.records[0].ticks = 400;
            host::populate_home(imported, source, *attempt.frontend, {});
            require(imported.records.size() == 2 && imported.records.at(0).ticks == 400 &&
                        imported.records.at(1).ticks == 0, "Pilot progress lost bests or unlocked a future level");
        }
    }
    for (const auto& vehicle : source.vehicles) {
        for (const auto rules : {RuleSet::original, RuleSet::arcade}) {
            auto session = detail::start_practice(game, vehicle.id, rules);
            const auto state = session.frontend->state();
            require(session.profile.empty() && state.level == vehicle.id && !state.cheat_mode &&
                    session.mission->state().rules == rules && detail::can_restart_mission(session),
                    "Practice did not enter the requested mission with an isolated pilot");
        }
    }
}

void test_options(swiv3d::host::InputSource source);

void run() {
    test_map();
    test_records();
    using namespace swiv3d::host;
    for (auto source : {InputSource::keyboard, InputSource::controller}) {
        test_navigation(source);
        test_options(source);
    }
    for (unsigned id = 0; id < menu_language_count; ++id) {
        MenuText language;
        language.select(id);
        require(language.label("Settings") != "" && language.label("unknown") == "unknown", "Bad menu fallback");
        if (id != 0) {
            require(language.label("Game folders") != "Game folders", "Untranslated game folders");
            require(language.label("Manage pilots") != "Manage pilots", "Untranslated pilot manager");
        }
    }
    MenuText language;
    language.select(1);
    require(language.label("Settings") == "Param\x8atres",
            "French menu conversion failed");
    language.select(5);
    require(language.glyph(0xa9) == 297, "Polish menu lost its character page");
    language.select(6);
    require(language.glyph(0x9f) == 287, "Czech menu lost its character page");
    language.select(100);
    require(language.label("Settings") == "Settings", "Unsupported language lost English fallback");
    using namespace swiv3d;
    detail::CampaignFiles assault;
    assault.id = "7aa41bb8077f5626";
    require(assault.title() == "Assault", "Unexpected Assault campaign label");
}

void test_options(swiv3d::host::InputSource source) {
    using namespace swiv3d;
    using namespace swiv3d::host;
    NativeMenu menu;
    NativeOptions options;
    MenuTap press{menu, options, source};
    constexpr unsigned left = 0xcb, right = 0xcd, down = 0xd0, up = 0xc8, accept = 0x1c, cancel = 0x01;
    const auto open_gameplay = [&] {
        menu.open({true, true});
        for (int row = 0; row < 7; ++row) { press(down); }
        press(accept);
    };
    open_gameplay();
    require(press(left) == NativeMenuChange::settings && options.gameplay == GameplayMode::modern,
            "Pause mode did not wrap from Classic to Modern");
    require(press(right) == NativeMenuChange::settings && options.gameplay == GameplayMode::classic,
            "Pause mode tried to switch pilots");
    press(accept);
    press(left);
    require(press(accept) == NativeMenuChange::settings && options.gameplay == GameplayMode::modern,
            "Paused mode list did not wrap between shared pilots");
    press(accept);
    press(down);
    press(accept);
    require(press(right) == NativeMenuChange::settings && options.gameplay == GameplayMode::classic,
            "Paused mode list offered Arcade instead of Back");
    set_gameplay(options, GameplayMode::arcade);
    open_gameplay();
    require(press(accept) == NativeMenuChange::settings && !options.presentation.repair_guide &&
                options.gameplay == GameplayMode::arcade, "Arcade pause should start on the first assist");
    press(up);
    press(accept);
    require(press(cancel) == NativeMenuChange::closed, "Arcade Back did not return to pause");
    menu.open({false, false, {false, false, false, true}});
    menu.show_slots();
    press(0xcb);
    require(menu.slot() == checkpoint_slot && menu.take_preview_request(), "Missing Arcade retry slot");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none, "Retry slot accepted manual overwrite");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::resume, "Retry slot unavailable");
    set_gameplay(options, GameplayMode::classic);
    menu.open();
    options.audio.music = 35;
    options.presentation.flashes = 75;
    require(press(0xcd) == NativeMenuChange::settings &&
                options.resolution == RenderResolution::r1280x720 && options.motion == MotionMode::smooth &&
                options.draw_distance == DrawDistance::extended && options.fog == DistanceFog::on &&
                options.combat_effects == CombatEffectQuality::low && options.lighting == LightingQuality::low &&
                options.scenery == SceneryQuality::low, "Enhanced preset failed");
    press(0xcd);
    require(options.draw_distance == DrawDistance::maximum && options.scenery == SceneryQuality::high &&
                options.terrain_filter == TerrainFilter::mipmapped && options.fog == DistanceFog::haze &&
                options.combat_effects == CombatEffectQuality::high && options.lighting == LightingQuality::high &&
                options.audio.music == 35 && options.presentation.flashes == 75,
            "Enhanced Plus lost independent user preferences");
    press(0xd0);
    press(0x1c);
    require(press(0xcd) == NativeMenuChange::settings && options.gameplay == GameplayMode::modern &&
                options.presentation.repair_guide && options.presentation.pickup_markers &&
                options.presentation.objective_guide, "Modern assists missing");
    press(0xd0);
    press(0x1c);
    require(!options.presentation.repair_guide && options.presentation.pickup_markers,
            "Repair guide toggle affected other assists");
    press(0x01);
    press(0xc8);
    require(press(0xcd) == NativeMenuChange::settings && options.resolution == RenderResolution::r640x480 &&
                options.gameplay == GameplayMode::modern && !options.presentation.repair_guide,
            "Handheld graphics changed gameplay");
    press(0xcd);
    require(options.resolution == RenderResolution::original && options.motion == MotionMode::original &&
                options.presentation.pickup_markers, "Original graphics changed gameplay");
    press(0xd0);
    press(0x1c);
    press(0xcb);
    require(options.gameplay == GameplayMode::classic && !options.presentation.pickup_markers,
            "Classic retained assists");
    press(0x01);
    press(0xd0);
    require(press(0xcd) == NativeMenuChange::settings && options.audio.music == 10 &&
                options.audio.effects == 100 && options.audio.master == 100, "Balanced mix failed");
    press(0xcb);
    require(options.audio.music == 100, "Original mix failed");
    options.presentation = {};
    press(0xd0);
    KeyboardState held{};
    held[0xcb] = true;
    menu.update(held, options);
    menu.update(held, options);
    require(options.audio.master == 90, "Held menu input repeated without a fresh edge");
    menu.update({}, options);
    for (int repeat = 0; repeat < 20; ++repeat) {
        press(0xcb);
    }
    require(options.audio.master == 0, "Native volume lower bound failed");
    for (int repeat = 0; repeat < 20; ++repeat) {
        press(0xcd);
    }
    require(options.audio.master == 100, "Native volume upper bound failed");
    press(0xd0);
    press(0xcb);
    require(options.audio.music == 90, "Music adjustment failed");
    press(0xd0);
    press(0xcb);
    require(options.audio.effects == 90, "Effects adjustment failed");
    press(0xd0);
    press(0x1c);
    require(options.mode == WindowMode::borderless, "Fullscreen adjustment failed");
    press(0xd0);
    press(0x1c);
    require(options.scaling == DisplayScaling::stretch, "Scaling adjustment failed");
    press(0xd0);
    press(0x1c);
    require(options.motion == MotionMode::smooth, "Motion adjustment failed");
    press(0xd0);
    press(0xcb);
    require(options.resolution == RenderResolution::r1280x720, "Resolution wrap failed");
    press(0xd0);
    press(0xcb);
    require(options.draw_distance == DrawDistance::maximum, "Distance wrap failed");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.fog == DistanceFog::on,
            "Distance fog control failed");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.combat_effects == CombatEffectQuality::low,
            "Combat effects control failed");
    press(0xcd);
    require(options.combat_effects == CombatEffectQuality::high, "High effects quality was unreachable");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.lighting == LightingQuality::low,
            "Low lighting was unreachable");
    press(0xcd);
    require(options.lighting == LightingQuality::high, "High lighting was unreachable");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::settings && options.scenery == SceneryQuality::low,
            "Low scenery was unreachable");
    press(0xcd);
    require(options.scenery == SceneryQuality::high, "High scenery was unreachable");
    press(0xd0);
    press(0xcb);
    require(options.terrain_filter == TerrainFilter::mipmapped, "Terrain filter wrap failed");
    press(0xd0);
    press(0xd0);
    press(0xd0);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::closed && !menu.active(), "Back selection failed");
    DeviceInput held_device;
    held_device.joystick_buttons[1] = true;
    menu.filter_devices(held_device);
    require(!held_device.joystick_buttons[1], "Held device button leaked after closing native options");
    held_device.mouse_buttons[0] = true;
    menu.filter_devices(held_device);
    require(!held_device.mouse_buttons[0], "Held mouse button leaked after closing native options");
    menu.filter_devices(held_device);
    held_device.joystick_buttons[1] = true;
    menu.filter_devices(held_device);
    require(held_device.joystick_buttons[1], "Fresh device button was suppressed after release");
    menu.open();
    for (unsigned row = 0; row < 16; ++row) {
        press(0xd0);
    }
    press(0x1c);
    press(0xcd);
    require(options.controller.left_deadzone > 7849, "Controller submenu deadzone failed");
    for (unsigned row = 0; row < 3; ++row) {
        press(0xd0);
    }
    press(0x1c);
    require(options.controller.invert_y, "Controller submenu inversion failed");
    press(0xd0);
    press(0xd0);
    press(0xcd);
    require(options.controller.invert_right_y && !options.controller.invert_right_x && options.controller.invert_y,
            "Vertical look did not toggle independently");
    press(0xd0);
    press(0xcd);
    require(options.controller.layout == StickLayout::pilot &&
                options.controller.bindings[pad_fire_action] == PadControl::a_r2 &&
                options.controller.bindings[pad_special_action] == PadControl::b_l2 &&
                options.controller.bindings[pad_previous_weapon] == PadControl::x &&
                options.controller.bindings[pad_next_weapon] == PadControl::y,
            "Pilot layout lost original triggers or cycling");
    press(0xcb);
    press(0xd0);
    press(0xcd);
    require(options.controller.ground == GroundControls::aim, "Ground control selector failed");
    set_gameplay(options, GameplayMode::modern);
    press(0xcd);
    require(ground_controls(options) == GroundControls::vehicle, "Could not select vehicle-relative steering");
    press(0xcb);
    press(0xcb);
    require(ground_controls(options) == GroundControls::camera, "Could not return to camera steering");
    set_gameplay(options, GameplayMode::classic);
    require(ground_controls(options) == GroundControls::drive, "Camera steering leaked into Classic");
    press(0xd0);
    press(0xcd);
    require(options.controller.helicopter == HelicopterControls::standard, "Classic enabled camera flight");
    set_gameplay(options, GameplayMode::modern);
    press(0xcd);
    require(helicopter_controls(options) == HelicopterControls::camera, "Could not select camera flight");
    press(0xcb);
    require(helicopter_controls(options) == HelicopterControls::standard, "Could not restore standard flight");
    set_gameplay(options, GameplayMode::classic);
    for (unsigned row = 0; row < 7; ++row) {
        press(0xd0);
    }
    press(0xcd);
    require(options.controller.bindings[pad_fire_action] != PadControl::a_r2, "Controller submenu binding failed");
    for (unsigned row = 0; row < 7; ++row) {
        press(0xd0);
    }
    require(press(0xcd) == NativeMenuChange::none && options.controller.invert_right_y,
            "Right reset controls without selecting Reset");
    press(0x1c);
    require(options.controller.left_deadzone == 7849 && !options.controller.invert_y && !options.controller.invert_right_y &&
                options.controller.layout == StickLayout::twin &&
                options.controller.bindings[pad_fire_action] == PadControl::a_r2 &&
                options.controller.bindings[pad_special_action] == PadControl::b_l2 &&
                options.controller.bindings[pad_previous_weapon] == PadControl::l1 &&
                options.controller.bindings[pad_next_weapon] == PadControl::r1,
            "Controller reset failed");
    press(0x01);
    require(menu.active(), "Controller submenu cancellation closed native options");
    require(press(0x01) == NativeMenuChange::closed && !menu.active(), "Menu cancellation failed");
    menu.open({true, true, {true, false, false}});
    press(0xd0);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::map, "Pause menu did not request the tactical map");
    for (int row = 0; row < 7; ++row) { press(0xd0); }
    press(0x1c);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::watch_replay, "Pause menu replay playback failed");
    press(0xc8);
    require(press(0xcd) == NativeMenuChange::settings && options.replay_length == ReplayLength::mission,
            "Mission replay selection failed");
    require(press(0xcd) == NativeMenuChange::settings && options.replay_length == ReplayLength::automatic,
            "Automatic replay selection failed");
    require(press(0x1c) == NativeMenuChange::save_replay, "Pause menu replay export failed");
    menu.open({true, true, {true, false, false}});
    for (int row = 0; row < 3; ++row) { press(0xd0); }
    press(0x1c);
    require(menu.take_preview_request() && !menu.take_preview_request(), "Missing or repeated slot preview");
    press(0xcd);
    require(menu.slot() == 1 && !menu.take_preview_request(), "Empty second slot lost");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::save, "Save without quitting was lost");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none, "Empty slot was loadable");
    press(0xc8);
    press(0xc8);
    press(0xcb);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none && press(0x1c) == NativeMenuChange::none,
            "Overwriting an occupied slot did not default to Cancel");
    press(0xd0);
    press(0x1c);
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::resume, "Confirmed load lost");
    press(0x01);
    press(0xc8);
    press(0xc8);
    press(0x1c);
    press(0xc8);
    require(press(0x1c) == NativeMenuChange::restart, "Confirmed restart lost");
    require(press(0x01) == NativeMenuChange::closed, "Pause did not resume gameplay");
    menu.open({false, false, {true, false, false}});
    press(0xc8);
    press(0xc8);
    press(0x1c);
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::none, "Frontend allowed suspend");
    press(0xd0);
    require(press(0x1c) == NativeMenuChange::resume, "Frontend load lost");
    menu.close();
    menu.open();
    for (unsigned row = 0; row < 17; ++row) {
        press(0xd0);
    }
    press(0x1c);
    press(0xcd);
    require(options.presentation.hud_scale == 125, "HUD size control failed");
    press(0xd0);
    press(0xcd);
    press(0xcd);
    require(options.presentation.text_scale == 150, "Text size control failed");
    press(0xd0);
    press(0xcb);
    require(options.presentation.camera_motion == 75, "Camera motion control failed");
    press(0xd0);
    press(0xcb);
    require(options.presentation.flashes == 75, "Flash control failed");
    press(0xd0);
    require(press(0xcb) == NativeMenuChange::none && options.presentation.text_scale == 150,
            "Left reset accessibility without confirmation");
    press(0x1c);
    require(original_presentation(options.presentation), "Accessibility reset failed");
    press(0x01);
    require(menu.active(), "Accessibility Back closed the root menu");
    press(0x01);
    require(!menu.active(), "Accessibility return did not close the menu");
}
}
int main(int argc, char** argv) {
    try {
        run();
        if (argc == 4 && std::string(argv[1]) == "--resources") {
            using namespace swiv3d;
            test_practice(argv[2]);
            const auto globals = Archive::open(std::filesystem::path(argv[2]) / "GLOBAL.BD");
            host::NativeMenu menu;
            menu.open();
            host::NativeOptions options;
            KeyboardState keys{};
            keys[0xcd] = true;
            menu.update(keys, options);
            const auto frame = menu.render(globals, options);
            require(frame.pixels.size() == image_width * image_height &&
                        std::count(frame.pixels.begin(), frame.pixels.end(), std::uint8_t{24}) <
                            static_cast<int>(frame.pixels.size()),
                    "Native menu resource rendering is empty");
            host::MenuText language;
            host::SessionActions home;
            home.home = home.setup = true;
            menu.open(home);
            menu.render(globals, options);
            const auto click = [&](int x, int y) {
                host::MenuPointer pointer;
                pointer.point(x, y, 320, 400, host::DisplayScaling::stretch);
                pointer.click = true;
                return menu.update({}, options, pointer);
            };
            click(160, 100);
            menu.render(globals, options);
            click(36, 111);
            require(menu.pilot_name() == "A", "Pointer missed on-screen keyboard");
            require(click(160, 85) == host::NativeMenuChange::new_campaign, "Mouse could not start");
            std::vector<std::vector<std::uint8_t>> localized;
            for (unsigned id = 0; id < host::menu_language_count; ++id) {
                language.select(id, &globals);
                require(language.uses_original("Main menu"), "Missing original menu translation");
                menu.open(home);
                options.game_language = id;
                const auto rendered = menu.render(globals, options);
                require(std::find(localized.begin(), localized.end(), rendered.pixels) == localized.end(),
                        "Language change kept the previous menu");
                localized.push_back(rendered.pixels);
            }
            options.game_language.reset();
            menu.open({true, true, {true, false, false}});
            menu.show_slots();
            auto preview = frame;
            std::fill(preview.pixels.begin(), preview.pixels.end(), 63);
            menu.preview("Mission 1", std::move(preview));
            options.presentation.text_scale = maximum_overlay_scale;
            const auto slots = menu.render(globals, options);
            require(slots.pixels.at(250 * image_width + image_width / 2) == 255,
                    "Slot thumbnail missing with enlarged text");
            const auto empty = menu.update(keys, options);
            const auto blank = menu.render(globals, options);
            require(empty == host::NativeMenuChange::none && menu.slot() == 1 &&
                        *std::max_element(blank.pixels.begin(), blank.pixels.end()) < 64,
                    "Empty slot retained a stale preview");
            const std::filesystem::path output = argv[3];
            require(!std::filesystem::exists(output), "Native menu output must be fresh");
            std::ofstream ppm(output, std::ios::binary);
            ppm << "P6\n" << image_width << ' ' << image_height << "\n255\n";
            for (auto pixel : frame.pixels) {
                for (unsigned channel = 0; channel < 3; ++channel) {
                    const auto value = frame.palette[pixel * 3 + channel];
                    ppm.put(static_cast<char>((value << 2) | (value >> 4)));
                }
            }
            require(static_cast<bool>(ppm), "Cannot write native menu test frame");
        } else {
            require(argc == 1, "Expected --resources GAME OUTPUT.ppm");
        }
        std::cout << "Native menu tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
