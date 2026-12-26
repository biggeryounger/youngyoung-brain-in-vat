#include "brain.h"

#include <stdbool.h>

#include "brain_frames.h"

static const char *const names[] = {
    "idle", "thinking", "running", "waiting",
    "approval", "success", "error", "disconnected"
};

enum { CONNECTION_FULL = 1000, CONNECTION_MS = 680 };
// Brain breathing region; keep in step with BRAIN_BODY in art/build_frames.py.
enum { BRAIN_CX = 66, BRAIN_CY = 82, BRAIN_RX = 41, BRAIN_RY = 46 };

static bool active_state(BrainState state)
{
    return state == BRAIN_THINKING || state == BRAIN_RUNNING;
}

static int transition_at(int from, int target, uint32_t age, bool reduced)
{
    if (reduced || age >= CONNECTION_MS) {
        return target;
    }
    int progress = (int)(age * 1000 / CONNECTION_MS);
    int eased = progress * progress / 1000 * (3000 - 2 * progress) / 1000;
    return from + (target - from) * eased / 1000;
}

static int activity_at(const Brain *brain, uint32_t now)
{
    return transition_at(brain->activity_from, brain->activity_target,
                         now - brain->activity_ms, brain->reduced_motion);
}

static unsigned wave_speed(BrainState state)
{
    return active_state(state) ? 5 : 2;
}

const char *brain_state_name(BrainState state)
{
    return (unsigned)state < BRAIN_STATE_COUNT ? names[state] : 0;
}

void brain_set_state(Brain *brain, BrainState state, uint32_t now_ms)
{
    if ((unsigned)state < BRAIN_STATE_COUNT && brain->state != state) {
        int target = state != BRAIN_DISCONNECTED ? CONNECTION_FULL : 0;
        if (target != brain->connection_target) {
            brain->connection_from = transition_at(brain->connection_from,
                brain->connection_target, now_ms - brain->connection_ms,
                brain->reduced_motion);
            brain->connection_target = target;
            brain->connection_ms = now_ms;
        }
        int activity = active_state(state) ? CONNECTION_FULL : 0;
        if (activity != brain->activity_target) {
            brain->activity_from = activity_at(brain, now_ms);
            brain->activity_target = activity;
            brain->activity_ms = now_ms;
        }
        brain->wave_phase += (now_ms - brain->changed_ms) * wave_speed(brain->state);
        brain->state = state;
        brain->changed_ms = now_ms;
    }
}

void brain_tick(Brain *brain, uint32_t now_ms)
{
    if ((brain->state == BRAIN_SUCCESS || brain->state == BRAIN_ERROR)
        && now_ms - brain->changed_ms >= 2000) {
        brain_set_state(brain, BRAIN_IDLE, now_ms);
    }
}

static unsigned triangle(uint32_t time, unsigned period, unsigned amplitude)
{
    unsigned phase = time % period;
    unsigned half = period / 2;
    return (phase <= half ? phase : period - phase) * amplitude / half;
}

static const uint16_t digits[] = {
    075557, 026227, 071747, 071717, 055711,
    074717, 074757, 071111, 075757, 075717
};

// A three-pixel-wide, five-row glyph, with a blank column between digits.
static bool reading_pixel(int value, int x, int y)
{
    if (x < 0 || x >= 15 || y < 0 || y >= 5) {
        return false;
    }
    if (value < 0) {
        return y == 2 && x < 7 && x % 4 < 3;
    }
    if (x >= 12) {
        return (x == 12 && y == 0) || (x == 14 && y == 4)
            || x == 14 - y / 2;
    }
    unsigned glyph = (unsigned)x / 4;
    unsigned position = (unsigned)x % 4;
    if (position == 3 || (glyph == 0 && value < 100) || (glyph == 1 && value < 10)) {
        return false;
    }
    unsigned digit = glyph == 0 ? (unsigned)value / 100
        : glyph == 1 ? (unsigned)value / 10 % 10 : (unsigned)value % 10;
    return (digits[digit] >> ((4 - y) * 3 + 2 - position)) & 1;
}

static uint16_t shade(uint16_t pixel, unsigned brightness)
{
    unsigned red = (pixel >> 11) * brightness / 100;
    unsigned green = ((pixel >> 5) & 63) * brightness / 100;
    unsigned blue = (pixel & 31) * brightness / 100;
    return (red << 11) | (green << 5) | blue;
}

static uint16_t flash_tint(uint16_t pixel)
{
    unsigned red = ((pixel >> 11) * 3 + 31) / 4;
    unsigned green = (((pixel >> 5) & 63) * 3 + 63) / 4;
    unsigned blue = ((pixel & 31) * 3 + 31) / 4;
    return (red << 11) | (green << 5) | blue;
}

