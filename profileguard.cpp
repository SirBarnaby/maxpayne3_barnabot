#include "profileguard.h"

#include <windows.h>

#include <shlobj.h>

#include <cstdio>
#include <cwchar>
#include <string>

#include "log.h"

namespace kex {

namespace {

// At the end of the game's process the log must not be touched (its lock may never be given back by then).
bool g_quiet = false;
template <typename... Args>
void Say(const char* text, Args... args) {
    if (!g_quiet) Log(text, args...);
}


const wchar_t kGameFolder[] = L"\\Rockstar Games\\Max Payne 3\\";
const wchar_t kMarkName[] = L"MP3Kex.unlocklaunch";

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Makes the folder and every folder above it that is missing. `folder` ends in a backslash.
bool MakeFolders(const std::wstring& folder) {
    for (size_t i = 3; i < folder.size(); ++i) {
        if (folder[i] != L'\\') continue;
        const std::wstring part = folder.substr(0, i);
        if (!CreateDirectoryW(part.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    }
    return true;
}

// Copies every file under `from` to the same place under `to` (both end in a backslash), with its date. Returns the
// number of files, -1 when one could not be copied.
int CopyTree(const std::wstring& from, const std::wstring& to) {
    if (!MakeFolders(to)) return -1;
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((from + L"*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    int files = 0;
    do {
        const std::wstring name = found.cFileName;
        if (name == L"." || name == L"..") continue;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            const int inside = CopyTree(from + name + L"\\", to + name + L"\\");
            files = inside < 0 ? -1 : files + inside;
        } else if (CopyFileW((from + name).c_str(), (to + name).c_str(), FALSE)) {
            ++files;
        } else {
            files = -1;
        }
    } while (files >= 0 && FindNextFileW(search, &found));
    FindClose(search);
    return files;
}

// Moves every file under `in` that has no file of the same name under `kept` to the same place under `aside`.
void MoveNewFilesAside(const std::wstring& in, const std::wstring& kept, const std::wstring& aside) {
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((in + L"*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = found.cFileName;
        if (name == L"." || name == L"..") continue;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            MoveNewFilesAside(in + name + L"\\", kept + name + L"\\", aside + name + L"\\");
        } else if (!Exists(kept + name) && MakeFolders(aside)) {
            MoveFileExW((in + name).c_str(), (aside + name).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

// The folder of the copy that the mark names, or empty.
std::wstring ReadMark(const ProfileGuardPlaces& places) {
    HANDLE file = CreateFileW(places.mark, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    wchar_t text[MAX_PATH] = {};
    DWORD got = 0;
    ReadFile(file, text, sizeof text - sizeof(wchar_t), &got, nullptr);
    CloseHandle(file);
    return text;
}

// FNV-1a over `size` bytes, continuing from `hash`.
unsigned Mix(unsigned hash, const void* data, size_t size) {
    for (size_t i = 0; i < size; ++i) hash = (hash ^ ((const unsigned char*)data)[i]) * 16777619u;
    return hash;
}

int FingerprintTree(const std::wstring& folder, unsigned* hash) {
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((folder + L"*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    int files = 0;
    do {
        const std::wstring name = found.cFileName;
        if (name == L"." || name == L"..") continue;
        *hash = Mix(*hash, name.c_str(), name.size() * sizeof(wchar_t));
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            const int inside = FingerprintTree(folder + name + L"\\", hash);
            files = inside < 0 ? -1 : files + inside;
            continue;
        }
        HANDLE file = CreateFileW((folder + name).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            files = -1;
            continue;
        }
        unsigned char block[16384];
        DWORD got = 0;
        while (ReadFile(file, block, sizeof block, &got, nullptr) && got) *hash = Mix(*hash, block, got);
        CloseHandle(file);
        ++files;
    } while (files >= 0 && FindNextFileW(search, &found));
    FindClose(search);
    return files;
}

}  // namespace

int ProfileFingerprint(const ProfileGuardPlaces& places, unsigned* fingerprint) {
    *fingerprint = 2166136261u;
    return FingerprintTree(places.profiles, fingerprint);
}

bool ProfileGuardFind(const wchar_t* pluginFolder, ProfileGuardPlaces* places) {
    wchar_t documents[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, documents))) return false;
    if (wcslen(documents) + wcslen(kGameFolder) + 24 >= MAX_PATH || wcslen(pluginFolder) + wcslen(kMarkName) >= MAX_PATH) return false;
    swprintf(places->profiles, MAX_PATH, L"%ls%lsProfiles\\", documents, kGameFolder);
    swprintf(places->backups, MAX_PATH, L"%ls%lsKEX backups\\", documents, kGameFolder);
    swprintf(places->mark, MAX_PATH, L"%ls%ls", pluginFolder, kMarkName);
    return true;
}

bool ProfileGuardOwed(const ProfileGuardPlaces& places) { return Exists(places.mark); }

bool ProfileGuardCopy(const ProfileGuardPlaces& places) {
    if (ProfileGuardOwed(places)) return true;
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t name[64];
    swprintf(name, 64, L"%04d-%02d-%02d %02d.%02d.%02d before the unlock launch\\", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::wstring folder = std::wstring(places.backups) + name;
    const int files = CopyTree(places.profiles, folder + L"profile\\");
    if (files <= 0) {
        Say("profile guard: the profile could not be copied (%d); the code is refused", files);
        return false;
    }
    HANDLE mark = CreateFileW(places.mark, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (mark == INVALID_HANDLE_VALUE) {
        Say("profile guard: the mark could not be written (error %lu); the code is refused", GetLastError());
        return false;
    }
    DWORD put = 0;
    const bool written = WriteFile(mark, folder.c_str(), (DWORD)(folder.size() * sizeof(wchar_t)), &put, nullptr) != 0;
    CloseHandle(mark);
    if (!written) {
        DeleteFileW(places.mark);
        return false;
    }
    Say("profile guard: %d profile file(s) copied to 'KEX backups'; they are put back at the next start of the game", files);
    return true;
}

int ProfileGuardPutBack(const ProfileGuardPlaces& places, bool quiet) {
    g_quiet = quiet;
    const std::wstring folder = ReadMark(places);
    if (folder.empty()) return 0;
    const std::wstring copy = folder + L"profile\\";
    if (!Exists(copy)) {
        Say("profile guard: the mark is there but its profile copy is not; nothing is put back, the mark stays");
        return -1;
    }
    // What the files hold now is kept too, then the copy goes back over them. Files the launch made new are moved aside.
    if (CopyTree(places.profiles, folder + L"profile after the launch\\") < 0) {
        Say("profile guard: the present profile could not be kept; nothing is put back, the mark stays");
        return -1;
    }
    const int files = CopyTree(copy, places.profiles);
    if (files < 0) {
        Say("profile guard: the profile copy could not be put back completely; the mark stays for another try");
        return -1;
    }
    MoveNewFilesAside(places.profiles, copy, folder + L"made during the launch\\");
    DeleteFileW(places.mark);
    Say("profile guard: the last launch used the unlock code; %d profile file(s) are back as they were before it", files);
    return files;
}

}  // namespace kex
