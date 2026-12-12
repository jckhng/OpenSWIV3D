#include "../src/motion.hpp"
#include "../src/clock.hpp"
#include "../src/input_script.hpp"
#include "../src/mission_render.hpp"
#include "../src/hud.hpp"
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
    unsigned frames = 0;
    for (unsigned millisecond = 0; millisecond < 10000; ++millisecond) {
        clock.elapse(1000000);
        if (clock.take_frame()) { ++frames; }
    }
    require(frames == 600, "60 fps presentation accumulated deadline drift");
    clock.elapse(1000000000);
    require(clock.take_frame() && !clock.take_frame(), "A host stall queued duplicate catch-up presentations");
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
    const auto flash = detail::interpolate_motion(previous, current, 0.5, {1});
    require((flash.entities[0].words[1] & 0x20000) != 0 && current.entities[0].words[1] == 0 &&
            (detail::interpolate_motion(previous, current, 0.5).entities[0].words[1] & 0x20000) == 0,
            "Committed hit flashes vanished from previews, leaked into simulation or outlived their frame");
    const auto beginning = detail::interpolate_motion(previous, current, 0.0);
    require(beginning.entities[0].words[7] == (1 << 23) - 100 && beginning.grid[63] == 1,
            "Interpolation did not relink the previous actor cell");
    require(current.entities[0].words[7] == 100 && current.grid[63] == no_entity,
            "Interpolation mutated retained gameplay state");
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
                                      std::to_string(frame.size.width) + "-" + std::to_string(hud) + "-" +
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
        for (int weapon = 0; weapon < 20; ++weapon) {
            state.weapons.requested = weapon;
            auto frame = world;
            detail::draw_initial_hud(frame, session.globals, session.frontend->state(), state,
                                     session.mission->resource(103), session.mission->resource(108),
                                     session.mission->resource(11003), detail::MapMarkers::normal,
                                     {150, 150, 100, 100});
            write_frame(frame, output / ("inventory-" + std::to_string(frame.size.width) + "-" +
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
