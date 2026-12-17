#include "combat.hpp"
#include "combat_math.hpp"

#include <climits>

namespace swiv3d::detail {
namespace {
using namespace combat_math;
constexpr int fixed = 256, turn = 512;
constexpr int start_speed = 512, stop_speed = 320, fast_speed = 3200;
constexpr int slow_return = 32, fast_return = 67;
constexpr int forward_arc = 72, stick_arc = 44;
constexpr int acquire_range = 800, retain_range = 860;
constexpr int terrain_step = 32;
constexpr int direction_weight = 12, retention_bonus = 160;

int angle(int x, int z) {
    return static_cast<int>(std::round(std::atan2(x, z) * turn / (2 * pi)));
}

int signed_angle(int value) {
    return ((value + turn / 2) & (turn - 1)) - turn / 2;
}

int displacement(int to, int from) {
    constexpr int world = map_side * 64 * fixed;
    return (((to - from + world / 2) & (world - 1)) - world / 2) / fixed;
}

void update_orbit(CameraOrbit& view, const EntityState& player, int right, TurretInput input) {
    if (input.reset) {
        view = {};
        return;
    }

    if (right || input.forward) {
        view.pan(right, input.forward);
        return;
    }
    if (!view.yaw && !view.pitch) { return; }

    // Only horizontal motion matters. Ignore suspension travel and idle drift.
    const int speed = static_cast<int>(std::min<double>(fast_speed, std::hypot(player.words[10], player.words[12])));
    if (speed < (view.wait ? stop_speed : start_speed)) {
        view = {view.offset(view.yaw), view.offset(view.pitch)};
        return;
    }
    if (view.wait < CameraOrbit::delay) {
        ++view.wait;
        return;
    }
    const int travel = std::max(0, speed - start_speed);
    view.progress += slow_return + travel * (fast_return - slow_return) / (fast_speed - start_speed);
    if (view.progress >= CameraOrbit::complete) { view = {}; }
}

bool targetable(const EntityState& actor) {
    const auto& w = actor.words;
    constexpr int enemy = 0x1000, objective = 0x2000, excluded = 0x404c;
    if (w[2] <= 0 || !w[1] || (w[1] & excluded)) { return false; }
    switch (static_cast<Behavior>(w[26])) {
    case Behavior::tank_factory:
    case Behavior::plane_factory:
    case Behavior::strafe_factory:
    case Behavior::burst_factory:
    case Behavior::intruder_factory: return true;
    case Behavior::pose: return (w[1] & objective) != 0;
    default: return (w[1] & enemy) != 0;
    }
}
}

void Combat::update_ground_view(const EntityState& player, TurretInput input, GroundControls ground, int chase_yaw) {
    auto& steering = state_.steering;
    auto& view = state_.orbit;
    const auto& axes = state_.flight.axes;
    const int x = axes[0], y = axes[1];
    const bool reverse = y < 0 && -y >= std::abs(x);
    const int previous_look = steering.aligning ? signed_angle(steering.heading - chase_yaw)
                                               : view.offset(view.yaw) / CameraOrbit::scale;
    const bool aligned = steering.aligning && std::abs(previous_look) <= 1 &&
                         std::abs(signed_angle(steering.heading - player.words[13])) <= 1;
    const bool was_aligning = steering.aligning;
    if (ground != GroundControls::camera || (!x && !y) || reverse) {
        steering = {};
    } else {
        // Anchor to the last committed view. A held stick must not follow its own camera return.
        constexpr int change_threshold = 12;
        const int stick = angle(x, y);
        if (steering.heading < 0 || std::abs(signed_angle(stick - steering.stick)) >= change_threshold) {
            const int facing = input.reset ? player.words[13] : chase_yaw + previous_look;
            // With forward held, let the chassis catch up beneath the chosen view.
            steering = {(facing + stick) & (turn - 1), stick, stick == 0 && previous_look != 0};
        }
    }
    if (axes[2] || input.reset || aligned) { steering.aligning = false; }
    if (was_aligning && !steering.aligning) {
        view = {aligned ? 0 : previous_look * CameraOrbit::scale, view.offset(view.pitch)};
    }
    if (steering.aligning) { view.yaw = 0; }
    update_orbit(view, player, axes[2], input);
}

Combat::PrimaryAim Combat::assisted_aim(const EntityState& player, TurretInput input, int right, int direction, bool firing) {
    auto& lock = state_.arcade.turret;
    const auto& p = player.words;
    const auto& view = state_.orbit;
    if (!state_.camera_flight) {
        direction = state_.steering.aligning ? signed_angle(state_.steering.heading - p[13])
                                             : view.offset(view.yaw) / CameraOrbit::scale;
    }
    const bool panning = !input.reset && right != 0;
    if (input.reset || (!firing && (panning || lock.remaining <= 1))) { lock = {}; }
    if (!firing && lock.target == no_entity) { return {}; }

    int best = INT_MAX;
    int selected = no_entity;
    PrimaryAim aim{direction, state_.camera_flight ? state_.gun_pitch : 0};
    const auto consider = [&](const EntityState& actor) {
        if (!targetable(actor)) { return; }
        const auto& w = actor.words;
        const int dx = displacement(w[7], p[7]), dz = displacement(w[9], p[9]);
        const int dy = (w[8] - p[8]) / fixed;
        const bool current = actor.slot == lock.target;
        const int range = current ? retain_range : acquire_range;
        if (std::abs(dy) > range || dx * dx + dz * dz + dy * dy > range * range) { return; }
        const int distance = static_cast<int>(std::sqrt(dx * dx + dz * dz));
        if (!distance) { return; }
        const int bearing = signed_angle(angle(dx, dz) - p[13]);
        const int error = std::abs(signed_angle(bearing - direction));
        const int arc = state_.camera_flight || direction || panning ? stick_arc : forward_arc;
        if ((state_.camera_flight || panning || !current) && error > arc) { return; }

        // Favour the intended direction. Small stick movements should not swap nearby targets.
        const int score = error * direction_weight + distance - (current ? retention_bonus : 0);
        if (score >= best) { return; }
        const int steps = (distance + terrain_step - 1) / terrain_step;
        for (int i = 1; i < steps; ++i) {
            if (height_(p[7] + dx * fixed * i / steps, p[9] + dz * fixed * i / steps) >=
                p[8] + dy * fixed * i / steps) { return; }
        }
        selected = actor.slot;
        aim = {bearing, angle(dy, distance)};
        best = score;
    };

    // Only deliberate panning changes a valid lock. Camera return never pulls it forward.
    if (!panning && lock.target != no_entity) { consider(entity(lock.target)); }
    if (selected == no_entity && firing) {
        for (const auto& actor : state_.entities) { consider(actor); }
    }
    lock.target = selected;
    lock.bearing = state_.camera_flight ? signed_angle(aim.yaw - direction) : aim.yaw;
    if (selected == no_entity) { lock.remaining = 0; }
    else if (firing) { lock.remaining = TurretState::grace_ticks; }
    else { --lock.remaining; }
    return aim;
}
}