// Ease into each end of a breath without resetting on Codex events.
static int breath_at(uint32_t now)
{
    int phase = (int)(now % 3200) / 16;
    int rise = phase < 100 ? phase : 200 - phase;
    return rise * rise * (300 - 2 * rise) / 10000;
}

static uint16_t sample(const uint8_t *indices, const uint16_t *palette, int x, int y)
{
    if (x < 0 || x >= BRAIN_WIDTH || y < 0 || y >= BRAIN_HEIGHT) {
        return BRAIN_TRANSPARENT;
    }
    unsigned index = indices[y * BRAIN_WIDTH + x];
    return index ? palette[index] : BRAIN_TRANSPARENT;
}

static void draw_bubble(uint16_t *pixels, int y, int x, int center, int radius,
                        unsigned brightness)
{
    int dy = y - center;
    if (dy < -radius || dy > radius) {
        return;
    }
    for (int dx = -radius; dx <= radius; ++dx) {
        int column = x + dx;
        int distance = dx * dx + dy * dy;
        if (column < 0 || column >= BRAIN_WIDTH || distance > radius * radius) {
            continue;
        }
        bool highlight = dx < 0 && dy < 0 && dx + dy <= -radius;
        bool rim = distance >= (radius - 1) * (radius - 1);
        if (highlight || rim) {
            uint16_t color = highlight ? 0xa77b : dx + dy < 0 ? 0x4d74 : 0x2b8c;
            pixels[column] = shade(color, brightness);
        }
    }
}

static uint16_t hud_pixel(int x, int y, int vitality, int mood, uint32_t wave_phase,
                          unsigned activity, bool sleeping, unsigned zzz_shift)
{
    if (x < 114 || x > 155 || y < 4 || y > 49) {
        return BRAIN_TRANSPARENT;
    }
    // Heart and face icons distinguish the two readings at handheld size.
    if (y >= 8 && y <= 14 && x >= 115 && x <= 121) {
        static const uint8_t heart[] = {0x36, 0x7f, 0x7f, 0x7f, 0x3e, 0x1c, 0x08};
        if (heart[y - 8] & (1 << (121 - x))) {
            return 0x7f9b;
        }
    }
    int fx = x - 118;
    int fy = y - 28;
    if ((fx * fx + fy * fy >= 12 && fx * fx + fy * fy <= 19)
        || (fy == -1 && (fx == -1 || fx == 1))
        || (fy == (mood >= 50 ? 2 : 1) && fx > -2 && fx < 2)) {
        return 0x7f9b;
    }
    if (reading_pixel(vitality, x - 131, y - 7)
        || reading_pixel(mood, x - 131, y - 23)) {
        return 0xdfff;
    }
    if (x >= 125 && x < 149 && (y == 16 || y == 32) && x % 4 != 0) {
        int value = y == 16 ? vitality : mood;
        return value >= (x - 124) * 4 ? 0xafe7 : 0x234a;
    }
    if (sleeping && y >= 36 && y <= 49) {
        // The three letters drift as one group, wrapping across the wave band.
        int z = x - 119 - (int)zzz_shift;
        z = (z % 42 + 42) % 42;
        int letter = z / 9;
        int column = z % 9;
        int line = y - (44 - letter * 3);
        if (z >= 0 && letter < 3 && column < 5 && line >= 0 && line < 5
            && (line == 0 || line == 4 || column == 4 - line)) {
            return 0x8ed8;
        }
        return BRAIN_TRANSPARENT;
    }
    if (y >= 36 && y <= 49) {
        // Nonuniform peaks, dips and stretches of baseline.
        static const int trace[] = {
            0, 0, 1, 0, -1, 0, 2, 1, 0, -4, 5, 2, 0, 0, -1, 0,
            0, 2, -1, 1, 0, 0, -2, -3, 1, 2, 1, 0, 0, 0, 1, 0,
            -1, 0, 3, 0, -5, 3, 1, 0, -1, -1, 0, 2, 2, 1, 0, 0,
            0, -1, -2, 0, 1, 0, 0, 4, -2, 1, 0, 0, -1, 0, 1, 0
        };
        unsigned spacing = 58 + activity * 146 / CONNECTION_FULL;
        int amplitude = 2 + (int)(activity * 4 / CONNECTION_FULL);
        unsigned offset = (unsigned)(155 - x) * spacing + wave_phase / 4;
        unsigned from_index = (offset >> 6) % (sizeof trace / sizeof trace[0]);
        unsigned to_index = ((offset + spacing) >> 6) % (sizeof trace / sizeof trace[0]);
        int from = 42 + trace[from_index] * amplitude / 5;
        int to = 42 + trace[to_index] * amplitude / 5;
        if ((y >= from && y <= to) || (y >= to && y <= from)) {
            return activity > CONNECTION_FULL / 2 ? 0x9fec : 0x5e18;
        }
    }
    return BRAIN_TRANSPARENT;
}

