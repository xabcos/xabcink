// Export the lazy reader's output for comparison with the independent Python parser.
#include "epub.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
using Bytes = std::vector<uint8_t>;
int main(int argc, char** argv) {
    assert(argc >= 2);
    books::Library shelf;
    assert(shelf.scan(argv[1]) && !shelf.reads && !shelf.residentText());
    Bytes dest(48 + 20 * shelf.count);
    auto field = [&](size_t at, uint32_t n) { memcpy(dest.data() + at, &n, sizeof n); };
    auto string = [&](const char16_t* s) {
        auto offset = dest.size();
        auto p = reinterpret_cast<const uint8_t*>(s);
        dest.insert(dest.end(), p, p + (std::char_traits<char16_t>::length(s) + 1) * 2);
        return offset;
    };
    field(8, shelf.count);
    unsigned chars = 0, chapters = 0;
    for (unsigned b = 0; b < shelf.count; ++b) {
        auto& book = shelf[b];
        auto at = 48 + b * 20;
        field(at + 4, string(book.title));
        field(at + 8, string(book.author));
        assert(shelf.open(b));
        auto table = dest.size();
        dest.resize(table + 12 * book.chapters);
        field(at + 16, table);
        unsigned n = 0;
        for (unsigned c = 0; c < book.chapters; ++c) {
            if (!shelf.seek(b, c)) {
                assert(shelf.atBoundary());
                break;
            }
            c = shelf.current();
            field(table + 12 * n, string(shelf.heading(b, c)));
            field(table + 12 * n + 4, string(shelf.text()));
            field(table + 12 * n + 8, shelf.length());
            chars += shelf.length();
            ++n;
        }
        field(at + 12, n);
        chapters += n;
        shelf.close();
    }
    printf("Imported %u books, %u skipped, %u chapters, %u UTF-16 units\n", shelf.count, shelf.skipped,
           chapters, chars);
    if (argc > 2) {
        std::ofstream out(argv[2], std::ios::binary);
        out.write(reinterpret_cast<const char*>(dest.data()), dest.size());
    }
}
