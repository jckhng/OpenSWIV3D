#include "mission_render.hpp"
#include "edition.hpp"
#include "entity_index.hpp"
#include "ground_effects.hpp"
#include "flight.hpp"
#include "overlay_surface.hpp"
#include "visibility.hpp"
#include "terrain_sampling.hpp"
#include "shadow.hpp"
#include "effects_render.hpp"
#include "combat_lighting.hpp"
#include "asset_pack_render.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <list>
#include <thread>
#include <stdexcept>
#include <utility>

namespace swiv3d::detail {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr int angle_mask = 511;
constexpr int map_mask = 511;
constexpr int near_depth = 100;
constexpr int projection_bias = 25;
constexpr int screen_max_y = 399;
constexpr int screen_min_y = -1;
constexpr int screen_max_x = 319;
constexpr int maximum_search_steps = 4096;
constexpr int terrain_detail_threshold = 170;
constexpr int smooth_model_detail_threshold = 129;
constexpr int textured_shadow_detail_threshold = 65;
constexpr std::uint32_t rotor_phase_mask = 255;
constexpr std::uint32_t water_phase_mask = 31;

int shift(std::int64_t value, unsigned bits) {
    const auto divisor = std::int64_t{1} << bits;
    return static_cast<int>(value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor));
}

int sine(int angle) { return static_cast<int>(std::round(256 * std::sin((angle & angle_mask) * 2 * pi / 512))); }
int cosine(int angle) { return sine(angle + 128); }
int sine320(int angle) { return static_cast<int>(std::round(320 * std::sin((angle & angle_mask) * 2 * pi / 512))); }
int cosine320(int angle) { return sine320(angle + 128); }

struct Vector {
    float x = 0, y = 0, z = 0;
};

Vector unit(Vector value) {
    const auto length = std::sqrt(static_cast<double>(value.x) * value.x +
                                  static_cast<double>(value.y) * value.y + static_cast<double>(value.z) * value.z);
    return {static_cast<float>(value.x / length), static_cast<float>(value.y / length), static_cast<float>(value.z / length)};
}

