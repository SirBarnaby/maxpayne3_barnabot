#include "offline.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <windows.h>

#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>

#include "gamecode.h"
#include "lab.h"
#include "log.h"
#include "netpolicy.h"
#include "pattern.h"

namespace kex {

namespace {

// ---- The choice in MP3Kex.ini -------------------------------------------------------------------------------------

// "network = online" turns both layers off; anything else (or no line, or no file) keeps the game offline.
bool OnlineChosen(void* pluginModule) {
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW((HMODULE)pluginModule, path, MAX_PATH);
    while (length && path[length - 1] != L'\\') --length;
    if (!length || length + 12 >= MAX_PATH) return false;
    wcscpy(path + length, L"MP3Kex.ini");
    FILE* file = _wfopen(path, L"rb");
    if (!file) return false;
    char line[256];
    bool online = false;
    while (fgets(line, sizeof line, file)) {
        const char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (_strnicmp(p, "network", 7) != 0) continue;
        p += 7;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p != '=') continue;
        ++p;
        while (*p == ' ' || *p == '\t') ++p;
        online = _strnicmp(p, "online", 6) == 0;
    }
    fclose(file);
    return online;
}

// ---- Import entries -------------------------------------------------------------------------------------------------

bool SetEntry(void** entry, void* value) {
    DWORD old;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *entry = value;
    VirtualProtect(entry, sizeof(void*), old, &old);
    return true;
}

// Points every import entry of `module` that holds `real` (taken from `dll`) at `ours`. Entries are matched by what
// they hold, so imports by number are found as well as imports by name. Returns how many were changed.
int Redirect(HMODULE image, const char* dll, void* real, void* ours) {
    if (!image || !real) return 0;
    auto* base = (unsigned char*)image;
    auto* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    auto* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return 0;
    int changed = 0;
    for (auto* imports = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imports->Name; ++imports) {
        if (_stricmp((const char*)(base + imports->Name), dll) != 0) continue;
        for (auto* entry = (IMAGE_THUNK_DATA*)(base + imports->FirstThunk); entry->u1.Function; ++entry) {
            if ((void*)entry->u1.Function == real && SetEntry((void**)&entry->u1.Function, ours)) ++changed;
        }
    }
    return changed;
}

// ---- Layer 1: the game's own offline switch -----------------------------------------------------------------------

// The game keeps each command-line switch as a small record made before its main code runs: {name, value, ...}.
// The value is the switch's text when it was given, else null; Social Club's start only asks "is it there".
struct Switch {
    const char* name;
    const char* value;
};
const char kSwitchName[] = "scOfflineOnly";
const char kSwitchOn[] = "1";
Switch* g_switch = nullptr;
const char* g_switchName = nullptr;  // the game's own copy of the name (the record points at it once it is made)
std::atomic<bool> g_switchSet{false};
bool g_offline = false;

// Finds the record: the code that makes it is "push 0 / push <name> / push 0 / mov ecx, <record> / call".
void FindSwitch() {
    // The name, as its own zero-ended text, in the game's read-only data, only as far as the exe file fills it. Its code
    // sections are never read here (the start of its code is protected), and neither is its writable data: that is a
    // 284 MB section of which the file fills 4 MB, and reading the rest would make the system give the game all of it
    // (every page of it then has to be gone through each time the plugin asks the system about an address in it, which
    // slowed the whole game to a crawl in the first 1.1 test).
    auto* base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    const uint8_t* name = nullptr;
    int names = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (section->Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_WRITE)) continue;
        const uint8_t* begin = base + section->VirtualAddress;
        const size_t size = std::min<size_t>(section->Misc.VirtualSize, section->SizeOfRawData);
        if (size <= sizeof kSwitchName || !IsReadableMemory(begin, size)) continue;
        for (const uint8_t* p = begin + 1; p + sizeof kSwitchName <= begin + size; ++p) {
            if (p[-1] == 0 && memcmp(p, kSwitchName, sizeof kSwitchName) == 0) name = p, ++names;
        }
    }
    if (names != 1) {
        Log("offline: the game's offline switch name was found %d time(s); it is left to the game", names);
        return;
    }
    const uint32_t at = (uint32_t)(uintptr_t)name;
    char pattern[96];
    snprintf(pattern, sizeof pattern, "6A 00 68 %02X %02X %02X %02X 6A 00 B9 ? ? ? ? E8", at & 0xFF, (at >> 8) & 0xFF, (at >> 16) & 0xFF, at >> 24);
    const PatternResult found = FindInGameCode(pattern);
    if (found.count != 1) {
        Log("offline: the code that makes the game's offline switch was found %d time(s) in its open code; the command line alone turns it on", found.count);
        return;
    }
    uint32_t record;
    memcpy(&record, found.first + 10, 4);
    g_switch = (Switch*)(uintptr_t)record;
    g_switchName = (const char*)name;
}

