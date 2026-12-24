#include "brain.hpp"

#include <cstdlib>
#include <iostream>

using namespace vat;

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            std::cerr << __LINE__ << ": " << #condition << '\n';             \
            std::exit(EXIT_FAILURE);                                         \
        }                                                                    \
    } while (false)

void learn(Brain& brain) {
    brain.advance(100, 14);
    const auto replay = brain.hear({"下雨了", 42});
    CHECK(replay.kind == ReplyKind::replay && replay.recording == 42);
    CHECK(brain.hear({"好冷", 43}).kind == ReplyKind::replay);
}

void associationsAndCorrection() {
    Brain brain(7);
    learn(brain);
    auto reply = brain.hear({"窗外有雨", 44});
    CHECK(reply.kind == ReplyKind::association && !reply.recording && reply.path);
    CHECK(reply.path->start == Concept::water && reply.path->end == Concept::cold);
    brain.playbackFinished(reply.id + 1);
    CHECK(brain.hear({"不对", 45}).kind == ReplyKind::murmur);
    CHECK(brain.save().confusion == 0);

    reply = brain.hear({"水"});
    brain.advance(105, 14);
    brain.playbackFinished(reply.id);
    brain.advance(124, 14);
    const auto previous = brain.save();
    auto retry = brain.hear({"不对"});
    CHECK(retry.kind == ReplyKind::association && retry.path);
    CHECK(retry.path->start == reply.path->start && retry.path->end != reply.path->end);
    const auto row = static_cast<unsigned>(reply.path->start);
    const auto column = static_cast<unsigned>(reply.path->end);
    CHECK(brain.save().weights[row][column] + 10 == previous.weights[row][column]);
    brain.playbackFinished(retry.id);
    CHECK(brain.hear({"不是"}).kind == ReplyKind::silence);
    CHECK(brain.save().confusion == 2);

    reply = brain.hear({"有水"});
    brain.playbackFinished(reply.id);
    brain.advance(144, 14);
    brain.playbackFinished(reply.id);
    const auto expired = brain.save();
    CHECK(brain.hear({"不对"}).kind == ReplyKind::murmur);
    CHECK(brain.save().weights == expired.weights && brain.save().confusion == expired.confusion);

    reply = brain.hear({"水"});
    brain.playbackFinished(reply.id);
    CHECK(brain.hear({"对", {}, InputKind::unclear}).kind == ReplyKind::murmur);
    CHECK(brain.save().weights == expired.weights);

    reply = brain.hear({"水"});
    brain.playbackFinished(reply.id);
    CHECK(brain.hear({"这次不对"}).kind == ReplyKind::murmur);
    CHECK(brain.save().weights == expired.weights);
    reply = brain.hear({"水"});
    CHECK(reply.path);
    brain.playbackFinished(reply.id);
    CHECK(brain.hear({"没错"}).kind == ReplyKind::accepted);
    CHECK(brain.save().weights[row][static_cast<unsigned>(reply.path->end)] ==
          expired.weights[row][static_cast<unsigned>(reply.path->end)] + 10);
}

void growthAndRestore() {
    Brain cognitive(7);
    learn(cognitive);
    CHECK(cognitive.cognitiveStage() == 2 && cognitive.physicalStage() == 0);

    Brain physical(7);
    physical.advance(0, 22);
    physical.care(Care::feed);
    physical.care(Care::feed);
    CHECK(physical.save().growth == 1.6);
    physical.care(Care::wake);
    physical.care(Care::feed);
    physical.care(Care::wake);
    physical.advance(120, 6);
    CHECK(physical.phase() == DayPhase::morning && physical.save().vitality == 78);
    CHECK(physical.physicalStage() == 2 && physical.cognitiveStage() == 0);
    physical.advance(180, 9);
    CHECK(physical.phase() == DayPhase::day && physical.save().vitality == 78);

    auto reply = cognitive.hear({"水"});
    cognitive.playbackFinished(reply.id);
    CHECK(cognitive.hear({"对"}).kind == ReplyKind::accepted);
    const auto learned = cognitive.save();
    const auto cared = physical.save();
    Brain reopened(7);
    CHECK(reopened.restore(learned));
    CHECK(reopened.save().weights == learned.weights && reopened.cognitiveStage() == 2);
    CHECK(reopened.restore(cared));
    CHECK(reopened.save().mood == cared.mood && reopened.save().vitality == cared.vitality);
    CHECK(reopened.save().growth == cared.growth && reopened.physicalStage() == 2);
    reopened.advance(9000, 14);
    CHECK(reopened.save().ageSeconds == cared.ageSeconds);
    reopened.care(Care::wake);
    CHECK(reopened.save().careMultiplier == 0.6);
    auto invalid = cared;
    invalid.version = 2;
    CHECK(!reopened.restore(invalid) && reopened.save().careMultiplier == 0.6);
}

int main() {
    associationsAndCorrection();
    growthAndRestore();
}
