#include "lab.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

namespace kex {

namespace {
void* g_module = nullptr;
char g_words[1100] = " ";  // the file's text, lower case, every word between spaces
}  // namespace

void LabPath(const wchar_t* name, wchar_t* out) {
    DWORD len = GetModuleFileNameW((HMODULE)g_module, out, MAX_PATH);
    while (len > 0 && out[len - 1] != L'\\') --len;
    swprintf(out + len, MAX_PATH - len, L"%ls", name);
}

void LabInit(void* pluginModule) {
    g_module = pluginModule;
    LabReload();
}

void LabReload() {
    wchar_t path[MAX_PATH];
    LabPath(L"MP3Kex.quiet", path);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        g_words[0] = ' ';
        g_words[1] = 0;
        return;
    }
    // (Was 200: the runner writes "hands-off run " and the launch line's words, and r430c's and r440c's last word,
    // past 199 characters, was cut off without a word in the log: fastturn and nofront never acted.)
    char text[1024] = {};
    DWORD got = 0;
    ReadFile(file, text, sizeof text - 1, &got, nullptr);
    CloseHandle(file);
    size_t n = 1;
    for (DWORD i = 0; i < got && n < sizeof g_words - 2; ++i) {
        char c = text[i];
        bool letter = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'), letter = true;
        if (letter) g_words[n++] = c;
        else if (g_words[n - 1] != ' ') g_words[n++] = ' ';
    }
    if (g_words[n - 1] != ' ') g_words[n++] = ' ';
    g_words[n] = 0;
}

bool LabOption(const char* word) {
    char spaced[64];
    snprintf(spaced, sizeof spaced, " %s ", word);
    return strstr(g_words, spaced) != nullptr;
}

}  // namespace kex
