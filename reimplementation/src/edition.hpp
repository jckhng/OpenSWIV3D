#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <filesystem>
#include <string>
#include <vector>

#include "swiv3d/assets.hpp"

namespace swiv3d::detail {
constexpr unsigned alternate_cd_tracks = 0x100;
unsigned game_options(const Archive& globals);
inline bool has_publisher_movie(const Archive& globals) {
    constexpr unsigned animated_logo = 0x80;
    return (game_options(globals) & animated_logo) != 0;
}

struct MissionPresentation {
    std::optional<std::array<int, 3>> fog;
    std::string loss_movie;
};
MissionPresentation mission_presentation(const Archive& globals, std::size_t offset);
// Installed games keep the archives and ANIMS together. The Assault disc
// keeps its archives in GAMEDATA beside ANIMS.
std::filesystem::path game_data_directory(const std::filesystem::path& folder);
std::filesystem::path animation_directory(const std::filesystem::path& data);

struct CampaignFiles {
    std::vector<std::string> levels;
    std::vector<std::string> movies;
    std::vector<std::string> deferred_movies;
    std::string id;
    std::vector<std::string> problems;
    std::vector<std::string> missing_captions;

    std::filesystem::path save_directory(const std::filesystem::path& base) const;
    std::string title() const;
    std::string report() const;
};
CampaignFiles campaign_files(const std::vector<std::uint8_t>& sequence);
enum class Inspection { identity, verify };
CampaignFiles inspect_game(const std::filesystem::path& game, Inspection mode = Inspection::identity);
void verify_music(const std::filesystem::path& game, const std::filesystem::path& cue);
}
