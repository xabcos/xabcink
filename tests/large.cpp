// Exercise the real upload and reading paths without holding a copy of the EPUB.
#include "history.h"
#include "inbox.h"
#include "reader.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
namespace fs = std::filesystem;
struct Sender {
    FILE* file;
    size_t transferred = 0;
    static int read(void* arg, uint8_t* data, size_t size) {
        auto& s = *static_cast<Sender*>(arg);
        assert(size <= inbox::chunkBytes);
        auto n = fread(data, 1, size, s.file);
        s.transferred += n;
        return n ? int(n) : -1;
    }
};
int main(int argc, char** argv) {
    assert(argc == 3);
    std::ifstream in("out/system.xb", std::ios::binary);
    std::vector<uint8_t> sys(std::istreambuf_iterator<char>(in), {});
    assert(xb_load(sys.data(), sys.size()));
    books::Library shelf;
    assert(shelf.scan(argv[1]));
    std::vector<uint8_t> block(inbox::chunkBytes);
    Sender sender{fopen(argv[2], "rb")};
    auto bytes = fs::file_size(argv[2]);
    assert(sender.file && bytes > 128 * 1024 * 1024);
    auto status =
        inbox::upload({argv[1], &shelf, block.data()}, "large.epub", bytes, 7, Sender::read, &sender);
    fclose(sender.file);
    assert(status == books::Status::Ok && shelf.count == 1 && sender.transferred == bytes);
    assert(shelf.scan(argv[1]) && shelf.count == 1 && !shelf.reads && !shelf.residentText());
    assert(shelf[0].chapters == 720);
    xb_attach(shelf);
    assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Page);
    assert(shelf.reads == 1 && shelf.current() == 0 && shelf.residentText() < 32000);
    for (int i = 0; i < 6; i++)
        assert(xb_action(Down, 0, 0) && xb_draw());
    assert(!shelf.idle() && shelf.reads == 1 && !shelf.indexed());
    assert(shelf.seek(0, 719) && shelf.reads == 2 && shelf.current() == 719 && shelf.length() > 128000);
    assert(xb_action(Back, 0, 0));
    shelf[0].pos.chapter = 718;
    shelf[0].pos.offset = 0;
    assert(xb_action(Ok, 0, 0) && xb_value(CHAPTER) == 718 && xb_value(COUNT) > 8192);
    for (int level : {1, TextSizes - 1}) {
        if (level != 1) {
            assert(xb_action(Back, 0, 0));
            shelf[0].pos.offset = 0;
            assert(xb_action(Ok, 0, 0) && xb_value(CHAPTER) == 718);
            assert(xb_action(Tap, 240, 270) && xb_action(Tap, 132 + 70 * level, 580));
        }
        assert(!xb_value(OFFSET) && xb_value(VIEW) == Page);
        const int pages = xb_value(COUNT);
        if (level == TextSizes - 1)
            assert(xb_value(TYPE_PIXELS) == 64 && pages > 16384);
        for (int i = 1; i < pages; ++i) {
            int end = xb_value(END);
            assert(xb_action(Down, 0, 0) && xb_value(OFFSET) == end);
        }
        assert(xb_value(END) == xb_value(LENGTH) && xb_draw());
        assert(xb_action(Down, 0, 0) && xb_value(CHAPTER) == 719 && xb_value(OFFSET) == 0);
        assert(xb_action(Up, 0, 0) && xb_value(PAGE) == pages - 1 && xb_draw());
        assert(xb_value(CHAPTER) == 718 && xb_value(END) == xb_value(LENGTH));
        printf("Single chapter %d px, %d pages, forward and backward across boundary OK\n",
               xb_value(TYPE_PIXELS), pages);
    }
    size_t total = 0, peak = 0;
    for (unsigned i = 0; i < shelf[0].chapters; i++) {
        assert(shelf.seek(0, i) && shelf.current() == i);
        peak = std::max(peak, shelf.residentText());
        total += shelf.residentText();
    }
    assert(total > 3 * 1024 * 1024 && peak < total / 3);
    assert(shelf.indexed());
    // Revisit every chapter in reverse, comparing the running prefix to exact counts.
    size_t before = total;
    shelf[0].pos.offset = 0;
    for (unsigned i = shelf[0].chapters; i--;) {
        assert(shelf.seek(0, i));
        before -= shelf.residentText();
        assert(shelf.percent(0) == int(100 * before / total));
    }
    assert(!before);
    shelf.close();
    assert(!shelf.residentText());
    assert(shelf.erase(0, shelf[0].pos.identity) == books::Status::Ok && fs::is_empty(argv[1]));
    printf("Streamed %zu bytes, 720 chapters, UTF-16 payload %zu B, largest chapter %zu B, first 6 "
           "turns read one chapter OK\n",
           sender.transferred, total, peak);
}
