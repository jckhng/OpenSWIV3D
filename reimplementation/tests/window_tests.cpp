#include <windows.h>

#include "../src/window.hpp"
#include "../src/input_script.hpp"

#include <algorithm>
#include <deque>
#include <fstream>
#include <iostream>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>

namespace {

void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}

struct MenuEntry { UINT id; HMENU child; std::wstring label; bool checked = false; };

struct WindowApi {
    WNDPROC procedure = nullptr;
    std::wstring title;
    LONG_PTR user = 0;
    bool live = false;
    bool foreground = true;
    bool invalidated = false;
    RECT client{0, 0, 960, 720};
    RECT outer{100, 100, 1060, 820}, monitor{0, 0, 1920, 1080}, work{0, 0, 1920, 1040};
    LONG_PTR style = WS_OVERLAPPEDWINDOW;
    HMENU root_menu = nullptr, assigned_menu = nullptr;
    std::map<HMENU, std::vector<MenuEntry>> menus;
    unsigned menus_created = 0, menus_destroyed = 0, menu_attempts = 0, fail_menu_at = 0;
    bool fail_position = false, iconic = false, zoomed = false;
    std::string notice;
    RECT destination{};
    BITMAPINFOHEADER bitmap{};
    std::deque<MSG> queue;
    std::vector<std::uint32_t> pixels;
    std::size_t paints = 0;
    std::size_t key_messages = 0;
    std::size_t visible_clears = 0;
    std::size_t visible_copies = 0, visible_draws = 0;
    std::size_t surfaces_created = 0, surfaces_deleted = 0, bitmaps_created = 0, bitmaps_deleted = 0;
    std::size_t selected_bitmaps = 0;
    bool allocation_failure = false;
    unsigned timer_requests = 0, timer_releases = 0;
} api;

HWND handle() { return &api; }

void key(UINT message, WPARAM virtual_key, unsigned scan, bool repeat = false) {
    std::uint32_t packed = 1 | ((scan & 0x7f) << 16) | ((scan & 0x80) != 0 ? 1U << 24 : 0);
    if (repeat || message == WM_KEYUP || message == WM_SYSKEYUP) {
        packed |= 1U << 30;
    }
    if (message == WM_KEYUP || message == WM_SYSKEYUP) {
        packed |= 1U << 31;
    }
    api.queue.push_back({handle(), message, virtual_key, static_cast<LPARAM>(packed)});
    ++api.key_messages;
}

WPARAM virtual_key(unsigned scan) {
    switch (scan) {
    case 0xc8: return VK_UP;
    case 0xd0: return VK_DOWN;
    case 0xcb: return VK_LEFT;
    case 0xcd: return VK_RIGHT;
    case 0x1d: return VK_CONTROL;
    case 0x33: return VK_OEM_COMMA;
    case 0x34: return VK_OEM_PERIOD;
    default: return 0;
    }
}

void held(swiv3d::host::Window& window, const swiv3d::KeyboardState& keys) {
    const auto before = window.keys();
    for (unsigned scan = 0; scan < keys.size(); ++scan) {
        if (before[scan] != keys[scan]) {
            key(keys[scan] ? WM_KEYDOWN : WM_KEYUP, virtual_key(scan), scan);
        }
    }
    require(window.poll(), "Window closed while delivering flight input");
    require(window.keys() == keys, "Window message path changed the held-key input");
}

void verify_paint(const swiv3d::MissionFrame& frame) {
    constexpr std::array<unsigned,64> dac_levels{{
        0,4,8,12,16,20,24,28,32,36,40,44,48,52,56,60,
        65,69,73,77,81,85,89,93,97,101,105,109,113,117,121,125,
        130,134,138,142,146,150,154,158,162,166,170,174,178,182,186,190,
        195,199,203,207,211,215,219,223,227,231,235,239,243,247,251,255
    }};
    require(api.bitmap.biWidth == 320 && api.bitmap.biHeight == -400 && api.bitmap.biBitCount == 32,
            "Window presenter changed the top-down framebuffer format");
    require(api.pixels.size() == frame.pixels.size(), "Window presenter dropped framebuffer pixels");
    for (std::size_t i = 0; i < frame.pixels.size(); ++i) {
        const auto index = frame.pixels[i] * 3;
        const auto expected = dac_levels.at(frame.palette[index]) * 65536 +
                              dac_levels.at(frame.palette[index + 1]) * 256 + dac_levels.at(frame.palette[index + 2]);
        require(api.pixels[i] == expected, "Window presenter changed indexed palette colours or pixel order");
    }
}

