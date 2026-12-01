#include "gamedata.h"

#include <windows.h>

#include <algorithm>

#include <cstring>

#include "gamecode.h"
#include "pattern.h"

namespace kex {

namespace {

// As in gamecode.cpp: the start of the code section is the game's protected part and is never read.
const size_t kProtectedCodeBytes = 0x100000;
// The game's "find the piece of a menu with this name number", as its UI_SET command calls it (researched build).
const uint32_t kFindPiece = 0xD0C480;
const int kSetTextEntry = 0x5C / 4, kIsKindEntry = 2;
// The combo's own functions, as the game's MATCH SETTINGS screen calls them (researched build): take a range of
// choices out of the list, add a choice, ask for a choice to be shown.
const uint32_t kComboErase = 0x608CB0, kComboAdd = 0x6A4F30, kComboAsk = 0x6A41A0;
const char kComboEraseBytes[] = "53 8B 5C 24 08 56 8B F1 0F B7 46 04 8B 0E 57 8B 7C 24 14 8D 04 40 53 8D 14 81 52 57";
const char kComboAddBytes[] = "8B 44 24 0C 83 EC 0C 53 56 8B F1 83 F8 FF 75 0E 8B 86 E8 00 00 00 8A 98 DA 01 00 00";
const char kComboAskBytes[] = "0F B7 81 E0 00 00 00 66 85 C0 76 1A 0F B7 D0 8B 44 24 04 3B C2 7C 03 8D 42 FF 85 C0";
const size_t kCheckedBytes = 28;

#if defined(_WIN32) && !defined(_WIN64)
using FindPieceFn = uint8_t* (__cdecl*)(uint32_t hash);
using IsKindFn = bool (__thiscall*)(uint8_t* self, uint32_t kind);
using SetTextFn = void (__thiscall*)(uint8_t* self, const char* text);
using ComboEraseFn = void* (__thiscall*)(uint8_t* list, void* first, void* last);
using ComboAddFn = void (__thiscall*)(uint8_t* combo, const char* text, int data, int raw);
using ComboAskFn = void (__thiscall*)(uint8_t* combo, int index);
#else
using ComboEraseFn = void* (*)(uint8_t*, void*, void*);
using ComboAddFn = void (*)(uint8_t*, const char*, int, int);
using ComboAskFn = void (*)(uint8_t*, int);
using FindPieceFn = uint8_t* (*)(uint32_t);
using IsKindFn = bool (*)(uint8_t*, uint32_t);
using SetTextFn = void (*)(uint8_t*, const char*);
#endif

const uint8_t* g_lobbyAt = nullptr;    // where the game keeps the pointer to the lobby object
const uint8_t* g_managerAt = nullptr;  // and to the mode manager
bool g_sought = false;

// The game's "has the match started" check calls the lobby accessor (see lobby.cpp of the plugin); the accessor
// holds the address of the pointer to the lobby object. The accessor of the mode manager is the next function.
void Seek() {
    if (g_sought) return;
    g_sought = true;
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (memcmp(section->Name, ".text", 6) != 0 || section->Misc.VirtualSize <= kProtectedCodeBytes) continue;
        const uint8_t* begin = base + section->VirtualAddress + kProtectedCodeBytes;
        const uint8_t* end = base + section->VirtualAddress + section->Misc.VirtualSize;
        if (!IsGameMemory(begin, (size_t)(end - begin))) return;
        PatternResult check = FindPattern(begin, end, "E8 ? ? ? ? 33 C9 83 78 18 09 0F 94 C1 8A C1 C3");
        if (check.count != 1) return;
        int32_t distance = 0;
        memcpy(&distance, check.first + 1, sizeof distance);
        const uint8_t* accessor = check.first + 5 + distance;
        if (!IsGameMemory(accessor, 0x16) || accessor[0] != 0xA1 || accessor[5] != 0xC3) return;
        uint32_t address = 0;
        memcpy(&address, accessor + 1, sizeof address);
        if (IsGameMemory((const void*)(uintptr_t)address, 4)) g_lobbyAt = (const uint8_t*)(uintptr_t)address;
        const uint8_t* next = accessor + 0x10;
        if (next[0] != 0xA1 || next[5] != 0xC3) return;
        memcpy(&address, next + 1, sizeof address);
        if (IsGameMemory((const void*)(uintptr_t)address, 4)) g_managerAt = (const uint8_t*)(uintptr_t)address;
        return;
    }
}

uint32_t PointerAt(const uint8_t* at) {
    uint32_t value = 0;
    return at && ReadMemory(at, &value) ? value : 0;
}

// The piece's method at `entry`, or null when the piece or its method table is not what it should be, or when the
// method lies in the protected part of the game's code (nothing there is called from here).
const void* Method(uint8_t* piece, int entry) {
    uint32_t table = 0, method = 0;
    if (!piece || !ReadMemory(piece, &table) || !IsGameMemory((const void*)(uintptr_t)(table + entry * 4), 4)) return nullptr;
    memcpy(&method, (const void*)(uintptr_t)(table + entry * 4), sizeof method);
    const void* code = (const void*)(uintptr_t)method;
    return IsGameMemory(code, 4) && !IsProtectedGameCode(code) ? code : nullptr;
}

// The game's function at this place in the executable, or null when its first bytes are not the researched ones.
}  // namespace

