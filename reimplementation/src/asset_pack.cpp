#include "swiv3d/asset_pack.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <set>
#include <stdexcept>

namespace swiv3d {
namespace {
constexpr std::size_t maximum_pack_bytes = 16 * 1024 * 1024;
constexpr int maximum_vertices = 512, maximum_faces = 1024, texture_bytes = 64 * 64 * 3;
constexpr double pi = 3.14159265358979323846;
using Vertex = std::array<int, 5>;
using Face = std::array<int, 4>;
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r");
    return first == std::string::npos ? std::string{}
                                      : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}
std::string level_name(std::string name) {
    for (auto& c : name) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    if (name.size() > 4 && name.substr(name.size() - 4) == ".SLV") {
        name.resize(name.size() - 4);
    }
    require(!name.empty() && name.size() <= 32 &&
                std::all_of(name.begin(), name.end(),
                            [](char c) {
                                return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                                       c == '*';
                            }),
            "Invalid asset pack level name");
    return name;
}
unsigned number(const std::string& text, unsigned maximum) {
    require(!text.empty() && text.size() <= 10 &&
                std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }),
            "Invalid asset pack index");
    const auto value = std::stoull(text);
    require(value <= maximum, "Asset pack index exceeds its range");
    return static_cast<unsigned>(value);
}
std::vector<std::uint8_t> read(const std::filesystem::path& root, const std::string& name,
                               std::size_t& total) {
    auto relative = std::filesystem::u8path(name);
    require(!name.empty() && name.find('\\') == std::string::npos && !relative.is_absolute() &&
                !relative.has_root_path(),
            "Asset pack paths must be relative");
    for (const auto& part : relative) {
        require(part != "..", "Asset pack path escapes its directory");
    }
    const auto path = std::filesystem::canonical(root / relative);
    const auto inside = path.lexically_relative(root);
    require(!inside.empty() && *inside.begin() != ".." && std::filesystem::is_regular_file(path),
            "Asset pack path escapes its directory");
    const auto size = std::filesystem::file_size(path);
    require(size <= maximum_pack_bytes - total, "Asset pack exceeds its memory budget");
    total += static_cast<std::size_t>(size);
    std::ifstream stream(path, std::ios::binary);
    require(static_cast<bool>(stream), "Cannot open asset pack member");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(result.size()));
    require(static_cast<bool>(stream), "Cannot read asset pack member");
    return result;
}
void put(std::vector<std::uint8_t>& data, std::size_t offset, int value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) {
        data.at(offset + i) = static_cast<std::uint8_t>(static_cast<unsigned>(value) >> (i * 8));
    }
}
PackMesh mesh(const std::vector<Vertex>& vertices, const std::vector<Face>& faces) {
    const auto face_offset = 32 + vertices.size() * 16, normal_offset = face_offset + faces.size() * 42;
    PackMesh result;
    result.data.resize(normal_offset + faces.size() * 12);
    auto& data = result.data;
    put(data, 0, static_cast<int>(vertices.size()));
    put(data, 4, static_cast<int>(faces.size()));
    put(data, 8, static_cast<int>(faces.size()));
    put(data, 20, 40);
    put(data, 24, static_cast<int>(face_offset));
    put(data, 28, static_cast<int>(normal_offset));
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            put(data, 32 + i * 16 + axis * 4, vertices[i][axis]);
        }
    }
    for (std::size_t i = 0; i < faces.size(); ++i) {
        const auto& face = faces[i];
        const auto offset = face_offset + i * 42;
        for (unsigned v = 0; v < 3; ++v) {
            put(data, offset + v * 4, face[v]);
            put(data, offset + 12 + v * 4, static_cast<int>(i));
            put(data, offset + 28 + v * 2, vertices[face[v]][3], 2);
            put(data, offset + 34 + v * 2, vertices[face[v]][4], 2);
        }
        put(data, offset + 24, face[3]);
        data[offset + 40] = 2;
        const auto &a = vertices[face[0]], &b = vertices[face[1]], &c = vertices[face[2]];
        const std::array<double, 3> u{double(b[0] - a[0]), double(b[1] - a[1]), double(b[2] - a[2])},
            v{double(c[0] - a[0]), double(c[1] - a[1]), double(c[2] - a[2])};
        const std::array<double, 3> n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                                      u[0] * v[1] - u[1] * v[0]};
        const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        require(length > 0, "Degenerate asset pack triangle");
        for (unsigned axis = 0; axis < 3; ++axis) {
            put(data, normal_offset + i * 12 + axis * 4,
                static_cast<int>(std::round(n[axis] * 256 / length)));
        }
    }
    return result;
}
PackMesh parse_mesh(const std::vector<std::uint8_t>& bytes) {
    std::istringstream in(std::string(bytes.begin(), bytes.end()));
    std::string tag;
    int version = 0, count = 0;
    require(static_cast<bool>(in >> tag >> version) && tag == "SWIV3D-MESH" && version == 1,
            "Unsupported asset pack mesh format");
    require(static_cast<bool>(in >> tag >> count) && tag == "vertices" && count >= 3 &&
                count <= maximum_vertices,
            "Invalid asset pack vertex count");
    std::vector<Vertex> vertices(static_cast<std::size_t>(count));
    for (auto& vertex : vertices) {
        require(static_cast<bool>(in >> vertex[0] >> vertex[1] >> vertex[2] >> vertex[3] >> vertex[4]),
                "Truncated asset pack vertices");
        for (unsigned axis = 0; axis < 3; ++axis) {
            require(vertex[axis] >= -4096 && vertex[axis] <= 4096,
                    "Asset pack vertex exceeds its coordinate range");
        }
        require(vertex[3] >= 0 && vertex[3] < 64 && vertex[4] >= 0 && vertex[4] < 64,
                "Invalid asset pack texture coordinate");
    }
    require(static_cast<bool>(in >> tag >> count) && tag == "triangles" && count > 0 &&
                count <= maximum_faces,
            "Invalid asset pack face count");
    std::vector<Face> faces(static_cast<std::size_t>(count));
    for (auto& face : faces) {
        require(static_cast<bool>(in >> face[0] >> face[1] >> face[2] >> face[3]),
                "Truncated asset pack faces");
        for (unsigned axis = 0; axis < 3; ++axis) {
            require(face[axis] >= 0 && static_cast<std::size_t>(face[axis]) < vertices.size(),
                    "Invalid asset pack vertex index");
        }
        require(face[3] >= 0 && face[3] < 116, "Invalid asset pack texture slot");
    }
    require(!(in >> tag), "Unexpected asset pack mesh data");
    return mesh(vertices, faces);
}
constexpr int texture_side = 64;
constexpr unsigned foliage_material = 100, bark_material = 101, dark_foliage_material = 102,
                   alternate_material = 103, conifer_material = 104;
