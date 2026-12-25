#include "brain.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vat {
namespace {

constexpr unsigned index(Concept value) { return static_cast<unsigned>(value); }

constexpr Weights initialWeights{{
    {{0, 80, 80, 0, 20, 0}},
    {{70, 0, 50, 60, 0, 0}},
    {{70, 0, 0, 40, 80, 0}},
    {{0, 65, 0, 0, 80, 20}},
    {{0, 0, 50, 80, 0, 20}},
    {{25, 0, 55, 80, 0, 0}},
}};

struct Keyword {
    std::string_view text;
    Concept value;
};

constexpr Keyword keywords[] = {
    {"下雨", Concept::water}, {"雨", Concept::water}, {"水", Concept::water},
    {"湿", Concept::water}, {"海", Concept::water},
    {"冷", Concept::cold}, {"凉", Concept::cold}, {"冰", Concept::cold},
    {"下", Concept::down}, {"落", Concept::down}, {"低", Concept::down},
    {"累", Concept::quiet}, {"静", Concept::quiet}, {"慢", Concept::quiet},
    {"里面", Concept::inside}, {"心里", Concept::inside}, {"内部", Concept::inside},
    {"光", Concept::light}, {"太阳", Concept::light}, {"灯", Concept::light},
};

std::optional<Concept> recognize(std::string_view words) {
    for (const auto& keyword : keywords) {
        if (words.find(keyword.text) != std::string_view::npos) {
            return keyword.value;
        }
    }
    return std::nullopt;
}

enum class Correction { none, yes, no };

Correction correction(std::string_view words) {
    constexpr std::string_view affirmations[] = {"对", "是的", "没错", "很好", "对了"};
    constexpr std::string_view denials[] = {"不对", "错了", "不是", "胡说", "瞎说"};
    for (const auto word : affirmations) {
        if (words == word) return Correction::yes;
    }
    for (const auto word : denials) {
        if (words == word) return Correction::no;
    }
    return Correction::none;
}

unsigned diversity(unsigned bits) {
    unsigned count = 0;
    while (bits) {
        count += bits & 1u;
        bits >>= 1;
    }
    return count;
}

} // namespace

Brain::Brain(std::uint32_t seed, Settings settings)
    : settings_(settings), random_(seed) {
    state_.weights = initialWeights;
    settings_.ageScale = std::clamp(settings_.ageScale, 1u, 60u);
}

void Brain::advance(std::uint64_t now, unsigned hour) {
    if ((now_ && now < *now_) || hour >= 24) return;
    const auto realElapsed = now_ ? now - *now_ : 0;
    constexpr auto maxTime = std::numeric_limits<std::uint64_t>::max();
    const auto elapsed = std::min(realElapsed, maxTime / settings_.ageScale) * settings_.ageScale;
    state_.ageSeconds += std::min(elapsed, maxTime - state_.ageSeconds);

    // The host ticks at phase boundaries. Correction uses the original monotonic clock.
    if (now_ && phase_ == DayPhase::night) {
        const auto seconds = state_.nightRecoverySeconds + elapsed % 60;
        const auto recovery = std::min<std::uint64_t>(100, elapsed / 60 + seconds / 60);
        state_.vitality = std::min(100u, state_.vitality + static_cast<unsigned>(recovery));
        state_.nightRecoverySeconds = static_cast<unsigned>(seconds % 60);
    } else if (now_ && phase_ == DayPhase::day) {
        const auto seconds = state_.dayActivitySeconds + elapsed % 120;
        const auto fatigue = std::min<std::uint64_t>(state_.vitality, elapsed / 120 + seconds / 120);
        state_.vitality -= static_cast<unsigned>(fatigue);
        state_.dayActivitySeconds = static_cast<unsigned>(seconds % 120);
    }
    now_ = now;
    if (hour < 6 || hour >= 22) {
        phase_ = DayPhase::night;
    } else if (hour < 9) {
        phase_ = DayPhase::morning;
    } else {
        phase_ = DayPhase::day;
    }
}

void Brain::care(Care kind) {
    if (state_.lastCare == kind) {
        state_.careMultiplier *= 0.6;
    } else {
        state_.careMultiplier = 1;
    }
    state_.lastCare = kind;
    round_.reset();
    state_.growth += state_.careMultiplier;
    auto& attribute = kind == Care::feed ? state_.vitality : state_.mood;
    attribute = std::min(100u, attribute + static_cast<unsigned>(10 * state_.careMultiplier));
}

