#include "tank.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vat::desktop {
namespace {

lv_obj_t* block(lv_obj_t* parent, int x, int y, int width, int height,
                std::uint32_t color, int radius = 0) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_scrollable(object, false);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(object, radius, LV_PART_MAIN);
    return object;
}

} // namespace

Tank::Tank(lv_obj_t* screen) : screen_(screen) {
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x0d1721), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    block(screen, 40, 207, 240, 19, 0x101f2b, 8);
    block(screen, 27, 40, 21, 1, 0x213643);
    block(screen, 273, 179, 20, 1, 0x213643);
    block(screen, 78, 21, 164, 13, 0x22313d, 4);
    block(screen, 91, 23, 138, 2, 0x384c55, 1);
    block(screen, 64, 33, 192, 168, 0x72a9a7, 12);
    block(screen, 68, 37, 184, 160, 0x15333e, 9);
    water_ = block(screen, 71, 71, 178, 123, 0x245965, 7);
    lv_obj_set_style_bg_grad_color(water_, lv_color_hex(0x173943), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(water_, LV_GRAD_DIR_VER, LV_PART_MAIN);
    surface_ = block(screen, 73, 71, 174, 3, 0x5e9694);
    block(screen, 77, 49, 4, 86, 0x4b7d82);
    block(screen, 239, 96, 3, 82, 0x4b7d82);

    brain_ = block(screen, 108, 89, 104, 73, 0xad777c, 27);
    block(brain_, 9, 6, 36, 22, 0xc99695, 9);
    block(brain_, 55, 8, 40, 24, 0xc99695, 9);
    block(brain_, 15, 34, 32, 25, 0xc1888b, 9);
    block(brain_, 59, 38, 29, 23, 0xc1888b, 9);
    block(brain_, 49, 10, 5, 47, 0x835662, 2);
    block(brain_, 28, 28, 17, 3, 0x835662, 1);
    block(brain_, 58, 34, 19, 3, 0x835662, 1);
    block(brain_, 19, 15, 19, 2, 0xd3a6a1, 1);
    block(brain_, 65, 16, 16, 2, 0xd3a6a1, 1);
    pulse_ = block(brain_, 50, 30, 4, 4, 0xffccae, 2);
    lv_obj_set_style_bg_opa(pulse_, LV_OPA_TRANSP, LV_PART_MAIN);

    for (unsigned i = 0; i < bubbles_.size(); ++i) {
        const int diameter = 3 + static_cast<int>(i % 3) * 2;
        bubbles_[i] = block(screen, 88, 180, diameter, diameter, 0x81b0a8, diameter / 2);
    }

    block(screen, 61, 198, 198, 21, 0x283b48, 6);
    block(screen, 72, 199, 176, 2, 0x3b5360, 1);
    block(screen, 79, 207, 29, 2, 0x1b2d39, 1);
    block(screen, 212, 207, 29, 2, 0x1b2d39, 1);
    block(screen, 149, 203, 22, 10, 0x1b2b36, 5);
    button_ = block(screen, 149, 202, 22, 11, 0x75908f, 3);
    light_ = block(button_, 4, 2, 14, 5, 0x75a7a1, 2);
}

void Tank::show(Activity activity) {
    activity_ = activity;
    std::uint32_t color = 0xe38585;
    int brainY = 89;
    switch (activity) {
        case Activity::listening: color = 0x77e0b1; brainY = 85; break;
        case Activity::understanding: color = 0x8fb6db; brainY = 87; break;
        case Activity::noticed: color = 0xa7e4bb; brainY = 83; break;
        case Activity::hesitating: color = 0xd6a6dc; brainY = 91; break;
        case Activity::responding: color = 0xf3ba73; brainY = 86; break;
        case Activity::correctable: color = 0xc097d6; break;
        case Activity::confused: color = 0xcf7f94; brainY = 93; break;
        case Activity::settling: color = 0xa6bab4; brainY = 93; break;
        case Activity::waiting: color = 0x75a7a1; break;
        default: break;
    }
    lv_obj_set_style_bg_color(light_, lv_color_hex(color), LV_PART_MAIN);
    brainY_ = brainY;
}

void Tank::vitals(unsigned mood, unsigned vitality, double growth) {
    vitality_ = vitality;
    growthPixels_ = static_cast<int>(std::min(9.0, growth * 0.9));
    if (mood == mood_) return;
    mood_ = mood;
    const auto color = lv_color_mix(lv_color_hex(0xe99e88), lv_color_hex(0x746b91), mood * 255 / 100);
    lv_obj_set_style_bg_color(brain_, color, LV_PART_MAIN);
}

