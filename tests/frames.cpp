#include "reader.h"
#include "epub.h"
#include <cstdio>
#include <cassert>
#include <vector>
#include <fstream>
using Bytes = std::vector<uint8_t>;
void frame() { assert(fwrite(xb_draw(), 1, 48000, stdout) == 48000); }
void press(int key, int x = 0, int y = 0) { assert(xb_action(key, x, y)); }
int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream file("out/system.xb", std::ios::binary);
    Bytes system(std::istreambuf_iterator<char>(file), {});
    assert(xb_load(system.data(), system.size()));
    books::Library shelf;
    for (int mode = 0; mode < 2; mode++) {
        assert(xb_load(system.data(), system.size()));
        assert(shelf.scan(argv[1]) && shelf.count == 3 && !shelf.skipped && !shelf.reads);
        xb_attach(shelf);
        for (int book = 0; book < 3; book++) {
            frame();
            press(Ok);
            assert(xb_value(VIEW) == Page);
            // Match the offline pack's exact length percentages for this
            // pixel comparison. Firmware never calls this sweep.
            unsigned start = shelf.current();
            for (unsigned i = 0; i < shelf[book].chapters; ++i)
                assert(shelf.seek(book, i));
            assert(shelf.seek(book, start));
            assert(shelf.indexed());
            if (mode && book == 0)
                press(Tap, 220, 766);
            for (int n = 0; n < TextSizes; n++) {
                press(Tap, 240, 320);
                press(Tap, 132 + 70 * n, 581);
                while (xb_action(Up, 0, 0)) {
                }
                do {
                    frame();
                } while (xb_action(Down, 0, 0));
            }
            press(Back);
            press(Down);
        }
    }
}
