#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace vat {

enum class Care { feed, wake };
enum class DayPhase { night, morning, day };
enum class InputKind { speech, unclear, requestedReplay };
enum class ReplyKind { replay, murmur };

struct Snapshot {
    unsigned version = 2;
    unsigned mood = 50;
    unsigned vitality = 50;
    bool moodAvailable = false;
    bool vitalityAvailable = false;
    std::uint64_t quotaUpdatedAt = 0;
    unsigned feedCount = 0;
};

struct Speech {
    std::string_view words;
    std::optional<std::uint32_t> recording = std::nullopt;
    InputKind kind = InputKind::speech;
};

struct Reply {
    ReplyKind kind = ReplyKind::murmur;
    std::optional<std::uint32_t> recording = std::nullopt;
};

class Brain {
public:
    void advance(std::uint64_t now, unsigned localHour);
    void quotaSnapshot(std::optional<unsigned> fiveHourRemaining,
                       std::optional<unsigned> weeklyRemaining,
                       std::uint64_t updatedAt);
    void care(Care kind);
    Reply hear(const Speech& speech) const;

    DayPhase phase() const { return phase_; }
    Snapshot save() const { return state_; }
    bool restore(const Snapshot& snapshot);

private:
    Snapshot state_;
    std::optional<std::uint64_t> now_;
    DayPhase phase_ = DayPhase::day;
};

} // namespace vat
