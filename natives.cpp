#include "natives.h"

#include "gamecode.h"
#include "log.h"

namespace kex {

namespace {

struct TableEntry {
    int32_t argInfo;
    NativeFn fn;
};

// The game's lookup is a member function (table in ecx, hash on the stack); __fastcall with an unused second register
// argument is the same call from plain C++.
#if defined(_WIN64)
using LookupFn = TableEntry* (*)(void* table, uint32_t unused, uint32_t hash);  // 64-bit builds exist only for tests
#else
using LookupFn = TableEntry*(__fastcall*)(void* table, uint32_t unused, uint32_t hash);
#endif

LookupFn g_lookup = nullptr;
void* g_table = nullptr;

bool Find() {
    PatternResult lookup = FindInGameCode("53 8B 59 04 85 DB");
    PatternResult table = FindInGameCode("B9 ? ? ? ? E8 ? ? ? ? 85 C0 75 07");
    Log("natives: lookup function matches %d, table pointer matches %d", lookup.count, table.count);
    if (lookup.count != 1 || table.count != 1) return false;

    const uint8_t* tableAddress = AddressInCode(table.first + 1);
    if (!IsGameMemory(tableAddress, 2 * sizeof(uint32_t))) {
        Log("natives: the table address is not inside the game");
        return false;
    }
    g_table = (void*)tableAddress;
    g_lookup = (LookupFn)lookup.first;
    return true;
}

// The game's entry for a command. Entries are static data of the game, so anything else is treated as "not there".
// An entry once found stays where it is (the game registers each command once, at its start), so it is remembered:
// looking it up and checking it for every call cost the game frames with many bots. (A command not registered yet
// is looked up again next time.)
const int kKnownEntries = 1024;  // (a power of two)
struct KnownEntry {
    volatile uint32_t hash;
    TableEntry* volatile entry;
};
KnownEntry g_known[kKnownEntries];

TableEntry* Entry(uint32_t hash) {
    KnownEntry& known = g_known[(hash ^ (hash >> 10)) & (kKnownEntries - 1)];
    if (hash && known.hash == hash && known.entry) return known.entry;
    TableEntry* entry = g_lookup ? g_lookup(g_table, 0, hash) : nullptr;
    if (!entry || !IsGameMemory(entry, sizeof *entry)) return nullptr;
    known.entry = nullptr;  // (a reader on another thread sees either nothing or a whole pair)
    known.hash = hash;
    known.entry = entry;
    return entry;
}

}  // namespace

bool NativesInit() {
    static const bool found = Find();
    return found;
}

NativeFn NativeHandler(uint32_t hash) {
    TableEntry* entry = Entry(hash);
    return entry ? entry->fn : nullptr;
}

bool NativeSetHandler(uint32_t hash, NativeFn handler) {
    TableEntry* entry = Entry(hash);
    if (!entry) return false;
    entry->fn = handler;
    return true;
}

}  // namespace kex