// Sets the switch once the game has made its record (before that the record would be wiped when it is made).
// Returns true when it is on.
bool KeepSwitch() {
    if (!g_switch) return false;
    if (g_switch->name != g_switchName) return false;  // not made yet
    if (!g_switch->value) g_switch->value = kSwitchOn;
    if (!g_switchSet.exchange(true)) Log("offline: the game's switch \"-scOfflineOnly\" is on: Social Club starts offline, Steam and the launcher stay as they are");
    return true;
}

// The command line as the game reads it, with the switch added: the game's own reading of its command line then
// turns the switch on, whichever comes first.
using CommandLineFn = LPSTR(WINAPI*)();
CommandLineFn g_realCommandLine = nullptr;
char* g_commandLine = nullptr;
LPSTR WINAPI CommandLineWithSwitch() { return g_commandLine ? g_commandLine : g_realCommandLine(); }

void AddSwitchToCommandLine() {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    g_realCommandLine = kernel ? (CommandLineFn)(void*)GetProcAddress(kernel, "GetCommandLineA") : nullptr;
    if (!g_realCommandLine) return;
    const char* line = g_realCommandLine();
    if (!line) return;
    for (const char* p = line; *p; ++p) {
        if (_strnicmp(p, "-scOfflineOnly", 14) == 0) {
            Log("offline: the game was started with -scOfflineOnly already");
            return;
        }
    }
    const size_t length = strlen(line);
    g_commandLine = (char*)HeapAlloc(GetProcessHeap(), 0, length + 32);
    if (!g_commandLine) return;
    memcpy(g_commandLine, line, length);
    memcpy(g_commandLine + length, " -scOfflineOnly", 16);
    const int changed = Redirect(GetModuleHandleW(nullptr), "KERNEL32.dll", (void*)g_realCommandLine, (void*)CommandLineWithSwitch);
    if (!changed) Log("offline: the game's command line entry was not found; the switch is set in its data only");
}

// Social Club's start reads the switch once. The plugin looks every millisecond until the record is made and keeps
// it set until a while after Social Club's library is in the game (or two minutes have passed).
const DWORD kSwitchWatchMs = 120000, kAfterSocialClubMs = 10000;
DWORD WINAPI WatchSwitch(LPVOID) {
    const DWORD start = GetTickCount();
    DWORD socialClubAt = 0;
    while (GetTickCount() - start < kSwitchWatchMs) {
        KeepSwitch();
        if (!socialClubAt && GetModuleHandleW(L"socialclub.dll")) socialClubAt = GetTickCount();
        if (socialClubAt && GetTickCount() - socialClubAt >= kAfterSocialClubMs) break;
        Sleep(1);
    }
    if (!g_switchSet.load()) Log("offline: the game never made its offline switch record in %lu s; Social Club decides by itself", kSwitchWatchMs / 1000);
    return 0;
}

// ---- Layer 2: the LAN-only guard ----------------------------------------------------------------------------------

std::atomic<int> g_refusals{0};
CRITICAL_SECTION g_seenLock;
char g_seen[48][72];
static_assert(sizeof g_seen[0] == 72, "a refusal's key (Refused) fills one row");
int g_seenCount = 0;

