#pragma once
#include "swiv3d/asset_pack.hpp"
#include <fstream>
namespace fixture {
inline int pack_word(const std::vector<std::uint8_t>& data, std::size_t offset) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) {
        value |= std::uint32_t{data.at(offset + i)} << (i * 8);
    }
    return static_cast<std::int32_t>(value);
}
inline void tree_pack(const std::filesystem::path& directory) {
    using namespace swiv3d;
    std::filesystem::create_directories(directory);
    std::ofstream manifest(directory / "pack.ini");
    manifest << "version=1\nname=Round-trip trees\nlicense=MIT\n";
    auto trees = AssetPack::trees();
    for (unsigned id = 560; id <= 565; ++id) {
        for (int lod = 0; lod < 2; ++lod) {
            const auto name = std::to_string(id) + (lod ? "-far.mesh" : ".mesh");
            manifest << (lod ? "lod" : "model") << ".*." << id << '=' << name << '\n';
            const auto& data = trees->model("TERRAN00.SLV", id, SceneryQuality::high, lod ? 1500 : 0)->data;
            std::ofstream out(directory / name);
            const auto faces = pack_word(data, 4), start = pack_word(data, 24);
            out << "SWIV3D-MESH 1\nvertices " << faces * 3 << '\n';
            // Duplicate corners so per-face UV seams survive the text format.
            for (int face = 0; face < faces; ++face) {
                const auto offset = start + face * 42;
                for (int corner = 0; corner < 3; ++corner) {
                    const auto vertex = pack_word(data, offset + corner * 4);
                    out << pack_word(data, 32 + vertex * 16) << ' ' << pack_word(data, 36 + vertex * 16)
                        << ' ' << pack_word(data, 40 + vertex * 16) << ' '
                        << int(data[offset + 28 + corner * 2]) << ' ' << int(data[offset + 34 + corner * 2])
                        << '\n';
                }
            }
            out << "triangles " << faces << '\n';
            for (int face = 0; face < faces; ++face) {
                out << face * 3 << ' ' << face * 3 + 1 << ' ' << face * 3 + 2 << ' '
                    << pack_word(data, start + face * 42 + 24) << '\n';
            }
            if (!out) {
                throw std::runtime_error("Cannot write mesh fixture");
            }
        }
    }
    for (unsigned slot = 100; slot < 105; ++slot) {
        auto name = std::to_string(slot) + ".rgb";
        manifest << "texture.*." << slot << '=' << name << '\n';
        const auto& data = *trees->texture("TERRAN00.SLV", slot);
        std::ofstream out(directory / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), data.size());
        if (!out) {
            throw std::runtime_error("Cannot write texture fixture");
        }
    }
    if (!manifest) {
        throw std::runtime_error("Cannot write asset pack fixture");
    }
}
}
