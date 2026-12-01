// Max Payne 3 KEX: where the game keeps its lobby, its game modes and the pieces of its menus (logic library).
//
// Everything here reads the game's data, or calls a function of a menu piece through the piece's own method table.
// The one function called at a fixed place ("find the piece with this name") is checked byte by byte first.
#pragma once
#include <cstddef>
#include <cstdint>

namespace kex {

// True when p lies in the part of the game's code that the game keeps protected. Only compares addresses.
bool IsProtectedGameCode(const void* p);

// The lobby object, or 0 while there is none (or the game's code does not look as expected).
uint32_t GameLobby();
// The object that holds the game modes and the lists of matches, or 0.
uint32_t GameModeManager();

// Lobby: the list of matches that was chosen (a "playlist" record), and in it the match that is played now.
const int kLobbyList = 0x24;
const int kListMatches = 0x2C, kListMatchCount = 0x30, kListCurrent = 0x88;
// A list with fixed matches has kListFixed set: MATCH SETTINGS then stores no pick in the match (the game's own check).
const int kListMinPlayers = 0x38, kListFixed = 0x6C;
const int kMatchBytes = 0x98, kMatchValues = 0x2C, kMatchValueCount = 0x8C, kMatchMode = 0x90;
// Manager: the game modes; in a mode its options; in an option its title, number, flags and choices.
const int kManagerModes = 0x6690, kManagerModeCount = 0x6694;
const int kModeBytes = 0x48, kModeOptions = 0x10 + 0x2C, kModeOptionCount = 0x10 + 0x30;
const int kOptionBytes = 0x3C, kOptionTitle = 0x04, kOptionTitleLength = 0x08, kOptionTitleRoom = 0x0A, kOptionId = 0x14;
const int kOptionDefault = 0x18, kOptionRenderFlags = 0x1C, kOptionChoices = 0x34, kOptionChoiceCount = 0x38, kOptionChoiceRoom = 0x3A;
const int kChoiceBytes = 0x14, kChoiceTitle = 0x04, kChoiceTitleLength = 0x08, kChoiceTitleRoom = 0x0A;
const uint8_t kRenderDebugOnly = 0x10;  // the option is left out of the MATCH SETTINGS list

// The match the lobby's list plays now, or null. `list` is what the lobby holds at kLobbyList.
uint8_t* ListCurrentMatch(uint32_t list);
// The option with this number in the game mode with this number, or null; `index` gets its place in the mode's list,
// which is also the place of its value in a match (kMatchValues).
uint8_t* ModeOption(uint32_t manager, int mode, int optionId, int* index);

// The lobby's state: 0 in a match (and in the LAN menu), other numbers while a match is set up and after one; -1
// while there is no lobby.
int GameLobbyState();
// Counts the times the lobby came back (its state left 0). A mode script that is quiet is no sign that its match
// is over (Payne Killer's script waits up to 13 s inside one event); the lobby coming back is.
// LobbySeen is called from the menu work, which also runs between matches.
void LobbySeen();
unsigned LobbyVisits();

// Whether the match the lobby has set up is a Deathmatch of the variant Payne Killer.
bool MatchIsPayneKiller();
// ... of the variant Run and Stun.
bool MatchIsRunAndStun();
// The current match is a Deathmatch of any variant (Payne Killer too), not Team Deathmatch: every fighter for itself.
bool MatchIsDeathmatch();
// The current match's mode has teams (Team Deathmatch, Gang Wars).
bool MatchHasTeams(int mode);
// The game mode of the match the lobby's list plays now (its place in the manager's list of modes), or -1.
const int kGameModeDeathmatch = 0, kGameModeTeams = 1, kGameModeGangWars = 2, kGameModeCoop = 3;  // (COOP: Dead Men Walking)
int MatchGameMode();

// A function of the game at a fixed place in its program file (researched build), or null when its first 28 bytes
// are not the ones given ("8B 44 ?? ..": two question marks stand for any byte).
const uint8_t* CheckedCode(uint32_t place, const char* bytes);

// The game names a piece of a menu by this number made from its name (small letters).
uint32_t PieceNameHash(const char* name);
// The piece with that name in the menus that are loaded now, or null. Menu thread or script thread only.
uint8_t* FindPiece(uint32_t nameHash);
// Kinds a piece can be asked about.
const uint32_t kKindAny = 0x605FD3B6, kKindText = 0x28CCFF6D, kKindPlainText = 0xAAF5BFF7, kKindPicture = 0xA80A3FFE;
bool PieceIsKind(uint8_t* piece, uint32_t kind);
// A text piece: its text (a key of the game's text table, or shown as written when the piece is "raw").
void PieceSetText(uint8_t* piece, const char* text);
const int kTextKey = 0xD8, kTextKeyRoom = 0x100, kTextRaw = 0x1DA;

// A combo (a row's "one of these" box): its choices, the one shown, and the one asked for (-1: none on its way).
const int kComboItems = 0xDC, kComboItemCount = 0xE0, kComboShown = 0xE4, kComboText = 0xE8, kComboAsked = 0x10C;
const int kComboItemBytes = 12, kComboItemText = 0, kComboItemRaw = 8;
// Takes every choice out of the combo, adds one (`raw`: shown as written, else a key of the text table), asks for
// one to be shown. False when the game's code for it does not look as expected (nothing is done then).
bool ComboClear(uint8_t* combo);
bool ComboAdd(uint8_t* combo, const char* text, bool raw);
bool ComboAsk(uint8_t* combo, int index);

}  // namespace kex
