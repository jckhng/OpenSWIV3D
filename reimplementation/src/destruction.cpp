#include "combat_effects.hpp"
#include "combat_math.hpp"
#include "combat_lighting.hpp"

#include <algorithm>
#include <cstdlib>

namespace swiv3d::detail {
namespace {
constexpr int unit = 256, world = 32768, mask = world * unit - 1;
constexpr int tile = 64, side = world / tile;
constexpr int smoke_interval = 26, smoke_lifetime = 104, smoke_end = 10 * mission_tick_rate;
constexpr int impact_range = 1000, flame_interval = 12, flame_life = 23;
constexpr int final_burst = 29;
constexpr int burn_time(int scale) { return (scale * 3 + 1) * mission_tick_rate; }
constexpr int settled_age = smoke_end + smoke_lifetime;
constexpr std::array<int, 2> secondary_ticks{6, 15};

int distance_to(int a, int b) {
    const int difference = std::abs((a & mask) - (b & mask)) / unit;
    return std::min(difference, world - difference);
}
}

void CombatEffects::destroy(std::array<std::int32_t, 3> position, int scale) {
    if (sites_.size() == maximum_destruction_sites) {
        sites_.erase(sites_.begin());
    }
    auto& site = sites_.emplace_back();
    position[0] &= mask;
    position[2] &= mask;
    site.position = position;
    site.scale = std::clamp(scale, 1, 3);
    // Derive the scatter from the location without advancing either random stream.
    int angle = (position[0] / unit * 31 + position[2] / unit * 17) & 511;
    for (auto& piece : site.debris) {
        piece.kind = ParticleKind::debris;
        piece.radius = 4 + site.scale + angle % 5;
        piece.position = position;
        piece.position[1] += (6 + angle % 12) * unit;
        piece.previous = piece.position;
        piece.angle = piece.previous_angle = angle;
        piece.spin = 9 + angle % 19;
        const int scatter = (angle * 73 + piece.radius * 37) & 255;
        const int speed = 160 + scatter * (site.scale + 1);
        piece.velocity = {combat_math::cosine(angle) * speed / unit, 420 + scatter * 5,
                          combat_math::sine(angle) * speed / unit};
        angle = (angle + 66 + scatter % 39) & 511;
    }
    rebuild_scorch();
}

void CombatEffects::rebuild_scorch() {
    if (sites_.empty()) {
        scorch_.clear();
        return;
    }
    // Cache vertex attenuation so terrain projection never has to search for nearby sites.
    scorch_.assign(side * side, 0);
    for (const auto& site : sites_) {
        const int cx = site.position[0] / unit, cz = site.position[2] / unit;
        const int radius = 72 + 24 * site.scale;
        for (int z = cz / tile - 2; z <= cz / tile + 3; ++z) {
            for (int x = cx / tile - 2; x <= cx / tile + 3; ++x) {
                const int dx = x * tile - cx, dz = z * tile - cz;
                // An uneven dark bowl and a lighter rim, entirely in the terrain shade field.
                const int distance = (dx * dx + dz * dz) * 256 / (radius * radius);
                const int rim = std::max(0, 58 - std::abs(distance - 128));
                const int shade = 192 - distance - rim + ((dx * 13 + dz * 7) & 15);
                auto& value = scorch_[(z & (side - 1)) * side + (x & (side - 1))];
                if (shade > value) {
                    value = static_cast<std::uint8_t>(shade);
                }
            }
        }
    }
}

void CombatEffects::advance_sites(const Height& height) {
    for (auto& site : sites_) {
        if (site.age == settled_age) {
            continue;
        }
        ++site.age;
        for (auto& p : site.debris) {
            if (p.spin == 0) {
                continue;
            }
            p.previous = p.position;
            p.previous_angle = p.angle;
            p.angle = (p.angle + p.spin) & 511;
            p.position[0] = (p.position[0] + p.velocity[0]) & mask;
            p.position[2] = (p.position[2] + p.velocity[2]) & mask;
            p.position[1] += p.velocity[1];
            p.velocity[1] -= 40;
            const int floor = height(p.position[0], p.position[2]) + static_cast<int>(p.radius) * unit / 3;
            if (p.position[1] > floor && site.age < settled_age) {
                continue;
            }
            p.position[1] = floor;
            if (p.bounced || site.age == settled_age) {
                p.velocity = {};
                p.spin = 0;
                p.angle = (p.angle & 31) - 16;
                p.previous_angle = p.angle;
                p.previous = p.position;
                continue;
            }
            p.bounced = true;
            p.velocity[0] /= 2;
            p.velocity[2] /= 2;
            p.velocity[1] = std::abs(p.velocity[1]) / 3;
        }
    }
}

void CombatEffects::append_destruction(std::vector<VisualParticle>& output) const {
    for (const auto& site : sites_) {
        output.insert(output.end(), site.debris.begin(), site.debris.end());
        if (site.age >= settled_age) {
            continue;
        }
        const auto puff = [&](ParticleKind kind, int age, int lifetime, int radius, int offset) {
            VisualParticle p;
            p.kind = kind;
            p.age = age;
            p.lifetime = lifetime;
            p.radius = radius;
            p.position = site.position;
            p.position[0] = (p.position[0] + offset * unit + age * 92) & mask;
            p.position[1] += (8 + age) * unit;
            p.position[2] = (p.position[2] - offset * unit / 2 + age * 32) & mask;
            p.previous = p.position;
            if (age > 0) {
                p.previous[0] = (p.previous[0] - 92) & mask;
                p.previous[1] -= unit;
                p.previous[2] = (p.previous[2] - 32) & mask;
            }
            output.push_back(p);
        };
        for (int tick : secondary_ticks) {
            const int age = site.age - tick;
            if (age >= 0 && age < 18) {
                const int offset = tick == secondary_ticks.front() ? -14 : 13;
                puff(ParticleKind::fire, age, 18, 10 + site.scale * 5, offset * site.scale);
            }
        }
        if (site.scale == 3 && site.age >= final_burst && site.age < final_burst + flame_life) {
            puff(ParticleKind::fire, site.age - final_burst, flame_life, 19, 7);
        }
        // Stagger overlapping flame sprites. A settled wreck never consumes simulation particles.
        const int burning = burn_time(site.scale);
        for (int age = site.age % flame_interval; age < flame_life && age <= site.age; age += flame_interval) {
            const int start = site.age - age;
            if (start >= burning) { break; }
            const int offset = ((start / flame_interval * 17) % 23 - 11) * site.scale;
            const int radius = 3 + site.scale * 3 * (burning - start) / burning;
            puff(ParticleKind::fire, age, flame_life, radius, offset);
        }
        for (int age = site.age % smoke_interval; age < smoke_lifetime && age <= site.age;
             age += smoke_interval) {
            const int start = site.age - age;
            if (start < burning) {
                puff(ParticleKind::smoke, age, smoke_lifetime, 6 + site.scale * 3,
                     (start / smoke_interval % 3 - 1) * 7);
            }
        }
    }
}

int CombatEffects::impact(int x, int z) const {
    constexpr int range = impact_range;
    int strongest = 0;
    for (const auto& site : sites_) {
        if (site.age != 0 && site.age != secondary_ticks[0] && site.age != secondary_ticks[1] &&
            !(site.scale == 3 && site.age == final_burst)) {
            continue;
        }
        const int dx = distance_to(x, site.position[0]), dz = distance_to(z, site.position[2]);
        const int distance = std::max(dx, dz) + std::min(dx, dz) / 2;
        const int strength = (40 + site.scale * 20) * (range - distance) / range;
        strongest = std::max(strongest, site.age == 0 ? strength : strength / 2);
    }
    return strongest;
}

float CombatEffects::impulse(int x, int z, double fraction) const {
    constexpr float pulse[]{0, 1, 0.35f, -0.48f, -0.25f, 0.14f, 0};
    float displacement = 0;
    for (const auto& site : sites_) {
        const int age = site.age;
        if (age >= static_cast<int>(std::size(pulse)) - 1) { continue; }
        const int range = std::max(distance_to(x, site.position[0]), distance_to(z, site.position[2]));
        if (range >= impact_range) { continue; }
        const float amount = (impact_range - range) * site.scale / static_cast<float>(impact_range);
        displacement += amount * (pulse[age] + (pulse[age + 1] - pulse[age]) * static_cast<float>(fraction));
    }
    return std::clamp(displacement, -3.0f, 3.0f);
}

bool CombatEffects::has_glows() const {
    return std::any_of(sites_.begin(), sites_.end(), [](const auto& site) {
        return site.age < burn_time(site.scale);
    });
}

void CombatEffects::append_glows(std::vector<CombatLight>& lights) const {
    for (const auto& site : sites_) {
        const int remaining = burn_time(site.scale) - site.age;
        if (remaining <= 0) { continue; }
        int heat = (9 + site.scale * 3 + combat_math::sine(site.age * 37 & 511) / 64) *
                   std::min(remaining, static_cast<int>(mission_tick_rate)) / mission_tick_rate;
        for (int burst : {secondary_ticks[0], secondary_ticks[1], final_burst}) {
            if (burst == final_burst && site.scale < 3) { continue; }
            const int age = site.age - burst;
            if (age >= 0 && age < 8) { heat += (8 - age) * 3; }
        }
        if (heat > 0) {
            lights.push_back({LightKind::explosion, site.position, 0, 1, 100 + site.scale * 48, heat});
        }
    }
}

void CombatEffects::destruction_checkpoint(StateArchive& archive) {
    auto count = sites_.size();
    archive(count);
    StateArchive::require(count <= maximum_destruction_sites, "Too many suspended destruction sites");
    sites_.resize(count);
    const auto valid = [](const auto& point) {
        return point[0] >= 0 && point[0] <= mask && point[2] >= 0 && point[2] <= mask &&
               point[1] >= 0 && point[1] < world * unit;
    };
    for (auto& site : sites_) {
        archive(site.position, site.scale, site.age, site.debris);
        StateArchive::require(valid(site.position) && site.scale >= 1 && site.scale <= 3 &&
                                  site.age >= 0 && site.age <= settled_age,
                              "Invalid suspended destruction site");
        for (const auto& p : site.debris) {
            StateArchive::require(p.kind == ParticleKind::debris && p.age == 0 && p.lifetime == 1 &&
                                      p.radius >= 5 && p.radius <= 11 && valid(p.position) && valid(p.previous) &&
                                      p.spin >= 0 && p.spin <= 27 && p.angle >= -16 && p.angle <= 511 &&
                                      p.previous_angle >= -16 && p.previous_angle <= 511,
                                  "Invalid suspended wreckage");
            for (int speed : p.velocity) {
                StateArchive::require(speed >= -8192 && speed <= 8192, "Invalid wreckage velocity");
            }
        }
    }
    if (archive.loading()) {
        rebuild_scorch();
    }
}
}
