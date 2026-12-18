#include "../src/gles_renderer.hpp"
#include "../src/input_script.hpp"
#include "../src/edition.hpp"
#include "../src/alpha.hpp"
#include "../src/game_text.hpp"
#include "../src/visibility.hpp"
#include "effects_fixture.hpp"
#include "asset_pack_fixture.hpp"
#include "../src/combat_lighting.hpp"

#ifdef SWIV3D_DESKTOP_GL_TEST
#include "../src/sdl_runtime.hpp"
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <algorithm>
#include <fstream>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

#ifdef SWIV3D_DESKTOP_GL_TEST
class Context {
public:
    static constexpr auto profile = swiv3d::host::GlProfile::desktop;
    static void* resolve(const char* name) { return SDL_GL_GetProcAddress(name); }
    Context() {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        window_.reset(SDL_CreateWindow("OpenSWIV3D test", 0, 0, 640, 480, SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL));
        if (!window_ || !(context_ = SDL_GL_CreateContext(window_.get()))) {
            throw swiv3d::host::sdl_error("Cannot create hidden OpenGL context");
        }
    }
    ~Context() { SDL_GL_DeleteContext(context_); }

private:
    swiv3d::host::SdlSubsystem runtime_{SDL_INIT_VIDEO};
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    SDL_GLContext context_ = nullptr;
};
#else
class Context {
public:
    static constexpr auto profile = swiv3d::host::GlProfile::embedded;
    static void* resolve(const char* name) { return reinterpret_cast<void*>(eglGetProcAddress(name)); }
    Context() {
        const auto platform =
            reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
        display_ = platform ? platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                            : eglGetDisplay(EGL_DEFAULT_DISPLAY);
        require(display_ != EGL_NO_DISPLAY && eglInitialize(display_, nullptr, nullptr),
                "Cannot initialize offscreen EGL");
        require(eglBindAPI(EGL_OPENGL_ES_API), "Cannot select EGL GLES API");
        const EGLint attributes[]{EGL_SURFACE_TYPE,
                                  EGL_PBUFFER_BIT,
                                  EGL_RENDERABLE_TYPE,
                                  EGL_OPENGL_ES3_BIT_KHR,
                                  EGL_RED_SIZE,
                                  8,
                                  EGL_GREEN_SIZE,
                                  8,
                                  EGL_BLUE_SIZE,
                                  8,
                                  EGL_NONE};
        EGLConfig config{};
        EGLint count = 0;
        require(eglChooseConfig(display_, attributes, &config, 1, &count) && count == 1, "No GLES3 EGL configuration");
        const EGLint dimensions[]{EGL_WIDTH, 640, EGL_HEIGHT, 480, EGL_NONE};
        surface_ = eglCreatePbufferSurface(display_, config, dimensions);
        const EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, version);
        require(surface_ != EGL_NO_SURFACE && context_ != EGL_NO_CONTEXT &&
                    eglMakeCurrent(display_, surface_, surface_, context_),
                "Cannot create offscreen GLES3 context");
    }
    ~Context() {
        if (display_ == EGL_NO_DISPLAY) {
            return;
        }
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context_ != EGL_NO_CONTEXT) {
            eglDestroyContext(display_, context_);
        }
        if (surface_ != EGL_NO_SURFACE) {
            eglDestroySurface(display_, surface_);
        }
        eglTerminate(display_);
    }

private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
};
#endif

void test_blending(swiv3d::host::GlesRenderer& gpu) {
    using namespace swiv3d;
    auto assets = std::make_shared<detail::RasterAssets>();
    assets->level.resize(65536);
    for (unsigned code = 0; code < 256; ++code) {
        for (unsigned background = 0; background < 256; ++background) {
            assets->level[code * 256 + background] = static_cast<std::uint8_t>(code ^ background);
        }
    }
    MissionFrame frame;
    frame.raster = std::make_shared<detail::RasterScene>(frame.size, assets);
    frame.raster->solid({10, 10, 4, 4}, 7);
    frame.raster->lookup({10, 10, 4, 4}, 4, 0);
    frame.raster->lookup({11, 11, 1, 1}, 8, 0);
    frame.raster->finish();
    gpu.render(frame);
    const auto pixels = gpu.pixels();
    require(pixels[10 * image_width + 10] == 3 && pixels[11 * image_width + 11] == 11 && pixels[0] == 0,
            "GPU indexed blending lost draw order, lookup identity or clear colour");
    gpu.present(640, 480, host::DisplayScaling::aspect);
}

