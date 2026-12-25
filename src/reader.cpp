#include "reader.h"
#include "landscape.h"
#include "widths.h"
#include "interface.h"
#include "history.h"
#ifndef __wasm__
#include <cstdlib>
#endif
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#include "esp_heap_caps.h"
#endif

namespace {
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using Str = const char16_t*;
constexpr int W = 480, H = 800, PackSlots = 32;
constexpr int FooterTop = 744, FullTextBottom = 788, TextTop = 16, FooterY = 764;
constexpr int MenuTop = 523, MenuGap = 12;
// The v0.1.0 reading field held 0 or 1. Keep those values valid in saved sessions.
constexpr u32 Reading = 1, HideProgress = 2;
// Faces 0..5 belong to the book. Controls retain fixed metrics at every reading size.
enum { UiSmall = 6, UiMedium, UiLarge };
constexpr int sizesNew[] = {18, 24, 32, 36, 48, 64, 22, 26, 30};
constexpr int sizes070[] = {18, 22, 26, 30, 34, 38, 22, 26, 30};
constexpr int sizesOld[] = {18, 22, 26, 30, 33, 42, 22, 26, 30};
constexpr u32 IndexGroups = 4096;
const int* sizes;
const u8* data;
u8 screen[W / 8 * H]; // MSB first. One means ink.
struct Face {
    const u8 *bitmap, *index;
    u32 stride;
    bool delta;
};
Face faces[6];
u32 nb;
#ifdef __wasm__
constexpr books::Library* live = nullptr;
// Even one-character paragraphs in a 128k-unit pack fit at 64 px.
constexpr int capacity = 16384;
u32 location[capacity + 1];
#else
books::Library* live = nullptr;
u32* location;
int capacity;
#endif
int view, prior, selected, toc, pg, pages, source;
unsigned skipped;
using Position = books::Position;
// Fixed record for old packs, RTC and the browser. SD book positions live
// in their own variable-length catalog and are saved independently.
using Session = books::Session;
static_assert(sizeof(Session) == 1048, "Keep the 0.1.0 session format");
Session s, transfer;
TransferInfo linkInfo{};
char16_t chosenFile[books::nameCapacity + 1];
bool showFooter() { return !(s.flags & HideProgress); }
Position& position(u32 b) { return live ? (*live)[b].pos : s.pos[b]; }
auto& pos() { return position(s.book); }
int min(int a, int b) { return a < b ? a : b; }
u16 rd16(const u8* p) { return p[0] | (u16(p[1]) << 8); }
u32 rd32(const u8* p) { return rd16(p) | (u32(rd16(p + 2)) << 16); }
u32 rd(u32 off) { return rd32(data + off); }
u32 crc(const u8* ptr, u32 n) {
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(0, ptr, n);
#else
    u32 table[16];
    for (u32 i = 0; i < 16; i++) {
        u32 v = i;
        for (int j = 0; j < 4; j++)
            v = (v >> 1) ^ ((0 - (v & 1)) & 0xedb88320u);
        table[i] = v;
    }
    u32 c = ~0u;
    while (n--) {
        c ^= *ptr++;
        c = table[c & 15] ^ (c >> 4);
        c = table[c & 15] ^ (c >> 4);
    }
    return ~c;
#endif
}
Str str(u32 off) { return reinterpret_cast<Str>(data + off); }
u32 entry(u32 b) { return 48 + b * 20; }
u32 section(u32 b, u32 ch) { return rd(entry(b) + 16) + ch * 12; }
u32 chapters(u32 b) { return live ? (*live)[b].chapters : rd(entry(b) + 12); }
Str title(u32 b) { return live ? (*live)[b].title : str(rd(entry(b) + 4)); }
Str author(u32 b) { return live ? (*live)[b].author : str(rd(entry(b) + 8)); }
Str heading(u32 b, u32 ch) { return live ? live->heading(b, ch) : str(rd(section(b, ch))); }
u32 length(u32 b, u32 ch) { return rd(section(b, ch) + 8); }
u32 span() { return live ? live->length() : length(s.book, pos().chapter); }
Str body() { return live ? live->text() : str(rd(section(s.book, pos().chapter) + 4)); }
bool same(Str a, Str b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}
bool front(u32 b) { return chapters(b) > 1 && same(title(b), heading(b, 0)); }
bool validString(u32 p, u32 n) {
    if ((p & 1) || p >= n)
        return false;
    for (int i = 0; i <= 1024 && p + 1 < n; i++, p += 2)
        if (!rd16(data + p))
            return true;
    return false;
}
// The public web collection adds a full-width, 744-row cover after a one-character
// chapter. It never replaces the embedded device pack or an offline library.
#ifdef __wasm__
constexpr u32 CoverBytes = FooterTop * W / 8;
bool collection() { return rd(44) == 4; }
#else
constexpr bool collection() { return false; }
#endif
bool valid(u32 n) {
    if (n < 68 || n > 6291456 || rd(0) != 0x334c4258 || rd(4) != n || rd(12) != 48 ||
        rd(40) != crc(data + 48, n - 48))
        return false;
    nb = rd(8);
    if (!nb || nb > PackSlots || entry(nb) > n || (collection() && nb > 6))
        return false;
    for (u32 b = 0; b < nb; b++) {
        u32 t = entry(b), d = rd(t + 16), l = chapters(b);
        if (!l || l > 4096 || d > n || l > (n - d) / 12 || !validString(rd(t + 4), n) ||
            !validString(rd(t + 8), n))
            return false;
        for (u32 c = 0; c < l; c++) {
            u32 a = d + 12 * c, p = rd(a + 4), k = rd(a + 8);
            if (!validString(rd(a), n) || !k || k > 128000 || (p & 1) || p >= n ||
                k + 1 > (n - p) / 2 || rd16(data + p + 2 * k))
                return false;
#ifdef __wasm__
            if (collection() && c == 0 && k == 1 && rd16(data + p) == 0xfffc &&
                n - p < 4 + CoverBytes)
                return false;
#endif
        }
    }
    const u32 format = collection() ? 3 : rd(44);
    if (format > 3)
        return false;
    sizes = format == 3 ? sizesNew : format == 2 ? sizes070 : sizesOld;
    u32 glyphIndex = 0;
    u32 slots = 0;
    if (format >= 2) {
        const u32 first = rd(16);
        if (first < 48 + 4 * IndexGroups || first > n - 8)
            return false;
        glyphIndex = first - 4 * IndexGroups;
        for (u32 off = glyphIndex; off < first; off += 4) {
            u32 group = rd(off);
            if (group >> 16 != slots)
                return false;
            slots += __builtin_popcount(group & 0xffffu);
        }
    }
    for (int i = 0; i < 6; i++) {
        u32 p = rd(16 + 4 * i), z = sizes[i];
        const u32 stride = format ? z : (z + 7) & ~7u;
        const u32 bytes = (stride * z + 7) / 8 + (glyphIndex ? 0 : 2);
        if (p > n - 8 || rd(p + 4) != z || !rd(p) || rd(p) > 65535 || (glyphIndex && rd(p) != slots))
            return false;
        const bool delta = format == 3 && z % 8 == 0;
        const u32 room = n - p - 8;
        if (delta) {
            // Each offset is relative to the table and includes its offset array.
            u32 start = (slots + 1) * 4;
            if (start > room || rd(p + 8) != start)
                return false;
            for (u32 j = 1; j <= slots; ++j) {
                const u32 end = rd(p + 8 + j * 4);
                if (end > room || end < start + bytes / 8 || end - start > bytes + bytes / 8)
                    return false;
                start = end;
            }
        } else if (rd(p) > room / bytes)
            return false;
        faces[i] = {data + p + 8, glyphIndex ? data + glyphIndex : nullptr, stride, delta};
    }
    return true;
}
void ink(int x, int y, bool on = true) {
    if ((unsigned)x >= W || (unsigned)y >= H)
        return;
    auto& v = screen[y * 60 + x / 8];
    u8 b = 128 >> (x & 7);
    if (on)
        v |= b;
    else
        v &= ~b;
}
void rect(int x, int y, int w, int h, bool on = true) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            ink(x + i, y + j, on);
}
void rule(int y, int x = 32, int w = 416) { rect(x, y, w, 1); }
void arrow(int x, int y, int dir = 1) {
    for (int i = 0; i <= 8; i++)
        for (int z = 0; z < 3; z++) {
            ink(x + (z - i) * dir, y - i);
            ink(x + (z - i) * dir, y + i);
        }
}
void ribbon(int x, int y, bool full, int height = 29) {
    for (int j = 0; j < height; j++)
        for (int i = 0; i < 21; i++) {
            int h = height - 1 - min(i, 20 - i) * 2 / 3;
            if (j <= h && (full || j < 2 || j >= h - 1 || i < 2 || i >= 19))
                ink(x + i, y + j);
        }
}
void mark(int x, int y) {
    for (int i = 0; i < 16; i++) {
        int a = (i * i) / 38;
        for (int j = a; j < a + 22; j++) {
            if (i < 2 || i > 13 || j - a < 2 || j - a > 19) {
                ink(x + i, y + j);
                ink(x + 32 - i, y + j);
            }
        }
        rect(x + i, y + 25 + a, 1, 2);
        rect(x + 32 - i, y + 25 + a, 1, 2);
    }
}
void picture(int y) {
    for (int j = 0; j < 218; j++)
        for (int i = 0; i < 52; i++)
            screen[(y + j) * 60 + 4 + i] = landscape[j][i];
}
int cw(char16_t c, int f) {
    if (c < 32 || c >= 127)
        return sizes[f];
    int row = f;
    if (sizes != sizesNew && f > 0 && f < UiSmall)
        row = f < 4 ? f + 5 : f + (sizes == sizesOld ? 5 : 7);
    return widths[row][c - 32];
}
int measure(Str a, int f, int tracking = 0) {
    int w = 0;
    for (; *a; a++)
        w += cw(*a, f) + tracking;
    return w ? w - tracking : 0;
}
// One glyph at a time. Only byte-aligned sizes use this representation.
const u8* unpack(const u8* src, const u8* end, u32 n) {
    static u8 pixels[64 * 64 / 8];
    const u32 row = n / 8;
    for (u32 i = 0; i < n * row; i += 8) {
        if (src == end)
            return nullptr;
        u8 mask = *src++;
        for (u32 j = i; j < i + 8; ++j, mask >>= 1) {
            u8 value = j < row ? 0 : pixels[j - row];
            if (mask & 1) {
                if (src == end)
                    return nullptr;
                value ^= *src++;
            }
            pixels[j] = value;
        }
    }
    return src == end ? pixels : nullptr;
}
const u8* glyph(char16_t ch, int f) {
    const auto* table = faces[f].bitmap;
    const u32 bytes = (sizes[f] * faces[f].stride + 7) / 8;
    if (faces[f].index) {
        // All six fonts use identical slots. The index was checked once in valid().
        const u32 group = rd32(faces[f].index + 4 * (ch >> 4));
        const u32 bit = 1u << (ch & 15);
        if (!(group & bit))
            return nullptr;
        const u32 slot = (group >> 16) + __builtin_popcount(group & (bit - 1));
        if (faces[f].delta)
            return unpack(table + rd32(table + slot * 4), table + rd32(table + (slot + 1) * 4),
                          sizes[f]);
        return table + slot * bytes;
    }
    // Legacy XBL3 stores the code point in front of each bitmap.
    u32 lo = 0, hi = rd16(table - 8);
    while (lo < hi) {
        u32 mid = (lo + hi) >> 1;
        const u8* g = table + mid * (bytes + 2);
        u16 k = rd16(g);
        if (k == ch)
            return g + 2;
        if (k < ch)
            lo = mid + 1;
        else
            hi = mid;
    }
    return nullptr;
}
const u8* controlGlyph(char16_t ch, int f) {
    int lo = 0, hi = sizeof uiPoints / sizeof *uiPoints;
    while (lo < hi) {
        int i = (lo + hi) / 2;
        if (uiPoints[i] == ch)
            return (f == UiSmall    ? ui1
                    : f == UiMedium ? ui2
                                    : ui3) +
                   i * ((sizes[f] * sizes[f] + 7) / 8);
        if (uiPoints[i] < ch)
            lo = i + 1;
        else
            hi = i;
    }
    return nullptr;
}
void letter(int x, int y, char16_t ch, int f, bool dark = true) {
    int n = sizes[f];
    if (ch == u' ' || ch == u'　')
        return;
    const bool ui = f >= UiSmall;
    auto g = ui ? controlGlyph(ch, f) : glyph(ch, f);
    if (!g && !ui)
        g = glyph(u'□', f);
    if (!g)
        return;
    // Align the left edge once. Carry unused bits into the next screen byte.
    // Only fetch a new byte if the visible pixels require it, even on the last row.
    const int left = x < 0 ? 0 : x;
    const int right = min(W, x + n);
    if (left >= right)
        return;
    const int lead = left & 7;
    const int stride = ui ? n : int(faces[f].stride);
    for (int row = y < 0 ? -y : 0; row < n && y + row < H; ++row) {
        const int start = row * stride + left - x;
        const auto* src = g + start / 8;
        auto* dst = screen + (y + row) * 60 + left / 8;
        u32 bits = *src++ & (255u >> (start & 7));
        int available = 8 - (start & 7) + lead;
        for (int remaining = lead + right - left; remaining > 0; remaining -= 8) {
            const int take = min(remaining, 8);
            if (available < take) {
                bits = (bits << 8) | *src++;
                available += 8;
            }
            available -= take;
            const u8 mask = (bits >> available) << (8 - take);
            if (dark)
                *dst |= mask;
            else
                *dst &= ~mask;
            ++dst;
        }
    }
}
int text(Str a, int x, int y, int f = 0, int width = 416, int spacing = 0, bool dark = true) {
    int left = x;
    for (; *a; a++) {
        int w = cw(*a, f);
        if (x - left + w > width || (a[1] && x - left + w + spacing + cw(a[1], f) > width)) {
            if (x - left + sizes[f] <= width)
                letter(x, y, u'…', f, dark);
            break;
        }
        letter(x, y, *a, f, dark);
        x += w + spacing;
    }
    return x;
}
void center(Str a, int y, int f, int spacing = 0, int maxWidth = 416) {
    int w = min(measure(a, f, spacing), maxWidth);
    text(a, (480 - w) / 2, y, f, maxWidth, spacing);
}
void right(Str a, int x, int y, int f = 0) { text(a, x - measure(a, f), y, f); }
struct Label {
    char16_t v[70];
    int n = 0;
    Label& add(Str q) {
        while (*q && n < 68)
            v[n++] = *q++;
        v[n] = 0;
        return *this;
    }
    Label& num(int k, bool pad = false) {
        if (k >= 10)
            num(k / 10);
        else if (pad)
            add(u"0");
        if (n < 68)
            v[n++] = char16_t(u'0' + k % 10);
        v[n] = 0;
        return *this;
    }
};
bool oneOf(char16_t c, Str chars) {
    if (c >= 0x4e00 && c <= 0x9fff)
        return false; // Ideographs cannot be opening or closing punctuation.
    while (*chars)
        if (*chars++ == c)
            return true;
    return false;
}
bool closer(char16_t c) { return oneOf(c, u"，。？！：；、）】”’》〉」』〕…,.!?;:)]"); }
bool opener(char16_t c) { return oneOf(c, u"（【“‘《〈「『〔(["); }
bool word(char16_t c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'); }

constexpr char16_t Object = 0xfffc;
struct Hit {
    int x, y;
    u32 offset = UINT32_MAX;
};
u32 focused = 0;
bool imagePage() { return live && span() == 1 && *body() == Object && !live->hasHeading(); }
void drawPicture(u32 offset, art::Size size, int x, int y, bool rotated = false) {
    auto bits = live->image(offset, size);
    if (!bits) {
        if (size.h < 72 && !rotated) {
            // Keep a failed inline decode inside its own line.
            letter(x, y, u'?', 0);
            return;
        }
        int cy = y + (rotated ? size.w : size.h) / 2;
        center(u"暂时无法读取插图", cy - 25, 0);
        auto alt = live->alternative(offset);
        if (alt && *alt)
            text(alt, 24, cy + 5, 0, 432);
        return;
    }
    int pitch = (size.w + 7) / 8;
    for (int j = 0; j < size.h; ++j) {
        const u8* row = bits + j * pitch;
        for (int i = 0; i < size.w; ++i)
            if (row[i / 8] & (128 >> (i & 7))) {
                if (rotated)
                    ink(x + size.h - 1 - j, y + i);
                else
                    ink(x + i, y + j);
            }
    }
}
void inspectPicture() {
    auto source = live->imageSize(focused);
    bool rotate = source.w > source.h;
    auto size = source.fit(rotate ? H : W, rotate ? W : H);
    if (!size)
        size = {W, H};
    drawPicture(focused, size, (W - (rotate ? size.h : size.w)) / 2,
                (H - (rotate ? size.w : size.h)) / 2, rotate);
}
// Keep whole Chinese cells. The 48 px face has room for two extra
// pixels of tracking without changing the nine-column measure.
int pageMargin(int em) {
    if (sizes != sizesNew)
        return (W - 422 / em * em) / 2;
    return em == 24 ? 12 : em == 36 ? 6 : 16;
}
// The importer retains very long headings in the body so they can span pages.
int chapterHeading(bool paint, int margin) {
    Str head = heading(s.book, pos().chapter);
    // A navigation label is not a heading in the document. A long label
    // can otherwise consume the whole page before the first line of prose.
    const int width = W - 2 * margin;
    if (live && !live->hasHeading() && (measure(head, 1) > 8 * width || same(head, body())))
        return TextTop;
    int f = measure(head, 3) <= width ? 3 : 1;
    int y = TextTop;
    if (live) {
        int x = margin;
        for (Str p = head; *p; ++p) {
            int w = cw(*p, f);
            if (x + w > margin + width) {
                x = margin;
                y += 34;
            }
            if (paint && (view != Options || y + sizes[f] <= MenuTop - MenuGap))
                letter(x, y, *p, f);
            x += w;
        }
    } else if (paint)
        text(head, margin, y, f, width);
    if (paint)
        rect(margin, y + 45, 38, 2);
    return y + 68;
}
// Layout and painting deliberately share the same line-breaking code.
u32 layout(u32 start, bool paint, u32 stop = 0, Hit* hit = nullptr) {
    int f = 1 + s.size, em = sizes[f];
    const int step = em >= 48 ? em + min(14, em / 4) : em * 23 / 16;
    const int margin = pageMargin(em), width = W - 2 * margin;
    const int tracking = em == 48 ? 2 : 0;
    auto advance = [&](char16_t c) {
        return c >= 128 ? em + tracking : cw(c, f);
    };
    Str a = body();
    u32 len = span(), i = start;
    const bool cover = imagePage();
    auto block = [&](u32 offset) {
        if (!live || a[offset] != Object)
            return false;
        const auto source = live->imageSize(offset);
        return len == 1 || !source || source.w > em || source.h > em;
    };
    auto picture = [&](u32 offset, art::Size size, int x, int top) {
        if (hit && hit->x >= x && hit->x < x + size.w && hit->y >= top && hit->y < top + size.h)
            hit->offset = offset;
        if (paint)
            drawPicture(offset, size, x, top);
    };
    int y = cover ? 0 : start ? TextTop : chapterHeading(paint, margin);
    const int bottom = showFooter() ? FooterTop : FullTextBottom;
    // Opening the menu must never change pagination or leave half a line
    // at the top edge of the sheet.
    const int visible = paint && view == Options ? MenuTop - MenuGap : bottom;
    while (i < len && y + em <= visible) {
        // A tap can hold a line at the top of the next page. Both passes
        // must stop at that line so turning back never duplicates it.
        if (i != start && i == stop)
            break;
        while (i < len && a[i] == u'\n')
            i++;
        if (i >= len)
            break;
        if (block(i)) {
            const auto source = live->imageSize(i);
            const int limit = cover ? (showFooter() ? FooterTop : H)
                                    : bottom - (i == start ? y : TextTop);
            auto size = len > 1 && source.w <= width && source.h <= limit
                            ? source
                            : source.fit(cover ? W : width, limit);
            if (!size)
                size = {width, 80};
            if (i != start && y + size.h > bottom)
                break;
            int x = (W - size.w) / 2, top = cover ? (limit - size.h) / 2 : y;
            picture(i, size, x, top);
            ++i;
            while (i < len && a[i] == u'\n')
                ++i;
            y += size.h + 16;
            continue;
        }
        int indent = (!i || a[i - 1] == u'\n') ? (em >= 48 ? em + tracking : 2 * em) : 0;
        u32 j = i;
        int used = indent;
        while (j < len && a[j] != u'\n' && !block(j)) {
            int next = used + advance(a[j]);
            if (next > width + tracking)
                break;
            used = next;
            j++;
        }
        if (j < len && a[j] != u'\n') {
            if (j > i && word(a[j]) && word(a[j - 1])) {
                u32 k = j;
                while (k > i && word(a[k - 1]))
                    k--;
                if (k > i && j - k <= 7)
                    j = k;
            }
            while (j > i + 1 && (opener(a[j - 1]) || closer(a[j])))
                j--;
        }
        if (j <= i)
            j = i + 1;
        if (paint || hit) {
            int x = margin + indent;
            for (u32 k = i; k < j; k++) {
                if (live && a[k] == Object) {
                    const auto size = live->imageSize(k);
                    picture(k, size, x + (em - size.w) / 2, y + (em - size.h) / 2);
                } else if (paint)
                    letter(x, y, a[k], f);
                x += advance(a[k]);
            }
        }
        i = j;
        y += step;
        if (i < len && a[i] == u'\n') {
            do {
                i++;
            } while (i < len && a[i] == u'\n');
            y += em / 7;
        }
    }
    return i;
}
void noteProgress() {
    bool done = pg + 1 == pages && (live ? live->last() : pos().chapter + 1 == chapters(s.book));
    pos().finished = done;
    if (live)
        pos().finished = done ? books::complete : books::illustrated + live->percent(s.book);
}
int returnView = Shelf;
void failedRead(int before) {
    returnView = before;
    view = ReadError;
}
bool growPages() {
#ifdef __wasm__
    return false; // Fixed memory in the freestanding preview.
#else
    if (capacity > INT32_MAX / 2 || size_t(capacity) > (SIZE_MAX / sizeof(u32) - 1) / 2)
        return false;
    const int next = capacity ? capacity * 2 : 64;
    const size_t bytes = (next + 1) * sizeof(u32);
#ifdef ESP_PLATFORM
    void* p = heap_caps_realloc(location, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void* p = realloc(location, bytes);
#endif
    if (!p)
        return false;
    location = static_cast<u32*>(p);
    capacity = next;
    return true;
#endif
}
void paginate(bool entering = true, bool pinTop = false) {
    u32 i = 0, n = span();
    const u32 split = pos().resume && pos().splitChapter == pos().chapter ? pos().resume - 1 : 0;
    const u32 target = pinTop ? split : pos().offset;
    pg = 0;
    pages = 0;
    while (i < n) {
        if (pages == capacity && !growPages()) {
            pg = pages = 0;
            failedRead(Shelf);
            return;
        }
        if (i <= target)
            pg = pages;
        location[pages++] = i;
        i = layout(i, false, split);
    }
    if (pages)
        location[pages] = i;
    // A restored anchor can land on a line displaced by the footer.
    // Keep it when visible, otherwise resume from the pinned top line.
    if (pinTop && pages && pos().offset >= location[pg + 1])
        pos().offset = location[pg];
    if (entering)
        noteProgress();
}
void openBook(u32 b) {
    if (live && !live->open(b)) {
        failedRead(Shelf);
        return;
    }
    s.book = b;
    if (!pos().resume)
        pos().resume = 1;
    s.flags |= Reading;
    view = Page;
    paginate();
}
bool turn(int d) {
    if (pg + d >= 0 && pg + d < pages)
        pg += d;
    else {
        if ((d < 0 && !pos().chapter) || (d > 0 && pos().chapter + 1 >= chapters(s.book)))
            return false;
        if (live) {
            if (!live->seek(s.book, pos().chapter + d, d)) {
                if (live->atBoundary()) {
                    bool wasDone = pos().finished == books::complete;
                    noteProgress();
                    return d > 0 && !wasDone && pos().finished == books::complete;
                }
                failedRead(Page);
                return true;
            }
            pos().chapter = live->current();
        } else
            pos().chapter += d;
        pos().offset = 0;
        paginate(false);
        if (view == ReadError)
            return true;
        if (d < 0)
            pg = pages - 1;
    }
    pos().offset = location[pg];
    noteProgress();
    return true;
}
bool isMarked() {
    return pos().marked && pos().markCh == pos().chapter && pos().markAt >= location[pg] &&
           pos().markAt < location[pg + 1];
}
void bookmark() {
    pos().marked = !isMarked();
    pos().markCh = pos().chapter;
    pos().markAt = location[pg];
}
int progress(u32 b) {
    if (live)
        return live->percent(b);
    auto& p = s.pos[b];
    if (!p.resume)
        return 0;
    uint64_t at = p.offset, total = 0;
    for (u32 i = 0; i < chapters(b); i++) {
        u32 k = length(b, i);
        total += k;
        if (i < p.chapter)
            at += k;
    }
    if (p.finished)
        return 100;
    return int(100 * at / total);
}
// Align the visible ink, including the different font bearings, within the bar.
constexpr int headerRule = 86, headerCenter = headerRule / 2;
void branding(Str section = nullptr) {
    mark(32, headerCenter - 16);
    text(u"XABC", 80, headerCenter - 13, UiMedium, 210, 3);
    if (section)
        right(section, 448, headerCenter - 9);
    rule(headerRule);
}
void hero(u32 b, int y) {
    int f = measure(title(b), 3) <= 410 ? 3 : 2;
    center(title(b), y, f, 0);
    center(author(b), y + 60, 0, 1);
}
void wireless(int x, int y) {
    for (int r = 20; r >= 8; r -= 6) {
        for (int j = 0; j < r + 2; j++)
            for (int i = -j; i <= j; i++) {
                int d = i * i + j * j;
                if (d >= r * r && d < (r + 2) * (r + 2))
                    ink(x + i, y - j);
            }
    }
    rect(x - 2, y - 2, 5, 3);
    rect(x - 1, y - 3, 3, 5);
}
void shelf() {
    branding();
    wireless(377, headerCenter + 10);
    text(u"传书", 405, headerCenter - 10, UiSmall);
#ifdef __wasm__
    if (collection() && source != 2) {
        for (u32 b = 0; b < nb; ++b) {
            int y = 87 + b * 109;
            Label num;
            text(num.num(b + 1, true).v, 32, y + 45);
            text(title(b), 84, y + 22, 1, 324);
            text(author(b), 84, y + 65, 0, 295, 1);
            if (b == s.book)
                arrow(438, y + 35);
            if (position(b).resume) {
                Label pct;
                right(pct.num(progress(b)).add(u"%").v, 448, y + 65);
            }
            rule(y + 108);
        }
        return;
    }
#endif
    picture(105);
    if (source == 2) {
        center(u"书架空了", 393, 2, 2);
        center(u"轻点右上角「传书」添加 EPUB", 481, UiSmall);
        if (skipped) {
            Label n;
            center(n.num(skipped).add(u" 本未载入，请检查 /Books").v, 758, 0);
        }
        return;
    }
    hero(s.book, 353);
    int end = text(pos().resume ? u"继续阅读" : u"开始阅读", 32, 466, 0, 124, 2);
    rect(end + 13, 475, 25, 2);
    arrow(end + 38, 476);
    if (pos().resume) {
        Label q;
        if (live && !pos().finished)
            right(q.add(u"第 ").num(pos().chapter + 1).add(u" 章").v, 448, 466);
        else
            right(q.num(progress(s.book)).add(u"%").v, 448, 466);
    } else {
        Label q;
        right(q.num(chapters(s.book)).add(u" 章").v, 448, 466);
    }
    rule(514);
    for (int i = 1; i <= 2 && u32(i) < nb; i++) {
        int b = (s.book + i) % nb, y = 514 + (i - 1) * 109;
        Label num;
        text(num.num(b + 1, true).v, 32, y + 45);
        text(title(b), 84, y + 22, 1, 324);
        text(author(b), 84, y + 65, 0, 295, 1);
        arrow(438, y + 54);
        rule(y + 109);
    }
    if (source == 1)
        center(u"试读  ·  插卡后请休眠再唤醒", 758, 0);
    else if (source == 3)
        center(u"试读  ·  SD 卡暂时无法读取", 758, 0);
    else {
        Label c;
        if (nb > 3) {
            arrow(43, 767, -1);
            arrow(437, 767);
            c.num(s.book + 1).add(u" / ").num(nb);
        }
        if (skipped) {
            if (c.n)
                c.add(u"  ·  ");
            c.num(skipped).add(u" 本未载入");
        }
        if (c.n)
            center(c.v, 758, 0);
    }
}
void manage() {
    branding(u"书籍管理");
    picture(105);
    hero(selected, 353);
    if (chosenFile[0])
        center(chosenFile, 470, 0);
    rule(530);
    if (view == BookMenu) {
        center(u"删除书籍", 575, UiMedium, 2);
        rule(644);
        center(u"取消", 690, UiSmall, 3);
    } else if (view == DeleteError) {
        center(u"未能删除", 566, UiMedium, 1);
        center(u"请检查 SD 卡，重启后再试", 619, 0);
        rule(667);
        center(u"返回书架", 714, UiSmall);
    } else {
#ifdef __wasm__
        center(u"从本次预览中移除这本书？", 565, UiSmall);
        center(u"重新载入页面即可恢复", 615, 0);
#else
        center(u"从 SD 卡永久删除这本书？", 565, UiSmall);
        center(u"删除后无法恢复", 615, 0);
#endif
        rect(32, 680, 192, 76);
        rect(34, 682, 188, 72, false);
        text(u"取消", 106, 707, UiSmall);
        rect(256, 680, 192, 76);
        text(u"确认删除", 308, 707, UiSmall, 140, 0, false);
    }
}
void page() {
    int ch = pos().chapter;
    Str head = heading(s.book, ch);
#ifdef __wasm__
    if (collection() && !ch && span() == 1 && *body() == Object)
        __builtin_memcpy(screen + (showFooter() ? 0 : (H - FooterTop) / 2 * (W / 8)), body() + 2, CoverBytes);
    else
#endif
        layout(location[pg], true, location[pg + 1]);
    const int margin = pageMargin(sizes[1 + s.size]);
    if (isMarked())
        ribbon(W - margin - 21, 0, true, TextTop - 2);
    if (!showFooter() || view == Options)
        return;
    auto pct = progress(s.book);
    Label q;
    text(pg ? head : title(s.book), margin, FooterY, 0, 247);
    q.num(pg + 1).add(u" / ").num(pages).add(u"   ·   ").num(pct).add(u"%");
    right(q.v, W - margin, FooterY);
}
// A standalone old preview has no system faces to supplement its three text fonts.
int sizeCount() { return sizes == sizesOld ? 3 : TextSizes; }
constexpr int SizeLeft = 97, SizeWidth = 350;
void options() {
    page();
    __builtin_memset(screen + (MenuTop - MenuGap) * 60, 0, (H - MenuTop + MenuGap) * 60);
    rule(MenuTop, 0, W);
    rule(MenuTop + 1, 0, W);
    text(u"字号", 32, 570, UiSmall);
    int count = sizeCount();
    for (int i = 0; i < count; i++) {
        int x = SizeLeft + (2 * i + 1) * SizeWidth / (2 * count), n = sizes[i + 1];
        if (s.size == u32(i))
            rect(x - 33, 546, 66, 68);
        letter(x - n / 2, 580 - n / 2, u'字', i + 1, s.size != u32(i));
        if (selected == i + 1)
            rect(x - 21, 621, 42, 2);
    }
    rule(642);
    Str items[] = {u"书架", u"目录", isMarked() ? u"移除书签" : u"加书签", u"返回"};
    for (int i = 0; i < 4; i++) {
        int cx = 60 + i * 120, x = cx - 12;
        if (!i) {
            for (int j = 0; j < 3; j++) {
                int h = 24 - j * 3;
                rect(x + 9 * j, 695 - h, 5, h);
                rect(x + 9 * j + 2, 698 - h, 1, h - 6, false);
            }
        } else if (i == 1) {
            for (int j = 0; j < 3; j++) {
                rect(x, 671 + j * 10, 4, 3);
                rect(x + 8, 671 + j * 10, 18, 3);
            }
        } else if (i == 2)
            ribbon(x + 2, 669, isMarked());
        else {
            arrow(x, 682, -1);
            rect(x, 681, 26, 2);
        }
        text(items[i], cx - measure(items[i], UiSmall) / 2, 719, UiSmall, 114);
        if (selected == count + 1 + i)
            rect(cx - 23, 759, 46, 2);
    }
}
constexpr int Rows = 8;
void contents() {
    if (live) {
        live->headings(toc, Rows);
        if (pos().marked)
            live->headings(pos().markCh, 1);
    }
    arrow(40, 50, -1);
    text(u"目录", 72, 33, 2);
    text(title(s.book), 169, 44, 0, 276);
    rule(93);
    int n = chapters(s.book);
    ribbon(35, 120, pos().marked);
    if (pos().marked) {
        text(u"回到书签", 78, 122, UiSmall);
        text(heading(s.book, pos().markCh), 196, 125, 0, 243);
    } else
        text(u"还没有书签", 78, 125);
    rule(171);
    for (int i = 0; i < Rows && toc + i < n; i++) {
        int j = toc + i, y = 171 + i * 68;
        bool dark = selected != j;
        if (!dark)
            rect(28, y + 4, 424, 60);
        Label index;
        text(index.num(j + 1, true).v, 45, y + 25, 0, 46, 0, dark);
        text(j == 0 && front(s.book) ? u"扉页" : heading(s.book, j), 92, y + 22, 1, 330, 0, dark);
    }
    rule(717);
    Label q;
    if (toc)
        arrow(44, 757, -1);
    if (toc + Rows < n)
        arrow(436, 757);
    center(q.num(toc / Rows + 1).add(u"  /  ").num((n + Rows - 1) / Rows).v, 748, 0);
}
void linkScreen() {
    branding(u"无线传书");
    const auto& info = linkInfo;
    if (info.stage == RequestAccess) {
        char16_t suffix[5]{};
        for (int i = 0; i < 4; ++i)
            suffix[i] = info.addressEnd[i];
        wireless(240, 180);
        center(u"允许这台设备访问书架？", 220, UiLarge);
        center(u"设备 Wi-Fi 地址末四位", 316, 0);
        center(suffix, 363, 3, 5);
        center(u"允许后可查看书架、传书和删书", 475, UiSmall);
        center(u"连接断开后需重新允许", 528, 0);
        rect(32, 605, 192, 76);
        rect(34, 607, 188, 72, false);
        text(u"拒绝", 106, 632, UiSmall);
        rect(256, 605, 192, 76);
        text(u"允许", 330, 632, UiSmall, 140, 0, false);
        center(u"拒绝将关闭热点", 747, 0);
        return;
    }
    if (info.stage == Join || info.stage == Browse) {
        bool join = info.stage == Join;
        center(join ? u"扫码连接热点" : u"扫码打开传书页", 128, UiLarge, 1);
        int side = info.qr[0];
        if (side >= 21 && side <= 37) {
            int scale = 256 / side;
            int x0 = (W - side * scale) / 2, y0 = 330 - side * scale / 2;
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++) {
                    int k = side * y + x;
                    if (info.qr[1 + k / 8] & (1 << (k & 7)))
                        rect(x0 + x * scale, y0 + y * scale, scale, scale);
                }
        }
        if (join) {
            char16_t name[24]{};
            for (int k = 0; k < 23 && info.ssid[k]; k++)
                name[k] = info.ssid[k];
            center(name, 498, UiMedium, 2);
            center(u"无需密码，连上后在此点「允许」", 548, UiSmall);
            center(u"开放热点，请在可信环境使用", 614, 0);
        } else {
            center(u"http://192.168.4.1", 493, UiMedium);
            Label n;
            if (info.received)
                n.add(u"收到 ").num(info.received).add(u" 本");
            if (info.removed) {
                if (n.n)
                    n.add(u"  ·  ");
                n.add(u"删除 ").num(info.removed).add(u" 本");
            }
            center(n.n ? n.v : u"传入 EPUB 或管理书架", 548, UiSmall, 1);
            center(u"点击完成，更新书架并关闭热点", 614, 0);
        }
        center(u"闲置 5 分钟自动关闭", 651, 0);
    } else {
        picture(153);
        center(info.stage == NoCard        ? u"请先插入 SD 卡"
               : info.stage == CardError   ? u"SD 卡尚未就绪"
               : info.stage == PackedBooks ? u"正在使用整包书架"
               : info.stage == Preview     ? u"在阅读器上开启传书"
                                           : u"暂时无法传书",
               423, UiMedium);
        center(info.stage == Preview                             ? u"实机将显示临时热点和二维码"
               : info.stage == NoCard || info.stage == CardError ? u"插好卡后，请休眠再唤醒"
               : info.stage == PackedBooks                       ? u"请用读卡器更新 /Books"
                                                                 : u"请检查存储卡后重试",
               488, 0);
    }
    rule(712);
    center((info.stage == Join || info.stage == Browse) ? u"完成" : u"返回", 741, UiMedium, 5);
}
void sleepScreen() {
    center(u"XABC", 113, UiMedium, 4);
    picture(228);
    if (source == 2)
        return;
    hero(s.book, 492);
    if (pos().resume) {
        Label q;
        center(q.num(progress(s.book)).add(u"%").v, 623, 0);
    }
    rect(226, 734, 28, 2);
}
void closeToShelf() {
    view = Shelf;
    s.flags &= ~Reading;
}
void go(u32 ch, u32 off = 0) {
    if (live) {
        if (!live->seek(s.book, ch)) {
            if (!live->atBoundary())
                failedRead(Contents);
            return;
        }
        ch = live->current();
        if (off >= live->length())
            off = 0;
    }
    pos().chapter = ch;
    pos().offset = off;
    view = Page;
    paginate();
}
void menu(int choice) {
    if (choice >= 1 && choice <= sizeCount()) {
        view = Page;
        if (s.size != u32(choice - 1)) {
            s.size = choice - 1;
            // Changing type size changes the line breaks for every title.
            for (u32 b = 0; b < nb; ++b)
                if (position(b).resume)
                    position(b).resume = 1;
            paginate();
        }
        return;
    }
    choice -= sizeCount();
    if (choice == 1)
        closeToShelf();
    else if (choice == 2) {
        selected = pos().chapter;
        toc = selected / Rows * Rows;
        view = Contents;
    } else {
        if (choice == 3)
            bookmark();
        view = Page;
    }
}
void fresh() {
    s = Session{};
    s.signature = 0x58425234;
    s.library = rd(40);
    s.size = 1;
    for (u32 i = 0; i < nb; i++) {
        if (front(i))
            s.pos[i].chapter = 1;
        s.pos[i].identity = rd(entry(i));
    }
    view = Shelf;
    selected = -1;
    pg = pages = 0;
}
} // namespace
extern "C" int xb_load(const uint8_t* p, uint32_t n) {
    if (!p || ((uintptr_t)p & 1))
        return 0;
#ifndef __wasm__
    live = nullptr;
#endif
    data = p;
    if (!valid(n)) {
        data = nullptr;
        return 0;
    }
    source = 0;
    skipped = 0;
    fresh();
    return 1;
}
extern "C" void xb_transfer(const TransferInfo* info) { linkInfo = info ? *info : TransferInfo{}; }
extern "C" void xb_source(int status, unsigned omitted) {
    source = status;
    skipped = omitted;
}
#ifndef __wasm__
bool xb_load_pack(const uint8_t* p, uint32_t n) {
    // Older packs do not contain the new sizes. Keep their text and use the
    // immutable system reading faces loaded by Sticky before the optional pack.
    Face builtIn[TextSizes];
    if (sizes != sizesNew)
        return false;
    for (int i = 0; i < TextSizes; ++i)
        builtIn[i] = faces[i + 1];
    if (!xb_load(p, n))
        return false;
    if (sizes != sizesNew) {
        for (int i = 0; i < TextSizes; ++i)
            faces[i + 1] = builtIn[i];
        sizes = sizesNew;
    }
    return true;
}
void xb_attach(books::Library& library, uint32_t preferred) {
    // HTTP may have moved or removed rows. Only use the identity captured
    // before the first mutation. No stale book pointer survives a handover.
    live = &library;
    nb = library.count;
    int which = preferred ? library.find(preferred) : -1;
    s.book = which < 0 ? 0 : u32(which);
    s.flags &= HideProgress;
    s.library = 0x36425358;
    source = nb ? 0 : 2;
    skipped = library.skipped;
    view = Shelf;
    selected = -1;
    pg = pages = 0;
}
uint32_t xb_selected_key() { return live && s.book < nb ? pos().identity : 0; }
#endif
extern "C" void xb_filename(const char* name) {
    int i = 0;
    while (name && *name && i < int(books::nameCapacity)) {
        unsigned code = u8(*name++);
        if (code >= 128) {
            int more = code < 192 ? 0 : code < 224 ? 1 : code < 240 ? 2 : 3;
            code = more ? code & (63 >> more) : 0x25a1;
            while (more--) {
                if ((u8(*name) & 0xc0) != 0x80) {
                    code = 0x25a1;
                    break;
                }
                code = (code << 6) | (u8(*name++) & 63);
            }
        }
        chosenFile[i++] = code > 65535 ? 0x25a1 : char16_t(code);
    }
    chosenFile[i] = 0;
    // Retain the distinguishing edition or volume at the end of a long filename.
    if (measure(chosenFile, 0) > 416) {
        int head = 0, tail = i, width = cw(u'…', 0);
        while (head < i && width + cw(chosenFile[head], 0) <= 220)
            width += cw(chosenFile[head++], 0);
        while (tail > head && width + cw(chosenFile[tail - 1], 0) <= 416)
            width += cw(chosenFile[--tail], 0);
        chosenFile[head++] = u'…';
        while (tail <= i)
            chosenFile[head++] = chosenFile[tail++];
    }
}
extern "C" uint32_t xb_delete_key() {
    return (view == DeletePending && u32(selected) < nb) ? position(selected).identity : 0;
}
extern "C" void xb_delete_failed() {
    if (view == DeletePending)
        view = DeleteError;
}
#ifdef __wasm__
// Mutate the browser's temporary copy only. The HTML and saved reading state stay intact.
extern "C" int xb_preview_remove(uint8_t* p) {
    if (p != data || view != DeletePending || u32(selected) >= nb)
        return 0;
    if (nb == 1) {
        source = 2;
        closeToShelf();
        return 1;
    }
    xb_state();
    u32 bytes = rd(4);
    for (u32 i = entry(selected); i < entry(nb - 1); i++)
        p[i] = p[i + 20];
    p[8] = nb - 1;
    u32 c = crc(p + 48, bytes - 48);
    for (int i = 0; i < 4; i++)
        p[40 + i] = c >> (8 * i);
    if (!xb_load(p, bytes))
        return 0;
    xb_restore();
    return 1;
}
#endif
extern "C" int xb_action(int kind, int x, int y) {
    if (!data || kind < Tap || kind > Hold)
        return 0;
    bool tap = kind == Tap;
    if ((tap || kind == Hold) && ((unsigned)x >= 480 || (unsigned)y >= 800))
        return 0;
    if (view == Sleep) {
        view = prior;
        return 1;
    }
    if (kind == Standby) {
        prior = view;
        view = Sleep;
        return 1;
    }
    if (view == ReadError) {
        view = returnView;
        if (view == Shelf)
            closeToShelf();
        return 1;
    }
    if (kind == Hold) {
        if (view != Shelf || source != 0 || y < 87 || y >= (collection() ? 741 : 732) || x < 18 || x >= 462)
            return 0;
#ifndef __wasm__
        if (!live)
            return 0; // Built-in demo and standalone XB packs are read-only.
#endif
        u32 row = collection() ? (y - 87) / 109 : y < 514 ? 0 : 1 + (y - 514) / 109;
        if (row >= nb)
            return 0;
        selected = collection() ? row : (s.book + row) % nb;
        chosenFile[0] = 0;
        view = BookMenu;
        return 1;
    }
    if (view == DeletePending)
        return 0;
    if (view == BookMenu || view == ConfirmDelete || view == DeleteError) {
        if (kind == Ok || kind == Back || (tap && view == DeleteError)) {
            closeToShelf();
            return 1;
        }
        if (!tap)
            return 0;
        if (view == BookMenu) {
            if (y > 530 && y < 644 && x >= 32 && x < 448)
                view = ConfirmDelete;
            else
                closeToShelf();
        } else if (x >= 256 && x < 448 && y >= 680 && y < 756)
            view = DeletePending;
        else
            closeToShelf();
        return 1;
    }
    if (view == SendBooks) {
        const bool prompt = linkInfo.stage == RequestAccess;
        const bool button = prompt && tap && y >= 605 && y < 681;
        if (button && x >= 256 && x < 448)
            return 1; // Stay on this view. The device must still verify the displayed connection.
        if (kind == Back || kind == Ok || (tap && !prompt && y >= 700) ||
            (button && x >= 32 && x < 224)) {
            xb_transfer(nullptr);
            closeToShelf();
            return 1;
        }
        return 0;
    }
    if (kind == OpenTransfer || (tap && view == Shelf && x >= 325 && y < 87)) {
        if (view != Shelf)
            return 0;
        view = SendBooks;
        return 1;
    }
    int d = (kind == Down) - (kind == Up);
    if (view == Shelf) {
        if (source == 2)
            return 0;
        if (tap && y >= 732 && nb > 3 && !collection())
            d = x < 240 ? -1 : 1;
        if (d) {
            if (nb == 1)
                return 0;
            s.book = (s.book + nb + d) % nb;
            return 1;
        }
#ifdef __wasm__
        if (collection()) {
            if (kind == Back || (tap && (y < 87 || y >= int(87 + 109 * nb))))
                return 0;
            openBook(tap ? (y - 87) / 109 : s.book);
            return 1;
        }
#endif
        int row = tap && y >= 514 ? 1 + (y - 514) / 109 : 0;
        if (kind == Back || u32(row) >= nb || row > 2 || (tap && y < 86))
            return 0;
        openBook((s.book + row) % nb);
        return 1;
    }
    if (view == Illustration) {
        view = Page;
        return 1;
    }
    if (view == Page) {
        if (kind == Back) {
            closeToShelf();
            return 1;
        }
        if (tap && y >= FooterTop) {
            // Pin the first line unless we are reading at an explicit
            // bookmark. In that case keep its exact text on screen.
            const bool followMark = isMarked() && pos().markAt == pos().offset;
            pos().resume = location[pg] + 1;
            pos().splitChapter = pos().chapter;
            s.flags ^= HideProgress;
            paginate(true, !followMark);
            return 1;
        }
        if (tap && x >= 405 && y < 76) {
            bookmark();
            return 1;
        }
        if (tap && x >= 150 && x < 330 && live && live->hasImages()) {
            Hit hit{x, y};
            layout(location[pg], false, location[pg + 1], &hit);
            if (hit.offset != UINT32_MAX) {
                focused = hit.offset;
                view = Illustration;
                return 1;
            }
        }
        if (tap)
            d = x < 150 ? -1 : (x >= 330 ? 1 : 0);
        if (d)
            return turn(d);
        selected = tap ? -1 : sizeCount() + 4;
        view = Options;
        return 1;
    }
    if (view == Options) {
        if (kind == Back || (tap && y < MenuTop)) {
            view = Page;
            return 1;
        }
        int count = sizeCount(), items = count + 4;
        if (d) {
            selected = selected < 1 ? (d > 0 ? 1 : items) : 1 + (selected - 1 + d + items) % items;
            return 1;
        }
        if (tap && y < 642 && x < SizeLeft)
            return 0;
        int item = selected;
        if (tap)
            item = y < 642 ? min(count, 1 + (x - SizeLeft) * count / SizeWidth) : count + 1 + x / 120;
        menu(item < 1 ? items : item);
        return 1;
    }
    if (view == Contents) {
        int n = chapters(s.book);
        if (kind == Back || (tap && y < 93)) {
            view = Page;
            return 1;
        }
        if (d) {
            selected = (selected + d + n) % n;
            toc = selected / Rows * Rows;
            return 1;
        }
        if (tap && y < 171) {
            if (!pos().marked)
                return 0;
            go(pos().markCh, pos().markAt);
            return 1;
        }
        if (tap && y >= 715) {
            int j = toc + (x < 240 ? -Rows : Rows);
            if (j < 0 || j >= n)
                return 0;
            toc = j;
            selected = toc;
            return 1;
        }
        int j = tap ? toc + (y - 171) / 68 : selected;
        if (j >= n || j < 0)
            return 0;
        go(j);
        return 1;
    }
    return 0;
}
extern "C" int xb_value(int key) {
    if (!data)
        return -1;
    if (live && !nb && (key == CHAPTER || key == ANCHOR || key == CHAPTERS || key == PROGRESS))
        return 0;
    switch (key) {
    case VIEW:
        return view;
    case BOOK:
        return s.book;
    case CHAPTER:
        return pos().chapter;
    case OFFSET:
        return pages ? location[pg] : 0;
    case PAGE:
        return pg;
    case COUNT:
        return pages;
    case SIZE:
        return s.size;
    case TYPE_PIXELS:
        return sizes[s.size + 1];
    case MARK:
        return pages && isMarked();
    case BOOKS:
        return source == 2 ? 0 : nb;
    case CHAPTERS:
        return chapters(s.book);
    case END:
        return pages ? location[pg + 1] : 0;
    case LENGTH:
        return span();
    case ANCHOR:
        return pos().offset;
    case SELECT:
        return selected;
    case PROGRESS:
        return progress(s.book);
    case LIBRARY:
        return s.library;
    case FOOTER_VISIBLE:
        return showFooter();
    }
    return -1;
}
extern "C" const uint8_t* xb_draw() {
    if (!data)
        return nullptr;
    for (auto& v : screen)
        v = 0;
    switch (view) {
    case Shelf:
        shelf();
        break;
    case Page:
        page();
        break;
    case Illustration:
#ifndef __wasm__
        inspectPicture();
#endif
        break;
    case Options:
        options();
        break;
    case Contents:
        contents();
        break;
    case BookMenu:
    case ConfirmDelete:
    case DeletePending:
    case DeleteError:
        manage();
        break;
    case SendBooks:
        linkScreen();
        break;
    case ReadError:
        branding();
        picture(150);
        center(u"暂时无法读取正文", 445, UiMedium);
        center(u"请检查 SD 卡或 EPUB 文件", 508, 0);
        rule(712);
        center(u"返回", 741, UiMedium);
        break;
    case Sleep:
        sleepScreen();
        break;
    }
    return screen;
}
extern "C" uint8_t* xb_state() {
    transfer = s;
    if (live) {
        transfer.book = 0;
        for (auto& p : transfer.pos)
            p = {};
        if (nb && s.book < nb)
            transfer.pos[0] = pos();
        unsigned used = 1;
        for (unsigned b = 0; b < nb && used < PackSlots; ++b)
            if (b != s.book && (position(b).resume || position(b).marked))
                transfer.pos[used++] = position(b);
    }
    transfer.check = crc((const u8*)&transfer, sizeof(transfer) - 4);
    return (u8*)&transfer;
}
extern "C" int xb_state_size() { return sizeof(transfer); }
extern "C" int xb_restore() {
    if (!data || transfer.signature != s.signature || transfer.book >= PackSlots ||
        transfer.size >= u32(sizeCount()) || (transfer.flags & ~(Reading | HideProgress)) ||
        transfer.check != crc((const u8*)&transfer, sizeof(transfer) - 4))
        return 0;
    if (live) {
        if (!nb)
            return 0;
        int current = -1;
        bool matched = false;
        for (u32 j = 0; j < PackSlots; ++j) {
            auto& p = transfer.pos[j];
            if (!p.identity || p.marked > 1 || p.finished > books::complete)
                continue;
            int b = live->find(p.identity);
            if (b < 0)
                continue;
            position(b) = p;
            if (j == transfer.book)
                current = b;
            matched = true;
        }
        if (!matched && transfer.library != 0x36425358)
            return 0;
        s.size = transfer.size;
        s.flags = transfer.flags & HideProgress;
        s.book = current < 0 ? 0 : u32(current);
        view = Shelf;
        if (current >= 0 && (transfer.flags & Reading))
            openBook(s.book);
        return 1;
    }
    // A changed directory order or a new book must not move any reading position.
    Session next = s;
    next.size = transfer.size;
    next.flags = transfer.flags & HideProgress;
    int matches = 0;
    for (u32 b = 0; b < nb; b++) {
        for (u32 j = 0; j < PackSlots; j++) {
            const auto& p = transfer.pos[j];
            if (p.identity != rd(entry(b)) || (!p.identity && j != b))
                continue;
            if (p.chapter >= chapters(b) || p.offset >= length(b, p.chapter) ||
                p.markCh >= chapters(b) || p.markAt >= length(b, p.markCh) ||
                p.splitChapter >= chapters(b) || p.resume > length(b, p.splitChapter) || p.marked > 1 ||
                p.finished > 1)
                return 0;
            next.pos[b] = p;
            if (j == transfer.book) {
                next.book = b;
                next.flags = transfer.flags;
            }
            matches++;
            break;
        }
    }
    // An unrelated loose-library record must not mask an older pack
    // when the card also contains unreadable EPUBs.
    if (!matches)
        return 0;
    // During an incomplete scan, reserve unused slots for missing titles.
    // These offsets stay inactive until matched and validated against a book.
    u32 kept = nb;
    if (skipped && source == 0) {
        for (const auto& p : transfer.pos) {
            if (!p.identity || (!p.resume && !p.marked) || kept == PackSlots)
                continue;
            bool known = false;
            for (u32 i = 0; i < kept; ++i)
                known |= next.pos[i].identity == p.identity;
            if (!known)
                next.pos[kept++] = p;
        }
    }
    s = next;
    view = (s.flags & Reading) ? Page : Shelf;
    if (view == Page)
        paginate();
    return 1;
}
