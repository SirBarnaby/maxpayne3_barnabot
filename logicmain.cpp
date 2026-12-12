// Max Payne 3 KEX: the logic library (MP3KexLogic.dll). See hostapi.h.
//
// Holds the bot's body (body.h) and the player bridge (bridge.h). The functions those files use from the plugin are
// passed on here to the table the plugin lent.
#include <windows.h>

#include <dxgi.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cwchar>

#include "board.h"
#include "body.h"
#include "bridge.h"
#include "gamecode.h"
#include "hostapi.h"
#include "lab.h"
#include "log.h"
#include "perf.h"
#include "menu.h"
#include "unlock.h"
#include "natives.h"
#include "offline.h"
#include "paths.h"
#include "peek.h"
#include "uitick.h"
#include "scripttick.h"
#include "settings.h"
#include "squad.h"
#include "walkmap.h"
#include "worldwatch.h"

namespace kex {

namespace {
const HostApi* g_host = nullptr;
HINSTANCE g_self = nullptr;
}

void Log(const char* fmt, ...) {
    if (!g_host) return;
    char line[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    g_host->logLine(line);
}

namespace {
int g_labSlot = 0;  // the bot whose work is under way (LabBot), 0 = none
// The lab's split words (lab.h), read from the lab's file once at load: the plugin hands out one word at a time, and
// the logic library needs every "<word>-a" .. "<word>-f" of the run. (Read from the file, they act even past the
// 199 characters an older plugin takes in.)
struct SplitWord {
    char word[48];
    uint8_t letters;  // bit n: "<word>-<'a' + n>" was given
    bool toldOutside;
};
SplitWord g_splits[8];
int g_splitCount = 0;
void AddSplit(const char* word, int letter) {
    for (int i = 0; i < g_splitCount; ++i) {
        if (!strcmp(g_splits[i].word, word)) {
            g_splits[i].letters |= (uint8_t)(1u << letter);
            return;
        }
    }
    if (g_splitCount == (int)(sizeof g_splits / sizeof g_splits[0])) return;
    SplitWord& one = g_splits[g_splitCount++];
    snprintf(one.word, sizeof one.word, "%s", word);
    one.letters = (uint8_t)(1u << letter);
    one.toldOutside = false;
}
// The words of the lab's file the way the plugin reads them (lab.cpp: lower case; letters, digits and '-').
void ReadSplitWords() {
    wchar_t path[MAX_PATH];
    LogicFile(L"MP3Kex.quiet", path);
    FILE* file = _wfopen(path, L"rb");
    if (!file) return;
    char text[2048] = {};
    const size_t got = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    char word[64];
    size_t n = 0;
    for (size_t i = 0; i <= got; ++i) {
        char c = i < got ? text[i] : ' ';
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') {
            if (n < sizeof word - 1) word[n++] = c;
            continue;
        }
        if (n >= 3 && word[n - 2] == '-' && word[n - 1] >= 'a' && word[n - 1] <= 'f') {
            word[n - 2] = 0;
            AddSplit(word, word[n - 1] - 'a');
        }
        n = 0;
    }
    for (int i = 0; i < g_splitCount; ++i) {
        Log("lab: split word %s: letters 0x%02X (a/b split the bots by bit 0 of the slot, c/d by bit 1, e/f by bit 2)", g_splits[i].word, g_splits[i].letters);
    }
}
bool SplitActs(SplitWord& split, int slot) {
    for (int n = 0; n < 6; ++n) {
        if ((split.letters >> n & 1) && LabSplitOn(n, slot)) return true;
    }
    return false;
}
}  // namespace

// (The table lab.h and tools/scorecard.py give for 7 bots: a = slots 1 3 5 7, c = 2 3 6 7, e = 4 5 6 7.)
static_assert(LabSplitOn(0, 1) && LabSplitOn(0, 7) && !LabSplitOn(0, 2) && LabSplitOn(1, 2) && !LabSplitOn(1, 3));
static_assert(LabSplitOn(2, 2) && LabSplitOn(2, 3) && !LabSplitOn(2, 4) && LabSplitOn(3, 4) && LabSplitOn(3, 1));
static_assert(LabSplitOn(4, 4) && LabSplitOn(4, 7) && !LabSplitOn(4, 3) && LabSplitOn(5, 3) && !LabSplitOn(0, 0));

int LabBotSwap(int slot) {
    const int before = g_labSlot;
    g_labSlot = slot;
    return before;
}

void LabLogArms(const char* name, unsigned slot) {
    if (!g_splitCount) return;
    char arms[256] = "";
    int used = 0;
    for (int i = 0; i < g_splitCount && used < (int)sizeof arms - 64; ++i) {
        used += snprintf(arms + used, sizeof arms - used, "%s%s=%s", i ? ";" : "", g_splits[i].word, SplitActs(g_splits[i], (int)slot) ? "on" : "off");
    }
    Log("lab: split arms of %s (slot %u): %s", name, slot, arms);
}

int LabFirstSplitArm(unsigned slot) { return g_splitCount ? (SplitActs(g_splits[0], (int)slot) ? 1 : 0) : -1; }

bool LabOption(const char* word) {
    if (!g_host) return false;
    if (g_host->labOption(word)) return true;
    for (int i = 0; i < g_splitCount; ++i) {
        SplitWord& split = g_splits[i];
        if (strcmp(split.word, word) != 0) continue;
        if (g_labSlot > 0) return SplitActs(split, g_labSlot);
        if (!split.toldOutside) Log("lab: split word %s was asked outside a bot's work: counted as not given there", word);
        split.toldOutside = true;
        return false;
    }
    return false;
}
bool NativesInit() { return g_host != nullptr; }
NativeFn NativeHandler(uint32_t hash) { return g_host ? g_host->nativeHandler(hash) : nullptr; }
bool NativeSetHandler(uint32_t hash, NativeFn handler) { return g_host && g_host->nativeSetHandler(hash, handler); }
bool IsReadableMemory(const void* p, size_t size) { return g_host && g_host->isReadable(p, size); }
bool IsWritableMemory(const void* p, size_t size) { return g_host && g_host->isWritable(p, size); }
bool IsGameMemory(const void* p, size_t size) { return g_host && g_host->isGameMemory(p, size); }
PatternResult FindInGameCode(const char* pattern) { return g_host ? g_host->findInGameCode(pattern) : PatternResult{}; }
bool IsOpenGameCode(const void* p, size_t size) { return g_host && g_host->isOpenGameCode(p, size); }
unsigned long ScriptTickQuietMs() { return g_host ? g_host->scriptQuietMs() : 0xFFFFFFFFul; }
int OfflineHeld() { return g_host ? g_host->offlineHeld() : -1; }
void MemoryQueryCounts(unsigned long* asked, unsigned long* known) {
    if (g_host) g_host->memoryCounts(asked, known);
    else *asked = *known = 0;
}

void LogicFile(const wchar_t* name, wchar_t* out) {
    DWORD length = GetModuleFileNameW(g_self, out, MAX_PATH);
    while (length > 0 && out[length - 1] != L'\\') --length;
    swprintf(out + length, MAX_PATH - length, L"%ls", name);
}

int LogicWatchSlot(unsigned long now) {
    static unsigned long lastLook = 0;
    static int slot = 0;
    if (!LabGame()) return 0;
    if (now - lastLook < 1000) return slot;
    lastLook = now;
    wchar_t path[MAX_PATH];
    LogicFile(L"MP3Kex.watch", path);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return slot;
    char text[16] = {};
    DWORD got = 0;
    ReadFile(file, text, sizeof text - 1, &got, nullptr);
    CloseHandle(file);
    DeleteFileW(path);
    slot = atoi(text);
    Log("lab: watching %s%d", slot > 0 ? "the bot in slot " : "nobody, was asked ", slot);
    return slot;
}

// (lab.h) Looked at once a load of the library: the lab's file lies there all through a game the lab started, and the
// owner's own game never has it (it would also be muted, see quiet.h).
bool LabGame() {
    static const bool lab = [] {
        wchar_t path[MAX_PATH];
        LogicFile(L"MP3Kex.quiet", path);
        return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
    }();
    return lab;
}

void LogicFolder(const wchar_t* name, wchar_t* out) {
    LogicFile(name, out);
    CreateDirectoryW(out, nullptr);
    wcsncat(out, L"\\", MAX_PATH - wcslen(out) - 1);
}

namespace {
// Lab aid: one line for each top-level window of the game, written when the library is loaded.
BOOL CALLBACK OneWindow(HWND w, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    char cls[64] = "", title[64] = "";
    GetClassNameA(w, cls, sizeof cls);
    GetWindowTextA(w, title, sizeof title);
    RECT r{};
    GetWindowRect(w, &r);
    Log("window %p class '%s' title '%s' at %ld,%ld size %ldx%ld visible %d minimized %d enabled %d style %08lX owner %p",
        (void*)w, cls, title, r.left, r.top, r.right - r.left, r.bottom - r.top, IsWindowVisible(w), IsIconic(w),
        IsWindowEnabled(w), (unsigned long)GetWindowLongA(w, GWL_STYLE), (void*)GetWindow(w, GW_OWNER));
    return TRUE;
}
// Lab aid: is the display on? Windows tells a window that asks for display news the present state at once.
const GUID kDisplayState = {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
LRESULT CALLBACK DisplayNews(HWND w, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_POWERBROADCAST && wp == PBT_POWERSETTINGCHANGE) {
        auto* news = reinterpret_cast<POWERBROADCAST_SETTING*>(lp);
        if (news && IsEqualGUID(news->PowerSetting, kDisplayState))
            Log("display: state %lu (0 off, 1 on, 2 dimmed)", static_cast<unsigned long>(*reinterpret_cast<DWORD*>(news->Data)));
        return TRUE;
    }
    return DefWindowProcA(w, message, wp, lp);
}
DWORD WINAPI AskDisplay(LPVOID) {
    WNDCLASSA cls = {};
    cls.lpfnWndProc = DisplayNews;
    cls.hInstance = GetModuleHandleA(nullptr);
    cls.lpszClassName = "KexDisplayAsk";
    RegisterClassA(&cls);
    HWND w = CreateWindowExA(0, cls.lpszClassName, "", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, cls.hInstance, nullptr);
    if (!w) return 0;
    HPOWERNOTIFY ask = RegisterPowerSettingNotification(w, &kDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);
    const DWORD until = GetTickCount() + 1500;
    MSG m;
    while (GetTickCount() < until) {
        while (PeekMessageA(&m, w, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
        Sleep(20);
    }
    if (ask) UnregisterPowerSettingNotification(ask);
    DestroyWindow(w);
    UnregisterClassA(cls.lpszClassName, cls.hInstance);
    return 0;
}

// Lab aid: what the game's swap chain says about itself and the window it draws into.
BOOL CALLBACK OneChild(HWND w, LPARAM) {
    char cls[64] = "";
    GetClassNameA(w, cls, sizeof cls);
    RECT r{};
    GetWindowRect(w, &r);
    Log("  child window %p class '%s' at %ld,%ld size %ldx%ld visible %d", (void*)w, cls, r.left, r.top, r.right - r.left, r.bottom - r.top, IsWindowVisible(w));
    return TRUE;
}
void LogSwapChain() {
    const uintptr_t at = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)) + 0x11CF35AC;
    if (!IsReadableMemory(reinterpret_cast<void*>(at), 4)) return;
    const uintptr_t object = *reinterpret_cast<const uintptr_t*>(at);
    if (object < 0x10000 || !IsReadableMemory(reinterpret_cast<void*>(object), 4)) return;
    HMODULE owner = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, *reinterpret_cast<LPCSTR*>(object), &owner);
    if (!owner || owner != GetModuleHandleA("dxgi.dll")) return;
    auto* chain = reinterpret_cast<IDXGISwapChain*>(object);
    DXGI_SWAP_CHAIN_DESC d = {};
    if (FAILED(chain->GetDesc(&d))) return;
    BOOL full = FALSE;
    IDXGIOutput* output = nullptr;
    const HRESULT fs = chain->GetFullscreenState(&full, &output);
    if (output) output->Release();
    Log("swap chain: window %p, windowed %d, %ux%u, buffers %u, swap effect %d, flags 0x%X, samples %u; full screen state %d (0x%08lX)",
        (void*)d.OutputWindow, d.Windowed, d.BufferDesc.Width, d.BufferDesc.Height, d.BufferCount, (int)d.SwapEffect, d.Flags, d.SampleDesc.Count, full,
        static_cast<unsigned long>(fs));
    HWND w = d.OutputWindow;
    RECT client{}, clip{};
    GetClientRect(w, &client);
    HDC dc = GetDC(w);
    const int kind = GetClipBox(dc, &clip);
    ReleaseDC(w, dc);
    char cls[64] = "";
    GetClassNameA(w, cls, sizeof cls);
    Log("swap chain window: class '%s', visible %d, minimized %d, client %ldx%ld, part in view kind %d (1 = nothing) box %ld,%ld-%ld,%ld, parent %p, ex style %08lX",
        cls, IsWindowVisible(w), IsIconic(w), client.right, client.bottom, kind, clip.left, clip.top, clip.right, clip.bottom, (void*)GetParent(w),
        (unsigned long)GetWindowLongA(w, GWL_EXSTYLE));
    EnumChildWindows(w, OneChild, 0);
    // Which graphics card draws the game, and which screen the system says holds the window.
    IDXGIDevice* device = nullptr;
    if (SUCCEEDED(chain->GetDevice(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&device))) && device) {
        IDXGIAdapter* adapter = nullptr;
        if (SUCCEEDED(device->GetAdapter(&adapter)) && adapter) {
            DXGI_ADAPTER_DESC a = {};
            adapter->GetDesc(&a);
            int outputs = 0;
            IDXGIOutput* o = nullptr;
            while (adapter->EnumOutputs(outputs, &o) == S_OK) {
                DXGI_OUTPUT_DESC od = {};
                o->GetDesc(&od);
                Log("  card output %d: '%ls' attached %d at %ld,%ld-%ld,%ld", outputs, od.DeviceName, od.AttachedToDesktop, od.DesktopCoordinates.left,
                    od.DesktopCoordinates.top, od.DesktopCoordinates.right, od.DesktopCoordinates.bottom);
                o->Release();
                ++outputs;
            }
            Log("swap chain card: '%ls' vendor %04X, outputs %d", a.Description, a.VendorId, outputs);
            adapter->Release();
        }
        device->Release();
    }
    IDXGIOutput* holds = nullptr;
    const HRESULT got = chain->GetContainingOutput(&holds);
    if (SUCCEEDED(got) && holds) {
        DXGI_OUTPUT_DESC od = {};
        holds->GetDesc(&od);
        Log("swap chain screen: '%ls' attached %d", od.DeviceName, od.AttachedToDesktop);
        holds->Release();
    } else {
        Log("swap chain screen: none (0x%08lX)", static_cast<unsigned long>(got));
    }
    MONITORINFOEXA mi = {};
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTONULL), &mi))
        Log("window's monitor: '%s' %ld,%ld-%ld,%ld flags %lu; monitors %d; remote session %d", mi.szDevice, mi.rcMonitor.left, mi.rcMonitor.top,
            mi.rcMonitor.right, mi.rcMonitor.bottom, mi.dwFlags, GetSystemMetrics(SM_CMONITORS), GetSystemMetrics(SM_REMOTESESSION));
    else
        Log("window's monitor: none; monitors %d; remote session %d", GetSystemMetrics(SM_CMONITORS), GetSystemMetrics(SM_REMOTESESSION));
}

