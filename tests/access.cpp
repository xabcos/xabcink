#include "access.h"
#include <thread>
#include <atomic>
#include <cassert>
#include <cstdio>
// Race an approval of A against reassociation with B, even when the second
// association is established before the UI learns of the disconnection.
int main() {
    transfer::Access current;
    const uint8_t a[] = {2, 0, 0, 4, 0xa7, 0x9c}, b[] = {2, 0, 0, 5, 0xa7, 0x9c};
    current.joined(a);
    assert(current.allow(current.pending()));
    current.departed(b);
    assert(current.authorized());
    current.departed(a);
    assert(!current.authorized());
    current.joined(a);
    auto former = current.pending();
    current.joined(b);
    current.departed(a);
    assert(!current.allow(former) && current.allow(current.pending()));
    current.departed(b);
    assert(!current.authorized());
    std::atomic<int> start{0}, done{0};
    std::atomic<unsigned> stale{0};
    constexpr int rounds = 20000;
    std::thread wifi([&] {
        for (int i = 1; i <= rounds; ++i) {
            while (start.load() < i)
                std::this_thread::yield();
            current.disconnected();
            current.connected();
            done.store(i);
        }
    });
    std::thread screen([&] {
        for (int i = 1; i <= rounds; ++i) {
            current.connected();
            auto shown = current.pending();
            assert(shown && !current.authorized());
            start.store(i);
            if (i % 2)
                std::this_thread::yield();
            if (!current.allow(shown))
                stale++;
            while (done.load() < i)
                std::this_thread::yield();
            assert(!current.authorized() && !current.allow(shown));
            auto fresh = current.pending();
            assert(fresh && fresh != shown && current.allow(fresh) && current.authorized());
            assert(!current.allow(fresh));
            current.disconnected();
            assert(!current.authorized());
        }
    });
    wifi.join();
    screen.join();
    printf("%d reconnect races, %u already stale taps rejected, zero grants inherited\n", rounds,
           stale.load());
}
