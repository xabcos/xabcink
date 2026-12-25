#pragma once
#include "reader.h"
#include <stdlib.h>
// A hold consumes the lift that follows it. Moving outside the tolerance
// permanently disarms the hold for this contact.
struct Gesture {
    int x = 0, y = 0, lastX = 0, lastY = 0;
    int64_t started = 0;
    bool down = false, held = false, moved = false, onShelf = false;
    void contact(int px, int py, int64_t now, bool shelf) {
        if (!down) {
            x = px;
            y = py;
            started = now;
            onShelf = shelf;
            down = true;
            held = moved = false;
        }
        lastX = px;
        lastY = py;
        moved |= abs(x - px) > 24 || abs(y - py) > 24;
    }
    int tick(int64_t now) {
        if (down && onShelf && !held && !moved && now - started >= 950000) {
            held = true;
            return Hold;
        }
        return -1;
    }
    int lift(int64_t now) {
        if (!down)
            return -1;
        int event = tick(now);
        down = false;
        if (held)
            return event;
        int dx = lastX - x, dy = lastY - y;
        if (abs(dx) > 80 && abs(dx) > abs(dy))
            return dx < 0 ? Down : Up;
        return abs(dx) < 42 && abs(dy) < 42 ? Tap : -1;
    }
};
