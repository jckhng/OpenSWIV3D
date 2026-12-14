#pragma once
#include "../src/effects_render.hpp"
namespace fixture {
struct Effects {
    swiv3d::MissionFrame frame;
    std::shared_ptr<swiv3d::detail::RasterAssets> assets = std::make_shared<swiv3d::detail::RasterAssets>();
    swiv3d::detail::CombatEffects effects;
    swiv3d::detail::EffectsView view;
    Effects() {
        using namespace swiv3d;
        frame.size = {128, 128};
        frame.pixels.assign(128 * 128, 10);
        frame.depth.assign(128 * 128, 750);
        for (int y = 0; y < 128; ++y) {
            for (int x = 0; x < 64; ++x) {
                frame.depth[y * 128 + x] = 100;
            }
        }
        frame.view_transform = {0, 0, 0, 127, 0, 0, 0, 127, 0, 0, 0, 256};
        for (int colour = 0; colour < 256; ++colour) {
            for (int channel = 0; channel < 3; ++channel) {
                frame.palette[colour * 3 + channel] = static_cast<std::uint8_t>(colour / 4);
            }
        }
        assets->level.resize(65536);
        for (int code = 0; code < 256; ++code) {
            for (int background = 0; background < 256; ++background) {
                assets->level[code * 256 + background] =
                    static_cast<std::uint8_t>((background + code * 3) & 255);
            }
        }
        assets->flame_size = 55 * 4096;
        assets->extra.resize(assets->flame_size);
        for (int frame = 0; frame < 55; ++frame) {
            for (int y = 0; y < 64; ++y) {
                for (int x = 0; x < 64; ++x) {
                    const int radius = (x - 32) * (x - 32) + (y - 32) * (y - 32);
                    assets->extra[frame * 4096 + y * 64 + x] = static_cast<std::uint8_t>(
                        (frame >= 46 ? 32 : 0) + (radius < 900 ? std::max(1, 15 - radius / 60) : 0));
                }
            }
        }
        assets->effects_dust = static_cast<int>(assets->extra.size());
        for (int opacity = 0; opacity <= 16; ++opacity) {
            for (int background = 0; background < 256; ++background) {
                assets->extra.push_back(
                    static_cast<std::uint8_t>((background * (16 - opacity) + 100 * opacity) / 16));
            }
        }
        auto& puff = view.wash.front();
        puff.particle.kind = detail::ParticleKind::dust;
        puff.particle.radius = 24;
        puff.particle.position = {0, 0, 360 * 256};
        puff.particle.previous = puff.particle.position;
        puff.table = assets->effects_dust;
        puff.opacity = 3;
        view.clip = {1, 1, 126, 126};
        view.projection_width = view.projection_height = 127;
        view.quality = CombatEffectQuality::high;
        for (int tick = 0; tick < 12; ++tick) {
            effects.advance([](int, int) { return -100 * 256; });
            effects.emit(Behavior::ground_explosion, {0, 0, 512 * 256}, 2);
        }
    }
};
}
