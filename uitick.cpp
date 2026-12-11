#include "uitick.h"

#include <windows.h>

#include <atomic>
#include <thread>

#include "lab.h"
#include "log.h"

namespace kex {

namespace {

const UINT kTimerId = 0x4B455801, kWorkEveryMs = 100;
const UINT kStartMessage = WM_APP + 0x3B1, kStopMessage = WM_APP + 0x3B2;

HWND g_window = nullptr;
WNDPROC g_gameProc = nullptr;
UiWorkFn g_work = nullptr;
bool g_logged = false;

// Lab word keepfocus: the hidden lab game is never told it lost the front. r411c, r418c and r419c ended mid-match a
// moment after "ghost: the game came to the front" (the plugin hands the front straight back): every bot down at once,
// the session gone (7 -> -1) and the game closed, with no crash entry. Only lab games read lab words.
bool g_keepFocus = false;
bool LeavesFront(UINT message, WPARAM wParam) {
    return (message == WM_ACTIVATEAPP && !wParam) || (message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) || message == WM_KILLFOCUS ||
           (message == WM_NCACTIVATE && !wParam);
}

LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g_keepFocus && LeavesFront(message, wParam)) {
        static DWORD lastLog = 0;
        if (GetTickCount() - lastLog > 2000) {
            lastLog = GetTickCount();
            Log("menu thread: the game was told it lost the front (message 0x%04X); it is kept from it (lab word keepfocus)", message);
        }
        return message == WM_NCACTIVATE ? TRUE : 0;
    }
    if (message == kStartMessage) {
        SetTimer(window, kTimerId, kWorkEveryMs, nullptr);
        return 0;
    }
    if (message == kStopMessage) {
        KillTimer(window, kTimerId);
        return 0;
    }
    if (message == WM_TIMER && wParam == kTimerId) {
        if (!g_logged) {
            g_logged = true;
            Log("menu thread: the plugin has its moment on the window's thread (thread %lu)", GetCurrentThreadId());
        }
        if (g_work) g_work(GetTickCount());
        return 0;
    }
    if (!g_gameProc) return DefWindowProcW(window, message, wParam, lParam);  // in the instant before Start has it
    return CallWindowProcW(g_gameProc, window, message, wParam, lParam);
}

BOOL CALLBACK FindGameWindow(HWND window, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId() || GetWindow(window, GW_OWNER)) return TRUE;
    char name[64] = {};
    GetClassNameA(window, name, sizeof name);
    if (_strnicmp(name, "grc", 3) != 0) return TRUE;  // the class of the game's own window
    g_window = window;
    return FALSE;
}

// Lab word nofront: the hidden lab game may not make itself the front window. r437c and r438c (keepfocus on from 4 s,
// every "lost the front" message kept from the game) still ended a second or so after "ghost: the game came to the
// front": the session gone (7 -> -1, and 1 -> -1 in a lobby) and the game closed. The game's own calls that take the
// front are answered here without doing it, and each is logged once in a while, so the log says who asked. The
// entries of the exe's import table are put back when the logic library stops.
struct FrontCall {
    const char* name;
    void* ours;
    void* real = nullptr;
    void** entry = nullptr;
    int asked = 0;
};
BOOL WINAPI NoSetForeground(HWND);
BOOL WINAPI NoBringToTop(HWND);
HWND WINAPI NoSetActive(HWND);
FrontCall g_front[] = {{"SetForegroundWindow", (void*)&NoSetForeground}, {"BringWindowToTop", (void*)&NoBringToTop}, {"SetActiveWindow", (void*)&NoSetActive}};
void Asked(FrontCall& call) {
    if (++call.asked <= 5 || call.asked % 50 == 0) Log("menu thread: the game asked for the front (%s, %d time(s)); not done (lab word nofront)", call.name, call.asked);
}
BOOL WINAPI NoSetForeground(HWND) {
    Asked(g_front[0]);
    return TRUE;
}
BOOL WINAPI NoBringToTop(HWND) {
    Asked(g_front[1]);
    return TRUE;
}
HWND WINAPI NoSetActive(HWND) {
    Asked(g_front[2]);
    return GetActiveWindow();
}
bool WriteEntry(void** entry, void* value) {
    DWORD old = 0;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *entry = value;
    VirtualProtect(entry, sizeof(void*), old, &old);
    return true;
}
void FrontGuardOn() {
    HMODULE user = GetModuleHandleW(L"user32.dll");
    auto* base = (unsigned char*)GetModuleHandleW(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!user || !dir.VirtualAddress) return;
    int changed = 0;
    for (FrontCall& call : g_front) call.real = (void*)GetProcAddress(user, call.name);
    for (auto* imports = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imports->Name; ++imports) {
        if (_stricmp((const char*)(base + imports->Name), "user32.dll") != 0) continue;
        for (auto* entry = (IMAGE_THUNK_DATA*)(base + imports->FirstThunk); entry->u1.Function; ++entry) {
            for (FrontCall& call : g_front) {
                if (!call.entry && call.real && (void*)entry->u1.Function == call.real && WriteEntry((void**)&entry->u1.Function, call.ours)) {
                    call.entry = (void**)&entry->u1.Function;
                    ++changed;
                }
            }
        }
    }
    Log("menu thread: %d of the game's calls that take the front are answered by the plugin (lab word nofront)", changed);
}
void FrontGuardOff() {
    for (FrontCall& call : g_front) {
        if (call.entry && WriteEntry(call.entry, call.real)) call.entry = nullptr;
    }
}

