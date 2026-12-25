#pragma once
#include <stddef.h>
#include <stdint.h>
#include "illustration.h"

namespace books {
constexpr size_t nameCapacity = 256; // ESP-IDF dirent::d_name includes the terminator.
enum class Status { Ok, Invalid, Full, Duplicate, Disk, Interrupted, Changed };

// The 32-byte layout is shared with XABC 0.1–0.5 and the standalone preview.
// 0/1 used text chapter ordinals. 2..102 used the old text-only spine.
// 103..203 include images and every supported entry in the original spine.
constexpr unsigned illustrated = 103, complete = illustrated + 100;
struct Position {
    uint32_t chapter, offset, markCh, markAt, resume;
    uint16_t marked, splitChapter;
    uint32_t identity, finished;
};
static_assert(sizeof(Position) == 32);

struct Book {
    char* name;
    char16_t *title, *author;
    Position pos;
    uint32_t bytes, modified, chapters;
    bool cached;
};
struct Index;

// All variable-size storage lives in PSRAM on Sticky. Only the open title
// has a chapter table, and only the current chapter needs a text buffer.
class Library {
    Book* rows = nullptr;
    size_t capacity = 0;
    char folder[80]{}, storage[80]{};
    Index* index = nullptr;
    unsigned cursor = 0;
    bool reserve();
    Status inspect(const char* path, const char* name, Book& item, bool cached);
    bool load(unsigned chapter, int direction);
    void forget(uint32_t identity);

  public:
    unsigned count = 0, skipped = 0, hits = 0;
    bool scanError = false;
    Library() = default;
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    ~Library();
    Book& operator[](unsigned i) { return rows[i]; }
    const Book& operator[](unsigned i) const { return rows[i]; }
    bool scan(const char* dir, const char* cacheDir = nullptr);
    int find(uint32_t identity) const;
    Status publish(const char* temporary, const char* path, const char* name);
    Status erase(unsigned slot, uint32_t expected);
    bool describe(unsigned slot, const char* ticket, char* out, size_t cap) const;
    bool open(unsigned book);
    bool seek(unsigned book, unsigned chapter, int direction = 1);
    void close();
    const char16_t* heading(unsigned book, unsigned chapter) const;
    const char16_t* text() const;
    uint32_t length() const;
    uint32_t current() const;
    bool hasHeading() const;
    bool hasImages() const;
    art::Size imageSize(uint32_t offset) const;
    const uint8_t* image(uint32_t offset, art::Size size);
    const char16_t* alternative(uint32_t offset) const;
    int percent(unsigned book) const;
    bool idle();
    void headings(unsigned first, unsigned count);
    bool last() const;
    bool atBoundary() const;
    bool indexed() const;
    size_t residentText() const;
    unsigned reads = 0;
};
} // namespace books
