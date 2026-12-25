#pragma once
#include <cerrno>
#include <sys/stat.h>

namespace books {
// A fresh card uses the new names. Never move or overwrite a previous reader's files.
inline const char* cardPath(const char* current, const char* previous) {
    struct stat st{};
    return stat(current, &st) != 0 && errno == ENOENT && stat(previous, &st) == 0
               ? previous
               : current;
}
} // namespace books
