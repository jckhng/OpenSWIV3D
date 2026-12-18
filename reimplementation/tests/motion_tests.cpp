#include "../src/motion.hpp"
#include "../src/flight.hpp"
#include "../src/clock.hpp"
#include "../src/input_script.hpp"
#include "../src/mission_render.hpp"
#include "../src/hud.hpp"
#include "../src/repair_guide.hpp"
#include "../src/ground_effects.hpp"

#include <chrono>
#include <iostream>
#include <fstream>
#include <limits>

namespace {

void require(bool condition, const char* message) {
    if (!condition) { throw std::runtime_error(message); }
}

void test_clock() {
    swiv3d::detail::PresentationClock clock;
    require(clock.take_frame() && !clock.take_frame(), "Initial presentation was lost or repeated");
    swiv3d::detail::PresentationClock paced;
    paced.take_frame();
    paced.elapse(17000000);
    require(paced.take_frame() && paced.swap_delay().count() == 14333333,
            "A late wake shifted the swap deadline");
    paced.elapse(32000000);
    require(paced.take_frame() && paced.swap_delay().count() == 0,
            "An overdue frame waited for another refresh");
    paced.elapse(51000000);
    require(paced.take_frame() && !paced.take_frame() && paced.swap_delay().count() == 14666666,
            "A host stall queued more than one swap");

    unsigned frames = 0;
    for (unsigned millisecond = 0; millisecond < 10000; ++millisecond) {
        clock.elapse(1000000);
        if (clock.take_frame()) { ++frames; }
    }
    require(frames == 600, "60 fps presentation accumulated deadline drift");
    clock.elapse(1000000000);
    require(clock.take_frame() && !clock.take_frame(), "A host stall queued duplicate catch-up presentations");
    clock.elapse(18000000);
    require(clock.take_frame() && std::abs(clock.sample(0.72) - 2.0 / 3.0) < 1e-6,
            "A late wake moved the scheduled sample");
    require(clock.sample(0.01) == 0, "Late frame extrapolated before the previous simulation tick");
    swiv3d::detail::PresentationClock loaded;
    loaded.take_frame();
    loaded.elapse(25000000);
    require(loaded.take_frame() && loaded.sample(0.75) > 0.65,
            "Slow presentation snapped motion back to the previous 60 Hz deadline");
    swiv3d::detail::CompatibilityClock original;
    original.elapse(12500000);
    require(original.update_fraction() > 0.49 && original.update_fraction() < 0.51,
            "Interpolation phase differs from the original PIT update phase");
    original.elapse(987500000);
    require(original.drain() == 40 && original.drain_audio() == 44100,
            "Presentation phase changed simulation or audio clock counts");
}

void test_motion() {
    using namespace swiv3d;
    MissionState previous;
    previous.grid.fill(no_entity);
    previous.player = 1;
    EntityState player;
    player.slot = 1;
    player.words[0] = no_entity;
    player.words[7] = (1 << 23) - 100;
    player.words[13] = 510;
    player.words[19] = 990;
    previous.entities.push_back(player);
    previous.grid[63] = 1;
    auto current = previous;
    current.tick = 1;
    current.entities[0].words[7] = 100;
    current.entities[0].words[13] = 2;
    current.grid[63] = no_entity;
    current.grid[0] = 1;
    current.landscape_clock.rotor = 10;
    const auto middle = detail::interpolate_motion(previous, current, 0.5);
    require(middle.entities[0].words[7] == 0 && middle.entities[0].words[13] == 0 &&
            middle.landscape_clock.rotor == 5 && middle.grid[0] == 1,
            "Interpolated motion took the long path across a world or angle boundary");
    auto sparse = current;
    EntityState spawned;
    spawned.slot = static_cast<int>(object_slots);
    spawned.words[0] = 1;
    spawned.words[7] = 180;
    sparse.entities.insert(sparse.entities.begin(), spawned);
    sparse.grid[0] = spawned.slot;
    const auto added = detail::interpolate_motion(previous, sparse, 0.5);
    require(added.entities[0].words[7] == 180 && added.entities[1].words[7] == 0 &&
                added.grid[0] == spawned.slot && added.entities[0].words[0] == 1,
            "Sparse or newly allocated slots broke interpolated spatial ordering");
    const auto flash = detail::interpolate_motion(previous, current, 0.5, {1});
    require((flash.entities[0].words[1] & 0x20000) != 0 && current.entities[0].words[1] == 0 &&
            (detail::interpolate_motion(previous, current, 0.5).entities[0].words[1] & 0x20000) == 0,
            "Committed hit flashes vanished from previews, leaked into simulation or outlived their frame");
    const auto beginning = detail::interpolate_motion(previous, current, 0.0);
    require(beginning.entities[0].words[7] == (1 << 23) - 100 && beginning.grid[63] == 1,
            "Interpolation did not relink the previous actor cell");
    require(current.entities[0].words[7] == 100 && current.grid[63] == no_entity,
            "Interpolation mutated retained gameplay state");
    {
        auto a = previous, b = current;
        a.rules = b.rules = RuleSet::arcade;
        a.flight.craft = b.flight.craft = CraftKind::buggy;
        a.orbit.yaw = CameraOrbit::turn / 2 - 4 * CameraOrbit::scale;
        b.orbit.yaw = -a.orbit.yaw;
        b.orbit.pitch = 2 * CameraOrbit::scale;
        const auto view = detail::interpolate_motion(a, b, 0.5).orbit;
        require(std::abs(view.yaw) == CameraOrbit::turn / 2 && view.pitch == CameraOrbit::scale,
                "Interpolating past the rear view swung the camera through the front");
        for (auto craft : {CraftKind::ski, CraftKind::land_speeder, CraftKind::skimmer, CraftKind::hover, CraftKind::helicopter}) {
            b.flight.craft = craft;
            b.camera_flight = craft == CraftKind::helicopter || craft == CraftKind::hover;
            require(detail::interpolate_motion(a, b, 0.5).orbit.yaw == b.orbit.yaw,
                    "Camera blended across a vehicle change");
            a.flight.craft = craft;
            a.camera_flight = b.camera_flight;
            const auto blended = detail::interpolate_motion(a, b, 0.5).orbit;
            require(blended.yaw == view.yaw && blended.pitch == view.pitch, "Vehicle view missed interpolation");
        }
        b.orbit = {};
        require(detail::interpolate_motion(a, b, 0.5).orbit.yaw == 0, "R3 smeared the old view");
    }
    auto before_scan = previous;
    auto after_scan = current;
    before_scan.entities.front().words[6] = 60;
    after_scan.entities.front().words[6] = 61;
    detail::search_flight_target(after_scan);
    require(after_scan.entities.front().words[6] == 0 &&
            detail::interpolate_motion(before_scan, after_scan, 0.5).entities.front().words[7] == 0,
            "A player target scan interrupted interpolation");

    auto wet = current;
    auto dry = previous;
    dry.entities[0].words[26] = wet.entities[0].words[26] = static_cast<int>(Behavior::ground_skimmer);
    dry.entities[0].words[19] = 980;
    wet.entities[0].words[19] = 982;
    const auto crossing = detail::interpolate_motion(dry, wet, 0.5);
    require(crossing.entities[0].words[7] == 0 && crossing.entities[0].words[19] == 982,
            "Skimmer lost motion interpolation at the waterline");
    current.entities[0].words[19] = 991;
    require(detail::interpolate_motion(previous, current, 0).entities[0].words[7] == 100,
            "A vehicle change interpolated stale actor geometry");
    current.entities[0].words[19] = 990;
    current.entities[0].words[7] = 1000000;
    require(detail::interpolate_motion(previous, current, 0).entities[0].words[7] == 1000000,
            "A teleport smeared across the intervening world");
    current.tick = 20;
    require(detail::interpolate_motion(previous, current, 0).entities[0].words[7] == 1000000,
            "A discontinuous scene used stale history");
    bool rejected = false;
    try { detail::interpolate_motion(previous, current, std::numeric_limits<double>::quiet_NaN()); }
    catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "A nonfinite interpolation phase was accepted");
    detail::Camera a, b;
    a.followed = b.followed = 1;
    a.position[0] = 32760;
    b.position[0] = 8;
    require(detail::interpolate_camera(a, b, 0.5).position[0] == 32768,
            "The camera traversed the whole map at a wrap boundary");
}