unsigned grain(int x, int y, unsigned seed) {
    auto value =
        static_cast<std::uint32_t>(x) * 0x9e3779b9U ^ static_cast<std::uint32_t>(y) * 0x85ebca6bU ^ seed;
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    return value & 255;
}
std::vector<std::uint8_t> tree_texture(unsigned material) {
    const bool bark = material == bark_material, conifer = material == conifer_material;
    constexpr std::array<std::array<int, 3>, 5> colours{
        {{31, 88, 36}, {63, 47, 27}, {27, 69, 25}, {39, 78, 62}, {42, 90, 28}}};
    const auto& colour = colours.at(material - foliage_material);
    const int channels = bark ? 3 : 4;
    std::vector<std::uint8_t> result(texture_side * texture_side * channels);
    for (int y = 0; y < texture_side; ++y) {
        for (int x = 0; x < texture_side; ++x) {
            bool leaf = false;
            if (conifer) {
                for (int tier = 0; tier < 3; ++tier) {
                    const int top = 2 + tier * 15, bottom = top + 29;
                    const int radius = (y - top) * (15 + tier * 7) / 29;
                    leaf |= y >= top && y < bottom &&
                            std::abs(x - 31) < radius + static_cast<int>(grain(x / 3, y / 2, 7) % 5) - 2;
                }
            } else {
                for (int cluster = 0; cluster < 15; ++cluster) {
                    const int cx = 13 + static_cast<int>(grain(cluster, 0, 11) % 38),
                              cy = 12 + static_cast<int>(grain(cluster, 1, 11) % 37),
                              rx = 9 + static_cast<int>(grain(cluster, 2, 11) % 8),
                              ry = 8 + static_cast<int>(grain(cluster, 3, 11) % 9);
                    const int dx = (x - cx) * 32 / rx, dy = (y - cy) * 32 / ry;
                    leaf |= dx * dx + dy * dy < 850 + static_cast<int>(grain(x / 2, y / 2, 13));
                }
            }
            // Small gaps and clustered mottling retain the game's pixel-textured foliage.
            const bool gap = grain(x / 2, y / 2, 31) < 9;
            const int fine = static_cast<int>(grain(x, y, 17) % 23) - 11;
            const int clump = static_cast<int>(grain(x / 4, y / 4, 23) % 43) - 21;
            const int vein = bark ? static_cast<int>(grain(x / 3, y / 12, 29) % 35) - 17 : (63 - x - y) / 4;
            const auto offset = (y * texture_side + x) * channels;
            for (unsigned c = 0; c < 3; ++c) {
                result[offset + c] = static_cast<std::uint8_t>(
                    std::clamp(colour[c] * (100 + fine + clump + vein) / 100, 0, 255));
            }
            if (!bark) {
                result[offset + 3] = leaf && !gap ? 255 : 0;
            }
        }
    }
    return result;
}
PackMesh tree(unsigned model, bool detailed) {
    std::vector<Vertex> vertices;
    std::vector<Face> faces;
    const int base = model == 562 || model == 563 || model == 564 ? -37 : -38;
    const int top = model == 565 ? 72 : model == 564 ? 37 : 50;
    const int height = top - base;
    const int material = model == 565                   ? conifer_material
                         : model == 561 || model == 563 ? dark_foliage_material
                         : model == 564                 ? alternate_material
                                                        : foliage_material;
    const auto quad = [&](const std::array<Vertex, 4>& corners, int texture) {
        const int first = static_cast<int>(vertices.size());
        vertices.insert(vertices.end(), corners.begin(), corners.end());
        faces.push_back({first, first + 1, first + 2, texture});
        faces.push_back({first, first + 2, first + 3, texture});
    };
    // Keep the textured crown identical at both detail levels.
    for (int plane = 0; plane < 3; ++plane) {
        const int variant = static_cast<int>(model - 560);
        const double angle = (plane * 60 + 11 + variant * 17) * pi / 180;
        const int radius = model == 565 ? 30 : 40 + (variant * 3 + plane * 4) % 9;
        const int x = static_cast<int>(std::round(std::cos(angle) * radius)),
                  z = static_cast<int>(std::round(std::sin(angle) * radius));
        const int bottom = base + height / 5;
        const int u = (plane + variant) % 2 ? 63 : 0;
        quad({Vertex{-x, bottom, -z, u, 63}, Vertex{x, bottom, z, 63 - u, 63}, Vertex{x, top, z, 63 - u, 0},
              Vertex{-x, top, -z, u, 0}},
             material);
    }
    const int sides = detailed ? 6 : 4;
    for (int side = 0; side < sides; ++side) {
        const double a = side * 2 * pi / sides, b = (side + 1) * 2 * pi / sides;
        const int ax = static_cast<int>(std::round(std::cos(a) * 4)),
                  az = static_cast<int>(std::round(std::sin(a) * 4)),
                  bx = static_cast<int>(std::round(std::cos(b) * 4)),
                  bz = static_cast<int>(std::round(std::sin(b) * 4));
        quad({Vertex{ax, base, az, 0, 63}, Vertex{bx, base, bz, 63, 63},
              Vertex{bx / 2, top - height / 4, bz / 2, 63, 0},
              Vertex{ax / 2, top - height / 4, az / 2, 0, 0}},
             bark_material);
    }
    if (detailed && model != 565) {
        for (int branch = 0; branch < 3; ++branch) {
            const double angle = branch * 2 * pi / 3;
            const int x = static_cast<int>(std::round(std::cos(angle) * 20)),
                      z = static_cast<int>(std::round(std::sin(angle) * 20));
            const int bottom = base + height * 9 / 20, tip = base + height * 7 / 10;
            quad({Vertex{-1, bottom, 0, 0, 63}, Vertex{1, bottom, 0, 63, 63}, Vertex{x + 1, tip, z, 63, 0},
                  Vertex{x - 1, tip, z, 0, 0}},
                 bark_material);
        }
    }
    return mesh(vertices, faces);
}
}
std::shared_ptr<const AssetPack> AssetPack::open(const std::filesystem::path& directory) {
    const auto root = std::filesystem::canonical(directory);
    require(std::filesystem::is_directory(root), "Asset pack is not a directory");
    std::size_t total = 0;
    const auto manifest = read(root, "pack.ini", total);
    std::istringstream input(std::string(manifest.begin(), manifest.end()));
    std::map<std::string, std::string> entries;
    std::string line;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto equal = line.find('=');
        require(equal != std::string::npos, "Malformed asset pack manifest");
        require(entries.emplace(trim(line.substr(0, equal)), trim(line.substr(equal + 1))).second,
                "Duplicate asset pack key");
    }
    require(entries.size() <= 256 && entries.count("version") && entries.at("version") == "1" &&
                entries.count("name") && !entries.at("name").empty(),
            "Unsupported asset pack manifest");
    auto pack = std::make_shared<AssetPack>();
    pack->name_ = entries.at("name");
    if (entries.count("license")) {
        pack->license_ = entries.at("license");
    }
    std::set<std::string> targets;
    for (const auto& entry : entries) {
        const auto& key = entry.first;
        const auto& value = entry.second;
        if (key == "version" || key == "name" || key == "license") {
            continue;
        }
        if (key.compare(0, 7, "effect.") == 0) {
            auto data = read(root, value, total);
            require(data.size() == 4096 &&
                        std::all_of(data.begin(), data.end(), [](auto c) { return c < 128; }),
                    "Effect masks require 4096 blend codes below 128");
            require(pack->effects_.emplace(number(key.substr(7), 255), std::move(data)).second,
                    "Duplicate effect frame");
            continue;
        }
        const auto first = key.find('.'), last = key.find_last_of('.');
        require(first != std::string::npos && last > first, "Unknown asset pack key");
        const auto kind = key.substr(0, first);
        const auto level = level_name(key.substr(first + 1, last - first - 1));
        const auto slot = number(key.substr(last + 1), kind == "texture" ? 115 : 999);
        const auto target = std::make_pair(level, slot);
        require(targets.insert(kind + "." + level + "." + std::to_string(slot)).second,
                "Duplicate asset pack target");
        if (kind == "model") {
            pack->models_[target].near = parse_mesh(read(root, value, total));
        } else if (kind == "lod") {
            pack->models_[target].far = parse_mesh(read(root, value, total));
        } else if (kind == "distance") {
            auto distance = number(value, 4000);
            require(distance >= 128, "Asset pack LOD distance is too small");
            pack->models_[target].distance = static_cast<int>(distance);
        } else if (kind == "texture") {
            auto data = read(root, value, total);
            require(data.size() == texture_bytes || data.size() == texture_side * texture_side * 4,
                    "Texture tiles require 64x64 RGB or RGBA bytes");
            if (data.size() != texture_bytes) {
                for (std::size_t alpha = 3; alpha < data.size(); alpha += 4) {
                    require(data[alpha] == 0 || data[alpha] == 255,
                            "Model texture alpha must be zero or 255");
                }
            }
            require(pack->textures_.emplace(target, std::move(data)).second, "Duplicate texture slot");
        } else {
            throw std::runtime_error("Unknown asset pack key");
        }
    }
    for (const auto& entry : pack->models_) {
        require(!entry.second.near.data.empty(), "LOD entries require a near model");
        for (const auto* mesh : {&entry.second.near, &entry.second.far}) {
            if (mesh->data.empty()) {
                continue;
            }
            const auto read_word = [&](std::size_t offset) {
                unsigned value = 0;
                for (unsigned i = 0; i < 4; ++i) {
                    value |= unsigned(mesh->data.at(offset + i)) << (i * 8);
                }
                return value;
            };
            const auto count = read_word(4), first = read_word(24);
            for (unsigned face = 0; face < count; ++face) {
                const auto slot = read_word(first + face * 42 + 24);
                require(slot < 100 || pack->texture(entry.first.first, slot),
                        "Model uses an undefined pack material slot");
            }
        }
    }
    return pack;
}
std::shared_ptr<const AssetPack> AssetPack::trees() {
    static const auto pack = [] {
        auto result = std::make_shared<AssetPack>();
        result->name_ = "Textured trees";
        result->license_ = "MIT";
        for (unsigned id = 560; id <= 565; ++id) {
            result->models_[{"*", id}] = {tree(id, true), tree(id, false), 900};
        }
        for (unsigned slot = foliage_material; slot <= conifer_material; ++slot) {
            result->textures_[{"*", slot}] = tree_texture(slot);
        }
        return result;
    }();
    return pack;
}
const PackMesh* AssetPack::model(const std::string& level, unsigned slot, SceneryQuality quality,
                                 int depth) const {
    if (quality == SceneryQuality::original) {
        return nullptr;
    }
    auto found = models_.find({level_name(level), slot});
    if (found == models_.end()) {
        found = models_.find({"*", slot});
    }
    if (found == models_.end()) {
        return nullptr;
    }
    const auto& model = found->second;
    return !model.far.data.empty() && (quality == SceneryQuality::low || depth >= model.distance)
               ? &model.far
               : &model.near;
}
const std::vector<std::uint8_t>* AssetPack::texture(const std::string& level, unsigned slot) const {
    auto found = textures_.find({level_name(level), slot});
    if (found == textures_.end()) {
        found = textures_.find({"*", slot});
    }
    return found == textures_.end() ? nullptr : &found->second;
}
const std::vector<std::uint8_t>* AssetPack::effect(unsigned frame) const {
    const auto found = effects_.find(frame);
    return found == effects_.end() ? nullptr : &found->second;
}
}
