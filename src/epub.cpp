// Reflowable EPUB reader. Only the requested ZIP entries are inflated.
// No raw archive is held in memory, even during an upload.
#include "epub.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <new>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "miniz.h"
#else
#include <zlib.h>
#endif

namespace books {
namespace {
using u8 = uint8_t;
using u32 = uint32_t;
using View = std::string_view;
constexpr size_t Names = 384, PathSize = nameCapacity + 82;
void* resize(void* p, size_t bytes) {
#ifdef ESP_PLATFORM
    return heap_caps_realloc(p, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return realloc(p, bytes);
#endif
}
template <class T> struct Array {
    T* p = nullptr;
    size_t cap = 0;
    Array() = default;
    Array(const Array&) = delete;
    Array& operator=(const Array&) = delete;
    ~Array() { free(p); }
    bool reserve(size_t n) {
        if (n <= cap)
            return true;
        if (n > SIZE_MAX / sizeof(T))
            return false;
        auto q = static_cast<T*>(resize(p, n * sizeof(T)));
        if (!q)
            return false;
        p = q;
        cap = n;
        return true;
    }
    T* take() {
        T* result = p;
        p = nullptr;
        cap = 0;
        return result;
    }
};
struct File {
    FILE* f;
    explicit File(const char* path, const char* mode = "rb") : f(fopen(path, mode)) {}
    ~File() {
        if (f)
            fclose(f);
    }
};
u32 checksum(const void* p, size_t n) {
    auto data = static_cast<const u8*>(p);
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(0, data, n);
#else
    return crc32(0, data, n);
#endif
}
u32 word(const u8* p) { return p[0] | (u32(p[1]) << 8); }
u32 dword(const u8* p) { return word(p) | (word(p + 2) << 16); }
View slice(const u8* p, size_t n) { return View(reinterpret_cast<const char*>(p), n); }
struct Member {
    u32 at, packed, bytes, crc, method;
};

// Use a fixed input window even for very large deflated chapters.
bool extract(FILE* f, const Member& m, Array<u8>& buffer) {
    u8 header[30];
    if (!f || !m.bytes || fseeko(f, m.at, SEEK_SET) ||
        fread(header, 1, sizeof header, f) != sizeof header || dword(header) != 0x04034b50 ||
        word(header + 8) != m.method || fseeko(f, word(header + 26) + word(header + 28), SEEK_CUR) ||
        !buffer.reserve(m.bytes))
        return false;
    u8* dest = buffer.p;
    if (!m.method) {
        if (m.packed != m.bytes || fread(dest, 1, m.bytes, f) != m.bytes)
            return false;
    } else if (m.method == 8) {
        Array<u8> window;
        if (!window.reserve(std::min<u32>(m.packed, 16384u)))
            return false;
        u32 left = m.packed, used = 0;
#ifdef ESP_PLATFORM
        Array<tinfl_decompressor> decoder;
        if (!decoder.reserve(1))
            return false;
        tinfl_init(decoder.p);
#else
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
            return false;
        struct Cleanup {
            z_stream* z;
            ~Cleanup() { inflateEnd(z); }
        } end{&z};
#endif
        while (left) {
            size_t n = std::min<u32>(left, 16384u);
            if (fread(window.p, 1, n, f) != n)
                return false;
            left -= n;
#ifdef ESP_PLATFORM
            size_t in = n, out = m.bytes - used;
            auto status = tinfl_decompress(decoder.p, window.p, &in, dest, dest + used, &out,
                                           TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF |
                                               (left ? TINFL_FLAG_HAS_MORE_INPUT : 0));
            if (in != n || status != (left ? TINFL_STATUS_NEEDS_MORE_INPUT : TINFL_STATUS_DONE))
                return false;
            used += out;
#else
            z.next_in = window.p;
            z.avail_in = n;
            z.next_out = dest + used;
            z.avail_out = m.bytes - used;
            int status = inflate(&z, Z_NO_FLUSH);
            if (z.avail_in || status != (left ? Z_OK : Z_STREAM_END))
                return false;
            used = z.total_out;
#endif
        }
        if (used != m.bytes)
            return false;
    } else
        return false;
    return checksum(dest, m.bytes) == m.crc;
}

struct Zip {
    FILE* f;
    u32 fileSize, dirSize = 0, entries = 0, identity = 0;
    Array<u8> directory;
    Array<u32> offsets;
    Zip(FILE* fp, u32 size) : f(fp), fileSize(size) {}
    bool read(u32 at, u8* p, u32 n) {
        return at <= fileSize && n <= fileSize - at && !fseeko(f, at, SEEK_SET) &&
               fread(p, 1, n, f) == n;
    }
    View path(u32 at) const {
        auto p = directory.p + at;
        return slice(p + 46, word(p + 28));
    }
    bool init() {
        if (!f || fileSize < 22)
            return false;
        Array<u8> trailer;
        for (u32 n = 22;; n = std::min<u32>(fileSize, 65557u)) {
            if (!trailer.reserve(n) || !read(fileSize - n, trailer.p, n))
                return false;
            for (int i = int(n) - 22; i >= 0; --i) {
                auto p = trailer.p + i;
                if (dword(p) != 0x06054b50 || word(p + 20) + 22u + i != n)
                    continue;
                entries = word(p + 10);
                dirSize = dword(p + 12);
                u32 at = dword(p + 16);
                if (!entries || dirSize < entries * 46 || at > fileSize || dirSize > fileSize - at ||
                    !directory.reserve(dirSize) || !read(at, directory.p, dirSize))
                    return false;
                identity = checksum(directory.p, dirSize);
                return true;
            }
            if (n == fileSize || n > 22)
                return false;
        }
    }
    bool sort() {
        if (!offsets.reserve(entries))
            return false;
        u32 at = 0;
        for (u32 i = 0; i < entries; i++) {
            if (dirSize - at < 46 || dword(directory.p + at) != 0x02014b50)
                return false;
            auto p = directory.p + at;
            u32 n = 46 + word(p + 28) + word(p + 30) + word(p + 32);
            if (n > dirSize - at)
                return false;
            offsets.p[i] = at;
            at += n;
        }
        std::sort(offsets.p, offsets.p + entries, [&](u32 a, u32 b) { return path(a) < path(b); });
        return true;
    }
    bool member(View name, Member& m, View* stable = nullptr) const {
        auto end = offsets.p + entries;
        auto item = std::lower_bound(offsets.p, end, name, [&](u32 a, View b) { return path(a) < b; });
        if (item == end || path(*item) != name)
            return false;
        if (stable)
            *stable = path(*item);
        auto p = directory.p + *item;
        m = {dword(p + 42), dword(p + 20), dword(p + 24), dword(p + 16), word(p + 10)};
        return !(word(p + 8) & 1) && m.at < fileSize && m.packed && m.packed <= fileSize - m.at &&
               m.bytes && (!m.method || m.method == 8);
    }
    View get(View name, Array<u8>& buffer) const {
        Member m{};
        return member(name, m) && extract(f, m, buffer) ? slice(buffer.p, m.bytes) : View{};
    }
};
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
View trim(View s) {
    while (!s.empty() && space(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && space(s.back()))
        s.remove_suffix(1);
    return s;
}
struct Tag {
    View name, attrs;
    bool close = false;
    View get(View key) const {
        auto a = attrs;
        while (!a.empty()) {
            a = trim(a);
            size_t k = a.find_first_of(" \n\t\r=/>");
            if (k == View::npos || !k)
                break;
            auto attr = a.substr(0, k);
            a = trim(a.substr(k));
            if (a.empty() || a.front() != '=')
                break;
            a = trim(a.substr(1));
            if (a.empty() || (a[0] != '\'' && a[0] != '"'))
                break;
            k = a.find(a[0], 1);
            if (k == View::npos)
                break;
            if (attr == key)
                return a.substr(1, k - 1);
            a.remove_prefix(k + 1);
        }
        return {};
    }
};
struct Xml {
    View xml, text;
    explicit Xml(View x) : xml(x) {}
    bool next(Tag& t) {
        auto k = xml.find('<');
        if (k == View::npos)
            return false;
        text = xml.substr(0, k);
        xml.remove_prefix(k + 1);
        bool comment = xml.substr(0, 3) == "!--";
        auto end = comment ? xml.find("-->") : xml.find('>');
        if (end == View::npos)
            return false;
        auto inside = trim(xml.substr(0, end));
        xml.remove_prefix(end + (comment ? 3 : 1));
        t.close = !inside.empty() && inside.front() == '/';
        if (t.close)
            inside.remove_prefix(1);
        auto p = inside.find_first_of(" \r\n\t/");
        t.name = inside.substr(0, p);
        if ((k = t.name.rfind(':')) != View::npos)
            t.name.remove_prefix(k + 1);
        t.attrs = p == View::npos ? View{} : inside.substr(p);
        return true;
    }
};
int digit(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}
u32 code(View& a) {
    u8 c = a.front();
    a.remove_prefix(1);
    if (c == '&') {
        auto n = a.substr(0, 13).find(';');
        if (n == View::npos || n > 12)
            return c;
        auto e = a.substr(0, n);
        u32 u = 0;
        if (e == "lt")
            u = '<';
        else if (e == "gt")
            u = '>';
        else if (e == "amp")
            u = '&';
        else if (e == "apos")
            u = '\'';
        else if (e == "quot")
            u = '"';
        else if (e == "nbsp")
            u = 32;
        else if (!e.empty() && e.front() == '#') {
            e.remove_prefix(1);
            int base = 10;
            if (!e.empty() && (e[0] == 'x' || e[0] == 'X')) {
                base = 16;
                e.remove_prefix(1);
            }
            for (char x : e) {
                int d = digit(x);
                if (d < 0 || d >= base || u > 65535)
                    return c;
                u = base * u + d;
            }
        }
        if (u) {
            a.remove_prefix(n + 1);
            return u;
        }
        return c;
    }
    if (c < 128)
        return c;
    int n = c >= 240 ? 3 : c >= 224 ? 2 : c >= 194 ? 1 : 0;
    if (!n || a.size() < size_t(n))
        return 0x25a1;
    u32 v = c & (127 >> (n + 1));
    for (int i = 0; i < n; i++) {
        if ((a[0] & 192) != 128)
            return 0x25a1;
        v = (v << 6) | (a.front() & 63);
        a.remove_prefix(1);
    }
    return v;
}
struct Buffer {
    Array<u8> memory;
    u8* p = nullptr;
    u32 cap = 0, used = 0;
    bool reserve(u32 bytes) {
        if (!memory.reserve(bytes))
            return false;
        p = memory.p;
        cap = memory.cap;
        return true;
    }
    bool failed = false;
    void field(u32 k, u32 v) {
        if (k > cap - 4) {
            failed = true;
            return;
        }
        for (int i = 0; i < 4; i++)
            p[k + i] = u8(v >> (8 * i));
    }
    void put(u32 c) {
        if (used >= cap && (cap > 0x7fffffffu || !reserve(cap ? cap * 2 : 128))) {
            failed = true;
            return;
        }
        if (c > 65535 || (c >= 0xd800 && c <= 0xdfff))
            c = 0x25a1;
        p[used++] = u8(c);
        p[used++] = u8(c >> 8);
    }
    void append(View a, u32 start) {
        while (!a.empty() && !failed) {
            u32 c = code(a);
            if (c == 0xfeff || c == 0x200b)
                continue;
            if (c <= 32 || c == 160 || c == 0x3000) {
                if (used == start || word(p + used - 2) <= 32)
                    continue;
                c = 32;
            }
            put(c);
        }
    }
    void finishLine(u32 start) {
        while (used > start && word(p + used - 2) == 32)
            used -= 2;
        if (used > start && word(p + used - 2) != 10)
            put(10);
    }
    u32 string(View a) {
        u32 start = used;
        append(trim(a), start);
        put(0);
        if (used - start > 2050)
            failed = true;
        return start;
    }
};
bool resolve(View base, View href, char (&path)[Names], View& result);
char16_t* label(View raw);
struct Picture {
    Member member;
    u32 at;
    art::Size size;
    char16_t* alt;
};
struct Pictures {
    Array<Picture> entries;
    unsigned count = 0;
    const Zip* zip = nullptr;
    View folder;
    void clear() {
        for (unsigned i = 0; i < count; ++i)
            free(entries.p[i].alt);
        count = 0;
    }
    ~Pictures() { clear(); }
    void take(Pictures& next) {
        clear();
        std::swap(entries.p, next.entries.p);
        std::swap(entries.cap, next.entries.cap);
        std::swap(count, next.count);
    }
    bool add(u32 at, View src, View alt) {
        if (count == entries.cap && !entries.reserve(count ? 2 * size_t(count) : 4))
            return false;
        auto& p = entries.p[count++];
        p = {};
        p.at = at;
        if (!alt.empty())
            p.alt = label(alt);
        if (zip) {
            char name[Names];
            View ref;
            if (!src.empty() && resolve(folder, src, name, ref)) {
                Member m{};
                if (zip->member(ref, m))
                    p.member = m;
            }
        }
        return true;
    }
    Picture* find(u32 at) const {
        if (!count)
            return nullptr;
        auto end = entries.p + count;
        auto item =
            std::lower_bound(entries.p, end, at, [](const Picture& p, u32 a) { return p.at < a; });
        return item != end && item->at == at ? item : nullptr;
    }
};
// A header is enough for layout. ZIP_STORED is usual for already compressed art.
art::Size imageHeader(FILE* f, const Member& m) {
    if (!f || !m.bytes)
        return {};
    Array<u8> temp;
    if (!m.method && m.packed == m.bytes) {
        u8 h[30];
        auto n = std::min<u32>(4096, m.bytes);
        if (!fseeko(f, m.at, SEEK_SET) && fread(h, 1, 30, f) == 30 && dword(h) == 0x04034b50 &&
            !fseeko(f, word(h + 26) + word(h + 28), SEEK_CUR) && temp.reserve(n) &&
            fread(temp.p, 1, n, f) == n) {
            auto size = art::dimensions(temp.p, n);
            if (size || n == m.bytes)
                return size;
        }
    }
    return extract(f, m, temp) ? art::dimensions(temp.p, m.bytes) : art::Size{};
}
// Null pictures reproduces the historic text stream only for migrating anchors.
bool chapter(Buffer& b, View html, u32 record, u32 fallback, Pictures* pictures,
             bool standalone = false) {
    u32 begin = b.used, heading = 0;
    bool body = standalone, head = false;
    int hide = 0;
    unsigned svg = 0, svgBefore = 0;
    Tag t;
    Xml it(html);
    while (it.next(t) && !b.failed) {
        if (body && !hide && !svg)
            b.append(it.text, begin);
        auto tag = t.name;
        if (tag == "body") {
            body = !t.close;
            continue;
        }
        if (!body)
            continue;
        if (tag == "script" || tag == "style" || (!pictures && (tag == "svg" || tag == "nav"))) {
            if (!t.close && !t.attrs.empty() && t.attrs.back() == '/')
                continue;
            if (!t.close)
                hide++;
            else if (hide)
                hide--;
            continue;
        }
        if (hide)
            continue;
        if (pictures) {
            bool unavailable = false;
            if (tag == "svg") {
                if (!t.close) {
                    if (!svg)
                        svgBefore = pictures->count;
                    ++svg;
                    if (t.attrs.empty() || t.attrs.back() != '/')
                        continue;
                }
                if (svg)
                    --svg;
                unavailable = !svg && pictures->count == svgBefore;
                if (!unavailable)
                    continue;
            }
            if (unavailable || (!t.close && (tag == "img" || tag == "image" || tag == "object"))) {
                head = false;
                View src = t.get("src");
                if (src.empty())
                    src = t.get("href");
                if (src.empty())
                    src = t.get("xlink:href");
                if (src.empty())
                    src = t.get("data");
                if (!pictures->add((b.used - begin) / 2, src, t.get("alt"))) {
                    b.failed = true;
                    return false;
                }
                b.put(0xfffc);
                continue;
            }
            if (svg)
                continue;
            if ((tag == "td" || tag == "th") && t.close)
                b.append(" ", begin);
            if (tag == "tr" || tag == "dt" || tag == "dd" || tag == "figcaption" || tag == "pre")
                b.finishLine(begin);
        }
        bool h = tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6';
        if (h && !t.close && !heading && b.used == begin) {
            head = true;
            continue;
        }
        if (h && t.close && head) {
            head = false;
            if (b.used > begin && b.used - begin <= (pictures ? 256u : 2048u)) {
                heading = begin;
                b.put(0);
                begin = b.used;
            }
        } else if (h || tag == "p" || tag == "br" || tag == "div" || tag == "li" || tag == "section" ||
                   tag == "blockquote") {
            if (head)
                b.append(" ", begin);
            else
                b.finishLine(begin);
        }
    }
    while (b.used > begin && word(b.p + b.used - 2) <= 32)
        b.used -= 2;
    if (pictures && b.used == begin && heading) {
        // A page containing just a heading is still a page.
        begin = heading;
        b.used -= 2;
        heading = 0;
    }
    if (b.used == begin)
        return false;
    u32 n = (b.used - begin) / 2;
    b.put(0);
    b.field(record, heading ? heading : fallback);
    b.field(record + 4, begin);
    b.field(record + 8, n);
    return !b.failed;
}
char16_t* label(View raw) {
    Buffer out;
    out.string(raw);
    return out.failed ? nullptr : reinterpret_cast<char16_t*>(out.memory.take());
}
size_t units(const char16_t* p) {
    size_t n = 0;
    while (p[n])
        ++n;
    return n + 1;
}
struct Part {
    Member member;
    char16_t* caption;
    u32 length;
    View folder;
    bool legacy;
    enum Format { Html, Raster, Svg } format;
};
struct Mapping {
    View key, value;
    bool operator<(const Mapping& other) const { return key < other.key; }
};
struct Links {
    Array<Mapping> links;
    unsigned n = 0;
    bool add(View key, View value) {
        if (!links.reserve(n < links.cap ? n + 1 : (n ? n * 2 : 16)))
            return false;
        links.p[n++] = {key, value};
        return true;
    }
    void sort() {
        if (n)
            std::sort(links.p, links.p + n);
    }
    View find(View key) const {
        if (!n)
            return {};
        auto end = links.p + n;
        auto q = std::lower_bound(links.p, end, Mapping{key, {}});
        return q != end && q->key == key ? q->value : View{};
    }
};
bool resolve(View base, View href, char (&path)[Names], View& result) {
    href = href.substr(0, href.find('#'));
    while (href.substr(0, 2) == "./")
        href.remove_prefix(2);
    while (href.substr(0, 3) == "../") {
        if (base.empty())
            return false;
        base.remove_suffix(1);
        base = base.substr(0, base.rfind('/') + 1);
        href.remove_prefix(3);
    }
    if (href.empty() || base.size() >= Names)
        return false;
    size_t n = base.size();
    if (n)
        memcpy(path, base.data(), n);
    while (!href.empty()) {
        if (n >= Names)
            return false;
        char c = href[0];
        href.remove_prefix(1);
        if (c == '%' && href.size() >= 2 && digit(href[0]) >= 0 && digit(href[1]) >= 0) {
            c = char(digit(href[0]) * 16 + digit(href[1]));
            href.remove_prefix(2);
        }
        path[n++] = c;
    }
    result = View(path, n);
    return true;
}
void release(Book& b) {
    free(b.name);
    free(b.title);
    free(b.author);
    b = {};
}
bool bookPath(const char* root, const char* name, char (&path)[PathSize]) {
    if (!name || name[0] == '.' || strpbrk(name, "/\\:") || strlen(name) >= nameCapacity)
        return false;
    size_t n = strlen(name);
    if (n <= 5 || strcasecmp(name + n - 5, ".epub"))
        return false;
    int len = snprintf(path, sizeof path, "%s/%s", root, name);
    return len > 0 && size_t(len) < sizeof path;
}
} // namespace

struct Index {
    Array<Part> parts;
    Zip resources{nullptr, 0};
    Pictures images;
    // The page and its enlargement can share the same 8 MiB pool without
    // keeping the original image around. A hit needs neither SD I/O nor IDCT.
    struct Cached {
        Array<u8> bits;
        u32 at = UINT32_MAX;
        art::Size size{};
    } cache[2];
    unsigned recent = 0;
    static constexpr u32 blank = UINT32_MAX;
    u32 count = 0, id = 0, active = UINT32_MAX, known = 0;
    bool boundary = false;
    uint64_t before = 0, total = 0;
    u32 prefix = 0; // before is the sum of weights in [0, prefix).
    char path[PathSize]{};
    u8* content = nullptr;
    char16_t* body = nullptr;
    ~Index() {
        for (u32 i = 0; i < count; ++i)
            free(parts.p[i].caption);
        free(content);
    }
    // Read container, package and navigation only. A shelf entry never owns a body.
    bool build(Zip& z, Book* info) {
        if (!z.sort())
            return false;
        Tag t;
        Array<u8> container, package, navigation;
        View opfName;
        Xml xml(z.get("META-INF/container.xml", container));
        while (xml.next(t))
            if (t.name == "rootfile") {
                opfName = t.get("full-path");
                break;
            }
        if (opfName.empty() || opfName.size() >= Names)
            return false;
        View base = opfName.substr(0, opfName.rfind('/') + 1);
        View opf = z.get(opfName, package);
        View title, author, nav, htmlNav;
        Links manifest, labels, media;
        u32 refs = 0;
        Xml meta(opf);
        while (meta.next(t)) {
            if (t.close && t.name == "title" && title.empty())
                title = trim(meta.text);
            if (t.close && t.name == "creator" && author.empty())
                author = trim(meta.text);
            if (!t.close && t.name == "itemref")
                ++refs;
            if (t.close || t.name != "item")
                continue;
            auto type = t.get("media-type");
            if (type == "application/x-dtbncx+xml")
                nav = t.get("href");
            if (t.get("properties").find("nav") != View::npos) {
                htmlNav = t.get("href");
            }
            if (type == "application/xhtml+xml" || type == "text/html" ||
                type.substr(0, 6) == "image/") {
                if (!manifest.add(t.get("id"), t.get("href")))
                    return false;
                if (type.substr(0, 6) == "image/" && !media.add(t.get("id"), type))
                    return false;
            }
        }
        if (title.empty() || !refs || !manifest.n)
            return false;
        manifest.sort();
        media.sort();
        char name[Names];
        View ref;
        if (!nav.empty() && resolve(base, nav, name, ref)) {
            View heading;
            Xml toc(z.get(ref, navigation));
            while (toc.next(t)) {
                if (t.close && t.name == "text")
                    heading = trim(toc.text);
                if (!t.close && t.name == "content") {
                    View target = t.get("src");
                    if (!labels.add(target.substr(0, target.find('#')), heading))
                        return false;
                }
            }
            labels.sort();
        }
        // EPUB 3 often has no NCX. Navigation lives in its own XHTML
        // document. Only load it while opening the selected title.
        Member navEntry{};
        View document;
        if (!info && nav.empty() && !htmlNav.empty() && resolve(base, htmlNav, name, ref) &&
            z.member(ref, navEntry, &document) && extract(z.f, navEntry, navigation)) {
            View target, caption;
            View folder = document.substr(0, document.rfind('/') + 1);
            Xml toc(slice(navigation.p, navEntry.bytes));
            bool inside = false;
            while (toc.next(t)) {
                if (t.name == "nav") {
                    View type = t.get("epub:type");
                    inside = !t.close && (type.empty() || type == "toc");
                }
                if (!inside)
                    continue;
                if (!target.empty() && caption.empty())
                    caption = trim(toc.text);
                if (t.name != "a")
                    continue;
                if (!t.close) {
                    target = t.get("href");
                    caption = {};
                } else if (!target.empty()) {
                    Member link{};
                    View path;
                    if (!caption.empty() && resolve(folder, target, name, ref) &&
                        z.member(ref, link, &path) && !labels.add(path, caption))
                        return false;
                    target = {};
                }
            }
            labels.sort();
        }
        if (!info && !parts.reserve(refs))
            return false;
        Xml spine(opf);
        while (spine.next(t)) {
            if (t.close || t.name != "itemref")
                continue;
            View href = manifest.find(t.get("idref"));
            View kind = media.find(t.get("idref"));
            auto format = kind.empty()              ? Part::Html
                          : kind == "image/svg+xml" ? Part::Svg
                                                    : Part::Raster;
            if (href.empty())
                continue;
            View caption = nav.empty() ? View{} : labels.find(href);
            bool legacy = href != htmlNav && t.get("linear") != "no" && caption != "目录" &&
                          caption != "目 录" && caption != "Contents";
            Member member{};
            View stable;
            if (!resolve(base, href, name, ref) || !z.member(ref, member, &stable))
                return false;
            if (info) {
                info->chapters++;
            } else {
                if (nav.empty())
                    caption = labels.find(ref);
                Part& part = parts.p[count++];
                part = {member,
                        nullptr,
                        0,
                        stable.substr(0, stable.rfind('/') + 1),
                        legacy && format == Part::Html,
                        format};
                if (!caption.empty() && !(part.caption = label(caption)))
                    return false;
            }
        }
        id = z.identity;
        if (!info)
            return count > 0;
        info->title = label(title);
        info->author = label(author.empty() ? View("佚名") : author);
        return info->title && info->author && info->chapters;
    }

    enum Decoded { Text, Empty, Failed };
    Decoded decode(u32 i, bool display) {
        auto& part = parts.p[i];
        if (part.length == blank)
            return Empty;
        if (!display && part.length)
            return Text;
        Array<u8> raw;
        File f(path);
        const bool raster = part.format == Part::Raster;
        if (!raster && !extract(f.f, part.member, raw))
            return Failed;
        Buffer out;
        // Reserve from the actual uncompressed member size; grow only if
        // UTF-16 takes more space (e.g. English). Leave old text intact on I/O failure.
        if (!out.reserve(std::max<u32>(128u, raster ? 0u : part.member.bytes & ~1u)))
            return Failed;
        out.used = 12;
        Pictures decoded;
        decoded.zip = display ? &resources : nullptr;
        decoded.folder = part.folder;
        if (raster) {
            if (!decoded.add(0, {}, {}))
                return Failed;
            decoded.entries.p[0].member = part.member;
            out.field(0, 0);
            out.field(4, 12);
            out.field(8, 1);
            out.put(0xfffc);
            out.put(0);
        } else if (!chapter(out, slice(raw.p, part.member.bytes), 0, 0, &decoded,
                            part.format == Part::Svg)) {
            if (out.failed)
                return Failed;
            if (!part.length)
                ++known;
            part.length = blank;
            total = 0; // Remove this member from the estimate.
            return Empty;
        }
        u32 head = dword(out.p);
        if (head && !part.length) {
            auto source = reinterpret_cast<const char16_t*>(out.p + head);
            size_t size = units(source) * 2;
            auto copy = static_cast<char16_t*>(resize(nullptr, size));
            if (!copy)
                return Failed;
            memcpy(copy, source, size);
            free(part.caption);
            part.caption = copy;
        }
        if (!part.caption) {
            char number[32];
            snprintf(number, sizeof number, "第 %lu 节", (unsigned long)i + 1);
            if (!(part.caption = label(number)))
                return Failed;
        }
        if (!part.length)
            ++known;
        const u32 length = dword(out.p + 8);
        if (known == count && length != part.length)
            total = 0; // All lengths are known. Switch from ZIP bytes to text units.
        part.length = length;
        if (display) {
            for (unsigned j = 0; j < decoded.count; ++j) {
                auto& picture = decoded.entries.p[j];
                picture.size = imageHeader(f.f, picture.member);
            }
            images.take(decoded);
            for (auto& entry : cache)
                entry.at = UINT32_MAX;
            auto offset = dword(out.p + 4);
            free(content);
            content = out.memory.take();
            body = reinterpret_cast<char16_t*>(content + offset);
            active = i;
        }
        return Text;
    }
    int percent(u32 offset) {
        auto weight = [&](u32 i) {
            const auto& p = parts.p[i];
            return p.length == blank ? 0u : known == count ? p.length : p.member.bytes;
        };
        // Adjacent chapters only move the prefix by one entry. A newly identified
        // blank or the switch to exact text lengths invalidates both sums.
        if (!total) {
            before = prefix = 0;
            for (u32 i = 0; i < count; ++i)
                total += weight(i);
        }
        while (prefix < active)
            before += weight(prefix++);
        while (prefix > active)
            before -= weight(--prefix);
        auto at = before + uint64_t(weight(active)) * offset / parts.p[active].length;
        return int(100 * at / total);
    }
};

namespace {
// A small metadata record accelerates repeat scans without a second copy
// of the text. Its checksum covers the complete header and both strings.
struct Meta {
    u32 magic, id, size, modified, count, title, author;
};
constexpr u32 magic = 0x394d4258;
bool cacheName(const char* dir, u32 id, char (&path)[112], const char* extension = "XM6") {
    if (!dir[0])
        return false;
    int n = snprintf(path, sizeof path, "%s/%08lX.%s", dir, (unsigned long)id, extension);
    return n > 0 && size_t(n) < sizeof path;
}
bool readMeta(const char* dir, Book& item) {
    char path[112];
    if (!cacheName(dir, item.pos.identity, path))
        return false;
    File f(path);
    Meta h{};
    if (!f.f || fread(&h, 1, sizeof h, f.f) != sizeof h || h.magic != magic ||
        h.id != item.pos.identity || h.size != item.bytes || h.modified != item.modified || !h.count ||
        !h.title || h.title > 1025 || !h.author || h.author > 1025)
        return false;
    Array<u8> raw;
    u32 bytes = (h.title + h.author) * 2, crc = 0;
    if (!raw.reserve(sizeof h + bytes))
        return false;
    memcpy(raw.p, &h, sizeof h);
    auto labels = raw.p + sizeof h;
    if (fread(labels, 1, bytes, f.f) != bytes || fread(&crc, 1, 4, f.f) != 4 ||
        crc != checksum(raw.p, sizeof h + bytes) || word(labels + h.title * 2 - 2) ||
        word(labels + bytes - 2))
        return false;
    Array<char16_t> title, author;
    if (!title.reserve(h.title) || !author.reserve(h.author))
        return false;
    memcpy(title.p, labels, h.title * 2);
    memcpy(author.p, labels + h.title * 2, h.author * 2);
    item.title = title.take();
    item.author = author.take();
    item.chapters = h.count;
    return true;
}
bool writeMeta(const char* dir, const Book& item) {
    char path[112];
    if (!cacheName(dir, item.pos.identity, path))
        return false;
    Meta h{magic,
           item.pos.identity,
           item.bytes,
           item.modified,
           item.chapters,
           u32(units(item.title)),
           u32(units(item.author))};
    size_t size = sizeof h + 2 * (h.title + h.author);
    Array<u8> raw;
    if (!raw.reserve(size + 4))
        return false;
    memcpy(raw.p, &h, sizeof h);
    memcpy(raw.p + sizeof h, item.title, h.title * 2);
    memcpy(raw.p + sizeof h + h.title * 2, item.author, h.author * 2);
    u32 crc = checksum(raw.p, size);
    memcpy(raw.p + size, &crc, 4);
    {
        File prev(path);
        if (prev.f) {
            Meta old{};
            auto n = fread(&old, 1, sizeof old, prev.f);
            if (ferror(prev.f) ||
                (n && (n < 8 || (old.magic != magic && old.magic != 0x364d4258) || old.id != h.id)))
                return false;
        }
    }
    if (unlink(path) && errno != ENOENT)
        return false;
    int fd = ::open(path, O_WRONLY | O_EXCL | O_CREAT, 0600);
    if (fd < 0)
        return false;
    bool ok = write(fd, raw.p, size + 4) == ssize_t(size + 4);
    if (::close(fd) || !ok) {
        unlink(path);
        return false;
    }
    return true;
}
} // namespace
Library::~Library() {
    close();
    for (unsigned i = 0; i < count; ++i)
        release(rows[i]);
    free(rows);
}
bool Library::reserve() {
    if (count < capacity)
        return true;
    size_t n = capacity ? capacity * 2 : 16;
    if (n > SIZE_MAX / sizeof(Book))
        return false;
    auto next = static_cast<Book*>(resize(rows, n * sizeof(Book)));
    if (!next)
        return false;
    rows = next;
    capacity = n;
    return true;
}
int Library::find(u32 identity) const {
    for (unsigned i = 0; i < count; ++i)
        if (rows[i].pos.identity == identity)
            return i;
    return -1;
}
Status Library::inspect(const char* path, const char* name, Book& item, bool cached) {
    struct stat st{};
    if (stat(path, &st))
        return errno == ENOENT ? Status::Invalid : Status::Disk;
    if (!S_ISREG(st.st_mode) || st.st_size < 22)
        return Status::Invalid;
    if (uint64_t(st.st_size) > UINT32_MAX)
        return Status::Invalid; // ZIP32 central directory offsets.
    File in(path);
    if (!in.f)
        return Status::Disk;
    Zip zip(in.f, u32(st.st_size));
    if (!zip.init())
        return Status::Invalid;
    if (find(zip.identity) >= 0)
        return Status::Duplicate;
    item.bytes = zip.fileSize;
    item.modified = u32(st.st_mtime);
    item.pos.identity = zip.identity;
    item.cached = cached && readMeta(storage, item);
    if (!item.cached) {
        Index metadata;
        if (!metadata.build(zip, &item))
            return Status::Invalid;
    }
    size_t n = strlen(name) + 1;
    item.name = static_cast<char*>(resize(nullptr, n));
    if (!item.name)
        return Status::Full;
    memcpy(item.name, name, n);
    return Status::Ok;
}
bool Library::scan(const char* dir, const char* cacheDir) {
    scanError = true;
    if (!dir || strlen(dir) >= sizeof folder || (cacheDir && strlen(cacheDir) >= sizeof storage))
        return false;
    Library next;
    strcpy(next.folder, dir);
    if (cacheDir)
        strcpy(next.storage, cacheDir);
    DIR* folderHandle = opendir(dir);
    if (!folderHandle && errno != ENOENT)
        return false;
    if (folderHandle) {
        bool failed = false;
        for (;;) {
            errno = 0;
            auto entry = readdir(folderHandle);
            if (!entry) {
                failed = errno != 0;
                break;
            }
            const char* name = entry->d_name;
            auto n = strlen(name);
            if (name[0] == '.' || n <= 5 || strcasecmp(name + n - 5, ".epub"))
                continue;
            char path[PathSize];
            Book item{};
            auto result =
                bookPath(dir, name, path) ? next.inspect(path, name, item, true) : Status::Invalid;
            if (result == Status::Disk || result == Status::Full ||
                (result == Status::Ok && !next.reserve())) {
                release(item);
                failed = true;
                break;
            }
            if (result != Status::Ok) {
                release(item);
                ++next.skipped;
                continue;
            }
            next.hits += item.cached;
            next.rows[next.count++] = item;
        }
        if (closedir(folderHandle) || failed)
            return false;
        if (next.count)
            std::sort(next.rows, next.rows + next.count, [](const Book& a, const Book& b) {
                const char *x = a.name, *y = b.name;
                while (*x && *x == *y) {
                    ++x;
                    ++y;
                }
                return *x == '_' || (*y != '_' && u8(*x) < u8(*y));
            });
    }
    close();
    std::swap(rows, next.rows);
    std::swap(count, next.count);
    std::swap(capacity, next.capacity);
    strcpy(folder, next.folder);
    strcpy(storage, next.storage);
    skipped = next.skipped;
    hits = next.hits;
    cursor = reads = 0;
    scanError = false;
    return true;
}
Status Library::publish(const char* temporary, const char* path, const char* name) {
    char expected[PathSize];
    if (scanError || !bookPath(folder, name, expected) || strcmp(path, expected))
        return Status::Invalid;
    Book item{};
    auto result = inspect(temporary, name, item, false);
    if (result == Status::Ok && !reserve())
        result = Status::Full;
    if (result == Status::Ok) {
        struct stat st{};
        if (!stat(path, &st))
            result = Status::Duplicate;
        else if (errno != ENOENT || rename(temporary, path))
            result = Status::Disk;
    }
    if (result != Status::Ok) {
        release(item);
        return result;
    }
    rows[count++] = item;
    return Status::Ok;
}
void Library::forget(u32 id) {
    char path[112];
    for (const char* ext : {"XM6", "XC5"}) {
        if (!cacheName(storage, id, path, ext))
            return;
        bool own = false;
        {
            File f(path);
            u32 h[11]{};
            size_t n = f.f ? fread(h, 1, sizeof h, f.f) : 0;
            if (n >= 8 && !ferror(f.f) && h[1] == id) {
                if (ext[1] == 'M')
                    own = h[0] == magic;
                else
                    own = n == sizeof h && h[0] == 0x35434258 && h[10] == checksum(h, 40);
            }
        }
        if (own)
            unlink(path);
    }
}
Status Library::erase(unsigned slot, u32 expected) {
    if (scanError || slot >= count)
        return Status::Invalid;
    Book& item = rows[slot];
    if (item.pos.identity != expected)
        return Status::Changed;
    char path[PathSize];
    if (!bookPath(folder, item.name, path))
        return Status::Invalid;
    struct stat st{};
#ifdef ESP_PLATFORM
    if (stat(path, &st))
#else
    if (lstat(path, &st))
#endif
        return errno == ENOENT ? Status::Changed : Status::Disk;
    if (!S_ISREG(st.st_mode) || uint64_t(st.st_size) != item.bytes)
        return Status::Changed;
    {
        File input(path);
        Zip zip(input.f, item.bytes);
        if (!zip.init() || zip.identity != expected)
            return Status::Changed;
    }
    if (unlink(path))
        return Status::Disk;
    close();
    forget(expected);
    release(item);
    --count;
    memmove(rows + slot, rows + slot + 1, (count - slot) * sizeof(Book));
    rows[count] = {};
    cursor = 0;
    return Status::Ok;
}
void Library::close() {
    delete index;
    index = nullptr;
}
bool Library::load(unsigned ch, int direction) {
    // Keep the original spine numbering even across genuinely empty entries.
    index->boundary = false;
    while (ch < index->count) {
        if (ch == index->active)
            return true;
        if (index->parts.p[ch].length != Index::blank)
            ++reads;
        auto result = index->decode(ch, true);
        if (result == Index::Text)
            return true;
        if (result == Index::Failed)
            return false;
        ch = direction < 0 ? ch - 1 : ch + 1;
    }
    index->boundary = true;
    return false;
}
bool Library::atBoundary() const { return index && index->boundary; }
bool Library::last() const {
    if (!index || !index->body)
        return false;
    for (u32 i = index->active + 1; i < index->count; ++i)
        if (index->parts.p[i].length != Index::blank)
            return false;
    return true;
}
bool Library::open(unsigned b) {
    if (b >= count || scanError)
        return false;
    auto& item = rows[b];
    auto& pos = item.pos;
    if (!index || index->id != pos.identity) {
        close();
        index = new (std::nothrow) Index;
        if (!index || !bookPath(folder, item.name, index->path)) {
            close();
            return false;
        }
        File f(index->path);
        auto& zip = index->resources;
        zip.f = f.f;
        zip.fileSize = item.bytes;
        if (!zip.init() || zip.identity != pos.identity || !index->build(zip, nullptr)) {
            close();
            return false;
        }
        zip.f = nullptr;
        item.chapters = index->count;
    }
    Position target = pos;
    if (pos.resume && pos.finished < illustrated) {
        // Translate each reference once, independently. Old releases filtered
        // nav documents from the spine and omitted every inline image.
        u32 through = pos.chapter;
        if (pos.marked)
            through = std::max(through, pos.markCh);
        if (pos.resume > 1)
            through = std::max<u32>(through, pos.splitChapter);
        for (u32 i = 0, ordinal = 0; i < index->count && ordinal <= through; ++i) {
            auto& part = index->parts.p[i];
            if (!part.legacy)
                continue;
            bool current = ordinal == pos.chapter, mark = pos.marked && ordinal == pos.markCh,
                 split = pos.resume > 1 && ordinal == pos.splitChapter;
            if (pos.finished > 1 && !current && !mark && !split) {
                ++ordinal;
                continue;
            }
            File f(index->path);
            Array<u8> raw;
            Buffer old;
            if (!extract(f.f, part.member, raw) || !old.reserve(128))
                return false;
            old.used = 12;
            View html = slice(raw.p, part.member.bytes);
            bool present = chapter(old, html, 0, 0, nullptr);
            if (old.failed)
                return false;
            if (!present && pos.finished <= 1)
                continue;
            if (current || mark || split) {
                Buffer now;
                Pictures media;
                if (!now.reserve(128))
                    return false;
                now.used = 12;
                bool available = chapter(now, html, 0, 0, &media);
                if (now.failed)
                    return false;
                auto map = [&](u32 offset) -> u32 {
                    if (!present || !available || !offset)
                        return 0u;
                    u32 k = 0, end = dword(now.p + 8), n = dword(old.p + 8);
                    const u8* prev = old.p + dword(old.p + 4);
                    const u8* next = now.p + dword(now.p + 4);
                    for (u32 j = 0; j < n; ++j) {
                        u32 ch = word(prev + 2 * j);
                        // Table cells and captions may have acquired line
                        // breaks. Match visible characters, not whitespace.
                        if (ch <= 32)
                            continue;
                        while (k < end && word(next + 2 * k) != ch)
                            ++k;
                        if (k >= end)
                            return std::min(offset, end - 1);
                        if (j >= offset)
                            return k;
                        ++k;
                    }
                    return 0u;
                };
                if (current) {
                    target.chapter = i;
                    target.offset = map(pos.offset);
                }
                if (mark) {
                    target.markCh = i;
                    target.markAt = map(pos.markAt);
                }
                if (split) {
                    target.splitChapter = i;
                    target.resume = 1 + map(pos.resume - 1);
                }
            }
            ++ordinal;
        }
        target.finished = illustrated + (pos.finished == 1   ? 100
                                         : pos.finished >= 2 ? pos.finished - 2
                                                             : 0);
    }
    u32 start = pos.resume && target.chapter < index->count ? target.chapter : 0;
    if (!load(start, 1))
        return false;
    pos = target;
    pos.chapter = current();
    if (pos.offset >= length())
        pos.offset = 0;
    if (pos.markCh >= index->count || (pos.markCh == pos.chapter && pos.markAt >= length()))
        pos.marked = 0;
    if (pos.splitChapter >= index->count ||
        (pos.splitChapter == pos.chapter && pos.resume > length())) {
        pos.splitChapter = 0;
        pos.resume = 1;
    }
    return true;
}
bool Library::seek(unsigned b, unsigned ch, int direction) {
    return index && b < count && index->id == rows[b].pos.identity && load(ch, direction);
}
const char16_t* Library::heading(unsigned b, unsigned ch) const {
    if (index && index->id == rows[b].pos.identity && ch < index->count && index->parts.p[ch].caption)
        return index->parts.p[ch].caption;
    if (index && index->id == rows[b].pos.identity && ch < index->count &&
        index->parts.p[ch].length == Index::blank)
        return u"插图";
    return rows[b].title;
}
const char16_t* Library::text() const { return index ? index->body : nullptr; }
u32 Library::length() const {
    return index && index->active < index->count ? index->parts.p[index->active].length : 0;
}
u32 Library::current() const { return index ? index->active : 0; }
bool Library::hasHeading() const { return index && index->content && dword(index->content) != 0; }
bool Library::hasImages() const { return index && index->images.count; }
art::Size Library::imageSize(u32 offset) const {
    auto* picture = index ? index->images.find(offset) : nullptr;
    return picture ? picture->size : art::Size{};
}
const char16_t* Library::alternative(u32 offset) const {
    auto* picture = index ? index->images.find(offset) : nullptr;
    return picture ? picture->alt : nullptr;
}
const u8* Library::image(u32 offset, art::Size size) {
    auto* picture = index ? index->images.find(offset) : nullptr;
    if (!picture || !picture->size || !size || size.w > 800 || size.h > 800)
        return nullptr;
    for (unsigned i = 0; i < 2; ++i) {
        const auto& cached = index->cache[i];
        if (cached.at == offset && cached.size.w == size.w && cached.size.h == size.h) {
            index->recent = i;
            return cached.bits.p;
        }
    }
    File f(index->path);
    Array<u8> source;
    auto& slot = index->cache[1 - index->recent];
    slot.at = UINT32_MAX;
    if (!extract(f.f, picture->member, source) || !slot.bits.reserve((size.w + 7) / 8 * size.h) ||
        !art::render(source.p, picture->member.bytes, size, slot.bits.p))
        return nullptr;
    slot.size = size;
    slot.at = offset;
    index->recent = 1 - index->recent;
    return slot.bits.p;
}
size_t Library::residentText() const { return length() * 2; }

bool Library::indexed() const { return index && index->known == index->count; }
void Library::headings(unsigned first, unsigned n) {
    if (!index || first >= index->count)
        return;
    auto end = first + std::min<unsigned>(n, index->count - first);
    for (auto i = first; i < end; ++i) {
        auto& part = index->parts.p[i];
        if (!part.caption && !part.length) {
            ++reads;
            index->decode(i, false);
        }
    }
}
bool Library::idle() {
    // Write a single missing catalog entry. Never read ahead into the book.
    if (scanError || !storage[0])
        return false;
    while (cursor < count && rows[cursor].cached)
        ++cursor;
    if (cursor == count)
        return false;
    Book& item = rows[cursor++];
    item.cached = writeMeta(storage, item);
    return true;
}
int Library::percent(unsigned b) const {
    const auto& p = rows[b].pos;
    if (!p.resume)
        return 0;
    if (p.finished == 1 || p.finished == 102 || p.finished == complete)
        return 100;
    if (!index || index->id != p.identity || !length())
        return p.finished >= illustrated              ? int(p.finished - illustrated)
               : p.finished >= 2 && p.finished <= 101 ? int(p.finished - 2)
                                                      : 0;
    return index->percent(p.offset);
}

bool Library::describe(unsigned slot, const char* ticket, char* out, size_t cap) const {
    if (!out || !ticket || slot >= count)
        return false;
    const auto& file = rows[slot];
    size_t used = 0;
    auto put = [&](const char* s) {
        size_t n = strlen(s);
        if (n >= cap - used)
            return false;
        memcpy(out + used, s, n + 1);
        used += n;
        return true;
    };
    auto unicode = [&](unsigned c) {
        char code[8];
        snprintf(code, sizeof code, "\\u%04x", c & 0xffffu);
        return put(code);
    };
    auto label = [&](const char16_t* text) {
        for (unsigned k = 0; k < 160; ++k) {
            if (!text[k])
                return true;
            if (!unicode(text[k]))
                return false;
        }
        return unicode(0x2026);
    };
    if (!put("{\"id\":\"") || !put(ticket) || !put("\",\"title\":\"") || !label(file.title) ||
        !put("\",\"author\":\"") || !label(file.author) || !put("\",\"name\":\""))
        return false;
    for (auto p = file.name;; ++p) {
        auto c = *p;
        if (!c)
            return put("\"}");
        if (u8(c) < 32 || c == '"' || c == '\\') {
            if (!unicode(u8(c)))
                return false;
        } else {
            char one[] = {c, 0};
            if (!put(one))
                return false;
        }
    }
    return false;
}
} // namespace books
