#include "listguard.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>

#include "gamecode.h"
#include "gamedata.h"
#include "log.h"
#include "worldwatch.h"

namespace kex {

namespace {

// Where the game's code names the list's owner: "push ecx; mov ecx, <owner>; call <a walk of it>" (exe+2FE930).
const uint32_t kOwnerNamedAt = 0x2FE930;
const char kOwnerNamedBytes[] = "51 B9 ?? ?? ?? ?? E8";
// The walk that crashed (exe+25A310): "push esi; push edi; mov esi, ecx; xor edi, edi; cmp [esi+8], edi; mov byte
// [esi+18h], 1": the owner's count at +8, its "walking now" byte at +0x18, the first node at +0 (exe+1E6870 goes
// along the nodes' +4).
const uint32_t kWalkAt = 0x25A310;
const char kWalkBytes[] = "56 57 8B F1 33 FF 39 7E 08 C6 46 18 01";
const int kOwnerFirst = 0x0, kOwnerCount = 0x8, kOwnerWalking = 0x18;
const int kMostNodes = 1024;
const unsigned long kLookEveryMs = 250;
const int kMostClassLines = 40, kMostMendLines = 20;

struct Node {
    uint32_t thing, next;
};
// What a look knew of each thing in the list: its address and its method table when it was last seen whole. Two
// tables, the last look's and the one this look fills, swapped after each look.
struct Known {
    uint32_t at, table;
};
Known g_known[2][kMostNodes];
int g_knownCount = 0, g_knownNow = 0;
// The classes seen whole in the list in this launch (a line for each new one).
uint32_t g_classes[64] = {};
int g_classCount = 0, g_classLines = 0, g_mendLines = 0;
unsigned long g_lastLook = 0;

const uint8_t* Owner() {
    static const uint8_t* owner = nullptr;
    static bool refused = false;
    if (owner || refused) return owner;
    const uint8_t* named = CheckedCode(kOwnerNamedAt, kOwnerNamedBytes);
    uint32_t word = 0;  // (gamecode.cpp's AddressInCode lives in the plugin, not this library)
    const auto* at = named && CheckedCode(kWalkAt, kWalkBytes) && ReadMemory(named + 2, &word) ? (const uint8_t*)(uintptr_t)word : nullptr;
    if (!at || !IsGameMemory(at, kOwnerWalking + 1)) {
        refused = true;
        Log("list guard: the game's code is not the researched one here; the listener list is left alone");
        return nullptr;
    }
    owner = at;
    Log("list guard: on: the listener list of exe+%lX is looked through four times a second, and a destroyed thing in it is skipped",
        (unsigned long)(owner - (const uint8_t*)GetModuleHandleW(nullptr)));
    return owner;
}

const char* NameOf(uint32_t table, char* out, size_t size) {
    bool destroyed = false;
    const char* name = GameClassOf(table, &destroyed);
    if (name) return name;
    snprintf(out, size, "no class of the game (method table %08X)", (unsigned)table);
    return out;
}

bool KnownClass(uint32_t table) {
    for (int i = 0; i < g_classCount; ++i)
        if (g_classes[i] == table) return true;
    return false;
}

uint32_t KnownTable(uint32_t at) {
    const Known* last = g_known[g_knownNow];
    for (int i = 0; i < g_knownCount; ++i)
        if (last[i].at == at) return last[i].table;
    return 0;
}

// Whether a thing with this method table has been destroyed: the game's destructors leave rage's datBase table in it
// (its methods are empty ones), and a freed thing's first word may be anything. A table of the game's that has no type
// record is left alone, and so is a table outside the game whose method the walk calls (+0x10) lies in a module's code
// (a copied table, as the plugin's own menu rows have): only those two are taken for destroyed.
bool InSomeModule(uint32_t address) {
    HMODULE module = nullptr;
    return address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                         (LPCWSTR)(uintptr_t)address, &module) && module;
}

bool Destroyed(uint32_t table) {
    const int kWalkedMethod = 0x10;
    if (!IsGameMemory((const void*)(uintptr_t)table, 4)) {
        uint32_t method = 0;
        return !ReadMemory((const uint8_t*)(uintptr_t)table + kWalkedMethod, &method) || !InSomeModule(method);
    }
    bool destroyed = false;
    GameClassOf(table, &destroyed);
    return destroyed;
}

void NoteClass(uint32_t table, int count, const char* moment) {
    if (g_classCount < (int)(sizeof g_classes / sizeof g_classes[0])) g_classes[g_classCount++] = table;
    if (g_classLines >= kMostClassLines) return;
    ++g_classLines;
    char buffer[48];
    Log("list guard: a %s is in the listener list (%d thing(s) in it%s%s)", NameOf(table, buffer, sizeof buffer), count, moment ? "; " : "",
        moment ? moment : "");
}

// Empties the node of a destroyed thing: every walk of the game skips a node whose thing is null.
void Mend(uint8_t* node, uint32_t at, uint32_t table, const char* moment) {
    const bool emptied = WriteMemory(node, uint32_t{0});
    if (g_mendLines++ >= kMostMendLines) return;
    char wasBuffer[48], nowBuffer[48];
    const uint32_t before = KnownTable(at);
    Log("list guard: a DESTROYED thing is in the listener list at %08X (now %s; it was %s)%s%s: %s", (unsigned)at, NameOf(table, nowBuffer, sizeof nowBuffer),
        before ? NameOf(before, wasBuffer, sizeof wasBuffer) : "a thing never seen whole", moment ? " at " : "", moment ? moment : "",
        emptied ? "its node emptied, so the game's walks skip it" : "its node could not be written");
}

void Look(const char* moment) {
    const uint8_t* owner = Owner();
    if (!owner) return;
    int32_t count = 0;
    uint8_t walking = 0;
    uint32_t node = 0;
    // (Not while the game is inside a walk of its own: this runs on the script thread, between the game's own steps.)
    if (!ReadMemory(owner + kOwnerCount, &count) || !ReadMemory(owner + kOwnerWalking, &walking) || walking || count <= 0 ||
        !ReadMemory(owner + kOwnerFirst, &node)) {
        return;
    }
    Known* fresh = g_known[1 - g_knownNow];
    int freshCount = 0;
    for (int i = 0; i < count && i < kMostNodes && node; ++i) {
        auto* place = (uint8_t*)(uintptr_t)node;
        Node read{};
        uint32_t table = 0;
        if (!ReadMemory(place, &read)) break;
        if (read.thing && ReadMemory((const uint8_t*)(uintptr_t)read.thing, &table)) {
            if (KnownClass(table)) {
                fresh[freshCount++] = Known{read.thing, table};
            } else if (Destroyed(table)) {
                Mend(place, read.thing, table, moment);
            } else {
                NoteClass(table, count, moment);
                fresh[freshCount++] = Known{read.thing, table};
            }
        }
        node = read.next;
    }
    g_knownNow = 1 - g_knownNow;
    g_knownCount = freshCount;
}

}  // namespace

void ListGuardStep(unsigned long now) {
    if (now - g_lastLook < kLookEveryMs) return;
    g_lastLook = now;
    Look(nullptr);
}

void ListGuardLook(const char* moment) {
    g_lastLook = GetTickCount();
    Look(moment);
}

}  // namespace kex
