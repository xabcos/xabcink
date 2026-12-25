#include "inbox.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
namespace inbox {
namespace {
int hex(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
// A partially received large file carries its own name inside a temporary
// header. Restore the original bytes before validation and rename. A FAT
// rename interrupted after publishing can therefore never match this header.
using Prefix = char[32];
void marker(Prefix& prefix, const char* name) {
    memset(prefix, 0, sizeof prefix);
    snprintf(prefix, sizeof prefix, "XABC-PART/1 %.18s", name);
}
} // namespace
void recover(const char* folder) {
    if (!folder || strlen(folder) > 80)
        return;
    DIR* dir = opendir(folder);
    if (!dir)
        return;
    while (auto entry = readdir(dir)) {
        const char* name = entry->d_name;
        if (strlen(name) != 18 || strncmp(name, ".XABC-", 6) || strcmp(name + 14, ".tmp") ||
            strspn(name + 6, "0123456789abcdef") != 8)
            continue;
        char path[112];
        snprintf(path, sizeof path, "%s/%.18s", folder, name);
        int fd = open(path, O_RDONLY);
        if (fd < 0)
            continue;
        Prefix expected, actual;
        marker(expected, name);
        bool partial = read(fd, actual, sizeof actual) == sizeof actual &&
                       !memcmp(expected, actual, sizeof actual);
        if (!close(fd) && partial)
            unlink(path);
    }
    closedir(dir);
}
bool filename(const char* src, char (&name)[nameBytes]) {
    size_t n = 0;
    int continuation = 0;
    unsigned code = 0, min = 0;
    while (*src) {
        unsigned char c = *src++;
        if (c == '%') {
            if (hex(src[0]) < 0 || hex(src[1]) < 0)
                return false;
            c = hex(src[0]) * 16 + hex(src[1]);
            src += 2;
        }
        if (c < 32 || c == 127 || strchr("\\/:*?\"<>|", c) || n >= nameBytes - 1)
            return false;
        if (continuation) {
            if ((c & 192) != 128)
                return false;
            code = (code << 6) | (c & 63);
            if (--continuation == 0 &&
                (code < min || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff) ||
                 (code >= 0x202a && code <= 0x202e)))
                return false;
        } else if (c >= 0x80) {
            if (c < 0xc2 || c > 0xf4)
                return false;
            continuation = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
            code = c & (63 >> continuation);
            min = continuation == 3 ? 65536 : continuation == 2 ? 2048 : 128;
        }
        name[n++] = char(c);
    }
    name[n] = 0;
    return !continuation && n > 5 && name[0] != '.' && name[0] != ' ' &&
           !strcasecmp(name + n - 5, ".epub");
}
books::Status upload(Target t, const char* encoded, size_t bytes, uint32_t nonce, Receive read,
                     void* ctx) {
    using books::Status;
    char name[nameBytes], path[nameBytes + 82], stage[112];
    if (!bytes || !filename(encoded, name))
        return Status::Invalid;
    if (!t.library || !t.chunk || !t.folder || !read)
        return Status::Full;
    if (strlen(t.folder) > 80)
        return Status::Disk;
    snprintf(path, sizeof path, "%s/%s", t.folder, name);
    snprintf(stage, sizeof stage, "%s/.XABC-%08lx.tmp", t.folder, (unsigned long)nonce);
    struct stat st{};
    if (!stat(path, &st))
        return Status::Duplicate;
    if (errno != ENOENT)
        return Status::Disk;
    int fd = open(stage, O_CREAT | O_WRONLY | O_EXCL, 0600);
    if (fd < 0)
        return Status::Disk;
    Status result = Status::Ok;
    Prefix original{};
    const bool large = bytes > chunkBytes;
    bool first = large;
    while (bytes) {
        size_t target = bytes < chunkBytes ? bytes : chunkBytes;
        size_t offset = 0;
        while (offset < target) {
            int n = read(ctx, t.chunk + offset, target - offset);
            if (n <= 0 || size_t(n) > target - offset) {
                result = Status::Interrupted;
                break;
            }
            offset += n;
        }
        if (result != Status::Ok)
            break;
        if (first) {
            memcpy(original, t.chunk, sizeof original);
            Prefix tag;
            marker(tag, strrchr(stage, '/') + 1);
            memcpy(t.chunk, tag, sizeof tag);
        }
        if (write(fd, t.chunk, target) != ssize_t(target) || (first && fsync(fd))) {
            result = Status::Disk;
            break;
        }
        first = false;
        bytes -= target;
    }
    if (result == Status::Ok && large &&
        (lseek(fd, 0, SEEK_SET) != 0 || write(fd, original, sizeof original) != sizeof original))
        result = Status::Disk;
    if (result == Status::Ok && fsync(fd))
        result = Status::Disk;
    if (close(fd))
        result = Status::Disk;
    if (result == Status::Ok)
        result = t.library->publish(stage, path, name);
    if (result != Status::Ok)
        unlink(stage);
    return result;
}
} // namespace inbox
