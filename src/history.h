#pragma once
#include "epub.h"

namespace books {
// The RTC prefix remains exactly the same size as in 0.5. Extra visited
// titles are stored only on SD, in the same alternating file as the prefix.
struct Session {
    uint32_t signature, library, book, size, flags;
    Position pos[32];
    uint32_t check;
};
struct Record {
    uint32_t seq, inverse;
    Session state;
    uint32_t format, count, digest, reserved[5];
};
static_assert(sizeof(Session) == 1048 && sizeof(Record) == 1088);

class History {
    Record last{};
    Position* extra = nullptr;
    void readPair(Library*, const char* const* paths);
    bool accept(const Record&, Position*, Library*);

  public:
    History() = default;
    History(const History&) = delete;
    History& operator=(const History&) = delete;
    ~History();
    uint32_t sequence() const { return last.seq; }
    void restore(Library* shelf, const char* const* paths, const Record* rtc,
                 uint32_t card = 0, const char* const* legacy = nullptr);
    bool save(Library* shelf, const char* const* paths, Record& rtc, uint32_t card = 0);
};
} // namespace books