void compare_state(const swiv3d::MissionState& a, const swiv3d::MissionState& b) {
    require(a.tick == b.tick && a.game_counter == b.game_counter && a.grid == b.grid &&
            a.entities.size() == b.entities.size() && a.objective_heading == b.objective_heading &&
            a.shots == b.shots && a.health_bar == b.health_bar && a.score == b.score,
            "A preview changed retained simulation or render feedback");
    for (std::size_t index = 0; index < a.entities.size(); ++index) {
        require(a.entities[index].slot == b.entities[index].slot && a.entities[index].words == b.entities[index].words,
                "A preview changed retained actor fields");
    }
}

void write_frame(const swiv3d::MissionFrame& frame, const std::filesystem::path& path) {
    std::ofstream output(path,std::ios::binary);
    output << "P6\n" << frame.size.width << ' ' << frame.size.height << "\n255\n";
    for (auto pixel : frame.pixels) {
        for (unsigned channel = 0; channel < 3; ++channel) {
            const auto value = frame.palette[pixel * 3 + channel];
            output.put(static_cast<char>((value << 2) | (value >> 4)));
        }
    }
    require(output.good(),"Cannot write enhanced render sample");
}

void test_enhanced_resources(const std::filesystem::path& game, const std::filesystem::path& startup,
                             const std::filesystem::path& output) {
    using namespace swiv3d;
    if (!output.empty()) { require(std::filesystem::create_directory(output),"Render sample directory must be fresh"); }
    for (bool demo : {true,false}) {
        auto session = demo ? detail::start_frontend(game) : detail::start_mission(game,startup);
        if (demo) { detail::complete_cutscene(session,detail::CutsceneEnd::skipped); }
        const auto original = detail::render_session(session);
        const auto state = session.mission->state();
        if (!output.empty()) { write_frame(original,output / (demo ? "demo-original.ppm" : "mission-original.ppm")); }
        for (auto resolution : {RenderResolution::original, RenderResolution::r640x480,
                                RenderResolution::r1280x960, RenderResolution::r1280x720}) {
            for (auto distance : {DrawDistance::original,DrawDistance::extended,DrawDistance::maximum}) {
                RenderTiming preview;
                preview.pass = RenderPass::preview;
                preview.resolution = resolution;
                preview.draw_distance = distance;
                const auto start = std::chrono::steady_clock::now();
                MissionFrame frame;
                constexpr unsigned samples = 6;
                for (unsigned sample = 0; sample < samples; ++sample) { frame = detail::render_session(session,preview); }
                const auto milliseconds = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now() - start).count() / samples;
                const auto size = render_size(resolution);
                require(frame.pixels.size() == static_cast<std::size_t>(size.width) * size.height,
                        "Enhanced session presentation lost framebuffer dimensions");
                if (resolution != RenderResolution::original) {
                    unsigned differences = 0;
                    for (int y = 0; y < size.height; ++y) {
                        for (int x = 0; x < size.width; ++x) {
                            differences += frame.pixels[static_cast<std::size_t>(y) * size.width + x] !=
                                original.pixels[(y * static_cast<int>(image_height) / size.height) * image_width +
                                                x * static_cast<int>(image_width) / size.width];
                        }
                    }
                    require(differences > 1000,"High-resolution world output has no additional raster detail");
                }
                compare_state(state,session.mission->state());
                if (!output.empty() && distance != DrawDistance::extended) {
                    const auto name = std::string(demo ? "demo-" : "mission-") + std::to_string(size.width) + "x" +
                        std::to_string(size.height) + "-" + std::to_string(static_cast<int>(distance)) + ".ppm";
                    write_frame(frame,output / name);
                }
                std::cout << (demo ? "Demo " : "Mission ") << size.width << 'x' << size.height
                          << " distance " << static_cast<int>(distance) << " mean milliseconds " << milliseconds << '\n';
            }
        }
        for (int detail : {0,128,240}) {
            for (int screen_size : {0,127,255}) {
                RenderTiming preview;
                preview.pass = RenderPass::preview;
                preview.resolution = RenderResolution::r640x480;
                preview.draw_distance = DrawDistance::maximum;
                preview.overlays = demo ? OverlayMode::none : OverlayMode::mission;
                preview.detail = detail;
                preview.screen_size = screen_size;
                preview.debug_controls = true;
                const auto frame = session.mission->render(session.globals,preview);
                require(frame.pixels.size() == 640 * 480,"Detail/viewport settings broke the enhanced framebuffer");
                compare_state(state,session.mission->state());
            }
        }
    }
}

