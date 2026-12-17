#include "pattern.h"

#include <cstdlib>
#include <cstring>

namespace kex {

PatternResult FindPattern(const uint8_t* begin, const uint8_t* end, const char* pattern) {
    uint8_t bytes[64];
    bool wild[64];
    size_t n = 0;
    for (const char* p = pattern; *p && n < sizeof bytes;) {
        if (*p == ' ') { ++p; continue; }
        if (*p == '?') {
            wild[n] = true;
            bytes[n++] = 0;
            while (*p == '?') ++p;
        } else {
            char* stop = nullptr;
            wild[n] = false;
            bytes[n++] = (uint8_t)strtoul(p, &stop, 16);
            p = stop;
        }
    }

    PatternResult result;
    if (n == 0 || wild[0] || (size_t)(end - begin) < n) return result;
    const uint8_t* last = end - n;
    for (const uint8_t* at = begin; at <= last; ++at) {
        at = (const uint8_t*)memchr(at, bytes[0], (size_t)(last - at) + 1);
        if (!at) break;
        size_t i = 1;
        while (i < n && (wild[i] || at[i] == bytes[i])) ++i;
        if (i == n) {
            if (result.count == 0) result.first = at;
            ++result.count;
        }
    }
    return result;
}

}  // namespace kex
