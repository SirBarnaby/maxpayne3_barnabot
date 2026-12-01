// Max Payne 3 KEX: your LAN career.
//
// The game gives no experience in a LAN session: its experience function drops every award of a mode script there
// (the session's kind is "offline"), and its save command is empty on PC. The owner's wish (2026-12-01): LAN starts
// from a copy of the online progression and from then on only LAN play adds to it, kept between launches.
//
// The career lives in "MP3Kex.career" next to the plugin. The first LAN match writes it with the experience the game
// shows then (the online one). Each LAN match after that puts the career's experience in the game's place at the
// start, and each award the mode script gives in the match is passed to the game's own experience function as a kind
// of award that LAN does not drop: the game itself then moves the bar, shows the "+50" and the rank-up, and opens what
// the new rank opens, as online. The career file is written after every award. The online save is never written by the
// plugin; the log shows a fingerprint of the profile files at the first LAN match of a run and after each LAN match,
// so a run proves they stayed as they were. With "network = online" the game gets its own number back after each
// LAN match, so a session that may reach Rockstar's servers never holds the LAN one.
// Settings "career = off" leaves the game as it is. Lab word "careerquiet" only changes the number (no award shown).
#pragma once

namespace kex {

// A LAN match has started (the script thread of its mode script). Puts the career in the game's place.
void CareerMatchStart(void* thread);

// The mode script gives the human `amount` experience of kind `kind` (after the bots' scaling). From the experience
// command's handler, on the script thread, after the game's own handler. Nothing happens outside a LAN match.
void CareerAward(int amount, const char* kind);

// Every few seconds in a LAN match: puts the career back if the game loaded its own number again, and keeps what the
// game added by itself.
void CareerTick(void* thread, unsigned long now);

// The match is over: counts it and saves. Safe to call more than once.
void CareerMatchEnd();

}  // namespace kex