void Refused(const char* what, const char* where) {
    ++g_refusals;
    char key[72];
    snprintf(key, sizeof key, "%s %s", what, where);
    EnterCriticalSection(&g_seenLock);
    bool fresh = true;
    for (int i = 0; i < g_seenCount && fresh; ++i) fresh = strcmp(g_seen[i], key) != 0;
    if (fresh && g_seenCount < (int)(sizeof g_seen / sizeof g_seen[0])) memcpy(g_seen[g_seenCount++], key, sizeof key);
    LeaveCriticalSection(&g_seenLock);
    if (fresh) Log("offline: refused %s to %s (not this computer or the local network)", what, where);
}

// True for an address on this computer or the local network; text gets it written out for the log.
bool LocalAddress(const sockaddr* address, int length, char* text, size_t textSize) {
    snprintf(text, textSize, "?");
    if (!address) return true;  // (a socket already connected: its connect was looked at)
    if (address->sa_family == AF_INET && length >= (int)sizeof(sockaddr_in)) {
        const auto* v4 = (const sockaddr_in*)address;
        char host[64] = "?";
        if (!inet_ntop(AF_INET, (void*)&v4->sin_addr, host, sizeof host)) snprintf(host, sizeof host, "?");
        snprintf(text, textSize, "%s port %u", host, ntohs(v4->sin_port));
        return LocalV4(ntohl(v4->sin_addr.s_addr));
    }
    if (address->sa_family == AF_INET6 && length >= (int)sizeof(sockaddr_in6)) {
        const auto* v6 = (const sockaddr_in6*)address;
        char host[64] = "?";
        if (!inet_ntop(AF_INET6, (void*)&v6->sin6_addr, host, sizeof host)) snprintf(host, sizeof host, "?");
        snprintf(text, textSize, "%s port %u", host, ntohs(v6->sin6_port));
        return LocalV6(v6->sin6_addr.s6_addr);
    }
    return true;  // (other kinds of socket are not the internet)
}

char g_computer[2][MAX_COMPUTERNAME_LENGTH * 4 + 1];

bool LocalName(const char* name) { return kex::LocalName(name, g_computer[0], g_computer[1]); }

bool LocalNameW(const wchar_t* name, char* utf8, int size) {
    utf8[0] = 0;
    if (name) WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, size, nullptr, nullptr);
    return LocalName(utf8);
}

using ConnectFn = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using WsaConnectFn = int(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS);
using SendToFn = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
using WsaSendToFn = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using GetAddrInfoFn = int(WSAAPI*)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);
using GetAddrInfoWFn = int(WSAAPI*)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);
using GetHostByNameFn = hostent*(WSAAPI*)(const char*);
using DnsQueryAFn = LONG(WINAPI*)(PCSTR, WORD, DWORD, PVOID, PVOID*, PVOID*);
using DnsQueryWFn = LONG(WINAPI*)(PCWSTR, WORD, DWORD, PVOID, PVOID*, PVOID*);

ConnectFn g_connect = nullptr;
WsaConnectFn g_wsaConnect = nullptr;
SendToFn g_sendTo = nullptr;
WsaSendToFn g_wsaSendTo = nullptr;
GetAddrInfoFn g_getAddrInfo = nullptr;
GetAddrInfoWFn g_getAddrInfoW = nullptr;
GetHostByNameFn g_getHostByName = nullptr;
DnsQueryAFn g_dnsQueryA = nullptr, g_dnsQueryUtf8 = nullptr;
DnsQueryWFn g_dnsQueryW = nullptr;

const LONG kDnsNameError = 9003;  // DNS_ERROR_RCODE_NAME_ERROR

