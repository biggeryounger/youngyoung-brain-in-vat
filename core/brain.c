#include "brain.h"

#include <stdbool.h>

#include "brain_frames.h"

static const char *const names[] = {
    "idle", "thinking", "running", "waiting",
    "approval", "success", "error", "disconnected"
};

enum { CONNECTION_FULL = 1000, CONNECTION_MS = 680, BRAIN_CENTER_X = 70 };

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

static int connection_at(const Brain *brain, uint32_t now)
{
    return transition_at(brain->connection_from, brain->connection_target,
                         now - brain->connection_ms, brain->reduced_motion);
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
            brain->connection_from = connection_at(brain, now_ms);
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

static bool ellipse(int x, int y, int rx, int ry)
{
    return x * x * ry * ry + y * y * rx * rx <= rx * rx * ry * ry;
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

static int cable_center(int start, int tip, int depth, int length, int bend, int sway)
{
    int t = depth * 128 / length;
    int inverse = 128 - t;
    int upper = start + bend + sway;
    int lower = tip - bend / 2 + sway / 2;
    // Fixed endpoints with two interior control points for slack and gentle sway.
    return (inverse * inverse * (inverse * start + 3 * t * upper)
            + t * t * (3 * inverse * lower + t * tip)) / (128 * 128 * 128);
}

enum { SIGNAL_PERIOD = 1700, INPUT_END = 560, OUTPUT_START = 1060 };

typedef struct {
    int tip_x;
    int tip_y;
    int center;
    uint16_t signal;
    int bend_direction;
} LeadRow;

static LeadRow lead_row(int y, int tip_x, int tip_y, int start_x, int bend,
                        uint16_t light, bool output, bool active, unsigned signal_time,
                        uint32_t now, bool reduced)
{
    LeadRow row = {tip_x, tip_y, -10, 0, output ? -1 : 1};
    if (tip_y <= 0 || y > tip_y) {
        return row;
    }
    int side = output ? -1 : 1;
    int sway = reduced ? 0 : side * (breath_at(now + (output ? 950 : 0)) - 50) / 9;
    row.center = cable_center(start_x, tip_x, y, tip_y, bend, sway);
    int arrival = output
        ? OUTPUT_START + (tip_y - y) * (SIGNAL_PERIOD - OUTPUT_START) / tip_y
        : y * INPUT_END / tip_y;
    unsigned tail = (signal_time + SIGNAL_PERIOD - (unsigned)arrival) % SIGNAL_PERIOD;
    if (active && (reduced || tail < 145)) {
        row.signal = reduced ? shade(light, 60) : light;
    }
    return row;
}

static uint16_t lead_pixel(int x, int y, LeadRow row)
{
    int dy = y - row.tip_y;
    if (row.tip_y < 0 || dy > 4) {
        return BRAIN_TRANSPARENT;
    }
    // The short, angled plug narrows as it enters the groove.
    int plug_x = x - row.tip_x - row.bend_direction * (dy + 4) / 3;
    if (dy >= -5 && ellipse(plug_x, dy, 4, 5)) {
        if (dy >= 2 || plug_x == 3) {
            return 0x1106;
        }
        if (dy == -1 || dy == 1) {
            return 0x21a9;
        }
        if (plug_x <= 0 && plug_x >= -2) {
            return row.signal ? row.signal : 0x536d;
        }
        return 0x2949;
    }
    int dx = x - row.center;
    if (dx < -2 || dx > 2) {
        return BRAIN_TRANSPARENT;
    }
    if (row.signal && dx == 0) {
        return row.signal;
    }
    if (dx == -2 || dx == 2) {
        return 0x1126;
    }
    return dx == -1 ? 0x52ed : dx == 0 ? 0x3aaa : 0x21c8;
}

static uint16_t hud_pixel(int x, int y, int vitality, int mood, uint32_t wave_phase,
                          unsigned activity, bool sleeping)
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
        int z = x - 119;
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

void brain_scanline(const Brain *brain, uint32_t now_ms, unsigned row,
                    uint16_t pixels[BRAIN_WIDTH])
{
    int y = (int)row;
    uint32_t animation = brain->reduced_motion ? 0 : now_ms;
    uint32_t age = now_ms - brain->connection_ms;
    int extension = connection_at(brain, now_ms);
    bool attached = extension == CONNECTION_FULL;
    unsigned activity = brain->sleeping ? 0 : (unsigned)activity_at(brain, now_ms);
    uint32_t wave_phase = brain->reduced_motion ? 0
        : brain->wave_phase + (now_ms - brain->changed_ms) * wave_speed(brain->state);
    bool click = attached && !brain->sleeping && !brain->reduced_motion && age >= CONNECTION_MS
        && age < CONNECTION_MS + 180;
    int breath = breath_at(brain->sleeping ? animation / 2 : animation);
    int scale = brain->sleeping ? 112 + breath / 50 : 155 + breath / 20;
    if (click) {
        int recoil = 180 - (int)(age - CONNECTION_MS);
        scale -= recoil * 7 / 180;
    }
    int float_y = 80 - breath / 33;
    int source_y = 84 + (y - float_y) * 100 / scale;
    if (y < 49) {
        // The top of the permanent lead stays fixed as its lower end follows the brain.
        int seam = 84 + (49 - float_y) * 100 / scale;
        source_y = y * seam / 49;
    }
    int left_tip = -5 + (float_y + scale * 7 / 100 + 5) * extension / CONNECTION_FULL;
    int right_tip = -5 + (float_y - scale * 4 / 100 + 5) * extension / CONNECTION_FULL;
    int left_x = 17 + (BRAIN_CENTER_X - scale * 23 / 100 - 17) * extension / CONNECTION_FULL;
    int right_x = 91 + (BRAIN_CENTER_X + scale * 20 / 100 - 91) * extension / CONNECTION_FULL;
    bool signaling = attached && activity > 300;
    uint32_t signal_age = now_ms - brain->activity_ms;
    uint32_t attached_age = age >= CONNECTION_MS ? age - CONNECTION_MS : 0;
    if (signal_age > attached_age) {
        signal_age = attached_age;
    }
    unsigned signal_time = signal_age % SIGNAL_PERIOD;
    LeadRow input = lead_row(y, left_x, left_tip, 17, -22, 0x6fff,
                             false, signaling, signal_time, animation, brain->reduced_motion);
    LeadRow output = lead_row(y, right_x, right_tip, 91, -21, 0xf96c,
                              true, signaling, signal_time, animation, brain->reduced_motion);
    unsigned phase = brain_day_phase(brain->hour);
    unsigned brightness = phase == 0 ? 89 : phase == 1 ? 100 : 66;
    int vitality = brain->vitality > 100 ? 100 : brain->vitality;
    int mood = brain->mood > 100 ? 100 : brain->mood;

    for (int x = 0; x < BRAIN_WIDTH; ++x) {
        pixels[x] = BRAIN_TRANSPARENT;
    }
    static const int bubble_origins[] = {15, 33, 95, 59, 81, 104};
    for (int i = 0; i < 6; ++i) {
        unsigned cycle = (animation + (unsigned)i * 851) % (4900 + i * 267);
        int travel = (int)(cycle / (49 - 3 * i));
        int drift = (breath_at(animation + (unsigned)i * 647) - 50) / (11 + i);
        int bubble_y = 124 - travel;
        if (bubble_y > 18) {
            unsigned opacity = bubble_y < 36 ? (unsigned)(bubble_y - 18) * 4 : 78;
            int radius = 2 + i % 3;
            draw_bubble(pixels, y, bubble_origins[i] + drift, bubble_y, radius, opacity);
        }
    }

    for (int x = 0; x < BRAIN_WIDTH; ++x) {
        int source_x = 80 + (x - BRAIN_CENTER_X) * 100 / scale;
        uint16_t body = sample(body_pixels, body_palette, source_x, source_y);
        if (body != BRAIN_TRANSPARENT) {
            if (source_y >= 61 && (body >> 11) > 10) {
                // Dark folds deepen on exhale while the surrounding tissue expands.
                unsigned fold = ((body >> 5) & 63) < 29 ? 82 + breath / 6 : 95 + breath / 20;
                body = shade(body, fold);
            }
            if (signaling && source_y >= 64) {
                uint16_t signal = sample(thinking_pixels, thinking_palette, source_x, source_y);
                unsigned red = signal >> 11;
                unsigned green = (signal >> 5) & 63;
                unsigned blue = signal & 31;
                bool glow = (red < 15 && green > 40 && blue > 19)
                    || (red > 25 && green > 44 && blue < 14);
                if (glow) {
                    int along = source_x - 42;
                    if (along < 0) along = 0;
                    if (along > 76) along = 76;
                    unsigned arrival = INPUT_END + (unsigned)along * (OUTPUT_START - INPUT_END) / 76;
                    unsigned tail = (signal_time + SIGNAL_PERIOD - arrival) % SIGNAL_PERIOD;
                    body = brain->reduced_motion || tail < 165 ? signal : shade(signal, 34);
                }
            }
            if (click && age < CONNECTION_MS + 75) {
                body = flash_tint(body);
            }
            pixels[x] = brain->sleeping ? shade(body, 55) : body;
        }
        if (extension) {
            uint16_t lead = lead_pixel(x, y, input);
            if (lead == BRAIN_TRANSPARENT) {
                lead = lead_pixel(x, y, output);
            }
            if (lead != BRAIN_TRANSPARENT) {
                pixels[x] = lead;
            }
        }
        // Extend the permanent lead inward from the collar into the central fold.
        int socket_y = source_y - 60;
        int socket_x = source_x - (81 - socket_y / 2);
        if (socket_y >= 0 && socket_y <= 12 && body != BRAIN_TRANSPARENT
            && socket_x >= -3 && socket_x <= 3) {
            uint16_t metal = socket_x == -3 || socket_x == 3 || socket_y >= 11
                ? 0x1106 : socket_y == 4 || socket_y == 7 ? 0x2949 : 0x4b4c;
            pixels[x] = brain->sleeping ? shade(metal, 65) : metal;
        }
        uint16_t hud = hud_pixel(x, y, vitality, mood, wave_phase, activity, brain->sleeping);
        if (hud != BRAIN_TRANSPARENT) {
            pixels[x] = hud;
        }
        if (pixels[x] != BRAIN_TRANSPARENT) {
            pixels[x] = shade(pixels[x], brightness);
        }
    }
    // Near bubbles cross in front of the brain; the earlier pass remains behind it.
    for (int i = 0; i < 3; ++i) {
        unsigned cycle = (animation + 1200 + (unsigned)i * 1327) % (4530 + i * 370);
        int bubble_y = 124 - (int)(cycle / (39 + i * 4));
        int drift = (breath_at(animation + 850 + (unsigned)i * 630) - 50) / 9;
        if (bubble_y > 27) {
            unsigned opacity = bubble_y < 46 ? (unsigned)(bubble_y - 27) * 4 : 83;
            draw_bubble(pixels, y, 40 + i * 26 + drift, bubble_y, 2 + i % 2,
                        brightness * opacity / 100);
        }
    }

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
