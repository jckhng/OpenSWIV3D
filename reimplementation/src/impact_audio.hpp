#pragma once

#include "device_audio.hpp"
#include <cmath>

namespace swiv3d::host {
// A short low thump and a faster decaying rattle, mixed after the emulated device.
class ImpactAudio {
public:
    void trigger(int strength) {
        if (strength <= 0) {
            return;
        }
        // Keep a previous tail, but never stack an unbounded number of sounds.
        auto& voice = voices_[0].cursor >= voices_[1].cursor ? voices_[0] : voices_[1];
        voice = {0, std::min(strength, 100)};
    }

    void mix(std::vector<std::int16_t>& stereo, const detail::OutputLevels& levels, int volume) {
        const int gain = static_cast<int>(detail::output_sum(std::clamp(volume, 0, 255), 0, levels));
        for (auto& voice : voices_) {
            if (voice.cursor == length) {
                continue;
            }
            const auto frames = std::min(length - voice.cursor, stereo.size() / 2);
            for (std::size_t i = 0; i < frames; ++i) {
                const int sample = samples()[voice.cursor++] * voice.strength * gain / (100 * 255);
                for (auto channel : {0, 1}) {
                    auto& out = stereo[i * 2 + channel];
                    out = static_cast<std::int16_t>(std::clamp(out + sample, -32768, 32767));
                }
            }
        }
    }

private:
    static constexpr std::size_t length = detail::device_audio_rate / 5;
    struct Voice {
        std::size_t cursor = length;
        int strength = 0;
    };
    std::array<Voice, 2> voices_{};

    static const std::array<std::int16_t, length>& samples() {
        static const auto wave = [] {
            std::array<std::int16_t, length> result{};
            std::uint32_t seed = 0x79b35u;
            double phase = 0, noise = 0;
            for (std::size_t i = 0; i < length; ++i) {
                const double tail = 1.0 - static_cast<double>(i) / length;
                const double envelope = tail * tail * std::min(1.0, i / 96.0);
                phase += 6.283185307179586 * (46 + 62 * tail * tail) / detail::device_audio_rate;
                seed = seed * 1664525u + 1013904223u;
                noise = noise * 0.78 + 0.22 * (static_cast<int>(seed >> 16) - 32768);
                result[i] = static_cast<std::int16_t>(
                    envelope * (3600 * std::sin(phase) + tail * tail * noise * 0.18));
            }
            return result;
        }();
        return wave;
    }
};
}
