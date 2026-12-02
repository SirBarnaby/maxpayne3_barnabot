#include "tracefile.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

#include "paths.h"

namespace kex {

bool LabFile::Open(const char* kind, int level, char* name, char* stamp, size_t size) {
    Close();
    wchar_t folder[MAX_PATH], path[MAX_PATH];
    LogicFolder(L"traces", folder);
    SYSTEMTIME time;
    GetLocalTime(&time);
    snprintf(name, size, "%s-%04u%02u%02u-%02u%02u%02u-L%d.txt", kind, time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, level);
    snprintf(stamp, size, "%04u-%02u-%02u %02u:%02u:%02u", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    size_t at = wcslen(folder);
    if (at + strlen(name) >= MAX_PATH) return false;
    wcscpy(path, folder);
    for (const char* c = name; *c; ++c) path[at++] = (wchar_t)(unsigned char)*c;  // the name is plain ASCII
    path[at] = 0;
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    handle_ = file;
    return true;
}

void LabFile::Write(const char* data, size_t length) {
    if (!handle_ || !length) return;
    DWORD wrote = 0;
    WriteFile((HANDLE)handle_, data, (DWORD)length, &wrote, nullptr);
}

void LabFile::Close() {
    if (!handle_) return;
    CloseHandle((HANDLE)handle_);
    handle_ = nullptr;
}

}  // namespace kex
