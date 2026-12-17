#include "edition.hpp"
#include "cd_audio.hpp"
#include "suspend.hpp"
#include "swiv3d/assets.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>

namespace swiv3d::detail {
namespace {
constexpr std::size_t record_size = 16;
constexpr unsigned campaign_resource = 600;
constexpr char assault_campaign[] = "7aa41bb8077f5626";
constexpr char original_campaign[] = "3f1df9c6b160d3bb";

unsigned operation(const std::uint8_t* record) {
    return record[0] | (record[1] << 8) | (record[2] << 16) | (unsigned(record[3]) << 24);
}

std::string resource_name(const std::uint8_t* bytes) {
    std::string result;
    for (unsigned i = 0; i < record_size - 4 && bytes[i]; ++i) {
        const char c = static_cast<char>(bytes[i]);
        if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') &&
            c != '_' && c != '-') {
            throw std::runtime_error("Invalid campaign resource name");
        }
        result += c;
    }
    if (result.empty() || result.size() == record_size - 4) {
        throw std::runtime_error("Missing or unterminated campaign resource name");
    }
    return result;
}
}

CampaignFiles campaign_files(const std::vector<std::uint8_t>& sequence) {
    CampaignFiles result;
    result.movies = {"INTRO1", "INTRO2"};
    for (std::size_t offset = 0; offset + record_size <= sequence.size(); offset += record_size) {
        const auto* record = sequence.data() + offset;
        const auto op = operation(record);
        if (op == UINT32_MAX && !result.levels.empty()) {
            return result;
        }
        if (op == 300) {
            result.levels.push_back(resource_name(record + 4));
        } else if (op == 500) {
            result.movies.push_back(resource_name(record + 4));
        } else if (op == 501) {
            result.deferred_movies.push_back(resource_name(record + 4));
        } else if (op == 600) {
            for (unsigned i = 4; i < record_size; i += 4) {
                if (record[i + 1] || record[i + 2] || record[i + 3]) {
                    throw std::runtime_error("Invalid campaign fog colour");
                }
            }
        } else if ((op < 100 || op > 103) && op != 200 && op != 400 && op != UINT32_MAX - 1) {
            throw std::runtime_error("Unsupported campaign record " + std::to_string(op));
        }
    }
    throw std::runtime_error("Missing campaign terminator or missions");
}

MissionPresentation mission_presentation(const Archive& globals, std::size_t offset) {
    MissionPresentation result;
    if (offset == 0 || offset % record_size != 0) { return result; }
    const auto sequence = globals.load(campaign_resource);
    if (offset >= sequence.size()) { return result; }
    // Read from the current checkpoint so Continue and suspend restore use the same presentation.
    while (offset >= record_size) {
        offset -= record_size;
        const auto* record = sequence.data() + offset;
        const auto op = operation(record);
        if (op == 300 || op == 200) { break; }
        if (op == 501) { result.loss_movie = resource_name(record + 4); }
        if (op == 600) {
            // Glide uses eight-bit RGB. The DOS palette stores six bits per channel.
            result.fog = std::array<int, 3>{record[4] >> 2, record[8] >> 2, record[12] >> 2};
        }
    }
    return result;
}

unsigned game_options(const Archive& globals) {
    constexpr unsigned options_id = 2;
    for (const auto& resource : globals.resources()) {
        if (resource.id == options_id && resource.size == 4) {
            const auto bytes = globals.load(options_id);
            return bytes[0] | unsigned(bytes[1]) << 8 | unsigned(bytes[2]) << 16 | unsigned(bytes[3]) << 24;
        }
    }
    return 0;
}

std::filesystem::path game_data_directory(const std::filesystem::path& folder) {
    if (!std::filesystem::exists(folder / "GLOBAL.BD") &&
        std::filesystem::is_regular_file(folder / "GAMEDATA" / "GLOBAL.BD")) {
        return folder / "GAMEDATA";
    }
    return folder;
}

std::filesystem::path animation_directory(const std::filesystem::path& data) {
    const auto local = data / "ANIMS";
    if (std::filesystem::exists(local)) {
        return local;
    }
    // Only look outside the selected directory for the disc's GAMEDATA folder.
    auto path = std::filesystem::absolute(data).lexically_normal();
    if (path.filename().empty()) {
        path = path.parent_path();
    }
    std::error_code error;
    const auto parent = path.parent_path();
    if (std::filesystem::equivalent(path, parent / "GAMEDATA", error)) {
        return parent / "ANIMS";
    }
    return local;
}

