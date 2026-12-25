#pragma once

#include "audio.hpp"

namespace vat::desktop {

enum class ResponsePhase { idle, noticed, hesitating, speaking, settling };

Recording mechanical(const Recording& input);

class Response {
public:
    bool begin(Recording samples, std::uint64_t now);
    Recording takePlayback(std::uint64_t now);
    void finishPlayback(std::uint64_t now);
    void cancel();
    ResponsePhase phase(std::uint64_t now) const;

private:
    Recording pending_;
    std::uint64_t startedAt_ = 0;
    std::uint64_t finishedAt_ = 0;
    bool speaking_ = false;
    bool settling_ = false;
};

} // namespace vat::desktop
