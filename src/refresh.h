#pragma once
#include <stdint.h>
#include <stddef.h>
namespace ink {
enum class Update { None, Partial, Full };
// Count transitions, not button presses. Only a successful refresh changes the baseline.
class Schedule {
    unsigned partials = 0, transitions = 0;
    bool ready = false;

  public:
    static constexpr unsigned ceiling = 20;
    // Three screens worth of changed pixels, bounded by the Sticky demo's 20 partials.
    static constexpr unsigned budget = 3 * 480 * 800;
    Update next(unsigned changed, bool clean = false) const {
        if (clean || !ready)
            return Update::Full;
        if (!changed)
            return Update::None;
        if (partials >= ceiling || changed > 144000 || transitions + changed > budget)
            return Update::Full;
        return Update::Partial;
    }
    void finish(Update kind, unsigned changed, bool ok) {
        if (!ok) {
            ready = false;
            return;
        }
        if (kind == Update::None)
            return;
        ready = true;
        if (kind == Update::Full)
            partials = transitions = 0;
        else {
            partials++;
            transitions += changed;
        }
    }
    unsigned count() const { return partials; }
};
// Coordinates in the byte stream produced by to_panel, BEFORE the driver's
// mirror_x transform. Keep the previous stream ourselves: a mirrored subwindow
// does not share the same offset in Seeed's internal shadow as a full image.
struct Region {
    uint16_t x = 0, y = 0, width = 800, height = 480;
    unsigned offset() const { return 100u * y + x / 8; }
    unsigned bytes() const { return width / 8u * height; }
};
inline unsigned difference(const uint8_t* a, const uint8_t* b, Region* box = nullptr) {
#ifdef ESP_PLATFORM
    // Both full frames come from heap_caps_malloc/calloc and every row is 100 bytes.
    // Preserve the alignment through memcpy so Xtensa emits a single load per word.
    a = static_cast<const uint8_t*>(__builtin_assume_aligned(a, 4));
    b = static_cast<const uint8_t*>(__builtin_assume_aligned(b, 4));
#endif
    unsigned changed = 0;
    int left = 100, right = -1, first = 480, last = -1;
    for (int row = 0; row < 480; ++row) {
        uint32_t edge = 0;
        int begin = 100, end = -1;
        for (int col = 0; col < 100; col += 4) {
            int i = row * 100 + col;
            uint32_t x, y;
            __builtin_memcpy(&x, a + i, 4);
            __builtin_memcpy(&y, b + i, 4);
            uint32_t v = x ^ y;
            if (!v)
                continue;
            // Xtensa and the ARM64 test host are little-endian.
            if (begin == 100)
                begin = col + __builtin_ctz(v) / 8;
            end = col;
            edge = v;
            v -= ((v >> 1) & 0x55555555u);
            v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
            changed += (((v + (v >> 4)) & 0x0f0f0f0fu) * 0x01010101u) >> 24;
        }
        if (!edge)
            continue;
        end += 3 - __builtin_clz(edge) / 8;
        if (begin < left)
            left = begin;
        if (end > right)
            right = end;
        if (first == 480)
            first = row;
        last = row;
    }
    if (box && changed) {
        *box = {uint16_t(left * 8), uint16_t(first), uint16_t((right + 1 - left) * 8),
                uint16_t(last + 1 - first)};
    }
    return changed;
}
} // namespace ink
