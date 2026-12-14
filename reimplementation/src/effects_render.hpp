#pragma once
#include "combat_effects.hpp"
namespace swiv3d::detail {
constexpr std::size_t low_effect_particles = 96, high_effect_particles = 256;
constexpr int low_effect_radius = 48, high_effect_radius = 64;
constexpr int particle_opacity_levels = 16;
inline int flame_opacity(std::uint8_t sample) {
    return sample & (sample < 64 ? 31 : 15);
}
inline std::uint8_t fade_flame_sample(std::uint8_t sample, int opacity) {
    const int mask = sample < 64 ? 31 : 15;
    return static_cast<std::uint8_t>((sample & ~mask) +
                                     ((sample & mask) * opacity / particle_opacity_levels));
}
struct WashPuff {
    VisualParticle particle;
    int opacity = 0, table = 0;
};
struct EffectsView {
    std::array<WashPuff, 12> wash{};
    RasterRect clip;
    int projection_width = 319, projection_height = 531, far_depth = original_draw_depth;
    CombatEffectQuality quality = CombatEffectQuality::original;
    DistanceFog fog = DistanceFog::off;
    double interpolation = 1.0;
    int flashes = full_presentation_intensity;
};
struct EffectsDrawStats {
    std::size_t considered = 0, drawn = 0, covered_pixels = 0;
};
EffectsDrawStats draw_combat_effects(MissionFrame& frame, const CombatEffects& effects,
                                     const EffectsView& view, const RasterAssets& assets);
// Shared integer coverage test for CPU particles and the GLES shader contract.
int particle_coverage(const RasterSpan& span, int x, int y);
}
