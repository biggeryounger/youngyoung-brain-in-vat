#include "brain.hpp"

namespace vat {

void Brain::advance(std::uint64_t now, unsigned localHour) {
    if (localHour >= 24 || (now_ && now < *now_)) return;
    now_ = now;
    if (localHour < 6 || localHour >= 22) {
        phase_ = DayPhase::night;
    } else if (localHour < 9) {
        phase_ = DayPhase::morning;
    } else {
        phase_ = DayPhase::day;
    }
}

void Brain::quotaSnapshot(std::optional<unsigned> fiveHourRemaining,
                          std::optional<unsigned> weeklyRemaining,
                          std::uint64_t updatedAt) {
    state_.vitalityAvailable = fiveHourRemaining && *fiveHourRemaining <= 100;
    state_.moodAvailable = weeklyRemaining && *weeklyRemaining <= 100;
    if (state_.vitalityAvailable) state_.vitality = *fiveHourRemaining;
    if (state_.moodAvailable) state_.mood = *weeklyRemaining;
    state_.quotaUpdatedAt = updatedAt;
}

void Brain::care(Care kind) {
    if (kind == Care::feed) ++state_.feedCount;
}

Reply Brain::hear(const Speech& speech) const {
    if (speech.kind == InputKind::requestedReplay && speech.recording) {
        return {ReplyKind::replay, speech.recording};
    }
    return {ReplyKind::murmur, std::nullopt};
}

bool Brain::restore(const Snapshot& snapshot) {
    if (snapshot.version != 2 || snapshot.mood > 100 || snapshot.vitality > 100) return false;
    state_ = snapshot;
    now_.reset();
    phase_ = DayPhase::day;
    return true;
}

} // namespace vat
