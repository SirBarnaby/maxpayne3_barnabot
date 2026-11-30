// Wine test of profileguard.cpp: a made-up profile folder, a "launch" that changes it, and the put back.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <string>

#include "../profileguard.h"

namespace kex {
void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("\n");
}
}  // namespace kex

static void Put(const std::wstring& path, const char* text) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD put = 0;
    WriteFile(f, text, (DWORD)strlen(text), &put, nullptr);
    CloseHandle(f);
}
static std::string Get(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return "(missing)";
    char text[64] = {};
    DWORD got = 0;
    ReadFile(f, text, 63, &got, nullptr);
    CloseHandle(f);
    return text;
}
static int g_failed = 0;
static void Check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) ++g_failed;
}

int main() {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    wchar_t root[MAX_PATH];
    swprintf(root, MAX_PATH, L"%lskexguard%lu\\", temp, GetTickCount());
    kex::ProfileGuardPlaces places{};
    swprintf(places.profiles, 260, L"%lsProfiles\\", root);
    swprintf(places.backups, 260, L"%lsKEX backups\\", root);
    swprintf(places.mark, 260, L"%lsMP3Kex.unlocklaunch", root);
    const std::wstring p = std::wstring(places.profiles) + L"1A2B3C4D\\";
    CreateDirectoryW(root, nullptr);
    CreateDirectoryW(places.profiles, nullptr);
    CreateDirectoryW(p.c_str(), nullptr);
    Put(p + L"MP3_PROGRESSION", "rank 12");
    Put(p + L"MP3_STATS", "kills 340");

    Check(kex::ProfileGuardPutBack(places) == 0, "no mark: nothing put back");
    Check(!kex::ProfileGuardOwed(places), "no mark at first");
    Check(kex::ProfileGuardCopy(places), "copy");
    Check(kex::ProfileGuardOwed(places), "mark after the copy");
    // The launch with the code: the game saves, and makes a new file.
    Put(p + L"MP3_PROGRESSION", "rank 50 all unlocked");
    Put(p + L"NEWFILE", "new");
    Check(kex::ProfileGuardCopy(places), "second copy call in the same launch");
    Check(kex::ProfileGuardPutBack(places) == 2, "two files put back");
    Check(Get(p + L"MP3_PROGRESSION") == "rank 12", "progression as before");
    Check(Get(p + L"MP3_STATS") == "kills 340", "stats as before");
    Check(Get(p + L"NEWFILE") == "(missing)", "new file moved aside");
    Check(!kex::ProfileGuardOwed(places), "mark gone");
    Check(kex::ProfileGuardPutBack(places) == 0, "second put back does nothing");
    // The backup folder keeps all three states.
    WIN32_FIND_DATAW found;
    HANDLE s = FindFirstFileW((std::wstring(places.backups) + L"*before the unlock launch").c_str(), &found);
    Check(s != INVALID_HANDLE_VALUE, "backup folder is there");
    if (s != INVALID_HANDLE_VALUE) {
        const std::wstring b = std::wstring(places.backups) + found.cFileName + L"\\";
        Check(Get(b + L"profile\\1A2B3C4D\\MP3_PROGRESSION") == "rank 12", "copy kept");
        Check(Get(b + L"profile after the launch\\1A2B3C4D\\MP3_PROGRESSION") == "rank 50 all unlocked", "state after the launch kept");
        Check(Get(b + L"made during the launch\\1A2B3C4D\\NEWFILE") == "new", "new file kept aside");
        FindClose(s);
    }
    printf("%d failed\n", g_failed);
    return g_failed;
}
