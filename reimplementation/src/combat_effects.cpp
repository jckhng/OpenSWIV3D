#include "combat_effects.hpp"
#include <algorithm>
#include <cstdlib>

namespace swiv3d::detail {
namespace {
constexpr int fixed_scale = 256, world_mask = 0x7fffff, angle_mask = 511;
constexpr std::array<unsigned, 5> lifetimes{18, 96, 28, 48, 80};
constexpr std::array<unsigned, 5> radii{18, 14, 3, 16, 4};
}
std::uint32_t CombatEffects::random() {
    random_state_ ^= random_state_ << 13;
    random_state_ ^= random_state_ >> 17;
    random_state_ ^= random_state_ << 5;
    return random_state_;
}
int CombatEffects::between(int minimum, int maximum) {
    return minimum + static_cast<int>(random() % static_cast<unsigned>(maximum - minimum + 1));
}
void CombatEffects::particle(ParticleKind kind, const std::array<std::int32_t, 3>& position, unsigned scale) {
    if (emitted_ >= maximum_emission_per_tick || particles_.size() >= maximum_visual_particles) {
        return;
    }
    const auto type = static_cast<std::size_t>(kind);
    VisualParticle p;
    p.kind = kind;
    p.position = position;
    const int spread = kind == ParticleKind::smoke ? 120 : kind == ParticleKind::fire ? 260 : 1000;
    p.velocity = {between(-spread, spread), between(100, spread * 2), between(-spread, spread)};
    p.position[0] = (p.position[0] + between(-6, 6) * fixed_scale) & world_mask;
    p.position[1] += between(1, 6) * fixed_scale;
    p.position[2] = (p.position[2] + between(-6, 6) * fixed_scale) & world_mask;
    p.previous = p.position;
    p.age = 0;
    p.lifetime = lifetimes[type] + static_cast<unsigned>(between(0, 15));
    p.radius = radii[type] * scale + static_cast<unsigned>(between(0, 4));
    p.angle = p.previous_angle = between(0, angle_mask);
    p.spin = between(5, 23);
    ++emitted_;
    particles_.push_back(p);
}
void CombatEffects::emit(Behavior behavior, const std::array<std::int32_t, 3>& position, unsigned scale,
                         const std::array<int, 3>& incoming) {
    scale = std::clamp(scale, 1u, 3u);
    if (behavior == Behavior::smoke) {
        particle(ParticleKind::smoke, position, scale);
        return;
    }
    if (behavior == Behavior::bang) {
        for (unsigned i = 0; i < 5; ++i) {
            const auto before = particles_.size();
            particle(ParticleKind::spark, position, 1);
            if (particles_.size() == before) { break; }
            auto& spark = particles_.back();
            for (auto axis : {0, 2}) {
                spark.velocity[axis] += std::clamp(incoming[axis] / 4, -1400, 1400);
            }
            spark.velocity[1] += std::abs(std::clamp(incoming[1] / 6, -600, 600));
        }
        for (unsigned i = 0; i < 2; ++i) {
            particle(ParticleKind::dust, position, 1);
        }
        return;
    }
    if (behavior != Behavior::explosion && behavior != Behavior::aircraft_explosion &&
        behavior != Behavior::ground_explosion) {
        return;
    }
    const bool ground = behavior == Behavior::ground_explosion;
    const unsigned count = ground ? 6 : behavior == Behavior::aircraft_explosion ? 5 : 3;
    for (unsigned i = 0; i < count; ++i) {
        particle(ParticleKind::fire, position, scale);
        particle(ParticleKind::smoke, position, scale);
        particle(ParticleKind::spark, position, 1);
        particle(ParticleKind::spark, position, 1);
        particle(ParticleKind::debris, position, 1);
        if (ground) {
            particle(ParticleKind::dust, position, scale);
        }
    }
}
void CombatEffects::advance(const Height& height) {
    advance_sites(height);
    emitted_ = 0;
    for (auto& p : particles_) {
        p.previous = p.position;
        p.previous_angle = p.angle;
        ++p.age;
        p.angle = (p.angle + p.spin) & angle_mask;
        for (unsigned axis = 0; axis < 3; ++axis) {
            p.position[axis] += p.velocity[axis];
        }
        p.position[0] &= world_mask;
        p.position[2] &= world_mask;
        const bool ballistic = p.kind == ParticleKind::spark || p.kind == ParticleKind::debris;
        if (ballistic) {
            p.velocity[1] -= 40;
            const auto floor = height(p.position[0], p.position[2]) + fixed_scale;
            if (p.position[1] <= floor) {
                p.position[1] = floor;
                if (p.bounced || p.kind == ParticleKind::spark) {
                    p.age = p.lifetime;
                } else {
                    p.bounced = true;
                    p.velocity[1] = std::abs(p.velocity[1]) * 3 / 8;
                    p.velocity[0] = p.velocity[0] * 5 / 8;
                    p.velocity[2] = p.velocity[2] * 5 / 8;
                }
            }
        } else {
            p.velocity[0] = p.velocity[0] * 31 / 32;
            p.velocity[2] = p.velocity[2] * 31 / 32;
            if (p.kind == ParticleKind::smoke) {
                p.velocity[1] = std::min(p.velocity[1] + 8, 400);
            }
            if (p.kind == ParticleKind::dust) {
                p.velocity[1] = p.velocity[1] * 7 / 8;
            }
        }
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(),
                                    [](const auto& p) { return p.age >= p.lifetime; }),
                     particles_.end());
}
void CombatEffects::checkpoint(StateArchive& archive) {
    archive(random_state_, emitted_, particles_);
    StateArchive::require(random_state_ != 0 && emitted_ <= maximum_emission_per_tick &&
                              particles_.size() <= maximum_visual_particles,
                          "Invalid suspended visual particle pool");
    for (const auto& p : particles_) {
        StateArchive::require(static_cast<unsigned>(p.kind) <= static_cast<unsigned>(ParticleKind::debris) &&
                                  p.lifetime > 0 && p.lifetime <= maximum_particle_lifetime &&
                                  p.age < p.lifetime && p.radius > 0 && p.radius <= 128 && p.angle >= 0 &&
                                  p.angle <= angle_mask && p.previous_angle >= 0 &&
                                  p.previous_angle <= angle_mask && p.spin >= 5 && p.spin <= 23,
                              "Invalid suspended visual particle");
        for (const auto& point : {p.position, p.previous}) {
            StateArchive::require(point[0] >= 0 && point[0] <= world_mask && point[2] >= 0 &&
                                      point[2] <= world_mask && point[1] > -0x1000000 && point[1] < 0x1000000,
                                  "Invalid suspended particle position");
        }
        for (auto speed : p.velocity) {
            StateArchive::require(speed >= -8192 && speed <= 8192, "Invalid suspended particle velocity");
        }
    }
}
}
