#include "netwatch.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <windows.h>

#include <iphlpapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "log.h"

namespace kex {

namespace {

struct Seen {
    DWORD pid;
    int family;  // AF_INET or AF_INET6
    int kind;
    unsigned char addr[16];
    unsigned short port;
    bool operator==(const Seen& o) const {
        return pid == o.pid && family == o.family && kind == o.kind && port == o.port && memcmp(addr, o.addr, 16) == 0;
    }
};

std::vector<Seen> g_seen;
int g_remotes = 0;
int g_established = 0;

// The names of the watched processes at the last look (for the log).
std::vector<std::pair<DWORD, std::string>> g_names;

const char* NameOf(DWORD pid) {
    for (const auto& n : g_names) if (n.first == pid) return n.second.c_str();
    return "?";
}

// When a process was started (0 when it cannot be asked).
ULONGLONG StartedAt(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    FILETIME made, ended, kernel, user;
    ULONGLONG at = 0;
    if (GetProcessTimes(h, &made, &ended, &kernel, &user)) at = ((ULONGLONG)made.dwHighDateTime << 32) | made.dwLowDateTime;
    CloseHandle(h);
    return at;
}

// The game process and every process started by it, directly or not. Windows hands a process's number on once it
// has ended, and a process keeps the number of a parent that is long gone, so a child must have been started after
// the process it names as its parent: an unrelated program once showed up as "started by the game" (2026-12-01).
void WatchedPids(std::vector<DWORD>& pids) {
    pids.assign(1, GetCurrentProcessId());
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    std::vector<PROCESSENTRY32W> all;
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof entry;
    for (BOOL more = Process32FirstW(snap, &entry); more; more = Process32NextW(snap, &entry)) all.push_back(entry);
    CloseHandle(snap);
    std::vector<ULONGLONG> started(1, StartedAt(pids[0]));
    g_names.clear();
    for (size_t i = 0; i < pids.size(); ++i) {
        for (const auto& p : all) {
            if (p.th32ParentProcessID != pids[i] || p.th32ProcessID == 0) continue;
            bool have = false;
            for (DWORD pid : pids) have = have || pid == p.th32ProcessID;
            if (have) continue;
            const ULONGLONG at = StartedAt(p.th32ProcessID);
            if (at && started[i] && at < started[i]) continue;  // (older than its "parent": not its child)
            pids.push_back(p.th32ProcessID);
            started.push_back(at);
            char name[64];
            WideCharToMultiByte(CP_UTF8, 0, p.szExeFile, -1, name, sizeof name, nullptr, nullptr);
            name[sizeof name - 1] = 0;
            g_names.emplace_back(p.th32ProcessID, name);
        }
    }
}

// MP3KEX_WATCH_ALL=1 in the environment logs every process's endpoints. It exists to test this plugin where the
// system does not report owners (Wine); nobody needs it in the game.
bool WatchAll() {
    static const bool all = GetEnvironmentVariableA("MP3KEX_WATCH_ALL", nullptr, 0) != 0;
    return all;
}

bool Watched(const std::vector<DWORD>& pids, DWORD pid) {
    if (WatchAll()) return true;
    for (DWORD p : pids) if (p == pid) return true;
    return false;
}

bool IsLoopback(int family, const unsigned char* addr) {
    static const unsigned char kV6Loopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    return family == AF_INET ? addr[0] == 127 : memcmp(addr, kV6Loopback, 16) == 0;
}

bool IsUnset(int family, const unsigned char* addr) {
    static const unsigned char kZero[16] = {};
    return memcmp(addr, kZero, family == AF_INET ? 4 : 16) == 0;
}

// Connect is the first sight of a connection in any state; Established is noted once the other side has answered.
enum class Kind : unsigned char { Listen, Connect, Established, Udp };

// A TCP state that is only reached after the handshake completed.
bool WasEstablished(DWORD state) {
    return state == MIB_TCP_STATE_ESTAB || state == MIB_TCP_STATE_FIN_WAIT1 || state == MIB_TCP_STATE_FIN_WAIT2 ||
           state == MIB_TCP_STATE_CLOSE_WAIT || state == MIB_TCP_STATE_CLOSING || state == MIB_TCP_STATE_LAST_ACK ||
           state == MIB_TCP_STATE_TIME_WAIT;
}

// Logs the endpoint once. Returns 1 when it was new.
int Note(DWORD pid, int family, Kind kind, const void* addr, unsigned short netPort) {
    Seen s = {};
    s.pid = pid;
    s.family = family;
    s.kind = (int)kind;
    memcpy(s.addr, addr, family == AF_INET ? 4 : 16);
    s.port = ntohs(netPort);
    for (const Seen& old : g_seen) if (old == s) return 0;
    g_seen.push_back(s);

    char text[64] = "?";
    inet_ntop(family, (void*)s.addr, text, sizeof text);
    char whoText[96];
    if (!WatchAll() && pid != GetCurrentProcessId()) snprintf(whoText, sizeof whoText, "a process the game started (%s)", NameOf(pid));
    const char* who = WatchAll() ? "some process" : pid == GetCurrentProcessId() ? "the game" : whoText;
    unsigned long p = (unsigned long)pid;
    switch (kind) {
        case Kind::Udp:
            Log("NET udp port opened by %s (pid %lu): local %s port %u", who, p, text, s.port);
            break;
        case Kind::Listen:
            Log("NET tcp listening port opened by %s (pid %lu): local %s port %u", who, p, text, s.port);
            break;
        case Kind::Connect:
            if (IsLoopback(family, s.addr)) {
                Log("NET tcp connection by %s (pid %lu): %s port %u (this computer only)", who, p, text, s.port);
            } else {
                ++g_remotes;
                Log("NET tcp connection opened by %s (pid %lu): REMOTE %s port %u", who, p, text, s.port);
            }
            break;
        case Kind::Established:
            if (!IsLoopback(family, s.addr)) {
                ++g_established;
                Log("NET tcp connection COMPLETED by %s (pid %lu): REMOTE %s port %u answered", who, p, text, s.port);
            }
            break;
    }
    return 1;
}

// Calls GetExtended*Table with a buffer that grows until it fits.
template <typename Table, typename Getter>
const Table* Fetch(std::vector<unsigned char>& buffer, Getter get) {
    DWORD size = (DWORD)buffer.size();
    DWORD rc = get(buffer.data(), &size);
    if (rc == ERROR_INSUFFICIENT_BUFFER) {
        buffer.resize(size + 4096);
        size = (DWORD)buffer.size();
        rc = get(buffer.data(), &size);
    }
    return rc == NO_ERROR ? (const Table*)buffer.data() : nullptr;
}

}  // namespace

int NetWatchRemoteCount() { return g_remotes; }
int NetWatchEstablishedCount() { return g_established; }

int NetWatchSample() {
    static std::vector<unsigned char> buffer(1 << 16);
    std::vector<DWORD> pids;
    WatchedPids(pids);
    int fresh = 0;

    if (auto* t = Fetch<MIB_TCPTABLE_OWNER_PID>(buffer, [&](void* b, DWORD* n) {
            return GetExtendedTcpTable(b, n, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0); })) {
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto& r = t->table[i];
            if (!Watched(pids, r.dwOwningPid)) continue;
            if (r.dwState == MIB_TCP_STATE_LISTEN) {
                fresh += Note(r.dwOwningPid, AF_INET, Kind::Listen, &r.dwLocalAddr, (unsigned short)r.dwLocalPort);
            } else if (!IsUnset(AF_INET, (const unsigned char*)&r.dwRemoteAddr)) {
                fresh += Note(r.dwOwningPid, AF_INET, Kind::Connect, &r.dwRemoteAddr, (unsigned short)r.dwRemotePort);
                if (WasEstablished(r.dwState)) {
                    fresh += Note(r.dwOwningPid, AF_INET, Kind::Established, &r.dwRemoteAddr, (unsigned short)r.dwRemotePort);
                }
            }
        }
    }
    if (auto* t = Fetch<MIB_TCP6TABLE_OWNER_PID>(buffer, [&](void* b, DWORD* n) {
            return GetExtendedTcpTable(b, n, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0); })) {
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto& r = t->table[i];
            if (!Watched(pids, r.dwOwningPid)) continue;
            if (r.dwState == MIB_TCP_STATE_LISTEN) {
                fresh += Note(r.dwOwningPid, AF_INET6, Kind::Listen, r.ucLocalAddr, (unsigned short)r.dwLocalPort);
            } else if (!IsUnset(AF_INET6, r.ucRemoteAddr)) {
                fresh += Note(r.dwOwningPid, AF_INET6, Kind::Connect, r.ucRemoteAddr, (unsigned short)r.dwRemotePort);
                if (WasEstablished(r.dwState)) {
                    fresh += Note(r.dwOwningPid, AF_INET6, Kind::Established, r.ucRemoteAddr, (unsigned short)r.dwRemotePort);
                }
            }
        }
    }
    if (auto* t = Fetch<MIB_UDPTABLE_OWNER_PID>(buffer, [&](void* b, DWORD* n) {
            return GetExtendedUdpTable(b, n, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0); })) {
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto& r = t->table[i];
            if (Watched(pids, r.dwOwningPid)) fresh += Note(r.dwOwningPid, AF_INET, Kind::Udp, &r.dwLocalAddr, (unsigned short)r.dwLocalPort);
        }
    }
    if (auto* t = Fetch<MIB_UDP6TABLE_OWNER_PID>(buffer, [&](void* b, DWORD* n) {
            return GetExtendedUdpTable(b, n, FALSE, AF_INET6, UDP_TABLE_OWNER_PID, 0); })) {
        for (DWORD i = 0; i < t->dwNumEntries; ++i) {
            const auto& r = t->table[i];
            if (Watched(pids, r.dwOwningPid)) fresh += Note(r.dwOwningPid, AF_INET6, Kind::Udp, r.ucLocalAddr, (unsigned short)r.dwLocalPort);
        }
    }
    return fresh;
}

}  // namespace kex
