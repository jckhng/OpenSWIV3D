#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>

#include "window.hpp"
#include "menu_text.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>

namespace swiv3d::host {
namespace {

enum Command : UINT {
    fullscreen_command = 0x7000,
    aspect_command,
    stretch_command,
    original_motion_command,
    smooth_motion_command,
    original_resolution_command = 0x7010,
    vga_resolution_command,
    high_resolution_command,
    wide_resolution_command,
    original_distance_command = 0x7020,
    extended_distance_command,
    maximum_distance_command,
    fog_off_command = 0x7050,
    fog_on_command,
    haze_command,
    scenery_original_command = 0x7080,
    scenery_low_command,
    scenery_high_command,
    lighting_off_command = 0x7070,
    lighting_low_command,
    lighting_high_command,
    original_effects_command = 0x7060,
    low_effects_command,
    high_effects_command,
    suspend_command = 0x7040,
    resume_command,
    options_command,
    reset_accessibility_command = 0x7030,
    hud_scale_command = 0x7400,
    text_scale_command = 0x7500,
    camera_motion_command = 0x7600,
    flash_command = 0x7700,
    master_command = 0x7100,
    music_command = 0x7200,
    effects_command = 0x7300
};
constexpr int volume_menu_step = 10;
constexpr int presentation_menu_step = 25;

HMENU add_submenu(HMENU parent, const wchar_t* label) {
    const auto menu = CreatePopupMenu();
    if (!menu) { throw std::runtime_error("Cannot create native options menu"); }
    if (!AppendMenuW(parent, MF_POPUP, reinterpret_cast<UINT_PTR>(menu), label)) {
        DestroyMenu(menu);
        throw std::runtime_error("Cannot attach native options menu");
    }
    return menu;
}

void add_item(HMENU menu, UINT command, const wchar_t* label) {
    if (!AppendMenuW(menu, MF_STRING, command, label)) {
        throw std::runtime_error("Cannot add native menu option");
    }
}

class TimerResolution {
public:
    TimerResolution() : active_(timeBeginPeriod(timer_period_ms) == TIMERR_NOERROR) {}
    ~TimerResolution() { if (active_) { timeEndPeriod(timer_period_ms); } }
    TimerResolution(const TimerResolution&) = delete;
    TimerResolution& operator=(const TimerResolution&) = delete;

private:
    static constexpr UINT timer_period_ms = 1;
    bool active_;
};

}

class Window::Impl {
public:
    explicit Impl(NativeOptions options) : options_(std::move(options)) {
        validate_native_options(options_);
        if (options_.renderer != RenderBackend::software) {
            throw std::runtime_error("The GPU renderer requires an SDL2 host build");
        }
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW type{};
        type.hInstance = instance;
        type.lpfnWndProc = procedure;
        type.lpszClassName = L"Swiv3dNativeFlight";
        type.hCursor = LoadCursor(nullptr, IDC_ARROW);
        if (!RegisterClassW(&type)) {
            throw std::runtime_error("Cannot register native flight window");
        }
        create_menu();
        RECT rectangle{0, 0, options_.window_width, options_.window_height};
        AdjustWindowRect(&rectangle, WS_OVERLAPPEDWINDOW, TRUE);
        int width = rectangle.right - rectangle.left, height = rectangle.bottom - rectangle.top;
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
        MONITORINFO monitor{sizeof(MONITORINFO)};
        const auto anchor = options_.position.value_or(WindowPosition{});
        if (!GetMonitorInfoW(MonitorFromPoint({anchor.x, anchor.y}, MONITOR_DEFAULTTONEAREST), &monitor) ||
            monitor.rcWork.right <= monitor.rcWork.left || monitor.rcWork.bottom <= monitor.rcWork.top) {
            destroy_menu();
            throw std::runtime_error("Cannot read the monitor work area");
        }
        width = std::min(width, static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
        height = std::min(height, static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
        if (options_.position) {
            x = std::clamp(options_.position->x, static_cast<int>(monitor.rcWork.left), static_cast<int>(monitor.rcWork.right) - width);
            y = std::clamp(options_.position->y, static_cast<int>(monitor.rcWork.top), static_cast<int>(monitor.rcWork.bottom) - height);
        }
        handle_ = CreateWindowW(type.lpszClassName,
            L"OpenSWIV3D | libsmacker (c) 2012-2021 Greg Kennedy, LGPL 2.1+ | see NOTICE.md",
            WS_OVERLAPPEDWINDOW, x, y, width, height, nullptr, menu_, instance, this);
        if (!handle_) {
            destroy_menu();
            throw std::runtime_error("Cannot create native flight window");
        }
        info_.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info_.bmiHeader.biWidth = static_cast<LONG>(image_width);
        info_.bmiHeader.biHeight = -static_cast<LONG>(image_height);
        info_.bmiHeader.biPlanes = 1;
        info_.bmiHeader.biBitCount = 32;
        info_.bmiHeader.biCompression = BI_RGB;
        const auto initial_mode = options_.mode;
        options_.mode = WindowMode::windowed;
        update_bounds(handle_);
        try {
            set_mode(initial_mode);
        } catch (...) {
            DestroyWindow(handle_);
            destroy_menu();
            throw;
        }
        ShowWindow(handle_, SW_SHOW);
    }

    ~Impl() {
        if (IsWindow(handle_)) {
            DestroyWindow(handle_);
        }
        destroy_menu();
        release_surface();
    }

    MenuPointer take_menu_pointer() { return std::exchange(pointer_, {}); }
    bool take_native_menu_request() {
        const bool pause = pad_.take_pause();
        return std::exchange(native_menu_requested_, false) || pause;
    }
    void configure(const NativeOptions& options) {
        validate_native_options(options);
        if (options.renderer != options_.renderer) {
            throw std::runtime_error("Renderer changes require a new window");
        }
        set_mode(options.mode);
        if (options.controller.bindings != options_.controller.bindings) {
            pad_.block_controls();
        }
        options_ = options;
        update_menu();
        InvalidateRect(handle_, nullptr, FALSE);
    }
    void input_mode(InputMode mode) { pad_.input_mode(mode); }
    void gameplay_bindings(const std::array<std::uint32_t, retained_binding_count>& bindings) {
        pad_.gameplay_bindings(bindings);
    }
    void dispatched() { pad_.dispatched(); }
    void controller(const PadSample& sample) {
        if (!sample.connected) {
            pad_.clear();
            back_ = false;
            return;
        }
        const bool request = sample.back && !back_;
        back_ = sample.back;
        for (std::size_t i = 0; i < sample.held.size(); ++i) {
            pad_.control(static_cast<PadControl>(i), sample.held[i]);
        }
        if (!focused()) {
            pad_.release_input();
        } else if (request) {
            request_options();
        }
    }
    SessionAction take_session_action() {
        return std::exchange(session_action_, SessionAction::none);
    }
    void notice(std::string message) {
        notice_ = std::move(message);
    }
    void release_input() {
        pointer_ = {};
        pad_.release_input();
        keys_.fill(false);
        time_reset_ = true;
    }
    bool poll() {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                return false;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (!notice_.empty()) {
                MessageBoxA(handle_, notice_.c_str(), "OpenSWIV3D native options", MB_OK | MB_ICONERROR);
                notice_.clear();
                keys_.fill(false);
                time_reset_ = true;
            }
        }
        return IsWindow(handle_) != FALSE;
    }

    bool focused() const { return GetForegroundWindow() == handle_; }
    KeyboardState keys() const {
        auto result = pad_.keys();
        for (std::size_t scan = 0; scan < result.size(); ++scan) {
            result[scan] = result[scan] || keys_[scan];
        }
        return result;
    }
    void escape_action(EscapeAction action) { escape_action_ = action; }
    NativeOptions options() const { return options_; }
    bool take_time_reset() { return std::exchange(time_reset_, false); }

    void present(const MissionFrame& frame) {
        if (frame.size.width <= 0 || frame.size.height <= 0 ||
            frame.pixels.size() != static_cast<std::size_t>(frame.size.width) * frame.size.height) {
            throw std::runtime_error("Invalid presented frame dimensions");
        }
        info_.bmiHeader.biWidth = frame.size.width;
        info_.bmiHeader.biHeight = -frame.size.height;
        expand_pixels(frame, pixels_, 0);
        InvalidateRect(handle_, nullptr, FALSE);
        UpdateWindow(handle_);
    }

private:
    struct LevelMenu {
        UINT command;
        HMENU menu;
        int detail::OutputLevels::* value;
        const wchar_t* label;
    };

    struct PresentationMenu {
        UINT command;
        HMENU menu;
        int PresentationOptions::* value;
        const wchar_t* label;
        int minimum, maximum;
    };

    struct Caption {
        HMENU menu;
        UINT position;
        std::wstring english;
    };
    std::vector<Caption> captions_;
    unsigned bar_language_ = 0;

    void remember_caption(HMENU menu, const wchar_t* label) {
        if (label[0] >= L'0' && label[0] <= L'9') { return; }
        captions_.push_back({menu, static_cast<UINT>(GetMenuItemCount(menu) - 1), label});
    }

    HMENU submenu(HMENU parent, const wchar_t* label) {
        const auto result = add_submenu(parent, label);
        remember_caption(parent, label);
        return result;
    }

    void item(HMENU menu, UINT command, const wchar_t* label) {
        add_item(menu, command, label);
        remember_caption(menu, label);
    }

    void translate_bar() {
        const auto language = options_.game_language.value_or(0);
        if (language == bar_language_) { return; }
        MenuText text;
        text.select(language);
        for (const auto& caption : captions_) {
            auto label = caption.english;
            if (language && language < menu_language_count) {
                const auto end = label.find_first_of(L"(\t");
                auto key = label.substr(0, end);
                if (!key.empty() && key.back() == L' ') { key.pop_back(); }
                if (key == L"&Effects && movies") { key = L"Effects and movies"; }
                std::string id;
                for (auto ch : key) {
                    if (ch != L'&') { id += static_cast<char>(ch); }
                }
                if (!text.contains(id)) { continue; }
                auto translated = L"&" + text.wide(id);
                if (end != label.npos) {
                    if (label[end] == L'(') { translated += L' '; }
                    translated += label.substr(end);
                }
                label = std::move(translated);
            }
            MENUITEMINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = MIIM_STRING;
            info.dwTypeData = label.data();
            if (!SetMenuItemInfoW(caption.menu, caption.position, TRUE, &info)) {
                throw std::runtime_error("Cannot change menu language");
            }
        }
        bar_language_ = language;
        if (handle_) { DrawMenuBar(handle_); }
    }

    void create_menu() {
        menu_ = CreateMenu();
        if (!menu_) { throw std::runtime_error("Cannot create native menu bar"); }
        try {
            const auto native = submenu(menu_, L"&Native");
            item(native, options_command, L"&In-game options\tAlt+N");
            const auto session = submenu(native, L"&Session");
            item(session, suspend_command, L"&Suspend and quit");
            item(session, resume_command, L"&Resume suspended mission");
            const auto audio = submenu(native, L"&Audio");
            for (auto& level : levels_) {
                level.menu = submenu(audio, level.label);
                for (int volume = 0; volume <= detail::full_output_volume; ++volume) {
                    if (volume % volume_menu_step != 0 && volume != options_.audio.*(level.value)) { continue; }
                    const auto label = std::to_wstring(volume) + L"%";
                    item(level.menu, level.command + volume, label.c_str());
                }
            }
            display_menu_ = submenu(native, L"&Display");
            item(display_menu_, fullscreen_command, L"&Borderless fullscreen\tAlt+Enter");
            scaling_menu_ = submenu(display_menu_, L"&Scaling");
            item(scaling_menu_, aspect_command, L"&Preserve aspect");
            item(scaling_menu_, stretch_command, L"&Stretch to window");
            motion_menu_ = submenu(display_menu_, L"&Motion");
            item(motion_menu_, original_motion_command, L"&Original timing");
            item(motion_menu_, smooth_motion_command, L"&Smooth (60 fps)");
            resolution_menu_ = submenu(display_menu_, L"&Resolution");
            item(resolution_menu_, original_resolution_command, L"&Original (320x400)");
            item(resolution_menu_, vga_resolution_command, L"&640x480");
            item(resolution_menu_, high_resolution_command, L"&1280x960");
            item(resolution_menu_, wide_resolution_command, L"1280x720 (&16:9)");
            distance_menu_ = submenu(display_menu_, L"&Draw distance");
            item(distance_menu_, original_distance_command, L"&Original (1x)");
            item(distance_menu_, extended_distance_command, L"&Extended (1.5x)");
            item(distance_menu_, maximum_distance_command, L"&Far (2x)");
            fog_menu_ = submenu(display_menu_, L"Distance &fog");
            item(fog_menu_, fog_off_command, L"&Off");
            item(fog_menu_, fog_on_command, L"&On");
            item(fog_menu_, haze_command, L"&Haze");
            effects_menu_ = submenu(display_menu_, L"&Combat effects");
            item(effects_menu_, original_effects_command, L"&Original");
            item(effects_menu_, low_effects_command, L"&Low");
            item(effects_menu_, high_effects_command, L"&High");
            lighting_menu_ = submenu(display_menu_, L"&Lighting");
            item(lighting_menu_, lighting_off_command, L"&Off");
            item(lighting_menu_, lighting_low_command, L"&Low");
            item(lighting_menu_, lighting_high_command, L"&High");
            scenery_menu_ = submenu(display_menu_, L"&Scenery");
            item(scenery_menu_, scenery_original_command, L"&Original");
            item(scenery_menu_, scenery_low_command, L"&Low");
            item(scenery_menu_, scenery_high_command, L"&High");
            const auto accessibility = submenu(native, L"&Accessibility");
            for (auto& setting : presentation_menus_) {
                setting.menu = submenu(accessibility, setting.label);
                for (int value = setting.minimum; value <= setting.maximum; ++value) {
                    if (value % presentation_menu_step != 0 &&
                        value != options_.presentation.*(setting.value)) {
                        continue;
                    }
                    const auto label = std::to_wstring(value) + L"%";
                    item(setting.menu, setting.command + value, label.c_str());
                }
            }
            item(accessibility, reset_accessibility_command, L"&Reset accessibility");
            update_menu();
        } catch (...) {
            destroy_menu();
            throw;
        }
    }

    void destroy_menu() {
        if (menu_ && IsMenu(menu_)) { DestroyMenu(menu_); }
        menu_ = nullptr;
    }

    void update_menu() {
        translate_bar();
        for (const auto& setting : presentation_menus_) {
            CheckMenuRadioItem(setting.menu, setting.command + setting.minimum,
                               setting.command + setting.maximum,
                               setting.command + options_.presentation.*(setting.value), MF_BYCOMMAND);
        }
        for (const auto& level : levels_) {
            CheckMenuRadioItem(level.menu, level.command, level.command + detail::full_output_volume,
                               level.command + options_.audio.*(level.value), MF_BYCOMMAND);
        }
        CheckMenuItem(display_menu_, fullscreen_command, MF_BYCOMMAND |
                      (options_.mode == WindowMode::borderless ? MF_CHECKED : MF_UNCHECKED));
        CheckMenuRadioItem(resolution_menu_, original_resolution_command, wide_resolution_command,
                           original_resolution_command + static_cast<UINT>(options_.resolution),
                           MF_BYCOMMAND);
        CheckMenuRadioItem(effects_menu_, original_effects_command, high_effects_command,
                           original_effects_command + static_cast<UINT>(options_.combat_effects),
                           MF_BYCOMMAND);
        CheckMenuRadioItem(scenery_menu_, scenery_original_command, scenery_high_command,
                           scenery_original_command + static_cast<UINT>(options_.scenery), MF_BYCOMMAND);
        CheckMenuRadioItem(lighting_menu_, lighting_off_command, lighting_high_command,
                           lighting_off_command + static_cast<UINT>(options_.lighting), MF_BYCOMMAND);
        CheckMenuRadioItem(fog_menu_, fog_off_command, haze_command,
                           fog_off_command + static_cast<UINT>(options_.fog), MF_BYCOMMAND);
        CheckMenuRadioItem(distance_menu_, original_distance_command, maximum_distance_command,
                           original_distance_command + static_cast<UINT>(options_.draw_distance), MF_BYCOMMAND);
        CheckMenuRadioItem(motion_menu_, original_motion_command, smooth_motion_command,
                           options_.motion == MotionMode::original ? original_motion_command : smooth_motion_command, MF_BYCOMMAND);
        CheckMenuRadioItem(scaling_menu_, aspect_command, stretch_command,
                           options_.scaling == DisplayScaling::aspect ? aspect_command : stretch_command, MF_BYCOMMAND);
    }

    void update_bounds(HWND handle) {
        if (changing_mode_ || options_.mode != WindowMode::windowed || IsIconic(handle) || IsZoomed(handle)) { return; }
        RECT rectangle{}, client{};
        if (!GetWindowRect(handle, &rectangle) || !GetClientRect(handle, &client) || client.right <= 0 || client.bottom <= 0) { return; }
        options_.window_width = client.right;
        options_.window_height = client.bottom;
        options_.position = WindowPosition{rectangle.left, rectangle.top};
    }

    void set_mode(WindowMode mode) {
        if (mode == options_.mode) { return; }
        const auto old_options = options_;
        const auto old_style = GetWindowLongPtrW(handle_, GWL_STYLE);
        WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
        if (!GetWindowPlacement(handle_, &placement)) { throw std::runtime_error("Cannot read window placement"); }
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if (!GetMonitorInfoW(MonitorFromWindow(handle_, MONITOR_DEFAULTTONEAREST), &monitor)) {
            throw std::runtime_error("Cannot find the window monitor");
        }
        changing_mode_ = true;
        options_.mode = mode;
        try {
            if (mode == WindowMode::borderless) {
                windowed_ = placement;
                if ((old_style & WS_VISIBLE) == 0) { windowed_.showCmd = SW_SHOWNORMAL; }
                windowed_style_ = old_style;
                if (!SetMenu(handle_, nullptr) ||
                    !SetWindowLongPtrW(handle_, GWL_STYLE, (old_style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW)) | WS_POPUP) ||
                    !SetWindowPos(handle_, nullptr, monitor.rcMonitor.left, monitor.rcMonitor.top,
                                  monitor.rcMonitor.right - monitor.rcMonitor.left,
                                  monitor.rcMonitor.bottom - monitor.rcMonitor.top, SWP_NOZORDER | SWP_FRAMECHANGED)) {
                    throw std::runtime_error("Cannot enter borderless fullscreen");
                }
            } else {
                const auto style = windowed_style_ | (old_style & WS_VISIBLE);
                if (!SetWindowLongPtrW(handle_, GWL_STYLE, style) || !SetMenu(handle_, menu_) ||
                    !SetWindowPlacement(handle_, &windowed_) ||
                    !SetWindowPos(handle_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED)) {
                    throw std::runtime_error("Cannot restore the window");
                }
            }
        } catch (...) {
            SetWindowLongPtrW(handle_, GWL_STYLE, old_style);
            SetMenu(handle_, old_options.mode == WindowMode::windowed ? menu_ : nullptr);
            SetWindowPlacement(handle_, &placement);
            SetWindowPos(handle_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            options_ = old_options;
            changing_mode_ = false;
            throw;
        }
        changing_mode_ = false;
        update_bounds(handle_);
        update_menu();
        keys_.fill(false);
        time_reset_ = true;
    }

    void request_options() {
        native_menu_requested_ = true;
        release_input();
    }

    bool command(UINT command) {
        if (command == options_command) {
            request_options();
            return true;
        }
        if (command == suspend_command || command == resume_command) {
            session_action_ = command == suspend_command ? SessionAction::suspend : SessionAction::resume;
            return true;
        }
        if (command == fullscreen_command) {
            set_mode(options_.mode == WindowMode::windowed ? WindowMode::borderless : WindowMode::windowed);
            return true;
        }
        if (command == reset_accessibility_command) {
            options_.presentation = {};
        } else if (command == aspect_command || command == stretch_command) {
            options_.scaling = command == aspect_command ? DisplayScaling::aspect : DisplayScaling::stretch;
        } else if (command == original_motion_command || command == smooth_motion_command) {
            options_.motion = command == original_motion_command ? MotionMode::original : MotionMode::smooth;
            keys_.fill(false);
            time_reset_ = true;
        } else if (command >= original_resolution_command && command <= wide_resolution_command) {
            options_.resolution = static_cast<RenderResolution>(command - original_resolution_command);
            keys_.fill(false);
            time_reset_ = true;
        } else if (command >= scenery_original_command && command <= scenery_high_command) {
            options_.scenery = static_cast<SceneryQuality>(command - scenery_original_command);
            keys_.fill(false);
            time_reset_ = true;
        } else if (command >= lighting_off_command && command <= lighting_high_command) {
            options_.lighting = static_cast<LightingQuality>(command - lighting_off_command);
            keys_.fill(false);
            time_reset_ = true;
        } else if (command >= original_effects_command && command <= high_effects_command) {
            options_.combat_effects = static_cast<CombatEffectQuality>(command - original_effects_command);
            keys_.fill(false);
            time_reset_ = true;
        } else if (command >= fog_off_command && command <= haze_command) {
            options_.fog = static_cast<DistanceFog>(command - fog_off_command);
            keys_.fill(false);
            time_reset_ = true;
        } else if (command >= original_distance_command && command <= maximum_distance_command) {
            options_.draw_distance = static_cast<DrawDistance>(command - original_distance_command);
            keys_.fill(false);
            time_reset_ = true;
        } else {
            const auto setting = std::find_if(
                presentation_menus_.begin(), presentation_menus_.end(), [command](const auto& menu) {
                    return command >= menu.command + menu.minimum && command <= menu.command + menu.maximum;
                });
            if (setting != presentation_menus_.end()) {
                options_.presentation.*(setting->value) = static_cast<int>(command - setting->command);
                update_menu();
                InvalidateRect(handle_, nullptr, FALSE);
                return true;
            }
            const auto found = std::find_if(levels_.begin(), levels_.end(), [command](const auto& level) {
                return command >= level.command && command <= level.command + detail::full_output_volume;
            });
            if (found == levels_.end()) { return false; }
            options_.audio.*(found->value) = static_cast<int>(command - found->command);
        }
        update_menu();
        InvalidateRect(handle_, nullptr, FALSE);
        return true;
    }

    void release_surface() {
        if (!surface_) { return; }
        SelectObject(surface_, previous_bitmap_);
        DeleteObject(surface_bitmap_);
        DeleteDC(surface_);
        surface_ = nullptr;
        surface_bitmap_ = nullptr;
        previous_bitmap_ = nullptr;
    }

    bool resize_surface(HDC dc, int width, int height) {
        if (surface_ && surface_width_ == width && surface_height_ == height) { return true; }
        const auto surface = CreateCompatibleDC(dc);
        if (!surface) { return false; }
        const auto bitmap = CreateCompatibleBitmap(dc,width,height);
        if (!bitmap) { DeleteDC(surface); return false; }
        const auto previous = SelectObject(surface,bitmap);
        if (!previous) { DeleteObject(bitmap); DeleteDC(surface); return false; }
        release_surface();
        surface_ = surface; surface_bitmap_ = bitmap; previous_bitmap_ = previous;
        surface_width_ = width; surface_height_ = height;
        return true;
    }

    static LRESULT CALLBACK procedure(HWND handle, UINT message, WPARAM word, LPARAM value) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(value)->lpCreateParams);
            SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) {
            return DefWindowProcW(handle, message, word, value);
        }
        switch (message) {
        case WM_COMMAND:
            try {
                if (self->command(static_cast<UINT>(word & 0xffff))) { return 0; }
            } catch (const std::exception& error) { self->notice_ = error.what(); }
            return DefWindowProcW(handle, message, word, value);
        case WM_MOVE:
        case WM_SIZE:
            self->update_bounds(handle);
            return 0;
        case WM_ENTERMENULOOP:
        case WM_ENTERSIZEMOVE:
            self->keys_.fill(false);
            self->time_reset_ = true;
            return 0;
        case WM_EXITMENULOOP:
        case WM_EXITSIZEMOVE:
            self->time_reset_ = true;
            return 0;
        case WM_MOUSEWHEEL:
            self->pointer_.wheel = static_cast<short>(word >> 16);
            return 0;
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN: {
            RECT area{};
            GetClientRect(handle, &area);
            self->pointer_.point(static_cast<short>(value), static_cast<short>(value >> 16),
                                 area.right, area.bottom, self->options_.scaling);
            if (message != WM_MOUSEMOVE) {
                self->pointer_.click = message == WM_LBUTTONDOWN;
                self->pointer_.back = message == WM_RBUTTONDOWN;
            }
            return 0;
        }
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP: {
            if (message == WM_SYSKEYDOWN && word == 'N' && (value & (LPARAM{1} << 29)) != 0) {
                if ((value & (LPARAM{1} << 30)) == 0) {
                    self->request_options();
                }
                return 0;
            }
            if (message == WM_SYSKEYDOWN && word == VK_RETURN && (value & (LPARAM{1} << 29)) != 0) {
                if ((value & (LPARAM{1} << 30)) == 0) {
                    try {
                        self->set_mode(self->options_.mode == WindowMode::windowed ? WindowMode::borderless : WindowMode::windowed);
                    } catch (const std::exception& error) { self->notice_ = error.what(); }
                }
                return 0;
            }
            const auto scan = word == VK_PAUSE ? pause_scan :
                static_cast<unsigned>((value >> 16) & 0x7f) | ((value & (1L << 24)) != 0 ? 0x80U : 0U);
            if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) &&
                (value & (LPARAM{1} << 30)) != 0 && !self->keys_[scan]) {
                return 0;
            }
            self->keys_[scan] = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
            if (word == VK_ESCAPE && self->keys_[scan]) {
                if (self->escape_action_ == EscapeAction::quit) { DestroyWindow(handle); }
                if (self->escape_action_ == EscapeAction::native_menu && (value & (LPARAM{1} << 30)) == 0) {
                    self->request_options();
                }
            }
            if (word == VK_MENU) { return DefWindowProcW(handle, message, word, value); }
            return 0;
        }
        case WM_KILLFOCUS:
            self->keys_.fill(false);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            const auto dc = BeginPaint(handle, &paint);
            RECT area{};
            GetClientRect(handle, &area);
            if (area.right <= 0 || area.bottom <= 0 || !self->resize_surface(dc,area.right,area.bottom)) {
                EndPaint(handle,&paint);
                return 0;
            }
            const auto surface = self->surface_;
            FillRect(surface, &area, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            const FrameSize frame{static_cast<int>(self->info_.bmiHeader.biWidth),
                                  static_cast<int>(-self->info_.bmiHeader.biHeight)};
            const auto view = display_viewport(frame, area.right, area.bottom, self->options_.scaling);
            if (!self->pixels_.empty()) {
                SetStretchBltMode(surface, COLORONCOLOR);
                StretchDIBits(surface, view.x, view.y, view.width, view.height,
                              0, 0, self->info_.bmiHeader.biWidth, -self->info_.bmiHeader.biHeight,
                              self->pixels_.data(), &self->info_, DIB_RGB_COLORS, SRCCOPY);
            }
            BitBlt(dc,0,0,area.right,area.bottom,surface,0,0,SRCCOPY);
            EndPaint(handle, &paint);
            return 0;
        }
        case WM_DESTROY:
            self->update_bounds(handle);
            // Windows owns an attached menu through window destruction.
            if (GetMenu(handle) == self->menu_) { self->menu_ = nullptr; }
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(handle, message, word, value);
        }
    }

    HWND handle_ = nullptr;
    TimerResolution timer_resolution_;
    NativeOptions options_;
    HMENU resolution_menu_ = nullptr, distance_menu_ = nullptr, fog_menu_ = nullptr, effects_menu_ = nullptr,
          lighting_menu_ = nullptr, scenery_menu_ = nullptr;
    HMENU menu_ = nullptr, display_menu_ = nullptr, scaling_menu_ = nullptr, motion_menu_ = nullptr;
    std::array<PresentationMenu, 4> presentation_menus_{
        {{hud_scale_command, nullptr, &PresentationOptions::hud_scale, L"&HUD size",
          full_presentation_intensity, maximum_overlay_scale},
         {text_scale_command, nullptr, &PresentationOptions::text_scale, L"&Text size",
          full_presentation_intensity, maximum_overlay_scale},
         {camera_motion_command, nullptr, &PresentationOptions::camera_motion, L"&Camera motion", 0,
          full_presentation_intensity},
         {flash_command, nullptr, &PresentationOptions::flashes, L"&Flashes", 0,
          full_presentation_intensity}}};
    std::array<LevelMenu, 3> levels_{{
        {master_command, nullptr, &detail::OutputLevels::master, L"&Master"},
        {music_command, nullptr, &detail::OutputLevels::music, L"&Music (CD)"},
        {effects_command, nullptr, &detail::OutputLevels::effects, L"&Effects && movies"}
    }};
    WINDOWPLACEMENT windowed_{sizeof(WINDOWPLACEMENT)};
    LONG_PTR windowed_style_ = 0;
    bool changing_mode_ = false, time_reset_ = false;
    std::string notice_;
    SessionAction session_action_ = SessionAction::none;
    HDC surface_ = nullptr;
    HBITMAP surface_bitmap_ = nullptr;
    HGDIOBJ previous_bitmap_ = nullptr;
    int surface_width_ = 0, surface_height_ = 0;
    BITMAPINFO info_{};
    NativeInput inputs_;
    PadInput pad_{inputs_, options_.controller};
    MenuPointer pointer_;
    bool native_menu_requested_ = false, back_ = false;
    KeyboardState keys_{};
    EscapeAction escape_action_ = EscapeAction::quit;
    std::vector<std::uint32_t> pixels_;
};

