// Max Payne 3 KEX: bots' lines in the game's own text chat window (logic library).
//
// The game's chat window (lobby and match, opened by the player with the chat key) shows up to twenty lines, each
// with a rank, a name, "[GLOBAL]" or "[TEAM]" and the text. A bot's line is put there the way the window itself moves
// its lines up when a new one arrives: through the window's own "set this line" function with plain texts. Nothing
// is sent anywhere: a bot is no network player, and the window is only what the player sees.
#pragma once

namespace kex {

// Script thread. False when no chat window is there now or the game's code is not as researched (nothing is done).
bool ChatSay(const char* name, const char* message, bool team, int rank);

}  // namespace kex
