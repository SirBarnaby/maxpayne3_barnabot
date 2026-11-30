// Max Payne 3 KEX: the game's frames in a background run (lab option "frames", Direct3D 11).
//
// The plugin stands in for the Present entry of the system's swap chain table.
// Pictures: write a name into plugins\MP3Kex.shot; the next frame is saved as plugins\shots\<name>.bmp and the request
// file is removed.
// The game window is off the screen in such a run, which the system calls "covered"; a game told so shows only black
// frames. So while a picture is wanted the game is told it is not covered, for a few frames.
// More lab options: "keepdrawing" (the game is never told it is covered), "pace" (at most about 25 frames a second),
// "framediag" (a count of the frames in the log every 10 s).
#pragma once

namespace kex {

// Call often, but only once the game has finished setting up its own drawing. Takes the entry over.
void FrameShotTick();
bool FrameShotReady();
// Lab controls while the game runs (see ghost.cpp, MP3Kex.ctl): never tell the game it is covered; frame pause in ms.
void FrameShotSetKeep(bool on);
void FrameShotSetFlush(bool on);  // push each hidden frame through to the graphics card (on by default)
void FrameShotSetPace(unsigned ms);

}  // namespace kex
