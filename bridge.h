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

// Changes the living body of the bot in `slot` for one of another model at this place, without a death: the old body
// is taken out of the world (the mode script holds the bot for alive all the while) and the new one is made like a
// respawned body. False when that cannot start now. BridgeSwapStep carries it on (call it every work round); while
// BridgeSwapping, the bot has no body or its old one for a moment. Payne Killer's Max and Passos, Run and Stun's
// first stunner: the look the mode script gives a player at this PC only.
bool BridgeSwapBody(void* thread, uint32_t slot, uint32_t model, float x, float y, float z, float heading);
bool BridgeSwapping(uint32_t slot);
void BridgeSwapStep(void* thread, uint32_t slot);

// At a match's natural end the step back to the lobby comes a moment after the bots' bodies are gone (see
// ToLobbyHandler in bridge.cpp): this takes it, from the script work. Call it every work round.
void BridgeLobbyStep(void* thread);

// Fields of a body (the game's CPed) that the plugin reads: its event id (a player slot's number + 1), its corpse number
// (the game's "delete corpse" needs one), its network part, its ragdoll piece and its flags (where "delete corpse" sets
// 0x400).
const int kPedEventId = 0x394, kPedCorpseNumber = 0x12AC, kPedNetwork = 0x80, kPedRagdoll = 0x17C0, kPedFlags = 0x24;

// The game's own object of the living or dead body of the bot in `slot`, or null (found the checked way).
uint8_t* BridgeBody(uint32_t slot);

// The game's own object of the body that carries this event id (a player slot's number + 1), or null: the game's own
// lookup, found the checked way, which takes the first body in its pool with that id.
uint8_t* BridgeBodyOfEventId(uint32_t id);

// The game's pool of bodies, as its own lookup reads it: `size` places of `each` bytes from `bodies` on, and one byte
// a place at `marks` (0x80: the place is free). False when the game's code is not as expected.
struct BodyPool {
    uint32_t bodies = 0, marks = 0, each = 0;
    int32_t size = 0;
};
bool BridgeBodyPool(BodyPool* out);

// One step of a dead bot's way back into the match. Call a few times a second while the bot's body is dead.
void BridgeRespawnStep(void* thread, uint32_t slot, unsigned long deadForMs);

// Lab aid: raises one of the mode script's events with up to 8 arguments, the way the game's own event command
// does. False when the game's function for it has not been found.
bool BridgeRaise(uint32_t eventId, const uint32_t* args, uint32_t count);
// Has the mode script play a bot's Burst the game's way (its message, announcer and effects): `streak` is the game's
// number of the Burst (1 Bullet Time, 2 Paranoia, 3 Big Dog, 4 Intuition, 5 Sneaky, 7 Fresh Blood, 9 Weapon Dealer,
// 10 Weapon Double-Dealer, 14 Trigger Happy), level 1 to 3. False when the script gave the bot no Burst event.
bool BridgeUseStreak(void* thread, uint32_t slot, int streak, int level);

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
    int team;            // 0 or 1 in a team mode (the mode script puts a joining player on the smaller team), else -1 (co-op: 0)
    int kills, deaths;
};
bool BridgeSlot(uint32_t slot, SlotInfo* out);

// The handle the game's commands take for the fighter of the player in `slot`.
uint32_t BridgeSlotHandle(uint32_t slot);

// The factor the game's fire multiplies a gun's bullet speed by for the bullets of the body with this handle (one field
// of the body, which the game's command SET_BULLET_VELOCITY_MODIFIER sets), or -1 when the body is not found.
float BridgeBulletSpeedFactor(uint32_t handle);

// For the time the mode script waits inside one of its events (Payne Killer does when the specials change): the
// regular work does not run then. Called from the scripts' WAIT command. A bot whose "is the place loaded?" the
// script waits for gets its answer here, and the rows are logged once per wait.
void BridgeWhileScriptWaits(void* thread, unsigned long quietMs);

// Where the mode script keeps its global variable with this number, or null (worked out from the player table,
// which is global 206 in the versus script the game runs (the older scripts on disk say 126), and global 12619 in
// Dead Men Walking's co-op script).
const int kPlayerTableGlobal = 206, kCoopTableGlobal = 12619;
const uint8_t* BridgeGlobal(int number);

// True once the mode script's player table has been found (the script asks for the players' names when it starts).
bool BridgeTableKnown();
// True when that table is Dead Men Walking's: a co-op match with the human's partners against the mode script's own
// enemies. The versus modes' globals mean nothing there.
bool BridgeCoop();
// The match is Dead Men Walking by its game mode (the lobby's match), whichever table its script has: set by the
// squad each tick. The update's DMW script keeps the versus scripts' table and globals.
void BridgeCoopMode(bool on);
// Co-op only, for each bot every tick: lets a bot that joined after the start into play, and answers its spawn
// stream requests (see bridge.cpp).
void BridgeCoopStep(void* thread, uint32_t slot, unsigned long now);
// Dead Men Walking: the bot in `rescuer` frees the captured player in `captured` the way a player does at the
// captured one's side (the mode script's "interaction succeeded" event for the rescue place 700 + slot). False when
// that cannot be done now.
bool BridgeCoopRescue(void* thread, uint32_t rescuer, uint32_t captured);
// Where the mode script last brought the bot in `slot` back (its spawn place on the ground, and the heading). False
// when there is no such bot.
bool BridgeBackAt(uint32_t slot, float* xyz, float* heading);

// Takes the bot in `slot` out of the running match the way a player leaves (the mode script's own "player left"
// event; the body goes without a death). Versus modes only. False when that cannot be done now.
bool BridgeLeave(void* thread, uint32_t slot);

// Vendettas (versus modes). The mode script keeps each player's Vendetta target and raises three events of its own:
// declared (shown to everybody, announced to the target), won (the holder killed its target) and lost (the target
// killed the holder). The game raises them only on the holder's own computer, which a bot does not have: here they
// are raised for bots. BridgeVendettaKills: the kills the mode asks for before a Vendetta (0: none in this match).
// BridgeVendettaOf: the slot a player has a Vendetta on, -1 none.
enum class VendettaEvent { Declared, Won, Lost };
int BridgeVendettaKills();
int BridgeVendettaOf(uint32_t slot);
bool BridgeVendettaEvent(VendettaEvent what, uint32_t holder, uint32_t target);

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
