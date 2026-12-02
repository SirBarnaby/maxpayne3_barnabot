#include "peek.h"
#include "bridge.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

#include "chat.h"
#include "command.h"
#include "gamecode.h"
#include "gamedata.h"
#include "gangwars.h"
#include "lab.h"
#include "log.h"
#include "looks.h"
#include "natives.h"
#include "paths.h"
#include "pattern.h"
#include "squad.h"
#include "survey.h"
#include "worldprobe.h"

namespace kex {

namespace {

const unsigned long kLookEveryMs = 1000;
unsigned long g_now = 0;  // the time of the present round of work
const int kMostHits = 24, kMostBytes = 0x400;
const uint32_t kUiSet = 0xA2A179B2, kUiGet = 0x09608938, kUiDoesFrameExistHash = 0x32852FD0, kUiGetSelectedIndex = 0x8B63A008;
// How the game's scripts mark the kind of each value they hand to the UI commands.
const int kUiInt = 513, kUiBool = 257, kUiFloat = 769;

#if defined(_WIN32) && !defined(_WIN64)
using SetTextFn = void (__thiscall*)(void* self, const char* text);
#else
using SetTextFn = void (*)(void*, const char*);
#endif
const int kItemText = 0xE0;  // a list item: its text piece

// "ui isa <piece>", "ui show <piece> <0|1>", "ui text <piece> <text>" (a key of the text table, or as written when
// the piece is "raw"), "ui raw <piece> <text>" (marks the piece "raw" first), "ui item <piece> <text>" (the text of
// a list item, as written): the piece itself, through the game's own functions (the script commands for text want
// the text inside a script's memory).
bool UiPiece(void* thread, const char* text) {
    char verb[8] = "", piece[64] = "";
    int used = 0;
    if (sscanf(text, "%7s %63s%n", verb, piece, &used) != 2 || (strcmp(verb, "isa") && strcmp(verb, "text") && strcmp(verb, "raw") && strcmp(verb, "show") && strcmp(verb, "item")))
        return false;
    const char* rest = text + used;
    while (*rest == ' ') ++rest;
    const uint32_t hash = piece[0] == '#' ? strtoul(piece + 1, nullptr, 16) : PieceNameHash(piece);
    uint8_t* found = FindPiece(hash);
    if (!found) {
        Log("peek: ui %s (%08X): no such piece now", piece, hash);
        return true;
    }
    bool isText = PieceIsKind(found, kKindText);
    Log("peek: ui %s (%08X) at %p, methods %p, any %d text %d picture %d", piece, hash, (void*)found, *(void**)found, PieceIsKind(found, kKindAny),
        isText, PieceIsKind(found, kKindPicture));
    if (!strcmp(verb, "show")) {
        // (With the game's own UI_SET command: the pieces' show method lies in the protected part of its code.)
        if (!thread) {
            Log("peek: ui show %s: no script thread now", piece);
            return true;
        }
        Call(thread, kUiSet, 0, 2, kUiInt, hash, kUiBool, atoi(rest) != 0 ? 1u : 0u);
        Log("peek: ui show %s %d done; the game now says shown %d", piece, atoi(rest) != 0, Call(thread, kUiGet, 0, 1, kUiInt, hash).Int());
        return true;
    }
    if (!strcmp(verb, "item")) {
        uint32_t inner = 0;
        if (isText || !ReadMemory(found + kItemText, &inner) || !inner || !IsWritableMemory((void*)(uintptr_t)inner, kTextRaw + 1) ||
            !PieceIsKind((uint8_t*)(uintptr_t)inner, kKindText)) {
            Log("peek: ui item %s: no list item with a text piece", piece);
            return true;
        }
        found = (uint8_t*)(uintptr_t)inner;
        Log("peek: ui item %s: its text piece is at %p, raw %d, text '%.40s'", piece, (void*)found, (int)found[kTextRaw], (const char*)found + kTextKey);
        isText = true;
    }
    if (!strcmp(verb, "isa") || !isText) return true;
    static char kept[8][96];  // the game may keep the pointer: the text stays where it is
    static int next = 0;
    char* mine = kept[next++ % 8];
    snprintf(mine, sizeof kept[0], "%s", rest);
    if (strcmp(verb, "text") && IsWritableMemory(found, kTextRaw + 1)) found[kTextRaw] = 1;
    PieceSetText(found, mine);
    Log("peek: ui %s %s '%s' done", verb, piece, mine);
    return true;
}

// "ui exists <piece>", "ui sel <list>", "ui get <property> <piece>", "ui set <property> <piece> <b|i|f> <value>":
// the game's own commands for its menus, on the piece with that name (or "#<hex number>").
void Ui(void* thread, const char* text) {
    char verb[8] = "", piece[64] = "", kind[4] = "", value[32] = "";
    int property = 0;
    const bool two = !strncmp(text, "exists ", 7) || !strncmp(text, "sel ", 4);
    if (two ? sscanf(text, "%7s %63s", verb, piece) != 2 : sscanf(text, "%7s %d %63s %3s %31s", verb, &property, piece, kind, value) < 3) {
        Log("peek: ui '%s' not understood", text);
        return;
    }
    const uint32_t hash = piece[0] == '#' ? strtoul(piece + 1, nullptr, 16) : PieceNameHash(piece);
    if (!strcmp(verb, "exists")) {
        Log("peek: ui %s (%08X) exists: %d", piece, hash, Call(thread, kUiDoesFrameExistHash, hash).Int());
    } else if (!strcmp(verb, "sel")) {
        Log("peek: ui %s (%08X) selected index: %d", piece, hash, Call(thread, kUiGetSelectedIndex, 1, kUiInt, hash).Int());
    } else if (!strcmp(verb, "get")) {
        const CommandResult got = Call(thread, kUiGet, property, 1, kUiInt, hash);
        Log("peek: ui get %d %s (%08X): %08X (%d, %.3f)", property, piece, hash, got.slot[0], got.Int(), got.Float());
    } else if (!strcmp(verb, "set") && kind[0]) {
        CommandResult done;
        if (kind[0] == 'f') done = Call(thread, kUiSet, property, 2, kUiInt, hash, kUiFloat, (float)atof(value));
        else done = Call(thread, kUiSet, property, 2, kUiInt, hash, kind[0] == 'b' ? kUiBool : kUiInt, (uint32_t)strtoul(value, nullptr, 0));
        Log("peek: ui set %d %s (%08X) %s %s: answer %d", property, piece, hash, kind, value, done.Int());
    } else {
        Log("peek: ui '%s' not understood", text);
    }
}

// Works out a <where>; `text` is moved past it. False when a pointer on the way cannot be read.
bool Where(const char*& text, uint32_t* out) {
    uint32_t at = 0;
    if (!strncmp(text, "exe", 3)) {  // where the game's program file sits in memory
        text += 3;
        at = (uint32_t)(uintptr_t)GetModuleHandleW(nullptr);
    } else if (!strncmp(text, "manager", 7)) {
        text += 7;
        if (!(at = GameModeManager())) return false;
    } else if (!strncmp(text, "lobby", 5) || !strncmp(text, "mode", 4)) {
        const bool mode = text[0] == 'm';
        text += mode ? 4 : 5;
        if (!(at = GameLobby())) return false;
        if (mode && (!ReadMemory((const uint8_t*)(uintptr_t)at + kLobbyList, &at) || !at)) return false;
    } else if (!strncmp(text, "global", 6)) {  // "global6074": the mode script's global variable with that number
        char* end = nullptr;
        at = (uint32_t)(uintptr_t)BridgeGlobal((int)strtol(text + 6, &end, 10));
        if (!at) return false;
        text = end;
    } else {
        char* end = nullptr;
        at = strtoul(text, &end, 16);
        if (end == text) return false;
        text = end;
    }
    for (;;) {
        if (*text == '+') {
            char* end = nullptr;
            at += strtoul(text + 1, &end, 16);
            text = end;
        } else if (*text == '*') {
            if (!ReadMemory((const void*)(uintptr_t)at, &at)) return false;
            ++text;
        } else {
            break;
        }
    }
    *out = at;
    return true;
}

void Dump(uint32_t at, int bytes) {
    if (bytes <= 0 || bytes > kMostBytes) bytes = kMostBytes;
    for (int row = 0; row < bytes; row += 16) {
        auto p = (const uint8_t*)(uintptr_t)(at + row);
        if (!IsReadableMemory(p, 16)) {
            Log("peek: %08X  cannot be read", at + row);
            return;
        }
        char hex[16 * 3 + 1], ascii[17];
        for (int i = 0; i < 16; ++i) {
            snprintf(hex + i * 3, 4, "%02X ", p[i]);
            ascii[i] = p[i] >= 32 && p[i] < 127 ? (char)p[i] : '.';
        }
        ascii[16] = 0;
        Log("peek: %08X  %s|%s|", at + row, hex, ascii);
    }
}

// Looks through the game's working memory (not the code or data of loaded files) for a run of bytes.
void Find(const uint8_t* what, size_t length, const char* shown) {
    int hits = 0;
    const uint8_t* at = (const uint8_t*)0x10000;
    MEMORY_BASIC_INFORMATION info;
    while (hits < kMostHits && VirtualQuery(at, &info, sizeof info)) {
        const uint8_t* begin = (const uint8_t*)info.BaseAddress;
        const uint8_t* end = begin + info.RegionSize;
        if (info.State == MEM_COMMIT && info.Type == MEM_PRIVATE && (info.Protect == PAGE_READWRITE) && info.RegionSize >= length) {
            for (const uint8_t* p = begin; p + length <= end && hits < kMostHits; ++p) {
                p = (const uint8_t*)memchr(p, what[0], (size_t)(end - p) - length + 1);
                if (!p) break;
                if (p == what || memcmp(p, what, length) != 0) continue;
                Log("peek: '%s' at %08X", shown, (unsigned)(uintptr_t)p);
                ++hits;
            }
        }
        if (end <= at) break;
        at = end;
    }
    Log("peek: '%s' found %d time(s)%s", shown, hits, hits == kMostHits ? " (stopped there)" : "");
}

// A number hunt, as a memory scanner does it: "findi <number>" notes every place in the game's working memory that
// holds that 4-byte number (up to kMostCandidates), "refind <number>" keeps those that hold the new one now. Used to
// find a count the game shows (the votes on the map vote screen) by changing it in the game between two lines.
const int kMostCandidates = 8192;
uint32_t g_candidates[kMostCandidates];
int g_candidateCount = 0;

void ShowCandidates(const char* what, int32_t value) {
    char list[24 * 10 + 1] = "";
    size_t used = 0;
    for (int i = 0; i < g_candidateCount && i < kMostHits; ++i) used += (size_t)snprintf(list + used, sizeof list - used, "%08X ", g_candidates[i]);
    Log("peek: %s %d: %d place(s)%s %s", what, value, g_candidateCount, g_candidateCount >= kMostCandidates ? " (stopped there)" : "", list);
}

// Only pages the game already has in memory are read: reading one it never used would make the system give it that
// page, and in its big sections every page given makes each later question about an address there slower.
struct WorkingSetPage {
    void* address;
    ULONG_PTR attributes;  // bit 0: the page is in memory
};
using QueryWorkingSetExFn = BOOL(WINAPI*)(HANDLE, PVOID, DWORD);

void FindNumber(int32_t value) {
    static const auto query = (QueryWorkingSetExFn)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32QueryWorkingSetEx");
    if (!query) {
        Log("peek: findi needs the system's working set query; not done");
        return;
    }
    g_candidateCount = 0;
    const size_t kPage = 4096, kBatch = 256;
    WorkingSetPage pages[kBatch];
    const uint8_t* at = (const uint8_t*)0x10000;
    MEMORY_BASIC_INFORMATION info;
    int skipped = 0;
    while (g_candidateCount < kMostCandidates && VirtualQuery(at, &info, sizeof info)) {
        const uint8_t* begin = (const uint8_t*)info.BaseAddress;
        const uint8_t* end = begin + info.RegionSize;
        const bool data = info.State == MEM_COMMIT && info.Protect == PAGE_READWRITE && (info.Type == MEM_PRIVATE || IsGameMemory(begin, 4));
        for (const uint8_t* batch = begin; data && batch < end && g_candidateCount < kMostCandidates; batch += kBatch * kPage) {
            const size_t count = std::min<size_t>(kBatch, (size_t)(end - batch) / kPage);
            for (size_t i = 0; i < count; ++i) pages[i] = {(void*)(batch + i * kPage), 0};
            if (!count || !query(GetCurrentProcess(), pages, (DWORD)(count * sizeof pages[0]))) continue;
            for (size_t i = 0; i < count && g_candidateCount < kMostCandidates; ++i) {
                if (!(pages[i].attributes & 1)) {
                    ++skipped;
                    continue;
                }
                const uint8_t* page = batch + i * kPage;
                for (const uint8_t* p = page; p + 4 <= page + kPage && g_candidateCount < kMostCandidates; p += 4) {
                    int32_t held;
                    memcpy(&held, p, 4);
                    if (held == value) g_candidates[g_candidateCount++] = (uint32_t)(uintptr_t)p;
                }
            }
        }
        if (end <= at) break;
        at = end;
    }
    if (skipped) Log("peek: findi left out %d page(s) the game has not used yet", skipped);
    ShowCandidates("findi", value);
}

void RefindNumber(int32_t value) {
    int kept = 0;
    for (int i = 0; i < g_candidateCount; ++i) {
        int32_t held;
        if (ReadMemory((const void*)(uintptr_t)g_candidates[i], &held) && held == value) g_candidates[kept++] = g_candidates[i];
    }
    g_candidateCount = kept;
    ShowCandidates("refind", value);
}

// Writes bytes into the game's data (never into code): `poke <where> <hex bytes>`.
void Poke(const char* text, const char* line) {
    uint32_t at = 0;
    if (!Where(text, &at)) {
        Log("peek: '%s' leads nowhere", line);
        return;
    }
    uint8_t bytes[32];
    size_t count = 0;
    for (;;) {
        char* end = nullptr;
        const unsigned long value = strtoul(text, &end, 16);
        if (end == text || count == sizeof bytes) break;
        bytes[count++] = (uint8_t)value;
        text = end;
    }
    MEMORY_BASIC_INFORMATION info;
    const bool data = count && VirtualQuery((const void*)(uintptr_t)at, &info, sizeof info) && info.State == MEM_COMMIT &&
                      info.Protect == PAGE_READWRITE &&
                      (const uint8_t*)(uintptr_t)at + count <= (const uint8_t*)info.BaseAddress + info.RegionSize;
    if (!data) {
        Log("peek: '%s' is not writable data", line);
        return;
    }
    memcpy((void*)(uintptr_t)at, bytes, count);
    Log("peek: wrote %u byte(s) at %08X", (unsigned)count, at);
}

const int kMostArguments = 12, kMostTimedCalls = 1000;
const uint32_t kGetPlayerId = 0x1CC648EA, kGetPlayerPed = 0x6E31E993, kGetPedCoords = 0x9E3ED6AF, kGetIndexOfCurrentLevel = 0x6F203C6E;

// "<command hash, hex> <argument>...": the hash and the argument slots ("s3": the body in slot 3; "tNPC_PSTL_DODGE": a
// text, command.h; "f1.5": a float; anything else: a whole number). Gives how many arguments, -1 when there is no hash.
int CommandWords(char* text, uint32_t* hash, uint32_t* slots) {
    int count = -1;
    for (char* word = strtok(text, " "); word && count < kMostArguments; word = strtok(nullptr, " ")) {
        if (count < 0) *hash = (uint32_t)strtoul(word, nullptr, 16);
        else if (word[0] == 's') slots[count] = BridgeSlotHandle((uint32_t)strtoul(word + 1, nullptr, 10));
        else if (word[0] == 't') slots[count] = ScriptText(word + 1);
        else slots[count] = word[0] == 'f' ? CommandSlot((float)atof(word + 1)) : (uint32_t)strtoul(word, nullptr, 0);
        ++count;
    }
    return count;
}

// Calls a command `times` times in a row and logs how long one call took (for the cost of the game's sight tests).
void TimeCommand(void* thread, uint32_t hash, const uint32_t* slots, int count, int times) {
    LARGE_INTEGER frequency, start, end;
    QueryPerformanceFrequency(&frequency);
    CommandResult got;
    double longest = 0;
    QueryPerformanceCounter(&start);
    for (int i = 0; i < times; ++i) {
        LARGE_INTEGER before, after;
        QueryPerformanceCounter(&before);
        got = CallCommand(thread, hash, slots, count);
        QueryPerformanceCounter(&after);
        longest = std::max(longest, (double)(after.QuadPart - before.QuadPart));
        if (!got.ok) break;
    }
    QueryPerformanceCounter(&end);
    const double perMs = (double)frequency.QuadPart / 1000.0;
    Log("peek: time %08X with %d argument(s), %d time(s): %s; %.4f ms a call, longest %.4f ms; last result %08X (%d, %.3f)", (unsigned)hash, count, times,
        got.ok ? "called" : "not a command", (double)(end.QuadPart - start.QuadPart) / perMs / times, longest / perMs, (unsigned)got.slot[0], got.Int(),
        got.Float());
}

void Line(void* thread, char* line) {
    while (*line == ' ') ++line;
    size_t length = strlen(line);
    while (length && (line[length - 1] == '\r' || line[length - 1] == ' ')) line[--length] = 0;
    if (!*line) return;
    if (!strncmp(line, "ui ", 3)) {
        if (UiPiece(thread, line + 3)) return;
        if (thread) Ui(thread, line + 3);
        else Log("peek: '%s' needs a running match", line);
        return;
    }
    if (!strncmp(line, "say ", 4)) {  // "say <name> <text>": a line in the game's chat window (chat.h)
        char name[32] = "";
        int used = 0;
        if (sscanf(line + 4, "%31s %n", name, &used) == 1 && line[4 + used])
            Log("peek: say '%s' as %s: %s", line + 4 + used, name, ChatSay(name, line + 4 + used, false, 10) ? "done" : "no chat window, or not as researched");
        return;
    }
    if (!strncmp(line, "call ", 5)) {  // "call <command hash, hex> <argument>...": a script command; "f1.5" is a float
        if (!thread) {
            Log("peek: '%s' needs a running match", line);
            return;
        }
        uint32_t slots[kMostArguments] = {};
        uint32_t hash = 0;
        const int count = CommandWords(line + 5, &hash, slots);
        if (count < 0) return;
        const CommandResult got = CallCommand(thread, hash, slots, count);
        Log("peek: call %08X with %d argument(s): %s, result %08X %08X %08X (%d, %.3f)", (unsigned)hash, count, got.ok ? "called" : "not a command",
            (unsigned)got.slot[0], (unsigned)got.slot[1], (unsigned)got.slot[2], got.Int(), got.Float());
        return;
    }
    if (!strncmp(line, "time ", 5)) {  // "time <times> <command hash, hex> <argument>...": as "call", that many times, timed
        if (!thread) {
            Log("peek: '%s' needs a running match", line);
            return;
        }
        char* rest = line + 5;
        const int times = std::max(1, std::min(kMostTimedCalls, (int)strtol(rest, &rest, 10)));
        uint32_t slots[kMostArguments] = {};
        uint32_t hash = 0;
        const int count = CommandWords(rest, &hash, slots);
        if (count < 0) return;
        TimeCommand(thread, hash, slots, count, times);
        return;
    }
    if (!strncmp(line, "has ", 4)) {  // "has <command name or 0x hash>...": whether the game has these script commands
        for (char* word = strtok(line + 4, " "); word; word = strtok(nullptr, " ")) {
            const bool hex = word[0] == '0' && (word[1] == 'x' || word[1] == 'X');
            const uint32_t hash = hex ? (uint32_t)strtoul(word + 2, nullptr, 16) : PieceNameHash(word);
            const uintptr_t handler = (uintptr_t)(void*)NativeHandler(hash), exe = (uintptr_t)GetModuleHandleW(nullptr);
            if (handler) Log("peek: has %s (%08X): yes, at exe+%X", word, (unsigned)hash, (unsigned)(handler - exe));
            else Log("peek: has %s (%08X): no", word, (unsigned)hash);
        }
        return;
    }
    if (!strncmp(line, "probes", 6)) {  // "probes [count] [radius] [x y z]": the game's ground probe, timed (around the human)
        if (!thread) {
            Log("peek: '%s' needs a running match", line);
            return;
        }
        int count = 200;
        float radius = 20, x = 0, y = 0, z = 0;
        const int read = sscanf(line + 6, "%d %f %f %f %f", &count, &radius, &x, &y, &z);
        if (read < 5) {
            const CommandResult at = Call(thread, kGetPedCoords, Call(thread, kGetPlayerPed, Call(thread, kGetPlayerId).Int()).Int());
            x = at.Float(0);
            y = at.Float(1);
            z = at.Float(2) + 20.0f;
        }
        SurveyTimeProbes(x, y, z, radius, count);
        return;
    }
    if (!strncmp(line, "line ", 5)) {  // "line x0 y0 z0 x1 y1 z1 [types]": the game's line probe (worldprobe.h)
        if (!thread) {
            Log("peek: '%s' needs a running match", line);
            return;
        }
        float from[3], to[3];
        unsigned types = kProbeLevel;
        if (sscanf(line + 5, "%f %f %f %f %f %f %u", &from[0], &from[1], &from[2], &to[0], &to[1], &to[2], &types) < 6) {
            Log("peek: line needs x0 y0 z0 x1 y1 z1");
            return;
        }
        LineProbeShow(from, to, types);
        return;
    }
    if (!strncmp(line, "walls", 5)) {  // "walls [n] [length] [types] [x y z]": n level lines all round (the human's chest)
        if (!thread) {
            Log("peek: '%s' needs a running match", line);
            return;
        }
        int count = 16;
        float length = 10, x = 0, y = 0, z = 0;
        unsigned types = kProbeLevel;
        if (sscanf(line + 5, "%d %f %u %f %f %f", &count, &length, &types, &x, &y, &z) < 6) {
            const CommandResult at = Call(thread, kGetPedCoords, Call(thread, kGetPlayerPed, Call(thread, kGetPlayerId).Int()).Int());
            x = at.Float(0);
            y = at.Float(1);
            z = at.Float(2) + 0.5f;  // (a body's coordinates are its middle, about 1 m over its feet)
        }
        WallRing(x, y, z, count, length, types);
        return;
    }
    if (!strncmp(line, "survey", 6)) {  // "survey <x0> <y0> <x1> <y1> [step] [top] [bottom]" or "survey stop" (survey.h)
        if (!strncmp(line + 6, " stop", 5)) {
            SurveyStop("asked to stop", g_now);
            return;
        }
        SurveyBox box;
        box.ztop = 60.0f;
        box.zbottom = -20.0f;
        if (sscanf(line + 6, "%f %f %f %f %f %f %f", &box.x0, &box.y0, &box.x1, &box.y1, &box.step, &box.ztop, &box.zbottom) < 4) {
            Log("peek: '%s' needs at least x0 y0 x1 y1", line);
            return;
        }
        SurveyStart(box, thread ? Call(thread, kGetIndexOfCurrentLevel).Int() : -1, g_now);
        return;
    }
    if (!strncmp(line, "dodge ", 6)) {  // "dodge <bot slot> [0|1] [number] [number] [force]": the game's shootdodge task for that bot
        unsigned slot = 0, flag = 1;
        float a = 0, b = 0;
        sscanf(line + 6, "%u %u %f %f", &slot, &flag, &a, &b);
        SquadLabDodge(thread, slot, flag != 0, a, b, strstr(line + 6, "force") != nullptr, g_now);
        return;
    }
    if (!strncmp(line, "follow ", 7)) {  // "follow <bot slot>": that bot gets no orders for 5 s and its body is logged
        SquadLabFollow((uint32_t)strtoul(line + 7, nullptr, 10), g_now);
        return;
    }
    if (!strncmp(line, "raise ", 6)) {  // "raise <event id, hex> <argument>...": one of the mode script's events (bridge.h)
        uint32_t slots[8] = {};
        int count = -1;
        uint32_t eventId = 0;
        for (char* word = strtok(line + 6, " "); word && count < 8; word = strtok(nullptr, " ")) {
            if (count < 0) eventId = (uint32_t)strtoul(word, nullptr, 16);
            else slots[count] = word[0] == 'f' ? CommandSlot((float)atof(word + 1)) : (uint32_t)strtoul(word, nullptr, 0);
            ++count;
        }
        if (count >= 0) Log("peek: raise event %08X with %d argument(s): %s", (unsigned)eventId, count, thread && BridgeRaise(eventId, slots, (uint32_t)count) ? "raised" : "not raised");
        return;
    }
    if (!strcmp(line, "pickups")) {  // the pick-ups that lie in the world (gangwars.h)
        PickupsLog();
        return;
    }
    if (!strncmp(line, "node ", 5)) {  // "node <number>": where that node of the level data is
        const int node = (int)strtol(line + 5, nullptr, 0);
        Place place;
        const bool has = NodePlace(node, &place);
        Log("peek: node %d %s (%.1f, %.1f, %.1f), radius %.1f", node, has ? "is at" : "has no place", place.x, place.y, place.z, NodeRadius(node));
        return;
    }
    if (!strncmp(line, "take ", 5)) {  // "take <bot slot>": the bot takes the nearest bag on the ground, wherever it is
        const uint32_t botSlot = (uint32_t)strtoul(line + 5, nullptr, 10);
        GroundBag bags[8];
        const int count = GroundBags(bags, 8);
        uint8_t* body = BridgeBody(botSlot);
        Log("peek: take: %d bag(s) on the ground, bot body %p: %s", count, body, count > 0 && body && TakeBag(bags[0].object, body) ? "taken" : "not taken");
        return;
    }
    if (!strcmp(line, "avatars")) {  // the game's avatar slots (looks.h)
        LooksLog();
        return;
    }
    if (!strncmp(line, "look ", 5) || !strncmp(line, "lookgo ", 7)) {  // "look <bot slot> <avatar slot hash, hex> [sex]", then "lookgo <bot slot>"
        const bool go = line[4] == 'g';
        char* rest = line + (go ? 7 : 5);
        const uint32_t botSlot = (uint32_t)strtoul(rest, &rest, 10);
        if (go) {
            LookGo(botSlot);
        } else if (!thread) {
            Log("peek: '%s' needs a running match", line);
        } else {
            const uint32_t hash = (uint32_t)strtoul(rest, &rest, 16);
            LookAsk(thread, botSlot, hash, *rest ? (int)strtol(rest, nullptr, 10) : -1);
        }
        return;
    }
    if (!strncmp(line, "poke ", 5)) {
        Poke(line + 5, line);
        return;
    }
    if (!strncmp(line, "find ", 5)) {
        static char text[64];
        snprintf(text, sizeof text, "%s", line + 5);
        Find((const uint8_t*)text, strlen(text), text);
        return;
    }
    if (!strncmp(line, "findi ", 6)) {
        FindNumber((int32_t)strtol(line + 6, nullptr, 0));
        return;
    }
    if (!strncmp(line, "refind ", 7)) {
        RefindNumber((int32_t)strtol(line + 7, nullptr, 0));
        return;
    }
    if (!strncmp(line, "findw ", 6)) {  // the text as the game keeps shown text: two bytes a letter
        static char16_t wide[64];
        size_t length = 0;
        for (const char* p = line + 6; *p && length < 63; ++p) wide[length++] = (char16_t)(uint8_t)*p;
        Find((const uint8_t*)wide, length * 2, line + 6);
        return;
    }
    if (!strncmp(line, "findp ", 6)) {
        const char* text = line + 6;
        static uint32_t at;
        if (!Where(text, &at)) {
            Log("peek: '%s' leads nowhere", line);
            return;
        }
        char shown[24];
        snprintf(shown, sizeof shown, "pointer to %08X", at);
        Find((const uint8_t*)&at, sizeof at, shown);
        return;
    }
    const char* text = line;
    uint32_t at = 0;
    if (!Where(text, &at)) {
        Log("peek: '%s' leads nowhere", line);
        return;
    }
    Log("peek: %s", line);
    Dump(at, (int)strtol(text, nullptr, 16));
}

}  // namespace

void PeekWork(void* thread, unsigned long nowMs) {
    static unsigned long lastLook = 0;
    g_now = nowMs;
    SurveyStep(thread, nowMs);
    if (nowMs - lastLook < kLookEveryMs) return;
    lastLook = nowMs;
    if (!LabOption("peek")) return;
    wchar_t path[MAX_PATH];
    LogicFile(L"MP3Kex.peek", path);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    static char text[2048];
    DWORD got = 0;
    ReadFile(file, text, sizeof text - 1, &got, nullptr);
    CloseHandle(file);
    DeleteFileW(path);
    text[got] = 0;
    for (char* line = text; line;) {
        char* next = strchr(line, '\n');
        if (next) *next++ = 0;
        Line(thread, line);
        line = next;
    }
}

}  // namespace kex