void test_stream_reuse(swiv3d::host::GlesRenderer& gpu) {
    using namespace swiv3d;
    using namespace swiv3d::detail;
    auto assets = std::make_shared<RasterAssets>();
    assets->extra.resize(2 * 256);
    assets->extra[7] = 7;
    assets->extra[256 + 3] = 17;
    constexpr int one_light_level = maximum_light_boost * 256 / light_levels;
    MissionFrame frame;
    frame.size = {128, 80};
    // Grow all three streams, then shrink, clear and refill them with different values.
    for (int count : {1, frame.size.width * frame.size.height, 31, 0, 8193}) {
        frame.raster = std::make_shared<RasterScene>(frame.size, assets, RasterDepthMode::camera,
                                                     RasterLightMode::warm);
        const bool lit = count % 2 == 0;
        for (int i = 0; i < count; ++i) {
            RasterSpan span;
            span.x = i % frame.size.width;
            span.y = i / frame.size.width;
            span.height = 1;
            span.source = lit ? 3 : 7;
            span.flags = raster_warm_light;
            frame.raster->append(span, {count * depth_scale, 0}, {lit ? one_light_level : 0, 0});
        }
        gpu.render(frame);
        const auto pixels = gpu.pixels();
        const auto depth = gpu.depth();
        require(depth.size() == pixels.size(), "Missing GPU stream depth");
        for (int i = 0; i < frame.size.width * frame.size.height; ++i) {
            require(pixels[i] == (i < count ? (lit ? 17 : 7) : 0) && depth[i] == (i < count ? count : 0),
                    "GPU stream reuse retained stale colour, depth or light commands");
        }
    }
}

