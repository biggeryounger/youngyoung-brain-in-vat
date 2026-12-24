#include "response.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace vat::desktop {
namespace {

constexpr std::uint64_t noticeMs = 240;
constexpr std::uint64_t hesitationMs = 220;
constexpr std::uint64_t settlingMs = 440;
constexpr std::size_t chunkSamples = sampleRate * 240 / 1000;
constexpr std::size_t gapSamples = sampleRate * 35 / 1000;
constexpr std::size_t rampSamples = sampleRate * 4 / 1000;

} // namespace

Recording mechanical(const Recording& input) {
    Recording output;
    output.reserve(input.size() + input.size() / chunkSamples * gapSamples);
    float high = 0;
    float low = 0;
    float previous = 0;
    for (std::size_t offset = 0; offset < input.size(); offset += chunkSamples) {
        if (offset) output.insert(output.end(), gapSamples, 0);
        const auto count = std::min(chunkSamples, input.size() - offset);
        for (std::size_t position = 0; position < count; ++position) {
            const float current = input[offset + position];
            high = 0.93f * (high + current - previous);
            low += 0.52f * (high - low);
            previous = current;
            const auto quantized = std::round(low * 1.3f / 64.0f) * 64.0f;
            const auto edge = std::min({position, count - 1 - position, rampSamples});
            const auto gain = static_cast<float>(edge) / rampSamples;
            output.push_back(static_cast<std::int16_t>(std::clamp((0.62f * current + 0.38f * quantized) * gain, -28000.0f, 28000.0f)));
        }
    }
    return output;
}

bool Response::begin(Recording samples, std::uint64_t now) {
    if (samples.empty() || phase(now) != ResponsePhase::idle) return false;
    pending_ = std::move(samples);
    startedAt_ = now;
    settling_ = false;
    return true;
}

Recording Response::takePlayback(std::uint64_t now) {
    if (pending_.empty() || now < startedAt_ || now - startedAt_ < noticeMs + hesitationMs) return {};
    speaking_ = true;
    return std::exchange(pending_, {});
}

void Response::finishPlayback(std::uint64_t now) {
    if (!speaking_) return;
    speaking_ = false;
    settling_ = true;
    finishedAt_ = now;
}

void Response::cancel() {
    pending_.clear();
    speaking_ = settling_ = false;
}

ResponsePhase Response::phase(std::uint64_t now) const {
    if (!pending_.empty()) {
        return now < startedAt_ || now - startedAt_ < noticeMs
            ? ResponsePhase::noticed : ResponsePhase::hesitating;
    }
    if (speaking_) return ResponsePhase::speaking;
    if (settling_ && (now < finishedAt_ || now - finishedAt_ < settlingMs)) return ResponsePhase::settling;
    return ResponsePhase::idle;
}

} // namespace vat::desktop
