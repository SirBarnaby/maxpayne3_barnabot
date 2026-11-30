// Runs on the build machine: the solo start logic (solo.cpp) against stand-in mode records and a stand-in session.
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "../gamecode.h"
#include "../lobby.h"
#include "../session.h"
#include "../solo.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

namespace {
struct Record {
    unsigned char bytes[0x40] = {};
    void SetMin(int32_t v) { memcpy(bytes + kex::kModeMinPlayers, &v, 4); }
    int32_t Min() const { int32_t v; memcpy(&v, bytes + kex::kModeMinPlayers, 4); return v; }
};
Record g_deathmatch, g_gangWars, g_coop;
Record* g_chosen = nullptr;
const char* g_blocker = "the game is not in LAN mode";
bool g_writable = true;
}  // namespace

namespace kex {
void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printf("  log: ");
    vprintf(fmt, args);
    printf("\n");
    va_end(args);
}
unsigned char* LobbyModeRecord() { return g_chosen ? g_chosen->bytes : nullptr; }
const char* OfflineBlocker() { return g_blocker; }
bool IsReadableMemory(const void* p, size_t) { return p != nullptr; }
bool IsWritableMemory(const void* p, size_t) { return p != nullptr && g_writable; }
}  // namespace kex

int main() {
    g_deathmatch.SetMin(2);
    g_gangWars.SetMin(4);
    g_coop.SetMin(1);

    // Not an offline LAN session: nothing is touched, whatever is chosen.
    g_chosen = &g_deathmatch;
    CHECK(kex::SoloTick() == 0 && g_deathmatch.Min() == 2);

    // Offline LAN session with no mode chosen yet: available, nothing to change.
    g_blocker = nullptr;
    g_chosen = nullptr;
    CHECK(kex::SoloTick() == 1);
    CHECK(kex::SoloTick() == 0);

    // A mode that needs 2 is chosen, then one that needs 4, then one that needs 1 anyway.
    g_chosen = &g_deathmatch;
    CHECK(kex::SoloTick() == 0 && g_deathmatch.Min() == 1);
    g_chosen = &g_gangWars;
    CHECK(kex::SoloTick() == 0 && g_gangWars.Min() == 1 && g_deathmatch.Min() == 1);
    g_chosen = &g_coop;
    CHECK(kex::SoloTick() == 0 && g_coop.Min() == 1);

    // The game writes its own number back (say, on reloading the mode): lowered again, and the original is kept.
    g_chosen = &g_deathmatch;
    g_deathmatch.SetMin(2);
    CHECK(kex::SoloTick() == 0 && g_deathmatch.Min() == 1);

    // The session stops being an offline LAN one: every record gets its own number back.
    g_blocker = "the game has been connected to another computer during this run";
    CHECK(kex::SoloTick() == -1);
    CHECK(g_deathmatch.Min() == 2 && g_gangWars.Min() == 4 && g_coop.Min() == 1);
    CHECK(kex::SoloTick() == 0 && g_deathmatch.Min() == 2);

    // Available again later: works again from the game's numbers.
    g_blocker = nullptr;
    CHECK(kex::SoloTick() == 1 && g_deathmatch.Min() == 1);

    // A number the game changed to something else meanwhile is not overwritten when giving back.
    g_deathmatch.SetMin(3);
    g_blocker = "the game is not in LAN mode";
    CHECK(kex::SoloTick() == -1 && g_deathmatch.Min() == 3);

    // Memory that cannot be written: nothing changes and nothing breaks.
    g_deathmatch.SetMin(2);
    g_writable = false;
    g_blocker = nullptr;
    CHECK(kex::SoloTick() == 1 && g_deathmatch.Min() == 2);

    printf(g_failed ? "%d check(s) FAILED\n" : "all solo checks passed\n", g_failed);
    return g_failed ? 1 : 0;
}
