#include "crashlog.h"

#include <windows.h>

#include <cstdint>

#include "gamecode.h"
#include "log.h"

namespace kex {

namespace {

const LONG kMaxReports = 4;
LONG g_reports = 0;

LONG CALLBACK OnFault(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    DWORD code = record->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (InterlockedIncrement(&g_reports) > kMaxReports) return EXCEPTION_CONTINUE_SEARCH;
    auto base = (uintptr_t)GetModuleHandleW(nullptr);
    auto at = (uintptr_t)record->ExceptionAddress;
    uintptr_t target = code == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2 ? record->ExceptionInformation[1] : 0;
    Log("FAULT %d: code 0x%08lX at exe+0x%lX (address 0x%lX), touching 0x%lX, thread %lu", (int)g_reports, code,
        (unsigned long)(at - base), (unsigned long)at, (unsigned long)target, GetCurrentThreadId());
    HMODULE module = nullptr;
    char path[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &module) && module) {
        GetModuleFileNameA(module, path, sizeof path);
        const char* name = path;
        for (const char* c = path; *c; ++c)
            if (*c == '\\') name = c + 1;
        Log("FAULT is in %s+0x%lX", name, (unsigned long)(at - (uintptr_t)module));
    } else {
        Log("FAULT is in no loaded library");
    }
#if !defined(_WIN64)
    const CONTEXT* c = info->ContextRecord;
    Log("FAULT registers: eax %08lX ebx %08lX ecx %08lX edx %08lX esi %08lX edi %08lX ebp %08lX esp %08lX", c->Eax, c->Ebx, c->Ecx,
        c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    // The first words of what the fault address and the registers point at: an object's first word is its method
    // table, which names its class.
    {
        const struct { const char* name; uintptr_t at; } looks[] = {{"fault", at}, {"eax", c->Eax}, {"ecx", c->Ecx}, {"edi", c->Edi}, {"ebp", c->Ebp}};
        for (const auto& look : looks) {
            uint32_t words[4] = {};
            bool read = look.at >= 0x10000;
            for (int i = 0; read && i < 4; ++i) read = ReadMemory((const uint32_t*)look.at + i, &words[i]);
            if (read) Log("FAULT %s points at: %08X %08X %08X %08X (exe base %08lX)", look.name, (unsigned)words[0], (unsigned)words[1], (unsigned)words[2], (unsigned)words[3], (unsigned long)base);
        }
    }
    // Words on the stack that point into the game's code: the chain of callers, roughly.
    char line[400];
    int used = 0, found = 0;
    auto stack = (const uint32_t*)c->Esp;
    for (int i = 0; i < 1024 && found < 30; ++i) {
        uint32_t word = 0;
        if (!ReadMemory(stack + i, &word)) break;
        if (word < base + 0x1000 || word >= base + 0xDA2000) continue;
        used += wsprintfA(line + used, " +0x%X", (unsigned)(word - base));
        ++found;
    }
    line[used] = 0;
    Log("FAULT callers (exe offsets on the stack):%s", line);
    // The same for this plugin's own libraries, and the first words as they are: together they tell whether the
    // plugin was at work, and a return to a wrong place shows as a code address in a register and a stack one short.
    used = found = 0;
    for (int i = 0; i < 4096 && found < 8; ++i) {
        uint32_t word = 0;
        if (!ReadMemory(stack + i, &word)) break;
        HMODULE in = nullptr;
        if (word < 0x10000 || (word >= base && word < base + 0xDA2000)) continue;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(uintptr_t)word, &in) || !in) continue;
        char file[MAX_PATH] = "";
        GetModuleFileNameA(in, file, sizeof file);
        const char* leaf = file;
        for (const char* at = file; *at; ++at)
            if (*at == '\\') leaf = at + 1;
        if (CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, leaf, 6, "MP3Kex", 6) != CSTR_EQUAL) continue;
        used += wsprintfA(line + used, " %s+0x%X (word %d)", leaf, (unsigned)(word - (uintptr_t)in), i);
        ++found;
    }
    line[used] = 0;
    Log("FAULT plugin code on the stack:%s", found ? line : " none");
    used = 0;
    for (int i = 0; i < 12; ++i) {
        uint32_t word = 0;
        if (!ReadMemory(stack + i, &word)) break;
        used += wsprintfA(line + used, " %08X", (unsigned)word);
    }
    line[used] = 0;
    Log("FAULT first stack words:%s", line);
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void CrashLogInit() {
    AddVectoredExceptionHandler(0, OnFault);
    Log("lab: crash log on");
}

}  // namespace kex
