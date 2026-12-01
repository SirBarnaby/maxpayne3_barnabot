// Max Payne 3 KEX: the game stays off Rockstar's servers without any firewall rule.
//
// Two layers, both inside the game's own process, both on from the first second of a run:
//  1. The game's own switch for playing without Social Club online, "-scOfflineOnly". The game turns it on by itself
//     when Steam is not signed in (that is why LAN opened with Steam in offline mode); the plugin turns it on in
//     memory instead, so Steam and the Rockstar launcher stay online as usual and only the game stays offline. The
//     game then treats the session like the Steam-offline runs: LAN opens, nothing signs in.
//  2. A LAN-only guard on the game's network calls: connections and packets may go to this computer and the local
//     network (private addresses, broadcast, multicast); everything else is refused as "network unreachable", and
//     name lookups of internet names find nothing. Every refusal is logged once with its address or name.
// Neither touches game code: the switch is one value in the game's data, the guard is import entries (the same kind
// of entry the lab's background mode already changes for ClipCursor).
//
// "network = online" in MP3Kex.ini leaves both off (story or online play with the plugin installed: bots then stay
// off in any session that reached the internet, as before). Lab words "noguard" and "noscoffline" turn one layer
// off for a diagnosis run.
#pragma once

namespace kex {

// Call once, as early as possible (before the game reads its command line), with the plugin's module handle.
void OfflineInit(void* pluginModule);

// Call about once a second: keeps the switch set until Social Club has started and guards modules loaded later.
void OfflineTick();

// The game was told to start Social Club offline (the switch is set in its data).
bool OfflineSwitchOn();

// How many connections, packets or name lookups to the internet the guard has refused so far.
int OfflineRefusals();

// For the badge in the LAN lobby (menu.cpp): -1 when the game is not kept offline (MP3Kex.ini says network = online,
// or a lab run left the guard off); otherwise how many internet calls the guard has refused so far. Also lent to the
// logic library (hostapi.h).
int OfflineHeld();

}  // namespace kex