Window::Window(NativeOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
Window::~Window() = default;
void Window::release_input() {
    impl_->release_input();
}
SessionAction Window::take_session_action() {
    return impl_->take_session_action();
}
void Window::notice(std::string message) {
    impl_->notice(std::move(message));
}
bool Window::poll() { return impl_->poll(); }
bool Window::focused() const { return impl_->focused(); }
KeyboardState Window::keys() const { return impl_->keys(); }
void Window::present(const MissionFrame& frame, std::chrono::steady_clock::time_point) {
    impl_->present(frame);
}
void Window::escape_action(EscapeAction action) { impl_->escape_action(action); }
NativeOptions Window::options() const { return impl_->options(); }
RenderBackend Window::backend() const { return RenderBackend::software; }
std::string Window::graphics_driver() const { return "Win32 software presentation"; }
void Window::input_mode(InputMode mode) { impl_->input_mode(mode); }
void Window::dispatched() { impl_->dispatched(); }
void Window::controller(const PadSample& sample) { impl_->controller(sample); }
void Window::gameplay_bindings(const std::array<std::uint32_t, 11>& bindings) {
    impl_->gameplay_bindings(bindings);
}
MenuPointer Window::take_menu_pointer() { return impl_->take_menu_pointer(); }
bool Window::take_native_menu_request() { return impl_->take_native_menu_request(); }
void Window::configure(const NativeOptions& options) { impl_->configure(options); }
bool Window::take_time_reset() { return impl_->take_time_reset(); }

}
