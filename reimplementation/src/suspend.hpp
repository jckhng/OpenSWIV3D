#pragma once

#include "input_script.hpp"
#include "state_archive.hpp"

namespace swiv3d::detail {

std::uint64_t state_fingerprint(const std::vector<std::uint8_t>& bytes);
std::uint64_t file_fingerprint(const std::filesystem::path& path);
void checkpoint_delta(StateArchive& archive, std::vector<std::uint8_t>& bytes,
                      const std::vector<std::uint8_t>& original);
void validate_suspended_mission(const MissionState& state);
bool can_suspend(const MissionSession& session);
MissionSession resume_session(const MissionSession& current, const std::filesystem::path& path);
void save_suspend(MissionSession& session, const std::filesystem::path& path,
                  const std::vector<std::filesystem::path>& protected_files = {});
MissionSession load_suspend(const std::filesystem::path& game, const std::filesystem::path& path,
                            const std::filesystem::path& profile = {},
                            const std::filesystem::path& cd_cue = {});
}