void LogWindows() {
    if (!LabOption("framediag")) return;
    LASTINPUTINFO input = {sizeof input, 0};
    if (GetLastInputInfo(&input)) Log("input: last real key or mouse use %lu s ago", (GetTickCount() - input.dwTime) / 1000);
    if (HANDLE t = CreateThread(nullptr, 0, AskDisplay, nullptr, 0, nullptr)) {
        WaitForSingleObject(t, 2500);
        CloseHandle(t);
    }
    EnumWindows(OneWindow, 0);
    LogSwapChain();
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    Log("windows: foreground %p, the desktop that takes keys can be opened: %d", (void*)GetForegroundWindow(), desk != nullptr);
    if (desk) CloseDesktop(desk);
}
}  // namespace

// Lab aid (option "awake"): the game removes a player who presses nothing for a few minutes, and in a hidden lab
// match nobody presses anything. While a match's script runs this asks the plugin for a short step left or right
// every 45 seconds, through the plugin's key request file next to this library.
// Lab aid: how fast the script work runs (it runs once a frame). A hidden game that Windows stops showing falls to
// a few frames a second, and menu keys are then lost; the log says when, and how long ago the PC was last used.
// With option "displayon" the display's own idle count is also started again every time (the standing request of
// KexLogicInit did not keep a hidden game going on 2026-11-29 after 27 minutes without input).
void WatchPace(unsigned long now) {
    static unsigned long since = 0, ticks = 0;
    static bool slow = false;
    ++ticks;
    if (!since) since = now;
    if (now - since < 30000) return;
    const unsigned long rate = ticks * 1000 / (now - since);
    LASTINPUTINFO input{sizeof input, 0};
    const unsigned long idle = GetLastInputInfo(&input) ? (GetTickCount() - input.dwTime) / 1000 : 0;
    if ((rate < 10) != slow) {
        slow = rate < 10;
        Log("logic: the game %s (%lu script round(s) a second; the PC was last used %lu s ago)", slow ? "runs slowly" : "runs at its usual pace again",
            rate, idle);
    }
    if (LabOption("displayon")) SetThreadExecutionState(ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    since = now;
    ticks = 0;
}

bool LogicLabKey(unsigned key, unsigned ms) {
    if (!LabGame()) return false;
    wchar_t path[MAX_PATH];
    LogicFile(L"MP3Kex.key", path);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;  // a key request is already waiting
    char text[24];
    const int length = snprintf(text, sizeof text, "%u %u", key, ms);
    DWORD written = 0;
    WriteFile(file, text, (DWORD)(length > 0 ? length : 0), &written, nullptr);
    CloseHandle(file);
    return true;
}

void KeepAwake(unsigned long now) {
    static unsigned long last = 0;
    static bool left = false;
    if (!LabOption("awake")) return;
    if (!last) last = now;
    if (now - last < 45000) return;
    last = now;
    if (LogicLabKey(left ? 32 : 30, 300)) left = !left;
}

// The lab's switch files: a file of one of these names next to the plugin changes a game the lab started while it lies
// there (see where each is read). At the start the log says whether this game counts them, and in the owner's own
// game which of them lie there all the same, left alone, so that one left behind by the lab shows in the first lines.
const wchar_t* const kLabSwitchFiles[] = {L"MP3Kex.tour",   L"MP3Kex.goto",    L"MP3Kex.trace",       L"MP3Kex.noidle",   L"MP3Kex.clock",
                                          L"MP3Kex.watch",  L"MP3Kex.peek",    L"MP3Kex.unlock",      L"MP3Kex.nocoll",   L"MP3Kex.humanlive",
                                          L"MP3Kex.letdie", L"MP3Kex.botslive", L"MP3Kex.keepweapons", L"MP3Kex.nomark",   L"MP3Kex.noclear",
                                          L"MP3Kex.nodefer", L"MP3Kex.ragcheck", L"MP3Kex.nodeleteped"};

void SayLabGame() {
    if (LabGame()) {
        Log("lab: a game the lab started (MP3Kex.quiet lies next to the plugin): the lab's switch files count in it");
        return;
    }
    char found[512] = "";
    size_t used = 0;
    for (const wchar_t* name : kLabSwitchFiles) {
        wchar_t path[MAX_PATH];
        LogicFile(name, path);
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES || used >= sizeof found) continue;
        const int wrote = snprintf(found + used, sizeof found - used, "%s%ls", used ? ", " : "", name);
        if (wrote > 0) used += (size_t)wrote;
    }
    if (used) Log("lab: the lab did not start this game, so the lab's files next to the plugin are left alone: %s", found);
}

