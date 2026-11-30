#include "uitick.h"

#include <windows.h>

#include "log.h"

namespace kex {

namespace {

const UINT kTimerId = 0x4B455801, kWorkEveryMs = 100;
const UINT kStartMessage = WM_APP + 0x3B1, kStopMessage = WM_APP + 0x3B2;

HWND g_window = nullptr;
WNDPROC g_gameProc = nullptr;
UiWorkFn g_work = nullptr;
bool g_logged = false;

LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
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

}  // namespace

void UiTickStart(UiWorkFn work) {
    g_work = work;
    g_window = nullptr;
    EnumWindows(FindGameWindow, 0);
    if (!g_window) {
        Log("menu thread: the game's window was not found; no work between matches");
        return;
    }
    g_logged = false;
    g_gameProc = (WNDPROC)SetWindowLongPtrW(g_window, GWLP_WNDPROC, (LONG_PTR)&Proc);
    if (!g_gameProc) {
        Log("menu thread: the game's window did not take the plugin's message function (error %lu)", GetLastError());
        g_window = nullptr;
        return;
    }
    PostMessageW(g_window, kStartMessage, 0, 0);
    Log("menu thread: window %p now hands its messages to the plugin first", (void*)g_window);
}

void UiTickStop() {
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
