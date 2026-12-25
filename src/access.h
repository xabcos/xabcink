#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

namespace transfer {
// The Wi-Fi callback changes the connection even if both events occur between
// two screen refreshes. Only a physical approval of the displayed connection
// can set the permission bit. A subsequent connection always starts locked.
class Access {
    static constexpr uint32_t Joined = 1, Approved = 2, Step = 4;
    std::atomic<uint32_t> state{0};
    // Only the serialized Wi-Fi event loop touches this address. All other
    // tasks, including the UI on shutdown, use the atomic state alone.
    uint8_t station[6]{};

  public:
    void joined(const uint8_t (&address)[6]) {
        std::memcpy(station, address, sizeof station);
        connected();
    }
    void departed(const uint8_t (&address)[6]) {
        if (std::memcmp(station, address, sizeof station) == 0)
            disconnected();
    }
    void connected() {
        auto old = state.load();
        while (!state.compare_exchange_weak(old, ((old & ~(Step - 1)) + Step) | Joined)) {
        }
    }
    void disconnected() { state.fetch_and(~(Step - 1)); }
    uint32_t pending() const {
        auto now = state.load();
        return (now & (Joined | Approved)) == Joined ? now : 0;
    }
    bool allow(uint32_t displayed) {
        return (displayed & (Joined | Approved)) == Joined &&
               state.compare_exchange_strong(displayed, displayed | Approved);
    }
    bool authorized() const { return (state.load() & Approved) != 0; }
};
} // namespace transfer
