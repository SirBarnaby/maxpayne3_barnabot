// Max Payne 3 KEX, stage 3: the first bot body.
//
// A test of one question: can the plugin put one of the game's own AI fighters into a running LAN match, and does it
// stay, take a weapon and fight? While a LAN match's mode script runs it waits until the player has been alive for a few seconds,
// creates one fighter a step in front of the player with the player's own model (so nothing has to be loaded),
// arms it after a few seconds and then tells it to fight the player. Everything is written to the log. At most three
// fighters per match, one at a time. The same call the game's own developer menu uses to place a fighter in a map.
// With the lab option "join" the fighter takes a player slot instead (bridge.h): one bot that dies and respawns as
// a player does.
#pragma once

namespace kex {

// The plugin's work on the script thread (see scripttick.h).
void BodyWork(void* scriptThread, unsigned long nowMs);

}  // namespace kex
