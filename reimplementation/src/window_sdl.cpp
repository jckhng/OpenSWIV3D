#include "window.hpp"
#include "gles_renderer.hpp"
#include "sdl_runtime.hpp"
#include "native_input.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <iostream>
#include <utility>

namespace swiv3d::host {
namespace {
class FrameStats {
public:
    void presented(FrameSize size) {
        if (!enabled_) {
            return;
        }
        const auto now = Clock::now();
        if (size.width != size_.width || size.height != size_.height || start_ == Clock::time_point{}) {
            size_ = size;
            start_ = previous_ = now;
            count_ = 0;
            return;
        }
        const auto gap = std::chrono::duration<double, std::milli>(now - previous_).count();
        previous_ = now;
        intervals_[count_++] = gap;
        if (count_ < intervals_.size() && now - start_ < std::chrono::seconds(2)) {
            return;
        }
        const auto seconds = std::chrono::duration<double>(now - start_).count();
        std::sort(intervals_.begin(), intervals_.begin() + count_);
        std::cout << "Present " << size.width << 'x' << size.height << " frames=" << count_
                  << " fps=" << count_ / seconds << " p95_ms=" << intervals_[(count_ * 95 - 1) / 100]
                  << " max_ms=" << intervals_[count_ - 1] << std::endl;
        start_ = now;
        count_ = 0;
    }

private:
    using Clock = std::chrono::steady_clock;
    const bool enabled_ = std::getenv("OPENSWIV3D_FRAME_STATS") != nullptr;
    Clock::time_point start_{}, previous_{};
    FrameSize size_{};
    std::array<double, 240> intervals_{};
    std::size_t count_ = 0;
};

struct Key {
    SDL_Scancode native;
    unsigned dos;
};
constexpr unsigned letter_scans[]{0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                  0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c};
constexpr Key extra_keys[]{
    {SDL_SCANCODE_ESCAPE, 0x01},       {SDL_SCANCODE_RETURN, 0x1c},      {SDL_SCANCODE_BACKSPACE, 0x0e},
    {SDL_SCANCODE_TAB, 0x0f},          {SDL_SCANCODE_SPACE, 0x39},       {SDL_SCANCODE_MINUS, 0x0c},
    {SDL_SCANCODE_EQUALS, 0x0d},       {SDL_SCANCODE_LEFTBRACKET, 0x1a}, {SDL_SCANCODE_RIGHTBRACKET, 0x1b},
    {SDL_SCANCODE_BACKSLASH, 0x2b},    {SDL_SCANCODE_SEMICOLON, 0x27},   {SDL_SCANCODE_APOSTROPHE, 0x28},
    {SDL_SCANCODE_GRAVE, 0x29},        {SDL_SCANCODE_COMMA, 0x33},       {SDL_SCANCODE_PERIOD, 0x34},
    {SDL_SCANCODE_SLASH, 0x35},        {SDL_SCANCODE_CAPSLOCK, 0x3a},    {SDL_SCANCODE_LSHIFT, 0x2a},
    {SDL_SCANCODE_RSHIFT, 0x36},       {SDL_SCANCODE_LCTRL, 0x1d},       {SDL_SCANCODE_RCTRL, 0x9d},
    {SDL_SCANCODE_LALT, 0x38},         {SDL_SCANCODE_RALT, 0xb8},        {SDL_SCANCODE_UP, 0xc8},
    {SDL_SCANCODE_DOWN, 0xd0},         {SDL_SCANCODE_LEFT, 0xcb},        {SDL_SCANCODE_RIGHT, 0xcd},
    {SDL_SCANCODE_HOME, 0xc7},         {SDL_SCANCODE_END, 0xcf},         {SDL_SCANCODE_PAGEUP, 0xc9},
    {SDL_SCANCODE_PAGEDOWN, 0xd1},     {SDL_SCANCODE_INSERT, 0xd2},      {SDL_SCANCODE_DELETE, 0xd3},
    {SDL_SCANCODE_F11, 0x57},          {SDL_SCANCODE_F12, 0x58},         {SDL_SCANCODE_PAUSE, pause_scan},
    {SDL_SCANCODE_NUMLOCKCLEAR, 0x45}, {SDL_SCANCODE_SCROLLLOCK, 0x46},  {SDL_SCANCODE_KP_DIVIDE, 0xb5},
    {SDL_SCANCODE_KP_MULTIPLY, 0x37},  {SDL_SCANCODE_KP_MINUS, 0x4a},    {SDL_SCANCODE_KP_PLUS, 0x4e},
    {SDL_SCANCODE_KP_ENTER, 0x9c},     {SDL_SCANCODE_KP_0, 0x52},        {SDL_SCANCODE_KP_1, 0x4f},
    {SDL_SCANCODE_KP_2, 0x50},         {SDL_SCANCODE_KP_3, 0x51},        {SDL_SCANCODE_KP_4, 0x4b},
    {SDL_SCANCODE_KP_5, 0x4c},         {SDL_SCANCODE_KP_6, 0x4d},        {SDL_SCANCODE_KP_7, 0x47},
    {SDL_SCANCODE_KP_8, 0x48},         {SDL_SCANCODE_KP_9, 0x49},        {SDL_SCANCODE_KP_PERIOD, 0x53},
    {SDL_SCANCODE_PRINTSCREEN, 0xb7}};

unsigned scan(SDL_Scancode key) {
    if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z) {
        return letter_scans[key - SDL_SCANCODE_A];
    }
    if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_0) {
        return 0x02 + key - SDL_SCANCODE_1;
    }
    if (key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F10) {
        return 0x3b + key - SDL_SCANCODE_F1;
    }
    for (const auto& item : extra_keys) {
        if (item.native == key) {
            return item.dos;
        }
    }
    return 0;
}

