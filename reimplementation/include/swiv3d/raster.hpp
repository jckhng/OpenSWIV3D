#pragma once

#include "swiv3d/render_options.hpp"

#include <array>
#include <memory>
#include <map>
#include <optional>
#include <set>

namespace swiv3d::detail {

enum class RasterOp : std::int32_t {
    terrain,
    terrain_flat,
    textured,
    textured_separate,
    rotor,
    flame,
    shadow,
    sprite,
    sprite_scaled,
    solid,
    lookup,
    fog,
    particle_sprite,
    particle_solid,
    terrain_perspective
};

enum class RasterDirection { down, up };

constexpr int raster_reverse_rows = 1;
constexpr int raster_masked_texel = 2;
constexpr int raster_video_group = 4;
constexpr int raster_particle_clip = 8;
constexpr int raster_warm_light = 16;
// Enhanced opaque geometry only. Models carry 24.8 depth in auxiliary/dauxiliary.
constexpr int raster_depth_test = 32;
constexpr int raster_bilinear = 64;
constexpr int raster_mipmapped = 128;
// Allow ground decals to span the fixed mesh diagonal without cutting into it.
constexpr int terrain_depth_bias = 32;

struct RasterRect {
    int x = 0, y = 0, width = 0, height = 0;
};

// Four integer vertex attributes form the CPU/GLES raster-command contract.
struct RasterSpan {
    int x = 0, y = 0, width = 1, height = 0;
    RasterOp operation = RasterOp::solid;
    int source = 0, table = 0, flags = 0;
    int u = 0, v = 0, shade = 0, auxiliary = 0;
    int du = 0, dv = 0, ds = 0, dauxiliary = 0;
};
static_assert(sizeof(RasterSpan) == 16 * sizeof(std::int32_t), "Raster attribute layout changed");

// Particle commands use u/v/du/dv for clip bounds and shade for opacity.
// Solid chips pack palette index/thickness in source, length in table and
// rotation in ds/dauxiliary. Dust and sprites use blend tables and shape metadata.
struct RasterDepth {
    int value = 0, step = 0; // Camera-space depth in 24.8 fixed point.
};
enum class RasterDepthMode { none, camera };
struct RasterLight {
    int value = 0, step = 0;
};
enum class RasterLightMode { none, warm };

struct RasterAssets {
    std::vector<std::uint8_t> level, extra;
    std::map<unsigned, std::pair<int, int>> pack_textures;
    std::set<unsigned> pack_masked_textures;
    bool pack_applied = false;
    int flame = 0, sprites = 0, hud = 0;
    std::size_t flame_size = 0, sprites_size = 0, hud_size = 0;
    int alpha = 0, water = 0, fog = 0, effects_blend = 0, effects_dust = 0;
    int effects_wash = 0, effects_spray = 0, lighting = 0;
    int terrain_blends = 0, terrain_mips = 0;
};

struct RasterBatch {
    std::size_t first = 0, count = 0;
    bool background = false;
    RasterRect bounds;
};

// Independent screen columns contain only clipped, opaque perspective spans.
struct TerrainBatch {
    std::vector<RasterSpan> spans;
    std::vector<RasterDepth> depths;
    std::vector<RasterLight> lights;
};

class RasterScene {
public:
    RasterScene(FrameSize size, std::shared_ptr<const RasterAssets> assets,
                RasterDepthMode depth = RasterDepthMode::none,
                RasterLightMode lighting = RasterLightMode::none, std::shared_ptr<RasterScene> previous = {});
    void append(RasterSpan span, RasterDepth depth = {}, RasterLight light = {});
    void append_terrain(const TerrainBatch& batch, int left, int right);
    void finish();
    void solid(RasterRect bounds, std::uint8_t colour);
    void lookup(RasterRect bounds, std::uint8_t code, int table, std::optional<int> source_x = {});

    FrameSize size() const { return size_; }
    const std::shared_ptr<const RasterAssets>& assets() const { return assets_; }
    const std::vector<RasterSpan>& spans() const { return spans_; }
    const std::vector<RasterBatch>& batches() const { return batches_; }
    RasterDepthMode depth_mode() const {
        return depth_mode_;
    }
    const std::vector<RasterDepth>& depths() const {
        return depths_;
    }
    const std::vector<RasterLight>& lights() const {
        return lights_;
    }
    std::array<int, 64> water_x{}, water_y{};
    bool water = false;

private:
    RasterRect clipped(RasterRect rectangle) const;
    // Batch bookkeeping operates on clipped rectangles.
    bool overlaps(RasterRect rectangle) const;
    void mark(RasterRect rectangle);
    void include(RasterRect rectangle);

    RasterLightMode light_mode_;
    std::vector<RasterLight> lights_;
    RasterDepthMode depth_mode_;
    std::vector<RasterDepth> depths_;
    FrameSize size_;
    std::shared_ptr<const RasterAssets> assets_;
    std::vector<RasterSpan> spans_;
    std::vector<RasterBatch> batches_;
    std::vector<std::uint16_t> written_;
    std::uint16_t generation_ = 1;
    RasterBatch pending_;
};

}
