// Stable positions across image-only EPUB pages, legacy saves and cold boots.
#include "history.h"
#include "reader.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <zlib.h>
int main(int argc, char** argv) {
    assert(argc == 2 || argc == 3);
    std::ifstream input("out/system.xb", std::ios::binary);
    std::vector<uint8_t> sys(std::istreambuf_iterator<char>(input), {});
    books::Library shelf;
    auto boot = [&] {
        assert(xb_load(sys.data(), sys.size()));
        assert(shelf.scan(argv[1]) && shelf.count == 1 && !shelf.reads);
        xb_attach(shelf);
    };
    boot();
    if (argc == 3) {
        auto& saved = shelf[0].pos;
        // 0.8.0 did not index the nav page. Adjacent pre blocks formerly
        // produced a space, and the inline picture had no text offset.
        saved = {1, 5, 1, 7, 5, 1, 1, saved.identity, 2};
        assert(shelf.open(0) && shelf.current() == 2);
        assert(std::u16string(shelf.text()) == u"甲\n乙\n丙\n\ufffc丁 戊");
        assert(saved.offset == 7 && saved.markCh == 2 && saved.markAt == 9);
        assert(saved.splitChapter == 2 && saved.resume == 5 && saved.finished == books::illustrated);
        assert(shelf.seek(0, 0) && shelf.text()[0] == u'目');
        assert(shelf.seek(0, 1) && shelf.length() == 1 && shelf.hasHeading());
        assert(std::u16string(shelf.heading(0, 1)) == u"图一");
        saved.chapter = 1;
        saved.offset = 0;
        saved.marked = 0;
        saved.resume = 1;
        assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Page && xb_value(CHAPTER) == 1);
        auto pixels = xb_draw();
        // This area is blank on a square cover. The document's own title
        // must be visible above its only image, and tapping the image works.
        bool ink = false;
        for (int i = 36 * 60; i < 72 * 60; i++)
            ink |= pixels[i] != 0;
        assert(ink && xb_action(Tap, 240, 320) && xb_value(VIEW) == Illustration && xb_draw());
        assert(xb_action(Back, 0, 0) && xb_value(VIEW) == Page);
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 2 && xb_draw());
        auto pages = xb_value(COUNT);
        assert(pages > 0 && pages <= 4);
        for (int i = 1; i < pages; ++i) {
            int next = xb_value(END);
            assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 2 && xb_value(OFFSET) == next &&
                   xb_draw());
        }
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 3 && xb_value(END) > 0 && xb_draw());
        for (int i = 4; i <= 5; i++) {
            assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == i && xb_draw());
            assert(shelf.imageSize(0) && shelf.length() == 1 && !shelf.hasHeading());
            auto bits = shelf.image(0, {2, 2});
            assert(bits && bits[0] == 128 && bits[1] == 64);
        }
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 6 && xb_draw());
        assert(shelf.imageSize(0) && shelf.image(0, {1, 1}));
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 7 && xb_draw());
        assert(shelf.length() == 1 && shelf.hasImages() && !shelf.imageSize(0));
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 8 && xb_draw());
        assert(std::u16string(shelf.text()) == u"前\ufffc后" && !shelf.imageSize(1));
        assert(std::u16string(shelf.alternative(1)) == u"原说明");
        // Twelve inline glyphs must share a line with the prose. Scaling each
        // to the screen width would instead create twelve separate pages.
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 9 && xb_draw());
        assert(shelf.length() == 25 && xb_value(COUNT) == 1 && xb_value(END) == 25);
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 10);
        // Measure an actual black rectangle in the bitmap, including the two
        // white edge pixels. A mixed-content image must not become full-width.
        pixels = xb_draw();
        int rows = 0;
        for (int y = 80; y < 700; ++y) {
            auto row = pixels + y * 60;
            bool match = row[23] == 0 && row[36] == 0;
            for (int x = 24; x < 36; ++x)
                match &= row[x] == 255;
            rows += match;
        }
        assert(rows == 48);
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 11 && xb_draw());
        assert(shelf.imageSize(0).w == 1200 && shelf.imageSize(0).h == 1600);
        assert(xb_action(Tap, 240, 360) && xb_value(VIEW) == Illustration && xb_draw());
        assert(xb_action(Back, 0, 0) && xb_value(VIEW) == Page);
        assert(!xb_action(Down, 0, 0) && xb_value(PROGRESS) == 100);
        puts("Inline glyphs, native 96x48 bitmap and 1200x1600 page zoom OK");
        puts("Heading above lone picture, long nav, GIF, SVG wrapper, direct PNG, missing art and "
             "mixed old anchors OK");
        return 0;
    }
    assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Page && xb_value(CHAPTER) == 0);
    assert(std::u16string(shelf.heading(0, 1)) == u"初见");
    assert(std::u16string(shelf.heading(0, 3)) == u"尾声");
    assert(!shelf.idle() && shelf.reads == 1);
    assert(shelf.length() == 1 && shelf.text()[0] == 0xfffc && shelf.imageSize(0));
    assert(xb_draw() && xb_action(Tap, 240, 360) && xb_value(VIEW) == Illustration && xb_draw());
    assert(xb_action(Back, 0, 0) && xb_value(VIEW) == Page);
    // Open a new title with an illustrated cover and sleep before turning a page.
    // Restore from disk alone, just as after an unpowered cold start.
    std::string root(argv[1]), a = root + "/RESUME.A", b = root + "/RESUME.B";
    const char* paths[] = {a.c_str(), b.c_str()};
    {
        books::History initial;
        books::Record rtc{};
        assert(initial.save(&shelf, paths, rtc) && rtc.state.pos[0].finished >= 2);
        assert(xb_action(Standby, 0, 0) && xb_value(VIEW) == Sleep);
    }
    boot();
    books::History restored;
    restored.restore(&shelf, paths, nullptr);
    assert(restored.sequence() == 1 && xb_value(VIEW) == Page && xb_value(CHAPTER) == 0);
    assert(shelf.reads == 1 && xb_value(OFFSET) == 0 && xb_value(PAGE) == 0);
    puts("New title: sleep on image cover, full cover restored from SD alone OK");
    assert(!xb_action(Up, 0, 0) && xb_value(VIEW) == Page);
    assert(xb_action(Tap, 400, 360) && xb_value(VIEW) == Page && xb_value(CHAPTER) == 1);
    assert(xb_action(Tap, 90, 360) && xb_value(VIEW) == Page && xb_value(CHAPTER) == 0);
    assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 1);
    assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 2 && xb_draw());
    assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 3);
    assert(xb_action(Tap, 444, 22) && xb_value(MARK));
    assert(xb_action(Tap, 220, 788) && !xb_value(FOOTER_VISIBLE));
    assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 4 && xb_draw());
    assert(!xb_action(Down, 0, 0) && xb_value(VIEW) == Page && xb_value(PROGRESS) == 100);
    assert(xb_action(Up, 0, 0) && xb_value(CHAPTER) == 3 && xb_value(MARK));
    // Persist both new sizes through alternating SD records with no RTC.
    for (int level : {3, 4, 1}) {
        assert(xb_action(Tap, 240, 310) && xb_action(Tap, 132 + 70 * level, 580));
        books::Record rtc{};
        assert(restored.save(&shelf, paths, rtc));
        boot();
        books::History cold;
        cold.restore(&shelf, paths, nullptr);
        assert(xb_value(VIEW) == Page && xb_value(SIZE) == level);
        assert(xb_value(CHAPTER) == 3 && xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
    }
    books::Session current;
    memcpy(&current, xb_state(), sizeof current);
    auto resume = [&](const books::Session& saved) {
        boot();
        memcpy(xb_state(), &saved, sizeof saved);
        assert(xb_restore() && xb_value(VIEW) == Page && xb_value(CHAPTER) == 3);
        assert(xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
        assert(std::u16string(shelf.text()) == u"天亮了。");
    };
    resume(current);
    assert(shelf.reads == 1);
    assert(xb_action(Up, 0, 0) && xb_value(CHAPTER) == 2 && xb_draw());
    assert(xb_action(Up, 0, 0) && xb_value(CHAPTER) == 1);
    auto previous = current;
    previous.pos[0].finished = 72;
    previous.check = crc32(0, reinterpret_cast<const uint8_t*>(&previous), sizeof(previous) - 4);
    resume(previous);
    assert(shelf[0].pos.finished >= books::illustrated);
    auto old = current;
    old.library = 1234;
    auto& p = old.pos[0];
    p.chapter = p.markCh = p.splitChapter = 1;
    p.finished = 1;
    p.resume = 2;
    old.check = crc32(0, reinterpret_cast<const uint8_t*>(&old), sizeof(old) - 4);
    resume(old);
    assert(shelf[0].pos.splitChapter == 3 && shelf[0].pos.markCh == 3);
    memcpy(&current, xb_state(), sizeof current);
    resume(current);
    assert(shelf.reads == 1);
    puts("EPUB 3 nav, image cover, middle and trailing images, old marks and cold re-open OK");
}
