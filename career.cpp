#include "career.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "command.h"
#include "gamecode.h"
#include "lab.h"
#include "log.h"
#include "paths.h"
#include "profileguard.h"
#include "settings.h"

namespace kex {

namespace {

const uint32_t kGetPlayerId = 0x1CC648EA, kGetNetworkPlayerXp = 0xF8BC3984, kGetPlayerRank = 0x0302394F;  // (), (player, 1), (player)

// ---- The game's experience, found from the code of NETWORK_ADD_PLAYER_EXPERIENCE ------------------------------------
// Its worker reads: push -1 / push 0 / push eax / push ecx / call <local player> / mov ecx, eax /
// call <player's stats> / add eax, 0x440 / mov ecx, eax / call <add, kind 7>. The local player is
// [[holder] + 0x78], its stats [player + 4], the experience record stats + 0x440 (total, then this match's part).
// The "kind 7" function passes everything on to the game's experience function with kind 7, which a LAN session
// drops; kind 0 is not dropped there. Every address followed must lie in the game's open code (never the protected
// start of it).
using AddFn = void(__thiscall*)(void* record, int kind, int amount, int stat, int stat2, const float* place, int player, const char* text);

struct Found {
    bool looked = false, ok = false;
    void** holder = nullptr;  // where the game keeps the local player's owner
    uint32_t playerAt = 0;    // the local player inside it (0x78)
    AddFn add = nullptr;
} g_code;

// The target of the call whose 4-byte offset starts at `offset` (the byte before it is E8), when it is open code.
const uint8_t* CallTarget(const uint8_t* offset) {
    uint8_t op = 0;
    int32_t rel = 0;
    if (!ReadMemory(offset - 1, &op) || op != 0xE8 || !ReadMemory(offset, &rel)) return nullptr;
    const uint8_t* target = offset + 4 + rel;
    return IsOpenGameCode(target, 1) ? target : nullptr;
}

template <size_t N>
bool CodeAt(const uint8_t* at, uint8_t (&out)[N]) {
    if (!at || !IsOpenGameCode(at, N)) return false;
    memcpy(out, at, N);
    return true;
}

void FindCode() {
    if (g_code.looked) return;
    g_code.looked = true;
    const PatternResult worker = FindInGameCode("6A FF 6A 00 50 51 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 05 40 04 00 00 8B C8 E8");
    if (worker.count != 1) {
        Log("career: the game's experience code was found %d time(s); the LAN career is off", worker.count);
        return;
    }
    const uint8_t* local = CallTarget(worker.first + 7);
    const uint8_t* stats = CallTarget(worker.first + 14);
    const uint8_t* add7 = CallTarget(worker.first + 26);
    uint8_t localCode[9] = {}, statsCode[4] = {}, addCode[28] = {}, ownerCode[6] = {};
    // <local player>: call <owner getter> / mov eax, [eax + 0x78] / ret; <owner getter>: mov eax, [holder] / ret;
    // <player's stats>: mov eax, [ecx + 4] / ret.
    static const uint8_t kStats[4] = {0x8B, 0x41, 0x04, 0xC3};
    const uint8_t* owner = CodeAt(local, localCode) && localCode[0] == 0xE8 ? CallTarget(local + 1) : nullptr;
    if (!CodeAt(owner, ownerCode) || ownerCode[0] != 0xA1 || ownerCode[5] != 0xC3 || localCode[5] != 0x8B || localCode[6] != 0x40 ||
        localCode[8] != 0xC3 || !CodeAt(stats, statsCode) || memcmp(statsCode, kStats, 4) != 0) {
        Log("career: the game's experience record could not be found in its code; the LAN career is off");
        return;
    }
    uint32_t holder = 0;
    memcpy(&holder, ownerCode + 1, sizeof holder);
    g_code.holder = (void**)(uintptr_t)holder;
    g_code.playerAt = localCode[7];
    // <add, kind 7>: ... push esi / push 7 / call <the game's experience function> (push esi at +24, the call at +27).
    static const uint8_t kAdd7Tail[4] = {0x56, 0x6A, 0x07, 0xE8};
    if (CodeAt(add7, addCode) && memcmp(addCode + 24, kAdd7Tail, 4) == 0) g_code.add = (AddFn)(const void*)CallTarget(add7 + 28);
    g_code.ok = g_code.add != nullptr;
    if (!g_code.ok) Log("career: the game's experience function is not what this plugin knows; LAN awards only change the number");
}

// The human's experience record (total, this match's part), or null while there is none.
int32_t* Record() {
    FindCode();
    if (!g_code.holder) return nullptr;
    uint8_t* owner = nullptr;
    uint8_t* player = nullptr;
    uint8_t* stats = nullptr;
    if (!ReadMemory(g_code.holder, &owner) || !owner || !ReadMemory(owner + g_code.playerAt, &player) || !player ||
        !ReadMemory(player + 4, &stats) || !stats) {
        return nullptr;
    }
    auto* record = (int32_t*)(stats + 0x440);
    return IsWritableMemory(record, 8) ? record : nullptr;
}

// ---- The career file ------------------------------------------------------------------------------------------------

struct Career {
    bool loaded = false, exists = false;
    long long xp = 0, startXp = 0, earned = 0, online = -1;  // online: the game's own number, as last seen before the career took its place
    int matches = 0;
    char started[32] = "";
} g_career;

int32_t g_gameOwn = -1;  // the game's own (online) number, as first seen in this run

void CareerPath(wchar_t* out) { LogicFile(L"MP3Kex.career", out); }

// The number after "name =" on a line of `text`, or -1.
long long Number(const char* text, const char* name) {
    const size_t length = strlen(name);
    for (const char* line = text; line && *line; line = strchr(line, '\n')) {
        while (*line == '\n' || *line == '\r' || *line == ' ') ++line;
        if (_strnicmp(line, name, length) != 0) continue;
        const char* p = line + length;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p++ != '=') continue;
        return _atoi64(p);
    }
    return -1;
}

void Load() {
    if (g_career.loaded) return;
    g_career.loaded = true;
    wchar_t path[MAX_PATH];
    CareerPath(path);
    FILE* file = _wfopen(path, L"rb");
    if (!file) return;
    char text[2048] = {};
    fread(text, 1, sizeof text - 1, file);
    fclose(file);
    const long long xp = Number(text, "xp");
    if (xp < 0) {
        Log("career: MP3Kex.career has no experience in it; it starts again from the game's");
        return;
    }
    g_career.exists = true;
    g_career.xp = xp;
    g_career.startXp = Number(text, "started from");
    g_career.earned = Number(text, "earned in LAN");
    g_career.matches = (int)Number(text, "LAN matches");
    g_career.online = Number(text, "online");
    if (g_career.earned < 0) g_career.earned = 0;
    if (g_career.matches < 0) g_career.matches = 0;
    if (const char* at = strstr(text, "started on")) {
        at = strchr(at, '=');
        if (at) {
            ++at;
            while (*at == ' ') ++at;
            size_t n = 0;
            while (at[n] && at[n] != '\r' && at[n] != '\n' && n + 1 < sizeof g_career.started) ++n;
            memcpy(g_career.started, at, n);
            g_career.started[n] = 0;
        }
    }
    Log("career: MP3Kex.career read: LAN experience %lld after %d LAN match(es)", g_career.xp, g_career.matches);
}

void Save() {
    if (!g_career.exists) return;
    wchar_t path[MAX_PATH], temp[MAX_PATH];
    CareerPath(path);
    swprintf(temp, MAX_PATH, L"%ls.new", path);
    FILE* file = _wfopen(temp, L"wb");
    if (!file) return;
    fprintf(file,
            "; Max Payne 3 KEX: your LAN career. It started as a copy of the experience the game showed in your first LAN match\r\n"
            "; (your online one); since then only LAN matches add to it. Your online progression is not touched.\r\n"
            "; Delete this file to start again from your online experience.\r\n"
            "xp = %lld\r\n"
            "started from = %lld\r\n"
            "started on = %s\r\n"
            "earned in LAN = %lld\r\n"
            "LAN matches = %d\r\n"
            "; The game's own (online) experience, given back to it as you leave each LAN match:\r\n"
            "online = %lld\r\n",
            g_career.xp, g_career.startXp, g_career.started, g_career.earned, g_career.matches, g_career.online);
    const bool written = fflush(file) == 0;
    fclose(file);
    if (!written || !MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        static bool said = false;
        if (!said) said = true, Log("career: MP3Kex.career could not be written (%lu)", GetLastError());
    }
}

// The profile folder's fingerprint in the log, so that a run shows the profile was left as it was.
void LogProfile(const char* when) {
    wchar_t folder[MAX_PATH];
    LogicFile(L"", folder);
    ProfileGuardPlaces places;
    unsigned fingerprint = 0;
    const int files = ProfileGuardFind(folder, &places) ? ProfileFingerprint(places, &fingerprint) : -1;
    Log("career: profile files %s: %d file(s), fingerprint %08X", when, files, fingerprint);
}

// ---- The match ------------------------------------------------------------------------------------------------------

bool On() { return SettingsNow().career; }

const int kZeroAfterTries = 4;  // a game number of 0 is taken as real (a new player) after this many looks

struct Match {
    bool active = false;   // a LAN match is on (between CareerMatchStart and CareerMatchEnd)
    bool left = false;     // the player is leaving it: the game's own number is back (CareerLeaving)
    bool placed = false;   // the career is in the game's place
    bool shown = true;     // awards go through the game's own function (false: only the number is changed)
    int tries = 0;         // looks at the game's number before it was placed
    int checked = 0;       // awards looked at after the game's function was called
    int32_t lastSeen = 0;  // the game's total after the plugin last changed it
    int32_t gameSelf = 0;  // what the game added by itself in this match (it would have without the plugin too)
} g_match;

int Rank(void* thread) {
    if (!thread) return -1;
    return Call(thread, kGetPlayerRank, Call(thread, kGetPlayerId).Int()).Int();
}

// Puts the career's experience in the game's place (quietly: no award, no rank-up).
bool Place(void* thread) {
    int32_t* record = Record();
    if (!record) return false;
    Load();
    const int32_t game = record[0];
    ++g_match.tries;
    if (game < 0 || (game == 0 && g_match.tries < kZeroAfterTries)) return false;  // (not loaded yet)
    if (g_gameOwn < 0) {
        // The game's own number, first seen in this run. One that is the career's own (left in the game by a build that
        // was replaced in the middle of a run) is not the game's: the one the file kept is.
        g_gameOwn = g_career.exists && game == g_career.xp && g_career.online >= 0 ? (int32_t)g_career.online : game;
        if (g_career.exists && g_career.online != g_gameOwn) g_career.online = g_gameOwn, Save();
    }
    if (!g_career.exists) {
        g_career.exists = true;
        g_career.xp = game;
        g_career.startXp = game;
        g_career.online = game;
        const time_t now = time(nullptr);
        struct tm local {};
        localtime_s(&local, &now);
        strftime(g_career.started, sizeof g_career.started, "%Y-%m-%d %H:%M", &local);
        Save();
        Log("career: your LAN career starts from the experience the game shows now, %d (rank %d); MP3Kex.career keeps it", game, Rank(thread));
    } else if (game != g_career.xp) {
        record[0] = (int32_t)g_career.xp;
        if (thread) {
            const int seen = Call(thread, kGetNetworkPlayerXp, Call(thread, kGetPlayerId).Int(), 1).Int();
            Log("career: LAN experience %lld put in place of the game's %d (rank now %d)%s", g_career.xp, game, Rank(thread),
                seen == (int)g_career.xp ? "" : "; the game's own reading still differs");
        } else {
            Log("career: LAN experience %lld put in place of the game's %d", g_career.xp, game);
        }
    }
    g_match.lastSeen = record[0];
    g_match.placed = true;
    return true;
}

// The game's total is now `total` because of LAN play: the career grows by the same.
void Follow(int32_t total) {
    const int32_t added = total - g_match.lastSeen;
    if (added <= 0) return;
    g_career.xp += added;
    g_career.earned += added;
    g_match.lastSeen = total;
    Save();  // (at once: the match can end, or the game close, right after an award)
}

// Gives the game back its own number, with what it added by itself: the game saves the player's stats as it leaves a
// match, and that save must never hold the LAN number.
void GiveBack(const char* why) {
    int32_t* record = Record();
    if (!record || g_gameOwn < 0) return;
    if (g_match.gameSelf) g_gameOwn += g_match.gameSelf, g_career.online = g_gameOwn, Save();
    g_match.gameSelf = 0;
    if (record[0] == g_gameOwn) return;
    record[0] = g_gameOwn;
    Log("career: the game's own experience %d is back (%s)", g_gameOwn, why);
}

}  // namespace

