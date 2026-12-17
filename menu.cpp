#include "menu.h"

#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "banter.h"
#include "bridge.h"
#include "command.h"
#include "gamecode.h"
#include "gamedata.h"
#include "lab.h"
#include "perf.h"
#include "log.h"
#include "natives.h"
#include "offline.h"
#include "peek.h"
#include "scripttick.h"
#include "settings.h"
#include "squad.h"
#include "unlock.h"
#include "tour.h"

namespace kex {

namespace {

const uint32_t kWait = 0x7715C03B;  // the script command WAIT
const DWORD kWorkEveryMs = 100, kWorkEveryMsOnScreen = 15;
const DWORD kMatchOverQuietMs = 3000, kMatchGoneQuietMs = 60000;
// The MATCH SETTINGS screen: its table of rows. A row is four words: the list item, the combo, the option, a mark.
const int kTableRows = 0x170, kRowBytes = 0x10, kMostRows = 24;
const int kRowItem = 0, kRowCombo = 4, kRowOption = 8;
// A list item: its name, and the text piece inside it that shows the row's title (named "<item>:Text").
const int kPieceName = 4, kPieceNameRoom = 64, kItemText = 0xE0;
const int kMostModes = 32;

// The bot rows. On the screen there are nine places for them: BOT COUNT, BOT DIFFICULTY, the page row BOT OPTIONS
// and six rows of the page it shows (PLAY, CHARACTER, MATCH). In each game mode the nine places are carried by the
// first nine of these hidden options of the game that the mode has (Deathmatch: 6, 37, 19, 15, 5, 18, 22, 45, 46;
// Team Deathmatch: 37, 19, 12, 15, ...; Gang Wars: 6, 37, 19, 12, 5, ...). The first four stand next to each other in
// the mode's list of options; the fifth and sixth come after the game's own HEALTH row, the last three after its NAME
// TAGS row.
// DEBUG_BLIPS, MP_BOT, JIP_ALLOWED, TEAMCHAT, TIMEOFDAY, BT_FRIENDLY_TRANSMIT, SHOOT_DODGE_MODE, FALLING_DAMAGE, SOCIALCLUB, XP_BONUSMULTIPLIER
const int kCarriers[] = {6, 37, 19, 12, 15, 5, 18, 22, 45, 46};
struct Row {
    const char* title;
    int choices;
    // A choice's text: a key of the game's text table, or (`raw`) text shown as written; null: the number itself.
    const char* (*text)(int choice, bool* raw);
};
const char* BotCountText(int choice, bool*) { return choice == 0 ? "MO_NONE" : nullptr; }
// (The order of SkillChoice in settings.h: rising, then mixed, then Match Me.)
const char* SkillText(int choice, bool* raw) {
    static const char* const kWords[kSkillChoices] = {"Fugitive", "Hard-Boiled", "Dead on Arrival", "Hardcore", "Old School", "New York Minute", "Mixed", "Match Me"};
    *raw = true;
    return kWords[choice];
}
// (Written out, not the game's "Off"/"On" keys: the row's own choices must be told from those of the game's option.)
const char* OffOnText(int choice, bool* raw) {
    *raw = true;
    return choice ? "On" : "Off";
}
const char* TemperText(int choice, bool* raw) {
    static const char* const kWords[] = {"Calm", "Normal", "Hot-headed"};
    *raw = true;
    return kWords[choice];
}
const char* ToneText(int choice, bool* raw) {
    *raw = true;
    return choice ? "Salty" : "Clean";
}
const char* FocusText(int choice, bool* raw) {
    static const char* const kWords[] = {"Low", "Normal", "High"};
    *raw = true;
    return kWords[choice];
}
const char* PageText(int choice, bool* raw) {
    static const char* const kWords[] = {"Play", "Character", "Match"};
    *raw = true;
    return kWords[choice];
}
// (The order of KindsChoice in settings.h.)
const char* KindsText(int choice, bool* raw) {
    static const char* const kWords[kKindsChoices] = {"Mixed", "Plain", "Rushers", "Marksmen", "Flankers", "Anchors", "Brawlers", "Objective"};
    *raw = true;
    return kWords[choice];
}
const char* XpText(int choice, bool* raw) {
    static const char* const kWords[] = {"Off", "Normal", "By difficulty"};
    *raw = true;
    return kWords[choice];
}
// The rows: the three that are always there, then six per page. (Every title begins with the word BOT: the owner's
// rule of 2026-11-30.)
enum : int {
    kRowCount_, kRowSkill, kRowPage,
    kRowGrenades, kRowTeamwork, kRowTricks, kRowFocus, kRowBursts, kRowTaunts,
    kRowChat, kRowTone, kRowMood, kRowTemper, kRowRogue, kRowVendettas,
    kRowKinds, kRowEven, kRowXp, kRowRegulars, kRowCrews, kRowLobby,
};
const Row kRows[] = {
    {"BOT COUNT", 16, BotCountText},
    {"BOT DIFFICULTY", kSkillChoices, SkillText},
    {"BOT OPTIONS", 3, PageText},
    // Play
    {"BOT GRENADES", 2, OffOnText},
    {"BOT TEAMWORK", 2, OffOnText},
    {"BOT PRO TRICKS", 2, OffOnText},
    {"BOT ACTION FOCUS", 3, FocusText},
    {"BOT BURSTS", 2, OffOnText},
    {"BOT TAUNTS", 2, OffOnText},
    // Character
    {"BOT CHAT", 2, OffOnText},
    {"BOT CHAT TONE", 2, ToneText},
    {"BOT MOOD", 2, OffOnText},
    {"BOT TEMPER", 3, TemperText},
    {"BOT GOING ROGUE", 2, OffOnText},
    {"BOT VENDETTAS", 2, OffOnText},
    // Match
    {"BOT KINDS", kKindsChoices, KindsText},
    {"BOT EVEN TEAMS", 2, OffOnText},
    {"BOT XP FOR YOU", 3, XpText},
    {"BOT REGULARS", 2, OffOnText},
    {"BOT CREWS", 2, OffOnText},
    {"BOT LOBBY LIFE", 2, OffOnText},
};
const int kRowCount = sizeof kRows / sizeof kRows[0];
const int kPlaces = 9, kFixedPlaces = 3, kPerPage = 6, kPages = 3, kRowsNeeded = 4;  // (a game mode with carriers for fewer places still gets the first ones)
static_assert(kRowCount == kFixedPlaces + kPages * kPerPage, "every page has six rows");
int g_page = 0;  // the page shown (not saved: the screen opens on the page it showed last in this game)

// The row a place on the screen shows now.
int RowAt(int place) { return place < kFixedPlaces ? place : kFixedPlaces + g_page * kPerPage + (place - kFixedPlaces); }

std::atomic<NativeFn> g_gameWait{nullptr};
bool g_on = false;       // plugin thread
std::mutex g_lock;       // the work on the script thread against the switching off on the plugin thread
DWORD g_lastWork = 0, g_workEveryMs = kWorkEveryMs;

uint8_t* g_shown[kMostModes * kPlaces] = {};  // options whose "debug only" mark is off now
int g_shownRow[kMostModes * kPlaces] = {};    // and the place each carries
int g_shownCount = 0;
uint8_t* g_table = nullptr;       // the table of rows last worked on
bool g_rowOurs[kMostRows] = {};   // which of its rows were given a title and choices here
int g_seen[kRowCount] = {};       // the choice each row showed last (-1: not shown yet; see SeenReset)
int g_placeRow[kPlaces] = {};     // the row each place showed last (-1: none yet), so that a page change is no pick
bool g_seenReset = false;
// The game's own values of the carrying options in the match that is set up, as they were before the rows were touched.
const uint8_t* g_keptMatch = nullptr;
int32_t g_keptMode = -1, g_kept[kPlaces] = {};
bool g_said = false, g_saidOdd = false;

void SeenReset() {
    if (g_seenReset) return;
    g_seenReset = true;
    for (int& seen : g_seen) seen = -1;
    for (int& row : g_placeRow) row = -1;
}

int Wanted(int row) {
    const Settings& settings = SettingsNow();
    switch (row) {
        case kRowCount_: return settings.bots;
        case kRowSkill: return (int)settings.skill;
        case kRowPage: return g_page;
        case kRowGrenades: return (int)settings.grenades;
        case kRowTeamwork: return (int)settings.teamwork;
        case kRowTricks: return (int)settings.tricks;
        case kRowFocus: return (int)settings.focus;
        case kRowBursts: return (int)settings.bursts;
        case kRowTaunts: return (int)settings.taunts;
        case kRowChat: return (int)settings.chat;
        case kRowTone: return (int)settings.tone;
        case kRowMood: return (int)settings.mood;
        case kRowTemper: return (int)settings.temper;
        case kRowRogue: return (int)settings.rogue;
        case kRowVendettas: return (int)settings.vendettas;
        case kRowKinds: return (int)settings.kinds;
        case kRowEven: return (int)settings.even;
        case kRowXp: return (int)settings.xp;
        case kRowRegulars: return (int)settings.regulars;
        case kRowCrews: return (int)settings.crews;
        default: return (int)settings.lobby;
    }
}

void Chosen(int row, int choice) {
    if (row == kRowPage) {
        bool raw = false;
        g_page = choice;
        Log("menu: BOT OPTIONS shows the page %s", PageText(choice, &raw));
        return;
    }
    Settings settings = SettingsNow();
    const bool on = choice != 0;
    switch (row) {
        case kRowCount_: settings.bots = choice; break;
        case kRowSkill: settings.skill = (SkillChoice)choice; break;
        case kRowGrenades: settings.grenades = on; break;
        case kRowTeamwork: settings.teamwork = on; break;
        case kRowTricks: settings.tricks = on; break;
        case kRowFocus: settings.focus = (FocusChoice)choice; break;
        case kRowBursts: settings.bursts = on; break;
        case kRowTaunts: settings.taunts = on; break;
        case kRowChat: settings.chat = on; break;
        case kRowTone: settings.tone = (ToneChoice)choice; break;
        case kRowMood: settings.mood = on; break;
        case kRowTemper: settings.temper = (TemperChoice)choice; break;
        case kRowRogue: settings.rogue = on; break;
        case kRowVendettas: settings.vendettas = on; break;
        case kRowKinds: settings.kinds = (KindsChoice)choice; break;
        case kRowEven: settings.even = on; break;
        case kRowXp: settings.xp = (XpChoice)choice; break;
        case kRowRegulars: settings.regulars = on; break;
        case kRowCrews: settings.crews = on; break;
        default: settings.lobby = on; break;
    }
    SettingsSave(settings);
    Log("menu: %s set to choice %d in MATCH SETTINGS", kRows[row].title, choice);
}

void Odd(const char* what) {
    if (g_saidOdd) return;
    g_saidOdd = true;
    Log("menu: %s; the bot rows are left alone", what);
}

int RowOfOption(const uint8_t* option) {
    for (int i = 0; i < g_shownCount; ++i) {
        if (g_shown[i] == option) return g_shownRow[i];
    }
    return -1;
}

// The options that carry the places in this game mode, in the mode's own order, and the place of each in the mode's
// list (which is also the place of its value in a match). Returns how many (kRowsNeeded to kPlaces), or 0 for a
// mode without bots.
int Carriers(uint32_t manager, int mode, uint8_t** options, int* places) {
    int count = 0;
    for (int id : kCarriers) {
        int place = -1;
        uint8_t* option = ModeOption(manager, mode, id, &place);
        if (!option) continue;
        int at = count < kPlaces ? count : kPlaces - 1;
        if (count == kPlaces && place > places[at]) continue;  // (one too many: those that come first count)
        if (count < kPlaces) ++count;
        for (; at > 0 && places[at - 1] > place; --at) options[at] = options[at - 1], places[at] = places[at - 1];
        options[at] = option;
        places[at] = place;
    }
    return count >= kRowsNeeded ? count : 0;
}

// The "debug only" mark of the bot options, in every game mode: off in the host lobby of a LAN game, else on.
void MarkOptions(uint32_t manager, bool show) {
    if (!show) {
        for (int i = 0; i < g_shownCount; ++i) {
            uint8_t flags = 0;
            uint8_t* option = g_shown[i];
            if (ReadMemory(option + kOptionRenderFlags, &flags)) WriteMemory(option + kOptionRenderFlags, (uint8_t)(flags | kRenderDebugOnly));
        }
        if (g_shownCount) Log("menu: the bot options are marked debug only again (%d places)", g_shownCount);
        g_shownCount = 0;
        return;
    }
    uint16_t modes = 0;
    if (!ReadMemory((const uint8_t*)(uintptr_t)manager + kManagerModeCount, &modes) || modes > kMostModes) return;
    int found = 0;
    uint8_t* now[kMostModes * kPlaces] = {};
    int nowRow[kMostModes * kPlaces] = {};
    for (int mode = 0; mode < modes; ++mode) {
        uint8_t* options[kPlaces];
        int places[kPlaces];
        const int count = Carriers(manager, mode, options, places);
        for (int row = 0; row < count; ++row) {
            uint8_t flags = 0;
            if (!ReadMemory(options[row] + kOptionRenderFlags, &flags)) continue;
            if ((flags & kRenderDebugOnly) && !WriteMemory(options[row] + kOptionRenderFlags, (uint8_t)(flags & ~kRenderDebugOnly))) continue;
            nowRow[found] = row;
            now[found++] = options[row];
        }
    }
    if (found != g_shownCount) Log("menu: the bot options are shown in MATCH SETTINGS (%d places in %d game modes)", found, (int)modes);
    memcpy(g_shown, now, sizeof(uint8_t*) * found);
    memcpy(g_shownRow, nowRow, sizeof(int) * found);
    g_shownCount = found;
}

// The game works out how many players a list's match takes from the choices the match holds: every choice of an
// option carries the fewest and the most players it allows. A pick in a bot row is a choice its carrying option does
// not have, so the game read those two numbers from past the option's choices (seen in the owner's game: "needs 205
// to 0 players", and with at most 0 players the lobby shows no LAUNCH GAME). Once the match's values are the game's
// own again, its count is run again (the game's own function, checked byte by byte).
const uint32_t kListRecount = 0x8741B0;
const char kListRecountBytes[] = "83 EC 08 53 56 8B F1 8B 9E 88 00 00 00 69 DB 98 00 00 00 03 5E 2C 57 8B CB C7 46 38";
const int kListMaxPlayers = 0x3C, kMostPlayers = 16;
#if defined(_WIN32) && !defined(_WIN64)
using ListRecountFn = void(__thiscall*)(uint8_t* self);
#else
using ListRecountFn = void (*)(uint8_t*);
#endif

void Recount(uint32_t list, bool valuesPutBack) {
    uint8_t* at = (uint8_t*)(uintptr_t)list;
    int32_t fewest = 0, most = 0;
    if (!ReadMemory(at + kListMinPlayers, &fewest) || !ReadMemory(at + kListMaxPlayers, &most)) return;
    const bool sound = fewest >= 1 && fewest <= kMostPlayers && most >= 1 && most <= kMostPlayers && fewest <= most;
    if (sound && !valuesPutBack) return;
    const uint8_t* recount = CheckedCode(kListRecount, kListRecountBytes);
    if (!recount) return;
    ((ListRecountFn)recount)(at);
    int32_t fewestNow = 0, mostNow = 0;
    ReadMemory(at + kListMinPlayers, &fewestNow);
    ReadMemory(at + kListMaxPlayers, &mostNow);
    if (!sound) Log("menu: the game had counted %d to %d players for this match from a bot row's pick; counted again: %d to %d", (int)fewest, (int)most, (int)fewestNow, (int)mostNow);
}

// The game's own values of the carrying options stay as they were in the match that is set up: what the rows show is the
// plugin's, and a pick there must not reach the game (some of the options are ones the game's scripts read).
void KeepValues(uint32_t manager, uint32_t list) {
    uint8_t* match = ListCurrentMatch(list);
    int32_t mode = 0, values = 0;
    if (!match || !ReadMemory(match + kMatchMode, &mode) || !ReadMemory(match + kMatchValueCount, &values)) return;
    const bool first = match != g_keptMatch || mode != g_keptMode;
    bool putBack = false;
    uint8_t* options[kPlaces];
    int places[kPlaces];
    const int count = Carriers(manager, mode, options, places);
    for (int i = 0; i < kPlaces; ++i) {
        int32_t value = 0;
        uint16_t choices = 0;
        if (first) g_kept[i] = -1;
        if (i >= count || places[i] >= values) continue;
        const uint8_t* option = options[i];
        uint8_t* at = match + kMatchValues + places[i] * 4;
        if (!ReadMemory(at, &value)) continue;
        if (first) {
            // (A value that is no choice of the game's own option: its default.)
            int32_t usual = 0;
            const bool sound = ReadMemory(option + kOptionChoiceCount, &choices) && value >= 0 && value < choices;
            g_kept[i] = sound ? value : ReadMemory(option + kOptionDefault, &usual) ? usual : 0;
        }
        if (g_kept[i] >= 0 && value != g_kept[i] && WriteMemory(at, g_kept[i])) putBack = true;
    }
    g_keptMatch = match;
    g_keptMode = mode;
    Recount(list, putBack);
}

// The LAN lists are lists of fixed matches, and the game stores no MATCH SETTINGS pick in such a list. While the one
// hosted match is set up the mark is taken off, so the game's own rows (map, variant, duration...) count; it is put
// back when the lobby is left. A pick can ask for more players than one (the list's count, worked out by the game
// from the picks): held at 1 as for the game modes.
uint8_t* g_openedList = nullptr;

void OpenList(uint32_t list, bool hostLobby) {
    uint8_t* at = hostLobby ? (uint8_t*)(uintptr_t)list : nullptr;
    if (g_openedList && g_openedList != at) {
        uint8_t fixed = 1;
        if (ReadMemory(g_openedList + kListFixed, &fixed) && fixed == 0) WriteMemory(g_openedList + kListFixed, uint8_t{1});
        Log("menu: the hosted list is a list of fixed matches again");
        g_openedList = nullptr;
    }
    if (!at) return;
    uint8_t fixed = 0;
    int32_t needed = 0;
    if (!g_openedList && ReadMemory(at + kListFixed, &fixed) && fixed == 1 && WriteMemory(at + kListFixed, uint8_t{0})) {
        g_openedList = at;
        Log("menu: the hosted match takes the picks of MATCH SETTINGS (its list was marked as fixed)");
    }
    if (g_openedList && ReadMemory(at + kListMinPlayers, &needed) && needed > 1 && WriteMemory(at + kListMinPlayers, int32_t{1})) {
        // (While MATCH SETTINGS is open the game works the count out again and again: said once per count.)
        static int32_t said = 0;
        if (needed != said) Log("menu: the picked settings ask for %d players; held at 1", (int)needed);
        said = needed;
    }
}

// Adds to the text in `out` (`size` bytes with its closing zero), cut short at the end of it.
__attribute__((format(printf, 3, 4))) void Add(char* out, size_t size, const char* format, ...) {
    const size_t used = strnlen(out, size);
    if (used + 1 >= size) return;
    va_list args;
    va_start(args, format);
    vsnprintf(out + used, size - used, format, args);
    va_end(args);
}

bool TextIs(const uint8_t* at, const char* text) {
    const size_t size = strlen(text) + 1;
    return at && IsReadableMemory(at, size) && memcmp(at, text, size) == 0;
}

// True when `text` is the title of one of the bot rows (a place that showed another page's row shows its title).
bool OurTitle(const uint8_t* text) {
    for (const Row& row : kRows) {
        if (TextIs(text, row.title)) return true;
    }
    return false;
}

// The title piece of a row: shown as written.
void Title(uint8_t* piece, const uint8_t* option, const Row& row) {
    if (!piece) {
        Odd("a row's list item has no title text piece where it was researched");
        return;
    }
    const char* key = (const char*)piece + kTextKey;
    if (piece[kTextRaw] == 1 && TextIs(piece + kTextKey, row.title)) return;
    // The game wrote the option's own title there, or the place showed another row of ours; anything else means the
    // piece is not laid out as researched.
    uint32_t gameTitle = 0;
    const bool ours = piece[kTextRaw] == 1 && OurTitle(piece + kTextKey);
    if (!ours && (!ReadMemory(option + kOptionTitle, &gameTitle) || !gameTitle || !IsReadableMemory((const void*)(uintptr_t)gameTitle, 2) ||
                  strncmp(key, (const char*)(uintptr_t)gameTitle, kTextKeyRoom) != 0)) {
        Odd("a row's title piece does not hold the option's title");
        return;
    }
    piece[kTextRaw] = 1;
    PieceSetText(piece, row.title);
}

bool ItemTextIs(uint32_t items, int index, const char* text) {
    uint32_t at = 0;
    return ReadMemory((const uint8_t*)(uintptr_t)(items + index * kComboItemBytes + kComboItemText), &at) && TextIs((const uint8_t*)(uintptr_t)at, text);
}

const char* ChoiceText(const Row& row, int choice, char* number, size_t size, bool* raw) {
    *raw = false;
    const char* text = row.text(choice, raw);
    if (text) return text;
    *raw = true;
    snprintf(number, size, "%d", choice);
    return number;
}

// The combo of a place: the choices of the row it shows in place of the option's "No" and "Yes"; what the player
// picks is kept. When the place showed another row before (the page changed), its choices are written anew and
// nothing counts as picked.
void Choices(uint8_t* combo, int place) {
    const int rowIndex = RowAt(place);
    const Row& row = kRows[rowIndex];
    uint32_t items = 0;
    uint16_t count = 0;
    int32_t shown = 0, asked = -1;
    if (!combo || !IsWritableMemory(combo, kComboAsked + 4)) return;
    if (!ReadMemory(combo + kComboItems, &items) || !ReadMemory(combo + kComboItemCount, &count)) return;
    char number[8];
    bool raw = false;
    const int last = row.choices - 1;
    const bool ours = g_placeRow[place] == rowIndex && count == row.choices && items && ItemTextIs(items, 0, ChoiceText(row, 0, number, sizeof number, &raw)) &&
                      ItemTextIs(items, last, ChoiceText(row, last, number, sizeof number, &raw));
    const int wanted = Wanted(rowIndex);
    if (!ours) {
        if (!ComboClear(combo)) {
            Odd("the game's code for a row's choices does not look as expected");
            return;
        }
        for (int choice = 0; choice < row.choices; ++choice) {
            const char* text = ChoiceText(row, choice, number, sizeof number, &raw);
            if (!ComboAdd(combo, text, raw)) return;
        }
        ComboAsk(combo, wanted);
        g_seen[rowIndex] = wanted;
        g_placeRow[place] = rowIndex;
        return;
    }
    if (!ReadMemory(combo + kComboShown, &shown) || !ReadMemory(combo + kComboAsked, &asked) || asked >= 0) return;
    if (shown < 0 || shown >= row.choices) return;
    if (shown != g_seen[rowIndex]) {
        g_seen[rowIndex] = shown;
        if (shown != wanted) Chosen(rowIndex, shown);
    } else if (shown != wanted) {  // the file was changed by hand
        ComboAsk(combo, wanted);
        g_seen[rowIndex] = wanted;
    }
}

// A row that carried a bot option before and now carries another one: its pieces show keys of the text table again.
void GiveRowBack(uint8_t* title, uint8_t* combo) {
    if (title && IsWritableMemory(title, kTextRaw + 1) && title[kTextRaw] == 1) {
        char key[kTextKeyRoom];
        memcpy(key, title + kTextKey, sizeof key);
        key[sizeof key - 1] = 0;
        title[kTextRaw] = 0;
        PieceSetText(title, key);
    }
    uint32_t items = 0, text = 0;
    uint16_t count = 0;
    int32_t shown = 0;
    if (!combo || !IsWritableMemory(combo, kComboAsked + 4)) return;
    if (!ReadMemory(combo + kComboItems, &items) || !ReadMemory(combo + kComboItemCount, &count) || !ReadMemory(combo + kComboShown, &shown)) return;
    for (int i = 0; items && i < count; ++i) WriteMemory((uint8_t*)(uintptr_t)(items + i * kComboItemBytes + kComboItemRaw), uint8_t{0});
    if (ReadMemory(combo + kComboText, &text) && text) WriteMemory((uint8_t*)(uintptr_t)text + kTextRaw, uint8_t{0});
    if (count) ComboAsk(combo, shown);
}

// The text piece that shows the title of a row's list item, or null when the item is not laid out as researched.
uint8_t* RowTitle(uint32_t item) {
    uint32_t text = 0;
    if (!item || !ReadMemory((const uint8_t*)(uintptr_t)item + kItemText, &text) || !text) return nullptr;
    uint8_t* piece = (uint8_t*)(uintptr_t)text;
    const char* itemName = (const char*)(uintptr_t)item + kPieceName;
    if (!IsReadableMemory(itemName, kPieceNameRoom) || !IsWritableMemory(piece, kTextRaw + 1)) return nullptr;
    const size_t size = strnlen(itemName, kPieceNameRoom - 6);
    const char* name = (const char*)piece + kPieceName;
    if (strncmp(name, itemName, size) != 0 || strcmp(name + size, ":Text") != 0) return nullptr;
    return PieceIsKind(piece, kKindText) ? piece : nullptr;
}

// True when the MATCH SETTINGS screen is there.
bool Rows() {
    static const uint32_t kTableName = PieceNameHash("MP_OptionsTable");
    uint8_t* table = FindPiece(kTableName);
    if (!table || !IsReadableMemory(table, kTableRows + kMostRows * kRowBytes)) {
        g_table = nullptr;
        return false;
    }
    SeenReset();
    if (table != g_table) {
        g_table = table;
        memset(g_rowOurs, 0, sizeof g_rowOurs);
        for (int& row : g_placeRow) row = -1;  // (a new screen: its combos hold the game's choices)
    }
    for (int i = 0; i < kMostRows; ++i) {
        const uint8_t* row = table + kTableRows + i * kRowBytes;
        uint32_t item = 0, combo = 0, option = 0;
        memcpy(&item, row + kRowItem, 4);
        memcpy(&combo, row + kRowCombo, 4);
        memcpy(&option, row + kRowOption, 4);
        const int ours = option && IsReadableMemory((const void*)(uintptr_t)option, kOptionBytes) ? RowOfOption((const uint8_t*)(uintptr_t)option) : -1;
        if (ours < 0) {
            if (g_rowOurs[i]) GiveRowBack(RowTitle(item), (uint8_t*)(uintptr_t)combo);
            g_rowOurs[i] = false;
            continue;
        }
        g_rowOurs[i] = true;
        Title(RowTitle(item), (const uint8_t*)(uintptr_t)option, kRows[RowAt(ours)]);
        Choices((uint8_t*)(uintptr_t)combo, ours);
        if (!g_said) {
            g_said = true;
            Log("menu: MATCH SETTINGS has the bot rows (script thread %lu)", GetCurrentThreadId());
        }
    }
    return true;
}

// The host lobby's heading says "PRIVATE MATCH" for any single match; in a LAN game it says "LAN", followed by the
// number of bots the match will have (the player list draws no rows for them), by "OFFLINE" while the plugin keeps the
// game off the internet (offline.h; with the number of internet calls it refused, if any) and, while the unlock code
// is on (unlock.h), by a notice of that. Anything after "LAN" is text shown as written.
void Heading() {
    static const uint32_t kHeadingName = PieceNameHash("MP_Custom.Header");
    static const char kOurs[] = "LAN - ";
    uint8_t* heading = FindPiece(kHeadingName);
    if (!heading || !IsWritableMemory(heading, kTextRaw + 1) || !PieceIsKind(heading, kKindText)) return;
    const char* shown = (const char*)heading + kTextKey;
    const bool written = heading[kTextRaw] == 1 && IsReadableMemory(shown, kTextKeyRoom) && strncmp(shown, kOurs, sizeof kOurs - 1) == 0;
    const bool ours = written || (heading[kTextRaw] == 0 && (TextIs(heading + kTextKey, "MO_PRIVATEMATCH") || TextIs(heading + kTextKey, "MO_LAN")));
    if (!ours) return;
    char wanted[80] = "";
    const int bots = SquadLobbyBots();  // (one in Dead Men Walking)
    if (bots > 0) snprintf(wanted, sizeof wanted, "%s%d BOT%s", kOurs, bots, bots == 1 ? "" : "S");
    const int blocked = OfflineHeld();
    if (blocked == 0) Add(wanted, sizeof wanted, "%sOFFLINE", wanted[0] ? " - " : kOurs);
    if (blocked > 0) Add(wanted, sizeof wanted, "%sOFFLINE, %d BLOCKED", wanted[0] ? " - " : kOurs, blocked);
    if (UnlockIsOn()) Add(wanted, sizeof wanted, "%sALL UNLOCKED, NOT SAVED", wanted[0] ? " - " : kOurs);
    if (wanted[0]) {
        if (written && TextIs(heading + kTextKey, wanted)) return;
        heading[kTextRaw] = 1;
        PieceSetText(heading, wanted);
    } else if (written || !TextIs(heading + kTextKey, "MO_LAN")) {
        heading[kTextRaw] = 0;
        PieceSetText(heading, "MO_LAN");
    }
}

// The lobby's status lines (top right): "1 PLAYER" and, hidden without crews, a count of crews. The crew line is
// shown with the number of bots while the hosted match has bots. (The player list itself does not draw rows for
// slots without a player, and its code lies in the protected part.) The game keeps the line's text "as written" in
// a store of its own, with a setter of its own (researched build): the plain set-text does not reach it.
const uint32_t kSetWritten = 0x61E8B0;
const char kSetWrittenBytes[] = "56 57 8B 7C 24 0C 8B F1 85 FF 74 2A 80 3F 00 74 25 33 C0 8D 8E EC 01 00 00 66 89 41";
const int kWrittenText = 0x1EC, kWrittenFlags = 0x248, kWrittenFlag = 0x04;
#if defined(_WIN32) && !defined(_WIN64)
using SetWrittenFn = void(__thiscall*)(uint8_t* self, const char* text, int flag);
#else
using SetWrittenFn = void (*)(uint8_t*, const char*, int);
#endif
uint8_t* g_line = nullptr;  // the piece that shows our line now
int g_lineWrites = 0;

// Shows or hides the piece with this name the way the game's scripts do: with the UI_SET command. (A piece's own
// show method lies in the protected part of the game's code and is not called from here.) `thread`: the script
// whose WAIT the menu work runs in.
const uint32_t kUiSet = 0xA2A179B2, kUiGet = 0x09608938;
const uint32_t kGetFrameTime = 0x96374262;  // GET_FRAME_TIME: the game's time step of this frame, in seconds
const int kUiShown = 0, kUiInt = 513, kUiBool = 257;
void ShowPiece(void* thread, uint32_t name, bool shown) {
    if (thread) Call(thread, kUiSet, kUiShown, 2, kUiInt, name, kUiBool, shown ? 1u : 0u);
}
bool PieceShown(void* thread, uint32_t name) { return thread && Call(thread, kUiGet, kUiShown, 1, kUiInt, name).Bool(); }

void BotsLine(void* thread, bool hostLobby) {
    static const uint32_t kName = PieceNameHash("MPStatus.Gangs");
    // (Lab only for now, option "botsline": the line shows, but with the game's own "0 CREWS": what it draws comes
    // from neither of the two text stores written here.)
    const int bots = hostLobby && LabOption("botsline") ? Wanted(kRowCount_) : 0;
    if (!bots && !g_line) return;
    uint8_t* piece = FindPiece(kName);
    if (!bots || !piece || !PieceIsKind(piece, kKindText) || !IsWritableMemory(piece, kWrittenFlags + 1)) {
        // (Hidden again as the game had it; the game writes its own text when it shows the line.)
        if (piece && piece == g_line) ShowPiece(thread, kName, false);
        g_line = nullptr;
        return;
    }
    char text[24];
    snprintf(text, sizeof text, bots == 1 ? "1 BOT" : "%d BOTS", bots);
    uint32_t shown = 0;
    const bool same = ReadMemory(piece + kWrittenText, &shown) && shown && IsReadableMemory((const void*)(uintptr_t)shown, sizeof text) &&
                      !strcmp((const char*)(uintptr_t)shown, text);
    if (same && piece == g_line) return;
    const uint8_t* set = CheckedCode(kSetWritten, kSetWrittenBytes);
    if (!set) return;
    if (!same) ((SetWrittenFn)set)(piece, text, (piece[kWrittenFlags] & kWrittenFlag) != 0);
    if (piece != g_line) {
        ShowPiece(thread, kName, true);
        g_lineWrites = 0;
        Log("menu: the lobby's status shows '%s' under the player count", text);
    } else if (++g_lineWrites == 20) {
        Log("menu: the game keeps writing its own text on the lobby's crew line; '%s' was put back 20 times", text);
    }
    g_line = piece;
}

// The bots in the lobby's player list. The list (class MP_PlayerList: its code lies in the protected part and is not
// read) fills a row for each player of the session and leaves the rows of the other slots hidden. A row is the
// game's "mp/players/listitem": a list item "MP_PList.Name.N", and inside it the rank badge "MP_PList.Rank.N", the
// name as a text piece to the right of the badge ("MP_PList.FriendName.N"), the crew tag "MP_PList.ClanTag.N", and
// marks for the host, the party leader and a microphone. Here the rows after the human's are filled in with the
// bots that will play (name, level in the badge, crew tag) and shown with the game's own UI_SET at every look.
// (On with the setting "lobby"; lab option "nolobbyrows" leaves the list as the game has it. The log says how often
// the game had hidden a row again. With "rowtitle" the name is also written as the item's own text.)
int g_listRows = 0, g_rowLooks = 0, g_rowsHiddenAgain = 0;

uint32_t RowPiece(const char* part, int row) {
    char name[40];
    snprintf(name, sizeof name, "MP_PList.%s.%d", part, row);
    return PieceNameHash(name);
}

// Writes a text piece's text as it stands (not a key of the text table) when it is not that already.
void WriteAsItStands(uint8_t* text, const char* line) {
    if (!text || !PieceIsKind(text, kKindText) || !IsWritableMemory(text, kTextRaw + 1)) return;
    if (text[kTextRaw] == 1 && TextIs(text + kTextKey, line)) return;
    text[kTextRaw] = 1;
    PieceSetText(text, line);
}

// How the list hides a row. At each of its updates (the list's own method 117, which calls the game's 0xA05860) every
// row without a player gets the row item's method 77 (the "shown" bit, 0x02 at +0xA6) and method 14 ("in use": off
// dims its text) with "off"; the layout that follows places only shown rows. Both methods lie outside the protected
// part of the game's code. A bot's row item gets a copy of the list item's method table in which those two take
// no "off", so the list's update leaves it on and its layout places it like a player's row. (The scoreboard's bot
// rows hang on a copied method table in the same way: board.cpp.) Every other entry of the copy is the game's.
// (How many words of the table are copied: far more than it has methods. Its real length is not known: the item's
// "in use" method itself calls entry 180, and a copy of 160 entries, the number a table lister stopped at, ended
// the game on 2026-11-30 at the first call through it. The scoreboard's copy takes 1024 words for the same reason.)
const int kRowShownEntry = 0x134 / 4, kRowUsedEntry = 0x38 / 4, kItemEntries = 1024, kMostHeld = 16;
const uint32_t kRowShownAt = 0x65BC70, kRowUsedAt = 0x636F60;  // in the executable (static 0xA5BC70, 0xA36F60)
const char kRowShownBytes[] = "8A 44 24 04 02 C0 32 81 A6 00 00 00 24 02 30 81";
const char kRowUsedBytes[] = "56 8B F1 8B 8E E0 00 00 00 85 C9 74 6D 8B 01 8B";
#if defined(_WIN32) && !defined(_WIN64)
using RowFlagFn = void(__thiscall*)(uint8_t* self, int on);
#define KEX_ROW_CALL __fastcall
#else
using RowFlagFn = void (*)(uint8_t*, int);
#define KEX_ROW_CALL
#endif
uint32_t* g_rowTable = nullptr;         // entry 0 of our copy (the word before it is copied too); kept for good
const uint32_t* g_itemTable = nullptr;  // the game's table that it is a copy of
RowFlagFn g_rowShown = nullptr, g_rowUsed = nullptr;
bool g_rowsRefused = false;
struct Held {
    uint8_t* item = nullptr;
    uint32_t name = 0;
} g_held[kMostHeld];

// (The game hands the flag over in a whole word of which only the lowest byte counts.)
void KEX_ROW_CALL RowShownKept(uint8_t* self
#if defined(_WIN32) && !defined(_WIN64)
                               , void* /*edx*/
#endif
                               , int on) {
    if (on & 0xFF) g_rowShown(self, on);
}
void KEX_ROW_CALL RowUsedKept(uint8_t* self
#if defined(_WIN32) && !defined(_WIN64)
                              , void* /*edx*/
#endif
                              , int on) {
    if (on & 0xFF) g_rowUsed(self, on);
}

// Whether an address lies in the game's code (the executable's .text section).
bool InGameText(uint32_t address) {
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (memcmp(section->Name, ".text", 6) != 0) continue;
        const uintptr_t begin = (uintptr_t)base + section->VirtualAddress;
        return address >= begin && address < begin + section->Misc.VirtualSize;
    }
    return false;
}

// How many entries a method table has: the words from its start that point into the game's code (the word after
// its last entry is the next table's type record, which lies in the data). At most `most`.
int TableLength(const uint32_t* table, int most) {
    int length = 0;
    while (length < most && InGameText(table[length])) ++length;
    return length;
}

// Gives a row item our table (`hold`) or the game's back. False when the item is not what the copy was made from.
bool HoldRow(uint8_t* item, uint32_t name, bool hold) {
    uint32_t table = 0;
    if (!item || !IsWritableMemory(item, 0xA8) || !ReadMemory(item, &table)) return false;
    if (!hold) {
        if (g_rowTable && table == (uint32_t)(uintptr_t)g_rowTable) WriteMemory(item, (uint32_t)(uintptr_t)g_itemTable);
        for (Held& held : g_held) {
            if (held.item == item) held = Held{};
        }
        return true;
    }
    if (g_rowsRefused) return false;
    if (g_rowTable && table == (uint32_t)(uintptr_t)g_rowTable) return true;
    if (!g_rowTable) {
        const uint8_t* shown = CheckedCode(kRowShownAt, kRowShownBytes);
        const uint8_t* used = CheckedCode(kRowUsedAt, kRowUsedBytes);
        auto game = (const uint32_t*)(uintptr_t)table;
        if (!shown || !used || !IsGameMemory(game - 1, (kItemEntries + 1) * 4) || game[kRowShownEntry] != (uint32_t)(uintptr_t)shown ||
            game[kRowUsedEntry] != (uint32_t)(uintptr_t)used) {
            g_rowsRefused = true;
            Log("menu: the lobby's list items are not of the researched kind; bots stay out of the player list");
            return false;
        }
        // The copy must be at least as long as the table: a call past its end ran into the heap (2026-11-30).
        const int length = TableLength(game, kItemEntries);
        if (length >= kItemEntries || length <= kRowShownEntry) {
            g_rowsRefused = true;
            Log("menu: the list item's method table measures %d entries, which the copy of %d cannot be trusted with; bots stay out of the player list",
                length, kItemEntries);
            return false;
        }
        Log("menu: the list item's method table has %d entries; the copy takes %d", length, kItemEntries);
        auto copy = (uint32_t*)HeapAlloc(GetProcessHeap(), 0, (kItemEntries + 1) * 4);
        if (!copy) return false;
        memcpy(copy, game - 1, (kItemEntries + 1) * 4);
        g_rowTable = copy + 1;
        g_rowTable[kRowShownEntry] = (uint32_t)(uintptr_t)&RowShownKept;
        g_rowTable[kRowUsedEntry] = (uint32_t)(uintptr_t)&RowUsedKept;
        g_itemTable = game;
        g_rowShown = (RowFlagFn)shown;
        g_rowUsed = (RowFlagFn)used;
    }
    if (table != (uint32_t)(uintptr_t)g_itemTable) return false;
    Held* free = nullptr;
    for (Held& held : g_held) {
        if (!held.item && !free) free = &held;
    }
    if (!free || !WriteMemory(item, (uint32_t)(uintptr_t)g_rowTable)) return false;
    *free = Held{item, name};
    g_rowShown(item, 1);
    g_rowUsed(item, 1);
    return true;
}

// Every row item that still has our table gets the game's back before this library goes: the two methods of the
// copy are this library's. (Called off the script thread, so the game's piece search is not used here; LobbyRows
// forgets items of a thrown-away screen at every look, a few milliseconds apart, so what is held here is there.)
void ReleaseRows() {
    for (Held& held : g_held) {
        uint32_t table = 0;
        if (held.item && g_rowTable && IsWritableMemory(held.item, 4) && ReadMemory(held.item, &table) && table == (uint32_t)(uintptr_t)g_rowTable) {
            WriteMemory(held.item, (uint32_t)(uintptr_t)g_itemTable);
        }
        held = Held{};
    }
}

// The rows are looked at every 15 ms only while the game is busy with its list (a row was hidden again or written
// lately); otherwise at the menu's own pace.
const DWORD kRowsBusyMs = 2000;
DWORD g_rowsBusyUntil = 0;

void LobbyRows(void* thread, bool hostLobby) {
    PerfScope scope(PerfPart::Rows);
    const bool on = thread && hostLobby && SettingsNow().lobby && !LabOption("nolobbyrows");
    if (!on && !g_listRows) return;
    // The rank badge keeps its number in a text piece of its own and remembers the rank it last showed (board.cpp).
    const int kRankNumber = 0xDC, kRankShown = 0xE4;
    int shown = 0;
    for (Held& held : g_held) {  // (items of a screen the game has thrown away)
        if (held.item && FindPiece(held.name) != held.item) held = Held{};
    }
    for (int row = 1; row <= 15; ++row) {
        const char* name = nullptr;
        const char* crew = "";
        int level = 0;
        const bool bot = on && SquadRoster(row - 1, &name, &level, &crew);
        if (!bot && row > g_listRows) break;
        const uint32_t itemName = RowPiece("Name", row);
        uint8_t* item = FindPiece(itemName);
        if (!item) continue;
        if (!bot) {  // (a row shown here earlier: as the game had it; its list hides it at its next update)
            HoldRow(item, itemName, false);
            continue;
        }
        // A row that is shown as it was at the last look needs nothing (the lobby looks every 15 ms while bot rows
        // are up: writing and showing all of them each time made the lobby stutter).
        static const char* shownName[16] = {};
        static int shownLevel[16] = {};
        if (row <= g_listRows) {
            ++g_rowLooks;
            const bool still = PieceShown(thread, itemName);
            if (!still) ++g_rowsHiddenAgain, g_rowsBusyUntil = GetTickCount() + kRowsBusyMs;
            if (still && shownName[row] == name && shownLevel[row] == level && !LabOption("rowsalways")) {
                ++shown;
                continue;
            }
        }
        shownName[row] = name, shownLevel[row] = level;
        g_rowsBusyUntil = GetTickCount() + kRowsBusyMs;
        const uint32_t nameName = RowPiece("FriendName", row), rankName = RowPiece("Rank", row), tagName = RowPiece("ClanTag", row);
        uint8_t* text = FindPiece(nameName);
        WriteAsItStands(text, name);
        if (LabOption("rowtitle")) WriteAsItStands(RowTitle((uint32_t)(uintptr_t)item), name);
        WriteAsItStands(FindPiece(tagName), crew[0] ? crew : " ");
        uint8_t* rank = FindPiece(rankName);
        uint32_t number = 0, numberTable = 0, textTable = 0;
        if (rank && text && level > 0 && IsWritableMemory(rank, kRankShown + 4) && ReadMemory(rank + kRankNumber, &number) && number &&
            ReadMemory((const uint8_t*)(uintptr_t)number, &numberTable) && ReadMemory(text, &textTable) && numberTable == textTable) {
            char digits[8];
            snprintf(digits, sizeof digits, "%d", level);
            auto piece = (uint8_t*)(uintptr_t)number;
            if (IsReadableMemory(piece, kTextRaw + 1) && !TextIs(piece + kTextKey, digits)) {
                PieceSetText(piece, digits);
                WriteMemory(rank + kRankShown, int32_t{0});
            }
        }
        if (!LabOption("rowsbyset") && !HoldRow(item, itemName, true)) continue;
        ShowPiece(thread, itemName, true);
        ShowPiece(thread, nameName, true);
        ShowPiece(thread, rankName, true);
        ShowPiece(thread, tagName, crew[0] != 0);
        ShowPiece(thread, RowPiece("Host", row), false);
        ShowPiece(thread, RowPiece("Party", row), false);
        ShowPiece(thread, RowPiece("Voice", row), false);
        ++shown;
    }
    if (shown != g_listRows) {
        Log("menu: %d bot row(s) kept shown in the lobby's player list", shown);
        g_rowLooks = g_rowsHiddenAgain = 0;
    } else if (shown && (g_rowLooks == 50 || g_rowLooks == 1000) ) {
        Log("menu: of %d look(s) at a bot row in the lobby's player list, the game had hidden it again %d time(s)", g_rowLooks, g_rowsHiddenAgain);
        ++g_rowLooks;  // (said once per mark)
    }
    g_listRows = shown;
}

void Work(void* thread, DWORD now) {
    std::unique_lock<std::mutex> lock(g_lock, std::try_to_lock);
    if (!lock.owns_lock()) return;
    // Lab aid: between matches no mode script runs, so the peek file is done here, on the thread of the script
    // whose WAIT this is.
    if (ScriptTickQuietMs() >= 1000) PeekWork(thread, now);
    // The bots' chat lines (banter.h); a few seconds after the mode script stopped, the match is over for them.
    // (A quiet script alone does not say so: see LobbySeen.)
    LobbySeen();
    const DWORD quiet = ScriptTickQuietMs();
    if ((quiet >= kMatchOverQuietMs && GameLobbyState() > 0) || quiet >= kMatchGoneQuietMs) {
        BanterMatchOver(now);
        SquadSummary();
    }
    BanterWork(now);
    const uint32_t manager = GameModeManager(), lobby = GameLobby();
    uint32_t list = 0;
    uint16_t matches = 0;
    // The host lobby with the match settings: the lobby's chosen list holds one match (see solo.cpp of the plugin).
    const bool hostLobby = manager && lobby && ReadMemory((const uint8_t*)(uintptr_t)lobby + kLobbyList, &list) && list &&
                           ReadMemory((const uint8_t*)(uintptr_t)list + kListMatchCount, &matches) && matches == 1;
    MarkOptions(manager, hostLobby);
    OpenList(list, hostLobby);
    g_workEveryMs = kWorkEveryMs;
    BotsLine(thread, hostLobby);
    LobbyRows(thread, hostLobby);
    {
        // Lobby life (banter.h): the bots of the next match come and go in the lobby's chat.
        const char* names[16] = {};
        const char* crew = "";
        int count = 0, level = 0;
        while (hostLobby && count < 15 && SquadRoster(count, &names[count], &level, &crew)) ++count;
        BanterLobby(hostLobby, names, count, now);
    }
    if (!hostLobby) return;
    KeepValues(manager, list);
    TourLobby(manager, list);
    if (Rows() || (g_listRows && (long)(g_rowsBusyUntil - GetTickCount()) > 0)) g_workEveryMs = kWorkEveryMsOnScreen;
    Heading();
}

void KEX_NATIVE_CALL WaitThenWork(NativeCall* call) {
    NativeFn game = g_gameWait.load();
    if (game) game(call);
    const DWORD now = GetTickCount();
    const bool frameThread = PerfFrameThread(call->thread);
    PerfFrame(call->thread, frameThread ? Call(call->thread, kGetFrameTime).Float() : -1.0f);
    if (frameThread) {
        PerfScope scope(PerfPart::Frame);
        SquadFrame(call->thread, now);
    }
    {
        PerfScope scope(PerfPart::Bridge);
        {
            PerfScope part(PerfPart::Unlock);
            UnlockWork(call->thread, now);
        }
        {
            PerfScope part(PerfPart::Waits);
            BridgeWhileScriptWaits(call->thread, ScriptTickQuietMs());
        }
        {
            PerfScope part(PerfPart::Session);
            BridgeWatchSession(call->thread);
        }
        PerfScope part(PerfPart::LobbyStep);
        BridgeLobbyStep(call->thread);
    }
    if (ScriptTickQuietMs() >= 1000) PerfReport(now);  // (between matches; in a match the script work reports)
    if (now - g_lastWork < g_workEveryMs) return;
    g_lastWork = now;
    PerfScope scope(PerfPart::Menu);
    Work(call->thread, now);
}

}  // namespace

void MenuHandlers(bool on) {
    if (on == g_on) return;
    NativeFn inTable = NativeHandler(kWait);
    if (on) {
        static bool saidMissing = false;
        if (!inTable && !saidMissing) {
            saidMissing = true;
            Log("menu: the game has no WAIT command registered (yet); no menu work until it has");
        }
        if (LabOption("nomenu") || !inTable || inTable == WaitThenWork) return;
        g_gameWait.store(inTable);
        if (!NativeSetHandler(kWait, WaitThenWork)) return;
        g_on = true;
        Log("menu: on (the scripts' WAIT command now also runs the menu work)");
        return;
    }
    if (inTable == WaitThenWork) NativeSetHandler(kWait, g_gameWait.load());
    std::lock_guard<std::mutex> lock(g_lock);
    MarkOptions(0, false);
    OpenList(0, false);
    ReleaseRows();
    g_listRows = 0;
    g_line = nullptr;
    g_on = false;
    Log("menu: off (the game's own WAIT handler is back)");
}

}  // namespace kex
