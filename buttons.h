#pragma once

#include <Arduino.h>

// Button state with short-press / long-press detection.
// Kept in a header because the Arduino preprocessor generates
// function prototypes at the top of the sketch, before any
// struct defined in the .ino itself.

struct Button {
    uint8_t pin;
    bool prev;
    unsigned long pressedAt;
    bool longFired;
};

// Returns: 0 nothing, 1 short press (on release), 2 long press (while held)
inline int updateButton(Button &btn, unsigned long now) {
    bool level = digitalRead(btn.pin);
    int event = 0;

    if (btn.prev == HIGH && level == LOW) {
        btn.pressedAt = now;
        btn.longFired = false;
    } else if (level == LOW && !btn.longFired &&
               now - btn.pressedAt > 800) {
        btn.longFired = true;
        event = 2;
    } else if (btn.prev == LOW && level == HIGH) {
        if (!btn.longFired && now - btn.pressedAt > 30) {
            event = 1;
        }
    }

    btn.prev = level;
    return event;
}
