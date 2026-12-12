#include "input_script.hpp"
#include "checkpoint.hpp"
#include "suspend.hpp"
#if defined(_WIN32) || defined(SWIV3D_SDL_HOST)
#include "window.hpp"
#include "audio_output.hpp"
#include "clock.hpp"
#include "video_presenter.hpp"
#include "motion.hpp"
#include "device_input.hpp"
#ifdef SWIV3D_SDL_HOST
#include "native_menu.hpp"
#endif
#endif

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

enum class ReplayMode { flight, combat, campaign };
enum class CheckpointMode { segments, final_only };

using swiv3d::detail::checkpoint;

void replay(swiv3d::detail::MissionSession& session, const std::filesystem::path& movie,
            const std::filesystem::path& output, ReplayMode mode, CheckpointMode checkpoints) {
    if (std::filesystem::exists(output)) {
        throw std::runtime_error("Flight output directory must be fresh");
    }
    std::ifstream script(movie);
    const auto segments = swiv3d::detail::read_flight(script);
    std::filesystem::create_directories(output);
    swiv3d::RenderTiming initial_timing;
    if (session.resumed) {
        initial_timing.pass = swiv3d::RenderPass::preview;
    }
    auto frame = mode == ReplayMode::campaign ? swiv3d::detail::render_session(session, initial_timing)
                                              : session.mission->render(session.globals, initial_timing);
    session.resumed = false;
    checkpoint(*session.mission, frame, output / "initial");
    std::size_t ordinal = 0;
    for (const auto& segment : segments) {
        for (std::uint32_t i = 0; i < segment.updates; ++i) {
            if (mode == ReplayMode::campaign) { swiv3d::detail::advance_session(session, segment.keys); }
            else if (mode == ReplayMode::combat) { session.mission->advance(segment.keys); }
            else { session.mission->advance_flight(segment.keys); }
            frame = mode == ReplayMode::campaign ? swiv3d::detail::render_session(session) : session.mission->render(session.globals);
        }
        if (checkpoints == CheckpointMode::segments) {
            checkpoint(*session.mission, frame, output / ("step-" + std::to_string(ordinal)));
        }
        ++ordinal;
        std::cout << "Mission tick " << session.mission->state().tick << '\n';
    }
    if (checkpoints == CheckpointMode::final_only) {
        checkpoint(*session.mission, frame, output / "final");
    }
}

#if defined(_WIN32) || defined(SWIV3D_SDL_HOST)
swiv3d::RenderTiming native_presentation(swiv3d::RenderTiming timing, const swiv3d::host::NativeOptions& options) {
    timing.pass = swiv3d::RenderPass::preview;
    timing.resolution = options.resolution;
    timing.draw_distance = options.draw_distance;
    timing.fog = options.fog;
    timing.combat_effects = options.combat_effects;
    timing.lighting = options.lighting;
    timing.scenery = options.scenery;
    timing.presentation = options.presentation;
    timing.output = options.renderer == swiv3d::host::RenderBackend::gles ? swiv3d::RenderOutput::commands : swiv3d::RenderOutput::pixels;
    return timing;
}

bool enhanced_presentation(const swiv3d::host::NativeOptions& options) {
    return options.scenery != swiv3d::SceneryQuality::original ||
           options.lighting != swiv3d::LightingQuality::off ||
           options.combat_effects != swiv3d::CombatEffectQuality::original ||
           options.fog != swiv3d::DistanceFog::off ||
           options.resolution != swiv3d::RenderResolution::original ||
           options.draw_distance != swiv3d::DrawDistance::original ||
           !swiv3d::original_presentation(options.presentation);
}

