#include "logichost.h"

#include <windows.h>

#include <atomic>
#include <cwchar>

#include "gamecode.h"
#include "hostapi.h"
#include "lab.h"
#include "log.h"
#include "natives.h"
#include "offline.h"
#include "scripttick.h"

namespace kex {

namespace {

const DWORD kCheckEveryMs = 1000;
// A file still being written must not be loaded: its last change has to be this old.
const ULONGLONG kSettledFor100ns = 15000000ull;  // 1.5 s

HMODULE g_library = nullptr;
std::atomic<LogicWorkFn> g_work{nullptr};
std::atomic<int> g_inside{0};
LogicHandlersFn g_handlers = nullptr;
LogicStopFn g_stop = nullptr;
ULONGLONG g_loadedTime = 0;  // the file time of the build that is loaded, or that failed to load
wchar_t g_copy[MAX_PATH] = {};
int g_generation = 0;

void LogLine(const char* text) { Log("%s", text); }

const HostApi g_api = {sizeof(HostApi), LogLine,          LabOption,    NativeHandler,    NativeSetHandler,
                       IsReadableMemory, IsWritableMemory, IsGameMemory, ScriptTickQuietMs, FindInGameCode, IsOpenGameCode,
                       OfflineHeld, MemoryQueryCounts};

ULONGLONG FileTime(const wchar_t* path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data)) return 0;
    return ((ULONGLONG)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
}

ULONGLONG NowFileTime() {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return ((ULONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime;
}

void Unload() {
    if (!g_library) return;
    g_work.store(nullptr);
    for (int i = 0; i < 200 && g_inside.load() > 0; ++i) Sleep(10);
    if (g_handlers) g_handlers(0);
    Sleep(150);  // a command handler of the library that the game was just running is out of it before the library tidies up
    if (g_stop) g_stop();
    Sleep(300);  // a command handler of the library that the game was just running has returned by now
    FreeLibrary(g_library);
    g_library = nullptr;
    g_handlers = nullptr;
    g_stop = nullptr;
    DeleteFileW(g_copy);
    Log("logic: unloaded");
}

void Load(const wchar_t* path, ULONGLONG time) {
    g_loadedTime = time;  // also on failure, so a broken file is tried once
    LabReload();
    // The library runs from a copy, so the file itself can be replaced while it is loaded.
    wchar_t name[40];
    swprintf(name, 40, L"MP3KexLogic.run%d.dll", ++g_generation);
    LabPath(name, g_copy);
    if (!CopyFileW(path, g_copy, FALSE)) {
        Log("logic: could not copy the library (error %lu)", GetLastError());
        return;
    }
    HMODULE library = LoadLibraryW(g_copy);
    if (!library) {
        Log("logic: could not load the library (error %lu)", GetLastError());
        return;
    }
    auto start = (LogicStartFn)(void*)GetProcAddress(library, "KexLogicStart");
    auto work = (LogicWorkFn)(void*)GetProcAddress(library, "KexLogicWork");
    auto handlers = (LogicHandlersFn)(void*)GetProcAddress(library, "KexLogicHandlers");
    auto stop = (LogicStopFn)(void*)GetProcAddress(library, "KexLogicStop");
    if (!start || !work || !handlers || !stop || start(&g_api) != 1) {
        Log("logic: the library does not fit this plugin; not used");
        FreeLibrary(library);
        return;
    }
    g_library = library;
    g_handlers = handlers;
    g_stop = stop;
    g_work.store(work);
    Log("logic: loaded (load %d)", g_generation);
}

}  // namespace

void LogicHostTick(bool handlersWanted) {
    static DWORD lastCheck = 0;
    DWORD now = GetTickCount();
    if (now - lastCheck >= kCheckEveryMs) {
        lastCheck = now;
        wchar_t path[MAX_PATH];
        LabPath(L"MP3KexLogic.dll", path);
        ULONGLONG time = FileTime(path);
        if (time && time != g_loadedTime && NowFileTime() - time >= kSettledFor100ns) {
            Unload();
            Load(path, time);
        }
    }
    if (g_handlers) g_handlers(handlersWanted ? 1 : 0);
}

void LogicWork(void* scriptThread, unsigned long nowMs) {
    ++g_inside;
    LogicWorkFn work = g_work.load();
    if (work) work(scriptThread, nowMs);
    --g_inside;
}

}  // namespace kex