void test_widescreen_edges(const swiv3d::detail::MissionSession& session, const std::vector<std::uint8_t>& bytes,
                           const std::map<std::uint32_t, swiv3d::Resource>& directory) {
    using namespace swiv3d;
    auto state = session.mission->state();
    const auto player = *std::find_if(state.entities.begin(), state.entities.end(),
                                      [&](const auto& actor) { return actor.slot == state.player; });
    state.entities = {player, player};
    auto& target = state.entities.back();
    target.slot = state.player == 0 ? 1 : 0;
    target.words[22] = target.slot;
    auto& lock = state.entities.front().words[22];
    const int x = player.words[7] >> 8, y = (player.words[8] >> 8) + 220, z = player.words[9] >> 8;
    detail::Camera camera;
    camera.followed = state.player;
    camera.position = {float(x), float(y), float(z - 450)};
    camera.target = {float(x), float(y), float(z + 400)};
    const auto place = [&](int offset, int lift) {
        target.words[7] = (x + offset) * 256;
        target.words[8] = (y + lift) * 256;
        target.words[9] = (z + 350) * 256;
        state.grid.fill(no_entity);
        for (auto& actor : state.entities) {
            auto& cell = state.grid[((actor.words[9] >> 17) & 63) * 64 + ((actor.words[7] >> 17) & 63)];
            actor.words[0] = cell;
            cell = actor.slot;
        }
    };
    const auto height = [&](int u, int v) { return session.mission->height(u, v); };
    const auto render = [&](detail::Camera& view, RenderResolution resolution, RenderOutput output, int scale) {
        RenderTiming timing;
        timing.pass = RenderPass::preview;
        timing.resolution = resolution;
        timing.output = output;
        timing.presentation.hud_scale = scale;
        return detail::render_mission(state, session.frontend->state(), bytes, directory, height,
                                      &session.globals, &view, timing);
    };

    constexpr auto wide = RenderResolution::r1280x720;
    constexpr int tether = 0x400;
    state.line_colour = 201;
    target.words[23] = state.player;
    for (int side : {-1, 1}) {
        // Extend the tether past the viewport with a slope below one pixel per column.
        place(side * 670, 45);
        lock = state.player;
        state.objective_targets.clear();
        auto view = camera;
        target.words[1] |= tether;
        const auto line = render(view, wide, RenderOutput::pixels, 100);
        target.words[1] &= ~tether;
        view = camera;
        const auto blank = render(view, wide, RenderOutput::pixels, 100);
        const auto changes = [](const MissionFrame& a, const MissionFrame& b, int column) {
            int count = 0;
            for (int row = 0; row < a.size.height; ++row) {
                const int index = row * a.size.width + column;
                if (a.pixels[index] != b.pixels[index]) { ++count; }
            }
            return count;
        };
        const int edge = side < 0 ? 0 : line.size.width - 1;
        require(changes(line, blank, edge) == 2, "Clipped pickup tether left a vertical streak or lost its endpoint");
        require(changes(line, blank, line.size.width - 1 - edge) == 0, "Pickup tether wrapped to the opposite edge");

        // The committed camera uses the original field of view, even for a wide preview.
        place(side * 522, 0);
        view = camera;
        const auto background = render(view, wide, RenderOutput::pixels, 100);
        state.rules = RuleSet::arcade;
        state.flight.craft = CraftKind::buggy;
        state.arcade.turret.target = target.slot;
        lock = state.player;
        view = camera;
        const auto assisted = render(view, wide, RenderOutput::pixels, 100);
        require(assisted.target_markers[2] >= 0 && assisted.pixels != background.pixels &&
                assisted.view_transform == background.view_transform, "Buggy sight missing or moved chase camera");
        state.orbit.yaw = side * CameraOrbit::turn / 4;
        view = camera;
        const auto orbit = render(view, wide, RenderOutput::pixels, 100);
        const auto& eye = orbit.camera_position;
        const auto& look = orbit.camera_target;
        require(side * (look[0] - eye[0]) > 800 && std::abs(look[2] - eye[2]) < 1 &&
                    eye[1] >= height(static_cast<int>(eye[0] * 256), static_cast<int>(eye[2] * 256)) / 256.0f + 120,
                "Buggy orbit direction or terrain clearance changed");
        state.orbit = {};
        state.steering = {side > 0 ? 128 : 384, 0, true};
        view.position[0] -= 200;
        const auto turning = render(view, wide, RenderOutput::pixels, 100);
        require(std::abs(turning.camera_target[2] - turning.camera_position[2]) < 1 &&
                    side * (turning.camera_target[0] - turning.camera_position[0]) > 800,
                "The camera overshot the selected world heading during a turn");
        state.steering = {};
        view = camera;
        const auto centred = render(view, wide, RenderOutput::pixels, 100);
        require(centred.view_transform == background.view_transform, "Orbit changed the retained chase camera");
        state.arcade.turret = {};
        state.flight.craft = CraftKind::helicopter;
        state.rules = RuleSet::original;
        state.camera_flight = true;
        state.orbit.yaw = side * CameraOrbit::turn / 4;
        view = camera;
        view.position[0] += 200;
        const auto flight = render(view, wide, RenderOutput::pixels, 100);
        require(std::abs(flight.camera_target[2] - flight.camera_position[2]) < 1 &&
                    side * (flight.camera_target[0] - flight.camera_position[0]) > 800,
                "Helicopter view drifted with the underlying chase camera");
        state.camera_flight = false;
        state.orbit = {};
        for (int marker : {0, 3}) {
            lock = marker == 0 ? target.slot : no_entity;
            if (marker == 3) { state.objective_targets = {{target.slot, 0}}; }
            auto retained = camera;
            render(retained, RenderResolution::original, RenderOutput::feedback, 100);
            auto fresh = camera;
            const auto reference = render(fresh, wide, RenderOutput::feedback, 100);
            require(reference.target_markers[marker + 2] >= 0, "Missing widescreen target fixture");
            for (int scale : {100, 125, 150}) {
                view = retained;
                const auto frame = render(view, wide, RenderOutput::pixels, scale);
                const int center = frame.target_markers[marker];
                require(std::abs(center - reference.target_markers[marker]) <= 1,
                        "Retained 4:3 marker drifted away from a stationary widescreen target");
                require(frame.pixels != background.pixels, "Widescreen ring disappeared near the viewport edge");
                if (scale == maximum_overlay_scale) {
                    require(changes(frame, background, edge) > 0, "Scaled ring clipped before the viewport edge");
                }
            }
        }
    }

    // Compare the guide against the same scene without it, away from the distance label.
    place(0, 0);
    target.words[1] |= 0x2000;
    state.objective_targets = {{target.slot, 0}};
    state.flight.control = PlayerControl::normal;
    for (auto resolution : {RenderResolution::original, wide}) {
        const auto check_guide = [&](bool expect_diamond) {
            auto view = camera;
            const auto world = render(view, resolution, RenderOutput::pixels, 100);
            const auto hud = [&](PresentationOptions options) {
                auto frame = world;
                detail::draw_initial_hud(frame, session.globals, session.frontend->state(), state,
                                         session.mission->resource(103), session.mission->resource(108),
                                         session.mission->resource(11003), detail::MapMarkers::normal, options);
                return frame.pixels;
            };
            PresentationOptions guide;
            guide.objective_guide = true;
            const auto original = hud({});
            const auto guided = hud(guide);
            require(original != guided, "Objective distance missing");
            int changed = 0;
            const int width = world.size.width, height = world.size.height;
            for (int row = 0; row < height; ++row) {
                for (int col = width / 3; col < width * 2 / 3; ++col) {
                    const int pixel = row * width + col;
                    if (original[pixel] == guided[pixel]) { continue; }
                    require(expect_diamond, "Objective guide duplicated a targeting reticle");
                    require(std::abs(row - height / 2) <= height / 40 &&
                            std::abs(col - width / 2) <= width / 50, "Objective diamond detached from target");
                    ++changed;
                }
            }
            require(!expect_diamond || changed > 0, "Missing objective diamond without a reticle");
        };
        lock = no_entity;
        check_guide(false);
        lock = target.slot;
        check_guide(false);
        lock = state.player;
        check_guide(true);
        state.rules = RuleSet::arcade;
        state.arcade.turret.target = target.slot;
        check_guide(false);
        state.arcade.turret = {};
        state.rules = RuleSet::original;
    }
}

