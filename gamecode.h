// Max Payne 3 KEX: reading the game's own code and data in memory. Read-only: nothing here writes anything.
#pragma once
#include <cstddef>
#include <cstdint>

#include "pattern.h"

namespace kex {

// Pattern search over the game's code. It stays out of the part of the code the game keeps protected and skips any
// page that cannot be read.
PatternResult FindInGameCode(const char* pattern);

// True when every byte of [p, p + size) can be read.
bool IsReadableMemory(const void* p, size_t size);

// True when every byte of [p, p + size) can be read and written.
bool IsWritableMemory(const void* p, size_t size);

// True when [p, p + size) lies inside the game executable's image in memory and can be read.
bool IsGameMemory(const void* p, size_t size);

// True when [p, p + size) lies in the game's code outside the part it protects, and can be read: code the plugin may
// follow or call. Any address read out of the game's code is checked with this before it is used.
bool IsOpenGameCode(const void* p, size_t size);

// How often Windows was asked about memory since the last call, and how often a recent answer was used instead.
void MemoryQueryCounts(unsigned long* asked, unsigned long* known);

// The address written in a piece of the game's code. The game is a 32-bit program: its addresses are 4 bytes.
const uint8_t* AddressInCode(const uint8_t* code);

// Copies a value out of memory that may not be there any more. False (and `out` untouched) when it cannot be read.
template <typename T>
bool ReadMemory(const void* at, T* out) {
    if (!IsReadableMemory(at, sizeof(T))) return false;
    __builtin_memcpy(out, at, sizeof(T));
    return true;
}

// Stores a value in the game's data. False (and nothing written) when the place is not writable memory.
template <typename T>
bool WriteMemory(void* at, T value) {
    if (!IsWritableMemory(at, sizeof(T))) return false;
    __builtin_memcpy(at, &value, sizeof(T));
    return true;
}

}  // namespace kex
