#include "audio.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace vat::desktop {
namespace {

bool hasVoice(const AudioFrame& frame) {
    double energy = 0;
    for (const auto sample : frame) energy += static_cast<double>(sample) * sample;
    return energy / frame.size() >= 420.0 * 420.0;
}

} // namespace

Recording SpeechBuffer::push(const AudioFrame& frame) {
    const bool voiced = hasVoice(frame);
    if (clip_.empty() && !voiced) return {};

    clip_.insert(clip_.end(), frame.begin(), frame.end());
    if (voiced) voiceMs_ += frameMs;
    silenceMs_ = voiced ? 0 : silenceMs_ + frameMs;
    if (silenceMs_ < 480 && clip_.size() < 5 * sampleRate) return {};

    if (voiceMs_ < 100) {
        clip_.clear();
    } else if (silenceMs_ >= 480) {
        clip_.resize(clip_.size() - (silenceMs_ - 100) * sampleRate / 1000);
    }
    voiceMs_ = silenceMs_ = 0;
    return std::exchange(clip_, {});
}

Audio::~Audio() { close(); }

void Audio::close() {
    if (capture_) SDL_CloseAudioDevice(capture_);
    if (speaker_) SDL_CloseAudioDevice(speaker_);
    capture_ = speaker_ = 0;
    speech_ = SpeechBuffer{};
    held_.clear();
    capturePaused_ = false;
}

bool Audio::open() {
    SDL_AudioSpec spec{};
    spec.freq = sampleRate;
    spec.format = AUDIO_S16SYS;
    spec.channels = 1;
    spec.samples = 512;
    speaker_ = SDL_OpenAudioDevice(nullptr, SDL_FALSE, &spec, nullptr, 0);
    if (!speaker_) return false;
    capture_ = SDL_OpenAudioDevice(nullptr, SDL_TRUE, &spec, nullptr, 0);
    if (!capture_) {
        const std::string error = SDL_GetError();
        close();
        SDL_SetError("%s", error.c_str());
        return false;
    }
    SDL_PauseAudioDevice(speaker_, 0);
    SDL_PauseAudioDevice(capture_, 0);
    return true;
}

bool Audio::usesDevice(SDL_AudioDeviceID device) const {
    return device != 0 && (device == capture_ || device == speaker_);
}

bool Audio::playing() const {
    return speaker_ && (SDL_GetQueuedAudioSize(speaker_) != 0 ||
                        (capturePaused_ && SDL_GetTicks64() < captureResumeAt_));
}

void Audio::discardInput() {
    speech_ = SpeechBuffer{};
    if (!capture_) return;
    if (capturePaused_ && !playing()) {
        SDL_PauseAudioDevice(capture_, 0);
        capturePaused_ = false;
    }
    SDL_ClearQueuedAudio(capture_);
}

void Audio::interrupt() {
    if (speaker_) SDL_ClearQueuedAudio(speaker_);
    captureResumeAt_ = 0;
    discardInput();
}

void Audio::beginHold() {
    held_.clear();
    speech_ = SpeechBuffer{};
    discardInput();
}

Recording Audio::hold(bool release) {
    if (!capture_) return {};
    constexpr std::size_t limit = sampleRate * 5;
    const auto available = SDL_GetQueuedAudioSize(capture_) / sizeof(std::int16_t);
    const auto count = std::min<std::size_t>(available, limit - held_.size());
    if (count) {
        const auto offset = held_.size();
        held_.resize(offset + count);
        held_.resize(offset + SDL_DequeueAudio(capture_, held_.data() + offset,
            static_cast<Uint32>(count * sizeof(std::int16_t))) / sizeof(std::int16_t));
    }
    if (!release && held_.size() < limit) return {};
    const auto voiced = std::any_of(held_.begin(), held_.end(),
        [](std::int16_t sample) { return sample > 420 || sample < -420; });
    if (held_.size() < sampleRate / 10 || !voiced) held_.clear();
    discardInput();
    return std::exchange(held_, {});
}

bool Audio::play(const Recording& samples) {
    if (!speaker_ || samples.empty()) return false;
    const auto bytes = static_cast<Uint32>(samples.size() * sizeof(samples.front()));
    if (SDL_QueueAudio(speaker_, samples.data(), bytes) != 0) return false;

    SDL_PauseAudioDevice(capture_, 1);
    SDL_ClearQueuedAudio(capture_);
    capturePaused_ = true;
    captureResumeAt_ = SDL_GetTicks64() + samples.size() * 1000 / sampleRate + 80;
    return true;
}

Recording Audio::poll() {
    if (!capture_) return {};
    if (capturePaused_) {
        if (playing() || SDL_GetTicks64() < captureResumeAt_) return {};
        SDL_PauseAudioDevice(capture_, 0);
        capturePaused_ = false;
    }

    AudioFrame frame{};
    while (SDL_GetQueuedAudioSize(capture_) >= sizeof(frame)) {
        if (SDL_DequeueAudio(capture_, frame.data(), sizeof(frame)) != sizeof(frame)) break;
        auto recording = speech_.push(frame);
        if (!recording.empty()) return recording;
    }
    return {};
}

} // namespace vat::desktop
