#include "history.h"
#include "reader.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#include "esp_heap_caps.h"
#else
#include <zlib.h>
#endif
namespace books {
namespace {
constexpr uint32_t format = 0x36524258;
uint32_t crc(const void* p, size_t n) {
    auto b = static_cast<const uint8_t*>(p);
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(0, b, n);
#else
    return crc32(0, b, n);
#endif
}
Position* allocate(size_t n) {
    if (!n || n > SIZE_MAX / sizeof(Position))
        return nullptr;
#ifdef ESP_PLATFORM
    return static_cast<Position*>(heap_caps_malloc(n * sizeof(Position), MALLOC_CAP_SPIRAM));
#else
    return static_cast<Position*>(malloc(n * sizeof(Position)));
#endif
}
bool valid(const Record& r) {
    return r.seq && r.inverse == ~r.seq && r.state.signature == 0x58425234 && r.state.book < 32 &&
           r.state.size < TextSizes && !(r.state.flags & ~3u) &&
           r.state.check == crc(&r.state, sizeof(Session) - 4);
}
bool contains(const Session& session, uint32_t id) {
    for (const auto& p : session.pos)
        if (p.identity == id)
            return true;
    return false;
}
// Validate the prefix and any SD-only positions before installing either.
// A rejected slot must leave the other copy available for recovery.
struct Slot {
    Record record{};
    Position* tail = nullptr;
    ~Slot() { free(tail); }

    void read(const char* path) {
        FILE* f = fopen(path, "rb");
        if (!f)
            return;
        auto& r = record;
        bool ok = fread(&r, 1, sizeof r, f) == sizeof r && valid(r);
        if (ok && r.format == format && r.count) {
            struct stat st{};
            uint64_t n = uint64_t(r.count) * sizeof(Position);
            ok = n <= SIZE_MAX && !fstat(fileno(f), &st) && uint64_t(st.st_size) == sizeof r + n &&
                 (tail = allocate(r.count)) && fread(tail, 1, n, f) == n && crc(tail, n) == r.digest;
        } else if (ok) {
            ok = (!r.format || r.format == format) && !r.count && !r.digest;
        }
        fclose(f);
        if (!ok)
            r.seq = 0;
    }
};
} // namespace
History::~History() { free(extra); }
bool History::accept(const Record& r, Position* tail, Library* shelf) {
    if (r.seq <= last.seq)
        return false;
    if (shelf && !shelf->count)
        return false;
    memcpy(xb_state(), &r.state, sizeof(Session));
    if (!xb_restore())
        return false;
    if (shelf && tail) {
        for (uint32_t i = 0; i < r.count; ++i) {
            const Position& p = tail[i];
            int slot = shelf->find(p.identity);
            if (slot >= 0 && !contains(r.state, p.identity) && p.marked <= 1 && p.finished <= complete)
                (*shelf)[slot].pos = p;
        }
    }
    free(extra);
    extra = tail;
    last = r;
    return true;
}
void History::readPair(Library* shelf, const char* const* paths) {
    Slot slots[2];
    slots[0].read(paths[0]);
    slots[1].read(paths[1]);
    int newest = slots[1].record.seq > slots[0].record.seq;
    for (int i = 0; i < 2; ++i) {
        Slot& slot = slots[newest ^ i];
        if (accept(slot.record, slot.tail, shelf)) {
            slot.tail = nullptr; // History owns the accepted tail.
            break;
        }
    }
    // A replacement library may share no titles with either record.
    if (!last.seq)
        last.seq = slots[newest].record.seq;
}
void History::restore(Library* shelf, const char* const* paths, const Record* rtc, uint32_t card,
                      const char* const* legacy) {
    if (shelf && (!shelf->count || shelf->scanError))
        return;
    if (paths) {
        readPair(shelf, paths);
        // An interrupted first PACK write can leave a truncated file. Only
        // a validated pair supersedes the original shared RESUME files.
        if (!last.seq && legacy)
            readPair(shelf, legacy);
    }
    // RTC survives deep sleep even if the card is replaced. Never persist
    // the card identifier to the removable media itself.
    if (rtc && rtc->reserved[0] == card && (!card || rtc->reserved[1] == ~card) &&
        rtc->seq > last.seq && valid(*rtc)) {
        // A newer RTC prefix can exist after a failed disk write.
        // It must not discard the previously loaded SD-only positions.
        memcpy(xb_state(), &rtc->state, sizeof(Session));
        if (xb_restore() && !paths)
            last = *rtc;
    }
}
bool History::save(Library* shelf, const char* const* paths, Record& rtc, uint32_t card) {
    if (shelf && (shelf->scanError || !shelf->count))
        return true;
    Record r{};
    r.seq = last.seq + 1;
    r.inverse = ~r.seq;
    memcpy(&r.state, xb_state(), sizeof(Session));
    r.format = format;
    Position* tail = nullptr;
    if (shelf && paths) {
        size_t capacity = 0;
        auto append = [&](const Position& p) {
            if ((!p.resume && !p.marked) || contains(r.state, p.identity))
                return true;
            if (r.count == capacity) {
                size_t n = capacity ? capacity * 2 : 16;
                auto grown = allocate(n);
                if (!grown)
                    return false;
                if (r.count)
                    memcpy(grown, tail, r.count * sizeof(Position));
                free(tail);
                tail = grown;
                capacity = n;
            }
            tail[r.count++] = p;
            return true;
        };
        bool ok = true;
        for (unsigned i = 0; i < shelf->count && ok; ++i)
            ok = append((*shelf)[i].pos);
        if (shelf->skipped) {
            for (const auto& p : last.state.pos)
                if (ok && p.identity && shelf->find(p.identity) < 0)
                    ok = append(p);
            for (unsigned i = 0; extra && i < last.count && ok; ++i)
                if (shelf->find(extra[i].identity) < 0)
                    ok = append(extra[i]);
        }
        if (!ok) {
            free(tail);
            return false;
        }
    }
    auto n = sizeof(Position) * r.count;
    r.digest = n ? crc(tail, n) : 0;
    bool unchanged = last.seq && !memcmp(&last.state, &r.state, sizeof(Session)) &&
                     last.count == r.count && last.digest == r.digest;
    // Also supersede an uncommitted RTC prefix if the reader has since
    // returned to the last on-disk position. This does not require an SD write.
    rtc = unchanged ? last : r;
    rtc.reserved[0] = card;
    rtc.reserved[1] = ~card;
    if (unchanged) {
        free(tail);
        return true;
    }
    if (paths) {
        FILE* f = fopen(paths[r.seq & 1], "wb");
        bool ok = f && fwrite(&r, 1, sizeof r, f) == sizeof r && (!n || fwrite(tail, 1, n, f) == n) &&
                  !fflush(f) && !fsync(fileno(f));
        if (f && fclose(f))
            ok = false;
        if (!ok) {
            free(tail);
            return false;
        }
    }
    free(extra);
    extra = tail;
    last = r;
    return true;
}
} // namespace books
