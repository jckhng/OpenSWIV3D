#include "mission_records.hpp"
#include "atomic_file.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace swiv3d::host {
namespace {
constexpr auto signature = "OpenSWIV3D-records-1";

Medal medal_for(const MissionRecord& run) {
    const bool all_secrets = run.available && run.secrets == run.available;
    if (run.chain >= 6 || run.destruction >= 80 || (all_secrets && run.chain >= 3)) { return Medal::gold; }
    if (run.chain >= 3 || run.destruction >= 50 || all_secrets) { return Medal::silver; }
    return Medal::bronze;
}
}

MissionRecords read_records(const std::filesystem::path& path, const std::string& campaign, std::size_t levels) {
    MissionRecords records;
    if (!std::filesystem::exists(path)) { return records; }
    constexpr unsigned maximum_size = 65536;
    if (std::filesystem::file_size(path) > maximum_size) { throw std::runtime_error("Oversized mission records"); }
    std::ifstream file(path);
    std::string header, id;
    if (!(file >> header >> id) || header != signature || id != campaign) {
        throw std::runtime_error("Incompatible mission records");
    }
    while (file >> std::ws && !file.eof()) {
        unsigned level, medal;
        MissionRecord row;
        if (!(file >> level >> row.score >> row.ticks >> row.destruction >> row.enemies >> row.secrets >>
              row.available >> row.chain >> medal) || level >= levels || records.count(level) || !row.ticks ||
            row.destruction > 100 || row.secrets > row.available || medal > static_cast<unsigned>(Medal::gold)) {
            throw std::runtime_error("Invalid mission record");
        }
        row.medal = static_cast<Medal>(medal);
        records.emplace(level, row);
    }
    if (file.bad()) { throw std::runtime_error("Cannot read mission records"); }
    return records;
}

void save_record(const std::filesystem::path& path, const std::string& campaign, std::size_t levels,
                 const FrontendState& request, const MissionState& state, const MissionResult& result) {
    if (request.cheat_mode || request.level >= levels || state.phase != MissionPhase::completed ||
        result.outcome != MissionOutcome::completed || !result.elapsed_updates) {
        return;
    }
    const auto& stats = state.statistics;
    const unsigned destruction = stats.structures
        ? static_cast<unsigned>(100ull * std::min(stats.destroyed, stats.structures) / stats.structures) : 0;
    const auto available = static_cast<unsigned>(std::max(0, state.secrets));
    MissionRecord run{result.level_score, result.elapsed_updates, destruction, stats.enemies,
                      std::min(state.weapons.secrets, available), available, stats.longest};
    run.medal = medal_for(run);

    auto records = read_records(path, campaign, levels);
    auto& best = records.emplace(request.level, run).first->second;
    best.score = std::max(best.score, run.score);
    best.ticks = std::min(best.ticks, run.ticks);
    best.destruction = std::max(best.destruction, run.destruction);
    best.enemies = std::max(best.enemies, run.enemies);
    best.available = std::max(best.available, run.available);
    best.secrets = std::max(best.secrets, run.secrets);
    best.chain = std::max(best.chain, run.chain);
    best.medal = std::max(best.medal, run.medal);

    std::ostringstream out;
    out << signature << ' ' << campaign << '\n';
    for (const auto& [level, row] : records) {
        out << level << ' ' << row.score << ' ' << row.ticks << ' ' << row.destruction << ' ' << row.enemies
            << ' ' << row.secrets << ' ' << row.available << ' ' << row.chain << ' ' << static_cast<int>(row.medal) << '\n';
    }
    const auto data = out.str();
    detail::save_atomic_file(path, {data.begin(), data.end()});
}
}