void verify_music(const std::filesystem::path& folder, const std::filesystem::path& cue) {
    const auto globals = Archive::open(game_data_directory(folder) / "GLOBAL.BD");
    const auto sequence = globals.load(campaign_resource);
    const bool alternate = (game_options(globals) & alternate_cd_tracks) != 0;
    std::set<unsigned> tracks{2, 3, alternate ? 8u : 9u};
    for (std::size_t offset = 0; offset + record_size <= sequence.size(); offset += record_size) {
        const auto* record = sequence.data() + offset;
        const auto op = operation(record);
        if (op == UINT32_MAX) { break; }
        if (op != 400) { continue; }
        // Three 16-bit music choices per bank. The alternate bank uses track 1 for silence.
        constexpr unsigned bank_bytes = 6;
        const auto* bank = record + 4 + (alternate ? bank_bytes : 0);
        for (unsigned i = 0; i < bank_bytes; i += 2) {
            const unsigned track = bank[i] | (unsigned(bank[i + 1]) << 8);
            if (track != 0 && !(alternate && track == 1)) {
                tracks.insert(track);
            }
        }
    }
    CdAudio disc(cue);
    for (const auto track : tracks) {
        try {
            disc.play(track);
            disc.read_frame();
        } catch (const std::exception& error) {
            throw std::runtime_error("CD track " + std::to_string(track) + " - " + error.what());
        }
    }
}

CampaignFiles inspect_game(const std::filesystem::path& folder, Inspection mode) {
    const auto game = game_data_directory(folder);
    const auto animations = animation_directory(game);
    const auto globals = Archive::open(game / "GLOBAL.BD");
    auto result = campaign_files(globals.load(campaign_resource));
    if (has_publisher_movie(globals)) { result.movies.insert(result.movies.begin(), "IPLAY"); }
    for (const auto& movie : result.deferred_movies) {
        if (std::filesystem::is_regular_file(animations / (movie + ".SMK"))) {
            result.movies.push_back(movie);
        }
    }
    std::vector<std::uint8_t> identity;
    StateArchive archive(identity, StateMode::save);
    const auto check = [&](const std::string& name, bool fingerprint) {
        const std::filesystem::path relative(name);
        const auto path = relative.parent_path() == "ANIMS" ? animations / relative.filename() : game / relative;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error) || !std::filesystem::file_size(path, error) || error) {
            result.problems.push_back("Missing or empty " + name);
            return;
        }
        if (fingerprint) {
            auto hash = file_fingerprint(path);
            archive(hash);
        }
        if (mode != Inspection::verify) { return; }
        try {
            if (path.extension() == ".SLV") {
                const auto level = Archive::open(path);
                for (auto id : {100u, 102u, 103u}) {
                    if (level.load(id).size() != map_side * map_side) {
                        throw std::runtime_error("Unsupported terrain dimensions");
                    }
                }
                if (level.load(11003).size() < palette_bytes || level.load(12000).size() < 0x28100) {
                    throw std::runtime_error("Incomplete palette or terrain bank");
                }
            } else if (name == "SOUNDS.BD") {
                Archive::open(path);
            } else if (path.extension() == ".SMK") {
                std::ifstream movie(path, std::ios::binary);
                std::string magic(4, ' ');
                movie.read(magic.data(), 4);
                if (magic != "SMK2" && magic != "SMK4") {
                    throw std::runtime_error("Unexpected movie header");
                }
            }
        } catch (const std::exception& error) {
            result.problems.push_back(name + " - " + error.what());
        }
    };
    check("GLOBAL.BD", true);
    check("SOUNDS.BD", true);
    check("SWIV.CFG", false);
    check("DEMO.SLV", true);
    for (const auto& level : result.levels) {
        check(level + ".SLV", true);
    }
    for (const auto& movie : result.movies) {
        check("ANIMS/" + movie + ".SMK", false);
        if (mode == Inspection::verify && movie.size() == 7 && movie.compare(0, 6, "BR_TER") == 0 &&
            movie.back() >= '0' && movie.back() <= '6') {
            const auto script = animations / (movie + ".SCR");
            std::error_code error;
            if (!std::filesystem::is_regular_file(script, error) || !std::filesystem::file_size(script, error) || error) {
                result.missing_captions.push_back(movie + ".SCR");
            }
        }
    }
    std::ostringstream id;
    id << std::hex << std::setfill('0') << std::setw(16) << state_fingerprint(identity);
    result.id = id.str();
    return result;
}

std::filesystem::path CampaignFiles::save_directory(const std::filesystem::path& base) const {
    if (id.empty() || !problems.empty()) {
        throw std::runtime_error(problems.empty() ? "Unknown campaign identity" : problems.front());
    }
    return id == original_campaign ? base : base / "campaigns" / id;
}

std::string CampaignFiles::title() const {
    if (id == original_campaign) { return "Original"; }
    if (id == assault_campaign) { return "Assault (exp.)"; }
    return "Custom";
}

std::string CampaignFiles::report() const {
    std::ostringstream output;
    output << (id == original_campaign ? "Original DOS data" : id == assault_campaign ? "SWIV 3D Assault" : "Unverified data set") << "  " << id
           << "\nMissions " << levels.size() << '\n';
    for (const auto& name : levels) {
        output << name << ".SLV\n";
    }
    output << "Movies " << movies.size() << '\n';
    for (const auto& name : movies) {
        output << name << ".SMK\n";
    }
    for (const auto& name : missing_captions) {
        output << "Optional briefing captions missing or empty - ANIMS/" << name << '\n';
    }
    for (const auto& issue : problems) {
        output << issue << '\n';
    }
    return output.str();
}
}