struct GlContext {
    SDL_GLContext value = nullptr;
    ~GlContext() {
        if (value) {
            SDL_GL_DeleteContext(value);
        }
    }
};
}

class Window::Impl {
public:
    explicit Impl(NativeOptions options) : options_(std::move(options)) {
        validate_native_options(options_);
        SDL_Rect display{};
        if (SDL_GetDisplayUsableBounds(0, &display) != 0) {
            throw sdl_error("Cannot read display bounds");
        }
        const int width = std::min(options_.window_width, display.w),
                  height = std::min(options_.window_height, display.h);
        const int x = options_.position ? std::clamp(options_.position->x, display.x, display.x + display.w - width)
                                        : SDL_WINDOWPOS_CENTERED;
        const int y = options_.position ? std::clamp(options_.position->y, display.y, display.y + display.h - height)
                                        : SDL_WINDOWPOS_CENTERED;
        Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
        if (options_.mode == WindowMode::borderless) {
            flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        }
        if (options_.renderer == RenderBackend::gles) {
#ifdef _WIN32
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
            constexpr auto profile = GlProfile::desktop;
#else
            SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
            constexpr auto profile = GlProfile::embedded;
#endif
            SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
            SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
            SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
            flags |= SDL_WINDOW_OPENGL;
            create(x, y, width, height, flags);
            context_.value = SDL_GL_CreateContext(window_.get());
            if (!context_.value) {
                throw sdl_error("Cannot create the requested OpenGL context");
            }
            gpu_ =
                std::make_unique<GlesRenderer>([](const char* name) { return SDL_GL_GetProcAddress(name); }, profile);
            SDL_GL_SetSwapInterval(1);
            std::cout << "GPU " << gpu_->driver() << '\n';
        } else {
            create(x, y, width, height, flags);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
            renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_SOFTWARE));
            if (!renderer_) {
                throw sdl_error("Cannot create software presentation");
            }
        }
    }

    bool poll() {
        SDL_Event event{};
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_QUIT:
                open_ = false;
                break;
            case SDL_WINDOWEVENT:
                if (event.window.event == SDL_WINDOWEVENT_CLOSE) {
                    open_ = false;
                }
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    focused_ = false;
                    release_keys();
                }
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                    focused_ = true;
                    time_reset_ = true;
                }
                if (event.window.event == SDL_WINDOWEVENT_MOVED || event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                    bounds();
                }
                break;
            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                const bool down = event.type == SDL_KEYDOWN;
                if (!focused_) {
                    break;
                }
                if (event.key.keysym.scancode == SDL_SCANCODE_RETURN && (event.key.keysym.mod & KMOD_ALT) != 0) {
                    if (down && !event.key.repeat) {
                        fullscreen();
                    }
                    break;
                }
                if (event.key.keysym.scancode == SDL_SCANCODE_N && (event.key.keysym.mod & KMOD_ALT) != 0) {
                    if (down && !event.key.repeat) { native_menu_requested_ = true; release_input(); }
                    break;
                }
                const auto key = scan(event.key.keysym.scancode);
                if (key) {
                    inputs_.push(InputSource::keyboard, key, down);
                }
                if (key == 0x01 && down && escape_ == EscapeAction::quit) {
                    open_ = false;
                }
                break;
            }
            case SDL_CONTROLLERAXISMOTION:
                if (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
                    control(PadControl::l2, event.caxis.value > trigger_threshold);
                }
                if (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                    control(PadControl::r2, event.caxis.value > trigger_threshold);
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP:
                button(event.cbutton.button, event.type == SDL_CONTROLLERBUTTONDOWN);
                break;
            case SDL_JOYBUTTONDOWN:
            case SDL_JOYBUTTONUP:
                if (!SDL_GameControllerFromInstanceID(event.jbutton.which)) {
                    constexpr int raw[]{SDL_CONTROLLER_BUTTON_A,
                                        SDL_CONTROLLER_BUTTON_B,
                                        SDL_CONTROLLER_BUTTON_X,
                                        SDL_CONTROLLER_BUTTON_Y,
                                        SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
                                        SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
                                        SDL_CONTROLLER_BUTTON_BACK,
                                        SDL_CONTROLLER_BUTTON_START};
                    if (event.jbutton.button < std::size(raw)) {
                        button(raw[event.jbutton.button], event.type == SDL_JOYBUTTONDOWN);
                    }
                }
                break;
            case SDL_JOYAXISMOTION:
                if (!SDL_GameControllerFromInstanceID(event.jaxis.which)) {
                    constexpr int navigation_threshold = 16000;
                    if (event.jaxis.axis == 0) {
                        button(SDL_CONTROLLER_BUTTON_DPAD_LEFT, event.jaxis.value < -navigation_threshold);
                        button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, event.jaxis.value > navigation_threshold);
                    } else if (event.jaxis.axis == 1) {
                        button(SDL_CONTROLLER_BUTTON_DPAD_UP, event.jaxis.value < -navigation_threshold);
                        button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, event.jaxis.value > navigation_threshold);
                    }
                }
                break;
            case SDL_JOYHATMOTION:
                if (!SDL_GameControllerFromInstanceID(event.jhat.which)) {
                    button(SDL_CONTROLLER_BUTTON_DPAD_UP, (event.jhat.value & SDL_HAT_UP) != 0);
                    button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, (event.jhat.value & SDL_HAT_DOWN) != 0);
                    button(SDL_CONTROLLER_BUTTON_DPAD_LEFT, (event.jhat.value & SDL_HAT_LEFT) != 0);
                    button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, (event.jhat.value & SDL_HAT_RIGHT) != 0);
                }
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
            case SDL_JOYDEVICEREMOVED:
                release_keys();
                break;
            default:
                break;
            }
        }
        return open_;
    }

    bool focused() const { return focused_ && (SDL_GetWindowFlags(window_.get()) & SDL_WINDOW_MINIMIZED) == 0; }
    InputDelivery delivery() const {
        return input_mode_ == InputMode::gameplay ? InputDelivery::gameplay : InputDelivery::menu;
    }
    KeyboardState keys() const {
        return inputs_.keys(delivery());
    }
    void escape_action(EscapeAction action) { escape_ = action; }
    NativeOptions options() {
        bounds();
        return options_;
    }
    bool take_time_reset() { return std::exchange(time_reset_, false); }
    RenderBackend backend() const { return options_.renderer; }
    std::string graphics_driver() const { return gpu_ ? gpu_->driver() : "SDL2 software presentation"; }

    bool take_native_menu_request() { return std::exchange(native_menu_requested_,false); }
    void release_input() {
        inputs_.reset(InputReset::wait_for_release);
        for (std::size_t index = 0; index < controls_.size(); ++index) {
            blocked_controls_[index] = blocked_controls_[index] || controls_[index];
        }
        wheel_ = false;
        time_reset_ = true;
    }
    void gameplay_bindings(const std::array<std::uint32_t, 11>& bindings) {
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
    void configure(const NativeOptions& options) {
        validate_native_options(options);
        if (options.renderer != options_.renderer) { throw std::runtime_error("Renderer changes require a new window"); }
        if (options.mode != options_.mode) {
            if (SDL_SetWindowFullscreen(window_.get(),options.mode == WindowMode::borderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0) {
                throw sdl_error("Cannot change native fullscreen mode");
            }
        }
        if (options.controller.bindings != options_.controller.bindings) {
            block_controls();
        }
        options_ = options;
        rebuild_pad();
    }

    void input_mode(InputMode mode) {
        if (mode == input_mode_) {
            return;
        }
        block_controls();
        input_mode_ = mode;
        inputs_.reset(InputSource::text, InputReset::discard);
        wheel_ = false;
    }
    void dispatched() {
        inputs_.dispatched(delivery());
    }

    void present(const MissionFrame& frame) {
        if (gpu_) {
            gpu_->render(frame);
            int width = 0, height = 0;
            SDL_GL_GetDrawableSize(window_.get(), &width, &height);
            gpu_->present(width, height, options_.scaling);
            SDL_GL_SwapWindow(window_.get());
            stats_.presented(frame.size);
            return;
        }
        if (frame.pixels.size() != static_cast<std::size_t>(frame.size.width) * frame.size.height) {
            throw std::runtime_error("Software presentation requires a pixel frame");
        }
        if (!texture_ || texture_size_.width != frame.size.width || texture_size_.height != frame.size.height) {
            texture_.reset(SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                             frame.size.width, frame.size.height));
            if (!texture_) {
                throw sdl_error("Cannot allocate SDL2 frame texture");
            }
            texture_size_ = frame.size;
        }
        expand_pixels(frame, pixels_, 0xff000000U);
        if (SDL_UpdateTexture(texture_.get(), nullptr, pixels_.data(), frame.size.width * sizeof(std::uint32_t)) != 0) {
            throw sdl_error("Cannot upload SDL2 frame");
        }
        int width = 0, height = 0;
        SDL_GetRendererOutputSize(renderer_.get(), &width, &height);
        const auto view = display_viewport(frame.size, width, height, options_.scaling);
        const SDL_Rect destination{view.x, view.y, view.width, view.height};
        SDL_SetRenderDrawColor(renderer_.get(), 0, 0, 0, 255);
        SDL_RenderClear(renderer_.get());
        SDL_RenderCopy(renderer_.get(), texture_.get(), nullptr, &destination);
        SDL_RenderPresent(renderer_.get());
        stats_.presented(frame.size);
    }

private:
    void create(int x, int y, int width, int height, Uint32 flags) {
        window_.reset(
            SDL_CreateWindow("OpenSWIV3D | libsmacker LGPL 2.1+ | see NOTICE.md", x, y, width, height, flags));
        if (!window_) {
            throw sdl_error("Cannot create SDL2 window");
        }
    }
    void bounds() {
        if (options_.mode != WindowMode::windowed ||
            (SDL_GetWindowFlags(window_.get()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED)) != 0) {
            return;
        }
        SDL_GetWindowSize(window_.get(), &options_.window_width, &options_.window_height);
        WindowPosition position;
        SDL_GetWindowPosition(window_.get(), &position.x, &position.y);
        options_.position = position;
    }
    void release_keys() {
        inputs_.reset(InputReset::discard);
        controls_.fill(false);
        blocked_controls_.fill(false);
        wheel_ = false;
        time_reset_ = true;
    }
    void block_controls() {
        for (std::size_t index = 0; index < controls_.size(); ++index) {
            blocked_controls_[index] = blocked_controls_[index] || controls_[index];
        }
        inputs_.reset(InputSource::controller, InputReset::discard);
    }
    void fullscreen() {
        bounds();
        const auto mode = options_.mode == WindowMode::windowed ? WindowMode::borderless : WindowMode::windowed;
        if (SDL_SetWindowFullscreen(window_.get(),
                                    mode == WindowMode::borderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0) {
            std::cerr << sdl_error("Cannot change fullscreen mode").what() << '\n';
            return;
        }
        options_.mode = mode;
        release_keys();
    }
    void queue(unsigned scan) {
        inputs_.push(InputSource::text, scan, true);
        inputs_.push(InputSource::text, scan, false);
    }
    unsigned selected_letter() const {
        return character_ < 26 ? letter_scans[character_] : character_ == 35 ? 0x0b : 0x02 + character_ - 26;
    }
    void button(int button, bool down) {
        if (!focused_) {
            return;
        }
        if (button == SDL_CONTROLLER_BUTTON_BACK) {
            if (down) { native_menu_requested_ = true; release_input(); }
            return;
        }
        struct Mapping {
            int button;
            PadControl control;
        };
        constexpr Mapping mappings[]{{SDL_CONTROLLER_BUTTON_A, PadControl::a},
                                     {SDL_CONTROLLER_BUTTON_B, PadControl::b},
                                     {SDL_CONTROLLER_BUTTON_X, PadControl::x},
                                     {SDL_CONTROLLER_BUTTON_Y, PadControl::y},
                                     {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PadControl::l1},
                                     {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PadControl::r1},
                                     {SDL_CONTROLLER_BUTTON_START, PadControl::start},
                                     {SDL_CONTROLLER_BUTTON_LEFTSTICK, PadControl::l3},
                                     {SDL_CONTROLLER_BUTTON_RIGHTSTICK, PadControl::r3},
                                     {SDL_CONTROLLER_BUTTON_DPAD_LEFT, PadControl::left},
                                     {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PadControl::right},
                                     {SDL_CONTROLLER_BUTTON_DPAD_UP, PadControl::up},
                                     {SDL_CONTROLLER_BUTTON_DPAD_DOWN, PadControl::down}};
        for (const auto& mapping : mappings) {
            if (mapping.button == button) {
                control(mapping.control, down);
                return;
            }
        }
    }
    void control(PadControl button, bool down) {
        if (!focused_) {
            return;
        }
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
    void rebuild_pad() {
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
                put(gameplay_bindings_[action], held(options_.controller.bindings[action]));
            }
            put(pause_scan, held(options_.controller.bindings[pad_pause_action]));
            put(0x01, held(options_.controller.bindings[pad_abort_action]));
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

    SdlSubsystem runtime_{SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER};
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    GlContext context_;
    std::unique_ptr<GlesRenderer> gpu_;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer_{nullptr, SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture_{nullptr, SDL_DestroyTexture};
    NativeOptions options_;
    FrameStats stats_;
    FrameSize texture_size_{};
    std::vector<std::uint32_t> pixels_;
    NativeInput inputs_;
    std::array<bool, pad_control_count> controls_{}, blocked_controls_{};
    std::array<std::uint32_t, 11> gameplay_bindings_{
        {0xcb, 0xcd, 0xc8, 0xd0, 0x33, 0x34, 0x39, 0x32, 0xc9, 0xd1, 0x1d}};
    bool native_menu_requested_ = false;
    EscapeAction escape_ = EscapeAction::quit;
    InputMode input_mode_ = InputMode::menu;
    bool open_ = true, focused_ = true, time_reset_ = false, wheel_ = false;
    int character_ = 0;
};

Window::Window(NativeOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
Window::~Window() = default;
bool Window::take_native_menu_request() { return impl_->take_native_menu_request(); }
void Window::configure(const NativeOptions& options) { impl_->configure(options); }
void Window::release_input() { impl_->release_input(); }
void Window::gameplay_bindings(const std::array<std::uint32_t, 11>& bindings) {
    impl_->gameplay_bindings(bindings);
}
bool Window::poll() {
    return impl_->poll();
}
bool Window::focused() const {
    return impl_->focused();
}
KeyboardState Window::keys() const {
    return impl_->keys();
}
void Window::present(const MissionFrame& frame) {
    impl_->present(frame);
}
void Window::escape_action(EscapeAction action) {
    impl_->escape_action(action);
}
NativeOptions Window::options() const {
    return impl_->options();
}
bool Window::take_time_reset() {
    return impl_->take_time_reset();
}
RenderBackend Window::backend() const {
    return impl_->backend();
}
std::string Window::graphics_driver() const {
    return impl_->graphics_driver();
}
void Window::input_mode(InputMode mode) {
    impl_->input_mode(mode);
}
void Window::dispatched() {
    impl_->dispatched();
}

}