void test_keys_and_focus() {
    api = {};
    swiv3d::host::Window window;
    require(api.title.find(L"libsmacker (c) 2012-2021 Greg Kennedy") != std::wstring::npos &&
            api.title.find(L"LGPL 2.1+") != std::wstring::npos && api.title.find(L"NOTICE.md") != std::wstring::npos,
            "Native window lacks decoder copyright, license and notice reference");
    require(window.focused(), "Foreground window not recognized");
    api.foreground = false;
    require(!window.focused(), "Background window reported focused");
    api.foreground = true;
    key(WM_KEYDOWN, VK_UP, 0xc8);
    key(WM_KEYDOWN, VK_UP, 0xc8, true);
    key(WM_KEYDOWN, VK_CONTROL, 0x1d);
    require(window.poll(), "Key press closed window");
    require(window.keys()[0xc8] && !window.keys()[0x48] && window.keys()[0x1d],
            "Extended arrow or Ctrl scan mapping changed");
    key(WM_KEYUP, VK_UP, 0xc8);
    key(WM_SYSKEYDOWN, VK_OEM_COMMA, 0x33);
    require(window.poll() && !window.keys()[0xc8] && window.keys()[0x33] && window.keys()[0x1d],
            "Key release cleared the wrong held controls");
    key(WM_SYSKEYUP, VK_OEM_COMMA, 0x33);
    key(WM_KEYDOWN, VK_UP, 0x48);
    require(window.poll() && window.keys()[0x48] && !window.keys()[0xc8] && !window.keys()[0x33],
            "Keypad and extended arrows were conflated");
    api.queue.push_back({handle(), WM_KILLFOCUS, 0, 0});
    require(window.poll(), "Focus loss closed the window");
    const auto released = window.keys();
    require(std::none_of(released.begin(), released.end(), [](bool down) { return down; }),
            "Focus loss left held keys active");
    window.escape_action(swiv3d::host::EscapeAction::native_menu);
    key(WM_KEYDOWN, VK_ESCAPE, 0x01);
    require(window.poll() && window.take_native_menu_request() && !window.keys()[0x01],
            "Escape did not open the native menu exclusively");
    window.escape_action(swiv3d::host::EscapeAction::forward);
    key(WM_KEYDOWN, VK_ESCAPE, 0x01, true);
    require(window.poll() && !window.take_native_menu_request() && !window.keys()[0x01],
            "Held Escape dismissed the native menu");
    key(WM_KEYUP, VK_ESCAPE, 0x01);
    key(WM_KEYDOWN, VK_ESCAPE, 0x01);
    require(window.poll() && window.keys()[0x01], "Cutscene Escape closed the window");
    key(WM_KEYUP, VK_ESCAPE, 0x01);
    require(window.poll() && !window.keys()[0x01], "Cutscene Escape release was lost");
    key(WM_KEYDOWN, VK_PAUSE, 0x45);
    require(window.poll() && window.keys()[swiv3d::pause_scan] && !window.keys()[0x45],
            "Windows Pause did not reach the original logical pause scan");
    key(WM_KEYUP, VK_PAUSE, 0x45);
    require(window.poll() && !window.keys()[swiv3d::pause_scan], "Windows Pause release was lost");
    window.escape_action(swiv3d::host::EscapeAction::quit);
    key(WM_KEYDOWN, VK_ESCAPE, 0x01);
    require(!window.poll() && !api.live, "Escape did not terminate the window loop");
}

