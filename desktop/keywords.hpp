#pragma once

#include "audio.hpp"

#include <string>

struct SherpaOnnxKeywordSpotter;

namespace vat::desktop {

class KeywordSpotter {
public:
    explicit KeywordSpotter(const std::string& modelPath);
    ~KeywordSpotter();
    KeywordSpotter(const KeywordSpotter&) = delete;
    KeywordSpotter& operator=(const KeywordSpotter&) = delete;

    bool ready() const { return spotter_ != nullptr; }
    std::string recognize(const Recording& recording, bool allowCorrection) const;

private:
    const SherpaOnnxKeywordSpotter* spotter_ = nullptr;
};

} // namespace vat::desktop
