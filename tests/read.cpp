#include "reader.h"
#include "history.h"
#include <random>
#include <zlib.h>
#include <cassert>
#include <cstdio>
#include <chrono>
#include <vector>
#include <fstream>
#include <cstring>
using Bytes = std::vector<uint8_t>;
int v(int k) { return xb_value(k); }
void tap(int x, int y) { assert(xb_action(Tap, x, y)); }
bool key(int k) { return xb_action(k, 0, 0); }
void dump(const char* name) {
    auto f = fopen(name, "wb");
    assert(f);
    fprintf(f, "P4\n480 800\n");
    assert(fwrite(xb_draw(), 1, 48000, f) == 48000);
    fclose(f);
}
Bytes state() {
    auto begin = xb_state();
    return Bytes(begin, begin + xb_state_size());
}
bool restore(const Bytes& d) {
    memcpy(xb_state(), d.data(), d.size());
    return xb_restore();
}
void size(int i) {
    tap(240, 270);
    assert(v(VIEW) == Options);
    tap(132 + i * 70, 579);
    constexpr int pixels[] = {24, 32, 36, 48, 64};
    assert(v(VIEW) == Page && v(SIZE) == i && v(TYPE_PIXELS) == pixels[i]);
}
void checkSizes() {
    // Open with a key, walk all five samples and confirm the last one.
    assert(key(Ok) && v(VIEW) == Options);
    for (int i = 1; i <= TextSizes; ++i)
        assert(key(Down) && v(SELECT) == i);
    assert(key(Ok) && v(VIEW) == Page && v(SIZE) == TextSizes - 1);
    const auto saved = state();
    size(1);
    assert(restore(saved) && v(SIZE) == TextSizes - 1);
    tap(240, 300);
    assert(!xb_action(Tap, 96, 580) && v(VIEW) == Options);
    tap(97, 580);
    assert(v(SIZE) == 0);
    tap(240, 300);
    tap(479, 580);
    assert(v(SIZE) == TextSizes - 1);
    size(1);
}
// The old reading anchor can fall on the last line after a resize. If
// turning the footer back on displaces that line, keep the visible top.
void checkReflow() {
    assert(key(Up) && v(BOOK) == 2 && key(Ok));
    size(4);
    assert(key(Down) && !v(CHAPTER));
    const int anchor = v(ANCHOR);
    tap(240, 780);
    size(0);
    size(4);
    assert(v(ANCHOR) == anchor && v(OFFSET) == 0 && anchor < v(END));
    tap(444, 20);
    assert(v(MARK));
    tap(240, 780);
    assert(v(FOOTER_VISIBLE) && v(OFFSET) == 0 && v(END) == anchor && v(MARK));
    const auto current = state();
    assert(key(Down) && v(OFFSET) == anchor);
    assert(restore(current) && v(OFFSET) == 0 && v(MARK));
    puts("Footer after resize keeps the first line and bookmark through restore OK");
}
// Replay a deterministic mixture of actions on the three original stories.
// Check the saved bookmark itself, even if it has moved to the adjacent page.
void checkInteractions(const Bytes& sample) {
    auto load = [&] { return xb_load(sample.data(), sample.size()); };
    auto session = [] {
        books::Session s{};
        assert(xb_state_size() == sizeof s);
        memcpy(&s, xb_state(), sizeof s);
        return s;
    };
    assert(load() && key(Ok));
    std::mt19937 random(77191);
    for (int i = 0; i < 20000; ++i) {
        int start = v(OFFSET), end = v(END), anchor = v(ANCHOR), chapter = v(CHAPTER);
        int book = v(BOOK), mark = v(MARK), footer = v(FOOTER_VISIBLE);
        assert(v(VIEW) == Page && start <= anchor && anchor < end && end <= v(LENGTH));
        assert(v(PAGE) >= 0 && v(PAGE) < v(COUNT) && xb_draw());
        switch (random() % 10) {
        case 0:
        case 2:
            if (key(Down) && v(CHAPTER) == chapter)
                assert(v(OFFSET) == end);
            break;
        case 1:
            if (key(Up) && v(CHAPTER) == chapter)
                assert(v(END) == start);
            break;
        case 3:
            size(random() % TextSizes);
            assert(v(ANCHOR) == anchor && v(CHAPTER) == chapter);
            break;
        case 4: {
            const auto a = session().pos[book];
            const int x = random() % 480;
            tap(x, 744 + random() % 56);
            assert(v(FOOTER_VISIBLE) != footer);
            const auto b = session().pos[book];
            assert(a.marked == b.marked && a.markCh == b.markCh && a.markAt == b.markAt);
            if (v(OFFSET) != start)
                assert(mark && a.markAt == uint32_t(anchor) && v(ANCHOR) == anchor && v(MARK));
            break;
        }
        case 5:
            tap(445, 25);
            assert(v(MARK) != mark);
            break;
        case 6: {
            const auto saved = state();
            assert(load() && restore(saved) && v(ANCHOR) == anchor && v(CHAPTER) == chapter);
            assert(v(BOOK) == book && v(MARK) == mark && v(FOOTER_VISIBLE) == footer);
            break;
        }
        case 7:
            assert(key(Standby) && v(VIEW) == Sleep && xb_draw() && key(Ok));
            assert(v(OFFSET) == start && v(ANCHOR) == anchor);
            break;
        case 8:
            assert(key(Back) && v(VIEW) == Shelf && key(Down) && key(Ok));
            break;
        case 9:
            tap(220, 220);
            tap(180, 710);
            assert(v(VIEW) == Contents && xb_draw() && key(Back));
            if (v(VIEW) == Options)
                assert(key(Back));
            break;
        }
    }
    puts("20000 reading actions with reflow, resume, bookmark and page boundary checks OK");
}
void checkLegacyPack(const Bytes& system) {
    // Old packs can omit every character of the body from their two title faces.
    // Empty glyphs here make an accidental fallback to those faces visible.
    uint32_t first;
    memcpy(&first, system.data() + 16, 4);
    assert(first >= 16384 && first <= system.size());
    for (uint32_t format : {0, 1}) {
        Bytes old(system.begin(), system.begin() + first - 16384);
        auto field = [&](size_t at, uint32_t value) { memcpy(old.data() + at, &value, 4); };
        field(44, format);
        int i = 0;
        for (unsigned n : {18, 22, 26, 30, 33, 42}) {
            const size_t offset = old.size();
            const unsigned stride = format ? n : (n + 7) & ~7u;
            old.resize(offset + 10 + (n * stride + 7) / 8);
            field(16 + 4 * i++, offset);
            field(offset, 1);
            field(offset + 4, n);
            field(offset + 8, 0x25a1);
        }
        field(4, old.size());
        field(40, crc32(0, old.data() + 48, old.size() - 48));
        assert(xb_load(old.data(), old.size()) && key(Ok));
        tap(240, 300);
        tap(430, 580);
        assert(v(SIZE) == 2);
        for (int level = 0; level < TextSizes; ++level) {
            assert(xb_load(system.data(), system.size()) && key(Ok));
            size(level);
            const auto data = xb_draw();
            const Bytes expected(data + 112 * 60, data + 744 * 60);
            assert(xb_load(system.data(), system.size()) && xb_load_pack(old.data(), old.size()));
            assert(key(Ok));
            size(level);
            assert(!memcmp(expected.data(), xb_draw() + 112 * 60, expected.size()));
        }
    }
    puts("Legacy padded and packed titles, standalone and all five SD sizes OK");
}
void checkFooter(bool demo) {
    assert(v(FOOTER_VISIBLE) && v(VIEW) == Page);
    const int end = v(END);
    const auto normal = xb_draw();
    const Bytes base(normal, normal + 48000);
    tap(0, 744);
    assert(!v(FOOTER_VISIBLE) && v(VIEW) == Page && v(OFFSET) == 0 && v(END) >= end);
    const auto full = xb_draw();
    // The menu and arrows must not take precedence along the bottom edge.
    assert(memcmp(base.data(), full, 710 * 60) == 0);
    for (int y = 788; y < 800; y++)
        for (int x = 0; x < 60; x++)
            assert(!full[y * 60 + x]);
    if (demo) {
        assert(v(END) > end);
        dump("out/full.pbm");
    }
    auto saved = state();
    tap(479, 799);
    assert(v(FOOTER_VISIBLE) && v(END) == end && memcmp(base.data(), xb_draw(), 48000) == 0);
    assert(restore(saved) && !v(FOOTER_VISIBLE));
    assert(key(Standby) && key(Ok) && !v(FOOTER_VISIBLE));
    assert(key(Back) && v(VIEW) == Shelf);
    tap(100, 569);
    assert(v(BOOK) == 1 && !v(FOOTER_VISIBLE));
    assert(key(Back) && key(Up) && key(Ok) && v(BOOK) == 0 && !v(FOOTER_VISIBLE));
    tap(240, 765);
    assert(v(FOOTER_VISIBLE) && v(OFFSET) == 0);
}
void readAll(bool visible) {
    int total = 0, chars = 0;
    auto start = std::chrono::steady_clock::now();
    for (int b = 0; b < v(BOOKS); b++) {
        while (v(BOOK) != b)
            assert(key(Down));
        assert(key(Ok));
        if (b == 0 && !visible)
            tap(231, 780);
        assert(v(FOOTER_VISIBLE) == visible);
        for (int n = 0; n < TextSizes; n++) {
            size(n);
            while (key(Up)) {
            }
            assert(v(CHAPTER) == 0 && v(OFFSET) == 0);
            int c = 0, prev = 0;
            for (;;) {
                assert(v(OFFSET) == prev && v(CHAPTER) == c);
                assert(v(END) > v(OFFSET) && v(END) <= v(LENGTH));
                assert(v(END) - v(OFFSET) < 600);
                if (n == 1)
                    chars += v(END) - v(OFFSET);
                prev = v(END);
                auto frame = xb_draw();
                int dots = 0;
                for (int i = 0; i < 48000; i++)
                    dots += frame[i] != 0;
                assert(dots > 0);
                // Even the widest 36 px lines leave six white pixels on
                // both sides. Other sizes have a larger optical margin.
                for (int y = 0; y < 800; ++y) {
                    assert(!(frame[y * 60] & 0xfc));
                    assert(!(frame[y * 60 + 59] & 0x3f));
                }
                assert(v(FOOTER_VISIBLE) == visible);
                if (!visible) {
                    for (int index = 788 * 60; index < 48000; index++)
                        assert(frame[index] == 0);
                } else {
                    for (int index = 744 * 60; index < 764 * 60; ++index)
                        assert(!frame[index]);
                    int footerInk = 0;
                    for (int index = 764 * 60; index < 782 * 60; index++)
                        footerInk += frame[index] != 0;
                    assert(footerInk > 0);
                }
                total++;
                if (v(PAGE) + 1 == v(COUNT)) {
                    assert(v(END) == v(LENGTH));
                    c++;
                    prev = 0;
                }
                if (!key(Down))
                    break;
                int next = v(OFFSET), chapter = v(CHAPTER);
                assert(key(Up));
                assert(key(Down));
                assert(v(OFFSET) == next && v(CHAPTER) == chapter);
            }
            assert(c == v(CHAPTERS) && v(PROGRESS) == 100);
        }
        assert(key(Back));
    }
    auto dur =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    printf("%s ", visible ? "progress" : "full-screen");
    printf("%d books, %d UTF-16 units, %d pages across all sizes, %.1f ms incl. drawing, validation & "
           "navigation\n",
           v(BOOKS), chars, total, dur);
}
int main(int argc, char** argv) {
    assert(argc > 1);
    std::ifstream in(argv[1], std::ios::binary);
    Bytes buf(std::istreambuf_iterator<char>(in), {});
    auto load = [&]() { return xb_load(buf.data(), buf.size()); };
    if (argc > 2) {
        checkLegacyPack(buf);
        assert(load());
        checkReflow();
        checkInteractions(buf);
    }
    assert(!xb_load(buf.data(), buf.size() / 2));
    buf[buf.size() - 33] ^= 4;
    assert(!load());
    buf[buf.size() - 33] ^= 4;
    // A corrupt index is invalid even when the pack has a fresh checksum.
    if (buf[44] >= 2) {
        auto bad = buf;
        uint32_t first;
        memcpy(&first, bad.data() + 16, 4);
        assert(first >= 16384 && first < bad.size());
        bad[first - 16384 + 2] = 1;
        uint32_t sum = crc32(0, bad.data() + 48, bad.size() - 48);
        memcpy(bad.data() + 40, &sum, 4);
        assert(!xb_load(bad.data(), bad.size()));
        first = 48;
        memcpy(bad.data() + 16, &first, 4);
        assert(!xb_load(bad.data(), bad.size()));
    }
    if (buf[44] == 3) {
        // Test compressed tables with a valid file checksum but invalid offsets.
        for (unsigned face : {1, 2, 4, 5}) {
            auto bad = buf;
            uint32_t p, start;
            memcpy(&p, bad.data() + 16 + 4 * face, 4);
            memcpy(&start, bad.data() + p + 8, 4);
            // Collapse the first glyph, then push its end past the file.
            for (uint32_t end : {start, uint32_t(bad.size())}) {
                memcpy(bad.data() + p + 12, &end, 4);
                uint32_t sum = crc32(0, bad.data() + 48, bad.size() - 48);
                memcpy(bad.data() + 40, &sum, 4);
                assert(!xb_load(bad.data(), bad.size()));
            }
        }
    }
    assert(load());
    assert(v(VIEW) == Shelf);
    if (argc > 2)
        dump("out/shelf.pbm");
    tap(230, 212);
    if (argc > 2)
        dump("out/read.pbm");
    checkSizes();
    checkFooter(argc > 2);
    assert(v(VIEW) == Page && key(Down));
    int anchor = v(OFFSET), ch = v(CHAPTER);
    assert(anchor > 0);
    if (argc > 2)
        dump("out/page.pbm");
    tap(425, 31);
    assert(v(MARK) == 1);
    tap(37, 768);
    assert(!v(FOOTER_VISIBLE) && v(OFFSET) == anchor && v(MARK));
    auto full = state();
    const int boundary = v(END);
    if (key(Down)) {
        if (v(CHAPTER) == ch)
            assert(v(OFFSET) == boundary);
        assert(key(Up));
        assert(v(OFFSET) == anchor && v(CHAPTER) == ch && v(MARK));
    }
    assert(load() && restore(full) && !v(FOOTER_VISIBLE) && v(OFFSET) == anchor && v(MARK));
    assert(key(Up) && v(END) == anchor && key(Down) && v(OFFSET) == anchor);
    for (int n : {4, 3, 2, 0, 1}) {
        size(n);
        assert(!v(FOOTER_VISIBLE) && v(ANCHOR) == anchor && v(OFFSET) <= anchor && v(END) > anchor &&
               v(MARK));
    }
    tap(429, 765);
    assert(v(FOOTER_VISIBLE) && v(ANCHOR) == anchor && v(MARK));
    for (int n : {4, 3, 2, 0, 1}) {
        size(n);
        assert(v(ANCHOR) == anchor && v(OFFSET) <= anchor && v(END) > anchor && v(MARK));
    }
    assert(key(Standby) && v(VIEW) == Sleep);
    if (argc > 2)
        dump("out/sleep.pbm");
    assert(key(Ok) && v(VIEW) == Page && v(ANCHOR) == anchor);
    auto saved = state();
    assert(key(Back));
    assert(load());
    assert(restore(saved));
    assert(v(VIEW) == Page && v(ANCHOR) == anchor && v(MARK));
    // Reorder the shelf, then remove an unrelated book.
    Bytes moved = buf;
    for (int j = 0; j < 20; j++)
        std::swap(moved[48 + j], moved[68 + j]);
    moved[8] = 2;
    uint32_t sum = crc32(0, moved.data() + 48, moved.size() - 48);
    memcpy(moved.data() + 40, &sum, 4);
    assert(xb_load(moved.data(), moved.size()) && restore(saved));
    assert(v(BOOK) == 1 && v(ANCHOR) == anchor && v(MARK));
    auto reduced = state();
    assert(load() && restore(reduced) && v(BOOK) == 0 && v(ANCHOR) == anchor && v(MARK));
    saved[42] ^= 1;
    assert(!restore(saved));
    tap(240, 327);
    auto menu = xb_draw();
    for (int i = 511 * 60; i < 523 * 60; ++i)
        assert(!menu[i]);
    if (argc > 2)
        dump("out/menu.pbm");
    tap(180, 727);
    assert(v(VIEW) == Contents);
    if (argc > 2)
        dump("out/toc.pbm");
    tap(100, 193);
    assert(v(CHAPTER) == 0 && v(OFFSET) == 0);
    tap(240, 333);
    tap(180, 720);
    tap(120, 126);
    assert(v(ANCHOR) == anchor && v(CHAPTER) == ch && v(MARK));
    tap(240, 400);
    tap(312, 710);
    assert(!v(MARK));
    tap(240, 400);
    tap(33, 708);
    assert(v(VIEW) == Shelf);
    assert(key(Ok) && v(ANCHOR) == anchor);
    assert(load());
    readAll(true);
    assert(load());
    readAll(false);
}
