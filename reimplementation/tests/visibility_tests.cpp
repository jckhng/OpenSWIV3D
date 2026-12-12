#include "../src/visibility.hpp"
#include "../src/terrain_sampling.hpp"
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
void units() {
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
            preview.fog = DistanceFog::on;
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
         {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960}) {
        for (unsigned axis = 0; axis < 2; ++axis) {
            auto bytes = original;
            for (std::size_t i = 0x8100; i < directory.at(12000).size; ++i) {
                const auto address = i - 0x8100;
                bytes[bank + i] = static_cast<std::uint8_t>(axis == 0 ? address & 63 : (address >> 6) & 63);
            }
            for (unsigned step = 0; step < 5; ++step) {
                Camera camera;
                RenderTiming timing;
                timing.resolution = resolution;
                timing.depth = DepthOutput::world;
                const auto height = [](int, int) { return 0; };
                render_mission(state, request, bytes, directory, height, &session.globals, &camera, timing);
                camera.position[1] += step * 0.25f;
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
                        const int expected = static_cast<int>(std::floor(world / 2)) & 63;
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
                if (resolution != RenderResolution::original) {
                    require(error / checked <= 2 && maximum <= 8,
                            "High-resolution ground texture swims away from its world-space plane");
                }
                if (step == 0) {
                    image(frame, output / ("plane-" + std::to_string(frame.size.width) + "-" +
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
