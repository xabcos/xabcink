// Freestanding shims for the offline preview. No network, no JS imports.
#include <stdint.h>
extern "C" void* memcpy(void* d, const void* s, uint32_t n) {
    auto* p = (uint8_t*)d;
    auto* q = (const uint8_t*)s;
    while (n--)
        *p++ = *q++;
    return d;
}
extern "C" void* memset(void* d, int value, uint32_t n) {
    auto* p = (uint8_t*)d;
    while (n--)
        *p++ = value;
    return d;
}
