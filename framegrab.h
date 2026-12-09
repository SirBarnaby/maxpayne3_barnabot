// Max Payne 3 KEX: saves the frame a Direct3D 11 swap chain is about to show as <folder>shots\<name>.bmp (lab only).
#pragma once

#include <windows.h>

#include <d3d11.h>

#include <cstdint>
#include <vector>

namespace kex {

void SaveFrame(IDXGISwapChain* chain, const char* folder, const char* name);

// The frame at half its size as blue, green, red bytes, top row first (rows of width * 3 bytes). False when it could
// not be read.
bool GrabHalfFrame(IDXGISwapChain* chain, std::vector<uint8_t>& out, UINT& width, UINT& height);

}  // namespace kex