void test_ground_sampling(swiv3d::host::GlesRenderer& gpu) {
    using namespace swiv3d;
    using namespace swiv3d::detail;
    auto assets = std::make_shared<RasterAssets>();
    assets->water = 0x8100;
    assets->level.resize(0x8100 + 131072);
    for (int shade = 0; shade < 128; ++shade) {
        for (int colour = 0; colour < 256; ++colour) {
            assets->level[256 + shade * 256 + colour] = static_cast<std::uint8_t>(colour);
        }
    }
    for (unsigned i = 0; i < 131072; ++i) {
        assets->level[0x8100 + i] = static_cast<std::uint8_t>(i >> 12);
    }
    MissionFrame frame;
    frame.size = {8, 96};
    frame.raster = std::make_shared<RasterScene>(frame.size, assets);
    RasterSpan span;
    span.width = 8;
    span.height = 96;
    span.operation = RasterOp::terrain;
    span.source = 0;
    span.table = 256;
    span.u = (1024 << 12) | 1000;
    span.du = 4094;
    frame.raster->append(span);
    gpu.render(frame);
    const auto legacy = gpu.pixels();
    require(legacy[0] == 16 && legacy[64 * 8] == 17, "Legacy packed terrain control changed");
    constexpr int reciprocal = 65536;
    frame.raster = std::make_shared<RasterScene>(frame.size, assets);
    span.operation = RasterOp::terrain_perspective;
    span.source = 1024 * reciprocal;
    span.table = 0;
    span.u = 62 * reciprocal;
    span.du = -reciprocal / 8;
    span.auxiliary = reciprocal;
    frame.raster->append(span);
    gpu.render(frame);
    const auto modern = gpu.pixels();
    require(std::all_of(modern.begin(), modern.end(), [](auto colour) { return colour == 16; }),
            "High-resolution terrain UV crossed into another material");

    // Two crossing faces over the ground. The near leaf has a transparent hole.
    for (auto mode : {RasterDepthMode::none, RasterDepthMode::camera}) {
        frame.raster = std::make_shared<RasterScene>(frame.size, assets, mode);
        span.flags = raster_depth_test;
        frame.raster->append(span, {256 * 256, 0});
        const auto face = [&](int x, int tile, int depth, int step) {
            RasterSpan model;
            model.x = x;
            model.height = frame.size.height;
            model.operation = RasterOp::textured_separate;
            model.flags = raster_depth_test | raster_masked_texel;
            model.source = assets->water + tile * 4096;
            model.table = 256;
            model.auxiliary = depth * 256;
            model.dauxiliary = step * 256;
            frame.raster->append(model, {model.auxiliary, model.dauxiliary});
        };
        face(0, 3, 180, 1);
        face(0, 0, 120, 0);
        face(0, 5, 240, 0);
        face(1, 7, 410, 0);
        face(2, 9, 256, 0);
        gpu.render(frame);
        const auto pixels = gpu.pixels();
        require(pixels[0] == 3 && pixels[80 * frame.size.width] == 5 && pixels[1] == 16 && pixels[2] == 9,
                "Crossed foliage, hidden scenery or a ground-level pad failed depth testing");
    }
}
void test_effects(swiv3d::host::GlesRenderer& gpu) {
    using namespace swiv3d;
    fixture::Effects fixture;
    fixture.effects.destroy({64 * 256, 0, 384 * 256}, 3);
    for (int tick = 0; tick < 8; ++tick) {
        fixture.effects.advance([](int, int) { return 0; });
    }
    for (auto quality : {CombatEffectQuality::low, CombatEffectQuality::high}) {
        for (double interpolation : {0.0, 0.5, 1.0}) {
            fixture.view.quality = quality;
            fixture.view.interpolation = interpolation;
            auto cpu = fixture.frame, commands = fixture.frame;
            detail::draw_combat_effects(cpu, fixture.effects, fixture.view, *fixture.assets);
            commands.raster = std::make_shared<detail::RasterScene>(commands.size, fixture.assets,
                                                                    detail::RasterDepthMode::camera);
            for (int y = 0; y < commands.size.height; ++y) {
                for (int x = 0; x < commands.size.width; ++x) {
                    detail::RasterSpan span;
                    span.x = x;
                    span.y = y;
                    span.height = 1;
                    span.source = commands.pixels[y * 128 + x];
                    commands.raster->append(span, {commands.depth[y * 128 + x] * 256, 0});
                }
            }
            detail::draw_combat_effects(commands, fixture.effects, fixture.view, *fixture.assets);
            gpu.render(commands);
            require(gpu.pixels() == cpu.pixels && gpu.depth() == cpu.depth,
                    "Particle CPU/GLES colour or depth mismatch");
        }
    }
}
void test_fog(swiv3d::host::GlesRenderer& gpu) {
    using namespace swiv3d;
    auto assets = std::make_shared<detail::RasterAssets>();
    assets->level.resize(65536);
    for (int code = 0; code < 256; ++code) {
        for (int background = 0; background < 256; ++background) {
            assets->level[code * 256 + background] = static_cast<std::uint8_t>(code ^ background);
        }
    }
    MissionFrame frame;
    frame.size = {8, 8};
    for (int index = 0; index < 256; ++index) {
        for (int channel = 0; channel < 3; ++channel) {
            frame.palette[index * 3 + channel] = static_cast<std::uint8_t>(index / 4);
        }
    }
    assets->extra = detail::make_fog_palette(frame.palette);
    frame.raster = std::make_shared<detail::RasterScene>(frame.size, assets, detail::RasterDepthMode::camera);
    detail::RasterSpan span;
    span.width = 8;
    span.height = 8;
    span.source = 200;
    frame.raster->append(span, {100 * detail::depth_scale, 100 * detail::depth_scale});
    frame.raster->lookup({1, 1, 2, 2}, 4, 0);
    span.operation = detail::RasterOp::fog;
    span.table = -1;
    span.shade = 100;
    span.auxiliary = 700;
    frame.raster->append(span);
    frame.raster->solid({0, 0, 1, 1}, 77);
    gpu.render(frame);
    const auto pixels = gpu.pixels();
    const auto depth = gpu.depth();
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            const int z = (y + 1) * 100;
            const int colour = x >= 1 && x <= 2 && y >= 1 && y <= 2 ? 200 ^ 4 : 200;
            const int expected =
                x == 0 && y == 0 ? 77 : assets->extra[detail::fog_level(z, {100, 700}, x, y) * 256 + colour];
            require(pixels[y * 8 + x] == expected && depth[y * 8 + x] == z,
                    "GLES fog, depth or overlay ordering differs from CPU");
        }
    }
}
void test_alpha_boxes(swiv3d::host::GlesRenderer& gpu) {
    using namespace swiv3d;
    auto assets = std::make_shared<detail::RasterAssets>();
    assets->level.resize(65536);
    for (unsigned code = 0; code < 256; ++code) {
        for (unsigned background = 0; background < 256; ++background) {
            assets->level[code * 256 + background] = static_cast<std::uint8_t>(code * 3 + background * 5);
        }
    }
    const std::array<std::array<int, 4>, 5> boxes{
        {{-3, -2, 8, 9}, {317, 397, 327, 410}, {5, 7, 32, 18}, {12, 10, 28, 24}, {30, 16, 30, 17}}};
    for (const auto size : {FrameSize{}, FrameSize{640, 480}, FrameSize{1280, 960}, FrameSize{321, 401}}) {
        for (const auto destination : {detail::AlphaDestination::ram, detail::AlphaDestination::video}) {
            MissionFrame expected, commands;
            expected.size = commands.size = size;
            expected.pixels.resize(static_cast<std::size_t>(size.width) * size.height);
            commands.raster = std::make_shared<detail::RasterScene>(size, assets);
            for (int x = 0; x < size.width; ++x) {
                const auto colour = static_cast<std::uint8_t>(x * 17);
                commands.raster->solid({x, 0, 1, size.height}, colour);
                for (int y = 0; y < size.height; ++y) {
                    expected.pixels[static_cast<std::size_t>(y) * size.width + x] = colour;
                }
            }
            detail::AlphaPresenter software(expected.pixels, assets->level, destination, size);
            detail::AlphaPresenter gpu_artwork(commands.pixels, assets->level, destination, size,
                                               commands.raster.get());
            std::uint8_t code = 7;
            for (unsigned repeat = 0; repeat < 2; ++repeat) {
                for (const auto& box : boxes) {
                    for (int y = box[1]; y < box[3]; ++y) {
                        for (int x = box[0]; x <= box[2]; ++x) {
                            software.blend(x, y, code);
                        }
                    }
                    gpu_artwork.blend_box(box[0], box[1], box[2], box[3], code++);
                }
            }
            commands.raster->finish();
            gpu.render(commands);
            require(gpu.pixels() == expected.pixels,
                    "GPU boxes changed clipping, scaling, overlap or video read-plane ordering");
        }
    }
}