void test_accessibility_resources(const std::filesystem::path& game, const std::filesystem::path& startup,
                                  const std::filesystem::path& output) {
    using namespace swiv3d;
    require(std::filesystem::create_directory(output), "Accessibility samples must be fresh");
    for (bool demo : {true, false}) {
        auto session = demo ? detail::start_frontend(game) : detail::start_mission(game, startup);
        if (demo) {
            detail::complete_cutscene(session, detail::CutsceneEnd::skipped);
        }
        detail::render_session(session);
        const auto state = session.mission->state();
        for (auto resolution : {RenderResolution::original, RenderResolution::r640x480,
                                RenderResolution::r1280x960, RenderResolution::r1280x720}) {
            for (int hud : {100, 125, 150}) {
                for (int text : {100, 125, 150}) {
                    RenderTiming timing;
                    timing.pass = RenderPass::preview;
                    timing.resolution = resolution;
                    timing.presentation = {hud, text, 0, 0};
                    const auto frame = detail::render_session(session, timing);
                    compare_state(state, session.mission->state());
                    const auto name = std::string(demo ? "menu-" : "mission-") +
                                      std::to_string(frame.size.width) + "x" + std::to_string(frame.size.height) +
                                      "-" + std::to_string(hud) + "-" +
                                      std::to_string(text) + ".ppm";
                    write_frame(frame, output / name);
                }
            }
        }
    }
    auto session = detail::start_mission(game, startup);
    auto path = game / session.frontend->state().level_file;
    path.replace_extension(".SLV");
    const auto archive = Archive::open(path);
    std::ifstream input(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),
                                          std::istreambuf_iterator<char>()};
    require(!bytes.empty(), "Missing accessibility level fixture");
    std::map<std::uint32_t, Resource> directory;
    for (const auto& resource : archive.resources()) {
        directory.emplace(resource.id, resource);
    }
    test_widescreen_edges(session, bytes, directory);
    auto state = session.mission->state();
    auto player = std::find_if(state.entities.begin(), state.entities.end(),
                               [&](const auto& actor) { return actor.slot == state.player; });
    player->words[1] &= ~0x20000;
    player->words[15] = 32;
    const auto height = [&](int x, int z) { return session.mission->height(x, z); };
    const auto render = [&](const MissionState& sample, PresentationOptions options) {
        RenderTiming timing;
        timing.pass = RenderPass::preview;
        timing.presentation = options;
        return detail::render_mission(sample, session.frontend->state(), bytes, directory, height,
                                      &session.globals, nullptr, timing);
    };
    const auto normal = render(state, {});
    const auto steady = render(state, {100, 100, 0, 100});
    require(normal.camera_tilt != 0 && steady.camera_tilt == 0, "Camera motion did not attenuate bank");
    auto effect = state;
    detail::queue_ground_effect(effect.ground_effects, {player->words[7], player->words[8], player->words[9]},
                                GroundEffectKind::teleport, 25);
    const auto full_effect = render(effect, {});
    const auto steady_effect = render(effect, {100, 100, 0, 100});
    require(full_effect.camera_position != normal.camera_position &&
                steady_effect.camera_position == steady.camera_position,
            "Camera motion did not attenuate the ground-effect excursion");
    auto wall = state;
    detail::queue_ground_effect(wall.ground_effects, {player->words[7], player->words[8], player->words[9]},
                                GroundEffectKind::pulse_wall, 30);
    const auto wall_frame = render(wall, {100, 100, 0, 100});
    const int camera_x = static_cast<int>(wall_frame.camera_position[0]);
    const int camera_z = static_cast<int>(wall_frame.camera_position[2]);
    int wall_height = height(camera_x * 256, camera_z * 256) / 256, wall_shade = 0, wall_texture = 0;
    detail::apply_ground_effects(wall.ground_effects, camera_x, camera_z, wall_height, wall_shade,
                                 wall_texture);
    require(wall_frame.camera_position[1] >= wall_height + 120,
            "Reduced camera motion intersected ground-effect geometry");
    const auto quiet_effect = render(effect, {100, 100, 0, 0});
    require(steady_effect.pixels != quiet_effect.pixels && quiet_effect.pixels == steady.pixels,
            "Ground-pulse flash attenuation changed geometry or retained residual light");
    player->words[1] |= 0x20000;
    const auto flash = render(state, {});
    const auto muted = render(state, {100, 100, 100, 0});
    require(flash.pixels != normal.pixels && muted.pixels == normal.pixels,
            "Hit flash attenuation differs from normal shading");
    require(flash.consumed_hits == muted.consumed_hits, "Flash control changed hit consumption");
    write_frame(flash, output / "hit-full.ppm");
    write_frame(muted, output / "hit-muted.ppm");
    player->words[1] &= ~0x20000;
    state.weapons.ammunition.fill(99);
    for (auto resolution : {RenderResolution::original, RenderResolution::r640x480,
                            RenderResolution::r1280x960, RenderResolution::r1280x720}) {
        RenderTiming timing;
        timing.pass = RenderPass::preview;
        timing.resolution = resolution;
        const auto world = detail::render_mission(state, session.frontend->state(), bytes, directory, height,
                                                  &session.globals, nullptr, timing);
        enum class Projection { centre, radar };
        const auto guided = [&](const detail::RepairGuide* cue, PresentationOptions options,
                                Projection where = Projection::centre) {
            auto frame = world;
            // Project a test beacon at the centre, independent of the mission camera.
            frame.view_transform = {player->words[7] >> 8, (player->words[8] >> 8) + 60,
                                    (player->words[9] >> 8) - 400, 256, 0, 0, 0, 256, 0, 0, 0, 256};
            if (where == Projection::radar) {
                frame.view_transform[5] = (artwork_width(world.size) / 10 - world.size.width / 2) * 425 / 400;
                frame.view_transform[8] = (world.size.height / 2 - world.size.height / 8) * 425 / 400;
            }
            detail::draw_initial_hud(frame, session.globals, session.frontend->state(), state,
                                     session.mission->resource(103), session.mission->resource(108),
                                     session.mission->resource(11003), detail::MapMarkers::normal, options, 0, cue);
            return frame.pixels;
        };
        detail::RepairGuide cue{state.player, 0, 100, 13, true};
        const auto baseline = guided(nullptr, {});
        PresentationOptions repairs;
        repairs.repair_guide = true;
        repairs.flashes = 0;
        require(baseline == guided(&cue, {}) && baseline == guided(nullptr, repairs),
                "Repair guide leaked into normal play");
        cue.critical = false;
        const auto distant = guided(&cue, repairs);
        const int nose = player->words[13];
        player->words[13] = 128;
        const auto east = guided(&cue, repairs);
        player->words[13] = nose;
        state.camera_flight = true;
        state.orbit.yaw = 128 * CameraOrbit::scale;
        require(guided(&cue, repairs) == east, "Radar and repair guide did not follow the flight camera");
        state.camera_flight = false;
        state.orbit = {};
        cue.tiles = 12;
        require(distant == guided(&cue, repairs, Projection::radar), "World marker obscured the radar");
        cue.critical = true;
        cue.tiles = 13;
        const auto far = guided(&cue, repairs);
        require(far != baseline, "Missing radar indicator");
        cue.tiles = 12;
        const auto near_pixels = guided(&cue, repairs);
        int changed = 0;
        for (int y = world.size.height / 3; y < world.size.height * 2 / 3; ++y) {
            for (int x = world.size.width / 3; x < world.size.width * 2 / 3; ++x) {
                const auto index = y * world.size.width + x;
                if (far[index] != near_pixels[index]) { ++changed; }
            }
        }
        require(changed > 0, "Missing repair beacon");
        if (resolution == RenderResolution::original) {
            const auto palette = session.mission->resource(11003);
            for (const int aim : {-128, 128}) {
                auto frame = world;
                detail::draw_initial_hud(frame, session.globals, session.frontend->state(), state,
                                         session.mission->resource(103), session.mission->resource(108),
                                         palette, detail::MapMarkers::normal, {}, aim);
                const int direction = aim < 0 ? -1 : 1;
                int visible = 0;
                for (int x = 5; x <= 19; ++x) {
                    const auto colour = frame.pixels[55 * image_width + 34 + direction * x] * 3;
                    if (std::min({palette[colour], palette[colour + 1], palette[colour + 2]}) >= 48) {
                        ++visible;
                    }
                }
                require(visible >= 4, "Ground aim is indistinct against radar terrain");
            }
        }
        for (int weapon = 0; weapon < 20; ++weapon) {
            state.weapons.requested = weapon;
            auto frame = world;
            detail::draw_initial_hud(frame, session.globals, session.frontend->state(), state,
                                     session.mission->resource(103), session.mission->resource(108),
                                     session.mission->resource(11003), detail::MapMarkers::normal,
                                     {150, 150, 100, 100});
            write_frame(frame, output / ("inventory-" + std::to_string(frame.size.width) + "x" +
                                         std::to_string(frame.size.height) + "-" +
                                         std::to_string(weapon) + ".ppm"));
        }
    }
    state.lighting.fill(100);
    require(render(state, {}).pixels != render(state, {100, 100, 100, 0}).pixels,
            "Terrain flash attenuation had no effect");
    std::cout << "Accessibility layouts 72, inventory layouts 80, camera bank, model hit flash and terrain "
                 "lighting passed\n";
}

