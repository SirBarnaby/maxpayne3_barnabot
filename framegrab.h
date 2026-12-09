// Max Payne 3 KEX: saves the frame a Direct3D 11 swap chain is about to show as <folder>shots\<name>.bmp (lab only).
#pragma once

#include <windows.h>

#include <d3d11.h>

#include <cstdint>
#include <vector>

namespace kex {

void SaveFrame(IDXGISwapChain* chain, const char* folder, const char* name);

// A frame as the graphics card holds it: rows of `pitch` bytes, 4 bytes a pixel in `format`.
struct RawFrame {
    std::vector<uint8_t> bytes;
    UINT width = 0, height = 0, pitch = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

// Copies of frames that never make the game wait for the graphics card (footage). Start asks the card to copy the
// frame into a kept texture; Take, on a later frame, reads that copy once the card has made it (false until then).
// Called only from the drawing thread. Its textures are kept for the game's life (never released at exit).
class FrameCopier {
public:
    bool Pending() const { return pending_; }
    bool Start(IDXGISwapChain* chain);
    bool Take(RawFrame& out);

private:
    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    ID3D11Texture2D *flat_ = nullptr, *copy_ = nullptr;
    D3D11_TEXTURE2D_DESC desc_{};
    bool pending_ = false;
};

// A raw frame at half its size as blue, green, red bytes, top row first (rows of width * 3 bytes).
void HalfBgr(const RawFrame& frame, std::vector<uint8_t>& out, UINT& width, UINT& height);

}  // namespace kex
