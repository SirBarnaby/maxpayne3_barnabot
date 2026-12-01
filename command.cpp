#include "command.h"

#include <windows.h>

#include <cstdio>

#include "gamecode.h"
#include "gamedata.h"
#include "log.h"
#include "natives.h"
#include "pattern.h"
#include "perf.h"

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

// ---- Texts as script addresses (ScriptText) ----
// The game's decoder of a script address (static 0x10FC540): kind = top 3 bits, place = the rest; kinds 1 and 2
// count from the script's stack, 3 from the globals, 4 from the program, 5 is a pointer kept on the stack, and kind 0
// (and anything above 5) counts from a fixed buffer in the game's data. Found through TASK_PLAY_ANIM's handler, whose
// first two arguments are texts.
const char kPlayAnimHandler[] = "53 56 8B 74 24 0C 8B 46 0C 57 8B 38 8D 48 04 8B 06 50 E8";
const char kDecoder[] = "8B 09 8B C1 C1 F8 1D 83 E0 07 81 E1 FF FF FF 1F A3 ? ? ? ? 89 0D ? ? ? ? 83 F8 05 77 ? FF 24 85";
const uint32_t kPlaceMask = 0x1FFFFFFFu;
const int kTextSlots = 64, kTextRoom = 64;

bool g_textLooked = false;
uintptr_t g_textBase = 0;  // where kind 0 counts from
char* g_textArena = nullptr;
int g_textNext = 0;

bool CodeMatches(const uint8_t* code, const char* pattern, size_t length) {
    return IsGameMemory(code, length) && FindPattern(code, code + length, pattern).first == code;
}

uintptr_t FindTextBase() {
    auto handler = (const uint8_t*)NativeHandler(kTaskPlayAnim);
    if (!handler || !CodeMatches(handler, kPlayAnimHandler, 23)) return 0;
    int32_t rel = 0;
    memcpy(&rel, handler + 19, sizeof rel);
    const uint8_t* decoder = handler + 23 + rel;
    if (IsProtectedGameCode(decoder) || !CodeMatches(decoder, kDecoder, 35)) return 0;
    uint32_t table = 0, kindZero = 0, base = 0;
    if (!ReadMemory(decoder + 35, &table) || !ReadMemory((const uint8_t*)(uintptr_t)table, &kindZero)) return 0;
    auto code = (const uint8_t*)(uintptr_t)kindZero;
    if (!CodeMatches(code, "B8 ? ? ? ? A3", 6) || !ReadMemory(code + 1, &base)) return 0;
    return base;
}

// One page of memory within reach of kind 0 (above its place, less than 512 MB on).
char* ArenaNear(uintptr_t base) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const uintptr_t step = info.dwAllocationGranularity;
    for (uintptr_t at = (base + step) & ~(step - 1); at + step < base + kPlaceMask; at += step) {
        MEMORY_BASIC_INFORMATION region;
        if (!VirtualQuery((const void*)at, &region, sizeof region)) break;
        if (region.State != MEM_FREE) {
            at = ((uintptr_t)region.BaseAddress + region.RegionSize + step - 1) & ~(step - 1);
            at -= step;  // (the loop adds it back)
            continue;
        }
        if (void* page = VirtualAlloc((void*)at, kTextSlots * kTextRoom, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return (char*)page;
    }
    return nullptr;
}

// The next slot of the arena within reach of kind 0, or null when there is none.
char* ArenaSlot() {
    if (!g_textLooked) {
        g_textLooked = true;
        g_textBase = FindTextBase();
        if (g_textBase) g_textArena = ArenaNear(g_textBase);
        if (!g_textArena) {
            Log("command: texts cannot be handed to the game's commands (%s)", g_textBase ? "no free memory within reach" : "its code does not look as expected");
        } else {
            Log("command: texts for the game's commands are kept at %p (counted from %p)", (void*)g_textArena, (void*)g_textBase);
        }
    }
    return g_textArena ? g_textArena + (g_textNext++ % kTextSlots) * kTextRoom : nullptr;
}

uint32_t ScriptAddress(const char* slot) {
    const uintptr_t place = (uintptr_t)slot - g_textBase;
    return place <= kPlaceMask ? (uint32_t)place : 0;
}

}  // namespace

uint32_t ScriptText(const char* text) {
    char* slot = text ? ArenaSlot() : nullptr;
    if (!slot) return 0;
    snprintf(slot, kTextRoom, "%s", text);
    return ScriptAddress(slot);
}

uint32_t ScriptCell(uint32_t value, uint32_t** cell) {
    char* slot = ArenaSlot();
    if (!slot) return 0;
    memcpy(slot, &value, sizeof value);
    if (cell) *cell = (uint32_t*)(void*)slot;
    return ScriptAddress(slot);
}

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
    PerfCommand();
    NativeCall call{thread, result.slot, (uint32_t)count, args};
    const uint64_t start = PerfNow();
    handler(&call);
    PerfCommandTook(hash, PerfNow() - start);
    result.ok = true;
    return result;
}

}  // namespace kex
