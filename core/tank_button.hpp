#pragma once

#include <cstdint>

namespace vat {

enum class ButtonEvent { none, feed, wake };

// A raw pressed level is supplied by the desktop pointer or a GPIO adapter.
class TankButton {
public:
    ButtonEvent update(bool down, std::uint64_t now) {
        if (down != raw_) {
            raw_ = down;
            changedAt_ = now;
        }
        if (raw_ != pressed_ && now - changedAt_ >= debounceMs) {
            pressed_ = raw_;
            if (pressed_) {
                pressedAt_ = changedAt_;
                if (waiting_ && pressedAt_ - releasedAt_ > doubleClickMs) {
                    waiting_ = false;
                    return ButtonEvent::feed;
                }
            } else if (changedAt_ - pressedAt_ >= maxClickMs) {
                const bool priorClick = waiting_;
                waiting_ = false;
                return priorClick ? ButtonEvent::feed : ButtonEvent::none;
            } else if (waiting_ && changedAt_ - releasedAt_ <= doubleClickMs) {
                waiting_ = false;
                return ButtonEvent::wake;
            } else {
                waiting_ = true;
                releasedAt_ = changedAt_;
            }
        }
        if (waiting_ && !pressed_ && now - releasedAt_ > doubleClickMs) {
            waiting_ = false;
            return ButtonEvent::feed;
        }
        return ButtonEvent::none;
    }

private:
    static constexpr std::uint64_t debounceMs = 25;
    static constexpr std::uint64_t doubleClickMs = 300;
    static constexpr std::uint64_t maxClickMs = 600;
    bool raw_ = false;
    bool pressed_ = false;
    bool waiting_ = false;
    std::uint64_t changedAt_ = 0;
    std::uint64_t releasedAt_ = 0;
    std::uint64_t pressedAt_ = 0;
};

} // namespace vat