void test_presentation() {
    api = {};
    swiv3d::host::Window window;
    swiv3d::MissionFrame frame;
    frame.pixels.resize(swiv3d::image_width * swiv3d::image_height);
    for (std::size_t i = 0; i < 256; ++i) {
        frame.palette[i * 3] = static_cast<std::uint8_t>(i % 64);
        frame.palette[i * 3 + 1] = static_cast<std::uint8_t>((i * 2) % 64);
        frame.palette[i * 3 + 2] = static_cast<std::uint8_t>((i * 3) % 64);
    }
    for (std::size_t i = 0; i < frame.pixels.size(); ++i) {
        frame.pixels[i] = static_cast<std::uint8_t>(i);
    }
    window.present(frame);
    verify_paint(frame);
    require(api.visible_clears == 0,"Window cleared the visible frame before presenting its replacement");
    require(api.visible_copies == 1 && api.visible_draws == 0,"Window did not present one completed offscreen frame");
    require(api.procedure(handle(),WM_ERASEBKGND,0,0) == 1,"Window allowed a background erase between frames");
    require(api.destination.left == 0 && api.destination.top == 0 && api.destination.right == 960 && api.destination.bottom == 720,
            "Default window did not preserve 4:3 presentation");
    window.present(frame);
    require(api.surfaces_created == 1 && api.bitmaps_created == 1,"Window recreated the paint surface without a resize");
    api.client = {0, 0, 1200, 720};
    window.present(frame);
    require(api.destination.left == 120 && api.destination.top == 0 && api.destination.right == 1080 && api.destination.bottom == 720,
            "Wide window lost horizontal letterboxing");
    api.client = {0, 0, 640, 800};
    window.present(frame);
    require(api.destination.left == 0 && api.destination.top == 160 && api.destination.right == 640 && api.destination.bottom == 640,
            "Tall window lost vertical letterboxing");
    require(api.visible_copies == 4 && api.visible_clears == 0 && api.visible_draws == 0 && api.selected_bitmaps == 1,
            "Resize exposed a clear or leaked a selected paint bitmap");
    api.client = {0, 0, 1200, 721};
    window.present(frame);
    require(api.destination.top == 0 && api.destination.bottom == 721 &&
                api.destination.right - api.destination.left == 961,
            "Aspect fit rounded the limiting height twice");
    auto wide = frame;
    wide.size = {1280, 720};
    wide.pixels.resize(1280 * 720);
    api.client = {0, 0, 1024, 720};
    window.present(wide);
    require(api.destination.left == 0 && api.destination.right == 1024 &&
                api.destination.top == 72 && api.destination.bottom == 648,
            "Widescreen frame lost its aspect ratio");
    const auto copies = api.visible_copies;
    api.client = {0,0,0,0};
    window.present(frame);
    require(api.visible_copies == copies,"Minimized window attempted a zero-size presentation");
    api.client = {0,0,800,600}; api.allocation_failure = true;
    window.present(frame);
    require(api.visible_copies == copies && api.visible_clears == 0 && api.selected_bitmaps == 1,
            "Paint allocation failure cleared the visible frame or discarded the retained surface");
    api.allocation_failure = false;
}

void checkpoint(const swiv3d::Mission& mission, const swiv3d::MissionFrame& frame, const std::filesystem::path& path) {
    std::filesystem::create_directory(path);
    const auto state = mission.state();
    std::ofstream out(path / "state.json");
    out << "{\"tick\":" << state.tick << ",\"landscape_clock\":{\"rotor\":" << state.landscape_clock.rotor
        << ",\"water\":" << state.landscape_clock.water << "},\"control_ticks\":" << state.flight.control_ticks
        << ",\"previous_heading\":" << state.flight.previous_heading << ",\"engine_pitch\":" << state.flight.engine_pitch;
    const auto array = [&](const char* name, const auto& values) {
        out << ",\"" << name << "\":[";
        const char* separator = "";
        for (auto value : values) {
            out << separator << value;
            separator = ",";
        }
        out << ']';
    };
    array("accumulators", state.flight.attitude);
    array("bindings", state.flight.bindings);
    const auto player = std::find_if(state.entities.begin(), state.entities.end(), [&](const auto& entity) { return entity.slot == state.player; });
    require(player != state.entities.end(), "Flight lost its player");
    array("player", player->words);
    out << "}\n";
    std::ofstream pixels(path / "frame-indexed.bin", std::ios::binary);
    pixels.write(reinterpret_cast<const char*>(frame.pixels.data()), static_cast<std::streamsize>(frame.pixels.size()));
    require(out.good() && pixels.good(), "Cannot write window flight checkpoint");
}

const MenuEntry& menu_entry(std::initializer_list<const wchar_t*> path) {
    auto menu = api.root_menu;
    const MenuEntry* found = nullptr;
    for (const auto* label : path) {
        const auto& entries = api.menus.at(menu);
        const auto entry = std::find_if(entries.begin(), entries.end(), [label](const auto& candidate) { return candidate.label == label; });
        require(entry != entries.end(), "Native menu item is missing");
        found = &*entry;
        menu = entry->child;
    }
    require(found != nullptr, "Native menu path is empty");
    return *found;
}

void select_menu(swiv3d::host::Window& window, std::initializer_list<const wchar_t*> path) {
    const auto id = menu_entry(path).id;
    api.queue.push_back({handle(), WM_ENTERMENULOOP, 0, 0});
    api.queue.push_back({handle(), WM_COMMAND, id, 0});
    api.queue.push_back({handle(), WM_EXITMENULOOP, 0, 0});
    require(window.poll(), "Native option closed the game window");
}

