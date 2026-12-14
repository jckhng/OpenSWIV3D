#include "replay.hpp"
#include "atomic_file.hpp"
#include "state_types.hpp"
#include "suspend.hpp"
#include <fstream>

namespace swiv3d::detail {
namespace {
constexpr std::array<std::uint8_t, 8> replay_magic{'O','S','W','I','V','R','P','1'};
constexpr std::size_t segment_ticks = 30 * mission_tick_rate;
constexpr std::size_t segment_events = 4 * segment_ticks;

bool in_mission(const MissionSession& session) {
    return can_suspend(session) && session.frontend->state().phase == FrontendPhase::mission_request;
}

std::uint64_t digest(const MissionSession& session) {
    auto state = session.mission->state();
    std::vector<std::uint8_t> data;
    StateArchive archive(data, StateMode::save);
    archive(state);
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
    archive(render_rate, packed);
    StateArchive::require(render_rate >= 0 && render_rate <= 1000, "Invalid replay frame rate");
    if (archive.loading()) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            keys[i] = (packed[i / 8] & (1u << (i % 8))) != 0;
        }
    }
    if (render_rate != 0) { return; }
    archive(devices.mouse, devices.joystick, devices.mouse_buttons, devices.joystick_buttons,
            devices.joystick_connected, devices.stick_layout, devices.ground);
    StateArchive::require((devices.stick_layout == StickLayout::pilot || devices.stick_layout == StickLayout::twin) &&
                          devices.ground >= GroundControls::classic && devices.ground <= GroundControls::aim,
                          "Invalid replay controller configuration");
}

void ReplayBuffer::input(const KeyboardState& keys, const DeviceInput& devices) {
    if (owner_) {
        current_.events.push_back({keys, devices, 0});
        ++ticks_;
    }
}

void ReplayBuffer::rendered(MissionSession& session, const KeyboardState& keys, int rate) {
    if (!in_mission(session)) {
        if (owner_) { *this = {}; }
        return;
    }
    if (owner_ != session.mission.get()) {
        *this = {};
        owner_ = session.mission.get();
    } else {
        current_.events.push_back({keys, {}, rate});
        if (ticks_ < segment_ticks && current_.events.size() < segment_events) { return; }
        previous_ = std::move(current_);
        current_ = {};
        ticks_ = 0;
    }
    current_.start = capture_session(session);
}

void ReplayBuffer::save(MissionSession& session, const std::filesystem::path& file,
                        const std::filesystem::path& settings) const {
    const auto& start = previous_.start.empty() ? current_.start : previous_.start;
    StateArchive::require(owner_ == session.mission.get() && !start.empty() &&
                          (!previous_.events.empty() || ticks_ > 0), "Play a few seconds first");
    auto snapshot = encode_suspend(session, start, file, {settings});
    auto events = previous_.events;
    events.insert(events.end(), current_.events.begin(), current_.events.end());
    auto expected = digest(session);
    std::vector<std::uint8_t> payload;
    StateArchive archive(payload, StateMode::save);
    archive(snapshot, events, expected);
    auto magic = replay_magic;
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
    StateArchive::require(magic == replay_magic && hash == state_fingerprint(payload), "Invalid replay checksum");
    StateArchive archive(payload, StateMode::load);
    std::vector<ReplayEvent> events;
    archive(snapshot, events, expected);
    archive.finish();
    StateArchive::require(!events.empty() && events.size() <= 2 * (segment_events + CompatibilityClock::message_capacity),
                          "Invalid replay duration");
    auto session = restore_session(game, std::move(snapshot), {}, cue);
    unsigned ticks = 0;
    RenderTiming timing;
    timing.counter_reset = FrameCounterReset::event_loop_end;
    timing.output = RenderOutput::feedback;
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
    StateArchive::require(in_mission(session) && expected == digest(session), "Replay final state differs");
    return ticks;
}
}
