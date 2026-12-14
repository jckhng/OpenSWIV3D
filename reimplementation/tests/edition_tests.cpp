#include "../src/edition.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool valid) {
    if (!valid) { throw std::runtime_error("Campaign discovery test failed"); }
}
void rejects(const std::vector<std::uint8_t>& data) {
    try { swiv3d::detail::campaign_files(data); }
    catch (const std::runtime_error&) { return; }
    require(false);
}
}

int main() {
    using namespace swiv3d::detail;
    std::vector<std::uint8_t> sequence;
    const auto add = [&](unsigned op, const std::string& name) {
        const auto start = sequence.size();
        sequence.resize(start + 16);
        for (unsigned i = 0; i < 4; ++i) {
            sequence[start + i] = static_cast<std::uint8_t>(op >> (i * 8));
        }
        name.copy(reinterpret_cast<char*>(sequence.data() + start + 4), 12);
    };
    add(500, "MOVIE");
    for (int i = 0; i < 25; ++i) {
        add(200, "");
        add(300, "LEVEL" + std::to_string(i));
    }
    rejects(sequence);
    add(600, "");
    add(501, "ENDING");
    add(UINT32_MAX, "");
    auto campaign = campaign_files(sequence);
    require(campaign.levels.size() == 25 && campaign.levels.back() == "LEVEL24" && campaign.movies.back() == "MOVIE");
    require(campaign.deferred_movies == std::vector<std::string>{"ENDING"});
    campaign.id = "synthetic";
    require(campaign.save_directory("saves") == std::filesystem::path("saves") / "campaigns" / "synthetic");
    auto invalid = sequence;
    invalid[invalid.size() - 32 + 4] = '/';
    rejects(invalid);
    invalid = sequence;
    invalid[invalid.size() - 48 + 5] = 1;
    rejects(invalid);
    sequence[4] = '/';
    rejects(sequence);
    std::cout << "Campaign discovery and routing passed\n";
}