Reply Brain::hear(const Speech& speech) {
    if (speech.kind == InputKind::requestedReplay && speech.recording) {
        round_.reset();
        return {ReplyKind::replay, ++replyId_, speech.recording};
    }

    const auto capturedAt = speech.capturedAt.value_or(now_.value_or(0));
    if (correctionOpenAt(capturedAt) && speech.kind == InputKind::speech) {
        const auto verdict = correction(speech.words);
        const auto path = round_->path;
        auto& weight = state_.weights[index(path.start)][index(path.end)];
        if (verdict == Correction::yes) {
            const auto previous = state_.lastAffirmedPath;
            const bool same = previous && previous->start == path.start && previous->end == path.end;
            state_.affirmationMultiplier = same ? state_.affirmationMultiplier * 0.6 : 1;
            state_.lastAffirmedPath = path;
            const auto boost = static_cast<unsigned>(10 * state_.affirmationMultiplier);
            const auto mood = static_cast<unsigned>(5 * state_.affirmationMultiplier);
            weight = std::min(100u, weight + boost);
            state_.mood = std::min(100u, state_.mood + mood);
            round_.reset();
            return {ReplyKind::accepted};
        }
        if (verdict == Correction::no) {
            weight -= std::min(10u, weight);
            state_.lastAffirmedPath.reset();
            state_.affirmationMultiplier = 1;
            if (state_.confusion < std::numeric_limits<unsigned>::max()) ++state_.confusion;
            const auto denials = round_->denials + 1;
            if (denials == 1) return associate(path.start, path.end, denials);
            round_.reset();
            return {ReplyKind::silence};
        }
    }

    round_.reset();
    const bool usesAssociation = diversity(state_.seenConcepts) >= settings_.conceptsForAssociation;
    const auto recognized = speech.kind == InputKind::speech ? recognize(speech.words) : std::nullopt;
    if (recognized) state_.seenConcepts |= 1u << index(*recognized);
    if (!usesAssociation && speech.recording) {
        return {ReplyKind::replay, ++replyId_, speech.recording};
    }
    if (usesAssociation && recognized) return associate(*recognized, std::nullopt, 0);
    return {ReplyKind::murmur, ++replyId_};
}

Reply Brain::associate(Concept start, std::optional<Concept> excluded, unsigned denials) {
    unsigned best = 0;
    unsigned count = 0;
    std::array<Concept, conceptCount> candidates{};
    for (unsigned end = 0; end < conceptCount; ++end) {
        const auto destination = static_cast<Concept>(end);
        if (excluded == destination || initialWeights[index(start)][end] == 0) continue;
        const auto weight = state_.weights[index(start)][end];
        if (weight < best) continue;
        if (weight > best) count = 0;
        best = weight;
        candidates[count++] = destination;
    }

    // Use a fixed-width generator so tie selection agrees on desktop and ESP32.
    random_ = random_ * 1664525u + 1013904223u;
    const Path path{start, candidates[(random_ >> 16) % count]};
    round_ = Round{path, ++replyId_, denials, std::nullopt};
    return {ReplyKind::association, replyId_, std::nullopt, path, denials != 0};
}

void Brain::playbackFinished(std::uint64_t replyId) {
    if (round_ && now_ && round_->replyId == replyId && !round_->correctionStart) {
        round_->correctionStart = now_;
    }
}

bool Brain::correctionOpenAt(std::uint64_t capturedAt) const {
    return round_ && now_ && round_->correctionStart && capturedAt <= *now_ &&
           capturedAt >= *round_->correctionStart &&
           capturedAt - *round_->correctionStart < settings_.correctionSeconds;
}

unsigned Brain::physicalStage() const {
    const auto elapsedStage = std::min<std::uint64_t>(4, state_.ageSeconds / 60);
    const auto careStage = static_cast<unsigned>(std::min(4.0, state_.growth / 2));
    return std::min(static_cast<unsigned>(elapsedStage), careStage);
}

unsigned Brain::cognitiveStage() const {
    if (state_.confusion >= 5) return 4;
    return std::min(3u, diversity(state_.seenConcepts));
}

bool Brain::restore(const Snapshot& snapshot) {
    if (snapshot.version != 1 || snapshot.mood > 100 || snapshot.vitality > 100 ||
        !std::isfinite(snapshot.growth) || snapshot.growth < 0 ||
        !std::isfinite(snapshot.careMultiplier) || snapshot.careMultiplier < 0 ||
        snapshot.careMultiplier > 1 || snapshot.seenConcepts >= (1u << conceptCount) ||
        (snapshot.lastCare && snapshot.lastCare != Care::feed && snapshot.lastCare != Care::wake)) {
        return false;
    }
    if (snapshot.nightRecoverySeconds >= 60 || snapshot.dayActivitySeconds >= 120 ||
        !std::isfinite(snapshot.affirmationMultiplier) ||
        snapshot.affirmationMultiplier < 0 || snapshot.affirmationMultiplier > 1) return false;
    if (snapshot.lastAffirmedPath) {
        const auto start = index(snapshot.lastAffirmedPath->start);
        const auto end = index(snapshot.lastAffirmedPath->end);
        if (start >= conceptCount || end >= conceptCount || initialWeights[start][end] == 0) return false;
    }
    for (unsigned start = 0; start < conceptCount; ++start) {
        for (unsigned end = 0; end < conceptCount; ++end) {
            const auto weight = snapshot.weights[start][end];
            if (weight > 100 || (initialWeights[start][end] == 0 && weight != 0)) return false;
        }
    }
    state_ = snapshot;
    round_.reset();
    now_.reset();
    phase_ = DayPhase::day;
    return true;
}

} // namespace vat
