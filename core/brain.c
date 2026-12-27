#include "brain.h"

#include <stdbool.h>

#include "vat_data.h"

static const char *const names[] = {
    "idle", "thinking", "running", "waiting",
    "approval", "success", "error", "disconnected"
};

enum { CONNECTION_FULL = 1000, CONNECTION_MS = 680 };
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

static void blit(uint8_t *line, int y, const uint16_t *sprite, int top)
{
    if (y < top || y >= top + 64) return;
    const uint8_t *src = vat_rows[sprite[y - top]];
    for (int i = 0; i < 64; ++i) {
        if (src[i]) line[i] = src[i];
    }
}

static void bubble(uint8_t *line, int y, unsigned phase, int index)
{
    const int8_t *p = bubble_paths[phase][index];
    int row = y;
    int dy = row - p[4];
    if (row < 0 || row >= 64 || dy < 0 || dy >= p[2]) return;
    const uint8_t *src = vat_rows[vat_bubbles[0][p[1] + dy]];
    for (int i = 0; i < p[2]; ++i) {
        if (src[p[0]+i]) line[p[3] + i] = src[p[0]+i];
    }
}

static void meter(uint8_t *line, int y, int value, const uint16_t *icon)
{
    if (y < 0 || y >= 12) return;
    if (value > 100) value = 100;
    for (int x = 0; x < 12; ++x) {
        line[101+x] = vat_rows[icon[(y*64+32)/12]][(x*64+32)/12];
    }
    for (int x = 0; x < 15; ++x) {
        if (reading_pixel(value, x, y-3)) line[143+x] = 13;
    }
    if (y < 3 || y > 8) return;
    for (int x = 0; x < 26; ++x) {
        bool border = x == 0 || x == 25 || y == 3 || y == 8;
        bool fill = y >= 5 && y <= 6 && x >= 2 && x < 2 + (22*value+50)/100;
        line[114+x] = border || fill ? 13 : 1;
    }
}

static void status_line(uint8_t *line, int y, const Brain *brain, uint32_t t)
{
    meter(line, y-4, brain->vitality, vat_energy[0]);
    meter(line, y-17, brain->mood, vat_mood[0]);
    if (y < 31 || y >= 59) return;
    if (brain->state == BRAIN_DISCONNECTED) {
        if (y == 44 || y == 45) {
            for (int x = 106; x < 154; ++x) line[x] = 13;
        }
        return;
    }
    static const unsigned periods[] = {340,125,80,220,150,210,150,340};
    bool waiting = brain->state == BRAIN_WAITING || brain->state == BRAIN_APPROVAL;
    unsigned period = brain->sleeping ? 250 : periods[brain->state];
    const uint16_t (*frames)[64] = brain->sleeping ? vat_zzz : waiting ? vat_question : vat_eeg;
    const uint8_t *src = vat_rows[frames[t / period % 8][y - 31 + 18]];
    for (int x = 0; x < 56; ++x) line[102+x] = src[x*64/56];
}

void brain_scanline(const Brain *brain, uint32_t now, unsigned row,
                    uint16_t pixels[BRAIN_WIDTH])
{
    uint8_t line[BRAIN_WIDTH] = {0};
    // Fit the 64px art into the left 104px with nearest-neighbour sampling.
    uint8_t scene[64] = {0};
    int y = row < 12 ? -1 : ((int)row - 12) * 64 / 104;
    bool still = brain->reduced_motion;
    uint32_t t = still ? 0 : now - brain->changed_ms;
    if (!still) {
        bool idle = brain->state == BRAIN_IDLE && !brain->sleeping;
        unsigned period = idle ? 4000 : 2720;
        bubble(scene, y, now % period * 128 / period, 0);
        if (idle) bubble(scene, y, (now % 4660 * 128 / 4660 + 64) % 128, 1);
    }
    int extension = transition_at(brain->connection_from, brain->connection_target,
                                  now - brain->connection_ms, still);
    unsigned step = (extension * 7 + 500) / CONNECTION_FULL;
    bool offline = brain->state == BRAIN_DISCONNECTED;
    if (step != (offline ? 0u : 7u)) {
        blit(scene, y, vat_body[0], 0);
        blit(scene, y, vat_connect[step], 0);
    } else {
        unsigned frame = t / 260 % 8;
        const uint16_t (*body)[64] = offline ? vat_sleep : brain->sleeping ? vat_withered : vat_idle;
        blit(scene, y, body[frame], 0);
        if (active_state(brain->state) && !brain->sleeping) {
            static const int offsets[] = {0,-1,-2,-1,0,1,2,1};
            unsigned speed = brain->state == BRAIN_THINKING ? 160 : 90;
            blit(scene, y, vat_signal[still ? 4 : t / speed % 8], offsets[frame]);
        }
    }
    uint32_t age = now - brain->fed_ms;
    if (!still && brain->feed_count && age < 1120) {
        for (int i = 2; i < 7; ++i) bubble(scene, y, age * 128 / 1120, i);
    }
    if (y >= 0 && y < 64) {
        for (int x = 0; x < 104; ++x) line[x] = scene[x*64/104];
    }
    status_line(line, (int)row, brain, t);
    unsigned phase = brain_day_phase(brain->hour);
    unsigned brightness = phase == 0 ? 89 : phase == 1 ? 100 : 66;
    for (int x = 0; x < BRAIN_WIDTH; ++x) {
        pixels[x] = line[x] ? shade(vat_palette[line[x]], brightness) : BRAIN_TRANSPARENT;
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