// Lab aid (option "windowtick"): the peek file is also done on the thread of the game's window (uitick.h), for a
// place in the game where no script runs at all.
void WindowThreadWork(unsigned long nowMs) {
    if (ScriptTickQuietMs() >= 1000) PeekWork(nullptr, nowMs);
}

}  // namespace kex

extern "C" {

__declspec(dllexport) int KexLogicStart(const kex::HostApi* api) {
    if (!api || api->size != sizeof(kex::HostApi)) return 0;
    kex::g_host = api;
    kex::Log("logic: build of %s %s", __DATE__, __TIME__);
    kex::SayLabGame();
    if (kex::LabGame()) kex::ReadSplitWords();
    kex::SettingsInit(kex::g_self);
    kex::WorldWatchFaultOn(true);
    if (kex::LabOption("windowtick") || kex::LabOption("keepfocus") || kex::LabOption("nofront")) {
        kex::UiTickStart(kex::LabOption("windowtick") ? kex::WindowThreadWork : nullptr, kex::LabOption("keepfocus"));
    }
    kex::LogWindows();
    // Lab option "displayon": with the display off the game draws nothing but black, so a lab run that needs pictures
    // asks Windows to keep the display on, the way a video player does. The request ends with the game.
    if (kex::LabOption("displayon")) {
        const EXECUTION_STATE before = SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
        // The request keeps a display on, it does not switch one on. After minutes without input the display is
        // likely off already (2026-11-30: a hidden game started 36 minutes after the last input drew so slowly that
        // it stopped with the graphics driver box). The mouse pointer is moved one pixel and back: that wakes it.
        LASTINPUTINFO input{sizeof input, 0};
        const unsigned long idle = GetLastInputInfo(&input) ? (GetTickCount() - input.dwTime) / 1000 : 0;
        if (idle >= 300) {
            mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
            Sleep(50);
            mouse_event(MOUSEEVENTF_MOVE, static_cast<DWORD>(-1), 0, 0, 0);
        }
        kex::Log("display: asked to stay on while the game runs (thread %lu, state before 0x%08lX); the PC was last used %lu s ago%s", GetCurrentThreadId(),
                 static_cast<unsigned long>(before), idle, idle >= 300 ? ", so the pointer was moved a pixel and back to wake the display" : "");
    }
    return 1;
}

__declspec(dllexport) void KexLogicWork(void* scriptThread, unsigned long nowMs) {
    static bool said = false;
    if (!said) {
        said = true;
        kex::Log("logic: the script work runs on thread %lu", GetCurrentThreadId());
    }
    // The single fighter of the earlier lab tests (body.h) only runs when a lab option of those tests asks for it.
    if (kex::LabOption("join") || kex::LabOption("sevid") || kex::LabOption("lonefighter")) kex::BodyWork(scriptThread, nowMs);
    else kex::SquadWork(scriptThread, nowMs);
    kex::BoardWork(nowMs);
    kex::WatchPace(nowMs);
    kex::KeepAwake(nowMs);
    kex::PeekWork(scriptThread, nowMs);
    kex::PerfReport(nowMs);
    kex::UiTickRetry(nowMs);
}

__declspec(dllexport) void KexLogicHandlers(int on) {
    kex::BridgeHandlers(on != 0);
    kex::MenuHandlers(on != 0);
    if (!on) kex::UnlockOff();
}

__declspec(dllexport) void KexLogicStop() {
    // (The "displayon" request is left standing: it belongs to the plugin's thread and ends with the game. Taking it
    // back here let Windows switch the display off in the moment between two builds of this library, and the hidden
    // game then stalled at a frame every few seconds.)
    // The game's own handlers first, then a moment: a script command that was on its way through the bridge must be
    // out of it before the bridge forgets its table (a reload once ended the game right here).
    kex::BridgeHandlers(false);
    kex::MenuHandlers(false);
    kex::UnlockOff();
    kex::UiTickStop();
    kex::SquadSummary();
    kex::WalkMapSave();
    kex::BoardStop();
    Sleep(150);
    kex::BridgeMatchOver();
    kex::WorldWatchFaultOn(false);
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        kex::g_self = self;
        DisableThreadLibraryCalls(self);
    }
    return TRUE;
}