int WSAAPI GuardConnect(SOCKET s, const sockaddr* to, int length) {
    char text[80];
    if (!LocalAddress(to, length, text, sizeof text)) {
        Refused("a connection", text);
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_connect(s, to, length);
}

int WSAAPI GuardWsaConnect(SOCKET s, const sockaddr* to, int length, LPWSABUF out, LPWSABUF in, LPQOS qos, LPQOS groupQos) {
    char text[80];
    if (!LocalAddress(to, length, text, sizeof text)) {
        Refused("a connection", text);
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_wsaConnect(s, to, length, out, in, qos, groupQos);
}

int WSAAPI GuardSendTo(SOCKET s, const char* data, int size, int flags, const sockaddr* to, int length) {
    char text[80];
    if (!LocalAddress(to, length, text, sizeof text)) {
        Refused("a packet", text);
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_sendTo(s, data, size, flags, to, length);
}

int WSAAPI GuardWsaSendTo(SOCKET s, LPWSABUF buffers, DWORD count, LPDWORD sent, DWORD flags, const sockaddr* to, int length, LPWSAOVERLAPPED overlapped,
                          LPWSAOVERLAPPED_COMPLETION_ROUTINE done) {
    char text[80];
    if (!LocalAddress(to, length, text, sizeof text)) {
        Refused("a packet", text);
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_wsaSendTo(s, buffers, count, sent, flags, to, length, overlapped, done);
}

int WSAAPI GuardGetAddrInfo(PCSTR name, PCSTR service, const ADDRINFOA* hints, PADDRINFOA* result) {
    if (!LocalName(name)) {
        if (result) *result = nullptr;
        Refused("a name lookup", name);
        return WSAHOST_NOT_FOUND;
    }
    return g_getAddrInfo(name, service, hints, result);
}

int WSAAPI GuardGetAddrInfoW(PCWSTR name, PCWSTR service, const ADDRINFOW* hints, PADDRINFOW* result) {
    char utf8[256];
    if (!LocalNameW(name, utf8, sizeof utf8)) {
        if (result) *result = nullptr;
        Refused("a name lookup", utf8);
        return WSAHOST_NOT_FOUND;
    }
    return g_getAddrInfoW(name, service, hints, result);
}

hostent* WSAAPI GuardGetHostByName(const char* name) {
    if (!LocalName(name)) {
        Refused("a name lookup", name);
        WSASetLastError(WSAHOST_NOT_FOUND);
        return nullptr;
    }
    return g_getHostByName(name);
}

LONG WINAPI GuardDnsQueryA(PCSTR name, WORD type, DWORD options, PVOID extra, PVOID* results, PVOID* reserved) {
    if (!LocalName(name)) {
        if (results) *results = nullptr;
        Refused("a name lookup", name);
        return kDnsNameError;
    }
    return g_dnsQueryA(name, type, options, extra, results, reserved);
}

LONG WINAPI GuardDnsQueryUtf8(PCSTR name, WORD type, DWORD options, PVOID extra, PVOID* results, PVOID* reserved) {
    if (!LocalName(name)) {
        if (results) *results = nullptr;
        Refused("a name lookup", name);
        return kDnsNameError;
    }
    return g_dnsQueryUtf8(name, type, options, extra, results, reserved);
}

LONG WINAPI GuardDnsQueryW(PCWSTR name, WORD type, DWORD options, PVOID extra, PVOID* results, PVOID* reserved) {
    char utf8[256];
    if (!LocalNameW(name, utf8, sizeof utf8)) {
        if (results) *results = nullptr;
        Refused("a name lookup", utf8);
        return kDnsNameError;
    }
    return g_dnsQueryW(name, type, options, extra, results, reserved);
}

struct Guarded {
    const char* dll;
    const char* name;
    void* ours;
    void** real;
};
const Guarded kGuarded[] = {
    {"WS2_32.dll", "connect", (void*)GuardConnect, (void**)&g_connect},
    {"WS2_32.dll", "WSAConnect", (void*)GuardWsaConnect, (void**)&g_wsaConnect},
    {"WS2_32.dll", "sendto", (void*)GuardSendTo, (void**)&g_sendTo},
    {"WS2_32.dll", "WSASendTo", (void*)GuardWsaSendTo, (void**)&g_wsaSendTo},
    {"WS2_32.dll", "getaddrinfo", (void*)GuardGetAddrInfo, (void**)&g_getAddrInfo},
    {"WS2_32.dll", "GetAddrInfoW", (void*)GuardGetAddrInfoW, (void**)&g_getAddrInfoW},
    {"WS2_32.dll", "gethostbyname", (void*)GuardGetHostByName, (void**)&g_getHostByName},
    {"DNSAPI.dll", "DnsQuery_A", (void*)GuardDnsQueryA, (void**)&g_dnsQueryA},
    {"DNSAPI.dll", "DnsQuery_UTF8", (void*)GuardDnsQueryUtf8, (void**)&g_dnsQueryUtf8},
    {"DNSAPI.dll", "DnsQuery_W", (void*)GuardDnsQueryW, (void**)&g_dnsQueryW},
};

bool g_guard = false;
HMODULE g_plugin = nullptr;
HMODULE g_guardedModules[512];
int g_guardedCount = 0;

// The libraries whose own calls are the network itself, and the plugin: their entries stay.
bool Exempt(const wchar_t* name) {
    static const wchar_t* const kExempt[] = {L"ws2_32.dll", L"mswsock.dll", L"dnsapi.dll", L"wship6.dll", L"wshtcpip.dll", L"ntdll.dll", L"kernelbase.dll", L"kernel32.dll"};
    for (const wchar_t* exempt : kExempt) if (_wcsicmp(name, exempt) == 0) return true;
    return false;
}

// Learns the real functions once their library is loaded (the game loads the network library itself).
void LearnReal() {
    for (const Guarded& g : kGuarded) {
        if (*g.real) continue;
        HMODULE library = GetModuleHandleA(g.dll);
        if (library) *g.real = (void*)GetProcAddress(library, g.name);
    }
}

// Guards every module not guarded yet. Returns how many entries were changed.
int GuardModules() {
    LearnReal();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W entry;
    entry.dwSize = sizeof entry;
    int changed = 0;
    for (BOOL more = Module32FirstW(snap, &entry); more; more = Module32NextW(snap, &entry)) {
        HMODULE image = entry.hModule;
        if (image == g_plugin || Exempt(entry.szModule)) continue;
        bool done = false;
        for (int i = 0; i < g_guardedCount && !done; ++i) done = g_guardedModules[i] == image;
        if (done) continue;
        // The module is held while its entries are read: another thread may let go of it after the snapshot was taken
        // (2026-12-03: a game start faulted on a library that was gone by the time its header was read).
        HMODULE held = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)image, &held)) continue;
        int here = 0;
        if (held == image) {
            for (const Guarded& g : kGuarded) here += Redirect(image, g.dll, *g.real, g.ours);
        }
        FreeLibrary(held);
        if (held != image) continue;  // (something else is there now: the next snapshot shows it as it is)
        // (A module is only counted as done once the network library is known, so later loads are still looked at.)
        if (g_connect && g_guardedCount < (int)(sizeof g_guardedModules / sizeof g_guardedModules[0])) g_guardedModules[g_guardedCount++] = image;
        if (here) {
            char utf8[MAX_PATH * 3];
            Log("offline: guard on %d network call(s) of %s", here, Utf8(entry.szModule, utf8, sizeof utf8));
        }
        changed += here;
    }
    CloseHandle(snap);
    return changed;
}

}  // namespace