void CareerMatchStart(void* thread) {
    static bool profileLogged = false;
    g_match = Match{};
    if (!On()) return;
    g_match.active = true;
    g_match.shown = !LabOption("careerquiet");
    if (!profileLogged) {
        profileLogged = true;
        LogProfile("at the first LAN match of this run");
    }
    Place(thread);
}

void CareerAward(int amount, const char* kind) {
    if (!g_match.active || g_match.left || amount <= 0) return;
    if (!g_match.placed && !Place(nullptr)) return;
    int32_t* record = Record();
    if (!record) return;
    const int32_t before = record[0];
    if (before - g_match.lastSeen >= amount) {
        // (The game's own command counted it already: a session where LAN awards are not dropped.)
        static bool said = false;
        if (!said) said = true, Log("career: the game counted a LAN award by itself (%d); the career only follows it", amount);
    } else if (g_match.shown && g_code.ok) {
        // Kind 0, the award's own text as its label: the game moves the bar, shows the award and any rank-up.
        g_code.add(record, 0, amount, 0, 0, nullptr, -1, kind && *kind && *kind != '?' ? kind : nullptr);
        if (g_match.checked < 3) {
            ++g_match.checked;
            if (record[0] <= before) {
                g_match.shown = false;
                Log("career: the game's experience function added nothing in LAN (%d stays %d); awards only change the number from now on", amount, before);
            } else if (g_match.checked == 1) {
                Log("career: the game's own experience function counts LAN awards (%d gave %d)", amount, record[0] - before);
            }
        }
    }
    if (record[0] <= before && before - g_match.lastSeen < amount) record[0] = before + amount;
    Follow(record[0]);
}

