#pragma once
#include "state_archive.hpp"
#include <algorithm>
#include "swiv3d/mission.hpp"

namespace swiv3d::detail {
constexpr std::size_t maximum_combat_lights = 24;
constexpr unsigned maximum_light_lifetime = 24;
constexpr int maximum_light_boost = 48;
constexpr int light_levels = 16;
inline int light_level(int value) {
    constexpr int step = maximum_light_boost * 256 / light_levels;
    return std::clamp((value + step / 2) / step, 0, light_levels);
}
std::vector<std::uint8_t> make_light_palette(const std::array<std::uint8_t, palette_bytes>& palette);
enum class LightKind { impact, explosion, muzzle };
struct CombatLight {
    LightKind kind = LightKind::impact;
    std::array<std::int32_t, 3> position{};
    unsigned age = 0, lifetime = 1;
    int radius = 1, strength = 1;
    void checkpoint(StateArchive& archive) {
        archive(kind, position, age, lifetime, radius, strength);
    }
};
class CombatLighting {
public:
    void emit(Behavior behavior, const std::array<std::int32_t, 3>& position, unsigned scale = 1);
    void muzzle(const std::array<std::int32_t, 3>& position);
    void advance();
    void checkpoint(StateArchive& archive);
    const std::vector<CombatLight>& lights() const {
        return lights_;
    }

private:
    void add(CombatLight light);
    std::vector<CombatLight> lights_;
};
class LightField {
public:
    LightField() = default;
    LightField(const CombatLighting* lighting, LightingQuality quality, double interpolation, int flashes,
               const std::array<int, 3>& focus, const class CombatEffects* wrecks = nullptr);
    int sample(int x, int y, int z) const;
    std::size_t size() const {
        return lights_.size();
    }

private:
    struct Light {
        std::array<int, 3> position;
        int radius, strength;
        std::int64_t distance;
    };
    std::vector<Light> lights_;
    int flashes_ = full_presentation_intensity;
};
}
