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
constexpr int exchange_duration = 120;
constexpr int boss_part_model = 651;
}

void Combat::alien_exchange(EntityState& actor) {
    auto& w = actor.words;
    auto& flight = state_.flight;
    if (w[5] > 0) { --w[5]; }
    const auto kind = static_cast<Behavior>(w[26]);
    if (kind == Behavior::alien_change) {
        if (w[23] == actor.slot) { return; }
        auto& station = entity(w[23]).words;
        const bool hover = station[26] == static_cast<int>(Behavior::hover_station);
        const bool to_skimmer = station[20] == 100;
        const int elapsed = exchange_duration - w[5];
        w[7] += shift(station[7] - w[7], 4);
        w[9] += shift(station[9] - w[9], 4);
        w[8] += shift(station[8] + 9500 - w[8], 4);
        w[14] = w[15] = 0;
        if (w[5] == exchange_duration / 2) {
            w[19] = hover ? hover_model : to_skimmer ? skimmer_model : speeder_model;
        }
        if (elapsed >= 45 && elapsed < 75 && elapsed % 3 == 0) { smoke(actor); }
        if (w[5] == 0) {
            // Relinking can put the player ahead of the pad next tick. Signal only once.
            station[20] = w[20] + 1;
            w[23] = actor.slot;
        }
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
    player[5] = exchange_duration;
    flight.control = PlayerControl::disabled;
    flight.weapon_hold = true;
    w[20] = player[20] = flight.craft == CraftKind::land_speeder ? 100 : 200;
}

void Combat::alien_intro(EntityState& actor) {
    auto& w = actor.words;
    const int frame = w[20]++;
    if (frame < 400) {
        for (int i = 7; i <= 9; ++i) { w[i] -= w[i + 3]; }
        move_aircraft(actor, 80, height_);
        --w[6];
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
        } else { w[14] = -30; }
    } else if (frame < 570) {
        w[13] += 4;
        if (frame >= 530 && frame < 560) {
            w[14] = frame - 560;
            w[13] += (frame - 530) / 8;
        }
        if (frame >= 560) {
            w[10] = w[12] = 0;
            w[14] = 0;
            w[13] += 7;
        }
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
    auto& parked = entity(w[24]).words;
    w[7] = parked[7]; w[8] = parked[8]; w[9] = parked[9];
    w[13] = parked[13];
    parked[1] = 0;
    w[20] = 0;
    w[24] = 0;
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

void Combat::alien_actor(EntityState& actor) {
    auto& w = actor.words;
    const auto kind = static_cast<Behavior>(w[26]);
    if (kind == Behavior::alien_drone) {
        const auto& parent = entity(w[23]).words;
        if (parent[26] != static_cast<int>(Behavior::alien_base) || parent[2] <= 0 || parent[1] == 0) {
            w[1] = 0;
            return;
        }
        w[13] = parent[13] + w[3] * 128;
        w[7] = parent[7] + sine(w[13]) * 128;
        w[8] = parent[8];
        w[14] = -128;
        w[9] = parent[9] + cosine(w[13]) * 128;
        return;
    }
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
    if (w[5] > 0) { --w[5]; }
    if (w[16] < 0) { nearest_node(actor, NodeKind::air); }
    scan_player(actor, scan_radius_squared);
    const bool pursuing = w[22] != actor.slot;
    const bool core = kind == Behavior::alien_base;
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
        }
    }
    face(actor, 4);
    const auto& node = nodes_.at(w[16]);
    const int dx = node[4] - shift(w[7], 8), dz = node[5] - shift(w[9], 8);
    state_.node_range = dx * dx + dz * dz;
    const auto direction = normalize({{dx, 0, dz}});
    constexpr int speed = 8;
    w[10] = direction[0] * speed;
    w[12] = direction[2] * speed;
    balance_height(actor, core ? 100 : pursuing ? 50 + shift(sine(w[6] * 16), 3) : 80);
    const bool volley = w[5] == 290 || w[5] == 200 || w[5] == 110 || w[5] == 10;
    if (core && w[5] == 0) { w[5] = 300; }
    if (core && volley) {
        auto& charge = spawn(actor, 0x40, 60, 10001, Behavior::alien_charge);
        charge.words[22] = state_.player;
    } else if (!core && pursuing) {
        w[21] = 121;
        fire(actor);
    }
    if (state_.node_range < 2000) { change_node(actor, NodeKind::air); }
}

}
