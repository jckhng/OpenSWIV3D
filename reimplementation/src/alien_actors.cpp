#include "combat.hpp"
#include "combat_math.hpp"

#include <algorithm>

namespace swiv3d::detail {
namespace {
using namespace combat_math;
constexpr int scan_radius_squared = 6000000;
constexpr int exchange_radius_squared = 15000;
constexpr int speeder_model = 991, skimmer_model = 980, hover_model = 990;
constexpr int exchange_delay = 100;
constexpr int boss_part_model = 651;
constexpr int deploy_drones = 156, deploy_timer = 10000;
}

void Combat::alien_change(EntityState& actor) {
    auto& w = actor.words;
    if (w[23] == actor.slot) { return; }
    auto& station = entity(w[23]).words;
    const bool hover = station[26] == static_cast<int>(Behavior::hover_station);
    const bool reverse = w[20] >= 200;
    const int stage = w[20] - (reverse ? 200 : 100);
    w[14] = w[15] = 0;

    if (stage <= 1) {
        if (stage == 0) {
            std::array<int, 3> delta{station[7] - w[7], station[8] + 10000 - w[8], station[9] - w[9]};
            const auto full_delta = delta;
            std::int64_t distance = 0;
            for (auto& axis : delta) {
                axis = shift(axis, 2);
                distance += static_cast<std::int64_t>(axis) * axis;
            }
            // Only the forward Skimmer exchange normalizes the quarter-distance vector.
            const auto direction = normalize(hover || reverse ? full_delta : delta);
            const bool near = distance < (reverse ? 90000 : 180000);
            for (int i = 0; i < 3; ++i) { w[7 + i] += near ? delta[i] : direction[i]; }
            if (near) { ++w[20]; }
        }
        const int yaw = station[13] + (reverse ? 256 : 0);
        const bool aligned = steer_towards(actor, station[7] + sine(yaw) * 256,
                                          station[9] + cosine(yaw) * 256, 3);
        if (stage == 1 && aligned) {
            ++w[20];
            w[5] = reverse ? 30 : 15;
        }
        return;
    }

    constexpr int spin_ticks = 30;
    constexpr int lift_step = 500;
    constexpr int rotation_step = 17;
    if (stage == 3 || stage == 5) {
        const int sign = stage == 3 ? 1 : -1;
        w[8] += sign * lift_step;
        w[13] += sign * rotation_step;
    } else if (stage == 4) {
        for (int sign : {-1, 1}) {
            auto& spark = spawn(actor, 0xe1, 100, 11001, Behavior::fire_trail);
            const int angle = w[13] + 46 + sign * w[5] * 7;
            spark.words[7] += sine(angle) * 64;
            spark.words[9] += cosine(angle) * 64;
        }
        if (w[5] > 12 && w[5] < 18) { w[1] |= 0x20000; }
        if (w[5] == spin_ticks / 2) {
            w[19] = hover ? hover_model : reverse ? speeder_model : skimmer_model;
        }
    }
    if (w[5] != 0) { return; }
    ++w[20];
    if (stage == 7) {
        // The player can precede the pad after crossing a cell boundary.
        ++station[20];
        w[23] = actor.slot;
    } else if (stage < 6) {
        w[5] = stage == 5 ? 15 : spin_ticks;
    }
}

void Combat::alien_exchange(EntityState& actor) {
    auto& w = actor.words;
    auto& flight = state_.flight;
    if (w[5] > 0) { --w[5]; }
    const auto kind = static_cast<Behavior>(w[26]);
    if (kind == Behavior::alien_change) {
        alien_change(actor);
        return;
    }
    if (w[20] == 900) {
        if (w[5] == 0) { w[20] = 0; }
        return;
    }
    if (w[20] == 101 || w[20] == 201) {
        const auto next = w[20] == 101 ? CraftKind::skimmer : CraftKind::land_speeder;
        setup_vehicle(kind == Behavior::hover_station ? CraftKind::hover : next);
        auto& player = entity(state_.player).words;
        player[10] = sine(player[13]) * 16;
        player[11] = 200;
        player[12] = cosine(player[13]) * 16;
        player[20] = 0;
        w[20] = 900;
        w[5] = exchange_delay;
        return;
    }
    if (w[20] != 0 || !alien_ground(flight.craft) || flight.control != PlayerControl::normal) { return; }
    if ((w[6] & 31) == 0) { scan_player(actor, scan_radius_squared); }
    if (w[22] != state_.player) { return; }
    auto& player = entity(state_.player).words;
    const int dx = shift(w[7] - player[7], 8), dz = shift(w[9] - player[9], 8);
    if (dx * dx + dz * dz >= exchange_radius_squared || (player[1] & 0x21c) != 0x204) { return; }
    w[23] = state_.player;
    player[23] = actor.slot;
    player[1] = 0x40;
    player[10] = player[11] = player[12] = 0;
    player[26] = static_cast<int>(Behavior::alien_change);
    flight.control = PlayerControl::disabled;
    flight.weapon_hold = true;
    w[20] = player[20] = flight.craft == CraftKind::land_speeder ? 100 : 200;
}

void Combat::intro_pursuer(EntityState& actor) {
    auto& w = actor.words;
    auto& player = entity(state_.player).words;
    w[22] = state_.player;
    w[23] = actor.slot;
    const int frame = player[20];
    if (w[5] > 0) { --w[5]; }
    if (frame > 80 && frame < 200) { fire(actor); }

    const bool wingman = w[20] != 0;
    constexpr int breakaway = 250;
    if (wingman ? frame > breakaway : frame < breakaway) { player[22] = actor.slot; }
    w[10] = player[10];
    w[12] = player[12];
    w[7] = player[7] - 100000;
    if (wingman) {
        const int offset = (frame - breakaway) * (frame < breakaway ? 256 : -2048);
        w[7] += offset;
        w[9] = player[9] - 40000 + offset;
    } else {
        w[9] = player[9] - 80000 - frame * 512;
    }
    balance_height(actor, wingman ? 180 : 70);
    if (w[2] <= 0 || w[1] == 0) {
        w[26] = static_cast<int>(Behavior::dead_aircraft);
        w[6] = 0;
        w[1] |= 0x4020;
        effect(actor, Behavior::smoker, 55);
        effect(actor, Behavior::aircraft_explosion, 13);
    }
}

void Combat::alien_intro(EntityState& actor) {
    auto& w = actor.words;
    auto& weapon = state_.weapons;
    const int frame = w[20]++;
    if (frame == 160) {
        weapon.ammunition.fill(0);
        weapon.ammunition[11] = 1;
        select_weapon(1);
    }
    if (frame == 240) { release_weapon(); }
    if (frame < 170) {
        w[14] = -std::min(30, frame);
    } else if (frame < 320) {
        if (frame >= 234 && frame < 256) {
            w[14] = 30;
        } else {
            const int angle = (frame - (frame < 234 ? 170 : 192)) * 4;
            w[13] += 4;
            w[15] = shift(-sine(angle) * 30, 8);
            w[14] = shift(-cosine(angle) * 30, 8);
        }
    } else if (frame < 530) {
        w[14] = -30;
    } else if (frame < 560) {
        w[14] = frame - 560;
        w[13] += (frame - 530) / 8;
    } else if (frame < 570) {
        w[10] = w[12] = 0;
        w[14] = 0;
        w[13] += 7;
    }
    if (frame > 170 && frame < 585 && frame % 4 == 0) { smoke(actor); }
    if (frame >= 560 && frame <= 569 && (frame - 560) % 3 == 0) { effect(actor, Behavior::bang, 39); }
    if (frame == 585) {
        effect(actor, Behavior::explosion, 27);
        debris(actor);
        stop_engine();
        w[6] = 0;
        w[1] = 0x40;
        w[19] = 0;
        w[10] = w[11] = w[12] = 0;
        w[14] = w[15] = 0;
        w[20] = 971;
    }
    if (frame != 1000) { return; }
    w[20] = 1;
    w[24] = 0;
    weapon.primary_level = 13;
    // The aircraft engine stopped at the crash. The parked vehicle starts a new camera shot.
    setup_vehicle(CraftKind::land_speeder, VehicleSetup::initial);
    state_.camera_jump = true;
}

void Combat::alien_attack(EntityState& actor) {
    auto& w = actor.words;
    const auto kind = static_cast<Behavior>(w[26]);
    if (kind == Behavior::alien_projectile) {
        if (w[1] == -1) { return; }
        if (w[2] <= 0 || w[8] <= height_(w[7], w[9])) {
            w[1] = 0;
            effect(actor, Behavior::explosion, 27);
            return;
        }
        if (w[20] == 0) {
            w[10] = sine(w[13]) * 32;
            w[11] = 0;
            w[12] = cosine(w[13]) * 32;
            if (--w[5] == 0) {
                w[20] = 1;
                w[5] = 18;
            }
        } else if (w[20] == 1) {
            const auto& target = entity(w[22]).words;
            const auto aim = normalize({{shift(target[7] - w[7], 6), shift(target[8] - w[8], 6),
                                         shift(target[9] - w[9], 6)}});
            for (int i = 0; i < 3; ++i) { w[10 + i] = aim[i] * 32; }
            if (--w[5] == 0) { w[20] = 2; }
        }
        return;
    }

    const auto& parent = entity(w[23]).words;
    const bool glow = kind == Behavior::alien_glow;
    const auto expected = glow ? Behavior::alien_charge : Behavior::alien_base;
    if (parent[1] == 0 || parent[26] != static_cast<int>(expected)) {
        w[1] = 0;
        return;
    }
    if (glow) {
        const int angle = ++w[20] * 8 + w[3] * 128;
        w[7] = parent[7] + sine(angle) * 15;
        w[8] = parent[8];
        w[9] = parent[9] + cosine(angle) * 15;
        return;
    }
    if (w[20] == 0) {
        for (int i = 0; i < 4; ++i) { spawn(actor, 0x40, 60, 10005, Behavior::alien_glow).words[3] = i; }
    }
    w[7] = parent[7];
    w[8] = parent[8] - sine(++w[20] * 4) * 80;
    w[9] = parent[9];
    if (w[20] != 32) { return; }
    w[1] = 0;
    for (int i = 0; i < 8; ++i) {
        auto& shot = spawn(actor, 0x3b, 100, 10000, Behavior::alien_projectile);
        shot.words[13] = w[13] + i * 64;
        shot.words[5] = 20;
        fired(shot);
    }
}

void Combat::alien_drone(EntityState& actor) {
    auto& w = actor.words;
    auto& base = entity(w[23]);
    auto& parent = base.words;
    if (parent[26] != static_cast<int>(Behavior::alien_base) || parent[1] == 0) {
        if (w[16] >= 0) { ++nodes_.at(w[16])[static_cast<std::size_t>(NodeKind::air)]; }
        w[1] = 0;
        return;
    }

    constexpr int fold_ticks = 32;
    constexpr int launch_delay = 160, launch_interval = 30;
    constexpr int patrol_ticks = 300;
    constexpr int speed = 120;
    w[10] = w[12] = 0;
    if (w[5] > 0) { --w[5]; }

    const int yaw = parent[13] + w[3] * 128;
    const int x = parent[7] + sine(yaw) * 128;
    const int z = parent[9] + cosine(yaw) * 128;
    const bool fold_step = w[5] == 15 || w[5] == 12 || w[5] == 9 || w[5] == 6;
    if (w[20] == 0 || w[20] == 1 || w[20] == 7) {
        w[7] = x;
        w[8] = parent[8];
        w[9] = z;
        w[13] = yaw;
        w[14] = -128;
        if (w[20] == 0) {
            if (w[16] < 0) { nearest_node(actor, NodeKind::air); }
            if (parent[20] == deploy_drones) { w[20] = 1; }
        } else if (w[20] == 1) {
            if (parent[5] < deploy_timer - launch_delay + w[3] * launch_interval) {
                w[20] = 2;
                w[5] = fold_ticks;
            }
        } else {
            if (fold_step) { ++w[19]; }
            if (w[5] == 0) {
                ++parent[20];
                w[20] = 0;
            }
        }
        return;
    }

    if (w[20] == 2 || w[20] == 3) {
        balance_height(actor, 80);
        w[14] += 4;
        if (w[20] == 2 && fold_step) { --w[19]; }
        if (w[5] == 0) {
            ++w[20];
            if (w[20] == 4) { w[5] = patrol_ticks; }
        }
        return;
    }

    const bool attacking = w[20] == 4;
    if (attacking) { scan_player(actor, scan_radius_squared); }
    else { w[22] = base.slot; }
    face(actor, 4);
    if (w[20] == 6) {
        const std::array<int, 3> delta{shift(x, 2) - shift(w[7], 2),
                                       shift(parent[8], 2) - shift(w[8], 2),
                                       shift(z, 2) - shift(w[9], 2)};
        const auto direction = normalize(delta);
        std::uint32_t distance = 0;
        for (int i = 0; i < 3; ++i) {
            w[7 + i] += shift(direction[i] * speed, 6);
            distance += static_cast<std::uint32_t>(delta[i]) * static_cast<std::uint32_t>(delta[i]);
        }
        state_.node_range = static_cast<std::int32_t>(distance);
        if (state_.node_range < 1800) {
            w[20] = 7;
            w[5] = fold_ticks;
        }
        return;
    }

    const auto& node = nodes_.at(w[16]);
    const int dx = node[4] - shift(w[7], 8), dz = node[5] - shift(w[9], 8);
    state_.node_range = dx * dx + dz * dz;
    const auto direction = normalize({{dx, 0, dz}});
    w[10] = shift(direction[0] * speed, attacking ? 4 : 3);
    w[12] = shift(direction[2] * speed, attacking ? 4 : 3);
    balance_height(actor, 80);
    if (attacking) {
        w[14] = 0;
        if (state_.node_range < 2000) { change_node(actor, NodeKind::air); }
        if ((w[5] & 31) == 0) {
            auto& shot = spawn(actor, 0x3b, 100, 10000, Behavior::alien_projectile);
            shot.words[5] = 10;
            fired(shot);
        }
        if (w[5] == 0) { w[20] = 5; }
    } else if (state_.node_range < 2400) {
        // Route to this drone's mount, then close the last distance in three dimensions.
        auto mount = base;
        mount.words[7] = x;
        mount.words[9] = z;
        const int previous = w[16];
        change_node(actor, NodeKind::air, &mount);
        if (w[16] == previous) { w[20] = 6; }
    }
}

void Combat::alien_actor(EntityState& actor) {
    auto& w = actor.words;
    const auto kind = static_cast<Behavior>(w[26]);
    if (kind == Behavior::alien_drone) {
        alien_drone(actor);
        return;
    }
    // Hold the core and drone nodes until the replacement guns have selected theirs.
    if (w[5] > 0) { --w[5]; }
    if (w[16] < 0) { nearest_node(actor, NodeKind::air); }
    // Score attribution follows the target acquired on the lethal update.
    scan_player(actor, scan_radius_squared);
    if (w[2] <= 0) {
        if (kind == Behavior::alien_base) {
            // Register the three replacement objectives before retiring the core.
            for (int angle : {0, 170, 341}) {
                auto& part = spawn(actor, 0x3001, 600, boss_part_model, Behavior::alien_gun);
                auto& p = part.words;
                p[13] += angle;
                p[7] += sine(p[13]) * 128;
                p[9] += cosine(p[13]) * 128;
                p[5] = 0;
                nearest_node(part, NodeKind::air);
                state_.objective_targets.push_back({part.slot, 0});
                ++state_.objectives;
            }
            entity(w[23]).words[1] = 0;
        } else {
            debris(actor);
            award(actor, 10000);
        }
        if (w[16] >= 0) { ++nodes_.at(w[16])[static_cast<std::size_t>(NodeKind::air)]; }
        destroy(actor);
        return;
    }
    const bool pursuing = w[22] != actor.slot;
    const bool core = kind == Behavior::alien_base;
    const bool returning = core && w[20] == 105;
    if (core) {
        constexpr int lift_ticks = 40;
        w[10] = w[12] = 0;
        switch (w[20]) {
        case 0:
            w[20] = 100;
            return;
        case 100:
            w[5] = lift_ticks;
            w[20] = 101;
            return;
        case 101:
            balance_height(actor, 20 + 2 * (lift_ticks - w[5]));
            if (w[5] == 0) { w[20] = 102; }
            return;
        case 102:
            balance_height(actor, 100);
            w[5] = 60;
            w[20] = 103;
            return;
        case 103:
            balance_height(actor, 100);
            if (w[5] == 0) {
                w[20] = 104;
                w[5] = 300;
            }
            return;
        case 104:
            if (w[5] == 0) { w[20] = 105; }
            break;
        case 105:
            w[22] = w[23];
            break;
        case 150:
            w[5] = lift_ticks;
            w[20] = 151;
            return;
        case 151:
            balance_height(actor, 20 + 2 * w[5]);
            if (w[5] == 0) { w[20] = 152; }
            return;
        case 152:
            w[1] &= ~0x40000;
            w[20] = deploy_drones;
            w[5] = deploy_timer;
            return;
        case deploy_drones:
        case deploy_drones + 1:
        case deploy_drones + 2:
        case deploy_drones + 3:
            if (w[20] != deploy_drones) { w[1] |= 0x40000; }
            balance_height(actor, 20);
            return;
        case deploy_drones + 4:
            w[20] = 100;
            return;
        default:
            return;
        }
    } else {
        face(actor, 4);
    }
    const auto& node = nodes_.at(w[16]);
    const int dx = node[4] - shift(w[7], 8), dz = node[5] - shift(w[9], 8);
    state_.node_range = dx * dx + dz * dz;
    const auto direction = normalize({{dx, 0, dz}});
    constexpr int speed = 8;
    w[10] = direction[0] * speed;
    w[11] = 0;
    w[12] = direction[2] * speed;
    balance_height(actor, core ? 100 : pursuing ? 50 + shift(sine(w[6] * 16), 3) : 80);
    const bool volley = w[5] == 290 || w[5] == 200 || w[5] == 110 || w[5] == 10;
    if (core && volley) {
        auto& charge = spawn(actor, 0x40, 60, 10001, Behavior::alien_charge);
        charge.words[22] = state_.player;
    } else if (!core && pursuing) {
        w[21] = 121;
        fire(actor);
    }
    if (state_.node_range < 2000) { change_node(actor, NodeKind::air); }
    if (returning) {
        const auto& anchor = entity(w[23]).words;
        const int x = shift(anchor[7], 8) - shift(w[7], 8);
        const int z = shift(anchor[9], 8) - shift(w[9], 8);
        state_.node_range = x * x + z * z;
        if (state_.node_range < 1500) { w[20] = 150; }
    }
}

}
