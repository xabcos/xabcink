#include "reader.h"
#include "refresh.h"
#include "epub.h"
#include <cstdio>
#include <cassert>
#include <cstring>
#include <vector>
#include <fstream>
#include <algorithm>
using Bytes = std::vector<uint8_t>;
int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream file("out/system.xb", std::ios::binary);
    Bytes system(std::istreambuf_iterator<char>(file), {});
    assert(xb_load(system.data(), system.size()));
    Bytes prior(48000);
    books::Library shelf;
    for (int mode = 0; mode < 2; mode++)
        for (int size = 0; size < TextSizes; size++) {
            assert(xb_load(system.data(), system.size()));
            assert(shelf.scan(argv[1]) && shelf.count);
            xb_attach(shelf);
            std::vector<unsigned> intervals, deltas;
            unsigned full = 0, old = 0, pages = 0, skipped = 0;
            for (unsigned b = 0; b < shelf.count; b++) {
                assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Page);
                assert(!shelf.idle());
                if (mode && b == 0)
                    assert(xb_action(Tap, 220, 766));
                assert(xb_action(Tap, 240, 320) && xb_action(Tap, 132 + 70 * size, 581));
                assert(xb_value(SIZE) == size);
                ink::Schedule s;
                s.finish(ink::Update::Full, 0, true);
                memcpy(prior.data(), xb_draw(), 48000);
                unsigned n = 0;
                while (xb_action(Down, 0, 0)) {
                    const auto frame = xb_draw();
                    unsigned diff = ink::difference(frame, prior.data());
                    deltas.push_back(diff);
                    auto update = s.next(diff);
                    ++pages;
                    if (update == ink::Update::None)
                        ++skipped;
                    if (update == ink::Update::Full) {
                        full++;
                        intervals.push_back(s.count() + 1);
                    }
                    s.finish(update, diff, true);
                    if (++n % 6 == 0)
                        ++old;
                    memcpy(prior.data(), frame, 48000);
                }
                assert(xb_action(Back, 0, 0));
                if (b + 1 < shelf.count)
                    assert(xb_action(Down, 0, 0));
            }
            if (!intervals.empty()) {
                std::sort(intervals.begin(), intervals.end());
                std::sort(deltas.begin(), deltas.end());
                printf("mode %d size %d turns %u old %u full %u skipped %u interval %u/%u/%u median "
                       "delta %u\n",
                       mode, size, pages, old, full, skipped, intervals.front(),
                       intervals[intervals.size() / 2], intervals.back(), deltas[deltas.size() / 2]);
            }
        }
}
