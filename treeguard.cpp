#include "treeguard.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "gamecode.h"
#include "gamedata.h"
#include "log.h"
#include "worldtree.h"
#include "worldwatch.h"

namespace kex {

namespace {

using namespace worldtree;

// The tree's "take this thing out of the place this handle leads to" (exe+8024A0, thiscall on the tree, (thing,
// handle), ret 8), as exe+715050 calls it: it finds the place without making one, looks for the thing among that place's
// entries only, and takes that entry out (the thing itself is not touched, so a destroyed one is fine).
const uint32_t kTreeTakeOut = 0x8024A0;
const char kTreeTakeOutBytes[] = "8B 44 24 08 55 57 6A 00 50 8B E9 E8";
using TakeOutFn = void(__thiscall*)(void* tree, uint32_t thing, uint32_t handle);
const int kMostPlaces = 8192, kMostEntries = 6000, kMostLevels = 15, kMostSuspects = 64, kMostLines = 20;
const unsigned long kLookEveryMs = 1000, kLeavingEveryMs = 250;

struct Entry {
    uint32_t thing, place, handle;
};
Entry g_entries[kMostEntries];
// Second entries at a place their thing's handle does not lead to, seen by the last look and by this one.
struct Suspect {
    uint32_t thing, place;
};
Suspect g_suspects[2][kMostSuspects];
int g_suspectCount[2] = {}, g_suspectNow = 0;
int g_lines = 0, g_mended = 0;
unsigned long g_lastLook = 0;

TakeOutFn g_takeOut = nullptr;

// The tree now (null: none, or the game's code is not the researched one).
uint8_t* Tree() {
    static uint8_t* tree = nullptr;
    static bool refused = false;
    if (!tree && !refused) {
        const uint8_t* add = CheckedCode(kTreeAdd, kTreeAddBytes);
        const uint8_t* out = CheckedCode(kTreeTakeOut, kTreeTakeOutBytes);
        uint32_t holder = 0;
        refused = !add || !out || !ReadMemory(add + 6, &holder) || !IsGameMemory((const void*)(uintptr_t)holder, 4);
        if (refused) {
            Log("tree guard: the game's code is not the researched one here; the world's tree is left alone");
            return nullptr;
        }
        g_takeOut = (TakeOutFn)(uintptr_t)out;
        tree = (uint8_t*)(uintptr_t)holder;  // (the word that holds the tree: it is made again for each match)
        Log("tree guard: on: the world's tree is looked through once a second, and a destroyed or doubled entry is taken out the game's way");
    }
    uint32_t at = 0;
    return tree && ReadMemory(tree, &at) && at ? (uint8_t*)(uintptr_t)at : nullptr;
}

// Whether a thing with this method table has been destroyed: the game's destructors leave rage's datBase table in it,
// and a freed thing's first word may be anything (a table outside the game whose method +0x10 lies in no module).
bool InSomeModule(uint32_t address) {
    HMODULE module = nullptr;
    return address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                         (LPCWSTR)(uintptr_t)address, &module) && module;
}

bool Destroyed(uint32_t thing, uint32_t* table) {
    if (!ReadMemory((const uint8_t*)(uintptr_t)thing, table)) return true;
    if (!IsGameMemory((const void*)(uintptr_t)*table, 4)) {
        uint32_t method = 0;
        return !ReadMemory((const uint8_t*)(uintptr_t)*table + 0x10, &method) || !InSomeModule(method);
    }
    bool destroyed = false;
    GameClassOf(*table, &destroyed);
    return destroyed;
}

// Every entry of the tree with the handle of the place it sits at. Returns how many (-1: the tree could not be read).
int Gather(const uint8_t* first) {
    uint32_t levels = 0;
    if (!ReadMemory(first + kTreeLevels, &levels) || levels > kMostLevels) return -1;
    struct Place {
        uint32_t at, depth, way;
    };
    static Place places[kMostPlaces];
    int waiting = 0, count = 0;
    places[waiting++] = Place{(uint32_t)(uintptr_t)first, 0, 0};
    while (waiting > 0) {
        const Place place = places[--waiting];
        const auto* at = (const uint8_t*)(uintptr_t)place.at;
        uint32_t holder = 0, many = 0, entries = 0;
        if (ReadMemory(at + kPlaceEntries, &holder) && holder && ReadMemory((const uint8_t*)(uintptr_t)holder + kEntriesCount, &many) &&
            ReadMemory((const uint8_t*)(uintptr_t)holder + kEntriesAt, &entries) && entries) {
            for (uint32_t i = 0; i < many; ++i) {
                uint32_t thing = 0;
                if (!ReadMemory((const uint8_t*)(uintptr_t)(entries + i * kEntryBytes + kEntryThing), &thing) || !thing) continue;
                if (count >= kMostEntries) return count;
                g_entries[count++] = Entry{thing, place.at, (place.way << 12) | place.depth};
            }
        }
        if (place.depth >= levels) continue;
        for (uint32_t c = 0; c < 4; ++c) {
            uint32_t inner = 0;
            if (!ReadMemory(at + kPlaceInner + 4 * c, &inner) || !inner) continue;
            if (waiting >= kMostPlaces) return count;
            places[waiting++] = Place{inner, place.depth + 1, place.way | (c << (2 * (levels - 1 - place.depth)))};
        }
    }
    return count;
}

bool SuspectBefore(const Entry& entry) {
    const Suspect* last = g_suspects[g_suspectNow];
    for (int i = 0; i < g_suspectCount[g_suspectNow]; ++i)
        if (last[i].thing == entry.thing && last[i].place == entry.place) return true;
    return false;
}

void TakeOut(uint8_t* tree, const Entry& entry, uint32_t table, const char* why, const char* moment) {
    g_takeOut(tree, entry.thing, entry.handle);
    ++g_mended;
    if (g_lines++ >= kMostLines) return;
    bool destroyed = false;
    const char* name = GameClassOf(table, &destroyed);
    Log("tree guard: took out of the world's tree the entry at place %08X of the thing at %08X (%s, method table %08X): %s%s%s (%d so far)",
        (unsigned)entry.place, (unsigned)entry.thing, name ? name : "no class of the game", (unsigned)table, why, moment ? "; " : "",
        moment ? moment : "", g_mended);
}

// `only`: a thing about to be deleted, whose second entries go at once (no second look); the rest is left to the next look.
void Look(const char* moment, uint32_t only = 0) {
    uint8_t* tree = Tree();
    if (!tree) return;
    const int count = Gather(tree);
    if (count <= 0) return;
    std::sort(g_entries, g_entries + count, [](const Entry& a, const Entry& b) { return a.thing < b.thing; });
    Suspect* fresh = g_suspects[1 - g_suspectNow];
    int freshCount = 0;
    for (int start = 0, end = 0; start < count; start = end) {
        while (end < count && g_entries[end].thing == g_entries[start].thing) ++end;
        if (only && g_entries[start].thing != only) continue;
        uint32_t table = 0;
        if (Destroyed(g_entries[start].thing, &table)) {
            for (int i = start; i < end; ++i) TakeOut(tree, g_entries[i], table, "the thing is destroyed", moment);
            continue;
        }
        if (end - start < 2) continue;
        // (Doubled: the entry the thing's handle leads to stays, and so does the first one if none does.)
        uint32_t handle = 0;
        const bool known = ReadMemory((const uint8_t*)(uintptr_t)g_entries[start].thing + kThingInTree, &handle);
        int keep = start;
        for (int i = start; i < end && known; ++i)
            if (g_entries[i].handle == handle) keep = i;
        for (int i = start; i < end; ++i) {
            if (i == keep) continue;
            if (only || SuspectBefore(g_entries[i])) TakeOut(tree, g_entries[i], table, "a second entry of the thing, where its handle does not lead", moment);
            else if (freshCount < kMostSuspects) fresh[freshCount++] = Suspect{g_entries[i].thing, g_entries[i].place};
        }
    }
    if (only) return;  // (the suspects of the last full look stand)
    g_suspectNow = 1 - g_suspectNow;
    g_suspectCount[g_suspectNow] = freshCount;
}

}  // namespace

void TreeGuardStep(unsigned long now, bool leaving) {
    if (now - g_lastLook < (leaving ? kLeavingEveryMs : kLookEveryMs)) return;
    g_lastLook = now;
    Look(leaving ? "the session is leaving the match" : nullptr);
}

void TreeGuardLook(const char* moment) {
    g_lastLook = GetTickCount();
    Look(moment);
}

void TreeGuardBeforeDelete(const void* thing) {
    if (thing) Look("a body about to be deleted", (uint32_t)(uintptr_t)thing);
}

}  // namespace kex
