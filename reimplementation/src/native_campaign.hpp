#pragma once

#include "edition.hpp"
#include "native_menu.hpp"

namespace swiv3d::host {

void validate_installations(const Installation& game, const Installation& other);
#ifdef _WIN32
bool configure_games(const std::filesystem::path& path, Installation& game, Installation& other,
                     const std::filesystem::path& settings, const std::filesystem::path& profile);
#endif

struct CampaignSource {
    Installation installation;
    std::filesystem::path settings, profile;
    std::string id, name;
    std::vector<MenuChoice> vehicles;
    std::vector<std::string> levels;
};

std::filesystem::path pilot_path(const std::filesystem::path& profile, GameplayMode mode);

CampaignSource campaign_source(Installation installation, const std::filesystem::path& settings,
                               const std::filesystem::path& profile);
std::vector<std::filesystem::path> recordings(const std::filesystem::path& directory);
void populate_home(SessionActions& actions, const CampaignSource& source, Frontend& frontend,
                   const std::vector<std::filesystem::path>& replays);

}
