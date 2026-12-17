#include "replay.hpp"
#include "atomic_file.hpp"
#include "state_types.hpp"
#include "suspend.hpp"
#include <fstream>

namespace swiv3d::detail {
namespace {
constexpr std::array<std::uint8_t, 8> replay_magic{'O','S','W','I','V','R','P','1'};
constexpr std::array<std::uint8_t, 8> mission_magic{'O','S','W','I','V','R','P','2'};
constexpr std::size_t history_limit = 32 * 1024 * 1024;
constexpr std::size_t segment_ticks = 30 * mission_tick_rate;
constexpr std::size_t segment_events = 4 * segment_ticks;

bool in_mission(const MissionSession& session) {
    if (!can_suspend(session)) { return false; }
    const auto phase = session.frontend->state().phase;
    return phase == FrontendPhase::mission_request || phase == FrontendPhase::mission_pause ||
           phase == FrontendPhase::mission_abort;
}

std::uint64_t digest(const MissionSession& session) {
    auto state = session.mission->state();
    std::vector<std::uint8_t> data;
    StateArchive archive(data, StateMode::save);
    archive(state);
    if (state.rules == RuleSet::arcade) {
        archive(state.rules, state.arcade.chain, state.arcade.remaining, state.arcade.credits);
        if (state.orbit.yaw || state.orbit.pitch) { archive(state.orbit); }
        auto& lock = state.arcade.turret;
        if (lock.target != no_entity || lock.bearing != 0) { archive(lock.target, lock.remaining, lock.bearing); }
    }
    if (state.rules == RuleSet::original && (state.orbit.yaw || state.orbit.pitch)) { archive(state.orbit); }
    if (state.camera_flight) { archive(state.camera_flight); }
    if (state.steering.heading >= 0) { archive(state.steering); }
    return state_fingerprint(data);
}
}

void ReplayEvent::checkpoint(StateArchive& archive) {
    std::array<std::uint8_t, (KeyboardState{}.size() + 7) / 8> packed{};
    if (!archive.loading()) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (keys[i]) { packed[i / 8] |= static_cast<std::uint8_t>(1u << (i % 8)); }
        }
    }
    // Negative tags extend input records without changing existing zero-tagged inputs or frame events.
    constexpr int turret_event = -1, helicopter_event = -2, ground_event = -3, flight_event = -4;
    auto& turret = devices.turret;
    int tag = render_rate;
    if (!render_rate) {
        const bool extended = turret.scope == CameraScope::all;
        if (turret.helicopter == HelicopterControls::camera) {
            tag = extended ? flight_event : helicopter_event;
        } else if (extended && (devices.ground == GroundControls::camera || devices.ground == GroundControls::vehicle)) {
            tag = ground_event;
        } else if (turret.forward || turret.reset) {
            tag = turret_event;
        }
    }
    archive(tag, packed);
    const bool extended = tag == ground_event || tag == flight_event;
    const bool has_view = extended || tag == turret_event || tag == helicopter_event;
    render_rate = has_view ? 0 : tag;
    StateArchive::require(render_rate >= 0 && render_rate <= 1000, "Invalid replay frame rate");
    if (archive.loading()) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            keys[i] = (packed[i / 8] & (1u << (i % 8))) != 0;
        }
    }
    if (render_rate != 0) { return; }
    archive(devices.mouse, devices.joystick, devices.mouse_buttons, devices.joystick_buttons,
            devices.joystick_connected, devices.stick_layout, devices.ground);
    if (archive.loading()) {
        turret.scope = extended ? CameraScope::all : CameraScope::buggy_and_helicopter;
        turret.helicopter = tag == helicopter_event || tag == flight_event
                                ? HelicopterControls::camera : HelicopterControls::standard;
    }
    if (has_view) {
        archive(turret.forward, turret.reset);
        StateArchive::require(turret.forward >= -128 && turret.forward <= 128, "Invalid replay turret axis");
    }
    StateArchive::require((devices.stick_layout == StickLayout::pilot || devices.stick_layout == StickLayout::twin) &&
                          devices.ground >= GroundControls::classic && devices.ground <= GroundControls::camera,
                          "Invalid replay controller configuration");
}

void ReplayBuffer::input(const KeyboardState& keys, const DeviceInput& devices) {
    if (owner_) {
        current_.events.push_back({keys, devices, 0});
        ++ticks_;
    }
}

