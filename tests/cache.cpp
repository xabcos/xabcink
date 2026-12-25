#include "history.h"
#include "card_paths.h"
#include "reader.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstring>
#include <zlib.h>
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
Bytes readAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
void writeAll(const fs::path& p, const Bytes& b) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), b.size());
    assert(f.good());
}
int main(int argc, char** argv) {
    assert(argc == 2 || argc == 3);
    fs::path root(argv[1]), books = root / "Books", cache = root / "XABCINK";
    const fs::path legacyDir = root / "XABCBOOK";
    auto selected = [&] { return fs::path(books::cardPath(cache.c_str(), legacyDir.c_str())); };
    assert(selected() == cache);
    fs::create_directory(legacyDir);
    assert(selected() == legacyDir);
    fs::create_directory(books);
    fs::create_directory(cache);
    assert(selected() == cache);
    fs::remove(legacyDir);
    auto sys = readAll("out/system.xb");
    assert(xb_load(sys.data(), sys.size()));
    books::Library shelf;
    auto scan = [&](unsigned count, unsigned hits, unsigned skipped = 0) {
        assert(shelf.scan(books.c_str(), cache.c_str()));
        assert(!shelf.scanError && shelf.count == count && shelf.hits == hits &&
               shelf.skipped == skipped);
        assert(!shelf.reads && !shelf.residentText());
        xb_attach(shelf);
    };
    auto warm = [&] {
        unsigned n = 0;
        while (shelf.idle())
            assert(++n <= shelf.count);
        assert(!shelf.reads && !shelf.residentText());
    };
    auto a = books / "a.epub";
    if (argc == 3) {
        int i = 0;
        for (auto& f : fs::directory_iterator(argv[2]))
            if (f.path().extension() == ".epub")
                fs::create_symlink(fs::absolute(f.path()), books / (std::to_string(++i) + ".epub"));
        assert(i == 3);
        scan(3, 0);
        warm();
        scan(3, 3);
        auto id = shelf[0].pos.identity;
        assert(shelf.open(0));
        std::u16string title(shelf[0].title), content(shelf.text());
        fs::rename(books / "1.epub", books / "4.epub");
        scan(3, 3);
        assert(shelf.find(id) == 2 && title == shelf[2].title && shelf.open(2) &&
               content == shelf.text());
        fs::remove(books / "2.epub");
        scan(2, 2);
        fs::copy_file("out/companion.epub", books / "2.epub");
        scan(3, 2);
        warm();
        scan(3, 3);
        puts("3 EPUBs, lazy catalog, cached metadata and reading after rename/reorder/replacement OK");
        return 0;
    }
    assert(shelf.scan((root / "missing").c_str()) && !shelf.count);
    fs::copy_file("out/probe.epub", a);
    scan(1, 0);
    warm();
    scan(1, 1);
    auto path = fs::directory_iterator(cache)->path();
    auto original = readAll(path);
    assert(original.size() > 32 && original.size() < 256);
    assert(!shelf.scan(a.c_str(), cache.c_str()) && shelf.scanError && shelf.count == 1);
    assert(readAll(path) == original);
    fs::resize_file(path, 0);
    scan(1, 0);
    warm();
    scan(1, 1);
    assert(readAll(path) == original);
    auto damaged = original;
    damaged.back() ^= 128;
    writeAll(path, damaged);
    scan(1, 0);
    warm();
    scan(1, 1);
    fs::last_write_time(a, fs::last_write_time(a) - std::chrono::seconds(4));
    scan(1, 0);
    warm();
    scan(1, 1);
    writeAll(path, Bytes(36, 9));
    scan(1, 0);
    warm();
    assert(readAll(path) == Bytes(36, 9));
    fs::remove(path);
    scan(1, 0);
    warm();
    scan(1, 1);
    assert(shelf.erase(0, shelf[0].pos.identity) == books::Status::Ok);
    assert(fs::is_empty(cache) && fs::is_empty(books));
    puts("Catalog misses, zero-length recovery, damaged metadata, unrelated file, failed directory and "
         "deletion OK");

    auto sample = readAll("out/companion.epub");
    const uint8_t header[] = {0x50, 0x4b, 1, 2};
    auto start = std::search(sample.begin(), sample.end(), header, header + 4);
    assert(start != sample.end() && sample.end() - start > 14);
    for (unsigned i = 0; i < 128; i++) {
        start[12] = i;
        writeAll(books / (std::to_string(i) + ".epub"), sample);
    }
    scan(128, 0);
    const auto first = (cache / "RESUME.A").string(), second = (cache / "RESUME.B").string();
    const char* paths[] = {first.c_str(), second.c_str()};
    books::Record rtc{};
    auto id = shelf[100].pos.identity;
    auto file = books / shelf[100].name;
    {
        books::History history;
        for (unsigned i = 0; i < shelf.count; ++i) {
            xb_attach(shelf, shelf[i].pos.identity);
            assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Page);
            assert(xb_action(Tap, 444, 22) && xb_value(MARK));
            assert(xb_action(Back, 0, 0));
        }
        xb_attach(shelf, shelf[117].pos.identity);
        assert(xb_action(Ok, 0, 0) && xb_action(Tap, 220, 788) && !xb_value(FOOTER_VISIBLE));
        assert(history.save(&shelf, paths, rtc) && rtc.seq == 1 && rtc.count == 96);
        assert(history.save(&shelf, paths, rtc) && rtc.seq == 1);
        assert(xb_action(Back, 0, 0));
        assert(history.save(&shelf, paths, rtc) && rtc.seq == 2);
    }
    // A healthy but empty Books directory falls back to the bundled samples.
    // Neither sleep nor a second boot may overwrite either copy of the user's history.
    const auto even = readAll(first), odd = readAll(second);
    {
        books::Library empty;
        assert(xb_load(sys.data(), sys.size()));
        xb_source(2);
        assert(!xb_value(BOOKS) && !xb_action(Ok, 0, 0) && xb_value(VIEW) == Shelf);
        books::History history;
        history.restore(&empty, paths, nullptr);
        assert(history.save(&empty, paths, rtc));
        assert(readAll(first) == even && readAll(second) == odd);
        // A transfer can repopulate the shelf without rebooting.
        scan(128, 0);
        history.restore(&shelf, paths, nullptr);
        assert(xb_value(BOOK) == 117 && shelf[100].pos.marked);
    }
    // A newer valid record belonging to a different library must not hide the older one.
    {
        assert(xb_load(sys.data(), sys.size()));
        books::Record sample{};
        sample.seq = 4;
        sample.inverse = ~sample.seq;
        memcpy(&sample.state, xb_state(), sizeof sample.state);
        std::ofstream(first, std::ios::binary).write(reinterpret_cast<const char*>(&sample), sizeof sample);
        scan(128, 0);
        books::History history;
        history.restore(&shelf, paths, nullptr);
        assert(xb_value(BOOK) == 117 && xb_value(VIEW) == Page && shelf[100].pos.marked);
        auto bad = books / "unreadable.epub";
        writeAll(bad, Bytes(3, 0));
        scan(128, 0, 1);
        books::History partial;
        partial.restore(&shelf, paths, nullptr);
        assert(xb_value(BOOK) == 117 && xb_value(VIEW) == Page && shelf[100].pos.marked);
        fs::remove(bad);
        writeAll(first, even);
    }
    puts("Empty shelf, return by transfer and incompatible latest record OK");
    // The same book can have different positions on two cards. A newer
    // uncommitted RTC record is only applicable to the card it came from.
    {
        scan(128, 0);
        books::History writer;
        writer.restore(&shelf, paths, nullptr, 17);
        xb_attach(shelf, id);
        const char* broken[] = {first.c_str(), books.c_str()};
        books::Record pending{};
        assert(!writer.save(&shelf, broken, pending, 17) && pending.seq == 3);
        // Returning to the last saved selection cancels a failed write. A
        // later wake must not replay that abandoned change from RTC.
        auto abandoned = pending;
        xb_attach(shelf, shelf[117].pos.identity);
        assert(writer.save(&shelf, paths, abandoned, 17) && abandoned.seq == 2);
        assert(readAll(first) == even && readAll(second) == odd);
        scan(128, 0);
        books::History other;
        other.restore(&shelf, paths, &pending, 19);
        assert(xb_value(BOOK) == 117 && shelf[100].pos.marked);
        scan(128, 0);
        books::History same;
        same.restore(&shelf, paths, &pending, 17);
        assert(xb_value(BOOK) == 100 && shelf[117].pos.marked);
        assert(same.save(&shelf, paths, pending, 17));
        auto disk = readAll(second);
        books::Record checked{};
        memcpy(&checked, disk.data(), sizeof checked);
        assert(checked.seq == 3 && !checked.reserved[0] && !checked.reserved[1]);
        writeAll(second, odd);
    }
    puts("Card replacement, failed save, same-card RTC recovery and retry OK");
    fs::resize_file(first, sizeof(books::Record) + 47);
    scan(128, 0);
    {
        books::History history;
        history.restore(&shelf, paths, nullptr);
        assert(history.sequence() == 1 && xb_value(BOOK) == 117 && xb_value(VIEW) == Page);
        assert(xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
        for (unsigned i = 0; i < shelf.count; i++)
            assert(shelf[i].pos.marked);
    }
    fs::rename(file, root / "saved");
    writeAll(file, Bytes(1, 0));
    for (int turn = 0; turn < 2; ++turn) {
        scan(127, 0, 1);
        books::History history;
        history.restore(&shelf, paths, nullptr);
        assert(xb_action(Back, 0, 0) || xb_value(VIEW) == Shelf);
        assert(xb_action(Down, 0, 0));
        assert(history.save(&shelf, paths, rtc) && rtc.seq == unsigned(2 + turn));
    }
    fs::remove(file);
    fs::rename(root / "saved", file);
    scan(128, 0);
    books::History restored;
    restored.restore(&shelf, paths, nullptr);
    assert(restored.sequence() == 3 && shelf[shelf.find(id)].pos.marked);
    for (unsigned i = 0; i < shelf.count; ++i)
        assert(shelf[i].pos.marked);
    puts("128 bookmarks, resume beyond 32, interrupted tail fallback and two partial saves OK");

    // 0.5.0 used the same Session, but no tail and a nonzero active slot.
    books::Record legacy{};
    legacy.seq = 15;
    legacy.inverse = ~legacy.seq;
    auto& state = legacy.state;
    state.signature = 0x58425234;
    state.library = 41;
    state.flags = 3;
    state.book = 6;
    state.size = 2;
    state.pos[6] = shelf[100].pos;
    state.pos[6].finished = 0;
    state.check = crc32(0, reinterpret_cast<const uint8_t*>(&state), sizeof(state) - 4);
    std::ofstream(first, std::ios::binary).write(reinterpret_cast<const char*>(&legacy), sizeof legacy);
    scan(128, 0);
    books::History migrated;
    migrated.restore(&shelf, paths, nullptr);
    assert(migrated.sequence() == 15 && xb_value(VIEW) == Page && xb_value(BOOK) == 100 &&
           xb_value(SIZE) == 2 && xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
    puts("0.5.0 active position, bookmark, font size and full screen migrated OK");

    // A short first PACK write must not hide the older shared RESUME.
    // Once a valid PACK is saved it wins, without changing those old bytes.
    const auto packA = cache / "PACK.A", packB = cache / "PACK.B";
    const char* packed[] = {packA.c_str(), packB.c_str()};
    auto openPack = [&] {
        assert(xb_load(sys.data(), sys.size()) && xb_load_pack(sys.data(), sys.size()));
        xb_source(0, 1); // A separate EPUB on this card could not be loaded.
    };
    openPack();
    assert(xb_action(Ok, 0, 0) && xb_action(Tap, 444, 22) && xb_value(MARK));
    books::History oldPack;
    assert(oldPack.save(nullptr, paths, rtc));
    auto savedPack = readAll(second);
    writeAll(packA, Bytes(19, 0));
    openPack();
    books::History firstBoot;
    firstBoot.restore(nullptr, packed, nullptr, 21, paths);
    assert(firstBoot.sequence() == 1 && xb_value(VIEW) == Page && xb_value(MARK));
    assert(xb_action(Tap, 444, 22) && !xb_value(MARK));
    assert(firstBoot.save(nullptr, packed, rtc, 21) && readAll(second) == savedPack);
    openPack();
    books::History nextBoot;
    nextBoot.restore(nullptr, packed, nullptr, 21, paths);
    assert(nextBoot.sequence() == 2 && xb_value(VIEW) == Page && !xb_value(MARK));
    puts("Interrupted first packed save, legacy fallback and independent recovery OK");
}