void Tank::daylight(DayPhase phase, unsigned physicalStage) {
    physicalStage_ = physicalStage;
    if (phase == daylight_) return;
    daylight_ = phase;
    std::uint32_t background = 0x0d1721;
    std::uint32_t water = 0x245965;
    std::uint32_t reflection = 0x5e9694;
    if (phase == DayPhase::morning) {
        background = 0x19232c;
        water = 0x38646b;
        reflection = 0x8aaea2;
    } else if (phase == DayPhase::night) {
        background = 0x090f1c;
        water = 0x15344e;
        reflection = 0x406681;
    }
    lv_obj_set_style_bg_color(screen_, lv_color_hex(background), LV_PART_MAIN);
    lv_obj_set_style_bg_color(water_, lv_color_hex(water), LV_PART_MAIN);
    lv_obj_set_style_bg_color(surface_, lv_color_hex(reflection), LV_PART_MAIN);
}

void Tank::animate(std::uint64_t now) {
    if (now - lastFrame_ < 40) return;
    lastFrame_ = now;

    const double time = static_cast<double>(now) / 1000.0;
    const double rhythm = daylight_ == DayPhase::night ? 0.62 : 1.35;
    const auto drift = static_cast<int>(std::lround((1.0 + vitality_ * 0.04) * std::sin(time * rhythm)));
    const auto posture = (100 - static_cast<int>(mood_)) / 18;
    const auto breath = static_cast<int>(std::lround(2 * std::sin(time * 1.9)));
    const auto size = breath + growthPixels_ + static_cast<int>(physicalStage_) * 2;
    lv_obj_set_pos(brain_, 108 - size / 2, brainY_ + drift + posture - growthPixels_ / 2);
    lv_obj_set_size(brain_, 104 + size, 73 + size);

    const auto surfaceY = 71 + static_cast<int>(std::lround(2 * std::sin(time * 1.55)));
    lv_obj_set_y(surface_, surfaceY);
    lv_obj_set_y(water_, surfaceY);
    lv_obj_set_height(water_, 194 - surfaceY);

    constexpr std::array<int, 5> bubbleX{89, 99, 219, 230, 237};
    for (unsigned i = 0; i < bubbles_.size(); ++i) {
        const auto cycle = 3600 + 530 * i;
        const auto position = (now + 960 * i) % cycle;
        const auto bubbleY = 186 - static_cast<int>((109 * position) / cycle);
        const auto wobble = static_cast<int>(std::lround(2 * std::sin(time * 3 + i)));
        lv_obj_set_pos(bubbles_[i], bubbleX[i] + wobble, bubbleY);
        lv_obj_set_style_bg_opa(bubbles_[i], position > cycle - 400 ? LV_OPA_30 : LV_OPA_60, LV_PART_MAIN);
    }

    const auto period = 4800 - 24 * vitality_;
    const auto interval = now / period;
    const auto pulseStart = 550 + (interval * 1664525u + 1013904223u) % 1500;
    const auto withinInterval = now % period;
    const bool spontaneous = withinInterval >= pulseStart && withinInterval < pulseStart + 240;
    const bool response = activity_ == Activity::responding && now % 360 < 140;
    lv_obj_set_style_bg_opa(pulse_, spontaneous || response ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
}

void Tank::pressButton(bool pressed) {
    if (pressed == buttonPressed_) return;
    buttonPressed_ = pressed;
    lv_obj_set_y(button_, pressed ? 205 : 202);
    lv_obj_set_height(button_, pressed ? 8 : 11);
}

const char* windowTitle(Activity activity) {
    switch (activity) {
        case Activity::waiting: return "缸中之脑 · 单击投喂 · 双击唤醒 · 长按说话";
        case Activity::listening: return "缸中之脑 · 正在收音 · 松开结束";
        case Activity::understanding: return "缸中之脑 · 听见了";
        case Activity::noticed: return "缸中之脑 · 察觉";
        case Activity::hesitating: return "缸中之脑 · 迟疑";
        case Activity::correctable: return "缸中之脑 · 可以说「没错」或「不对」";
        case Activity::confused: return "缸中之脑 · 困惑";
        case Activity::settling: return "缸中之脑 · 平复";
        case Activity::responding: return "缸中之脑 · 正在回应";
        case Activity::requestPermission: return "缸中之脑 · 等待麦克风授权";
        case Activity::permission: return "缸中之脑 · 请在系统设置 → 隐私与安全性 → 麦克风中授权";
        case Activity::missingResources: return "缸中之脑 · 缺少离线语音模型或素材";
        case Activity::unavailable: return "缸中之脑 · 无法打开麦克风或扬声器";
    }
    return "缸中之脑";
}

} // namespace vat::desktop
