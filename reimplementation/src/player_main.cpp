#include "input_script.hpp"
#include "checkpoint.hpp"
#include "suspend.hpp"
#include "edition.hpp"
#include "replay.hpp"
#include "atomic_file.hpp"
#include <charconv>
#include "native_options.hpp"
#include "native_campaign.hpp"
#if defined(_WIN32) || defined(SWIV3D_SDL_HOST)
#include "window.hpp"
#include "audio_output.hpp"
#include "impact_audio.hpp"
#include "clock.hpp"
#include "video_presenter.hpp"
#include "motion.hpp"
#include "device_input.hpp"
#include "native_menu.hpp"
#include "menu_scene.hpp"
#include "menu_sounds.hpp"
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

swiv3d::RenderTiming native_presentation(swiv3d::RenderTiming timing, const swiv3d::host::NativeOptions& options) {
    timing.pass = swiv3d::RenderPass::preview;
    timing.resolution = options.resolution;
    timing.draw_distance = options.draw_distance;
    timing.fog = options.fog;
    timing.terrain_filter = options.terrain_filter;
    timing.combat_effects = options.combat_effects;
    timing.lighting = options.lighting;
    timing.scenery = options.scenery;
    timing.presentation = options.presentation;
    timing.output = options.renderer == swiv3d::host::RenderBackend::gles ? swiv3d::RenderOutput::commands : swiv3d::RenderOutput::pixels;
    return timing;
}

int verify_replay(const std::filesystem::path& game, int argc, char** argv) {
    std::filesystem::path cue, frame_path, settings;
    unsigned target = 0;
    const char* usage = "Expected --replay FILE [--cd-cue FILE] [--frame UPDATE OUTPUT.ppm [--native-settings FILE]]";
    if (argc < 4) { throw std::runtime_error(usage); }
    for (int i = 4; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--cd-cue" && i + 1 < argc && cue.empty()) {
            cue = argv[++i];
        } else if (option == "--native-settings" && i + 1 < argc && settings.empty()) {
            settings = argv[++i];
        } else if (option == "--frame" && i + 2 < argc && frame_path.empty()) {
            const std::string number = argv[++i];
            const auto end = number.data() + number.size();
            const auto parsed = std::from_chars(number.data(), end, target);
            if (parsed.ec != std::errc{} || parsed.ptr != end || target == 0) {
                throw std::runtime_error(usage);
            }
            frame_path = argv[++i];
            if (frame_path.empty()) { throw std::runtime_error(usage); }
        } else {
            throw std::runtime_error(usage);
        }
    }
    if (!settings.empty() && (frame_path.empty() || !std::filesystem::is_regular_file(settings))) {
        throw std::runtime_error(usage);
    }
    if (!frame_path.empty() && std::filesystem::exists(frame_path)) {
        throw std::runtime_error("Replay frame output already exists");
    }
    std::vector<std::uint8_t> image;
    const auto ticks = swiv3d::detail::play_replay(game, argv[3], cue,
        [&](swiv3d::detail::MissionSession& session, unsigned tick) {
            if (frame_path.empty() || tick < target || !image.empty()) { return true; }
            auto options = settings.empty() ? swiv3d::host::NativeOptions{} : swiv3d::host::load_native_options(settings);
            options.renderer = swiv3d::host::RenderBackend::software;
            const auto frame = swiv3d::detail::render_session(session, native_presentation({}, options));
            const auto header = "P6\n" + std::to_string(frame.size.width) + " " + std::to_string(frame.size.height) + "\n255\n";
            image.assign(header.begin(), header.end());
            image.reserve(header.size() + frame.pixels.size() * 3);
            for (auto pixel : frame.pixels) {
                for (int channel = 0; channel < 3; ++channel) {
                    const auto value = frame.palette[pixel * 3 + channel];
                    image.push_back(static_cast<std::uint8_t>((value << 2) | (value >> 4)));
                }
            }
            std::cout << "Captured render at update " << tick << '\n';
            return true;
        });
    if (!frame_path.empty()) {
        if (image.empty()) { throw std::runtime_error("Requested update exceeds replay length"); }
        swiv3d::detail::save_atomic_file(frame_path, image);
    }
    std::cout << "Replay verified, " << ticks << " updates\n";
    return 0;
}

#if defined(_WIN32) || defined(SWIV3D_SDL_HOST)
bool enhanced_presentation(const swiv3d::host::NativeOptions& options) {
    return options.scenery != swiv3d::SceneryQuality::original ||
           options.lighting != swiv3d::LightingQuality::off ||
           options.combat_effects != swiv3d::CombatEffectQuality::original ||
           options.fog != swiv3d::DistanceFog::off ||
           options.resolution != swiv3d::RenderResolution::original ||
           options.draw_distance != swiv3d::DrawDistance::original ||
           !swiv3d::original_presentation(options.presentation);
}

enum class Destination { quit, home, edition, session, setup };

