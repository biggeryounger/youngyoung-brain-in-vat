#include "voice.hpp"

#include <algorithm>
#include <cstring>

namespace vat::desktop {

Recording loadRecording(const std::string& path) {
    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 bytes = 0;
    if (!SDL_LoadWAV(path.c_str(), &spec, &data, &bytes)) return {};

    Recording samples;
    if (spec.freq == sampleRate && spec.format == AUDIO_S16SYS && spec.channels == 1 &&
        bytes % sizeof(std::int16_t) == 0) {
        samples.resize(bytes / sizeof(std::int16_t));
        if (bytes != 0) std::memcpy(samples.data(), data, bytes);
    }
    SDL_FreeWAV(data);
    return samples;
}

Voice::Voice(const std::string& resourcePath) {
    constexpr std::array<const char*, conceptCount> names{
        "water", "cold", "down", "quiet", "inside", "light",
    };
    for (unsigned i = 0; i < names.size(); ++i) {
        words_[i] = loadRecording(resourcePath + "/voice/" + names[i] + ".wav");
    }
    murmur_ = loadRecording(resourcePath + "/voice/murmur.wav");
}

bool Voice::ready() const {
    return !murmur_.empty() &&
        std::all_of(words_.begin(), words_.end(), [](const Recording& clip) { return !clip.empty(); });
}

Recording Voice::utterance(const Reply& reply) const {
    if (reply.kind == ReplyKind::murmur || reply.kind == ReplyKind::accepted) return murmur_;
    if (!reply.path) return {};
    return utterance(*reply.path, 140 + (reply.id % 4) * 35);
}

Recording Voice::utterance(Path path, unsigned pauseMs) const {
    const auto start = static_cast<unsigned>(path.start);
    const auto end = static_cast<unsigned>(path.end);
    if (start >= words_.size() || end >= words_.size()) return {};
    auto clip = words_[start];
    const auto& ending = words_[end];
    if (clip.empty() || ending.empty()) return {};
    clip.insert(clip.end(), pauseMs * sampleRate / 1000, 0);
    clip.insert(clip.end(), ending.begin(), ending.end());
    return clip;
}

Recording Voice::utterance(const DialogueLine& line) const {
    Recording clip;
    for (unsigned i = 0; i < line.concepts.size(); ++i) {
        const auto index = line.concepts[i];
        if (index >= words_.size()) return {};
        const auto& word = words_[index];
        if (word.empty()) return {};
        clip.insert(clip.end(), word.begin(), word.end());
        if (i + 1 < line.concepts.size()) {
            const auto pause = i < line.pausesMs.size() ? line.pausesMs[i] : 220u;
            clip.insert(clip.end(), pause * sampleRate / 1000, 0);
        }
    }
    return clip;
}

} // namespace vat::desktop
