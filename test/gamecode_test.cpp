// Runs as a Windows program (under Wine on the build machine): the memory reading in gamecode.cpp against this very
// executable, whose code section is padded to be larger than the part the search must stay out of.
#include <windows.h>

#include <cstdio>
#include <cstdlib>

#include "../gamecode.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

// Laid out in the code section in this order: a marker inside the first megabyte, padding, a marker after it.
#define IN_CODE(name) __attribute__((section(".text$kex" name), used))
IN_CODE("1") static const unsigned char g_early[] = {0xDE, 0xC0, 0x4B, 0x45, 0x58, 0x01, 0xAD, 0xDE};
IN_CODE("2") static const unsigned char g_padding[0x140000] = {0x90};
IN_CODE("3") static const unsigned char g_late[] = {0xDE, 0xC0, 0x4B, 0x45, 0x58, 0x02, 0xAD, 0xDE};
IN_CODE("4") static const unsigned char g_twice[] = {0xDE, 0xC0, 0x4B, 0x45, 0x58, 0x03, 0xAD, 0xDE,
                                                      0xDE, 0xC0, 0x4B, 0x45, 0x58, 0x03, 0xAD, 0xDE};

int main() {
    auto base = (const unsigned char*)GetModuleHandleW(nullptr);
    printf("early marker at image+%#zx, late marker at image+%#zx\n", (size_t)(g_early - base), (size_t)(g_late - base));
    CHECK(g_late - g_early > 0x100000);

    // Found after the protected start, exactly where it is.
    kex::PatternResult r = kex::FindInGameCode("DE C0 4B 45 58 02 AD DE");
    CHECK(r.count == 1 && r.first == g_late);
    // Present in the code, but inside the part the search never reads.
    r = kex::FindInGameCode("DE C0 4B 45 58 01 AD DE");
    CHECK(r.count == 0 && r.first == nullptr);
    r = kex::FindInGameCode("DE C0 4B 45 58 03 AD DE");
    CHECK(r.count == 2 && r.first == g_twice);
    r = kex::FindInGameCode("DE C0 4B 45 58 ? AD DE");
    CHECK(r.count == 3 && r.first == g_late);

    static int inData = 7;
    int onStack = 0;
    void* onHeap = malloc(16);
    CHECK(kex::IsGameMemory(g_late, sizeof g_late));
    CHECK(kex::IsGameMemory(&inData, sizeof inData));
    CHECK(kex::IsGameMemory(base, 2));
    CHECK(!kex::IsGameMemory(nullptr, 1));
    CHECK(!kex::IsGameMemory(&onStack, sizeof onStack));
    CHECK(!kex::IsGameMemory(onHeap, 16));
    CHECK(!kex::IsGameMemory(g_late, 0));
    CHECK(!kex::IsGameMemory(base - 1, 2));
    CHECK(!kex::IsGameMemory(g_late, (size_t)-1));
    CHECK(!kex::IsGameMemory(GetModuleHandleW(L"kernel32.dll"), 2));
    CHECK(kex::IsReadableMemory(onHeap, 16) && kex::IsReadableMemory(&onStack, sizeof onStack));
    CHECK(!kex::IsReadableMemory(nullptr, 4) && !kex::IsReadableMemory((void*)0x10, 4));
    CHECK(!kex::IsReadableMemory(onHeap, 0) && !kex::IsReadableMemory(onHeap, (size_t)-1));
    int copied = 0;
    CHECK(kex::ReadMemory(&inData, &copied) && copied == 7);
    copied = 5;
    CHECK(!kex::ReadMemory((const void*)0x10, &copied) && copied == 5);
    CHECK(kex::IsWritableMemory(&inData, sizeof inData) && kex::IsWritableMemory(onHeap, 16));
    CHECK(!kex::IsWritableMemory(g_late, 1) && !kex::IsWritableMemory(nullptr, 4) && !kex::IsWritableMemory("text", 4));
    CHECK(kex::WriteMemory(&inData, 9) && inData == 9);
    CHECK(!kex::WriteMemory((void*)g_late, (unsigned char)0) && g_late[0] == 0xDE);
    const unsigned char code[] = {0x78, 0x56, 0x34, 0x12, 0xFF, 0xFF, 0xFF, 0xFF};
    CHECK((size_t)kex::AddressInCode(code) == 0x12345678);
    free(onHeap);

    // A page of the image that is made unreadable is not "game memory", and the search steps over it.
    DWORD old = 0;
    auto page = (unsigned char*)(((size_t)g_padding + 0x120000) & ~(size_t)0xFFF);  // inside the searched padding
    if (VirtualProtect(page, 0x1000, PAGE_NOACCESS, &old)) {
        CHECK(!kex::IsGameMemory(page, 1));
        CHECK(!kex::IsGameMemory(page - 8, 16));
        r = kex::FindInGameCode("DE C0 4B 45 58 02 AD DE");
        CHECK(r.count == 1 && r.first == g_late);
        VirtualProtect(page, 0x1000, old, &old);
        CHECK(kex::IsGameMemory(page, 1));
    } else {
        printf("note: could not change a page's protection here\n");
    }

    printf(g_failed ? "%d check(s) FAILED\n" : "all gamecode checks passed\n", g_failed);
    return g_failed ? 1 : 0;
}
