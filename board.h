// Max Payne 3 KEX: bots on the game's own scoreboard.
//
// The game's scoreboard has 16 rows, one per network player number, and shows a row only while a network player
// with that number is in the session. A bot has no network player, so the game hides its row every frame. This
// file shows a bot's row anyway: right after the scoreboard's own per-frame update it marks a free row as used,
// fills in the bot's kills, deaths and assists from the mode script's player table, lets the scoreboard's own code
// sort and draw the rows, and then writes the bot's name into the row's name field.
//
// No game code is patched. The scoreboard object's method table is copied, the copy's "update" entry points here,
// and the object is switched to the copy (and back when this library is unloaded). The object and the code it needs
// are found from the game's own scoreboard command, and nothing is touched unless that code looks as expected.
#pragma once

namespace kex {

// Script thread, a few times a second while a match with bots runs: finds the scoreboard and hooks its update.
void BoardWork(unsigned long nowMs);

// Before the library is unloaded: gives the scoreboard its own method table back.
void BoardStop();

}  // namespace kex
