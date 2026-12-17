// Linux stand-ins for the few Windows calls of settings.cpp (files, the clock), for tests on the build machine.
#pragma once
#include <strings.h>
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

typedef uint32_t DWORD;
typedef void* HANDLE;
typedef void* HMODULE;
typedef int BOOL;
#define MAX_PATH 260
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define FILE_ATTRIBUTE_NORMAL 0x80
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
struct FILETIME {
    DWORD dwLowDateTime, dwHighDateTime;
};
struct WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
};
enum GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard };

inline DWORD g_fakeTick = 1000;  // the test moves the clock
inline DWORD GetTickCount() { return g_fakeTick; }
inline void FakeNarrow(const wchar_t* in, char* out) { wcstombs(out, in, 400); }
inline HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD, void*, DWORD how, DWORD, HANDLE) {
    char p[400];
    FakeNarrow(path, p);
    // (The open itself says whether the file is there: "wbx" fails on a file that is, "rb" and "r+b" on one that is not.)
    const bool write = access & GENERIC_WRITE;
    const char* mode = how == CREATE_NEW ? "wbx" : how == OPEN_EXISTING ? (write ? "r+b" : "rb") : (write ? "wb" : "rb");
    FILE* f = fopen(p, mode);
    return f ? (HANDLE)f : INVALID_HANDLE_VALUE;
}
inline BOOL WriteFile(HANDLE h, const void* data, DWORD n, DWORD* put, void*) {
    *put = (DWORD)fwrite(data, 1, n, (FILE*)h);
    return 1;
}
inline BOOL ReadFile(HANDLE h, void* data, DWORD n, DWORD* got, void*) {
    *got = (DWORD)fread(data, 1, n, (FILE*)h);
    return 1;
}
inline BOOL CloseHandle(HANDLE h) { return fclose((FILE*)h) == 0; }
inline DWORD GetModuleFileNameW(HMODULE, wchar_t* out, DWORD size) {
    swprintf(out, size, L"MP3KexLogic.dll");  // (no folder: the settings file is made in the test's folder)
    return (DWORD)wcslen(out);
}
inline BOOL GetFileAttributesExW(const wchar_t* path, GET_FILEEX_INFO_LEVELS, void* out) {
    char p[400];
    FakeNarrow(path, p);
    struct stat st;
    if (stat(p, &st) != 0) return 0;
    auto* data = (WIN32_FILE_ATTRIBUTE_DATA*)out;
    const uint64_t t = (uint64_t)st.st_mtim.tv_sec * 10000000ull + (uint64_t)st.st_mtim.tv_nsec / 100;
    data->ftLastWriteTime = {(DWORD)t, (DWORD)(t >> 32)};
    return 1;
}
inline long CompareFileTime(const FILETIME* a, const FILETIME* b) {
    const uint64_t x = ((uint64_t)a->dwHighDateTime << 32) | a->dwLowDateTime, y = ((uint64_t)b->dwHighDateTime << 32) | b->dwLowDateTime;
    return x < y ? -1 : x > y ? 1 : 0;
}
#define _strnicmp strncasecmp
