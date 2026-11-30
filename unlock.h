// Max Payne 3 KEX: the "everything unlocked" code (logic library).
//
// Typing PAINKILLERS while the game is in front, in the LAN menus or a LAN match with no other person in it, opens
// every weapon, item and look of the multiplayer arsenal until the game is closed. The launch it is used in leaves
// no trace in the player's profile: before anything is opened the profile is copied (profileguard.h), and the copy
// is put back when the game is started the next time. So rank, cash and unlocks are afterwards exactly what they
// were before the launch, and nothing earned in that launch is kept either.
//
// What is changed in the game: one bit ("locked") in each record of the game's own unlock list, in memory. The bits
// are set again as soon as the session stops being an offline LAN one or a second person is in it, so nothing is
// ever open in a game with other people. Only the position reached in the code word is kept of what is typed.
#pragma once

namespace kex {

// Script thread, every frame while the session is an offline LAN one (menus and match).
void UnlockWork(void* scriptThread, unsigned long nowMs);

// Plugin thread: the session is no offline LAN one any more, or the library is being unloaded. Locks go back.
void UnlockOff();

// True while everything is open. Script thread.
bool UnlockIsOn();

}  // namespace kex
