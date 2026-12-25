#pragma once

#include <cstdint>

namespace vat {

enum class ButtonEvent { none, feed, wake, holdStart, holdEnd };

// Both the desktop pointer and the future GPIO adapter supply a raw pressed level.
class TankButton {
public:
    ButtonEvent update(bool down, std::uint64_t now) {
        if (down != raw_) {
            raw_ = down;
            changedAt_ = now;
        }
        if (raw_ != pressed_ && now - changedAt_ >= 25) {
            pressed_ = raw_;
            if (pressed_) {
                pressedAt_ = changedAt_;
            } else if (longPress_) {
                longPress_ = false;
                return ButtonEvent::holdEnd;
            } else if (waiting_) {
                waiting_ = false;
                return ButtonEvent::wake;
            } else {
                waiting_ = true;
                releasedAt_ = changedAt_;
            }
        }
        if (pressed_ && raw_ && !longPress_ && now - pressedAt_ >= 600) {
            waiting_ = false;
            longPress_ = true;
            return ButtonEvent::holdStart;
        }
        if (waiting_ && !pressed_ && now - releasedAt_ >= 300 &&
            (!raw_ || changedAt_ - releasedAt_ >= 300)) {
            waiting_ = false;
            return ButtonEvent::feed;
        }
        return ButtonEvent::none;
    }

private:
    bool raw_ = false;
    bool pressed_ = false;
    bool waiting_ = false;
    bool longPress_ = false;
    std::uint64_t changedAt_ = 0;
    std::uint64_t pressedAt_ = 0;
    std::uint64_t releasedAt_ = 0;
};

} // namespace vat
