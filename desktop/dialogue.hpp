#pragma once

#include "brain.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <vector>

namespace vat::desktop {

// One remembered exchange inside the current session. Kept in memory only and
// never written into the nurture snapshot.
struct DialogueTurn {
    std::string heard;  // what the player said, as recognized
    std::string said;   // what the brain answered, as spoken
};

// A speakable answer: concept word sequence with the pause after each word.
struct DialogueLine {
    std::string text;                // e.g. "水，冷。"
    std::vector<unsigned> concepts;  // vat::Concept ids, one per word
    std::vector<unsigned> pausesMs;  // pause after words[i], clamped to the last gap
};

// Everything the diagnostics panel and log need about one model call.
struct DialogueTrace {
    std::string heard;      // recognized text fed into the prompt
    std::string imagery;    // association hint, e.g. "水 → 冷"
    std::string prompt;     // full prompt sent to the local model
    std::string thinking;   // the model's <think> content
    std::string output;     // the model's final answer text
    std::string outcome;    // "本地模型" or the fallback reason
    unsigned elapsedMs = 0;
};

struct DialogueResult {
    std::optional<DialogueLine> line;  // nullopt means fall back to the stage-2 reply
    std::optional<DialogueTrace> trace;
};

struct DialogueInput {
    std::optional<Path> path;  // nullopt lets the model keep talking without a new association
    Snapshot memory;
    std::string heard;
    std::string imagery;
    std::vector<DialogueTurn> history;
};

class Dialogue {
public:
    Dialogue(std::string runner, std::string model,
             std::chrono::milliseconds timeout = std::chrono::seconds(15));
    ~Dialogue();
    Dialogue(const Dialogue&) = delete;
    Dialogue& operator=(const Dialogue&) = delete;

    bool begin(DialogueInput input);
    std::optional<DialogueResult> poll();
    // Partial completion of the in-flight call, for streaming diagnostics.
    std::string stream() const;

private:
    DialogueResult generate(const DialogueInput& input) const;

    std::string runner_;
    std::string model_;
    std::chrono::milliseconds timeout_;
    std::atomic<bool> stopping_{false};
    mutable std::shared_mutex streamMutex_;
    mutable std::string stream_;
    std::future<DialogueResult> result_;
};

// Splits a model answer such as "水，冷。" into a speakable line. Returns
// nullopt when the text leaves the word list.
std::optional<DialogueLine> parseDialogueLine(const std::string& answer);

} // namespace vat::desktop
