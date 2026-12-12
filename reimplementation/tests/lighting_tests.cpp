#include "../src/combat_lighting.hpp"
#include "../src/input_script.hpp"
#include "../src/suspend.hpp"
#include "../src/state_types.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <numeric>
#include <iostream>
#include <stdexcept>
namespace {
using namespace swiv3d;
using namespace swiv3d::detail;
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
std::vector<std::uint8_t> bytes(CombatLighting& lighting) {
    std::vector<std::uint8_t> result;
    StateArchive archive(result, StateMode::save);
    lighting.checkpoint(archive);
    return result;
}
void units() {
    require(light_level(0) == 0 && light_level(maximum_light_boost * 256) == light_levels,
            "Warm lighting strength mapping failed");
    CombatLighting lighting;
    lighting.emit(Behavior::ground_explosion, {0, 0, 0}, 3);
    LightField high(&lighting, LightingQuality::high, 1.0, 100, {0, 0, 0});
    require(high.sample(0, 0, 0) <= 24, "Explosion lighting overwhelms the material colours");
    require(high.sample(384, 0, 0) == 0, "Explosion light pool remains too broad");
    require(high.sample(0, 0, 0) > 0, "Explosion light did not illuminate its world position");
    require(high.sample(128, 0, 0) < high.sample(0, 0, 0), "Light did not attenuate with distance");
    require(high.sample(512, 0, 0) == 0 && high.sample(0, 513, 0) == 0, "Light escaped its radius");
    require(high.sample(32768, 0, 0) == high.sample(0, 0, 0), "Light did not wrap at the map seam");
    require(LightField(&lighting, LightingQuality::off, 1, 100, {}).sample(0, 0, 0) == 0,
            "Off lighting changed shading");
    require(LightField(&lighting, LightingQuality::high, 1, 0, {}).sample(0, 0, 0) == 0,
            "Zero flash setting retained a light");
    require(LightField(&lighting, LightingQuality::high, 1, 50, {}).sample(0, 0, 0) <=
                high.sample(0, 0, 0) / 2,
            "Flash setting did not scale lighting");
    require(LightField(&lighting, LightingQuality::low, 1, 100, {}).sample(300, 0, 0) == 0,
            "Low radius cap failed");
    lighting.advance();
    auto before = bytes(lighting);
    for (unsigned frame = 0; frame < 20; ++frame) {
        LightField preview(&lighting, LightingQuality::high, frame / 20.0, 100, {});
        require(preview.sample(0, 0, 0) <= maximum_light_boost,
                "Light overlap exceeded its intensity budget");
    }
    require(bytes(lighting) == before, "Preview sampling changed light state");
    CombatLighting resumed;
    StateArchive restore(before, StateMode::load);
    resumed.checkpoint(restore);
    restore.finish();
    require(bytes(lighting) == bytes(resumed), "Light checkpoint lost its lifecycle");
    for (unsigned tick = 0; tick < maximum_light_lifetime; ++tick) {
        lighting.advance();
        resumed.advance();
    }
    require(lighting.lights().empty() && bytes(lighting) == bytes(resumed),
            "Expired or restored light lifecycle failed");
    lighting.muzzle({0, 0, 0});
    lighting.muzzle({1, 0, 1});
    require(lighting.lights().size() == 1, "Co-located muzzle lights were not merged");
    for (unsigned tick = 0; tick < 3; ++tick) {
        lighting.advance();
    }
    require(lighting.lights().empty(), "Muzzle light outlived its three-tick budget");
    for (int event = 0; event < 100; ++event) {
        lighting.emit(Behavior::explosion, {event * 64 * 256, 0, 0}, 3);
    }
    require(lighting.lights().size() == maximum_combat_lights, "Light pool count budget failed");
    require(LightField(&lighting, LightingQuality::low, 1, 100, {}).size() == 4,
            "Low light count budget failed");
    require(LightField(&lighting, LightingQuality::high, 1, 100, {}).size() == 12,
            "High light count budget failed");
    require(LightField(&lighting, LightingQuality::high, 1, 100, {}).sample(0, 0, 0) <= maximum_light_boost,
            "Overlapping lights exceeded the shade budget");
    CombatLighting overlap;
    overlap.emit(Behavior::ground_explosion, {0, 0, 0}, 3);
    const auto single = LightField(&overlap, LightingQuality::high, 1, 100, {}).sample(0, 0, 0);
    overlap.emit(Behavior::ground_explosion, {33 * 256, 0, 0}, 3);
    const auto combined = LightField(&overlap, LightingQuality::high, 1, 100, {}).sample(0, 0, 0);
    require(combined > single && combined < single * 2 && combined <= 24,
            "Overlapping explosion lights lost their soft brightness limit");
    std::vector<CombatLight> invalid(1);
    invalid.front().lifetime = 0;
    std::vector<std::uint8_t> data;
    StateArchive writer(data, StateMode::save);
    writer(invalid);
    bool rejected = false;
    try {
        CombatLighting bad;
        StateArchive reader(data, StateMode::load);
        bad.checkpoint(reader);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Invalid light checkpoint was accepted");
}
void image(const MissionFrame& frame, const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << frame.size.width << ' ' << frame.size.height << "\n255\n";
    for (auto pixel : frame.pixels) {
        for (unsigned channel = 0; channel < 3; ++channel) {
            auto value = frame.palette[pixel * 3 + channel];
            out.put(static_cast<char>((value << 2) | (value >> 4)));
        }
    }
    require(static_cast<bool>(out), "Cannot write lighting capture");
}
std::vector<std::uint8_t> state_bytes(MissionState state) {
    std::vector<std::uint8_t> data;
    StateArchive archive(data, StateMode::save);
    archive(state);
    return data;
}
CombatLighting lights(Mission& mission) {
    std::vector<std::uint8_t> data;
    StateArchive writer(data, StateMode::save);
    mission.lighting_checkpoint(writer);
    CombatLighting result;
    StateArchive reader(data, StateMode::load);
    result.checkpoint(reader);
    reader.finish();
    return result;
}
void install(Mission& mission, CombatLighting& lighting) {
    auto data = bytes(lighting);
    StateArchive reader(data, StateMode::load);
    mission.lighting_checkpoint(reader);
    reader.finish();
}
void resources(const std::filesystem::path& game, const std::filesystem::path& startup,
               const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output), "Lighting output must be fresh");
    auto reference = start_mission(game, startup), session = start_mission(game, startup);
    render_session(reference);
    render_session(session);
    RenderTiming cache;
    cache.pass = RenderPass::preview;
    cache.output = RenderOutput::commands;
    render_session(reference, cache);
    render_session(session, cache);
    std::size_t peak = 0, changed = 0;
    unsigned muzzles = 0, explosions = 0;
    for (unsigned tick = 0; tick < 240; ++tick) {
        KeyboardState keys{};
        keys[0x39] = true;
        keys[0xc8] = tick % 80 < 20;
        keys[0xcd] = tick % 100 < 15;
        advance_session(reference, keys);
        advance_session(session, keys);
        const auto expected = render_session(reference), actual = render_session(session);
        require(expected.pixels == actual.pixels &&
                    state_bytes(reference.mission->state()) == state_bytes(session.mission->state()),
                "Lighting changed original frame or canonical state");
        const auto active = lights(*session.mission);
        peak = std::max(peak, active.lights().size());
        for (const auto& light : active.lights()) {
            muzzles += light.kind == LightKind::muzzle;
            explosions += light.kind == LightKind::explosion;
        }
        for (auto quality : {LightingQuality::low, LightingQuality::high}) {
            RenderTiming timing;
            timing.pass = RenderPass::preview;
            timing.lighting = quality;
            timing.interpolation = 0.5;
            timing.resolution = RenderResolution::r640x480;
            timing.fog = tick % 3 == 0 ? DistanceFog::on : DistanceFog::off;
            timing.combat_effects = tick % 2 == 0 ? CombatEffectQuality::high : CombatEffectQuality::original;
            auto lit = render_session(session, timing);
            timing.lighting = LightingQuality::off;
            auto unlit = render_session(session, timing);
            const auto difference =
                std::inner_product(lit.pixels.begin(), lit.pixels.end(), unlit.pixels.begin(), std::size_t{0},
                                   std::plus<std::size_t>{}, std::not_equal_to<std::uint8_t>{});
            changed += difference;
            if (tick == 32 && quality == LightingQuality::high) {
                std::int64_t warmth = 0;
                for (std::size_t i = 0; i < lit.pixels.size(); ++i) {
                    const auto a = lit.pixels[i] * 3, b = unlit.pixels[i] * 3;
                    warmth += int(lit.palette[a]) - int(unlit.palette[b]) - int(lit.palette[a + 2]) +
                              int(unlit.palette[b + 2]);
                }
                require(warmth >= 0, "Explosion lighting produced a cold blue ground patch");
            }
            require(lit.depth == unlit.depth && lit.palette == unlit.palette,
                    "Lighting changed world depth or palette identity");
            if (quality == LightingQuality::high && tick % 16 == 0 && difference > 0) {
                image(lit, output / ("lit-" + std::to_string(tick) + ".ppm"));
                image(unlit, output / ("unlit-" + std::to_string(tick) + ".ppm"));
            }
        }
        require(mix_session_device(reference, 1200) == mix_session_device(session, 1200),
                "Lighting changed controlled PCM");
    }
    require(peak > 0 && muzzles > 0 && explosions > 0 && changed > 0,
            "Normal combat failed to emit or render muzzle/explosion lights");
    save_suspend(reference, output / "reference.os3");
    save_suspend(session, output / "previewed.os3");
    std::ifstream a(output / "reference.os3", std::ios::binary),
        b(output / "previewed.os3", std::ios::binary);
    require(std::vector<char>((std::istreambuf_iterator<char>(a)), {}) ==
                std::vector<char>((std::istreambuf_iterator<char>(b)), {}),
            "Lighting previews changed complete retained state");
    std::cout << "240 committed updates and 480 lighting previews preserve full state, original frame and "
                 "PCM. Peak lights "
              << peak << ", muzzle observations " << muzzles << ", explosions " << explosions
              << ", changed pixels " << changed << '\n';
    auto request = session.mission->request();
    std::fill_n(request.mission_profile.begin() + 48, 4, 0);
    auto fatal = std::make_unique<Mission>(Archive::open(game / "TERRAN00.SLV"), request,
                                           session.frontend->configuration(), &session.globals);
    fatal->render(session.globals);
    for (unsigned tick = 0; tick < 40; ++tick) {
        fatal->advance({});
        fatal->render(session.globals);
    }
    require(fatal->state().phase == MissionPhase::failed, "Lighting retry fixture did not reach death");
    CombatLighting dying;
    dying.emit(Behavior::explosion, {0, 0, 0});
    install(*fatal, dying);
    fatal->restart();
    require(lights(*fatal).lights().empty(), "Restart retained combat lights");
    session = start_mission(game, startup);
    render_session(session);
    auto world = session.mission->state();
    auto player = std::find_if(world.entities.begin(), world.entities.end(),
                               [&](const auto& actor) { return actor.slot == world.player; });
    CombatLighting stress;
    for (int i = 0; i < 24; ++i) {
        const int x = player->words[7] + (i % 6 - 3) * 96 * 256,
                  z = player->words[9] + (i / 6 - 2) * 96 * 256;
        stress.emit(Behavior::ground_explosion, {x, session.mission->height(x, z), z}, 3);
    }
    install(*session.mission, stress);
    require(lights(*session.mission).lights().size() == maximum_combat_lights,
            "Lighting stress fixture did not fill its pool");
    std::ofstream measurements(output / "measurements.csv");
    measurements << "width,height,quality,lights,changed_pixels,unlit_ms,lit_ms\n";
    for (auto resolution :
         {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960}) {
        for (auto quality : {LightingQuality::low, LightingQuality::high}) {
            RenderTiming timing;
            timing.pass = RenderPass::preview;
            timing.resolution = resolution;
            timing.draw_distance = DrawDistance::maximum;
            double unlit_ms = 0, lit_ms = 0;
            MissionFrame unlit, lit;
            constexpr unsigned samples = 8;
            for (unsigned sample = 0; sample < samples; ++sample) {
                timing.lighting = LightingQuality::off;
                auto start = std::chrono::steady_clock::now();
                unlit = render_session(session, timing);
                unlit_ms +=
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                        .count();
                timing.lighting = quality;
                start = std::chrono::steady_clock::now();
                lit = render_session(session, timing);
                lit_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                              .count();
            }
            const auto difference =
                std::inner_product(lit.pixels.begin(), lit.pixels.end(), unlit.pixels.begin(), std::size_t{0},
                                   std::plus<std::size_t>{}, std::not_equal_to<std::uint8_t>{});
            require(difference > 0, "Saturated lights rendered no terrain/object illumination");
            measurements << lit.size.width << ',' << lit.size.height << ',' << static_cast<int>(quality)
                         << ',' << stress.lights().size() << ',' << difference << ',' << unlit_ms / samples
                         << ',' << lit_ms / samples << '\n';
            image(lit, output / ("stress-" + std::to_string(lit.size.width) + "-" +
                                 std::to_string(static_cast<int>(quality)) + ".ppm"));
        }
    }
}
}
int main(int argc, char** argv) {
    try {
        units();
        if (argc == 5 && std::string(argv[1]) == "--resources") {
            resources(argv[2], argv[3], argv[4]);
        } else {
            require(argc == 1, "Expected --resources GAME STARTUP OUTPUT");
        }
        std::cout << "Combat lighting placement, lifecycle and budgets passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
