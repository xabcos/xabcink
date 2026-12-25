#include "illustration.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
namespace {
void* memory(void* old, size_t size) {
#ifdef ESP_PLATFORM
    return heap_caps_realloc(old, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return realloc(old, size);
#endif
}
template <class T> struct Buffer {
    T* p = nullptr;
    Buffer() = default;
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    ~Buffer() { free(p); }
    bool init(size_t n, bool clear = false) {
        if (!n || n > SIZE_MAX / sizeof(T))
            return false;
        p = static_cast<T*>(memory(nullptr, n * sizeof(T)));
        if (p && clear)
            memset(p, 0, n * sizeof(T));
        return p != nullptr;
    }
};
} // namespace
// Pinned stb_image 2.34 (see main/stb_image.h). Its JPEG entropy and IDCT
// routines are shared by the banded grayscale path and the host tests.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#define STBI_MALLOC(n) memory(nullptr, n)
#define STBI_REALLOC(p, n) memory(p, n)
#define STBI_FREE(p) free(p)
#define STBI_ASSERT(x) ((void)0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "../main/stb_image.h"
#pragma GCC diagnostic pop

namespace art {
namespace {
using u8 = uint8_t;
struct Raster {
    Buffer<u8*> bands;
    Buffer<u8> plain;
    int w = 0, h = 0, stride = 0, rows = 0, channels = 1;
    ~Raster() {
        for (int i = 0; i < rows; ++i)
            free(bands.p[i]);
    }
    const u8* row(int y) const {
        return plain.p ? plain.p + size_t(y) * stride : bands.p[y / 8] + (y % 8) * stride;
    }
    bool allocate(int groups, int pitch, bool progressive) {
        stride = pitch;
        if (!bands.init(groups))
            return false;
        for (; rows < groups; ++rows) {
            size_t bytes = size_t(stride) * 8 * (progressive ? 2 : 1);
            auto p = static_cast<u8*>(memory(nullptr, bytes));
            if (!p)
                return false;
            memset(p, 0, bytes);
            bands.p[rows] = p;
        }
        return true;
    }
};
void yield(int row) {
#ifdef ESP_PLATFORM
    if ((row & 63) == 63)
        vTaskDelay(1);
#else
    (void)row;
#endif
}
// Interleaved JPEG scans share a bitstream, so consume all components.
// Store just Y. Progressive AC scans for chroma occupy separate scan segments.
bool scan(stbi__jpeg& j, Raster& r) {
    stbi__jpeg_reset(&j);
    const bool single = j.scan_n == 1;
    if (single && j.order[0] != 0) {
        do
            j.marker = stbi__skip_jpeg_junk_at_end(&j);
        while (STBI__RESTART(j.marker));
        return j.marker != STBI__MARKER_none;
    }
    if (j.progressive && !single && (j.spec_start || j.spec_end))
        return false;
    const int nx = single ? (r.w + 7) / 8 : j.img_mcu_x, ny = single ? (r.h + 7) / 8 : j.img_mcu_y;
    short scratch[64]{};
    for (int y = 0; y < ny; y++) {
        yield(y);
        for (int x = 0; x < nx; x++) {
            for (int t = 0; t < j.scan_n; t++) {
                int k = j.order[t];
                const auto& c = j.img_comp[k];
                int cv = single ? 1 : c.v, ch = single ? 1 : c.h;
                for (int v = 0; v < cv; v++)
                    for (int u = 0; u < ch; u++) {
                        int col = x * ch + u, line = y * cv + v;
                        if (!k && (line >= r.rows || col >= r.stride / 8))
                            return false;
                        if (j.progressive) {
                            auto* block =
                                k ? scratch : reinterpret_cast<short*>(r.bands.p[line]) + 64 * col;
                            if (!j.spec_start) {
                                if (!stbi__jpeg_decode_block_prog_dc(&j, block, &j.huff_dc[c.hd], k))
                                    return false;
                            } else if (!stbi__jpeg_decode_block_prog_ac(&j, block, &j.huff_ac[c.ha],
                                                                        j.fast_ac[c.ha]))
                                return false;
                        } else {
                            if (!stbi__jpeg_decode_block(&j, scratch, &j.huff_dc[c.hd],
                                                         &j.huff_ac[c.ha], j.fast_ac[c.ha], k,
                                                         j.dequant[c.tq]))
                                return false;
                            if (!k)
                                stbi__idct_block(r.bands.p[line] + col * 8, r.stride, scratch);
                        }
                    }
            }
            if (--j.todo == 0 && (x + 1 < nx || y + 1 < ny)) {
                if (j.code_bits < 24)
                    stbi__grow_buffer_unsafe(&j);
                if (!STBI__RESTART(j.marker))
                    return false;
                stbi__jpeg_reset(&j);
            }
        }
    }
    return true;
}
bool jpeg(const u8* bytes, int len, Raster& r) {
    Buffer<stbi__jpeg> workspace;
    if (!workspace.init(1, true))
        return false;
    auto& j = *workspace.p;
    stbi__context s{};
    stbi__start_mem(&s, bytes, len);
    j.s = &s;
    if (!stbi__decode_jpeg_header(&j, STBI__SCAN_header))
        return false;
    if (s.img_n != 1 && (s.img_n != 3 || j.rgb == 3 || (!j.jfif && j.app14_color_transform == 0)))
        return false;
    const auto& l = j.img_comp[0];
    for (int i = 1; i < s.img_n; i++)
        if (l.h < j.img_comp[i].h || l.v < j.img_comp[i].v)
            return false;
    r.w = int(s.img_x);
    r.h = int(s.img_y);
    j.img_mcu_x = (r.w + 8 * l.h - 1) / (8 * l.h);
    j.img_mcu_y = (r.h + 8 * l.v - 1) / (8 * l.v);
    if (!r.allocate(j.img_mcu_y * l.v, j.img_mcu_x * 8 * l.h, j.progressive))
        return false;
    bool found = false;
    for (int m = stbi__get_marker(&j); !stbi__EOI(m); m = stbi__get_marker(&j)) {
        if (stbi__SOS(m)) {
            if (!stbi__process_scan_header(&j) || !scan(j, r))
                return false;
            for (int i = 0; i < j.scan_n; ++i)
                found |= j.order[i] == 0 && !j.spec_start;
            if (j.marker == STBI__MARKER_none)
                j.marker = stbi__skip_jpeg_junk_at_end(&j);
        } else if (!STBI__RESTART(m) && !stbi__process_marker(&j, m))
            return false;
    }
    if (!found)
        return false;
    if (j.progressive) {
        // Replace each 8-row coefficient band with its pixels before moving on.
        Buffer<u8> tmp;
        if (!tmp.init(8 * r.stride))
            return false;
        for (int y = 0; y < (r.h + 7) / 8; y++) {
            yield(y);
            auto* coeff = reinterpret_cast<short*>(r.bands.p[y]);
            for (int x = 0; x < (r.w + 7) / 8; x++) {
                stbi__jpeg_dequantize(coeff + 64 * x, j.dequant[l.tq]);
                stbi__idct_block(tmp.p + x * 8, r.stride, coeff + 64 * x);
            }
            memcpy(r.bands.p[y], tmp.p, r.stride * 8);
        }
    }
    return true;
}
bool decode(const u8* p, size_t n, Raster& r) {
    if (!p || n < 4 || n > INT_MAX)
        return false;
    if (p[0] == 255 && p[1] == 216)
        return jpeg(p, int(n), r);
    r.plain.p = stbi_load_from_memory(p, int(n), &r.w, &r.h, &r.channels, 0);
    if (!r.plain.p)
        return false;
    r.stride = r.w * r.channels;
    return true;
}
int light(const u8* v, int c) {
    int value = c < 3 ? v[0] : (77 * v[0] + 150 * v[1] + 29 * v[2] + 128) >> 8;
    if (!(c & 1))
        value = 255 - ((255 - value) * v[c - 1] + 127) / 255;
    return value;
}
// Average the source area before distributing quantization error. Alternate
// the scan direction to avoid a directional texture on a one-bit display.
bool dither(const Raster& input, Size out, u8* pixels) {
    const int pitch = (out.w + 7) / 8;
    Buffer<int> errors, bounds;
    if (!errors.init((out.w + 2) * 2, true) || !bounds.init(out.w + 1))
        return false;
    for (int x = 0; x <= out.w; x++)
        bounds.p[x] = int(int64_t(x) * input.w / out.w);
    int* cur = errors.p + 1;
    int* next = cur + out.w + 2;
    memset(pixels, 0, pitch * out.h);
    for (int y = 0; y < out.h; y++) {
        yield(y);
        int y0 = int(int64_t(y) * input.h / out.h),
            y1 = std::max(y0 + 1, int(int64_t(y + 1) * input.h / out.h));
        int step = y % 2 ? -1 : 1;
        for (int x = step > 0 ? 0 : out.w - 1; x >= 0 && x < out.w; x += step) {
            int x0 = bounds.p[x], x1 = std::max(x0 + 1, bounds.p[x + 1]);
            unsigned sum = 0;
            for (int j = y0; j < y1; ++j) {
                auto p = input.row(j) + x0 * input.channels;
                if (input.channels == 1) {
                    for (int i = 0; i < x1 - x0; ++i)
                        sum += p[i];
                } else
                    for (int i = x0; i < x1; i++, p += input.channels)
                        sum += light(p, input.channels);
            }
            unsigned count = (x1 - x0) * (y1 - y0);
            int tone = int((sum + count / 2) / count) + cur[x] / 16;
            if (tone < 128)
                pixels[y * pitch + x / 8] |= 128 >> (x & 7);
            else
                tone -= 255;
            cur[x + step] += tone * 7;
            next[x - step] += tone * 3;
            next[x] += tone * 5;
            next[x + step] += tone;
        }
        std::swap(cur, next);
        memset(next - 1, 0, (out.w + 2) * sizeof(int));
    }
    return true;
}
} // namespace
Size Size::fit(int width, int height) const {
    if (!*this || width <= 0 || height <= 0)
        return {};
    if (int64_t(w) * height >= int64_t(h) * width)
        return {width, std::max(1, int((int64_t(h) * width + w / 2) / w))};
    return {std::max(1, int((int64_t(w) * height + h / 2) / h)), height};
}
Size dimensions(const uint8_t* p, size_t n) {
    int w = 0, h = 0, c = 0;
    if (!p || n > INT_MAX || !stbi_info_from_memory(p, int(n), &w, &h, &c))
        return {};
    return {w, h};
}
bool render(const uint8_t* p, size_t n, Size target, uint8_t* pixels) {
    if (!target || target.w > 800 || target.h > 800 || !pixels)
        return false;
    Raster input;
    return decode(p, n, input) && dither(input, target, pixels);
}
} // namespace art