Vector cross(Vector a, Vector b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

struct IntVector {
    int x, y, z;
};

IntVector scaled(Vector v, int factor) {
    return {static_cast<int>(static_cast<double>(v.x) * factor), static_cast<int>(static_cast<double>(v.y) * factor),
            static_cast<int>(static_cast<double>(v.z) * factor)};
}

int dot(IntVector a, IntVector b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

using WorldPolygon = std::array<std::int32_t, 26>;
struct Point {
    int x = 0, y = 0, shade = 0, texture = 0, depth = 0, light = 0;
    bool visible = false;
    double screen_x = 0, screen_y = 0, reciprocal = 0;
};

struct MapPoint {
    int x, z;
    bool operator==(MapPoint b) const { return x == b.x && z == b.z; }
    bool operator!=(MapPoint b) const { return !(*this == b); }
};

MapPoint operator+(MapPoint a, MapPoint b) { return {a.x + b.x, a.z + b.z}; }
MapPoint operator-(MapPoint a, MapPoint b) { return {a.x - b.x, a.z - b.z}; }

struct Scanline {
    MapPoint first, last;
};

using TerrainSample = std::array<double, 4>;

struct TerrainEdge {
    double y = 0;
    TerrainSample value{};
    double shade = 0, light = 0;
};

struct TerrainRun {
    std::array<int, 4> start{}, step{};
};

TerrainRun terrain_run(const TerrainEdge& top, const TerrainEdge& bottom, int first, int last, double inverse) {
    const auto sample = [&](int row) {
        const double t = std::clamp((row - top.y) * inverse, 0.0, 1.0);
        TerrainSample result;
        for (unsigned i = 0; i < result.size(); ++i) {
            result[i] = top.value[i] + (bottom.value[i] - top.value[i]) * t;
        }
        return result;
    };
    // Fit both endpoints to the reciprocal actually used by the integer raster.
    // Independent truncation can pull even a constant material into an adjacent bank.
    const auto nearest = [](double value) { return static_cast<int>(value + (value < 0 ? -0.5 : 0.5)); };
    TerrainRun run;
    const auto a = sample(first);
    run.start[3] = static_cast<int>(a[3] + 0.5);
    const double start_scale = run.start[3] / a[3];
    for (unsigned i = 0; i < 3; ++i) {
        run.start[i] = nearest(a[i] * start_scale);
    }
    if (first == last) {
        return run;
    }

    const auto b = sample(last);
    const int steps = std::abs(last - first);
    const double scale = 1.0 / steps;
    run.step[3] = nearest((b[3] - a[3]) * scale);
    const double end_scale = (run.start[3] + steps * run.step[3]) / b[3];
    for (unsigned i = 0; i < 3; ++i) {
        run.step[i] = nearest((b[i] * end_scale - run.start[i]) * scale);
    }
    return run;
}

struct Column {
    int top = screen_max_y;
    int cursor = screen_max_y + 1;
    int previous_y = 99999;
    int u = 0, v = 0, shade = 99999, texture = 0, depth = 0;
    int light = 0;
    bool rising = false;
    std::vector<std::pair<int, int>> clips;
    struct Gap {
        int first, last;
    };
    std::vector<Gap> gaps;
};

class Renderer {
public:
    Renderer(const MissionState& state, const FrontendState& request, const std::vector<std::uint8_t>& bytes,
             const std::map<std::uint32_t, Resource>& directory, const std::function<int(int, int)>& height,
             const Archive* globals, Camera* retained, RenderTiming timing,
             const std::function<int(int, int)>& surface_height, std::shared_ptr<const RasterAssets> assets,
             const CombatEffects* effects, const CombatLighting* lighting,
             std::shared_ptr<RasterScene> previous)
        : effects_(effects), state_(state), request_(request), bytes_(bytes), directory_(directory),
          height_(height), surface_height_(surface_height ? surface_height : height) {
        if (timing.scenery != SceneryQuality::original && timing.scenery != SceneryQuality::low &&
            timing.scenery != SceneryQuality::high) {
            throw std::runtime_error("Invalid scenery quality");
        }
        scenery_ = timing.scenery;
        if (scenery_ != SceneryQuality::original && timing.output != RenderOutput::feedback) {
            pack_ = timing.asset_pack ? timing.asset_pack : AssetPack::trees();
            if (!assets || !assets->pack_applied) {
                auto base = assets ? assets : make_raster_assets(bytes, directory, globals);
                std::array<std::uint8_t, palette_bytes> palette{};
                std::copy_n(bytes.begin() + directory.at(11003).offset, palette.size(), palette.begin());
                assets = make_pack_assets(*base, *pack_, request.level_file, palette);
            }
            visibility_assets_ = assets;
        }
        validate_presentation_options(timing.presentation);
        presentation_ = timing.presentation;
        output_ = timing.output;
        if (output_ != RenderOutput::feedback) {
            terrain_bank_ = directory_.at(12000);
            height_offset_ = directory_.at(100).offset;
            texture_offset_ = directory_.at(102).offset;
            water_offset_ = terrain_bank_.offset + 0x8100;
        }
        effect_quality_ = timing.combat_effects;
        effect_interpolation_ = timing.interpolation;
        fog_ = timing.fog;
        filter_ = timing.terrain_filter;
        if (filter_ < TerrainFilter::point || filter_ > TerrainFilter::mipmapped) {
            throw std::runtime_error("Invalid terrain filter");
        }
        if (timing.depth != DepthOutput::none && timing.depth != DepthOutput::world) {
            throw std::runtime_error("Invalid world depth output");
        }
        depth_enabled_ = fog_ != DistanceFog::off || timing.depth == DepthOutput::world ||
                         effect_quality_ != CombatEffectQuality::original;
        if (fog_ != DistanceFog::off && fog_ != DistanceFog::on && fog_ != DistanceFog::haze) {
            throw std::runtime_error("Invalid distance fog");
        }
        fog_range_ = fog_range(draw_limits(timing.draw_distance).depth, fog_);
        if ((fog_ != DistanceFog::off || filter_ != TerrainFilter::point || effect_quality_ != CombatEffectQuality::original ||
             timing.lighting != LightingQuality::off) &&
            output_ != RenderOutput::feedback) {
            if (!assets) {
                assets = make_raster_assets(bytes, directory, globals);
            }
            if (filter_ != TerrainFilter::point && assets->terrain_mips == 0) {
                std::array<std::uint8_t, palette_bytes> palette{};
                std::copy_n(bytes.begin() + directory.at(11003).offset, palette.size(), palette.begin());
                assets = filtered_assets(*assets, palette);
            }
            visibility_assets_ = assets;
        }
        frame_.size = render_size(timing.resolution);
        if (output_ == RenderOutput::commands) {
            if (!assets) { assets = make_raster_assets(bytes,directory,globals); }
            const bool glowing = effects && effect_quality_ == CombatEffectQuality::high &&
                                 timing.lighting == LightingQuality::high && effects->has_glows();
            frame_.raster = std::make_shared<RasterScene>(
                frame_.size, std::move(assets),
                depth_enabled_ ? RasterDepthMode::camera : RasterDepthMode::none,
                lighting && timing.lighting != LightingQuality::off && (glowing || !lighting->lights().empty())
                    ? RasterLightMode::warm
                    : RasterLightMode::none, std::move(previous));
        }
        frame_width_ = frame_.size.width;
        frame_height_ = frame_.size.height;
        const auto limits = draw_limits(timing.draw_distance);
        far_depth_ = limits.depth;
        object_radius_ = limits.object_radius;
        legacy_raster_ = timing.resolution == RenderResolution::original;
        columns_.resize(frame_width_ + 1);
        const int size = std::clamp(timing.screen_size,0,255) + 64;
        screen_center_x = frame_width_ / 2 - 1;
        screen_center_y = frame_height_ / 2 - 1;
        screen_min_x = (159 - size / 2) * frame_width_ / static_cast<int>(image_width);
        screen_max_x = frame_width_ - 1 - screen_min_x;
        screen_min_y = (199 - size * 160 / 256) * frame_height_ / static_cast<int>(image_height) - 1;
        screen_max_y = frame_height_ - 1 - (screen_min_y + 1);
        projection_width_ = (screen_max_x - screen_min_x) * artwork_width(frame_.size) / frame_width_;
        projection_height_ = legacy_raster_ ? projection_width_ * 5 / 3 : projection_width_;
        for (auto& column : columns_) { column.top = screen_max_y; column.cursor = screen_max_y + 1; }
        detail_ = timing.detail;
        if (globals != nullptr && output_ == RenderOutput::pixels) {
            flame_ = globals->load(504);
            if (pack_ && visibility_assets_) {
                const auto& packed = *visibility_assets_;
                flame_.assign(packed.extra.begin() + packed.flame,
                              packed.extra.begin() + packed.flame + packed.flame_size);
            }
            sprites_ = globals->load(505);
            hud_ = globals->load(506);
        }
        retained_ = retained != nullptr ? retained : &local_camera_;
        const int art_width = artwork_width(frame_.size);
        if (timing.pass == RenderPass::preview && art_width < frame_width_) {
            // The committed camera tracks rings in the original field of view.
            constexpr int logical_width = static_cast<int>(image_width);
            constexpr int original_center = logical_width / 2 - 1;
            for (auto* marker : {&retained_->lock, &retained_->objective}) {
                if ((*marker)[2] < 0) { continue; }
                auto& x = (*marker)[0];
                const int offset = (x - original_center) * art_width;
                x = static_cast<int>(std::lround((screen_center_x * logical_width + offset) / double(frame_width_)));
            }
        }
        if (detail_ == 240) { retained_->water_clock = state.landscape_clock.water; }
        for (int i = 0; i < 64; ++i) {
            const int clock = static_cast<int>(retained_->water_clock & angle_mask);
            water_x_[i] = shift(sine(clock * 9 + i * 8),6);
            water_y_[i] = shift(sine(clock * 7 + i * 8),6);
        }
        if (frame_.raster) {
            frame_.raster->water_x = water_x_; frame_.raster->water_y = water_y_;
            frame_.raster->water = (request.water & 1) != 0;
        }
        if (output_ == RenderOutput::pixels) {
            frame_.pixels.resize(frame_width_ * frame_height_);
            if (depth_enabled_) {
                frame_.depth.resize(frame_.pixels.size());
            }
        }
        if (fog_ != DistanceFog::off && output_ != RenderOutput::feedback) {
            const auto background = visibility_assets_->extra.at(visibility_assets_->fog + fog_levels * 256);
            if (background != 0 && frame_.raster) {
                frame_.raster->solid({0, 0, frame_width_, frame_height_}, background);
            } else if (background != 0) {
                std::fill(frame_.pixels.begin(), frame_.pixels.end(), background);
            }
        }
        const auto palette = directory_.at(11003).offset;
        std::copy_n(bytes_.begin() + palette, palette_bytes, frame_.palette.begin());
        const auto find_actor = [&](int slot) {
            return std::find_if(state.entities.begin(), state.entities.end(), [slot](const EntityState& entity) {
                return entity.slot == slot;
            });
        };
        auto subject = find_actor(state.player);
        const auto& player = subject->words;
        // Only the forward exchange holds the camera on the pad during the spin.
        if (player[26] == static_cast<int>(Behavior::alien_change) && player[20] >= 102 && player[20] <= 106) {
            const auto pad = find_actor(player[23]);
            if (pad != state.entities.end()) { subject = pad; }
        }
        const auto& w = subject->words;
        if (effect_quality_ == CombatEffectQuality::high && w[26] == static_cast<int>(Behavior::helicopter) &&
            state.flight.craft == CraftKind::helicopter && state.flight.control == PlayerControl::normal &&
            state.finish == FinishKind::none && w[2] > 0) {
            rotor_ = &*subject;
        }
        const int yaw = w[13] & angle_mask;
        Vector at{static_cast<float>(shift(w[7], 8) + shift(sine(yaw), 1)),
                        static_cast<float>(shift(w[8], 8)),
                        static_cast<float>(shift(w[9], 8) + shift(cosine(yaw), 1))};
        retained_->pitch = std::clamp(retained_->pitch,15,100);
        const int camera_pitch = retained_->pitch;
        constexpr int camera_distance = 550;
        const int horizontal = shift(camera_distance * cosine(camera_pitch), 8);
        const int view_yaw = yaw + retained_->yaw;
        Vector position{at.x - shift(sine(view_yaw) * horizontal, 8),
                        at.y + shift(camera_distance * sine(camera_pitch), 8),
                        at.z - shift(cosine(view_yaw) * horizontal, 8)};
        if (state.ground_effects.active != no_entity) {
            constexpr float effect_camera_lift = 900.0f;
            position.x -= shift(sine(view_yaw) * horizontal,8);
            position.z -= shift(cosine(view_yaw) * horizontal,8);
            position.y += effect_camera_lift;
        }
        int floor = 0;
        const int fx = static_cast<int>(position.x * 256);
        const int fz = static_cast<int>(position.z * 256);
        for (auto offset : {MapPoint{0, 0}, MapPoint{30000, 0}, MapPoint{-30000, 0}, MapPoint{0, 30000}, MapPoint{0, -30000}}) {
            floor = std::max(floor, height_(fx + offset.x, fz + offset.z));
        }
        position.y = std::max(position.y, floor / 256.0f + 120.0f);
        float tilt = -w[15] * (1.0f / 75.0f);
        if (retained != nullptr) {
            if (timing.frames_per_second < 4) { throw std::runtime_error("Camera frame rate must be at least four"); }
            constexpr float half_world = 20000.0f, world_size = 32768.0f;
            if (timing.pass == RenderPass::commit) {
                if (retained->followed == subject->slot) {
                    const float gain = 1.0f / (timing.frames_per_second / 4);
                    const std::array<float, 3> ideal_at{at.x, at.y, at.z}, ideal_position{position.x, position.y, position.z};
                    for (std::size_t i = 0; i < 3; ++i) {
                        if (i != 1) {
                            while (retained->target[i] - ideal_at[i] > half_world) { retained->target[i] -= world_size; }
                            while (retained->target[i] - ideal_at[i] < -half_world) { retained->target[i] += world_size; }
                            while (retained->position[i] - ideal_position[i] > half_world) { retained->position[i] -= world_size; }
                            while (retained->position[i] - ideal_position[i] < -half_world) { retained->position[i] += world_size; }
                        }
                        retained->target[i] = static_cast<float>(retained->target[i] + (static_cast<double>(ideal_at[i]) - retained->target[i]) * gain);
                        if (!retained->hold_position) {
                            retained->position[i] = static_cast<float>(retained->position[i] + (static_cast<double>(ideal_position[i]) - retained->position[i]) * gain);
                        }
                    }
                    if (retained->hold_position) {
                        constexpr float hold_range_squared = 3500000.0f;
                        const float dx = retained->position[0] - retained->target[0], dz = retained->position[2] - retained->target[2];
                        if (dx * dx + dz * dz > hold_range_squared) { retained->hold_position = false; }
                    }
                    retained->tilt = static_cast<float>(retained->tilt + (static_cast<double>(tilt) - retained->tilt) / timing.frames_per_second);
                } else {
                    retained->followed = subject->slot;
                    retained->target = {at.x, at.y, at.z};
                    retained->position = {position.x, position.y, position.z};
                    retained->tilt = tilt;
                }
                retained->tilt = std::clamp(retained->tilt, -0.5f, 0.5f);
            } else {
                // Keep interpolated cameras in the actors' wrapped world origin.
                const std::array<float,3> ideal_at{at.x,at.y,at.z};
                for (unsigned axis : {0U,2U}) {
                    while (retained->target[axis] - ideal_at[axis] > half_world) {
                        retained->target[axis] -= world_size;
                        retained->position[axis] -= world_size;
                    }
                    while (retained->target[axis] - ideal_at[axis] < -half_world) {
                        retained->target[axis] += world_size;
                        retained->position[axis] += world_size;
                    }
                }
            }
            at = {retained->target[0], retained->target[1], retained->target[2]};
            position = {retained->position[0], retained->position[1], retained->position[2]};
            tilt = retained->tilt;
        }
        if (presentation_.camera_motion != full_presentation_intensity) {
            const float amount =
                presentation_.camera_motion / static_cast<float>(full_presentation_intensity);
            tilt *= amount;
            if (!retained_->hold_position) {
                const Vector steady{at.x - shift(sine(view_yaw) * horizontal, 8),
                                    at.y + shift(camera_distance * sine(camera_pitch), 8),
                                    at.z - shift(cosine(view_yaw) * horizontal, 8)};
                position = {steady.x + (position.x - steady.x) * amount,
                            steady.y + (position.y - steady.y) * amount,
                            steady.z + (position.z - steady.z) * amount};
            }
        }
        const auto& orbit = state.orbit;
        const bool ground_view = ground_vehicle(state.flight.craft) &&
                                 (orbit.yaw || orbit.pitch || state.steering.aligning);
        const bool orbiting = !retained_->hold_position && (state.camera_flight || ground_view);
        if (orbiting) { orbit_camera(position, at, *subject, state); }
        if (!retained_->hold_position && (orbiting || presentation_.camera_motion != full_presentation_intensity)) {
            float clearance = 0;
            const int x = static_cast<int>(position.x * 256), z = static_cast<int>(position.z * 256);
            for (auto offset : {MapPoint{0, 0}, MapPoint{30000, 0}, MapPoint{-30000, 0},
                                MapPoint{0, 30000}, MapPoint{0, -30000}}) {
                const int terrain = height_(x + offset.x, z + offset.z);
                const auto raised = static_cast<float>(
                    effect_height(shift(x + offset.x, 8), shift(terrain, 8), shift(z + offset.z, 8)));
                clearance = std::max(clearance, std::max(terrain / 256.0f, raised));
            }
            position.y = std::max(position.y, clearance + 120.0f);
        }
        const auto* wrecks = effect_quality_ == CombatEffectQuality::high ? effects_ : nullptr;
        if (wrecks && timing.pass == RenderPass::preview && !retained_->hold_position) {
            at.y += wrecks->impulse(w[7], w[9], timing.interpolation) *
                    presentation_.camera_motion / full_presentation_intensity;
        }
        frame_.camera_position = {position.x, position.y, position.z};
        frame_.camera_target = {at.x, at.y, at.z};
        frame_.camera_tilt = tilt;
        camera_ = {static_cast<int>(position.x), static_cast<int>(position.y), static_cast<int>(position.z)};
        lighting_ = LightField(lighting, timing.lighting, timing.interpolation, presentation_.flashes,
                               {static_cast<int>(at.x), static_cast<int>(at.y), static_cast<int>(at.z)}, wrecks);
        forward_ = unit({at.x - position.x, at.y - position.y, at.z - position.z});
        auto right = unit(cross({0, 1, 0}, forward_));
        right.y = tilt;
        right = unit(right);
        auto up = unit(cross(forward_, right));
        forward_ = unit(forward_);
        right = unit(cross(up, forward_));
        precise_right_ = right;
        precise_up_ = up;
        right_ = scaled(right, projection_width_);
        up_ = scaled(up, projection_height_);
        direction_ = scaled(forward_, 256);
        const auto sound_right = scaled(right, 256);
        frame_.sound_right = {sound_right.x, sound_right.y, sound_right.z};
        horizontal_right_ = scaled(unit({forward_.x, 0, forward_.z}), 256);
        frame_.view_transform = {camera_.x, camera_.y, camera_.z, right_.x, right_.y, right_.z,
                                 up_.x, up_.y, up_.z, direction_.x, direction_.y, direction_.z};
        choose_direction();
    }

    MissionFrame render() {
        if (output_ != RenderOutput::feedback) { terrain(); }
        frame_.terrain_pixels = frame_.pixels;
        objects();
        apply_fog();
        if (effects_ && effect_quality_ != CombatEffectQuality::original &&
            output_ != RenderOutput::feedback) {
            EffectsView view;
            view.clip = {screen_min_x, screen_min_y + 1, screen_max_x - screen_min_x + 1,
                         screen_max_y - screen_min_y - 1};
            view.projection_width = projection_width_;
            view.projection_height = projection_height_;
            view.far_depth = far_depth_;
            view.quality = effect_quality_;
            view.interpolation = effect_interpolation_;
            view.flashes = presentation_.flashes;
            view.fog = fog_;
            if (rotor_) {
                rotor_wash(view);
            }
            draw_combat_effects(frame_, *effects_, view, *visibility_assets_);
        }
        if (state_.arcade.turret.target != no_entity) { retained_->lock = target_; }
        target_marker(target_, retained_->lock, 0);
        target_marker(objective_, retained_->objective, 16);
        std::copy(retained_->lock.begin(), retained_->lock.end(), frame_.target_markers.begin());
        std::copy(retained_->objective.begin(), retained_->objective.end(), frame_.target_markers.begin() + 3);
        if (frame_.raster) { frame_.raster->finish(); }
        return std::move(frame_);
    }

private:
    // Rotate the interpolated view around the player without disturbing chase tracking.
    static void orbit_camera(Vector& position, Vector& at, const EntityState& player, const MissionState& state) {
        const auto& view = state.orbit;
        const auto& steering = state.steering;
        constexpr double radians = 2 * pi / CameraOrbit::turn;
        const double base = std::atan2(at.x - position.x, at.z - position.z);
        const double facing = state.camera_flight ? view.yaw * radians :
                              steering.aligning ? steering.heading * CameraOrbit::scale * radians :
                                                  base + view.offset(view.yaw) * radians;
        const double tilt = view.offset(view.pitch) * radians;
        const double sx = std::sin(base), sz = std::cos(base);
        const double tx = std::sin(facing), tz = std::cos(facing);
        const double sp = std::sin(tilt), cp = std::cos(tilt);
        const auto& w = player.words;
        const Vector pivot{w[7] / 256.0f, w[8] / 256.0f, w[9] / 256.0f};
        const auto rotate = [&](Vector& point) {
            const double dx = point.x - pivot.x, dy = point.y - pivot.y, dz = point.z - pivot.z;
            const double right = dx * sz - dz * sx, forward = dx * sx + dz * sz;
            const double depth = forward * cp + dy * sp;
            point.x = static_cast<float>(pivot.x + right * tz + depth * tx);
            point.y = static_cast<float>(pivot.y + dy * cp - forward * sp);
            point.z = static_cast<float>(pivot.z - right * tx + depth * tz);
        };
        rotate(position);
        rotate(at);
    }

    void rotor_wash(EffectsView& view) const {
        constexpr int unit = 256, world_mask = 32768 * unit - 1;
        constexpr int fade_height = 200, cycle_ticks = 32;
        const auto& w = rotor_->words;
        const int clearance = shift(w[8], 8) - shift(surface_height_(w[7], w[9]), 8);
        if (clearance < 0 || clearance >= fade_height || !std::isfinite(view.interpolation)) {
            return;
        }
        // Anchor the plumes to the interpolated craft without advancing the effects RNG.
        const int fraction = static_cast<int>(std::clamp(view.interpolation, 0.0, 1.0) * unit);
        const int phase = (static_cast<int>(state_.tick % cycle_ticks) * unit + fraction) / cycle_ticks;
        const int count = static_cast<int>(view.wash.size());
        for (int i = 0; i < count; ++i) {
            const int age = (phase + i * 97) % unit;
            const int reach = 24 + age * 3 / 8;
            const int angle = i * (angle_mask + 1) / count + age / 8;
            const int x = (static_cast<unsigned>(w[7]) + sine(angle) * reach) & world_mask;
            const int z = (static_cast<unsigned>(w[9]) + cosine(angle) * reach) & world_mask;
            const int ground = surface_height_(x, z);
            const int gap = shift(w[8], 8) - shift(ground, 8);
            if (gap < 16 || gap >= fade_height) {
                continue;
            }
            const bool spray = (request_.water & 1) != 0 && (sample(texture_offset_, x >> 14, z >> 14) & 224) == 0;
            auto& puff = view.wash[i];
            puff.table = spray ? visibility_assets_->effects_spray : visibility_assets_->effects_wash;
            const int strength = (spray ? 12 : 10) * (fade_height - std::max(gap, clearance));
            puff.opacity = strength * sine(age) / (unit * fade_height);
            auto& p = puff.particle;
            p.kind = ParticleKind::dust;
            p.radius = 16 + age / 10;
            p.position = {x, ground + (6 + age / 20) * unit, z};
            p.previous = p.position;
        }
    }

    void put_depth(int x, int y, int depth) {
        if (frame_.depth.empty()) {
            return;
        }
        const auto offset = static_cast<std::size_t>(y) * frame_width_ + x;
        if (offset < frame_.depth.size()) {
            frame_.depth[offset] = static_cast<std::uint16_t>(std::clamp(shift(depth, 8), 1, 65535));
        }
    }
    void apply_fog() {
        if (fog_ == DistanceFog::off || output_ == RenderOutput::feedback) {
            return;
        }
        if (frame_.raster) {
            RasterSpan span;
            span.width = frame_width_;
            span.height = frame_height_;
            span.operation = RasterOp::fog;
            span.table = -visibility_assets_->fog - 1;
            span.shade = fog_range_.start;
            span.auxiliary = fog_range_.end;
            frame_.raster->append(span);
            return;
        }
        const auto& table = visibility_assets_->extra;
        for (int y = 0; y < frame_height_; ++y) {
            for (int x = 0; x < frame_width_; ++x) {
                const auto offset = static_cast<std::size_t>(y) * frame_width_ + x;
                const int depth = frame_.depth[offset];
                if (depth <= fog_range_.start) {
                    continue;
                }
                const int level = fog_level(depth, fog_range_, x, y);
                frame_.pixels[offset] = table[visibility_assets_->fog + level * 256 + frame_.pixels[offset]];
            }
        }
    }
    static RasterSpan raster_column(RasterOp operation,int x,int y,int count,RasterDirection direction = RasterDirection::down) {
        const bool reverse = direction == RasterDirection::up;
        RasterSpan span;
        span.x = x; span.y = reverse ? y - count + 1 : y; span.height = count;
        span.operation = operation;
        if (reverse) { span.flags = raster_reverse_rows; }
        return span;
    }


    int effect_height(int x, int y, int z) const {
        int shade = 0, texture = 0;
        apply_ground_effects(state_.ground_effects,x,z,y,shade,texture);
        return y;
    }

    void target_marker(const std::array<int, 3>& ideal, std::array<int, 3>& marker, int first_frame) {
        if (ideal[2] == -1) { marker[2] = -1; return; }
        if (marker[2] == -1) { marker = ideal; }
        marker[2] += (marker[2] < ideal[2]) - (marker[2] > ideal[2]);
        marker[0] += shift(ideal[0] - marker[0], 1);
        marker[1] += shift(ideal[1] - marker[1], 1);
        if (output_ == RenderOutput::feedback) { return; }
        const auto assets = frame_.raster ? frame_.raster->assets() : nullptr;
        if (hud_.empty() && (!assets || assets->hud_size == 0)) { return; }
        OverlaySurface surface(
            frame_.pixels, frame_.size, frame_.raster.get(),
            {presentation_.hud_scale, marker[0], marker[1], 0, 0, OverlayLayout::anchored});
        constexpr int width = 28, height = 40, frame_stride = 1160;
        const int top = marker[1] - height / 2;
        if (top < 0) { return; } // Preserve out_target_id's top-edge clipping.
        // At full widescreen the anchored surface clips after scaling the artwork.
        const bool clip_logical = screen_min_x != 0 || artwork_width(frame_.size) == frame_width_;
        for (int column = 0; column < width; ++column) {
            const int x = marker[0] - width / 2 + column;
            if (clip_logical && (x <= 0 || x > screen_max_x * static_cast<int>(image_width) / frame_width_)) {
                continue;
            }
            for (int row = 0; row < height && top + row < (screen_max_y - 1) * static_cast<int>(image_height) / frame_height_; ++row) {
                const auto offset = (marker[2] + first_frame) * frame_stride + column * height + row;
                const auto code = assets ? assets->extra.at(assets->hud + offset) : hud_.at(offset);
                if (frame_.raster) { surface.indexed_lookup(x,top + row,code,static_cast<int>(directory_.at(109).offset)); }
                else {
                    surface.transform(x, top + row, [&](std::uint8_t background) {
                        return bytes_.at(directory_.at(109).offset + code * 256 + background);
                    });
                }
            }
        }
    }

    void choose_direction() {
        int best = 0;
        int direction = 0;
        for (int i = 0; i < 8; ++i) {
            const auto angle = 128 + i * 64;
            const auto product = sine(angle) * right_.x + cosine(angle) * right_.z;
            if (product > best) {
                best = product;
                direction = i;
            }
        }
        constexpr MapPoint horizontal[]{{1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}};
        constexpr MapPoint vertical[]{{0, 1}, {0, 1}, {1, 0}, {1, 0}, {0, -1}, {0, -1}, {-1, 0}, {-1, 0}};
        horizontal_ = horizontal[direction];
        vertical_ = vertical[direction];
    }

    int sample(std::size_t offset, int x, int z) const {
        return bytes_.at(offset + (z & map_mask) * map_side + (x & map_mask));
    }

    // Keep terrain, landing surfaces and models in one subpixel camera space.
    void project_precise(Point& point, int x, int y, int z, int minimum) const {
        const auto& eye = frame_.camera_position;
        const double dx = x - eye[0], dy = y - eye[1], dz = z - eye[2];
        const auto component = [&](Vector axis) { return dx * axis.x + dy * axis.y + dz * axis.z; };
        const double forward = component(forward_) + projection_bias;
        point.depth = static_cast<int>(std::floor(forward));
        const double depth = std::max<double>(minimum, forward);
        point.reciprocal = terrain_reciprocal_scale / depth;
        point.screen_x = screen_center_x + component(precise_right_) * projection_width_ / depth;
        point.screen_y = screen_center_y - component(precise_up_) * projection_height_ / depth;
        point.x = static_cast<int>(std::ceil(point.screen_x));
        point.y = static_cast<int>(std::floor(point.screen_y));
    }

    Point project(MapPoint map, bool detailed, Point retained = {}) const {
        int h = sample(height_offset_, map.x, map.z) * 4;
        int texture = sample(texture_offset_, map.x, map.z);
        if (detailed) {
            const auto nx = sample(height_offset_, map.x, map.z - 1) - sample(height_offset_, map.x, map.z + 1);
            const auto nz = sample(height_offset_, map.x - 1, map.z) - sample(height_offset_, map.x + 1, map.z);
            auto square = static_cast<unsigned>(nx * nx + 64 * 64 + nz * nz) >> 11;
            square = std::min(square, 4000U);
            if (square == 0) {
                square = 4000;
            }
            const auto root = static_cast<int>(std::sqrt(square * 2048.0));
            const auto reciprocal = 65535 / root;
            const auto light = shift(shift(nx * reciprocal, 8) * -147 + shift(64 * reciprocal, 8) * 147 +
                                     shift(nz * reciprocal, 8) * 147, 9);
            retained.shade =
                std::max(light, 0) + 30 +
                static_cast<int>(std::int64_t{state_.lighting[(map.z & 63) * 64 + (map.x & 63)]} *
                                 presentation_.flashes / full_presentation_intensity);
            retained.texture = texture;
        }
        if ((request_.water & 1) != 0 && (texture & 224) == 0) {
            const auto phase = static_cast<int>(state_.landscape_clock.water & water_phase_mask);
            const auto wave_index = (map.z * 4 + phase + sine((map.x & 31) * 16)) & water_phase_mask;
            const int wave = static_cast<int>(std::round(16 * std::sin(wave_index * pi / 32)));
            h += wave;
            texture = std::max(wave + 1, 10);
            if (detailed) {
                retained.shade = wave * 2 + 80;
                retained.texture = 0;
            }
        }
        if (detailed) {
            const int before = retained.shade;
            apply_ground_effects(state_.ground_effects, map.x * 64, map.z * 64, h, retained.shade,
                                 retained.texture);
            retained.shade =
                static_cast<int>(before + (std::int64_t{retained.shade} - before) * presentation_.flashes /
                                              full_presentation_intensity);
        } else {
            h = effect_height(map.x * 64, h, map.z * 64);
        }
        const IntVector relative{map.x * 64 - camera_.x, h - camera_.y, map.z * 64 - camera_.z};
        const int forward = dot(relative, direction_);
        retained.depth = shift(forward, 8) + projection_bias;
        if (detailed && !legacy_raster_ && detail_ >= terrain_detail_threshold) {
            project_precise(retained, map.x * 64, h, map.z * 64, near_depth);
        } else if (retained.depth > 0) {
            retained.x = dot(relative, right_) / retained.depth + screen_center_x;
            retained.y = screen_center_y - dot(relative, up_) / retained.depth;
        }
        if (detailed) {
            retained.shade = std::clamp(std::min(retained.shade, shift(static_cast<int>(std::int64_t(far_depth_ - retained.depth) * original_draw_depth / far_depth_), 2)), 15, 110);
        }
        if (detailed) {
            if (effects_ && effect_quality_ == CombatEffectQuality::high &&
                ((request_.water & 1) == 0 || (texture & 224) != 0)) {
                const int loss = effects_->scorch(map.x, map.z);
                retained.shade = std::max(15, retained.shade * (256 - loss) / 256);
            }
            retained.light = lighting_.sample(map.x * 64, h, map.z * 64);
        }
        retained.visible = retained.x >= screen_min_x && retained.x <= screen_max_x && retained.depth > near_depth && retained.depth < far_depth_;
        return retained;
    }

    void search_edges(MapPoint& first, MapPoint& last) {
        auto map = first;
        Point projected = project(map, false, scratch_);
        int steps = 0;
        if (!projected.visible) {
            while (!projected.visible && first != last) {
                first = map;
                map = map + horizontal_;
                projected = project(map, false, projected);
                guard(++steps);
            }
        } else {
            while (projected.visible) {
                map = map - horizontal_;
                first = map;
                projected = project(map, false, projected);
                guard(++steps);
            }
        }
        map = last;
        projected = project(map, false, projected);
        if (!projected.visible) {
            while (!projected.visible && first != last) {
                last = map;
                map = map - horizontal_;
                projected = project(map, false, projected);
                guard(++steps);
            }
        } else {
            while (projected.visible) {
                map = map + horizontal_;
                last = map;
                projected = project(map, false, projected);
                guard(++steps);
            }
        }
        scratch_ = projected;
    }

    void guard(int count) const {
        if (count > maximum_search_steps) {
            throw std::runtime_error("Terrain search exceeded recovered bounds");
        }
    }

    struct TerrainBand {
        int left, right;
        TerrainBatch* batch = nullptr;
    };

    struct TerrainVertex {
        int x, depth;
        double screen_x;
        TerrainEdge edge;
    };

    TerrainVertex terrain_vertex(MapPoint map) {
        const auto p = project(map, true);
        const double q = p.reciprocal;
        const int anchor_x = terrain_quotient(camera_.x, 128) * 256;
        const int anchor_z = terrain_quotient(camera_.z, 128) * 256;
        return {p.x, p.depth, p.screen_x,
                {p.screen_y, {(map.x * 128 - anchor_x) * q, (map.z * 128 - anchor_z) * q,
                              p.texture * 8 * q, q}, p.shade * 256.0, p.light * 256.0}};
    }

    static TerrainEdge terrain_edge(const TerrainVertex& left, const TerrainVertex& right, int x) {
        const double t = (x - left.screen_x) / (right.screen_x - left.screen_x);
        const auto& a = left.edge;
        const auto& b = right.edge;
        TerrainEdge result;
        result.y = a.y + (b.y - a.y) * t;
        result.shade = a.shade + (b.shade - a.shade) * t;
        result.light = a.light + (b.light - a.light) * t;
        for (unsigned i = 0; i < result.value.size(); ++i) {
            result.value[i] = a.value[i] + (b.value[i] - a.value[i]) * t;
        }
        return result;
    }

    void terrain_column(const TerrainBand& band, int x, const TerrainEdge& top, const TerrainEdge& bottom) {
        auto& column = columns_[x];
        int first = std::max(screen_min_y, static_cast<int>(std::floor(top.y))) + 1;
        int last = std::min(screen_max_y, static_cast<int>(std::floor(bottom.y)));
        // A triangle straddling the far plane must not leave a detached tip above the skyline.
        const double cutoff = static_cast<double>(terrain_reciprocal_scale) / far_depth_;
        if (top.value[3] < cutoff || bottom.value[3] < cutoff) {
            if (top.value[3] < cutoff && bottom.value[3] < cutoff) {
                return;
            }
            const double t = (cutoff - top.value[3]) / (bottom.value[3] - top.value[3]);
            const int boundary = static_cast<int>(std::floor(top.y + (bottom.y - top.y) * t));
            if (top.value[3] < cutoff) {
                first = std::max(first, boundary + 1);
            } else {
                last = std::min(last, boundary);
            }
        }
        if (first > last) {
            return;
        }

        // Banked views can project a later cell below the current crest. Only
        // uncovered intervals there are still visible through nearer triangles.
        auto& gaps = column.gaps;
        if (last > column.top && !gaps.empty()) {
            for (auto it = gaps.begin(); it != gaps.end();) {
                const int start = std::max(first, it->first);
                const int end = std::min(last, it->last);
                if (start > end) {
                    ++it;
                    continue;
                }
                terrain_span(band, x, top, bottom, start, end);
                if (start > it->first && end < it->last) {
                    const int tail = it->last;
                    it->last = start - 1;
                    gaps.push_back({end + 1, tail});
                    return;
                }
                if (start > it->first) {
                    it->last = start - 1;
                } else if (end < it->last) {
                    it->first = end + 1;
                } else {
                    it = gaps.erase(it);
                    continue;
                }
                ++it;
            }
        }
        if (first > column.top) {
            return;
        }
        if (last < column.top) {
            gaps.push_back({last + 1, column.top});
        }
        terrain_span(band, x, top, bottom, first, std::min(last, column.top));
        column.top = first - 1;
        column.rising = true;
    }

    void terrain_span(const TerrainBand& band, int x, const TerrainEdge& top, const TerrainEdge& bottom, int first, int last) {
        const double scale = 1.0 / (bottom.y - top.y);
        const auto samples = terrain_run(top, bottom, first, last, scale);
        const auto& start = samples.start;
        const auto& step = samples.step;
        const double ds = (bottom.shade - top.shade) * scale;
        const double dl = (bottom.light - top.light) * scale;
        const int shade = static_cast<int>(top.shade + (first - top.y) * ds);
        const int light = static_cast<int>(top.light + (first - top.y) * dl);
        const int count = last - first + 1;
        const int shade_step = count > 1 ? static_cast<int>(ds) : 0;
        const int light_step = count > 1 ? static_cast<int>(dl) : 0;
        if (!frame_.raster) {
            perspective_run(x, first, count, start, step, shade, shade_step, light, light_step);
            return;
        }
        auto span = raster_column(RasterOp::terrain_perspective, x, first, count);
        span.flags = raster_depth_test;
        if (filter_ != TerrainFilter::point) { span.flags |= raster_bilinear; }
        if (filter_ == TerrainFilter::mipmapped) { span.flags |= raster_mipmapped; }
        span.u = start[0];
        span.v = start[1];
        span.source = start[2];
        span.auxiliary = start[3];
        span.du = step[0];
        span.dv = step[1];
        span.table = step[2];
        span.dauxiliary = step[3];
        span.shade = shade;
        span.ds = shade_step;
        if (lighting_.size() != 0) {
            span.flags |= raster_warm_light;
        }
        const RasterDepth depth{terrain_depth(start[3]) * depth_scale, 0};
        if (!band.batch) {
            frame_.raster->append(span, depth, {light, light_step});
            return;
        }
        band.batch->spans.push_back(span);
        if (depth_enabled_) {
            band.batch->depths.push_back(depth);
        }
        if (lighting_.size() != 0) {
            band.batch->lights.push_back({light, light_step});
        }
    }

    void terrain_triangle(const TerrainBand& band, const TerrainVertex& a, const TerrainVertex& b, const TerrainVertex& c) {
        if (std::min({a.depth, b.depth, c.depth}) >= far_depth_ ||
            std::max({a.depth, b.depth, c.depth}) <= near_depth ||
            std::min({a.edge.y, b.edge.y, c.edge.y}) >= screen_max_y ||
            std::max({a.edge.y, b.edge.y, c.edge.y}) <= screen_min_y) {
            return;
        }
        const auto* left = &a;
        const auto* middle = &b;
        const auto* right = &c;
        bool reverse = false;
        const auto order = [&](const TerrainVertex*& p, const TerrainVertex*& q) {
            if (p->screen_x > q->screen_x) {
                std::swap(p, q);
                reverse = !reverse;
            }
        };
        order(left, middle);
        order(middle, right);
        order(left, middle);
        const double highest = std::min({a.edge.y, b.edge.y, c.edge.y});
        const int begin = std::max(left->x, band.left);
        const int end = std::min(right->x, band.right);
        for (int x = begin; x < end; ++x) {
            if (!columns_[x].rising && columns_[x].gaps.empty() && highest >= columns_[x].top) {
                continue;
            }
            const auto across = terrain_edge(*left, *right, x);
            const auto side = x < middle->x ? terrain_edge(*left, *middle, x) : terrain_edge(*middle, *right, x);
            const auto& top = reverse ? side : across;
            const auto& bottom = reverse ? across : side;
            if (top.y < bottom.y) {
                terrain_column(band, x, top, bottom);
            } else if (columns_[x].rising && top.y > columns_[x].top) {
                // The back of a ridge hides objects beyond the last visible crest.
                auto& column = columns_[x];
                column.clips.insert(column.clips.begin(), {std::max({a.depth, b.depth, c.depth}), column.top - 2});
                column.rising = false;
            }
        }
    }

    void terrain_mesh(const TerrainBand& band) {
        constexpr int spacing = 64;
        const int radius = (far_depth_ * 3 / 2) / spacing + 2;
        const double eye_x = (camera_.x - projection_bias * forward_.x) / spacing;
        const double eye_z = (camera_.z - projection_bias * forward_.z) / spacing;
        const int center_x = static_cast<int>(std::floor(eye_x));
        const int center_z = static_cast<int>(std::floor(eye_z));
        // Walk outwards from the eye so nearer cells set the column horizon first.
        // Each cell always uses the same world-space diagonal, including during turns.
        std::vector<TerrainVertex> row(2 * radius + 2), next(row.size());
        // Reject a vertex only when all its adjoining cells are outside the view.
        // Map heights are four times a byte, plus up to 16 units of water motion.
        constexpr int middle_height = 510, height_radius = middle_height + 16;
        // Cull with the same fractional eye and basis as project_precise. A rounded
        // axis can otherwise drop a shared ridge column at a worker boundary.
        const auto extent = [](Vector axis) {
            return spacing * (std::abs(double(axis.x)) + std::abs(double(axis.z))) +
                   height_radius * std::abs(double(axis.y));
        };
        const double depth_extent = extent(forward_);
        const double side_extent = extent(precise_right_) * projection_width_;
        const auto& eye = frame_.camera_position;
        const int half_width = screen_max_x - screen_center_x;
        const auto fill = [&](std::vector<TerrainVertex>& vertices, int z) {
            for (int i = 0; i < static_cast<int>(vertices.size()); ++i) {
                const int x = center_x + i - radius;
                if (state_.ground_effects.active == no_entity) {
                    const double dx = x * spacing - eye[0], dy = middle_height - eye[1], dz = z * spacing - eye[2];
                    const auto component = [&](Vector axis) { return dx * axis.x + dy * axis.y + dz * axis.z; };
                    const double depth = component(forward_) + projection_bias;
                    const double limit = std::max<double>(near_depth, depth + depth_extent);
                    const double side = component(precise_right_) * projection_width_;
                    if (depth + depth_extent < near_depth || depth - depth_extent > far_depth_ ||
                        std::abs(side) > half_width * limit + side_extent) {
                        vertices[i].depth = INT32_MIN;
                        continue;
                    }
                    // Bound adjoining cells against both band edges. Allow one depth unit for rounding.
                    if (band.batch) {
                        const double closest = std::max<double>(near_depth, depth - depth_extent - 1);
                        const int left = band.left - screen_center_x;
                        const int right = band.right - screen_center_x;
                        if (side + side_extent < left * (left < 0 ? limit + 1 : closest) ||
                            side - side_extent > right * (right > 0 ? limit + 1 : closest)) {
                            vertices[i].depth = INT32_MIN;
                            continue;
                        }
                    }
                }
                vertices[i] = terrain_vertex({x, z});
            }
        };
        for (int dz : {1, -1}) {
            int z = center_z + (dz < 0 ? 1 : 0);
            fill(row, z);
            for (int step = 0; step <= radius; ++step) {
                fill(next, z + dz);
                const auto& low = dz > 0 ? row : next;
                const auto& high = dz > 0 ? next : row;
                const int cell_z = std::min(z, z + dz);
                const auto cell = [&](int i) {
                    const auto& a = low[i];
                    const auto& b = low[i + 1];
                    const auto& c = high[i];
                    const auto& d = high[i + 1];
                    if (std::min({a.depth, b.depth, c.depth, d.depth}) == INT32_MIN ||
                        std::max({a.x, b.x, c.x, d.x}) <= band.left ||
                        std::min({a.x, b.x, c.x, d.x}) >= band.right) {
                        return;
                    }
                    if (eye_x + eye_z < center_x + i - radius + cell_z + 1) {
                        terrain_triangle(band, a, b, c);
                        terrain_triangle(band, d, c, b);
                    } else {
                        terrain_triangle(band, d, c, b);
                        terrain_triangle(band, a, b, c);
                    }
                };
                for (int i = radius; i <= 2 * radius; ++i) {
                    cell(i);
                }
                for (int i = radius - 1; i >= 0; --i) {
                    cell(i);
                }
                z += dz;
                row.swap(next);
            }
        }
    }

    template <int band_count>
    void terrain_bands() {
        // Columns own their horizon, gaps and ridge clips. Workers never touch the shared raster queue.
        static thread_local std::array<TerrainBatch, band_count> scratch;
        std::array<TerrainBand, band_count> bands;
        std::array<std::future<void>, band_count - 1> workers;
        const int width = screen_max_x + 1 - screen_min_x;
        for (int i = 0; i < band_count; ++i) {
            auto& batch = scratch[i];
            batch.spans.clear();
            batch.depths.clear();
            batch.lights.clear();
            bands[i] = {screen_min_x + width * i / band_count,
                        screen_min_x + width * (i + 1) / band_count, &batch};
            if (i < band_count - 1) {
                workers[i] = std::async([this, band = bands[i]] { terrain_mesh(band); });
            } else {
                terrain_mesh(bands[i]);
            }
        }
        for (auto& worker : workers) {
            worker.get();
        }
        for (const auto& band : bands) {
            frame_.raster->append_terrain(*band.batch, band.left, band.right);
        }
    }

    void terrain() {
        if (!legacy_raster_ && detail_ >= terrain_detail_threshold) {
            mesh_depth_ = true;
            if (!frame_.raster) {
                visibility_.resize(frame_.pixels.size(), INT32_MAX);
            }
            // Smaller views and software frames avoid the worker and buffer-copy costs.
            static const auto cores = std::thread::hardware_concurrency();
            if (frame_.raster && frame_width_ >= 1280 && cores >= 4) {
                if (cores >= 8) {
                    terrain_bands<8>();
                } else {
                    terrain_bands<4>();
                }
            } else {
                terrain_mesh({screen_min_x, screen_max_x + 1});
            }
            return;
        }
        MapPoint origin{static_cast<int>(frame_.camera_target[0] / 64), static_cast<int>(frame_.camera_target[2] / 64)};
        auto projected = project(origin, false);
        int steps = 0;
        while (projected.depth < 1200) {
            const auto side = projected.x < screen_center_x ? horizontal_ : MapPoint{-horizontal_.x, -horizontal_.z};
            origin = origin + vertical_ + side;
            projected = project(origin, false, projected);
            guard(++steps);
        }
        while (projected.depth > 1200) {
            const auto side = projected.x < screen_center_x ? horizontal_ : MapPoint{-horizontal_.x, -horizontal_.z};
            origin = origin - vertical_ + side;
            projected = project(origin, false, projected);
            guard(++steps);
        }
        origin.x &= ~1;
        origin.z &= ~1;
        MapPoint first = origin, last = origin;
        std::vector<Scanline> near, far;
        scratch_ = projected;
        do {
            search_edges(first, last);
            near.push_back({first, last});
            first = first - vertical_;
            last = last - vertical_;
            guard(static_cast<int>(near.size()));
        } while (first != last);
        if (legacy_raster_) {
            vertical_ = {vertical_.x * 2, vertical_.z * 2};
        }
        first = origin + vertical_;
        last = first;
        do {
            search_edges(first, last);
            far.push_back({first, last});
            first = first + vertical_;
            last = last + vertical_;
            guard(static_cast<int>(far.size()));
        } while (first != last);
        std::reverse(near.begin(), near.end());
        near.insert(near.end(), far.begin(), far.end());
        for (const auto& line : near) {
            draw_strip(line);
        }
    }

    std::pair<int, int> texture(int slot) const {
        if (pack_) {
            const auto found = visibility_assets_->pack_textures.find(static_cast<unsigned>(slot));
            if (found != visibility_assets_->pack_textures.end()) {
                return found->second;
            }
        }
        return {static_cast<int>(state_.textures.at(slot)), static_cast<int>(state_.filters.at(slot))};
    }
    std::uint8_t texel(std::size_t offset) const {
        if (offset >= bytes_.size() && visibility_assets_) {
            return visibility_assets_->level.at(offset);
        }
        const auto water = water_offset_;
        if ((request_.water & 1) == 0 || offset < water || offset >= water + 4096) { return bytes_.at(offset); }
        const auto index = offset - water;
        const int x = static_cast<int>(index & 63), y = static_cast<int>(index >> 6);
        return bytes_.at(water + 4096 + ((y + water_y_[x]) & 63) * 64 + ((x + water_x_[y]) & 63));
    }

    std::uint8_t lit_pixel(std::uint8_t colour, int light) const {
        const auto level = light_level(light);
        if (level == 0 || !visibility_assets_) {
            return colour;
        }
        return visibility_assets_->extra.at(visibility_assets_->lighting + level * 256 + colour);
    }
    void pixel(int x, int y, int u, int v, int shade, int texture, int light = 0) {
        if (x < 0 || x >= static_cast<int>(frame_width_) || y < 0 || y >= static_cast<int>(frame_height_)) {
            return;
        }
        const auto& bank = terrain_bank_;
        const auto combined = (static_cast<std::uint32_t>(texture) << 12) | (u & 4095U);
        const auto address = ((combined >> 6) & 0x1f03f) + (v & 4032);
        const auto sample = texel(bank.offset + 0x8100 + address);
        const auto filter_index = (shade & ~255) | sample;
        // Strip interpolation can retain the initial column shade. The original
        // byte lookup then aliases the palette or texture bytes in this bank.
        const auto filter_offset = std::int64_t{256} + filter_index;
        if (filter_offset < 0 || filter_offset >= bank.size) {
            throw std::runtime_error("Terrain shade outside filter bank at tick " + std::to_string(state_.tick) +
                                     ": " + std::to_string(filter_index));
        }
        frame_.pixels[y * frame_width_ + x] =
            lit_pixel(bytes_.at(bank.offset + static_cast<std::size_t>(filter_offset)), light);
    }

    int filtered_texel(int u, int v, int bank, int q) const {
        const auto& assets = *visibility_assets_;
        const auto blend = [&](int a, int b, int weight) -> int {
            if (!weight || a == b) { return a; }
            return assets.extra[assets.terrain_blends + (weight - 1) * 65536 + a * 256 + b];
        };
        const auto bilinear = [&](int level) {
            const int size = 64 >> level;
            const int divisor = q << level;
            const auto coordinate = [&](int numerator) {
                const int whole = terrain_quotient(numerator, divisor);
                const auto rest = static_cast<unsigned>(numerator) - static_cast<unsigned>(whole) * divisor;
                return whole * 2 + (rest * 2 >= static_cast<unsigned>(divisor) ? 1 : 0) - 4;
            };
            const int x = coordinate(u), y = coordinate(v);
            const int column = terrain_quotient(x, 8), row = terrain_quotient(y, 8);
            const auto sample = [&](int dx, int dy) -> int {
                const int address = (bank * size + ((row + dy) & (size - 1))) * size +
                                    ((column + dx) & (size - 1));
                if (level == 0) { return texel(water_offset_ + address); }
                constexpr int offsets[]{0, 0, 32768, 40960};
                return assets.extra[assets.terrain_mips + offsets[level] + address];
            };
            return blend(blend(sample(0, 0), sample(1, 0), x & 7),
                         blend(sample(0, 1), sample(1, 1), x & 7), y & 7);
        };
        // Keep animated water at full resolution. Blend across adjacent mip levels.
        const int lod = filter_ == TerrainFilter::mipmapped && (bank || !(request_.water & 1))
                            ? std::clamp(terrain_depth(q) * 8 / frame_width_ - 6, 0, 24) : 0;
        const int a = bilinear(lod / 8);
        return (lod & 7) ? blend(a, bilinear(lod / 8 + 1), lod & 7) : a;
    }

    void perspective_run(int column, int row, int count, std::array<int, 4> projection,
                         const std::array<int, 4>& step, int shade, int shade_step, int light, int light_step) {
        const auto filter = terrain_bank_.offset + 256;
        for (int i = 0; i < count; ++i) {
            if (row >= 0 && row < frame_height_) {
                const int q = std::max(projection[3], 1);
                const int sample = filter_ == TerrainFilter::point
                    ? texel(water_offset_ + terrain_address(projection[0], projection[1], projection[2], q))
                    : filtered_texel(projection[0], projection[1], std::clamp(projection[2] / q, 0, 2047) >> 6, q);
                const int index = std::clamp(shade / 256, 0, 127);
                const auto colour = bytes_.at(filter + index * 256 + sample);
                const auto offset = row * frame_width_ + column;
                frame_.pixels[offset] = light > 0 ? lit_pixel(colour, light) : colour;
                const int depth = terrain_depth(q);
                visibility_[offset] = (depth + terrain_depth_bias) * depth_scale;
                if (depth_enabled_) {
                    frame_.depth[offset] = static_cast<std::uint16_t>(depth);
                }
            }
            for (unsigned field = 0; field < projection.size(); ++field) {
                projection[field] += step[field];
            }
            ++row;
            shade += shade_step;
            light += light_step;
        }
    }

    void draw_strip(Scanline line) {
        const bool low_detail = detail_ < terrain_detail_threshold;
        const auto bank_offset = low_detail ? directory_.at(106).offset : terrain_bank_.offset;
        auto map = line.first;
        auto point = project(map, true, scratch_);
        int clipped = std::max(screen_min_x - point.x, 0);
        point.x = std::max(point.x, screen_min_x);
        int column = point.x;
        int scans = 0;
        auto& [du, dv, dt, ds, dy] = retained_->terrain_slopes;
        while (map != line.last) {
            const auto old = point;
            const auto old_map = map;
            map = map + horizontal_;
            point = project(map, true, point);
            point.x = std::max(point.x, old.x);
            const auto width = point.x - old.x;
            int y = old.y * 256;
            const int depth_step = (point.depth - old.depth) * depth_scale / std::max(1, width + clipped);
            int projected_depth = old.depth * depth_scale + depth_step * clipped;
            int u = old_map.x * 2048;
            int v = old_map.z * 2048;
            int texture = old.texture * (low_detail ? 65536 : 16384);
            int shade = old.shade * 65536;
            int light = old.light * 65536, dl = 0;
            if (width + clipped > 1) {
                const auto divisor = 65535 / (width + clipped);
                dy = shift(static_cast<std::int64_t>(point.y - old.y) * divisor, 8);
                if (!low_detail) {
                    du = shift((map.x - old_map.x) * divisor, 5);
                    dv = shift((map.z - old_map.z) * divisor, 5);
                }
                dt = shift(static_cast<std::int64_t>(point.texture - old.texture) * divisor, low_detail ? 0 : 2);
                ds = (point.shade - old.shade) * divisor;
                dl = (point.light - old.light) * divisor;
                if (clipped > 0) {
                    y += dy * clipped;
                    u += du * clipped;
                    v += dv * clipped;
                    texture += dt * clipped;
                    shade += ds * clipped;
                    light += dl * clipped;
                    clipped = 0;
                }
            }
            point.x = std::min(point.x, screen_max_x + 1);
            while (column < point.x) {
                if (column < 0 || column > screen_max_x) {
                    throw std::runtime_error("Terrain column outside viewport");
                }
                auto& c = columns_[column];
                const int new_depth = std::max(depth_scale, projected_depth);
                const int old_depth = c.depth > 0 ? c.depth : new_depth;
                const int new_texture = shift(texture, low_detail ? 8 : 11);
                const int new_shade = shift(shade + ds, low_detail ? 9 : 8);
                const int new_light = shift(light + dl, 8);
                const int new_y = shift(y, 8);
                const int top = std::max(new_y, screen_min_y);
                if (c.top < new_y) {
                    if (c.rising) {
                        c.clips.insert(c.clips.begin(), {std::max(old.depth, point.depth), c.top - 2});
                        c.rising = false;
                    }
                } else {
                    c.rising = true;
                }
                if (top < c.top) {
                    const int old_top = c.top;
                    const auto count = c.top - top;
                    c.top = top;
                    const int distance = c.previous_y - new_y;
                    const auto slope = [&](int difference) {
                        if (distance <= 0 || distance > 4000) {
                            return 0;
                        }
                        return shift(static_cast<std::int64_t>(difference * 2) * (2147483647 / distance), 32) + (difference < 0 ? 1 : 0);
                    };
                    const bool downward = count != 1 && old_top != c.previous_y;
                    const int iu = slope(downward ? c.u - u : u - c.u);
                    const int iv = slope(downward ? c.v - v : v - c.v);
                    const int it = slope(downward ? c.texture - new_texture : new_texture - c.texture);
                    const int is = slope(downward ? c.shade - new_shade : new_shade - c.shade);
                    const int iz = slope(downward ? old_depth - new_depth : new_depth - old_depth);
                    const int il = slope(downward ? c.light - new_light : new_light - c.light);
                    int glow = downward ? new_light : c.light;
                    int depth = downward ? new_depth : old_depth;
                    std::uint32_t combined = (static_cast<std::uint32_t>(downward ? new_texture : c.texture) << 12) |
                                             (static_cast<unsigned>(downward ? u : c.u) & 4095);
                    const auto delta = (static_cast<std::uint32_t>(it) << 12) | (static_cast<unsigned>(iu) & 4095);
                    auto vertical = downward ? v : c.v;
                    auto intensity = downward ? new_shade : c.shade;
                    auto low_texture = downward ? new_texture : c.texture;
                    auto cursor = downward ? c.cursor - count : c.cursor - 1;
                    // The original strip loop keeps its run counter in CL.
                    const int run = legacy_raster_ ? (count == 256 ? 256 : count & 255) : count;
                    if (frame_.raster) {
                        auto span = raster_column(low_detail ? RasterOp::terrain_flat : RasterOp::terrain,column,cursor,run,downward ? RasterDirection::down : RasterDirection::up);
                        span.source = static_cast<int>(bank_offset);
                        span.table = span.source + 256;
                        span.u = low_detail ? low_texture : static_cast<std::int32_t>(combined);
                        span.v = vertical; span.shade = intensity;
                        span.du = low_detail ? it : static_cast<std::int32_t>(delta);
                        span.dv = iv; span.ds = is;
                        if (lighting_.size() != 0) {
                            span.flags |= raster_warm_light;
                        }
                        frame_.raster->append(span, {depth, iz}, {glow, il});
                    } else {
                        for (int i = 0; i < run; ++i) {
                            if (low_detail) {
                                const auto sample = (intensity & 0xff00) | (shift(low_texture,8) & 255);
                                if (cursor >= 0 && cursor < static_cast<int>(frame_height_)) {
                                    frame_.pixels[cursor * frame_width_ + column] =
                                        lit_pixel(bytes_.at(bank_offset + sample), glow);
                                }
                            } else {
                                pixel(column, cursor, combined & 4095, vertical, intensity,
                                      static_cast<int>(combined >> 12), glow);
                            }
                            put_depth(column, cursor, depth);
                            depth += iz;
                            low_texture += it;
                            combined += delta;
                            vertical += iv;
                            intensity += is;
                            glow += il;
                            cursor += downward ? 1 : -1;
                        }
                    }
                    c.cursor -= count;
                }
                c.previous_y = new_y;
                c.depth = new_depth;
                if (!low_detail) { c.u = u; c.v = v; }
                c.texture = new_texture;
                c.shade = new_shade;
                c.light = new_light;
                u += du;
                v += dv;
                texture += dt;
                shade += ds;
                light += dl;
                y += dy;
                projected_depth += depth_step;
                ++column;
            }
            if (++scans > maximum_search_steps) {
                throw std::runtime_error("Terrain strip exceeded recovered bounds");
            }
        }
        scratch_ = point;
    }

    int word(std::size_t offset) const {
        if (offset + 4 > bytes_.size()) {
            throw std::runtime_error("Truncated model field");
        }
        const std::uint32_t result = static_cast<std::uint32_t>(bytes_[offset]) |
            static_cast<std::uint32_t>(bytes_[offset + 1]) << 8 |
            static_cast<std::uint32_t>(bytes_[offset + 2]) << 16 |
            static_cast<std::uint32_t>(bytes_[offset + 3]) << 24;
        return result <= INT32_MAX ? static_cast<int>(result) : -1 - static_cast<int>(UINT32_MAX - result);
    }

    int short_word(std::size_t offset) const {
        const int value = bytes_.at(offset) | bytes_.at(offset + 1) << 8;
        return value < 32768 ? value : value - 65536;
    }

    void objects() {
        using Polygon = WorldPolygon;
        std::list<Polygon> queue(2);
        queue.front()[0] = 9999999;
        queue.back()[0] = -9999999;
        auto cursor = queue.begin();
        const auto enqueue = [&](const Polygon& polygon) {
            bool outside = false;
            for (auto bounds : {std::array<int, 3>{10, screen_min_x, -1}, {10, screen_max_x, 1},
                                {13, screen_min_y, -1}, {13, screen_max_y, 1}}) {
                const auto test = [&](int i) { return bounds[2] < 0 ? polygon[i] < bounds[1] : polygon[i] > bounds[1]; };
                if (polygon[16] <= 2 || polygon[16] == 4) {
                    outside |= test(bounds[0]) && test(bounds[0] + 1) && test(bounds[0] + 2);
                }
            }
            if (outside || queue.size() >= 2997) {
                return;
            }
            if (polygon[0] < (*cursor)[0]) {
                while (polygon[0] < (*cursor)[0]) {
                    ++cursor;
                }
                queue.insert(cursor, polygon);
            } else {
                while ((*cursor)[0] < polygon[0]) {
                    --cursor;
                }
                queue.insert(std::next(cursor), polygon);
            }
        };
        const EntityIndex entities(state_);
        const auto& player = entities.at(state_.player)->words;
        // The original scan still drives objective priority, independently of the Arcade sight.
        const bool assisted = state_.rules == RuleSet::arcade &&
                              (state_.flight.craft == CraftKind::buggy || state_.camera_flight ||
                               state_.arcade.turret.target != no_entity);
        const int sight = assisted ? state_.arcade.turret.target : player[22];
        const int cell_x = shift(player[7], 17), cell_z = shift(player[9], 17);
        const auto component = [&](int field, int angle) { return field == 0 ? sine(angle) : cosine(angle); };
        // Include the far corners of a wide frustum even when the player crosses a grid line.
        int radius = object_radius_;
        if (!legacy_raster_ && output_ != RenderOutput::feedback && far_depth_ > original_draw_depth) {
            constexpr int grid_side = 512;
            const double extent = std::hypot(1.0, frame_width_ * 0.5 / std::max(1, projection_width_));
            radius = std::min(31, 1 + static_cast<int>(std::ceil(extent * far_depth_ / grid_side)));
        }
        for (int gz = cell_z - radius; gz <= cell_z + radius; ++gz) {
            for (int gx = cell_x - radius; gx <= cell_x + radius; ++gx) {
                auto slot = state_.grid[(gz & 63) * 64 + (gx & 63)];
                while (slot != no_entity) {
                    const auto actor_slot = slot;
                    const auto& w = entities.at(slot)->words;
                    slot = w[0];
                    if (w[19] <= 0) {
                        continue;
                    }
                    const IntVector origin{shift(w[7], 8) + (gx < 0 ? -32768 : gx >= 64 ? 32768 : 0),
                                           shift(w[8], 8),
                                           shift(w[9], 8) + (gz < 0 ? -32768 : gz >= 64 ? 32768 : 0)};
                    const IntVector relative{origin.x - camera_.x, origin.y - camera_.y, origin.z - camera_.z};
                    const int center_depth = shift(dot(relative, direction_), 8);
                    if (output_ == RenderOutput::feedback && w[19] >= 1000) { continue; }
                    if (output_ != RenderOutput::feedback && w[19] < 10000 && (w[1] & 0x400) != 0) {
                        Polygon line{};
                        const auto& parent = entities.at(w[23])->words;
                        const IntVector end{shift(parent[7], 8) - camera_.x, shift(parent[8], 8) - camera_.y,
                                            shift(parent[9], 8) - camera_.z};
                        int index = 0;
                        for (const auto point : {relative, end}) {
                            const int depth = shift(dot(point, direction_), 8) + projection_bias;
                            line[0] += depth;
                            line[10 + index] = depth < 1 ? screen_max_x : screen_center_x + dot(point, right_) / depth;
                            line[13 + index] = depth < 1 ? screen_max_y : screen_center_y - dot(point, up_) / depth;
                            ++index;
                        }
                        line[0] = shift(line[0], 1);
                        line[16] = 42;
                        line[20] = line[21] = line[22] = line[0] / 2;
                        enqueue(line);
                    }
                    if (w[19] >= 10000) {
                        const IntVector sprite_relative{relative.x,effect_height(origin.x,origin.y,origin.z) - camera_.y,relative.z};
                        const int depth = shift(dot(sprite_relative,direction_),8) + projection_bias;
                        if (depth <= 0 || (far_depth_ != original_draw_depth && depth >= far_depth_)) { continue; }
                        Polygon polygon{};
                        polygon[0] = depth;
                        polygon[20] = polygon[21] = polygon[22] = depth;
                        polygon[10] = screen_center_x + dot(sprite_relative, right_) / depth;
                        polygon[13] = screen_center_y - dot(sprite_relative, up_) / depth;
                        if (w[19] < 11000) {
                            const int size = std::clamp(projection_width_ * static_cast<int>(image_width) / frame_width_ * 21 / depth - 5, 0, 15);
                            polygon[16] = 45;
                            polygon[3] = ((w[19] - 10000) * 16 + 15 - size) * 735;
                        } else {
                            constexpr int sizes[]{15,10,35,40,23};
                            const auto size = sizes[std::clamp(w[19] - 11000, 0, 4)];
                            polygon[11] = projection_width_ * size / depth;
                            polygon[14] = projection_height_ * size / depth;
                            polygon[16] = 46;
                            polygon[3] = w[20] * 4096;
                        }
                        enqueue(polygon);
                        continue;
                    }
                    if (w[19] >= 1000) { throw std::runtime_error("Unsupported mission model"); }
                    if (center_depth <= -10 || center_depth >= far_depth_) {
                        continue;
                    }
                    const int center_x = dot(relative, right_) / (center_depth + projection_bias);
                    const int center_y = dot(relative, up_) / (center_depth + projection_bias);
                    const int horizontal_limit = projection_width_ + 20;
                    const int vertical_limit = screen_max_y - screen_min_y + 30;
                    if (center_x <= -horizontal_limit || center_x >= horizontal_limit || center_y <= -vertical_limit || center_y >= vertical_limit) {
                        continue;
                    }
                    if (player[22] != state_.player || actor_slot == sight) {
                        const std::array<int, 3> marker{(screen_center_x + center_x) * static_cast<int>(image_width) / frame_width_,
                                                       (screen_center_y - center_y) * static_cast<int>(image_height) / frame_height_,
                                                       std::clamp(shift(center_depth, 6) - 11, 0, 15)};
                        if (actor_slot == sight && sight != state_.player) { target_ = marker; }
                        if (!state_.objective_targets.empty() && actor_slot == state_.objective_targets.front().entity) { objective_ = marker; }
                    }
                    // Stagger distant model swaps across a grove without changing their positions.
                    const int lod_depth = !legacy_raster_ || fog_ == DistanceFog::haze
                        ? center_depth + static_cast<int>((unsigned(actor_slot) * 2654435761u) >> 24) - 128
                        : center_depth;
                    const auto replacement =
                        pack_ && directory_.count(10000 + static_cast<unsigned>(w[19]))
                            ? pack_->model(request_.level_file, static_cast<unsigned>(w[19]), scenery_,
                                           lod_depth)
                            : nullptr;
                    const auto& model_bytes = replacement ? replacement->data : bytes_;
                    const auto model = replacement ? 0 : state_.models[w[19]];
                    const auto model_word = [&](std::size_t offset) {
                        if (!replacement) {
                            return word(offset);
                        }
                        std::uint32_t value = 0;
                        for (unsigned i = 0; i < 4; ++i) {
                            value |= std::uint32_t{model_bytes.at(offset + i)} << (i * 8);
                        }
                        return static_cast<std::int32_t>(value);
                    };
                    const auto model_short = [&](std::size_t offset) {
                        return replacement ? static_cast<int>(
                                                 model_bytes.at(offset) |
                                                 (static_cast<unsigned>(model_bytes.at(offset + 1)) << 8))
                                           : short_word(offset);
                    };
                    const int vertex_count = model_word(model), face_count = model_word(model + 4),
                              normal_count = model_word(model + 8);
                    if (vertex_count <= 0 || vertex_count > 4096 || face_count < 0 || face_count > 4096 || normal_count < 0 || normal_count > 4096) {
                        throw std::runtime_error("Unsupported model dimensions");
                    }
                    if (output_ == RenderOutput::feedback) {
                        if ((w[1] & 0x20000) != 0) { frame_.consumed_hits.push_back(actor_slot); }
                        continue;
                    }
                    const int sin_pitch = sine(-w[14]), cos_pitch = cosine(-w[14]);
                    const int sin_roll = sine(-w[15]), cos_roll = cosine(-w[15]);
                    int sin_yaw = sine(-w[13]), cos_yaw = cosine(-w[13]);
                    if ((w[1] & 128) != 0 && !replacement) {
                        sin_yaw = -horizontal_right_.x;
                        cos_yaw = horizontal_right_.z;
                    }
                    std::vector<Point> vertices;
                    vertices.reserve(vertex_count);
                    for (int v = 0; v < vertex_count; ++v) {
                        const auto address = model + 32 + v * 16;
                        int x = model_word(address), y = model_word(address + 4), z = model_word(address + 8);
                        const int mode = model_word(address + 12);
                        if (mode != 1) {
                            const int pitched_y = shift(y * cos_pitch - z * sin_pitch, 8);
                            z = shift(z * cos_pitch + y * sin_pitch, 8);
                            const int rolled_x = shift(x * cos_roll - pitched_y * sin_roll, 8);
                            y = shift(pitched_y * cos_roll + x * sin_roll, 8);
                            x = rolled_x;
                        }
                        const auto world_x = shift(x * cos_yaw - z * sin_yaw, 8) + origin.x;
                        const auto world_z = shift(z * cos_yaw + x * sin_yaw, 8) + origin.z;
                        y += origin.y;
                        if (mode != 0) {
                            const auto floor = shift(surface_height_(world_x * 256, world_z * 256), 8);
                            if (mode == 1 || y < floor) {
                                y = floor;
                            }
                        }
                        y = effect_height(world_x,y,world_z);
                        const IntVector position{world_x - camera_.x, y - camera_.y, world_z - camera_.z};
                        Point point;
                        point.light = lighting_.sample(world_x, y, world_z);
                        if (!legacy_raster_ && detail_ >= terrain_detail_threshold) {
                            project_precise(point, world_x, y, world_z, 1);
                        } else {
                            point.depth = shift(dot(position, direction_), 8) + projection_bias;
                            if (point.depth > 0) {
                                point.x = screen_center_x + dot(position, right_) / point.depth;
                                point.y = screen_center_y - dot(position, up_) / point.depth;
                            }
                        }
                        if (point.depth < 1) {
                            point.x = screen_max_x;
                            point.y = screen_max_y;
                        }
                        vertices.push_back(point);
                    }
                    int lx = 147, ly = 147, lz = 147;
                    const int pitch_y = shift(ly * cosine(w[14]) - lz * sine(w[14]), 8);
                    lz = shift(lz * cosine(w[14]) + ly * sine(w[14]), 8);
                    const int roll_x = shift(lx * cosine320(w[15]) - pitch_y * sine320(w[15]), 8);
                    ly = shift(sine320(w[15]) * lx + cosine320(w[15]) * pitch_y, 8);
                    lx = shift(roll_x * cosine(w[13]) - lz * sine(w[13]), 8);
                    lz = shift(sine(w[13]) * roll_x + cosine(w[13]) * lz, 8);
                    std::vector<int> shades;
                    shades.reserve(normal_count);
                    const bool hit = (w[1] & 0x20000) != 0;
                    for (int normal = 0; normal < normal_count; ++normal) {
                        const auto address = model + model_word(model + 28) + normal * 12;
                        if (hit && presentation_.flashes == full_presentation_intensity) {
                            shades.push_back(127);
                            continue;
                        }
                        const int normal_shade =
                            std::min(std::max(shift(model_word(address) * lx + model_word(address + 4) * ly +
                                                        model_word(address + 8) * lz,
                                                    8),
                                              0) +
                                         model_word(model + 20),
                                     110);
                        shades.push_back(hit ? normal_shade + (127 - normal_shade) * presentation_.flashes /
                                                                  full_presentation_intensity
                                             : normal_shade);
                    }
                    if (hit) { frame_.consumed_hits.push_back(actor_slot); }
                    int min_depth = INT32_MAX, max_depth = INT32_MIN;
                    for (const auto& v : vertices) {
                        min_depth = std::min(min_depth, v.depth);
                        max_depth = std::max(max_depth, v.depth);
                    }
                    for (int face = 0; face < face_count; ++face) {
                        const auto address = model + model_word(model + 24) + face * 42;
                        Polygon polygon{};
                        polygon[3] = model_word(address + 24);
                        polygon[16] = model_bytes.at(address + 40);
                        const auto animation = (w[1] & 0x40000) != 0 ? state_.landscape_clock.water : state_.landscape_clock.water >> 2;
                        const int texture_scroll =
                            (model_bytes.at(address + 41) & 2) != 0 && (w[1] & 0x10000) == 0
                                ? static_cast<int>(animation & 3) * 16
                                : 0;
                        if (polygon[16] == 5) { polygon[3] = w[20]; }
                        for (int i = 0; i < 3; ++i) {
                            const auto& v = vertices.at(model_word(address + i * 4));
                            polygon[0] = std::max(polygon[0], v.depth);
                            polygon[4 + i] = model_short(address + 28 + i * 2);
                            polygon[7 + i] = model_short(address + 34 + i * 2) + texture_scroll;
                            polygon[10 + i] = v.x;
                            polygon[13 + i] = v.y;
                            polygon[20 + i] = v.depth;
                            polygon[23 + i] = v.light;
                            if (polygon[16] == 0 || polygon[16] == 2 || polygon[16] == 4) {
                                polygon[17 + i] = shades.at(model_word(address + 12 + i * 4));
                                if (replacement &&
                                    visibility_assets_->pack_masked_textures.count(polygon[3])) {
                                    constexpr int foliage_ambient = 75;
                                    polygon[17 + i] = std::max(foliage_ambient, polygon[17 + i]);
                                }
                            }
                        }
                        const auto area = (polygon[11] - polygon[10]) * (polygon[15] - polygon[13]) -
                                          (polygon[12] - polygon[10]) * (polygon[14] - polygon[13]);
                        if ((polygon[16] == 0 || polygon[16] == 40) && area <= 0) {
                            continue;
                        }
                        if (polygon[16] == 40) {
                            polygon[0] = max_depth;
                        }
                        if (polygon[16] == 5) { polygon[0] = min_depth; }
                        if (polygon[16] == 1) {
                            polygon[0] = area > 0 ? max_depth : min_depth;
                            const auto phase = static_cast<int>(state_.landscape_clock.rotor & rotor_phase_mask);
                            for (int i = 0; i < 3; ++i) {
                                constexpr int offsets[]{0, 85, 171};
                                polygon[4 + i] = shift(component(0, (phase + offsets[i]) * 2) * 36, 8) + 32;
                                polygon[7 + i] = shift(component(1, (phase + offsets[i]) * 2) * 36, 8) + 32;
                            }
                        }
                        enqueue(polygon);
                    }
                }
            }
        }
        frame_.polygons.reserve(queue.size() - 2);
        for (auto it = std::next(queue.begin()); it != std::prev(queue.end()); ++it) {
            frame_.polygons.emplace_back();
            std::copy_n(it->begin(), frame_.polygons.back().size(), frame_.polygons.back().begin());
            if ((*it)[16] == 45 || (*it)[16] == 46) { sprite(*it); }
            else if ((*it)[16] == 42) { line(*it); }
            else { triangle(*it); }
        }
    }

    void line(const WorldPolygon& polygon) {
        const int first = polygon[11] < polygon[10] ? 1 : 0, second = 1 - first;
        const int left = polygon[10 + first], right = polygon[10 + second];
        // Only the original planar raster carries the first y and aliases the next row.
        const int start = legacy_raster_ ? left : std::max(left, screen_min_x);
        const int end = std::min(right, screen_max_x + (legacy_raster_ ? 1 : 0));
        if (left > screen_max_x || start > end || (legacy_raster_ && right <= screen_min_x)) { return; }
        int y = polygon[13 + first] * 256;
        const int step = (polygon[13 + second] * 256 - y) / (right - left + 1);
        y += (start - left) * step;
        int previous = shift(y, 8);
        for (int x = start; x <= end; ++x) {
            y += step;
            if (x < screen_min_x) { continue; }
            const int current = shift(y, 8);
            int top = std::min(previous, current), bottom = std::max(previous, current);
            const int minimum_y = screen_min_y + 1;
            const int maximum_y = screen_max_y - 1;
            if (bottom < 0 || top >= static_cast<int>(frame_height_) || top >= bottom) { continue; }
            int count = bottom - top + 1;
            if (top < minimum_y) { count += top - minimum_y; top = minimum_y; }
            if (bottom > maximum_y) { count -= bottom - maximum_y; bottom = maximum_y; }
            for (const auto clip : columns_[x].clips) {
                if (clip.first >= polygon[0]) { continue; }
                if (clip.second < top) { count = 0; }
                if (clip.second < bottom) { count -= bottom - clip.second; }
                bottom = clip.second;
            }
            if (frame_.raster) {
                auto span = raster_column(RasterOp::solid,x,top,count);
                span.source = state_.line_colour;
                frame_.raster->append(span, {polygon[20] * depth_scale, 0});
            } else {
                for (int row = 0; row < count; ++row) {
                    const auto destination = static_cast<std::size_t>(top + row) * frame_width_ + x;
                    if (destination < frame_.pixels.size()) {
                        frame_.pixels[destination] = state_.line_colour;
                        put_depth(x, top + row, polygon[20] * depth_scale);
                    }
                }
            }
            previous = current;
        }
    }

    void sprite(const WorldPolygon& polygon) {
        const auto assets = frame_.raster ? frame_.raster->assets() : nullptr;
        if (assets ? assets->sprites_size == 0 || assets->flame_size == 0 : sprites_.empty() || flame_.empty()) { return; }
        const bool scaled_sprite = polygon[16] == 46;
        const int half_width =
            scaled_sprite ? polygon[11] : 10 * artwork_width(frame_.size) / static_cast<int>(image_width);
        const int half_height = scaled_sprite ? polygon[14] : 17 * frame_height_ / static_cast<int>(image_height);
        if (half_height == 0) { return; }
        const int left = polygon[10] - half_width, top = polygon[13] - half_height;
        const int right = std::min(polygon[10] + half_width, screen_max_x);
        const int bottom = polygon[13] + half_height;
        const int dx = 0x3fff / (half_width * 2 + 1), dy = 0x3f00 / (half_height * 2 + 1);
        int u = 0;
        for (int x = left; x <= right; ++x) {
            u += dx;
            if (x < screen_min_x) { continue; }
            int y1 = std::max(top, screen_min_y + 1), y2 = std::min(bottom, screen_max_y - 1);
            for (auto clip : columns_[x].clips) {
                if (clip.first >= polygon[0]) { continue; }
                if (clip.second < y1) { y2 = y1 - 1; }
                y2 = std::min(y2, clip.second);
            }
            int v = dy * (y1 - top);
            if (frame_.raster) {
                auto span = raster_column(scaled_sprite ? RasterOp::sprite_scaled : RasterOp::sprite,x,y1,y2-y1+1);
                span.source = -(static_cast<int>(scaled_sprite ? assets->flame : assets->sprites) + polygon[3]) - 1;
                span.table = static_cast<int>(directory_.at(109).offset);
                span.u = scaled_sprite ? u : (x-left) * 21 / (half_width * 2 + 1) * 35;
                span.v = scaled_sprite ? v : y1 - top;
                span.dv = scaled_sprite ? dy : 1;
                span.auxiliary = half_height * 2 + 1;
                frame_.raster->append(span, {polygon[20] * depth_scale, 0});
            } else {
                for (int y = y1; y <= y2; ++y) {
                    const auto address = polygon[3] + (scaled_sprite ? (u >> 8) + (v >> 8) * 64 : ((x - left) * 21 / (half_width * 2 + 1)) * 35 + (y - top) * 35 / (half_height * 2 + 1));
                    const auto code = scaled_sprite ? flame_.at(address) : sprites_.at(address);
                    auto& destination = frame_.pixels[y * frame_width_ + x];
                    destination = bytes_.at(directory_.at(109).offset + code * 256 + destination);
                    if (flame_opacity(code) != 0) {
                        put_depth(x, y, polygon[20] * depth_scale);
                    }
                    v += dy;
                }
            }
        }
    }

    void enhanced_shadow(const WorldPolygon& polygon) {
        std::array<ShadowVertex, 3> vertices{};
        for (int i = 0; i < 3; ++i) {
            auto& point = vertices[i];
            point.x = polygon[10 + i];
            point.y = polygon[13 + i];
            point.u = polygon[4 + i];
            point.v = polygon[7 + i];
            point.depth = polygon[20 + i];
        }
        const RasterRect clip{screen_min_x, screen_min_y + 1, screen_max_x - screen_min_x + 1,
                              screen_max_y - screen_min_y};
        shadow_columns(vertices, clip, [&](RasterSpan span, double depth) {
            for (const auto& crest : columns_[span.x].clips) {
                if (crest.first < depth) {
                    span.height = std::min(span.height, crest.second + 1 - span.y);
                }
            }
            if (span.height <= 0) {
                return;
            }
            if (detail_ < textured_shadow_detail_threshold) {
                span.operation = RasterOp::solid;
            } else {
                span.source = static_cast<int>(directory_.at(110).offset);
                span.table = static_cast<int>(directory_.at(500).offset);
            }
            if (frame_.raster) {
                frame_.raster->append(span);
                return;
            }
            for (int row = 0; row < span.height; ++row) {
                auto& pixel = frame_.pixels[(span.y + row) * frame_width_ + span.x];
                if (span.operation == RasterOp::solid) {
                    pixel = 0;
                    continue;
                }
                const int u = shift(span.u + row * span.du, 8) & 255;
                const int v = shift(span.v + row * span.dv, 8) & 255;
                const int mask = bytes_.at(span.source + v * 256 + u);
                pixel = bytes_.at(span.table + mask * 256 + pixel);
            }
        });
    }

    void triangle(const WorldPolygon& polygon) {
        if (!legacy_raster_ && polygon[16] == 40) {
            enhanced_shadow(polygon);
            return;
        }
        const auto type = detail_ < smooth_model_detail_threshold &&
                          (polygon[16] == 0 || polygon[16] == 2 || polygon[16] == 4) ? 0 : polygon[16];
        const bool flat = detail_ < smooth_model_detail_threshold ||
                          (polygon[17] == polygon[18] && polygon[17] == polygon[19]);
        const auto material =
            (type == 0 || type == 2 || type == 4) ? texture(polygon[3]) : std::pair<int, int>{};
        const bool cutout = pack_ && visibility_assets_->pack_masked_textures.count(polygon[3]) != 0;
        const bool masked = type == 4 || cutout;
        // Crossed foliage cards intersect the trunk at their centre. Give the crown
        // a little thickness without moving its fog or lighting samples.
        constexpr int canopy_radius = 6;
        const int bias = cutout ? canopy_radius * depth_scale : 0;
        int first = 0, last = 0;
        for (int i = 1; i < 3; ++i) {
            if (polygon[10 + i] <= polygon[10 + first]) {
                first = i;
            }
            if (polygon[10 + i] > polygon[10 + last]) {
                last = i;
            }
        }
        int second = (first + 1) % 3, third = (first + 2) % 3;
        const auto distance = [&](int a, int b) { return std::abs(polygon[10 + a] - polygon[10 + b]) + 1; };
        const auto scale = [&](int field) {
            if (field == 4 || field == 7) {
                if (type == 40) {
                    return 65536;
                }
                if (type == 1 || type == 5) {
                    return 32768;
                }
            }
            return 256;
        };
        const auto slope = [&](int a, int b, int field) { return (polygon[field + b] - polygon[field + a]) * scale(field) / distance(a, b); };
        if (slope(first, second, 13) < slope(first, third, 13)) {
            std::swap(second, third);
        }
        std::array<int, 6> top{}, bottom{}, top_step{}, bottom_step{}, middle_step{};
        constexpr int fields[]{13, 4, 7, 17, 20, 23};
        for (int i = 0; i < 6; ++i) {
            top[i] = bottom[i] = polygon[fields[i] + first] * scale(fields[i]);
            top_step[i] = slope(first, third, fields[i]);
            bottom_step[i] = slope(first, second, fields[i]);
            middle_step[i] = slope(second, third, fields[i]);
        }
        // Filtered rotors and shadows include column 320, aliasing column zero
        // of the next row in the original planar buffer.
        const int triangle_max_x = screen_max_x + (legacy_raster_ && (type == 1 || type == 40) ? 1 : 0);
        for (int x = polygon[10 + first]; x <= std::min(polygon[10 + last], triangle_max_x); ++x) {
            for (int i = 0; i < 6; ++i) {
                top[i] += top_step[i];
                bottom[i] += bottom_step[i];
            }
            if (x == polygon[10 + second]) {
                bottom_step = middle_step;
            }
            if (x == polygon[10 + third]) {
                for (int i = 0; i < 6; ++i) {
                    top_step[i] = -middle_step[i];
                }
            }
            if (x < screen_min_x || x > triangle_max_x) {
                continue;
            }
            int y1 = shift(top[0], 8), y2 = shift(bottom[0], 8);
            if (y1 >= y2 || (y1 < screen_min_y + 1 && y2 < screen_min_y + 1) || (y1 > screen_max_y - 1 && y2 >= screen_max_y - 1)) {
                continue;
            }
            int count = y2 + 2 - y1;
            const unsigned mapping_shift = type == 40 ? 8 : type == 1 || type == 5 ? 10 : 0;
            const int mapped_u1 = shift(top[1], mapping_shift);
            const int mapped_v1 = shift(top[2], mapping_shift);
            const int mapped_u2 = shift(bottom[1], mapping_shift);
            const int mapped_v2 = shift(bottom[2], mapping_shift);
            const int du = (mapped_u2 - mapped_u1) / count;
            const int dv = (mapped_v2 - mapped_v1) / count;
            const int ds = (bottom[3] - top[3]) / count;
            std::uint32_t uv = (static_cast<std::uint32_t>(mapped_v1) << 16) + mapped_u1;
            const std::uint32_t uv_step = (static_cast<std::uint32_t>(dv) << 16) + du;
            int shade = top[3];
            int depth = top[4];
            int glow = top[5];
            const int light_step = (bottom[5] - top[5]) / count;
            const int depth_step = (bottom[4] - top[4]) / count;
            int separate_u = mapped_u1, separate_v = mapped_v1;
            std::uint32_t rotor = static_cast<std::uint32_t>(mapped_v1 * 2048 + mapped_u1);
            const auto rotor_step = static_cast<std::uint32_t>(dv * 2048 + du);
            if (y1 < screen_min_y + 1) {
                const int clipped = screen_min_y + 1 - y1;
                count -= clipped;
                uv += uv_step * clipped;
                shade += ds * clipped;
                depth += depth_step * clipped;
                glow += light_step * clipped;
                separate_u += du * clipped;
                separate_v += dv * clipped;
                rotor += rotor_step * clipped;
                y1 = screen_min_y + 1;
            }
            if (y2 > screen_max_y - 1) {
                count -= y2 - (screen_max_y - 1);
                y2 = screen_max_y - 1;
            }
            // A whole-face crest test can hide the near edge of a pad or building.
            // Keep painter ordering for the DOS raster and background filters.
            const bool depth_test = mesh_depth_ && (type == 0 || type == 2 || type == 4);
            if (!depth_test) {
                for (auto clip : columns_[x].clips) {
                    if (clip.first >= polygon[0]) {
                        continue;
                    }
                    if (clip.second < y1) {
                        count = 0;
                    }
                    if (clip.second < y2) {
                        count -= y2 - clip.second;
                    }
                    y2 = clip.second;
                }
            }
            if (type != 0 && type != 1 && type != 2 && type != 4 && type != 5 && type != 40) {
                throw std::runtime_error("Unsupported polygon shader " + std::to_string(type) + " at mission tick " + std::to_string(state_.tick));
            }
            if (frame_.raster) {
                auto span = raster_column(RasterOp::textured,x,y1,count);
                if (type == 40) {
                    span.operation = detail_ < textured_shadow_detail_threshold ? RasterOp::solid : RasterOp::shadow;
                    span.source = span.operation == RasterOp::solid ? 0 : static_cast<int>(directory_.at(110).offset);
                    span.table = static_cast<int>(directory_.at(500).offset);
                    span.u = separate_u; span.v = separate_v; span.du = du; span.dv = dv;
                } else if (type == 1 || type == 5) {
                    span.operation = type == 1 ? RasterOp::rotor : RasterOp::flame;
                    span.source = type == 1 ? static_cast<int>(directory_.at(500).offset) + 8192 :
                        -(frame_.raster->assets()->flame + polygon[3] * 4096) - 1;
                    span.table = static_cast<int>(directory_.at(type == 1 ? 500 : 109).offset);
                    span.u = static_cast<std::int32_t>(rotor); span.du = static_cast<std::int32_t>(rotor_step);
                } else {
                    const bool separate = flat || type == 4;
                    span.operation = separate ? RasterOp::textured_separate : RasterOp::textured;
                    span.source = material.first;
                    span.table = material.second;
                    span.u = separate ? separate_u : static_cast<std::int32_t>(uv);
                    span.v = separate_v;
                    span.du = separate ? du : static_cast<std::int32_t>(uv_step); span.dv = dv;
                    const bool unlit_mask = type == 4;
                    span.shade = unlit_mask ? 100 * 256 : flat ? polygon[17] * 256 : shade;
                    span.ds = flat || unlit_mask ? 0 : ds;
                    if (depth_test) {
                        span.flags |= raster_depth_test;
                        span.auxiliary = depth - bias;
                        span.dauxiliary = depth_step;
                    }
                    if (masked) {
                        span.flags |= raster_masked_texel;
                    }
                }
                if ((type == 0 || type == 2 || type == 4) && lighting_.size() != 0) {
                    span.flags |= raster_warm_light;
                }
                frame_.raster->append(span, type == 40 ? RasterDepth{} : RasterDepth{depth, depth_step},
                                      {glow, light_step});
            } else {
                for (int i = 0; i < count && y1 + i < static_cast<int>(frame_height_); ++i) {
                    if (static_cast<std::size_t>(y1 + i) * frame_width_ + x >= frame_.pixels.size()) { break; }
                    auto& destination = frame_.pixels[(y1 + i) * frame_width_ + x];
                    const auto uv_address = ((uv >> 16) & 0x3f00) | ((uv >> 8) & 63);
                    if (type == 40) {
                        if (detail_ < textured_shadow_detail_threshold) { destination = 0; }
                        else {
                            const auto address = (shift(separate_v, 8) & 255) * 256 + (shift(separate_u, 8) & 255);
                            const auto mask = bytes_.at(directory_.at(110).offset + address);
                            destination = bytes_.at(directory_.at(500).offset + mask * 256 + destination);
                        }
                    } else if (type == 1 || type == 5) {
                        const auto packed = (rotor & 0xffff0000U) | ((rotor << 5) & 65535);
                        const auto mask = type == 1 ? bytes_.at(directory_.at(500).offset + 8192 + ((packed >> 10) & 4095)) :
                            flame_.at(polygon[3] * 4096 + ((packed >> 10) & 4095));
                        destination = bytes_.at(directory_.at(type == 1 ? 500 : 109).offset + mask * 256 + destination);
                        if ((type == 1 ? mask : flame_opacity(mask)) != 0) {
                            put_depth(x, y1 + i, depth);
                        }
                    } else {
                        const auto address = type == 4 || flat ?
                            ((shift(separate_v, 8) & 63) * 256 + (shift(separate_u, 8) & 63)) : static_cast<int>(uv_address);
                        const auto sample = texel(static_cast<std::size_t>(material.first) + address);
                        const auto offset = (y1 + i) * frame_width_ + x;
                        const int z = std::clamp(depth - bias, 1, 65536 * depth_scale - 1);
                        if ((!masked || sample != 0) && (!depth_test || z <= visibility_[offset])) {
                            if (depth_test) {
                                visibility_[offset] = z;
                            }
                            const auto intensity = type == 4 ? 100
                                                   : detail_ < smooth_model_detail_threshold
                                                       ? polygon[17]
                                                       : std::clamp(shift(shade, 8), 0, 127);
                            const auto filter = material.second;
                            destination =
                                pack_ ? visibility_assets_->level.at(filter + intensity * 256 + sample)
                                      : bytes_.at(filter + intensity * 256 + sample);
                            destination = lit_pixel(destination, glow);
                            put_depth(x, y1 + i, depth);
                        }
                    }
                    glow += light_step;
                    uv += uv_step;
                    separate_u += du;
                    separate_v += dv;
                    rotor += rotor_step;
                    shade += ds;
                    depth += depth_step;
                }
            }
        }
    }

    SceneryQuality scenery_ = SceneryQuality::original;
    std::shared_ptr<const AssetPack> pack_;
    const EntityState* rotor_ = nullptr;
    const CombatEffects* effects_;
    LightField lighting_;
    CombatEffectQuality effect_quality_ = CombatEffectQuality::original;
    double effect_interpolation_ = 1.0;
    const MissionState& state_;
    const FrontendState& request_;
    const std::vector<std::uint8_t>& bytes_;
    const std::map<std::uint32_t, Resource>& directory_;
    const std::function<int(int, int)>& height_;
    const std::function<int(int, int)>& surface_height_;
    Resource terrain_bank_{};
    std::size_t water_offset_ = 0, height_offset_ = 0, texture_offset_ = 0;
    bool mesh_depth_ = false;
    std::vector<int> visibility_;
    MissionFrame frame_;
    RenderOutput output_ = RenderOutput::pixels;
    DistanceFog fog_ = DistanceFog::off;
    TerrainFilter filter_ = TerrainFilter::point;
    bool depth_enabled_ = false;
    FogRange fog_range_{};
    std::shared_ptr<const RasterAssets> visibility_assets_;
    int screen_min_x = 0, screen_max_x = 319, screen_min_y = -1, screen_max_y = 399;
    int projection_width_ = 319, detail_ = 240;
    PresentationOptions presentation_;
    IntVector camera_{}, direction_{}, right_{}, up_{}, horizontal_right_{};
    Vector forward_{}, precise_right_{}, precise_up_{};
    MapPoint horizontal_{}, vertical_{};
    std::vector<Column> columns_;
    int frame_width_ = static_cast<int>(image_width), frame_height_ = static_cast<int>(image_height);
    int screen_center_x = 159, screen_center_y = 199, projection_height_ = 531;
    int far_depth_ = original_draw_depth, object_radius_ = 3;
    bool legacy_raster_ = true;
    std::array<int,64> water_x_{}, water_y_{};
    Point scratch_{};
    std::vector<std::uint8_t> flame_, sprites_, hud_;
    Camera local_camera_;
    Camera* retained_ = nullptr;
    std::array<int, 3> target_{0, 0, -1}, objective_{0, 0, -1};
};

}

std::shared_ptr<const RasterAssets> make_raster_assets(const std::vector<std::uint8_t>& bytes,
    const std::map<std::uint32_t,Resource>& directory,const Archive* globals, std::size_t sequence_offset) {
    auto assets = std::make_shared<RasterAssets>();
    assets->level = bytes;
    assets->alpha = static_cast<int>(directory.at(108).offset);
    assets->effects_blend = static_cast<int>(directory.at(109).offset);
    assets->water = static_cast<int>(directory.at(12000).offset) + 0x8100;
    if (globals) {
        const auto add = [&](unsigned resource,int& offset,std::size_t& size) {
            const auto data = globals->load(resource);
            offset = static_cast<int>(assets->extra.size()); size = data.size();
            assets->extra.insert(assets->extra.end(),data.begin(),data.end());
        };
        add(504,assets->flame,assets->flame_size);
        add(505,assets->sprites,assets->sprites_size);
        add(506,assets->hud,assets->hud_size);
    }
    std::array<std::uint8_t, palette_bytes> palette{};
    std::copy_n(bytes.begin() + directory.at(11003).offset, palette.size(), palette.begin());
    const auto add_blend = [&](std::array<int, 3> target) {
        int best = 0, error = INT32_MAX;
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
        const int offset = static_cast<int>(assets->extra.size());
        const auto table = make_blend_palette(palette, target, static_cast<std::uint8_t>(best));
        assets->extra.insert(assets->extra.end(), table.begin(), table.end());
        return offset;
    };
    const auto presentation = globals ? mission_presentation(*globals, sequence_offset) : MissionPresentation{};
    if (presentation.fog) {
        assets->fog = add_blend(*presentation.fog);
    } else {
        assets->fog = static_cast<int>(assets->extra.size());
        const auto fog = make_fog_palette(palette);
        assets->extra.insert(assets->extra.end(), fog.begin(), fog.end());
    }
    assets->effects_dust = add_blend({24, 19, 12});
    assets->effects_wash = add_blend({43, 36, 24});
    assets->effects_spray = add_blend({44, 51, 52});
    assets->lighting = static_cast<int>(assets->extra.size());
    const auto lighting = make_light_palette(palette);
    assets->extra.insert(assets->extra.end(), lighting.begin(), lighting.end());
    return assets;
}

MissionFrame render_mission(const MissionState& state, const FrontendState& request,
                            const std::vector<std::uint8_t>& bytes,
                            const std::map<std::uint32_t, Resource>& directory,
                            const std::function<std::int32_t(std::int32_t, std::int32_t)>& height,
                            const Archive* globals, Camera* camera, RenderTiming timing,
                            const std::function<std::int32_t(std::int32_t, std::int32_t)>& surface_height,
                            std::shared_ptr<const RasterAssets> assets, const CombatEffects* effects,
                            const CombatLighting* lighting, std::shared_ptr<RasterScene> previous) {
    return Renderer(state, request, bytes, directory, height, globals, camera, timing, surface_height,
                    std::move(assets), effects, lighting, std::move(previous))
        .render();
}
}