bool ReplayBuffer::rendered(MissionSession& session, const KeyboardState& keys, int rate) {
    if (!in_mission(session)) {
        if (owner_ && owner_ == session.mission.get() &&
            session.frontend->state().phase == FrontendPhase::mission_results) {
            current_.events.push_back({keys, {}, rate});
            return true;
        }
        if (owner_) { *this = {}; }
        return false;
    }
    if (owner_ != session.mission.get()) {
        *this = {};
        owner_ = session.mission.get();
    } else {
        current_.events.push_back({keys, {}, rate});
        if (ticks_ < segment_ticks && current_.events.size() < segment_events) { return false; }
        // Keep older input packed. Only the recent clip needs two live segments.
        if (!previous_.events.empty() && !overflow_) {
            if (history_.empty()) { mission_start_ = std::move(previous_.start); }
            auto& block = history_.emplace_back();
            StateArchive writer(block, StateMode::save);
            writer(previous_.events);
            history_bytes_ += block.size();
            if (history_bytes_ > history_limit) {
                history_.clear();
                mission_start_.clear();
                overflow_ = true;
            }
        }
        previous_ = std::move(current_);
        current_ = {};
        ticks_ = 0;
    }
    current_.start = capture_session(session);
    return false;
}

void ReplayBuffer::save(MissionSession& session, const std::filesystem::path& file,
                        const std::filesystem::path& settings, ReplayScope scope) const {
    const bool full = scope == ReplayScope::mission;
    StateArchive::require(!full || !overflow_, "Mission too long. Save last clip");
    const auto& recent = previous_.start.empty() ? current_.start : previous_.start;
    const auto& start = full && !mission_start_.empty() ? mission_start_ : recent;
    StateArchive::require(owner_ == session.mission.get() && !start.empty() &&
                          (!previous_.events.empty() || ticks_ > 0), "Play a few seconds first");
    auto snapshot = encode_suspend(session, start, file, {settings});
    auto events = previous_.events;
    events.insert(events.end(), current_.events.begin(), current_.events.end());
    auto expected = digest(session);
    std::vector<std::uint8_t> payload;
    StateArchive archive(payload, StateMode::save);
    archive(snapshot);
    if (full) {
        auto count = history_.size();
        archive(count);
        for (auto block : history_) { archive(block); }
    }
    archive(events, expected);
    auto magic = full ? mission_magic : replay_magic;
    auto hash = state_fingerprint(payload);
    std::vector<std::uint8_t> bytes;
    StateArchive header(bytes, StateMode::save);
    header(magic, hash, payload);
    save_atomic_file(file, bytes);
}

unsigned play_replay(const std::filesystem::path& game, const std::filesystem::path& path,
                     const std::filesystem::path& cue, const ReplayViewer& viewer) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    StateArchive::require(stream && stream.tellg() > 0 && stream.tellg() <= std::streamoff(maximum_suspend_bytes),
                          "Missing or invalid replay");
    std::vector<std::uint8_t> file(static_cast<std::size_t>(stream.tellg()));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(file.data()), static_cast<std::streamsize>(file.size()));
    StateArchive::require(static_cast<bool>(stream), "Cannot read replay");
    auto magic = replay_magic;
    std::uint64_t hash = 0, expected = 0;
    std::vector<std::uint8_t> payload, snapshot;
    StateArchive header(file, StateMode::load);
    header(magic, hash, payload);
    header.finish();
    const bool full = magic == mission_magic;
    StateArchive::require((full || magic == replay_magic) && hash == state_fingerprint(payload),
                          "Invalid replay checksum");
    StateArchive archive(payload, StateMode::load);
    archive(snapshot);
    std::size_t blocks = 0;
    if (full) { archive(blocks); }
    auto session = restore_session(game, std::move(snapshot), {}, cue);
    unsigned ticks = 0;
    RenderTiming timing;
    timing.counter_reset = FrameCounterReset::event_loop_end;
    timing.output = RenderOutput::feedback;
    std::size_t history_bytes = 0;
    for (std::size_t i = 0; i <= blocks; ++i) {
        std::vector<ReplayEvent> events;
        if (i == blocks) {
            archive(events, expected);
            archive.finish();
        } else {
            std::vector<std::uint8_t> block;
            archive(block);
            history_bytes += block.size();
            StateArchive::require(history_bytes <= history_limit, "Replay history exceeds limit");
            StateArchive reader(block, StateMode::load);
            reader(events);
            reader.finish();
        }
        StateArchive::require(!events.empty() && events.size() <= 2 * (segment_events + CompatibilityClock::message_capacity),
                              "Invalid replay duration");
        for (const auto& event : events) {
            StateArchive::require(in_mission(session), "Replay left the mission");
            if (event.render_rate == 0) {
                session.frontend->devices({true, event.devices.joystick_connected});
                advance_session(session, event.keys, event.devices);
                ++ticks;
                continue;
            }
            session.mission->finish_event_loop();
            timing.frames_per_second = event.render_rate;
            render_session(session, timing, event.keys);
            if (viewer && !viewer(session, ticks)) { return 0; }
        }
    }
    const bool results = full && session.frontend->state().phase == FrontendPhase::mission_results;
    StateArchive::require((in_mission(session) || results) && expected == digest(session), "Replay final state differs");
    return ticks;
}
}
