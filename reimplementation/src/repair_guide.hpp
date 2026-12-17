#pragma once

#include "swiv3d/mission.hpp"
#include <optional>
#include <utility>
#include <vector>

namespace swiv3d::detail {

struct RepairGuide {
    int target, dx, dz, tiles;
    bool critical;
};

// Presentation cache only. Neither routes nor guidance participate in saves or AI.
class RepairNavigator {
public:
    std::optional<RepairGuide> locate(const MissionState& state, const EntityState& player,
                                      const std::uint8_t* heights, const std::uint8_t* textures);

private:
    void route(int start, const std::uint8_t* heights, const std::uint8_t* textures);
    std::vector<std::pair<int, int>> goals_;
    std::vector<int> path_, queue_, parent_;
    int origin_ = -1;
    bool avoid_water_ = false;
};
}
