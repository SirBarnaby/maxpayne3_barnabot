#include "solo.h"

#include <windows.h>

#include <cstdint>
#include <vector>

#include "gamecode.h"
#include "lab.h"
#include "lobby.h"
#include "log.h"
#include "scripttick.h"
#include "session.h"

namespace kex {

namespace {

struct Lowered {
    unsigned char* record;
    int32_t needed;    // what the game had there
    uint16_t matches;  // how many matches the list had to vote between; 0 = left alone
};

std::vector<Lowered> g_lowered;
bool g_available = false;

// Is a game hosted from the chosen list now: its lobby, its match, or the way from the match back to the lobby?
// The lobby's state says so, but 0 is both "in a match" and "in the LAN menu". A match follows the states 8 and 9
// and has its mode script running (the script starts up to 6 s after the state changes, and the lobby is back up to
// 6 s after the script stops); anything else is the LAN menu.
bool Hosting() {
    static bool hosting = false;
    static int lastSetUp = 0;       // the last state that was not 0
    static DWORD stateZeroAt = 0;
    const DWORD kLeftAfterQuietMs = 60000;  // (a mode script can wait 13 s inside one event: Payne Killer)
    const DWORD kNoSessionMs = 1500;
    const int state = LobbyState();
    // Out of a match through the pause menu, or sent out by the game: the session says 10 for a few seconds and
    // then 0. The hosting is over at once then; waiting for the quiet minute below left the game mode just played
    // out of the LAN menu for that minute.
    static bool leaving = false;
    static int lastSession = -2;
    const int session = SessionStateNow();
    if (session != lastSession) {
        Log("solo: the session's state went from %d to %d (lobby state %d)", lastSession, session, state);
        lastSession = session;
    }
    // (A fast machine passes 8, 9 and 10 within half a second, and this look, a few times a second, can miss any of
    // them: seen in the owner's game as 7, 9, 0. The session of a hosted game is never 0 otherwise, so a session
    // that is 0 for a moment with no lobby says the same.)
    static DWORD sessionNoneAt = 0;
    if (session == 9 || session == 10) leaving = true;
    if (session == 0 && state == 0 && hosting) {
        if (!sessionNoneAt) sessionNoneAt = GetTickCount() | 1;
        else if (GetTickCount() - sessionNoneAt >= kNoSessionMs) leaving = true;
    } else {
        sessionNoneAt = 0;
    }
    if (state >= 1) {  // (1 is passed on the way into the lobby: 3, 1, 6, 7 was seen)
        hosting = true;
        leaving = false;
        lastSetUp = state;
        stateZeroAt = 0;
        return true;
    }
    if (leaving && session == 0) {
        leaving = false;
        if (hosting) Log("solo: the player is out of the match (left it or was sent out); the hosting is over");
        return hosting = false;
    }
    if (state != 0 || !hosting || lastSetUp < 8) return hosting = false;
    const DWORD now = GetTickCount();
    if (!stateZeroAt) stateZeroAt = now ? now : 1;
    if (now - stateZeroAt >= kLeftAfterQuietMs && ScriptTickQuietMs() >= kLeftAfterQuietMs) hosting = false;
    return hosting;
}

// A list of one match gets the game's own host lobby (Launch Game, Change Options with every match setting) in
// place of the map vote. The list has its number back as soon as the game hosted from it is left, or the LAN menu
// would no longer show it.
void HostLobby(Lowered& entry, bool hosted) {
    uint16_t now = 0;
    if (!ReadMemory(entry.record + kModeMatches, &now)) return;
    if (hosted && now > 1 && !LabOption("votelobby")) {
        if (!WriteMemory(entry.record + kModeMatches, uint16_t{1})) return;
        entry.matches = now;
        Log("solo: the hosted list had %d matches to vote between; now 1, so the lobby has the match settings", (int)now);
    } else if (!hosted && entry.matches && now == 1) {
        WriteMemory(entry.record + kModeMatches, entry.matches);
        Log("solo: the list has its %d matches back", (int)entry.matches);
        entry.matches = 0;
    }
}

void LowerChosenMode() {
    unsigned char* record = LobbyModeRecord();
    const bool hosted = Hosting();
    for (Lowered& known : g_lowered) {
        if (known.record != record) HostLobby(known, false);
    }
    int32_t needed = 0;
    if (!record || !ReadMemory(record + kModeMinPlayers, &needed)) return;
    for (Lowered& known : g_lowered) {
        if (known.record != record) continue;
        // The game may have put its number back; it is lowered again without a new line.
        if (needed > 1) WriteMemory(record + kModeMinPlayers, int32_t{1});
        HostLobby(known, hosted);
        return;
    }
    if (needed > 1 && !WriteMemory(record + kModeMinPlayers, int32_t{1})) return;
    g_lowered.push_back({record, needed, 0});
    if (needed > 1) Log("solo: the chosen mode needed %d players to start; now 1", (int)needed);
    HostLobby(g_lowered.back(), hosted);
}

void GiveBack() {
    for (Lowered& entry : g_lowered) {
        int32_t now = 0;
        if (entry.needed > 1 && ReadMemory(entry.record + kModeMinPlayers, &now) && now == 1) {
            WriteMemory(entry.record + kModeMinPlayers, entry.needed);
        }
        HostLobby(entry, false);
    }
    g_lowered.clear();
}

}  // namespace

int SoloTick() {
    const char* blocker = OfflineBlocker();
    if (!blocker) {
        LowerChosenMode();
        if (g_available) return 0;
        g_available = true;
        Log("solo: available. The game is in LAN mode and has stayed off the network");
        return 1;
    }
    if (!g_available) return 0;
    g_available = false;
    GiveBack();
    Log("solo: off, because %s. Every mode has its own player number back", blocker);
    return -1;
}

}  // namespace kex
