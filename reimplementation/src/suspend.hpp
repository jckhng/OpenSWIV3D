#pragma once

#include "input_script.hpp"
#include "state_archive.hpp"
#include <future>

namespace swiv3d::detail {

std::uint64_t state_fingerprint(const std::vector<std::uint8_t>& bytes);
std::uint64_t file_fingerprint(const std::filesystem::path& path);
// Interactive sessions share the read-only disc check across previews, saves and loads.
class DiscFingerprint {
public:
    explicit DiscFingerprint(const std::filesystem::path& image);
    bool ready() const;
    std::uint64_t hash(const std::filesystem::path& image) const;

private:
    std::filesystem::path path_;
    std::uintmax_t size_;
    std::filesystem::file_time_type modified_;
    std::shared_future<std::uint64_t> hash_;
};

void checkpoint_delta(StateArchive& archive, std::vector<std::uint8_t>& bytes,
                      const std::vector<std::uint8_t>& original);
void validate_suspended_mission(const MissionState& state);
bool can_suspend(const MissionSession& session);

// Keep one recent recovery point in memory. Hash CD data and write only after defeat.
class ArcadeCheckpoint {
public:
    void observe(MissionSession& session, const std::filesystem::path& path,
                 const std::filesystem::path& settings);
    bool defeated() const { return defeated_; }
    bool has_retry() const { return !retry_.empty(); }
    MissionSession retry(const MissionSession& current) const;
    MissionFrame restart(MissionSession& session, RenderTiming timing);
    void resumed(const MissionSession& session);
private:
    const Mission* owner_ = nullptr;
    unsigned frames_ = 0, last_tick_ = 0;
    bool defeated_ = false;
    std::vector<std::uint8_t> entry_, snapshot_, retry_;
};
MissionSession resume_session(const MissionSession& current, const std::filesystem::path& path);
// Replay snapshots defer file hashing until an explicit export.
std::vector<std::uint8_t> capture_session(MissionSession& session);
std::vector<std::uint8_t> encode_suspend(MissionSession& session, const std::vector<std::uint8_t>& snapshot,
                                         const std::filesystem::path& destination,
                                         const std::vector<std::filesystem::path>& protected_files);
MissionSession restore_session(const std::filesystem::path& game, std::vector<std::uint8_t> file,
                               const std::filesystem::path& profile, const std::filesystem::path& cd_cue,
                               std::shared_ptr<const DiscFingerprint> disc = {});
void save_suspend(MissionSession& session, const std::filesystem::path& path,
                  const std::vector<std::filesystem::path>& protected_files = {});
MissionSession load_suspend(const std::filesystem::path& game, const std::filesystem::path& path,
                            const std::filesystem::path& profile = {},
                            const std::filesystem::path& cd_cue = {},
                            std::shared_ptr<const DiscFingerprint> disc = {});
}
