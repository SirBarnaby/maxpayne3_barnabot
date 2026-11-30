// Max Payne 3 KEX: a place to run the plugin's own work on the game's script thread.
//
// Script commands may only be called from the thread the game runs its scripts on. Every multiplayer mode script
// asks the game for its next event in a loop (the command SEV_NEXT_EVENT). While the session is an offline LAN one,
// the handler of that command in the game's command table is swapped for one that passes the call on unchanged and
// then, a few times a second, runs the plugin's work. The moment the session stops being an offline LAN one the
// game's own handler is put back. A data write in the command table; no game code is patched.
#pragma once

namespace kex {

// `scriptThread` is the game's script thread object for the script that asked; `nowMs` is a running clock.
using ScriptWork = void (*)(void* scriptThread, unsigned long nowMs);

void ScriptTickInit(bool knownBuild, ScriptWork work);

// Call a few times a second from the plugin's own thread. Returns +1 when the work was switched on, -1 when off.
int ScriptTickUpdate();

// How long ago a mode script last asked for an event, in ms. Very large when none ever did.
unsigned long ScriptTickQuietMs();

// The state the game's network session says it is in (7 in a match, 10 while the player is taken out of one, 0 with
// no session); -1 when it cannot be read.
int SessionStateNow();

// Call a few times a second from the plugin's own thread: logs where a mode script stands when it stops asking for
// events (lab aid).
void ScriptTickWatch();

}  // namespace kex
