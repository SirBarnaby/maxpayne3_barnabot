#include "command.h"

#include "gamedata.h"
#include "log.h"
#include "natives.h"

namespace kex {

namespace {

// Commands that were not called, so each is reported once.
uint32_t g_skipped[16];
int g_skippedCount = 0;

void ReportSkipped(uint32_t hash, const char* why) {
    for (int i = 0; i < g_skippedCount; ++i) {
        if (g_skipped[i] == hash) return;
    }
    if (g_skippedCount < 16) g_skipped[g_skippedCount++] = hash;
    Log("command: 0x%08X %s, call skipped", (unsigned)hash, why);
}

}  // namespace

CommandResult CallCommand(void* thread, uint32_t hash, const uint32_t* slots, int count) {
    CommandResult result;
    NativeFn handler = NativesInit() ? NativeHandler(hash) : nullptr;
    if (!handler) {
        ReportSkipped(hash, "is not in the game's command table");
        return result;
    }
    // A command the game answers from the protected part of its code is left alone.
    if (IsProtectedGameCode((const void*)handler)) {
        ReportSkipped(hash, "is answered by the game's protected code");
        return result;
    }
    uint32_t args[16] = {};
    for (int i = 0; i < count && i < 16; ++i) args[i] = slots[i];
    NativeCall call{thread, result.slot, (uint32_t)count, args};
    handler(&call);
    result.ok = true;
    return result;
}

}  // namespace kex
