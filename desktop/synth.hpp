#pragma once

#include "audio.hpp"

#include <atomic>
#include <future>
#include <optional>
#include <string>

namespace vat::desktop {

// Offline Chinese speech synthesis through the macOS `say` command. The clip
// is rendered to a 16 kHz mono WAV and loaded back as a Recording so it can
// pass through the same mechanical filter as every other utterance.
class Synth {
public:
    Synth();
    ~Synth();
    Synth(const Synth&) = delete;
    Synth& operator=(const Synth&) = delete;

    // False when /usr/bin/say or a Chinese voice is unavailable; callers fall
    // back to the murmur clip.
    bool ready() const { return ready_; }

    bool begin(const std::string& text);
    Recording poll();  // {} while the synthesis is still running
    bool busy() const {
        // True only while the synthesis is still running; a finished future is
        // ready to be consumed by poll().
        return result_.valid() &&
            result_.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    }
    void cancel();

private:
    Recording synthesize(const std::string& text);

    bool ready_ = false;
    std::string voice_;
    std::atomic<bool> stopping_{false};
    std::future<Recording> result_;
};

} // namespace vat::desktop
