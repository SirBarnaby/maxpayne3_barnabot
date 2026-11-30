#include "ghost.h"

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>

#include <dinput.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>

#include <dwmapi.h>

#include "frameshot.h"
#include "lab.h"
#include "log.h"

namespace kex {

namespace {

bool g_on = false, g_fakeFocus = false;

// ---------------------------------------------------------------------------------------------------------------
// Keys the lab asked for. One key at a time: down for a number of milliseconds, then up.

std::atomic<unsigned char> g_keyDown[256];

struct KeyEvent {
    unsigned char key;
    bool down;
    DWORD time, sequence;
};
CRITICAL_SECTION g_eventLock;
KeyEvent g_events[64];
int g_eventCount = 0;
DWORD g_sequence = 1;

void SetKey(unsigned char key, bool down) {
    g_keyDown[key] = down ? 0x80 : 0;
    EnterCriticalSection(&g_eventLock);
    if (g_eventCount == 64) memmove(g_events, g_events + 1, sizeof(KeyEvent) * --g_eventCount);
    g_events[g_eventCount++] = {key, down, GetTickCount(), g_sequence++};
    LeaveCriticalSection(&g_eventLock);
}

// ---------------------------------------------------------------------------------------------------------------
// DirectInput devices. Every device object of one flavour (text as bytes "A", or as wide characters "W") shares one
// table of functions; three entries of each table are replaced.

enum class Kind { Unknown, Keyboard, Mouse, Other };
const int kGetDeviceState = 9, kGetDeviceData = 10, kSetCooperativeLevel = 13, kGetDeviceInfo = 15;

using GetStateFn = HRESULT(WINAPI*)(void*, DWORD, LPVOID);
using GetDataFn = HRESULT(WINAPI*)(void*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
using SetLevelFn = HRESULT(WINAPI*)(void*, HWND, DWORD);
using GetInfoFn = HRESULT(WINAPI*)(void*, void*);

struct Flavour {
    GetStateFn getState = nullptr;
    GetDataFn getData = nullptr;
    SetLevelFn setLevel = nullptr;
    GetInfoFn getInfo = nullptr;
};
Flavour g_game[2];  // 0: A, 1: W; the functions DirectInput itself had in the table

struct Known {
    std::atomic<void*> device{nullptr};
    std::atomic<Kind> kind{Kind::Unknown};
};
Known g_known[16];

Kind AskKind(void* device, int wide) {
    // The two flavours of the answer differ only in the length of their text fields; the type is at the same place.
    DIDEVICEINSTANCEW info = {};
    info.dwSize = wide ? sizeof(DIDEVICEINSTANCEW) : sizeof(DIDEVICEINSTANCEA);
    if (!g_game[wide].getInfo || FAILED(g_game[wide].getInfo(device, &info))) return Kind::Other;
    BYTE type = (BYTE)(info.dwDevType & 0xFF);
    return type == DI8DEVTYPE_KEYBOARD ? Kind::Keyboard : type == DI8DEVTYPE_MOUSE ? Kind::Mouse : Kind::Other;
}

Kind KindOf(void* device, int wide) {
    for (Known& known : g_known) {
        void* at = known.device.load();
        if (at == device) return known.kind.load();
        if (!at) {
            Kind kind = AskKind(device, wide);
            void* expected = nullptr;
            if (known.device.compare_exchange_strong(expected, device)) {
                known.kind = kind;
                Log("ghost: the game uses a DirectInput %s (%s)", kind == Kind::Keyboard ? "keyboard" : kind == Kind::Mouse ? "mouse" : "device of another kind",
                    wide ? "W" : "A");
            }
            return kind;
        }
    }
    return AskKind(device, wide);
}

// One flavour's functions may call the other flavour's from inside. Only the outermost call is answered here.
thread_local int g_inside = 0;
struct Inside {
    bool outermost = g_inside++ == 0;
    ~Inside() { --g_inside; }
};

template <int Wide>
HRESULT WINAPI GetStateHook(void* device, DWORD size, LPVOID data) {
    Inside inside;
    HRESULT real = g_game[Wide].getState(device, size, data);
    if (!inside.outermost) return real;
    Kind kind = KindOf(device, Wide);
    if (kind == Kind::Other || !data) return real;
    memset(data, 0, size);
    if (kind == Kind::Keyboard) {
        for (DWORD i = 0; i < size && i < 256; ++i) ((unsigned char*)data)[i] = g_keyDown[i].load();
    }
    return DI_OK;
}

template <int Wide>
HRESULT WINAPI GetDataHook(void* device, DWORD objectSize, LPDIDEVICEOBJECTDATA out, LPDWORD count, DWORD flags) {
    Inside inside;
    if (!inside.outermost || !count) return g_game[Wide].getData(device, objectSize, out, count, flags);
    Kind kind = KindOf(device, Wide);
    if (kind == Kind::Other) return g_game[Wide].getData(device, objectSize, out, count, flags);
    // Empty the real device's buffer, so it does not overflow, and throw the real events away.
    DWORD wanted = *count, real = INFINITE;
    g_game[Wide].getData(device, objectSize, nullptr, &real, 0);
    DWORD given = 0;
    if (kind == Kind::Keyboard) {
        EnterCriticalSection(&g_eventLock);
        DWORD have = (DWORD)g_eventCount;
        given = have < wanted ? have : wanted;
        if (out && objectSize >= sizeof(DIDEVICEOBJECTDATA_DX3)) {
            for (DWORD i = 0; i < given; ++i) {
                auto* item = (DIDEVICEOBJECTDATA*)((unsigned char*)out + i * objectSize);
                memset(item, 0, objectSize);
                item->dwOfs = g_events[i].key;
                item->dwData = g_events[i].down ? 0x80 : 0;
                item->dwTimeStamp = g_events[i].time;
                item->dwSequence = g_events[i].sequence;
            }
        }
        if (!(flags & DIGDD_PEEK)) {
            g_eventCount -= (int)given;
            memmove(g_events, g_events + given, sizeof(KeyEvent) * g_eventCount);
        }
        LeaveCriticalSection(&g_eventLock);
    }
    *count = given;
    return DI_OK;
}

template <int Wide>
HRESULT WINAPI SetLevelHook(void* device, HWND window, DWORD flags) {
    Inside inside;
    if (!inside.outermost) return g_game[Wide].setLevel(device, window, flags);
    DWORD ours = DISCL_BACKGROUND | DISCL_NONEXCLUSIVE;
    HRESULT result = g_game[Wide].setLevel(device, window, ours);
    Log("ghost: a DirectInput device asked for cooperative level 0x%X, given 0x%X (background, shared): result 0x%08lX",
        (unsigned)flags, (unsigned)ours, (unsigned long)result);
    return result;
}

bool SetEntry(void** entry, void* value) {
    DWORD old;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *entry = value;
    VirtualProtect(entry, sizeof(void*), old, &old);
    return true;
}

template <int Wide>
bool TakeOverTable(void* anyDevice) {
    void** table = *(void***)anyDevice;
    Flavour& game = g_game[Wide];
    game.getState = (GetStateFn)table[kGetDeviceState];
    game.getData = (GetDataFn)table[kGetDeviceData];
    game.setLevel = (SetLevelFn)table[kSetCooperativeLevel];
    game.getInfo = (GetInfoFn)table[kGetDeviceInfo];
    return SetEntry(&table[kGetDeviceState], (void*)(GetStateFn)GetStateHook<Wide>) &&
           SetEntry(&table[kGetDeviceData], (void*)(GetDataFn)GetDataHook<Wide>) &&
           SetEntry(&table[kSetCooperativeLevel], (void*)(SetLevelFn)SetLevelHook<Wide>);
}

// Makes one keyboard device of each flavour with Windows' own DirectInput, only to learn where the tables are.
bool TakeOverDirectInput() {
    wchar_t path[MAX_PATH];
    UINT len = GetSystemDirectoryW(path, MAX_PATH);
    swprintf(path + len, MAX_PATH - len, L"\\dinput8.dll");
    HMODULE library = LoadLibraryW(path);
    using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    auto create = library ? (CreateFn)(void*)GetProcAddress(library, "DirectInput8Create") : nullptr;
    if (!create) {
        Log("ghost: Windows' DirectInput could not be loaded");
        return false;
    }
    HINSTANCE self = GetModuleHandleW(nullptr);
    bool ok = true;

    IDirectInput8A* inputA = nullptr;
    IDirectInputDevice8A* keyboardA = nullptr;
    if (SUCCEEDED(create(self, DIRECTINPUT_VERSION, IID_IDirectInput8A, (void**)&inputA, nullptr)) &&
        SUCCEEDED(inputA->CreateDevice(GUID_SysKeyboard, &keyboardA, nullptr))) {
        ok = TakeOverTable<0>(keyboardA) && ok;
    } else {
        ok = false;
    }
    IDirectInput8W* inputW = nullptr;
    IDirectInputDevice8W* keyboardW = nullptr;
    if (SUCCEEDED(create(self, DIRECTINPUT_VERSION, IID_IDirectInput8W, (void**)&inputW, nullptr)) &&
        SUCCEEDED(inputW->CreateDevice(GUID_SysKeyboard, &keyboardW, nullptr))) {
        // One table can serve both flavours; it must not be taken over twice.
        if (!keyboardA || *(void***)keyboardW != *(void***)keyboardA) ok = TakeOverTable<1>(keyboardW) && ok;
        else g_game[1] = g_game[0];
    } else {
        ok = false;
    }
    if (keyboardA) keyboardA->Release();
    if (keyboardW) keyboardW->Release();
    if (inputA) inputA->Release();
    if (inputW) inputW->Release();
    return ok;
}

// ---------------------------------------------------------------------------------------------------------------
// The game's import entry for ClipCursor.

BOOL WINAPI NoClipCursor(const RECT*) { return TRUE; }

bool SilenceClipCursor() {
    auto* base = (unsigned char*)GetModuleHandleW(nullptr);
    auto* dos = (IMAGE_DOS_HEADER*)base;
    auto* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    void* real = (void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "ClipCursor");
    for (auto* imports = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imports->Name; ++imports) {
        if (_stricmp((const char*)(base + imports->Name), "USER32.dll") != 0 || !imports->OriginalFirstThunk) continue;
        auto* names = (IMAGE_THUNK_DATA*)(base + imports->OriginalFirstThunk);
        auto* entries = (IMAGE_THUNK_DATA*)(base + imports->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++entries) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto* byName = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)byName->Name, "ClipCursor") != 0) continue;
            if ((void*)entries->u1.Function != real) return false;  // somebody else already changed it: leave it
            return SetEntry((void**)&entries->u1.Function, (void*)NoClipCursor);
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// The game's window.

HWND g_window = nullptr, g_frontBefore = nullptr;
// Lab controls (MP3Kex.ctl): the game may be the front window; the window is shown (1), kept away (0) or follows
// whether somebody is at the PC (-1).
bool g_allowFront = false;
int g_forceShow = -1;
const int kFarLeft = -20000;
const DWORD kSettleMs = 4000, kWaitForFramesMs = 12000;
const DWORD kDwmCloak = 13, kDwmCloaked = 14;
const DWORD kBoxCheckMs = 1000, kAwayMs = 180000;

BOOL CALLBACK FindGameWindow(HWND window, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId() || GetWindow(window, GW_OWNER)) return TRUE;
    char name[64] = {};
    GetClassNameA(window, name, sizeof name);
    RECT rect;
    if (!GetWindowRect(window, &rect)) return TRUE;
    bool gameClass = _strnicmp(name, "grc", 3) == 0;
    if (!gameClass && (rect.right - rect.left < 600 || rect.bottom - rect.top < 300)) return TRUE;
    g_window = window;
    Log("ghost: game window found (class \"%s\", %ldx%ld at %ld,%ld, %s)", name, rect.right - rect.left, rect.bottom - rect.top, rect.left,
        rect.top, IsWindowVisible(window) ? "visible" : "not shown yet");
    return FALSE;
}

// Lab option "infront": a window that is off the screen or covered is drawn black by the game, and pictures of it are
// black too. So while nobody is at the PC (no real key or mouse use for a while) the window sits on the screen above
// the other windows; at the first real key or mouse use it goes off the screen again. Returns true while it is shown.
bool KeepInFront() {
    LASTINPUTINFO input = {sizeof input, 0};
    if (!GetLastInputInfo(&input)) return false;
    const bool away = g_forceShow < 0 ? GetTickCount() - input.dwTime >= kAwayMs : g_forceShow == 1;
    static bool shown = false;
    static RECT home = {};
    RECT rect;
    if (!GetWindowRect(g_window, &rect) || IsIconic(g_window)) return shown;
    if (!shown && rect.left > kFarLeft / 2) home = rect;  // where the game put its window
    if (away && !shown) {
        if (home.right == home.left) return false;
        shown = true;
        SetWindowPos(g_window, HWND_TOPMOST, home.left, home.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        Log("ghost: game window on the screen at %ld,%ld, above other windows (%s)", home.left, home.top, g_forceShow < 0 ? "nobody is at the PC" : "lab control");
    } else if (!away && shown) {
        shown = false;
        SetWindowPos(g_window, HWND_NOTOPMOST, kFarLeft, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        Log("ghost: game window moved off the screen (%s)", g_forceShow < 0 ? "somebody is at the PC" : "lab control");
    }
    return shown;
}

// A message box of the game (an error, for example) is written to the log and, in a background run, moved off the
// screen so it does not land in front of the person using the PC.
BOOL CALLBACK OneBox(HWND window, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(window)) return TRUE;
    char name[16] = {};
    GetClassNameA(window, name, sizeof name);
    if (strcmp(name, "#32770") != 0) return TRUE;
    RECT rect;
    if (!GetWindowRect(window, &rect) || rect.left <= kFarLeft / 2) return TRUE;
    char title[96] = {};
    GetWindowTextA(window, title, sizeof title);
    Log("ghost: THE GAME SHOWED A MESSAGE BOX: '%s' (moved off the screen)", title);
    SetWindowPos(window, nullptr, kFarLeft, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    return TRUE;
}

void WatchForBoxes() {
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < kBoxCheckMs) return;
    last = now;
    EnumWindows(OneBox, 0);
}

void KeepWindowAway() {
    if (!g_window || !IsWindow(g_window)) {
        g_window = nullptr;
        EnumWindows(FindGameWindow, 0);
        if (!g_window) return;
    }
    // The frames (see frameshot.h) are only looked after once the game has had its window for a while.
    static const DWORD foundAt = GetTickCount();
    const DWORD had = GetTickCount() - foundAt;
    if (had >= kSettleMs) FrameShotTick();
    // Lab option "cloak": the window stays where it is but is hidden by the system's window manager, which still
    // keeps its picture (so the lab can photograph it). If that is refused the window goes off the screen as usual.
    static const bool cloak = LabOption("cloak");
    static bool cloaked = false;
    if (cloaked) return;
    if (cloak) {
        BOOL on = TRUE;
        const HRESULT result = DwmSetWindowAttribute(g_window, kDwmCloak, &on, sizeof on);
        DWORD state = 0;
        DwmGetWindowAttribute(g_window, kDwmCloaked, &state, sizeof state);
        cloaked = SUCCEEDED(result) && state != 0;
        static bool told = false;
        if (!told || cloaked) Log("ghost: hiding the game window through the window manager: result 0x%08lX, hidden state %lu", static_cast<unsigned long>(result), state);
        told = true;
        if (cloaked) {
            RECT at;
            GetWindowRect(g_window, &at);
            const POINT middle = {(at.left + at.right) / 2, (at.top + at.bottom) / 2};
            HWND under = WindowFromPoint(middle);
            Log("ghost: a click in the middle of the hidden window would go to %s", under == g_window || IsChild(g_window, under) ? "THE GAME (bad)" : "the window under it (good)");
            return;
        }
    }
    // Only once the frames are looked after (see frameshot.h), or the game would be told it is covered. That waits
    // until the game has had its window for a while: taking the frames over while the game is still setting up its
    // own drawing crashed it.
    static const bool frames = LabOption("frames");
    if (frames && !FrameShotReady() && had < kWaitForFramesMs) return;
    static const bool inFront = LabOption("infront");
    if (inFront && KeepInFront()) return;
    RECT rect;
    if (GetWindowRect(g_window, &rect) && rect.left > kFarLeft / 2) {
        SetWindowPos(g_window, nullptr, kFarLeft, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Log("ghost: game window moved off the screen (it was at %ld,%ld)", rect.left, rect.top);
    }
}

void KeepOutOfFront() {
    HWND front = GetForegroundWindow();
    if (!front || g_allowFront) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(front, &pid);
    if (pid != GetCurrentProcessId()) {
        g_frontBefore = front;
        return;
    }
    HWND back = g_frontBefore && IsWindow(g_frontBefore) ? g_frontBefore : GetShellWindow();
    BOOL ok = back ? SetForegroundWindow(back) : FALSE;
    static DWORD lastLog = 0;
    if (GetTickCount() - lastLog > 2000) {
        lastLog = GetTickCount();
        Log("ghost: the game came to the front; the front was given back to the window before it (%s)", ok ? "done" : "refused");
    }
}

// ---------------------------------------------------------------------------------------------------------------
// The lab's key file: "<DirectInput key number> <milliseconds>".

void ReadKeyRequest(DWORD now) {
    static unsigned char held = 0;
    static DWORD releaseAt = 0;
    if (held) {
        if ((LONG)(now - releaseAt) < 0) return;
        SetKey(held, false);
        held = 0;
        return;  // the next key comes one tick later, so the game sees the gap
    }
    wchar_t path[MAX_PATH];
    LabPath(L"MP3Kex.key", path);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char text[32] = {};
    DWORD got = 0;
    ReadFile(file, text, sizeof text - 1, &got, nullptr);
    CloseHandle(file);
    DeleteFileW(path);
    unsigned key = 0, ms = 0;
    if (sscanf(text, "%u %u", &key, &ms) != 2 || key == 0 || key > 255) {
        Log("ghost: key request not understood: \"%s\"", text);
        return;
    }
    if (ms < 30) ms = 30;
    if (ms > 10000) ms = 10000;
    held = (unsigned char)key;
    releaseAt = now + ms;
    SetKey(held, true);
    Log("ghost: key %u down for %u ms", key, ms);
}

}  // namespace

void GhostInit() {
    if (!LabOption("background")) return;
    InitializeCriticalSection(&g_eventLock);
    g_frontBefore = GetForegroundWindow();
    bool input = TakeOverDirectInput();
    bool clip = SilenceClipCursor();
    // An "active" game locks the mouse pointer into its window: never tell it so unless that lock is switched off.
    g_fakeFocus = LabOption("fakefocus") && clip;
    g_allowFront = LabOption("allowfront");
    if (LabOption("showalways")) g_forceShow = 1;
    g_on = true;
    Log("ghost: background run. Keyboard and mouse of the game %s; mouse pointer lock %s; told it is active: %s",
        input ? "answered by the plugin" : "could NOT be taken over", clip ? "switched off" : "could NOT be switched off",
        g_fakeFocus ? "yes" : "no");
}

// Lab controls while the game runs: one line "<word> <number>" in plugins\MP3Kex.ctl.
//   keep 1|0 (never tell the game it is covered), flush 1|0 (push hidden frames through), pace <ms>, front 1|0 (the game may be the front window),
//   show 1|0|-1 (window on the screen, away, or by whether somebody is at the PC; needs lab option "infront").
void ReadControl() {
    wchar_t path[MAX_PATH];
    LabPath(L"MP3Kex.ctl", path);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char text[48] = {}, word[16] = {};
    DWORD got = 0;
    ReadFile(file, text, sizeof text - 1, &got, nullptr);
    CloseHandle(file);
    DeleteFileW(path);
    int value = 0;
    if (sscanf(text, "%15s %d", word, &value) != 2) {
        Log("ghost: control not understood: \"%s\"", text);
        return;
    }
    if (!strcmp(word, "keep")) FrameShotSetKeep(value != 0);
    else if (!strcmp(word, "flush")) FrameShotSetFlush(value != 0);
    else if (!strcmp(word, "pace")) FrameShotSetPace(value < 0 ? 0 : static_cast<unsigned>(value));
    else if (!strcmp(word, "show")) g_forceShow = value;
    else if (!strcmp(word, "front")) {
        g_allowFront = value != 0;
        if (g_allowFront && g_window) Log("ghost: asked the system to make the game the front window: %s", SetForegroundWindow(g_window) ? "done" : "refused");
    } else {
        Log("ghost: control not understood: \"%s\"", text);
        return;
    }
    Log("ghost: control %s %d", word, value);
}

void GhostTick() {
    if (!g_on) return;
    DWORD now = GetTickCount();
    KeepWindowAway();
    KeepOutOfFront();
    WatchForBoxes();
    ReadControl();
    ReadKeyRequest(now);
    static DWORD lastFocus = 0;
    if (g_fakeFocus && g_window && now - lastFocus >= 3000) {
        lastFocus = now;
        PostMessageW(g_window, WM_ACTIVATEAPP, TRUE, 0);
        PostMessageW(g_window, WM_ACTIVATE, WA_ACTIVE, 0);
        PostMessageW(g_window, WM_SETFOCUS, 0, 0);
    }
}

}  // namespace kex
