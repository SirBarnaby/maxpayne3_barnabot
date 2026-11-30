#include "framegrab.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "log.h"

namespace kex {

namespace {

template <typename T>
void Release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// One pixel of the frame as blue, green, red.
void ToBgr(DXGI_FORMAT format, const uint8_t* in, uint8_t* out) {
    switch (format) {
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_TYPELESS:
            out[0] = in[0], out[1] = in[1], out[2] = in[2];
            break;
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: {
            uint32_t v;
            memcpy(&v, in, 4);
            out[2] = uint8_t((v & 0x3FF) >> 2), out[1] = uint8_t(((v >> 10) & 0x3FF) >> 2), out[0] = uint8_t(((v >> 20) & 0x3FF) >> 2);
            break;
        }
        default:  // red, green, blue, alpha bytes
            out[0] = in[2], out[1] = in[1], out[2] = in[0];
    }
}

bool WriteBmp(const char* path, DXGI_FORMAT format, const uint8_t* pixels, UINT pitch, UINT width, UINT height) {
    const UINT rowBytes = (width * 3 + 3) & ~3u;
    std::vector<uint8_t> file(54 + size_t(rowBytes) * height, 0);
    const uint32_t size = uint32_t(file.size()), offset = 54, header = 40, bits = 24 << 16 | 1;
    const int32_t w = int32_t(width), h = int32_t(height);
    file[0] = 'B', file[1] = 'M';
    memcpy(&file[2], &size, 4), memcpy(&file[10], &offset, 4), memcpy(&file[14], &header, 4);
    memcpy(&file[18], &w, 4), memcpy(&file[22], &h, 4), memcpy(&file[26], &bits, 4);
    for (UINT y = 0; y < height; ++y) {
        const uint8_t* in = pixels + size_t(pitch) * (height - 1 - y);
        uint8_t* out = &file[54 + size_t(rowBytes) * y];
        for (UINT x = 0; x < width; ++x) ToBgr(format, in + x * 4, out + x * 3);
    }
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const bool ok = fwrite(file.data(), 1, file.size(), f) == file.size();
    fclose(f);
    return ok;
}

}  // namespace

void SaveFrame(IDXGISwapChain* chain, const char* folder, const char* name) {
    ID3D11Texture2D *back = nullptr, *flat = nullptr, *copy = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    do {
        if (FAILED(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) || !back) {
            Log("picture '%s': the frame is not a Direct3D 11 one", name);
            break;
        }
        back->GetDevice(&device);
        if (!device) break;
        device->GetImmediateContext(&context);
        D3D11_TEXTURE2D_DESC desc;
        back->GetDesc(&desc);
        ID3D11Texture2D* source = back;
        if (desc.SampleDesc.Count > 1) {
            D3D11_TEXTURE2D_DESC one = desc;
            one.SampleDesc = {1, 0};
            one.Usage = D3D11_USAGE_DEFAULT;
            one.BindFlags = D3D11_BIND_RENDER_TARGET;
            one.CPUAccessFlags = 0, one.MiscFlags = 0;
            if (FAILED(device->CreateTexture2D(&one, nullptr, &flat))) break;
            context->ResolveSubresource(flat, 0, back, 0, desc.Format);
            source = flat;
        }
        D3D11_TEXTURE2D_DESC staging = desc;
        staging.SampleDesc = {1, 0};
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0, staging.MiscFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateTexture2D(&staging, nullptr, &copy))) {
            Log("picture '%s': no copy of the frame could be made (format %d)", name, int(desc.Format));
            break;
        }
        context->CopyResource(copy, source);
        D3D11_MAPPED_SUBRESOURCE map;
        if (FAILED(context->Map(copy, 0, D3D11_MAP_READ, 0, &map))) break;
        char path[MAX_PATH + 80];
        snprintf(path, sizeof path, "%sshots", folder);
        CreateDirectoryA(path, nullptr);
        snprintf(path, sizeof path, "%sshots\\%s.bmp", folder, name);
        const bool ok = WriteBmp(path, desc.Format, static_cast<const uint8_t*>(map.pData), map.RowPitch, desc.Width, desc.Height);
        context->Unmap(copy, 0);
        Log("picture '%s': %ux%u, format %d, %s", name, desc.Width, desc.Height, int(desc.Format), ok ? "saved" : "NOT saved");
    } while (false);
    Release(copy), Release(flat), Release(context), Release(device), Release(back);
}


}  // namespace kex
