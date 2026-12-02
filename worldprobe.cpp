#include "worldprobe.h"

#include <windows.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "gamedata.h"
#include "log.h"

namespace kex {

namespace {

// The core of every probe (exe+2F5970, cdecl, one request; returns how many hits it kept). It is checked byte by byte
// before every first use, as all game code the plugin calls.
const uint32_t kProbeCore = 0x2F5970;
const char kProbeCoreBytes[] = "55 8B EC 83 E4 F0 B8 AC 47 00 00 E8";

// The request as the game's ground probe (exe+2F6F90) fills it; the fields it leaves alone are zero here.
struct alignas(16) ProbeRequest {
    void* hits;                // +0x00 where the hits go
    void* leaveOut[32];        // +0x04 things the probe passes through (the ground probe: one empty place)
    int32_t leaveOutCount;     // +0x84
    uint32_t types;            // +0x88 what to test against (the ground probe: 6)
    int32_t mask;              // +0x8C -1
    uint8_t kind;              // +0x90 7
    uint8_t pad0[3];
    int32_t keep;              // +0x94 how many hits are kept (1: the nearest)
    int32_t zero[3];           // +0x98
    uint8_t pad1[0x0C];        // +0xA4
    float from[4];             // +0xB0
    float to[4];               // +0xC0
    uint8_t one;               // +0xD0 1
    uint8_t pad2[0x2F];
};
static_assert(offsetof(ProbeRequest, leaveOutCount) == 0x84, "request layout");
static_assert(offsetof(ProbeRequest, keep) == 0x94, "request layout");
static_assert(offsetof(ProbeRequest, from) == 0xB0, "request layout");
static_assert(offsetof(ProbeRequest, to) == 0xC0, "request layout");
static_assert(offsetof(ProbeRequest, one) == 0xD0, "request layout");

// One hit record (0x80 bytes), set up as the game sets up its own before a probe.
struct alignas(16) HitRecord {
    uint8_t bytes[0x80];
};

// (Static: the core is only asked from the script thread, and a 16-byte aligned place is wanted.)
ProbeRequest g_request;
HitRecord g_hit;

}  // namespace

int LineProbe(const float from[3], const float to[3], uint32_t types, LineHit* hit) {
    typedef int(__cdecl * ProbeCoreFn)(ProbeRequest* request);
    const uint8_t* code = CheckedCode(kProbeCore, kProbeCoreBytes);
    if (!code) return -1;
    memset(&g_request, 0, sizeof g_request);
    memset(&g_hit, 0, sizeof g_hit);
    g_hit.bytes[0x04] = g_hit.bytes[0x05] = 0xFF;  // (+0x04: 0xFFFF, as the game's own records start)
    g_hit.bytes[0x70] = g_hit.bytes[0x71] = 0xFF;
    g_request.hits = &g_hit;
    g_request.leaveOutCount = 1;
    g_request.types = types;
    g_request.mask = -1;
    g_request.kind = 7;
    g_request.keep = 1;
    g_request.one = 1;
    for (int i = 0; i < 3; ++i) g_request.from[i] = from[i], g_request.to[i] = to[i];
    const int kept = ((ProbeCoreFn)code)(&g_request);
    if (kept <= 0) return 0;
    if (hit) {
        memcpy(&hit->what, g_hit.bytes, 4);
        memcpy(hit->raw, g_hit.bytes + 0x10, sizeof hit->raw);
        hit->x = hit->raw[0];
        hit->y = hit->raw[1];
        hit->z = hit->raw[2];
    }
    return 1;
}

namespace {

double MsSince(const LARGE_INTEGER& start) {
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return (double)(now.QuadPart - start.QuadPart) * 1000.0 / (double)frequency.QuadPart;
}

}  // namespace

void LineProbeShow(const float from[3], const float to[3], uint32_t types) {
    LineHit hit;
    LARGE_INTEGER start;
    QueryPerformanceCounter(&start);
    const int found = LineProbe(from, to, types, &hit);
    const double ms = MsSince(start);
    if (found < 0) {
        Log("peek: line: the game's probe is not the researched code; not asked");
        return;
    }
    if (!found) {
        Log("peek: line (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f), types %u: clear (%.4f ms)", from[0], from[1], from[2], to[0], to[1], to[2], types, ms);
        return;
    }
    const float dx = hit.x - from[0], dy = hit.y - from[1], dz = hit.z - from[2];
    Log("peek: line (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f), types %u: hit at (%.2f, %.2f, %.2f), %.2f m on (%.4f ms); thing %08X", from[0], from[1],
        from[2], to[0], to[1], to[2], types, hit.x, hit.y, hit.z, std::sqrt(dx * dx + dy * dy + dz * dz), ms, hit.what);
    char raw[16 * 12 + 1] = "";
    size_t used = 0;
    for (float f : hit.raw) used += (size_t)snprintf(raw + used, sizeof raw - used, " %.3f", f);
    Log("peek: line: the hit record from +0x10:%s", raw);
}

void WallRing(float x, float y, float z, int count, float length, uint32_t types) {
    if (count < 1) count = 1;
    if (count > 64) count = 64;
    char list[64 * 8 + 1] = "";
    size_t used = 0;
    int hits = 0;
    LARGE_INTEGER start;
    QueryPerformanceCounter(&start);
    for (int i = 0; i < count; ++i) {
        // Heading as the game counts it: 0 is +y, 90 is -x.
        const float heading = 360.0f * (float)i / (float)count, radians = heading * 0.017453293f;
        const float from[3] = {x, y, z}, to[3] = {x - std::sin(radians) * length, y + std::cos(radians) * length, z};
        LineHit hit;
        const int found = LineProbe(from, to, types, &hit);
        if (found < 0) {
            Log("peek: walls: the game's probe is not the researched code; not asked");
            return;
        }
        float distance = length;
        if (found) {
            ++hits;
            distance = std::sqrt((hit.x - x) * (hit.x - x) + (hit.y - y) * (hit.y - y));
        }
        if (used < sizeof list - 8) used += (size_t)snprintf(list + used, sizeof list - used, found ? " %.1f" : " -", distance);
    }
    const double ms = MsSince(start);
    Log("peek: walls around (%.1f, %.1f, %.1f), %d lines of %.1f m, types %u: %d hit, %.4f ms a line; from heading 0 on:%s", x, y, z, count, length, types, hits,
        ms / count, list);
}

}  // namespace kex