void CareerTick(void* thread, unsigned long) {
    if (!g_match.active || g_match.left) return;
    if (!g_match.placed) {
        Place(thread);
        return;
    }
    if (const int32_t* record = Record(); record && record[0] != g_match.lastSeen) {
        if (record[0] > g_match.lastSeen && record[0] != g_gameOwn) {
            // The game gave something by itself (an award LAN does not drop): it belongs to the career too.
            Log("career: the game added %d experience by itself; the career keeps it", record[0] - g_match.lastSeen);
            g_match.gameSelf += record[0] - g_match.lastSeen;
            Follow(record[0]);
        } else {
            Log("career: the game's experience changed by itself (%d, expected %d); the career's is put back", record[0], g_match.lastSeen);
            g_match.placed = false;
            Place(thread);
        }
    }
}

void CareerLeaving() {
    if (!g_match.active || g_match.left) return;
    g_match.left = true;
    if (g_match.placed) GiveBack("before the game saves the player's stats as they leave the match");
}

void CareerMatchEnd() {
    if (!g_match.active) return;
    if (g_career.exists && g_match.placed) {
        ++g_career.matches;
        Save();
        Log("career: LAN experience %lld after %d LAN match(es), %lld earned in LAN since %s", g_career.xp, g_career.matches, g_career.earned,
            g_career.started);
        LogProfile("after this LAN match");
        GiveBack("the match is over");
    }
    g_match = Match{};
}

}  // namespace kex
