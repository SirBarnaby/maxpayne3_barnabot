// Max Payne 3 KEX: saves the frame a Direct3D 11 swap chain is about to show as <folder>shots\<name>.bmp (lab only).
#pragma once

#include <windows.h>

#include <d3d11.h>

namespace kex {

void SaveFrame(IDXGISwapChain* chain, const char* folder, const char* name);

}  // namespace kex
