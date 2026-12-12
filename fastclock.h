// Max Payne 3 KEX: the lab's faster game clock (lab words fastclock2 .. fastclock5 and fastclockramp).
//
// The way Cheat Engine's "speedhack" works, inside the game: the game's timers (QueryPerformanceCounter, GetTickCount,
// timeGetTime, as its import table names them) are answered by the logic library, and run that many times faster than
// real time; the plugin's own GetTickCount / GetTickCount64 (bot work, log times, trace, film) run with them, so every
// time the lab reads is the game's. The plugin's own QueryPerformanceCounter stays real: perf.cpp's lines ("the game's
// clock ran N times real time", costs) and the film's cost measure keep counting real time, and so does the plugin's
// "the PC was last used N s ago" (GetLastInputInfo answered to match).
// (2026-12-12, t003/t004: SET_TIME_SCALE 2.0 was taken, but the multiplayer game set it back every other frame and its
// clock ran as before. Lab games only: the words come from the lab's start file.)
#pragma once

namespace kex {

// The game's timers run `times` times faster than real time from now on (1 = real time), without a jump. The first
// call puts the answers into the import tables of the game, the plugin and this library; false when the game's could
// not be answered (the clocks then stay real).
bool FastClockRate(int times);
// Takes the answers out of the tables again (before this library goes; the game's clocks then jump back to real).
void FastClockStop();

}  // namespace kex
