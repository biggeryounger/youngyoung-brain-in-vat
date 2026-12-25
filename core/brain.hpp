#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vat {

enum class Concept { water, cold, down, quiet, inside, light, count };
enum class Care { feed, wake };
enum class DayPhase { night, morning, day };
enum class InputKind { speech, unclear, requestedReplay };
enum class ReplyKind { replay, association, murmur, accepted, silence };

constexpr auto conceptCount = static_cast<unsigned>(Concept::count);
using Weights = std::array<std::array<unsigned, conceptCount>, conceptCount>;

struct Settings {
    unsigned conceptsForAssociation = 2;
    unsigned correctionSeconds = 20;
    unsigned ageScale = 1;
};

struct Path {
    Concept start;
    Concept end;
};

struct Snapshot {
    unsigned version = 1;
    unsigned mood = 50;
    unsigned vitality = 50;
    double growth = 0;
    std::uint64_t ageSeconds = 0;
    unsigned seenConcepts = 0;
    unsigned confusion = 0;
    std::optional<Care> lastCare;
    double careMultiplier = 1;
    Weights weights{};
    std::optional<Path> lastAffirmedPath;
    double affirmationMultiplier = 1;
    unsigned nightRecoverySeconds = 0;
    unsigned dayActivitySeconds = 0;
};

struct Speech {
    std::string_view words;
    std::optional<std::uint32_t> recording = std::nullopt;
    InputKind kind = InputKind::speech;
    std::optional<std::uint64_t> capturedAt = std::nullopt;
};

struct Reply {
    ReplyKind kind;
    std::uint64_t id = 0;
    std::optional<std::uint32_t> recording = std::nullopt;
    std::optional<Path> path = std::nullopt;
    bool correctionRetry = false;
};

class Brain {
public:
    explicit Brain(std::uint32_t seed, Settings settings = {});

    // The host supplies monotonic seconds and local wall-clock hour.
    void advance(std::uint64_t now, unsigned hour);
    void care(Care kind);
    Reply hear(const Speech& speech);
    void playbackFinished(std::uint64_t replyId);
    bool correctionOpenAt(std::uint64_t capturedAt) const;

    DayPhase phase() const { return phase_; }
    unsigned physicalStage() const;
    unsigned cognitiveStage() const;
    Snapshot save() const { return state_; }
    bool restore(const Snapshot& snapshot);

private:
    struct Round {
        Path path;
        std::uint64_t replyId;
        unsigned denials;
        std::optional<std::uint64_t> correctionStart;
    };

    Reply associate(Concept start, std::optional<Concept> excluded, unsigned denials);

    Snapshot state_;
    Settings settings_;
    std::uint32_t random_;
    std::optional<std::uint64_t> now_;
    DayPhase phase_ = DayPhase::day;
    std::optional<Round> round_;
    std::uint64_t replyId_ = 0;
};

} // namespace vat
