#pragma once

#include "swiv3d/mission.hpp"

#include <functional>
#include <optional>

namespace swiv3d::detail {

inline bool alien_ground(CraftKind craft) {
    return craft == CraftKind::land_speeder || craft == CraftKind::skimmer;
}

inline bool ground_vehicle(CraftKind craft) {
    return craft == CraftKind::buggy || craft == CraftKind::ski || alien_ground(craft);
}

inline bool ground_camera(CraftKind craft, CameraScope scope) {
    return scope == CameraScope::all ? ground_vehicle(craft) : craft == CraftKind::buggy;
}

inline bool flight_camera(CraftKind craft, TurretInput input) {
    return input.helicopter == HelicopterControls::camera &&
           (craft == CraftKind::helicopter || (craft == CraftKind::hover && input.scope == CameraScope::all));
}

// One-based turn, pitch and strafe assignments. Zero keeps that role digital.
inline std::array<unsigned, 3> motion_axes(const FlightState& flight, StickLayout layout) {
    if (layout == StickLayout::twin) {
        return {flight.axes[2] ? 3u : 0u, flight.axes[1] ? 2u : 0u, flight.axes[0] ? 1u : 0u};
    }
    if (flight.controller == ControllerKind::keyboard) {
        return {};
    }
    return {flight.axis_bindings[0], flight.axis_bindings[1], flight.axis_bindings[2]};
}

// A full horizontal stick deflection (128) is a quarter turn in the game's 512-unit circle.
inline int ground_aim(const FlightState& flight, GroundControls ground) {
    const bool driving = ground_vehicle(flight.craft);
    return driving && flight.control == PlayerControl::normal && ground == GroundControls::aim
               ? flight.axes[2] : 0;
}

void advance_helicopter(EntityState& player, FlightState& flight, const KeyboardState& keys,
                        const std::function<std::int32_t(std::int32_t, std::int32_t)>& height);
void move_helicopter(EntityState& player, FlightState& flight,
                     const std::function<std::int32_t(std::int32_t, std::int32_t)>& height);
void move_aircraft(EntityState& actor, int clearance,
                   const std::function<std::int32_t(std::int32_t, std::int32_t)>& height);
int helicopter_view(MissionState& state, int heading, const KeyboardState& keys, TurretInput input);
void control_helicopter(EntityState& player, FlightState& flight, const KeyboardState& keys,
                        const EntityState& target, StickLayout layout = StickLayout::pilot,
                        std::optional<int> camera_yaw = std::nullopt);
void search_flight_target(MissionState& state);

}
