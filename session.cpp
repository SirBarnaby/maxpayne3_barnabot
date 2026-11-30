#include "session.h"

#include <cstdint>
#include <cstring>

#include "gamecode.h"
#include "log.h"
#include "netwatch.h"

namespace kex {

namespace {

bool g_knownBuild = false;
const uint8_t* g_lanFlag = nullptr;

// The lobby header code reads: "if the LAN flag is set, the title is MO_LAN". The pattern is that compare and the load
// of the text label; the label is checked too, so a chance match in another build cannot pass.
const uint8_t* FindLanFlag() {
    PatternResult code = FindInGameCode("80 3D ? ? ? ? 00 74 07 B8 ? ? ? ? EB 1E");
    if (code.count != 1) {
        Log("session: the LAN flag code matches %d times, expected 1", code.count);
        return nullptr;
    }
    const uint8_t* flag = AddressInCode(code.first + 2);
    const uint8_t* label = AddressInCode(code.first + 10);
    static const char kLabel[] = "MO_LAN";
    if (!IsGameMemory(label, sizeof kLabel) || memcmp(label, kLabel, sizeof kLabel) != 0 || !IsGameMemory(flag, 1)) {
        Log("session: the LAN flag code does not look as expected");
        return nullptr;
    }
    return flag;
}

}  // namespace

void SessionInit(bool knownBuild) {
    g_knownBuild = knownBuild;
    if (knownBuild) g_lanFlag = FindLanFlag();
    Log("session: LAN flag %s", g_lanFlag ? "found" : "not available, so nothing in the game will be changed");
}

int LanMode() { return g_lanFlag ? (*g_lanFlag != 0) : -1; }

const char* OfflineBlocker() {
    if (!g_knownBuild) return "this is not the game build the mod was made for";
    if (!g_lanFlag) return "the game's LAN flag was not found";
    if (NetWatchEstablishedCount() > 0) return "the game has been connected to another computer during this run";
    if (*g_lanFlag == 0) return "the game is not in LAN mode";
    return nullptr;
}

}  // namespace kex
