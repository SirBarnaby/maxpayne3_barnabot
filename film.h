// Max Payne 3 KEX: lab footage (lab option "frames"). While plugins\MP3Kex.film exists, the game's frames are saved a
// few times a second, at half size, as JPEG pictures in plugins\shots\film\<name>\f00001.jpg and on. The file holds
// "<name> <every ms>"; the logic writes it while its spectate camera is on (squad.cpp, lab word spectate) and deletes
// it when the camera is off. The frame is copied without waiting for the graphics card (FrameCopier) and the picture
// is made on a side thread.
// Lab only: the loader looks for the file only in a game whose frames the lab looks after (lab option "frames").
#pragma once

#include <windows.h>

#include <dxgi.h>

namespace kex {

// Called by the stand-in for Present with each frame the game draws, before it is shown.
void FilmFrame(IDXGISwapChain* chain, const char* folder);

}  // namespace kex
