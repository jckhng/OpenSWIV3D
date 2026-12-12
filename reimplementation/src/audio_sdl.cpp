#include "audio_output.hpp"
#include "audio.hpp"
#include "sdl_runtime.hpp"

namespace swiv3d::host {
class AudioOutput::Impl {
public:
    Impl() {
        SDL_AudioSpec requested{};
        requested.freq = detail::device_audio_rate;
        requested.format = AUDIO_S16SYS;
        requested.channels = 2;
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
        constexpr auto maximum_queued_bytes = detail::device_audio_rate * 2 * sizeof(std::int16_t) / 4;
        while (SDL_GetQueuedAudioSize(device_) > maximum_queued_bytes) {
            SDL_Delay(1);
        }
        if (SDL_QueueAudio(device_, samples.data(), static_cast<Uint32>(samples.size() * sizeof(std::int16_t))) != 0) {
            throw sdl_error("Cannot queue SDL2 audio");
        }
    }

private:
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
