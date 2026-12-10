#include "uitick.h"

#include <windows.h>

#include <atomic>
#include <thread>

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

std::atomic<bool> g_pending{false};  // started before the game had its window: looked for again (UiTickRetry)
unsigned long g_lookedAt = 0;
// (r436c, r431c: the game came to the front in the menus, before any script work ran to look again, and the run
// never reached a match. A thread of this library looks for the window every 500 ms from the start instead, for at
// most kLookMostMs; UiTickStop ends it before the library goes.)
const unsigned long kLookEveryMs = 500, kLookMostMs = 300000;
std::atomic<bool> g_looking{false}, g_stopLooking{false};
std::thread g_looker;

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
    return true;
}

}  // namespace

void UiTickStart(UiWorkFn work, bool keepFocus) {
    g_work = work;
    g_keepFocus = keepFocus;
    g_pending = false;
    if (Subclass()) return;
    // (The logic library starts before the game makes its window: r422c and r423c never had keepfocus.)
    g_pending = true;
    if (keepFocus && !g_looking.exchange(true)) {
        g_stopLooking = false;
        g_looker = std::thread([] {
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
    if (g_looking) {
        g_stopLooking = true;
        if (g_looker.joinable()) g_looker.join();
        g_looking = false;
    }
    if (!g_window) return;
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
