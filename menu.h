// Max Payne 3 KEX: the bot rows of the game's own MATCH SETTINGS screen (logic library).
//
// The game's match options hold some that its menus never show (marked as debug only). In the host lobby of a LAN game
// five of them (which five depends on the game mode) are shown, as the rows "BOTS" (None, 1 to 15), "BOT DIFFICULTY" (Easy, Medium, Hard, Random),
// "BOT CHAT" (Off, On), "BOT TEMPER" (Calm, Normal, Hot-headed) and "BOT GRENADES" (Off, On), and the choice made there is kept in MP3Kex.ini
// (settings.h), which is where the bots read it.
//
// What is changed in the game: the "debug only" mark of those options (a byte each, put back when the lobby is
// left), and the rows' own pieces on the screen (their title and their choices), through the pieces' own
// functions. The game's own value of each option stays as it was, so nothing of the game acts on a pick.
//
// The work runs on the game's script thread, in the menus too: every script of the game calls the command WAIT once
// a frame, and while the session is an offline LAN one the handler of that command in the game's command table is
// swapped for one that passes the call on unchanged and then does this work. A data write in the command table.
#pragma once

namespace kex {

// Plugin thread, a few times a second: `on` while the session is an offline LAN one.
void MenuHandlers(bool on);

}  // namespace kex