// The confirmed sheet already carries pose, glow, withered and sleep looks.
// Every frame ships as a clean base plus its detachable lead layer.
enum { FR_IDLE0, FR_IDLE1, FR_IDLE2, FR_IDLE3, FR_THINK0, FR_THINK1,
       FR_WITHERED, FR_SLEEP, FRAME_ID_COUNT };

static const uint8_t *const frames[] = {
    frame_idle_0_clean_pixels, frame_idle_1_clean_pixels, frame_idle_2_clean_pixels,
    frame_idle_3_clean_pixels, frame_thinking_0_clean_pixels, frame_thinking_1_clean_pixels,
    frame_withered_clean_pixels, frame_sleep_clean_pixels
};

static const uint8_t *const cables[] = {
    frame_idle_0_cable_pixels, frame_idle_1_cable_pixels, frame_idle_2_cable_pixels,
    frame_idle_3_cable_pixels, frame_thinking_0_cable_pixels, frame_thinking_1_cable_pixels,
    frame_withered_cable_pixels, frame_sleep_cable_pixels
};

static int frame_for(const Brain *brain, uint32_t now)
{
    if (brain->state == BRAIN_DISCONNECTED) {
        return FR_SLEEP;
    }
    if (brain->sleeping) {
        return FR_WITHERED;
    }
    if (brain->reduced_motion) {
        return active_state(brain->state) ? FR_THINK0 : FR_IDLE0;
    }
    if (active_state(brain->state)) {
        return FR_THINK0 + (int)(now / 380 % 2);
    }
    return (int)(now / 450 % 4);
}

