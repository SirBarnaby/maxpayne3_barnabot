// Max Payne 3 KEX: Dead Men Walking in the game's LAN list of modes.
//
// The LAN list shows a playlist only when it holds two or more matches: the game's own list code skips a list of one
// match, which is how it keeps the four "custom match" templates (DEATHMATCH, TEAM_DM, GANGWARS, COOP) for the online
// Private Match screen. Dead Men Walking exists in the offline data only as the COOP template, so LAN never offers
// it. The data also holds two rookie playlists the LAN list never shows (PL_DM_TL in Soft Lock, PL_DM_TF in Free Aim;
// a check of the player's profile hides them). This module turns each of those into Dead Men Walking with its two
// maps, Hoboken Alleys and Tietê River Docks: the game's own text keys (PL_DMW, PL_DESC_55, COOP_DESC, ...), its own
// map pictures and the COOP template's own option values. Only values inside the game's existing records change:
// nothing is allocated, freed or moved, so the game's own clean-up of the records stays right.
#pragma once

namespace kex {

// Call once, with whether the executable is the researched build. On any other build this module stays idle.
void PlaylistInit(bool knownBuild);

// Call a few times a second from the plugin's thread. Works only while the game has not been connected to another
// computer in this run (the playlists are the offline ones then), and once per playlist record.
void PlaylistTick();

}  // namespace kex
