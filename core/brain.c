#include "brain.h"

#include <stdbool.h>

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
    int center_y = 68 - (int)triangle(elapsed, period, 7);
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

    for (unsigned x = 0; x < BRAIN_WIDTH; ++x) {
        int dx = (int)x - 80;
        int dy = (int)y - center_y;
        int lobe_x = (dx < 0 ? -dx : dx) - 18;
        uint16_t pixel = 0x0862;
        if (ellipse(dx, (int)y - 64, 68, 58)) {
            pixel = y > 87 ? 0x1aeb : 0x11c8;
            if (!ellipse(dx, (int)y - 64, 66, 56)) {
                pixel = 0x4b0d;
            }
        }
        int radius = 24 + (int)pulse;
        if (pulse && ellipse(dx, dy, radius + 18, radius)
            && !ellipse(dx, dy, radius + 16, radius - 2)) {
            pixel = color;
        }
        if (ellipse(lobe_x, dy, 20, 21)) {
            bool outline = !ellipse(lobe_x, dy, 18, 19);
            bool fold = (lobe_x * lobe_x + (dy + 4) * (dy + 4)) % 106 < 13;
            pixel = outline || fold ? color : 0x21cb;
        }
        pixels[x] = pixel;
    }
}
