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

#ifdef _WIN32
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#endif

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

void set_swap_interval(MotionMode motion) {
    // Let a late smooth frame present immediately instead of missing another refresh.
    if (motion != MotionMode::smooth || SDL_GL_SetSwapInterval(-1) != 0) {
        SDL_GL_SetSwapInterval(1);
    }
}

#ifdef _WIN32
// The game thread lends one frame until its GL commands are submitted. Only the
// display wait overlaps the next update, so no extra frames queue behind input.
class GlSwapWorker {
public:
    GlSwapWorker(SDL_Window* window, SDL_GLContext context, GlesRenderer& gpu, FrameStats& stats)
        : window_(window), context_(context), gpu_(gpu), stats_(stats) {}

    bool start() {
        if (SDL_GL_MakeCurrent(window_, nullptr) != 0) {
            return false;
        }
        try {
            thread_ = std::thread([this] { run(); });
        } catch (const std::system_error&) {
            // Restore the caller's context below if no thread could be created.
        }
        if (thread_.joinable()) {
            std::unique_lock<std::mutex> guard(mutex_);
            changed_.wait(guard, [this] { return ready_; });
            if (active_) {
                return true;
            }
            guard.unlock();
            thread_.join();
        }
        if (SDL_GL_MakeCurrent(window_, context_) != 0) {
            throw sdl_error("Cannot restore the OpenGL context");
        }
        return false;
    }

    ~GlSwapWorker() {
        if (!thread_.joinable()) {
            return;
        }
        {
            std::lock_guard<std::mutex> guard(mutex_);
            stopping_ = true;
        }
        changed_.notify_one();
        thread_.join();
        SDL_GL_MakeCurrent(window_, context_);
    }

    void present(const MissionFrame& frame, int width, int height, DisplayScaling scaling,
                 std::chrono::steady_clock::time_point deadline) {
        std::unique_lock<std::mutex> guard(mutex_);
        frame_ = &frame;
        deadline_ = deadline;
        width_ = width;
        height_ = height;
        scaling_ = scaling;
        changed_.notify_one();
        changed_.wait(guard, [this] { return !frame_ || failure_; });
        if (failure_) {
            std::rethrow_exception(failure_);
        }
    }

private:
    void run() {
        std::unique_lock<std::mutex> guard(mutex_);
        active_ = SDL_GL_MakeCurrent(window_, context_) == 0;
        ready_ = true;
        changed_.notify_one();
        if (!active_) {
            return;
        }
        set_swap_interval(MotionMode::smooth);
        while (true) {
            changed_.wait(guard, [this] { return frame_ || stopping_; });
            if (stopping_) {
                break;
            }
            const auto size = frame_->size;
            try {
                gpu_.render(*frame_);
                gpu_.present(width_, height_, scaling_);
            } catch (...) {
                failure_ = std::current_exception();
                changed_.notify_one();
                break;
            }
            const auto deadline = deadline_;
            frame_ = nullptr;
            guard.unlock();
            changed_.notify_one();
            // The caller can prepare the next frame while we hold an early swap.
            if (deadline != std::chrono::steady_clock::time_point{}) {
                std::this_thread::sleep_until(deadline);
            }
            SDL_GL_SwapWindow(window_);
            stats_.presented(size);
            guard.lock();
        }
        SDL_GL_MakeCurrent(window_, nullptr);
    }

