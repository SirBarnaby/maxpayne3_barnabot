// Max Payne 3 KEX: access to the game's script commands ("natives").
//
// The game keeps a table from command hash to handler. Mode scripts call commands through it, so answering a command
// differently for the scripts means swapping the handler in that table: a data write, no game code is patched.
// The table and its lookup function are found by byte pattern (the same two patterns MaxPayne3.FusionFix uses).
#pragma once
#include <cstdint>

#if defined(_WIN32) && !defined(_WIN64)
#define KEX_NATIVE_CALL __cdecl
#else
#define KEX_NATIVE_CALL  // tests off the game's platform
#endif

namespace kex {

// What a handler receives: where to write results and where the arguments are. One slot is 4 bytes.
struct NativeCall {
    void* thread;
    uint32_t* results;
    uint32_t argCount;
    uint32_t* args;
};

using NativeFn = void(KEX_NATIVE_CALL*)(NativeCall*);

// Finds the table, once. False when a pattern does not match exactly once (unknown game build): nothing is touched then.
bool NativesInit();

// The handler now in the table for a command, or null while the game has not registered the command yet.
NativeFn NativeHandler(uint32_t hash);

// Puts `handler` in the table. False when the command is not registered.
bool NativeSetHandler(uint32_t hash, NativeFn handler);

}  // namespace kex