enum class KeyRepeat { initial, repeated };

void alt_enter(swiv3d::host::Window& window, KeyRepeat repeat = KeyRepeat::initial) {
    const auto value = (LPARAM{0x1c} << 16) | (LPARAM{1} << 29) | (repeat == KeyRepeat::repeated ? (LPARAM{1} << 30) : 0);
    api.queue.push_back({handle(), WM_SYSKEYDOWN, VK_RETURN, value});
    require(window.poll(), "Fullscreen shortcut closed the game window");
}

void test_native_controls() {
    using namespace swiv3d::host;
    api = {};
    {
        Window window;
        auto options = window.options();
        options.game_language = 1;
        window.configure(options);
        require(menu_entry({L"&Options", L"&Son", L"&Musique (CD)", L"10%"}).checked,
                "Localized menu lost audio selection");
        options.game_language.reset();
        window.configure(options);
        key(WM_KEYDOWN, VK_UP, 0xc8);
        select_menu(window, {L"&Native", L"&Audio", L"&Music (CD)", L"50%"});
        require(window.options().audio.music == 50 && window.options().audio.effects == 100 &&
                menu_entry({L"&Native", L"&Audio", L"&Music (CD)", L"50%"}).checked,
                "Native music menu changed the wrong output or omitted its check mark");
        require(!window.keys()[0xc8] && window.take_time_reset() && !window.take_time_reset(),
                "Native menu retained held keys or lost its one-shot host-clock reset");
        select_menu(window, {L"&Native", L"&Audio", L"&Master", L"70%"});
        select_menu(window, {L"&Native", L"&Audio", L"&Effects && movies", L"30%"});
        require(window.options().audio.master == 70 && window.options().audio.effects == 30,
                "Native audio menus lost independent levels");
        select_menu(window, {L"&Native", L"&Display", L"&Motion", L"&Smooth (60 fps)"});
        require(window.options().motion == MotionMode::smooth &&
                menu_entry({L"&Native", L"&Display", L"&Motion", L"&Smooth (60 fps)"}).checked,
                "Smooth motion selection lost its state or check mark");
        select_menu(window, {L"&Native", L"&Display", L"&Scaling", L"&Stretch to window"});
        swiv3d::MissionFrame frame;
        frame.pixels.resize(swiv3d::image_width * swiv3d::image_height);
        api.client = {0, 0, 1000, 500};
        api.outer = {200, 100, 1200, 600};
        api.queue.push_back({handle(), WM_SIZE, 0, 0});
        require(window.poll(), "Window resize closed the game");
        window.present(frame);
        require(api.destination.left == 0 && api.destination.top == 0 && api.destination.right == 1000 &&
                api.destination.bottom == 500, "Stretch mode kept letterboxing");
        select_menu(window, {L"&Native", L"&Display", L"&Resolution", L"&640x480"});
        select_menu(window, {L"&Native", L"&Display", L"&Draw distance", L"&Far (2x)"});
        require(window.options().resolution == swiv3d::RenderResolution::r640x480 &&
                window.options().draw_distance == swiv3d::DrawDistance::maximum &&
                menu_entry({L"&Native", L"&Display", L"&Resolution", L"&640x480"}).checked,
                "Resolution or distance menu lost its setting/check mark");
        select_menu(window, {L"&Native", L"&Display", L"Distance &fog", L"&On"});
        require(window.options().fog == swiv3d::DistanceFog::on &&
                    menu_entry({L"&Native", L"&Display", L"Distance &fog", L"&On"}).checked,
                "Windows distance fog control failed");
        select_menu(window, {L"&Native", L"&Display", L"&Combat effects", L"&Low"});
        select_menu(window, {L"&Native", L"&Display", L"&Lighting", L"&High"});
        select_menu(window, {L"&Native", L"&Display", L"&Scenery", L"&High"});
        require(window.options().scenery == swiv3d::SceneryQuality::high, "Windows scenery control failed");
        require(window.options().lighting == swiv3d::LightingQuality::high, "Native lighting command failed");
        require(window.options().combat_effects == swiv3d::CombatEffectQuality::low &&
                    menu_entry({L"&Native", L"&Display", L"&Combat effects", L"&Low"}).checked,
                "Windows combat effects control failed");
        frame.size = {640, 480};
        frame.pixels.resize(640 * 480);
        window.present(frame);
        require(api.bitmap.biWidth == 640 && api.bitmap.biHeight == -480 && api.pixels.size() == 640 * 480,
                "Native presentation forced a high-resolution frame into the original framebuffer dimensions");
        select_menu(window, {L"&Native", L"&Accessibility", L"&HUD size", L"150%"});
        select_menu(window, {L"&Native", L"&Accessibility", L"&Text size", L"125%"});
        select_menu(window, {L"&Native", L"&Accessibility", L"&Camera motion", L"0%"});
        select_menu(window, {L"&Native", L"&Accessibility", L"&Flashes", L"25%"});
        require(window.options().presentation.hud_scale == 150 &&
                    window.options().presentation.text_scale == 125 &&
                    window.options().presentation.camera_motion == 0 &&
                    window.options().presentation.flashes == 25 &&
                    menu_entry({L"&Native", L"&Accessibility", L"&HUD size", L"150%"}).checked,
                "Native accessibility menus lost a setting or check mark");
        select_menu(window, {L"&Native", L"&Accessibility", L"&Reset accessibility"});
        require(swiv3d::original_presentation(window.options().presentation),
                "Native accessibility reset failed");
        select_menu(window, {L"&Native", L"&Session", L"&Suspend and quit"});
        require(window.take_session_action() == SessionAction::suspend &&
                    window.take_session_action() == SessionAction::none,
                "Windows suspend command was not consumed once");
        select_menu(window, {L"&Native", L"&Session", L"&Resume suspended mission"});
        require(window.take_session_action() == SessionAction::resume, "Windows resume command was lost");
        const auto saved = window.options();
        require(saved.window_width == 1000 && saved.window_height == 500 && saved.position && saved.position->x == 200,
                "Native settings lost windowed size or position");
        alt_enter(window);
        require(window.options().mode == WindowMode::borderless && api.assigned_menu == nullptr &&
                api.client.right == 1920 && api.client.bottom == 1080 && window.options().window_width == 1000,
                "Fullscreen missed monitor bounds or overwrote the windowed geometry");
        require(!window.keys()[0x1c] && window.take_time_reset(), "Alt+Enter leaked into original input");
        api.queue.push_back({handle(), WM_SYSKEYDOWN, 'N', (1L << 29) | (0x31 << 16)});
        require(window.poll() && !window.keys()[0x31], "Fullscreen Alt+N leaked into gameplay");
        require(window.take_native_menu_request() && !window.take_native_menu_request() && window.take_time_reset(),
                "Fullscreen options shortcut was not consumed once");
        PadSample pad;
        pad.connected = true;
        pad.back = true;
        window.controller(pad);
        require(window.take_native_menu_request(), "Controller Back missed fullscreen options");
        pad.held[static_cast<std::size_t>(PadControl::down)] = true;
        window.controller(pad);
        require(!window.take_native_menu_request() && window.keys()[0xd0], "D-pad failed or Back repeated");
        window.release_input();
        window.controller(pad);
        require(!window.keys()[0xd0], "Held navigation leaked on return");
        auto edited = window.options();
        edited.controller.bindings[6] = PadControl::r1;
        edited.audio.music = 60;
        window.configure(edited);
        window.input_mode(InputMode::gameplay);
        pad.held[static_cast<std::size_t>(PadControl::r1)] = true;
        window.controller(pad);
        require(window.keys()[0x39] && !window.keys()[0xd0] &&
                    menu_entry({L"&Native", L"&Audio", L"&Music (CD)", L"60%"}).checked,
                "Shared settings lost a remap or the desktop checkmark");
        window.controller({});
        require(!window.keys()[0x39] && window.take_time_reset(), "Controller disconnect left an action active");
        alt_enter(window, KeyRepeat::repeated);
        require(window.options().mode == WindowMode::borderless && !window.take_time_reset(),
                "Repeated Alt+Enter toggled fullscreen twice");
        alt_enter(window);
        require(window.options().mode == WindowMode::windowed && api.assigned_menu == api.root_menu &&
                api.client.right == 1000 && api.client.bottom == 500 && api.outer.left == 200,
                "Leaving fullscreen failed to restore the window and native menu");
        api.fail_position = true;
        alt_enter(window);
        require(window.options().mode == WindowMode::windowed && api.assigned_menu == api.root_menu &&
                api.client.right == 1000 && !api.notice.empty(), "Failed fullscreen transition lost the prior window state or feedback");
    }
    require(api.menus.empty() && api.menus_created == api.menus_destroyed, "Native menu resources leaked");
    require(api.timer_requests == 1 && api.timer_releases == 1, "Host timer resolution request leaked");
    api = {};
    {
        NativeOptions saved;
        saved.mode = WindowMode::borderless;
        saved.audio.music = 35;
        saved.window_width = 1280;
        saved.window_height = 800;
        saved.position = WindowPosition{2000000000, 2000000000};
        Window window(saved);
        require(window.options().mode == WindowMode::borderless && window.options().window_width == 1280 &&
                window.options().position && window.options().position->x == 640 &&
                menu_entry({L"&Native", L"&Audio", L"&Music (CD)", L"35%"}).checked,
                "Saved fullscreen, custom gain or offscreen window recovery failed");
        alt_enter(window);
        require(window.options().mode == WindowMode::windowed && (api.style & WS_VISIBLE) != 0,
                "Leaving saved startup fullscreen hid the game window");
        alt_enter(window);
    }
    require(api.menus.empty(), "Closing fullscreen leaked its detached menu tree");
    api = {};
    {
        NativeOptions oversized;
        oversized.window_width = 32767;
        oversized.window_height = 32767;
        Window window(oversized);
        require(api.client.right == 1920 && api.client.bottom == 1040,
                "Large saved window dimensions exceeded the available work area");
    }
    api = {};
    api.fail_menu_at = 3;
    bool rejected = false;
    try { Window window; }
    catch (const std::runtime_error&) { rejected = true; }
    require(rejected && api.menus.empty(), "Partial native menu creation leaked resources");
}

