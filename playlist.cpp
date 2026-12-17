#include "playlist.h"

#include <windows.h>

#include <cstdint>
#include <cstring>

#include "gamecode.h"
#include "gamedata.h"
#include "lab.h"
#include "log.h"
#include "netwatch.h"

namespace kex {

namespace {

// The manager's playlists: an array of records (pointer, 16-bit count, 16-bit room), researched build.
const int kManagerLists = 0x6698, kManagerListCount = 0x669C, kManagerListRoom = 0x669E;
const int kListBytes = 0xA0;
// A playlist record. Its texts are the game's own strings: pointer, 16-bit length, 16-bit room (bytes kept).
const int kListName = 0x04, kListDescription = 0x58;
const int kListMatchRoom = 0x32;
const int kListMaxPlayers = 0x3C, kListMinToStart = 0x40, kListContent = 0x44, kListShownAlways = 0x6A;
// A match of a list: its map name key, its line under the picture ("~a~" takes the map's own line), the map's line,
// and the map's picture.
const int kMatchMapName = 0x04, kMatchTypeLine = 0x14, kMatchMapLine = 0x1C, kMatchPicture = 0x24;
const int kMaxValues = (kMatchValueCount - kMatchValues) / 4;  // 24

struct Map {
    const char* name;     // "PLN_DM_NYA": the map's name in the game's playlists
    const char* line;     // the map's own line
    const char* picture;  // the map's picture in the game's playlists
    const char* shown;    // for the log
};
// LOCATION choice 0 and 1 of the COOP game mode (the game starts level 129 and 130 for them).
const Map kMaps[2] = {
    {"PLN_DM_NYA", "ALLEYS_DESC", "map_alleys_fullmap", "Hoboken Alleys"},
    // (Not "map_marina_fullmap": its picture is not loaded with these lists and the lobby showed a white box over the
    // players, owner 2026-12-05, lab r325. The docks' picture of the very lists DMW is made from.)
    {"PLN_DM_DKS", "MARINA_DESC", "map_marina_a", "Tiete River Docks"},
};
const char kName[] = "PL_DMW";           // "DEAD MEN WALKING"
const char kDescription[] = "PL_DESC_55";  // "Take on gangs as Max and Passos (co-op)"
const char kTypeLine[] = "COOP_DESC";     // "Max and Passos stand their ground ~a~"
// The hidden playlists that become Dead Men Walking, and the list each one sits in.
struct Target {
    const char* name;
    const char* list;
};
const Target kTargets[2] = {{"PL_DM_TL", "Soft Lock"}, {"PL_DM_TF", "Free Aim"}};

bool g_knownBuild = false;
bool g_off = false;
uint32_t g_doneArray = 0;  // the playlist array the work was done for
uint32_t g_triedArray = 0;
int g_tries = 0;           // looks at an array whose COOP template is not (yet) as researched
DWORD g_lastLook = 0;

struct Text {
    uint32_t data = 0;
    uint16_t length = 0, room = 0;
};

bool ReadText(const uint8_t* at, Text* text) {
    return ReadMemory(at, &text->data) && ReadMemory(at + 4, &text->length) && ReadMemory(at + 6, &text->room);
}

// True when the game's string at `at` holds exactly `want`.
bool TextIs(const uint8_t* at, const char* want) {
    Text text;
    const size_t length = strlen(want);
    if (!ReadText(at, &text) || text.length != length || !text.data || !IsReadableMemory((const void*)(uintptr_t)text.data, length)) return false;
    return memcmp((const void*)(uintptr_t)text.data, want, length) == 0;
}

// True when the game's string at `at` has room for `want` (and its closing zero) in its own bytes.
bool TextFits(const uint8_t* at, const char* want) {
    Text text;
    const size_t length = strlen(want);
    return ReadText(at, &text) && text.data && text.room > length && IsWritableMemory((void*)(uintptr_t)text.data, length + 1) &&
           IsWritableMemory((void*)(at + 4), 2);
}

void SetText(uint8_t* at, const char* want) {
    Text text;
    if (!TextFits(at, want) || !ReadText(at, &text)) return;
    const size_t length = strlen(want);
    memcpy((void*)(uintptr_t)text.data, want, length + 1);
    WriteMemory(at + 4, (uint16_t)length);
}

// The record with this name among the manager's playlists, or null.
uint8_t* FindList(uint8_t* lists, int count, const char* name) {
    for (int i = 0; i < count; ++i) {
        uint8_t* record = lists + i * kListBytes;
        if (TextIs(record + kListName, name)) return record;
    }
    return nullptr;
}

// The COOP game mode's first option must be its map (LOCATION, two choices) for the values written below.
bool CoopFirstOptionIsMap(uint32_t manager) {
    uint32_t modes = 0, options = 0;
    uint16_t modeCount = 0, optionCount = 0, choices = 0;
    auto at = (const uint8_t*)(uintptr_t)manager;
    if (!ReadMemory(at + kManagerModes, &modes) || !ReadMemory(at + kManagerModeCount, &modeCount) || modeCount <= kGameModeCoop) return false;
    auto mode = (const uint8_t*)(uintptr_t)(modes + kGameModeCoop * kModeBytes);
    if (!ReadMemory(mode + kModeOptions, &options) || !ReadMemory(mode + kModeOptionCount, &optionCount) || !options || optionCount < 1) return false;
    auto option = (const uint8_t*)(uintptr_t)options;
    return ReadMemory(option + kOptionChoiceCount, &choices) && choices == 2;
}

// Everything a target needs before anything is written to it.
bool TargetFits(uint8_t* record, uint32_t matchTable) {
    uint32_t matches = 0, table = 0;
    uint16_t count = 0, room = 0;
    if (!ReadMemory(record + kListMatches, &matches) || !ReadMemory(record + kListMatchCount, &count) || !ReadMemory(record + kListMatchRoom, &room)) return false;
    if (!matches || count < 2 || room < 2 || !IsWritableMemory((void*)(uintptr_t)matches, 2 * kMatchBytes)) return false;
    if (!IsWritableMemory(record, kListBytes)) return false;
    if (!TextFits(record + kListName, kName) || !TextFits(record + kListDescription, kDescription)) return false;
    for (int i = 0; i < 2; ++i) {
        uint8_t* match = (uint8_t*)(uintptr_t)(matches + i * kMatchBytes);
        if (!ReadMemory(match, &table) || table != matchTable) return false;  // a match of the same kind as the template's
        if (!TextFits(match + kMatchMapName, kMaps[i].name) || !TextFits(match + kMatchTypeLine, kTypeLine) ||
            !TextFits(match + kMatchMapLine, kMaps[i].line) || !TextFits(match + kMatchPicture, kMaps[i].picture)) {
            return false;
        }
    }
    return true;
}

void MakeDeadMenWalking(uint8_t* record, const uint8_t* coopMatch, const Target& target) {
    uint32_t matches = 0, valueCount = 0, mode = 0;
    ReadMemory(record + kListMatches, &matches);
    ReadMemory(coopMatch + kMatchValueCount, &valueCount);
    ReadMemory(coopMatch + kMatchMode, &mode);
    // (Read again from the game's memory: the caller's checks no longer hold if the game changed it in between.)
    if (!matches || valueCount > (uint32_t)kMaxValues) return;
    // The two matches first, while the list is still hidden.
    for (int i = 0; i < 2; ++i) {
        uint8_t* match = (uint8_t*)(uintptr_t)(matches + i * kMatchBytes);
        uint32_t values[kMaxValues] = {};
        memcpy(values, coopMatch + kMatchValues, valueCount * 4);
        values[0] = (uint32_t)i;  // LOCATION
        memcpy(match + kMatchValues, values, sizeof values);
        WriteMemory(match + kMatchValueCount, valueCount);
        WriteMemory(match + kMatchMode, mode);
        SetText(match + kMatchMapName, kMaps[i].name);
        SetText(match + kMatchTypeLine, kTypeLine);
        SetText(match + kMatchMapLine, kMaps[i].line);
        SetText(match + kMatchPicture, kMaps[i].picture);
    }
    WriteMemory(record + kListMatchCount, (uint16_t)2);
    WriteMemory(record + kListMinPlayers, (uint32_t)1);
    WriteMemory(record + kListMinToStart, (uint32_t)1);
    WriteMemory(record + kListContent, (uint32_t)0);  // no download needed (the COOP template's own value)
    SetText(record + kListDescription, kDescription);
    SetText(record + kListName, kName);
    WriteMemory(record + kListShownAlways, (uint8_t)1);  // last: from here on the list code shows it
    uint32_t maxPlayers = 0;
    ReadMemory(record + kListMaxPlayers, &maxPlayers);
    Log("playlist: Dead Men Walking is in the LAN list of modes (%s), made from the game's hidden list %s: %s and %s, %u option values each, "
        "game mode %u",
        target.list, target.name, kMaps[0].shown, kMaps[1].shown, valueCount, mode);
}

void Work() {
    const uint32_t manager = GameModeManager();
    if (!manager) return;
    auto at = (const uint8_t*)(uintptr_t)manager;
    uint32_t array = 0;
    uint16_t count = 0, room = 0;
    if (!ReadMemory(at + kManagerLists, &array) || !ReadMemory(at + kManagerListCount, &count) || !ReadMemory(at + kManagerListRoom, &room)) return;
    if (!array || count < 5 || count > 64 || count > room || array == g_doneArray) return;
    auto lists = (uint8_t*)(uintptr_t)array;
    if (!IsReadableMemory(lists, count * kListBytes)) return;
    // The template: COOP, one match, game mode COOP, at most 24 values.
    uint8_t* coop = FindList(lists, count, "COOP");
    uint32_t coopMatches = 0, valueCount = 0, mode = 0, matchTable = 0;
    uint16_t coopCount = 0;
    const uint8_t* coopMatch = nullptr;
    if (coop && ReadMemory(coop + kListMatches, &coopMatches) && ReadMemory(coop + kListMatchCount, &coopCount) && coopCount == 1 && coopMatches &&
        IsReadableMemory((const void*)(uintptr_t)coopMatches, kMatchBytes)) {
        coopMatch = (const uint8_t*)(uintptr_t)coopMatches;
    }
    if (!coopMatch || !ReadMemory(coopMatch + kMatchValueCount, &valueCount) || !ReadMemory(coopMatch + kMatchMode, &mode) ||
        !ReadMemory(coopMatch, &matchTable) || mode != (uint32_t)kGameModeCoop || valueCount < 1 || valueCount > (uint32_t)kMaxValues) {
        // (The records may still be filling in: looked at again for half a minute.)
        if (array != g_triedArray) {
            g_triedArray = array;
            g_tries = 0;
        }
        if (++g_tries < 30) return;
        g_doneArray = array;
        Log("playlist: the game's COOP template is not as researched (%d playlists); Dead Men Walking stays out of the LAN list", count);
        return;
    }
    g_doneArray = array;  // from here on looked at once per array, whatever the outcome
    if (!CoopFirstOptionIsMap(manager)) {
        Log("playlist: the COOP game mode's first option is not its map with two choices; Dead Men Walking stays out of the LAN list");
        return;
    }
    int made = 0;
    for (const Target& target : kTargets) {
        uint8_t* record = FindList(lists, count, target.name);
        if (!record) continue;
        if (!TargetFits(record, matchTable)) {
            Log("playlist: the hidden list %s is not as researched; left alone", target.name);
            continue;
        }
        MakeDeadMenWalking(record, coopMatch, target);
        ++made;
    }
    if (!made) Log("playlist: no hidden list to make Dead Men Walking from (%d playlists); it stays out of the LAN list", count);
}

}  // namespace

void PlaylistInit(bool knownBuild) {
    g_knownBuild = knownBuild;
    g_off = LabOption("nodmwlist");
    if (g_off) Log("lab: Dead Men Walking is left out of the LAN list (lab word nodmwlist)");
}

void PlaylistTick() {
    if (!g_knownBuild || g_off || NetWatchEstablishedCount() > 0) return;
    const DWORD now = GetTickCount();
    if (now - g_lastLook < 1000) return;
    g_lastLook = now;
    Work();
}

}  // namespace kex
