#include "asset_pack_render.hpp"
#include <algorithm>
#include <limits>
namespace swiv3d::detail {
namespace {
std::uint8_t nearest(const std::array<std::uint8_t, palette_bytes>& palette, const std::array<int, 3>& rgb,
                     int first = 0) {
    int best = first, error = std::numeric_limits<int>::max();
    for (int colour = first; colour < 256; ++colour) {
        int distance = 0;
        for (unsigned channel = 0; channel < 3; ++channel) {
            int delta = palette[colour * 3 + channel] - rgb[channel];
            distance += delta * delta;
        }
        if (distance < error) {
            error = distance;
            best = colour;
        }
    }
    return static_cast<std::uint8_t>(best);
}
}
std::shared_ptr<const RasterAssets> make_pack_assets(const RasterAssets& base, const AssetPack& pack,
                                                     const std::string& level,
                                                     const std::array<std::uint8_t, palette_bytes>& palette) {
    auto result = std::make_shared<RasterAssets>(base);
    result->pack_applied = true;
    int filter = -1;
    for (unsigned slot = 0; slot < 116; ++slot) {
        const auto pixels = pack.texture(level, slot);
        if (!pixels) {
            continue;
        }
        if (filter < 0) {
            filter = static_cast<int>(result->level.size());
            for (int shade = 0; shade < 128; ++shade) {
                for (int colour = 0; colour < 256; ++colour) {
                    std::array<int, 3> rgb{};
                    for (unsigned channel = 0; channel < 3; ++channel) {
                        rgb[channel] = std::min(63, (palette[colour * 3 + channel] * shade + 50) / 100);
                    }
                    result->level.push_back(nearest(palette, rgb));
                }
            }
        }
        const auto offset = static_cast<int>(result->level.size());
        const int channels = static_cast<int>(pixels->size() / (64 * 64));
        if (channels == 4) {
            result->pack_masked_textures.insert(slot);
        }
        // The native texture sampler has a 256-byte row stride.
        result->level.resize(result->level.size() + 64 * 256);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                std::array<int, 3> rgb{};
                for (unsigned c = 0; c < 3; ++c) {
                    rgb[c] = ((*pixels)[(y * 64 + x) * channels + c] * 63 + 127) / 255;
                }
                const bool transparent = channels == 4 && (*pixels)[(y * 64 + x) * channels + 3] == 0;
                // Index zero is reserved for cutout holes before shading and depth writes.
                result->level[offset + y * 256 + x] =
                    transparent ? 0 : nearest(palette, rgb, channels == 4 ? 1 : 0);
            }
        }
        result->pack_textures.emplace(slot, std::make_pair(offset, filter));
    }
    for (unsigned frame = 0; frame < 256; ++frame) {
        const auto replacement = pack.effect(frame);
        if (!replacement) {
            continue;
        }
        if ((frame + 1) * 4096 > result->flame_size) {
            throw std::runtime_error("Effect override exceeds the installed flame atlas");
        }
        std::copy(replacement->begin(), replacement->end(),
                  result->extra.begin() + result->flame + frame * 4096);
    }
    return result;
}
}
