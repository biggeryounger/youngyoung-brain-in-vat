#pragma once

#include "audio.hpp"
#include "keywords.hpp"

#include <atomic>
#include <future>
#include <optional>
#include <string>
#include <string_view>

struct whisper_context;

namespace vat::desktop {

struct Recognition {
    Recording recording;
    std::string text;
    std::optional<std::uint64_t> capturedAt;
    bool allowCorrection;
};

std::string normalizeSpeech(std::string_view speech);

class Recognizer {
public:
    Recognizer(const std::string& modelPath, const std::string& keywordModelPath);
    ~Recognizer();
    Recognizer(const Recognizer&) = delete;
    Recognizer& operator=(const Recognizer&) = delete;

    bool ready() const { return context_ != nullptr && keywords_.ready(); }
    bool busy() const { return result_.valid(); }
    void submit(Recording recording, std::optional<std::uint64_t> capturedAt = {}, bool allowCorrection = false);
    std::optional<Recognition> poll();

private:
    Recognition transcribe(Recognition result);

    KeywordSpotter keywords_;
    whisper_context* context_ = nullptr;
    std::atomic<bool> abort_{false};
    std::future<Recognition> result_;
};

} // namespace vat::desktop
