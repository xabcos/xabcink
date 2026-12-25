#include "panel.h"
#include "refresh.h"
#include <cstring>
#include <cstdio>
#include <cassert>
#include <array>
int main() {
    std::array<uint8_t, 48000> ink{}, paper{};
    uint32_t state = 914;
    for (auto& v : ink) {
        state = state * 1664525 + 1013904223;
        v = state >> 24;
    }
    to_panel(ink.data(), paper.data());
    for (int y = 0; y < 800; y++)
        for (int x = 0; x < 480; x++) {
            bool black = ink[y * 60 + x / 8] & (128 >> (x % 8));
            int col = 799 - y;
            bool white = paper[x * 100 + col / 8] & (128 >> (col % 8));
            assert(black != white);
        }
    assert(touch_x(0) == 0 && touch_x(800) == 479 && touch_y(0) == 799 && touch_y(480) == 0);
    for (int x = 0; x <= 800; x++)
        assert(touch_x(x) >= 0 && touch_x(x) < 480);
    for (int y = 0; y <= 480; y++)
        assert(touch_y(y) >= 0 && touch_y(y) < 800);
    // Replay full and overlapping subwindows in controller transmission
    // order. In particular, x=0 and x=799 depend on the reversed column.
    std::array<uint8_t, 48000> baseline = paper, display = paper;
    for (int step = 0; step < 1000; ++step) {
        int flips = step < 4 ? 1 : 1 + (step % 45);
        for (int n = 0; n < flips; ++n) {
            state = state * 1664525 + 1013904223;
            int x = step < 4 ? (step & 1) * 479 : (state >> 16) % 480;
            int y = step < 4 ? (step >> 1) * 799 : (state & 65535) % 800;
            ink[y * 60 + x / 8] ^= 128 >> (x % 8);
        }
        to_panel(ink.data(), paper.data());
        ink::Region box;
        unsigned changed = ink::difference(baseline.data(), paper.data(), &box);
        unsigned expected = 0;
        int left = 100, right = -1, top = 480, bottom = -1;
        for (int k = 0; k < 48000; ++k) {
            if (baseline[k] == paper[k])
                continue;
            expected += __builtin_popcount(baseline[k] ^ paper[k]);
            left = std::min(k % 100, left);
            right = std::max(k % 100, right);
            top = std::min(k / 100, top);
            bottom = std::max(k / 100, bottom);
        }
        assert(changed == expected);
        if (!changed)
            continue;
        assert(box.x == left * 8 && box.y == top && box.width == 8 * (right + 1 - left) &&
               box.height == bottom + 1 - top);
        for (int row = 0; row < box.height; ++row) {
            int offset = box.offset() + row * 100;
            memcpy(display.data() + offset, paper.data() + offset, box.width / 8);
        }
        assert(display == paper && !ink::difference(display.data(), paper.data()));
        baseline = paper;
    }
    puts("384000 panel bits, touch ranges and 1000 minimal subwindows OK");
}
