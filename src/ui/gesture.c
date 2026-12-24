#include "gesture.h"

static bool debounce(Debounce *state, bool raw, uint32_t now_ms)
{
    if (raw != state->candidate) {
        state->candidate = raw;
        state->changed_at = now_ms;
    } else if (raw != state->stable && now_ms - state->changed_at >= GESTURE_DEBOUNCE_MS) {
        state->stable = raw;
    }
    return state->stable;
}

static Gesture report(ButtonGesture *button, Gesture gesture)
{
    button->reported = true;
    return gesture;
}

static Gesture on_press(ButtonGesture *button, uint32_t now_ms, int most)
{
    bool quick = now_ms - button->released_at <= GESTURE_DOUBLE_MS;
    button->down = true;
    button->pressed_at = now_ms;
    /* Presses that run on after a triple are part of it. */
    if (quick && button->reported && button->presses >= 3) {
        return GESTURE_NONE;
    }
    if (button->reported || !quick) {
        button->presses = 0;
    }
    button->reported = false;
    button->presses++;
    /* GESTURE_TAP to GESTURE_QUAD equal their press counts. */
    return button->presses >= most ? report(button, (Gesture)button->presses) : GESTURE_NONE;
}

/* most: the highest press count that means something here: 2, 3 or 4. That many presses are reported
   at once; fewer are reported only once no further press can follow. */
Gesture button_gesture_update(ButtonGesture *button, bool raw_down, uint32_t now_ms, int most)
{
    bool down = debounce(&button->debounce, raw_down, now_ms);
    if (down && !button->down) {
        return on_press(button, now_ms, most);
    }
    if (!down && button->down) {
        button->down = false;
        button->released_at = now_ms;
        return GESTURE_NONE;
    }
    if (button->reported || button->presses == 0) {
        return GESTURE_NONE;
    }
    if (down) {
        bool held = button->presses == 1 && now_ms - button->pressed_at >= GESTURE_HOLD_MS;
        return held ? report(button, GESTURE_HOLD) : GESTURE_NONE;
    }
    if (now_ms - button->released_at > GESTURE_DOUBLE_MS) {
        return report(button, (Gesture)button->presses);
    }
    return GESTURE_NONE;
}

int repeat_button_update(RepeatButton *button, bool raw_down, uint32_t now_ms)
{
    bool down = debounce(&button->debounce, raw_down, now_ms);
    if (!down) {
        button->down = false;
        return 0;
    }
    if (!button->down) {
        button->down = true;
        button->next_at = now_ms + REPEAT_DELAY_MS;
        return 1;
    }
    if ((int32_t)(now_ms - button->next_at) >= 0) {
        button->next_at += REPEAT_INTERVAL_MS;
        return 1;
    }
    return 0;
}

/* holds: a tap steps on release and a long press reports HOLD once. Without holds every press and
   repeat is a STEP. */
VolumeKey volume_key_update(RepeatButton *button, bool raw_down, uint32_t now_ms, bool holds)
{
    bool was_down = button->down;
    int fired = repeat_button_update(button, raw_down, now_ms);
    if (!holds) {
        return fired != 0 ? VOLUME_KEY_STEP : VOLUME_KEY_NONE;
    }
    if (!button->down) {
        bool tapped = was_down && !button->held;
        button->held = false;
        return tapped ? VOLUME_KEY_STEP : VOLUME_KEY_NONE;
    }
    if (fired != 0 && was_down && !button->held) {
        button->held = true;
        return VOLUME_KEY_HOLD;
    }
    return VOLUME_KEY_NONE;
}
