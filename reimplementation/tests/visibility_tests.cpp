#include "../src/visibility.hpp"
#include "../src/repair_guide.hpp"
#include "../src/terrain_sampling.hpp"
#include "../src/shadow.hpp"
#include "../src/mission_render.hpp"
#include "../src/input_script.hpp"
#include "../src/state_types.hpp"
#include "../src/suspend.hpp"
#include <chrono>
#include <climits>
#include <fstream>
#include <iostream>
#include <numeric>

namespace {
using namespace swiv3d;
using namespace swiv3d::detail;
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
std::vector<std::uint8_t> state_bytes(MissionState state) {
    std::vector<std::uint8_t> bytes;
    StateArchive archive(bytes, StateMode::save);
    archive(state);
    return bytes;
}
void shadow_edges() {
    const ShadowVertex a{0, 0, 0, 0, 100}, b{12, 0, 12, 0, 112}, c{12, 12, 12, 12, 112}, d{0, 12, 0, 12, 100};
    const RasterRect clip{2, 1, 8, 10};
    for (int diagonal : {0, 1}) {
        std::array<int, 144> coverage{};
        const auto draw = [&](const RasterSpan& span, double depth) {
            require(depth == 100.5 + span.x, "Shadow occlusion used a face-wide depth");
            for (int i = 0; i < span.height; ++i) {
                const int x = span.x, y = span.y + i;
                require(x >= 2 && x < 10 && y >= 1 && y < 11, "Shadow exceeded clip bounds");
                require(span.u + i * span.du == x * 256 + 128 && span.v + i * span.dv == y * 256 + 128,
                        "Shadow samples moved across a shared edge");
                ++coverage.at(y * 12 + x);
            }
        };
        if (diagonal == 0) {
            shadow_columns({a, b, c}, clip, draw);
            shadow_columns({a, c, d}, clip, draw);
        } else {
            shadow_columns({a, b, d}, clip, draw);
            shadow_columns({b, c, d}, clip, draw);
        }
        shadow_columns({a, b, b}, clip, draw);
        require(std::count(coverage.begin(), coverage.end(), 1) == clip.width * clip.height,
                "Shadow left gaps or darkened its diagonal twice");
    }
}
void repair_navigation() {
    MissionState state{};
    EntityState player{};
    player.words[2] = 199;
    player.words[7] = player.words[9] = 32 * 256;
    state.flight.control = PlayerControl::normal;
    state.flight.craft = CraftKind::helicopter;
    auto pickup = [](int slot, int x, int type) {
        EntityState actor{};
        actor.slot = slot;
        auto& w = actor.words;
        w[1] = 1;
        w[7] = (64 * x + 32) * 256;
        w[9] = 32 * 256;
        w[21] = type;
        w[26] = static_cast<int>(Behavior::pickup);
        return actor;
    };
    state.entities = {pickup(1, 0, 1107), pickup(2, 511, 1100), pickup(3, 4, 1101)};
    std::vector<std::uint8_t> heights(map_side * map_side), textures(heights.size(), 4);
    RepairNavigator navigator;
    const auto find = [&] { return navigator.locate(state, player, heights.data(), textures.data()); };
    require(!find(), "Guide shown above 40 percent");
    player.words[2] = 198;
    const auto seam = find();
    require(seam && seam->target == 2 && seam->dx == -64 && !seam->critical, "Wrong repair across map seam");
    player.words[2] = 100;
    require(!find().value().critical, "Premature critical warning");
    player.words[2] = 99;
    state.water_flags = 2;
    textures[511] = 0;
    state.flight.craft = CraftKind::buggy;
    const auto dry = find();
    require(dry && dry->target == 3 && dry->critical && dry->dx > 0 && dry->dz == 0, "Buggy routed into water");
    state.flight.craft = CraftKind::skimmer;
    require(find().value().target == 2, "Skimmer refused water");
    state.entities[1].words[20] = 1;
    require(find().value().target == 3, "Guide retained collected repair");
    state.entities[2].words[26] = static_cast<int>(Behavior::none);
    require(!find(), "Guide revealed hidden repair");
    state.entities[2] = pickup(4, 1, 1102);
    heights[1] = 100;
    state.flight.craft = CraftKind::buggy;
    std::fill(textures.begin() + 2, textures.end(), 0);
    require(!find(), "Guide indicated an unreachable repair");
    state.flight.craft = CraftKind::helicopter;
    require(find().value().target == 4, "Missing overcharge pickup");
    state.flight.control = PlayerControl::disabled;
    require(!find(), "Guide shown during autopilot");
    state.flight.control = PlayerControl::normal;
    player.words[2] = 0;
    require(!find(), "Guide shown after death");
    player.words[2] = 496;
    require(!find(), "Guide persisted after recovery");
}

void units() {
    repair_navigation();
    shadow_edges();
    {
        const int near = terrain_reciprocal_scale / 256, far = terrain_reciprocal_scale / 1024;
        const int middle = (near + far) / 2;
        require((terrain_address(256 * far / 2, 0, 0, middle) & 63) == 12 && terrain_depth(middle) == 409,
                "Terrain interpolation is affine instead of perspective-correct");
        for (int divisor : {1, 4, 127, near, far, terrain_reciprocal_scale}) {
            for (int value : {INT_MIN, -divisor - 1, -divisor, -divisor + 1, -1, 0, 1, divisor, INT_MAX}) {
                const auto expected = value / divisor - (value % divisor < 0 ? 1 : 0);
                require(terrain_quotient(value, divisor) == expected, "Terrain coordinate rounded toward zero");
            }
        }
        for (int row = 0; row < 96; ++row) {
            const auto sampled = terrain_address(62 * near - row * near / 8, 0, 1024 * near, near);
            require((sampled & 0x1f000) == 0x10000,
                    "Decreasing terrain U leaked into its material bank");
        }
        require((terrain_address(-4 * near, 0, 0, near) & 63) == 63,
                "Terrain UVs failed across a negative map coordinate");
    }
    for (auto distance : {DrawDistance::original, DrawDistance::extended, DrawDistance::maximum}) {
        const auto range = fog_range(distance);
        const auto haze = fog_range(draw_limits(distance).depth, DistanceFog::haze);
        require(haze.start < range.start && haze.end < draw_limits(distance).depth,
                "Haze failed to soften the transition to the far plane");
        require(range.start > 0 && range.end < draw_limits(distance).depth,
                "Fog does not hide the far cutoff");
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                int previous = 0;
                for (int z = 0; z <= draw_limits(distance).depth; ++z) {
                    const auto level = fog_level(z, range, x, y);
                    require(level >= previous && level >= 0 && level <= fog_levels,
                            "Fog is discontinuous or out of range");
                    previous = level;
                }
                require(fog_level(range.start, range, x, y) == 0 &&
                            fog_level(range.end, range, x, y) == fog_levels,
                        "Fog endpoints changed");
            }
        }
    }
    std::array<std::uint8_t, palette_bytes> palette{};
    for (int colour = 0; colour < 256; ++colour) {
        for (int channel = 0; channel < 3; ++channel) {
            palette[colour * 3 + channel] = static_cast<std::uint8_t>(colour / 4);
        }
    }
    const auto table = make_fog_palette(palette);
    for (int colour = 0; colour < 256; ++colour) {
        require(table[colour] == colour && table[fog_levels * 256 + colour] == 0,
                "Fog palette lost exact endpoints");
    }
    auto assets = std::make_shared<RasterAssets>();
    RasterScene groups({8, 8}, assets);
    groups.lookup({-1, 0, 3, 2}, 1, 0);
    groups.lookup({6, 0, 3, 2}, 2, 0, 0);
    groups.lookup({4, 0, 2, 2}, 3, 0);
    groups.finish();
    require(groups.batches().size() == 2 && groups.batches()[1].count == 2 &&
                groups.batches()[1].bounds.x == 0 && groups.batches()[1].bounds.width == 8,
            "Clipped video reads lost the preceding write or exceeded the framebuffer");
    RasterScene rollover({2, 1}, assets);
    for (unsigned i = 0; i < 65536; ++i) {
        rollover.lookup({0, 0, 1, 1}, 1, 0);
    }
    rollover.finish();
    require(rollover.batches().size() == 65536, "Wrapped raster generations merged dependent draws");
    RasterScene scene({8, 8}, assets, RasterDepthMode::camera);
    RasterSpan span;
    span.width = 4;
    span.height = 4;
    scene.append(span, {100 * depth_scale, depth_scale});
    span.height = 0;
    scene.append(span, {999, 999});
    scene.solid({0, 0, 1, 1}, 7);
    scene.finish();
    require(scene.spans().size() == 2 && scene.depths().size() == 2 &&
                scene.depths()[0].value == 100 * depth_scale && scene.depths()[1].value == 0 &&
                scene.batches().size() == 2 && scene.batches()[1].background,
            "Depth sidecar lost span alignment or overlay ordering");
    auto retained = std::make_shared<RasterScene>(FrameSize{8, 8}, assets, RasterDepthMode::camera);
    retained->solid({1, 1, 2, 2}, 4);
    retained->finish();
    RasterScene separate({8, 8}, assets, RasterDepthMode::none, RasterLightMode::none, retained);
    require(retained->spans().size() == 1 && retained->depths().size() == 1 && separate.spans().empty(),
            "An outstanding frame lost its commands to a later render");
    const auto storage = retained->spans().data();
    RasterScene reused({8, 8}, assets, RasterDepthMode::none, RasterLightMode::none, std::move(retained));
    reused.lookup({1, 1, 2, 2}, 3, 0);
    reused.lookup({4, 4, 2, 2}, 4, 0);
    reused.finish();
    require(reused.spans().data() == storage && reused.depths().empty() && reused.batches().size() == 1,
            "Recycled raster storage retained stale depth or overlap data");
    RasterScene bands({8, 8}, assets, RasterDepthMode::camera, RasterLightMode::warm);
    bands.solid({0, 0, 8, 8}, 4);
    TerrainBatch band;
    RasterSpan terrain;
    terrain.operation = RasterOp::terrain_perspective;
    terrain.flags = raster_depth_test;
    terrain.height = 8;
    band.spans.push_back(terrain);
    band.depths.push_back({100 * depth_scale, 0});
    bands.append_terrain(band, 0, 4);
    band.spans.front().x = 4;
    band.lights.push_back({10, 2});
    bands.append_terrain(band, 4, 8);
    bands.lookup({0, 0, 8, 8}, 1, 0);
    bands.finish();
    require(bands.batches().size() == 3 && bands.batches()[1].count == 2 &&
                !bands.batches()[1].background && bands.batches()[2].background &&
                bands.depths().size() == 4 && bands.depths()[2].value == 100 * depth_scale &&
                bands.lights().size() == 4 && bands.lights()[1].value == 0 && bands.lights()[2].value == 10,
            "Terrain bands lost depth, lighting or background ordering");
    RasterScene original({8, 8}, assets);
    original.solid({0, 0, 1, 1}, 1);
    require(original.depths().empty(), "Default rendering allocated depth commands");
}
void image(const MissionFrame& frame, const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << frame.size.width << ' ' << frame.size.height << "\n255\n";
    for (auto pixel : frame.pixels) {
        for (unsigned channel = 0; channel < 3; ++channel) {
            const auto value = frame.palette[pixel * 3 + channel];
            out.put(static_cast<char>((value << 2) | (value >> 4)));
        }
    }
    require(static_cast<bool>(out), "Cannot write visibility capture");
}
void resources(const std::filesystem::path& game, const std::filesystem::path& startup,
               const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output), "Visibility output must be fresh");
    std::ofstream measurements(output / "measurements.csv");
    measurements << "scene,heading,width,height,distance,fog,software_ms,command_ms,spans,batches,background_"
                    "pixels,depth_bytes\n";
    for (bool demo : {true, false}) {
        auto session = demo ? start_frontend(game) : start_mission(game, startup);
        if (demo) {
            complete_cutscene(session, CutsceneEnd::skipped);
        }
        render_session(session);
        RenderTiming feedback;
        feedback.output = RenderOutput::feedback;
        feedback.cheats_unlocked = true;
        feedback.shortcut_keys[0x3f] = true;
        for (int heading = 0; heading < 3; ++heading) {
            if (heading != 0) {
                for (int step = 0; step < 16; ++step) {
                    session.mission->render(session.globals, feedback);
                }
            }
            auto settle = feedback;
            settle.shortcut_keys = {};
            for (unsigned frame = 0; frame < 32; ++frame) {
                session.mission->render(session.globals, settle);
            }
            for (auto resolution :
                 {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960}) {
                if (heading != 0 && resolution == RenderResolution::r1280x960) {
                    continue;
                }
                for (auto distance :
                     {DrawDistance::original, DrawDistance::extended, DrawDistance::maximum}) {
                    for (auto fog : {DistanceFog::off, DistanceFog::on}) {
                        RenderTiming timing;
                        timing.pass = RenderPass::preview;
                        timing.resolution = resolution;
                        timing.draw_distance = distance;
                        timing.fog = fog;
                        const auto before = state_bytes(session.mission->state());
                        auto frame = render_session(session, timing); // Warm caches before timing.
                        const auto first = std::chrono::steady_clock::now();
                        constexpr unsigned samples = 6;
                        for (unsigned sample = 0; sample < samples; ++sample) {
                            frame = render_session(session, timing);
                        }
                        const auto middle = std::chrono::steady_clock::now();
                        timing.output = RenderOutput::commands;
                        auto commands = render_session(session, timing);
                        const auto warm = std::chrono::steady_clock::now();
                        for (unsigned sample = 0; sample < samples; ++sample) {
                            commands = render_session(session, timing);
                        }
                        commands.raster->finish();
                        const auto last = std::chrono::steady_clock::now();
                        require(before == state_bytes(session.mission->state()),
                                "Visibility changed gameplay state");
                        const bool enabled = fog == DistanceFog::on;
                        require(frame.depth.empty() != enabled &&
                                    commands.raster->depths().empty() != enabled,
                                "Visibility depth allocation disagrees with its setting");
                        require(!enabled || std::count_if(frame.depth.begin(), frame.depth.end(),
                                                          [](auto z) { return z > 0; }) > 1000,
                                "World depth is empty");
                        std::size_t background = 0;
                        for (const auto& batch : commands.raster->batches()) {
                            if (batch.background) {
                                background +=
                                    static_cast<std::size_t>(batch.bounds.width) * batch.bounds.height;
                            }
                        }
                        require(frame.camera_controls[1] == heading * 96,
                                "Fixed visibility heading was suppressed");
                        const auto size = frame.size;
                        measurements << (demo ? "demo" : "mission") << ',' << heading * 96 << ','
                                     << size.width << ',' << size.height << ',' << static_cast<int>(distance)
                                     << ',' << enabled << ','
                                     << std::chrono::duration<double, std::milli>(middle - first).count() /
                                            samples
                                     << ','
                                     << std::chrono::duration<double, std::milli>(last - warm).count() /
                                            samples
                                     << ',' << commands.raster->spans().size() << ','
                                     << commands.raster->batches().size() << ',' << background << ','
                                     << frame.depth.size() * sizeof(std::uint16_t) << '\n';
                        if (resolution == RenderResolution::r640x480) {
                            const auto name = std::string(demo ? "demo-" : "mission-") +
                                              std::to_string(heading * 96) + "-" +
                                              std::to_string(static_cast<int>(distance)) + "-" +
                                              std::to_string(enabled);
                            image(frame, output / (name + ".ppm"));
                        }
                    }
                }
            }
        }
    }
    auto reference = start_mission(game, startup), session = start_mission(game, startup);
    render_session(reference);
    render_session(session);
    RenderTiming cache;
    cache.pass = RenderPass::preview;
    cache.output = RenderOutput::commands;
    render_session(reference, cache);
    render_session(session, cache);
    for (unsigned tick = 0; tick < 120; ++tick) {
        KeyboardState keys{};
        keys[0xc8] = tick % 40 < 20;
        keys[0xcd] = tick % 60 < 15;
        keys[0x39] = tick % 20 < 12;
        advance_session(reference, keys);
        advance_session(session, keys);
        const auto expected = render_session(reference), actual = render_session(session);
        require(expected.pixels == actual.pixels &&
                    state_bytes(reference.mission->state()) == state_bytes(session.mission->state()),
                "Visibility previews changed the next committed frame or activation state");
        for (auto distance : {DrawDistance::original, DrawDistance::extended, DrawDistance::maximum}) {
            RenderTiming preview;
            preview.pass = RenderPass::preview;
            preview.fog = distance == DrawDistance::maximum ? DistanceFog::haze : DistanceFog::on;
            preview.terrain_filter = distance == DrawDistance::original ? TerrainFilter::point
                                   : distance == DrawDistance::extended ? TerrainFilter::bilinear
                                                                         : TerrainFilter::mipmapped;
            preview.draw_distance = distance;
            preview.resolution = RenderResolution::r640x480;
            render_session(session, preview);
        }
        require(mix_session_device(reference, 1200) == mix_session_device(session, 1200),
                "Visibility changed controlled audio");
    }
    // Warm the same derived cache before comparing all private retained fields.
    RenderTiming warm;
    warm.pass = RenderPass::preview;
    warm.output = RenderOutput::commands;
    render_session(reference, warm);
    render_session(session, warm);
    RenderTiming depth;
    depth.pass = RenderPass::preview;
    depth.depth = DepthOutput::world;
    RenderTiming original;
    original.pass = RenderPass::preview;
    const auto colour = render_session(session, original), with_depth = render_session(session, depth);
    require(colour.pixels == with_depth.pixels && !with_depth.depth.empty(),
            "Independent world depth changed indexed colours");
    depth.resolution = RenderResolution::r640x480;
    depth.draw_distance = DrawDistance::maximum;
    const auto point = render_session(session, depth);
    depth.terrain_filter = TerrainFilter::bilinear;
    const auto linear = render_session(session, depth);
    depth.terrain_filter = TerrainFilter::mipmapped;
    const auto filtered = render_session(session, depth);
    require(point.depth == linear.depth && linear.depth == filtered.depth &&
                point.pixels != linear.pixels && linear.pixels != filtered.pixels,
            "Filtering was inactive or moved terrain geometry");
    save_suspend(reference, output / "reference.os3");
    save_suspend(session, output / "previewed.os3");
    std::ifstream a(output / "reference.os3", std::ios::binary),
        b(output / "previewed.os3", std::ios::binary);
    require(std::vector<char>((std::istreambuf_iterator<char>(a)), {}) ==
                std::vector<char>((std::istreambuf_iterator<char>(b)), {}),
            "Visibility changed private retained state");
    std::cout
        << "120 committed frames and 360 fog previews preserve full state, next frame and controlled PCM\n";
}
void plane(const std::filesystem::path& game, const std::filesystem::path& startup,
           const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output), "Terrain plane output must be fresh");
    auto session = start_mission(game, startup);
    render_session(session);
    auto state = session.mission->state();
    auto request = session.mission->request();
    request.water = 0;
    state.ground_effects.active = no_entity;
    state.lighting.fill(0);
    for (auto& actor : state.entities) {
        actor.words[19] = 0;
        if (actor.slot == state.player) {
            actor.words[8] = 200 * 256;
            actor.words[14] = actor.words[15] = 0;
        }
    }
    auto path = game / request.level_file;
    path.replace_extension(".SLV");
    const auto archive = Archive::open(path);
    std::vector<std::uint8_t> original;
    std::map<std::uint32_t, Resource> directory;
    for (const auto& entry : archive.resources()) {
        directory.emplace(entry.id, entry);
        original.resize(std::max(original.size(), std::size_t(entry.offset) + entry.size));
        const auto data = archive.load(entry.id);
        std::copy(data.begin(), data.end(), original.begin() + entry.offset);
    }
    // Alternate peaks and valleys so a missing map row is visible in depth even with fog.
    for (int z = 0; z < map_side; ++z) {
        for (int x = 0; x < map_side; ++x) {
            original[directory.at(100).offset + z * map_side + x] = ((x + z) & 1) * 8;
        }
    }
    RenderTiming sweep;
    sweep.resolution = RenderResolution::r1280x720;
    sweep.depth = DepthOutput::world;
    sweep.pass = RenderPass::preview;
    const auto floor_height = [](int, int) { return 0; };
    // A banked view projects adjacent cells into the same column out of row order.
    std::size_t holes = 0, worst = 0;
    auto coverage = sweep;
    coverage.draw_distance = DrawDistance::maximum;
    for (int yaw : {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 480}) {
        const double angle = yaw * std::acos(-1.0) / 256;
        Camera camera;
        camera.position = {16395, 320, 16397};
        camera.target = {16395 + static_cast<float>(550 * std::sin(angle)), 110,
                         16397 + static_cast<float>(550 * std::cos(angle))};
        for (float tilt : {-0.4f, 0.0f, 0.4f}) {
            camera.tilt = tilt;
            const auto frame = render_mission(state, request, original, directory, floor_height,
                                              &session.globals, &camera, coverage);
            std::size_t gaps = 0;
            for (int x = 0; x < frame.size.width; ++x) {
                bool ground = false;
                for (int y = 0; y < frame.size.height; ++y) {
                    const auto z = frame.depth[y * frame.size.width + x];
                    if (ground && z == 0) {
                        ++gaps;
                    }
                    ground = ground || z != 0;
                }
            }
            holes += gaps;
            if (gaps > worst) {
                worst = gaps;
                image(frame, output / "gaps.ppm");
                std::cout << "Heading " << yaw << ", tilt " << tilt << ", gaps " << gaps << '\n';
            }
        }
    }
    std::cout << "Uncovered ground pixels " << holes << ", worst frame " << worst << '\n';
    require(holes == 0, "Banking left vertical gaps below the terrain horizon");
    int missing = 0, checked_peaks = 0;
    for (int yaw : {0, 31, 32, 33, 64, 95, 97, 128, 192, 224, 256, 320, 384, 448}) {
        const double angle = yaw * std::acos(-1.0) / 256;
        Camera camera;
        camera.position = {16384.0f + yaw % 41, 650, 16384.0f - yaw % 59};
        camera.target = {camera.position[0] + static_cast<float>(1000 * std::sin(angle)), 180,
                         camera.position[2] + static_cast<float>(1000 * std::cos(angle))};
        const auto frame = render_mission(state, request, original, directory, floor_height,
                                          &session.globals, &camera, sweep);
        const auto& m = frame.view_transform;
        for (int z = -32; z <= 32; ++z) {
            for (int x = -32; x <= 32; ++x) {
                if (((x + z) & 1) == 0) {
                    continue;
                }
                const auto dot = [&](int row) {
                    return (16384 + x * 64 - m[0]) * m[row] + (32 - m[1]) * m[row + 1] +
                           (16384 + z * 64 - m[2]) * m[row + 2];
                };
                const double depth = dot(9) / 256.0 + 25;
                if (depth < 800 || depth > 1750) {
                    continue;
                }
                const int px = frame.size.width / 2 - 1 + static_cast<int>(std::round(dot(3) / depth));
                const int py = frame.size.height / 2 - 1 - static_cast<int>(std::round(dot(6) / depth));
                if (px < 5 || px >= frame.size.width - 5 || py < 5 || py >= frame.size.height - 5) {
                    continue;
                }
                ++checked_peaks;
                int nearest = 65535;
                for (int dy = -2; dy <= 2; ++dy) {
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int actual = frame.depth[(py + dy) * frame.size.width + px + dx];
                        nearest = std::min(nearest, std::abs(actual - static_cast<int>(depth)));
                    }
                }
                if (nearest > 12) {
                    ++missing;
                }
            }
        }
    }
    std::cout << "Turning terrain sweep missed " << missing << " of " << checked_peaks << " peaks\n";
    require(checked_peaks > 1000 && missing == 0, "Terrain peaks disappeared as the camera turned");
    // Sweep through the old heading-sector boundaries with the camera held in place.
    int worst_jump = 0, worst_unmatched = 0;
    for (int sector : {32, 96}) {
        MissionFrame previous;
        for (int step = -4; step <= 4; ++step) {
            const double angle = (sector + step / 8.0) * std::acos(-1.0) / 256;
            Camera camera;
            camera.position = {16384, 650, 16384};
            camera.target = {16384 + static_cast<float>(1000 * std::sin(angle)), 180,
                             16384 + static_cast<float>(1000 * std::cos(angle))};
            auto frame = render_mission(state, request, original, directory, floor_height,
                                        &session.globals, &camera, sweep);
            if (!previous.depth.empty()) {
                int jumps = 0, unmatched = 0;
                for (std::size_t i = 0; i < frame.depth.size(); ++i) {
                    const int before = previous.depth[i], after = frame.depth[i];
                    if (before > 850 && before < 1500 && std::abs(before - after) > 32) {
                        ++jumps;
                        // The view moves a few pixels. A displaced silhouette is still present nearby.
                        const int x = static_cast<int>(i % frame.size.width);
                        const int y = static_cast<int>(i / frame.size.width);
                        if (x < 5 || x >= frame.size.width - 5 || y < 5 || y >= frame.size.height - 5) {
                            continue;
                        }
                        bool matched = false;
                        for (int dy = -4; dy <= 4 && !matched; ++dy) {
                            for (int dx = -4; dx <= 4; ++dx) {
                                if (std::abs(before - frame.depth[(y + dy) * frame.size.width + x + dx]) <= 32) {
                                    matched = true;
                                    break;
                                }
                            }
                        }
                        if (!matched) {
                            ++unmatched;
                        }
                    }
                }
                worst_jump = std::max(worst_jump, jumps);
                worst_unmatched = std::max(worst_unmatched, unmatched);
            }
            previous = std::move(frame);
        }
    }
    std::cout << "Largest abrupt depth change during a small turn: " << worst_jump << " pixels\n";
    std::cout << "Unmatched depth samples: " << worst_unmatched << '\n';
    require(worst_unmatched == 0 && worst_jump < 1280 * 720 / 100, "Terrain reshaped across a heading boundary");
    std::fill_n(original.begin() + directory.at(100).offset, map_side * map_side, 0);
    std::fill_n(original.begin() + directory.at(102).offset, map_side * map_side, 128);
    const auto bank = directory.at(12000).offset;
    for (int shade = 0; shade < 128; ++shade) {
        for (int colour = 0; colour < 256; ++colour) {
            original[bank + 256 + shade * 256 + colour] = static_cast<std::uint8_t>(colour);
        }
    }
    std::ofstream report(output / "plane.csv");
    report << "width,height,axis,camera_delta,checked,mean_texel_error,max_texel_error\n";
    for (auto resolution :
         {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960,
          RenderResolution::r1280x720}) {
        const bool moving = resolution == RenderResolution::r1280x720;
        for (unsigned axis = 0; axis < (moving ? 3u : 2u); ++axis) {
            auto bytes = original;
            for (std::size_t i = 0x8100; i < directory.at(12000).size; ++i) {
                const auto address = i - 0x8100;
                const auto coordinate = axis == 0 ? address & 63 : (address >> 6) & 63;
                bytes[bank + i] = static_cast<std::uint8_t>(axis == 2 ? address >> 12 : coordinate);
            }
            for (unsigned step = 0; step < 5; ++step) {
                Camera camera;
                RenderTiming timing;
                timing.resolution = resolution;
                timing.depth = DepthOutput::world;
                const auto height = [](int, int) { return 0; };
                render_mission(state, request, bytes, directory, height, &session.globals, &camera, timing);
                camera.position[1] += step * 0.25f;
                if (moving) {
                    camera.position[0] += step * 67.0f;
                    camera.position[2] -= step * 29.0f;
                    camera.tilt = step * 0.04f;
                }
                timing.pass = RenderPass::preview;
                const auto frame = render_mission(state, request, bytes, directory, height, &session.globals,
                                                  &camera, timing);
                auto altered = camera;
                altered.terrain_slopes = {1234, -321, 567, -789, 456};
                const auto repeated = render_mission(state, request, bytes, directory, height,
                                                     &session.globals, &altered, timing);
                if (resolution != RenderResolution::original) {
                    require(frame.pixels == repeated.pixels && frame.depth == repeated.depth,
                            "High-resolution hovering retains previous terrain-strip slopes");
                }
                const auto& m = frame.view_transform;
                double error = 0;
                unsigned checked = 0, maximum = 0;
                for (int y = frame.size.height * 2 / 3; y < frame.size.height - 5;
                     y += std::max(1, frame.size.height / 30)) {
                    for (int x = frame.size.width / 12; x < frame.size.width - frame.size.width / 12;
                         x += std::max(1, frame.size.width / 12)) {
                        const auto offset = std::size_t(y) * frame.size.width + x;
                        if (frame.depth[offset] == 0) {
                            continue;
                        }
                        const double sx = x - (frame.size.width / 2 - 1),
                                     sy = (frame.size.height / 2 - 1) - y;
                        const double ax = m[3] - sx * m[9] / 256.0, az = m[5] - sx * m[11] / 256.0;
                        const double bx = m[6] - sy * m[9] / 256.0, bz = m[8] - sy * m[11] / 256.0;
                        const double c = sx * 25 + (m[4] - sx * m[10] / 256.0) * m[1];
                        const double d = sy * 25 + (m[7] - sy * m[10] / 256.0) * m[1];
                        const double determinant = ax * bz - az * bx;
                        if (std::abs(determinant) < 0.001) {
                            continue;
                        }
                        const double world = axis == 0 ? m[0] + (c * bz - az * d) / determinant
                                                       : m[2] + (ax * d - c * bx) / determinant;
                        // Material 128 must stay in bank 16 throughout the strip.
                        const int expected = axis == 2 ? 16 : static_cast<int>(std::floor(world / 2)) & 63;
                        const int delta = std::abs(expected - frame.pixels[offset]);
                        const unsigned wrapped = static_cast<unsigned>(std::min(delta, 64 - delta));
                        error += wrapped;
                        maximum = std::max(maximum, wrapped);
                        ++checked;
                    }
                }
                require(checked >= 50, "Terrain plane fixture sampled too few surface pixels");
                report << frame.size.width << ',' << frame.size.height << ',' << axis << ',' << step * 0.25
                       << ',' << checked << ',' << error / checked << ',' << maximum << '\n';
                report.flush();
                if (axis == 2) {
                    require(maximum == 0, "Moving over a uniform terrain plane changed material banks");
                } else if (resolution != RenderResolution::original) {
                    require(error / checked <= 0.05 && maximum <= 1,
                            "High-resolution ground texture swims away from its world-space plane");
                }
                if (step == 0) {
                    image(frame, output / ("plane-" + std::to_string(frame.size.width) + "x" +
                                           std::to_string(frame.size.height) + "-" +
                                           std::to_string(axis) + ".ppm"));
                }
            }
        }
    }
    std::cout << "Fixed world-space terrain plane and quarter-unit hover samples passed\n";
}
}
int main(int argc, char** argv) {
    try {
        units();
        if (argc == 5 && std::string(argv[1]) == "--resources") {
            resources(argv[2], argv[3], argv[4]);
        } else if (argc == 5 && std::string(argv[1]) == "--plane") {
            plane(argv[2], argv[3], argv[4]);
        } else {
            require(argc == 1, "Expected --resources GAME STARTUP OUTPUT");
        }
        std::cout << "Distance fog, depth and visibility checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
