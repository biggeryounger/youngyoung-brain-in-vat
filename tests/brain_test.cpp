#include "brain.hpp"
#include "tank_button.hpp"

#include <cstdlib>
#include <iostream>

using namespace vat;

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            std::cerr << __LINE__ << ": " << #condition << '\n';           \
            std::exit(EXIT_FAILURE);                                         \
        }                                                                    \
    } while (false)

void quotaAndClock() {
    Brain brain;
    brain.advance(100, 7);
    CHECK(brain.phase() == DayPhase::morning);
    brain.quotaSnapshot(73, 42, 100);
    CHECK(brain.save().vitalityAvailable && brain.save().vitality == 73);
    CHECK(brain.save().moodAvailable && brain.save().mood == 42);
    brain.advance(200, 14);
    CHECK(brain.phase() == DayPhase::day);
    brain.advance(300, 23);
    CHECK(brain.phase() == DayPhase::night);
    brain.quotaSnapshot(101, std::nullopt, 400);
    CHECK(!brain.save().vitalityAvailable && !brain.save().moodAvailable);
    CHECK(brain.save().vitality == 73 && brain.save().mood == 42);
}

void saveAndDialogue() {
    Brain brain;
    brain.quotaSnapshot(65, 91, 99);
    brain.care(Care::feed);
    const auto replay = brain.hear({"复述下雨了", 42, InputKind::requestedReplay});
    CHECK(replay.kind == ReplyKind::replay && replay.recording == 42);
    CHECK(brain.hear({"你好"}).kind == ReplyKind::murmur);
    const auto state = brain.save();
    CHECK(state.feedCount == 1);
    Brain reopened;
    CHECK(reopened.restore(state));
    CHECK(reopened.save().mood == 91 && reopened.save().vitality == 65);
    auto invalid = state;
    invalid.version = 1;
    CHECK(!reopened.restore(invalid));
}

void buttonGestures() {
    using vat::ButtonEvent;
    vat::TankButton single;
    CHECK(single.update(true, 0) == ButtonEvent::none);
    CHECK(single.update(true, 25) == ButtonEvent::none);
    CHECK(single.update(false, 60) == ButtonEvent::none);
    CHECK(single.update(false, 85) == ButtonEvent::none);
    CHECK(single.update(false, 386) == ButtonEvent::feed);

    vat::TankButton twice;
    twice.update(true, 0);
    twice.update(true, 25);
    twice.update(false, 60);
    twice.update(false, 85);
    twice.update(true, 200);
    twice.update(true, 225);
    twice.update(false, 260);
    CHECK(twice.update(false, 285) == ButtonEvent::wake);

    vat::TankButton held;
    held.update(true, 0);
    held.update(true, 25);
    held.update(false, 700);
    CHECK(held.update(false, 725) == ButtonEvent::none);
}

int main() {
    quotaAndClock();
    saveAndDialogue();
    buttonGestures();
}
