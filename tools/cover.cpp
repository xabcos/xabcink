// Render one EPUB cover with exactly the same monochrome rasterizer as the device.
#include "illustration.h"
#include <array>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <vector>

int main() {
    std::vector<uint8_t> jpg(std::istreambuf_iterator<char>(std::cin), {});
    auto size = art::dimensions(jpg.data(), jpg.size()).fit(480, 744);
    if (!size)
        return 1;
    std::vector<uint8_t> bits((size.w + 7) / 8 * size.h);
    if (!art::render(jpg.data(), jpg.size(), size, bits.data()))
        return 2;
    std::array<uint8_t, 60 * 744> page{};
    for (int y = 0; y < size.h; ++y)
        for (int x = 0; x < size.w; ++x)
            if (bits[y * ((size.w + 7) / 8) + x / 8] & (128 >> (x % 8))) {
                int col = x + (480 - size.w) / 2;
                page[(y + (744 - size.h) / 2) * 60 + col / 8] |= 128 >> (col % 8);
            }
    return fwrite(page.data(), 1, page.size(), stdout) == page.size() ? 0 : 3;
}
