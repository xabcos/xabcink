#pragma once
#include "epub.h"
namespace inbox {
constexpr size_t chunkBytes = 16 * 1024;
constexpr size_t nameBytes = books::nameCapacity;
bool filename(const char* src, char (&name)[nameBytes]);
using Receive = int (*)(void* context, uint8_t* dest, size_t bytes);
struct Target {
    const char* folder;
    books::Library* library;
    uint8_t* chunk;
};
// Only call before starting the single transfer worker.
void recover(const char* folder);
books::Status upload(Target t, const char* encoded, size_t bytes, uint32_t nonce, Receive recv,
                     void* context);
} // namespace inbox
