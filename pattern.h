// Max Payne 3 KEX: byte pattern search ("B9 ? ? ? ? E8"), used to find game code that has no fixed address.
#pragma once
#include <cstddef>
#include <cstdint>

namespace kex {

struct PatternResult {
    const uint8_t* first = nullptr;  // first match, or null
    int count = 0;                   // matches in the range; anything but 1 means "do not trust it"
};

// Text form: hex bytes separated by spaces, "?" for any byte.
PatternResult FindPattern(const uint8_t* begin, const uint8_t* end, const char* pattern);

}  // namespace kex
