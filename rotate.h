// Max Payne 3 KEX: lab aid for hidden runs that go on by themselves (lab options "rotate" and "background").
//
// After a match the game waits on its result pages for the player, and a hidden lab game has nobody to press Enter.
// This steps through the pages and votes for one of the three maps on offer, picked at random, so that one match
// follows another, for example while bots learn their walk maps. It asks for keys the way the lab does, through the
// plugin's key request file, and only while the game says it is in a LAN lobby that follows a match.
#pragma once

namespace kex {

// Call a few times a second.
void RotateTick();

}  // namespace kex
