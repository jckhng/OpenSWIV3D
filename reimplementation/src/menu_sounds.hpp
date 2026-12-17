#pragma once

#include "audio.hpp"
#include "native_menu.hpp"

namespace swiv3d::host {

// Decode once per installation. A pause click must never advance the mission mixer.
class MenuSounds {
public:
    explicit MenuSounds(const Archive& sounds) {
        for (const auto& entry : sounds.resources()) {
            const auto id = entry.id / 100;
            if (id != menu_move_sound && id != menu_action_sound && id != menu_slider_sound) { continue; }
            const auto wave = detail::decode_wave(sounds.load(entry.id));
            detail::DeviceChannel channel(wave.rate, detail::DeviceFilter::sound_blaster);
            std::size_t cursor = 0;
            const auto read = [&]() -> detail::StereoSample {
                if (cursor >= wave.samples.size()) { return {}; }
                const auto left = wave.samples[cursor++];
                return {left, wave.channels == 1 ? left : wave.samples[cursor++]};
            };
            auto& pcm = clips_[id];
            const auto frames = wave.samples.size() / wave.channels * detail::device_audio_rate / wave.rate;
            for (std::size_t frame = 0; frame < frames; ++frame) {
                const auto sample = detail::device_sum(channel.next(read), {});
                pcm.insert(pcm.end(), sample.begin(), sample.end());
            }
        }
    }

    std::vector<std::int16_t> samples(int id, const detail::OutputLevels& levels) const {
        const auto clip = clips_.find(id);
        if (clip == clips_.end()) { return {}; }
        auto pcm = clip->second;
        for (auto& sample : pcm) {
            sample = static_cast<std::int16_t>(detail::output_sum(sample, 0, levels));
        }
        return pcm;
    }

private:
    std::map<int, std::vector<std::int16_t>> clips_;
};

}
