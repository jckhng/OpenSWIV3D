#pragma once

#include "swiv3d/mission.hpp"
#include "native_options.hpp"
#include "pad_input.hpp"
#include <chrono>
#include <string>

namespace swiv3d::host {

inline void expand_pixels(const MissionFrame& frame, std::vector<std::uint32_t>& pixels,
                          std::uint32_t alpha) {
    std::array<std::uint32_t, palette_bytes / 3> colours{};
    const auto expand = [](std::uint32_t value) { return (value << 2) | (value >> 4); };
    for (std::size_t i = 0; i < colours.size(); ++i) {
        const auto offset = i * 3;
        colours[i] = alpha | (expand(frame.palette[offset]) << 16) |
                     (expand(frame.palette[offset + 1]) << 8) | expand(frame.palette[offset + 2]);
    }
    pixels.resize(frame.pixels.size());
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        pixels[i] = colours[frame.pixels[i]];
    }
}

enum class EscapeAction { quit, forward, native_menu };
enum class SessionAction { none, suspend, resume };

class Window {
public:
    explicit Window(NativeOptions options = {});
    ~Window();
    bool poll();
    bool focused() const;
    KeyboardState keys() const;
    void present(const MissionFrame& frame, std::chrono::steady_clock::time_point deadline = {});
    void escape_action(EscapeAction action);
    NativeOptions options() const;
    bool take_time_reset();
    RenderBackend backend() const;
    std::string graphics_driver() const;
    void input_mode(InputMode mode);
    void dispatched();
    void release_input();
    bool take_native_menu_request();
    MenuPointer take_menu_pointer();
    void configure(const NativeOptions& options);
    void gameplay_bindings(const std::array<std::uint32_t, 11>& bindings);
#ifndef SWIV3D_SDL_HOST
    void controller(const struct PadSample& sample);
    SessionAction take_session_action();
    void notice(std::string message);
#endif

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}
