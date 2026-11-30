#include "lobby.h"

#include <cstdint>

#include "gamecode.h"
#include "log.h"
#include "session.h"

namespace kex {

namespace {

// Where the game keeps the pointer to its lobby object.
const uint8_t* g_lobbyPointer = nullptr;

// The lobby's state as LobbyTick last read it; -1: no lobby, or not in LAN mode.
int g_state = -1;

// Offsets inside the lobby object and the mode record it points to (researched build).
const int kLobbyState = 0x18, kLobbyMode = 0x24, kModeMaxPlayers = 0x3C;
// The state the game's own "has the match started" command tests for.
const int kStateMatchStarted = 9;

struct LobbyView {
    int state = -1;  // -1: there is no lobby object
    int minPlayers = -1, maxPlayers = -1;  // -1: no mode chosen
    bool operator==(const LobbyView&) const = default;
};

// The game's "has the match started" check is: call the lobby accessor, compare the state with 9. The accessor is a
// single "load the pointer and return", and the pointer's address is read from it.
const uint8_t* FindLobbyPointer() {
    PatternResult check = FindInGameCode("E8 ? ? ? ? 33 C9 83 78 18 09 0F 94 C1 8A C1 C3");
    if (check.count != 1) {
        Log("lobby: the match-started check matches %d times, expected 1", check.count);
        return nullptr;
    }
    int32_t distance = 0;
    __builtin_memcpy(&distance, check.first + 1, sizeof distance);
    const uint8_t* accessor = check.first + 5 + distance;
    if (!IsGameMemory(accessor, 6) || accessor[0] != 0xA1 || accessor[5] != 0xC3) {
        Log("lobby: the lobby accessor does not look as expected");
        return nullptr;
    }
    const uint8_t* pointer = AddressInCode(accessor + 1);
    return IsGameMemory(pointer, sizeof(uint32_t)) ? pointer : nullptr;
}

LobbyView Look() {
    LobbyView view;
    uint32_t lobby = 0, mode = 0;
    if (!ReadMemory(g_lobbyPointer, &lobby) || !lobby) return view;
    auto at = (const uint8_t*)(uintptr_t)lobby;
    if (!ReadMemory(at + kLobbyState, &view.state)) return {};
    if (ReadMemory(at + kLobbyMode, &mode) && mode) {
        auto record = (const uint8_t*)(uintptr_t)mode;
        if (!ReadMemory(record + kModeMinPlayers, &view.minPlayers) || !ReadMemory(record + kModeMaxPlayers, &view.maxPlayers)) {
            view.minPlayers = view.maxPlayers = -1;
        }
    }
    return view;
}

}  // namespace

void LobbyInit(bool knownBuild) {
    if (knownBuild) g_lobbyPointer = FindLobbyPointer();
    Log("lobby: state record %s", g_lobbyPointer ? "available" : "not available");
}

unsigned char* LobbyModeRecord() {
    uint32_t lobby = 0, mode = 0;
    if (!g_lobbyPointer || LanMode() != 1 || !ReadMemory(g_lobbyPointer, &lobby) || !lobby) return nullptr;
    if (!ReadMemory((const uint8_t*)(uintptr_t)lobby + kLobbyMode, &mode)) return nullptr;
    return (unsigned char*)(uintptr_t)mode;
}

int LobbyState() { return g_state; }

void LobbyTick() {
    static LobbyView logged;
    static bool watching = false;
    if (!g_lobbyPointer) return;
    if (LanMode() != 1) {
        watching = false;
        g_state = -1;
        return;
    }
    LobbyView view = Look();
    g_state = view.state;
    if (watching && view == logged) return;
    watching = true;
    logged = view;
    if (view.state < 0) {
        Log("lobby: none");
    } else if (view.minPlayers < 0) {
        Log("lobby: state %d%s, no mode chosen", view.state, view.state == kStateMatchStarted ? " (match started)" : "");
    } else {
        Log("lobby: state %d%s, the chosen mode needs %d to %d players", view.state,
            view.state == kStateMatchStarted ? " (match started)" : "", view.minPlayers, view.maxPlayers);
    }
}

}  // namespace kex
