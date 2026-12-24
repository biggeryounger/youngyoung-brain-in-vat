#pragma once

#include "audio.hpp"
#include "brain.hpp"
#include "dialogue.hpp"

#include <array>
#include <string>

namespace vat::desktop {

Recording loadRecording(const std::string& path);

class Voice {
public:
    explicit Voice(const std::string& resourcePath);
    bool ready() const;
    Recording utterance(const Reply& reply) const;
    Recording utterance(Path path, unsigned pauseMs) const;
    Recording utterance(const DialogueLine& line) const;

private:
    std::array<Recording, conceptCount> words_;
    Recording murmur_;
};

} // namespace vat::desktop
