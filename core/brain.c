#include "brain.h"

#include <stdbool.h>

#include "brain_sprite.h"

static const char *const names[] = {
    "idle", "thinking", "running", "waiting",
    "approval", "success", "error", "disconnected"
};

static const uint16_t colors[] = {
    0x8e36, 0xa4ff, 0x46fe, 0xf68e,
    0xfd4d, 0x87b3, 0xfbd0, 0x7410
};

const char *brain_state_name(BrainState state)
{
    return (unsigned)state < BRAIN_STATE_COUNT ? names[state] : 0;
}

void brain_set_state(Brain *brain, BrainState state, uint32_t now_ms)
{
    if ((unsigned)state < BRAIN_STATE_COUNT && brain->state != state) {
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

static bool ellipse(int x, int y, int rx, int ry)
{
    return x * x * ry * ry + y * y * rx * rx <= rx * rx * ry * ry;
}

void brain_scanline(const Brain *brain, uint32_t now_ms, unsigned y,
                    uint16_t pixels[BRAIN_WIDTH])
{
    uint32_t elapsed = now_ms - brain->changed_ms;
    unsigned period = brain->state == BRAIN_RUNNING ? 1500 : 4800;
    int vitality = brain->vitality < 0 ? 60 : brain->vitality;
    unsigned phase = brain_day_phase(brain->hour);
    int mood = brain->mood < 0 ? 60 : brain->mood;
    period += (100 - vitality) * 25 + (phase == 2 ? 1700 : 0);
    int center_y = 68 + (100 - mood) / 14
                   - (int)triangle(elapsed, period, 3 + vitality / 20);
    uint16_t color = colors[brain->state];
    unsigned pulse = 0;
    switch (brain->state) {
    case BRAIN_THINKING:
        pulse = triangle(elapsed, 1800, 4);
        break;
    case BRAIN_WAITING:
        pulse = triangle(elapsed, 3000, 8);
        break;
    case BRAIN_SUCCESS:
        pulse = elapsed < 900 ? elapsed / 72 + 1 : 0;
        break;
    case BRAIN_ERROR:
        pulse = elapsed < 700 ? triangle(elapsed, 350, 6) : 0;
        break;
    default:
        break;
    }

    int sprite_y = (int)y - center_y + SPRITE_HEIGHT / 2;
    for (unsigned x = 0; x < BRAIN_WIDTH; ++x) {
        int dx = (int)x - 80;
        int dy = (int)y - center_y;
        int distance = dx < 0 ? -dx : dx;
        int sprite_x = dx + SPRITE_WIDTH / 2;
        bool top = ellipse(dx, (int)y - 22, 59, 12);
        bool bottom = ellipse(dx, (int)y - 104, 59, 12);
        bool glass = (distance <= 58 && y >= 22 && y <= 104) || top || bottom;
        uint16_t pixel = 0x0862;
        if (glass) {
            pixel = y > 79 ? 0x1aa9 : 0x1165;
            if (distance < 42 && y < 100) {
                pixel = y > 79 ? 0x22eb : 0x19a7;
            }
            if (distance == 58 || (top && !ellipse(dx, (int)y - 22, 56, 10))
                || (bottom && !ellipse(dx, (int)y - 104, 56, 10))) {
                pixel = brain->state == BRAIN_APPROVAL ? color : 0x4b6d;
            }
            if ((dx == -52 || dx == -51 || dx == 49) && y > 30 && y < 95) {
                pixel = dx == -52 ? 0x4470 : 0x2b4c;
            }
            unsigned bubble = 96 - (elapsed / 85 + x * 7) % 60;
            if ((dx == -46 || dx == 46 || dx == 37) && y == bubble) {
                pixel = 0x4c51;
            }
        }
        if (pulse && (brain->state == BRAIN_WAITING || brain->state == BRAIN_SUCCESS)) {
            int rx = 40 + (int)pulse;
            int ry = 27 + (int)pulse;
            if (ellipse(dx, dy, rx, ry) && !ellipse(dx, dy, rx - 2, ry - 2)) {
                pixel = color;
            }
        }
        uint32_t fed_ago = now_ms - brain->fed_ms;
        if (brain->feed_count && fed_ago < 850) {
            int mote_y = 101 - (int)(fed_ago / 18);
            if (ellipse(dx + 5, (int)y - mote_y, 3, 3)) {
                pixel = 0xff11;
            }
        }
        if ((unsigned)sprite_x < SPRITE_WIDTH && (unsigned)sprite_y < SPRITE_HEIGHT) {
            uint8_t index = sprite_indices[sprite_y][sprite_x];
            if (index) {
                pixel = sprite_palette[index];
                unsigned brightness = 60 + (unsigned)mood * 40 / 100;
                unsigned red = (pixel >> 11) * brightness / 100;
                unsigned green = ((pixel >> 5) & 63) * brightness / 100;
                unsigned blue = (pixel & 31) * brightness / 100;
                pixel = (red << 11) | (green << 5) | blue;
                bool edge = sprite_x == 0 || !sprite_indices[sprite_y][sprite_x - 1];
                bool neural = (brain->state == BRAIN_THINKING || brain->state == BRAIN_RUNNING)
                    && (unsigned)(sprite_x + sprite_y * 3) % 17 == elapsed / 110 % 17
                    && ((sprite_palette[index] >> 5) & 63) < 14 + vitality / 6;
                if (neural || (edge && brain->state == BRAIN_ERROR && pulse > 2)) {
                    pixel = color;
                }
            }
        }
        if (phase != 1) {
            unsigned brightness = phase == 0 ? 89 : 66;
            unsigned red = (pixel >> 11) * brightness / 100;
            unsigned green = ((pixel >> 5) & 63) * brightness / 100;
            unsigned blue = pixel & 31;
            pixel = (red << 11) | (green << 5) | blue;
        }
        pixels[x] = pixel;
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
