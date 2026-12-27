#ifndef BRAIN_H
#define BRAIN_H

#include <stdint.h>

#define BRAIN_WIDTH 160
#define BRAIN_HEIGHT 128
#define BRAIN_SQUARE_SIZE 120 /* Logical pixels, doubled on the 240px panel. */
#define BRAIN_TRANSPARENT 0xf81f /* Reserved RGB565 color key. */

typedef enum {
    BRAIN_IDLE, BRAIN_THINKING, BRAIN_RUNNING, BRAIN_WAITING,
    BRAIN_APPROVAL, BRAIN_SUCCESS, BRAIN_ERROR, BRAIN_DISCONNECTED,
    BRAIN_STATE_COUNT
} BrainState;

typedef struct {
    BrainState state;
    uint32_t changed_ms;
    int8_t vitality;
    int8_t mood;
    uint32_t fed_ms;
    uint32_t feed_count;
    uint8_t hour;
    uint8_t reduced_motion;
    uint16_t connection_from;
    uint16_t connection_target;
    uint32_t connection_ms;
    uint32_t wave_phase;
    uint32_t activity_ms;
    uint16_t activity_from;
    uint16_t activity_target;
    uint8_t sleeping;
    uint8_t quota_opacity;
} Brain;

const char *brain_state_name(BrainState state);
void brain_set_state(Brain *brain, BrainState state, uint32_t now_ms);
void brain_tick(Brain *brain, uint32_t now_ms);
void brain_scanline(const Brain *brain, uint32_t now_ms, unsigned y,
                    uint16_t pixels[BRAIN_WIDTH]);

void brain_square_scanline(const Brain *brain, uint32_t now_ms, unsigned y,
                           uint16_t pixels[BRAIN_SQUARE_SIZE]);

typedef enum { BRAIN_NO_ACTION, BRAIN_FEED, BRAIN_OPEN_CODEX } BrainAction;
typedef enum { BRAIN_BUTTON_TICK, BRAIN_BUTTON_DOWN, BRAIN_BUTTON_UP, BRAIN_BUTTON_CANCEL } BrainButtonEvent;

typedef struct {
    uint32_t pressed_ms;
    uint32_t released_ms;
    uint8_t pressed;
    uint8_t pending;
} BrainButton;

BrainAction brain_button(BrainButton *button, BrainButtonEvent event, uint32_t now_ms);
void brain_feed(Brain *brain, uint32_t now_ms);
unsigned brain_day_phase(unsigned hour);

#endif
