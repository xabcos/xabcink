#include "reader.h"
#include "matrix.h"
#include "refresh.h"
#include "gesture.h"
#include "access.h"
#include "inbox.h"
#include <cassert>
#include <algorithm>
#include <fstream>
#include <vector>
#include <cstring>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>
using Bytes = std::vector<uint8_t>;
namespace fs = std::filesystem;
using books::Status;
Bytes read(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    assert(f);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
void save(const char* path) {
    std::ofstream file(path, std::ios::binary);
    file << "P4\n480 800\n";
    const auto* screen = xb_draw();
    // The 86-pixel header has a half-pixel center. Check each visible region.
    auto aligned = [&](int x0, int x1) {
        int top = 86, bottom = -1;
        for (int y = 0; y < 86; y++)
            for (int x = x0; x < x1; x++)
                if (screen[y * 60 + x / 8] & (128 >> (x % 8))) {
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
        assert(bottom > top && top + bottom >= 85 && top + bottom <= 86);
    };
    aligned(0, 76);
    aligned(76, 240);
    if (xb_value(VIEW) == Shelf) {
        aligned(320, 400);
        aligned(400, 480);
    } else
        aligned(320, 480);
    file.write(reinterpret_cast<const char*>(screen), 48000);
}
void cadence() {
    using namespace ink;
    Schedule s;
    assert(s.next(0) == Update::Full);
    s.finish(Update::Full, 75000, true);
    for (unsigned i = 0; i < Schedule::ceiling; i++) {
        assert(s.next(0) == Update::None);
        assert(s.count() == i && s.next(30000) == Update::Partial);
        s.finish(Update::Partial, 30000, true);
    }
    assert(s.next(0) == Update::None && s.next(100) == Update::Full);
    s.finish(Update::Full, 0, true);
    assert(s.next(0, true) == Update::Full && s.next(150000) == Update::Full);
    for (int i = 0; i < 12; i++)
        s.finish(Update::Partial, 100000, true);
    assert(s.next(1) == Update::Full);
    s.finish(Update::Full, 100, true);
    s.finish(Update::Partial, 50, false);
    assert(s.next(0) == Update::Full);
    Bytes empty(48000), full(48000, 255);
    assert(difference(empty.data(), full.data()) == 384000);
    for (int i = 0; i < 48000; i++)
        full[i] = i % 256;
    unsigned total = 0;
    for (auto c : full)
        total += __builtin_popcount(c);
    assert(difference(empty.data(), full.data()) == total);
}
struct Body {
    const Bytes& data;
    size_t at = 0;
    static int recv(void* arg, uint8_t* buffer, size_t len) {
        auto& self = *static_cast<Body*>(arg);
        len = std::min(size_t(773), std::min(len, self.data.size() - self.at));
        if (!len)
            return -1;
        memcpy(buffer, self.data.data() + self.at, len);
        self.at += len;
        return int(len);
    }
};
int main(int argc, char** argv) {
    assert(argc == 2);
    cadence();
    transfer::Access access;
    assert(!access.authorized() && !access.pending() && !access.allow(0));
    for (unsigned i = 0; i < 512; i++) {
        access.connected();
        auto first = access.pending();
        assert(first && !access.authorized());
        access.disconnected();
        access.connected();
        assert(!access.allow(first) && !access.authorized());
        assert(access.allow(access.pending()) && !access.pending() && access.authorized());
        access.connected();
        assert(!access.authorized());
        access.disconnected();
        assert(!access.authorized() && !access.pending());
    }
    Gesture g;
    g.contact(190, 560, 100, true);
    assert(g.tick(950099) < 0 && g.tick(950100) == Hold && g.tick(960100) < 0 && g.lift(970100) < 0);
    g.contact(120, 330, 0, true);
    g.contact(150, 330, 800000, true);
    g.contact(120, 330, 825000, true);
    assert(g.tick(990000) < 0);
    g.contact(24, 330, 1000000, true);
    assert(g.lift(1100000) == Down);
    g.contact(100, 250, 0, false);
    assert(g.lift(1700000) == Tap);
    g.contact(120, 330, 0, true);
    assert(g.lift(950001) == Hold);
    auto sys = read("out/system.xb");
    assert(xb_load(sys.data(), sys.size()));
    assert(!xb_action(Hold, 100, 250));
    assert(xb_action(Tap, 410, 33) && xb_value(VIEW) == SendBooks);
    TransferInfo i{Join, "XABC-6B5C25", "A79C", 0, 0, {}};
    assert(transfer::encode(i, Join));
    xb_transfer(&i);
    save("out/join.pbm");
    assert(!xb_action(Tap, 350, 644)); // A tap on the join screen cannot grant access.
    i.stage = RequestAccess;
    xb_transfer(&i);
    save("out/allow.pbm");
    assert(!xb_action(Tap, 240, 650) && !xb_action(Tap, 350, 690));
    assert(xb_action(Tap, 120, 638) && xb_value(VIEW) == Shelf);
    assert(xb_action(OpenTransfer, 0, 0));
    xb_transfer(&i);
    assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Shelf);
    assert(xb_action(OpenTransfer, 0, 0));
    xb_transfer(&i);
    assert(xb_action(Tap, 350, 641) && xb_value(VIEW) == SendBooks);
    i.received = 3;
    assert(transfer::encode(i, Browse));
    xb_transfer(&i);
    save("out/browse.pbm");
    assert(!xb_action(Tap, 235, 530) && xb_action(Tap, 235, 752) && xb_value(VIEW) == Shelf);
    char name[inbox::nameBytes];
    assert(inbox::filename((std::string(250, 'f') + ".epub").c_str(), name));
    assert(!inbox::filename((std::string(251, 'f') + ".epub").c_str(), name));
    for (auto s : {"%2f.epub", "a?.epub", "../book.epub", ".hidden.epub", "%00.epub", "hi.txt",
                   "a%.epub", "a%", "a%E", "%C0%AF.epub", "%E0%80%AF.epub", "%F4%AF%AF%AF.epub",
                   "a%5cb.epub", "a%2eb.epub/", "data.epub%00", "%e2%80%ae.epub", "a%.epub"})
        assert(!inbox::filename(s, name));
    assert(inbox::filename("%E9%A3%8E%20I.EPUB", name) && !strcmp(name, "风 I.EPUB"));
    auto data = read("out/probe.epub");
    Bytes bad(data.begin(), data.begin() + 457), chunk(inbox::chunkBytes);
    books::Library shelf;
    assert(shelf.scan(argv[1]));
    inbox::Target target{argv[1], &shelf, chunk.data()};
    auto send = [&](const char* title, const Bytes& x, size_t extra = 0) {
        Body body{x};
        return inbox::upload(target, title, x.size() + extra, 321, Body::recv, &body);
    };
    const char* filename = "纸上的风.epub";
    auto path = fs::path(argv[1]) / filename;
    assert(send(filename, bad) == Status::Invalid && fs::is_empty(argv[1]));
    assert(send(filename, data, 1) == Status::Interrupted && fs::is_empty(argv[1]));
    assert(send(filename, data, 40 * 1024 * 1024) == Status::Interrupted && fs::is_empty(argv[1]));
    // Simulate loss of the worker between the first durable block and
    // publication. Unmarked files and renamed copies must survive cleanup.
    auto staged = fs::path(argv[1]) / ".XABC-00000141.tmp";
    auto unrelated = fs::path(argv[1]) / ".XABC-00000142.tmp";
    auto copy = fs::path(argv[1]) / ".XABC-00000143.tmp";
    auto child = fork();
    assert(child >= 0);
    if (!child) {
        bool started = false;
        auto crash = [](void* context, uint8_t* buf, size_t size) -> int {
            auto& done = *static_cast<bool*>(context);
            if (done)
                _exit(29);
            memset(buf, 0x57, size);
            done = true;
            return int(size);
        };
        inbox::upload(target, filename, 2 * inbox::chunkBytes, 321, crash, &started);
        _exit(1);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 29);
    assert(fs::file_size(staged) == inbox::chunkBytes);
    fs::copy_file(staged, copy);
    fs::copy_file("out/probe.epub", unrelated);
    assert(send(filename, data) == Status::Disk);
    inbox::recover(argv[1]);
    assert(!fs::exists(staged) && read(unrelated) == data && fs::exists(copy));
    fs::remove(unrelated);
    fs::remove(copy);
    puts("Interrupted worker, owned partial cleanup and unrelated files OK");
    assert(send(filename, data) == Status::Ok && shelf.count == 1 && read(path) == data);
    assert(send(filename, bad) == Status::Duplicate && read(path) == data);
    assert(send("another.epub", data) == Status::Duplicate && shelf.count == 1);
    assert(!fs::exists(fs::path(argv[1]) / "another.epub"));
    assert(!shelf.reads && !shelf.residentText());
    xb_attach(shelf);
    assert(xb_action(Ok, 0, 0) && xb_action(Tap, 444, 22) && xb_action(Tap, 220, 788));
    assert(xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
    assert(xb_action(Back, 0, 0) && xb_action(OpenTransfer, 0, 0));
    auto second = read("out/companion.epub");
    auto preferred = xb_selected_key();
    shelf.close();
    assert(send("a.epub", second) == Status::Ok && shelf.count == 2);
    assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Shelf);
    xb_attach(shelf, preferred);
    auto old = xb_state();
    Bytes resume(old, old + xb_state_size());
    auto reload = [&] {
        assert(shelf.scan(argv[1]) && shelf.count == 2);
        xb_attach(shelf);
        memcpy(xb_state(), resume.data(), resume.size());
        assert(xb_restore() && xb_value(VIEW) == Shelf && xb_value(BOOK) == 1);
        assert(xb_action(Ok, 0, 0) && xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
        assert(xb_action(Back, 0, 0));
    };
    reload();
    assert(read(path) == data);
    fs::copy_file(path, fs::path(argv[1]) / "copy.epub");
    assert(shelf.scan(argv[1]) && shelf.count == 2 && shelf.skipped == 1);
    assert(fs::remove(fs::path(argv[1]) / "copy.epub"));
    reload();
    auto other = fs::path(argv[1]) / "a.epub";
    auto key = shelf[0].pos.identity;
    auto remove = [&](uint32_t slot, uint32_t id) { return shelf.erase(slot, id); };
    assert(!strcmp(shelf[0].name, "a.epub") && !strcmp(shelf[1].name, filename));
    char json[8192]{};
    assert(shelf.describe(0, "abc", json, sizeof json));
    assert(strstr(json, "\"id\":\"abc\"") && strstr(json, "\"name\":\"a.epub\""));
    assert(!shelf.describe(1, "abc", json, 5));
    assert(remove(2, key) == Status::Invalid && remove(1, key) == Status::Changed);
    char* original = shelf[0].name;
    char invalid[] = "../a.epub";
    shelf[0].name = invalid;
    assert(remove(0, key) == Status::Invalid);
    shelf[0].name = original;
    auto write = [&](const Bytes& content) {
        std::ofstream out(other, std::ios::binary);
        out.write((const char*)content.data(), content.size());
        assert(out.good());
    };
    write(bad);
    assert(remove(0, key) == Status::Changed && read(other) == bad);
    auto modified = second;
    modified[modified.size() - 23] ^= 1;
    write(modified);
    assert(remove(0, key) == Status::Changed && read(other) == modified);
    write(second);
    assert(read(path) == data && shelf.count == 2);
    assert(!xb_action(Hold, 230, 43) && !xb_action(Hold, 200, 714));
    auto ask = [&] {
        assert(xb_action(Hold, 200, 560) && xb_value(VIEW) == BookMenu && xb_value(SELECT) == 0);
        xb_filename(shelf[0].name);
        save("out/manage.pbm");
        assert(xb_action(Tap, 190, 590) && xb_value(VIEW) == ConfirmDelete);
        save("out/confirm.pbm");
        assert(!xb_delete_key());
    };
    ask();
    assert(xb_action(Tap, 190, 590) && xb_value(VIEW) == Shelf);
    ask();
    assert(xb_action(Tap, 125, 710) && xb_value(VIEW) == Shelf);
    ask();
    assert(xb_action(Ok, 0, 0) && xb_value(VIEW) == Shelf);
    ask();
    assert(xb_action(Tap, 345, 718) && xb_value(VIEW) == DeletePending && xb_delete_key() == key);
    xb_delete_failed();
    assert(xb_value(VIEW) == DeleteError && xb_action(Back, 0, 0) && read(other) == second);
    ask();
    assert(xb_action(Tap, 345, 718) && remove(xb_value(SELECT), xb_delete_key()) == Status::Ok);
    assert(shelf.count == 1 && !fs::exists(other) && read(path) == data);
    assert(!strcmp(shelf[0].name, filename));
    xb_attach(shelf, preferred);
    assert(xb_action(Ok, 0, 0) && xb_value(MARK) && !xb_value(FOOTER_VISIBLE));
    assert(xb_action(Back, 0, 0) && xb_action(Hold, 100, 350) && xb_value(SELECT) == 0);
    assert(xb_action(Tap, 175, 555) && xb_action(Tap, 300, 710));
    assert(remove(0, xb_delete_key()) == Status::Ok && !shelf.count && fs::is_empty(argv[1]));
    assert(xb_load(sys.data(), sys.size()));
    xb_source(2);
    assert(!xb_value(BOOKS) && !xb_action(Ok, 0, 0) && !xb_action(Hold, 233, 200));
    save("out/empty.pbm");
    assert(xb_action(Tap, 404, 37) && xb_value(VIEW) == SendBooks);
    assert(send(filename, data) == Status::Ok && shelf.count == 1 && !strcmp(shelf[0].name, filename));
    assert(xb_action(Back, 0, 0));
    xb_attach(shelf);
    assert(xb_value(BOOKS) == 1);
    // Same visible title, different ZIP editions. Exercise compaction in the middle
    // and at the front, including the transition out of a completely full shelf.
    unsigned previousReads = shelf.reads;
    auto variant = second;
    const uint8_t dirHeader[] = {0x50, 0x4b, 1, 2};
    auto directory = std::search(variant.begin(), variant.end(), dirHeader, dirHeader + 4);
    assert(directory != variant.end() && variant.end() - directory > 14);
    const auto timestamp = directory[12];
    for (unsigned j = 1; j < 100; ++j) {
        directory[12] = timestamp ^ uint8_t(j);
        std::string file = "volume-" + std::to_string(j) + ".epub";
        assert(send(file.c_str(), variant) == Status::Ok);
    }
    assert(shelf.count == 100 && previousReads == shelf.reads);
    xb_attach(shelf);
    assert(xb_action(Hold, 230, 285));
    xb_filename("书名相同的不同卷册-预览较长的文件名-前后都有用的部分-第012卷.epub");
    auto screen = xb_draw();
    Bytes first(screen, screen + 48000);
    xb_filename("书名相同的不同卷册-预览较长的文件名-前后都有用的部分-第013卷.epub");
    assert(!std::equal(first.begin(), first.end(), xb_draw()));
    assert(xb_action(Back, 0, 0));
    auto after = shelf[67].pos.identity;
    assert(remove(66, shelf[66].pos.identity) == Status::Ok && shelf[66].pos.identity == after);
    assert(send("extra.epub", second) == Status::Ok && shelf.count == 100);
    assert(send("chapters.epub", read("out/too-many.epub")) == Status::Ok);
    assert(shelf.count == 101 && shelf[100].chapters == 513 && shelf.open(100));
    assert(shelf.seek(100, 512) && shelf.current() == 512);
    for (unsigned left = 101; left > 0; --left) {
        assert(remove(0, shelf[0].pos.identity) == Status::Ok && shelf.count == left - 1);
    }
    assert(fs::is_empty(argv[1]));
    puts("101 titles, 513 chapters, same-title editions, middle removal, refill and empty OK");
    puts("Hold, cancel, change rejection, delete, preserve bookmark, empty shelf and re-upload OK");
    puts("Transfer, reject, rollback, re-import, resume after append/reorder, QR and refresh OK");
}
