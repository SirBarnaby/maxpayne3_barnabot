// Max Payne 3 KEX, stage 4: the player bridge.
//
// The multiplayer mode scripts keep a table of 16 player slots and do everything a player gets (score, death
// messages, respawn, team) only for a fighter that sits in one of those slots. This file puts a bot's body into a
// slot the way the game itself brings in a player who joins: the body is created under the slot's "event id", and
// the mode script's own "a player joined" event is raised for the slot, so the script's own join code fills the row.
// A dead bot comes back the same way a player does: the slot's respawn event is raised, the script picks the spawn
// point, and the body is created again where the script says.
//
// To make that work a few of the game's script commands answer differently for a bot's slot, by swapping their
// handlers in the command table while script work is on (see scripttick.h). No game code is patched. The player
// table itself is found from the script's own request for a player's name, never from a fixed address.
#pragma once
#include <cstdint>

namespace kex {

// Plugin thread: swap the handlers in (true) or put the game's own back (false).
void BridgeHandlers(bool on);

// Everything below: script thread only.

// Puts a bot into player slot `slot` (1 to 15) of the running match. Returns the body's handle, 0 when it failed.
uint32_t BridgeJoin(void* thread, uint32_t slot, uint32_t model, float x, float y, float z, float heading, const char* name);

// The body (model) the bot in `slot` gets from its next life on. Should the game not make that body within a few
// seconds, the bot gets the body it had.
void BridgeSetBody(uint32_t slot, uint32_t model);

// The game's own object of the living or dead body of the bot in `slot`, or null (found the checked way).
uint8_t* BridgeBody(uint32_t slot);

// One step of a dead bot's way back into the match. Call a few times a second while the bot's body is dead.
void BridgeRespawnStep(void* thread, uint32_t slot, unsigned long deadForMs);

// Lab aid: raises one of the mode script's events with up to 8 arguments, the way the game's own event command
// does. False when the game's function for it has not been found.
bool BridgeRaise(uint32_t eventId, const uint32_t* args, uint32_t count);

// The match is over: forget every bot.
void BridgeMatchOver();

// Lab aid for trying a new build of this library in a running match. KeepNote leaves a note (outside the library)
// of which slots hold bots; RecallBots, in the newly loaded build, takes the bots of a fresh note back in and
// returns how many. `now` is the caller's clock in ms.
void BridgeKeepNote(unsigned long now);
int BridgeRecallBots(unsigned long now);
// The name of the bot in `slot`, nullptr when the slot holds none. Valid while the bot is in.
const char* BridgeBotName(uint32_t slot);

// A bot's line on the scoreboard, read from the mode script's player table. False when `slot` holds no bot or the
// table is not known. `name` stays valid while the bot is in.
struct BotScore {
    const char* name;
    int kills, deaths, assists;
    int points;  // the mode script's own score for the player (what Payne Killer ranks by)
    bool alive;
    int team;  // 0 or 1 in a team mode, -1 when the mode has no teams
};
bool BridgeBotScore(uint32_t slot, BotScore* out);

// What the mode script's player table says about a slot. False when the table is not known yet.
struct SlotInfo {
    bool active, bot, alive;
    bool bodyOwed;       // a bot the mode script has brought back to life whose new body is still to be made
    uint32_t joinState;  // 0: plays; anything else: the mode script has not let the player into the match yet
    int team;            // 0 or 1 in a team mode (the mode script puts a joining player on the smaller team), else -1
    int kills, deaths;
};
bool BridgeSlot(uint32_t slot, SlotInfo* out);

// The handle the game's commands take for the fighter of the player in `slot`.
uint32_t BridgeSlotHandle(uint32_t slot);

// For the time the mode script waits inside one of its events (Payne Killer does when the specials change): the
// regular work does not run then. Called from the scripts' WAIT command. A bot whose "is the place loaded?" the
// script waits for gets its answer here, and the rows are logged once per wait.
void BridgeWhileScriptWaits(void* thread, unsigned long quietMs);

// Where the mode script keeps its global variable with this number, or null (worked out from the player table,
// which is global 206 in the script the game runs; the older scripts on disk say 126).
const int kPlayerTableGlobal = 206;
const uint8_t* BridgeGlobal(int number);

// Lab aid: one log line per slot that is in use.
void BridgeLogRows();
// True while the player is being taken out of a running match: the bots' bodies are gone, nothing is ordered.
bool BridgeLeaving();
// Lab: the factor of the mode script's clock for now (see ClockFactor); 0 = as set at the start.
void BridgeClockFor(int factor);
// Lab switch: is there a file of this name beside the logic library?
bool LabFileThere(const wchar_t* name);
void BridgeWatchSession(void* thread);
// Logs once a minute how long the game has counted the player as idle; lab: starts that count again (MP3Kex.noidle).
void BridgeWatchIdle(void* thread);

}  // namespace kex
