#include "bridge.h"
#include "perf.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "career.h"
#include "command.h"
#include "gamecode.h"
#include "gamedata.h"
#include "lab.h"
#include "log.h"
#include "paths.h"
#include "natives.h"
#include "scripttick.h"
#include "squad.h"
#include "treeguard.h"
#include "worldwatch.h"

namespace kex {

namespace {

const uint32_t kSevPlayerIsValidSlot = 0x0D6E3E53, kSevPlayerSlotToIndex = 0x18E183E8, kGetPlayerName = 0x406B4B20,
               kSevResurrectPlayer = 0xC0AC4551, kSevMapPlayerPed = 0x2E6A11AD, kSevCreatePed = 0xF9F0D9BB,
               kSevOnAnyPedJoinedNetgame = 0x04C3C6D6, kSevInduceEvent = 0xF7669E49, kSevInduceEventArgs = 0xF69FEF47,
               kDoesPedExist = 0xF7C8D072, kIsPedDead = 0xF990EBB2, kDeletePedCorpse = 0x85F66883, kGetPedModel = 0x25F5E8E1, kNetworkCreatePedCorpse = 0x2DC1E880, kSevOnPedUseStreak = 0x43F36B61,
               kGetPedHealth = 0x0ECC91AC, kGetPedCoords = 0x9E3ED6AF,
               kHudScoreboardKillDeath = 0x61D1AF52, kHudScoreboardShow = 0xF068DFC8, kUiSet = 0xA2A179B2;
// The "KILLED BY" panel of the dead screen: the killer's name as a network player's name tag, and the plain text
// piece next to it that the game's spectator script uses when a mode gives the name as text.
const uint32_t kDeadNameTag = 0xC3378C96, kDeadNameText = 0xFCFCBC6C;  // "DeadVendetta.Name.gnPlayer", "DeadVendetta.Name"
// UI_SET(property, 2, kind, piece, kind, value): the properties and value kinds used here.
const uint32_t kUiVisible = 0, kUiPlayerNumber = 21, kUiInt = 513, kUiBool = 257;

const uint32_t kSlots = 16;
const int kScoresGlobal = 6004;  // the mode script's score per player (in the script the game runs)
// The mode scripts' player table: 16 rows, one per player slot, a count word before row 0. Two layouts: the versus
// modes' (Deathmatch, Team Deathmatch, Gang Wars: rows of 55 script words, measured in the running game, where the
// scripts on disk say 52) and Dead Men Walking's (the co-op script: rows of 50 words). Offsets of the fields used
// here, in bytes. The table is found by its layout when the mode script asks for a player's name.
struct Layout {
    const char* what;
    int global;  // the script global of the table's count word
    int rowBytes;
    int active, alive, joinState, respawnState, streamState, ped, name, team, deaths, kills, assists, spawnPoint, spawnPlace, diedEvent,
        respawnEvent, streamEvent;
    int respawnArgs;   // the words a player's computer sends with its respawn request
    int respawnReady;  // the respawn state in which the mode script takes a request (-1: whenever the player is dead)
};
// (The running versus script has a three-word position after the spawn point field, so the event fields sit 12
// bytes later than in the scripts on disk.)
const Layout kVersus{"versus", kPlayerTableGlobal, 55 * 4, 0, 8, 32, 36, 44, 72, 76, 124, 136, 140, 148, 160, 164, 188, 192, 204, 3, -1};
// Dead Men Walking: no teams (team -1: everybody is on the human's side), the spawn place is the position in the
// spawn stream request at word 10, and a dead player may only ask to come back once the script has counted a life
// off (respawn state 3; a player without lives left stays down until the script brings everybody back).
const Layout kCoop{"co-op", kCoopTableGlobal, 50 * 4, 0, 8, 32, 36, 40, 68, 72, -1, 132, 136, 144, 152, 48, 168, 172, 184, 1, 3};
const Layout* const kLayouts[] = {&kVersus, &kCoop};
const Layout* g_layout = &kVersus;  // the layout of the table found, script thread only
inline const Layout& Lay() { return *g_layout; }
const int kNameBytes = 32;
// A bot only counts while its match's mode script is running its event loop. Longer silence than this: the match is
// gone, and a new match must not start with yesterday's bots in its slots.
const unsigned long kStaleMs = 60000;  // (a mode script can wait 13 to 24 s inside one event: Payne Killer's change of specials)
const unsigned long kStaleInLobbyMs = 3000;
const unsigned long kNoteStaleMs = 10000;  // the note for the next load of this library (BridgeKeepNote)
const unsigned long kRespawnAfterMs = 5000, kRespawnRetryMs = 12000;
const int kRespawnTries = 3;
const unsigned long kLostBodyMs = 2000;  // alive for the script and no body for this long: the body is made again
// A fighter's health runs from 200 (unhurt) down to 100; below that it is dying. A new body stands within a few
// metres of the spawn spot it was made at.
const int kHurtHealth = 100;
const float kAtSpot = 6.0f;

struct Bot {
    bool in = false;
    uint32_t model = 0;
    uint32_t modelBefore = 0;  // the body it had before another was asked for (BridgeSetBody); 0 = none was
    char name[kNameBytes] = {};
    bool respawnAsked = false, streamAnswered = false, noTableLogged = false, outLogged = false;
    unsigned long askedAt = 0;  // on the caller's "dead for" clock
    // The mode script has brought the bot back to life at this spot, and the new body is still to be made.
    bool bodyOwed = false;
    float spot[3] = {}, heading = 0;
    int bodyTries = 0;
    int tries = 0, lives = 0;
    // Its living body is being changed for another (BridgeSwapBody): the old one goes without a death, the new one
    // has the new model; the mode script holds the bot for alive all the while.
    bool swapping = false;
    unsigned long waitingSince = 0;  // co-op: since when the mode script has held it for "joined, waiting" (BridgeCoopStep)
    uint32_t waitingState = 0;       // (the join state it has held since then)
    unsigned long madeAt = 0;        // when its body was last made (GetTickCount); 0: never
};

Bot g_bots[kSlots];                  // script thread only
const uint8_t* g_table = nullptr;    // row 0 of the player table, script thread only
const uint8_t* g_notTables[4] = {};  // name buffers already found not to be in a player table
int g_notTableNext = 0;
int g_answers = 0;                   // "valid slot" answers given for bots, for the log

std::atomic<bool> g_on{false};
std::atomic<NativeFn> g_gameValid{nullptr}, g_gameIndex{nullptr}, g_gameName{nullptr}, g_gameResurrect{nullptr},
    g_gameMap{nullptr}, g_gameShowBoard{nullptr}, g_gameUiSet{nullptr};
uint32_t g_lastNumberAsked = kSlots;  // the slot of the last "player number of this slot" question; script thread only
uint32_t g_deadKiller = kSlots;       // the slot whose player number the dead screen's name tag was given

// Two functions of the game, taken from the code of its own command SEV_INDUCE_EVENT_ARGS: the one that turns a
// script's pointer argument into a real address, and the one that raises an event with arguments.
#if defined(_WIN32) && !defined(_WIN64)
using ResolveFn = uint8_t*(__fastcall*)(uint32_t* argumentSlot, uint32_t unused, void* thread);
using RaiseFn = void(__cdecl*)(uint32_t eventId, const uint32_t* args, uint32_t count);
#else
using ResolveFn = uint8_t* (*)(uint32_t*, uint32_t, void*);
using RaiseFn = void (*)(uint32_t, const uint32_t*, uint32_t);
#endif
ResolveFn g_resolve = nullptr;
RaiseFn g_raise = nullptr;

const uint8_t* CallTarget(const uint8_t* call) {
    int32_t rel = 0;
    memcpy(&rel, call + 1, sizeof rel);
    return call + 5 + rel;
}

bool FindGameFunctions() {
    static bool unexpected = false;
    if (g_raise) return true;
    if (unexpected) return false;
    auto handler = (const uint8_t*)NativeHandler(kSevInduceEventArgs);
    if (!handler || !IsGameMemory(handler, 42)) return false;
    PatternResult match = FindPattern(
        handler, handler + 42,
        "56 8B 74 24 08 8B 46 0C 57 8B 38 8D 48 04 8B 06 50 E8 ? ? ? ? 8B 4E 0C 8B 51 08 52 50 57 E8 ? ? ? ? 83 C4 0C 5F 5E C3");
    if (match.first != handler) {
        unexpected = true;
        Log("bridge: the game's event command does not look as expected; the bridge stays off");
        return false;
    }
    const uint8_t* resolve = CallTarget(handler + 17);
    const uint8_t* raise = CallTarget(handler + 31);
    if (!IsGameMemory(resolve, 16) || !IsGameMemory(raise, 16)) return false;
    g_resolve = (ResolveFn)resolve;
    g_raise = (RaiseFn)raise;
    return true;
}

uint32_t Word(const uint8_t* at) {
    uint32_t v = 0;
    memcpy(&v, at, sizeof v);
    return v;
}

uint32_t SlotHandle(uint32_t slot) { return 0x80000000u | (slot + 1); }
uint32_t SlotOfHandle(uint32_t handle) { return (handle & 0x7FFFFFFFu) - 1; }

// A row's team: 0 or 1 in a team mode, -1 where everybody fights everybody; 0 for all in co-op (no team field).
int TeamIn(const uint8_t* row) { return Lay().team >= 0 ? (int)Word(row + Lay().team) : 0; }

// The script word before row 0 is the row count, and a row's "fighter" field holds the handle of its slot once the
// script has set the row up (zero before that). At least one row must be set up.
bool LooksLikeTable(const uint8_t* row0, const Layout& layout) {
    if (!IsReadableMemory(row0 - 4, 4 + kSlots * layout.rowBytes)) return false;
    if (Word(row0 - 4) != kSlots) return false;
    int setUp = 0;
    for (uint32_t i = 0; i < kSlots; ++i) {
        uint32_t ped = Word(row0 + i * layout.rowBytes + layout.ped);
        if (ped == SlotHandle(i)) ++setUp;
        else if (ped != 0) return false;
    }
    return setUp > 0;
}
bool LooksLikeTable(const uint8_t* row0) { return LooksLikeTable(row0, Lay()); }

// Lab aid: where the table is, kept in the game process's environment, so a freshly loaded build of this library
// knows it in the middle of a match (the script only asks for a name, which is how the table is found, at a join).
const char kTableNote[] = "KEX_PLAYER_TABLE";

void NoteTable() {
    char text[24];
    snprintf(text, sizeof text, "%p,%d", (const void*)g_table, g_layout == &kCoop ? 1 : 0);
    _putenv_s(kTableNote, text);
}

void RecallTable() {
    static bool tried = false;
    if (g_table || tried) return;
    tried = true;
    const char* text = getenv(kTableNote);
    if (!text) return;
    char* end = nullptr;
    auto row0 = (const uint8_t*)(uintptr_t)strtoull(text, &end, 16);
    const Layout* layout = end && *end == ',' && strtol(end + 1, nullptr, 10) == 1 ? &kCoop : &kVersus;
    if (!row0 || !LooksLikeTable(row0, *layout)) return;
    g_table = row0;
    g_layout = layout;
    Log("bridge: the player table (%s) is where the last build of this library found it", layout->what);
}

// Lab aid, like the table note: which slots hold bots, so a freshly loaded build of this library carries on with the
// bots of a running match instead of bringing them in a second time. The note says when it was written and is only
// believed while it is fresh (it is not erased: this library is stopped, and forgets its bots, right before the next
// build is loaded).
const char kBotsNote[] = "KEX_BOTS";

const uint8_t* Row(uint32_t slot) {
    RecallTable();
    if (!g_table || slot >= kSlots || !LooksLikeTable(g_table)) return nullptr;
    return g_table + slot * Lay().rowBytes;
}

// The slot whose name field `buffer` is, or -1. Learns where the table is on the way. `tagged` is the script's own
// form of the pointer, for the log.
int SlotOfNameBuffer(const uint8_t* buffer, uint32_t tagged) {
    if (g_table) {
        ptrdiff_t off = buffer - g_table - Lay().name;
        if (off >= 0 && off < (ptrdiff_t)(kSlots * Lay().rowBytes) && off % Lay().rowBytes == 0) return (int)(off / Lay().rowBytes);
    }
    for (const uint8_t* seen : g_notTables) {
        if (seen == buffer) return -1;
    }
    for (const Layout* layout : kLayouts) {
        for (uint32_t slot = 0; slot < kSlots; ++slot) {
            const uint8_t* row0 = buffer - layout->name - slot * layout->rowBytes;
            if (!LooksLikeTable(row0, *layout)) continue;
            if (row0 != g_table || layout != g_layout) {
                Log("bridge: found the mode script's player table, %s layout (it asked for the name of slot %u, script pointer 0x%08X)",
                    layout->what, (unsigned)slot, (unsigned)tagged);
            }
            g_table = row0;
            g_layout = layout;
            NoteTable();
            return (int)slot;
        }
    }
    g_notTables[g_notTableNext] = buffer;
    g_notTableNext = (g_notTableNext + 1) % 4;
    static int logged = 0;
    if (logged < 8 && IsReadableMemory(buffer - Lay().name - 4, Lay().name + 4)) {
        ++logged;
        const uint8_t* next = buffer - Lay().name + Lay().rowBytes;
        bool more = IsReadableMemory(next, 2 * Lay().rowBytes);
        Log("bridge: a name was asked into %p (script pointer 0x%08X), not a player table row: words before it %X %X %X ... %X; "
            "the next two rows would hold %X and %X",
            buffer, (unsigned)tagged, (unsigned)Word(buffer - Lay().name - 4), (unsigned)Word(buffer - Lay().name),
            (unsigned)Word(buffer - Lay().name + 4), (unsigned)Word(buffer - 4), more ? (unsigned)Word(next + Lay().ped) : 0xBAD,
            more ? (unsigned)Word(next + Lay().rowBytes + Lay().ped) : 0xBAD);
    }
    return -1;
}

// The mode's rule for "may this player come in now": a script function kept in a global. Run and Stun and Last Man
// Standing let nobody in once the match is set up, and a bot arrives a few seconds after the host, so it would watch
// the whole match. When a bot still waits after the game has started, the game's own rule (in once the game has
// started) stands in for the mode's; the mode's rule is put back when no bot waits any more.
const int kJoinRuleGlobal = 2618;
const uint32_t kOwnJoinRule = 0x75FF, kScriptCodeMost = 0x100000;
uint32_t g_modeJoinRule = 0;  // the mode's rule while the game's own stands in, 0 = it does not
const int kGameStartedGlobal = 196;  // (what the game's own rule answers with)
const unsigned long kRefusedMs = 2000;
unsigned long g_refusedSince = 0;  // since when a bot has waited although the game has started, 0 = none does

bool g_coopMode = false;  // the match is Dead Men Walking (BridgeCoopMode), script thread only
int g_enemiesKept = 0;    // co-op enemies made this computer's instead of a bot's, this match (CreatePedHandler)
std::atomic<NativeFn> g_gameCreatePed{nullptr}, g_gameCorpse{nullptr}, g_gameUseStreak{nullptr};
uint32_t g_streakEvent[kSlots] = {};  // each bot's "uses a Burst" event, as the mode script bound it (UseStreakHandler)
// A mode's own rule is one of its own functions, at the end of its script; the game's own rule is in the framework at
// the start, at a place that differs per script build (0x75FF in the versus scripts, 0x7FCB in Dead Men Walking's,
// where it is the rule already). A rule below this is left alone: kOwnJoinRule could be the middle of a function there.
const uint32_t kModeRulesFrom = 0x10000;

void KeepJoinRule() {
    if (g_layout != &kVersus || !g_table || g_coopMode) return;  // (the rule and the "started" flag are the versus scripts' globals)
    auto rule = (uint8_t*)BridgeGlobal(kJoinRuleGlobal);
    const uint8_t* started = BridgeGlobal(kGameStartedGlobal);
    if (!rule || !IsWritableMemory(rule, 4) || !started || !IsReadableMemory(started, 4)) return;
    bool waiting = false;
    for (uint32_t slot = 1; slot < kSlots; ++slot) {
        const uint8_t* row = g_bots[slot].in ? Row(slot) : nullptr;
        waiting = waiting || (row && Word(row + Lay().active) && Word(row + Lay().joinState) != 0);
    }
    // The mode's own rule goes first: it may do more than answer (Run and Stun's puts the one who waits among the
    // runners and then says no; Time Attack's sets their clock and says yes). Only a bot that still waits a while
    // after the game has started was refused.
    const unsigned long tick = GetTickCount();
    if (!waiting || !Word(started)) g_refusedSince = 0;
    else if (!g_refusedSince) g_refusedSince = tick;
    const bool refused = g_refusedSince && tick - g_refusedSince >= kRefusedMs;
    const uint32_t now = Word(rule);
    if (refused && !g_modeJoinRule && now && now != kOwnJoinRule && now >= kModeRulesFrom && now < kScriptCodeMost) {
        g_modeJoinRule = now;
        WriteMemory(rule, kOwnJoinRule);
        Log("bridge: this mode lets nobody in after its start (rule 0x%X); the game's own rule stands in until the bots are in", (unsigned)now);
    } else if (!waiting && g_modeJoinRule) {
        if (now == kOwnJoinRule) WriteMemory(rule, g_modeJoinRule);
        Log("bridge: the bots are in; the mode's own rule for joining is back (0x%X)", (unsigned)g_modeJoinRule);
        g_modeJoinRule = 0;
    }
}

// True from the moment the game is told to take the player out of the match until the bots are forgotten: no body
// is made or ordered about any more.
bool g_leaving = false;
bool g_quitAsked = false;    // the bodies were taken out for the pause menu's "quit?" question (BridgeWatchSession)
bool g_keepRagdoll = false;  // lab quit drill: this drill's take-out leaves the ragdolls on, the way before 2026-12-04

// Lab: whether a take-out leaves the bodies' ragdolls on, the way before 2026-12-04 (word keepragdoll, and every second
// quit drill).
bool KeepRagdoll() { return g_keepRagdoll || LabOption("keepragdoll"); }

// The body of a bot that left the match (BridgeLeave) is handed to the game's "delete corpse", which removes it a
// moment later (0.75 to 3.8 s); until then it is still in the world, ragdoll and all. A bot leaves 1.5 to 4 s after a
// death, so it often leaves a dead body behind: for kBodyGoingMs the player's leave takes that body out and watches it
// with the others (BodyOfBots). (Only that long: a player who joins the slot later has a body of the same handle.)
unsigned long g_bodyGoingSince[kSlots] = {};  // when the body was handed over; 0: none. Script thread only.
const unsigned long kBodyGoingMs = 10000;

// Whether the slot's body is the bots' to take out and watch when the player leaves: its bot's, or the body a bot that
// left the slot handed over a moment ago.
bool BodyOfBots(uint32_t slot, unsigned long now) {
    return g_bots[slot].in || (g_bodyGoingSince[slot] && now - g_bodyGoingSince[slot] < kBodyGoingMs);
}

// The bots' bodies taken out of the world when the player leaves (TakeOutBotBodies), watched until the game has deleted
// them all (BodyWatchStep).
struct BodyWatch {
    const char* why = nullptr;  // why they were taken out; null: no watch
    unsigned long since = 0, againAt = 0, lookAt = 0;
    int left = -1, placed = -1;  // (-1: not looked at yet)
};
BodyWatch g_bodyWatch;

void ForgetBots(const char* why) {
    g_leaving = g_quitAsked = g_keepRagdoll = false;
    for (unsigned long& since : g_bodyGoingSince) since = 0;
    for (uint32_t& event : g_streakEvent) event = 0;
    g_bodyWatch = BodyWatch{};
    g_coopMode = false;
    g_enemiesKept = 0;
    g_modeJoinRule = 0;
    g_refusedSince = 0;
    bool any = false;
    for (Bot& bot : g_bots) {
        any = any || bot.in;
        bot = Bot{};
    }
    if (any) Log("bridge: all bots forgotten (%s)", why);
    g_table = nullptr;
    g_layout = &kVersus;
    g_answers = 0;
}

// True when `slot` holds a bot of a match that is still running.
bool IsBot(uint32_t slot) {
    if (slot >= kSlots || !g_bots[slot].in) return false;
    const unsigned long quiet = ScriptTickQuietMs();
    if (quiet > kStaleMs || (quiet > kStaleInLobbyMs && GameLobbyState() > 0)) {
        ForgetBots("the mode script has stopped");
        return false;
    }
    return true;
}

// The game writes a command's result where its first argument was, so every handler here reads its arguments
// before it passes the call on.
void KEX_NATIVE_CALL ValidSlotHandler(NativeCall* call) {
    uint32_t slot = call->argCount >= 1 ? call->args[0] : kSlots;
    NativeFn game = g_gameValid.load();
    if (game) game(call);
    if (call->results[0] || !IsBot(slot)) return;
    call->results[0] = 1;
    if (++g_answers <= 3) Log("bridge: told the mode script that slot %u is in use (answer %d)", (unsigned)slot, g_answers);
}

void KEX_NATIVE_CALL SlotToIndexHandler(NativeCall* call) {
    uint32_t slot = call->argCount >= 1 ? call->args[0] : kSlots;
    g_lastNumberAsked = slot;
    NativeFn game = g_gameIndex.load();
    if (game) game(call);
    static uint32_t logged = 0;  // one bit per slot
    if (slot < kSlots && !(logged & (1u << slot)) && (slot == 0 || g_bots[slot].in)) {
        logged |= 1u << slot;
        Log("bridge: the game's player number for slot %u is %d", (unsigned)slot, (int)call->results[0]);
    }
}

// The dead screen. The game's spectator script asks for the killer's player number, gives it to the name tag and
// shows the tag. A bot is no network player, so its tag would stay empty: the tag is kept hidden then, and the plain
// text piece beside it shows the bot's name (it is a piece that shows text as written).
void KEX_NATIVE_CALL UiSetHandler(NativeCall* call) {
    NativeFn game = g_gameUiSet.load();
    if (call->argCount < 6 || call->args[3] != kDeadNameTag || call->args[1] != 2) {
        if (game) game(call);
        return;
    }
    const uint32_t property = call->args[0];
    if (property == kUiPlayerNumber) g_deadKiller = g_lastNumberAsked;
    const bool byBot = property == kUiVisible && call->args[5] == 1 && IsBot(g_deadKiller) && !LabOption("nokillername");
    if (byBot) call->args[5] = 0;
    if (game) game(call);
    if (!byBot || !game) return;
    uint8_t* text = FindPiece(kDeadNameText);
    if (!text || !PieceIsKind(text, kKindText)) return;
    PieceSetText(text, g_bots[g_deadKiller].name);
    uint32_t show[6] = {kUiVisible, 2, kUiInt, kDeadNameText, kUiBool, 1};
    NativeCall shown{call->thread, show, 6, show};
    game(&shown);
    static int said = 0;
    if (said++ < 3) Log("bridge: the dead screen names the bot '%s' as the killer", g_bots[g_deadKiller].name);
}

void KEX_NATIVE_CALL NameHandler(NativeCall* call) {
    uint32_t size = call->argCount >= 3 ? call->args[0] : 0, tagged = call->argCount >= 3 ? call->args[1] : 0;
    const uint8_t* buffer = size && g_resolve ? g_resolve(&call->args[1], 0, call->thread) : nullptr;
    NativeFn game = g_gameName.load();
    if (game) game(call);
    if (!buffer) return;
    int slot = SlotOfNameBuffer(buffer, tagged);
    if (slot < 0 || !IsBot((uint32_t)slot)) return;
    uint32_t room = size < (uint32_t)kNameBytes ? size : (uint32_t)kNameBytes;
    if (room == 0 || !IsWritableMemory(buffer, room)) return;
    auto out = (char*)buffer;
    strncpy(out, g_bots[slot].name, room - 1);
    out[room - 1] = 0;
    Log("bridge: gave slot %d the name '%s'", slot, g_bots[slot].name);
}

float SlotFloat(uint32_t bits) {
    float v;
    memcpy(&v, &bits, sizeof v);
    return v;
}

// A body is owed and the old one is still alive after this many tries (about two seconds): it is ended.
const int kOldBodyTries = 8;
const int kFullHealth = 300;  // (a bot body: as squad.cpp)
const uint32_t kSetPedHealth = 0x0A325D05, kIsPedInjured = 0x2530A087, kReviveInjuredPed = 0x14D3E6E3, kSetPedCoordsNoOffset = 0x293C3D75,
               kSetPedHeadingCommand = 0xE9288F19;

// True when the slot's body is the new one the mode script asked for: alive, unhurt and at the spawn spot. (The old
// body can read as "exists and is not dead" for a moment while the game removes it.)
bool HasNewBody(void* thread, uint32_t handle, const Bot& bot) {
    if (!Call(thread, kDoesPedExist, handle).Bool() || Call(thread, kIsPedDead, handle).Bool()) return false;
    // (While a living body is changed for another, the old one stands at the very spot: only the new model counts.)
    if (bot.swapping && (uint32_t)Call(thread, kGetPedModel, handle).Int() != bot.model) return false;
    if (Call(thread, kGetPedHealth, handle).Int() <= kHurtHealth) return false;
    CommandResult at = Call(thread, kGetPedCoords, handle);
    const float dx = at.Float(0) - bot.spot[0], dy = at.Float(1) - bot.spot[1], dz = at.Float(2) - bot.spot[2];
    return dx * dx + dy * dy + dz * dz < kAtSpot * kAtSpot;
}

// A dead body the game has not turned into a corpse is not removed by DELETE_PED_CORPSE: that command removes corpses
// and bodies that carry a corpse number (seen: a bot stayed down for the rest of the match while another kept
// shooting at its body). After this many tries (about a second) the body is given its own event id as that number
// (one field of the body), and the game's command then removes it its own way.
const int kStuckBodyTries = 4;
const uint32_t kPedOfHandle = 0x1A27F0;  // the game's "fighter with this event id", checked by its bytes before use
const char kPedOfHandleBytes[] = "8B 44 24 04 85 C0 79 4A 55 56 8B 35 ?? ?? ?? ?? 57 8B 7E 08 25 FF FF FF 7F 33 ED 33";
const int kOtherBodyTries = 24;  // tries (about 6 s) before a body that was asked for (BridgeSetBody) is given up

// The game's object of the body with this handle, or null: the game's own lookup, and the object must carry the
// handle's event id. Only a handle with an event id is looked up (top bit set): a bot's, or SlotHandle(slot) for a
// player's body, which the mode script gives that id (SEV_MAP_PLAYER_PED writes it into the body). The game's lookup
// of any other handle, a place in its pool of bodies (the kind GET_PLAYER_PED gives), goes through the part of its code
// that it protects, and the plugin never calls into that.
uint8_t* PedOfHandle(uint32_t handle) {
    if (!(handle & 0x80000000u)) return nullptr;
    typedef uint8_t*(__cdecl * PedOfHandleFn)(uint32_t);
    const uint8_t* find = CheckedCode(kPedOfHandle, kPedOfHandleBytes);
    uint8_t* ped = find ? ((PedOfHandleFn)find)(handle) : nullptr;
    uint32_t id = 0;
    return ped && IsWritableMemory(ped + kPedCorpseNumber, 4) && ReadMemory(ped + kPedEventId, &id) && id == (handle & 0x7FFFFFFFu) ? ped : nullptr;
}

// The game's pool of bodies, from the address its own lookup (kPedOfHandle) reads at +12: +0 the bodies, +4 one byte
// each (0x80: free), +8 how many, +0xC bytes a body. Only reads.
bool ReadBodyPool(BodyPool* out) {
    const uint8_t* find = CheckedCode(kPedOfHandle, kPedOfHandleBytes);
    uint32_t holder = 0, pool = 0;
    BodyPool p;
    if (!find || !ReadMemory(find + 12, &holder) || !ReadMemory((const uint8_t*)(uintptr_t)holder, &pool) || !pool) return false;
    const auto* at = (const uint8_t*)(uintptr_t)pool;
    if (!ReadMemory(at, &p.bodies) || !ReadMemory(at + 4, &p.marks) || !ReadMemory(at + 8, &p.size) || !ReadMemory(at + 12, &p.each) || p.size <= 0 ||
        p.size > 4096 || !p.each)
        return false;
    *out = p;
    return true;
}

// Lab: true while a file of this name lies beside the library (a switch that can be set during a run), in a game the
// lab started (lab.h LabGame); in the owner's own game never.
bool LabFile(const wchar_t* name) {
    if (!LabGame()) return false;
    wchar_t path[MAX_PATH];
    LogicFile(name, path);
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

void MarkStuckBody(uint32_t slot, uint32_t handle) {
    if (LabFile(L"MP3Kex.nomark")) return;  // (lab: to see what a match is like without this step)
    uint8_t* ped = PedOfHandle(handle);
    uint32_t number = 0;
    const bool known = ped && ReadMemory(ped + kPedCorpseNumber, &number);
    if (known && !number) WriteMemory(ped + kPedCorpseNumber, handle & 0x7FFFFFFFu);
    WorldWatchNote(ped, "slot %u's dead body marked as a corpse (it had %s)", (unsigned)slot, !known ? "no readable number" : number ? "a number" : "none");
    Log("bridge: slot %u's dead body is still there: %s", (unsigned)slot,
        !known ? "it could not be found the checked way, left alone" : number ? "it carries a corpse number already" : "marked as a corpse for the game to remove");
}

// The physics level's table of the pieces in it (32 bytes a number), as the game's own code finds it; 0 when not found.
// (Layout from the game's own code that clears a body: body +0x17C0 = its ragdoll piece, that +0x64 = the piece's
// cache entry, that +0xE8 = the piece simulated now, its word +8 = number in the physics level; the level's table at
// +0x50 has 32 bytes a number, +0x1C the piece, that +4 its shape record, that +0xC the shape.) Only reads.
const uint32_t kLevelUse = 0x902D84;  // code that holds the physics level's address
const char kLevelUseBytes[] = "6A 00 8D 4E 20 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 85 C9 74 12 8B 86 E8 00 00 00 0F B7";
uint32_t LevelTable() {
    const uint8_t* use = CheckedCode(kLevelUse, kLevelUseBytes);
    const uint8_t* level = nullptr;
    uint32_t holder = 0, table = 0;
    if (!use || !ReadMemory(use + 12, &holder) || !ReadMemory((const uint8_t*)(uintptr_t)holder, &level) || !level || !ReadMemory(level + 0x50, &table)) return 0;
    return table;
}

// A body's ragdoll as the physics level holds it (only reads): whether it is simulated in the level now, and whether
// the level's place for it has lost its shape (first taken for what the game's clear of a match crashed on, face A).
struct RagdollLook {
    uint32_t piece = 0, entry = 0, live = 0, shown = 0, shapes = 0, shape = 0;
    uint16_t own = 0xFFFF, number = 0xFFFF;
    bool placed = false, bad = false;
};
RagdollLook LookAtRagdoll(const uint8_t* ped, uint32_t table) {
    RagdollLook r;
    if (!ped || !table || !ReadMemory(ped + kPedRagdoll, &r.piece) || !r.piece) return r;
    ReadMemory((const uint8_t*)(uintptr_t)r.piece + 8, &r.own), ReadMemory((const uint8_t*)(uintptr_t)r.piece + 0x64, &r.entry);
    if (r.entry) ReadMemory((const uint8_t*)(uintptr_t)r.entry + 0xE8, &r.live);
    if (r.live) ReadMemory((const uint8_t*)(uintptr_t)r.live + 8, &r.number);
    r.placed = r.live && r.number != 0xFFFF && ReadMemory((const uint8_t*)(uintptr_t)table + r.number * 32u + 0x1C, &r.shown);
    r.shown &= ~0xFu;
    if (r.placed && r.shown) ReadMemory((const uint8_t*)(uintptr_t)r.shown + 4, &r.shapes);
    if (r.shapes) ReadMemory((const uint8_t*)(uintptr_t)r.shapes + 0xC, &r.shape);
    r.bad = r.placed && (!r.shown || !r.shapes || !r.shape);
    return r;
}

// Takes a body out of the world the way a dead one is before its bot comes back (MarkStuckBody): it carries its own
// event id as its corpse number, and the game's "delete corpse" removes it, a moment later. True when that was done.
// When the player leaves the match (leaving), the body is deleted at once (DeleteNow, which says why). Should the game
// keep it all the same, it is made harmless to wait first:
//   - its ragdoll is switched off. In a network match the game's take-out moves only a body on its feet out of the
//     physics world: a falling, knocked over or dead body keeps its ragdoll in there until the game gets round to
//     deleting it (0.75 to 3.8 s, measured). Switched off, the ragdoll goes back to the body's animation, out of the
//     physics world, and none starts again before the body is gone. (First taken for the cause of the owner's crash
//     of 2026-12-04, face A; the cause was the waiting body itself. Lab word keepragdoll: as before.)
//   - a living body drops what it is doing (a point route holds a place in the game's pool, a roll or a throw plays a
//     clip: a body busy that way was seen kept by the game for seconds at a match's end) and its weapons: a dead body
//     has dropped its weapon before the game deletes it, a living one taken out this way would still hold it. (Lab
//     file MP3Kex.keepweapons: the weapons stay, as before.)
// `falling` counts the bodies that were in their ragdoll.
const uint32_t kClearPedTasksNow = 0xBC045625, kRemoveAllPedWeapons = 0xA44CE817, kSetPedCanRagdoll = 0xCF1384C4, kIsPedRagdollNow = 0xC833BBE1;

// A leaving body is deleted at once with the game's own DELETE_PED. "Delete corpse" only marks a body for the game
// to delete later: 0.25 to 2.2 s for the bodies of a take-out (a living one was seen in the world's list for 43 s),
// and the game clears the match the moment the player answers the quit question (the owner answered in 0.42 s). The
// clear makes a list of everything in the world first and then deletes it thing by thing, and a bot's body still
// waiting to be deleted was met there already destroyed: the game ran code in freed memory and crashed (r180, r245,
// r274, r298, r310; a body in the game's pool of bodies each time). With DELETE_PED no body is left for the clear
// (lab, 2026-12-05: every body gone at once in 6 take-outs; a quit answered 0.6 s after the question was clean, and the
// bots came back when the player stayed). The mark comes first because a dead body deleted unmarked leaves a copy of
// itself behind as a corpse of the game's own, a body nobody holds. DELETE_PED takes the variable that holds the
// handle (it sets it to 0), so the handle goes to the game in a script cell (command.h ScriptCell). The game leaves a
// body alone whose network part belongs to another computer (+0x38) or is passing to one (+0x3A not 0xFF); that body
// waits for the game as before and the log says why. True when the body is gone. (Lab file MP3Kex.nodeleteped: the
// bodies wait for the game.)
const uint32_t kDeletePed = 0x13EFB9A0;
bool DeleteNow(void* thread, uint32_t handle) {
    if (LabFile(L"MP3Kex.nodeleteped")) return false;
    const uint32_t ref = ScriptCell(handle);
    if (!ref) {
        static bool said = false;
        if (!said) Log("bridge: no script cell for DELETE_PED (texts and cells cannot be handed to the game): the bots' bodies wait for the game");
        said = true;
        return false;
    }
    if (WorldWatchOn()) WorldWatchNote(PedOfHandle(handle), "slot %u's body handed to DELETE_PED", (unsigned)SlotOfHandle(handle));
    TreeGuardBeforeDelete(PedOfHandle(handle));
    Call(thread, kDeletePed, ref);
    const uint8_t* ped = PedOfHandle(handle);
    if (!ped) return true;
    uint32_t network = 0;
    uint8_t remote = 0, passing = 0xFF;
    if (ReadMemory(ped + kPedNetwork, &network) && network) {
        ReadMemory((const uint8_t*)(uintptr_t)network + 0x38, &remote);
        ReadMemory((const uint8_t*)(uintptr_t)network + 0x3A, &passing);
    }
    Log("bridge: the game kept slot %u's body at %p after DELETE_PED (network part %08X, another computer's %u, passing to %u); it waits for the game",
        (unsigned)SlotOfHandle(handle), (const void*)ped, (unsigned)network, (unsigned)remote, (unsigned)passing);
    return false;
}

bool TakeOut(void* thread, uint32_t handle, bool leaving = false, int* falling = nullptr) {
    uint8_t* ped = PedOfHandle(handle);
    uint32_t number = 0;
    if (!ped || !Call(thread, kDoesPedExist, handle).Bool() || !ReadMemory(ped + kPedCorpseNumber, &number)) return false;
    const bool dead = Call(thread, kIsPedDead, handle).Bool();
    if (leaving) {
        if (falling && Call(thread, kIsPedRagdollNow, handle, 0).Bool()) ++*falling;
        if (!KeepRagdoll()) Call(thread, kSetPedCanRagdoll, handle, 0);
        if (!dead) {
            Call(thread, kClearPedTasksNow, handle);
            if (!LabFile(L"MP3Kex.keepweapons")) Call(thread, kRemoveAllPedWeapons, handle);
        }
    }
    if (!number) WriteMemory(ped + kPedCorpseNumber, handle & 0x7FFFFFFFu);
    WorldWatchNote(ped, "slot %u's body taken out (%s%s)", (unsigned)SlotOfHandle(handle), dead ? "dead" : "alive", leaving ? ", deleted at once" : "");
    Call(thread, kDeletePedCorpse, handle);
    if (leaving) DeleteNow(thread, handle);
    return true;
}

// Makes the body the mode script asked for. The game does not create a body under an event id that still has one,
// so a corpse that is still lying there is removed first; that can take a moment, hence the tries.
void FreshBodyMade(uint32_t slot);
void MakeOwedBody(void* thread, uint32_t slot) {
    if (g_leaving) return;
    Bot& bot = g_bots[slot];
    const uint32_t handle = SlotHandle(slot);
    ++bot.bodyTries;
    if (!HasNewBody(thread, handle, bot)) {
        const bool exists = Call(thread, kDoesPedExist, handle).Bool();
        if (bot.swapping && exists && !Call(thread, kIsPedDead, handle).Bool()) {
            // A living body that is changed for another is never ended (that would be a death for the mode script):
            // it is taken out again, and should the game keep it, the bot keeps it.
            if (bot.bodyTries >= kOtherBodyTries) {
                Log("bridge: slot %u's body could not be changed for 0x%08X; it keeps its own", (unsigned)slot, (unsigned)bot.model);
                if (bot.modelBefore) bot.model = bot.modelBefore;
                bot.modelBefore = 0;
                bot.bodyOwed = bot.swapping = false;
                return;
            }
            if (bot.bodyTries % 2 == 0) TakeOut(thread, handle);
            return;
        }
        if (exists && Call(thread, kIsPedDead, handle).Bool()) {
            // (Lab option "stuckbody": on the second try already, to see the step work.)
            // Deleted at once, its ragdoll switched off first (TakeOut, as a leaving body): marked and left for the game
            // to delete, a dead body kept its ragdoll in the physics world until the game got round to it, and the
            // physics thread was seen meeting its freed shape (exe+0xCA39A3, r258: 4.5 s after such a mark). (Lab
            // word deadwait: marked and left for the game, as before.)
            if (!LabOption("deadwait")) {
                const bool gone = TakeOut(thread, handle, true) && !Call(thread, kDoesPedExist, handle).Bool();
                if (bot.bodyTries == 1 || gone) Log("bridge: slot %u's dead body was still there: %s", (unsigned)slot, gone ? "deleted at once" : "left for the game to delete");
            } else {
                if (bot.bodyTries % (LabOption("stuckbody") ? 2 : kStuckBodyTries) == 0) MarkStuckBody(slot, handle);
                Call(thread, kDeletePedCorpse, handle);
            }
        } else if (exists && bot.bodyTries >= kOldBodyTries) {
            // The old body is still alive: shot down but not dead. (The game's "last man standing" lets a fighter lie
            // wounded for most of a minute, and get up again when it shoots its attacker.) The mode script has
            // counted the death and chosen where the bot comes back, so the old body ends here. Should it not die,
            // it is healed and moved to that spot, and is the new body.
            if (bot.bodyTries == kOldBodyTries) {
                Log("bridge: slot %u's old body is still alive (health %d, wounded %d); ending it", (unsigned)slot,
                    Call(thread, kGetPedHealth, handle).Int(), (int)Call(thread, kIsPedInjured, handle).Bool());
            }
            if (bot.bodyTries < 3 * kOldBodyTries) {
                Call(thread, kSetPedHealth, handle, 0, 0);
            } else {
                Call(thread, kReviveInjuredPed, handle);
                Call(thread, kSetPedHealth, handle, kFullHealth, 0);
                Call(thread, kSetPedCoordsNoOffset, handle, bot.spot[0], bot.spot[1], bot.spot[2] + 1.0f);
                if (bot.bodyTries == 3 * kOldBodyTries) Log("bridge: slot %u's old body did not die; it was healed and moved to the spawn spot", (unsigned)slot);
            }
        }
        if (!Call(thread, kDoesPedExist, handle).Bool()) {
            if (bot.modelBefore && bot.bodyTries >= kOtherBodyTries) {
                Log("bridge: the game did not make slot %u's other body 0x%08X; back to 0x%08X", (unsigned)slot, (unsigned)bot.model, (unsigned)bot.modelBefore);
                bot.model = bot.modelBefore;
                bot.modelBefore = 0;
            }
            Call(thread, kSevCreatePed, handle, bot.model, bot.spot[0], bot.spot[1], bot.spot[2], bot.heading, false, false);
        }
    }
    const bool made = HasNewBody(thread, handle, bot);
    if (made) bot.bodyOwed = bot.swapping = false, bot.modelBefore = 0, bot.madeAt = GetTickCount();
    if (made) FreshBodyMade(slot);
    if (made && WorldWatchOn()) WorldWatchNote(PedOfHandle(handle), "slot %u's new body made (try %d)", (unsigned)slot, bot.bodyTries);
    if (made || bot.bodyTries == 1 || bot.bodyTries % 20 == 0) {
        Log("bridge: slot %u's new body at (%.1f, %.1f, %.1f): %s (try %d)", (unsigned)slot, bot.spot[0], bot.spot[1], bot.spot[2],
            made ? "created" : "not yet", bot.bodyTries);
    }
}

void KEX_NATIVE_CALL ResurrectHandler(NativeCall* call) {
    uint32_t handle = call->argCount >= 5 ? call->args[0] : 0;
    uint32_t slot = SlotOfHandle(handle);
    if (!(handle & 0x80000000u) || !IsBot(slot)) {
        NativeFn game = g_gameResurrect.load();
        if (game) game(call);
        return;
    }
    // For a player on another computer the game only moves the body here and that computer brings it back to life.
    // A bot has no other computer, so its body is made again at the spot the mode script chose.
    Bot& bot = g_bots[slot];
    float x = SlotFloat(call->args[1]), y = SlotFloat(call->args[2]), z = SlotFloat(call->args[3]), heading = SlotFloat(call->args[4]);
    // Co-op: the mode script also puts a living player in place this way (when the bot joins, and at a new wave). A
    // living body is moved and healed there, as the game does for a player on this computer; ending it would cost a
    // life.
    if (g_layout == &kCoop && !bot.bodyOwed && Call(call->thread, kDoesPedExist, handle).Bool() && !Call(call->thread, kIsPedDead, handle).Bool() &&
        !Call(call->thread, kIsPedInjured, handle).Bool()) {
        Call(call->thread, kSetPedCoordsNoOffset, handle, x, y, z);
        Call(call->thread, kSetPedHeadingCommand, handle, heading);
        Call(call->thread, kSetPedHealth, handle, kFullHealth, 0);
        bot.respawnAsked = bot.streamAnswered = bot.outLogged = false;
        bot.tries = 0;
        bot.spot[0] = x, bot.spot[1] = y, bot.spot[2] = z, bot.heading = heading;
        Log("bridge: the co-op script puts slot %u's living body at (%.1f, %.1f, %.1f), facing %.0f; moved there", (unsigned)slot, x, y, z, heading);
        return;
    }
    ++bot.lives;
    bot.respawnAsked = bot.streamAnswered = bot.outLogged = false;
    bot.tries = 0;
    bot.bodyOwed = true;
    bot.bodyTries = 0;
    bot.spot[0] = x, bot.spot[1] = y, bot.spot[2] = z, bot.heading = heading;
    Log("bridge: the mode script brings slot %u back at (%.1f, %.1f, %.1f), facing %.0f (life %d)", (unsigned)slot, x, y, z, heading,
        bot.lives);
    MakeOwedBody(call->thread, slot);
}

// Dead Men Walking's enemies: with two players in the match the mode script makes every second enemy the second
// player's (payne_grit_startup sub_20333: SEV_CREATE_PED's seventh argument is "enemy index is odd" once players 0
// and 1 both play). That player's computer runs the enemy, gives it its gun (sub_207A5) and takes its hits. A bot
// partner has no computer, so those enemies stood unarmed here and were gone when hit (owner 2026-12-05). An enemy
// meant for a bot's slot is made this computer's instead, like the ones meant for the human. Lab word: noenemyowner.
void KEX_NATIVE_CALL CreatePedHandler(NativeCall* call) {
    static int told = 0;
    if (g_coopMode && call->argCount >= 8 && LabOption("cooplog") && told < 24) {
        ++told;
        Log("bridge: co-op: a fighter is made (model 0x%08X, seventh word %u, eighth 0x%08X)", (unsigned)call->args[1], (unsigned)call->args[6],
            (unsigned)call->args[7]);
    }
    if (g_coopMode && call->argCount >= 8 && call->args[6] != 0 && IsBot(call->args[6]) && !LabOption("noenemyowner")) {
        if (++g_enemiesKept <= 3 || g_enemiesKept % 20 == 0) {
            Log("bridge: the co-op script made an enemy for slot %u, a bot's: this computer runs it instead (%d so far)", (unsigned)call->args[6],
                g_enemiesKept);
        }
        call->args[6] = 0;
    }
    NativeFn game = g_gameCreatePed.load();
    if (game) game(call);
}

// A player's corpse. When a player asks to respawn, the mode script (SEV_MP_REQUESTRESURRECTPLAYER) lays a corpse
// down in place of the dead body: NETWORK_CREATE_PED_CORPSE (exe 0x86D0E0) makes the stand-in, the lootable one, and
// only flags the body itself for the game to delete later (+0x12A8 |= 2). A bot's dead body then waits with its
// ragdoll still in the physics world, as the bodies of a quit did (mp3 exit crash 12-04): the owner's deathmatch of
// 2026-12-05 crashed in the physics thread on a freed shape (exe+0xCA39A3) 7 to 8 s after two such corpses, as r258
// did after a marked body. The game's corpse is made as always; a bot's body is then deleted at once, its ragdoll
// switched off first (TakeOut, as a leaving body). (Lab word deadwait: the body waits for the game, as before.)
void KEX_NATIVE_CALL CorpseHandler(NativeCall* call) {
    // (The body is read before the game's handler runs: a command's result goes where its first argument was.)
    const uint32_t handle = call->argCount >= 1 ? call->args[0] : 0;
    NativeFn game = g_gameCorpse.load();
    if (game) game(call);
    const uint32_t slot = SlotOfHandle(handle);
    if (!(handle & 0x80000000u) || !IsBot(slot) || g_leaving || LabOption("deadwait")) return;
    if (!Call(call->thread, kDoesPedExist, handle).Bool()) return;
    static int told = 0;
    const bool out = TakeOut(call->thread, handle, true);
    const bool gone = out && !Call(call->thread, kDoesPedExist, handle).Bool();
    if (++told <= 3 || !gone) {
        Log("bridge: the mode script laid slot %u's corpse down; its body %s", (unsigned)slot,
            gone ? "deleted at once" : out ? "left for the game to delete" : "could not be taken out");
    }
}

// A player's Burst. When a player sets one off, the game raises the event the mode script asked for with
// SEV_ON_PED_USE_STREAK(body) when the player joined (SEV_MP_INITPLAYER), with the body, the Burst and its level; the
// script's handler (SEV_MP_PLAYERSTREAKHANDLER) then plays it the game's way: the "X used Bullet Time" message and the
// announcer for everyone, the Burst's own effects, its time and its end. A bot sets nothing off in the game, so the
// event bound for its body is noted here, and BridgeUseStreak raises it.
void KEX_NATIVE_CALL UseStreakHandler(NativeCall* call) {
    // (The body is read before the game's handler runs: the event it gives back is written where the body was, lab r359.)
    const uint32_t handle = call->argCount >= 1 ? call->args[0] : 0;
    NativeFn game = g_gameUseStreak.load();
    if (game) game(call);
    const uint32_t slot = SlotOfHandle(handle);
    static int seen = 0;
    const bool bot = (handle & 0x80000000u) && IsBot(slot) && call->results[0];
    if (++seen <= 20) {
        Log("bridge: \"uses a Burst\" event asked for by the mode script or the plugin: body 0x%X (%s), event 0x%X", (unsigned)handle,
            bot ? "a bot" : "not a bot's", (unsigned)call->results[0]);
    }
    if (!bot) return;
    if (g_streakEvent[slot] && g_streakEvent[slot] != call->results[0]) {
        Log("bridge: slot %u's \"uses a Burst\" event changed from 0x%X to 0x%X", (unsigned)slot, (unsigned)g_streakEvent[slot], (unsigned)call->results[0]);
    }
    g_streakEvent[slot] = call->results[0];
}

void KEX_NATIVE_CALL MapPedHandler(NativeCall* call) {
    uint32_t slot = call->argCount >= 2 ? call->args[0] : kSlots, handle = call->argCount >= 2 ? call->args[1] : 0;
    NativeFn game = g_gameMap.load();
    if (game) game(call);
    static int logged = 0;
    if (slot < kSlots && logged < 8) {
        ++logged;
        Log("bridge: the mode script asked the game for the body of slot %u (handle 0x%X): %s", (unsigned)slot, (unsigned)handle,
            call->results[0] ? "found" : "none");
    }
}

// Lab aid (option "board"): where the game's scoreboard keeps its rows, read from the code of the game's own
// "set a row's kills and deaths" command. Read-only.
void LogBoard() {
    auto handler = (const uint8_t*)NativeHandler(kHudScoreboardKillDeath);
    if (!handler || !IsGameMemory(handler, 23) || handler[18] != 0xE8) {
        Log("board: the scoreboard command does not look as expected");
        return;
    }
    const uint8_t* setter = CallTarget(handler + 18);
    if (!IsGameMemory(setter, 10) || setter[0] != 0xB9 || setter[5] != 0xE8) {
        Log("board: the scoreboard setter does not look as expected");
        return;
    }
    auto ref = (const uint8_t*)(uintptr_t)Word(setter + 1);
    const uint8_t* image = handler - 0x4FF0B0;
    if (!IsReadableMemory(ref, 16)) {
        Log("board: reference %p cannot be read", ref);
        return;
    }
    Log("board: reference at image+0x%X holds %08X %08X %08X %08X", (unsigned)(ref - image), (unsigned)Word(ref), (unsigned)Word(ref + 4),
        (unsigned)Word(ref + 8), (unsigned)Word(ref + 12));
    static bool once = false;
    if (once) return;
    once = true;
    const uint8_t* found = nullptr;
    auto holder = (const uint8_t*)(uintptr_t)Word(ref + 12);
    if (!holder || !IsReadableMemory(holder, 0x400)) return;
    Log("board: holder %p words %08X %08X %08X %08X %08X %08X %08X %08X", holder, (unsigned)Word(holder), (unsigned)Word(holder + 4),
        (unsigned)Word(holder + 8), (unsigned)Word(holder + 12), (unsigned)Word(holder + 16), (unsigned)Word(holder + 20),
        (unsigned)Word(holder + 24), (unsigned)Word(holder + 28));
    // The scoreboard is somewhere under the holder: look two levels deep for an object with the scoreboard's method table.
    for (int a = 0; a < 0x400 && !found; a += 4) {
        auto first = (const uint8_t*)(uintptr_t)Word(holder + a);
        if (!first || ((uintptr_t)first & 3) || !IsReadableMemory(first, 0x6B0)) continue;
        if ((const uint8_t*)(uintptr_t)Word(first) - image == 0xE293FC) {
            found = first;
            Log("board: scoreboard at [holder+0x%X]", a);
            break;
        }
        for (int b = 0; b < 0x200; b += 4) {
            auto second = (const uint8_t*)(uintptr_t)Word(first + b);
            if (!second || ((uintptr_t)second & 3) || !IsReadableMemory(second, 0x6B0)) continue;
            if ((const uint8_t*)(uintptr_t)Word(second) - image == 0xE293FC) {
                found = second;
                Log("board: scoreboard at [[holder+0x%X]+0x%X]", a, b);
                break;
            }
        }
    }
    if (!found) {
        Log("board: no scoreboard object found under the holder");
        return;
    }
    const uint8_t* object = found;
    Log("board: scoreboard object %p: shown %u, dirty %u, kind %d, side %u", object, (unsigned)object[0xF4], (unsigned)object[0x1C1],
        (int)Word(object + 0x1C4), (unsigned)Word(object + 0x6A8));
    for (uint32_t index = 0; index < kSlots; ++index) {
        const uint8_t* row = object + 0x3E8 + index * 0x28;
        if (!row[0] && !Word(row + 4) && !Word(row + 0x14)) continue;
        Log("board: row %u: flags %02X place %d words %X %X %X %X %X %X %X %X %X", (unsigned)index, (unsigned)row[0], (int)(int8_t)row[1],
            (unsigned)Word(row + 4), (unsigned)Word(row + 8), (unsigned)Word(row + 12), (unsigned)Word(row + 16), (unsigned)Word(row + 20),
            (unsigned)Word(row + 24), (unsigned)Word(row + 28), (unsigned)Word(row + 32), (unsigned)Word(row + 36));
    }
}

// Lab aid (option "showboard"): the mode script shows the scoreboard only while its key is held; this keeps it shown.
void KEX_NATIVE_CALL ShowBoardHandler(NativeCall* call) {
    if (call->argCount >= 1 && LabOption("showboard")) call->args[0] = 1;
    NativeFn game = g_gameShowBoard.load();
    if (game) game(call);
}

// Lab aid (option "clock2" to "clock8"): the mode script's clock runs that many times faster and its timed events
// (round ends, fuses, waits) come that many times sooner, so that a whole match can be tested in a few minutes.
// The game itself runs at its own pace.
const uint32_t kGetNetworkTimer = 0xF733052C;
const uint32_t kSevOnTimer = 0x02FFAB17;   // SEV_ON_TIMER(ms): an event that fires after that time
std::atomic<NativeFn> g_gameTimer{nullptr};
std::atomic<NativeFn> g_gameOnTimer{nullptr};
std::atomic<int> g_clockFor{0};  // lab: the factor for now (BridgeClockFor), 0 = the one of the launch option or file
uint32_t ClockFactor() {
    static int factor = -1;
    const int forNow = g_clockFor.load();
    if (forNow >= 1) return (uint32_t)forNow;
    if (factor < 0) {
        factor = 1;
        for (int n = 8; n >= 2 && factor == 1; --n) {
            char word[12];
            snprintf(word, sizeof word, "clock%d", n);
            if (LabOption(word)) factor = n;
        }
        // (A file MP3Kex.clock with one digit beside the library overrules the launch option at the next library load,
        // in a game the lab started.)
        wchar_t path[MAX_PATH];
        LogicFile(L"MP3Kex.clock", path);
        if (FILE* file = LabGame() ? _wfopen(path, L"rb") : nullptr) {
            const int digit = fgetc(file) - '0';
            fclose(file);
            if (digit >= 1 && digit <= 8) factor = digit;
        }
        if (factor > 1) Log("bridge: lab: the mode script's clock and timed events run %d times faster", factor);
    }
    return (uint32_t)factor;
}
void KEX_NATIVE_CALL TimerHandler(NativeCall* call) {
    static uint32_t since = 0, base = 0, shown = 0, last = 1;
    static bool used = false;
    NativeFn game = g_gameTimer.load();
    if (game) game(call);
    const uint32_t factor = ClockFactor();
    if (factor > 1) used = true;
    if (!used) return;
    const uint32_t real = call->results[0];
    if (!since) since = base = shown = real, last = factor;
    // (Never back: a session's clock that starts again, or a factor that changes, goes on from what was last shown.)
    if (real < since || factor != last) base = shown, since = real, last = factor;
    shown = base + (real - since) * factor;
    call->results[0] = shown;
}
void KEX_NATIVE_CALL OnTimerHandler(NativeCall* call) {
    const uint32_t factor = ClockFactor();
    if (factor > 1 && call->argCount >= 1 && (int32_t)call->args[0] > 0) {
        const uint32_t sooner = call->args[0] / factor;
        call->args[0] = sooner ? sooner : 1;
    }
    NativeFn game = g_gameOnTimer.load();
    if (game) game(call);
}

// Lab diagnostic: the ragdoll part of every body in the game's pool (ReadBodyPool, LookAtRagdoll), as the game will
// take it apart when the match is cleared. Only reads.
int LogRagdolls(const char* when, bool all) {
    BodyPool pool;
    const uint32_t table = LevelTable();
    if (!table || !ReadBodyPool(&pool)) return -1;
    const int32_t size = pool.size;
    int odd = 0, used = 0, simulated = 0;
    for (int i = 0; i < size; ++i) {
        uint8_t mark = 0x80;
        const uint8_t* ped = (const uint8_t*)(uintptr_t)(pool.bodies + (uint32_t)i * pool.each);
        uint32_t piece = 0, corpse = 0, id = 0, flags = 0;
        if (!ReadMemory((const uint8_t*)(uintptr_t)pool.marks + i, &mark) || (mark & 0x80) || !ReadMemory(ped + kPedRagdoll, &piece)) continue;
        ++used;
        ReadMemory(ped + kPedCorpseNumber, &corpse), ReadMemory(ped + kPedEventId, &id), ReadMemory(ped + kPedFlags, &flags);
        const RagdollLook r = LookAtRagdoll(ped, table);
        if (r.placed) ++simulated;
        if (r.bad) ++odd;
        if (r.bad || all) {
            Log("bridge: ragdoll check (%s): body %d at %p event id %X flags %08X corpse number %X piece %08X (%X) cache entry %08X simulated %08X (%X); the level has %08X there, shapes %08X, shape %08X%s",
                when, i, (const void*)ped, (unsigned)id, (unsigned)flags, (unsigned)corpse, (unsigned)r.piece, (unsigned)r.own, (unsigned)r.entry, (unsigned)r.live,
                (unsigned)r.number, (unsigned)r.shown, (unsigned)r.shapes, (unsigned)r.shape, r.bad ? "  <-- BAD" : r.placed && r.shown != r.live ? "  (another piece)" : "");
        }
    }
    static int lastUsed = -1;
    if (all || odd || used != lastUsed) Log("bridge: ragdoll check (%s): %d of %d places in the game's pool of bodies are in use, %d with a ragdoll cache entry in the physics level, %d bad", when, used, (int)size, simulated, odd);
    lastUsed = used;
    return odd;
}

// When the player leaves a match that is still running, the game clears the whole match at once. A bot's body is not
// a player's body to the game, so it is still standing in the world when the game has already let go of what the
// body is made of, and taking it apart then crashed the game (seen with 15 bots, minutes into a match). So the bots'
// bodies are taken out first (TakeOut as leaving ones): out of the physics world, off the game's list and deleted at
// once. A body the game keeps is left for it to delete, and the bodies are watched until all are gone (BodyWatchStep).
void TakeOutBotBodies(void* thread, const char* why) {
    g_leaving = true;
    const unsigned long now = GetTickCount();
    const uint32_t table = LevelTable();
    int cleared = 0, falling = 0, placed = 0, waiting = 0;
    for (uint32_t slot = 1; slot < kSlots; ++slot) {
        if (!BodyOfBots(slot, now)) continue;
        const uint32_t handle = SlotHandle(slot);
        if (!TakeOut(thread, handle, true, &falling)) continue;
        ++cleared;
        const uint8_t* left = PedOfHandle(handle);
        if (left) ++waiting;
        if (LookAtRagdoll(left, table).placed) ++placed;
    }
    Log("bridge: %s: %d bot body(ies) taken out of the world first; %d of them in their ragdoll (%s), %d with a ragdoll in the physics world now; "
        "%d deleted at once, %d left for the game to delete", why, cleared, falling, KeepRagdoll() ? "left on, lab" : "switched off", placed, cleared - waiting, waiting);
    g_bodyWatch = BodyWatch{};
    g_bodyWatch.why = why;
    g_bodyWatch.since = g_bodyWatch.againAt = g_bodyWatch.lookAt = now;
}

void ClearBotBodies(void* thread) {
    CareerLeaving();  // (the game saves the player's stats on its way out: its own experience goes back first)
    if (LabFile(L"MP3Kex.noclear")) return;  // (lab: to see the old behaviour)
    TakeOutBotBodies(thread, "the player leaves the match");
}

// The mode script sends the player out of a match by itself in a few cases (its "Idle_Checker" does so for a player
// who touched nothing for some minutes). The log says so, with the script's reason, before the game does it.
const uint32_t kReturnToTitlescreen = 0xB52B5F2D, kReturnToMpLobby = 0x782A6A92;
std::atomic<NativeFn> g_gameToTitle{nullptr};
std::atomic<NativeFn> g_gameToLobby{nullptr};
void LogLeave(NativeCall* call, const char* where) {
    char reason[24] = "?";
    const char* text = call->argCount >= 1 ? (const char*)(uintptr_t)call->args[0] : nullptr;
    if (text && IsReadableMemory(text, sizeof reason)) {
        size_t n = 0;
        for (; n + 1 < sizeof reason && text[n] >= 0x20 && text[n] < 0x7F; ++n) reason[n] = text[n];
        if (n) reason[n] = 0;
    }
    Log("bridge: the mode script sends the player back to the %s (reason '%s')", where, reason);
    if (LabFile(L"MP3Kex.ragcheck")) LogRagdolls("before the match is cleared", true);
    ClearBotBodies(call->thread);
}
void KEX_NATIVE_CALL ToTitleHandler(NativeCall* call) {
    LogLeave(call, "title screen");
    NativeFn game = g_gameToTitle.load();
    if (game) game(call);
}
// The way back to the lobby at a match's natural end. Twice in about 28 natural ends (2026-11-29 with 15 bots,
// 2026-12-01 with 7) the game faulted 0.4 s after the bots' bodies were taken out, running a list entry whose object
// was already gone, while it cleared the match; both times the step followed the bodies by a fixed 0 or 250 ms. So
// at a natural end with bots the bodies are taken out first, and the game's own step back to the lobby waits (from
// the script work, BridgeLobbyStep) until the game has really removed every body it was handed (the bodies' watch,
// BodyWatchStep); the step comes kLobbyAfterGoneMs after the last one is gone, at least kLobbyLaterMs and at most
// kLobbyLatestMs after the script asked. (The third fault, 2026-12-01 r274, came when the step was forced at 3 s with 4
// bodies still held; the clean ends had all gone within 1.3 s.) The script's own reason (a sending out, not a natural
// end) and lab "nodefer" go at once.
const unsigned long kLobbyLaterMs = 250, kLobbyAgainMs = 750, kLobbyAfterGoneMs = 400, kLobbyLatestMs = 9000;
struct LaterLobby {
    bool owed = false;
    uint32_t arg = 0;
    unsigned long since = 0, goneAt = 0;  // (goneAt: 0 while a body is still there)
    int mostLeft = 0;
} g_laterLobby;
bool g_lobbyNow = false;  // (our own call of the command passes straight through)

void KEX_NATIVE_CALL ToLobbyHandler(NativeCall* call) {
    NativeFn game = g_gameToLobby.load();
    if (g_lobbyNow) {
        if (game) game(call);
        return;
    }
    LogLeave(call, "multiplayer lobby");
    int bots = 0;
    for (uint32_t slot = 1; slot < kSlots; ++slot) bots += g_bots[slot].in ? 1 : 0;
    const bool natural = call->argCount >= 1 && call->args[0] == 0;
    if (natural && bots >= 2 && !g_laterLobby.owed && !LabOption("nodefer") && !LabFile(L"MP3Kex.nodefer")) {
        g_laterLobby = LaterLobby{};
        g_laterLobby.owed = true;
        g_laterLobby.arg = call->args[0];
        g_laterLobby.since = GetTickCount();
        Log("bridge: the step back to the lobby waits until the %d bots' bodies are gone (at least %lu ms, at most %lu ms)", bots, kLobbyLaterMs,
            kLobbyLatestMs);
        return;
    }
    if (game) game(call);
}

// The experience the mode script gives the human (sub_D1E6 of the versus script: with the player it is about, asked
// for by its player number just before; without; and at a place). In a match with bots squad.cpp says how much of it
// counts (settings "xp"); every award is logged there.
const uint32_t kAddXpPlayer = 0xB956912A, kAddXp = 0x1C3663D9, kAddXpPos = 0xB7EB7A99;
std::atomic<NativeFn> g_gameXpPlayer{nullptr}, g_gameXp{nullptr}, g_gameXpPos{nullptr};

void Experience(NativeCall* call, uint32_t about, NativeFn game) {
    char kind[32] = "?";
    int given = 0;
    if (call->argCount >= 2) {
        const char* text = (const char*)(uintptr_t)call->args[1];
        if (text && IsReadableMemory(text, 24)) {
            size_t n = 0;
            for (; n < sizeof kind - 1 && n < 24 && text[n]; ++n) kind[n] = text[n] >= 32 && text[n] < 127 ? text[n] : '?';
            kind[n] = 0;
        }
        const int asked = (int32_t)call->args[0];
        given = SquadExperience(about, asked, kind);
        if (asked > 0 && given <= 0) return;  // (none: the command gives nothing back)
        call->args[0] = (uint32_t)given;
    }
    if (game) game(call);
    // A LAN session drops the award in the game's command: the LAN career gives it through the game's own function.
    CareerAward(given, kind);
}
void KEX_NATIVE_CALL XpPlayerHandler(NativeCall* call) {
    const uint32_t about = g_lastNumberAsked;  // (the player number of that slot was asked for just before)
    g_lastNumberAsked = kSlots;
    Experience(call, about, g_gameXpPlayer.load());
}
void KEX_NATIVE_CALL XpHandler(NativeCall* call) { Experience(call, kSlots, g_gameXp.load()); }
void KEX_NATIVE_CALL XpPosHandler(NativeCall* call) { Experience(call, kSlots, g_gameXpPos.load()); }

struct Swap {
    uint32_t hash;
    NativeFn ours;
    std::atomic<NativeFn>* game;
    const char* what;
};
Swap g_swaps[] = {
    {kSevPlayerIsValidSlot, ValidSlotHandler, &g_gameValid, "slot in use"},
    {kSevPlayerSlotToIndex, SlotToIndexHandler, &g_gameIndex, "slot to player number"},
    {kGetPlayerName, NameHandler, &g_gameName, "player name"},
    {kSevResurrectPlayer, ResurrectHandler, &g_gameResurrect, "bring back to life"},
    {kSevMapPlayerPed, MapPedHandler, &g_gameMap, "body of a slot"},
    {kSevCreatePed, CreatePedHandler, &g_gameCreatePed, "make a fighter"},
    {kNetworkCreatePedCorpse, CorpseHandler, &g_gameCorpse, "a player's corpse"},
    {kSevOnPedUseStreak, UseStreakHandler, &g_gameUseStreak, "a player's Burst"},
    {kHudScoreboardShow, ShowBoardHandler, &g_gameShowBoard, "show the scoreboard"},
    {kUiSet, UiSetHandler, &g_gameUiSet, "menu property"},
    {kGetNetworkTimer, TimerHandler, &g_gameTimer, "the script's clock"},
    {kSevOnTimer, OnTimerHandler, &g_gameOnTimer, "the script's timed events"},
    {kReturnToTitlescreen, ToTitleHandler, &g_gameToTitle, "back to the title screen"},
    {kReturnToMpLobby, ToLobbyHandler, &g_gameToLobby, "back to the multiplayer lobby"},
    {kAddXpPlayer, XpPlayerHandler, &g_gameXpPlayer, "experience about a player"},
    {kAddXp, XpHandler, &g_gameXp, "experience"},
    {kAddXpPos, XpPosHandler, &g_gameXpPos, "experience at a place"},
};

}  // namespace

void BridgeHandlers(bool on) {
    if (on == g_on.load()) return;
    if (on && !FindGameFunctions()) return;
    int done = 0;
    for (Swap& swap : g_swaps) {
        NativeFn inTable = NativeHandler(swap.hash);
        if (on) {
            if (!inTable || inTable == swap.ours) continue;
            swap.game->store(inTable);
            if (NativeSetHandler(swap.hash, swap.ours)) ++done;
        } else if (inTable == swap.ours && NativeSetHandler(swap.hash, swap.game->load())) {
            ++done;
        }
    }
    g_on.store(on);
    Log("bridge: %s (%d of %d command handlers %s)", on ? "on" : "off", done, (int)(sizeof g_swaps / sizeof g_swaps[0]),
        on ? "swapped in" : "put back");
}

// The game counts how long the player has touched nothing, and its mode script sends an idle player out of the
// match. In a hidden lab game the real keyboard and mouse are ignored, so the player there always counts as idle:
// a file MP3Kex.noidle beside the library (lab only) starts that count again every few seconds. The count is logged
// once a minute either way.
void BridgeWatchIdle(void* thread) {
    const uint32_t kGetGameIdleTimer = 0x069FBFDC, kResetGameIdleTimer = 0xB8B2853A;
    const unsigned long now = GetTickCount();
    static unsigned long loggedAt = 0;
    const int idleMs = Call(thread, kGetGameIdleTimer).Int();
    if (LabFile(L"MP3Kex.ragcheck")) LogRagdolls("status", false);
    const bool keep = LabFile(L"MP3Kex.noidle");
    if (keep) Call(thread, kResetGameIdleTimer);
    if (now - loggedAt >= 60000) {
        loggedAt = now;
        Log("bridge: the game has counted %d s without a key or mouse use by the player%s", idleMs / 1000,
            keep ? "; lab: the count is started again (MP3Kex.noidle)" : "");
    }
}

bool BridgeLeaving() { return g_leaving; }

void BridgeClockFor(int factor) {
    if (g_clockFor.exchange(factor) != factor) Log("bridge: lab: the mode script's clock runs %s", factor >= 1 ? factor == 1 ? "at its own pace for now" : "at another pace for now" : "as set at the start again");
}

bool LabFileThere(const wchar_t* name) { return LabFile(name); }

int BodiesLeft(void* thread, bool takeOutAgain, char* which = nullptr, size_t whichSize = 0, int* placed = nullptr);

// The bodies taken out (TakeOutBotBodies) are looked at until the game has deleted them all, at most every `everyMs`
// (its "delete corpse" only queues the removal, and a hidden game draws few frames a second). Those still held are
// handed over again every kLobbyAgainMs, their tasks cleared, and the log says how many are held, and how many of them
// have a ragdoll in the physics world, whenever that changes, and when the last is gone: should the player leave the
// match first, the last of these lines tells what the game's clear of the match met. Returns how many the game still
// holds (-1 before the first look). At a natural end the step back to the lobby waits for it (BridgeLobbyStep); while
// the quit question is up it is looked at every kQuitLookMs (BridgeWatchSession).
const unsigned long kQuitLookMs = 250;
int BodyWatchStep(void* thread, unsigned long now, unsigned long everyMs) {
    BodyWatch& w = g_bodyWatch;
    if (!w.why) return 0;
    if (!w.left || now - w.lookAt < everyMs) return w.left;
    w.lookAt = now;
    const bool again = now - w.againAt >= kLobbyAgainMs;
    if (again) w.againAt = now;
    char which[160];
    int placed = 0;
    const int left = BodiesLeft(thread, again, which, sizeof which, &placed);
    if (!left) {
        Log("bridge: every bot body gone %lu ms after they were taken out (%s)", now - w.since, w.why);
        WorldWatchLook("every bot body gone");
        TreeGuardLook("every bot body gone");
    } else if (again || left != w.left || placed != w.placed) {
        Log("bridge: %d bot body(ies) still held %lu ms after they were taken out (%s: %s), %d with a ragdoll in the physics world%s", left, now - w.since,
            w.why, which, placed, again ? "; handed over again" : "");
    }
    w.left = left, w.placed = placed;
    return left;
}

// Lab words freshdrill and quitfresh: the owner's crash of 2026-12-06 came when the quit question took out a bot body
// the game had made 110 ms before (every other body went at once, and the game still met a destroyed thing in its
// world list as it cleared the match). freshdrill takes the bodies out as for the question (without leaving) a set time
// after a bot body is made, the time going round kFreshDrillAfterMs, every kFreshDrillEveryMs; with worldwatch the log
// then shows any destroyed thing left in the world's list. quitfresh really leaves that way, once, after
// kQuitFreshAfterMs of a match: the pause menu is opened and QUIT chosen first (Esc, Up), and the question is asked
// (Enter) and answered YES (Enter) right after the next bot body is made. Lab games only (keys through the lab's key
// file, LogicLabKey).
namespace {
const unsigned long kFreshDrillAfterMs[] = {0, 100, 250, 600};
// (quitfresh after 2.5 minutes: with the game's clock at twice real time a match can end by itself after 5, lab r366c and r367c.)
const unsigned long kFreshDrillEveryMs = 20000, kQuitFreshAfterMs = 150000;
unsigned long g_freshDrillAt = 0, g_freshDrillLast = 0, g_quitFreshAt = 0, g_matchSeenAt = 0;
int g_freshDrills = 0, g_quitFreshStep = 0;
void FreshBodyMade(uint32_t slot) {
    if (!LabGame() || g_leaving) return;
    const unsigned long now = GetTickCount();
    if (LabOption("freshdrill") && !g_freshDrillAt && (!g_freshDrillLast || now - g_freshDrillLast >= kFreshDrillEveryMs)) {
        const unsigned long after = kFreshDrillAfterMs[g_freshDrills % (sizeof kFreshDrillAfterMs / sizeof kFreshDrillAfterMs[0])];
        g_freshDrillAt = now + after;
        if (!g_freshDrillAt) g_freshDrillAt = 1;
        Log("bridge: lab: fresh drill %d: slot %u's body was just made; the bodies are taken out in %lu ms", g_freshDrills + 1, (unsigned)slot, after);
    }
    if (g_quitFreshStep == 2) {
        g_quitFreshStep = 3;
        g_quitFreshAt = now + 60;
        Log("bridge: lab: quit fresh: slot %u's body was just made; the quit question is asked in 60 ms", (unsigned)slot);
    }
}
bool FreshDrillDue() {
    if (!g_freshDrillAt || g_leaving || (long)(GetTickCount() - g_freshDrillAt) < 0) return false;
    g_freshDrillAt = 0;
    g_freshDrillLast = GetTickCount();
    g_keepRagdoll = false;
    Log("bridge: lab: fresh drill %d: the bodies are taken out as for the quit question", ++g_freshDrills);
    return true;
}
// One step of quitfresh a script round (BridgeWatchSession, in a match).
void QuitFreshStep(unsigned long now) {
    if (!LabGame() || !LabOption("quitfresh")) return;
    if (!g_matchSeenAt) g_matchSeenAt = now;
    switch (g_quitFreshStep) {
        case 0:
            if (now - g_matchSeenAt < kQuitFreshAfterMs || !LogicLabKey(1, 200)) return;  // Esc: the pause menu
            Log("bridge: lab: quit fresh: the pause menu is opened");
            g_quitFreshStep = 1, g_quitFreshAt = now + 1500;
            return;
        case 1:
            if ((long)(now - g_quitFreshAt) < 0 || !LogicLabKey(200, 100)) return;  // Up: QUIT, the menu's last line
            Log("bridge: lab: quit fresh: QUIT chosen; waiting for a bot body to be made");
            g_quitFreshStep = 2;
            return;
        case 3:
            if ((long)(now - g_quitFreshAt) < 0 || !LogicLabKey(28, 60)) return;  // Enter: the question
            Log("bridge: lab: quit fresh: Enter (the question)");
            g_quitFreshStep = 4, g_quitFreshAt = now + 450;
            return;
        case 4:
            if ((long)(now - g_quitFreshAt) < 0 || !LogicLabKey(28, 120)) return;  // Enter: YES
            Log("bridge: lab: quit fresh: Enter (YES)");
            g_quitFreshStep = 5;
            return;
        default: return;
    }
}
}  // namespace

// The bots' bodies are taken out for the quit question (or a lab drill of it, which is no leave for the career), and
// watched from now on (BodyWatchStep).
void TakeOutForQuestion(void* thread, bool drill) {
    g_quitAsked = true;
    if (drill) TakeOutBotBodies(thread, "lab quit drill");
    else ClearBotBodies(thread);
}

// Lab word quitdrill: every kDrillEveryMs of a match the bots' bodies are taken out as for the quit question (the
// player then "stays" and they come back a few seconds later), with the ragdoll step and without it in turn: how long
// the game takes to delete them and whether a ragdoll stays in the physics world, measured without leaving the match.
const unsigned long kDrillEveryMs = 45000;
bool QuitDrillDue() {
    static unsigned long drillAt = 0;
    static int drills = 0;
    if (g_leaving || !LabOption("quitdrill")) return false;
    const unsigned long now = GetTickCount();
    if (!drillAt) drillAt = now;
    if (now - drillAt < kDrillEveryMs) return false;
    drillAt = now;
    g_keepRagdoll = ++drills % 2 == 0;
    Log("bridge: lab: quit drill %d: the bodies are taken out as for the quit question (ragdolls %s)", drills, g_keepRagdoll ? "left on" : "switched off");
    return true;
}

// Leaving through the pause menu does not pass the mode script's own leave commands: the menu's own code takes the
// player out, the mode script stops in that same moment, and no script runs again before the game clears the match
// (seen 2026-11-29: no WAIT of any script between the session's 9 and 0). The last moment a script still runs is while
// the pause menu shows its "quit?" question, which the game holds for about half a second before it takes the answer
// (the owner answered 0.42 s after the plugin saw it, 2026-12-04). So the bots' bodies are taken out when the question
// comes up, their ragdolls off (TakeOut), and watched until the game has deleted them (BodyWatchStep). Should the
// player say no, the bots get bodies again a few seconds later (the bridge's step for a bot that is alive without a
// body).
//
// The session's own number is watched as well (7 in a match; 8, 9, 10 within a second while the player is taken out;
// a match that ends by itself goes 8 and then 5), for any way out that still lets a script run.
void BridgeWatchSession(void* thread) {
    const uint32_t kSessionAt = 0x1A1296C;  // exe offset of the pointer to the session
    // (The question is the game's warning screen, "MS_WarningScreen". The piece exists as long as the pause menu is
    // open; its "shown" property is 1 only with the QUIT box up: 0 in the pause menu, seen 2026-11-29. The story
    // pause menu's question is the one IS_QUIT_CONFIRMING knows. Any other warning over a running match is taken
    // the same way.)
    const uint32_t kIsQuitConfirming = 0xDBA589AE, kUiDoesFrameExistHash = 0x32852FD0, kUiGet = 0x09608938, kWarningScreen = 0x9034E21F;
    const int32_t kSessionInMatch = 7, kSessionLeaving = 9, kSessionLeft = 10;
    const unsigned long kStaysAfterMs = 3000;
    static int32_t seen = -1;
    static unsigned long calmSince = 0;
    WorldWatchStep(GetTickCount());
    const uint8_t* session = nullptr;
    int32_t state = -1;
    {
        PerfScope part(PerfPart::SessionRead);
        if (!ReadMemory((const uint8_t*)GetModuleHandleW(nullptr) + kSessionAt, &session) || !session || !ReadMemory(session, &state)) state = -1;
    }
    // (While the session leaves a match the game is about to clear it: the tree is looked at four times a second then.)
    TreeGuardStep(GetTickCount(), state > kSessionInMatch && state <= kSessionLeft);
    if (state < 0) return;
    bool any = false;
    for (uint32_t slot = 1; slot < kSlots && !any; ++slot) any = g_bots[slot].in;
    if (!any) {
        seen = state;
        return;
    }
    // (The game's UI is asked every 50 ms, not at every script's WAIT: three UI questions a hundred times a second
    // were most of what the plugin cost a frame, measured 12-01. A player needs far longer to answer the box.)
    // (A question answered before the match can stay marked for the whole match: seen 2026-12-01 after a story
    // chapter's RETRY / QUIT screen and the main menu's "return to the main menu?", when it stopped every bot but the
    // first from joining. So the question counts only once it has been seen gone in this match.)
    static bool askedLast = false, armed = false, staleSaid = false;
    static unsigned long askedAt = 0;
    const unsigned long nowMs = GetTickCount();
    if (state != kSessionInMatch) {
        askedLast = armed = staleSaid = false;
    } else if (nowMs - askedAt >= 50) {
        PerfScope part(PerfPart::SessionUi);
        askedAt = nowMs;
        const bool shown = Call(thread, kUiDoesFrameExistHash, kWarningScreen).Bool() && Call(thread, kUiGet, kUiVisible, 1, kUiInt, kWarningScreen).Bool();
        const bool confirming = Call(thread, kIsQuitConfirming).Bool();
        if (!shown && !confirming && !armed) {
            armed = true;
            if (staleSaid) Log("bridge: the question left over from before the match is gone; the quit question is watched again");
        } else if ((shown || confirming) && !armed && !staleSaid) {
            staleSaid = true;
            Log("bridge: a question is still marked from before the match (warning screen %d, story quit question %d); it is not taken for the quit question",
                (int)shown, (int)confirming);
        }
        askedLast = armed && (shown || confirming);
        if (askedLast && !g_leaving) Log("bridge: (warning screen %d, story quit question %d)", (int)shown, (int)confirming);
    }
    const bool asked = askedLast;
    PerfScope tail(PerfPart::SessionTail);
    if (state == kSessionInMatch) QuitFreshStep(nowMs);
    if (asked && !g_leaving) {
        Log("bridge: the game asks the player whether to quit the match (its warning screen is up)");
        calmSince = 0;
        TakeOutForQuestion(thread, false);
    } else if (state == kSessionInMatch && (QuitDrillDue() || FreshDrillDue())) {
        calmSince = 0;
        TakeOutForQuestion(thread, true);
    } else if (g_quitAsked && g_leaving) {
        const unsigned long now = GetTickCount();
        BodyWatchStep(thread, now, kQuitLookMs);
        if (asked || state != kSessionInMatch) {
            calmSince = 0;
        } else if (!calmSince) {
            calmSince = now ? now : 1;
        } else if (now - calmSince >= kStaysAfterMs) {
            g_quitAsked = g_leaving = g_keepRagdoll = false;
            Log("bridge: the player stays in the match; the bots get their bodies back");
        }
    }
    if (state == seen) return;
    seen = state;
    if ((state != kSessionLeaving && state != kSessionLeft) || g_leaving) return;
    Log("bridge: the session says %d: the player is leaving the match", (int)state);
    WorldWatchLook("the session says the player leaves");
    if (LabFile(L"MP3Kex.ragcheck")) LogRagdolls("the session is leaving", true);
    ClearBotBodies(thread);
}

// The game's raiser carries at most 3 words: it makes the event object by the size of its words (0, 4, 8 or 12 bytes)
// and with more it makes none and then writes into nothing (the game ended that way on the first bot that left in a
// huff, 2026-11-30: 4 words). Every raise of the bridge goes through here.
const uint32_t kMostRaisedWords = 3;
bool RaiseChecked(uint32_t eventId, const uint32_t* args, uint32_t count) {
    if (!eventId || !g_raise) return false;
    if (count > kMostRaisedWords) {
        static int told = 0;
        if (told++ < 3) Log("bridge: an event with %u words was not raised (the game's raiser takes at most %u)", (unsigned)count, (unsigned)kMostRaisedWords);
        return false;
    }
    g_raise(eventId, args, count);
    return true;
}

bool BridgeUseStreak(void* thread, uint32_t slot, int streak, int level) {
    if (!IsBot(slot) || !g_on.load() || !FindGameFunctions()) return false;
    static int told = 0;
    // (The mode script asks for each player's event as the player joins, SEV_MP_INITPLAYER; when it did so before the
    // bridge was on, or for a body that came later, the bot's body is asked for its event here, the script's way. The
    // game keeps one such event per body: the handler then runs as for a player.)
    if (!g_streakEvent[slot] && !LabOption("nostreakask")) Call(thread, kSevOnPedUseStreak, SlotHandle(slot));
    if (!g_streakEvent[slot]) {
        if (told++ < 3) Log("bridge: slot %u has no \"uses a Burst\" event from the mode script; its Burst is the plugin's alone", (unsigned)slot);
        return false;
    }
    const uint32_t args[3] = {SlotHandle(slot), (uint32_t)streak, (uint32_t)level};
    return RaiseChecked(g_streakEvent[slot], args, 3);
}

bool BridgeRaise(uint32_t eventId, const uint32_t* args, uint32_t count) {
    if (!g_on.load() || !eventId || !FindGameFunctions()) return false;
    return RaiseChecked(eventId, args, count);
}

// An event whose handler reads a fourth word ('player left': body, x, y, z). The raiser takes its event object from
// the head of a pool of 0x38-byte places (free list head at exe+0x1925E3C, free count at exe+0x1925E36; 600 places);
// the object of three words leaves its last four bytes (+0x34, right after the words at +0x28) as they were, and
// the script's SEV_CURRENT_EVENT copies 16 bytes from +0x28. So the fourth word is put in that place first.
bool RaiseFourWords(uint32_t eventId, const uint32_t args[4]) {
    const uint8_t* exe = (const uint8_t*)GetModuleHandleW(nullptr);
    uint8_t* head = nullptr;
    uint16_t spare = 0;
    if (!ReadMemory(exe + 0x1925E3C, &head) || !ReadMemory(exe + 0x1925E36, &spare) || !head || !spare || spare > 600 ||
        !IsWritableMemory(head, 0x38))
        return false;
    if (!WriteMemory(head + 0x34, args[3])) return false;
    return RaiseChecked(eventId, args, 3);
}

void BridgeSetBody(uint32_t slot, uint32_t model) {
    if (!IsBot(slot) || !model || model == g_bots[slot].model) return;
    g_bots[slot].modelBefore = g_bots[slot].model;
    g_bots[slot].model = model;
}

bool BridgeSwapBody(void* thread, uint32_t slot, uint32_t model, float x, float y, float z, float heading) {
    if (!IsBot(slot) || g_leaving || !model) return false;
    Bot& bot = g_bots[slot];
    const uint32_t handle = SlotHandle(slot);
    if (bot.bodyOwed || !Call(thread, kDoesPedExist, handle).Bool() || Call(thread, kIsPedDead, handle).Bool()) return false;
    if ((uint32_t)Call(thread, kGetPedModel, handle).Int() == model) return false;
    if (!PedOfHandle(handle)) return false;
    bot.modelBefore = bot.model;
    bot.model = model;
    bot.spot[0] = x, bot.spot[1] = y, bot.spot[2] = z, bot.heading = heading;
    bot.respawnAsked = bot.streamAnswered = false;
    bot.tries = 0;
    bot.bodyOwed = bot.swapping = true;
    bot.bodyTries = 0;
    const bool out = TakeOut(thread, handle);
    Log("bridge: slot %u's living body is changed for 0x%08X at (%.1f, %.1f, %.1f): the old one %s", (unsigned)slot, (unsigned)model, x, y, z,
        out ? "is taken out" : "could not be taken out yet");
    return true;
}

bool BridgeSwapping(uint32_t slot) { return slot < kSlots && g_bots[slot].in && g_bots[slot].swapping; }

void BridgeSwapStep(void* thread, uint32_t slot) {
    if (BridgeSwapping(slot) && g_bots[slot].bodyOwed) MakeOwedBody(thread, slot);
}

// How many of the bots' bodies the game still holds (by the bots' event ids; BodyOfBots).
// With which, the held ones are listed there ("slot 3 dead, slot 7 alive ..."); `placed` counts those with a ragdoll
// in the physics world.
int BodiesLeft(void* thread, bool takeOutAgain, char* which, size_t whichSize, int* placed) {
    int left = 0;
    size_t used = 0;
    if (which && whichSize) which[0] = 0;
    const unsigned long now = GetTickCount();
    const uint32_t table = placed ? LevelTable() : 0;
    for (uint32_t slot = 1; slot < kSlots; ++slot) {
        if (!BodyOfBots(slot, now)) continue;
        const uint32_t handle = SlotHandle(slot);
        const uint8_t* ped = PedOfHandle(handle);
        if (!ped && !Call(thread, kDoesPedExist, handle).Bool()) continue;
        ++left;
        if (placed && LookAtRagdoll(ped, table).placed) ++*placed;
        if (which && used + 32 < whichSize) {
            const bool exists = Call(thread, kDoesPedExist, handle).Bool();
            const int n = snprintf(which + used, whichSize - used, "%sslot %u %s", used ? ", " : "", (unsigned)slot,
                                   !exists ? "(in memory only)" : Call(thread, kIsPedDead, handle).Bool() ? "dead" : "alive");
            if (n > 0) used += (size_t)n;
        }
        if (takeOutAgain) TakeOut(thread, handle, true);
    }
    return left;
}

void BridgeLobbyStep(void* thread) {
    if (!g_laterLobby.owed) return;
    const unsigned long now = GetTickCount(), waited = now - g_laterLobby.since;
    if (waited < kLobbyLaterMs) return;
    const bool late = waited >= kLobbyLatestMs;
    if (!late) {
        const int left = BodyWatchStep(thread, now, 0);
        g_laterLobby.mostLeft = std::max(g_laterLobby.mostLeft, left);
        if (left) {
            g_laterLobby.goneAt = 0;
            return;
        }
        if (!g_laterLobby.goneAt) g_laterLobby.goneAt = now;
        if (now - g_laterLobby.goneAt < kLobbyAfterGoneMs) return;
    }
    g_laterLobby.owed = false;
    if (late) {
        char which[160];
        const int left = BodiesLeft(thread, false, which, sizeof which);
        Log("bridge: now the step back to the lobby (%lu ms after the mode script asked): %d bot body(ies) still held by the game (%s), waited no longer",
            waited, left, which);
    } else {
        Log("bridge: now the step back to the lobby (%lu ms after the mode script asked): every bot's body gone %lu ms before (at most %d still there while it waited)",
            waited, now - g_laterLobby.goneAt, g_laterLobby.mostLeft);
    }
    g_lobbyNow = true;
    Call(thread, kReturnToMpLobby, g_laterLobby.arg);
    g_lobbyNow = false;
}

uint8_t* BridgeBody(uint32_t slot) {
    return IsBot(slot) ? PedOfHandle(SlotHandle(slot)) : nullptr;
}

uint8_t* BridgeBodyOfEventId(uint32_t id) { return id && !(id & 0x80000000u) ? PedOfHandle(SlotHandle(id - 1)) : nullptr; }

bool BridgeBodyPool(BodyPool* out) { return ReadBodyPool(out); }

uint32_t BridgeJoin(void* thread, uint32_t slot, uint32_t model, float x, float y, float z, float heading, const char* name) {
    if (!g_on.load() || !g_raise || slot == 0 || slot >= kSlots) {
        Log("bridge: cannot bring a bot in (bridge %s, slot %u)", g_on.load() ? "on" : "off", (unsigned)slot);
        return 0;
    }
    const uint8_t* row = Row(slot);
    if (!row) Log("bridge: the player table has not been found yet; joining anyway");
    else if (Word(row + Lay().active)) Log("bridge: slot %u is already active in the mode script", (unsigned)slot);

    const uint32_t handle = SlotHandle(slot);
    Call(thread, kSevCreatePed, handle, model, x, y, z, heading, false, false);
    if (!Call(thread, kDoesPedExist, handle).Bool()) {
        Log("bridge: the game did not create the bot's body");
        return 0;
    }
    Bot& bot = g_bots[slot];
    bot = Bot{};
    bot.in = true;
    g_bodyGoingSince[slot] = 0;
    bot.model = model;
    bot.lives = 1;
    strncpy(bot.name, name, sizeof bot.name - 1);

    CommandResult joined = Call(thread, kSevOnAnyPedJoinedNetgame);
    uint32_t eventId = joined.ok ? joined.slot[0] : 0;
    if (!eventId) {
        Log("bridge: the game gave no 'player joined' event; the bot stays a plain fighter");
        return handle;
    }
    const uint32_t args[1] = {slot};
    RaiseChecked(eventId, args, 1);
    Log("bridge: bot '%s' body created (handle 0x%X) and 'player joined' raised for slot %u (event 0x%X)", bot.name,
        (unsigned)handle, (unsigned)slot, (unsigned)eventId);
    return handle;
}

void BridgeRespawnStep(void* thread, uint32_t slot, unsigned long deadForMs) {
    if (!IsBot(slot) || !g_raise) return;
    Bot& bot = g_bots[slot];
    if (bot.bodyOwed) {
        MakeOwedBody(thread, slot);
        return;
    }
    const uint8_t* row = Row(slot);
    if (!row) {
        if (!bot.noTableLogged) Log("bridge: slot %u cannot respawn: the mode script's player table has not been found", (unsigned)slot);
        bot.noTableLogged = true;
        return;
    }
    if (deadForMs >= kLostBodyMs && Word(row + Lay().alive) && !Word(row + Lay().respawnState) && !Call(thread, kDoesPedExist, SlotHandle(slot)).Bool()) {
        // The mode script holds the bot for alive, but it has no body (seen once: a body made right after its corpse
        // was removed went away again). The script would never bring it back, so the body is made again at the
        // spot the script chose last, which it keeps in the row behind the spawn point.
        float spot[3] = {};
        memcpy(spot, row + Lay().spawnPlace, sizeof spot);
        if (spot[0] || spot[1] || spot[2]) memcpy(bot.spot, spot, sizeof spot);
        if (!bot.spot[0] && !bot.spot[1] && !bot.spot[2]) return;
        Log("bridge: the mode script holds slot %u for alive, but it has no body; making it again at (%.1f, %.1f, %.1f)", (unsigned)slot,
            bot.spot[0], bot.spot[1], bot.spot[2]);
        bot.respawnAsked = bot.streamAnswered = false;
        bot.tries = 0;
        bot.bodyOwed = true;
        bot.bodyTries = 0;
        MakeOwedBody(thread, slot);
        return;
    }
    if (bot.respawnAsked && !bot.streamAnswered && Word(row + Lay().streamState) == 1) {
        // The script has chosen a spawn point and waits for the player's computer to say the place is loaded.
        uint32_t eventId = Word(row + Lay().streamEvent);
        Log("bridge: slot %u has a spawn point; answering 'loaded' (event 0x%X)", (unsigned)slot, (unsigned)eventId);
        if (eventId) Call(thread, kSevInduceEvent, eventId);
        bot.streamAnswered = true;
        return;
    }
    bool retry = bot.respawnAsked && deadForMs - bot.askedAt >= kRespawnRetryMs;
    if (retry) {
        Log("bridge: slot %u is still dead %lu s after its respawn was asked", (unsigned)slot, (deadForMs - bot.askedAt) / 1000);
        BridgeLogRows();
        bot.respawnAsked = bot.streamAnswered = false;
    }
    if (bot.respawnAsked || deadForMs < kRespawnAfterMs || bot.tries >= kRespawnTries) return;
    // (Co-op: only once the mode script has counted a life off. Without lives left the bot waits for the script.)
    if (Lay().respawnReady >= 0 && Word(row + Lay().respawnState) != (uint32_t)Lay().respawnReady) {
        if (!bot.outLogged && deadForMs >= kRespawnAfterMs + 5000) {
            bot.outLogged = true;
            Log("bridge: slot %u is not to come back yet (respawn state %u in the %s table)", (unsigned)slot, (unsigned)Word(row + Lay().respawnState), Lay().what);
        }
        return;
    }
    uint32_t eventId = Word(row + Lay().respawnEvent);
    ++bot.tries;
    bot.respawnAsked = true;
    bot.askedAt = deadForMs;
    if (!eventId) {
        Log("bridge: slot %u has no respawn event in the player table (try %d)", (unsigned)slot, bot.tries);
        return;
    }
    // What a player's computer sends when the player asks to respawn: no spawn point of its own, no heading, and
    // "no request number", so the host's script picks the spawn point by its rules. (Co-op: only the spawn point,
    // none.)
    const uint32_t versusArgs[3] = {0, 0, 0xFFFFFFFFu}, coopArgs[1] = {0xFFFFFFFFu};
    if (Lay().respawnArgs == 1) RaiseChecked(eventId, coopArgs, 1);
    else RaiseChecked(eventId, versusArgs, 3);
    Log("bridge: asked the mode script to respawn slot %u (event 0x%X, try %d)", (unsigned)slot, (unsigned)eventId, bot.tries);
}

// Dead Men Walking's co-op script takes a player who joins after the start in two steps: it puts them in place
// ("joined, waiting", join state 3) and leaves the rest to a second chance that only takes players who were there
// when the script started (state 4: set to 0, "playing", once the match has begun). A bot always joins later, so it
// is let into play the way that second chance does on the host: its join state becomes 0 once the human plays.
// The spawn stream request of a bot (state 1: the place is chosen, is it loaded?) is answered at once, as the
// player's own computer does once it has loaded the place.
const uint32_t kCoopWaiting = 3;
const unsigned long kCoopInAfterMs = 1500;

void BridgeCoopMode(bool on) { g_coopMode = on; }

// Dead Men Walking as the game runs it now (the update's script of the alleys map, payne_grit_startup) is built on the
// versus scripts' framework and table. A player who joins gets join state 1 (the row set back), and the join callback
// (sub_3702) places a player only once the game has started (global 196): state 2, then 3. Nothing takes a player on
// from 1 or 3. Only those who were there when the script started are let in: they wait in state 4 (shown as down on
// the score list) until the second chance 3 s after the start (JoinSecondChance: the join rule, state 0, a spawn
// point; it sets global 196's third word when done) or the next placing of everybody. A bot always joins after the
// script started, so once the script is done with its joining (the row's died event made):
//   state 1: 4, as if it had been there from the start; the game's second chance lets it in when the waves begin.
//            When that chance has passed already: 0 (it is in play beside the human, where its body was made).
//   state 3: 0, as the second chance does (the callback has placed it already).
// The test of 2026-11-30 (r227): seven bots joined 20 s before the start and stayed in state 1 all match.
const uint32_t kGritJoined = 1, kGritPlaced = 3, kGritWaiting = 4;
const int kSecondChanceDoneGlobal = kGameStartedGlobal + 2;

void GritJoinStep(uint32_t slot, const uint8_t* row, const uint8_t* human, unsigned long now) {
    Bot& bot = g_bots[slot];
    const uint32_t state = Word(row + Lay().joinState);
    const bool settable = (state == kGritJoined && Word(row + Lay().diedEvent)) || state == kGritPlaced;
    if (!settable || !Word(human + Lay().active) || Word(human + Lay().joinState) != 0 || LabOption("nocoopin")) {
        bot.waitingSince = 0;
        return;
    }
    if (!bot.waitingSince || bot.waitingState != state) {
        bot.waitingSince = now ? now : 1;
        bot.waitingState = state;
        return;
    }
    if (now - bot.waitingSince < kCoopInAfterMs) return;
    const uint8_t* done = BridgeGlobal(kSecondChanceDoneGlobal);
    const bool chancePassed = done && Word(done) != 0;
    const uint32_t next = state == kGritJoined && !chancePassed ? kGritWaiting : 0;
    uint8_t* at = (uint8_t*)row + Lay().joinState;
    if (IsWritableMemory(at, 4) && WriteMemory(at, next)) {
        Log("bridge: slot %u joined Dead Men Walking after its start and was held in join state %u for %lu ms; now %u (%s)", (unsigned)slot, (unsigned)state,
            now - bot.waitingSince, (unsigned)next,
            next == kGritWaiting ? "waits as a player there from the start does; the game's second chance lets it in" : "in play, as the second chance does");
    }
    bot.waitingSince = 0;
}

// The rescue (the update's DMW script): a captured player waits at a rescue place with an interaction volume of
// number 700 + its slot; a player who uses it raises SEV_ON_MP_INTERACTION_SUCCEEDED with two words, the user's body
// (SEV_INDEX_TO_ID of it, less one, is the user's slot) and the volume's number; the handler (0x28732) takes it from
// any player in play and frees the captured one (sub_1D2C9: the "rescued" message, the rescuer's count).
const uint32_t kSevOnMpInteractionSucceeded = 0xFAF50A5C, kSevIndexToId = 0x66169946;
const uint32_t kRescuePlaces = 700;

bool BridgeCoopRescue(void* thread, uint32_t rescuer, uint32_t captured) {
    if (!IsBot(rescuer) || captured >= kSlots || g_leaving || !g_raise || g_layout != &kVersus || !g_coopMode) return false;
    const uint32_t handle = SlotHandle(rescuer);
    if (!handle || !Call(thread, kDoesPedExist, handle).Bool()) return false;
    const int id = Call(thread, kSevIndexToId, handle).Int();
    if (id != (int)rescuer + 1) {
        Log("bridge: the game's id for bot '%s''s body 0x%X is %d, not %u: no rescue", g_bots[rescuer].name, (unsigned)handle, id, (unsigned)rescuer + 1);
        return false;
    }
    CommandResult used = Call(thread, kSevOnMpInteractionSucceeded);
    const uint32_t eventId = used.ok ? used.slot[0] : 0;
    if (!eventId) {
        Log("bridge: the game gave no 'interaction succeeded' event; bot '%s' cannot free slot %u", g_bots[rescuer].name, (unsigned)captured);
        return false;
    }
    const uint32_t args[2] = {handle, kRescuePlaces + captured};
    if (!RaiseChecked(eventId, args, 2)) {
        Log("bridge: the rescue of slot %u could not be raised safely", (unsigned)captured);
        return false;
    }
    Log("bridge: bot '%s' frees the captured player of slot %u (interaction %u, event 0x%X)", g_bots[rescuer].name, (unsigned)captured,
        (unsigned)(kRescuePlaces + captured), (unsigned)eventId);
    return true;
}

bool BridgeBackAt(uint32_t slot, float* xyz, float* heading) {
    if (!IsBot(slot)) return false;
    memcpy(xyz, g_bots[slot].spot, sizeof g_bots[slot].spot);
    *heading = g_bots[slot].heading;
    return true;
}

void BridgeCoopStep(void* thread, uint32_t slot, unsigned long now) {
    if (g_leaving || !IsBot(slot)) return;
    const uint8_t* row = Row(slot);
    const uint8_t* human = Row(0);
    if (!row || !human || !Word(row + Lay().active)) return;
    if (g_layout == &kVersus) {
        if (g_coopMode) GritJoinStep(slot, row, human, now);
        return;
    }
    if (g_layout != &kCoop) return;
    Bot& bot = g_bots[slot];
    if (Word(row + Lay().joinState) == kCoopWaiting && Word(human + Lay().active) && Word(human + Lay().joinState) == 0) {
        if (!bot.waitingSince) {
            bot.waitingSince = now ? now : 1;
        } else if (now - bot.waitingSince >= kCoopInAfterMs && !LabOption("nocoopin")) {
            uint8_t* state = (uint8_t*)row + Lay().joinState;
            if (IsWritableMemory(state, 4) && WriteMemory(state, (uint32_t)0)) {
                Log("bridge: slot %u waited %lu ms as a late joiner of the co-op match; let into play (join state 3 to 0)", (unsigned)slot, now - bot.waitingSince);
            }
            bot.waitingSince = 0;
        }
    } else {
        bot.waitingSince = 0;
    }
    // (The script can ask twice for one coming back: when the spawn point it chose first is taken by then, it chooses
    // again and asks again. Each request is answered once.)
    if (Word(row + Lay().streamState) != 1) {
        bot.streamAnswered = false;
        return;
    }
    if (bot.streamAnswered) return;
    const uint32_t eventId = Word(row + Lay().streamEvent);
    bot.streamAnswered = true;
    Log("bridge: slot %u's place in the co-op match is chosen; answering 'loaded' (event 0x%X)", (unsigned)slot, (unsigned)eventId);
    if (eventId) Call(thread, kSevInduceEvent, eventId);
}

void BridgeMatchOver() { ForgetBots("the match is over"); }

void BridgeWhileScriptWaits(void* thread, unsigned long quietMs) {
    KeepJoinRule();
    static bool logged = false, answered[kSlots] = {};
    const unsigned long kWaitsMs = 1500;
    if (quietMs < kWaitsMs || GameLobbyState() != 0) {
        logged = false;
        for (bool& one : answered) one = false;
        return;
    }
    bool any = false;
    for (uint32_t slot = 1; slot < kSlots; ++slot) any = any || g_bots[slot].in;
    if (!any || !g_table || !LooksLikeTable(g_table)) return;
    if (!logged) {
        logged = true;
        Log("bridge: the mode script waits inside an event (quiet for %lu ms); the rows now:", quietMs);
        BridgeLogRows();
    }
    for (uint32_t slot = 1; slot < kSlots; ++slot) {
        if (!g_bots[slot].in || answered[slot] || g_bots[slot].streamAnswered) continue;
        const uint8_t* row = g_table + slot * Lay().rowBytes;
        if (Word(row + Lay().streamState) != 1) continue;
        const uint32_t eventId = Word(row + Lay().streamEvent);
        answered[slot] = true;
        g_bots[slot].streamAnswered = true;
        Log("bridge: slot %u is asked whether its place is loaded while the script waits; answering (event 0x%X)", (unsigned)slot, (unsigned)eventId);
        if (eventId) Call(thread, kSevInduceEvent, eventId);
    }
}


void BridgeKeepNote(unsigned long now) {
    char text[16 + kSlots * (kNameBytes + 16)];
    int at = snprintf(text, sizeof text, "%lu", now);
    for (uint32_t slot = 1; slot < kSlots; ++slot) {
        const Bot& bot = g_bots[slot];
        if (bot.in) at += snprintf(text + at, sizeof text - at, "|%u,%08X,%s", (unsigned)slot, (unsigned)bot.model, bot.name);
    }
    _putenv_s(kBotsNote, text);
}

int BridgeRecallBots(unsigned long now) {
    const char* text = getenv(kBotsNote);
    if (!text || !*text) return 0;
    char* at = nullptr;
    const unsigned long written = strtoul(text, &at, 10);
    if (now - written > kNoteStaleMs) return 0;
    int count = 0;
    while (*at == '|') {
        const uint32_t slot = strtoul(at + 1, &at, 10);
        if (*at != ',') break;
        const uint32_t model = strtoul(at + 1, &at, 16);
        if (*at != ',') break;
        const char* name = at + 1;
        const size_t length = strcspn(name, "|");
        if (slot == 0 || slot >= kSlots || length == 0 || length >= (size_t)kNameBytes) break;
        Bot& bot = g_bots[slot];
        bot = Bot{};
        bot.in = true;
        g_bodyGoingSince[slot] = 0;
        bot.model = model;
        bot.lives = 1;
        memcpy(bot.name, name, length);
        ++count;
        at = (char*)name + length;
    }
    if (count) Log("bridge: carrying on with %d bot(s) that the last build of this library brought in", count);
    return count;
}

const char* BridgeBotName(uint32_t slot) { return slot < kSlots && g_bots[slot].in ? g_bots[slot].name : nullptr; }

bool BridgeSlot(uint32_t slot, SlotInfo* out) {
    const uint8_t* row = Row(slot);
    if (!row) return false;
    out->active = Word(row + Lay().active) != 0;
    out->bot = g_bots[slot].in;
    out->bodyOwed = g_bots[slot].in && g_bots[slot].bodyOwed;
    out->alive = Word(row + Lay().alive) != 0;
    out->joinState = Word(row + Lay().joinState);
    out->team = TeamIn(row);
    out->kills = (int)Word(row + Lay().kills);
    out->deaths = (int)Word(row + Lay().deaths);
    return true;
}

uint32_t BridgeSlotHandle(uint32_t slot) { return SlotHandle(slot); }

// (The field SET_BULLET_VELOCITY_MODIFIER writes, found through the same lookup as PedOfHandle's; the game's fire reads
// it for every bullet a body fires, both its own way and the network way of a player's bullets.)
const int kPedBulletSpeedFactor = 0x534;
float BridgeBulletSpeedFactor(uint32_t handle) {
    const uint8_t* ped = PedOfHandle(handle);
    float factor = -1.0f;
    return ped && ReadMemory(ped + kPedBulletSpeedFactor, &factor) && std::isfinite(factor) ? factor : -1.0f;
}

bool BridgeTableKnown() { return Row(0) != nullptr; }

bool BridgeCoop() { return Row(0) != nullptr && g_layout == &kCoop; }

const uint8_t* BridgeGlobal(int number) {
    // (The player table is a count word, then the rows.)
    const uint8_t* row0 = Row(0);
    if (!row0 || number < 0) return nullptr;
    const uint8_t* at = row0 - 4 + (number - Lay().global) * 4;
    return IsReadableMemory(at, 4) ? at : nullptr;
}

// A player who leaves: the game's "player left" event of the mode script with the slot's event id and where the
// player was (the versus script's handler, sub_157DE: its mode's own leaving work, the slot's row set back). The body
// is taken out of the world first, without a death (a dead one too, with its corpse number: TakeOut), and deleted at
// once (DeleteNow): a body left waiting could still be in the world when the player leaves the match, past the bots'
// take-out (a living one was seen waiting 43 s). A body the game keeps stays the bots' to take out should the player
// leave before the game has deleted it (BodyOfBots).
const uint32_t kSevOnAnyPedLeftNetgame = 0xABA66068;
bool BridgeLeave(void* thread, uint32_t slot) {
    if (!IsBot(slot) || g_leaving || !g_raise || g_layout != &kVersus) return false;
    Bot& bot = g_bots[slot];
    if (bot.bodyOwed || bot.swapping) return false;
    const uint32_t handle = SlotHandle(slot);
    float at[3] = {bot.spot[0], bot.spot[1], bot.spot[2]};
    const char* body = "it had no body";  // (what became of its body, for the line below)
    if (Call(thread, kDoesPedExist, handle).Bool()) {
        CommandResult where = Call(thread, kGetPedCoords, handle);
        at[0] = where.Float(0), at[1] = where.Float(1), at[2] = where.Float(2);
        if (!TakeOut(thread, handle)) {
            body = "its body could not be taken out";
        } else if (DeleteNow(thread, handle)) {
            body = "its body deleted at once";
        } else {
            const unsigned long now = GetTickCount();
            g_bodyGoingSince[slot] = now ? now : 1;
            body = "its body left for the game to delete";
        }
    }
    CommandResult left = Call(thread, kSevOnAnyPedLeftNetgame);
    const uint32_t eventId = left.ok ? left.slot[0] : 0;
    if (!eventId) {
        Log("bridge: the game gave no 'player left' event; '%s' stays in slot %u", bot.name, (unsigned)slot);
        return false;
    }
    uint32_t args[4] = {handle, 0, 0, 0};
    memcpy(&args[1], at, sizeof at);
    if (!RaiseFourWords(eventId, args)) {
        Log("bridge: the 'player left' event could not be raised safely; '%s' stays in slot %u", bot.name, (unsigned)slot);
        return false;
    }
    Log("bridge: bot '%s' left slot %u ('player left' raised, event 0x%X, at %.1f, %.1f, %.1f; %s)", bot.name, (unsigned)slot, (unsigned)eventId, at[0], at[1],
        at[2], body);
    bot = Bot{};
    return true;
}

// Vendettas, the versus script's own (each player's target in a table of two words per slot, the threshold of kills,
// three events: declared, won, lost; see the notes in bridge.h).
const int kVendettaTable = 3710, kVendettaDeclared = 3707, kVendettaWon = 3708, kVendettaLost = 3709, kVendettasOn = 3743, kVendettaKills = 3744;
int BridgeVendettaKills() {
    if (g_layout != &kVersus) return 0;
    const uint8_t* on = BridgeGlobal(kVendettasOn);
    const uint8_t* kills = BridgeGlobal(kVendettaKills);
    if (!on || !kills || !Word(on)) return 0;
    const int n = (int)Word(kills);
    return n > 0 && n < 50 ? n : 0;
}

int BridgeVendettaOf(uint32_t slot) {
    if (g_layout != &kVersus || slot >= kSlots) return -1;
    const uint8_t* table = BridgeGlobal(kVendettaTable);
    if (!table || !IsReadableMemory(table, 4 + kSlots * 8) || Word(table) != kSlots) return -1;
    const int32_t target = (int32_t)Word(table + 4 + slot * 8);
    return target >= 0 && target < (int32_t)kSlots ? target : -1;
}

bool BridgeVendettaEvent(VendettaEvent what, uint32_t holder, uint32_t target) {
    if (g_layout != &kVersus || !g_raise || holder >= kSlots || target >= kSlots) return false;
    const uint8_t* id = BridgeGlobal(what == VendettaEvent::Declared ? kVendettaDeclared : what == VendettaEvent::Won ? kVendettaWon : kVendettaLost);
    if (!id || !Word(id)) return false;
    // (The third word is how the deciding kill was made: 2 would be a melee kill.)
    const uint32_t args[3] = {holder, target, 0};
    return RaiseChecked(Word(id), args, 3);
}

bool BridgeBotScore(uint32_t slot, BotScore* out) {
    if (slot >= kSlots || !g_bots[slot].in) return false;
    const uint8_t* row = Row(slot);
    if (!row || !Word(row + Lay().active)) return false;
    out->name = g_bots[slot].name;
    out->kills = (int)Word(row + Lay().kills);
    out->deaths = (int)Word(row + Lay().deaths);
    out->assists = (int)Word(row + Lay().assists);
    // The mode script's score list: a count of 16, then one number per slot.
    const uint8_t* scores = g_layout == &kVersus ? BridgeGlobal(kScoresGlobal) : nullptr;
    out->points = scores && IsReadableMemory(scores, (2 + slot) * 4) && Word(scores) == kSlots ? (int)Word(scores + 4 + slot * 4) : 0;
    out->alive = Word(row + Lay().alive) != 0;
    out->team = TeamIn(row);
    return true;
}

void BridgeLogRows() {
    if (LabOption("board")) LogBoard();
    if (!g_table) return;
    if (!LooksLikeTable(g_table)) {
        Log("bridge: the player table is gone");
        g_table = nullptr;
        return;
    }
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        const uint8_t* row = g_table + slot * Lay().rowBytes;
        if (!Word(row + Lay().active) && !g_bots[slot].in) continue;
        // Only a bot's name is written down: a human's name is nobody's business here.
        char name[kNameBytes] = "(human)";
        if (g_bots[slot].in) {
            memcpy(name, row + Lay().name, sizeof name - 1);
            name[sizeof name - 1] = 0;
            for (char& c : name) {
                if (c && (c < 32 || c > 126)) c = '?';
            }
        }
        Log("bridge: slot %u: active %u alive %u join-state %u respawn-state %u stream-state %u team %d kills %d deaths %d spawn point 0x%X "
            "events died 0x%X respawn 0x%X stream 0x%X name '%s'",
            (unsigned)slot, (unsigned)Word(row + Lay().active), (unsigned)Word(row + Lay().alive), (unsigned)Word(row + Lay().joinState),
            (unsigned)Word(row + Lay().respawnState),
            (unsigned)Word(row + Lay().streamState), TeamIn(row), (int)Word(row + Lay().kills), (int)Word(row + Lay().deaths), (unsigned)Word(row + Lay().spawnPoint),
            (unsigned)Word(row + Lay().diedEvent), (unsigned)Word(row + Lay().respawnEvent), (unsigned)Word(row + Lay().streamEvent), name);
        if (!LabOption("dump")) continue;
        // Every word of the row except the name (words 19 to 26), to work out the row's layout.
        char line[700];
        int used = 0;
        for (int word = 0; word < Lay().rowBytes / 4; ++word) {
            if (word >= Lay().name / 4 && word < (Lay().name + kNameBytes) / 4) continue;
            used += snprintf(line + used, sizeof line - used, " %d:%X", word, (unsigned)Word(row + word * 4));
        }
        Log("bridge: slot %u words:%s", (unsigned)slot, line);
    }
}

}  // namespace kex