bool g_markedNoActivate = false;  // nofront set WS_EX_NOACTIVATE on the window (taken off in UiTickStop)
std::atomic<bool> g_pending{false};  // started before the game had its window: looked for again (UiTickRetry)
unsigned long g_lookedAt = 0;
// (r436c, r431c: the game came to the front in the menus, before any script work ran to look again, and the run
// never reached a match. A thread of this library looks for the window every 500 ms from the start instead, for at
// most kLookMostMs; UiTickStop ends it before the library goes.)
const unsigned long kLookEveryMs = 500, kLookMostMs = 300000;
std::atomic<bool> g_looking{false}, g_stopLooking{false};
// (Held by pointer, never by a global object: a game that quits by itself, without UiTickStop, runs the library's
// global destructors, and a joinable std::thread's destructor calls std::terminate. r493c-r495c: the game came to the
// front in the menus and quit, and Windows logged an abort (0x40000015) in MP3KexLogic at __verbose_terminate_handler.)
std::thread* g_looker = nullptr;

bool Subclass() {
    if (g_window && (WNDPROC)GetWindowLongPtrW(g_window, GWLP_WNDPROC) == &Proc) return true;  // (never twice: Proc would call itself)
    g_window = nullptr;
    EnumWindows(FindGameWindow, 0);
    if (!g_window) return false;
    g_logged = false;
    g_gameProc = (WNDPROC)SetWindowLongPtrW(g_window, GWLP_WNDPROC, (LONG_PTR)&Proc);
    if (!g_gameProc) {
        Log("menu thread: the game's window did not take the plugin's message function (error %lu)", GetLastError());
        g_window = nullptr;
        return false;
    }
    PostMessageW(g_window, kStartMessage, 0, 0);
    Log("menu thread: window %p now hands its messages to the plugin first%s", (void*)g_window, g_keepFocus ? " (lab word keepfocus)" : "");
    // (Lab word nofront: r441c and r442c, with the game's own SetForegroundWindow answered, still had the game come
    // to the front, at random times: none of its calls asked. Windows itself makes the next window in line the front
    // one when the owner closes or hides theirs, and the hidden game is a window like any other. A window marked "no
    // activate", at the bottom of the line, is never chosen that way. The mark comes off when the library stops.)
    if (LabOption("nofront")) {
        const LONG_PTR ex = GetWindowLongPtrW(g_window, GWL_EXSTYLE);
        g_markedNoActivate = !(ex & WS_EX_NOACTIVATE);
        if (g_markedNoActivate) SetWindowLongPtrW(g_window, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
        SetWindowPos(g_window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Log("menu thread: window %p is marked not to be made the front window, at the bottom of the windows (lab word nofront)", (void*)g_window);
    }
    return true;
}

}  // namespace

void UiTickStart(UiWorkFn work, bool keepFocus) {
    if (LabOption("nofront")) FrontGuardOn();
    g_work = work;
    g_keepFocus = keepFocus;
    g_pending = false;
    if (Subclass()) return;
    // (The logic library starts before the game makes its window: r422c and r423c never had keepfocus.)
    g_pending = true;
    if (keepFocus && !g_looking.exchange(true)) {
        g_stopLooking = false;
        g_looker = new std::thread([] {
            for (unsigned long waited = 0; waited < kLookMostMs && !g_stopLooking; waited += kLookEveryMs) {
                Sleep(kLookEveryMs);
                if (g_stopLooking) break;
                if (Subclass()) {
                    g_pending = false;
                    break;
                }
            }
        });
        Log("menu thread: the game's window was not found yet; a thread looks for it every %lu ms", kLookEveryMs);
        return;
    }
    Log("menu thread: the game's window was not found yet; it is looked for again every 2 s");
}

void UiTickRetry(unsigned long nowMs) {
    if (!g_pending || g_looking || nowMs - g_lookedAt < 2000) return;
    g_lookedAt = nowMs;
    if (Subclass()) g_pending = false;
}

void UiTickStop() {
    FrontGuardOff();
    if (g_looking) {
        g_stopLooking = true;
        if (g_looker && g_looker->joinable()) g_looker->join();
        delete g_looker;
        g_looker = nullptr;
        g_looking = false;
    }
    if (!g_window) return;
    if (g_markedNoActivate) {
        SetWindowLongPtrW(g_window, GWL_EXSTYLE, GetWindowLongPtrW(g_window, GWL_EXSTYLE) & ~(LONG_PTR)WS_EX_NOACTIVATE);
        g_markedNoActivate = false;
    }
    DWORD_PTR answer = 0;
    SendMessageTimeoutW(g_window, kStopMessage, 0, 0, SMTO_ABORTIFHUNG, 500, &answer);
    if ((WNDPROC)GetWindowLongPtrW(g_window, GWLP_WNDPROC) == &Proc) {
        SetWindowLongPtrW(g_window, GWLP_WNDPROC, (LONG_PTR)g_gameProc);
        Sleep(60);  // a message on its way through this library gets time to leave it
        Log("menu thread: the window has its own message function back");
    }
    g_window = nullptr;
}

}  // namespace kex