void replay(const char* game, const char* startup, const char* movie, const std::filesystem::path& output) {
    require(!std::filesystem::exists(output), "Window flight output must be fresh");
    auto session = swiv3d::detail::start_mission(game, startup);
    std::ifstream input(movie);
    const auto segments = swiv3d::detail::read_flight(input);
    std::filesystem::create_directories(output);
    api = {};
    swiv3d::host::Window window;
    auto frame = session.mission->render(session.globals);
    window.present(frame);
    verify_paint(frame);
    checkpoint(*session.mission, frame, output / "initial");
    std::size_t ordinal = 0;
    for (const auto& segment : segments) {
        held(window, segment.keys);
        for (std::uint32_t i = 0; i < segment.updates; ++i) {
            session.mission->advance_flight(window.keys());
            frame = session.mission->render(session.globals);
            window.present(frame);
            verify_paint(frame);
        }
        checkpoint(*session.mission, frame, output / ("step-" + std::to_string(ordinal++)));
    }
    std::ofstream report(output / "window-tests.json");
    report << "{\"input\":\"simulated Win32 messages; production window procedure\","
           << "\"windows_api\":\"in-process mock; no desktop input or capture\","
           << "\"key_focus_quit_tests\":true,\"palette_letterbox_tests\":true,"
           << "\"visible_clears\":" << api.visible_clears << ",\"completed_frame_copies\":" << api.visible_copies << ','
           << "\"key_messages\":" << api.key_messages << ",\"paints\":" << api.paints
           << ",\"ticks\":" << session.mission->state().tick << "}\n";
    require(report.good(), "Cannot write window test receipt");
}

}

