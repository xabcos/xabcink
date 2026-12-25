// One original black-and-white engraving. Baked once, then copied by rows.
#include <cmath>
#include <stdint.h>
#include <cstdio>
#include <algorithm>
static const int W = 416, H = 218;
uint8_t ink[H][W / 8];
uint32_t seed = 7003;
double random01() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (seed & 65535) / 65535.;
}
void dot(int x, int y, bool black = true) {
    if (x < 0 || x >= W || y < 0 || y >= H)
        return;
    if (black)
        ink[y][x / 8] |= 128 >> (x % 8);
    else
        ink[y][x / 8] &= ~(128 >> (x % 8));
}
void stroke(int a, int b, int c, int d, bool black = true) {
    int l = std::max(abs(a - c), abs(b - d));
    if (!l)
        return dot(a, b, black);
    for (int i = 0; i <= l; i++)
        dot(a + (c - a) * i / l, b + (d - b) * i / l, black);
}
void pine(int x, int y, int h) {
    stroke(x, y, x, y - h);
    for (int k = 1; k < h; k++) {
        int span = (.25 + random01() * .75) * k * .23;
        for (int s : {1, -1})
            stroke(x, y - h + k, x + s * span, y - h + k + 1 + span * (.15 + random01() * .5));
    }
}
int main() {
    // A full moon, the long ridge, three headlands and their reflections.
    for (int x = 0; x < W; x++)
        for (int y = 0; y < 140; y++) {
            int q = (x - 282) * (x - 282) + (y - 65) * (y - 65);
            if (q < 37 * 37 && (y < 74 || y % 4 != 1 || x > 306) && (y < 83 || y % 4 == 0 || y % 7 < 3))
                dot(x, y);
        }
    for (int layer = 0; layer < 4; layer++) {
        double j = 0;
        for (int x = 0; x < W; x++) {
            j = .80 * j + random01() * 3 - 1.5;
            double b = x / 416.;
            int top;
            if (layer == 0)
                top = 104 - 24 * cos(.012 * x - 1.3) + 8 * sin(.044 * x) + 4 * sin(.091 * x) + j;
            else if (layer == 1)
                top = 52 + 123 * b + 9 * sin(.036 * x - 1.4) + 7 * sin(x * .062) + j;
            else if (layer == 2)
                top = 207 - 151 * b + 12 * sin(.023 * x) + 4 * cos(.073 * x) + j;
            else
                top = 91 + 193 * b + 6 * sin(.053 * x) + j;
            int base = 133 + layer * 7;
            if (top > base)
                continue;
            if (layer == 3 || layer == 2) {
                int h = (1 + random01() * random01() * random01() * (layer == 3 ? 40 : 13)) *
                        (.15 + std::min(1., (base - top) / 40.));
                if (x % 3 == 0)
                    pine(x, top + 3, h);
            }
            for (int y = top; y <= base; y++) {
                double t = (double)(base - y) / std::max(1, base - top);
                bool value = layer == 0   ? random01() < .025 + .28 * t
                             : layer == 1 ? random01() < .13 + .63 * t
                             : layer == 2 ? random01() < .34 + .79 * t
                                          : true;
                if (layer == 1 && (x + y * 2) % 11 < 2)
                    value = false;
                if (layer == 2 && y % 4 == 0 && t < .48 && random01() < .5)
                    value = false;
                dot(x, y, value);
            }
            if (layer >= 2)
                for (int y = base + 1; y < base + (base - top) * .58; y++) {
                    double r = random01();
                    if (r < (1. - (y - base) / (.58 * (base - top))) * .11 && y % 3 != 1)
                        stroke(x - 6, y, x + int(23 * random01()), y);
                }
        }
    }
    for (int k = 0; k < 76; k++) {
        int y = 139 + random01() * 71;
        int x = random01() * W;
        if (x < 125 || x > 331 || y < 153)
            stroke(x, y, x + int(27 * random01()), y);
    }
    // A lone skiff and its small white sail.
    for (int i = 0; i < 7; i++)
        stroke(208 + i, 172 + i, 264 - i * 2, 172 + i);
    stroke(231, 172, 231, 111);
    stroke(232, 172, 232, 115);
    for (int y = 0; y < 52; y++) {
        int span = std::min(21., .50 * y - .0018 * y * y);
        stroke(229 - span, 116 + y, 229, 116 + y, false);
        if (y > 3)
            dot(229 - span, 116 + y);
        if (y > 48)
            stroke(229 - span, 116 + y, 229, 116 + y);
    }
    for (int y = 0; y < 42; y++)
        stroke(235, 125 + y, 235 + y * y / 99, 125 + y);
    stroke(208, 182, 261, 182);
    stroke(219, 185, 246, 185);
    stroke(229, 189, 238, 189);
    for (int i = 0; i < 4; i++) {
        int x = 128 + i * 21, y = 29 + (i % 2) * 12 + i * 4;
        stroke(x - 6, y - 3, x, y);
        stroke(x, y, x + 4, y - 4);
        stroke(x + 4, y - 4, x + 7, y - 5);
    }
    printf("static const unsigned char landscape[218][52]={\n");
    for (auto& row : ink) {
        printf("{");
        for (auto v : row)
            printf("%d,", int(v));
        printf("},\n");
    }
    printf("};\n");
}
