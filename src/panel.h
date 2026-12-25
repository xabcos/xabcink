#pragma once
#include <stdint.h>
// Sticky's probe sets mirror_x. A logical portrait point (x,y) is sent to
// controller column 799-y, row x. The controller expects ones for paper.
inline void to_panel(const uint8_t* ink, uint8_t* paper) {
    // Transpose each 8 x 8 tile in three passes, swapping 1, 2 and 4 bit groups.
    for (int x = 0; x < 60; x++) {
        for (int block = 0; block < 100; block++) {
            const auto* src = ink + (99 - block) * 480 + x;
            auto pack = [](const uint8_t* p) {
                return uint32_t(p[0]) | (uint32_t(p[60]) << 8) | (uint32_t(p[120]) << 16) |
                       (uint32_t(p[180]) << 24);
            };
            uint32_t a = pack(src), b = pack(src + 240);
            auto* dst = paper + x * 800 + block;
            if (!(a | b)) {
                for (int i = 0; i < 8; i++)
                    dst[100 * i] = 255;
                continue;
            }
            auto transpose4 = [](uint32_t v) {
                uint32_t t = (v ^ (v >> 7)) & 0x00aa00aau;
                v ^= t ^ (t << 7);
                t = (v ^ (v >> 14)) & 0x0000ccccu;
                return v ^ t ^ (t << 14);
            };
            a = transpose4(a);
            b = transpose4(b);
            uint32_t swap = ((a >> 4) ^ b) & 0x0f0f0f0fu;
            a ^= swap << 4;
            b ^= swap;
            for (int i = 3; i >= 0; --i, a >>= 8, b >>= 8) {
                dst[100 * (i + 4)] = uint8_t(~a);
                dst[100 * i] = uint8_t(~b);
            }
        }
    }
}
inline int touch_x(int x) { return (x * 479 + 400) / 800; }
inline int touch_y(int y) { return ((480 - y) * 799 + 240) / 480; }
