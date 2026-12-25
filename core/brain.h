#ifndef BRAIN_H
#define BRAIN_H

#include <stdint.h>

#define BRAIN_WIDTH 160
#define BRAIN_HEIGHT 128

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
} Brain;

const char *brain_state_name(BrainState state);
void brain_set_state(Brain *brain, BrainState state, uint32_t now_ms);
void brain_tick(Brain *brain, uint32_t now_ms);
void brain_scanline(const Brain *brain, uint32_t now_ms, unsigned y,
                    uint16_t pixels[BRAIN_WIDTH]);

#endif
