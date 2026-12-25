#pragma once

#include <SDL.h>

#include <array>
#include <cstdint>
#include <vector>

namespace vat::desktop {

using Recording = std::vector<std::int16_t>;
constexpr int sampleRate = 16000;
constexpr unsigned frameMs = 20;
using AudioFrame = std::array<std::int16_t, sampleRate * frameMs / 1000>;

class SpeechBuffer {
public:
    Recording push(const AudioFrame& frame);
    bool recording() const { return !clip_.empty(); }

private:
    Recording clip_;
    unsigned voiceMs_ = 0;
    unsigned silenceMs_ = 0;
};

class Audio {
public:
    Audio() = default;
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool open();
    void close();
    bool usesDevice(SDL_AudioDeviceID device) const;
    bool play(const Recording& samples);
    bool playing() const;
    bool recording() const { return speech_.recording(); }
    Recording poll();
    void discardInput();
    void beginHold();
    Recording hold(bool release);
    void interrupt();

private:
    SDL_AudioDeviceID capture_ = 0;
    SDL_AudioDeviceID speaker_ = 0;
    SpeechBuffer speech_;
    Recording held_;
    bool capturePaused_ = false;
    std::uint64_t captureResumeAt_ = 0;
};

} // namespace vat::desktop
