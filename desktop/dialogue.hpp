#pragma once

#include "brain.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <optional>
#include <string>

namespace vat::desktop {

struct DialogueLine {
    Path path;
    unsigned pauseMs;
    std::string text;
};

struct DialogueResult {
    std::optional<DialogueLine> line;
};

class Dialogue {
public:
    Dialogue(std::string runner, std::string model,
             std::chrono::milliseconds timeout = std::chrono::seconds(8));
    ~Dialogue();
    Dialogue(const Dialogue&) = delete;
    Dialogue& operator=(const Dialogue&) = delete;

    bool begin(Path path, const Snapshot& memory);
    std::optional<DialogueResult> poll();

private:
    DialogueResult generate(Path path, const Snapshot& memory) const;

    std::string runner_;
    std::string model_;
    std::chrono::milliseconds timeout_;
    std::atomic<bool> stopping_{false};
    std::future<DialogueResult> result_;
};

} // namespace vat::desktop
