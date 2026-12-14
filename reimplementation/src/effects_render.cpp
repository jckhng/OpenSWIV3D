#include "effects_render.hpp"
#include "combat_math.hpp"
#include "visibility.hpp"
#include <cmath>
#include <algorithm>
#include <limits>

namespace swiv3d::detail {
namespace {
constexpr int fixed_scale = 256, world_size = 32768, angle_mask = 511, projection_bias = 25;
constexpr std::array<int, 16> bayer{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
int wrap(int delta, int size) {
    const int half = size / 2;
    if (delta > half) {
        return delta - size;
    }
    if (delta < -half) {
        return delta + size;
    }
    return delta;
}
int dot(const std::array<int, 3>& point, const std::array<std::int32_t, 12>& matrix, unsigned offset) {
    std::int64_t value = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        value += static_cast<std::int64_t>(point[axis]) * matrix[offset + axis];
    }
    return static_cast<int>(value);
}
std::uint8_t nearest(const std::array<std::uint8_t, palette_bytes>& palette, std::array<int, 3> target) {
    int best = 0, error = std::numeric_limits<int>::max();
    for (int colour = 0; colour < 256; ++colour) {
        int distance = 0;
        for (unsigned channel = 0; channel < 3; ++channel) {
            const int difference = palette[colour * 3 + channel] - target[channel];
            distance += difference * difference;
        }
        if (distance < error) {
            error = distance;
            best = colour;
        }
    }
    return static_cast<std::uint8_t>(best);
}
}
int particle_coverage(const RasterSpan& span, int x, int y) {
    int coverage = span.shade;
    if (span.operation == RasterOp::particle_solid) {
        const int dx = ((x - span.x) * 2 + 1 - span.width) * fixed_scale / span.width;
        const int dy = ((y - span.y) * 2 + 1 - span.height) * fixed_scale / span.height;
        if (span.auxiliary == 2) {
            const int radius = dx * dx + dy * dy;
            if (radius >= fixed_scale * fixed_scale) {
                return 0;
            }
            coverage = coverage * (fixed_scale * fixed_scale - radius) / (fixed_scale * fixed_scale);
        } else {
            const int u = (dx * span.ds + dy * span.dauxiliary) / fixed_scale;
            const int v = (dy * span.ds - dx * span.dauxiliary) / fixed_scale;
            if (std::abs(u) > span.table || std::abs(v) > (span.source >> 8)) {
                return 0;
            }
        }
    }
    if (span.operation == RasterOp::particle_sprite || span.auxiliary == 2) {
        return coverage;
    }
    return coverage > bayer[(y & 3) * 4 + (x & 3)] ? coverage : 0;
}
EffectsDrawStats draw_combat_effects(MissionFrame& frame, const CombatEffects& effects,
                                     const EffectsView& view, const RasterAssets& assets) {
    EffectsDrawStats stats;
    if (view.quality == CombatEffectQuality::original) {
        return stats;
    }
    if ((view.quality != CombatEffectQuality::low && view.quality != CombatEffectQuality::high) ||
        view.clip.width <= 0 || view.clip.height <= 0 || view.projection_width <= 0 ||
        view.projection_height <= 0 || view.flashes < 0 || view.flashes > full_presentation_intensity ||
        !std::isfinite(view.interpolation) || view.clip.x < 0 || view.clip.y < 0 ||
        view.clip.width > frame.size.width - view.clip.x ||
        view.clip.height > frame.size.height - view.clip.y) {
        throw std::runtime_error("Invalid combat effects view");
    }
    if ((!frame.raster &&
         (frame.depth.size() != frame.pixels.size() ||
          frame.pixels.size() != static_cast<std::size_t>(frame.size.width) * frame.size.height)) ||
        (frame.raster && frame.raster->depth_mode() != RasterDepthMode::camera)) {
        throw std::runtime_error("Combat effects require world depth");
    }
    const bool high = view.quality == CombatEffectQuality::high;
    const std::size_t particle_limit = high ? high_effect_particles : low_effect_particles;
    const auto frame_pixels = static_cast<std::size_t>(frame.size.width) * frame.size.height;
    const auto pixel_limit = high ? frame_pixels * 2 : frame_pixels / 2;
    const int maximum_radius = high ? high_effect_radius : low_effect_radius;
    const int fraction = static_cast<int>(std::clamp(view.interpolation, 0.0, 1.0) * fixed_scale);
    const auto hot = nearest(frame.palette, {63, 58, 30}), ember = nearest(frame.palette, {60, 24, 3});
    const auto debris = nearest(frame.palette, {25, 25, 22});
    struct Draw {
        RasterSpan span;
        int depth;
        std::size_t area;
    };
    std::vector<Draw> candidates;
    const auto count = effects.particles().size();
    std::vector<VisualParticle> destruction;
    if (high) {
        effects.append_destruction(destruction);
    }
    const auto wash_start = count + destruction.size();
    const auto total = wash_start + (high ? view.wash.size() : 0);
    const auto charred = destruction.empty() ? debris : nearest(frame.palette, {13, 11, 10});
    candidates.reserve(total);
    for (std::size_t i = 0; i < total; ++i) {
        const auto* wash = i < wash_start ? nullptr : &view.wash[i - wash_start];
        if (wash && wash->opacity == 0) {
            continue;
        }
        const auto& p = wash ? wash->particle : i < count ? effects.particles()[i] : destruction[i - count];
        ++stats.considered;
        std::array<int, 3> relative{};
        for (unsigned axis = 0; axis < 3; ++axis) {
            const int delta = axis == 1 ? p.position[axis] - p.previous[axis]
                                        : wrap(p.position[axis] - p.previous[axis], world_size * fixed_scale);
            const int position = static_cast<int>(p.previous[axis] +
                                                  static_cast<std::int64_t>(delta) * fraction / fixed_scale) /
                                 fixed_scale;
            const int offset = position - frame.view_transform[axis];
            relative[axis] = axis == 1 ? offset : wrap(offset, world_size);
        }
        const int depth = combat_math::shift(dot(relative, frame.view_transform, 9), 8) + projection_bias;
        if (depth <= 40 || depth >= view.far_depth) {
            continue;
        }
        const int center_x = frame.size.width / 2 - 1 + dot(relative, frame.view_transform, 3) / depth;
        const int center_y = frame.size.height / 2 - 1 - dot(relative, frame.view_transform, 6) / depth;
        const unsigned age = p.age == 0 ? 0 : (p.age - 1) * fixed_scale + static_cast<unsigned>(fraction);
        const unsigned lifetime = p.lifetime * fixed_scale;
        int radius = static_cast<int>(p.radius);
        if (p.kind == ParticleKind::fire) {
            radius += static_cast<int>(p.radius * age / lifetime);
        }
        if (p.kind == ParticleKind::smoke || p.kind == ParticleKind::dust) {
            radius += static_cast<int>(age) / (fixed_scale * 2);
        }
        int rx = std::max(1, view.projection_width * radius / depth);
        int ry = std::max(1, view.projection_height * radius / depth);
        const int extent = std::max({rx, ry, maximum_radius});
        rx = std::max(1, rx * maximum_radius / extent);
        ry = std::max(1, ry * maximum_radius / extent);
        RasterSpan span;
        span.x = center_x - rx;
        span.y = center_y - ry;
        span.width = rx * 2 + 1;
        span.height = ry * 2 + 1;
        const int left = std::max(span.x, view.clip.x), top = std::max(span.y, view.clip.y);
        const int right = std::min(span.x + span.width, view.clip.x + view.clip.width),
                  bottom = std::min(span.y + span.height, view.clip.y + view.clip.height);
        if (left >= right || top >= bottom) {
            continue;
        }
        // Quad bounds remain intact for sampling. Clipping is carried in separate fields.
        span.flags = raster_particle_clip;
        span.u = left;
        span.v = top;
        span.du = right;
        span.dv = bottom;
        span.shade = static_cast<int>((lifetime - age) * particle_opacity_levels / lifetime);
        if (p.kind == ParticleKind::fire || p.kind == ParticleKind::smoke) {
            const int frame_index = p.kind == ParticleKind::fire ? 27 + std::min(11u, age * 12 / lifetime)
                                                                 : 46 + std::min(8u, age * 9 / lifetime);
            if (assets.flame_size < static_cast<std::size_t>(frame_index + 1) * 4096) {
                continue;
            }
            span.operation = RasterOp::particle_sprite;
            span.source = -(assets.flame + frame_index * 4096) - 1;
            span.table = assets.effects_blend;
            if (p.kind == ParticleKind::smoke) {
                span.shade = std::min(static_cast<int>(age) * 2 / fixed_scale, 10) * span.shade /
                             particle_opacity_levels;
            }
        } else {
            span.operation = RasterOp::particle_solid;
            span.source = p.kind == ParticleKind::spark ? (age < lifetime / 2 ? hot : ember) : debris;
            if (i >= count && p.kind == ParticleKind::debris && (p.spin == 0 || p.radius % 2 == 0)) {
                span.source = charred;
            }
            span.auxiliary = p.kind == ParticleKind::dust ? 2 : p.kind == ParticleKind::debris ? 1 : 0;
            // Rotation uses the otherwise unused texture/shading increments.
            const int angle =
                (p.previous_angle + wrap(p.angle - p.previous_angle, 512) * fraction / fixed_scale) &
                angle_mask;
            span.ds = combat_math::cosine(angle);
            span.dauxiliary = combat_math::sine(angle);
            span.table =
                p.kind == ParticleKind::spark ? 240 : 128 + std::abs(combat_math::cosine(angle * 2)) / 2;
            span.source |= (p.kind == ParticleKind::spark ? 40 : 96) << 8;
            if (p.kind == ParticleKind::dust) {
                span.shade = wash ? wash->opacity : span.shade * 5 / 8;
                span.table = -(wash ? wash->table : assets.effects_dust) - 1;
            }
        }
        if (view.fog != DistanceFog::off) {
            const int visibility =
                depth_scale - fog_intensity(depth, fog_range(view.far_depth, view.fog));
            span.shade = span.shade * visibility / depth_scale;
        }
        if (p.kind == ParticleKind::fire || p.kind == ParticleKind::spark) {
            span.shade = span.shade * view.flashes / full_presentation_intensity;
        }
        if (span.shade == 0) {
            continue;
        }
        candidates.push_back({span, depth, static_cast<std::size_t>(right - left) * (bottom - top)});
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const auto& a, const auto& b) { return a.depth < b.depth; });
    std::vector<const Draw*> selected;
    for (const auto& draw : candidates) {
        if (selected.size() == particle_limit) {
            break;
        }
        if (draw.area > pixel_limit - stats.covered_pixels) {
            continue;
        }
        selected.push_back(&draw);
        stats.covered_pixels += draw.area;
    }
    stats.drawn = selected.size();
    for (auto it = selected.rbegin(); it != selected.rend(); ++it) {
        const auto& draw = **it;
        const auto& span = draw.span;
        if (frame.raster) {
            frame.raster->append(span, {draw.depth * fixed_scale, 0});
            continue;
        }
        for (int y = span.v; y < span.dv; ++y) {
            for (int x = span.u; x < span.du; ++x) {
                const auto offset = static_cast<std::size_t>(y) * frame.size.width + x;
                if (frame.depth[offset] != 0 && draw.depth > frame.depth[offset] + 4) {
                    continue;
                }
                const auto opacity = particle_coverage(span, x, y);
                if (opacity == 0) {
                    continue;
                }
                auto& destination = frame.pixels[offset];
                if (span.operation == RasterOp::particle_sprite) {
                    const int u = (x - span.x) * 64 / span.width, v = (y - span.y) * 64 / span.height;
                    const auto mask = fade_flame_sample(
                        assets.extra.at(static_cast<std::size_t>(-span.source - 1) + v * 64 + u), opacity);
                    if (flame_opacity(mask) == 0) {
                        continue;
                    }
                    destination = assets.level.at(span.table + mask * 256 + destination);
                } else if (span.auxiliary == 2) {
                    destination = assets.extra.at(static_cast<std::size_t>(-span.table - 1) + opacity * 256 +
                                                  destination);
                } else {
                    destination = static_cast<std::uint8_t>(span.source & 255);
                }
                frame.depth[offset] = static_cast<std::uint16_t>(draw.depth);
            }
        }
    }
    return stats;
}
}
