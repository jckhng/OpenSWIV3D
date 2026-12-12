#pragma once
#include "swiv3d/render_options.hpp"
#include <map>
#include <memory>
#include <string>

namespace swiv3d {
struct PackMesh {
    std::vector<std::uint8_t> data;
};
class AssetPack {
public:
    static std::shared_ptr<const AssetPack> open(const std::filesystem::path& directory);
    static std::shared_ptr<const AssetPack> trees();
    const PackMesh* model(const std::string& level, unsigned slot, SceneryQuality quality, int depth) const;
    const std::vector<std::uint8_t>* texture(const std::string& level, unsigned slot) const;
    const std::vector<std::uint8_t>* effect(unsigned frame) const;
    const std::string& name() const {
        return name_;
    }
    const std::string& license() const {
        return license_;
    }

private:
    struct Model {
        PackMesh near, far;
        int distance = 900;
    };
    std::string name_, license_;
    std::map<std::pair<std::string, unsigned>, Model> models_;
    std::map<std::pair<std::string, unsigned>, std::vector<std::uint8_t>> textures_;
    std::map<unsigned, std::vector<std::uint8_t>> effects_;
};
}
