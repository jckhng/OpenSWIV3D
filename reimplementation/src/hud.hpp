#pragma once

#include "swiv3d/mission.hpp"

namespace swiv3d::detail {

struct RepairGuide;
enum class MapMarkers { normal, debug };
int hud_objective_heading(const MissionState& state);
void draw_debug_coordinates(MissionFrame& frame, const Archive& globals, const MissionState& state,
                            const std::vector<std::uint8_t>& alpha, int counter,
                            PresentationOptions options = {});

void draw_initial_hud(MissionFrame& frame, const Archive& globals, const FrontendState& request,
                      const MissionState& state, const std::vector<std::uint8_t>& map,
                      const std::vector<std::uint8_t>& alpha, const std::vector<std::uint8_t>& palette,
                      MapMarkers markers = MapMarkers::normal, PresentationOptions options = {}, int ground_aim = 0,
                      const RepairGuide* guide = nullptr);
}
