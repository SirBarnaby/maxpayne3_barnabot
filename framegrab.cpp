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

namespace {

// The frame copied where the processor can read it, and mapped: the caller reads `map` and then calls Done.
struct MappedFrame {
    ID3D11Texture2D *back = nullptr, *flat = nullptr, *copy = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    D3D11_TEXTURE2D_DESC desc{};
    D3D11_MAPPED_SUBRESOURCE map{};
    bool mapped = false;
    const char* why = nullptr;  // (why it could not be read, when it could not)
    explicit MappedFrame(IDXGISwapChain* chain) {
        if (FAILED(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) || !back) {
            why = "the frame is not a Direct3D 11 one";
            return;
        }
        back->GetDevice(&device);
        if (!device) return;
        device->GetImmediateContext(&context);
        back->GetDesc(&desc);
        ID3D11Texture2D* source = back;
        if (desc.SampleDesc.Count > 1) {
            D3D11_TEXTURE2D_DESC one = desc;
            one.SampleDesc = {1, 0};
            one.Usage = D3D11_USAGE_DEFAULT;
            one.BindFlags = D3D11_BIND_RENDER_TARGET;
            one.CPUAccessFlags = 0, one.MiscFlags = 0;
            if (FAILED(device->CreateTexture2D(&one, nullptr, &flat))) return;
            context->ResolveSubresource(flat, 0, back, 0, desc.Format);
            source = flat;
        }
        D3D11_TEXTURE2D_DESC staging = desc;
        staging.SampleDesc = {1, 0};
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0, staging.MiscFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateTexture2D(&staging, nullptr, &copy))) {
            why = "no copy of the frame could be made";
            return;
        }
        context->CopyResource(copy, source);
        mapped = SUCCEEDED(context->Map(copy, 0, D3D11_MAP_READ, 0, &map));
    }
    ~MappedFrame() {
        if (mapped) context->Unmap(copy, 0);
        Release(copy), Release(flat), Release(context), Release(device), Release(back);
    }
    MappedFrame(const MappedFrame&) = delete;
    MappedFrame& operator=(const MappedFrame&) = delete;
};

}  // namespace

bool GrabHalfFrame(IDXGISwapChain* chain, std::vector<uint8_t>& out, UINT& width, UINT& height) {
    MappedFrame frame(chain);
    if (!frame.mapped) return false;
    width = frame.desc.Width / 2, height = frame.desc.Height / 2;
    out.resize(size_t(width) * height * 3);
    const auto* pixels = static_cast<const uint8_t*>(frame.map.pData);
    for (UINT y = 0; y < height; ++y) {
        const uint8_t* top = pixels + size_t(frame.map.RowPitch) * (2 * y);
        const uint8_t* bottom = top + frame.map.RowPitch;
        uint8_t* row = &out[size_t(width) * 3 * y];
        for (UINT x = 0; x < width; ++x) {
            // (The mean of the 2x2 pixels the half-size pixel stands for.)
            uint8_t a[3], b[3], c[3], d[3];
            ToBgr(frame.desc.Format, top + 8 * x, a), ToBgr(frame.desc.Format, top + 8 * x + 4, b);
            ToBgr(frame.desc.Format, bottom + 8 * x, c), ToBgr(frame.desc.Format, bottom + 8 * x + 4, d);
            for (int k = 0; k < 3; ++k) row[3 * x + k] = uint8_t((a[k] + b[k] + c[k] + d[k] + 2) / 4);
        }
    }
    return true;
}

void SaveFrame(IDXGISwapChain* chain, const char* folder, const char* name) {
    MappedFrame frame(chain);
    if (!frame.mapped) {
        if (frame.why) Log("picture '%s': %s (format %d)", name, frame.why, int(frame.desc.Format));
        return;
    }
    char path[MAX_PATH + 80];
    snprintf(path, sizeof path, "%sshots", folder);
    CreateDirectoryA(path, nullptr);
    snprintf(path, sizeof path, "%sshots\\%s.bmp", folder, name);
    const bool ok = WriteBmp(path, frame.desc.Format, static_cast<const uint8_t*>(frame.map.pData), frame.map.RowPitch, frame.desc.Width, frame.desc.Height);
    Log("picture '%s': %ux%u, format %d, %s", name, frame.desc.Width, frame.desc.Height, int(frame.desc.Format), ok ? "saved" : "NOT saved");
}


}  // namespace kex
