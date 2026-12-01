#include "gamecode.h"

#include <windows.h>

#include <atomic>
#include <cstring>

namespace kex {

namespace {

// The game protects the start of its code section (about 0xF8000 bytes in the researched build). Nothing the plugin
// looks for lives there, so the search starts after it and never reads it.
const size_t kProtectedCodeBytes = 0x100000;

struct Range {
    const uint8_t* begin = nullptr;
    const uint8_t* end = nullptr;
};

const IMAGE_NT_HEADERS* Headers(const uint8_t* base) {
    return (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
}

Range Image() {
    static const Range image = [] {
        auto base = (const uint8_t*)GetModuleHandleW(nullptr);
        return Range{base, base + Headers(base)->OptionalHeader.SizeOfImage};
    }();
    return image;
}

Range FindSearchableCode();
Range SearchableCode() {
    static const Range code = FindSearchableCode();
    return code;
}

Range FindSearchableCode() {
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    const IMAGE_NT_HEADERS* nt = Headers(base);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (memcmp(section->Name, ".text", 6) != 0) continue;
        if (section->Misc.VirtualSize <= kProtectedCodeBytes) break;
        const uint8_t* begin = base + section->VirtualAddress;
        return {begin + kProtectedCodeBytes, begin + section->Misc.VirtualSize};
    }
    return {};
}

bool CanRead(DWORD protect) { return protect != 0 && !(protect & (PAGE_NOACCESS | PAGE_GUARD)); }
bool CanWrite(DWORD protect) {
    // "Write copy" is what a program's own data pages have until they are first written to.
    const DWORD kWritable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return !(protect & (PAGE_NOACCESS | PAGE_GUARD)) && (protect & kWritable) != 0;
}

// What Windows says about memory regions, kept for the present tick of the system clock (about 16 ms) on each thread.
// The plugin checks every read of the game's memory, thousands of times a second with many bots (every script
// command looked its own table entry up that way); asking Windows each time cost the game frames. Within one tick
// the answer for a region the same thread asked about a moment ago is taken again.
struct KnownRegion {
    const uint8_t* begin;
    const uint8_t* end;
    DWORD state, protect;
};
const int kKnownRegions = 24;
thread_local KnownRegion t_known[kKnownRegions];
thread_local int t_knownCount = 0, t_knownNext = 0;
thread_local DWORD t_knownTick = 0;
std::atomic<unsigned long> g_queries{0}, g_answered{0};

bool Query(const uint8_t* at, MEMORY_BASIC_INFORMATION* info) {
    const DWORD tick = GetTickCount();
    if (tick != t_knownTick) t_knownTick = tick, t_knownCount = 0, t_knownNext = 0;
    for (int i = 0; i < t_knownCount; ++i) {
        const KnownRegion& known = t_known[i];
        if (at >= known.begin && at < known.end) {
            info->BaseAddress = (void*)known.begin;
            info->RegionSize = (SIZE_T)(known.end - known.begin);
            info->State = known.state;
            info->Protect = known.protect;
            g_answered.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    }
    g_queries.fetch_add(1, std::memory_order_relaxed);
    if (!VirtualQuery(at, info, sizeof *info)) return false;
    KnownRegion& slot = t_known[t_knownCount < kKnownRegions ? t_knownCount++ : t_knownNext++ % kKnownRegions];
    slot = {(const uint8_t*)info->BaseAddress, (const uint8_t*)info->BaseAddress + info->RegionSize, info->State, info->Protect};
    return true;
}

// Calls visit(begin, end) for every committed stretch of the range whose protection passes `allowed`.
template <typename Visit>
void ForEachStretch(Range range, bool (*allowed)(DWORD), Visit visit) {
    for (const uint8_t* at = range.begin; at < range.end;) {
        MEMORY_BASIC_INFORMATION info;
        if (!Query(at, &info)) return;
        const uint8_t* regionEnd = (const uint8_t*)info.BaseAddress + info.RegionSize;
        if (regionEnd > range.end) regionEnd = range.end;
        if (info.State == MEM_COMMIT && allowed(info.Protect)) visit(at, regionEnd);
        at = regionEnd;
    }
}

bool WholeRange(const void* p, size_t size, bool (*allowed)(DWORD)) {
    auto begin = (const uint8_t*)p;
    if (!begin || size == 0 || size > (size_t)-1 - (size_t)begin) return false;
    size_t passed = 0;
    ForEachStretch({begin, begin + size}, allowed, [&](const uint8_t* from, const uint8_t* to) { passed += (size_t)(to - from); });
    return passed == size;
}

}  // namespace

PatternResult FindInGameCode(const char* pattern) {
    PatternResult total;
    ForEachStretch(SearchableCode(), CanRead, [&](const uint8_t* begin, const uint8_t* end) {
        PatternResult part = FindPattern(begin, end, pattern);
        if (!total.first) total.first = part.first;
        total.count += part.count;
    });
    return total;
}

bool IsReadableMemory(const void* p, size_t size) { return WholeRange(p, size, CanRead); }
bool IsWritableMemory(const void* p, size_t size) { return WholeRange(p, size, CanWrite); }

bool IsGameMemory(const void* p, size_t size) {
    Range image = Image();
    auto begin = (const uint8_t*)p;
    if (size == 0 || begin < image.begin || begin >= image.end || size > (size_t)(image.end - begin)) return false;
    return IsReadableMemory(p, size);
}

bool IsOpenGameCode(const void* p, size_t size) {
    const Range code = SearchableCode();
    auto begin = (const uint8_t*)p;
    if (!code.begin || size == 0 || begin < code.begin || begin >= code.end || size > (size_t)(code.end - begin)) return false;
    return IsReadableMemory(p, size);
}

const uint8_t* AddressInCode(const uint8_t* code) {
    uint32_t address = 0;
    memcpy(&address, code, sizeof address);
    return (const uint8_t*)(uintptr_t)address;
}

void MemoryQueryCounts(unsigned long* asked, unsigned long* known) {
    *asked = g_queries.exchange(0);
    *known = g_answered.exchange(0);
}

}  // namespace kex
