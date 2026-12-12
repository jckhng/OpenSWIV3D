#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace swiv3d::host {
enum class AudioPlayback { playing, paused };

class AudioOutput {
public:
    AudioOutput();
    ~AudioOutput();
    void submit(const std::vector<std::int16_t>& samples);
    void playback(AudioPlayback state);
    void clear();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
}