    SDL_Window* window_;
    SDL_GLContext context_;
    GlesRenderer& gpu_;
    FrameStats& stats_;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool ready_ = false, active_ = false, stopping_ = false;
    const MissionFrame* frame_ = nullptr;
    std::chrono::steady_clock::time_point deadline_{};
    int width_ = 0, height_ = 0;
    DisplayScaling scaling_{};
    std::exception_ptr failure_;
};
#endif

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
            driver_ = gpu_->driver();
            configure_display(options_.motion);
            std::cout << "GPU " << driver_ << '\n';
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
            case SDL_MOUSEWHEEL:
                pointer_.wheel = event.wheel.y;
                break;
            case SDL_MOUSEMOTION:
            case SDL_MOUSEBUTTONDOWN: {
                if (!focused_) { break; }
                const bool motion = event.type == SDL_MOUSEMOTION;
                int width, height;
                SDL_GetWindowSize(window_.get(), &width, &height);
                pointer_.point(motion ? event.motion.x : event.button.x, motion ? event.motion.y : event.button.y,
                               width, height, options_.scaling);
                if (!motion) {
                    pointer_.click = event.button.button == SDL_BUTTON_LEFT;
                    pointer_.back = event.button.button == SDL_BUTTON_RIGHT;
                }
                break;
            }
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
                if (key == 0x01 && down) {
                    if (escape_ == EscapeAction::quit) { open_ = false; }
                    if (escape_ == EscapeAction::native_menu && !event.key.repeat) {
                        native_menu_requested_ = true;
                        release_input();
                    }
                }
                break;
            }
            case SDL_CONTROLLERAXISMOTION:
                if (focused_ && event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
                    pad_.control(PadControl::l2, event.caxis.value > trigger_threshold);
                }
                if (focused_ && event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                    pad_.control(PadControl::r2, event.caxis.value > trigger_threshold);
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
    KeyboardState keys() const { return pad_.keys(); }
    void escape_action(EscapeAction action) { escape_ = action; }
    NativeOptions options() {
        bounds();
        return options_;
    }
    bool take_time_reset() { return std::exchange(time_reset_, false); }
    RenderBackend backend() const { return options_.renderer; }
    std::string graphics_driver() const { return driver_; }

    MenuPointer take_menu_pointer() { return std::exchange(pointer_, {}); }
    bool take_native_menu_request() {
        const bool pause = pad_.take_pause();
        return std::exchange(native_menu_requested_, false) || pause;
    }
    void release_input() {
        pointer_ = {};
        pad_.release_input();
        time_reset_ = true;
    }
    void gameplay_bindings(const std::array<std::uint32_t, 11>& bindings) { pad_.gameplay_bindings(bindings); }
    void configure(const NativeOptions& options) {
        validate_native_options(options);
        if (options.renderer != options_.renderer) { throw std::runtime_error("Renderer changes require a new window"); }
        const bool mode_changed = options.mode != options_.mode;
        if (mode_changed) {
            stop_display();
            if (SDL_SetWindowFullscreen(window_.get(),options.mode == WindowMode::borderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0) {
                throw sdl_error("Cannot change native fullscreen mode");
            }
        }
        if (gpu_ && (mode_changed || options.motion != options_.motion)) {
            configure_display(options.motion);
        }
        if (options.controller.bindings != options_.controller.bindings) {
            pad_.block_controls();
        }
        options_ = options;
    }

    void input_mode(InputMode mode) { pad_.input_mode(mode); }
    void dispatched() { pad_.dispatched(); }

    void present(const MissionFrame& frame, [[maybe_unused]] std::chrono::steady_clock::time_point deadline) {
        if (gpu_) {
            int width = 0, height = 0;
            SDL_GL_GetDrawableSize(window_.get(), &width, &height);
#ifdef _WIN32
            if (worker_) {
                worker_->present(frame, width, height, options_.scaling, deadline);
                return;
            }
#endif
            gpu_->render(frame);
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
    void stop_display() {
#ifdef _WIN32
        if (worker_) {
            worker_.reset();
            if (SDL_GL_GetCurrentContext() != context_.value) {
                throw sdl_error("Cannot restore the OpenGL context");
            }
        }
#endif
    }

    void configure_display(MotionMode motion) {
#ifdef _WIN32
        stop_display();
        if (motion == MotionMode::smooth) {
            auto worker = std::make_unique<GlSwapWorker>(window_.get(), context_.value, *gpu_, stats_);
            if (worker->start()) {
                worker_ = std::move(worker);
                return;
            }
        }
#endif
        set_swap_interval(motion);
    }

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
        pad_.clear();
        time_reset_ = true;
    }
    void fullscreen() {
        bounds();
        const auto mode = options_.mode == WindowMode::windowed ? WindowMode::borderless : WindowMode::windowed;
        stop_display();
        if (SDL_SetWindowFullscreen(window_.get(),
                                    mode == WindowMode::borderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0) {
            std::cerr << sdl_error("Cannot change fullscreen mode").what() << '\n';
            if (gpu_) { configure_display(options_.motion); }
            return;
        }
        if (gpu_) { configure_display(options_.motion); }
        options_.mode = mode;
        release_keys();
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
                pad_.control(mapping.control, down);
                return;
            }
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
    std::string driver_ = "SDL2 software presentation";
#ifdef _WIN32
    std::unique_ptr<GlSwapWorker> worker_;
#endif
    FrameSize texture_size_{};
    std::vector<std::uint32_t> pixels_;
    NativeInput inputs_;
    PadInput pad_{inputs_, options_.controller};
    MenuPointer pointer_;
    bool native_menu_requested_ = false;
    EscapeAction escape_ = EscapeAction::quit;
    bool open_ = true, focused_ = true, time_reset_ = false;
};

Window::Window(NativeOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
Window::~Window() = default;
MenuPointer Window::take_menu_pointer() { return impl_->take_menu_pointer(); }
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
void Window::present(const MissionFrame& frame, std::chrono::steady_clock::time_point deadline) {
    impl_->present(frame, deadline);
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
