#pragma once

#include "audio.hpp"
#include "brain.hpp"
#include "dialogue.hpp"

#include <string>

namespace vat::desktop {

Recording loadRecording(const std::string& path);

// Spoken answers come from local speech synthesis; this clip is the fallback.
class Voice {
public:
    explicit Voice(const std::string& resourcePath);
    bool ready() const;
    Recording utterance(const Reply& reply) const;

private:
    Recording murmur_;
};

} // namespace vat::desktop