const uint8_t* CheckedCode(uint32_t place, const char* bytes) {
    // (Code once checked stays as it is: the answer for a place is remembered.)
    static uint32_t known[64] = {};
    static const char* knownBytes[64] = {};
    for (int i = 0; i < 64 && known[i]; ++i) {
        if (known[i] == place && knownBytes[i] == bytes) return (const uint8_t*)GetModuleHandleW(nullptr) + place;
    }
    const uint8_t* code = (const uint8_t*)GetModuleHandleW(nullptr) + place;
    if (!IsGameMemory(code, kCheckedBytes) || FindPattern(code, code + kCheckedBytes, bytes).first != code) return nullptr;
    for (int i = 0; i < 64; ++i) {
        if (known[i]) continue;
        knownBytes[i] = bytes;
        known[i] = place;
        break;
    }
    return code;
}

bool IsProtectedGameCode(const void* p) {
    // (The code section's place never changes: it is found once.)
    static const uint8_t* const protectedEnd = [] {
        auto base = (const uint8_t*)GetModuleHandleW(nullptr);
        auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (memcmp(section->Name, ".text", 6) != 0) continue;
            const uint8_t* begin = base + section->VirtualAddress;
            return begin + std::min<size_t>(section->Misc.VirtualSize, kProtectedCodeBytes);
        }
        return base;
    }();
    static const uint8_t* const protectedBegin = [] {
        auto base = (const uint8_t*)GetModuleHandleW(nullptr);
        auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (memcmp(section->Name, ".text", 6) == 0) return base + section->VirtualAddress;
        }
        return base;
    }();
    auto at = (const uint8_t*)p;
    return at >= protectedBegin && at < protectedEnd;
}

uint32_t GameLobby() {
    Seek();
    return PointerAt(g_lobbyAt);
}

uint32_t GameModeManager() {
    Seek();
    return PointerAt(g_managerAt);
}

uint8_t* ListCurrentMatch(uint32_t list) {
    uint32_t matches = 0, current = 0;
    uint16_t count = 0;
    auto at = (const uint8_t*)(uintptr_t)list;
    if (!list || !ReadMemory(at + kListMatches, &matches) || !ReadMemory(at + kListCurrent, &current) || !ReadMemory(at + kListMatchCount, &count)) return nullptr;
    if (!matches || !count || current >= 64) return nullptr;  // not checked against the count: the plugin lowers that one
    auto match = (uint8_t*)(uintptr_t)(matches + current * kMatchBytes);
    return IsReadableMemory(match, kMatchBytes) ? match : nullptr;
}

uint8_t* ModeOption(uint32_t manager, int mode, int optionId, int* index) {
    uint32_t modes = 0, options = 0;
    uint16_t modeCount = 0, optionCount = 0;
    auto at = (const uint8_t*)(uintptr_t)manager;
    if (!manager || !ReadMemory(at + kManagerModes, &modes) || !ReadMemory(at + kManagerModeCount, &modeCount)) return nullptr;
    if (!modes || mode < 0 || mode >= modeCount) return nullptr;
    auto record = (const uint8_t*)(uintptr_t)(modes + mode * kModeBytes);
    if (!ReadMemory(record + kModeOptions, &options) || !ReadMemory(record + kModeOptionCount, &optionCount) || !options) return nullptr;
    if (optionCount > 64 || !IsReadableMemory((const void*)(uintptr_t)options, optionCount * kOptionBytes)) return nullptr;
    for (int i = 0; i < optionCount; ++i) {
        auto option = (uint8_t*)(uintptr_t)(options + i * kOptionBytes);
        if ((int8_t)option[kOptionId] != optionId) continue;
        if (index) *index = i;
        return option;
    }
    return nullptr;
}

int GameLobbyState() {
    const int kLobbyState = 0x18;
    const uint32_t lobby = GameLobby();
    int32_t state = 0;
    return lobby && ReadMemory((const uint8_t*)(uintptr_t)lobby + kLobbyState, &state) ? state : -1;
}

