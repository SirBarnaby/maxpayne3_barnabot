#include "gamecode.h"

#include <windows.h>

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
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    return {base, base + Headers(base)->OptionalHeader.SizeOfImage};
}

Range SearchableCode() {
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

// Calls visit(begin, end) for every committed stretch of the range whose protection passes `allowed`.
template <typename Visit>
void ForEachStretch(Range range, bool (*allowed)(DWORD), Visit visit) {
    for (const uint8_t* at = range.begin; at < range.end;) {
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery(at, &info, sizeof info)) return;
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

}  // namespace kex
