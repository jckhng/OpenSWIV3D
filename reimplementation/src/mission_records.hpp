#pragma once

#include "swiv3d/mission.hpp"
#include <filesystem>
#include <map>

namespace swiv3d::host {

enum class Medal { bronze, silver, gold };

struct MissionRecord {
    int score = 0;
    unsigned ticks = 0, destruction = 0, enemies = 0, secrets = 0, available = 0, chain = 0;
    Medal medal = Medal::bronze;
};

using MissionRecords = std::map<unsigned, MissionRecord>;

MissionRecords read_records(const std::filesystem::path& path, const std::string& campaign, std::size_t levels);
void save_record(const std::filesystem::path& path, const std::string& campaign, std::size_t levels,
                 const FrontendState& request, const MissionState& state, const MissionResult& result);

}
