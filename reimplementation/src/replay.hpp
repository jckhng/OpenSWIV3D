#pragma once

#include "input_script.hpp"

namespace swiv3d::detail {
struct ReplayEvent {
    KeyboardState keys{};
    DeviceInput devices;
    int render_rate = 0; // Zero denotes a simulation update.
    void checkpoint(StateArchive& archive);
};

enum class ReplayScope { recent, mission };

class ReplayBuffer {
public:
    void input(const KeyboardState& keys, const DeviceInput& devices);
    bool rendered(MissionSession& session, const KeyboardState& keys, int rate);
    void save(MissionSession& session, const std::filesystem::path& file,
              const std::filesystem::path& settings, ReplayScope scope = ReplayScope::recent) const;

private:
    struct Segment {
        std::vector<std::uint8_t> start;
        std::vector<ReplayEvent> events;
    };
    Segment previous_, current_;
    std::vector<std::uint8_t> mission_start_;
    std::vector<std::vector<std::uint8_t>> history_;
    std::size_t history_bytes_ = 0;
    bool overflow_ = false;
    std::size_t ticks_ = 0;
    const Mission* owner_ = nullptr;
};

using ReplayViewer = std::function<bool(MissionSession&, int)>;
unsigned play_replay(const std::filesystem::path& game, const std::filesystem::path& path,
                     const std::filesystem::path& cue = {}, const ReplayViewer& viewer = {});
}