UINT timeBeginPeriod(UINT period) { require(period == 1, "Unexpected host timer resolution"); ++api.timer_requests; return 0; }
UINT timeEndPeriod(UINT period) { require(period == 1, "Unexpected host timer release"); ++api.timer_releases; return 0; }

HINSTANCE GetModuleHandleW(const wchar_t*) { return handle(); }
HCURSOR LoadCursor(HINSTANCE, const char*) { return handle(); }
unsigned short RegisterClassW(const WNDCLASSW* type) { api.procedure = type->lpfnWndProc; return 1; }
BOOL AdjustWindowRect(RECT*, DWORD, BOOL) { return TRUE; }
HWND CreateWindowW(const wchar_t*, const wchar_t* title, DWORD style, int x, int y, int width, int height, HWND, void* menu, HINSTANCE, void* parameter) {
    api.title = title;
    api.live = true;
    api.client = {0, 0, width, height};
    if (x == CW_USEDEFAULT) { x = 100; y = 100; }
    api.outer = {x, y, x + width, y + height};
    api.style = style;
    api.assigned_menu = menu;
    CREATESTRUCTW creation{parameter};
    api.procedure(handle(), WM_NCCREATE, 0, reinterpret_cast<LPARAM>(&creation));
    return handle();
}
LONG_PTR SetWindowLongPtrW(HWND, int index, LONG_PTR value) {
    auto& field = index == GWL_STYLE ? api.style : api.user;
    const auto previous = field;
    field = value;
    return previous;
}
LONG_PTR GetWindowLongPtrW(HWND, int index) { return index == GWL_STYLE ? api.style : api.user; }
LRESULT DefWindowProcW(HWND, UINT message, WPARAM, LPARAM) { return message == WM_NCCREATE ? TRUE : 0; }
BOOL ShowWindow(HWND, int) { api.style |= WS_VISIBLE; return TRUE; }
BOOL IsWindow(HWND) { return api.live; }
BOOL DestroyWindow(HWND window) {
    api.procedure(window, WM_DESTROY, 0, 0);
    api.live = false;
    if (api.assigned_menu) { DestroyMenu(api.assigned_menu); api.assigned_menu = nullptr; }
    return TRUE;
}
BOOL PeekMessageW(MSG* message, HWND, UINT, UINT, UINT) {
    if (api.queue.empty()) {
        return FALSE;
    }
    *message = api.queue.front();
    api.queue.pop_front();
    return TRUE;
}
BOOL TranslateMessage(const MSG*) { return TRUE; }
LRESULT DispatchMessageW(const MSG* message) { return api.procedure(message->hwnd, message->message, message->wParam, message->lParam); }
HWND GetForegroundWindow() { return api.foreground ? handle() : nullptr; }
BOOL InvalidateRect(HWND, const RECT*, BOOL) { api.invalidated = true; return TRUE; }
BOOL UpdateWindow(HWND window) {
    if (api.invalidated) {
        api.invalidated = false;
        api.procedure(window, WM_PAINT, 0, 0);
    }
    return TRUE;
}
HDC BeginPaint(HWND, PAINTSTRUCT*) { return handle(); }
BOOL EndPaint(HWND, const PAINTSTRUCT*) { return TRUE; }
BOOL GetClientRect(HWND, RECT* area) { *area = api.client; return TRUE; }
HGDIOBJ GetStockObject(int) { return handle(); }
int FillRect(HDC dc, const RECT*, HBRUSH) { if (dc == handle()) { ++api.visible_clears; } return 1; }
HDC CreateCompatibleDC(HDC) { ++api.surfaces_created; return new int(0); }
HBITMAP CreateCompatibleBitmap(HDC, int, int) {
    if (api.allocation_failure) { return nullptr; }
    ++api.bitmaps_created;
    return new int(1);
}
HGDIOBJ SelectObject(HDC dc, HGDIOBJ bitmap) {
    if (bitmap == handle()) { --api.selected_bitmaps; return dc; }
    ++api.selected_bitmaps;
    return handle();
}
BOOL DeleteObject(HGDIOBJ bitmap) { ++api.bitmaps_deleted; delete static_cast<int*>(bitmap); return TRUE; }
BOOL DeleteDC(HDC dc) { ++api.surfaces_deleted; delete static_cast<int*>(dc); return TRUE; }
BOOL BitBlt(HDC dc, int, int, int, int, HDC source, int, int, DWORD) {
    require(dc == handle() && source != handle(),"Completed frame copy did not use the offscreen surface");
    ++api.visible_copies;
    return TRUE;
}
int SetStretchBltMode(HDC, int) { return 1; }
int StretchDIBits(HDC dc, int x, int y, int width, int height, int, int, int, int, const void* pixels,
                  const BITMAPINFO* info, UINT, DWORD) {
    api.destination = {x, y, x + width, y + height};
    api.bitmap = info->bmiHeader;
    if (dc == handle()) { ++api.visible_draws; }
    const auto* data = static_cast<const std::uint32_t*>(pixels);
    api.pixels.assign(data, data + info->bmiHeader.biWidth * -info->bmiHeader.biHeight);
    ++api.paints;
    return height;
}
void PostQuitMessage(int) { api.queue.push_back({handle(), WM_QUIT, 0, 0}); }

