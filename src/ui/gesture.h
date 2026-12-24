#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum Gesture {
    GESTURE_NONE,
    GESTURE_TAP,
    GESTURE_DOUBLE,
    GESTURE_TRIPLE,
    GESTURE_QUAD,
    GESTURE_HOLD
} Gesture;

enum {
    GESTURE_DEBOUNCE_MS = 12,
    GESTURE_DOUBLE_MS = 280,
    GESTURE_HOLD_MS = 600,
    REPEAT_DELAY_MS = 400,
    REPEAT_INTERVAL_MS = 120
};

typedef struct Debounce {
    bool stable;
    bool candidate;
    uint32_t changed_at;
} Debounce;

typedef struct ButtonGesture {
    Debounce debounce;
    bool down;
    bool reported;
    uint8_t presses;
    uint32_t pressed_at;
    uint32_t released_at;
} ButtonGesture;

typedef struct RepeatButton {
    Debounce debounce;
    bool down;
    bool held;
    uint32_t next_at;
} RepeatButton;

typedef enum VolumeKey {
    VOLUME_KEY_NONE,
    VOLUME_KEY_STEP,
    VOLUME_KEY_HOLD
} VolumeKey;

Gesture button_gesture_update(ButtonGesture *button, bool raw_down, uint32_t now_ms, int most);
int repeat_button_update(RepeatButton *button, bool raw_down, uint32_t now_ms);
VolumeKey volume_key_update(RepeatButton *button, bool raw_down, uint32_t now_ms, bool holds);