struct PlayerFlow {
    swiv3d::host::CampaignSource source;
    std::optional<swiv3d::host::CampaignSource> alternate;
    bool home = false;
    bool practice = false;
    bool repeat_mission = false;
    bool native_campaign = false;
    std::optional<swiv3d::host::NativeMenu> switching_menu;
    std::unique_ptr<swiv3d::host::Window> window;
    std::unique_ptr<swiv3d::host::MenuSounds> sounds, alternate_sounds;
    std::unique_ptr<swiv3d::host::AudioOutput> audio;
    std::shared_ptr<const swiv3d::detail::DiscFingerprint> disc, alternate_disc;
};

Destination play(swiv3d::detail::MissionSession& session, const std::filesystem::path& output,
                 const std::filesystem::path& native_settings,
                 std::optional<swiv3d::host::RenderBackend> renderer, PlayerFlow& flow) {
    session.movie_timing = swiv3d::detail::MovieTiming::device;
    if (!output.empty()) {
        if (std::filesystem::exists(output)) {
            throw std::runtime_error("Live flight output directory must be fresh");
        }
        std::filesystem::create_directories(output);
    }
    const auto options_path = native_settings.empty() ? swiv3d::host::default_native_options_path() : native_settings;
    swiv3d::host::validate_native_options_destination(options_path, {session.profile, session.game / "SWIV.CFG"});
    auto initial_options = swiv3d::host::load_native_options(options_path);
    const auto saved_renderer = initial_options.renderer;
    initial_options.renderer = renderer.value_or(saved_renderer);
    if (!flow.window) {
        flow.window = std::make_unique<swiv3d::host::Window>(initial_options);
    } else {
        initial_options.renderer = flow.window->options().renderer;
        flow.window->configure(initial_options);
    }
    auto& window = *flow.window;
    const auto persist = [&] {
        swiv3d::host::validate_native_options_destination(options_path, {session.profile, session.game / "SWIV.CFG"});
        auto preferences = window.options();
        preferences.renderer = saved_renderer;
        swiv3d::host::save_native_options(options_path, preferences);
    };
    if (!flow.audio) { flow.audio = std::make_unique<swiv3d::host::AudioOutput>(); }
    auto& audio = *flow.audio;
    if (!session.cd_cue.empty()) {
        if (!flow.disc) {
            const auto music = session.audio->dependencies();
            if (!music.empty()) {
                flow.disc = std::make_shared<swiv3d::detail::DiscFingerprint>(music.back());
            }
        }
        session.disc = flow.disc;
    }
    auto& compatibility_clock = session.clock;
    const bool resumed = session.resumed;
    swiv3d::host::DeviceInputHost input;
    swiv3d::host::ImpactAudio impacts;
    const auto destruction_enabled = [&] {
        if (window.options().combat_effects != swiv3d::CombatEffectQuality::high ||
            !session.mission || session.cutscene) {
            return false;
        }
        const auto frontend = session.frontend->state();
        return frontend.phase == swiv3d::FrontendPhase::mission_request && !frontend.mission_menu;
    };
    const auto advance = [&](const auto& keys, const auto& devices) {
        const auto* mission = session.mission.get();
        const bool playing = destruction_enabled();
        swiv3d::detail::advance_session(session, keys, devices);
        if (!playing || mission != session.mission.get() || !destruction_enabled()) {
            impacts = {};
            return;
        }
        const int strength = mission->destruction_impact();
        if (strength > 0) {
            impacts.trigger(strength);
#ifdef SWIV3D_SDL_HOST
            const auto motion = window.options().presentation.camera_motion;
            if (motion > 0) {
                input.impact(strength * motion / swiv3d::full_presentation_intensity);
            }
#endif
        }
    };
    const auto submit_audio = [&] {
        const auto& levels = window.options().audio;
        auto samples = swiv3d::detail::mix_session_device(session, compatibility_clock.drain_audio(), levels);
        if (destruction_enabled()) {
            impacts.mix(samples, levels, session.frontend->state().volumes[2]);
        } else {
            impacts = {};
        }
        audio.submit(samples);
    };
    using Clock = std::chrono::steady_clock;
    const auto interval = std::chrono::microseconds(1000000 / swiv3d::mission_tick_rate);
    swiv3d::host::NativeMenu native_menu;
    swiv3d::host::MenuScene scene;
    auto next_menu_frame = Clock::now();
    const auto close_native_menu = [&] {
        native_menu.close();
        window.release_input();
        audio.playback(swiv3d::host::AudioPlayback::playing);
    };
    const auto poll_input = [&](swiv3d::host::InputFocus focus, swiv3d::host::PointerMode pointer) {
        auto controller = window.options().controller;
        controller.helicopter = swiv3d::host::helicopter_controls(window.options());
        auto devices = input.poll(focus, pointer, controller);
        if (devices.stick_layout == swiv3d::StickLayout::twin) {
            devices.ground = swiv3d::host::ground_controls(window.options());
        }
        if (focus == swiv3d::host::InputFocus::foreground) {
            native_menu.filter_devices(devices);
        }
        if (session.frontend->state().phase == swiv3d::FrontendPhase::mission_request) {
            devices.joystick_buttons.fill(false);
        }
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
    swiv3d::host::MapSurvey survey;
    const auto record_location = [&] {
        if (session.mission && session.frontend->state().phase == swiv3d::FrontendPhase::mission_request &&
            !session.cutscene) {
            survey.observe(frame.player_tile);
        } else {
            survey = {};
        }
    };
    record_location();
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
    if (!flow.home) {
        window.present(gpu ? swiv3d::detail::render_session(session, native_presentation(timing, window.options())) : frame);
    }
    if (!resumed) {
        compatibility_clock.rendered();
    }
    session.resumed = false;
    bool suspended = false;
    bool defeat_shown = false;
    auto destination = Destination::quit;
    using Change = swiv3d::host::NativeMenuChange;
    const bool arcade = session.rules == swiv3d::RuleSet::arcade;
    auto directory = arcade ? options_path.parent_path() / "arcade" : options_path.parent_path();
    const auto records_path = directory / "mission-records.txt";
    bool result_seen = false;
    if (flow.practice) { directory /= "practice"; }
    std::vector<std::filesystem::path> library;
    swiv3d::detail::ArcadeCheckpoint checkpoint_retry;
    const auto retry_path = directory / "retry.os3";
    using ReplayLength = swiv3d::host::ReplayLength;
    using ReplayScope = swiv3d::detail::ReplayScope;
    const auto replay_path = [&] {
        if (window.options().replay_length == ReplayLength::recent) { return directory / "last.osr"; }
        return directory / ("mission-" + std::to_string(session.mission->request().level) + ".osr");
    };
    swiv3d::detail::ReplayBuffer recording;
    recording.rendered(session, {}, timing.frames_per_second);
    const auto record_frame = [&](const auto& keys) {
        const auto& source = flow.source;
        if (session.frontend->state().phase != swiv3d::FrontendPhase::mission_results) {
            result_seen = false;
        } else if (!result_seen && !source.id.empty() && (!flow.practice || flow.repeat_mission) && session.mission) {
            result_seen = true;
            try {
                const auto result = session.mission->result();
                if (result.outcome == swiv3d::MissionOutcome::completed) {
                    swiv3d::detail::validate_atomic_destination(records_path, {session.profile, options_path});
                    swiv3d::host::save_record(records_path, source.id, source.levels.size(), session.mission->request(),
                                              session.mission->state(), result);
                }
            } catch (const std::exception& error) {
                std::cerr << "Mission record was not saved: " << error.what() << '\n';
            }
        }
        if (arcade && !flow.practice) {
            try {
                checkpoint_retry.observe(session, retry_path, options_path);
            } catch (const std::exception& error) {
                std::cerr << "Retry checkpoint failed: " << error.what() << '\n';
            }
        }
        if (!recording.rendered(session, keys, timing.frames_per_second)) { return; }
        if (window.options().replay_length == ReplayLength::automatic) {
            try {
                recording.save(session, replay_path(), options_path, ReplayScope::mission);
            } catch (const std::exception& error) {
                std::cerr << "Mission replay was not saved: " << error.what() << '\n';
            }
        }
        recording = {};
    };
    const auto watch_replay = [&](const std::filesystem::path& path) {
        window.release_input();
        auto start = Clock::time_point{};
        bool open = true;
        const auto ticks = swiv3d::detail::play_replay(session.game, path, session.cd_cue,
            [&](swiv3d::detail::MissionSession& playback, int tick) {
                if (start == Clock::time_point{}) {
                    start = Clock::now();
                    playback.asset_pack = session.asset_pack;
                }
                open = window.poll();
                if (!open || !window.focused() || window.take_native_menu_request() || window.keys()[0x01]) {
                    return false;
                }
                window.dispatched();
                auto preview = native_presentation(timing, window.options());
                const auto view = swiv3d::detail::render_session(playback, preview);
                std::this_thread::sleep_until(start + std::chrono::microseconds(1000000LL * tick / swiv3d::mission_tick_rate));
                window.present(view);
                return true;
            });
        window.release_input();
        native_menu.notice(ticks ? "Replay verified" : "Replay stopped");
        return open;
    };
    const std::array<std::filesystem::path, swiv3d::host::suspend_slot_count + 1> slots{
        directory / "suspend.os3", directory / "suspend-2.os3", directory / "suspend-3.os3", retry_path};
    const auto open_options = [&](Change initial) {
        swiv3d::host::SessionActions actions;
        const bool active = swiv3d::detail::can_suspend(session);
        actions.suspend = active && !flow.practice;
        actions.restart = active && swiv3d::detail::can_restart_mission(session);
        for (std::size_t i = 0; i < slots.size(); ++i) {
            std::error_code error;
            actions.occupied[i] = std::filesystem::is_regular_file(slots[i], error);
        }
        actions.practice = flow.practice;
        actions.pilot_language = session.frontend->state().language;
        actions.defeat = checkpoint_retry.defeated() && !defeat_shown;
        actions.retry = actions.defeat && checkpoint_retry.has_retry();
        if (flow.home) {
#ifdef _WIN32
            actions.setup = true;
#endif
            try {
                actions.records = swiv3d::host::read_records(records_path, flow.source.id, flow.source.levels.size());
            } catch (const std::exception& error) {
                std::cerr << "Mission records unavailable: " << error.what() << '\n';
            }
            library = swiv3d::host::recordings(directory);
            swiv3d::host::populate_home(actions, flow.source, *session.frontend, library);
            if (flow.alternate) { actions.alternate = flow.alternate->name; }
        }
        if (!flow.sounds) {
            flow.sounds = std::make_unique<swiv3d::host::MenuSounds>(swiv3d::Archive::open(session.game / "SOUNDS.BD"));
        }
        scene.open(session, flow.home);
        if (flow.switching_menu) {
            native_menu = std::move(*flow.switching_menu);
            flow.switching_menu.reset();
            native_menu.refresh_home(std::move(actions));
        } else {
            native_menu.open(std::move(actions));
        }
        if (!flow.practice && initial != Change::none) {
            native_menu.show_slots(initial);
        }
        window.release_input();
        audio.clear();
        audio.playback(swiv3d::host::AudioPlayback::playing);
        next_menu_frame = Clock::now();
    };
    const auto perform_session_action = [&](Change action) {
        const auto& suspend_path = slots.at(native_menu.slot());
        audio.playback(swiv3d::host::AudioPlayback::paused);
        try {
            if (action == Change::save) {
                swiv3d::detail::save_suspend(session, suspend_path, {options_path});
                native_menu.saved();
                audio.playback(swiv3d::host::AudioPlayback::playing);
                return false;
            }
            if (action == Change::suspend) {
                swiv3d::detail::save_suspend(session, suspend_path, {options_path});
                suspended = true;
                return true;
            }
            auto preview = timing;
            preview.pass = swiv3d::RenderPass::preview;
            preview.output = swiv3d::RenderOutput::pixels;
            if (action == Change::restart) {
                frame = checkpoint_retry.defeated() ? checkpoint_retry.restart(session, timing)
                                                    : swiv3d::detail::restart_mission(session, timing);
            } else {
                auto restored = action == Change::retry
                    ? checkpoint_retry.retry(session) : swiv3d::detail::resume_session(session, suspend_path);
                auto restored_frame = swiv3d::detail::render_session(restored, preview);
                session.cutscene.reset();
                session = std::move(restored);
                if (flow.home) { flow.native_campaign = true; }
                flow.home = false;
                session.resumed = false;
                frame = std::move(restored_frame);
            }
            survey = {};
            if (action == Change::retry) { checkpoint_retry.resumed(session); }
            else { checkpoint_retry = {}; }
            defeat_shown = false;
            previous_state.reset();
            recording = {};
            recording.rendered(session, {}, timing.frames_per_second);
            record_location();
            audio.clear();
            impacts = {};
            if (video) {
                video = std::make_unique<swiv3d::detail::VideoPresenter>(
                    frame, swiv3d::detail::RasterSchedule(
                               {}, {}, swiv3d::detail::IrqScheduling::device,
                               [&](std::uint64_t interrupt) { return session.audio->irq_work(interrupt); }));
            }
            window.release_input();
            native_menu.close();
            audio.playback(swiv3d::host::AudioPlayback::playing);
            presentation_clock = {};
            next = previous = Clock::now();
            window.present(
                gpu ? swiv3d::detail::render_session(session, native_presentation(timing, window.options()))
                    : frame);
        } catch (const std::exception& error) {
            audio.playback(swiv3d::host::AudioPlayback::playing);
            native_menu.error(error.what(), action == Change::save || action == Change::suspend ? "Cannot save mission" : "Cannot load mission");
            next = previous = Clock::now();
        }
        return false;
    };
    if (flow.home) { open_options(Change::none); }
    const auto practice_level = session.frontend->state().level;
    while (true) {
        using Phase = swiv3d::FrontendPhase;
        const auto state = session.frontend->state();
        const auto phase = state.phase;
        if (checkpoint_retry.defeated() && !defeat_shown && phase == Phase::mission_results) {
            open_options(Change::none);
            defeat_shown = true;
        }
        if (!flow.home && !session.cutscene &&
            ((flow.practice && (phase == Phase::main_menu || state.level != practice_level)) ||
             (flow.native_campaign && phase == Phase::main_menu))) {
            destination = Destination::home;
            break;
        }
        if (phase == Phase::mission_request && session.mission) {
            window.gameplay_bindings(session.mission->controls().bindings);
        }
        using EscapeAction = swiv3d::host::EscapeAction;
        const bool can_open_home = output.empty() && !session.cutscene &&
                                   (phase == Phase::pilot_selection || phase == Phase::main_menu);
        const bool playing = phase == Phase::mission_request && !session.cutscene;
        window.escape_action(!native_menu.active() && (can_open_home || playing)
                                 ? EscapeAction::native_menu : EscapeAction::forward);
        using InputMode = swiv3d::host::InputMode;
        window.input_mode(native_menu.active() ? InputMode::menu :
                          phase == Phase::pilot_name || phase == Phase::grab_name ? InputMode::text :
                          phase == Phase::key_capture ? InputMode::capture :
                          phase == Phase::mission_request ? InputMode::gameplay : InputMode::menu);
        if (!window.poll()) { break; }
#ifndef SWIV3D_SDL_HOST
        window.controller(input.sample_controller());
        const auto session_action = window.take_session_action();
        if (session_action != swiv3d::host::SessionAction::none) {
            open_options(session_action == swiv3d::host::SessionAction::suspend ? Change::suspend : Change::resume);
        }
#endif
        if (window.take_native_menu_request()) {
            if (native_menu.active()) {
                if (!native_menu.at_home()) { close_native_menu(); }
                window.release_input();
            } else if (can_open_home) {
                destination = Destination::home;
                break;
            } else {
                open_options(Change::none);
            }
        }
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
        if (native_menu.active()) {
            poll_input(swiv3d::host::InputFocus::background,swiv3d::host::PointerMode::free);
            auto options = window.options();
            const auto change = native_menu.update(window.keys(), options, window.take_menu_pointer());
            if (const int sound = native_menu.take_sound()) {
                audio.clear();
                audio.submit(flow.sounds->samples(sound, options.audio));
            }
            window.dispatched();
            if (change == Change::quit) { break; }
            if (change == Change::setup) {
                destination = Destination::setup;
                break;
            }
            if (change == Change::home || change == Change::edition) {
                if (change == Change::edition) { flow.switching_menu = std::move(native_menu); }
                destination = change == Change::home ? Destination::home : Destination::edition;
                break;
            }
            if (change == Change::pilots) {
                session.mission->menu_header(session.frontend->state());
                flow.home = false;
                flow.native_campaign = false;
                close_native_menu();
            }
            if (change == Change::rename_pilot || change == Change::delete_pilot) {
                try {
                    auto edited = std::make_unique<swiv3d::Frontend>(session.globals, session.frontend->configuration_file());
                    if (change == Change::rename_pilot) {
                        edited->rename_pilot(native_menu.choice(), native_menu.pilot_name());
                    } else {
                        edited->delete_pilot(native_menu.choice());
                    }
                    swiv3d::detail::save_atomic_file(session.profile, edited->configuration_file());
                    destination = Destination::home;
                    break;
                } catch (const std::exception& error) {
                    native_menu.error(error.what(), "Cannot edit pilot");
                }
            }
            if (change == Change::practice || change == Change::repeat_mission ||
                change == Change::continue_campaign || change == Change::new_campaign) {
                try {
                    const bool practice = change == Change::practice || change == Change::repeat_mission;
                    auto next_session = practice
                        ? swiv3d::detail::start_practice(session.game, native_menu.choice(), session.rules, options.game_language)
                        : swiv3d::detail::start_lobby(session.game, session.profile);
                    next_session.rules = session.rules;
                    next_session.asset_pack = session.asset_pack;
                    if (!session.cd_cue.empty()) {
                        next_session.audio->open_music(session.cd_cue);
                        next_session.cd_cue = session.cd_cue;
                    }
                    if (!practice) {
                        next_session.frontend->devices({true, true});
                        auto slot = native_menu.choice();
                        std::vector<std::uint8_t> created;
                        if (change == Change::new_campaign) {
                            slot = next_session.frontend->add_pilot(native_menu.pilot_name());
                            created = next_session.frontend->configuration_file();
                        }
                        swiv3d::detail::launch_campaign(next_session, slot, options.game_language);
                        if (!created.empty()) { swiv3d::detail::save_atomic_file(session.profile, created); }
                    } else {
                        const auto request = next_session.frontend->state();
                        next_session.audio->music_track(request.tracks.at(request.music_type));
                    }
                    window.release_input();
                    session = std::move(next_session);
                    flow.home = false;
                    flow.native_campaign = !practice;
                    flow.practice = practice;
                    flow.repeat_mission = change == Change::repeat_mission;
                    return Destination::session;
                } catch (const std::exception& error) {
                    native_menu.error(error.what(), "Cannot start mission");
                }
            }
            if (change == Change::save_replay || change == Change::watch_replay || change == Change::replay_file) {
                try {
                    if (change == Change::save_replay) {
                        const auto path = replay_path();
                        const auto scope = options.replay_length == ReplayLength::recent
                                               ? ReplayScope::recent : ReplayScope::mission;
                        recording.save(session, path, options_path, scope);
                        native_menu.notice("Saved " + path.filename().string());
                    } else if (!watch_replay(change == Change::replay_file ? library.at(native_menu.choice()) : replay_path())) {
                        break;
                    }
                } catch (const std::exception& error) {
                    window.release_input();
                    native_menu.error(error.what(), "Replay error");
                }
            }
            if (change == Change::map && session.mission) {
                try {
                    native_menu.show_map({session.mission->state(), session.mission->resource(100),
                                          session.mission->resource(102), survey});
                } catch (const std::exception& error) {
                    native_menu.error(error.what(), "Map unavailable");
                }
            }
            if ((!session.disc || session.disc->ready()) && native_menu.take_preview_request()) {
                try {
                    auto saved = swiv3d::detail::resume_session(session, slots.at(native_menu.slot()));
                    const auto seconds = saved.mission->state().tick / swiv3d::mission_tick_rate;
                    const auto caption = saved.mission->request().level_file + "   " + std::to_string(seconds) + " s";
                    swiv3d::RenderTiming preview;
                    preview.pass = swiv3d::RenderPass::preview;
                    native_menu.preview(caption, swiv3d::detail::render_session(saved, preview));
                } catch (const std::exception& error) {
                    native_menu.error(error.what(), "Cannot load mission");
                }
            }
            if (change == Change::save || change == Change::suspend || change == Change::resume || change == Change::retry || change == Change::restart) {
                if (perform_session_action(change)) {
                    break;
                }
                continue;
            }
            if (change == Change::settings || change == Change::switch_campaign) {
                const auto old = window.options();
                try {
                    window.configure(options);
                    persist();
                    if (change == Change::switch_campaign) {
                        flow.switching_menu = std::move(native_menu);
                        destination = Destination::home;
                        break;
                    }
                } catch (const std::exception& error) {
                    window.configure(old);
                    native_menu.error(error.what(), "Cannot change settings");
                }
                next_menu_frame = Clock::now();
            }
            if (change == Change::closed) { close_native_menu(); }
            next = previous = Clock::now();
            previous_state.reset();
            presentation_clock = {};
            if (native_menu.active() && previous >= next_menu_frame) {
                const auto& background = flow.home ? scene.demo(session, window.options(), previous) : scene.still();
                window.present(native_menu.render(session.globals, window.options(), &background));
                constexpr auto menu_interval = std::chrono::nanoseconds(
                    swiv3d::detail::nanoseconds_per_second / swiv3d::detail::smooth_frame_rate);
                next_menu_frame += std::chrono::duration_cast<Clock::duration>(menu_interval);
                if (next_menu_frame < previous) { next_menu_frame = previous; }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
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
                submit_audio();
                for (std::uint32_t update = 0; update < updates; ++update) {
                    const auto* mission = session.mission.get();
                    const auto phase = session.frontend->state().phase;
                    const bool was_movie = session.cutscene != nullptr;
                    if (mission) {
                        if (!previous_state) {
                            previous_state = std::make_unique<swiv3d::MissionState>();
                        }
                        *previous_state = mission->state();
                    } else {
                        previous_state.reset();
                    }
                    const auto keys = window.keys();
                    recording.input(keys, devices);
                    advance(keys, devices);
                    compatibility_clock.dispatched();
                    if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
                    if (session.mission.get() != mission || session.frontend->state().phase != phase) { previous_state.reset(); }
                    if (session.mission) { session.mission->finish_event_loop(); }
                    timing.frames_per_second = swiv3d::mission_tick_rate;
                    frame = swiv3d::detail::render_session(session, timing, keys);
                    record_frame(keys);
                    if (checkpoint_retry.defeated() && !defeat_shown) { break; }
                    record_location();
                    window.dispatched();
                    compatibility_clock.rendered();
                    if (session.mission.get() != mission || was_movie != (session.cutscene != nullptr)) {
                        // Synchronous loading is not elapsed play time. Present the first frame immediately.
                        previous = Clock::now();
                        presentation_clock = {};
                    }
                }
            }
            if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
            if (presentation_clock.take_frame()) {
                auto preview = native_presentation(timing, window.options());
                preview.previous_state = previous_state ? &*previous_state : nullptr;
                preview.interpolation = presentation_clock.sample(compatibility_clock.update_fraction());
                if (session.cutscene) {
                    window.present(frame);
                } else {
                    auto deadline = Clock::time_point{};
                    if (gpu && session.mission && previous_state) {
                        deadline = previous + std::chrono::duration_cast<Clock::duration>(presentation_clock.swap_delay());
                    }
                    window.present(swiv3d::detail::render_session(session, preview), deadline);
                }
            } else if (updates == 0) {
                // A simulation update may have crossed the presentation deadline. Recheck before sleeping.
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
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
        submit_audio();
        auto render_keys = window.keys();
        for (std::uint32_t update = 0; update < updates; ++update) {
            render_keys = window.keys();
            recording.input(render_keys, devices);
            advance(render_keys, devices);
            window.dispatched();
            compatibility_clock.dispatched();
            if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
        }
        if (session.frontend->state().phase == swiv3d::FrontendPhase::quit) { break; }
        if (session.mission) { session.mission->finish_event_loop(); }
        next = now + interval;
        timing.frames_per_second = static_cast<int>(compatibility_clock.frame_rate());
        frame = swiv3d::detail::render_session(session, timing, render_keys);
        record_frame(render_keys);
        record_location();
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
    if (!suspended && !flow.home && !flow.practice) {
        swiv3d::detail::abort_mission(session);
    }
    persist();
    window.release_input();
    return destination;
}
#endif

}

int main(int argc, char** argv) {
    try {
#ifdef _WIN32
        const bool desktop = argc == 1 || (argc == 2 && std::string(argv[1]) == "--setup");
        char last[] = "--last-install", interactive[] = "--frontend", home[] = "--native-menu";
        char* defaults[]{argv[0], last, interactive, home, nullptr};
        bool setup = desktop && argc == 2;
        if (desktop) {
            argv = defaults;
            argc = 4;
        }
#endif
        if (argc < 3) {
            throw std::runtime_error(
                "Usage: swiv3d_player GAME --inspect [--cd-cue FILE] | --replay FILE [--cd-cue FILE]\n"
                "       swiv3d_player GAME FRONTEND|--frontend|--resume FILE [MOVIE OUTPUT "
                "[--combat|--campaign] [--final-only] | --record OUTPUT] [--profile FILE] [--cd-cue FILE] "
                "[--native-settings FILE] [--asset-pack DIRECTORY] [--suspend FILE] "
                "[--native-menu|--dos-menu] [--alternate-game GAME [--alternate-cue FILE]]");
        }
        std::filesystem::path profile, cd_cue, native_settings, resume, suspend, asset_pack;
        std::filesystem::path game = argv[1];
        swiv3d::host::Installation alternate;
        bool native_home = false, dos_menu = false;
        if (std::string(argv[2]) == "--inspect") {
            if (argc != 3 && (argc != 5 || std::string(argv[3]) != "--cd-cue")) {
                throw std::runtime_error("Expected GAME --inspect [--cd-cue FILE]");
            }
            const auto campaign = swiv3d::detail::inspect_game(game, swiv3d::detail::Inspection::verify);
            std::cout << campaign.report();
            if (!campaign.problems.empty()) { return 1; }
            if (argc == 5) {
                swiv3d::detail::verify_music(game, argv[4]);
                std::cout << "CD music tracks checked\n";
            }
            return 0;
        }
        if (std::string(argv[2]) == "--replay") {
            return verify_replay(game, argc, argv);
        }
        const bool last_install = game == "--last-install";
        bool remember_install = false;
        std::optional<swiv3d::host::RenderBackend> renderer;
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
            } else if (std::string(argv[i]) == "--software") {
                renderer = swiv3d::host::RenderBackend::software;
            } else if (std::string(argv[i]) == "--opengl") {
#ifdef SWIV3D_SDL_HOST
                renderer = swiv3d::host::RenderBackend::gles;
#else
                throw std::runtime_error("--opengl requires an SDL2 build");
#endif
            } else if (std::string(argv[i]) == "--alternate-game") {
                if (++i == argc || !alternate.game.empty()) { throw std::runtime_error("Expected second game directory"); }
                alternate.game = argv[i];
            } else if (std::string(argv[i]) == "--alternate-cue") {
                if (++i == argc || !alternate.cue.empty()) { throw std::runtime_error("Expected second CD cue"); }
                alternate.cue = argv[i];
            } else if (std::string(argv[i]) == "--native-menu") {
                native_home = true;
            } else if (std::string(argv[i]) == "--dos-menu") {
                dos_menu = true;
            } else if (std::string(argv[i]) == "--remember-install") {
                remember_install = true;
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
        if ((renderer || !native_settings.empty()) && arguments.size() >= 2 && arguments[0] != "--record") {
            throw std::runtime_error("Native settings require interactive playback");
        }
        if (frontend && movies == swiv3d::detail::MoviePlayback::skip) { throw std::runtime_error("Interactive frontend requires the window host"); }
        if (!resume.empty()) {
            auto base = resume.parent_path();
            if (base.filename() == "arcade") { base = base.parent_path(); }
            if (native_settings.empty() && movies == swiv3d::detail::MoviePlayback::play) {
                native_settings = base / "settings.ini";
            }
            if (profile.empty()) { profile = base / "SWIV.CFG"; }
        }
        const auto base_settings = frontend && native_settings.empty()
            ? swiv3d::host::default_native_options_path() : native_settings;
        const auto base_profile = profile.empty() ? base_settings.parent_path() / "SWIV.CFG" : profile;
        const auto installation_path = base_profile.parent_path() / "installation.txt";
#ifdef _WIN32
        if (desktop) { profile = base_profile; }
#endif
        if (last_install || remember_install) {
            if (!frontend || profile.empty() || (last_install && (remember_install || !cd_cue.empty()))) {
                throw std::runtime_error("Installation preferences require --frontend and a profile");
            }
            if (last_install) {
                swiv3d::host::Installation saved, second;
                try {
                    saved = swiv3d::host::load_installation(installation_path, &second);
                } catch (const std::exception&) {
#ifdef _WIN32
                    if (!native_home) { throw; }
                    setup = true;
#else
                    throw;
#endif
                }
#ifdef _WIN32
                if (setup) {
                    swiv3d::host::validate_native_options_destination(installation_path, {base_profile, base_settings});
                    if (!swiv3d::host::configure_games(installation_path, saved, second, base_settings, base_profile)) { return 0; }
                }
#endif
                game = saved.game;
                cd_cue = saved.cue;
                if (alternate.game.empty() && alternate.cue.empty()) { alternate = second; }
            }
        }
        if ((native_home && dos_menu) || (!alternate.cue.empty() && alternate.game.empty()) ||
            (!frontend && (native_home || dos_menu || !alternate.game.empty()))) {
            throw std::runtime_error("Use one frontend and supply a game directory for each CD cue");
        }
        swiv3d::host::CampaignSource source;
        std::optional<swiv3d::host::CampaignSource> other;
        if (frontend) {
            source = swiv3d::host::campaign_source({game, cd_cue}, base_settings, profile);
            if (!alternate.game.empty()) {
                other = swiv3d::host::campaign_source(alternate, base_settings, profile);
                if (other->id == source.id) { throw std::runtime_error("Campaigns must be different editions"); }
            }
            native_settings = source.settings;
            profile = source.profile;
            native_home = arguments.empty() && !dos_menu && (native_home ||
                swiv3d::host::load_native_options(native_settings).gameplay != swiv3d::host::GameplayMode::classic);
        }
        auto selected_pack = asset_pack.empty() ? std::shared_ptr<const swiv3d::AssetPack>{}
                                                : swiv3d::AssetPack::open(asset_pack);
        const auto start = [&](bool returning) {
            auto rules = swiv3d::RuleSet::original;
            auto pilot = profile;
            if (movies == swiv3d::detail::MoviePlayback::play) {
                const auto settings = native_settings.empty() ? swiv3d::host::default_native_options_path() : native_settings;
                const auto options = swiv3d::host::load_native_options(settings);
                if (options.gameplay == swiv3d::host::GameplayMode::arcade) {
                    rules = swiv3d::RuleSet::arcade;
                    if (pilot.empty()) { pilot = settings.parent_path() / "SWIV.CFG"; }
                    pilot = swiv3d::host::pilot_path(pilot, options.gameplay);
                }
            }
            auto current = !returning && !resume.empty() ? swiv3d::detail::load_suspend(game, resume, pilot, cd_cue)
                         : native_home || returning ? swiv3d::detail::start_lobby(game, pilot)
                         : frontend ? swiv3d::detail::start_frontend(game, pilot)
                         : swiv3d::detail::start_mission(game, argv[2], pilot, movies, rules);
            if (current.resumed && movies == swiv3d::detail::MoviePlayback::skip) {
                rules = current.rules;
                if (rules == swiv3d::RuleSet::arcade && !current.profile.empty()) {
                    current.profile = swiv3d::host::pilot_path(current.profile, swiv3d::host::GameplayMode::arcade);
                }
            }
            if (current.resumed && current.rules != rules) {
                throw std::runtime_error("Select the matching gameplay mode before loading this save");
            }
            current.rules = rules;
            current.asset_pack = selected_pack;
            if (!cd_cue.empty() && !current.resumed) {
                current.audio->open_music(cd_cue);
                current.cd_cue = cd_cue;
            }
            if ((returning || native_home) && !current.resumed) {
                const auto state = current.frontend->state();
                current.audio->music_track(state.tracks.at(state.music_type));
            }
            return current;
        };
        auto session = start(false);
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
        if (remember_install) {
            swiv3d::host::validate_native_options_destination(installation_path, {profile, native_settings});
            swiv3d::host::save_installation(installation_path, {game, cd_cue}, alternate);
        }
        const auto output = arguments.empty() ? std::filesystem::path{} : std::filesystem::path(arguments[1]);
        PlayerFlow flow;
        flow.source = std::move(source);
        flow.alternate = std::move(other);
        flow.home = native_home;
        while (true) {
            const auto destination = play(session, output, native_settings, renderer, flow);
            if (destination == Destination::quit) { break; }
            if (destination == Destination::session) { continue; }
            if (flow.source.id.empty()) {
                flow.source = swiv3d::host::campaign_source({game, cd_cue},
                    native_settings.empty() ? swiv3d::host::default_native_options_path() : native_settings, profile);
            }
#ifdef _WIN32
            if (destination == Destination::setup) {
                auto primary = flow.source.installation;
                auto second = flow.alternate ? flow.alternate->installation : swiv3d::host::Installation{};
                flow.audio.reset();
                flow.window.reset();
                swiv3d::host::validate_native_options_destination(installation_path, {base_profile, base_settings});
                if (swiv3d::host::configure_games(installation_path, primary, second, base_settings, base_profile)) {
                    flow = {};
                    flow.source = swiv3d::host::campaign_source(primary, base_settings, base_profile);
                    if (!second.game.empty()) {
                        flow.alternate = swiv3d::host::campaign_source(second, base_settings, base_profile);
                    }
                    game = primary.game;
                    cd_cue = primary.cue;
                    native_settings = flow.source.settings;
                    profile = flow.source.profile;
                }
            }
#endif
            if (destination == Destination::edition) {
                std::swap(flow.sounds, flow.alternate_sounds);
                std::swap(flow.disc, flow.alternate_disc);
                std::swap(flow.source, flow.alternate.value());
                const auto mode = flow.window->options().gameplay;
                game = flow.source.installation.game;
                cd_cue = flow.source.installation.cue;
                native_settings = flow.source.settings;
                profile = flow.source.profile;
                auto options = swiv3d::host::load_native_options(native_settings);
                if (options.gameplay != mode) {
                    swiv3d::host::set_gameplay(options, mode);
                    swiv3d::host::save_native_options(native_settings, options);
                }
            }
            flow.home = true;
            flow.practice = false;
            flow.repeat_mission = false;
            flow.native_campaign = false;
            session.cutscene.reset();
            session = start(true);
        }
#else
        throw std::runtime_error("Interactive playback requires a Windows or SDL2 host build");
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
