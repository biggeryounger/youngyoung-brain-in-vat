#include "voice.hpp"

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
    murmur_ = loadRecording(resourcePath + "/voice/murmur.wav");
}

bool Voice::ready() const {
    return !murmur_.empty();
}

Recording Voice::utterance(const Reply& reply) const {
    if (reply.kind == ReplyKind::replay) return {};
    return murmur_;
}

} // namespace vat::desktop
