#include "exeinfo.h"

#include <windows.h>

#include <bcrypt.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

#include "log.h"

namespace kex {

namespace {

// The Steam build the research was done on (linked 2025-03-27).
const char kKnownSha256[] = "7c66f879f3beebc7a83360654d71e0d978dc3d3a8618f1ada1bd9be2333bdfe9";

bool Sha256File(const wchar_t* path, char hex[65], ULONGLONG* size) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = false;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        static unsigned char block[1 << 16];
        DWORD got = 0;
        ULONGLONG total = 0;
        ok = true;
        while (ReadFile(file, block, sizeof block, &got, nullptr) && got) {
            total += got;
            if (BCryptHashData(hash, block, got, 0) != 0) { ok = false; break; }
        }
        unsigned char digest[32];
        if (ok && BCryptFinishHash(hash, digest, sizeof digest, 0) == 0) {
            for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
            *size = total;
        } else {
            ok = false;
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    return ok;
}

DWORD LinkTimestamp(HMODULE module) {
    auto dos = (const IMAGE_DOS_HEADER*)module;
    auto nt = (const IMAGE_NT_HEADERS*)((const char*)module + dos->e_lfanew);
    return nt->FileHeader.TimeDateStamp;
}

}  // namespace

bool LogExeIdentity() {
    wchar_t path[MAX_PATH];
    char utf8[MAX_PATH * 3];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    Log("exe: %s", Utf8(path, utf8, sizeof utf8));
    Log("exe link time: %lu (unix seconds)", (unsigned long)LinkTimestamp(GetModuleHandleW(nullptr)));

    char hex[65] = "";
    ULONGLONG size = 0;
    if (!Sha256File(path, hex, &size)) {
        Log("exe hash: could not be read");
        return false;
    }
    bool known = strcmp(hex, kKnownSha256) == 0;
    Log("exe size: %llu bytes, sha256: %s", size, hex);
    Log("exe build: %s", known ? "KNOWN (the build this plugin was written against)" : "UNKNOWN (different from the researched build)");
    return known;
}

void LogCommandLine() {
    char utf8[4096];
    Log("command line: %s", Utf8(GetCommandLineW(), utf8, sizeof utf8));
}

void LogModules(const char* when) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32W entry;
    entry.dwSize = sizeof entry;
    int count = 0;
    char utf8[MAX_PATH * 3];
    for (BOOL more = Module32FirstW(snap, &entry); more; more = Module32NextW(snap, &entry)) {
        Log("module (%s): %s", when, Utf8(entry.szExePath, utf8, sizeof utf8));
        ++count;
    }
    Log("modules (%s): %d loaded", when, count);
    CloseHandle(snap);
}

void LogRockstarProcesses() {
    static const wchar_t* const kNames[] = {L"Launcher.exe",        L"LauncherPatcher.exe", L"RockstarService.exe",
                                            L"SocialClubHelper.exe", L"PlayMaxPayne3.exe",   L"steam.exe"};
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof entry;
    char utf8[MAX_PATH * 3];
    for (BOOL more = Process32FirstW(snap, &entry); more; more = Process32NextW(snap, &entry)) {
        for (const wchar_t* name : kNames) {
            if (_wcsicmp(entry.szExeFile, name) == 0) {
                Log("running beside the game: %s (pid %lu, parent %lu)", Utf8(entry.szExeFile, utf8, sizeof utf8),
                    (unsigned long)entry.th32ProcessID, (unsigned long)entry.th32ParentProcessID);
            }
        }
    }
    CloseHandle(snap);
}

}  // namespace kex
