#include "fastclock.h"

#include <windows.h>

#include <atomic>

#include "log.h"

namespace kex {

namespace {

using QpcFn = BOOL(WINAPI*)(LARGE_INTEGER*);
using TickFn = DWORD(WINAPI*)();
using Tick64Fn = ULONGLONG(WINAPI*)();
using LastInputFn = BOOL(WINAPI*)(PLASTINPUTINFO);

// Each clock stands on a line: game = game0 + (real - real0) * times. A new rate starts a new line where the old one
// stands, so no clock jumps. Two sets: the live one is read by every thread; a new rate is written into the other,
// which is then made live, so no reader meets a half-written set.
struct Line {
    int64_t realQpc = 0, gameQpc = 0;
    uint64_t realMs = 0, gameMs = 0;
    DWORD realTgt = 0, gameTgt = 0;
    int times = 1;
};
Line g_lines[2];
std::atomic<int> g_live{0};
const Line& Live() { return g_lines[g_live.load(std::memory_order_acquire)]; }

// The timers answered, with the real ones from the system's own export tables (never from a table this file changes).
// The game gets QueryPerformanceCounter answered; the plugin and this library keep theirs real (perf.cpp's lines and
// costs, the film's cost measure), and get GetLastInputInfo answered instead, so "the PC was last used N s ago" stays
// real time (ghost.cpp's infront, logicmain.cpp's displayon).
enum Timer { kQpc, kTick, kTick64, kTgt, kLastInput, kTimers };
struct Answer {
    const char* dll;
    const char* name;
    void* ours;
    bool game, plugin;
    void* real = nullptr;
};
BOOL WINAPI FastQpc(LARGE_INTEGER* out);
DWORD WINAPI FastTick();
ULONGLONG WINAPI FastTick64();
DWORD WINAPI FastTgt();
BOOL WINAPI FastLastInput(PLASTINPUTINFO info);
Answer g_answers[kTimers] = {{"kernel32.dll", "QueryPerformanceCounter", (void*)&FastQpc, true, false},
                             {"kernel32.dll", "GetTickCount", (void*)&FastTick, true, true},
                             {"kernel32.dll", "GetTickCount64", (void*)&FastTick64, true, true},
                             {"winmm.dll", "timeGetTime", (void*)&FastTgt, true, true},
                             {"user32.dll", "GetLastInputInfo", (void*)&FastLastInput, false, true}};
template <typename Fn>
Fn Real(Timer timer) {
    return (Fn)g_answers[timer].real;
}

BOOL WINAPI FastQpc(LARGE_INTEGER* out) {
    const Line& line = Live();  // (the line before the time: a line made after it could start later than that time)
    LARGE_INTEGER real;
    if (!Real<QpcFn>(kQpc)(&real)) return FALSE;
    out->QuadPart = line.gameQpc + (real.QuadPart - line.realQpc) * line.times;
    return TRUE;
}
ULONGLONG WINAPI FastTick64() {
    const Line& line = Live();
    return line.gameMs + (Real<Tick64Fn>(kTick64)() - line.realMs) * line.times;
}
DWORD WINAPI FastTick() { return (DWORD)FastTick64(); }
DWORD WINAPI FastTgt() {
    const Line& line = Live();
    return line.gameTgt + (Real<TickFn>(kTgt)() - line.realTgt) * line.times;
}
BOOL WINAPI FastLastInput(PLASTINPUTINFO info) {
    if (!Real<LastInputFn>(kLastInput)(info)) return FALSE;
    const DWORD idle = (DWORD)Real<Tick64Fn>(kTick64)() - info->dwTime;
    info->dwTime = FastTick() - idle;
    return TRUE;
}

struct Changed {
    void** entry;
    void* real;
};
const int kMostChanged = 32;
Changed g_changed[kMostChanged];
int g_changedCount = 0;

bool WriteEntry(void** entry, void* value) {
    DWORD old = 0;
    if (!VirtualProtect((void*)entry, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *entry = value;
    VirtualProtect((void*)entry, sizeof(void*), old, &old);
    return true;
}

// Answers the module's imports of the timers (found by the address they were bound to).
int AnswerIn(HMODULE module, bool game) {
    if (!module) return 0;
    auto* base = (unsigned char*)module;
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return 0;
    int changed = 0;
    for (auto* imports = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imports->Name; ++imports) {
        for (auto* entry = (IMAGE_THUNK_DATA*)(base + imports->FirstThunk); entry->u1.Function; ++entry) {
            for (const Answer& answer : g_answers) {
                if (!(game ? answer.game : answer.plugin) || (void*)entry->u1.Function != answer.real) continue;
                if (g_changedCount < kMostChanged && WriteEntry((void**)&entry->u1.Function, answer.ours)) {
                    g_changed[g_changedCount++] = {(void**)&entry->u1.Function, answer.real};
                    ++changed;
                }
                break;
            }
        }
    }
    return changed;
}

HMODULE ThisLibrary() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&g_answers, &self);
    return self;
}

int g_state = 0;  // 0 not asked yet, 1 the answers are in, -1 they could not be put in the game's table

bool Install() {
    for (Answer& answer : g_answers) {
        HMODULE dll = GetModuleHandleA(answer.dll);
        answer.real = dll ? (void*)GetProcAddress(dll, answer.name) : nullptr;
        if (!answer.real) {
            Log("lab: fastclock: the system's %s was not found; the clocks stay real", answer.name);
            return false;
        }
    }
    const int game = AnswerIn(GetModuleHandleW(nullptr), true);
    const int plugin = AnswerIn(GetModuleHandleW(L"MP3Kex.asi"), false);
    const int library = AnswerIn(ThisLibrary(), false);
    Log("lab: fastclock: the timers are answered by the plugin at %d place(s) of the game's import table, %d of the plugin's, %d of this "
        "library's",
        game, plugin, library);
    if (!game) FastClockStop();  // never the plugin's clocks alone
    return game > 0;
}

}  // namespace

bool FastClockRate(int times) {
    if (!g_state) g_state = Install() ? 1 : -1;
    if (g_state < 0) return false;
    const Line& was = Live();
    Line next;
    LARGE_INTEGER real;
    Real<QpcFn>(kQpc)(&real);
    next.realQpc = real.QuadPart;
    next.realMs = Real<Tick64Fn>(kTick64)();
    next.realTgt = Real<TickFn>(kTgt)();
    next.gameQpc = was.gameQpc + (next.realQpc - was.realQpc) * was.times;
    next.gameMs = was.gameMs + (next.realMs - was.realMs) * was.times;
    next.gameTgt = was.gameTgt + (next.realTgt - was.realTgt) * was.times;
    next.times = times;
    const int other = 1 - g_live.load(std::memory_order_relaxed);
    g_lines[other] = next;
    g_live.store(other, std::memory_order_release);
    return true;
}

void FastClockStop() {
    for (int i = g_changedCount - 1; i >= 0; --i) WriteEntry(g_changed[i].entry, g_changed[i].real);
    if (g_changedCount) Log("lab: fastclock: %d answer(s) taken out of the import tables; the clocks are real again", g_changedCount);
    g_changedCount = 0;
}

}  // namespace kex