namespace {
unsigned g_lobbyVisits = 0;
bool g_lobbyUp = false;
}  // namespace

void LobbySeen() {
    const bool up = GameLobbyState() > 0;
    if (up && !g_lobbyUp) ++g_lobbyVisits;
    g_lobbyUp = up;
}

unsigned LobbyVisits() { return g_lobbyVisits; }

namespace {
// The option "variant" (number 32) of the current match: its choice, or -1 when the match's mode has no such option
// (Deathmatch and Team Deathmatch have it).
int MatchVariant() {
    const int kVariant = 32;
    const uint32_t manager = GameModeManager(), lobby = GameLobby();
    uint32_t list = 0;
    int32_t mode = 0, values = 0, value = 0;
    int place = 0;
    if (!manager || !lobby || !ReadMemory((const uint8_t*)(uintptr_t)lobby + kLobbyList, &list)) return -1;
    const uint8_t* match = ListCurrentMatch(list);
    if (!match || !ReadMemory(match + kMatchMode, &mode) || !ReadMemory(match + kMatchValueCount, &values)) return -1;
    if (!ModeOption(manager, mode, kVariant, &place) || place >= values) return -1;
    return ReadMemory(match + kMatchValues + place * 4, &value) && value >= 0 ? value : -1;
}
}  // namespace

bool MatchIsPayneKiller() {
    const int kPayneKiller = 2;  // the variant's third choice
    return MatchVariant() == kPayneKiller;
}

bool MatchIsRunAndStun() {
    const int kRunAndStun = 4;  // (the mode script's number for it)
    return MatchVariant() == kRunAndStun;
}

bool MatchIsDeathmatch() {
    return MatchGameMode() == kGameModeDeathmatch;  // (Team Deathmatch has the variant option too, so that is no test)
}

bool MatchHasTeams(int mode) {
    return mode == kGameModeTeams || mode == kGameModeGangWars;
}

int MatchGameMode() {
    const uint32_t lobby = GameLobby();
    uint32_t list = 0;
    int32_t mode = -1;
    if (!lobby || !ReadMemory((const uint8_t*)(uintptr_t)lobby + kLobbyList, &list)) return -1;
    const uint8_t* match = ListCurrentMatch(list);
    return match && ReadMemory(match + kMatchMode, &mode) && mode >= 0 && mode < 16 ? mode : -1;
}

uint32_t PieceNameHash(const char* name) {
    uint32_t h = 0;
    for (; *name; ++name) {
        char c = *name;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        h += (uint8_t)c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

uint8_t* FindPiece(uint32_t nameHash) {
    static int checked = 0;  // 1 the game's piece search looks as expected, -1 it does not (checked once)
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    const uint8_t* code = base + kFindPiece;
    if (!checked) checked = IsGameMemory(code, 16) && FindPattern(code, code + 16, "8B 0D ? ? ? ? 8B 49 20 33 C0 56 8B 74 24 08").first == code ? 1 : -1;
    if (checked < 0) return nullptr;
    uint8_t* piece = ((FindPieceFn)code)(nameHash);
    return piece && IsReadableMemory(piece, kTextRaw + 1) ? piece : nullptr;
}

bool PieceIsKind(uint8_t* piece, uint32_t kind) {
    const void* method = Method(piece, kIsKindEntry);
    return method && ((IsKindFn)method)(piece, kind);
}

void PieceSetText(uint8_t* piece, const char* text) {
    const void* method = Method(piece, kSetTextEntry);
    if (method) ((SetTextFn)method)(piece, text);
}

bool ComboClear(uint8_t* combo) {
    uint32_t items = 0;
    uint16_t count = 0;
    if (!ReadMemory(combo + kComboItems, &items) || !ReadMemory(combo + kComboItemCount, &count)) return false;
    if (count) {
        const uint8_t* erase = CheckedCode(kComboErase, kComboEraseBytes);
        if (!erase || !items) return false;
        ((ComboEraseFn)erase)(combo + kComboItems, (void*)(uintptr_t)items, (void*)(uintptr_t)(items + count * kComboItemBytes));
    }
    return WriteMemory(combo + kComboShown, int32_t{0});
}

bool ComboAdd(uint8_t* combo, const char* text, bool raw) {
    const uint8_t* add = CheckedCode(kComboAdd, kComboAddBytes);
    if (!add) return false;
    ((ComboAddFn)add)(combo, text, -1, raw ? 1 : 0);
    return true;
}

bool ComboAsk(uint8_t* combo, int index) {
    const uint8_t* ask = CheckedCode(kComboAsk, kComboAskBytes);
    if (!ask) return false;
    ((ComboAskFn)ask)(combo, index);
    return true;
}

}  // namespace kex
