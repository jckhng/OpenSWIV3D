#include "effects_fixture.hpp"
#include "../src/impact_audio.hpp"
#include "../src/combat_lighting.hpp"
#include "../src/suspend.hpp"
#include "../src/input_script.hpp"
#include "../src/state_types.hpp"
#include "../src/combat.hpp"
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
using namespace swiv3d;
using namespace swiv3d::detail;
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
std::vector<std::uint8_t> bytes(CombatEffects& effects) {
    std::vector<std::uint8_t> result;
    StateArchive archive(result, StateMode::save);
    effects.checkpoint(archive);
    return result;
}
void impact_audio() {
    std::vector<std::int16_t> samples(device_audio_rate, 0);
    for (auto levels : {OutputLevels{0, 100, 100}, OutputLevels{100, 100, 0}, OutputLevels{}}) {
        host::ImpactAudio sound;
        sound.trigger(100);
        sound.mix(samples, levels, levels.master && levels.effects ? 0 : 255);
        require(std::all_of(samples.begin(), samples.end(), [](int s) { return s == 0; }),
                "Muted impact reached device output");
    }
    host::ImpactAudio sound;
    sound.trigger(100);
    sound.mix(samples, {100, 0, 100}, 255);
    require(std::any_of(samples.begin(), samples.end(), [](int s) { return s != 0; }),
            "No impact when only music was muted");
    std::vector<std::int16_t> tail(256, 1);
    sound.mix(tail, {}, 255);
    require(std::all_of(tail.begin(), tail.end(), [](int s) { return s == 1; }),
            "Impact audio did not stop");
}
void destruction() {
    CombatEffects effects;
    const auto floor = [](int, int) { return 7 * 256; };
    effects.destroy({0, floor(0, 0), 0}, 3);
    CombatEffects left, right;
    left.emit(Behavior::bang, {}, 1, {-2000, 0, 0});
    right.emit(Behavior::bang, {}, 1, {2000, 0, 0});
    require(!left.particles().empty() && left.particles().front().velocity[0] < right.particles().front().velocity[0],
            "Impact direction did not affect sparks");
    require(effects.impulse(0, 0, 1) > 0 && effects.impulse(2048 * 256, 0, 1) == 0,
            "Blast camera response lost distance attenuation");
    std::vector<CombatLight> lights;
    effects.append_glows(lights);
    require(effects.has_glows() && !lights.empty(), "New wreck has no light");
    CombatLighting quiet;
    require(LightField(&quiet, LightingQuality::high, 1, 100, {}, &effects).size() > 0 &&
                LightField(&quiet, LightingQuality::high, 1, 0, {}, &effects).size() == 0,
            "Afterglow needs a live explosion or ignores reduced flashes");
    require(effects.scorch(0, 0) > effects.scorch(511, 0) && effects.scorch(511, 0) > 0 &&
                effects.scorch(4, 0) == 0, "Scorch does not follow wrapped terrain");
    require(effects.impact(0, 0) > 0 && effects.impact(2048 * 256, 0) == 0,
            "Impact did not attenuate with distance");
    for (int i = 0; i < 6; ++i) {
        effects.advance(floor);
    }
    require(effects.impact(0, 0) > 0 && effects.particles().empty(),
            "Missing secondary impact or original particle pool changed");
    std::vector<std::uint8_t> snapshot;
    StateArchive writer(snapshot, StateMode::save);
    effects.destruction_checkpoint(writer);
    CombatEffects restored;
    StateArchive reader(snapshot, StateMode::load);
    restored.destruction_checkpoint(reader);
    reader.finish();
    require(effects.scorch(0, 0) == restored.scorch(0, 0), "Lost suspended scorch");
    std::vector<VisualParticle> visible;
    for (int i = 0; i < 500; ++i) {
        visible.clear();
        effects.append_destruction(visible);
        if (i == 120 || i == 350) {
            require(std::any_of(visible.begin(), visible.end(), [](const auto& p) {
                return p.kind == ParticleKind::fire;
            }), "Large wreck stopped burning early");
        }
        std::vector<VisualParticle> copy;
        restored.append_destruction(copy);
        require(copy.size() == visible.size(), "Restored destruction count differs");
        for (std::size_t j = 0; j < copy.size(); ++j) {
            require(copy[j].position == visible[j].position && copy[j].age == visible[j].age,
                    "Restored destruction drifted");
        }
        effects.advance(floor);
        restored.advance(floor);
    }
    lights.clear();
    effects.append_glows(lights);
    require(!effects.has_glows() && lights.empty() && effects.impulse(0, 0, 1) == 0, "Expired wreck kept glowing or shaking");
    require(!visible.empty() && effects.impact(0, 0) == 0, "Missing wreckage or repeated feedback");
    for (const auto& p : visible) {
        require(p.kind == ParticleKind::debris && p.position == p.previous && p.spin == 0 &&
                    p.position[1] >= floor(0, 0), "Wreckage did not settle on terrain");
    }
    for (unsigned i = 0; i < maximum_destruction_sites; ++i) {
        effects.destroy({static_cast<int>((i + 1) * 512 * 256), 0, 0}, 3);
    }
    require(effects.scorch(0, 0) == 0, "Oldest destruction site was not retired");
}
void units() {
    impact_audio();
    destruction();
    require(flame_opacity(0) == 0 && flame_opacity(32) == 0 && flame_opacity(64) == 0 &&
                flame_opacity(80) == 0,
            "Flame transparency groups were lost");
    for (int sample = 0; sample < 128; ++sample) {
        require(fade_flame_sample(static_cast<std::uint8_t>(sample), 16) == sample &&
                    flame_opacity(fade_flame_sample(static_cast<std::uint8_t>(sample), 0)) == 0,
                "Particle fade changed its colour group or full-opacity sample");
    }
    CombatEffects a, b;
    const auto floor = [](int, int) { return 0; };
    for (unsigned tick = 0; tick < 200; ++tick) {
        a.advance(floor);
        b.advance(floor);
        if (tick < 90) {
            const auto behavior = tick % 3 == 0   ? Behavior::ground_explosion
                                  : tick % 3 == 1 ? Behavior::bang
                                                  : Behavior::smoke;
            a.emit(behavior, {1, 256, 0}, 3);
            b.emit(behavior, {1, 256, 0}, 3);
        }
        require(bytes(a) == bytes(b), "Visual RNG or particle update is nondeterministic");
        require(a.particles().size() <= maximum_visual_particles, "Visual particle pool exceeded its budget");
    }
    require(a.particles().empty(), "Expired visual particles survived their lifetime limit");
    for (unsigned event = 0; event < 100; ++event) {
        a.emit(Behavior::ground_explosion, {0, 0, 0}, 3);
    }
    require(a.particles().size() <= maximum_emission_per_tick, "Burst emission exceeded its per-tick limit");
    auto saved = bytes(a);
    StateArchive restore(saved, StateMode::load);
    b.checkpoint(restore);
    restore.finish();
    require(bytes(a) == bytes(b), "Particle checkpoint lost its RNG, previous position or lifetime");
    for (unsigned tick = 0; tick < 40; ++tick) {
        a.advance(floor);
        b.advance(floor);
    }
    require(bytes(a) == bytes(b), "Restored visual simulation diverged");
    {
        std::uint32_t seed = 1;
        unsigned emitted = 0;
        std::vector<VisualParticle> invalid(1);
        invalid.front().lifetime = 0;
        std::vector<std::uint8_t> encoded;
        StateArchive writer(encoded, StateMode::save);
        writer(seed, emitted, invalid);
        bool rejected = false;
        try {
            CombatEffects bad;
            StateArchive reader(encoded, StateMode::load);
            bad.checkpoint(reader);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        require(rejected, "Invalid particle lifetime survived checkpoint validation");
    }
    fixture::Effects scene;
    require(scene.effects.particles().size() == maximum_visual_particles,
            "Stress fixture did not fill the particle pool");
    auto plain = scene.frame, wash = scene.frame;
    const CombatEffects empty;
    draw_combat_effects(wash, empty, scene.view, *scene.assets);
    scene.view.quality = CombatEffectQuality::low;
    draw_combat_effects(plain, empty, scene.view, *scene.assets);
    require(plain.pixels == scene.frame.pixels && wash.pixels != plain.pixels &&
                wash.pixels[63 * 128 + 62] == 10 && wash.pixels[63 * 128 + 65] != 10,
            "Rotor wash ignored the effects setting or foreground occlusion");
    CombatEffects site;
    site.destroy({64 * 256, 0, 512 * 256}, 3);
    auto view = scene.view;
    view.wash = {};
    auto wreck = scene.frame;
    draw_combat_effects(wreck, site, view, *scene.assets);
    require(wreck.pixels == scene.frame.pixels, "Low quality drew destruction");
    view.quality = CombatEffectQuality::high;
    draw_combat_effects(wreck, site, view, *scene.assets);
    require(wreck.pixels != scene.frame.pixels, "High quality lost destruction");
    auto low = scene.frame, high = scene.frame;
    scene.view.quality = CombatEffectQuality::low;
    const auto low_stats = draw_combat_effects(low, scene.effects, scene.view, *scene.assets);
    scene.view.quality = CombatEffectQuality::high;
    const auto high_stats = draw_combat_effects(high, scene.effects, scene.view, *scene.assets);
    require(low_stats.drawn <= 96 && high_stats.drawn <= 256 && high_stats.drawn > low_stats.drawn,
            "Particle quality/count budgets failed");
    require(low_stats.covered_pixels <= 128 * 128 / 2 && high_stats.covered_pixels <= 128 * 128 * 2,
            "Particle coverage budget failed");
    unsigned changed = 0;
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            if (x < 64) {
                require(high.pixels[y * 128 + x] == 10 && high.depth[y * 128 + x] == 100,
                        "Particle leaked through foreground geometry");
            } else {
                changed += high.pixels[y * 128 + x] != 10;
            }
        }
    }
    require(changed > 10, "Enhanced effects rendered no visible pixels");
    scene.view.wash = {};
    auto hidden = scene.frame;
    scene.view.fog = DistanceFog::on;
    scene.view.far_depth = 550;
    draw_combat_effects(hidden, scene.effects, scene.view, *scene.assets);
    require(hidden.pixels == scene.frame.pixels, "Particles crossed the fully fogged far range");
    scene.view.fog = DistanceFog::off;
    scene.view.far_depth = original_draw_depth;
    const auto before = bytes(scene.effects);
    for (unsigned frame = 0; frame < 20; ++frame) {
        auto preview = scene.frame;
        scene.view.interpolation = frame / 20.0;
        draw_combat_effects(preview, scene.effects, scene.view, *scene.assets);
    }
    require(bytes(scene.effects) == before, "Preview rendering advanced visual RNG or particles");
}
std::vector<std::uint8_t> state_bytes(MissionState state) {
    std::vector<std::uint8_t> result;
    StateArchive archive(result, StateMode::save);
    archive(state);
    return result;
}
void observer() {
    const auto make = [] {
        auto state = std::make_unique<MissionState>();
        state->player = 3000;
        state->free_slot = 2998;
        state->grid.fill(no_entity);
        for (int slot : {3000, 2999}) {
            EntityState actor;
            actor.slot = slot;
            auto& w = actor.words;
            w[1] = slot == 3000 ? 0x40 : 0xc03b;
            w[2] = slot == 3000 ? 496 : 0;
            w[7] = w[9] = 16384;
            w[8] = slot == 3000 ? 20480 : 0;
            w[16] = -1;
            w[19] = 990;
            w[22] = w[23] = slot;
            w[26] = static_cast<int>(slot == 3000 ? Behavior::dummy_craft : Behavior::bullet);
            w[0] = state->grid[0];
            state->grid[0] = slot;
            state->entities.push_back(actor);
        }
        return state;
    };
    auto a = make(), b = make();
    CombatEffects effects;
    unsigned observed = 0;
    const auto height = [](int, int) { return 0; };
    const auto resource = [](std::uint32_t) {
        std::vector<std::uint8_t> model(32);
        model[12] = 100;
        return model;
    };
    Combat reference(*a, height, resource);
    Combat hooked(*b, height, resource, {}, {}, std::nullopt, {},
                  [&](const EntityState& actor, Behavior behavior) {
                      ++observed;
                      effects.emit(behavior, {actor.words[7], actor.words[8], actor.words[9]});
                  });
    for (unsigned tick = 0; tick < 60; ++tick) {
        effects.advance(height);
        reference.advance({});
        hooked.advance({});
        require(state_bytes(*a) == state_bytes(*b),
                "Presentation event observation changed original combat state or RNG");
    }
    require(observed > 0, "Combat callback failed to report a real projectile impact");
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
    require(static_cast<bool>(out), "Cannot write effects capture");
}
void resources(const std::filesystem::path& game, const std::filesystem::path& startup,
               const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output), "Effects output must be fresh");
    auto reference = start_mission(game, startup), session = start_mission(game, startup);
    render_session(reference);
    render_session(session);
    RenderTiming cache;
    cache.pass = RenderPass::preview;
    cache.output = RenderOutput::commands;
    render_session(reference, cache);
    render_session(session, cache);
    RenderTiming hover;
    hover.pass = RenderPass::preview;
    hover.resolution = RenderResolution::r1280x720;
    hover.combat_effects = CombatEffectQuality::low;
    const auto still = render_session(session, hover);
    hover.combat_effects = CombatEffectQuality::high;
    const auto wash = render_session(session, hover);
    std::size_t changed = 0;
    for (std::size_t i = 0; i < wash.pixels.size(); ++i) {
        if (wash.pixels[i] != still.pixels[i]) {
            ++changed;
        }
    }
    image(wash, output / "hover.ppm");
    std::cout << "Rotor wash changed " << changed << " pixels\n";
    require(changed > wash.pixels.size() / 200, "First mission rotor wash is barely visible");
    std::size_t peak = 0, captures = 0;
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
                "Enhanced effects changed the next committed frame or gameplay state");
        std::vector<std::uint8_t> particle_state;
        StateArchive save(particle_state, StateMode::save);
        session.mission->effects_checkpoint(save);
        CombatEffects retained;
        StateArchive load(particle_state, StateMode::load);
        retained.checkpoint(load);
        load.finish();
        peak = std::max(peak, retained.particles().size());
        for (auto quality : {CombatEffectQuality::low, CombatEffectQuality::high}) {
            RenderTiming preview;
            preview.pass = RenderPass::preview;
            preview.resolution = RenderResolution::r640x480;
            preview.combat_effects = quality;
            preview.fog = tick % 3 == 0 ? DistanceFog::on : DistanceFog::off;
            preview.interpolation = 0.5;
            const auto frame = render_session(session, preview);
            if (!retained.particles().empty() && captures < 8 && tick % 8 == 0 &&
                quality == CombatEffectQuality::high) {
                image(frame, output / ("mission-" + std::to_string(tick) + ".ppm"));
                preview.combat_effects = CombatEffectQuality::original;
                image(render_session(session, preview),
                      output / ("original-" + std::to_string(tick) + ".ppm"));
                ++captures;
            }
        }
        require(mix_session_device(reference, 1200) == mix_session_device(session, 1200),
                "Enhanced effects changed controlled audio");
    }
    require(peak > 0 && captures > 0, "Normal-entry combat emitted no enhanced effects");
    save_suspend(reference, output / "reference.os3");
    save_suspend(session, output / "previewed.os3");
    std::ifstream a(output / "reference.os3", std::ios::binary),
        b(output / "previewed.os3", std::ios::binary);
    require(std::vector<char>((std::istreambuf_iterator<char>(a)), {}) ==
                std::vector<char>((std::istreambuf_iterator<char>(b)), {}),
            "Effects previews changed complete retained state");
    std::cout << "240 committed updates and 480 effects previews preserve full state, next frame and PCM. "
                 "Peak natural particles "
              << peak << '\n';

    auto fatal_request = session.mission->request();
    std::fill_n(fatal_request.mission_profile.begin() + 48, 4, 0);
    auto fatal = std::make_unique<Mission>(Archive::open(game / "TERRAN00.SLV"), fatal_request,
                                           session.frontend->configuration(), &session.globals);
    fatal->render(session.globals);
    for (unsigned tick = 0; tick < 40; ++tick) {
        fatal->advance({});
        fatal->render(session.globals);
    }
    require(fatal->state().phase == MissionPhase::failed, "Effects retry fixture did not reach death");
    std::vector<std::uint8_t> dying;
    StateArchive dying_archive(dying, StateMode::save);
    fatal->effects_checkpoint(dying_archive);
    CombatEffects live;
    StateArchive dying_reader(dying, StateMode::load);
    live.checkpoint(dying_reader);
    require(!live.particles().empty(), "Retry fixture had no surviving death effects");
    fatal->restart();
    std::vector<std::uint8_t> reset;
    StateArchive reset_archive(reset, StateMode::save);
    fatal->effects_checkpoint(reset_archive);
    CombatEffects empty;
    require(reset == bytes(empty), "Mission retry retained visual particles or RNG");
    std::cout << "Death/retry resets visual particles and RNG\n";
    std::ofstream measurements(output / "stress.csv");
    measurements << "width,height,quality,pool,drawn,covered_pixels,mean_draw_ms\n";
    for (auto resolution :
         {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960}) {
        RenderTiming base;
        base.pass = RenderPass::preview;
        base.resolution = resolution;
        base.depth = DepthOutput::world;
        base.overlays = OverlayMode::none;
        const auto world = session.mission->render(session.globals, base);
        base.output = RenderOutput::commands;
        const auto commands = session.mission->render(session.globals, base);
        CombatEffects stress;
        const auto state = session.mission->state();
        const auto player = std::find_if(state.entities.begin(), state.entities.end(),
                                         [&](const auto& actor) { return actor.slot == state.player; });
        const std::array<std::int32_t, 3> origin{player->words[7], player->words[8] + 32 * 256,
                                                 player->words[9] + 120 * 256};
        for (unsigned tick = 0; tick < 12; ++tick) {
            stress.advance([&](int, int) { return origin[1] - 100 * 256; });
            stress.emit(Behavior::ground_explosion, origin, 3);
        }
        for (auto quality : {CombatEffectQuality::low, CombatEffectQuality::high}) {
            EffectsView view;
            view.clip = {1, 1, world.size.width - 2, world.size.height - 2};
            view.quality = quality;
            view.projection_width = world.size.width - 2;
            view.projection_height = resolution == RenderResolution::original ? view.projection_width * 5 / 3
                                                                              : view.projection_width;
            double elapsed = 0;
            MissionFrame rendered;
            EffectsDrawStats stats;
            constexpr unsigned samples = 12;
            for (unsigned sample = 0; sample < samples; ++sample) {
                rendered = world;
                const auto start = std::chrono::steady_clock::now();
                stats = draw_combat_effects(rendered, stress, view, *commands.raster->assets());
                elapsed += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                               .count();
            }
            const auto milliseconds = elapsed / samples;
            require(stats.drawn > 0 &&
                        stats.drawn <= (quality == CombatEffectQuality::low ? low_effect_particles
                                                                            : high_effect_particles),
                    "Stress particle count is empty or over budget");
            const auto pixels = static_cast<std::size_t>(world.size.width) * world.size.height;
            require(stats.covered_pixels <= (quality == CombatEffectQuality::low ? pixels / 2 : pixels * 2),
                    "Stress coverage exceeded its budget");
            measurements << world.size.width << ',' << world.size.height << ',' << static_cast<int>(quality)
                         << ',' << stress.particles().size() << ',' << stats.drawn << ','
                         << stats.covered_pixels << ',' << milliseconds << '\n';
            image(rendered, output / ("stress-" + std::to_string(world.size.width) + "-" +
                                      std::to_string(static_cast<int>(quality)) + ".ppm"));
        }
    }
}
}
int main(int argc, char** argv) {
    try {
        units();
        observer();
        if (argc == 5 && std::string(argv[1]) == "--resources") {
            resources(argv[2], argv[3], argv[4]);
        } else {
            require(argc == 1, "Expected --resources GAME STARTUP OUTPUT");
        }
        std::cout << "Combat effects determinism, lifecycle, occlusion and budgets passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
