#pragma once

#include "edition.hpp"
#include "native_menu.hpp"

namespace swiv3d::host {

struct CampaignSource {
    Installation installation;
    std::filesystem::path settings, profile;
    std::string id, name;
    std::vector<MenuChoice> vehicles;
};

std::filesystem::path pilot_path(const std::filesystem::path& profile, GameplayMode mode);

CampaignSource campaign_source(Installation installation, const std::filesystem::path& settings,
                               const std::filesystem::path& profile);
std::vector<std::filesystem::path> recordings(const std::filesystem::path& directory);
void populate_home(SessionActions& actions, const CampaignSource& source, Frontend& frontend,
                   const std::vector<std::filesystem::path>& replays);

}
