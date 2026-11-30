#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace kex {

namespace {
HANDLE g_file = INVALID_HANDLE_VALUE;
CRITICAL_SECTION g_lock;
ULONGLONG g_start = 0;
}  // namespace

const char* Utf8(const wchar_t* text, char* out, int outSize) {
    if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, out, outSize, nullptr, nullptr)) out[0] = 0;
    return out;
}

void LogOpen(void* pluginModule) {
    InitializeCriticalSection(&g_lock);
    g_start = GetTickCount64();

    wchar_t path[MAX_PATH];
    DWORD len = GetModuleFileNameW((HMODULE)pluginModule, path, MAX_PATH);
    while (len > 0 && path[len - 1] != L'\\') --len;
    path[len] = 0;

    wchar_t log[MAX_PATH], prev[MAX_PATH];
    swprintf(log, MAX_PATH, L"%lsMP3Kex.log", path);
    swprintf(prev, MAX_PATH, L"%lsMP3Kex.prev.log", path);
    MoveFileExW(log, prev, MOVEFILE_REPLACE_EXISTING);

    g_file = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
}

void Log(const char* fmt, ...) {
    if (g_file == INVALID_HANDLE_VALUE) return;

    char line[2048];
    ULONGLONG ms = GetTickCount64() - g_start;
    int n = snprintf(line, sizeof line, "[%6llu.%03llu] ", ms / 1000, ms % 1000);

    va_list args;
    va_start(args, fmt);
    int m = vsnprintf(line + n, sizeof line - n - 2, fmt, args);
    va_end(args);
    if (m < 0) m = 0;
    n += (m < (int)sizeof line - n - 2) ? m : (int)sizeof line - n - 3;
    line[n++] = '\r';
    line[n++] = '\n';

    EnterCriticalSection(&g_lock);
    DWORD written;
    WriteFile(g_file, line, n, &written, nullptr);
    LeaveCriticalSection(&g_lock);
}

}  // namespace kex
