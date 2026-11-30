// Max Payne 3 KEX: a passive record of the game's lobby while it is in LAN mode.
//
// Reads three numbers from the game's lobby object once a second (its state, and how many players the chosen mode
// needs and allows) and logs them when they change. It writes nothing and calls nothing in the game. Its purpose is
// the test log: it shows how far a match start got. Outside LAN mode it does not look at the lobby at all.
#pragma once

namespace kex {

// Call once, with whether the executable is the researched build. On any other build this module stays idle.
void LobbyInit(bool knownBuild);

// Call a few times a second.
void LobbyTick();

// The lobby's state as LobbyTick last read it (7: players wait and vote, 8: starting, 9: match started, 0: in a
// match); -1 when there is no lobby or the game is not in LAN mode.
int LobbyState();

// The record of the mode chosen in the lobby (game data), or null when there is no lobby or no mode. Only in LAN mode.
unsigned char* LobbyModeRecord();

// Where a mode record keeps how many players the mode needs before it may start (a 4-byte number).
const int kModeMinPlayers = 0x38;
const int kModeMatches = 0x30;  // 16-bit: how many matches the chosen list holds; 1 = a single mode, hosted with the match settings

}  // namespace kex
