// Max Payne 3 KEX: what the plugin (MP3Kex.asi) lends to its logic library (MP3KexLogic.dll).
//
// The part of the plugin that is still being worked out (the bot's body and the player bridge) lives in a second
// library that the plugin loads from its own folder and loads again whenever the file changes. That way a new build
// can be tried in a running match without starting the game again. Everything that touches the game stays in the
// plugin; the logic library reaches it through this table.
#pragma once
#include <cstddef>
#include <cstdint>

#include "natives.h"
#include "pattern.h"

namespace kex {

struct HostApi {
    uint32_t size;  // sizeof(HostApi), so a mismatched pair refuses to work together
    void (*logLine)(const char* text);
    bool (*labOption)(const char* word);
    NativeFn (*nativeHandler)(uint32_t hash);
    bool (*nativeSetHandler)(uint32_t hash, NativeFn handler);
    bool (*isReadable)(const void* p, size_t size);
    bool (*isWritable)(const void* p, size_t size);
    bool (*isGameMemory)(const void* p, size_t size);
    unsigned long (*scriptQuietMs)();
    PatternResult (*findInGameCode)(const char* pattern);  // outside the protected start of the game's code
    bool (*isOpenGameCode)(const void* p, size_t size);
    int (*offlineHeld)();  // offline.h
    void (*memoryCounts)(unsigned long* asked, unsigned long* known);  // gamecode.h
};

// The logic library's exports.
using LogicStartFn = int (*)(const HostApi* api);            // 1 = ready
using LogicWorkFn = void (*)(void* scriptThread, unsigned long nowMs);
using LogicHandlersFn = void (*)(int on);
using LogicStopFn = void (*)();

}  // namespace kex