void brain_scanline(const Brain *brain, uint32_t now_ms, unsigned row,
                    uint16_t pixels[BRAIN_WIDTH])
{
    int y = (int)row;
    uint32_t animation = brain->reduced_motion ? 0 : now_ms;
    uint32_t age = now_ms - brain->connection_ms;
    int extension = transition_at(brain->connection_from, brain->connection_target,
                                  age, brain->reduced_motion);
    bool attached = extension == CONNECTION_FULL;
    unsigned activity = brain->sleeping ? 0 : (unsigned)activity_at(brain, now_ms);
    uint32_t wave_phase = brain->reduced_motion ? 0
        : brain->wave_phase + (now_ms - brain->changed_ms) * wave_speed(brain->state);
    bool click = attached && !brain->sleeping && !brain->reduced_motion && age >= CONNECTION_MS
        && age < CONNECTION_MS + 180;
    unsigned phase = brain_day_phase(brain->hour);
    unsigned brightness = phase == 0 ? 89 : phase == 1 ? 100 : 66;
    int vitality = brain->vitality > 100 ? 100 : brain->vitality;
    int mood = brain->mood > 100 ? 100 : brain->mood;
    unsigned zzz_shift = animation / 160 % 42;
    // The whole scene floats on the breath; folds swell on inhale, deepen on exhale.
    unsigned rise = brain->reduced_motion ? 1000
        : (unsigned)breath_at(animation) * 1000 / 84;
    int scale = 970 + (int)(rise * 30 / 1000);
    int bob = brain->reduced_motion ? 0 : (int)(rise * 6 / 1000) - 3;
    int sway = brain->reduced_motion ? 0 : (int)triangle(animation, 3400, 2) - 1;
    // Leads pull out upward as the link drops and reseat as it returns.
    int shift = (CONNECTION_FULL - extension) * DETACH_SHIFT / CONNECTION_FULL;
    int frame = frame_for(brain, animation);
    const uint8_t *art = frames[frame];
    const uint8_t *leads = cables[frame];

    for (int x = 0; x < BRAIN_WIDTH; ++x) {
        pixels[x] = BRAIN_TRANSPARENT;
    }

    for (int x = 0; x < BRAIN_WIDTH; ++x) {
        int dx = x - BRAIN_CX;
        int dy = y - BRAIN_CY;
        long inside = (long)dx * dx * BRAIN_RY * BRAIN_RY
            + (long)dy * dy * BRAIN_RX * BRAIN_RX;
        long span = (long)BRAIN_RX * BRAIN_RX * BRAIN_RY * BRAIN_RY;
        int depth = inside >= span ? 0
            : inside * 5 <= span * 4 ? 1000
            : (int)((span - inside) * 5000 / span);
        int sx = x, sy = y + bob;
        if (depth) {
            sx = x - depth * dx * (1000 - scale) / 1000000;
            sy -= depth * dy * (1000 - scale) / 1000000;
        }
        sx = sx < 0 ? 0 : sx > BRAIN_WIDTH - 1 ? BRAIN_WIDTH - 1 : sx;
        sy = sy < 0 ? 0 : sy > BRAIN_HEIGHT - 1 ? BRAIN_HEIGHT - 1 : sy;
        uint16_t pixel = sample(art, frames_palette, sx, sy);
        unsigned lum = ((pixel >> 11) * 30 + ((pixel >> 5) & 63) * 75
            + (pixel & 31) * 20) / 125;
        if (depth && lum < 15) {
            unsigned fold = 16 - rise * 16 / 1000;   // exhale deepens the creases
            pixel = shade(pixel, 100 - fold * depth / 1000);
        }
        if (click && age < CONNECTION_MS + 75) {
            pixel = flash_tint(pixel);
        }
        if (shift || sway || bob) {
            uint16_t cable = sample(leads, frames_palette, x + sway,
                                    y + bob + shift);
            if (cable != BRAIN_TRANSPARENT) {
                pixel = cable;
            }
        }
        pixels[x] = pixel;
        uint16_t hud = hud_pixel(x, y, vitality, mood, wave_phase, activity,
                                 brain->sleeping, zzz_shift);
        if (hud != BRAIN_TRANSPARENT) {
            pixels[x] = hud;
        }
        if (pixels[x] != BRAIN_TRANSPARENT) {
            pixels[x] = shade(pixels[x], brightness);
        }
    }
    // Ambient nutrient bubbles rise in front of the scene.
    for (int i = 0; i < 3; ++i) {
        uint32_t cycle = (animation + 1200 + (unsigned)i * 1327) % (4530 + i * 370);
        int bubble_y = 124 - (int)(cycle / (39 + i * 4));
        int drift = (breath_at(animation + 850 + (unsigned)i * 630) - 50) / 9;
        if (bubble_y > 27) {
            unsigned opacity = bubble_y < 46 ? (unsigned)(bubble_y - 27) * 4 : 83;
            draw_bubble(pixels, y, 40 + i * 26 + drift, bubble_y, 2 + i % 2,
                        brightness * opacity / 100);
        }
    }
    // Feeding sends a cluster of bubbles up across the whole scene.
    uint32_t fed_ago = now_ms - brain->fed_ms;
    if (!brain->reduced_motion && brain->feed_count && fed_ago < 2050) {
        for (int i = 0; i < 24; ++i) {
            int travel = (int)fed_ago - i * 23;
            if (travel < 0) {
                break;
            }
            int drift = (breath_at((unsigned)travel * 2 + i * 431) - 50) / 8;
            int bubble_x = 16 + (i * 37 % 82) + drift;
            int bubble_y = 124 - travel / (10 + i % 7);
            unsigned opacity = travel > 1250 ? (unsigned)(2050 - travel) / 8 : 100;
            if (bubble_y >= 8) {
                draw_bubble(pixels, y, bubble_x, bubble_y, 2 + i % 3,
                            brightness * opacity / 100);
            }
        }
    }
}

BrainAction brain_button(BrainButton *button, BrainButtonEvent event, uint32_t now_ms)
{
    const uint32_t double_ms = 320;
    const uint32_t long_ms = 480;
    if (event == BRAIN_BUTTON_CANCEL) {
        button->pressed = 0;
        button->pending = 0;
        return BRAIN_NO_ACTION;
    }
    if (event == BRAIN_BUTTON_DOWN && !button->pressed) {
        button->pressed = 1;
        button->pressed_ms = now_ms;
    }
    if (event == BRAIN_BUTTON_UP && button->pressed) {
        button->pressed = 0;
        if (now_ms - button->pressed_ms < long_ms) {
            if (button->pending && button->pressed_ms - button->released_ms <= double_ms) {
                button->pending = 0;
                return BRAIN_OPEN_CODEX;
            }
            button->pending = 1;
            button->released_ms = now_ms;
        }
    }
    if (button->pending && now_ms - button->released_ms > double_ms
        && (!button->pressed || button->pressed_ms - button->released_ms > double_ms
            || now_ms - button->pressed_ms >= long_ms)) {
        button->pending = 0;
        return BRAIN_FEED;
    }
    return BRAIN_NO_ACTION;
}

void brain_feed(Brain *brain, uint32_t now_ms)
{
    if (brain->feed_count < UINT32_MAX) {
        brain->feed_count++;
    }
    brain->fed_ms = now_ms;
}

unsigned brain_day_phase(unsigned hour)
{
    if (hour >= 6 && hour < 10) {
        return 0;
    }
    if (hour >= 10 && hour < 20) {
        return 1;
    }
    return 2;
}