void compare_state(const swiv3d::MissionState& a, const swiv3d::MissionState& b) {
    require(a.tick == b.tick && a.grid == b.grid && a.entities.size() == b.entities.size() &&
                a.game_counter == b.game_counter && a.objective_heading == b.objective_heading &&
                a.health_bar == b.health_bar && a.shots == b.shots,
            "Feedback-only rendering changed retained gameplay state");
    for (std::size_t index = 0; index < a.entities.size(); ++index) {
        require(a.entities[index].words == b.entities[index].words, "Feedback-only rendering changed actor state");
    }
}

void test_widescreen_pickup(swiv3d::host::GlesRenderer& gpu, const swiv3d::detail::MissionSession& session) {
    using namespace swiv3d;
    MissionState state;
    detail::cue_message(state, 100, 0, 0x1000);
    // Sample the incoming pickup, then mirror its position to exercise both margins.
    for (int tick = 0; tick < 24; ++tick) {
        detail::advance_messages(state);
    }
    const auto palette = session.mission->resource(11003);
    auto assets = std::make_shared<detail::RasterAssets>();
    assets->level.resize(65536);
    const auto size = render_size(RenderResolution::r1280x720);
    const int margin = (size.width - artwork_width(size)) / 2;
    for (int edge : {size.width - margin, 0}) {
        MissionFrame software, commands;
        software.size = commands.size = size;
        software.pixels.resize(size.width * size.height);
        commands.raster = std::make_shared<detail::RasterScene>(size, assets);
        commands.raster->solid({0, 0, size.width, size.height}, 0);
        for (auto* frame : {&software, &commands}) {
            detail::draw_messages(*frame, state, session.frontend->state(), session.globals, palette);
        }
        bool visible = false;
        for (int y = 0; y < size.height && !visible; ++y) {
            const auto first = software.pixels.begin() + y * size.width + edge;
            visible = std::any_of(first, first + margin, [](auto pixel) { return pixel != 0; });
        }
        require(visible, "Pickup message clipped at the 4:3 boundary in widescreen");
        commands.raster->finish();
        gpu.render(commands);
        require(gpu.pixels() == software.pixels, "Widescreen pickup CPU/GLES mismatch");
        auto& x = state.messages.front().position[0];
        x = -x;
    }
}