void play(swiv3d::detail::MissionSession& session, const std::filesystem::path& output,
          const std::filesystem::path& native_settings) {
    session.movie_timing = swiv3d::detail::MovieTiming::device;
    if (!output.empty()) {
        if (std::filesystem::exists(output)) {
            throw std::runtime_error("Live flight output directory must be fresh");
        }
        std::filesystem::create_directories(output);
    }
    const auto options_path = native_settings.empty() ? swiv3d::host::default_native_options_path() : native_settings;
    swiv3d::host::validate_native_options_destination(options_path, {session.profile, session.game / "SWIV.CFG"});
    swiv3d::host::Window window(swiv3d::host::load_native_options(options_path));
    window.escape_action(swiv3d::host::EscapeAction::forward);
    swiv3d::host::AudioOutput audio;
    auto& compatibility_clock = session.clock;
    const bool resumed = session.resumed;
    swiv3d::host::DeviceInputHost input;
    using Clock = std::chrono::steady_clock;
    const auto interval = std::chrono::microseconds(1000000 / swiv3d::mission_tick_rate);
#ifdef SWIV3D_SDL_HOST
    swiv3d::host::NativeMenu native_menu;
    auto next_menu_frame = Clock::now();
    const auto close_native_menu = [&] {
        native_menu.close();
        window.release_input();
        audio.playback(swiv3d::host::AudioPlayback::playing);
    };
#endif
    const auto poll_input = [&](swiv3d::host::InputFocus focus, swiv3d::host::PointerMode pointer) {
#ifdef SWIV3D_SDL_HOST
        auto devices = input.poll(focus, pointer, window.options().controller);
        if (focus == swiv3d::host::InputFocus::foreground) {
            native_menu.filter_devices(devices);
        }
        if (session.frontend->state().phase == swiv3d::FrontendPhase::mission_request) {
            devices.joystick_buttons.fill(false);
        }
#else
        auto devices = input.poll(focus,pointer);
#endif
        return devices;
    };
    auto next = Clock::now();
    auto previous = next;
    swiv3d::RenderTiming timing;
    const bool gpu = window.backend() == swiv3d::host::RenderBackend::gles;
    timing.output = gpu ? swiv3d::RenderOutput::feedback : swiv3d::RenderOutput::pixels;
    timing.counter_reset = swiv3d::FrameCounterReset::event_loop_end;
    auto initial_timing = timing;
    if (resumed) {
        initial_timing.pass = swiv3d::RenderPass::preview;
    }
    auto frame = swiv3d::detail::render_session(session, initial_timing);
    std::unique_ptr<swiv3d::detail::VideoPresenter> video;
    if (!gpu) { video = std::make_unique<swiv3d::detail::VideoPresenter>(frame,swiv3d::detail::RasterSchedule(
        {},{},swiv3d::detail::IrqScheduling::device,
        [&](std::uint64_t interrupt) { return session.audio->irq_work(interrupt); })); }
    const auto startup_cycles = session.audio->device_cycles();
    constexpr auto cpu_frequency = swiv3d::detail::CompatibilityClock::cpu_frequency;
    const auto startup_ns = startup_cycles / cpu_frequency * UINT64_C(1000000000) +
        startup_cycles % cpu_frequency * UINT64_C(1000000000) / cpu_frequency;
    if (!resumed) {
        compatibility_clock.elapse(startup_ns);
        compatibility_clock.drain();
        compatibility_clock.drain_audio();
    }
    if (video) { video->elapse(startup_ns); }
    std::uint64_t presented_retraces = 0;
    swiv3d::detail::PresentationClock presentation_clock;
    auto& previous_state = session.previous_state;
    const auto advance_clocks = [&](Clock::time_point now) {
        const auto elapsed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now - previous).count());
        compatibility_clock.elapse(elapsed);
        presentation_clock.elapse(elapsed);
        if (video) { video->elapse(elapsed); }
        previous = now;
        if (!video || window.options().motion == swiv3d::host::MotionMode::smooth ||
            enhanced_presentation(window.options()) || video->retraces() == presented_retraces) {
            return;
        }
        presented_retraces = video->retraces();
        const auto& visible = video->displayed();
        if (!visible.pixels.empty()) { window.present(visible); }
    };
    if (!output.empty() && session.mission) {
        auto capture = timing;
        capture.pass = swiv3d::RenderPass::preview;
        capture.output = swiv3d::RenderOutput::pixels;
        checkpoint(*session.mission, gpu ? swiv3d::detail::render_session(session, capture) : frame, output / "initial");
    }
    window.present(gpu ? swiv3d::detail::render_session(session, native_presentation(timing, window.options())) : frame);
    if (!resumed) {
        compatibility_clock.rendered();
    }
    session.resumed = false;
    bool suspended = false;
    const auto suspend_path = options_path.parent_path() / "suspend.os3";
    const auto perform_session_action = [&](swiv3d::host::SessionAction action) {
        audio.playback(swiv3d::host::AudioPlayback::paused);
        try {
            if (action == swiv3d::host::SessionAction::suspend) {
                swiv3d::detail::save_suspend(session, suspend_path, {options_path});
                suspended = true;
                return true;
            }
            auto restored = swiv3d::detail::resume_session(session, suspend_path);
            auto preview = timing;
            preview.pass = swiv3d::RenderPass::preview;
            preview.output = swiv3d::RenderOutput::pixels;
            auto restored_frame = swiv3d::detail::render_session(restored, preview);
            audio.clear();
            session.cutscene.reset();
            session = std::move(restored);
            session.resumed = false;
            frame = std::move(restored_frame);
            if (video) {
                video = std::make_unique<swiv3d::detail::VideoPresenter>(
                    frame, swiv3d::detail::RasterSchedule(
                               {}, {}, swiv3d::detail::IrqScheduling::device,
                               [&](std::uint64_t interrupt) { return session.audio->irq_work(interrupt); }));
            }
            window.release_input();
#ifdef SWIV3D_SDL_HOST
            native_menu.close();
#endif
            audio.playback(swiv3d::host::AudioPlayback::playing);
            presentation_clock = {};
            next = previous = Clock::now();
            window.present(
                gpu ? swiv3d::detail::render_session(session, native_presentation(timing, window.options()))
                    : frame);
        } catch (const std::exception& error) {
#ifdef SWIV3D_SDL_HOST
            native_menu.notice(error.what());
#else
            window.notice(error.what());
            audio.playback(swiv3d::host::AudioPlayback::playing);
#endif
            next = previous = Clock::now();
        }
        return false;
    };
    while (true) {
        using Phase = swiv3d::FrontendPhase;
        const auto phase = session.frontend->state().phase;
#ifdef SWIV3D_SDL_HOST
        if (phase == Phase::mission_request && session.mission) {
            window.gameplay_bindings(session.mission->controls().bindings);
        }
        if (native_menu.active()) { window.input_mode(swiv3d::host::InputMode::menu); }
        else
#endif
        { window.input_mode(phase == Phase::pilot_name || phase == Phase::grab_name ? swiv3d::host::InputMode::text :
                          phase == Phase::key_capture ? swiv3d::host::InputMode::capture :
                          phase == Phase::mission_request ? swiv3d::host::InputMode::gameplay : swiv3d::host::InputMode::menu); }
        if (!window.poll()) { break; }
#ifndef SWIV3D_SDL_HOST
        const auto session_action = window.take_session_action();
        if (session_action != swiv3d::host::SessionAction::none) {
            if (perform_session_action(session_action)) {
                break;
            }
            continue;
        }
#endif
#ifdef SWIV3D_SDL_HOST
        if (window.take_native_menu_request()) {
            if (native_menu.active()) { close_native_menu(); }
            else {
                native_menu.open();
                native_menu.session_actions(
                    {swiv3d::detail::can_suspend(session), std::filesystem::is_regular_file(suspend_path)});
                window.release_input();
                audio.playback(swiv3d::host::AudioPlayback::paused);
                next_menu_frame = Clock::now();
            }
        }
#endif
        if (window.take_time_reset()) {
            poll_input(swiv3d::host::InputFocus::background, swiv3d::host::PointerMode::free);
            next = previous = Clock::now();
            previous_state.reset();
            presentation_clock = {};
        }
        if (!window.focused()) {
            poll_input(swiv3d::host::InputFocus::background,swiv3d::host::PointerMode::free);
            next = previous = Clock::now();
            previous_state.reset();
            presentation_clock = {};
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
#ifdef SWIV3D_SDL_HOST
        if (native_menu.active()) {
            poll_input(swiv3d::host::InputFocus::background,swiv3d::host::PointerMode::free);
            auto options = window.options();
            const auto change = native_menu.update(window.keys(),options);
            window.dispatched();
            if (change == swiv3d::host::NativeMenuChange::suspend ||
                change == swiv3d::host::NativeMenuChange::resume) {
                const auto action = change == swiv3d::host::NativeMenuChange::suspend
                                        ? swiv3d::host::SessionAction::suspend
                                        : swiv3d::host::SessionAction::resume;
                if (perform_session_action(action)) {
                    break;
                }
                continue;
            }
            if (change == swiv3d::host::NativeMenuChange::settings) { window.configure(options); next_menu_frame = Clock::now(); }
            if (change == swiv3d::host::NativeMenuChange::closed) { close_native_menu(); }
            next = previous = Clock::now();
            previous_state.reset();
            presentation_clock = {};
            if (native_menu.active() && previous >= next_menu_frame) {
                window.present(native_menu.render(session.globals,window.options()));
                next_menu_frame = Clock::now() + std::chrono::microseconds(1000000 / swiv3d::detail::smooth_frame_rate);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
#endif
        const auto now = Clock::now();
        advance_clocks(now);
        if (window.options().motion == swiv3d::host::MotionMode::smooth) {
            const auto updates = compatibility_clock.drain();
            if (updates != 0) {
                const bool mouse_control =
                    session.frontend->state().phase == swiv3d::FrontendPhase::mission_request &&
                    session.mission->controls().controller == swiv3d::ControllerKind::mouse;
                const auto devices = poll_input(swiv3d::host::InputFocus::foreground,
                    mouse_control ? swiv3d::host::PointerMode::relative : swiv3d::host::PointerMode::free);
                session.frontend->devices({true, devices.joystick_connected});
                audio.submit(swiv3d::detail::mix_session_device(session, compatibility_clock.drain_audio(), window.options().audio));
                for (std::uint32_t update = 0; update < updates; ++update) {
                    const auto* mission = session.mission.get();
                    const auto phase = session.frontend->state().phase;
                    if (mission) {
                        if (!previous_state) {
                            previous_state = std::make_unique<swiv3d::MissionState>();
                        }
                        *previous_state = mission->state();
                    } else {
                        previous_state.reset();
                    }
                    const auto keys = window.keys();
                    swiv3d::detail::advance_session(session, keys, devices);
                    compatibility_clock.dispatched();
                    if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
                    if (session.mission.get() != mission || session.frontend->state().phase != phase) { previous_state.reset(); }
                    if (session.mission) { session.mission->finish_event_loop(); }
                    timing.frames_per_second = swiv3d::mission_tick_rate;
                    frame = swiv3d::detail::render_session(session, timing, keys);
                    window.dispatched();
                    compatibility_clock.rendered();
                }
            }
            if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
            if (presentation_clock.take_frame()) {
                auto preview = native_presentation(timing, window.options());
                preview.previous_state = previous_state ? &*previous_state : nullptr;
                preview.interpolation = compatibility_clock.update_fraction();
                window.present(swiv3d::detail::render_session(session, preview));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        if (now < next) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        const auto updates = compatibility_clock.drain();
        const bool mouse_control =
            session.frontend->state().phase == swiv3d::FrontendPhase::mission_request &&
            session.mission->controls().controller == swiv3d::ControllerKind::mouse;
        const auto devices = poll_input(swiv3d::host::InputFocus::foreground,mouse_control ? swiv3d::host::PointerMode::relative : swiv3d::host::PointerMode::free);
        session.frontend->devices({true,devices.joystick_connected});
        audio.submit(swiv3d::detail::mix_session_device(session, compatibility_clock.drain_audio(), window.options().audio));
        auto render_keys = window.keys();
        for (std::uint32_t update = 0; update < updates; ++update) {
            render_keys = window.keys();
            swiv3d::detail::advance_session(session, render_keys, devices);
            window.dispatched();
            compatibility_clock.dispatched();
            if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
        }
        if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
        if (session.mission) { session.mission->finish_event_loop(); }
        next = now + interval;
        timing.frames_per_second = static_cast<int>(compatibility_clock.frame_rate());
        frame = swiv3d::detail::render_session(session, timing, render_keys);
        compatibility_clock.rendered();
        advance_clocks(Clock::now());
        if (video && !video->copying()) { video->begin_frame(frame); }
        if (gpu || enhanced_presentation(window.options())) {
            window.present(swiv3d::detail::render_session(session, native_presentation(timing, window.options())));
        }
    }
    if (!output.empty() && session.mission) {
        auto capture = timing;
        capture.pass = swiv3d::RenderPass::preview;
        capture.output = swiv3d::RenderOutput::pixels;
        checkpoint(*session.mission, gpu ? swiv3d::detail::render_session(session, capture) : frame, output / "final");
    }
    if (!suspended) {
        swiv3d::detail::abort_mission(session);
    }
    swiv3d::host::validate_native_options_destination(options_path, {session.profile, session.game / "SWIV.CFG"});
    swiv3d::host::save_native_options(options_path, window.options());
}
#endif

}

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            throw std::runtime_error(
                "Usage: swiv3d_player GAME FRONTEND|--frontend|--resume FILE [MOVIE OUTPUT "
                "[--combat|--campaign] [--final-only] | --record OUTPUT] [--profile FILE] [--cd-cue FILE] "
                "[--native-settings FILE] [--asset-pack DIRECTORY] [--suspend FILE]");
        }
        std::filesystem::path profile, cd_cue, native_settings, resume, suspend, asset_pack;
        int argument_start = 3;
        if (std::string(argv[2]) == "--resume") {
            if (argc < 4 || std::string(argv[3]).empty()) {
                throw std::runtime_error("Expected a mission suspend path");
            }
            resume = argv[3];
            argument_start = 4;
        }
        auto checkpoints = CheckpointMode::segments;
        std::vector<std::string> arguments;
        for (int i = argument_start; i < argc; ++i) {
            if (std::string(argv[i]) == "--profile") {
                if (++i == argc || !profile.empty()) { throw std::runtime_error("Expected one profile path"); }
                profile = argv[i];
            } else if (std::string(argv[i]) == "--cd-cue") {
                if (++i == argc || !cd_cue.empty()) { throw std::runtime_error("Expected one CD cue path"); }
                cd_cue = argv[i];
            } else if (std::string(argv[i]) == "--native-settings") {
                if (++i == argc || !native_settings.empty() || std::string(argv[i]).empty()) {
                    throw std::runtime_error("Expected one native settings path");
                }
                native_settings = argv[i];
            } else if (std::string(argv[i]) == "--asset-pack") {
                if (++i == argc || !asset_pack.empty() || std::string(argv[i]).empty()) {
                    throw std::runtime_error("Expected one asset pack directory");
                }
                asset_pack = argv[i];
            } else if (std::string(argv[i]) == "--suspend") {
                if (++i == argc || !suspend.empty() || std::string(argv[i]).empty()) {
                    throw std::runtime_error("Expected one mission suspend path");
                }
                suspend = argv[i];
            } else if (std::string(argv[i]) == "--final-only") {
                checkpoints = CheckpointMode::final_only;
            } else {
                arguments.emplace_back(argv[i]);
            }
        }
        if (checkpoints == CheckpointMode::final_only && (arguments.size() < 2 || arguments[0] == "--record")) {
            throw std::runtime_error("--final-only requires a replay movie and output directory");
        }
        const auto movies = arguments.empty() || arguments[0] == "--record" ?
            swiv3d::detail::MoviePlayback::play : swiv3d::detail::MoviePlayback::skip;
        const bool frontend = std::string(argv[2]) == "--frontend";
        if (!native_settings.empty() && arguments.size() >= 2 && arguments[0] != "--record") {
            throw std::runtime_error("Native settings require interactive playback");
        }
        if (frontend && movies == swiv3d::detail::MoviePlayback::skip) { throw std::runtime_error("Interactive frontend requires the window host"); }
        if (!resume.empty() && profile.empty()) {
            profile = resume.parent_path() / "SWIV.CFG";
        }
        auto selected_pack = asset_pack.empty() ? std::shared_ptr<const swiv3d::AssetPack>{}
                                                : swiv3d::AssetPack::open(asset_pack);
        auto session = !resume.empty() ? swiv3d::detail::load_suspend(argv[1], resume, profile, cd_cue)
                       : frontend      ? swiv3d::detail::start_frontend(argv[1], profile)
                                       : swiv3d::detail::start_mission(argv[1], argv[2], profile, movies);
        session.asset_pack = std::move(selected_pack);
        if (!cd_cue.empty() && resume.empty()) {
            session.audio->open_music(cd_cue);
            session.cd_cue = cd_cue;
        }
        if (!suspend.empty() && (arguments.size() < 2 || arguments[0] == "--record")) {
            throw std::runtime_error("--suspend requires a headless replay movie");
        }
        if (arguments.size() >= 2 && arguments[0] != "--record") {
            ReplayMode mode = ReplayMode::flight;
            if (arguments.size() == 3 && arguments[2] == "--combat") { mode = ReplayMode::combat; }
            else if (arguments.size() == 3 && arguments[2] == "--campaign") { mode = ReplayMode::campaign; }
            else if (arguments.size() != 2) { throw std::runtime_error("Unknown replay option"); }
            replay(session, arguments[0], arguments[1], mode, checkpoints);
            if (!suspend.empty()) {
                swiv3d::detail::save_suspend(session, suspend);
            }
            return 0;
        }
        if (!arguments.empty() && (arguments.size() != 2 || arguments[0] != "--record")) { throw std::runtime_error("Unknown player option"); }
#if defined(_WIN32) || defined(SWIV3D_SDL_HOST)
        play(session, arguments.empty() ? std::filesystem::path{} : std::filesystem::path(arguments[1]), native_settings);
#else
        throw std::runtime_error("Interactive playback requires a Windows or SDL2 host build");
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
