// Max Payne 3 KEX: is this session an offline LAN one? The plan's "tripwire" lock.
//
// Everything that changes the game's behaviour asks here first. The answer comes from two passive readings:
//   - the game's own LAN mode flag (the byte that makes the lobby header say "LAN"), read from memory;
//   - the plugin's record of TCP connections the game completed with another computer during this run.
// Limit: the connection record is sampled once a second and does not see where UDP packets go.
#pragma once

namespace kex {

// Call once, with whether the executable is the researched build. On any other build the answer stays "blocked".
void SessionInit(bool knownBuild);

// 1 when the game is in its LAN mode, 0 when not, -1 when the flag could not be found.
int LanMode();

// Null when the game is in LAN mode and has stayed off the network; otherwise the reason, as a sentence for the log.
const char* OfflineBlocker();

}  // namespace kex