void resources(swiv3d::host::GlesRenderer& gpu, const std::filesystem::path& game, const std::filesystem::path& startup,
               const std::filesystem::path& output) {
    using namespace swiv3d;
    if (!output.empty()) {
        require(std::filesystem::create_directory(output), "GPU output must be fresh");
    }
    std::shared_ptr<const AssetPack> external_pack;
    if (!output.empty()) {
        fixture::tree_pack(output / "roundtrip-pack");
        external_pack = AssetPack::open(output / "roundtrip-pack");
    }
    const auto campaign = detail::inspect_game(game);
    for (int level = 0; level < static_cast<int>(campaign.levels.size()); ++level) {
        auto fixture = detail::start_frontend(game);
        detail::complete_cutscene(fixture, detail::CutsceneEnd::skipped);
        fixture.movies = detail::MoviePlayback::skip;
        const auto key = [&](unsigned scan, KeyShift shift = KeyShift::released) {
            detail::frontend_key(fixture, scan, shift);
        };
        const auto select = [&](int action) {
            for (unsigned count = 0; count < 40 && fixture.frontend->state().selection != action; ++count) {
                key(0xd0);
            }
            require(fixture.frontend->state().selection == action, "Test-level action is unreachable");
            key(0x1c);
        };
        key(0x1c);
        const unsigned scans[]{0x1f, 0x11, 0x17, 0x2f, 0x02, 0x1e, 0x31, 0x20, 0x26, 0x12, 0x14, 0x20, 0x17, 0x12};
        const std::string name = "SWIV!AndLetDie";
        for (unsigned index = 0; index < name.size(); ++index) {
            const bool shifted = name[index] == '!' || (name[index] >= 'A' && name[index] <= 'Z');
            key(scans[index], shifted ? KeyShift::pressed : KeyShift::released);
        }
        key(0x1c);
        key(0x1e);
        key(0x1c);
        key(0x1c);
        key(0x01);
        select(9);
        for (unsigned page = 0; page < campaign.levels.size(); ++page) {
            const auto rows = fixture.frontend->rows();
            if (std::any_of(rows.begin(), rows.end(),
                            [&](const auto& row) { return row.kind == 0 && row.value == level; })) {
                break;
            }
            select(100);
        }
        select(level);
        require(fixture.mission && fixture.frontend->state().phase == FrontendPhase::mission_request,
                "Test-level fixture did not enter a mission");
        RenderTiming initial;
        initial.output = RenderOutput::feedback;
        detail::render_session(fixture, initial);
        if (level == 0) {
            test_widescreen_pickup(gpu, fixture);
        }
        const auto filename = fixture.frontend->state().level_file;
        for (auto resolution : {RenderResolution::original, RenderResolution::r640x480}) {
            for (auto distance : {DrawDistance::original, DrawDistance::maximum}) {
                RenderTiming timing;
                timing.pass = RenderPass::preview;
                timing.resolution = resolution;
                timing.draw_distance = distance;
                for (int mode = 0; mode < 3; ++mode) {
                    const auto fog = mode == 2 ? DistanceFog::on : DistanceFog::off;
                    timing.depth = mode == 1 ? DepthOutput::world : DepthOutput::none;
                    timing.fog = fog;
                    timing.output = RenderOutput::pixels;
                    const auto software = detail::render_session(fixture, timing);
                    timing.output = RenderOutput::commands;
                    const auto terrain_commands = detail::render_session(fixture, timing);
                    if (resolution != RenderResolution::original) {
                        require(std::none_of(terrain_commands.raster->spans().begin(),
                                             terrain_commands.raster->spans().end(),
                                             [](const auto& span) {
                                                 return span.operation == detail::RasterOp::terrain;
                                             }),
                                "High-resolution terrain still uses affine commands");
                    }
                    gpu.render(terrain_commands);
                    if (gpu.pixels() != software.pixels) {
                        throw std::runtime_error(filename + " resource CPU/GLES frame mismatch");
                    }
                    require(gpu.depth() == software.depth, "Resource CPU/GLES world depth mismatch");
                }
            }
        }
        RenderTiming effect_base;
        effect_base.pass = RenderPass::preview;
        effect_base.resolution = RenderResolution::r640x480;
        effect_base.depth = DepthOutput::world;
        effect_base.overlays = OverlayMode::none;
        const auto base = detail::render_session(fixture, effect_base);
        effect_base.output = RenderOutput::commands;
        const auto command_base = detail::render_session(fixture, effect_base);
        const auto world = fixture.mission->state();
        const auto player = std::find_if(world.entities.begin(), world.entities.end(),
                                         [&](const auto& actor) { return actor.slot == world.player; });
        detail::CombatEffects burst;
        for (unsigned tick = 0; tick < 12; ++tick) {
            burst.advance([](int, int) { return -100000; });
            burst.emit(Behavior::ground_explosion,
                       {player->words[7], player->words[8] + 32 * 256, player->words[9] + 120 * 256}, 3);
        }
        for (auto quality : {CombatEffectQuality::low, CombatEffectQuality::high}) {
            auto cpu = base, commands = detail::render_session(fixture, effect_base);
            detail::EffectsView view;
            view.quality = quality;
            view.clip = {0, 0, 640, 479};
            view.projection_width = view.projection_height = 639;
            detail::draw_combat_effects(cpu, burst, view, *command_base.raster->assets());
            detail::draw_combat_effects(commands, burst, view, *command_base.raster->assets());
            gpu.render(commands);
            require(gpu.pixels() == cpu.pixels && gpu.depth() == cpu.depth,
                    "Original-resource particle CPU/GLES mismatch");
        }
        detail::CombatLighting lights;
        lights.emit(
            Behavior::ground_explosion,
            {player->words[7], fixture.mission->height(player->words[7], player->words[9]), player->words[9]},
            3);
        lights.muzzle({player->words[7], player->words[8], player->words[9]});
        std::vector<std::uint8_t> light_state;
        detail::StateArchive save_lights(light_state, detail::StateMode::save);
        lights.checkpoint(save_lights);
        detail::StateArchive load_lights(light_state, detail::StateMode::load);
        fixture.mission->lighting_checkpoint(load_lights);
        load_lights.finish();
        for (auto quality : {LightingQuality::low, LightingQuality::high}) {
            for (auto fog : {DistanceFog::off, DistanceFog::on}) {
                RenderTiming timing;
                timing.pass = RenderPass::preview;
                timing.resolution = RenderResolution::r640x480;
                timing.lighting = quality;
                timing.fog = fog;
                timing.depth = DepthOutput::world;
                auto cpu = detail::render_session(fixture, timing);
                timing.output = RenderOutput::commands;
                gpu.render(detail::render_session(fixture, timing));
                require(gpu.pixels() == cpu.pixels && gpu.depth() == cpu.depth,
                        "Original-resource lighting CPU/GLES mismatch");
            }
        }
        for (auto scenery : {SceneryQuality::low, SceneryQuality::high}) {
            for (auto resolution : {RenderResolution::original, RenderResolution::r640x480}) {
                RenderTiming timing;
                timing.pass = RenderPass::preview;
                timing.scenery = scenery;
                timing.asset_pack = external_pack;
                timing.resolution = resolution;
                timing.depth = DepthOutput::world;
                timing.fog = DistanceFog::on;
                timing.lighting = LightingQuality::high;
                auto cpu = detail::render_session(fixture, timing);
                timing.output = RenderOutput::commands;
                gpu.render(detail::render_session(fixture, timing));
                require(gpu.pixels() == cpu.pixels && gpu.depth() == cpu.depth, "Scenery CPU/GLES mismatch");
            }
        }
        for (auto size : {100, 150}) {
            RenderTiming wide;
            wide.pass = RenderPass::preview;
            wide.resolution = RenderResolution::r1280x720;
            wide.draw_distance = DrawDistance::maximum;
            wide.scenery = SceneryQuality::high;
            wide.lighting = LightingQuality::high;
            wide.combat_effects = CombatEffectQuality::high;
            wide.fog = DistanceFog::on;
            wide.presentation.hud_scale = wide.presentation.text_scale = size;
            const auto software = detail::render_session(fixture, wide);
            require(software.size.width == 1280 && software.size.height == 720,
                    "Widescreen dimensions changed");
            wide.output = RenderOutput::commands;
            gpu.render(detail::render_session(fixture, wide));
            require(gpu.pixels() == software.pixels && gpu.depth() == software.depth,
                    "Widescreen CPU/GLES colour or depth mismatch");
        }
        for (auto filter : {TerrainFilter::bilinear, TerrainFilter::mipmapped}) {
            RenderTiming filtered;
            filtered.pass = RenderPass::preview;
            filtered.depth = DepthOutput::world;
            filtered.resolution = RenderResolution::r1280x720;
            filtered.draw_distance = DrawDistance::maximum;
            filtered.fog = DistanceFog::haze;
            filtered.terrain_filter = filter;
            filtered.scenery = SceneryQuality::high;
            filtered.lighting = LightingQuality::high;
            const auto software = detail::render_session(fixture, filtered);
            filtered.output = RenderOutput::commands;
            gpu.render(detail::render_session(fixture, filtered));
            require(gpu.pixels() == software.pixels && gpu.depth() == software.depth,
                    "Filtered terrain CPU/GLES mismatch");
        }
        const auto craft = fixture.mission->controls().craft;
        if (craft == CraftKind::buggy || craft == CraftKind::ski) {
            DeviceInput controls;
            controls.joystick_connected = true;
            controls.stick_layout = StickLayout::twin;
            controls.ground = GroundControls::aim;
            controls.joystick = {-128, 128, 128};
            detail::advance_session(fixture, {}, controls);
            fixture.mission->finish_event_loop();
            detail::render_session(fixture, initial);
            require(fixture.mission->controls().wheel_target < 0, "Independent aim turned the vehicle");
            RenderTiming sight;
            sight.pass = RenderPass::preview;
            sight.resolution = RenderResolution::r1280x720;
            // The ski view puts a ridge on the middle terrain band boundary.
            // Check the world first so a missing column cannot hide behind the HUD.
            for (auto overlays : {OverlayMode::none, OverlayMode::mission}) {
                sight.overlays = overlays;
                sight.output = RenderOutput::pixels;
                const auto software = detail::render_session(fixture, sight);
                sight.output = RenderOutput::commands;
                gpu.render(detail::render_session(fixture, sight));
                require(gpu.pixels() == software.pixels, overlays == OverlayMode::none
                    ? "Ground aim world differs between software and GPU"
                    : "Ground aim HUD differs between software and GPU");
            }
        }
        std::cout << filename << " twenty-six test-level colour/depth combinations exact\n";
    }
    for (bool demo : {true, false}) {
        auto reference = demo ? detail::start_frontend(game) : detail::start_mission(game, startup);
        auto session = demo ? detail::start_frontend(game) : detail::start_mission(game, startup);
        if (demo) {
            detail::complete_cutscene(reference, detail::CutsceneEnd::skipped);
            detail::complete_cutscene(session, detail::CutsceneEnd::skipped);
        }
        RenderTiming feedback;
        feedback.output = RenderOutput::feedback;
        for (unsigned tick = 0; tick < 120; ++tick) {
            KeyboardState keys{};
            keys[0xc8] = !demo;
            keys[0x39] = !demo && tick > 10;
            detail::advance_session(reference, keys);
            detail::advance_session(session, keys);
            const auto expected = detail::render_session(reference);
            const auto metadata = detail::render_session(session, feedback);
            require(metadata.pixels.empty() && !metadata.raster, "Feedback rendering allocated a pixel frame");
            require(metadata.view_transform == expected.view_transform &&
                        metadata.consumed_hits == expected.consumed_hits,
                    "Feedback-only rendering changed camera or hit consumption");
            compare_state(reference.mission->state(), session.mission->state());
            require(detail::mix_session_device(reference, 1200) == detail::mix_session_device(session, 1200),
                    "Feedback-only rendering changed mixed audio");
            if (tick % 12 != 0) {
                continue;
            }
            RenderTiming timing;
            timing.pass = RenderPass::preview;
            timing.resolution = tick % 8 == 0 ? RenderResolution::original : RenderResolution::r640x480;
            timing.draw_distance = tick % 3 == 0 ? DrawDistance::maximum : DrawDistance::original;
            timing.presentation = {100 + 25 * static_cast<int>(tick % 3),
                                   100 + 25 * static_cast<int>((tick / 3) % 3),
                                   25 * static_cast<int>(tick % 5), 25 * static_cast<int>((tick / 5) % 5)};
            for (auto lighting : {LightingQuality::off, LightingQuality::low, LightingQuality::high}) {
                timing.lighting = lighting;
                timing.scenery = static_cast<SceneryQuality>(lighting);
                for (auto quality :
                     {CombatEffectQuality::original, CombatEffectQuality::low, CombatEffectQuality::high}) {
                    timing.combat_effects = quality;
                    for (auto fog : {DistanceFog::off, DistanceFog::on}) {
                        timing.fog = fog;
                        timing.output = RenderOutput::pixels;
                        const auto software = detail::render_session(session, timing);
                        timing.output = RenderOutput::commands;
                        const auto commands = detail::render_session(session, timing);
                        require(commands.pixels.empty() && commands.raster &&
                                    !commands.raster->spans().empty(),
                                "GPU path did not emit raster commands");
                        gpu.render(commands);
                        const auto actual = gpu.pixels();
                        const auto mismatch =
                            std::mismatch(software.pixels.begin(), software.pixels.end(), actual.begin());
                        if (mismatch.first != software.pixels.end()) {
                            const auto offset =
                                static_cast<std::size_t>(mismatch.first - software.pixels.begin());
                            if (!output.empty()) {
                                std::ofstream(output / "expected.bin", std::ios::binary)
                                    .write(reinterpret_cast<const char*>(software.pixels.data()),
                                           software.pixels.size());
                                std::ofstream(output / "actual.bin", std::ios::binary)
                                    .write(reinterpret_cast<const char*>(actual.data()), actual.size());
                                std::ofstream stream(output / "spans.bin", std::ios::binary);
                                stream.write(reinterpret_cast<const char*>(commands.raster->spans().data()),
                                             commands.raster->spans().size() * sizeof(detail::RasterSpan));
                            }
                            throw std::runtime_error(std::string(demo ? "Demo" : "Mission") +
                                                     " GPU first differing pixel " + std::to_string(offset) +
                                                     " at tick " + std::to_string(tick) + " expected " +
                                                     std::to_string(*mismatch.first) + " actual " +
                                                     std::to_string(actual[offset]));
                        }
                        std::cout << (demo ? "Demo" : "Mission") << " tick " << tick << " exact pixels "
                                  << actual.size() << " spans " << commands.raster->spans().size()
                                  << " batches " << commands.raster->batches().size() << '\n';
                        require(gpu.depth() == software.depth, "Continuous CPU/GLES depth mismatch");
                    }
                }
            }
        }
    }
}
}

int main(int argc, char** argv) {
    try {
        Context context;
        swiv3d::host::GlesRenderer gpu(Context::resolve, Context::profile);
        std::cout << gpu.driver() << '\n';
        test_blending(gpu);
        test_stream_reuse(gpu);
        test_alpha_boxes(gpu);
        test_fog(gpu);
        test_ground_sampling(gpu);
        test_effects(gpu);
        test_blending(gpu);
        require(gpu.depth().empty(), "Disabling fog retained the depth surface");
        if ((argc == 4 || argc == 5) && std::string(argv[1]) == "--resources") {
            resources(gpu, argv[2], argv[3], argc == 5 ? std::filesystem::path(argv[4]) : std::filesystem::path{});
        } else {
            require(argc == 1, "Expected --resources GAME STARTUP [OUTPUT]");
        }
        std::cout << "GPU indexed raster checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
