// Max Payne 3 KEX: background test runs, so a hands-off test does not take the owner's screen, keys or mouse.
//
// Only when the lab asked for it (the word "background" in MP3Kex.quiet, see lab.h). Then, for that run:
//   - the game's window is kept far off the screen and, if it ever comes to the front, the window that was in front
//     before gets the front back;
//   - the game's keyboard and mouse devices (DirectInput) are answered by the plugin: the real keyboard and mouse do
//     not reach the game, and the keys the lab asks for (a file "MP3Kex.key": key number, milliseconds) do. This is
//     done by replacing three entries in DirectInput's own table of device functions inside this process;
//   - the game's calls to "keep the mouse pointer inside my window" (ClipCursor) do nothing, by pointing the game's
//     import entry for it at an empty function;
//   - with the extra word "fakefocus", the game window is told every few seconds that it is the active one.
// No game code is changed. In a normal run none of this is switched on.
#pragma once

namespace kex {

// Call once at start, before the game creates its input devices.
void GhostInit();

// Call every 25 ms or so from the plugin's own thread.
void GhostTick();

}  // namespace kex
