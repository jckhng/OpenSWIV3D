#include "audio_output.hpp"
#include "audio.hpp"
#include "sdl_runtime.hpp"

#include <algorithm>

namespace swiv3d::host {
class AudioOutput::Impl {
public:
    Impl() {
        SDL_AudioSpec requested{};
        requested.freq = detail::device_audio_rate;
        requested.format = AUDIO_S16SYS;
        requested.channels = channels;
        requested.samples = 1024;
        device_ = SDL_OpenAudioDevice(nullptr, 0, &requested, nullptr, 0);
        if (!device_) {
            throw sdl_error("Cannot open SDL2 audio output");
        }
        SDL_PauseAudioDevice(device_, 0);
    }
    ~Impl() {
        if (device_) {
            SDL_ClearQueuedAudio(device_);
            SDL_CloseAudioDevice(device_);
        }
    }
    void clear() {
        SDL_ClearQueuedAudio(device_);
    }
    void playback(AudioPlayback state) { SDL_PauseAudioDevice(device_,state == AudioPlayback::paused ? 1 : 0); }
    void submit(const std::vector<std::int16_t>& samples) {
        if (samples.empty()) {
            return;
        }
        constexpr std::size_t samples_per_second = detail::device_audio_rate * channels;
        constexpr auto queue_limit = samples_per_second / 4;
        constexpr auto recovery_window = 2 * samples_per_second / mission_tick_rate;
        const auto queued = SDL_GetQueuedAudioSize(device_) / sizeof(std::int16_t);
        auto count = samples.size();
        if (count > queue_limit || queued > queue_limit - count) {
            // Waiting here feeds the wait back into the wall clock as more audio due.
            // After a stall, resume with at most the newest two ticks of stereo output.
            clear();
            count = std::min(count, recovery_window);
        }
        const auto* start = samples.data() + (samples.size() - count);
        if (SDL_QueueAudio(device_, start, static_cast<Uint32>(count * sizeof(std::int16_t))) != 0) {
            throw sdl_error("Cannot queue SDL2 audio");
        }
    }

private:
    static constexpr auto channels = 2;
    SdlSubsystem runtime_{SDL_INIT_AUDIO};
    SDL_AudioDeviceID device_ = 0;
};
AudioOutput::AudioOutput() : impl_(std::make_unique<Impl>()) {}
AudioOutput::~AudioOutput() = default;
void AudioOutput::clear() {
    impl_->clear();
}
void AudioOutput::playback(AudioPlayback state) { impl_->playback(state); }
void AudioOutput::submit(const std::vector<std::int16_t>& samples) {
    impl_->submit(samples);
}
}
