#pragma once

#include "audio.hpp"
#include "brain.hpp"
#include "dialogue.hpp"

#include <string>

namespace vat::desktop {

Recording loadRecording(const std::string& path);

// Word-segment playback was removed from the desktop experience (D11): spoken
// answers come from local speech synthesis, and everything else is the murmur
// clip. The pre-recorded word assets stay bundled for the ESP32 adaptation.
class Voice {
public:
    explicit Voice(const std::string& resourcePath);
    bool ready() const;
    Recording utterance(const Reply& reply) const;

private:
    Recording murmur_;
};

} // namespace vat::desktop