void OfflineInit(void* pluginModule) {
    g_plugin = (HMODULE)pluginModule;
    InitializeCriticalSection(&g_seenLock);
    if (OnlineChosen(pluginModule)) {
        Log("offline: MP3Kex.ini says network = online: the game goes online as usual; bots stay off in any session that reached the internet");
        return;
    }
    g_offline = true;
    DWORD size = sizeof g_computer[0];
    GetComputerNameExA(ComputerNameDnsHostname, g_computer[0], &size);
    size = sizeof g_computer[1];
    GetComputerNameExA(ComputerNameNetBIOS, g_computer[1], &size);
    if (LabOption("noscoffline")) {
        Log("offline: lab: the game's offline switch is left alone in this run");
    } else {
        FindSwitch();
        AddSwitchToCommandLine();
        if (!KeepSwitch() && g_switch) CloseHandle(CreateThread(nullptr, 0, WatchSwitch, nullptr, 0, nullptr));
    }
    if (LabOption("noguard")) {
        Log("offline: lab: no guard on the game's network calls in this run");
    } else {
        g_guard = true;
        GuardModules();
    }
}

void OfflineTick() {
    if (!g_offline) return;
    KeepSwitch();
    if (g_guard) GuardModules();
}

bool OfflineSwitchOn() { return g_switchSet.load() || (g_switch && g_switch->name == g_switchName && g_switch->value); }

int OfflineRefusals() { return g_refusals.load(); }

int OfflineHeld() { return g_offline && g_guard ? g_refusals.load() : -1; }

}  // namespace kex