HMENU CreatePopupMenu() {
    if (++api.menu_attempts == api.fail_menu_at) { return nullptr; }
    const auto menu = static_cast<HMENU>(new int(0));
    api.menus.emplace(menu, std::vector<MenuEntry>{});
    ++api.menus_created;
    return menu;
}
HMENU CreateMenu() { api.root_menu = CreatePopupMenu(); return api.root_menu; }
int GetMenuItemCount(HMENU menu) { return static_cast<int>(api.menus.at(menu).size()); }
BOOL SetMenuItemInfoW(HMENU menu, UINT index, BOOL position, const MENUITEMINFOW* info) {
    if (!position || info->fMask != MIIM_STRING) { return FALSE; }
    api.menus.at(menu).at(index).label = info->dwTypeData;
    return TRUE;
}
BOOL DrawMenuBar(HWND) { return TRUE; }
BOOL AppendMenuW(HMENU menu, UINT flags, UINT_PTR id, const wchar_t* label) {
    const bool popup = (flags & MF_POPUP) != 0;
    api.menus.at(menu).push_back({popup ? 0U : static_cast<UINT>(id), popup ? reinterpret_cast<HMENU>(id) : nullptr, label});
    return TRUE;
}
BOOL IsMenu(HMENU menu) { return api.menus.count(menu) != 0; }
BOOL DestroyMenu(HMENU menu) {
    if (!IsMenu(menu)) { return FALSE; }
    const auto entries = api.menus.at(menu);
    api.menus.erase(menu);
    for (const auto& entry : entries) { if (entry.child) { DestroyMenu(entry.child); } }
    delete static_cast<int*>(menu);
    ++api.menus_destroyed;
    return TRUE;
}
BOOL SetMenu(HWND, HMENU menu) { api.assigned_menu = menu; return TRUE; }
HMENU GetMenu(HWND) { return api.assigned_menu; }
BOOL CheckMenuRadioItem(HMENU menu, UINT first, UINT last, UINT checked, UINT) {
    for (auto& entry : api.menus.at(menu)) {
        if (entry.id >= first && entry.id <= last) { entry.checked = entry.id == checked; }
    }
    return TRUE;
}
DWORD CheckMenuItem(HMENU menu, UINT id, UINT flags) {
    for (auto& entry : api.menus.at(menu)) {
        if (entry.id == id) { entry.checked = (flags & MF_CHECKED) != 0; }
    }
    return 0;
}
BOOL GetWindowRect(HWND, RECT* rectangle) { *rectangle = api.outer; return TRUE; }
BOOL GetWindowPlacement(HWND, WINDOWPLACEMENT* placement) {
    placement->showCmd = (api.style & WS_VISIBLE) != 0 ? SW_SHOWNORMAL : SW_HIDE;
    placement->rcNormalPosition = api.outer;
    return TRUE;
}
BOOL SetWindowPlacement(HWND window, const WINDOWPLACEMENT* placement) {
    if (placement->showCmd == SW_HIDE) { api.style &= ~static_cast<LONG_PTR>(WS_VISIBLE); }
    else { api.style |= WS_VISIBLE; }
    const auto& r = placement->rcNormalPosition;
    api.outer = r;
    api.client = {0, 0, r.right - r.left, r.bottom - r.top};
    api.procedure(window, WM_SIZE, 0, 0);
    return TRUE;
}
BOOL SetWindowPos(HWND window, HWND, int x, int y, int width, int height, UINT flags) {
    if (api.fail_position) { api.fail_position = false; return FALSE; }
    const auto old_width = api.outer.right - api.outer.left, old_height = api.outer.bottom - api.outer.top;
    if ((flags & SWP_NOMOVE) != 0) { x = api.outer.left; y = api.outer.top; }
    if ((flags & SWP_NOSIZE) != 0) { width = old_width; height = old_height; }
    api.outer = {x, y, x + width, y + height};
    api.client = {0, 0, width, height};
    api.procedure(window, WM_SIZE, 0, 0);
    return TRUE;
}
BOOL IsIconic(HWND) { return api.iconic; }
BOOL IsZoomed(HWND) { return api.zoomed; }
HMONITOR MonitorFromWindow(HWND, DWORD) { return handle(); }
HMONITOR MonitorFromPoint(POINT, DWORD) { return handle(); }
BOOL GetMonitorInfoW(HMONITOR, MONITORINFO* monitor) { monitor->rcMonitor = api.monitor; monitor->rcWork = api.work; return TRUE; }
int MessageBoxA(HWND, const char* text, const char*, UINT) { api.notice = text; return 1; }

int main(int argc, char** argv) {
    try {
        test_keys_and_focus();
        test_presentation();
        test_native_controls();
        require(api.surfaces_created == api.surfaces_deleted && api.bitmaps_created == api.bitmaps_deleted && api.selected_bitmaps == 0,
                "Window did not release its offscreen GDI resources");
        if (argc == 5) {
            replay(argv[1], argv[2], argv[3], argv[4]);
        } else {
            require(argc == 1, "Expected GAME_DIRECTORY FRONTEND_SCRIPT FLIGHT_SCRIPT OUTPUT_DIRECTORY");
        }
        std::cout << "Production window input, native menus, fullscreen restore, palette and resource cleanup passed with mocked Win32 APIs\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
