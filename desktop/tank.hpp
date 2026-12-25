#pragma once

#include <lvgl.h>

#include "brain.hpp"

#include <array>
#include <cstdint>

namespace vat::desktop {

enum class Activity { waiting, listening, understanding, noticed, hesitating, responding, settling, correctable, confused, requestPermission, permission, unavailable, missingResources };

class Tank {
public:
    explicit Tank(lv_obj_t* screen);
    void show(Activity activity);
    void vitals(unsigned mood, unsigned vitality, double growth);
    void daylight(DayPhase phase, unsigned physicalStage);
    void animate(std::uint64_t now);
    void pressButton(bool pressed);
private:
    lv_obj_t* screen_;
    lv_obj_t* water_;
    lv_obj_t* surface_;
    lv_obj_t* brain_;
    lv_obj_t* pulse_;
    lv_obj_t* light_;
    lv_obj_t* button_;
    bool buttonPressed_ = false;
    std::array<lv_obj_t*, 5> bubbles_{};
    Activity activity_ = Activity::waiting;
    int brainY_ = 89;
    unsigned vitality_ = 50;
    unsigned mood_ = 50;
    int growthPixels_ = 0;
    unsigned physicalStage_ = 0;
    DayPhase daylight_ = DayPhase::day;
    std::uint64_t lastFrame_ = 0;
};

const char* windowTitle(Activity activity);

} // namespace vat::desktop
