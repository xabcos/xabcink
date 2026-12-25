#pragma once
#include <stddef.h>
#include <stdint.h>

namespace art {
struct Size {
    int w, h;
    explicit operator bool() const { return w > 0 && h > 0; }
    Size fit(int width, int height) const;
};
Size dimensions(const uint8_t* bytes, size_t length);
// A tightly packed row of high-bit-first pixels, padded to whole bytes.
// The destination stays owned by the caller. Black is one.
bool render(const uint8_t* bytes, size_t length, Size size, uint8_t* pixels);
} // namespace art
