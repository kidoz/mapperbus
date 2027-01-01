#include "platform/sdl3/sdl3_audio.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace mapperbus::frontend {

Sdl3Audio::~Sdl3Audio() {
    shutdown();
}

bool Sdl3Audio::initialize(int sample_rate, int buffer_size, int channels) {
    shutdown();
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return false;
    }

    channels_ = channels;

    const int requested_frames = std::max(256, buffer_size);
    const std::string requested_frames_text = std::to_string(requested_frames);
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, requested_frames_text.c_str());
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME, "MapperBus");

    SDL_AudioSpec spec{};
    spec.freq = sample_rate;
    spec.format = SDL_AUDIO_F32;
    spec.channels = channels;

    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }

    // SDL binds the output side to the device. Match the producer's input
    // frequency before queuing any data, keeping our float format and channels.
    SDL_AudioSpec output{};
    if (!SDL_GetAudioStreamFormat(stream_, nullptr, &output)) {
        shutdown();
        return false;
    }
    if (output.freq != spec.freq) {
        spec.freq = output.freq;
        if (!SDL_SetAudioStreamFormat(stream_, &spec, nullptr)) {
            shutdown();
            return false;
        }
    }
    actual_rate_ = spec.freq;

    SDL_AudioSpec device_spec{};
    int device_frames = 0;
    // SDL may choose a different chunk size from the requested hint.
    // https://wiki.libsdl.org/SDL3/SDL_GetAudioDeviceFormat
    buffer_size_frames_ =
        SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &device_spec, &device_frames) &&
                device_frames > 0
            ? device_frames
            : requested_frames;

    // Pre-fill one buffer of silence so the device starts fed rather than
    // running empty until the first emulated frame arrives. An empty device
    // underruns and then snaps to full amplitude on the first real frame,
    // which is heard as a startup pop.
    const int frame_count = buffer_size_frames_;
    const std::size_t silence_samples = static_cast<std::size_t>(frame_count) * channels;
    std::vector<float> silence(silence_samples, 0.0f);
    if (!SDL_PutAudioStreamData(
            stream_, silence.data(), static_cast<int>(silence.size() * sizeof(float))) ||
        !SDL_ResumeAudioStreamDevice(stream_)) {
        shutdown();
        return false;
    }
    return true;
}

void Sdl3Audio::queue_samples(std::span<const float> samples) {
    if (stream_ && !samples.empty()) {
        SDL_PutAudioStreamData(
            stream_, samples.data(), static_cast<int>(samples.size() * sizeof(float)));
    }
}

void Sdl3Audio::shutdown() {
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    actual_rate_ = 0;
    buffer_size_frames_ = 0;
}

int Sdl3Audio::actual_sample_rate() const {
    return actual_rate_;
}

int Sdl3Audio::buffer_size_frames() const {
    return buffer_size_frames_;
}

int Sdl3Audio::queued_samples() const {
    if (!stream_)
        return 0;
    int bytes = SDL_GetAudioStreamQueued(stream_);
    // Return sample frames (not individual channel samples)
    return bytes / static_cast<int>(sizeof(float) * channels_);
}

void Sdl3Audio::pause() {
    if (stream_) {
        SDL_PauseAudioStreamDevice(stream_);
    }
}

void Sdl3Audio::resume() {
    if (stream_) {
        SDL_ResumeAudioStreamDevice(stream_);
    }
}

void Sdl3Audio::clear() {
    if (stream_)
        SDL_ClearAudioStream(stream_);
}

} // namespace mapperbus::frontend
