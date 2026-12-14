#pragma once

#include "swiv3d/mission.hpp"
#include <bitset>

namespace swiv3d::host {

class MapSurvey {
public:
    void observe(std::array<int, 2> tile);
    bool known(int x, int z) const;

private:
    static constexpr int side = 64;
    static constexpr int cell = map_side / side;
    std::bitset<side * side> seen_;
    int previous_cell_ = -1;
};

enum class StationView { discovered, all };

class TacticalMap {
public:
    TacticalMap(const MissionState& state, std::vector<std::uint8_t> heights,
                const std::vector<std::uint8_t>& textures, const MapSurvey& survey);
    void draw(MissionFrame& frame, int zoom, StationView stations) const;
    std::string progress() const { return progress_; }

private:
    enum class Symbol { player, objective, pickup, ground, helicopter };
    struct Marker {
        int x, z;
        Symbol kind;
        bool discovered = true;
    };
    int x_ = 0, z_ = 0, heading_ = 0;
    std::string progress_;
    std::vector<std::uint8_t> terrain_;
    std::vector<Marker> markers_;
};

}
