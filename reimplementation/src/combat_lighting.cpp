#include "combat_lighting.hpp"
#include "combat_effects.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace swiv3d::detail {
namespace {
constexpr int fixed_scale = 256, world_size = 32768, world_mask = world_size * fixed_scale - 1;
constexpr int merge_distance = 32;
constexpr int maximum_display_boost = 24;
constexpr unsigned impact_lifetime = 6, muzzle_lifetime = 3, explosion_lifetime = 16;
constexpr int impact_radius = 128, muzzle_radius = 128, explosion_radius = 256;
constexpr int impact_strength = 16, muzzle_strength = 24;
constexpr std::size_t low_light_count = 4, high_light_count = 12;
constexpr int low_light_radius = 256, high_light_radius = 512;
int wrapped(int delta) {
    return ((delta + world_size / 2) & (world_size - 1)) - world_size / 2;
}
std::array<int, 3> position(const CombatLight& light) {
    return {light.position[0] / fixed_scale, light.position[1] / fixed_scale,
            light.position[2] / fixed_scale};
}
std::int64_t distance_squared(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    const std::array<int, 3> delta{wrapped(a[0] - b[0]), a[1] - b[1], wrapped(a[2] - b[2])};
    std::int64_t result = 0;
    for (int component : delta) {
        result += std::int64_t{component} * component;
    }
    return result;
}
}
std::vector<std::uint8_t> make_light_palette(const std::array<std::uint8_t, palette_bytes>& palette) {
    std::vector<std::uint8_t> result((light_levels + 1) * 256);
    constexpr std::array<int, 3> warmth{18, 10, 3};
    for (int colour = 0; colour < 256; ++colour) {
        result[colour] = static_cast<std::uint8_t>(colour);
        for (int level = 1; level <= light_levels; ++level) {
            std::array<int, 3> target{};
            for (unsigned c = 0; c < 3; ++c) {
                target[c] = std::min(63, palette[colour * 3 + c] +
                                             (warmth[c] * level + light_levels / 2) / light_levels);
            }
            int best = colour, error = std::numeric_limits<int>::max();
            for (int candidate = 0; candidate < 256; ++candidate) {
                int distance = 0;
                for (unsigned c = 0; c < 3; ++c) {
                    const int delta = palette[candidate * 3 + c] - target[c];
                    distance += delta * delta;
                }
                if (distance < error) {
                    best = candidate;
                    error = distance;
                }
            }
            result[level * 256 + colour] = static_cast<std::uint8_t>(best);
        }
    }
    return result;
}
void CombatLighting::add(CombatLight light) {
    light.position[0] &= world_mask;
    light.position[2] &= world_mask;
    for (auto& active : lights_) {
        if (active.kind == light.kind &&
            distance_squared(position(active), position(light)) <= merge_distance * merge_distance) {
            light.radius = std::max(light.radius, active.radius);
            light.strength = std::max(light.strength, active.strength);
            active = light;
            return;
        }
    }
    if (lights_.size() < maximum_combat_lights) {
        lights_.push_back(light);
        return;
    }
    const auto energy = [](const CombatLight& value) {
        return value.strength * (value.lifetime - value.age) / value.lifetime;
    };
    const auto weakest = std::min_element(
        lights_.begin(), lights_.end(), [&](const auto& a, const auto& b) { return energy(a) < energy(b); });
    if (static_cast<unsigned>(light.strength) > energy(*weakest)) {
        *weakest = light;
    }
}
void CombatLighting::emit(Behavior behavior, const std::array<std::int32_t, 3>& at, unsigned scale) {
    if (behavior == Behavior::bang) {
        add({LightKind::impact, at, 0, impact_lifetime, impact_radius, impact_strength});
        return;
    }
    if (behavior != Behavior::explosion && behavior != Behavior::aircraft_explosion &&
        behavior != Behavior::ground_explosion) {
        return;
    }
    scale = std::clamp(scale, 1u, 3u);
    add({LightKind::explosion, at, 0, explosion_lifetime + 4 * (scale - 1),
         explosion_radius + static_cast<int>(scale - 1) * 128, maximum_light_boost});
}
void CombatLighting::muzzle(const std::array<std::int32_t, 3>& at) {
    add({LightKind::muzzle, at, 0, muzzle_lifetime, muzzle_radius, muzzle_strength});
}
void CombatLighting::advance() {
    for (auto& light : lights_) {
        ++light.age;
    }
    lights_.erase(std::remove_if(lights_.begin(), lights_.end(),
                                 [](const auto& light) { return light.age >= light.lifetime; }),
                  lights_.end());
}
void CombatLighting::checkpoint(StateArchive& archive) {
    archive(lights_);
    StateArchive::require(lights_.size() <= maximum_combat_lights, "Invalid suspended light pool");
    for (const auto& light : lights_) {
        StateArchive::require(static_cast<unsigned>(light.kind) <= static_cast<unsigned>(LightKind::muzzle) &&
                                  light.lifetime > 0 && light.lifetime <= maximum_light_lifetime &&
                                  light.age < light.lifetime && light.radius > 0 &&
                                  light.radius <= high_light_radius && light.strength > 0 &&
                                  light.strength <= maximum_light_boost,
                              "Invalid suspended combat light");
        StateArchive::require(light.position[0] >= 0 && light.position[0] <= world_mask &&
                                  light.position[2] >= 0 && light.position[2] <= world_mask &&
                                  light.position[1] > -0x1000000 && light.position[1] < 0x1000000,
                              "Invalid suspended light position");
    }
}
LightField::LightField(const CombatLighting* lighting, LightingQuality quality, double interpolation,
                       int flashes, const std::array<int, 3>& focus, const CombatEffects* wrecks) {
    if ((quality != LightingQuality::off && quality != LightingQuality::low &&
         quality != LightingQuality::high) ||
        !std::isfinite(interpolation) || flashes < 0 || flashes > full_presentation_intensity) {
        throw std::runtime_error("Invalid combat lighting view");
    }
    if (!lighting || quality == LightingQuality::off || flashes == 0) {
        return;
    }
    flashes_ = flashes;
    const int fraction = static_cast<int>(std::clamp(interpolation, 0.0, 1.0) * fixed_scale);
    const int maximum_radius = quality == LightingQuality::low ? low_light_radius : high_light_radius;
    for (const auto& light : lighting->lights()) {
        const int age = light.age == 0 ? 0 : static_cast<int>(light.age - 1) * fixed_scale + fraction;
        const int life = static_cast<int>(light.lifetime) * fixed_scale;
        const int strength = static_cast<int>(std::int64_t{light.strength} * (life - age) * (life - age) /
                                              (std::int64_t{life} * life));
        if (strength == 0) {
            continue;
        }
        const auto at = position(light);
        lights_.push_back({at, std::max(1, std::min(light.radius, maximum_radius) * 2 / 3), strength,
                           distance_squared(at, focus)});
    }
    if (wrecks && quality == LightingQuality::high) {
        std::vector<CombatLight> glows;
        wrecks->append_glows(glows);
        for (const auto& light : glows) {
            const auto at = position(light);
            lights_.push_back({at, light.radius, light.strength, distance_squared(at, focus)});
        }
    }
    std::stable_sort(lights_.begin(), lights_.end(),
                     [](const auto& a, const auto& b) { return a.distance < b.distance; });
    const auto count = quality == LightingQuality::low ? low_light_count : high_light_count;
    if (lights_.size() > count) {
        lights_.resize(count);
    }
}
int LightField::sample(int x, int y, int z) const {
    int result = 0;
    for (const auto& light : lights_) {
        const int dx = wrapped(x - light.position[0]), dy = y - light.position[1],
                  dz = wrapped(z - light.position[2]);
        if (std::abs(dx) >= light.radius || std::abs(dy) >= light.radius || std::abs(dz) >= light.radius) {
            continue;
        }
        const int radius_squared = light.radius * light.radius, distance = dx * dx + dy * dy + dz * dz;
        if (distance >= radius_squared) {
            continue;
        }
        const int falloff = (radius_squared - distance) * fixed_scale / radius_squared;
        result += light.strength * falloff * falloff / (fixed_scale * fixed_scale);
    }
    // Soft saturation keeps overlapping lights from washing out textured materials.
    return maximum_display_boost * result / (maximum_display_boost + result) * flashes_ /
           full_presentation_intensity;
}
}
