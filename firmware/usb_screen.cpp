#include <Arduino.h>

extern "C" {
#include "../core/brain.h"
}

static Brain brain{};
static uint8_t frame[BRAIN_SQUARE_SIZE * BRAIN_SQUARE_SIZE * 2];

void setup() {
    Serial.begin(115200);
    brain.state = BRAIN_DISCONNECTED;
    brain.vitality = 82;
    brain.mood = 64;
    brain.hour = 13;
}

void loop() {
    if (!Serial.available()) {
        delay(1);
        return;
    }
    const int request = Serial.read();
    if (request < '0' || request >= '0' + BRAIN_STATE_COUNT) {
        return;
    }

    uint8_t readings[3];
    if (Serial.readBytes(readings, sizeof(readings)) != sizeof(readings)
        || (readings[0] & 127) > 101 || readings[1] > 101) return;
    // The high bit carries the simulated button's single-click event.
    if (readings[0] & 128) brain_feed(&brain, millis());
    brain.vitality = (readings[0] & 127) - 1;
    brain.mood = readings[1] - 1;
    brain.sleeping = brain.vitality == 0 || brain.mood == 0;
    brain.quota_opacity = readings[2];
    const auto now = millis();
    const auto state = static_cast<BrainState>(request - '0');
    if (state != brain.state) {
        brain_set_state(&brain, state, now);
    }

    uint16_t row[BRAIN_SQUARE_SIZE];
    for (unsigned y = 0; y < BRAIN_SQUARE_SIZE; ++y) {
        brain_square_scanline(&brain, now, y, row);
        for (unsigned x = 0; x < BRAIN_SQUARE_SIZE; ++x) {
            const unsigned offset = (y * BRAIN_SQUARE_SIZE + x) * 2;
            frame[offset] = row[x] & 0xff;
            frame[offset + 1] = row[x] >> 8;
        }
    }
    // A reply carries the requested state and a fixed-size, little-endian frame.
    const uint8_t header[] = {'V', 'A', 'T', '4', static_cast<uint8_t>(request)};
    Serial.write(header, sizeof(header));
    Serial.write(frame, sizeof(frame));
}
