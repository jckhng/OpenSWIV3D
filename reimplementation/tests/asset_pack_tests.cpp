#include "swiv3d/asset_pack.hpp"
#include "asset_pack_fixture.hpp"
#include "../src/asset_pack_render.hpp"
#include "../src/mission_render.hpp"
#include "../src/input_script.hpp"
#include "../src/suspend.hpp"
#include "../src/state_types.hpp"
#include <algorithm>
#include <numeric>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
void rejects(const std::filesystem::path& directory, const std::string& manifest) {
    {
        std::ofstream out(directory / "pack.ini");
        out << manifest;
    }
    bool rejected = false;
    try {
        swiv3d::AssetPack::open(directory);
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "Malformed asset pack was accepted");
}
void units(const std::filesystem::path& directory) {
    using namespace swiv3d;
    {
        std::ofstream out(directory / "pack.ini");
        out << "version=1\nname=Synthetic pack\nlicense=MIT\n";
    }
    auto pack = AssetPack::open(directory);
    require(pack->name() == "Synthetic pack", "Pack metadata did not load");
    require(!pack->model("TERRAN00.SLV", 560, SceneryQuality::high, 0) &&
                !pack->texture("TERRAN00.SLV", 20) && !pack->effect(27),
            "Omitted pack assets did not fall back");
    const std::string header = "version=1\nname=Synthetic pack\nlicense=MIT\n";
    {
        std::ofstream out(directory / "triangle.mesh");
        out << "SWIV3D-MESH 1\nvertices 3\n0 0 0 0 0\n10 0 0 63 0\n0 10 0 0 63\ntriangles 1\n0 1 2 20\n";
    }
    {
        std::ofstream out(directory / "tile.rgb", std::ios::binary);
        std::string rgb(64 * 64 * 3, char(90));
        out.write(rgb.data(), rgb.size());
    }
    {
        std::ofstream out(directory / "effect.mask", std::ios::binary);
        std::string mask(4096, char(15));
        out.write(mask.data(), mask.size());
    }
    {
        std::ofstream out(directory / "pack.ini");
        out << header << "model.*.560=triangle.mesh\ntexture.*.20=tile.rgb\neffect.27=effect.mask\n";
    }
    pack = AssetPack::open(directory);
    require(pack->model("terran00.slv", 560, SceneryQuality::high, 0) &&
                pack->texture("TERRAN00.SLV", 20)->size() == 12288 && pack->effect(27)->size() == 4096,
            "Model, texture or effect override did not load");
    {
        detail::RasterAssets base;
        base.level.resize(256);
        base.flame_size = 55 * 4096;
        base.extra.resize(base.flame_size);
        std::array<std::uint8_t, palette_bytes> palette{};
        for (int colour = 0; colour < 256; ++colour) {
            for (int c = 0; c < 3; ++c) {
                palette[colour * 3 + c] = static_cast<std::uint8_t>(colour / 4);
            }
        }
        const auto baked = detail::make_pack_assets(base, *pack, "TERRAN00.SLV", palette);
        require(baked->pack_textures.count(20) == 1 && baked->extra[27 * 4096] == 15 &&
                    base.extra[27 * 4096] == 0 && base.level.size() == 256,
                "Texture/effect baking changed original resources or lost overrides");
    }
    {
        std::vector<std::uint8_t> rgba(64 * 64 * 4, 255);
        rgba[3] = 0;
        rgba[4] = rgba[5] = rgba[6] = 0;
        const auto write_rgba = [&] {
            std::ofstream out(directory / "leaves.rgba", std::ios::binary);
            out.write(reinterpret_cast<const char*>(rgba.data()), rgba.size());
        };
        write_rgba();
        const auto manifest = header + "texture.*.100=leaves.rgba\n";
        {
            std::ofstream out(directory / "pack.ini");
            out << manifest;
        }
        const auto cutout = AssetPack::open(directory);
        detail::RasterAssets base;
        std::array<std::uint8_t, palette_bytes> palette{};
        for (unsigned i = 0; i < palette.size(); ++i) {
            palette[i] = static_cast<std::uint8_t>(i / 3 / 4);
        }
        const auto baked = detail::make_pack_assets(base, *cutout, "TERRAN00.SLV", palette);
        const auto offset = baked->pack_textures.at(100).first;
        require(baked->pack_masked_textures.count(100) && baked->level[offset] == 0 &&
                    baked->level[offset + 1] != 0,
                "Cutout holes or opaque black texels lost their coverage");
        rgba[3] = 127;
        write_rgba();
        rejects(directory, manifest);
        rgba.pop_back();
        write_rgba();
        rejects(directory, manifest);
    }
    for (const auto& entry :
         {"version=2\nname=X\n", "version=1\nname=X\nname=Y\n", "version=1\nname=X\nunknown=x\n"}) {
        rejects(directory, entry);
    }
    for (const auto& entry :
         {"model.*.560=missing.mesh\n", "model.*.560=../outside.mesh\n", "model.*.560=/outside.mesh\n",
          "model.*.560=triangle.mesh\nmodel.*.0560=triangle.mesh\n", "lod.*.560=triangle.mesh\n",
          "texture.*.20=effect.mask\n", "effect.27=tile.rgb\n"}) {
        rejects(directory, header + entry);
    }
    {
        std::ofstream out(directory / "triangle.mesh");
        out << "SWIV3D-MESH 1\nvertices 3\n0 0 0 0 0\n10 0 0 63 0\n0 10 0 0 63\ntriangles 1\n0 1 99 20\n";
    }
    rejects(directory, header + "model.*.560=triangle.mesh\n");
    auto trees = AssetPack::trees();
    for (unsigned material : {100u, 102u, 103u, 104u}) {
        const auto& tile = *trees->texture("TERRAN00.SLV", material);
        std::array<unsigned, 3> sums{};
        for (std::size_t pixel = 0; pixel < tile.size(); pixel += 4) {
            if (tile[pixel + 3] == 0) {
                continue;
            }
            for (unsigned c = 0; c < 3; ++c) {
                sums[c] += tile[pixel + c];
            }
        }
        require(sums[1] > sums[0] * 13 / 10 && sums[1] > sums[2],
                "Original green foliage was assigned a pale or cold material");
    }
    const auto& foliage = *trees->texture("TERRAN00.SLV", 100);
    require(foliage.size() == 64 * 64 * 4, "Foliage requires an RGBA cutout texture");
    unsigned opaque = 0, transparent = 0, variation = 0;
    for (std::size_t pixel = 0; pixel < foliage.size(); pixel += 4) {
        opaque += foliage[pixel + 3] == 255;
        transparent += foliage[pixel + 3] == 0;
        variation += foliage[pixel] != foliage[0];
    }
    require(opaque > 512 && transparent > 512 && variation > 512, "Foliage lost its textured silhouette");
    for (unsigned id = 560; id <= 565; ++id) {
        const auto& near = trees->model("TERRAN00.SLV", id, SceneryQuality::high, 0)->data;
        const auto& far = trees->model("TERRAN00.SLV", id, SceneryQuality::low, 0)->data;
        const int near_faces = fixture::pack_word(near, 24), far_faces = fixture::pack_word(far, 24);
        // The six canopy triangles stay identical across the detail boundary.
        for (int face = 0; face < 6; ++face) {
            for (int corner = 0; corner < 3; ++corner) {
                const auto a = fixture::pack_word(near, near_faces + face * 42 + corner * 4);
                const auto b = fixture::pack_word(far, far_faces + face * 42 + corner * 4);
                require(std::equal(near.begin() + 32 + a * 16, near.begin() + 44 + a * 16,
                                   far.begin() + 32 + b * 16),
                        "Tree LOD changed its canopy silhouette");
            }
            require(std::equal(near.begin() + near_faces + face * 42 + 28,
                               near.begin() + near_faces + face * 42 + 40,
                               far.begin() + far_faces + face * 42 + 28),
                    "Tree LOD changed canopy UVs");
        }
        bool mapped = false;
        for (int i = 0; i < fixture::pack_word(near, 4) * 42; i += 42) {
            mapped |= near[near_faces + i + 28] != near[near_faces + i + 30];
        }
        require(mapped, "Tree mesh has no usable texture coordinates");
    }
    require(trees->model("TERRAN00.SLV", 560, SceneryQuality::high, 0),
            "Built-in replacement tree was missing");
    require(trees->model("TERRAN00.SLV", 560, SceneryQuality::high, 1500)->data.size() <
                trees->model("TERRAN00.SLV", 560, SceneryQuality::high, 0)->data.size(),
            "Tree distance LOD did not reduce geometry");
    require(trees->model("TERRAN00.SLV", 560, SceneryQuality::high, 899) ==
                    trees->model("TERRAN00.SLV", 560, SceneryQuality::high, 0) &&
                trees->model("TERRAN00.SLV", 560, SceneryQuality::high, 900) ==
                    trees->model("TERRAN00.SLV", 560, SceneryQuality::low, 0),
            "Tree LOD boundary failed");
    require(!trees->model("TERRAN00.SLV", 560, SceneryQuality::original, 0),
            "Original scenery enabled replacement geometry");
}
void image(const swiv3d::MissionFrame& frame, const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << frame.size.width << ' ' << frame.size.height << "\n255\n";
    for (auto pixel : frame.pixels) {
        for (unsigned c = 0; c < 3; ++c) {
            auto value = frame.palette[pixel * 3 + c];
            out.put(static_cast<char>((value << 2) | (value >> 4)));
        }
    }
    require(static_cast<bool>(out), "Cannot write asset pack capture");
}
std::vector<std::uint8_t> state_bytes(swiv3d::MissionState state) {
    std::vector<std::uint8_t> data;
    swiv3d::detail::StateArchive archive(data, swiv3d::detail::StateMode::save);
    archive(state);
    return data;
}
void dense_scene(swiv3d::detail::MissionSession& session, const std::filesystem::path& output) {
    using namespace swiv3d;
    using namespace swiv3d::detail;
    auto state = session.mission->state();
    const auto player = *std::find_if(state.entities.begin(), state.entities.end(),
                                      [&](const auto& actor) { return actor.slot == state.player; });
    state.entities.clear();
    state.grid.fill(no_entity);
    const auto add = [&](EntityState actor) {
        const auto cell = ((actor.words[7] >> 17) & 63) + ((actor.words[9] >> 11) & 4032);
        actor.words[0] = state.grid[cell];
        state.grid[cell] = actor.slot;
        state.entities.push_back(actor);
    };
    add(player);
    for (int i = 0; i < 64; ++i) {
        EntityState tree;
        tree.slot = 2999 - i;
        auto& w = tree.words;
        w[1] = 1;
        w[2] = 100;
        w[7] = player.words[7] + (i % 8 - 4) * 140 * 256;
        w[9] = player.words[9] + (i / 8 - 4) * 140 * 256;
        w[8] = session.mission->height(w[7], w[9]) + 38 * 256;
        w[13] = i * 31;
        w[19] = i % 2 == 0 ? 560 : 565;
        w[22] = w[23] = tree.slot;
        w[26] = static_cast<int>(Behavior::pose);
        add(tree);
    }
    std::vector<std::uint8_t> bytes;
    std::map<std::uint32_t, Resource> directory;
    auto path = session.game / session.mission->request().level_file;
    path.replace_extension(".SLV");
    const auto level = Archive::open(path);
    for (const auto& entry : level.resources()) {
        directory.emplace(entry.id, entry);
        bytes.resize(std::max(bytes.size(), std::size_t(entry.offset) + entry.size));
        const auto data = level.load(entry.id);
        std::copy(data.begin(), data.end(), bytes.begin() + entry.offset);
    }
    const auto base = make_raster_assets(bytes, directory, &session.globals);
    std::array<std::uint8_t, palette_bytes> palette{};
    std::copy_n(bytes.begin() + directory.at(11003).offset, palette.size(), palette.begin());
    const auto packed =
        make_pack_assets(*base, *AssetPack::trees(), session.mission->request().level_file, palette);
    std::ofstream measurements(output / "dense.csv");
    measurements << "heading,quality,trees,polygons,render_ms\n";
    for (int heading : {0, 96, 192}) {
        for (auto quality : {SceneryQuality::original, SceneryQuality::low, SceneryQuality::high}) {
            Camera camera;
            camera.yaw = heading;
            RenderTiming timing;
            timing.pass = RenderPass::commit;
            timing.scenery = quality;
            timing.resolution = RenderResolution::r640x480;
            timing.fog = DistanceFog::on;
            timing.draw_distance = DrawDistance::maximum;
            const auto start = std::chrono::steady_clock::now();
            const auto frame = render_mission(
                state, session.mission->request(), bytes, directory,
                [&](int x, int z) { return session.mission->height(x, z); }, &session.globals, &camera,
                timing, {}, quality == swiv3d::SceneryQuality::original ? base : packed);
            const auto elapsed =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            require(!frame.polygons.empty(), "Dense scenery fixture rendered no geometry");
            measurements << heading << ',' << static_cast<int>(quality) << ",64," << frame.polygons.size()
                         << ',' << elapsed << '\n';
            image(frame, output / ("dense-" + std::to_string(heading) + "-" +
                                   std::to_string(static_cast<int>(quality)) + ".ppm"));
        }
    }
}
void resources(const std::filesystem::path& game, const std::filesystem::path& startup,
               const std::filesystem::path& output) {
    using namespace swiv3d;
    using namespace swiv3d::detail;
    require(std::filesystem::create_directory(output), "Asset pack output must be fresh");
    fixture::tree_pack(output / "roundtrip-pack");
    auto pack = AssetPack::open(output / "roundtrip-pack");
    auto reference = start_mission(game, startup), session = start_mission(game, startup),
         external_session = start_mission(game, startup);
    render_session(reference);
    render_session(session);
    render_session(external_session);
    RenderTiming cache;
    cache.pass = RenderPass::preview;
    cache.output = RenderOutput::commands;
    render_session(reference, cache);
    render_session(session, cache);
    render_session(external_session, cache);
    std::size_t changed = 0;
    for (unsigned tick = 0; tick < 120; ++tick) {
        KeyboardState keys{};
        keys[0x39] = true;
        keys[0xc8] = tick % 80 < 20;
        keys[0xcd] = tick % 90 < 15;
        advance_session(reference, keys);
        advance_session(session, keys);
        advance_session(external_session, keys);
        render_session(external_session);
        const auto expected = render_session(reference), actual = render_session(session);
        require(expected.pixels == actual.pixels &&
                    state_bytes(reference.mission->state()) == state_bytes(session.mission->state()),
                "Scenery changed canonical state or original committed frames");
        for (auto quality : {SceneryQuality::low, SceneryQuality::high}) {
            RenderTiming timing;
            timing.pass = RenderPass::preview;
            timing.scenery = quality;
            timing.resolution = RenderResolution::r640x480;
            timing.fog = tick % 3 == 0 ? DistanceFog::on : DistanceFog::off;
            timing.lighting = LightingQuality::high;
            timing.combat_effects = CombatEffectQuality::high;
            const auto builtin = render_session(session, timing);
            timing.asset_pack = pack;
            const auto external = render_session(external_session, timing);
            require(builtin.pixels == external.pixels && builtin.depth == external.depth,
                    "External tree pack differs from its authored source geometry");
            timing.scenery = SceneryQuality::original;
            const auto original = render_session(session, timing);
            changed += std::inner_product(builtin.pixels.begin(), builtin.pixels.end(),
                                          original.pixels.begin(), std::size_t{0}, std::plus<std::size_t>{},
                                          std::not_equal_to<std::uint8_t>{});
            if (quality == SceneryQuality::high && tick % 30 == 0) {
                image(builtin, output / ("trees-" + std::to_string(tick) + ".ppm"));
                image(original, output / ("original-" + std::to_string(tick) + ".ppm"));
            }
        }
        const auto pcm = mix_session_device(reference, 1200);
        require(pcm == mix_session_device(session, 1200) && pcm == mix_session_device(external_session, 1200),
                "Scenery changed controlled audio");
    }
    require(changed > 0, "Replacement trees rendered no visible differences");
    save_suspend(reference, output / "reference.os3");
    save_suspend(session, output / "previewed.os3");
    std::ifstream a(output / "reference.os3", std::ios::binary),
        b(output / "previewed.os3", std::ios::binary);
    require(std::vector<char>((std::istreambuf_iterator<char>(a)), {}) ==
                std::vector<char>((std::istreambuf_iterator<char>(b)), {}),
            "Pack previews changed complete retained state");
    std::ofstream measurements(output / "measurements.csv");
    measurements << "width,height,quality,mean_render_ms,polygons\n";
    for (auto resolution :
         {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960}) {
        for (auto quality : {SceneryQuality::original, SceneryQuality::low, SceneryQuality::high}) {
            RenderTiming timing;
            timing.pass = RenderPass::preview;
            timing.scenery = quality;
            timing.resolution = resolution;
            timing.draw_distance = DrawDistance::maximum;
            double elapsed = 0;
            MissionFrame frame;
            for (unsigned i = 0; i < 6; ++i) {
                auto start = std::chrono::steady_clock::now();
                frame = render_session(session, timing);
                elapsed += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                               .count();
            }
            measurements << frame.size.width << ',' << frame.size.height << ',' << static_cast<int>(quality)
                         << ',' << elapsed / 6 << ',' << frame.polygons.size() << '\n';
        }
    }
    dense_scene(session, output);
    std::cout << "120 committed updates and 240 paired scenery previews preserve full state, original frames "
                 "and PCM. Changed pixels "
              << changed << '\n';
}
}
int main(int argc, char** argv) {
    auto directory =
        std::filesystem::temp_directory_path() /
        ("openswiv3d-pack-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directory(directory);
        units(directory);
        if (argc == 5 && std::string(argv[1]) == "--resources") {
            resources(argv[2], argv[3], argv[4]);
        } else {
            require(argc == 1, "Expected --resources GAME STARTUP OUTPUT");
        }
        std::filesystem::remove_all(directory);
        std::cout << "Asset pack parsing, fallback and tree LOD passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
