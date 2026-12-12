#pragma once
#include "swiv3d/mission.hpp"
#include "state_archive.hpp"
#include <functional>

namespace swiv3d::detail {
constexpr std::size_t maximum_visual_particles = 384;
constexpr unsigned maximum_emission_per_tick = 96;
constexpr unsigned maximum_particle_lifetime = 112;
enum class ParticleKind { fire, smoke, spark, dust, debris };
struct VisualParticle {
    ParticleKind kind = ParticleKind::fire;
    std::array<std::int32_t, 3> previous{}, position{}, velocity{};
    unsigned age = 0, lifetime = 1, radius = 1;
    int angle = 0, previous_angle = 0, spin = 0;
    bool bounced = false;
    void checkpoint(StateArchive& archive) {
        archive(kind, previous, position, velocity, age, lifetime, radius, angle, previous_angle, spin,
                bounced);
    }
};
class CombatEffects {
public:
    using Height = std::function<std::int32_t(std::int32_t, std::int32_t)>;
    void emit(Behavior behavior, const std::array<std::int32_t, 3>& position, unsigned scale = 1);
    void advance(const Height& height);
    void checkpoint(StateArchive& archive);
    const std::vector<VisualParticle>& particles() const {
        return particles_;
    }

private:
    std::uint32_t random();
    int between(int minimum, int maximum);
    void particle(ParticleKind kind, const std::array<std::int32_t, 3>& position, unsigned scale);
    std::vector<VisualParticle> particles_;
    std::uint32_t random_state_ = 0x6d2b79f5u;
    unsigned emitted_ = 0;
};
}
