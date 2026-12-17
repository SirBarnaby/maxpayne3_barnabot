#include "board.h"

#include <windows.h>

#include <cstdint>
#include <cstring>

#include "bridge.h"
#include "gamecode.h"
#include "lab.h"
#include "log.h"
#include "perf.h"
#include "natives.h"
#include "peek.h"
#include "scripttick.h"
#include "squad.h"

namespace kex {

namespace {

const uint32_t kHudScoreboardKillDeath = 0x61D1AF52;

// The scoreboard object, as the game's own code uses it (all checked against that code before use).
const int kShown = 0xF4, kDirty = 0x1C1, kKind = 0x1C4, kPlaces = 0x1E8, kPlaceBytes = 0x20, kRows = 0x3E8, kRowBytes = 0x28,
          kObjectBytes = 0x6B0;
const int kRowPlace = 1, kRowKills = 4, kRowAssists = 8, kRowDeaths = 0x14, kRowPoints = 0x18;
const uint8_t kRowUsed = 0x01, kRowDown = 0x04, kRowSecondTeam = 0x08, kRowNoBody = 0x10;
// A place on the screen: its name field, and inside that the text of the name and of the crew tag.
const int kPlaceName = 4, kNameRank = 0xD8, kNameText = 0xDC, kNameTag = 0xE0, kSetTextEntry = 0x5C / 4;
const int kRankNumber = 0xDC, kRankShown = 0xE4;  // inside the rank badge: its number piece, the rank it last showed
const uint32_t kBoardRows = 16;
// The scoreboard hangs under the screen object the game's scoreboard commands look it up in.
const int kHolderWord = 12, kQuickFirst = 0x80, kQuickSecond = 0x1A0, kScanFirst = 0x400, kScanSecond = 0x200;
const int kTableEntries = 1024, kMaxUpdateEntry = 256;
const unsigned long kLookEveryMs = 2000;

#if defined(_WIN32) && !defined(_WIN64)
using ObjectFn = void(__thiscall*)(uint8_t* self);
using TextFn = void(__thiscall*)(void* self, const char* text);
#define KEX_UPDATE_CALL __fastcall
#else
using ObjectFn = void (*)(uint8_t*);
using TextFn = void (*)(void*, const char*);
#define KEX_UPDATE_CALL
#endif

uint8_t* g_board = nullptr;          // the object that has our table, script thread
const uint32_t* g_gameTable = nullptr;
uint32_t* g_ourTable = nullptr;      // entry 0 of the copy (one word before it is copied too)
ObjectFn g_gameUpdate = nullptr, g_refresh = nullptr;
int g_updateEntry = -1;
unsigned long g_lastLook = 0;
bool g_unexpected = false, g_shownLogged = false, g_rankLogged = false;

uint32_t Word(const uint8_t* at) {
    uint32_t v = 0;
    memcpy(&v, at, sizeof v);
    return v;
}
uint8_t* Pointer(const uint8_t* at) { return (uint8_t*)(uintptr_t)Word(at); }

const uint8_t* CallTarget(const uint8_t* call) {
    int32_t rel = 0;
    memcpy(&rel, call + 1, sizeof rel);
    return call + 5 + rel;
}

bool Matches(const uint8_t* code, const char* pattern, size_t length) {
    return IsGameMemory(code, length) && FindPattern(code, code + length, pattern).first == code;
}

// The scoreboard's per-frame update: "when shown and set up: bring the rows in line with the players, then sort and
// draw them if anything changed". The two functions it calls are the ones named in the comment.
const char kUpdatePattern[] = "56 8B F1 80 BE F4 00 00 00 00 74 ? 83 BE C4 01 00 00 FF 74 ? E8 ? ? ? ? 8B CE E8 ? ? ? ?";
const size_t kUpdateBytes = 33;
const char kRefreshPattern[] = "81 EC C4 00 00 00 55 8B E9 80 BD C1 01 00 00 00";
const size_t kRefreshBytes = 16;

// Is `object` the scoreboard? Its method table must hold the update function at `entry`.
bool IsBoard(const uint8_t* object, int entry) {
    if (!object || ((uintptr_t)object & 3) || !IsReadableMemory(object, kObjectBytes)) return false;
    const uint8_t* table = Pointer(object);
    if (!table || ((uintptr_t)table & 3) || !IsGameMemory(table + entry * 4, 4)) return false;
    return Matches(Pointer(table + entry * 4), kUpdatePattern, kUpdateBytes);
}

// The scoreboard object, found from the game's own "set a row's kills and deaths" command: that command's code
// names the screen the scoreboard belongs to.
uint8_t* FindBoard() {
    auto handler = (const uint8_t*)NativeHandler(kHudScoreboardKillDeath);
    if (!handler) return nullptr;
    if (!Matches(handler, "8B 44 24 04 8B 40 0C 8B 50 08 8B 08 8B 40 04 52 50 51 E8", 19)) {
        g_unexpected = true;
        return nullptr;
    }
    const uint8_t* setter = CallTarget(handler + 18);
    if (!Matches(setter, "B9 ? ? ? ? E8 ? ? ? ? 85 C0", 12)) {
        g_unexpected = true;
        return nullptr;
    }
    const uint8_t* screenRef = Pointer(setter + 1);
    if (!IsReadableMemory(screenRef, 16)) return nullptr;
    const uint8_t* holder = Pointer(screenRef + kHolderWord);
    if (!holder || !IsReadableMemory(holder, kScanFirst)) return nullptr;

    // Where it was in the build this was written against, with the update at the entry it had there.
    const int knownEntry = g_updateEntry >= 0 ? g_updateEntry : 117;
    const uint8_t* quick = Pointer(holder + kQuickFirst);
    if (quick && !((uintptr_t)quick & 3) && IsReadableMemory(quick, kQuickSecond + 4)) {
        uint8_t* board = Pointer(quick + kQuickSecond);
        if (IsBoard(board, knownEntry)) {
            g_updateEntry = knownEntry;
            return board;
        }
    }
    return nullptr;
}

void SetText(void* field, const char* text) {
    if (!field || !IsReadableMemory(field, 4)) return;
    auto table = *(void***)field;
    if (!IsGameMemory(table + kSetTextEntry, sizeof(void*))) return;
    ((TextFn)table[kSetTextEntry])(field, text);
}

// Right after the scoreboard's own update, on the game's thread.
void AddBotRows(uint8_t* board) {
    if (!board[kShown] || Word(board + kKind) == 0xFFFFFFFFu) return;
    struct Shown {
        uint8_t* row;
        const char* name;
        int level;
        const char* crew;
        int team;
    } shown[kBoardRows];
    int count = 0;
    for (uint32_t slot = 1; slot < kBoardRows; ++slot) {
        BotScore score;
        if (!BridgeBotScore(slot, &score)) continue;
        // A row whose player number nobody has: the bot's own slot number when free, else the highest free one.
        uint8_t* row = nullptr;
        for (uint32_t tried = 0; tried <= kBoardRows && !row; ++tried) {
            uint32_t index = tried == 0 ? slot : kBoardRows - tried;
            uint8_t* candidate = board + kRows + index * kRowBytes;
            if (!(candidate[0] & (kRowUsed | kRowNoBody))) row = candidate;
        }
        if (!row) continue;
        row[0] = (uint8_t)((row[0] & ~(kRowDown | kRowSecondTeam)) | kRowUsed | (score.alive ? 0 : kRowDown) |
                           (score.team == 1 ? kRowSecondTeam : 0));
        memcpy(row + kRowKills, &score.kills, 4);
        memcpy(row + kRowAssists, &score.assists, 4);
        memcpy(row + kRowDeaths, &score.deaths, 4);
        memcpy(row + kRowPoints, &score.points, 4);
        shown[count++] = {row, score.name, SquadBotLevel(slot), SquadBotCrew(slot), score.team};
    }
    if (!count) return;
    board[kDirty] = 1;
    g_refresh(board);  // the game's own sort and draw
    // A page of one team (the final score page shows the teams one page each): then each team's rows count their
    // places from the top of that team's page, and two rows can hold the same place. Only the rows of the team on the
    // page are named; the page's team is the board's kind word, and the human's row tells it when that is not 0 or 1.
    int claims[kBoardRows] = {};
    bool perTeam = false;
    for (int i = 0; i < count; ++i) {
        const int place = (int8_t)shown[i].row[kRowPlace];
        if (place < 0 || place >= (int)kBoardRows) continue;
        ++claims[place];
        if (claims[place] > 1) perTeam = true;
    }
    const uint32_t kind = Word(board + kKind);
    const int pageTeam = perTeam ? (kind <= 1 ? (int)kind : -1) : -2;  // -2: one list for everybody
    static uint32_t loggedKind = 0xFFFFFFFEu;
    static bool loggedPerTeam = false;
    if (kind != loggedKind || perTeam != loggedPerTeam) {
        loggedKind = kind, loggedPerTeam = perTeam;
        Log("board: the scoreboard shows kind %u: %s", (unsigned)kind,
            perTeam ? (pageTeam >= 0 ? "one team a page, the bots of that team are named" : "one team a page, of a kind not known: no bot is named")
                    : "one list for everybody");
    }
    for (int i = 0; i < count; ++i) {
        int place = (int8_t)shown[i].row[kRowPlace];
        if (place < 0 || place >= (int)kBoardRows) continue;
        if (pageTeam != -2 && shown[i].team != pageTeam) continue;
        uint8_t* name = Pointer(board + kPlaces + place * kPlaceBytes + kPlaceName);
        if (!name || !IsReadableMemory(name, kNameTag + 4)) continue;
        if (!Word(name + kNameRank) || !Word(name + kNameText) || !Word(name + kNameTag)) continue;
        SetText(Pointer(name + kNameText), shown[i].name);
        SetText(Pointer(name + kNameTag), shown[i].crew);
        // The bot's level, where a player's rank stands. That piece is the game's rank badge: it keeps its number as a
        // text piece of its own (the same kind as the name's) and remembers the rank it last showed, so the game
        // skips a rank it thinks is on screen already: that memory is cleared, and a player's rank is written again
        // when a player takes this place.
        uint8_t* rank = Pointer(name + kNameRank);
        uint8_t* text = Pointer(name + kNameText);
        uint8_t* number = IsReadableMemory(rank, kRankShown + 4) ? Pointer(rank + kRankNumber) : nullptr;
        const bool takesText = IsReadableMemory(number, 4) && IsReadableMemory(text, 4) && Word(number) == Word(text);
        if (takesText && shown[i].level > 0 && !LabOption("nolevels")) {
            char level[8];
            wsprintfA(level, "%d", shown[i].level);
            SetText(number, level);
            WriteMemory(rank + kRankShown, int32_t{0});
        }
        if (!g_rankLogged) {
            g_rankLogged = true;
            Log("board: the rank badge of a row %s (the badge's method table %08X, its number's %08X, the name's %08X)",
                takesText ? "has a number piece: bots show their level there" : "has no number piece of the known kind: bots show no level",
                IsReadableMemory(rank, 4) ? (unsigned)Word(rank) : 0u, IsReadableMemory(number, 4) ? (unsigned)Word(number) : 0u,
                IsReadableMemory(text, 4) ? (unsigned)Word(text) : 0u);
        }
    }
    if (!g_shownLogged) {
        g_shownLogged = true;
        Log("board: %d bot row(s) drawn on the scoreboard", count);
    }
}

void KEX_UPDATE_CALL UpdateWrapper(uint8_t* board
#if defined(_WIN32) && !defined(_WIN64)
                                   , void* /*edx*/
#endif
) {
    g_gameUpdate(board);
    AddBotRows(board);
}

bool OursStill() { return g_board && IsReadableMemory(g_board, kObjectBytes) && Pointer(g_board) == (uint8_t*)g_ourTable; }

void Hook(uint8_t* board) {
    auto table = (const uint32_t*)Pointer(board);
    if (!IsReadableMemory(table - 1, (kTableEntries + 1) * 4)) return;
    const uint8_t* update = (const uint8_t*)(uintptr_t)table[g_updateEntry];
    const uint8_t* refresh = CallTarget(update + 28);
    if (!Matches(refresh, kRefreshPattern, kRefreshBytes)) {
        g_unexpected = true;
        return;
    }
    if (!g_ourTable) {
        auto copy = (uint32_t*)HeapAlloc(GetProcessHeap(), 0, (kTableEntries + 1) * 4);
        if (!copy) return;
        g_ourTable = copy + 1;
    }
    memcpy(g_ourTable - 1, table - 1, (kTableEntries + 1) * 4);
    g_ourTable[g_updateEntry] = (uint32_t)(uintptr_t)&UpdateWrapper;
    g_gameTable = table;
    g_gameUpdate = (ObjectFn)update;
    g_refresh = (ObjectFn)refresh;
    if (!WriteMemory(board, (uint32_t)(uintptr_t)g_ourTable)) return;
    g_board = board;
    Log("board: scoreboard %p found; its update (method %d) now also draws bot rows", board, g_updateEntry);
}

}  // namespace

void BoardWork(unsigned long now) {
    PerfScope perfScope(PerfPart::Board);
    if (g_unexpected || LabOption("noboard")) return;
    if (now - g_lastLook < kLookEveryMs) return;
    g_lastLook = now;
    if (OursStill()) return;
    if (g_board) {
        Log("board: the scoreboard is gone");
        g_board = nullptr;
        g_shownLogged = false;
    }
    bool anyBot = false;
    for (uint32_t slot = 1; slot < kBoardRows && !anyBot; ++slot) {
        BotScore score;
        anyBot = BridgeBotScore(slot, &score);
    }
    if (!anyBot) return;
    uint8_t* board = FindBoard();
    if (g_unexpected) Log("board: the game's scoreboard code does not look as expected; bots stay off the scoreboard");
    if (board) Hook(board);
}

void BoardStop() {
    if (OursStill()) {
        WriteMemory(g_board, (uint32_t)(uintptr_t)g_gameTable);
        Log("board: the scoreboard has its own method table back");
    }
    g_board = nullptr;
}

}  // namespace kex