void test_resources(const std::filesystem::path& game, const std::filesystem::path& startup) {
    using namespace swiv3d;
    for (bool demo : {true, false}) {
        auto reference = demo ? detail::start_frontend(game) : detail::start_mission(game, startup);
        auto enhanced = demo ? detail::start_frontend(game) : detail::start_mission(game, startup);
        if (demo) {
            detail::complete_cutscene(reference, detail::CutsceneEnd::skipped);
            detail::complete_cutscene(enhanced, detail::CutsceneEnd::skipped);
        }
        detail::render_session(reference);
        detail::render_session(enhanced);
        unsigned intermediate_frames = 0;
        double preview_seconds = 0;
        for (unsigned tick = 0; tick < 120; ++tick) {
            const auto previous = enhanced.mission->state();
            KeyboardState keys{};
            keys[0xc8] = !demo;
            detail::advance_session(reference, keys);
            detail::advance_session(enhanced, keys);
            const auto original = detail::render_session(reference);
            const auto actual = detail::render_session(enhanced);
            require(original.pixels == actual.pixels && original.camera_position == actual.camera_position,
                    "Preview rendering changed the next committed frame");
            const auto state = enhanced.mission->state();
            RenderTiming preview;
            preview.pass = RenderPass::preview;
            preview.previous_state = &previous;
            preview.resolution = tick % 2 == 0 ? RenderResolution::original : RenderResolution::r640x480;
            preview.draw_distance = tick % 3 == 0 ? DrawDistance::maximum : DrawDistance::original;
            preview.presentation = {100 + 25 * static_cast<int>(tick % 3),
                                    100 + 25 * static_cast<int>((tick / 3) % 3),
                                    25 * static_cast<int>(tick % 5), 25 * static_cast<int>((tick / 5) % 5)};
            preview.interpolation = 0;
            const auto start = std::chrono::steady_clock::now();
            const auto first = detail::render_session(enhanced, preview);
            preview.interpolation = 0.5;
            const auto middle = detail::render_session(enhanced, preview);
            preview.interpolation = 1;
            const auto last = detail::render_session(enhanced, preview);
            preview_seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            if (middle.pixels != first.pixels && middle.pixels != last.pixels) { ++intermediate_frames; }
            compare_state(state, enhanced.mission->state());
            compare_state(reference.mission->state(), enhanced.mission->state());
            require(detail::mix_session_device(reference, 1102) == detail::mix_session_device(enhanced, 1102),
                    "Preview rendering changed mixed audio or channel progression");
        }
        require(intermediate_frames > 60, "The scene lacks independently rendered intermediate motion");
        std::cout << (demo ? "Demo" : "Mission") << " intermediate frames " << intermediate_frames
                  << ", mean preview milliseconds " << preview_seconds * 1000 / 360 << '\n';
    }
}

}

int main(int argc, char** argv) {
    try {
        test_clock();
        test_motion();
        if (argc == 5 && std::string(argv[1]) == "--accessibility") {
            test_accessibility_resources(argv[2], argv[3], argv[4]);
        } else if ((argc == 4 || argc == 5) && std::string(argv[1]) == "--resources") {
            test_resources(argv[2], argv[3]);
            test_enhanced_resources(argv[2],argv[3],argc == 5 ? std::filesystem::path(argv[4]) : std::filesystem::path{});
        } else {
            require(argc == 1,
                    "Expected --resources GAME STARTUP [OUTPUT] or --accessibility GAME STARTUP OUTPUT");
        }
        std::cout << "Motion interpolation, discontinuities and presentation timing passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
