#include "native_campaign.hpp"

#include <algorithm>
#include <stdexcept>

namespace swiv3d::host {

CampaignSource campaign_source(Installation installation, const std::filesystem::path& settings,
                               const std::filesystem::path& profile) {
    const auto files = detail::inspect_game(installation.game);
    CampaignSource result;
    result.installation = std::move(installation);
    result.settings = files.save_directory(settings.parent_path()) / settings.filename();
    result.profile = profile.empty() ? result.settings.parent_path() / "SWIV.CFG"
                                     : files.save_directory(profile.parent_path()) / profile.filename();
    result.id = files.id;
    result.name = files.title();
    // Use mission names so missing or reordered levels never select another vehicle.
    struct Entry { const char* file; const char* label; const char* location; };
    constexpr Entry practice[]{
        {"TERRAN00", "Helicopter", "Terran 1"}, {"TERRAN02", "Buggy", "Terran 3"},
        {"ARCTIC01", "Ski", "Arctic 1"}, {"MARS02", "Hovercraft", "Mars 2"},
        {"ALIEN01", "Land Speeder", "Alien 2"}, {"ALIEN03", "Skimmer", "Alien 4"}
    };
    for (const auto& entry : practice) {
        const auto level = std::find(files.levels.begin(), files.levels.end(), entry.file);
        if (level != files.levels.end()) {
            result.vehicles.push_back({entry.label, entry.location, static_cast<unsigned>(level - files.levels.begin())});
        }
    }
    validate_native_options_destination(result.settings, {result.profile, detail::game_data_directory(result.installation.game) / "SWIV.CFG"});
    return result;
}

std::filesystem::path pilot_path(const std::filesystem::path& profile, GameplayMode mode) {
    if (mode == GameplayMode::arcade) { return profile.parent_path() / "arcade" / profile.filename(); }
    return profile;
}

std::vector<std::filesystem::path> recordings(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> result;
    for (const auto& folder : {directory, directory / "practice"}) {
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            if (it->path().extension() == ".osr" && it->is_regular_file(error)) { result.push_back(it->path()); }
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

void populate_home(SessionActions& actions, const CampaignSource& source, Frontend& frontend,
                   const std::vector<std::filesystem::path>& replays) {
    actions.home = true;
    actions.switch_campaign = true;
    actions.campaign = source.name;
    actions.vehicles = source.vehicles;
    actions.languages = frontend.languages();
    for (auto& pilot : frontend.campaign_pilots()) {
        actions.pilots.push_back({pilot.name, "Mission " + std::to_string(pilot.level + 1), pilot.slot});
    }
    for (unsigned index = 0; index < replays.size(); ++index) {
        const auto& path = replays[index];
        actions.recordings.push_back({path.stem().u8string(),
            path.parent_path().filename() == "practice" ? "Practice" : "Campaign", index});
    }
}

}
