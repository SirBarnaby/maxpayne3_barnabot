#include "squad.h"
#include "settings.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>
#include <numbers>
#include <vector>

#include "aim.h"
#include "banter.h"
#include "bridge.h"
#include "career.h"
#include "command.h"
#include "gamecode.h"
#include "gamedata.h"
#include "gangwars.h"
#include "lab.h"
#include "log.h"
#include "perf.h"
#include "looks.h"
#include "natives.h"
#include "paths.h"
#include "pattern.h"
#include "tracefile.h"
#include "nav.h"
#include "walkmap.h"
#include "worldprobe.h"
#include "covermap.h"
#include "fastclock.h"

namespace kex {

namespace {

const uint32_t kSetGameplayCamRelativeHeading = 0x20C6217C, kSetGameplayCamRelativePitch = 0x6381B963, kWatchFace = 100;
const uint32_t kGetNetworkPlayerXp = 0xF8BC3984, kGetPlayerRank = 0x0302394F;
const uint32_t kNetworkGetGameMode = 0x542F6097, kLobbyGetOptionValue = 0xFD0AF1D4;  // (game mode, option id): the match's own settings
const uint32_t kSpawnGrenade = 0x34E8E337, kGrenade = 0xE973717C;  // (body, weapon, x, y, z, fuse seconds): the mode script's own way to make a live grenade
const uint32_t kTaskGoToCoordWhileAimingAtPed = 0x19E32C2E, kSetPedShootRate = 0xFB301746;
const uint32_t kTaskCombatMoveToCoverCoords = 0xC219CD65, kIsPedInCover = 0x972C5A8B;  // (body, x, y, z, the opponent)
const uint32_t kIsPedShooting = 0xE7C3405E, kSetPedInvincible = 0x1FC771E2;
const uint32_t kIsPlayerTargettingAnything = 0x456DB50D, kIsPlayerTargettingPed = 0xDBE470DD;  // (player) (player, body)
const uint32_t kTaskGoToCoordWhileShooting = 0x424FED42;  // (body, x, y, z, number, float, float, opponent, yes/no)
// How a fighter fires: its own pattern (on/off), shots in a burst (from, to), seconds between two shots and between
// two bursts (from, to), and "every shot goes where it aims" (on/off). All plain setters of the fighter's AI record.
const uint32_t kSetPedDucking = 0xB90353D7, kReloadPedWeapons = 0x9E1C4C76;  // (body, on), (body)
const uint32_t kIsPedDucking = 0x9199C77D;  // (body)
const uint32_t kTaskAimGunAtPed = 0x3B4CA777;                               // (body, opponent, ms, yes/no)
// The game's own order for walking a row of points one after the other without stopping at each: a script empties
// the route, adds up to eight points and hands the route to a fighter (pace 2 walk, 3 run; the last number 0 = once).
const uint32_t kTaskFlushRoute = 0x34219154, kTaskExtendRoute = 0x43271F69, kTaskFollowPointRoute = 0xB837C816;  // (), (x, y, z), (body, pace, 0)
const uint32_t kOverridePedFiringPatternCustom = 0xD622F7DE, kSetPedCustomFiringPatternShotsPerBurst = 0x91ACB728,
               kSetPedCustomFiringPatternTimeBetweenShots = 0x86B5FF2B, kSetPedCustomFiringPatternTimeBetweenBursts = 0x8572A5F9,
               kSetPedPerfectAccuracyOverride = 0x136BA027;
const uint32_t kSetPedEnableDistanceInaccuracy = 0xB6B77BAC, kSetPedEnableSpawnInaccuracy = 0x305CA230;  // (body, on, how much), (body, on)
const uint32_t kGetPlayerId = 0x1CC648EA, kGetPlayerPed = 0x6E31E993, kDoesPedExist = 0xF7C8D072, kIsPedDead = 0xF990EBB2,
               kGetPedModel = 0x25F5E8E1, kGetPedCoords = 0x9E3ED6AF, kGetPedHeading = 0xD8D707C6, kGetOffsetFromPed = 0xAD515B68,
               kGetPedHealth = 0x0ECC91AC, kApplyDamageToPed = 0x4DC27FCF, kGiveWeaponToPedHand = 0xD2103032, kGiveWeaponToPedHolster = 0x865E839A, kTaskCombatPed = 0xCB0D8932,
               kSevPlayerIsValidSlot = 0x0D6E3E53, kSetPedRelationshipGroup = 0x859990D1, kSetRelationshipBetweenRelGroups = 0xDB37D46E, kSetPedCombatMovement = 0x12E62F9E,
               kSetPedCombatRange = 0x8818A959, kSetPedSeeingRange = 0x4BD72FE8, kHasPedClearLosToPed = 0xED49888E,
               kTaskAttackMoveWhileAimingAtPed = 0x1AD378CB, kIsPedInjured = 0x2530A087,
               kSetLoadCollisionForPedFlag = 0x887E7D88, kIsPedWaitingForWorldCollision = 0x28BCF200, kRequestCollisionAtCoord = 0xCD9805E7, kGetPedSpeed = 0xBB824586, kTaskFollowNavMeshToCoord = 0xFE4A10D9,
               kRegisterTarget = 0x50A95442, kSetPedCombatRangeMin = 0xFF2BE6DE, kSetPedCombatRangeMax = 0x7DC35B63,
               kSetPedPathCanDropFromHeight = 0x394B7AC9, kSetPedPathCanUseClimbovers = 0xB7B7D442,
               kSetPedCombatAttributes = 0x81D64248, kTaskMeleeLite = 0x91BAB133, kTaskShootAtPed = 0xE878CC20,
               kAddAmmoToPed = 0x7F0580C7, kTaskGoStraightToCoord = 0x80A9E7A7, kSetPedAiTemplate = 0x740A036E,
               kGetIndexOfCurrentLevel = 0x6F203C6E, kIsPedInWater = 0x2A7FBBDF, kTaskJumpForward = 0x3F5D4488, kTaskJump = 0x0356E3CE, kSetPedCoordsNoOffset = 0x293C3D75, kSetPedHeading = 0xE9288F19, kSetPedDiesWhenInjured = 0xE94E24D4, kRemoveAllPedWeapons = 0xA44CE817, kRequestWeapon = 0xA9D5ADEC, kHasWeaponLoaded = 0x4132E42F, kGetWeaponFromHand = 0xF5A9F0F9, kGetWeaponType = 0x706A4B6F,
               kIsPedInAir = 0xD0060B64, kHasPedClearLosToSphere = 0x07D2C95F, kIsPedInCombat = 0xFE027CB5,
               kIsPedInMeleeCombat = 0xFD7814A5, kIsPedFleeing = 0x85D813C6, kIsPedRagdoll = 0xC833BBE1, kIsPedGettingUp = 0x320813E6, kSetPedToAnimated = 0x48ED4F81,
               kSetBlockingOfNonTemporaryEvents = 0xDFE34E4A, kReviveInjuredPed = 0x14D3E6E3, kSetPedHealth = 0x0A325D05,
               kClearPedTasksImmediately = 0xBC045625, kSetPedToRagdoll = 0x83CB5052, kIsPedVaulting = 0xC3169BDA, kIsPedOnFoot = 0xC60D0785;

// Lab aid: the last orders given to each bot's body, written to the log when a bot stands although it was sent
// somewhere.
struct OrderNote {
    unsigned long at;
    uint32_t hash;
    float x, y, z;
};
const int kOrderNotes = 10, kNotedSlots = 16;
OrderNote g_orders[kNotedSlots][kOrderNotes];
int g_orderCount[kNotedSlots];
unsigned long g_orderNow = 0;

const char* OrderName(uint32_t hash) {
    switch (hash) {
        case kTaskCombatPed: return "fight";
        case kTaskAttackMoveWhileAimingAtPed: return "attack move";
        case kTaskFollowNavMeshToCoord: return "nav route";
        case kTaskMeleeLite: return "strike";
        case kTaskShootAtPed: return "shoot";
        case kTaskGoStraightToCoord: return "straight";
        case kTaskFollowPointRoute: return "route";
        case kTaskGoToCoordWhileAimingAtPed: return "move aiming";
        case kTaskGoToCoordWhileShooting: return "move shooting";
        case kTaskCombatMoveToCoverCoords: return "into cover";
        case kTaskAimGunAtPed: return "aim";
        case kTaskJumpForward: return "jump";
        case kTaskJump: return "climb";
        case kClearPedTasksImmediately: return "clear";
        default: return nullptr;
    }
}

void TraceOrder(uint32_t slot, uint32_t hash, float x, float y, float z);  // (trace.inc)

void NoteOrder(uint32_t hash, const uint32_t* slots, int count) {
    if (!OrderName(hash) || count < 1 || !(slots[0] & 0x80000000u)) return;
    const uint32_t slot = (slots[0] & 0xFFu) - 1;
    if (slot >= (uint32_t)kNotedSlots) return;
    OrderNote& note = g_orders[slot][g_orderCount[slot]++ % kOrderNotes];
    note.at = g_orderNow;
    note.hash = hash;
    const bool place = count >= 4 && hash != kTaskMeleeLite && hash != kTaskShootAtPed && hash != kTaskCombatPed && hash != kTaskAimGunAtPed;
    note.x = place ? CommandResult{true, {slots[1]}}.Float() : 0;
    note.y = place ? CommandResult{true, {slots[2]}}.Float() : 0;
    note.z = place ? CommandResult{true, {slots[3]}}.Float() : 0;
    TraceOrder(slot, hash, note.x, note.y, note.z);
}

void LogOrders(uint32_t slot, unsigned long now) {
    if (slot >= (uint32_t)kNotedSlots) return;
    char text[512] = "";
    size_t used = 0;
    const int count = g_orderCount[slot] < kOrderNotes ? g_orderCount[slot] : kOrderNotes;
    for (int i = count; i > 0 && used < sizeof text - 64; --i) {
        const OrderNote& note = g_orders[slot][(g_orderCount[slot] - i) % kOrderNotes];
        used += (size_t)snprintf(text + used, sizeof text - used, " %s -%.1f s (%.1f, %.1f, %.1f);", OrderName(note.hash), (now - note.at) / 1000.0f, note.x, note.y, note.z);
    }
    Log("squad: ... its last orders:%s", text);
}

// The body's last order and how long ago it was given ("-" when none), for the film's thought.txt.
const char* LastOrderName(uint32_t slot, unsigned long now, unsigned long* age) {
    *age = 0;
    if (slot >= (uint32_t)kNotedSlots || !g_orderCount[slot]) return "-";
    const OrderNote& note = g_orders[slot][(g_orderCount[slot] - 1) % kOrderNotes];
    *age = now - note.at;
    return OrderName(note.hash);
}

// The game's ClearPedTasksImmediately also turns the body at once to a heading of the game's own (p013a: 10 of 18
// turns faster than 900 deg/s came within 0.3 s of one, 9 of them to the same heading, wherever the body faced): the
// body is turned back the way it faced, so that the clear stops its task and nothing else.
void ClearNow(void* thread, uint32_t handle) {
    const float heading = Call(thread, kGetPedHeading, handle).Float();
    Call(thread, kClearPedTasksImmediately, handle);
    if (std::isfinite(heading)) Call(thread, kSetPedHeading, handle, heading);
}

// Was the body's last order a straight walk to this very spot, given less than `withinMs` ago? Giving the same order
// again makes the body start its walk anew, and a body that is asked again every half second (a route planned again
// because the opponent it leads to keeps moving) never gets going.
bool JustSentStraightTo(uint32_t slot, float x, float y, float z, unsigned long now, unsigned long withinMs) {
    if (slot >= (uint32_t)kNotedSlots || !g_orderCount[slot]) return false;
    const OrderNote& note = g_orders[slot][(g_orderCount[slot] - 1) % kOrderNotes];
    return note.hash == kTaskGoStraightToCoord && now - note.at < withinMs && std::fabs(note.x - x) < 0.05f && std::fabs(note.y - y) < 0.05f &&
           std::fabs(note.z - z) < 0.05f;
}

// Was this the last order the body got, given at that time? (Then nothing else has been ordered since.)
bool LastOrderWas(uint32_t slot, uint32_t hash, unsigned long at) {
    if (slot >= (uint32_t)kNotedSlots || !g_orderCount[slot]) return false;
    const OrderNote& note = g_orders[slot][(g_orderCount[slot] - 1) % kOrderNotes];
    return note.hash == hash && note.at == at;
}

// The place that goes with the body's last order, for the log (an order that does not carry its place itself).
void NoteOrderPlace(uint32_t slot, float x, float y, float z) {
    if (slot >= (uint32_t)kNotedSlots || !g_orderCount[slot]) return;
    OrderNote& note = g_orders[slot][(g_orderCount[slot] - 1) % kOrderNotes];
    note.x = x, note.y = y, note.z = z;
}

template <typename... Args>
CommandResult NotedCall(void* thread, uint32_t hash, Args... args) {
    const uint32_t slots[] = {CommandSlot(args)..., 0u};
    NoteOrder(hash, slots, (int)sizeof...(args));
    return CallCommand(thread, hash, slots, (int)sizeof...(args));
}
#define Call NotedCall

// What bots carry: weapons of the game's multiplayer. `range` is the fighting range the game's own bot script gives
// the weapon's class (game). The other two are for the bot's own decisions: inside which distance it stands and
// shoots when the line of fire is clear, and how far from an opponent in the open its attack move stops (the co-op
// scripts pass 15 m there, which suits the start weapon).
// The rest is the game's own data (update.rpf common/data: unlocking_rules.xml for the rank a weapon comes at,
// loadoutscreen.xml for its weight in loadout squares and whether it is one-handed, weaponlevels.xml for the weapon
// level from which it can be carried in the left hand too, 0: never). `weight` is the class the health regeneration
// goes by: 0 light (up to 2 squares), 1 medium (up to 4), 2 heavy (up to 7), 3 very heavy.
struct Weapon {
    const char* name;  // the game's own name for it, without "WEAPON_"
    uint32_t hash;
    float range, shootWithin, stopShort;
    int rank, weight, dual;
    int hands;         // 1: a sidearm (the loadout's right or left slot), 2: two-handed (the bottom slot)
    float squares;     // its weight in the loadout screen's squares
};
const Weapon kWeapons[] = {
    {"SMG_MAC10", 0xD6CA055B, 40, 22, 15, 1, 1, 6, 1, 3},  // what the mode scripts hand a player; also for when another is not loaded
    {"SMG_MP5", 0x5818A173, 40, 22, 15, 4, 1, 0, 2, 4},
    {"RIFLE_AK47", 0xBFF084B9, 50, 32, 22, 1, 2, 0, 2, 5},
    {"SHOTGUN_MOSSBERG590", 0xF5F785A7, 20, 12, 8, 1, 1, 0, 2, 4},
    {"SMG_UZI", 0x4731AEA4, 40, 22, 15, 40, 2, 9, 1, 5},
    {"RIFLE_FAL", 0x4DFE88CD, 50, 32, 22, 4, 2, 0, 2, 6},
    {"SHOTGUN_BENELLIM3", 0x19E69EBD, 20, 12, 8, 4, 2, 0, 2, 5},
    {"PISTOL_DEAGLE", 0x1B38D183, 30, 18, 12, 40, 1, 9, 1, 4},
    {"RIFLE_G36K", 0x036DE6A2, 50, 32, 22, 40, 2, 0, 2, 7},
    {"PISTOL_PT92", 0x040DE373, 30, 18, 12, 1, 0, 6, 1, 1},
    {"SMG_PM12", 0xAC4A0D35, 40, 22, 15, 4, 1, 6, 1, 3},
    {"RIFLE_RUG30", 0x2B351E15, 50, 32, 22, 1, 2, 0, 2, 6},
    {"SHOTGUN_SPAS15", 0xF4F9FED1, 20, 12, 8, 20, 2, 0, 2, 7},
    {"PISTOL_COLT1911", 0xCC9B512F, 30, 18, 12, 4, 0, 5, 1, 2},
    {"MG_RPD", 0xF964263C, 60, 32, 22, 4, 3, 0, 2, 8},
    {"PISTOL_38", 0x183AA38D, 30, 18, 12, 1, 0, 3, 1, 2},
    {"PISTOL_TAURUS608", 0xDB7A2147, 30, 18, 12, 20, 1, 8, 1, 3},
    {"SNIPER_SG1", 0x00A27A53, 80, 45, 30, 20, 2, 0, 2, 7},
    {"SNIPER_M82", 0x48F8EAEC, 90, 50, 35, 40, 3, 0, 2, 8},
    {"MG_21E", 0x130E6DFC, 60, 32, 22, 40, 3, 0, 2, 11},
    {"PISTOL_GLOCK18", 0xA8AF8476, 30, 18, 12, 20, 0, 6, 1, 2},
    {"SHOTGUN_DOUBLEBARREL", 0x6DFA071B, 12, 8, 5, 40, 1, 5, 1, 4},  // the sawn-off
    {"SHOTGUN_WINCHESTERSX3", 0x1EA4D45D, 20, 12, 8, 40, 2, 0, 2, 7},
    {"RIFLE_97LC", 0xC393F0CC, 50, 32, 22, 20, 2, 0, 2, 7},
    {"SMG_FAMAEMT40", 0x75146205, 40, 22, 15, 4, 1, 0, 2, 3},
};
const int kWeaponCount = (int)(sizeof kWeapons / sizeof kWeapons[0]);
// How much good players of this game's multiplayer favour each weapon (of 10), in kWeapons' order: the strongest bots
// carry the best of their kind (WeaponWanted).
const int kMeta[] = {3, 6, 8, 4, 6, 10, 6, 8, 9, 3, 6, 7, 8, 3, 4, 2, 4, 4, 6, 4, 5, 7, 6, 7, 5};
static_assert(sizeof kMeta / sizeof kMeta[0] == sizeof kWeapons / sizeof kWeapons[0], "a favour per weapon");
const int kStartAmmo = 300;

// The mode scripts give the fighter of the player in slot N the relationship group 8 + N and make all those groups
// enemies of each other (in a free-for-all). A body made again after a death has to be put back into its group.
const int kFirstPlayerGroup = 8;
// In a team mode the mode script uses one group per team instead: 24 + team.
const int kFirstTeamGroup = 24;
// Payne Killer (a Deathmatch variant): everybody starts on team 0, the two "specials" (Max and Passos) are team 1.
// While a special's place is free the mode script lets team 0 fight among itself (who kills becomes special);
// with both places taken, team 0 stands together against the two. The mode script keeps the specials in a table
// among its globals: a count, then per special 10 words (the first is Max, the second Passos). In the script the
// game runs it is global 6074 (read from the script; older builds on disk have other numbers and 9 words), so the
// table is checked by its shape there and looked for after the player table when it is not.
const int kSpecialCount = 2, kSpecialWords = 10, kSpecialInUse = 0, kSpecialPlayer = 1, kSpecialState = 3, kSpecialNeeds = 4, kSpecialLook = 5,
          kSpecialStep = 6;
const uint32_t kSpecialActive = 2, kSpecialStates = 4, kSpecialSteps = 10;
const int kSpecialsGlobal = 6074, kGlobalsFrom = kPlayerTableGlobal + 1 + 16 * 55, kGlobalsTo = 12000;
// What the mode script puts into a special's hands, when the special is the player at this PC (so not for bots).
const uint32_t kMaxWeapon = 0xD6CA055B, kPassosWeapon = 0x130E6DFC;
const int kMaxAmmo = 90, kPassosAmmo = 200;
const int kHate = 2;  // (game: the relationship between opposing groups)
// How the game's fighter AI moves in a fight (0 stays put, 1 defends, 2 advances) and the range it likes (0 near).
const int kAdvance = 2, kNearRange = 0;
const float kSeeingRange = 120.0f;

const uint32_t kSlots = 16;
const int kMaxBots = 15;
// The player's fighter exists from the first seconds of the opening camera. Bots come in during it, one at a time:
// the mode script's join code takes a moment for each.
const unsigned long kFirstJoinAfterMs = 2000, kJoinEveryMs = 1500, kJoinAnywayMs = 20000;
const unsigned long kTableWaitMs = 8000;  // bots wait this long after the human's placing for the player table to be found
const float kPlacedFar = 3.0f;  // the human counts as set on its first place when it is this far from where it stood at first
// A new body is armed once the game has the bot's own weapon loaded, though not sooner than kArmSoonestMs; at the
// latest after kArmAfterMs, with what the game has. Waiting kArmAfterMs every time, a bot stood 2.6 s after each
// respawn (2026-12-03 lab, level 40: 33 respawns, 4 of them shot dead standing). Arming is what has the mode script
// set the body up as a player's (its player's 200 health comes with the weapon, on the same look in 12 of 15
// respawns on level 60): there is nothing of the mode script's to wait for. Classic or lab word armlate: it waits,
// as 1.2.0 did. A body armed early has the weapon in its hand looked at once more after kHandLookMs (HandLook).
const unsigned long kArmSoonestMs = 400, kArmAfterMs = 2000, kHandLookMs = 1000;
const unsigned long kThinkEveryMs = 500, kChaseAgainMs = 3000, kReportEveryMs = 5000;
// How a bot decides follows the game's own multiplayer test bot script (mp_bot): it explores the map from spawn
// point to spawn point, attacks an opponent it can see within 50 m or senses within 10 m, and after exploring for a
// while goes for the nearest opponent wherever they are. The numbers marked (game) are that script's.
const float kSeeWithin = 50.0f, kSenseWithin = 10.0f;                 // (game)
const unsigned long kExploreBeforeHuntMs = 5500, kExploreLegMs = 8000;  // (game)
// Gang Wars territories: the mode script's table (final build's number; entries of kTerritoryBytes after the count
// word), and how bots go for them.
const int kTerritoriesGlobal = 3980, kTerritoryCount = 8, kTerritoryBytes = 264;
const int kTerritoryThere = 0, kTerritoryNode = 8, kTerritoryOn = 12, kTerritoryInside = 44, kTerritoryOwner = 132, kTerritoryBlip = 156;
const uint32_t kGetBlipCoords = 0xEF6FF47B;
const int kTerritoryCrowd = 3;        // bots of a team beyond this many stay around a territory, not in it
const float kTerritoryRing = 6.0f;
const float kTerritoryHold = 2.0f, kGoalFightWithin = 18.0f;   // stands this near its middle; opponents nearer than this come first
const float kWorkFightWithin = 10.0f;                          // on its way to plant or defuse: only opponents this near, in sight
const float kCarrierFightWithin = 6.0f;                        // with a bag on its back only opponents this near, in sight
const float kGoalHeight = 2.0f;                                // a goal this much higher or lower is on another floor
const unsigned long kGoalLeaveMs = 20000;                      // a goal the bot cannot get to is left alone this long
const int kGoalFails = 3;                                      // after getting nowhere this often on the way
// Gang Wars' grab round: a bag is carried as this weapon in holster 3, taken from the ground within kBagReach and
// handed in inside the team's drop-off (the territory whose number the mode script keeps per team), which the
// script hears as "interaction succeeded" with its item's id.
const int kDropOffsGlobal = 5793, kDropOffItemBase = 20, kBagHolster = 3, kMaxBags = 8;
const uint32_t kBagWeapon = 0x6FCCD38B;
const uint32_t kGetWeaponFromHolster = 0x4F1AB270, kRemoveWeaponFromPed = 0x9C37F220, kOnInteractionSucceeded = 0xFAF50A5C;
const float kBagReach = 1.2f, kDropOffEdge = 0.5f;
const float kSameBag = 1.5f;  // a bag this near where the bot was going is the bag it was after
enum : int { kGoalBag = 100, kGoalDropOff = 200, kGoalBomb = 300, kGoalGuard = 400, kGoalBackOff = 500, kGoalLoot = 600, kGoalPartner = 700, kGoalHold = 800 };  // goal numbers: below 100 a territory, then a bag, the drop-off, a bomb site, the player to guard
// Gang Wars: the kind of round that is on (the mode script's record of the present round; the kinds are its numbers).
const int kMissionGlobal = 5530, kMissionKind = 12;
const int kRoundGlobal = 5535;  // +4 the round's number from 0, +8 how many rounds
enum : int { kMissionBomb = 1, kMissionGrab = 12, kMissionGrabLast = 14 };
// Gang Wars' bomb round: two sites (entries of kBombBytes after the count word), the attackers' tries left, who
// attacks and who defends. Planting and defusing reach the script as "interaction succeeded" with the site's item id
// (defusing: kBombDefuse more); a bot stands at the site as long as a player would be busy there.
const int kBombTriesGlobal = 5864, kBombsGlobal = 5865, kBombCount = 2, kBombBytes = 24, kBombSiteNode = 4, kBombArmed = 8;
const int kAttackTeamGlobal = 5791, kDefendTeamGlobal = 5792, kBombItemBase = 20, kBombDefuse = 2;
const float kBombReach = 2.0f, kBombGuard = 6.0f;
const unsigned long kBombToldMs = 1500;  // after a plant or defuse was told to the mode script, nobody tells it another for this long
const unsigned long kPlantMs = 3500, kDefuseMs = 5000;
const float kReached = 2.0f;                                           // (game)
const float kCombatRangeMin = 5.0f;                                    // (game)
const int kCombatAttributeOfBots = 8192;                               // (game)
const uint32_t kFiringPattern = 0xF0B711FF;                            // (game)
// With a clear line of fire inside its weapon's shooting distance a bot stands and shoots in bursts; otherwise it
// closes in, gun up (the game's "attack move" task). That task stops some way from its goal: the weapon's distance
// for a target in the open; a target behind a wall has to be approached much closer.
const float kStopShortBlocked = 3.0f;
// How good a bot is: six steps, in the order of SkillChoice (settings.h). The aim comes from the game's own AI
// templates, the ones its co-op mode gives its novice, normal and expert enemies. On top of that, by step:
//  - how long the bot takes to react to an opponent it can shoot, how long it shoots at a time, and how long it
//    waits after that when it does not use the time to move;
//  - how it moves in a shoot-out (FightMove): of 100 bursts, after how many it moves on, how far, and what it has
//    learned: to keep the distance that suits its weapon, to turn round when it is hit on the move, and to step out
//    of the opponent's sight when it is hurt;
//  - its senses: how wide it looks (a weak bot does not notice who comes up from behind), and from the fourth step
//    up it takes cover when it is hurt (TakeCover);
//  - the level it shows (the scoreboard), which so tells how it plays;
//  - its nerve for leaving a fight it is losing (BackOff), and its grenades (ThrowGrenade): of 100 lives, how many
//    start with one, and how far beside the opponent it may land.
struct Skill {
    const char* name;   // the settings file's word
    const char* title;  // as shown
    const char* aiTemplate;
    unsigned long reactMs, burstMs, pauseMs;
    uint32_t moves;
    float step;
    bool mindsRange, turnsWhenHit, breaksSight;
    int levelFrom, levelTo;
    uint32_t backOffNerve, throwCarries;
    float throwMiss;
    int shootRate;  // (game) how fast its body pulls the trigger, of 100
    float sees;     // how far to either side of where it faces it notices an opponent beyond kNoticeWithin, in degrees
    bool steady;    // (game) its shots are not thrown off by distance or by having just appeared
};
const Skill kSkills[] = {
    {"fugitive", "Fugitive", "AIT_NOVICE", 600, 900, 900, 50, 2.5f, false, false, false, 1, 8, 0, 20, 3.5f, 50, 80, false},
    {"hardboiled", "Hard-Boiled", "AIT_NOVICE", 480, 1400, 600, 60, 3.0f, false, false, false, 9, 16, 25, 30, 3.0f, 65, 95, false},
    {"deadonarrival", "Dead on Arrival", "AIT_NORMAL", 400, 1800, 400, 70, 3.5f, true, false, false, 17, 25, 45, 40, 2.2f, 80, 110, false},
    {"hardcore", "Hardcore", "AIT_NORMAL", 330, 2200, 250, 80, 4.0f, true, true, false, 26, 34, 60, 45, 1.8f, 90, 135, false},
    {"oldschool", "Old School", "AIT_EXPERT", 270, 2500, 150, 90, 4.5f, true, true, true, 35, 44, 75, 55, 1.2f, 100, 180, true},
    {"newyorkminute", "New York Minute", "AIT_EXPERT", 220, 2500, 100, 100, 5.0f, true, true, true, 45, 50, 85, 60, 1.0f, 100, 180, true},
};
const int kSkillCount = sizeof kSkills / sizeof kSkills[0];
// The words of earlier builds, as lab options.
const struct {
    const char* word;
    int skill;
} kOldSkillWords[] = {{"novice", 0}, {"normal", 2}, {"expert", 4}};
// Judging a fight (BackOff): a bot that is losing a shoot-out (low health, and the opponent healthier or not alone)
// leaves it for a place that opponent cannot see, gets well there as a player does, and comes back. It decides once
// per fight; a novice never backs off, and a sore bot (banter.h) stays in too.
const int kHealthNone = 100;           // a body's health runs from kFullHealth down to this
const float kBackOffBelow = 0.5f;      // its own health, as a part of full, below which it thinks about leaving
const float kBackOffOdds = -0.15f;     // ... and how bad the fight must look (see Odds)
const float kSoreOdds = 0.25f;         // a sore bot backs off too when the fight looks this much worse still
const float kOddsPerBody = 0.25f;      // what one more body on a side counts for, as a part of full health
const float kFriendNear = 15.0f, kFoeNear = 25.0f;
const float kBackOffFrom = 5.0f;       // not from an opponent nearer than this: turning its back there loses for sure
const float kBackOffNear = 5.0f, kBackOffFar = 35.0f, kBackOffThere = 2.0f;  // how far away the place may be; how near counts as there
const unsigned long kBackOffMs = 16000, kBackOffEveryMs = 30000;
const float kBackOffWell = 0.8f;       // well enough to come back
// A player's health comes back by itself when the match's HEALTH REGENERATION option is on (the mode script sets a
// rate of 11 after 6000 ms without damage for a player of middle weight). A bot's body is not a player's, so the
// same is done for it here.
const unsigned long kRecoverAfterMs = 6000;
const float kRecoverPerSecond = 11.0f;
const int kOptionHealth = 3, kOptionAim = 4, kAimHardcore = 2;
// (A strike every 2.2 s at most, was 3: blind review 2, r393c, saw a bot strike and then stand shoulder to shoulder
// with its opponent for 2 s. Players strike again or shoot point-blank; the quiet gun is looked into by firelog.)
const unsigned long kMeleeEveryMs = 2200, kMeleeTakesMs = 1500, kMeleeSwingMs = 650;
// The shooting goes on while the target was in the line of fire this short a time ago and is not much farther away.
const unsigned long kLostSightMs = 2500;
const float kShootSlack = 5.0f;
// A moving bot that has not got this far in this time is not getting there that way (some places have no route
// for the attack move). Closing in, it first tries the plain "walk the nav mesh" task, then leaves that opponent
// alone for a while and explores.
const float kProgress = 2.0f;
const unsigned long kNoProgressMs = 5000, kLeaveAloneMs = 25000;
// The walk map (walkmap.h): how a bot follows a route on it.
const unsigned long kFeedEveryMs = 150, kPlanAgainMs = 2500, kSaveEveryMs = 300000, kTrailLegMs = 25000;
const int kCoverMapProbes = 60;  // level probes for the cover map per feed (covermap.h)
const int kCoverMapFastTimes = 8;
const unsigned long kNoWayAgainMs = 3000;  // a way found missing is not looked for again this soon ...
const float kNoWaySame = 2.0f;             // ... from and to about the same places (m)
const float kAtPoint = 1.0f;     // a route point counts as reached this near (flat)
// A running bot cannot turn tightly enough to hit a point close by: it circles it. And the game's straight walk
// often does not start at all for a point only 1 to 2.5 m away (seen many times: facing the point, speed 0). A bot
// that stays this near its next point for this long has reached it.
const float kNearPoint = 2.5f, kStretchHeight = 2.0f;
const float kNearer = 0.3f;      // ... and a bot that still gets this much nearer its point is neither circling nor standing
// A bot is on a stretch of its route only when it is about as high as the stretch runs. On the stairs under a stair
// head, or on the ground beside a raised part, it is not: sent on from there it walked into the wall beside it (seen
// on the docks: every attacker of a bomb round ended under the same landing). A stair head or foot is therefore
// walked right up to, and as the game's walk may stop a step short of where it is sent, the bot is sent a little past.
const float kOnLevel = 0.35f, kPastStairEnd = 0.6f;
const unsigned long kLabSetEveryMs = 15000;
const float kSlowWithin = 3.0f;
const int kSlowPace = 2;
// After getting stuck on a route a bot goes on point by point, at a walk only this long: blind review 1 (r389c) saw a
// bot creep 22 s at 1 m/s down a gap toward an opponent it could not see (all of it point by point after one stop).
const unsigned long kCarefulWalkMs = 3000;
const float kSprintFrom = 6.0f;  // a walk map point at least this far is sprinted to (mind.inc TravelPace); nearer ones are run to

// Stairs and ramps are narrow: no straight stretch is walked across the point where a route begins to climb or go
// down this much (a bot beside a stair head ran into the railing). The point cannot be asked for more exactly than
// kAtPoint: the game's straight walk does not move a body that is already within about 1 m of where it is sent.
const float kStairRise = 0.6f;
// A standing bot that has not even turned this near (degrees) the way it was sent is not stopped by anything on
// its way: it does not answer orders, and is cut out of what it is doing.
const float kNotTurned = 60.0f, kNotMovingSpeed = 0.2f;
const unsigned long kCirclesMs = 2000, kNearForgetMs = 1000;
const float kRouteStillSpeed = 0.2f;
const unsigned long kLinkShutMs = 120000;  // a level link that was walked before and cannot be walked now: out of routes this long
// Routes on the nav data (nav.h, PlanRoute): how much more a metre of open ground costs with an opponent about (calm:
// NavCosts' own), how many known opponents' sight a route keeps out of (each costs a look at every place searched), how
// long an opponent's last seen place counts without honest senses, and how long a link a bot could not get along is
// left out.
const float kNavOpenInFight = 5.0f;
const int kNavThreatsMost = 4;
const unsigned long kThreatKnownMs = 8000, kNavShutMs = 60000;
const float kOnLink = 3.0f;      // a bot that gets nowhere this near a link of its route was stopped on that link
const float kOnLine = 0.6f;      // ... and this near its line, by something on that link (not by cutting a corner)
const float kBlockedAhead = 0.5f, kBlockedNear = 0.3f;  // what stopped it is this far ahead; links that pass this near it go too
// A closed way (blind review 1, r389c: two bots ran into the same closed garage shutter for 75 s, each stop shut one
// link and the next route led into the shutter a metre to the side): a bot stopped within kClosedNear of where any bot
// was stopped in the last kClosedMs leaves out every link within kClosedWide of it, for kClosedShutMs.
const int kStopsKept = 16;
const float kClosedNear = 3.0f, kClosedWide = 2.5f;
const unsigned long kClosedMs = 180000, kClosedShutMs = 300000;
const float kCorridor = 0.6f;    // points this near a straight line are walked as one stretch
const int kKeepHeading = 6;
const unsigned long kKeepHeadingMs = 4000;
// Walking a route with the game's point route (see kTaskFollowPointRoute): the body runs through up to eight points
// without stopping, so the points can be asked for as exactly as the map knows them. That is what a door or a stair
// head needs: with one straight order per stretch a point counted as reached a metre away, and from there the next
// stretch led into the door frame or the railing.
const int kRouteHolds = 8;                 // points in one order (the game's route has room for no more)
const float kAtRoutePoint = 0.6f;          // a point is behind the bot when it is this near it,
const float kOnStretch = 0.45f;            // ... or this near the straight line from it to the next point
const float kRouteStraight = 0.15f;        // points this near a straight line need no order of their own
const float kRejoinFrom = 0.5f;            // a bot farther than kOnStretch off its stretch goes back onto it first, when that is this far
const int kRouteAhead = 2;                 // the next order is given when this many points of the last one are left
const int kPassedAhead = 3;                // how many points beyond the next one a bot may have passed between two looks
const unsigned long kRouteAgainMs = 1200;  // ... but no two orders nearer each other than this,
const unsigned long kRouteLastsMs = 15000; // and an order this old is given again
// Whether the game's point route moves these bodies at all is only seen in a match: after each order that should
// move the bot a few metres it is looked at again, and when the first ones all leave bots standing, the straight
// orders are used for the rest of the match.
const unsigned long kRouteTrialMs = 2500;
const float kRouteTrialFar = 2.5f, kRouteTrialMoved = 1.0f;
const int kRouteTrials = 6;
const float kGoalMoved = 3.0f;   // the goal moved this far: plan again
const int kTrailTries = 3;
// A bot that gets nowhere again and again, whatever it tries, is stuck in the map (in a pit, behind a pile): it first
// tries a jump forward, later it is put back where its body appeared.
const int kStallsToClimb = 1, kStallsToJump = 3, kStallsToPutBack = 9;
// A body stuck again within this time and distance of where it was put back is frozen (Unstick): a short knock-down.
const unsigned long kFrozenWithinMs = 120000;
const float kFrozenNear = 5.0f;
const int kFrozenFallMs = 600;
const float kStraightToGoal = 25.0f;  // a goal without a known way is walked to in a straight line only from this near
// A straight line to an opponent out of sight is walked only when the game's probe finds the first kStraightLook of it
// clear at knee and chest height over the body's place (see StraightClear); else kNoWayLeaveMs exploring.
const float kStraightLook = 6.0f, kStraightKnee = -0.55f, kStraightChest = 0.25f;
const unsigned long kNoWayLeaveMs = 6000;
const int kStraightBlockedLogged = 12;
const float kFallBackWithin = 15.0f;  // a body fallen out of the map goes back to a walked place this near
const float kFallAway = 4.0f, kHoleShut = 2.5f;  // ... but this far from a hole in the floor at least; ways within kHoleShut of it are shut
const unsigned long kHoleShutMs = 120000;
const int kHolesLogged = 20;
const unsigned long kFallAgainMs = 20000;  // a second fall through the floor this soon ends the body (Floored)
const int kHolesKept = 8;                   // holes no body is set back near, kHoleShutMs each
const float kFellBelow = 25.0f;  // this far under the lowest place where a body appeared is under the map
const float kDropStep = 1.5f;    // a body this much lower than at its last think is dropping
const float kProbeFrom = 1.0f;   // the ground is looked for from this far above a place
const float kFloorWithin = 3.0f; // a place has floor when the ground lies no further under it
const unsigned long kDropSeenMs = 1500, kNoFloorWaitMs = 8000;
const float kWedged = 0.4f, kHopAtLeast = 1.0f, kHopWithin = 6.0f, kHopHeight = 1.2f, kHopNear = 2.5f, kHopFarther = 3.0f;
const unsigned long kWedgedMs = 20000;
const unsigned long kHopAgainMs = 8000;  // a stop this soon after a hop, near where it set the body: the hop did not help
// Sent somewhere and still within this room after this long: stuck, whatever it was after in between (a bot that
// goes back and forth between a goal and an opponent starts each of them afresh and would never count as stuck).
const float kStandRoom = 1.5f;
const unsigned long kStoodTooLongMs = 8000;
// ... and sooner on a route whose next point is still ahead: pressed against something (blind review 2, r393c: a bot
// pushed into a closed chain-link gate for 8 s, jittering, before this check took it off). Lab word slowunstick: 8 s.
// (1.5 s since review 10, r410c: a bot stood nose to the same brick corner three times in 30 s and pushed into closed
// doors, 2.6 to 6 s each; the reviewer's rule: "not moved for 1.5 s when you meant to: take another route". Lab word
// slowpress: 2.5 s as before.)
const unsigned long kPressedMs = 900, kPressedOldMs = 2500;
const unsigned long kJumpTakesMs = 1200;
const int kSightLooks = 3;
const float kLookAhead = 8.0f;   // exploring new ground: how far ahead a bot looks for open space
const int kLookWays = 12;
const float kLookHigher = 0.8f;
const int kDeadEnds = 96;
const float kDeadEndNear = 2.5f;
const unsigned long kStuckAfterMs = 3000;  // an exploring run that stands still after this long is stuck
const unsigned long kLyingTooLongMs = 10000;  // knocked over for this long: the body will not get up by itself
// Knocked over and lying still this long, the game is asked to take the body out of its ragdoll (SET_PED_TO_ANIMATED),
// so that it gets up as a player does (blind review 3, r397c: a bot lay 10 s with an opponent in view, until the
// stand-up above). Lab word slowgetup: not asked.
const unsigned long kLyingStillMs = 1800;
const float kLyingStillSpeed = 0.3f;
// A body getting up (after a fall from a ledge, say) takes no orders; one that does not finish getting up in this
// time is cut out of it, and then the game's word that it is getting up is not believed for a while.
const unsigned long kGettingUpTooLongMs = 4000, kUpIgnoredMs = 8000;
const float kBodyInTheWay = 1.3f, kStepAside = 2.0f;  // another body this near a bot that stands: it steps this far aside
const unsigned long kStepAsideMs = 1200;
const int kFullHealth = 300;  // a bot body: 200 to lose before kHealthNone, as a player has (damage.inc)
const float kStuckSpeed = 0.15f;
const float kOtherFloor = 2.5f;  // an opponent this much higher or lower is not on the same floor
const float kNewGround = 3.0f;   // ... and no known point this near means the ground there is new
const unsigned long kNoEffectMs = 8000;  // shooting this long without hurting the target: push closer
const unsigned long kPushMs = 4000;
const float kPushTo = 8.0f;  // no closer than this
// Two bots a few metres apart with something low between them (a railing, a counter) can shoot for minutes and only
// graze each other, and a graze heals. Only a real loss of health counts as "my shooting works"; a bot that is
// already close goes right up to its opponent instead, which takes it round whatever stands between them.
const int kRealHurt = 40;
const float kChargeTo = 1.8f;
const int kThrowStaysLogged = 10;
const float kBareWithin = 4.0f;          // shot at this near twice without effect: something unseen stands between
const unsigned long kBareLeaveMs = 15000;  // ... and that opponent is left alone this long
const float kGrudgeReach = 1.5f;  // a bot with a grudge takes that opponent when it is at most this much farther than the nearest
// How the nav mesh serves on this map, as a score: up with every bit of way a route task takes a bot, down with every
// route task that leaves a bot standing. Low: the bots stop asking for routes and use the walk map.
const int kNavBest = 4, kNavWorst = -6, kNavPoor = -3, kNavFailCosts = 2;
// Places worth running to: where players have spawned in this match.
const int kMaxPlaces = 48;
const float kSamePlace = 6.0f, kPlaceFarEnough = 10.0f, kRandomRun = 20.0f;
// The mode script calls this work every 250 ms while its match runs. This long without a call: that script ended.
const unsigned long kScriptQuietMs = 60000;  // (a mode script can wait 13 s inside one event: Payne Killer)
const unsigned long kTallyEveryMs = 250;

// Who a bot is: a way of playing that stays with its name. Half of them are plain, so that the characters stand out.
//  - rusher: closes in before it stands and shoots, and rarely leaves a fight
//  - anchor: without an opponent it holds a place for a while instead of roaming
//  - flanker: comes at an opponent it cannot see from the side
//  - marksman: keeps its distance, carries a rifle
//  - objective: in a mode with goals it goes for them and fights only who is upon it
//  - team player: always works with its partner, whatever its skill
//  - duelist: goes for whoever leads the score
//  - scavenger: goes a long way for what a fallen fighter leaves behind
//  - grenadier: nearly always has a grenade
//  - brawler: gets close and strikes
//  - newcomer: slow to react, moves less in a fight
//  - avenger: goes after whoever killed it last
//  - wildcard: nobody knows which way it steps
enum class Persona { Plain, Rusher, Anchor, Flanker, Marksman, Objective, TeamPlayer, Duelist, Scavenger, Grenadier, Brawler, Newcomer, Avenger, Wildcard };
enum : int { kAnyKit = -1, kSmg, kRifle, kShotgun, kPistol };
struct Traits {
    const char* title;
    float stands;         // it stands and shoots from its weapon's distance times this
    float leans;          // added to how much a move in a fight goes toward (+) or away from (-) the opponent
    uint32_t nerve;       // of 100: how much of its skill's readiness to leave a lost fight it has
    uint32_t carries;     // of 100 lives, how many start with a grenade (0: as its skill says)
    float strikes;        // from how near it strikes instead of shooting
    unsigned long slow;   // added to its reaction time
    int kit;              // the kind of weapon it likes
};
const Traits kTraits[] = {
    {"plain", 1.0f, 0.0f, 100, 0, 2.5f, 0, kAnyKit},
    {"a rusher", 0.6f, 0.4f, 40, 0, 2.5f, 0, kSmg},
    {"an anchor", 1.1f, -0.2f, 120, 0, 2.5f, 0, kRifle},
    {"a flanker", 0.9f, 0.0f, 100, 0, 2.5f, 0, kSmg},
    {"a marksman", 1.25f, -0.4f, 120, 0, 2.5f, 0, kRifle},
    {"an objective player", 1.0f, 0.0f, 100, 0, 2.5f, 0, kAnyKit},
    {"a team player", 1.0f, 0.0f, 100, 0, 2.5f, 0, kAnyKit},
    {"a duelist", 0.9f, 0.2f, 60, 0, 2.5f, 0, kPistol},
    {"a scavenger", 1.0f, 0.0f, 130, 0, 2.5f, 0, kAnyKit},
    {"a grenadier", 1.0f, 0.0f, 100, 90, 2.5f, 0, kAnyKit},
    {"a brawler", 0.5f, 0.6f, 30, 0, 4.5f, 0, kShotgun},
    {"a newcomer", 1.0f, 0.0f, 150, 0, 2.5f, 500, kPistol},
    {"an avenger", 1.0f, 0.2f, 50, 0, 2.5f, 0, kAnyKit},
    {"a wildcard", 1.0f, 0.0f, 100, 0, 2.5f, 0, kAnyKit},
};
// The bots there are. The first ones are the regulars; `crew`: the tag some carry ("" none).
struct Character {
    const char* name;
    Persona persona;
    const char* crew;
};
const Character kCharacters[] = {
    {"Rook", Persona::Plain, ""},        {"Vega", Persona::Rusher, "NOIR"},    {"Marlowe", Persona::Marksman, "HBKN"}, {"Quinn", Persona::Plain, ""},
    {"Sable", Persona::Flanker, "NOIR"}, {"Dutch", Persona::Anchor, "HBKN"},   {"Novak", Persona::Plain, ""},          {"Ines", Persona::Duelist, ""},
    {"Brask", Persona::Brawler, "PKLR"}, {"Calla", Persona::Plain, ""},        {"Teo", Persona::Newcomer, ""},         {"Wren", Persona::Scavenger, "PKLR"},
    {"Ossian", Persona::Plain, "HBKN"},  {"Mirek", Persona::Grenadier, ""},    {"Juno", Persona::Avenger, "NOIR"},     {"Hale", Persona::Plain, ""},
    {"Pike", Persona::Objective, "PKLR"}, {"Corvo", Persona::Plain, ""},       {"Lux", Persona::Wildcard, ""},         {"Mags", Persona::TeamPlayer, "HBKN"},
    {"Rourke", Persona::Plain, ""},      {"Sil", Persona::Rusher, ""},         {"Tamsin", Persona::Plain, ""},         {"Oleg", Persona::Anchor, ""},
    {"Bex", Persona::Plain, "PKLR"},     {"Kasimir", Persona::Marksman, ""},   {"Nadia", Persona::Plain, ""},          {"Rafe", Persona::Flanker, ""},
    {"Dima", Persona::Plain, ""},        {"Yara", Persona::Duelist, "NOIR"},
};
const int kCharacterCount = sizeof kCharacters / sizeof kCharacters[0];
const int kRegularsOf10 = 6;  // with "regulars" on, this many of ten bots of a match are the first names; the others are drawn

// How it went between each bot and the human in earlier matches (the file "MP3Kex.rivals" next to the plugin: a
// line per bot, its name, how often it killed the human, how often the human killed it). With "regulars" on, a bot
// that is well behind comes into a match with a grudge (banter.h).
struct Record {
    int won = 0, lost = 0;
};
Record g_records[kCharacterCount];
bool g_recordsRead = false, g_recordsChanged = false;
const int kRivalBehind = 4;

void RecordsRead() {
    if (g_recordsRead) return;
    g_recordsRead = true;
    wchar_t path[260];
    LogicFile(L"MP3Kex.rivals", path);
    FILE* file = _wfopen(path, L"r");
    if (!file) return;
    char name[32];
    int won = 0, lost = 0;
    while (fscanf(file, "%31s %d %d", name, &won, &lost) == 3) {
        for (int i = 0; i < kCharacterCount; ++i) {
            if (!strcmp(kCharacters[i].name, name)) g_records[i] = {won, lost};
        }
    }
    fclose(file);
}

void RecordsSave() {
    if (!g_recordsChanged) return;
    g_recordsChanged = false;
    if (LabOption("background")) return;  // (a hidden lab run's human stands still: not the owner's record)
    wchar_t path[260];
    LogicFile(L"MP3Kex.rivals", path);
    FILE* file = _wfopen(path, L"w");
    if (!file) return;
    for (int i = 0; i < kCharacterCount; ++i) {
        if (g_records[i].won || g_records[i].lost) fprintf(file, "%s %d %d\n", kCharacters[i].name, g_records[i].won, g_records[i].lost);
    }
    fclose(file);
}

// Who plays in the next match, in the order they join (places in kCharacters): drawn for a number of bots, kept
// until a match with them is over. With "regulars" on, most are the first names, the same every match, and the
// others are drawn; else all are the first names.
int g_roster[kMaxBots] = {};
int g_rosterFor = -1;
uint32_t g_rosterSeed = 0;
// The host lobby has shown who comes to the next match while the last one was not closed yet (the squad closes a
// match only once the next one's mode script runs): those are the ones who come, so the roster stays.
bool g_rosterShown = false;
void DrawRoster(int wanted, uint32_t seed) {
    const bool regulars = SettingsNow().regulars && !LabOption("samebots");
    const int key = regulars ? wanted : 0;
    if (g_rosterFor == key) return;
    g_rosterFor = key;
    bool taken[kCharacterCount] = {};
    const int fixed = regulars ? (wanted * kRegularsOf10 + 9) / 10 : kMaxBots;
    uint32_t dice = seed * 2654435761u + 12345u;
    for (int i = 0; i < kMaxBots; ++i) {
        int pick = i;
        if (i >= fixed) {
            do {
                dice = dice * 1664525u + 1013904223u;
                pick = fixed + (int)((dice >> 8) % (uint32_t)(kCharacterCount - fixed));
            } while (taken[pick]);
        }
        taken[pick] = true;
        g_roster[i] = pick;
    }
}

const Character* CharacterOf(const char* name) {
    for (const Character& one : kCharacters) {
        if (!strcmp(one.name, name)) return &one;
    }
    return &kCharacters[0];
}

enum class Step { Joining, Fighting, Down, Away };  // (Away: it left the match in a huff; another bot takes its place)
const int kFallenKept = 12;
const float kNoticeWithin = 9.0f, kHearWithin = 30.0f;  // an opponent this near is noticed whichever way the bot looks; shots are heard from this far
const unsigned long kHitAlertsMs = 3000;                // a bot that was hit looks all round for this long
const int kPillsAtStart = 6;  // (game) painkillers a player starts a life with when health does not come back by itself

const int kMaxRoute = 48;

enum class Doing { Nothing, Exploring, ClosingIn, Walking, Trail, Straight, Shooting, Melee, Goal, Running };

#include "toolkit_state.inc"
#include "brain_state.inc"
#include "modes_state.inc"
#include "damage_state.inc"
#include "mind_state.inc"
#include "style_state.inc"
#include "arch_state.inc"

struct Member {
    uint32_t slot = 0;
    const char* name = "";
    Step step = Step::Joining;
    unsigned long since = 0;      // when the current step began
    unsigned long bodySince = 0;  // since when the present body has been seen alive, 0 = not yet
    unsigned long lastThink = 0, lastOrder = 0;
    // Lab word hitlog: the last thought that reached the target choice, and the last mark its thought passed (Think).
    unsigned long choseAt = 0;
    bool engaged = false;  // its last thought took on the opponent it sees before anything else (Engages)
    const char* thoughtMark = "";
    bool armed = false, hurt = false;
    unsigned long hurtSince = 0, hurtEndedAt = 0;  // since when it is going down; its last end of a body that would not die
    int lives = 0;
    // What the body was last told to do, and about whom.
    Doing doing = Doing::Nothing;
    uint32_t target = 0;          // the slot it is after, kSlots = nobody
    float lastDistance = 0;
    bool lastClear = false;
    unsigned long lastClearAt = 0, lastMelee = 0;
    uint32_t lastClearWhom = kSlots;  // whom it last had in its line of fire
    int grenades = 0;                 // grenades left in this life (see ThrowGrenade)
    unsigned long grenadeLandsAt = 0; // a thrown grenade is on its way and appears then, at grenadePlace, with grenadeFuse seconds left
    Spot grenadePlace;
    float grenadeFuse = 0;
    // The grenade seen in flight (flight.inc): when it leaves the hand, and once it does, the object of its model
    // flying until then, of which kind, with how much fuse left on landing.
    unsigned long grenadeReleaseAt = 0, grenadeFlightEnds = 0, grenadeFlightLookAt = 0;
    unsigned long throwStayUntil = 0;  // it stays where it threw from until then, unless it is hit (Think)
    uint32_t grenadeProp = 0, grenadeKind = 0;
    float grenadeFlightFuse = 0;
    // (The game takes an object's speed only once the object is in its physics world, a frame or more after it is
    // made: until it moves, the throw is given again from where the object is.)
    unsigned long grenadeReleasedAt = 0, grenadeLaunchUntil = 0;
    float grenadePlanned = 0, grenadeLaunchSpeed = 0;
    unsigned long vaultAt = 0;        // a climb onto a ledge is under way: the body is set on vaultTo then (see Vault)
    Spot vaultTo;
    unsigned long climbTurnSince = 0, climbTurnAt = 0;  // turning to face a climb since then, and last (ClimbGivenUp)
    Spot climbTurnTo;
    unsigned long noClimbUntil = 0;    // the climb at noClimbAt is not tried again before then
    Spot noClimbAt;
    // A vault over a waist-high wall of the nav data under way (NavVault): the body is carried from carryFrom to carryTo
    // over the top, frame by frame, between carryAt and carryUntil.
    Spot carryFrom, carryTo;
    unsigned long carryAt = 0, carryUntil = 0;
    int carryPoint = -1;  // the route point on the far side (the route goes on from it once over)
    Spot stillSpot;                   // where it has not moved a step from since `stillSince`
    unsigned long stillSince = 0;
    unsigned long couldShootSince = 0;  // since when an opponent has been there to shoot at, 0 = none is
    uint32_t couldShootWhom = 0;
    unsigned long couldShootMs = 0;     // ... and how long it takes to react to them (ToolkitReactMs)
    unsigned long thinkAt = 0;          // a thought owed before its turn (its reaction is over then), 0 = none
    const Skill* skill = &kSkills[2];
    const Character* who = &kCharacters[0];
    const Traits* traits = &kTraits[0];
    int kit = kAnyKit;                // the kind of weapon it has changed to in this match (kAnyKit: what it likes)
    Spot at;                          // where it was at its last thought
    int pills = 0;                    // painkillers in its pocket (Painkiller, Loot)
    bool upAsked = false;  // knocked over: the game was asked to stand it up (kLyingStillMs)
    unsigned long lootNotBefore = 0;
    uint32_t lastKiller = kSlots;     // who killed it last, how often in a row, and from how far
    int sameKiller = 0;
    float killedFrom = 0;
    uint32_t avenge = kSlots;         // an opponent it goes after wherever they are, until avengeUntil (Tally)
    unsigned long avengeUntil = 0;
    bool following = false;           // teamwork: on its way to the one it follows (Follow)
    Spot nowhereSpot;                 // where it was when it last got somewhere (GoesNowhere)
    unsigned long nowhereSince = 0;
    unsigned long hideUntil = 0;      // cover: until then it stays out of its opponent's sight (Hides)
    uint32_t hideTarget = 0;          // ... the opponent it hides from
    float hideTargetAt = 0;           // ... and how far off they were when it set off to hide (Hides: closing in)
    float hideWayLeft = 0;            // ... the least way left to its place so far, and when that last shrank (Hides: a stalled way)
    unsigned long hideWayAt = 0;
    bool hideEvades = false;          // ... out of an unseen shooter's line (situation 3), or to cover in a fight: its health does not end it
    Spot hideFrom;                    // ... where it stood before, and steps out to again
    bool hideStraight = false;        // ... and whether the way between the two is a straight one
    bool ducked = false;              // ... it has been told to duck
    unsigned long duckAskAt = 0;      // ... and the game is asked then whether it did (0: not asked)
    unsigned long duckedAt = 0;       // ... when it was told to duck (whether it is seen is judged once it is down)
    unsigned long hideNotBefore = 0;  // ... a place is not looked for again before then
    Spot hidPlace;                    // ... the place it hid in last, good until the opponent finds it there
    unsigned long hidAt = 0;          // ... and when (0: none)
    unsigned long followNotBefore = 0;
    Spot anchorAt;                    // an anchor: the place it holds until anchorUntil (Hold)
    unsigned long anchorUntil = 0, anchorNotBefore = 0;
    unsigned long pushAfter = 0;      // tricks: its grenade goes off then, and it goes in after it
    unsigned long coverSince = 0, coverUntil = 0, coverNotBefore = 0;  // sent into cover then, until then (0: it is not); see TakeCover
    bool coverTaskSeen = false, blindAsked = false, blindSeen = false;  // (lab word nativecover)
    bool coverIn = false;             // ... and the game has said it is in cover
    Spot huntSpot;                    // tricks: where an opponent it has killed will likely come from, worth going to until huntSpotUntil
    unsigned long huntSpotUntil = 0;
    const Weapon* weapon = &kWeapons[0];  // what the present body carries
    const Weapon* wanted = nullptr;       // the weapon chosen for this life: asked for as the body came, given when armed
    unsigned long handLookAt = 0;         // a body armed early: when the weapon in its hand is looked at again (0: never)
    unsigned long exploringSince = 0;  // 0 = not exploring
    Spot goal;                    // where it is exploring to
    bool exploreByRoute = false;  // ... by a task that needs the nav mesh
    Spot progressSpot;            // where the bot was when it last got somewhere while moving, and when that was
    unsigned long progressAt = 0;
    unsigned long effectAt = 0;   // when its shooting at the present target began or last hurt them
    int effectFrom = 0;           // the target's health at that time
    bool charges = false;         // its push goes right up to the opponent
    int targetHealth = 0;
    unsigned long pushUntil = 0;  // until then it moves closer instead of shooting
    uint32_t noEffectWhom = kSlots;  // whom it last shot at a while without hurting them, and when (a second time near: let be)
    unsigned long noEffectAt = 0;
    // Its way: point numbers of the nav data (nav.h) or else of the walk map (walkmap.h), where they are, the next one to
    // reach, the one it was last sent to.
    int route[kMaxRoute] = {};
    Spot routeAt[kMaxRoute];
    bool routeNav = false;        // the points are the nav data's
    int routeCount = 0, routeNext = 0, routeLeg = -1;
    bool routeEnd = false;        // past the last point: the last steps go straight to the goal
    int toward = -1;            // the walk map point it was last sent to, and when: a new plan does not turn it back
    unsigned long towardAt = 0;
    // Its present point route order: the walk map points in it (-1: a place on the way back to its stretch), when it
    // was given, and the look at whether it moved the body (trialAt 0: none owed).
    int ordered[kRouteHolds] = {};
    int orderedCount = 0;
    unsigned long orderedAt = 0, trialAt = 0;
    Spot trialFrom;
    int nearPoint = -1;           // the map point it has been near since `nearSince` while sent to it (see kNearPoint)
    int gaveUpPoint = -1;         // the last map point it went on past without reaching it (no way back onto its stretch)
    unsigned long nearSince = 0, nearSeen = 0;
    float nearBest = 0;           // ... and the nearest it has been to it (the clock starts again while it still gets nearer)
    unsigned long labSetAt = 0;   // lab ("bombtest"): when it was last set on a bomb site
    Spot routeGoal;
    unsigned long routePlannedAt = 0;
    Spot noWayFrom, noWayTo;      // the last way it found none for, from where, and when (PlanRoute does not look again at once)
    // First points of its routes it stood beside and could not walk to (DropLink), and when: routes start past them a
    // while (PlanRoute).
    Spot badStart[3];
    unsigned long badStartAt[3] = {};
    int badStarts = 0;
    // Where its last stops on the way were, and when (Trapped): three in one small place is a dead end.
    Spot trapStop[3];
    unsigned long trapStopAt[3] = {};
    int trapStops = 0;
    unsigned long noWayAt = 0;
    int trailFails = 0;           // how often a learned route to the present target did not work
    unsigned long movedAt = 0;    // when it was last seen moving
    int stalls = 0;               // how often in a row it got nowhere, whatever it tried
    unsigned long holdUntil = 0;  // no new order before then (a jump is under way)
    const char* holdWhy = "";     // what set holdUntil last (the fire log names it)
    const char* hitterSkipped = "";  // why ChooseTarget passed over the one who hit it last (hitlog)
    unsigned long openRunAt = 0;  // when it last got out of sight of one who saw it from beyond its gun's reach
    Spot spawnSpot;               // where the present body appeared
    bool spawnKnown = false;
    unsigned long lyingSince = 0;  // knocked over and not up again yet
    bool adopted = false;         // taken over from an earlier load of this library: its body did not just appear
    unsigned long moveSince = 0;  // since when it has been closing in the present way
    Spot hopSpot;                 // where the last wedge rescue set it down, when, and how many in a row
    unsigned long airSince = 0;   // since when its body has hung "in the air" without moving (Hangs), and the tries so far
    int airTries = 0;
    int frozenTries = 0;          // tries to free a body that takes no orders on its fight legs (Frozen)
    Spot frozenSpot;
    unsigned long frozenAt = 0;
    unsigned long fellAt = 0;     // when it last fell through a hole in the map's floor (Floored)
    unsigned long throwShiftFor = 0;  // the throw stay it moves off its spot in, when it last moved, how often, which side (ThrowShift)
    unsigned long throwShiftAt = 0;
    int throwShiftCount = 0;
    float throwShiftTurn = 0;
    Spot hangSpot;                // ... where and when the last try was (tries at the same place go on to the next kind)
    unsigned long hangAt = 0;
    Spot putSpot;                 // where it was last put back (stuck check) and when: a body stuck there again is frozen
    unsigned long putAt = 0;
    unsigned long hopAt = 0;
    int hops = 0;
    bool careful = false;         // after getting stuck on a route: point by point, no straight stretches
    unsigned long carefulAt = 0;  // when it began (it walks only for kCarefulWalkMs after that)
    unsigned long asideAt = 0;    // when it last stepped aside from what stopped it on a nav link (Unstick)
    bool asideDue = false;        // stopped on a nav link for the first time a while: a step aside before the link is left out
    bool exploreOnTrail = false;
    unsigned long legSince = 0;   // when the present exploring goal was chosen
    unsigned long leaveAloneUntil[kSlots] = {};  // per slot: an opponent it could not reach is left alone until then
    int group = -1;               // the relationship group its present body is in
    bool special = false;         // Payne Killer: its present body has been given a special's weapons
    // Gang Wars: the goal it goes for (-1 = none; see kGoalBag), how often it got nowhere on the way, and until
    // when it leaves goals alone after that.
    int modeGoal = -1, goalFails = 0;
    unsigned long noGoalUntil = 0;
    unsigned long atGoalSince = 0;  // bomb round: since when it has been busy at its site (0 = it is not)
    float height = 0;               // how high the body was at its last think, and when (0: not known)
    unsigned long heightAt = 0, waitingSince = 0;  // since when the game holds it frozen for the map's floor
    Spot stallSpot;                 // where it stood the last time it got nowhere, and when
    unsigned long stallAt = 0;
    Spot jumpFrom;                  // where it last tried to climb or jump out of being stuck, and when (0 = told already)
    unsigned long jumpAt = 0;
    bool jumpClimbs = false;
    unsigned long upSince = 0, upIgnoreUntil = 0;  // getting up since then (0 = it is not); see kGettingUpTooLongMs
    Spot standSpot;                 // where it has stood since `standSince` although it was sent somewhere
    unsigned long standSince = 0;
    int health = 0;                 // its body's health at the last think (0: not looked yet), and when it last lost some
    unsigned long hurtAt = 0, recoverAt = 0;
    float recoverOwed = 0;          // (parts of a health point that have not been given yet)
    int foesSeen = 0, friendsNear = 0;  // opponents in its sight and team mates near it at the last look (ChooseTarget)
    unsigned long backOffUntil = 0, backOffNotBefore = 0;  // backing off until then (0: it is not); no new decision before
    // A shoot-out (FightMove): when its present standing burst began, the burst after which a move was last
    // thought about, and the move that is under way (moveUntil 0: none): from where to where, on which side of
    // its line of fire (1 left, -1 right), and its own and the opponent's health when it set out.
    unsigned long burstAt = 0, moveThoughtAt = 0, moveUntil = 0;
    Spot moveFrom, moveTo;
    int moveSide = 1, moveHealth = 0, moveTargetHealth = 0;
    bool moveFired = false;       // seen firing during its present move
    Spot backOffTo;
    uint32_t backOffFrom = 0;       // ... the slot it is backing off from
    Kit tk;                         // what it has of the player's toolkit (toolkit.inc)
    Brain br;                       // its judgement, role and play (brain.inc)
    Modes md;                       // its hero look and last stand (modes.inc)
    Damage dm;                      // what it lost lately (damage.inc)
    Mind mi;                        // how it fights and moves (mind.inc)
    StyleState st;                  // the style that drives it, lab words style1..4 (style.inc)
    ArchState ar;                   // ... and the mind of an architecture, lab words arch1..4 (arch.inc)
    unsigned long backAt = 0;       // Away: another bot comes into its slot then
    unsigned long quitSince = 0;    // it has said it leaves in a huff (0: it has not); tried until it is out
};

// Lab aid with learn (LearnTour): how often the standing lab player is moved on, and how many stops are remembered.
const unsigned long kTourMs = 45000;
const int kTourMemory = 16;

struct Squad {
    bool match = false;
    unsigned long lastWork = 0, playerSince = 0, lastJoin = 0, lastReport = 0;
    unsigned long threwAt[3] = {};  // when each team (and, last, those without a team) last threw a grenade
    bool askFloor = true;  // see Floored
    bool playerSeen = false, playerPlaced = false;  // see SquadWork: bots wait for the human's first place
    Spot playerFirst;
    unsigned long placedAt = 0;
    int wanted = 0, count = 0, failed = 0;
    int experience = -1;  // the human's experience as last read (-1: not yet in this match)
    int round = -1, roundKind = -1;  // Gang Wars: the round and its kind as last logged
    unsigned long heldAt = 0;        // when the game last held everybody (EverybodyHeld)
    Member members[kMaxBots];
    Spot places[kMaxPlaces];
    int placeCount = 0;
    uint32_t dice = 0;
    uint32_t player = 0;  // the human player's fighter
    // Twelve of the game's maps have no nav mesh: there the tasks that find a route do nothing at all. Learned per
    // match from how those tasks get on; on such a map bots only walk in straight lines.
    int navScore = 0;
    bool navPoorLogged = false;
    int level = 0;        // the game's number for the level of this match
    unsigned long lastFeed = 0, lastSave = 0;
    int looksLogged = 0, linksLogged = 0, circlesLogged = 0;
    int asides = 0;                                   // steps aside from what stopped a bot on a nav link (StepAside)
    int pointsMoved = 0;                              // nav route points moved off a wall (ClearOfWalls)
    int straightBlocked = 0;                          // straight lines at an unseen opponent refused: they met a wall (StraightClear)
    int navRoutes = 0, navNoRoute = 0, navShut = 0;  // routes on the nav data this match: found, not found, links left out
    int noWayAgain = 0;                               // ways not looked for again, as they were just found missing
    bool chatty = false;  // lab aid: every exploring decision is logged
    bool learn = false;   // lab aid: no fighting, the bots only explore, to fill the walk map of the level quickly
    // Lab aid with learn: the lab player's tour of the map (LearnTour).
    unsigned long tourAt = 0;
    Spot tourBeen[kTourMemory];
    int tourBeenCount = 0, tourStops = 0;
    Spot deadEnds[kDeadEnds];  // where exploring runs got stuck, newest over oldest
    int deadEndCount = 0;
    // Where bots were stopped on nav links lately (DropLink), newest over oldest: a second stop near one of them is a
    // way that is shut in this match (a closed shutter or door the survey saw open), and the whole place goes.
    Spot stops[kStopsKept];
    unsigned long stopAt[kStopsKept] = {};
    int stopCount = 0, closedWays = 0;
    bool parade = false;  // lab aid: no fighting, the bots line up in front of the human (to look at them)
    bool humanOut = false;  // lab words showcase and spectate: the lab's own player is out of play (HumanOutOfPlay)
    bool fireLog = false;   // lab words spectate and firelog: why the followed bot's gun stays quiet (mind.inc Held)
    bool bulletClock = false;  // lab aid: the bots' bullets timed against the game's own fire (mind.inc BulletClockFrame)
    // The factors the game's fire multiplies a gun's bullet speed by (MatchBulletSpeed): the human's body's, and the
    // one the game gives a bot's new body before it is raised; -1 until read. Said in the log once a match, and once
    // that one could not be read.
    float humanBulletFactor = -1.0f, botBulletFactor = -1.0f;
    bool bulletSpeedSaid = false, bulletSpeedUnread = false;
    bool classic = false;  // the setting brain = classic, as it was when the match started (Classic)
    bool recommended = false;  // the setting mind = recommended, in a Deathmatch of the owner's own game (never a lab game)
    // The score at the last look (Tally).
    bool tallied[kSlots] = {};
    int kills[kSlots] = {}, deaths[kSlots] = {};
    unsigned long lastTally = 0;
    bool deathmatch = false;  // every fighter for itself (Payne Killer too): each bot has its own look
    bool payneKiller = false, openSeason = false, specialsSeen = false;  // (see kSpecialCount)
    unsigned long noSpecialSince = 0;  // Payne Killer: no special in the match since then, after the first one (0: one is in)
    bool runAndStun = false;                       // (see ArmForRunAndStun)
    int gameMode = -1;                             // the lobby match's game mode (kGameMode..., gamedata.h), -1 not known
    unsigned lobbyVisits = 0;                      // LobbyVisits() when the match began
    const uint8_t* specials = nullptr;             // the mode script's table of specials, once found
    bool recover = false, gameRecovers = false;    // bots' health comes back (see kRecoverAfterMs); the game does it itself
    int playerHealth = 0;                          // lab aid "healthlog": the human's health as last logged
    unsigned long playerHurtSince = 0;             // ... when its health began to fall
    int playerHurtFrom = 0;                        // ... from this much
    // Moves in shoot-outs in this match (FightMove): how many, how many of them got the bot nowhere, during how
    // many the opponent lost health, and the way covered. `movePlain`: the game's walk-while-aiming task does not
    // move bodies on this map, a plain walk is used.
    int moves = 0, movesNowhere = 0, movesThatHurt = 0, movesNoRoom = 0, movesFired = 0;
    // New bodies armed (ArmNow): how many, how many before kArmAfterMs, the time they waited; weapons given again as
    // another was in the hand (HandLook).
    int armed = 0, armedEarly = 0, handFixes = 0;
    unsigned long armedMs = 0;
    int nowhere = 0, hides = 0;  // bots started again somewhere else (GoesNowhere); times a bot waited out of sight (Hides)
    int navVaults = 0, navVaultsJumped = 0;  // vaults over waist-high walls on nav routes (NavVault): with the clip, with the game's climb
    int hidesAside = 0, hidesByWay = 0, hidesBack = 0, hidesNone = 0, hidesNav = 0, hidesAtWall = 0, hidesCoverMap = 0, hidesDeadWall = 0;  // where hurt bots found their place out of sight (GoesToHide)
    int answers = 0;  // exchanges of fire in which a bot fired back first (mind.inc AnswersFirst)
    int engages = 0;  // fights taken on at sight before hiding, cover or holding (Engages)
    int trapsLeft = 0;  // dead ends a bot found by its stops and left (Trapped)
    bool hitLog = false;  // lab word hitlog (set beside fireLog)
    int upAsked = 0, gunLinesBlocked = 0, throwStaysCut = 0, throwStaysFought = 0, climbsGivenUp = 0, climbsSkipped = 0, frozenLogs = 0, frozenFalls = 0, hangTries = 0, stillTries = 0, stuckBodiesEnded = 0, holesShut = 0, throwShifts = 0, outgunned = 0, openRuns = 0, gunLinesGivenUp = 0, badStartsSkipped = 0;  // knocked-over bodies the game was asked to stand up; shots held for a blocked line;
                                                              // throws whose stay a hit ended
    Spot holes[kHolesKept];  // the last holes in the map's floor bodies fell through, and until when they are kept
    unsigned long holesUntil[kHolesKept] = {};
    int coverFights = 0, coverReloads = 0;  // ... bots sent to cover in a fight while healthy (of them, to reload)
    int ducksSeen = 0;           // ... and how many of those waiting the game said had ducked
    int coverOpenSkipped = 0;    // healthy bots' cover in a fight passed over: no wall at the place out of sight
    int hideWhy[5] = {};  // why bots left a place out of sight (HideWhy)
    int hideMeets = 0;    // ... of them, to meet an opponent closing in on it (Hides)
    int hideStalls = 0;   // ways to a place out of sight that stalled (Hides)
    int strikesTurned = 0;  // strikes not made at one beside or behind it (Think)
    int throwsMovedOn = 0;  // throws after which the bot moved on at once, the blast too far to reach it (ThrowGrenade)
    bool summed = false;         // the log has this match's summary (Summary)
    int routeOrders = 0, routeMoved = 0, routeStood = 0;  // point route orders in this match; those looked at again that moved the bot, or left it standing
    bool routeTaskOff = false;                            // ... the game's point route does not move bodies here: straight orders
    int routePoolSize = 0, routePoolMost = 0;             // the game's pool of point routes: places, and the most seen in use (RouteRoom)
    int routeRoomRefused = 0, routeRoomUnknown = 0;       // ... point route orders not given: pool nearly full, or not readable
    int routesLogged = 0;
    float movedMetres = 0;
    bool movePlain = false;
    // Where fighters fell in this match, newest over oldest: bots are drawn there ("focus"), and a fallen fighter
    // leaves a painkiller behind (Loot).
    struct Fallen {
        Spot at;
        unsigned long when = 0;
        bool looted = false;
    } fallen[kFallenKept];
    int fallenCount = 0;
    Spot appeared[kSlots];  // where each player's body last appeared (appearedKnown)
    bool appearedKnown[kSlots] = {};
    int coversTried = 0, coversTaken = 0;  // TakeCover in this match: bots sent into cover, and those the game then said were in cover
    // Native trials (lab words nativecover, navtrial): the game's own cover task's word that it runs, blindfire asked and seen; the nav mesh trial's step.
    int coverTaskSeen = 0, blindAsked = 0, blindSeen = 0;
    int navTrial = 0, navTrialTries = 0;
    uint32_t navTrialSlot = 0;
    unsigned long navTrialAt = 0;
    Spot navTrialFrom, navTrialTo;
    bool coverOff = false;                 // ... the game's cover task does nothing for bots here
    bool regenerates = false;  // the match's rule: a player's health comes back (so no painkillers at the start)
    bool specialsLooked = false;  // found, or given up (the table is looked for again for a while: the mode script fills it after the match starts)
    int specialsTries = 0;
    std::chrono::steady_clock::time_point specialsTriedAt{};
    KitMatch tk;               // the toolkit's side of the match (toolkit.inc)
    BrainMatch br;             // the team brain's side of the match (brain.inc)
    ModesMatch md;             // the modes' side of the match (modes.inc)
    DamageMatch dm;            // hits to bots in this match (damage.inc)
    StyleMatch st;             // the styles' side of the match (style.inc)
    ArchMatch ar;              // the architectures' side of the match (arch.inc)
    MindMatch mi;              // how the bots fought and moved (mind.inc)
    // Native finish (batch 5). Vendettas: who killed whom how often in this match; the slot each bot has a Vendetta
    // on (-1 none) and one it is about to declare (and when); the human's own Vendetta as last read.
    int pairKills[kSlots][kSlots] = {};
    int vendetta[kSlots], vendettaNext[kSlots];
    unsigned long vendettaAt[kSlots] = {};
    int humanVendetta = -1;
    int vendettasDeclared = 0, vendettasWon = 0, vendettasLost = 0, vendettasOnBots = 0;
    // Experience the mode script gave the human in this match (SquadExperience).
    int xpAwards = 0, xpAsked = 0, xpGiven = 0;
    int quits = 0, replaced = 0, replaceFails = 0;  // bots that left in a huff, and those that came in their place
    bool vendettaMode = false;                      // the mode script had Vendettas on during the match
    Squad() {
        for (int& v : vendetta) v = -1;
        for (int& v : vendettaNext) v = -1;
    }
};

Squad g;

// Lab word showcase (cover.inc): pictures of the first of each of what a player can do, as bots do it in a match.
enum ShowWhat { kShowCover, kShowBlind, kShowVault, kShowClimb, kShowDodge, kShowRoll, kShowMelee, kShowGrenade, kShowPeek, kShowKinds };
// A bot's move a player can see (cover pose, blindfire, vault, climb, shootdodge, roll, strike, throw), from where it
// starts: for the lab's showcase pictures and the spectate film's match log (cover.inc, spectate.inc).
void LabShowcase(const Member& member, ShowWhat what, unsigned long now);
// Lab words showcase and spectate: the lab's own player is out of play, so no bot sees, hears, aims at or hides from it
// (set at a match's start: g.humanOut). The spectate film's events in game words (spectate.inc).
bool HumanOutOfPlay();
void SpecEvent(const Member& member, const char* text);

// Whether a part of the brain that 2.0 changed works as 1.2.0's did: all of them with the setting brain = classic,
// one at a time with that part's lab word (to compare the two).
bool Classic(const char* word) { return g.classic || LabOption(word); }

// Pushing in on an opponent that its shooting has not hurt for a while (see Think), until it is near enough.
bool Pushing(const Member& member, unsigned long now) { return now < member.pushUntil && member.lastDistance > (member.charges ? kChargeTo : kPushTo); }

// The match trace (trace.inc), used before it comes in the file.
void TraceShot(uint32_t slot);
// The toolkit (toolkit.inc), used before it comes in the file.
Member* MemberIn(uint32_t slot);
void ToolkitNewBody(void* thread, Member& member, unsigned long now);
void DamageNewBody(void* thread, Member& member, uint32_t handle);
int TravelPace(Member& member, unsigned long now);
bool MindLooksToward(const Member& member, float toward, unsigned long now);
bool MindForcesDive(const Member& member, unsigned long now);
bool MindOn();
uint32_t ToolkitGive(void* thread, Member& member, uint32_t handle);
uint32_t ToolkitSure(const Member& member, uint32_t target, unsigned long now);
unsigned long ToolkitBurstMs(const Member& member);
bool ToolkitParanoid(const Member& member, unsigned long now);
bool ToolkitIntuition(const Member& member, unsigned long now);
bool ToolkitSneakedPast(void* thread, const Member& looker, uint32_t slot, uint32_t handle, float distance, unsigned long now);
float ToolkitHears(const Member& member, uint32_t slot);
bool ToolkitSmokeBetween(const Spot& a, const Spot& b, unsigned long now);
void ToolkitSmoke(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now);
void ToolkitAdrenaline(Member& member, float amount);
bool ToolkitCamper(uint32_t slot, unsigned long now);
unsigned long ToolkitThrowAnim(void* thread, Member& member, uint32_t handle, uint32_t targetHandle, unsigned long now);
const char* GrenadeName(uint32_t hash);
bool Tricks(const Member& member);
const float kAdrenalineLoot = 0.4f;  // adrenaline for a painkiller from a fallen fighter (Loot)
// The team brain (brain.inc), used before it comes in the file.
float HeadingTo(const Spot& from, const Spot& to);
void AimAt(void* thread, Member& member, uint32_t handle, const Spot& at, unsigned long now);
uint32_t BrainCalled(const Member& member, int team);
bool BrainFlanks(const Member& member, uint32_t target);
int BrainFlankSide(const Member& member);
float BrainFlankWide(const Member& member);
bool BrainEscorts(const Member& member);
bool BrainLead(void* thread, const Member& member, Spot* where);
bool BrainRally(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& territory, unsigned long now);
bool BrainHotPlace(const Spot& here, Spot* where);
const Skill* MatchMeSkill(uint32_t slot);
bool MatchMeOn();
void BrainNewBody(Member& member);
void BrainSay(Member& member, const char* text, bool urgent, unsigned long now);
void FallBackPartner(Member& member, const Spot& to, uint32_t threat, unsigned long now);
float ModesStakes(const Member& member);
bool ModesPushSooner(int team);
bool DeliveryDropOff(Spot* where, float* within);
bool DeliveryCarrier(const Member& member, int team);
void DeliveryHandedIn();
int TurfFor(void* thread, Member& member, int ordinal, int team, const Spot& here, Spot* where, float* within, unsigned long now);

#include "gun.inc"

Spot Where(void* thread, uint32_t handle) {
    CommandResult at = Call(thread, kGetPedCoords, handle);
    return {at.Float(0), at.Float(1), at.Float(2)};
}

bool Living(void* thread, uint32_t handle) {
    return Call(thread, kDoesPedExist, handle).Bool() && !Call(thread, kIsPedDead, handle).Bool();
}

// Sets a body down elsewhere. Its walk map trail (`walker`: its slot, the human's 0) ends there: the way from where it
// was is no walk (hops taken for walks made links into walls).
// A body moved by hand keeps the way it faced: the game's own move turns it to one fixed heading (147 on map 40) in no
// time (the drill's turn sensor: 4 of 4 bodies set on a walk map point spun at 1000-2400 deg/s, q02/q025).
void PlaceBody(void* thread, uint32_t handle, float x, float y, float z) {
    const float heading = Call(thread, kGetPedHeading, handle).Float();
    Call(thread, kSetPedCoordsNoOffset, handle, x, y, z);
    if (std::isfinite(heading)) Call(thread, kSetPedHeading, handle, heading);
}

void SetBodyAt(void* thread, uint32_t handle, const Spot& to, int walker) {
    PlaceBody(thread, handle, to.x, to.y, to.z);
    WalkMapLost(walker);
}

// A point taken out of the walk map (its file keeps the place at (0, 0)).
bool TakenOut(const Spot& at) { return std::fabs(at.x) < 0.01f && std::fabs(at.y) < 0.01f; }

uint32_t Dice(uint32_t sides);
uint32_t Called(const Member& member, int team, const Spot& here);
uint32_t Leader(uint32_t notSlot, int team);
bool FightPlace(const Spot& here, unsigned long now, Spot* where);
struct Skill;
const Skill* SkillWanted(uint32_t slot);
int LevelOf(const Skill* skill, const char* name);

// The way a member plays: its own persona (kCharacters), or the one the settings ask of every bot ("kinds"), or
// plain (lab option "plain").
Persona PersonaOf(const Member& member) { return (Persona)(member.traits - kTraits); }
const Persona kKindsPersona[kKindsChoices] = {Persona::Plain, Persona::Plain, Persona::Rusher, Persona::Marksman, Persona::Flanker, Persona::Anchor,
                                              Persona::Brawler, Persona::Objective};
const Traits* TraitsFor(const Character* who) {
    if (LabOption("plain")) return &kTraits[0];
    const KindsChoice kinds = SettingsNow().kinds;
    return &kTraits[(int)(kinds == KindsChoice::Mixed ? who->persona : kKindsPersona[(int)kinds])];
}

bool IsOurs(uint32_t slot) {
    for (int i = 0; i < g.count; ++i) {
        if (g.members[i].slot == slot) return true;
    }
    return false;
}

// Puts `who` into player `slot` as `member` (bot number `number` of the match, from 0): a body a few steps from the
// player (the mode script moves it to a spawn point when it lets it play). False when the game made no body; the
// member is only written then.
// Dead Men Walking's partner joins as the other hero when the game has that look loaded already (modes.inc changes
// its body later otherwise).
uint32_t CoopJoinLook(void* thread, uint32_t slot) {
    if (!g.md.coopLook || LabOption("noherolook") || LabOption("nolooks")) return 0;
    bool ready = false;
    const uint32_t model = LookHero(thread, slot, g.md.coopLook, &ready);
    return ready ? model : 0;
}
LookSide BotLookSide() { return g.payneKiller ? LookSide::HumansSide : LookSide::Own; }
uint32_t HumanModel(void* thread) {
    const uint32_t human = BridgeSlotHandle(0);
    return human ? (uint32_t)Call(thread, kGetPedModel, human).Int() : 0;
}
bool PutIn(void* thread, Member& member, uint32_t slot, const Character* who, int number, uint32_t player, unsigned long now) {
    const char* name = who->name;
    uint32_t model = (uint32_t)Call(thread, kGetPedModel, player).Int();
    float heading = Call(thread, kGetPedHeading, player).Float();
    float side = (number % 2 ? 1.5f : -1.5f) * (float)(number / 2 + 1);
    CommandResult spot = Call(thread, kGetOffsetFromPed, player, side, -2.0f, 0.0f);
    // Its own look where everybody chooses one (in team modes the game dresses the bots as their gang). A body the
    // game has not loaded yet is not made: the bot then starts in the human's and gets its own with its next life.
    const uint32_t look = g.deathmatch && !LabOption("nolooks") ? LookForBot(thread, slot, number, BotLookSide(), model) : g.md.coop ? CoopJoinLook(thread, slot) : 0;
    const bool looked = look && BridgeJoin(thread, slot, look, spot.Float(0), spot.Float(1), spot.Float(2), heading, name);
    if (look && !looked) Log("squad: %s's own body is not loaded yet; it starts in the usual one", name);
    if (!looked && !BridgeJoin(thread, slot, model, spot.Float(0), spot.Float(1), spot.Float(2), heading, name)) return false;
    member = Member{};
    member.slot = slot;
    member.name = name;
    member.who = who;
    member.traits = TraitsFor(who);
    member.skill = SkillWanted(slot);
    member.since = now;
    member.target = kSlots;
    member.lives = 1;
    Log("squad: %s is bot %d of %d, in player slot %u: %s, level %d, %s%s%s", name, number + 1, g.wanted, (unsigned)slot, member.skill->title,
        LevelOf(member.skill, name), member.traits->title, who->crew[0] ? ", crew " : "", who->crew);
    if (look && !looked) LookGo(slot);
    return true;
}

// One more bot: into the lowest slot nobody holds.
void BringOneIn(void* thread, uint32_t player, unsigned long now) {
    uint32_t slot = 0;
    for (uint32_t tried = 1; tried < kSlots && !slot; ++tried) {
        if (!IsOurs(tried) && !Call(thread, kSevPlayerIsValidSlot, tried).Bool()) slot = tried;
    }
    g.lastJoin = now;
    if (!slot) {
        Log("squad: no free player slot for bot %d of %d", g.count + 1, g.wanted);
        g.wanted = g.count;
        return;
    }
    g.dice ^= (uint32_t)now * 2654435761u;  // (the dice fall differently in every match)
    DrawRoster(g.wanted, g_rosterSeed ^= (uint32_t)now);
    const Character* who = &kCharacters[g_roster[g.count % kMaxBots]];
    if (!PutIn(thread, g.members[g.count], slot, who, g.count, player, now)) {
        if (++g.failed >= 3) {
            Log("squad: bringing a bot in failed three times; staying at %d bot(s)", g.count);
            g.wanted = g.count;
        }
        return;
    }
    ++g.count;
    BridgeKeepNote(now);
}

// The skill a bot plays with: a lab option of this run, else the settings file. "mixed": one after the other.
// How each skill fires (same order as kSkills): shots in a burst, seconds between shots and between bursts, and of
// 100 bursts how many go exactly where the bot aims (the rest have the game's own spread for its AI template).
struct Fire {
    int shotsFrom, shotsTo;
    float shotFrom, shotTo, burstFrom, burstTo;
    uint32_t sure;
};
// Every bot but the weakest empties its magazine at an opponent it has in sight (as players of this game do); the
// weakest fire short bursts. (A burst of 30 is a magazine: the game reloads in between by itself.)
const Fire kFire[] = {
    {3, 5, 0.18f, 0.28f, 0.60f, 1.00f, 0},
    {6, 10, 0.13f, 0.19f, 0.35f, 0.60f, 4},
    {10, 18, 0.11f, 0.15f, 0.25f, 0.40f, 10},
    {15, 25, 0.09f, 0.12f, 0.15f, 0.30f, 18},
    {20, 30, 0.08f, 0.10f, 0.10f, 0.20f, 28},
    {25, 30, 0.07f, 0.09f, 0.08f, 0.15f, 38},
};
static_assert(sizeof kFire / sizeof kFire[0] == kSkillCount, "one way of firing per skill");

// Cover by own judgement (Hides): how long a hurt bot of each skill waits out of its opponent's sight at most; 0 = it
// does not hide. Within that it waits for its health to come back (a player's starts after 4.5 to 9 s, toolkit.inc).
const unsigned long kHideMs[] = {0, 0, 3000, 7000, 9000, 11000};  // per skill: how long it waits out of sight at most
static_assert(sizeof kHideMs / sizeof kHideMs[0] == kSkillCount, "one waiting time per skill");

// Lab word "firetrial": the match goes through three ways of firing, a minute each, to measure them against each
// other (0 the game's own pattern, 1 the skill's pattern, 2 the skill's pattern with every burst sure).
int FireTrial(unsigned long now) { return LabOption("firetrial") ? (int)(now / 60000 % 3) : -1; }

void SetFire(void* thread, const Member& member, uint32_t handle, unsigned long now) {
    const Fire& fire = kFire[member.skill - kSkills];
    const int trial = FireTrial(now);
    const bool own = trial >= 0 ? trial > 0 : !LabOption("nocustomfire");
    Call(thread, kOverridePedFiringPatternCustom, handle, own ? 1 : 0);
    if (!own) return;
    Call(thread, kSetPedCustomFiringPatternShotsPerBurst, handle, fire.shotsFrom, fire.shotsTo);
    Call(thread, kSetPedCustomFiringPatternTimeBetweenShots, handle, fire.shotFrom, fire.shotTo);
    Call(thread, kSetPedCustomFiringPatternTimeBetweenBursts, handle, fire.burstFrom, fire.burstTo);
}

// Before each burst: is this one sure? (Its skill, the attachments the game has put on its weapon, the match's aiming
// option and others' Bursts: ToolkitSure.)
void SetSure(void* thread, const Member& member, uint32_t handle, uint32_t target, unsigned long now) {
    const int trial = FireTrial(now);
    const bool sure = trial >= 0 ? trial == 2 : LabOption("perfect") || (!LabOption("noperfect") && Dice(100) < ToolkitSure(member, target, now));
    Call(thread, kSetPedPerfectAccuracyOverride, handle, sure ? 1 : 0);
}

// How fast its body pulls the trigger, of 100 (game); lab words rate150 ... rate400 set it for every bot, to measure.
int ShootRateOf(const Member& member) {
    int rate = member.skill->shootRate;
    static const int kRates[] = {150, 200, 300, 400};
    for (const int tried : kRates) {
        char word[16];
        snprintf(word, sizeof word, "rate%d", tried);
        if (LabOption(word)) rate = tried;
    }
    return rate;
}

const Skill* SkillWanted(uint32_t slot) {
    if (LabOption("mixed")) return &kSkills[(slot + kSkillCount - 1) % kSkillCount];  // (the first bot is the weakest)
    for (const Skill& skill : kSkills) {
        if (LabOption(skill.name)) return &skill;
    }
    for (const auto& old : kOldSkillWords) {
        if (LabOption(old.word)) return &kSkills[old.skill];
    }
    const SkillChoice choice = SettingsNow().skill;
    if (MatchMeOn()) return MatchMeSkill(slot);  // (follows the human's results: brain.inc)
    return choice == SkillChoice::Mixed ? &kSkills[(slot + kSkillCount - 1) % kSkillCount] : &kSkills[(size_t)choice];
}

// The level a bot shows: inside the range of its skill, always the same one for the same bot.
int LevelOf(const Skill* skill, const char* name) {
    uint32_t mix = 2166136261u;
    for (const char* p = name; *p; ++p) mix = (mix ^ (uint8_t)*p) * 16777619u;
    return skill->levelFrom + (int)(mix % (uint32_t)(skill->levelTo - skill->levelFrom + 1));
}

// The game's "set this fighter's AI template" command takes the template's name as a script text. Its handler turns
// that into a plain text and calls the function that does the work; that function is called here with a plain text.
// Both are checked against the code this was written for before use.
#if defined(_WIN32) && !defined(_WIN64)
using TemplateFn = void(__cdecl*)(uint32_t ped, const char* name);
#else
using TemplateFn = void (*)(uint32_t, const char*);
#endif
TemplateFn g_setTemplate = nullptr;
bool g_templateLooked = false;

bool CodeIs(const uint8_t* code, const char* pattern, size_t length) {
    return IsGameMemory(code, length) && FindPattern(code, code + length, pattern).first == code;
}

void SetAiTemplate(uint32_t handle, const char* name) {
    if (!g_templateLooked) {
        g_templateLooked = true;
        auto handler = (const uint8_t*)NativeHandler(kSetPedAiTemplate);
        if (handler && CodeIs(handler, "8B 54 24 04 8B 42 0C 8B 12 56 8B 30 8D 48 04 52 E8 ? ? ? ? 50 56 E8", 24)) {
            int32_t rel = 0;
            memcpy(&rel, handler + 24, sizeof rel);
            const uint8_t* function = handler + 28 + rel;
            if (CodeIs(function, "8B 44 24 04 57 50 E8", 7)) g_setTemplate = (TemplateFn)function;
        }
        if (!g_setTemplate) Log("squad: the game's AI template command does not look as expected; bots keep the game's default aim");
    }
    if (g_setTemplate) g_setTemplate(handle, name);
}

uint32_t Dice(uint32_t sides) {
    g.dice = g.dice * 1664525u + 1013904223u;
    return sides ? (g.dice >> 8) % sides : 0;
}

// The weapon a bot likes to carry: each bot its own, by its place in the squad. Lab option "startweapon": all carry
// the weapon the mode scripts hand out.
// (Sniper rifles and machine guns go with the rifles.)
int KitOf(const Weapon& weapon) {
    return !strncmp(weapon.name, "SMG", 3) ? kSmg : !strncmp(weapon.name, "SHOTGUN", 7) ? kShotgun : !strncmp(weapon.name, "PISTOL", 6) ? kPistol : kRifle;
}

// Whether a bot may carry this weapon: a player of its level has it (lab word "anyrank": every bot has all), and
// the game has not failed to load it again and again in this match.
const int kNotLoadedGivesUp = 3;
static_assert(kWeaponCount <= (int)(sizeof(KitMatch::notLoaded) / sizeof(int)), "a not-loaded count per weapon");
bool WeaponAllowed(const Member& member, int index) {
    return g.tk.notLoaded[index] < kNotLoadedGivesUp && (LabOption("anyrank") || LevelOf(member.skill, member.name) >= kWeapons[index].rank);
}

// How many other bots of the match carry weapon `index` now (for the strong ones' variety).
const int kMetaPicks = 4, kSameWeaponMost = 2, kOtherKindPct = 15;
int WeaponTakenBy(const Member& member, int index) {
    int taken = 0;
    for (int i = 0; i < g.count; ++i) taken += &g.members[i] != &member && g.members[i].weapon == &kWeapons[index];
    return taken;
}

// A bot of the lowest two skills has a low level and carries what a new player has: a pistol or a small gun. The
// others carry the kind their persona likes, or the kind they have changed to (KitAfterDeath); a marksman its best
// sniper rifle. Only what its level has.
const Weapon* WeaponWanted(const Member& member) {
    const int others = kWeaponCount - 1, place = (int)(&member - g.members);
    if (LabOption("startweapon")) return &kWeapons[0];
    // (Lab word onegun: every bot carries the AK-47, so the four styles of style.inc are seen with one gun.)
    if (LabOption("onegun")) return &kWeapons[2];
    int kit = member.kit != kAnyKit ? member.kit : member.traits->kit;
    if (member.skill - kSkills < 2 && member.kit == kAnyKit && kit != kPistol) kit = place % 2 ? kPistol : kSmg;
    const bool any = kit == kAnyKit || LabOption("anykit");
    if (!any && kit == kRifle && PersonaOf(member) == Persona::Marksman && member.traits != &kTraits[0]) {
        const Weapon* best = nullptr;
        for (int i = 1; i < kWeaponCount; ++i) {
            if (!strncmp(kWeapons[i].name, "SNIPER", 6) && WeaponAllowed(member, i) && (!best || kWeapons[i].rank > best->rank)) best = &kWeapons[i];
        }
        if (best) return best;
    }
    // The strongest two skills mostly take what good players take: one of the best few of its kind that its level has,
    // the better the likelier, and now and then the best of another kind; never more than kSameWeaponMost bots of the
    // match on one weapon (owner 2026-12-09: "Even New York Minute bots should have more varied loadouts. They can get
    // metaish, but still varied"; before, three in four took the single best of their kind). The weakest two now and
    // then take whatever they fancy, good or not.
    const int skill = member.skill - kSkills;
    if (skill >= 4 && Dice(100) < 80) {
        const bool otherKind = Dice(100) < kOtherKindPct;
        int picks[kWeaponCount], count = 0;
        // (Its own kind, or another; any kind when that found nothing free.)
        for (int round = 0; round < 2 && !count; ++round) {
            for (int i = 1; i < kWeaponCount; ++i) {
                const bool kindFits = any || round == 1 || (KitOf(kWeapons[i]) == kit) != otherKind;
                if (WeaponAllowed(member, i) && kindFits && WeaponTakenBy(member, i) < kSameWeaponMost) picks[count++] = i;
            }
        }
        const int top = std::min(count, kMetaPicks);
        std::partial_sort(picks, picks + top, picks + count, [](int a, int b) { return kMeta[a] > kMeta[b]; });
        count = top;
        int total = 0;
        for (int i = 0; i < count; ++i) total += kMeta[picks[i]] * kMeta[picks[i]];
        int roll = total ? (int)Dice((uint32_t)total) : 0;
        for (int i = 0; i < count; ++i) {
            roll -= kMeta[picks[i]] * kMeta[picks[i]];
            if (roll < 0) return &kWeapons[picks[i]];
        }
    }
    if (skill <= 1 && Dice(100) < 30) {
        const int start = (int)Dice((uint32_t)others);
        for (int i = 0; i < others; ++i) {
            const int index = 1 + (start + i) % others;
            if (WeaponAllowed(member, index)) return &kWeapons[index];
        }
    }
    for (int i = 0; i < others; ++i) {
        const int index = 1 + (place + i) % others;
        if (WeaponAllowed(member, index) && (any || KitOf(kWeapons[index]) == kit)) return &kWeapons[index];
    }
    return &kWeapons[0];
}

// A player keeps a loadout for many lives and changes it now and then (blind review 2, r393c: a bot's gun changed
// with nearly every life). Kept unless the dice say this life is a change, or its kind changed (KitAfterDeath), or
// its level no longer has it. Lab word newloadout: a new choice every life, as before.
const uint32_t kLoadoutChangePct = 15;
bool KeepsLoadout(const Member& member) {
    const Weapon* had = member.wanted;
    if (!had || LabOption("newloadout")) return false;
    if (!WeaponAllowed(member, (int)(had - kWeapons)) || (member.kit != kAnyKit && KitOf(*had) != member.kit)) return false;
    return Dice(100) >= kLoadoutChangePct;
}

void AddPlace(const Spot& spot) {
    for (int i = 0; i < g.placeCount; ++i) {
        if (Between(g.places[i], spot) < kSamePlace) return;
    }
    if (g.placeCount < kMaxPlaces) g.places[g.placeCount++] = spot;
}

const char* DoingText(const Member& member) {
    if (member.hurt) return "going down";
    switch (member.doing) {
        case Doing::Exploring: return "exploring";
        case Doing::ClosingIn: return "closing in";
        case Doing::Walking: return "walking up";
        case Doing::Trail: return "following a learned route";
        case Doing::Straight: return "walking straight at them";
        case Doing::Shooting: return "shooting";
        case Doing::Melee: return "striking";
        case Doing::Goal: return member.modeGoal == kGoalBackOff ? "backing off" : "after a goal of its mode";
        case Doing::Running: return "running from a stunner";
        default: return "idle";
    }
}

// The game only keeps the map's collision loaded around the human player, and a fighter standing where it is not
// loaded is frozen: it cannot move, and does not even fall when it is shot dead. This flag, which the co-op scripts
// set on each of their fighters, makes the game keep collision loaded around the body as well.
void NewBody(void* thread, Member& member, uint32_t handle, unsigned long now) {
    const bool waiting = Call(thread, kIsPedWaitingForWorldCollision, handle).Bool();
    Call(thread, kSetLoadCollisionForPedFlag, handle, 1);
    // Bots die when they are shot down; the game's last man standing (lying wounded, getting up again) is for players.
    Call(thread, kSetPedDiesWhenInjured, handle, 1);
    if (waiting) Log("squad: %s's new body was frozen, waiting for the map's collision around it", member.name);
    member.step = Step::Fighting;
    member.since = member.bodySince = now;
    BanterSpawned(member.slot, now);
    BrainNewBody(member);
    member.armed = member.hurt = false;
    member.doing = Doing::Nothing;
    member.target = kSlots;
    member.exploringSince = member.progressAt = member.lastOrder = member.pushUntil = member.lyingSince = 0;
    member.nowhereSince = member.hideUntil = member.hideNotBefore = member.hidAt = member.carryUntil = 0;
    member.ducked = false;
    member.routeCount = member.orderedCount = 0;
    member.gaveUpPoint = -1;
    member.trialAt = 0;
    member.exploreOnTrail = false;
    WalkMapLost((int)member.slot);
    if (!KeepsLoadout(member)) member.wanted = WeaponWanted(member);
    member.handLookAt = 0;
    Call(thread, kRequestWeapon, member.wanted->hash);  // so that the game has it loaded when the body is armed
    Call(thread, kRequestWeapon, kGrenade);
    // (Some lives start with a grenade, more of them for a better bot: Skill.)
    member.grenades = Dice(100) < (member.traits->carries ? member.traits->carries : member.skill->throwCarries) ? 1 : 0;
    member.grenadeLandsAt = member.grenadeReleaseAt = 0;  // (a grenade already in the air lands all the same: flight.inc)
    member.vaultAt = 0;
    member.health = 0;
    member.hurtAt = now;
    member.backOffUntil = member.backOffNotBefore = 0;
    member.burstAt = member.moveThoughtAt = member.moveUntil = 0;
    member.pills = g.regenerates ? 0 : kPillsAtStart;
    member.following = false;
    member.anchorUntil = member.pushAfter = member.coverUntil = member.coverNotBefore = 0;
    ToolkitNewBody(thread, member, now);
    DamageNewBody(thread, member, handle);
    // (Half the bots think on one tick, half on the next: all fifteen thinking in the same frame was a stutter. The
    // first thought comes as soon as the body may be armed.)
    member.lastThink = now - (member.slot & 1 ? kThinkEveryMs / 2 : 0);
    member.thinkAt = now + kArmSoonestMs;
    member.mi = Mind{};
    {  // (its style stays told once a match)
        const bool told = member.st.told;
        member.st = StyleState{};
        member.st.told = told;
        member.ar = ArchState{};
    }
}

// The body's relationship group: its team's, or its own where everybody fights everybody (a free-for-all, and
// team 0 of Payne Killer while a special's place is free; its own group is then also set against both teams').
void TakeSide(void* thread, Member& member, uint32_t handle, int team) {
    const bool alone = team < 0 || (g.openSeason && team == 0);
    const int group = alone ? kFirstPlayerGroup + (int)member.slot : kFirstTeamGroup + team;
    if (group == member.group) return;
    member.group = group;
    Call(thread, kSetPedRelationshipGroup, handle, group);
    if (!alone || team < 0) return;
    for (int other = kFirstTeamGroup; other < kFirstTeamGroup + 2; ++other) {
        Call(thread, kSetRelationshipBetweenRelGroups, kHate, group, other);
        Call(thread, kSetRelationshipBetweenRelGroups, kHate, other, group);
    }
}

// Payne Killer: the mode script's table of specials, or null. Looked for once per match.
// Whether the words at a global look like the table of specials; gives the two looks (avatar slot hashes).
bool LooksLikeSpecials(const uint8_t* at, uint32_t looks[kSpecialCount]) {
    uint32_t count = 0;
    if (!at || !IsReadableMemory(at, 4 + kSpecialCount * kSpecialWords * 4) || !ReadMemory(at, &count) || count != kSpecialCount) return false;
    for (int i = 0; i < kSpecialCount; ++i) {
        const uint8_t* entry = at + 4 + i * kSpecialWords * 4;
        int32_t player = 0;
        uint32_t state = 0, step = 0;
        ReadMemory(entry + kSpecialPlayer * 4, &player);
        ReadMemory(entry + kSpecialState * 4, &state);
        ReadMemory(entry + kSpecialLook * 4, &looks[i]);
        ReadMemory(entry + kSpecialStep * 4, &step);
        if (player < -1 || player >= (int)kSlots || state >= kSpecialStates || step >= kSpecialSteps || looks[i] <= 0xFFFF) return false;
    }
    return looks[0] != looks[1];
}

const int kSpecialsTries = 30;
const uint8_t* Specials() {
    if (g.specialsLooked) return g.specials;
    // (Asked every work round: looked for at most every 2 s, for a minute, until the mode script has filled it. The one
    // look at the match start came before that, and no hero look was ever asked for: owner 2026-12-05, lab r324.)
    const auto tick = std::chrono::steady_clock::now();
    if (g.specialsTries > 0 && tick - g.specialsTriedAt < std::chrono::seconds(2)) return nullptr;
    g.specialsTriedAt = tick;
    const bool last = ++g.specialsTries >= kSpecialsTries;
    uint32_t looks[kSpecialCount] = {};
    int number = kSpecialsGlobal;
    const uint8_t* at = BridgeGlobal(number);
    for (int tried = kGlobalsFrom; !LooksLikeSpecials(at, looks) && tried < kGlobalsTo; ++tried) {
        number = tried;
        at = BridgeGlobal(number);
        if (!at) break;
    }
    if (!LooksLikeSpecials(at, looks)) {
        if (last) {
            g.specialsLooked = true;
            Log("squad: Payne Killer: the mode script's table of specials was not found in %d looks; a special bot keeps its own weapons and look",
                g.specialsTries);
        }
        return nullptr;
    }
    g.specialsLooked = true;
    g.specials = at;
    Log("squad: Payne Killer: the mode script's table of specials is its global %d (looks 0x%08X and 0x%08X; look %d)", number, (unsigned)looks[0],
        (unsigned)looks[1], g.specialsTries);
    return at;
}

// Payne Killer: whether any special's place is taken or changing hands (selected, active or leaving) by the mode
// script's table: from the first kill on, the match is the others against Max and Passos.
const unsigned long kNoSpecialMs = 10000;  // Payne Killer: this long with no Max and no Passos, everybody fights again
bool SpecialChosen() {
    const uint8_t* table = Specials();
    for (int i = 0; table && i < kSpecialCount; ++i) {
        uint32_t state = 0;
        if (ReadMemory(table + 4 + i * kSpecialWords * 4 + kSpecialState * 4, &state) && state != 0) return true;
    }
    return false;
}

// Payne Killer: each special's place is in use only with enough players in the match (Passos asks for 5). The mode
// script counts them when the match starts and when somebody joins or leaves, which is before the bots are in, so the
// same rule is kept here with the bots counted. Gives the number of places in use.
int KeepSpecialPlaces(int players) {
    uint32_t looks[kSpecialCount] = {};
    const uint8_t* table = g.specials ? g.specials : BridgeGlobal(kSpecialsGlobal);
    if (!LooksLikeSpecials(table, looks)) return kSpecialCount;
    int places = 0;
    for (int i = 0; i < kSpecialCount; ++i) {
        uint8_t* entry = const_cast<uint8_t*>(table) + 4 + i * kSpecialWords * 4;
        uint32_t inUse = 0, state = 0;
        int32_t needs = 0;
        if (!ReadMemory(entry + kSpecialInUse * 4, &inUse) || !ReadMemory(entry + kSpecialState * 4, &state) || !ReadMemory(entry + kSpecialNeeds * 4, &needs)) {
            return kSpecialCount;
        }
        const bool allowed = players >= needs;
        // a place somebody holds is left to the mode script, which frees it when that player dies
        if (allowed != (inUse != 0) && inUse <= 1 && (allowed || !state) && WriteMemory(entry + kSpecialInUse * 4, (uint32_t)allowed)) {
            Log("squad: Payne Killer: %s is %s (asks for %d players, %d are in the match)", i ? "Passos" : "Max", allowed ? "in the match now" : "out of the match",
                (int)needs, players);
            inUse = allowed;
        }
        if (inUse) ++places;
    }
    return places;
}

// Payne Killer: a bot that has become a special gets the weapons the mode script only hands to the player at this PC.
void ArmSpecial(void* thread, Member& member, uint32_t handle) {
    const uint8_t* table = Specials();
    if (!table) return;
    for (int i = 0; i < kSpecialCount; ++i) {
        const uint8_t* entry = table + 4 + i * kSpecialWords * 4;
        uint32_t player = 0, state = 0;
        if (!ReadMemory(entry + kSpecialPlayer * 4, &player) || !ReadMemory(entry + kSpecialState * 4, &state)) return;
        if (player != member.slot || state != kSpecialActive) continue;
        const bool max = i == 0;
        const uint32_t weapon = max ? kMaxWeapon : kPassosWeapon;
        if (!Call(thread, kHasWeaponLoaded, weapon).Bool()) {
            Call(thread, kRequestWeapon, weapon);
            return;  // next time
        }
        Call(thread, kRemoveAllPedWeapons, handle);
        if (max) Call(thread, kGiveWeaponToPedHand, handle, weapon, kMaxAmmo, 1);
        Call(thread, kGiveWeaponToPedHand, handle, weapon, max ? kMaxAmmo : kPassosAmmo, 0);
        member.special = true;
        Log("squad: %s is now %s (Payne Killer) and has the weapons for it", member.name, max ? "Max" : "Passos");
        return;
    }
}

// Run and Stun (a Deathmatch variant): the stunners are team 1, the runners team 0; a runner brought down by a
// stunner comes back as a stunner. The mode script hands the stunners' two weapons to the player at this PC only
// (the first stunner of a round gets 3 charges, the others 1), so a bot that is a stunner gets them here; a bot that
// is a runner again (a new round) gets its own weapon back. The first stunner's place is the first entry of the
// table that holds Payne Killer's specials.
const uint32_t kStunGun = 0x73C97D3E, kStunHolstered = 0xB5028882;
const int kStunHolster = 5, kFirstStunnerCharges = 3, kStunnerCharges = 1;
const Weapon kStunWeapon = {"STUN_GUN", kStunGun, 10, 4, 1.5f, 1, 0, 0, 1, 1};  // (from 7 m its shots did nothing)
void ArmForRunAndStun(void* thread, Member& member, uint32_t handle, bool stunner) {
    if (!stunner) {
        Call(thread, kRemoveAllPedWeapons, handle);
        member.special = false;
        member.armed = false;  // (its own weapon at the next step)
        member.adopted = true;  // (the body is not a new one at a spawn point)
        Log("squad: %s is a runner again (Run and Stun)", member.name);
        return;
    }
    const uint32_t both[] = {kStunGun, kStunHolstered};
    for (uint32_t weapon : both) {
        if (Call(thread, kHasWeaponLoaded, weapon).Bool()) continue;
        Call(thread, kRequestWeapon, weapon);
        return;  // next time
    }
    const uint8_t* table = BridgeGlobal(kSpecialsGlobal);
    uint32_t first = kSlots;
    const bool known = table && ReadMemory(table + 4 + kSpecialPlayer * 4, &first);
    const int charges = known && first == member.slot ? kFirstStunnerCharges : kStunnerCharges;
    Call(thread, kRemoveAllPedWeapons, handle);
    Call(thread, kGiveWeaponToPedHand, handle, kStunGun, charges, 0);
    Call(thread, kGiveWeaponToPedHolster, handle, kStunHolstered, charges, kStunHolster);
    member.weapon = &kStunWeapon;
    Call(thread, kSetPedCombatRangeMax, handle, member.weapon->range);
    member.special = true;
    const int held = Call(thread, kGetWeaponFromHand, handle, 0, 0).Int();
    Log("squad: %s is a stunner now (Run and Stun) and has the stun weapons, %d charge(s) (in its hand: 0x%X)", member.name, charges,
        held ? (unsigned)Call(thread, kGetWeaponType, held).Int() : 0u);
}

// How fast a bot's bullets fly. The game's fire sends the bullet of a body that is not a player's along at its gun's
// own bullet speed times a factor the body carries (BridgeBulletSpeedFactor: 1 for the human's body and the bots'
// alike), and that speed is slow. The lab's bullet clock (2026-12-04, a lab game at twice the game's pace) timed the
// bots' bullets at 20 to 26 m/s, the game's own fire and the plugin's alike, while a bullet of the human's body arrived
// within the frame: so the owner saw the bots' bullets "move very slowly, very easy to dodge", and the bots were easy to
// beat. A bot's new body fires at kBotBulletFactor times its gun's speed: some kilometres a second, a fight's
// distances within a frame, so that its bullets arrive at once as a player's do, by the game's fire and the plugin's
// (lab word ownbulletspeed: the game's own, as before). The match's log says the factors once. (The human's body is
// read by the event id the mode script gives it, BridgeSlotHandle(0): the handle GET_PLAYER_PED gives is of a kind the
// plugin does not look up.)
const uint32_t kSetBulletVelocityModifier = 0x4A55C2DF;  // SET_BULLET_VELOCITY_MODIFIER (body, factor)
const float kBotBulletFactor = 200.0f;
bool BotBulletsRaised() { return !LabOption("ownbulletspeed"); }
void MatchBulletSpeed(void* thread, uint32_t handle) {
    const float own = BridgeBulletSpeedFactor(handle);
    if (g.humanBulletFactor < 0.0f) g.humanBulletFactor = BridgeBulletSpeedFactor(BridgeSlotHandle(0));
    if (g.botBulletFactor < 0.0f) g.botBulletFactor = own;
    const bool raise = BotBulletsRaised();
    if (raise) Call(thread, kSetBulletVelocityModifier, handle, kBotBulletFactor);
    if (own < 0.0f || g.humanBulletFactor < 0.0f) {
        if (!g.bulletSpeedUnread) {
            Log("squad: bullet speed: %s could not be read (handle 0x%X)", own < 0.0f ? "a bot's new body" : "the human's body", (unsigned)(own < 0.0f ? handle : BridgeSlotHandle(0)));
        }
        g.bulletSpeedUnread = true;
        return;
    }
    if (g.bulletSpeedSaid) return;
    g.bulletSpeedSaid = true;
    Log("squad: bullet speed: the human's body fires at %.2f times a gun's bullet speed, a bot's new body at %.2f; %s %.0f", g.humanBulletFactor, own,
        raise ? "the bots' bodies at" : "left so (lab word ownbulletspeed), at", BridgeBulletSpeedFactor(handle));
}

// A new body's settings, once it has had a moment in the world: its side, how the game's fight AI handles it (as
// the game's own bot script sets its bot), and its weapon.
bool NoNavMesh();
void NativeCoverSetUp(void* thread, const Member& member, uint32_t handle);

bool CalmOn();  // (style.inc)
void Arm(void* thread, Member& member, uint32_t handle, const Spot& here) {
    SlotInfo mine;
    const int team = BridgeSlot(member.slot, &mine) ? mine.team : -1;
    member.group = -1;
    member.special = false;
    TakeSide(thread, member, handle, team);
    Call(thread, kSetPedCombatMovement, handle, kAdvance);
    Call(thread, kSetPedCombatAttributes, handle, kCombatAttributeOfBots, 1);
    Call(thread, kSetPedPathCanDropFromHeight, handle, 1);
    Call(thread, kSetPedPathCanUseClimbovers, handle, 1);
    Call(thread, kSetPedCombatRange, handle, kNearRange);
    Call(thread, kSetPedCombatRangeMin, handle, kCombatRangeMin);
    NativeCoverSetUp(thread, member, handle);
    const Weapon* wanted = member.wanted ? member.wanted : WeaponWanted(member);  // (a body taken over has none chosen)
    const bool loaded = Call(thread, kHasWeaponLoaded, wanted->hash).Bool();
    member.weapon = loaded ? wanted : &kWeapons[0];
    if (!loaded && wanted != &kWeapons[0]) {
        int& misses = g.tk.notLoaded[wanted - kWeapons];
        ++misses;
        if (misses == kNotLoadedGivesUp)
            Log("squad: the game has not loaded %s for a bot %d times; bots leave it alone in this match", wanted->name, kNotLoadedGivesUp);
    }
    Call(thread, kSetPedCombatRangeMax, handle, member.weapon->range);
    Call(thread, kSetPedSeeingRange, handle, kSeeingRange);
    uint32_t inHand = 0;
    if (g.learn) {
        // A learning run can begin in a running match (the library is loaded again with other lab options): a body
        // that still carries a weapon would go on fighting by itself, the game's fight AI needs no orders for that.
        Call(thread, kRemoveAllPedWeapons, handle);
    }
    member.skill = SkillWanted(member.slot);
    // (Its loadout as a player of its level has it: attachments, a second gun, armour, items.)
    if (!g.learn) inHand = ToolkitGive(thread, member, handle);
    SetAiTemplate(handle, member.skill->aiTemplate);
    if (!LabOption("noshootrate")) Call(thread, kSetPedShootRate, handle, ShootRateOf(member));
    SetFire(thread, member, handle, g.lastWork);
    if (member.skill->steady && !LabOption("nosteady")) {
        Call(thread, kSetPedEnableDistanceInaccuracy, handle, 0, 0.0f);
        Call(thread, kSetPedEnableSpawnInaccuracy, handle, 0);
    }
    LooksOnNewBody(thread, member.slot, handle);
    MatchBulletSpeed(thread, handle);
    // The game's own reactions to what the body sees and hears are switched off; it only does as ordered. Without
    // this, unarmed bots of a learning run go for each other and the human with their fists and stand about, and
    // on a level without a nav mesh an armed bot that notices an opponent drops its walk order and stands: the
    // game's own fighting cannot move there.
    if (g.learn || CalmOn() || (NoNavMesh() && !LabOption("lively"))) Call(thread, kSetBlockingOfNonTemporaryEvents, handle, 1);
    member.armed = true;
    if (!member.adopted) {
        AddPlace(here);  // a new body stands at a spawn point
        member.spawnSpot = here;
        member.spawnKnown = true;
        if (member.slot < kSlots) g.appeared[member.slot] = here, g.appearedKnown[member.slot] = true;
    }
    member.adopted = false;
    member.stalls = 0;
    if (member.lives == 1) {
        Log("squad: %s plays as %s (level %d)%s, with %s%s (in its hand: 0x%08X)", member.name, member.skill->title, LevelOf(member.skill, member.name),
            team < 0 ? "" : team ? ", on team 1" : ", on team 0", member.weapon->name, loaded ? "" : " because the game has not loaded the weapon it likes", (unsigned)inHand);
    }
}

// Whom to go for, the way the game's bot script chooses: the nearest opponent in sight within 50 m; else one within
// 10 m, seen or not; else the one it is already after; else, after exploring for a while, the nearest anywhere.
// kSlots when there is nobody. Fills in the distance and line of fire to the one chosen.
int GlobalInt(int number, int otherwise = -1);

// Gang Wars, the round with a hidden target (mission kind 0): the attackers' kills count, and after enough of them
// the game shows the attackers who the target is; killing that player wins the round. The slot of the target that
// has been shown to this team, kSlots when there is none to go for. (The "shown" flag is the first element of a
// script array: one word past the array's count.)
const int kMissionTarget = 0, kTargetGlobal = 5810, kTargetShownGlobal = 5814;
const float kTargetYieldsWithin = 8.0f;  // an opponent in sight this near is fought first
const float kKeepTargetTimes = 1.4f, kKeepTargetPlus = 2.0f;  // the present opponent is kept while it is not this much farther than the best other
uint32_t ShownTarget(int team) {
    if (g.deathmatch || team < 0 || GlobalInt(kMissionGlobal + kMissionKind / 4, -1) != kMissionTarget) return kSlots;
    if (team != GlobalInt(kAttackTeamGlobal, -1) || GlobalInt(kDefendTeamGlobal, -1) != 1 - team) return kSlots;
    if (GlobalInt(kTargetShownGlobal + 1, 0) != 1) return kSlots;
    const int target = GlobalInt(kTargetGlobal, -1);
    SlotInfo info;
    if (target < 0 || target >= (int)kSlots || !BridgeSlot((uint32_t)target, &info) || info.team != 1 - team) return kSlots;
    return (uint32_t)target;
}

// Grenades. The mode script hands a player one fragmentation grenade a life, and a bot has one a life too. A body
// that is not a player's has no throw of its own to order (the game's fighters only throw inside their own combat
// task, which cannot walk a map without a nav mesh, and the game's throw command did nothing for a bot in the lab).
// So the throw is made the way the mode script itself makes grenades appear: the game's command puts a live grenade,
// owned by the thrower, into the world. It is put in the air over the place aimed at, with as much fuse left as a
// real throw leaves, and only when the game's own check says that a throw from the bot's hand can get there.
// Thrown at an opponent the bot has seen a moment ago and cannot shoot now (behind cover, round a corner), or at one
// who stands in a group; never near a team mate, never from close by, and a team throws one at a time.
const float kThrowFrom = 12.0f, kThrowTo = 26.0f, kThrowHeight = 4.0f;  // how far off, and how much higher or lower, the opponent may be
const float kThrowFriendsClear = 10.0f, kThrowGroup = 5.0f;            // no team mate this near the place (the blast kills at 6 m); opponents this near each other are a group
const float kThrowOver = 0.3f;                                         // the grenade appears this high over a body's middle there
const float kThrowSpeed = 15.0f;                                       // metres a second through the air (the story's throwers use the same)
const float kThrowFuse = 3.4f, kThrowFuseLeast = 1.5f;                 // seconds from the throw until it goes off, and the least left once it has landed
const unsigned long kThrowHiddenMs = 2000, kThrowSeenWithinMs = 12000, kThrowTeamEveryMs = 15000, kThrowAfterBodyMs = 6000, kThrowStaysMs = 300;
const float kStrikeFaces = 45.0f;  // a strike only at one this near the way the body faces (Think)
const int kStrikesTurnedLogged = 12;
const float kThrowWalkPace = 5.0f, kThrowBlastClear = 7.0f;  // a body could make this many m/s toward its own grenade; the blast is clear past this
const unsigned long kThrowTurnMs = 600, kThrowTurnAgainMs = 4000;  // a body turned to throw is held this long; turned again for a throw after this
const uint32_t kValidThrow = 0x47E390;  // the game's "can this body throw to that place", checked by its bytes before use
const char kValidThrowBytes[] = "55 8B EC 83 E4 F0 8B 45 08 83 EC 3C 56 50 E8";

bool ThrowCanGetThere(uint32_t handle, const Spot& to) {
    typedef bool(__cdecl * ValidThrowFn)(uint32_t, const float*);
    const uint8_t* check = CheckedCode(kValidThrow, kValidThrowBytes);
    alignas(16) const float place[4] = {to.x, to.y, to.z, 0.0f};
    return check && ((ValidThrowFn)check)(handle, place);
}

// True when the bot has thrown its grenade at this opponent (nothing else is ordered in this thought).
// A grenade of another kind than the frag (toolkit.inc) is thrown the same way: a flash grenade is followed by a push
// (Think), and gas and fire are also for a player who camps in one place. Smoke is not thrown at anybody: a bot drops
// it when it backs off (ToolkitSmoke).
// Its first asks (also arch.inc's grenade fact): a grenade to throw at anybody, the body old enough, the range.
bool GrenadeReady(const Member& member, unsigned long now) {
    if (member.grenades <= 0 || member.special || g.runAndStun || !SettingsNow().grenades || LabOption("nogrenades")) return false;
    if (member.tk.grenade == kSmokeGrenade) return false;
    return now - member.bodySince >= kThrowAfterBodyMs && member.lastDistance >= kThrowFrom && member.lastDistance <= kThrowTo;
}

bool ThrowGrenade(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    if (!GrenadeReady(member, now)) return false;
    SlotInfo mine;
    const int team = BridgeSlot(member.slot, &mine) ? mine.team : -1;
    unsigned long& threwAt = g.threwAt[team == 0 || team == 1 ? team : 2];
    if (threwAt && now - threwAt < kThrowTeamEveryMs) return false;
    const Spot there = Where(thread, targetHandle);
    if (std::fabs(there.z - here.z) > kThrowHeight) return false;
    // Whom would it hit: opponents near the place make a group, a team mate near it forbids the throw.
    int group = 0;
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        SlotInfo info;
        if (slot == member.slot || slot == target || !BridgeSlot(slot, &info) || !info.active || !info.alive || info.joinState != 0) continue;
        const uint32_t other = BridgeSlotHandle(slot);
        if (!Living(thread, other)) continue;
        const float away = Between(Where(thread, other), there);
        const bool mate = team >= 0 && info.team == team && !(g.openSeason && team == 0);
        if (mate && away <= kThrowFriendsClear) return false;
        if (!mate && away <= kThrowGroup) ++group;
    }
    const bool hidden = !member.lastClear && member.lastClearWhom == target && now - member.lastClearAt >= kThrowHiddenMs &&
                        now - member.lastClearAt <= kThrowSeenWithinMs;
    const bool camper = (member.tk.grenade == kFireGrenade || member.tk.grenade == kGasGrenade) && ToolkitCamper(target, now) && member.lastDistance >= 10.0f &&
                        member.lastDistance <= 24.0f;
    if (!hidden && group == 0 && !camper) return false;
    if (!member.tk.grenade || !Call(thread, kHasWeaponLoaded, member.tk.grenade).Bool()) {
        if (!Call(thread, kHasWeaponLoaded, kGrenade).Bool()) return false;
        member.tk.grenade = kGrenade;  // (the kind it wanted is not loaded: a frag)
    }
    const float miss = member.skill->throwMiss * (float)Dice(101) / 100.0f, turn = (float)Dice(360) / 57.29578f;
    const Spot place = {there.x + miss * std::cos(turn), there.y + miss * std::sin(turn), there.z + kThrowOver};
    // The arm throws the way the body faces (FacesFor). A body turned elsewhere is turned to its opponent with the game's
    // aim and held while it turns, once a throw: it throws at a later thought if it still wants to (an opponent out of
    // sight round a corner is seldom straight ahead of a body on its way there).
    if (!FacesFor(thread, handle, here, place, g.mi.throwsNotFacing)) {
        if (member.tk.throwTurnAt && now - member.tk.throwTurnAt < kThrowTurnAgainMs) return false;
        member.tk.throwTurnAt = now;
        ++g.mi.throwTurns;
        AimAt(thread, member, handle, there, now);
        member.lastOrder = now;
        member.holdUntil = now + kThrowTurnMs, member.holdWhy = "kThrowTurnMs";
        return true;
    }
    if (!ThrowCanGetThere(handle, place)) {
        static unsigned long saidAt = 0;  // the log says so at most every few seconds
        if (now - saidAt >= kThrowTeamEveryMs) saidAt = now, Log("squad: %s has no way to throw at the player in slot %u (%.0f m away)", member.name, (unsigned)target, member.lastDistance);
        return false;
    }
    // The game's command makes the grenade where it lands, so it is made when the flight would be over: the
    // opponent has moved on by then, as with a real throw.
    const float flight = member.lastDistance / kThrowSpeed;
    // (The players' throw animation first, the grenade made where it lands as the arm comes down: toolkit.inc.)
    const float fuse = std::max(kThrowFuse - flight, kThrowFuseLeast);
    // (Until it has gone off the bot stays where it is and keeps the opponent's head down: walking on would take it into its own blast.)
    // (Review 22 and r527c: Rook threw at a player 26 m off, out of sight, and stood 5.3 s on the spot, gun quiet, for
    // a grenade that could never reach it. It stays only when the way it would go could take it into the blast before
    // it goes off: from farther than that it moves on once the throw is done. Lab word throwstay: it always stays.)
    const float blastFrom = Between(here, place) - (flight + fuse) * kThrowWalkPace;
    const bool clear = blastFrom > kThrowBlastClear && !LabOption("throwstay");
    const unsigned long stays = clear ? kThrowStaysMs : (unsigned long)((flight + fuse) * 1000.0f) + kThrowStaysMs;
    if (clear) ++g.throwsMovedOn;
    const unsigned long byAnim = ToolkitThrowAnim(thread, member, handle, targetHandle, now);
    member.grenadeLandsAt = now + byAnim + (unsigned long)(flight * 1000.0f);
    member.grenadePlace = place;
    member.grenadeFuse = fuse;
    member.grenadeReleaseAt = now + byAnim;  // (seen in flight from then: flight.inc)
    Log("squad: %s throws its %s at the player in slot %u (%.0f m away, %s; it lands %.1f m beside them)%s", member.name, GrenadeName(member.tk.grenade),
        (unsigned)target, member.lastDistance, camper && !hidden && !group ? "camping" : hidden ? (group ? "out of sight, in a group" : "out of sight") : "in a group",
        miss, byAnim ? (clear ? "; with the players' throw; it moves on after it" : "; with the players' throw") : (clear ? "; it moves on after it" : ""));
    --member.grenades;
    threwAt = now;
    LabShowcase(member, kShowGrenade, now);
    member.lastOrder = now;
    member.holdUntil = member.throwStayUntil = now + byAnim + stays, member.holdWhy = "a throw and its stay";
    if (!byAnim) Call(thread, kTaskShootAtPed, handle, targetHandle, (int)stays, kFiringPattern, 1, 0, 0);
    return true;
}

// The live grenade where a thrown one comes down, owned by the thrower, with `fuse` seconds left.
void GrenadeLands(void* thread, Member& member, uint32_t handle, uint32_t kind, const Spot& place, float fuse, unsigned long now) {
    Call(thread, kSpawnGrenade, handle, kind, place.x, place.y, place.z, fuse);
    // A strong bot goes in after its grenade; anybody after a flash grenade, while the opponent cannot see.
    if (kind == kFlashGrenade) member.pushAfter = now + 300;
    else if (Tricks(member)) member.pushAfter = now + (unsigned long)(fuse * 1000.0f);
}

// A clear line of sight between two bodies, asked of the game once per pair and tick (every bot looks at every
// opponent each thought, and two bots looking at each other ask the same thing). A blocked line is believed for
// kBlockedSightMs: the game's sight test is the costliest command the bots use, and most pairs are blocked; a body
// that steps into view is noticed that much later at most, well inside every bot's reaction time.
const unsigned long kBlockedSightMs = 400;
struct KnownSight {
    unsigned long at;
    uint32_t a, b;  // the bodies of the lower and the higher slot
    bool clear;
};
KnownSight g_knownSight[kSlots][kSlots];  // [lower slot][higher slot]
KnownSight& SightRecord(uint32_t slotA, uint32_t slotB) { return slotA < slotB ? g_knownSight[slotA][slotB] : g_knownSight[slotB][slotA]; }
bool ClearSight(void* thread, uint32_t slotA, uint32_t handleA, uint32_t slotB, uint32_t handleB) {
    PerfScope perfScope(PerfPart::Sight);
    ++g.mi.losAsked;
    const bool low = slotA < slotB;
    KnownSight& k = SightRecord(slotA, slotB);
    const uint32_t a = low ? handleA : handleB, b = low ? handleB : handleA;
    if (g_orderNow && k.a == a && k.b == b && (k.at == g_orderNow || (!k.clear && g_orderNow - k.at <= kBlockedSightMs))) {
        ++g.mi.losCached;
        return k.clear;
    }
    k = KnownSight{g_orderNow, a, b, Call(thread, kHasPedClearLosToPed, handleA, handleB).Bool()};
    return k.clear;
}
// What ClearSight found for these two bodies at most `freshMs` ago, without asking the game: 1 clear, 0 blocked, -1
// not known.
int KnownClearSight(uint32_t slotA, uint32_t handleA, uint32_t slotB, uint32_t handleB, unsigned long freshMs) {
    const bool low = slotA < slotB;
    const KnownSight& k = SightRecord(slotA, slotB);
    if (!k.at || k.a != (low ? handleA : handleB) || k.b != (low ? handleB : handleA) || g_orderNow - k.at > freshMs) return -1;
    return k.clear ? 1 : 0;
}

// Senses (bot rework M2). A bot knows of an opponent only what a player in its place would: one it has seen (once it
// has noticed them: a moment for one at the edge of its view or far off, at once for one that fires), heard (gunfire
// within hearing, with an error that grows with distance), spotted on the minimap (a player's open gunfire shows there
// as a red dot for a few seconds; it glances at the map now and then, the weak ones seldom), or been hit by (the hit's
// direction). What it knows fades after a while that depends on its skill. It goes to where it last knew an opponent to
// be, not to where they really are; lab word "oldsenses" brings back the earlier all-knowing choice.
enum KnowHow : uint8_t { kKnowNothing, kKnowSeen, kKnowHeard, kKnowRadar, kKnowHit };
const char* const kKnowWords[] = {"", "seen", "heard", "on the minimap", "hit by them"};
const unsigned long kKnowMs[] = {8000, 10000, 12000, 14000, 17000, 20000};        // remembers one out of sight (plan's skill table)
const float kNoticeSeconds[] = {1.2f, 0.9f, 0.7f, 0.55f, 0.45f, 0.35f};           // notices one in view at 20 m
const unsigned long kRadarEveryMs[] = {5000, 4000, 3000, 2200, 1600, 1200};       // a glance at the minimap
const float kViewHalf[] = {50.0f, 55.0f, 60.0f, 65.0f, 70.0f, 75.0f};             // its sharp view either side of ahead
static_assert(sizeof kKnowMs / sizeof kKnowMs[0] == kSkillCount && sizeof kNoticeSeconds / sizeof kNoticeSeconds[0] == kSkillCount &&
                  sizeof kRadarEveryMs / sizeof kRadarEveryMs[0] == kSkillCount && sizeof kViewHalf / sizeof kViewHalf[0] == kSkillCount,
              "senses per skill");
const float kRadarWithin = 60.0f;            // the minimap shows this far round (to be measured)
const unsigned long kRadarShowsMs = 2500;    // a shot shows the shooter on it this long
const float kHeardError = 0.08f;             // a heard place is off by this part of the distance
const float kFootstepsWithin = 6.0f;         // this near an opponent is noticed whichever way the bot looks
const float kSearchedWithin = 3.0f;          // at the place it last knew an opponent to be: nobody there, it is forgotten

bool HonestSenses() { return MindOn() && !Classic("oldsenses"); }

// Who has fired lately: the game asked at most every 100 ms for each fighter (MindFrame's own look at a fighting bot
// counts), and every bullet the plugin fires for a bot (FiredNow: the game's look does not see those), which is heard
// as firing for kShotHeardMs.
struct FireSeen {
    unsigned long askedAt = 0, firedAt = 0;
    bool firing = false;
};
FireSeen g_fire[kSlots];
const unsigned long kShotHeardMs = 300;
void FireLooked(uint32_t slot, bool firing, unsigned long now) {
    FireSeen& f = g_fire[slot];
    f.askedAt = now, f.firing = firing;
    if (firing) f.firedAt = now;
}
void FiredNow(uint32_t slot, unsigned long now) { g_fire[slot].firedAt = now; }
bool FiredWithin(uint32_t slot, unsigned long ms, unsigned long now) { return g_fire[slot].firedAt && now - g_fire[slot].firedAt <= ms; }
bool Firing(void* thread, uint32_t slot, uint32_t handle, unsigned long now) {
    const FireSeen& f = g_fire[slot];
    if (!f.askedAt || now - f.askedAt >= 100) FireLooked(slot, Call(thread, kIsPedShooting, handle).Bool(), now);
    return f.firing || FiredWithin(slot, kShotHeardMs, now);
}

// Whether the bot saw an opponent within the last `ms`. One seen this lately (kStillSeenMs) is still noticed, and stays
// in view as the bot turns to follow them: a pillar between them for a second does not start it again.
const unsigned long kStillSeenMs = 1500;
bool SawWithin(const Mind& mi, uint32_t slot, unsigned long ms, unsigned long now) { return mi.knowHow[slot] == kKnowSeen && now - mi.knowAt[slot] < ms; }

void Know(Member& member, uint32_t slot, const Spot& at, KnowHow how, unsigned long now) {
    Mind& mi = member.mi;
    // (A sighting is not overwritten by a rougher sense in the same moment.)
    if (how != kKnowSeen && SawWithin(mi, slot, 500, now)) return;
    mi.know[slot] = at, mi.knowAt[slot] = now, mi.knowHow[slot] = (uint8_t)how;
}
bool Knows(const Member& member, uint32_t slot, unsigned long now) {
    return slot < kSlots && member.mi.knowAt[slot] && now - member.mi.knowAt[slot] < kKnowMs[member.skill - kSkills];
}
void Forget(Member& member, uint32_t slot) {
    if (slot < kSlots) member.mi.knowAt[slot] = 0, member.mi.notice[slot] = 0;
}
const char* SenseOf(const Member& member, uint32_t slot, unsigned long now) {
    return Knows(member, slot, now) ? kKnowWords[member.mi.knowHow[slot]] : "told or sure where they are";
}

// Fills the bot's meter for an opponent in its view with a clear line: true once it has noticed them.
bool Noticed(Member& member, uint32_t slot, float distance, float off, bool firing, unsigned long now) {
    Mind& mi = member.mi;
    const unsigned long dt = std::min(now - mi.noticeAt[slot], 400UL);
    mi.noticeAt[slot] = now;
    if (SawWithin(mi, slot, kStillSeenMs, now)) return true;
    float seconds = kNoticeSeconds[member.skill - kSkills] * std::max(0.4f, std::min(2.0f, distance / 20.0f)) *
                    (1.0f + off / std::max(1.0f, kViewHalf[member.skill - kSkills]));
    if (firing) seconds *= 0.2f;
    if (now - member.hurtAt <= kHitAlertsMs) seconds *= 0.5f;
    mi.notice[slot] += (float)dt / 1000.0f / seconds;
    return mi.notice[slot] >= 1.0f;
}

bool AimsAtMe(const Member& member, uint32_t slot, unsigned long now);  // (mind.inc)

// Situation 5 of the rework: among opponents in sight the most urgent goes first, one that aims at the bot or hit it
// lately, near, and quick to finish (hurt), rather than simply the nearest; the one it fights stays unless another is
// clearly more urgent (kKeepUrgency).
const float kKeepUrgency = 1.3f;
float Well(int health);
float Urgency(const Member& member, uint32_t slot, float distance, int health, uint32_t hitBy, unsigned long now) {
    float score = 15.0f / (15.0f + distance);
    if (AimsAtMe(member, slot, now)) score *= 2.5f;
    if (slot == hitBy) score *= 1.6f;
    return score * (1.4f - 0.4f * Well(health));
}

uint32_t ChooseTarget(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    PerfScope perfScope(PerfPart::Choose);
    const bool honest = HonestSenses();
    const bool byUrgency = honest && !Classic("nearestfirst");  // (situation 5; 1.2.0 went for the nearest)
    const bool radarGlance = honest && now >= member.mi.radarAt;
    if (radarGlance) member.mi.radarAt = now + kRadarEveryMs[member.skill - kSkills] + Dice(800);
    const uint32_t hitBy = now < member.mi.whoHitUntil ? member.mi.whoHit : kSlots;
    float hitByAt = 0;
    bool hitByThere = false, hitByClear = false;
    uint32_t seen = kSlots, nearest = kSlots, seenNearest = kSlots;
    float seenAt = 0, nearestAt = 0, currentAt = 0, seenUrgency = 0, currentUrgency = 0, seenNearestAt = 0;
    bool nearestClear = false, currentThere = false, currentClear = false;
    const Temper temper = BanterTemper(member.slot, now);
    float grudgeAt = 0;
    bool grudgeThere = false, grudgeClear = false;
    SlotInfo mine;
    const int team = BridgeSlot(member.slot, &mine) ? mine.team : -1;
    const uint32_t marked = ShownTarget(team);
    float markedAt = 0;
    bool markedThere = false, markedClear = false;
    member.foesSeen = member.friendsNear = 0;
    // Somebody it would go for although it does not see them: the one it avenges (wherever they are), the one who
    // leads the score (a duelist), or the one a team mate is fighting.
    const bool avenging = member.avenge != kSlots && now < member.avengeUntil;
    const bool duel = !avenging && PersonaOf(member) == Persona::Duelist && member.traits == &kTraits[(int)Persona::Duelist];
    const bool huntMe = LabOption("huntme");  // (lab: every bot goes for the human only)
    const uint32_t called = huntMe ? 0 : avenging ? member.avenge : duel ? Leader(member.slot, team) : Called(member, team, here);
    float calledAt = 0;
    bool calledThere = false, calledClear = false;
    const float facing = Call(thread, kGetPedHeading, handle).Float();
    uint32_t heard = kSlots;
    float heardAt = 0;
    // Others' Bursts (toolkit.inc): with Paranoia its own team's bots look like opponents; with Intuition it knows
    // where the nearest opponent is; a bot playing Sneaky is not noticed from afar; nobody sees through smoke.
    const bool paranoid = ToolkitParanoid(member, now);
    member.hitterSkipped = hitBy == kSlots ? "nobody hit it" : "not in the bridge's list";
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        SlotInfo info;
        if (slot == member.slot || !BridgeSlot(slot, &info) || !info.active || !info.alive || info.joinState != 0) continue;
        if (slot == hitBy) member.hitterSkipped = "a team mate";
        if (huntMe && slot != 0) continue;
        // (Lab word showcase: the human is nobody's target, so the bots fight each other the way they would and the
        // pictures, taken from the human's fighter put beside a bot, show that, not a bot turned on the camera: r370c.)
        if (slot == 0 && HumanOutOfPlay()) continue;
        if (team >= 0 && info.team == team && !(g.openSeason && team == 0) && !(paranoid && slot != 0 && IsOurs(slot))) {  // a team mate
            const uint32_t mate = BridgeSlotHandle(slot);
            if (Living(thread, mate) && Between(Where(thread, mate), here) <= kFriendNear) ++member.friendsNear;
            continue;
        }
        // (One it left alone because it could not get to them is not left alone while they shoot it: r400c's hitlog,
        // 32 thoughts of bots hit a moment ago by someone they then did not take, most of them left alone that way.
        // Lab word hitleave: as before.)
        if (slot == hitBy) member.hitterSkipped = "left alone";
        if (now < member.leaveAloneUntil[slot] && slot != marked && (slot != hitBy || LabOption("hitleave"))) continue;
        const uint32_t other = BridgeSlotHandle(slot);
        const int otherHealth = Living(thread, other) ? Call(thread, kGetPedHealth, other).Int() : 0;
        if (slot == hitBy) member.hitterSkipped = "down";
        if (otherHealth <= 0) continue;
        const Spot theirs = Where(thread, other);
        const float distance = Between(theirs, here);
        if (slot == hitBy) member.hitterSkipped = "on Sneaky";
        if (ToolkitSneakedPast(thread, member, slot, other, distance, now)) continue;
        if (slot == hitBy) member.hitterSkipped = "taken";
        // Honest senses: an opponent outside what the bot looks at (ahead, or aside where it just looked: mind.inc)
        // is not noticed from afar, unless the bot was just hit or is already after them. One that shoots near by is
        // heard. (Where it looks is judged first: no sight line is asked for one it would not notice anyway.)
        bool looks = true;
        float off = 0;
        const float view = honest ? kViewHalf[member.skill - kSkills] : member.skill->sees;
        const float near = honest ? kFootstepsWithin : kNoticeWithin;
        if (view < 180.0f && distance > near && (honest || slot != member.target) && now - member.hurtAt > kHitAlertsMs && !LabOption("allround")) {
            const float toward = std::atan2(-(theirs.x - here.x), theirs.y - here.y) * 57.29578f;
            off = std::fabs(facing - toward);
            off = std::isfinite(off) ? std::fmod(off, 360.0f) : 0.0f;  // (no loop: a huge value would never come down)
            if (off > 180.0f) off = 360.0f - off;
            const bool aside = MindLooksToward(member, toward, now);
            looks = off <= view || aside;
            if (aside) off = 0;
            // (The one it fights and saw a moment ago stays in view as it turns to follow them.)
            if (honest && !looks && slot == member.target && SawWithin(member.mi, slot, kStillSeenMs, now)) looks = true, off = view;
        }
        // (Its gun's own line to them was blocked a moment ago, mind.inc GunLineClear: out of sight, it moves for another.)
        const bool gunBlocked = other == member.mi.gunBlockedWhom && now < member.mi.gunBlockedUntil;
        bool clear = looks && distance <= kSeeWithin && !gunBlocked && !ToolkitSmokeBetween(here, theirs, now) && ClearSight(thread, member.slot, handle, slot, other);
        const bool firing = (honest || !clear) && Firing(thread, slot, other, now);
        if (honest) {
            if (clear) clear = Noticed(member, slot, distance, off, firing, now);
            else member.mi.notice[slot] = std::max(0.0f, member.mi.notice[slot] - 0.05f);
        }
        const bool heardNow = !clear && distance <= ToolkitHears(member, slot) && firing;
        if (heardNow && (heard == kSlots || distance < heardAt)) heard = slot, heardAt = distance;
        if (honest) {
            if (clear) {
                Know(member, slot, theirs, kKnowSeen, now);
            } else if (heardNow) {
                const float error = distance * kHeardError;
                Know(member, slot, Spot{theirs.x + ((float)Dice(201) - 100.0f) / 100.0f * error, theirs.y + ((float)Dice(201) - 100.0f) / 100.0f * error, theirs.z}, kKnowHeard, now);
            } else if (radarGlance && distance <= kRadarWithin && FiredWithin(slot, kRadarShowsMs, now)) {
                Know(member, slot, theirs, kKnowRadar, now);
            } else if (slot == hitBy && now - member.hurtAt < 1000 && !Knows(member, slot, now)) {
                Know(member, slot, Spot{here.x + (theirs.x - here.x) * 0.7f, here.y + (theirs.y - here.y) * 0.7f, theirs.z}, kKnowHit, now);
            }
        }
        // (With honest senses only opponents it knows of count: no sensing through walls.)
        const bool known = !honest || clear || Knows(member, slot, now);
        if (clear && distance <= kFoeNear) ++member.foesSeen;
        // (Nearest first, or with honest senses the most urgent: situation 5.)
        const float urgency = clear ? (byUrgency ? Urgency(member, slot, distance, otherHealth, hitBy, now) : 1.0f / (1.0f + distance)) : 0.0f;
        if (clear && (seen == kSlots || urgency > seenUrgency)) seen = slot, seenAt = distance, seenUrgency = urgency;
        if (clear && (seenNearest == kSlots || distance < seenNearestAt)) seenNearest = slot, seenNearestAt = distance;
        if (slot == member.target && clear) currentUrgency = urgency;
        if (known && (nearest == kSlots || distance < nearestAt)) nearest = slot, nearestAt = distance, nearestClear = clear;
        if (slot == member.target && known) currentThere = true, currentAt = distance, currentClear = clear;
        if (slot == temper.nemesis) grudgeThere = true, grudgeAt = distance, grudgeClear = clear;
        if (slot == marked) markedThere = true, markedAt = distance, markedClear = clear;
        if (slot == called) calledThere = true, calledAt = distance, calledClear = clear;
        if (slot == hitBy) hitByThere = true, hitByAt = distance, hitByClear = clear;
    }
    // Hit by someone: it turns on them when it sees them, when it has nobody else in sight, or when it is about to
    // flick round at them (mind.inc).
    if (hitByThere && (hitByClear || !currentThere || !currentClear || member.mi.flickAt)) {
        member.lastDistance = hitByAt, member.lastClear = hitByClear;
        return hitBy;
    }
    if (markedThere && (seen == kSlots || seen == marked || seenAt > kTargetYieldsWithin)) {
        if (member.target != marked) Log("squad: %s goes for the round's target, the player in slot %u (%.0f m away)", member.name, (unsigned)marked, markedAt);
        member.lastDistance = markedAt, member.lastClear = markedClear;
        return marked;
    }
    // A grudge (banter.h): the opponent who last killed it is taken instead when it is in sight, or about as near
    // as the nearest; a bot that has had enough goes after that one wherever it is.
    if (grudgeThere && (temper.hunting || grudgeClear || (nearest != kSlots && grudgeAt <= nearestAt * kGrudgeReach))) {
        member.lastDistance = grudgeAt, member.lastClear = grudgeClear;
        return temper.nemesis;
    }
    if (calledThere && (avenging || calledClear || seen == kSlots) && !(seen != kSlots && seen != called && seenAt <= kTargetYieldsWithin)) {
        // (Its mode's goal can take it off that player again at once: the line is written once in a while only.)
        static uint32_t loggedCall[kSlots] = {};
        static unsigned long loggedCallAt[kSlots] = {};
        if (member.target != called && (loggedCall[member.slot] != called + 1 || now - loggedCallAt[member.slot] >= 15000)) {
            loggedCall[member.slot] = called + 1, loggedCallAt[member.slot] = now;
            Log("squad: %s goes for the player in slot %u (%.0f m away): %s", member.name, (unsigned)called, calledAt,
                avenging ? "it has a score to settle" : duel ? "that one leads the score" : "a team mate is fighting them");
        }
        member.lastDistance = calledAt, member.lastClear = calledClear;
        return called;
    }
    uint32_t chosen = kSlots;
    // The opponent it is after is kept unless another is clearly the better one: a bot that changed its mind at
    // every thought was sent a different way each time and stood where it was.
    const bool keepSeen = currentThere && currentClear &&
                          (byUrgency ? currentUrgency * kKeepUrgency >= seenUrgency : currentAt <= seenAt * kKeepTargetTimes + kKeepTargetPlus);
    const bool keepNear = currentThere && seen == kSlots && currentAt <= nearestAt * kKeepTargetTimes + kKeepTargetPlus;
    if (seen != kSlots && seen != member.target && currentThere && currentClear && !keepSeen) {
        ++g.mi.switches;  // (a nearer opponent in sight takes the place of the one it was shooting at)
        if (LabOption("mindlog")) Log("squad: mind: %s turns from slot %u (%.0f m) to the nearer slot %u (%.0f m)", member.name, (unsigned)member.target, currentAt, (unsigned)seen, seenAt);
    }
    if (keepSeen || keepNear) {
        chosen = member.target, member.lastDistance = currentAt, member.lastClear = currentClear;
    } else if (seen != kSlots) {
        if (seen != seenNearest && seen != member.target) ++g.mi.urgentSwitches;
        chosen = seen, member.lastDistance = seenAt, member.lastClear = true;
    } else if (nearest != kSlots && nearestAt <= kSenseWithin) {
        chosen = nearest, member.lastDistance = nearestAt, member.lastClear = nearestClear;
    } else if (currentThere) {
        chosen = member.target, member.lastDistance = currentAt, member.lastClear = currentClear;
    } else if (heard != kSlots) {
        chosen = heard, member.lastDistance = heardAt, member.lastClear = false;
    } else if (nearest != kSlots && (ToolkitIntuition(member, now) || (member.exploringSince && now - member.exploringSince >= kExploreBeforeHuntMs))) {
        chosen = nearest, member.lastDistance = nearestAt, member.lastClear = nearestClear;
    }
    return chosen;
}

bool NoNavMesh() { return g.navScore <= kNavPoor; }

void RouteFailed() {
    g.navScore -= kNavFailCosts;
    if (g.navScore < kNavWorst) g.navScore = kNavWorst;
    if (NoNavMesh() && !g.navPoorLogged) {
        g.navPoorLogged = true;
        Log("squad: route tasks leave bots standing here: no nav mesh, or none in this part of the map; bots use the walk map");
        // Remembered for the next matches on this level: finding it out again takes minutes, in which the route
        // tasks send bots to odd places (carriers of Gang Wars went the wrong way with their bags).
        WalkMapNoteNoNavMesh();
    }
}

// True when hardly any bot has moved for a moment: the game is holding everybody (a round is starting), so a bot that
// stands is not stuck and its route is not to blame. Three in four is enough (with many bots one is always just
// coming back to life). A single bot has nobody to compare with.
bool EverybodyHeld(unsigned long now) {
    int standing = 0, all = 0;
    for (int i = 0; i < g.count; ++i) {
        const Member& other = g.members[i];
        if (other.step != Step::Fighting || other.hurt) continue;
        ++all;
        if (now - other.movedAt >= kStuckAfterMs) ++standing;
    }
    if (standing < 2 || standing * 4 < all * 3) return false;
    g.heldAt = now;
    return true;
}

// True when the bot has stood still for a moment although it was sent somewhere `since`.
bool Stalled(const Member& member, unsigned long since, unsigned long now) {
    // (When the game lets everybody go again, those who have not taken their first step yet are not stuck: at the
    // end of a round's hold a dozen bots jumped on the spot.)
    return now - since >= kStuckAfterMs && now - member.movedAt >= kStuckAfterMs && !EverybodyHeld(now) && now - g.heldAt >= kStuckAfterMs;
}

// True when a moving bot has not got anywhere for a while. Call on every thought while it should be moving; `route`
// says whether it is moving by a task that needs the nav mesh.
bool GettingNowhere(Member& member, const Spot& here, unsigned long now, bool route) {
    if (!member.progressAt) {
        member.progressSpot = here;
        member.progressAt = now;
        return false;
    }
    if (Between(here, member.progressSpot) >= kProgress) {
        member.progressSpot = here;
        member.progressAt = now;
        if (route && g.navScore < kNavBest) ++g.navScore;
        member.stalls = 0;
        return false;
    }
    if (now - member.progressAt < kNoProgressMs) return false;
    member.progressAt = now;
    if (EverybodyHeld(now)) return false;
    if (route) RouteFailed();
    return true;
}

// Nobody to go for: run to somewhere players spawn, as the game's bot script does; before any such place is known,
// a short run in a random direction.
// How far the point lies from the straight line between two others (flat).
float OffLine(const Spot& point, const Spot& a, const Spot& b) {
    const float bx = b.x - a.x, by = b.y - a.y, px = point.x - a.x, py = point.y - a.y;
    const float length2 = bx * bx + by * by;
    float t = length2 > 0.0001f ? (px * bx + py * by) / length2 : 0.0f;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float dx = px - t * bx, dy = py - t * by;
    return std::sqrt(dx * dx + dy * dy);
}

// Is this point of the route behind the bot? It is when the bot is at it, or on the stretch from it to the next point
// (a running bot swings wide of a point, and a new route may begin at a point the bot has just left).
// Does the route climb or go down between this point and the next?
bool Steep(const Member& member, int i) {
    return i >= 0 && i + 1 < member.routeCount && std::fabs(member.routeAt[i + 1].z - member.routeAt[i].z) >= kStairRise;
}

// Is the bot about as high as the route runs between these two points (see kOnLevel)?
bool OnLevel(const Spot& here, const Spot& a, const Spot& b) {
    return here.z >= std::min(a.z, b.z) - kOnLevel && here.z <= std::max(a.z, b.z) + kOnLevel;
}

// Routes are walked with the game's point route, unless that does not move bodies in this match or the lab says no.
bool PointRoutes() { return !g.routeTaskOff && !LabOption("straightwalk"); }

// The game keeps the points of each point route order in a small pool of its own, and the order does not look
// whether the pool has room: with the pool full it writes the route through a null pointer and the game falls over
// (the crash in big matches: exe+0x1E710A, called from the point route task). So how full the pool is gets read before
// each point route order, and with fewer than kRouteSpare places free the bot gets a straight order instead. The pool
// is found once per run from the game's code that takes a place from it (pool object: places, flags, count of places,
// place size, next place, places in use).
const int kRouteSpare = 3;
const uint8_t* g_routePoolAt = nullptr;  // the game's word that points to the pool
bool g_routePoolLooked = false;

bool RouteRoom() {
    if (!g_routePoolLooked) {
        g_routePoolLooked = true;
        const PatternResult code = FindInGameCode(
            "56 8B F1 8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74 08 C7 00 00 00 00 00 EB 02 33 C0 D9 44 24 10 6A 01 83 EC 08 D9 5C 24 04 89 46 54");
        uint32_t at = 0;
        if (code.count == 1 && ReadMemory(code.first + 5, &at) && IsGameMemory((const void*)(uintptr_t)at, 4)) g_routePoolAt = (const uint8_t*)(uintptr_t)at;
        Log("squad: the game's pool of point routes %s (code matched %d time(s))", g_routePoolAt ? "was found" : "was not found: point routes are not limited", code.count);
    }
    if (!g_routePoolAt) return true;
    uint32_t pool = 0;
    int32_t size = 0, used = 0;
    if (!ReadMemory(g_routePoolAt, &pool) || !pool || !ReadMemory((const uint8_t*)(uintptr_t)pool + 8, &size) ||
        !ReadMemory((const uint8_t*)(uintptr_t)pool + 0x14, &used) || size <= 0 || size > 100000 || used < 0 || used > size) {
        ++g.routeRoomUnknown;
        return false;
    }
    g.routePoolSize = size;
    if (used > g.routePoolMost) {
        g.routePoolMost = used;
        if (used * 2 >= size) Log("squad: the game's pool of point routes has %d of %d places in use, the most this match", used, size);
    }
    if (size - used >= kRouteSpare) return true;
    if (g.routeRoomRefused++ < 5 || LabOption("routelog")) Log("squad: the game's pool of point routes has %d of %d places in use: a straight order instead", used, size);
    return false;
}

bool Passed(const Member& member, int i, const Spot& here) {
    const bool exact = PointRoutes();
    const Spot at = member.routeAt[i];
    // (Not a point on the floor above or below: a bot that fell from a ledge stood under its route.)
    if (i + 1 >= member.routeCount) return BetweenFlat(here, at) <= (exact ? kAtRoutePoint : kAtPoint) && std::fabs(here.z - at.z) <= kStretchHeight;
    const Spot next = member.routeAt[i + 1];
    return OnLevel(here, at, next) && (BetweenFlat(here, at) <= (exact ? kAtRoutePoint : kAtPoint) || OffLine(here, at, next) <= (exact ? kOnStretch : kAtPoint));
}

// The route point the body is on its way to now (-1: none). With straight orders that is the end of the stretch it
// was sent along; a point route order names several points, and the body is on its way to the first not yet passed.
int WalkingTo(const Member& member) {
    const int to = PointRoutes() ? member.routeNext : member.routeLeg;
    return member.routeCount && to >= 0 && to < member.routeCount ? to : -1;
}

unsigned long PressedMs() { return LabOption("slowpress") ? kPressedOldMs : kPressedMs; }
// Not a step on (kVaultStill) for kPressedMs: pressed, not walking slowly toward its point (a careful walk stays within
// kStandRoom for a second). Not the body's speed: a body that runs on the spot against a wall says 4 to 5 m/s (review 16,
// r457c: Marlowe 8 s at a crate by a stair, speed 0 / 5.4 / 0.6 / 4.9, never counted as pressed; r449c-r456c with the
// speed rule).
bool PressedStill(const Member& member, unsigned long now) {
    return member.stillSince && now - member.stillSince >= PressedMs();
}

// Whether a bot on a route stands short of its next point facing it (kPressedMs): pressed against something in its
// way, as a player who walks into a closed gate is.
const float kPressedFacing = 45.0f;
// A straight exploring run counts too: it has no route point, and a bot that ran into a wall that way stood 3 s
// (Stalled) before anything freed it, face to the wall (review 14, r443c, Rook 0:41-0:45). Lab word oldstuck: as before.
bool Pressing(void* thread, const Member& member, uint32_t handle, const Spot& here) {
    if (LabOption("slowunstick")) return false;
    const int to = WalkingTo(member);
    const bool straightRun = to < 0 && member.doing == Doing::Exploring && !member.exploreByRoute && !member.exploreOnTrail &&
                             BetweenFlat(here, member.goal) > kReached && !LabOption("oldstuck");
    if (!straightRun && (to < 0 || Passed(member, to, here))) return false;
    float off = std::fabs(Call(thread, kGetPedHeading, handle).Float() - HeadingTo(here, straightRun ? member.goal : member.routeAt[to]));
    off = std::isfinite(off) ? std::fmod(off, 360.0f) : 180.0f;
    return std::min(off, 360.0f - off) <= kPressedFacing;
}

// Looks again at a point route order given a moment ago: did it move the body? (See kRouteTrialMs.)
void RouteTrial(Member& member, const Spot& here, unsigned long now) {
    if (!member.trialAt || now < member.trialAt) return;
    member.trialAt = 0;
    // (Not when something else was ordered since, or while the game holds everybody at a round's start.)
    if (!LastOrderWas(member.slot, kTaskFollowPointRoute, member.orderedAt) || EverybodyHeld(now) || now - g.heldAt < kRouteTrialMs + kStuckAfterMs) return;
    if (Between(here, member.trialFrom) >= kRouteTrialMoved) ++g.routeMoved;
    else ++g.routeStood;
    if (g.routeMoved || g.routeStood < kRouteTrials) return;
    g.routeTaskOff = true;
    Log("squad: the game's point route has left a bot standing %d times out of %d: bots walk their routes with straight orders in this match",
        g.routeStood, g.routeStood);
}

// Whether the route may run straight on past its point `at` (the order skips it): not where the nav data says a link
// either side of it runs beside a wall. The points are where their 2 m square has the most room, and a straight line
// past one along a wall is the line that scraped and wedged bots (owner 2026-12-05: "they run into walls"; 106 links
// left out in one session). Walk map routes and nav data without the room keep the old rule.
const float kJoinRoom = 0.6f;  // m from the line to the nearest wall, at least, on both links
bool RoomToJoin(const Member& member, int at) {
    if (!member.routeNav || LabOption("noroomcheck") || at < 1 || at + 1 >= member.routeCount) return true;
    const float before = NavLinkRoom(member.route[at - 1], member.route[at]), after = NavLinkRoom(member.route[at], member.route[at + 1]);
    return (before < 0 || before >= kJoinRoom) && (after < 0 || after >= kJoinRoom);
}

// Hands the body the next points of its route as one point route (see kTaskFollowPointRoute). True always: the bot
// is on its way.
bool OrderRoute(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    RouteTrial(member, here, now);
    const bool mine = member.orderedCount && LastOrderWas(member.slot, kTaskFollowPointRoute, member.orderedAt);
    // A new plan (the goal moved, or it is simply planned again): when it goes on through the points the body was
    // already sent along, the order stands. Giving it again would make the body start its run anew every time.
    if (member.routeLeg < 0 && mine && now - member.orderedAt < kRouteLastsMs) {
        int at = member.routeNext, matched = 0, last = -1;
        bool same = true;
        for (int i = 0; i < member.orderedCount && same; ++i) {
            if (member.ordered[i] < 0) continue;
            int found = -1;
            for (int k = at; k < member.routeCount && k < at + kMaxRoute && found < 0; ++k) {
                if (member.route[k] == member.ordered[i]) found = k;
            }
            if (found >= 0) at = found + 1, last = found, ++matched;
            else if (matched) same = false;  // (before the first match: a point already behind the bot)
        }
        if (same && matched && last >= 0 && member.route[last] == member.ordered[member.orderedCount - 1]) member.routeLeg = last;
    }
    const bool onOrder = mine && member.routeLeg >= member.routeNext && member.routeLeg < member.routeCount;
    if (onOrder) {
        const bool more = member.routeLeg + 1 < member.routeCount;
        const bool fresh = now - member.orderedAt < kRouteLastsMs;
        if (fresh && (!more || member.routeLeg - member.routeNext + 1 > kRouteAhead || now - member.orderedAt < kRouteAgainMs)) return true;
    }
    Call(thread, kTaskFlushRoute);
    int fed = 0;
    Spot from = here, first{};
    // Off the stretch it should be on (pushed aside in a fight, or it slid along a wall): back onto it the short
    // way first, and on from there. A straight line to the stretch's end may lead through what the stretch goes round.
    // Not from a point it could not reach: that sent it back to the very point it had just gone on past, every 2.5 s
    // for 16 s against a wall (p005 drills 01 and 09).
    if (member.routeNext > 0 && member.route[member.routeNext - 1] != member.gaveUpPoint) {
        const Spot a = member.routeAt[member.routeNext - 1], b = member.routeAt[member.routeNext];
        const float bx = b.x - a.x, by = b.y - a.y, length2 = bx * bx + by * by;
        float t = length2 > 0.0001f ? ((here.x - a.x) * bx + (here.y - a.y) * by) / length2 : 0.0f;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const Spot on{a.x + bx * t, a.y + by * t, a.z + (b.z - a.z) * t};
        if (BetweenFlat(here, on) > kOnStretch && BetweenFlat(here, on) >= kRejoinFrom && std::fabs(here.z - on.z) <= kStretchHeight && Between(on, b) > kAtRoutePoint) {
            Call(thread, kTaskExtendRoute, on.x, on.y, on.z);
            member.ordered[fed++] = -1;
            first = from = on;
        }
    }
    int index = member.routeNext, last = member.routeNext;
    while (index < member.routeCount && fed < kRouteHolds) {
        // As far as the route runs straight from the last place ordered: the points between need no order. Not
        // across a point where it starts or stops to climb (a stair head or foot is walked right up to), and not at
        // all for a bot that got stuck on this route before (then every point is ordered).
        int end = index;
        while (end + 1 < member.routeCount && !member.careful && Steep(member, end) == Steep(member, end - 1) && RoomToJoin(member, end)) {
            const Spot beyond = member.routeAt[end + 1];
            bool straight = true;
            for (int i = index; i <= end && straight; ++i) straight = OffLine(member.routeAt[i], from, beyond) <= kRouteStraight;
            if (!straight) break;
            ++end;
        }
        const Spot to = member.routeAt[end];
        Call(thread, kTaskExtendRoute, to.x, to.y, to.z);
        if (!fed) first = to;
        member.ordered[fed++] = member.route[end];
        from = to;
        last = end;
        index = end + 1;
    }
    const bool walk = member.careful && now - member.carefulAt < kCarefulWalkMs;
    Call(thread, kTaskFollowPointRoute, handle, walk ? kSlowPace : TravelPace(member, now), 0);
    NoteOrderPlace(member.slot, first.x, first.y, first.z);
    ++g.routeOrders;
    if (g.routesLogged < 12 || LabOption("routelog")) {
        ++g.routesLogged;
        const Spot end = member.routeAt[last];
        Log("squad: %s gets a point route of %d point(s): first (%.1f, %.1f, %.1f), %.1f m away%s, last (%.1f, %.1f, %.1f), route point %d of %d%s",
            member.name, fed, first.x, first.y, first.z, Between(here, first), member.ordered[0] < 0 ? " (back onto its stretch)" : "", end.x, end.y, end.z,
            last, member.routeCount, walk ? ", at a walk" : "");
    }
    member.orderedCount = fed;
    member.routeLeg = last;
    member.toward = member.route[last];
    member.routeEnd = false;
    member.lastOrder = member.orderedAt = member.towardAt = now;
    member.trialAt = Between(here, member.routeAt[last]) >= kRouteTrialFar ? now + kRouteTrialMs : 0;
    member.trialFrom = here;
    return true;
}

// Sends the bot along its route: one order for each stretch that the trail runs straight enough. Called every tick
// while the bot is on a route, so that the next order comes before the bot stops at a point. False: the route is
// used up.
bool NavVault(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now);
bool WalkRoute(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (NavVault(thread, member, handle, here, now)) return true;  // (over a wall on its way: the carry takes it on)
    // Points reached, or passed close by on a straight stretch, are behind the bot.
    int last = member.routeLeg >= member.routeNext && member.routeLeg < member.routeCount ? member.routeLeg : member.routeNext;
    // (A point route order reaches far ahead, and a route may come back past itself on the other side of a wall:
    // only the next few points are looked at.)
    if (PointRoutes() && last > member.routeNext + kPassedAhead) last = member.routeNext + kPassedAhead;
    for (int i = last; i >= member.routeNext && i < member.routeCount; --i) {
        if (!Passed(member, i, here)) continue;
        member.routeNext = i + 1;
        break;
    }
    if (member.routeNext >= member.routeCount) return false;
    const int next = member.route[member.routeNext];
    const Spot nextAt = member.routeAt[member.routeNext];
    const float nextFlat = BetweenFlat(here, nextAt);
    if (nextFlat > kNearPoint || std::fabs(here.z - nextAt.z) > kStretchHeight) {
        member.nearPoint = -1;
    } else if (member.nearPoint != next || now - member.nearSeen > kNearForgetMs) {
        member.nearPoint = next;
        member.nearSince = now;
        member.nearBest = nextFlat;
    } else if (nextFlat <= member.nearBest - kNearer) {
        // (Still on its way there, only slowly: up a stair, or at the slower pace of a point close by.)
        member.nearBest = nextFlat;
        member.nearSince = now;
    } else if (now - member.nearSince >= kCirclesMs) {
        if (g.circlesLogged < 30) {
            ++g.circlesLogged;
            Log("squad: %s circles or stands by the route point at (%.1f, %.1f, %.1f), %.1f m from it; it goes on to the next one", member.name, nextAt.x,
                nextAt.y, nextAt.z, nextFlat);
        }
        member.nearPoint = -1;
        member.gaveUpPoint = next;
        member.orderedCount = 0;  // (a point route that does not get the body to its point is given again from the next one)
        if (++member.routeNext >= member.routeCount) return false;
    }
    member.nearSeen = now;
    if (PointRoutes() && RouteRoom()) return OrderRoute(thread, member, handle, here, now);
    int leg = member.routeNext;
    for (; leg + 1 < member.routeCount && !member.careful; ++leg) {
        if (Steep(member, leg) && !Steep(member, leg - 1)) break;
        const Spot end = member.routeAt[leg + 1];
        bool straight = true;
        for (int i = member.routeNext; i <= leg && straight; ++i) straight = OffLine(member.routeAt[i], here, end) <= kCorridor;
        if (!straight) break;
    }
    // On its way: a new order only when the bot can now be sent farther than before. Near a bend the next points
    // come into line, so the bot is sent on before it slows down to stop at the bend.
    if (member.routeLeg >= member.routeNext && now - member.lastOrder < kChaseAgainMs && leg <= member.routeLeg) return true;
    Spot to = member.routeAt[leg];
    member.toward = member.route[leg];
    member.towardAt = now;
    // (A stair head or foot ahead: a little past it, see kOnLevel.)
    const float flat = BetweenFlat(here, to);
    if (leg + 1 < member.routeCount && flat > kAtPoint && !OnLevel(here, to, member.routeAt[leg + 1])) {
        to.x += (to.x - here.x) / flat * kPastStairEnd;
        to.y += (to.y - here.y) / flat * kPastStairEnd;
    }
    if (JustSentStraightTo(member.slot, to.x, to.y, to.z, now, kChaseAgainMs)) {
        member.routeLeg = leg;
        member.routeEnd = false;
        return true;
    }
    // (A point close by at a slower pace: at full pace the game's straight walk often does not start for it.)
    Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, flat < kSlowWithin ? kSlowPace : flat > kSprintFrom ? TravelPace(member, now) : 3, 20000);
    member.routeLeg = leg;
    member.routeEnd = false;
    member.lastOrder = now;
    return true;
}

// The bot's way to the goal: on the level's nav data when it has some (open ground costs more, the more so with an
// opponent about, and so does ground that opponent can see from where it was last seen), else along the walk map.
// A route's first point that the bot stood beside without reaching it (DropLink): kept kBadStartMs. Lab word
// badstart: not kept, as before.
const float kBadStartNear = 2.0f, kBadStartSame = 0.5f;
const unsigned long kBadStartMs = 60000;
bool BadStart(const Member& member, const Spot& point, unsigned long now) {
    for (int i = 0; i < 3; ++i) {
        if (member.badStartAt[i] && now - member.badStartAt[i] < kBadStartMs && Between(point, member.badStart[i]) <= kBadStartSame) return true;
    }
    return false;
}

// Nav route points beside a wall. The survey's points lie on its grid, and a point on a link with less room than
// kOffWallClear may stand 0.2 m from a wall, where a body about 0.35 m wide cannot stand: p005 dr01_t and dr09_b,
// pressed 16-18 s against a round pillar and into an inside corner 0.8-1.1 m from such a point. Such a point is moved
// off the walls round it (kOffWallWays level lines, kOffWallLook long, at the height of a low wall and at the chest;
// not lower, where a stair's next steps are), at most kOffWallPushMost, and only where the line there is clear. Once a
// point a level.
const float kOffWallClear = 0.45f, kOffWallLook = 0.7f, kOffWallPushMost = 0.4f, kOffWallLow = -0.35f;
const int kOffWallWays = 8, kPointsMovedLogged = 12;
struct ClearSpots {
    int level = -1;
    std::vector<Spot> at;
    std::vector<uint8_t> known;
} g_clear;

bool LevelLineClear(const Spot& a, const Spot& b) {
    for (const float up : {kOffWallLow, kStraightChest}) {
        const float from[3] = {a.x, a.y, a.z + up}, to[3] = {b.x, b.y, b.z + up};
        LineHit hit;
        if (LineProbe(from, to, kProbeLevel, &hit) == 1) return false;
    }
    return true;
}

Spot ClearOfWalls(int point) {
    const Spot p = NavSpot(point);
    const int points = NavPoints();
    if (g_clear.level != g.level || (int)g_clear.at.size() != points) {
        g_clear.level = g.level;
        g_clear.at.assign((size_t)std::max(points, 0), Spot{});
        g_clear.known.assign((size_t)std::max(points, 0), 0);
    }
    if (point < 0 || point >= points) return p;
    if (g_clear.known[(size_t)point]) return g_clear.at[(size_t)point];
    float px = 0, py = 0;
    for (int i = 0; i < kOffWallWays; ++i) {
        const float a = (float)i * 6.2831853f / (float)kOffWallWays, dx = std::cos(a), dy = std::sin(a);
        float nearest = kOffWallLook;
        for (const float up : {kOffWallLow, kStraightChest}) {
            const float from[3] = {p.x, p.y, p.z + up}, to[3] = {p.x + dx * kOffWallLook, p.y + dy * kOffWallLook, p.z + up};
            LineHit hit;
            if (LineProbe(from, to, kProbeLevel, &hit) == 1) nearest = std::min(nearest, BetweenFlat(p, Spot{hit.x, hit.y, p.z}));
        }
        if (nearest < kOffWallClear) px -= dx * (kOffWallClear - nearest), py -= dy * (kOffWallClear - nearest);
    }
    const float push = std::sqrt(px * px + py * py);
    Spot moved = p;
    if (push > 0.05f && std::isfinite(push)) {
        const float k = std::min(1.0f, kOffWallPushMost / push);
        const Spot to{p.x + px * k, p.y + py * k, p.z};
        if (LevelLineClear(p, to)) {
            moved = to;
            if (++g.pointsMoved <= kPointsMovedLogged)
                Log("squad: nav point %d at (%.1f, %.1f, %.1f) stands beside a wall: moved %.2f m off it", point, p.x, p.y, p.z, Between(p, to));
        }
    }
    g_clear.known[(size_t)point] = 1;
    g_clear.at[(size_t)point] = moved;
    return moved;
}

// A nav route's point i: moved off the walls when a walk link beside a wall leads to it or on from it.
Spot RoutePoint(const int* route, int count, int i) {
    for (const int j : {i - 1, i + 1}) {
        if (j < 0 || j >= count) continue;
        const float room = NavLinkRoom(route[std::min(i, j)], route[std::max(i, j)]);
        const int kind = NavLinkKind(route[std::min(i, j)], route[std::max(i, j)], nullptr);
        if (kind == kNavVaultLink) return NavSpot(route[i]);  // (a climb's ends stay where the survey measured them)
        if (room >= 0 && room < kOffWallClear && kind == kNavWalk) return ClearOfWalls(route[i]);
    }
    return NavSpot(route[i]);
}

int PlanRoute(Member& member, const Spot& here, int goalWalker, const Spot& goal, unsigned long now, bool shutToo = false) {
    PerfScope perfScope(PerfPart::Route);
    int count = 0;
    const bool nav = NavReady();
    // (A way just found missing is not looked for again from about the same place for a while: a search that fails
    // looks at everything it can reach, and the bot asks again at every thought while it has no way.)
    if (!shutToo && member.noWayAt && now - member.noWayAt < kNoWayAgainMs && BetweenFlat(here, member.noWayFrom) < kNoWaySame &&
        Between(goal, member.noWayTo) < kNoWaySame) {
        ++g.noWayAgain;
        return 0;
    }
    if (nav) {
        NavCosts costs;
        costs.now = now;
        costs.shutToo = shutToo;
        if (LabOption("novault")) costs.vault = -1.0f;
        // The opponents it knows of (the senses' memory: seen, heard, on the minimap or by a hit) make the places they
        // see cost more, and open ground more than when calm; without honest senses, where it last saw one.
        Spot threats[kNavThreatsMost];
        int known = 0;
        if (HonestSenses()) {
            for (uint32_t slot = 0; slot < kSlots && known < kNavThreatsMost; ++slot) {
                if (Knows(member, slot, now)) threats[known++] = member.mi.know[slot];
            }
        } else if (member.mi.knownAt && now - member.mi.knownAt < kThreatKnownMs) {
            threats[known++] = member.mi.knownSpot;
        }
        if (known) costs.threats = threats, costs.threatCount = known, costs.open = kNavOpenInFight;
        count = NavRoute(here, goal, costs, member.route, kMaxRoute);
        for (int i = 0; i < count; ++i) member.routeAt[i] = RoutePoint(member.route, count, i);
        ++(count ? g.navRoutes : g.navNoRoute);
    }
    const bool onNav = count > 0;
    if (!onNav) {
        // (On a level with nav data the walk map is only asked for a way along its links: its guesses look at every
        // point round every point the search reaches, 80 ms on a big level.)
        count = WalkMapRoute((int)member.slot, here, goalWalker, goal, member.route, kMaxRoute, !nav);
        for (int i = 0; i < count; ++i) member.routeAt[i] = WalkMapSpot(member.route[i]);
        if (!count) member.noWayFrom = here, member.noWayTo = goal, member.noWayAt = now;
    }
    // (A first point it stood beside and could not reach: the route starts at the next one. r404c, three bots in turn
    // stood under one point 0.9 m off, behind a shutter, and every new route began there again.)
    while (count > 1 && BadStart(member, member.routeAt[0], now)) {
        for (int i = 1; i < count; ++i) member.route[i - 1] = member.route[i], member.routeAt[i - 1] = member.routeAt[i];
        --count;
        ++g.badStartsSkipped;
    }
    // (The other kind's point numbers mean nothing here.)
    if (onNav != member.routeNav) member.orderedCount = 0, member.toward = -1, member.nearPoint = member.gaveUpPoint = -1;
    member.routeNav = onNav;
    return count;
}

// Whether the first kStraightLook of the straight line from the body to `to` is clear at knee and chest height.
bool StraightClear(const Spot& here, const Spot& to) {
    const float dx = to.x - here.x, dy = to.y - here.y, length = std::sqrt(dx * dx + dy * dy);
    if (!(length > 0.3f)) return true;
    const float k = std::min(1.0f, kStraightLook / length);
    for (const float up : {kStraightKnee, kStraightChest}) {
        const float from[3] = {here.x, here.y, here.z + up}, end[3] = {here.x + dx * k, here.y + dy * k, here.z + up};
        LineHit hit;
        if (LineProbe(from, end, kProbeLevel, &hit) == 1) return false;
    }
    return true;
}

// Moves the bot to the goal along its way (PlanRoute), planning it again now and then (the goal may move). False: no
// way to the goal is known.
bool FollowTrail(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& goal, int goalWalker, unsigned long now, bool shutToo = false) {
    if (!member.routeCount || member.routeNext >= member.routeCount || now - member.routePlannedAt >= kPlanAgainMs ||
        Between(goal, member.routeGoal) > kGoalMoved) {
        member.routeCount = PlanRoute(member, here, goalWalker, goal, now, shutToo);
        member.routeNext = 0;
        member.routeLeg = -1;
        member.routeGoal = goal;
        member.routePlannedAt = now;
        // Already between the first two points: no step back to the first.
        if (member.routeCount > 1) {
            const Spot first = member.routeAt[0], second = member.routeAt[1];
            if (Passed(member, 0, here) || (OnLevel(here, first, second) && Between(here, second) <= Between(first, second))) member.routeNext = 1;
        }
        // On its way to a point that the new route also passes soon: it keeps going there (a plan that began one
        // point back turned the bot round every few seconds, and it never got going). Not when it has left that
        // stretch: a bot that fell off a landing was sent to the point above it again and again.
        for (int i = member.routeNext + 1; !PointRoutes() && i < member.routeCount && i < kKeepHeading && now - member.towardAt < kKeepHeadingMs; ++i) {
            if (member.route[i] != member.toward) continue;
            const Spot end = member.routeAt[i];
            bool onIt = OnLevel(here, member.routeAt[i - 1], end);
            for (int k = member.routeNext + 1; k < i && onIt; ++k) onIt = OffLine(member.routeAt[k], here, end) <= kAtPoint;
            if (onIt) member.routeNext = i;
            break;
        }
    }
    if (!member.routeCount) return false;
    if (!WalkRoute(thread, member, handle, here, now) && (!member.routeEnd || now - member.lastOrder >= kChaseAgainMs)) {
        // (The route may only have led as near as could be got: from far off no straight walk to the goal.)
        if (Between(here, goal) > kStraightToGoal) {
            member.routeCount = 0;
            return false;
        }
        Call(thread, kTaskGoStraightToCoord, handle, goal.x, goal.y, goal.z, TravelPace(member, now), 20000);
        member.routeEnd = true;
        member.lastOrder = now;
    }
    return true;
}

// Steps aside (StepAside): level lines this long, a step this long, at this height over the floor, and no step with
// less room than this; a link it is stopped on again within kAsideForgetMs is left out.
const float kAsideLook = 1.5f, kAsideStep = 0.8f, kAsideHeight = 0.9f, kAsideLeast = 1.0f;
const unsigned long kAsideForgetMs = 15000;
bool StepAside(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now);
float RoomToward(const Spot& here, float angle, float look, float height = kAsideHeight);

// The bot got nowhere on its route: the link it was on is taken out of the walk map (on the nav data: out of routes for
// a while), and the route is planned again.
// After getting stuck on a route: point by point, at a walk for kCarefulWalkMs.
void BeCareful(Member& member, unsigned long now) { member.careful = true, member.carefulAt = now; }

void DropLink(Member& member, const Spot& here, unsigned long now) {
    if (member.routeNext == 0 && member.routeCount > 1 && Between(here, member.routeAt[0]) <= kBadStartNear && !LabOption("badstart")) {
        const Spot& first = member.routeAt[0];
        if (!BadStart(member, first, now)) {
            const int slot = member.badStarts++ % 3;
            member.badStart[slot] = first, member.badStartAt[slot] = now;
            Log("squad: %s stood %.1f m from the first point of its route at (%.1f, %.1f, %.1f) and could not walk to it; its routes start past it for %lu s",
                member.name, Between(here, first), first.x, first.y, first.z, kBadStartMs / 1000);
        }
    }
    bool onLink = member.routeNext > 0 && member.routeNext < member.routeCount;
    int next = member.routeNext;
    // A bot that stood by a point on a raised part beside it has "reached" it from below (the circling rule) and is
    // then not on the stretch after it: the step up to that point is what it could not walk. Blaming the stretch
    // after it kept a bomb site on a raised part out of reach for a whole round: the false steps up stayed.
    if (onLink && next > 1 && !OnLevel(here, member.routeAt[next - 1], member.routeAt[next]) &&
        OnLevel(here, member.routeAt[next - 2], member.routeAt[next - 1])) {
        --next;
    }
    const int a = onLink ? member.route[next - 1] : -1, b = onLink ? member.route[next] : -1;
    const Spot at = onLink ? member.routeAt[next - 1] : Spot{}, to = onLink ? member.routeAt[next] : Spot{};
    // Only a link the bot stands on is to blame (the game may have put the bot elsewhere: a round start does).
    const float off = onLink ? OffLine(here, at, to) : 0.0f;
    onLink = onLink && off <= kOnLink && std::fabs(here.z - at.z) <= kOnLink;
    if (member.routeNav) {
        // The nav data's links were all measured: what stops a bot on one is something the survey cannot see (a prop,
        // a barrier of the present round, a body lying there). That link and every other one that passes the place
        // just ahead of the bot are left out of routes for a while, longer each time (NavShut): a prop blocks the
        // links beside this one too, and the next route led into it again. Off the link's line the bot may only have
        // cut a corner of a straight stretch: the first time it then only goes point by point.
        member.routeCount = 0;
        const bool cutCorner = !member.careful && off > kOnLine;
        BeCareful(member, now);
        if (!onLink || cutCorner) return;
        // The first time a while: the bot steps aside, to the side with room, and goes on point by point (Unstick).
        // A link is left out only when that did not help: on 2026-12-05 the owner's matches left 106 links out.
        if (!member.asideAt || now - member.asideAt > kAsideForgetMs) {
            member.asideDue = true;
            return;
        }
        float dx = to.x - here.x, dy = to.y - here.y;
        if (dx * dx + dy * dy < kBlockedAhead * kBlockedAhead) dx = to.x - at.x, dy = to.y - at.y;  // (at the link's end: its way)
        const float length = std::sqrt(dx * dx + dy * dy);
        const Spot ahead = length > 0.01f ? Spot{here.x + dx / length * kBlockedAhead, here.y + dy / length * kBlockedAhead, here.z} : here;
        const unsigned long out = NavShut(a, b, now, kNavShutMs);
        bool closed = false;
        for (int i = 0; i < std::min(g.stopCount, kStopsKept) && !closed; ++i) {
            closed = now - g.stopAt[i] <= kClosedMs && Between(g.stops[i], ahead) <= kClosedNear && std::fabs(g.stops[i].z - ahead.z) <= kOtherFloor;
        }
        const int slot = g.stopCount++ % kStopsKept;
        g.stops[slot] = ahead, g.stopAt[slot] = now;
        const int beside = NavShutNear(ahead, closed ? kClosedWide : kBlockedNear, now, closed ? kClosedShutMs : kNavShutMs);
        if (closed) {
            ++g.closedWays;
            Log("squad: %s was stopped again where a bot was stopped before, at (%.1f, %.1f, %.1f): the way there is closed; %d link(s) within %.1f m are left out of routes",
                member.name, ahead.x, ahead.y, ahead.z, beside, kClosedWide);
        }
        g.navShut += 1 + beside;
        if (g.linksLogged < 40) {
            ++g.linksLogged;
            Log("squad: %s could not get along the nav data from (%.1f, %.1f, %.1f) to (%.1f, %.1f, %.1f); that link and %d beside it are left out of routes for %lu s",
                member.name, at.x, at.y, at.z, to.x, to.y, to.z, beside, out / 1000);
        }
        return;
    }
    // On a link that somebody walked the bot may only have cut a corner of a straight stretch: the first time it
    // tries again point by point. A link that was only seen, or a guess of the route's, goes at once.
    const bool guessed = onLink && !WalkMapLinked(a, b);
    const bool seen = guessed || (onLink && WalkMapLinkSeen(a, b));
    member.routeCount = 0;
    if (!seen && !member.careful) {
        BeCareful(member, now);
        return;
    }
    if (!onLink) return;
    const bool shut = !guessed && WalkMapShut(a, b, kLinkShutMs);
    if (g.linksLogged < 40) {
        ++g.linksLogged;
        Log("squad: %s could not walk a link (%s) at (%.1f, %.1f, %.1f); it is %s", member.name,
            guessed ? "a guess" : seen ? "only seen so far" : "walked before", at.x, at.y, at.z,
            shut ? "left out of routes for a while" : "taken out of the walk map");
    }
    if (!shut) WalkMapUnlink(a, b);
}

// A ledge that a player gets onto with the climb key (a raised part beside the ground, a low wall): no walking order
// takes a bot up there, and the game's jump task gains no height. A bot that stands still under a point of its route
// that lies that much higher, a step away, does what the player's climb does: it hops (the game's jump) and is set
// on the point while in the air. Bomb sites on raised parts were out of reach without this.
const float kVaultUpLeast = 0.5f, kVaultUp = 1.4f, kVaultReach = 1.6f, kVaultStill = 0.4f;
const float kVaultMedFrom = 0.95f;  // a ledge this high or more takes the players' waist-high climb, a lower one the low climb
const unsigned long kVaultAfterMs = 1500, kVaultLiftMs = 450;
const int kVaultLooksAhead = 3;  // route points looked at, from the one walked to

// A climb or a vault goes the way the body faces. A body that faces elsewhere is first sent straight at the far side
// for a moment, so that the game turns it at its own pace (never a heading set outright: gun.inc). True while it turns.
const unsigned long kTurnToClimbMs = 350;
// (The turn's walk order goes to a point kClimbTurnFar out the climb's way, on the bot's own floor: a point on the ledge
// itself, 0.5 to 1.6 m off and up to 1.4 m up, is reached at once by the game's walk, which then never turns the body;
// 5 to 12 climbs a match were given up "turned toward it for 2.5 s and does not face it", the bot nose to the ledge,
// r483c-r492c, review 20 Vega 4:34-4:40. Lab word nearclimb: the ledge point itself.)
const float kClimbTurnFar = 4.0f;
// (Within kClimbFaceNear of the ledge point, the way to it says nothing: r496c gave up climbs 0.2 to 0.8 m off. The
// climb goes at once; the lift sets the body on the ledge.)
const float kClimbFaceNear = 0.6f;
bool TurnsToClimb(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& to, unsigned long now) {
    if (FacingOff(thread, handle, here, to) <= kFaceCone || (BetweenFlat(here, to) < kClimbFaceNear && !LabOption("nearclimb"))) {
        member.climbTurnSince = 0;  // (it faces the climb: the turn is over, ClimbTurning)
        return false;
    }
    Spot toward = to;
    if (!LabOption("nearclimb")) {
        LookPoint(HeadingTo(here, to), here.x, here.y, &toward.x, &toward.y, kClimbTurnFar);
        toward.z = here.z;
    }
    Call(thread, kTaskGoStraightToCoord, handle, toward.x, toward.y, toward.z, 2, 20000);
    member.lastOrder = now;
    member.holdUntil = now + kTurnToClimbMs, member.holdWhy = "kTurnToClimbMs";
    return true;
}

// A climb it cannot face is given up: r403c, a bot turned toward a ledge it never faced for 3 minutes (a fresh turn
// order every thought, so its thought never got past the climb: no stuck check, no target, no shot), and r401c, 42 s
// still in a corner while it was shot dead. Lab word climbturn: as before.
const unsigned long kTurnToClimbMostMs = 2500, kNoClimbMs = 30000, kClimbTurnGapMs = 1500;  // (turns further apart: a new try)
bool ClimbGivenUp(Member& member, const Spot& here, const Spot& to, unsigned long now) {
    if (now < member.noClimbUntil && Between(to, member.noClimbAt) < 0.5f) return true;
    if (LabOption("climbturn")) return false;
    const bool goesOn = member.climbTurnSince && Between(to, member.climbTurnTo) <= 0.3f && now - member.climbTurnAt <= kClimbTurnGapMs;
    member.climbTurnAt = now;
    if (!goesOn) {
        member.climbTurnSince = now, member.climbTurnTo = to;
        return false;
    }
    if (now - member.climbTurnSince < kTurnToClimbMostMs) return false;
    Log("squad: %s gives up the climb at (%.1f, %.1f, %.1f), %.1f m off and %.1f m up: it has turned toward it for %.1f s and does not face it",
        member.name, to.x, to.y, to.z, BetweenFlat(here, to), to.z - here.z, (float)(now - member.climbTurnSince) / 1000.0f);
    member.noClimbAt = to, member.noClimbUntil = now + kNoClimbMs;
    member.climbTurnSince = 0;
    ++g.climbsGivenUp;
    return true;
}

// The body turns to a climb or vault (TurnsToClimb): no other turn of its heading meanwhile (mind.inc TurnStep). The
// gun's turn put it back on the opponent between two turn orders, and a way over a wall away from them was given up
// "turned toward it for 2.6 s and does not face it": h003-h020, hard cover with padvault 0.39 a minute, other bots
// 0.02-0.06. (A turn order is renewed each kTurnToClimbMs and a thought; a climb left another way frees it this soon.)
const unsigned long kClimbTurnHeldMs = 600;
bool ClimbTurning(const Member& member, unsigned long now) { return member.climbTurnSince && now - member.climbTurnAt < kClimbTurnHeldMs; }

bool PlayAnim(void* thread, uint32_t handle, AnimDict dict, const char* clip);  // (toolkit.inc)
bool Sidearm(const Member& member);
bool Vault(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    const int walkingTo = WalkingTo(member);
    if (walkingTo < 0) return false;
    for (int i = walkingTo; i < member.routeCount && i < walkingTo + kVaultLooksAhead; ++i) {
        const Spot to = member.routeAt[i];
        const float up = to.z - here.z;
        if (up < kVaultUpLeast || up > kVaultUp || BetweenFlat(here, to) > kVaultReach || ClimbGivenUp(member, here, to, now)) continue;
        if (TurnsToClimb(thread, member, handle, here, to, now)) return true;
        // The players' own climb clip (MPED_PSTL_CORE or MPED_RIFLE_CORE: a low ledge, a waist-high one) while it is
        // lifted on; without it the game's hop.
        const bool sidearm = Sidearm(member);
        const AnimDict core = sidearm ? kAnimPistolCore : kAnimRifleCore;
        char clip[56];
        snprintf(clip, sizeof clip, "mped_%s_climb_%s_start_fwd", sidearm ? "pstl" : "rifle", up < kVaultMedFrom ? "low_75cm_l" : "med_75cm");
        bool byClip = g.tk.animReady[core] && !LabOption("noclimbclip");
        if (byClip) {
            ClearNow(thread, handle);
            byClip = PlayAnim(thread, handle, core, clip);
        }
        if (byClip) ++g.tk.climbClips;
        else Call(thread, kTaskJump, handle, true);
        Log("squad: %s climbs onto the ledge at (%.1f, %.1f, %.1f), %.1f m up (route point %d of %d)%s", member.name, to.x, to.y, to.z, up, i,
            member.routeCount, byClip ? ", the players' climb" : "");
        LabShowcase(member, kShowClimb, now);
        member.vaultAt = now + kVaultLiftMs;
        member.vaultTo = to;
        member.routeNext = member.routeLeg = i;
        member.orderedCount = 0;
        member.lastOrder = now;
        member.holdUntil = now + kJumpTakesMs, member.holdWhy = "kJumpTakesMs";
        return true;
    }
    return false;
}

// Over a waist-high wall where its nav data route crosses one (a vault link, bot rework M1): the players' own vault
// clip, once it faces the far side, and the body carried over the top while it plays, frame by frame (CarryFrame; the clip
// alone does not cross the wall: measured 2026-12-02). Without the clip, the game's climb and the same carry.
const float kNavVaultFrom = 1.4f;   // it vaults once its body is this near the place the link crosses
const float kNavVaultLift = 0.6f;   // ... lifted this much at the top of the carry
const unsigned long kNavVaultCarryFromMs = 120, kNavVaultCarryMs = 520, kNavVaultTakesMs = 900;
bool VaultCarry(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& to, int point, unsigned long now);
bool NavVault(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (!member.routeNav || member.routeNext < 1 || member.routeNext >= member.routeCount || member.carryUntil) return false;
    const int i = member.routeNext;
    Spot via{};
    if (NavLinkKind(member.route[i - 1], member.route[i], &via) != kNavVaultLink) return false;
    if (BetweenFlat(here, via) > kNavVaultFrom || std::fabs(here.z - member.routeAt[i - 1].z) > 1.2f) return false;
    const Spot to = member.routeAt[i];
    if (ClimbGivenUp(member, here, to, now)) return false;
    if (TurnsToClimb(thread, member, handle, here, to, now)) return true;
    member.routeLeg = i;
    member.orderedCount = 0;
    const bool clip = VaultCarry(thread, member, handle, here, to, member.route[i], now);
    const int vaults = ++(clip ? g.navVaults : g.navVaultsJumped);
    if (vaults <= 6 || LabOption("vaultlog")) {
        Log("squad: %s vaults over a waist-high wall at (%.1f, %.1f, %.1f) on its way to (%.1f, %.1f, %.1f)%s", member.name, via.x, via.y, via.z, to.x, to.y,
            to.z, clip ? ", the players' vault" : ", the game's climb (no clip)");
    }
    return true;
}

// The vault itself, once the body faces the far side (NavVault, the pad's ways and hard cover, style.inc and
// hardcover.inc): the players' vault clip (else the game's jump), and the body carried from `here` to `to` over the top
// while it plays (CarryFrame). `point`: the nav point it lands at (-1 none). True when the players' clip plays.
bool VaultCarry(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& to, int point, unsigned long now) {
    ClearNow(thread, handle);
    const bool sidearm = Sidearm(member);
    const AnimDict dict = sidearm ? kAnimDefaultCore : kAnimRifleCore;
    const bool clip = g.tk.animReady[dict] && PlayAnim(thread, handle, dict, sidearm ? "mped_dflt_vault_thin_medhigh_aimfwd" : "mped_rifle_vault_thin_medhigh_aimfwd");
    if (!clip) Call(thread, kTaskJump, handle, true);
    member.carryFrom = here;
    member.carryTo = to;
    member.carryPoint = point;
    member.carryAt = now + kNavVaultCarryFromMs;
    member.carryUntil = member.carryAt + kNavVaultCarryMs;
    member.lastOrder = now;
    member.holdUntil = now + kNavVaultTakesMs, member.holdWhy = "kNavVaultTakesMs";
    member.standSince = member.stillSince = member.movedAt = now;
    LabShowcase(member, kShowVault, now);
    return clip;
}

// Every frame: the bodies on their way over a wall (NavVault) are carried along, a little higher in the middle.
void CarryFrame(void* thread, unsigned long now) {
    for (int k = 0; k < g.count; ++k) {
        Member& member = g.members[k];
        LabBot labBot(member.slot);
        if (!member.carryUntil || now < member.carryAt) continue;
        const uint32_t handle = BridgeSlotHandle(member.slot);
        if (!handle || !Living(thread, handle)) {
            member.carryUntil = 0;
            continue;
        }
        const float t = std::min(1.0f, (float)(now - member.carryAt) / (float)(member.carryUntil - member.carryAt));
        const Spot& a = member.carryFrom;
        const Spot& b = member.carryTo;
        const float lift = kNavVaultLift * std::sin(t * std::numbers::pi_v<float>);
        PlaceBody(thread, handle, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t + lift);
        if (t >= 1.0f) {
            member.carryUntil = 0;
            if (member.routeNext < member.routeCount && member.route[member.routeNext] == member.carryPoint) ++member.routeNext;
            member.standSpot = member.stillSpot = b;
            member.standSince = member.stillSince = member.movedAt = now;
        }
    }
}

// A step aside from what stopped the bot on its way (batch 2, 2026-12-05): level lines at hip height to both sides,
// slant ahead and back, and a short walk toward the one with the most room (sides first). The game's own probe sees the
// level's walls; a prop it does not see stops the bot again, and the link is left out then (DropLink). False when the
// probe cannot be used or every way is shut.
// How far a body can go from here, at a heading (radians, the game's way: 0 north), up to `look` metres: a level line at
// knee-to-waist height (kAsideHeight). -1 when the probe cannot run.
float RoomToward(const Spot& here, float angle, float look, float height) {
    const float dx = -std::sin(angle), dy = std::cos(angle);
    const float from[3] = {here.x, here.y, here.z - kNavBody + height};
    const float to[3] = {from[0] + dx * look, from[1] + dy * look, from[2]};
    LineHit hit;
    const int met = LineProbe(from, to, kProbeLevel, &hit);
    if (met < 0) return -1.0f;
    return met ? std::sqrt((hit.x - from[0]) * (hit.x - from[0]) + (hit.y - from[1]) * (hit.y - from[1])) : look;
}

// Whether the way the body faces holds something a climb gets it onto: in the way at knee height within a step, and
// room above at the height of the highest ledge a climb takes (kVaultUp). Unknown (probe not usable): true. Over half
// the blind climbs did nothing (r441c 42 of 59, r443c 26 of 47 moved under 0.5 m): 1.2 s more face to the wall.
const float kClimbLow = 0.6f, kClimbHigh = 2.0f, kClimbLook = 1.0f, kClimbHighLook = 1.5f;
bool ClimbAhead(void* thread, uint32_t handle, const Spot& here) {
    const float angle = Call(thread, kGetPedHeading, handle).Float() * 0.0174533f;
    const float low = RoomToward(here, angle, kClimbLook, kClimbLow), high = RoomToward(here, angle, kClimbHighLook, kClimbHigh);
    if (low < 0 || high < 0) return true;
    return low < kClimbLook && high >= kClimbHighLook;
}

bool StepAside(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (LabOption("noaside")) return false;
    // The way it was going: to its next route point, else the way it faces.
    float way = Call(thread, kGetPedHeading, handle).Float() * 0.0174533f;
    if (member.routeNext < member.routeCount && BetweenFlat(here, member.routeAt[member.routeNext]) > 0.2f) {
        const Spot to = member.routeAt[member.routeNext];
        way = std::atan2(-(to.x - here.x), to.y - here.y);
    }
    const float turns[] = {1.5708f, -1.5708f, 0.7854f, -0.7854f, 2.3562f, -2.3562f};  // (sides, slant ahead, slant back)
    float bestRoom = 0, bestAngle = 0;
    for (const float turn : turns) {
        const float angle = way + turn;
        const float room = RoomToward(here, angle, kAsideLook);
        if (room < 0) return false;
        if (room > bestRoom + 0.2f) bestRoom = room, bestAngle = angle;  // (the first, the sides, wins a near tie)
    }
    if (bestRoom < kAsideLeast) return false;
    const Spot to{here.x - std::sin(bestAngle) * kAsideStep, here.y + std::cos(bestAngle) * kAsideStep, here.z};
    Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, kSlowPace, 3000);
    member.asideAt = now;
    member.lastOrder = now;
    member.holdUntil = now + kStepAsideMs, member.holdWhy = "kStepAsideMs";
    member.orderedCount = 0;
    member.legSince = member.standSince = member.moveSince = now;
    ++g.asides;
    if (g.asides <= 12 || LabOption("routelog")) {
        Log("squad: %s was stopped on its way at (%.1f, %.1f, %.1f) and steps aside %.1f m (%.1f m of room that way), then goes on point by point", member.name,
            here.x, here.y, here.z, kAsideStep, bestRoom);
    }
    return true;
}

// After a throw at a player out of sight the bot waited on the spot until its grenade went off, gun quiet, about 4 s
// in the open (review 26: Rook 1:25.5 and 2:20.6, Quinn 6:53, r594c log 597.4-601.9; 9 of 11 throws stayed, because a
// grenade 23 m off is within the walk the stay guards against). A player moves off the spot it threw from: a few
// metres to the side of the line to the grenade (never toward it), gun up at the one it threw at. Lab word
// throwstill: it waits on the spot as before.
const float kThrowShift = 3.0f, kThrowShiftLeast = 2.0f;
const unsigned long kThrowShiftAfterMs = 200;  // (the arm down first)
// (One step left it standing aiming for the rest of the stay, 2 s and more: r602c Rook film 1:40.4-1:44.0. Once the
// body has stopped it steps again, the other way first, like a player keeping its feet moving, while the stay has
// kThrowShiftLeftMs left; at most kThrowShiftsMost steps.)
const unsigned long kThrowShiftAgainMs = 900, kThrowShiftLeftMs = 900;
const int kThrowShiftsMost = 3;
bool ThrowShift(void* thread, Member& member, uint32_t handle, unsigned long now) {
    if (LabOption("throwstill")) return false;
    if (member.throwShiftFor != member.throwStayUntil) member.throwShiftFor = member.throwStayUntil, member.throwShiftCount = 0;
    if (member.throwShiftCount >= kThrowShiftsMost || member.throwStayUntil - now < kThrowShiftLeftMs) return false;
    if (member.throwShiftCount && (now - member.throwShiftAt < kThrowShiftAgainMs || Call(thread, kGetPedSpeed, handle).Float() >= kRouteStillSpeed)) return false;
    member.throwShiftAt = now;
    ++member.throwShiftCount;
    const uint32_t targetHandle = member.target == kSlots ? 0 : BridgeSlotHandle(member.target);
    if (!targetHandle) return false;
    const Spot here = Where(thread, handle);
    const float toward = std::atan2(-(member.grenadePlace.x - here.x), member.grenadePlace.y - here.y);
    const float side = member.throwShiftCount > 1 ? -member.throwShiftTurn : 1.5708f;
    const float turns[] = {side, -side, side > 0 ? 2.3562f : -2.3562f, side > 0 ? -2.3562f : 2.3562f};  // (sides first, then slant back: never toward it)
    float bestRoom = 0, bestTurn = 0;
    for (const float turn : turns) {
        const float room = RoomToward(here, toward + turn, kThrowShift + 0.5f);
        if (room > bestRoom + 0.2f) bestRoom = room, bestTurn = turn;
    }
    if (bestRoom < kThrowShiftLeast) return false;
    member.throwShiftTurn = bestTurn > 0 ? 1.5708f : -1.5708f;
    const float step = std::min(kThrowShift, bestRoom - 0.5f), bestAngle = toward + bestTurn;
    const Spot to{here.x - std::sin(bestAngle) * step, here.y + std::cos(bestAngle) * step, here.z};
    Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, 3, 1, 0.5f, 0, 1, 0);
    member.lastOrder = now;
    member.legSince = member.standSince = member.moveSince = now;
    if (++g.throwShifts <= 3 * kThrowStaysLogged)
        Log("squad: %s moves %.1f m off the spot it threw from (step %d), gun up, %.1f s until its grenade goes off", member.name, step, member.throwShiftCount,
            (float)(member.throwStayUntil - now) / 1000.0f);
    return true;
}

// Counts one more time that the bot got nowhere. True when it jumps or was put back at its spawn spot (then nothing
// else is ordered in this thought). `onRoute`: it was going along its route (a route kept from before, while it went
// another way, is not to blame).
bool Unstick(void* thread, Member& member, uint32_t handle, bool onRoute, unsigned long now) {
    ++member.stalls;
    const Spot here = Where(thread, handle);
    // The link of its route it was stopped on is blamed before anything frees the body (DropLink): a climb or a hop
    // left the route as it was, and the next one led back into the same spot (on map 40 a bot walked into a prop the
    // survey cannot see four times in half a minute).
    if (onRoute && member.routeCount) DropLink(member, here, now);
    // Wedged: it has not moved a step since the last time it got nowhere (bodies get caught beside a kerb or between
    // things, and no order or jump frees them). It is set on the nearest point of the walk map, a place where a
    // body has stood.
    if (member.asideDue) {
        member.asideDue = false;
        if (StepAside(thread, member, handle, here, now)) return true;
    }
    // Stopped again near where a hop set it a moment ago: wedged at once, not the climb and the step aside first again
    // (review 23, r536c Quinn: set on a point 1.1 m off, then 3.8 s to a step aside, 2.2 s to the next hop, 3.8 s more,
    // 14 s in all before it was put back). Lab word slowhop: the whole ladder again after each hop.
    const bool hopFailed = member.hopAt && now - member.hopAt <= kHopAgainMs && Between(here, member.hopSpot) <= kHopNear && !LabOption("slowhop");
    const bool wedged = ((member.stalls > 1 && now - member.stallAt <= kWedgedMs && Between(here, member.stallSpot) <= kWedged) || hopFailed) && !EverybodyHeld(now);
    member.stallSpot = here;
    member.stallAt = now;
    // A hop that did not help (wedged again where the last one set it down) goes farther the second time; the third
    // time the body is put back where it appeared, as below.
    if (wedged) member.hops = now - member.hopAt <= kWedgedMs && Between(here, member.hopSpot) <= kHopNear ? member.hops + 1 : 1;
    const bool farther = wedged && member.hops == 2;
    const int onto = !wedged || member.hops > 2 ? -1
                     : WalkMapPointNear(here, farther ? kHopFarther : kHopAtLeast, farther ? 2.0f * kHopWithin : kHopWithin, kHopHeight);
    if (onto >= 0) {
        const Spot to = WalkMapSpot(onto);
        // While the human looks on, a body is not moved by hand the first time: it walks to that point (away from
        // what holds it, with luck). Only when that did not help either is it set there.
        const bool watched = !farther && g.player && !HumanOutOfPlay() && Living(thread, g.player) && Call(thread, kHasPedClearLosToPed, g.player, handle).Bool();
        Log("squad: %s is wedged at (%.1f, %.1f, %.1f) and %s the walk map point %.1f m away%s", member.name, here.x, here.y, here.z,
            watched ? "walks to" : "is set on", Between(here, to), farther ? " (the last one, nearer by, did not help)" : watched ? " (the human can see it)" : "");
        ClearNow(thread, handle);
        if (watched) Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, kSlowPace, 5000);
        else SetBodyAt(thread, handle, to, (int)member.slot);
        if (watched) member.holdUntil = now + kStepAsideMs, member.holdWhy = "kStepAsideMs";
        member.orderedCount = 0;
        member.hopSpot = watched ? here : to;  // (a walk that did not get it away counts as a hop that did not help)
        member.hopAt = now;
        member.routeCount = 0;
        BeCareful(member, now);
        member.lastOrder = 0;
        member.progressAt = 0;
        // (Not "moved": that would tell the others that nobody is held. But the walk from here gets its own time
        // before it counts as standing: without that a climb was ordered a second later and cut the walk off, and
        // the body was set from one point to the next and back for a minute.)
        member.legSince = member.standSince = member.moveSince = now;
        member.stalls = 0;
        return true;
    }
    if (wedged && member.hops > 2) member.stalls = kStallsToPutBack, member.hops = 0;
    // First the game's own way over what a fighter can climb (a low wall stops a bot that only walks), later a plain
    // jump forward.
    const bool climb = member.stalls == kStallsToClimb || member.stalls == kStallsToClimb + 3;
    // (Nothing to climb ahead: a step along what stopped it at once, as a player turns from a wall. Lab word oldstuck:
    // the blind climb as before.)
    if (climb && !LabOption("oldstuck") && !ClimbAhead(thread, handle, here)) {
        ++g.climbsSkipped;
        if (g.climbsSkipped <= 60 || LabOption("routelog"))
            Log("squad: %s has nothing to climb ahead at (%.1f, %.1f, %.1f) and steps along what stopped it instead", member.name, here.x, here.y, here.z);
        if (StepAside(thread, member, handle, here, now)) return true;
    }
    if (climb || member.stalls == kStallsToJump || member.stalls == kStallsToJump + 3) {
        if (climb) Call(thread, kTaskJump, handle, true);
        else Call(thread, kTaskJumpForward, handle);
        member.lastOrder = now;
        member.holdUntil = now + kJumpTakesMs, member.holdWhy = "kJumpTakesMs";
        member.jumpFrom = here;
        member.jumpAt = now;
        member.jumpClimbs = climb;
        return true;
    }
    if (member.stalls < kStallsToPutBack) return false;
    // Stuck again where it was put back a little earlier: the body itself is frozen (r504c Rook 200 s, r507c Quinn 120 s
    // with arms spread and no gun in hand after a fall, put back again and again, freed only by death). The game's
    // knock-down resets it: a short fall, then it gets up the game's way (the lying check above asks for that).
    const bool frozen = member.putAt && now - member.putAt <= kFrozenWithinMs && Between(here, member.putSpot) <= kFrozenNear;
    if (frozen || member.putAt == 0 || LabOption("freezelog")) {
        if (++g.frozenLogs <= 30)
            Log("squad: %s is stuck at (%.1f, %.1f, %.1f)%s; body: %s%s%s%s%s, speed %.1f", member.name, here.x, here.y, here.z,
                frozen ? ", where it was put back a moment ago (frozen)" : "", Call(thread, kIsPedInAir, handle).Bool() ? "in the air " : "",
                Call(thread, kIsPedRagdoll, handle, 0).Bool() ? "ragdoll " : "", Call(thread, kIsPedGettingUp, handle).Bool() ? "getting up " : "",
                Call(thread, kIsPedVaulting, handle).Bool() ? "vaulting " : "", Call(thread, kIsPedOnFoot, handle).Bool() ? "on foot" : "not on foot",
                Call(thread, kGetPedSpeed, handle).Float());
    }
    if (frozen && !LabOption("oldfreeze")) {
        ClearNow(thread, handle);
        Call(thread, kSetPedToRagdoll, handle, kFrozenFallMs, kFrozenFallMs, 0, 0, 0, 0, 0);
        ++g.frozenFalls;
        Log("squad: %s is frozen where it was put back and is knocked down to free it (%d so far)", member.name, g.frozenFalls);
        member.putAt = 0;
        member.stalls = 0;
        member.routeCount = 0;
        member.doing = Doing::Nothing;
        member.target = kSlots;
        member.progressAt = 0;
        member.movedAt = now;
        return true;
    }
    // Whatever the body is caught in is cut off (one stood "getting up" for minutes after a knock-down). Then it is
    // put where its body appeared, or, for a body taken over from an earlier build, where any body appeared.
    ClearNow(thread, handle);
    const Spot* to = member.spawnKnown ? &member.spawnSpot : g.placeCount ? &g.places[Dice(g.placeCount)] : nullptr;
    Log("squad: %s was stuck at (%.1f, %.1f, %.1f) and is %s", member.name, here.x, here.y, here.z,
        to ? "put back where a body appeared" : "freed from what it was doing");
    if (to) SetBodyAt(thread, handle, *to, (int)member.slot), member.putSpot = *to, member.putAt = now;
    member.stalls = 0;
    member.routeCount = 0;
    member.doing = Doing::Nothing;
    member.target = kSlots;
    member.progressAt = 0;
    member.movedAt = now;
    return true;
}

// Where to explore on a map without a nav mesh: mostly new ground (a direction in which the bot sees open space that
// nobody has walked yet), else a known point of the walk map, reached along it.
void ExploreOnFoot(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    member.exploreOnTrail = false;
    member.routeCount = 0;
    int open[kLookWays], openCount = 0, fresh[kLookWays], freshCount = 0;
    // Looked at twice when nothing is open: the second time higher up (a fighter wading in water sees nothing at
    // the height of its hips, the water is in the way).
    for (int pass = 0; pass < 2 && !openCount; ++pass) {
        for (int way = 0; way < kLookWays; ++way) {
            const float angle = (float)way * 6.2831853f / kLookWays;
            const Spot end{here.x + kLookAhead * std::cos(angle), here.y + kLookAhead * std::sin(angle), here.z + (pass ? kLookHigher : 0.0f)};
            if (!Call(thread, kHasPedClearLosToSphere, handle, end.x, end.y, end.z, 0.5f).Bool()) continue;
            bool deadEnd = false;
            for (int i = 0; i < g.deadEndCount && i < kDeadEnds && !deadEnd; ++i) deadEnd = Between(g.deadEnds[i], end) <= kDeadEndNear;
            if (deadEnd) continue;
            open[openCount++] = way;
            if (!WalkMapKnows(end, kNewGround)) fresh[freshCount++] = way;
        }
    }
    if (g.looksLogged < 12) {
        ++g.looksLogged;
        Log("squad: %s looks around at (%.1f, %.1f, %.1f): %d of %d directions open, %d of them onto new ground; walk map %d point(s), %d link(s)",
            member.name, here.x, here.y, here.z, openCount, kLookWays, freshCount, WalkMapPoints(), WalkMapLinks());
    }
    // New ground first, but not always: a bot should also cross the known map to find new ground elsewhere.
    if (!(freshCount && Dice(4)) && WalkMapPoints() > 0) {
        for (int tries = 0; tries < 6; ++tries) {
            // Mostly to where a trail ends: beyond it there is likely new ground. A learning run also goes to links
            // that were only seen, to walk them.
            const uint32_t dice = Dice(1u << 16);
            const Spot goal = WalkMapSpot(g.learn && (tries & 1) ? WalkMapAnySeen(dice) : tries < 4 ? WalkMapAnyEnd(dice) : WalkMapAnyPoint(dice));
            if (Between(goal, here) < kPlaceFarEnough || !FollowTrail(thread, member, handle, here, goal, -1, now)) continue;
            member.goal = goal;
            member.exploreOnTrail = true;
            return;
        }
    }
    int way;
    if (freshCount) way = fresh[Dice((uint32_t)freshCount)];
    else if (openCount) way = open[Dice((uint32_t)openCount)];
    else way = (int)Dice(kLookWays);
    const float angle = (float)way * 6.2831853f / kLookWays;
    member.goal = {here.x + kLookAhead * std::cos(angle), here.y + kLookAhead * std::sin(angle), here.z};
    Call(thread, kTaskGoStraightToCoord, handle, member.goal.x, member.goal.y, member.goal.z, TravelPace(member, now), 20000);
}

const uint32_t kFocusDraws[] = {15, 45, 80};  // of 100 times a bot chooses where to go next, how often it is the fighting (setting "focus")
void Explore(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    const bool fresh = member.doing != Doing::Exploring;
    if (fresh) member.exploringSince = now;
    bool nowhere = !fresh && GettingNowhere(member, here, now, member.exploreByRoute);
    // A bot left standing is not waited for: a route task that found no route, or a straight run into something (a
    // desk seen over, a window seen through), which is remembered as a dead end.
    if (!fresh && !nowhere && Between(here, member.goal) > kReached && Stalled(member, member.legSince, now)) {
        if (member.exploreByRoute) RouteFailed();
        else if (!member.exploreOnTrail) g.deadEnds[g.deadEndCount++ % kDeadEnds] = member.goal;
        nowhere = true;
    }
    if (!fresh && !nowhere && Between(here, member.goal) > kReached && now - member.legSince < (member.exploreOnTrail ? kTrailLegMs : kExploreLegMs)) {
        if (member.exploreOnTrail && !FollowTrail(thread, member, handle, here, member.goal, -1, now)) member.legSince = 0;  // the way is gone
        return;
    }
    if (nowhere && Unstick(thread, member, handle, member.exploreOnTrail, now)) return;
    if (nowhere && member.exploreOnTrail && now - member.legSince < kTrailLegMs && FollowTrail(thread, member, handle, here, member.goal, -1, now)) {
        member.progressAt = member.legSince = now;  // the same goal again, point by point or round the link left out
        member.progressSpot = here;
        return;
    }
    member.exploreOnTrail = member.careful = false;
    // Where to? To where an opponent it has just killed will come from (a trick of the best); or, as often as the
    // setting "focus" says, to where the fighting is; else to one of the places it knows, or onto new ground.
    Spot drawn{};
    bool isDrawn = false;
    if (!g.learn && !LabOption("nofocus")) {
        if (member.huntSpotUntil && now < member.huntSpotUntil && Between(member.huntSpot, here) >= kPlaceFarEnough) drawn = member.huntSpot, isDrawn = true;
        else if (Dice(100) < kFocusDraws[(int)SettingsNow().focus]) isDrawn = FightPlace(here, now, &drawn);
    }
    int far[kMaxPlaces], count = 0;
    for (int i = 0; i < g.placeCount; ++i) {
        if (Between(g.places[i], here) >= kPlaceFarEnough) far[count++] = i;
    }
    member.exploreByRoute = (count || isDrawn) && !NoNavMesh() && !g.learn;
    if (member.exploreByRoute) {
        member.goal = isDrawn ? drawn : g.places[far[Dice(count)]];
        Call(thread, kTaskFollowNavMeshToCoord, handle, member.goal.x, member.goal.y, member.goal.z, TravelPace(member, now), 20000, 0.25f, 0, 0);
    } else if (isDrawn && FollowTrail(thread, member, handle, here, drawn, -1, now)) {
        member.goal = drawn;
        member.exploreOnTrail = true;
    } else {
        isDrawn = false;
        ExploreOnFoot(thread, member, handle, here, now);
    }
    if (isDrawn && g.chatty) Log("squad: %s is drawn to where the fighting is", member.name);
    if (fresh) Log("squad: %s explores (%d place(s) known)", member.name, g.placeCount);
    if (g.chatty) {
        Log("squad: %s at (%.1f, %.1f, %.1f) heads for (%.1f, %.1f, %.1f), %.0f m, by %s%s; stalls %d", member.name, here.x, here.y, here.z,
            member.goal.x, member.goal.y, member.goal.z, Between(here, member.goal),
            member.exploreByRoute ? "a nav mesh route" : member.exploreOnTrail ? "a learned route" : "a straight run",
            nowhere ? " (the last leg got nowhere)" : "", member.stalls);
    }
    member.doing = Doing::Exploring;
    member.target = kSlots;
    member.lastOrder = member.progressAt = member.legSince = now;
    member.progressSpot = here;
}


// How many bots of the member's team come before it (by slot).
int OrdinalInTeam(const Member& member, int team) {
    int ordinal = 0;
    for (int i = 0; i < g.count; ++i) {
        SlotInfo other;
        if (g.members[i].slot < member.slot && BridgeSlot(g.members[i].slot, &other) && other.team == team) ++ordinal;
    }
    return ordinal;
}

Spot SpotOf(const Place& place) {
    return {place.x, place.y, place.z};
}

// Gang Wars: the territory a bot of this team should go and stand in, where it is and how near its middle counts as
// there. A territory is wanted when it is not the team's, or when opponents are inside; else the first bot of a team
// guards one of its own. Of three bots two go for territories and one keeps hunting. -1: no territory to go for.
int TerritoryFor(void* thread, int ordinal, int team, const Spot& here, Spot* where, float* within) {
    const uint8_t* table = BridgeGlobal(kTerritoriesGlobal);
    int32_t count = 0;
    if (!table || !ReadMemory(table, &count) || count != kTerritoryCount) return -1;
    int best = -1;
    float bestAt = 0;
    bool bestWanted = false;
    for (int i = 0; i < kTerritoryCount; ++i) {
        const uint8_t* entry = table + 4 + i * kTerritoryBytes;
        int32_t there = 0, node = -1, on = 0, owner = -1, inside[3] = {};
        uint32_t blip = 0;
        if (!ReadMemory(entry + kTerritoryThere, &there) || !ReadMemory(entry + kTerritoryNode, &node) || !ReadMemory(entry + kTerritoryOn, &on) ||
            !ReadMemory(entry + kTerritoryOwner, &owner) || !ReadMemory(entry + kTerritoryInside, &inside) || !ReadMemory(entry + kTerritoryBlip, &blip)) {
            return -1;
        }
        // Only territories the mode shows on the map are fought over (a drop-off is a territory without a mark).
        if (there != 1 || on != 1 || !blip || inside[0] != 2) continue;
        const bool wanted = owner != team || inside[1 + (1 - team)] > 0;
        if (!wanted && (ordinal != 0 || bestWanted)) continue;
        Place place;
        Spot spot;
        if (NodePlace(node, &place)) {
            spot = SpotOf(place);
        } else {
            CommandResult at = Call(thread, kGetBlipCoords, blip);
            spot = {at.Float(0), at.Float(1), at.Float(2)};
        }
        if (spot.x == 0.0f && spot.y == 0.0f) continue;
        const float distance = Between(spot, here);
        if (best >= 0 && bestWanted == wanted && distance >= bestAt) continue;
        const float radius = NodeRadius(node);
        best = i, bestAt = distance, bestWanted = wanted, *where = spot;
        // (With many bots only the first few stand in it; the others stay around it, or they block each other.)
        *within = ordinal >= kTerritoryCrowd ? radius + kTerritoryRing : radius > 2.0f ? radius * 0.5f : kTerritoryHold;
    }
    return best >= 0 && (!bestWanted || ordinal % 3 != 2) ? best : -1;
}

// Gang Wars' grab round: where the team hands its bags in, and how near its middle counts as inside. False when the
// mode has no drop-off now.
bool DropOff(int team, Spot* where, float* within) {
    const uint8_t* dropOffs = BridgeGlobal(kDropOffsGlobal);
    const uint8_t* table = BridgeGlobal(kTerritoriesGlobal);
    int32_t teams = 0, count = 0, index = -1, there = 0, node = -1, owner = -1;
    if (!dropOffs || !table || !ReadMemory(dropOffs, &teams) || teams < 2 || teams > kTerritoryCount || !ReadMemory(table, &count) ||
        count != kTerritoryCount || !ReadMemory(dropOffs + 4 + team * 4, &index) || index < 0 || index >= kTerritoryCount) {
        return false;
    }
    const uint8_t* entry = table + 4 + index * kTerritoryBytes;
    Place place;
    if (!ReadMemory(entry + kTerritoryThere, &there) || there != 1 || !ReadMemory(entry + kTerritoryOwner, &owner) || owner != team ||
        !ReadMemory(entry + kTerritoryNode, &node) || !NodePlace(node, &place)) {
        return false;
    }
    const float radius = NodeRadius(node);
    *where = SpotOf(place);
    *within = radius > 2.0f * kDropOffEdge ? radius - kDropOffEdge : kDropOffEdge;
    return true;
}

// Sends the bot to the spot of a goal of its mode. True when it is there (within `within` of it, on its floor).
bool GoForGoal(void* thread, Member& member, uint32_t handle, const Spot& here, int goal, const char* what, const Spot& spot, float within,
               unsigned long now) {
    const bool fresh = member.doing != Doing::Goal || member.modeGoal != goal;
    if (fresh) {
        Log("squad: %s goes for %s (%.0f m away)", member.name, what, Between(here, spot));
        member.doing = Doing::Goal;
        member.modeGoal = goal;
        member.goalFails = 0;
        member.atGoalSince = 0;
        member.routeCount = 0;
        member.lastOrder = 0;
        member.careful = false;
        member.progressAt = 0;
        member.legSince = now;
    }
    member.target = kSlots;
    member.exploringSince = 0;
    if (BetweenFlat(here, spot) <= within && std::fabs(here.z - spot.z) <= kGoalHeight) {
        member.goalFails = 0;
        member.progressAt = 0;
        member.legSince = member.standSince = now;
        return true;
    }
    const bool route = !NoNavMesh();
    if (!fresh && (GettingNowhere(member, here, now, route) || Stalled(member, member.legSince, now))) {
        member.legSince = member.progressAt = now;
        member.progressSpot = here;
        if (++member.goalFails > kGoalFails) {
            Log("squad: %s gets nowhere on its way to %s and leaves it for a while", member.name, what);
            member.noGoalUntil = now + kGoalLeaveMs;
            member.doing = Doing::Nothing;
            return false;
        }
        if (Unstick(thread, member, handle, !route, now)) return false;
        member.lastOrder = 0;
    }
    if (route) {
        if (now - member.lastOrder < kChaseAgainMs) return false;
        Call(thread, kTaskFollowNavMeshToCoord, handle, spot.x, spot.y, spot.z, TravelPace(member, now), 20000, 0.25f, 0, 0);
        member.lastOrder = now;
    } else if (!FollowTrail(thread, member, handle, here, spot, -1, now) && now - member.lastOrder >= kChaseAgainMs) {
        // No way there is known. Only a goal close by is walked to in a straight line (from far off that led bots
        // off a quay and out of the world); else it is left until exploring has found a way.
        if (Between(here, spot) > kStraightToGoal) {
            Log("squad: %s knows no way to %s and leaves it for a while", member.name, what);
            member.noGoalUntil = now + kGoalLeaveMs;
            member.doing = Doing::Nothing;
            return false;
        }
        Call(thread, kTaskGoStraightToCoord, handle, spot.x, spot.y, spot.z, TravelPace(member, now), 20000);
        member.lastOrder = now;
    }
    return false;
}

// A whole-number global of the mode script, `otherwise` when it cannot be read.
int GlobalInt(int number, int otherwise) {
    const uint8_t* at = BridgeGlobal(number);
    int32_t value = otherwise;
    if (at) ReadMemory(at, &value);
    return value;
}

// Gang Wars' bomb round. Attackers: two of three go to the nearest site and plant; once a bomb is armed they all
// stand by it. Defenders: two of three guard the sites, shared out between them, and when a bomb is armed they all
// go and defuse it (from across a large map nobody gets there in time: the guards are who defuses). True when the
// bot is busy with that. `fightFirst`: an opponent is near or in plain sight, `seen`: one is in plain sight. A guard
// fights first. A bot with work at a site (planting, defusing) only fights opponents it sees: close by on its way
// (in three bomb rounds with 15 bots no planter got through the fights in the middle of the map), and farther off
// once it is at the site, where the work would hold it still in front of them.
bool PlayBombs(void* thread, Member& member, uint32_t handle, const Spot& here, int team, int ordinal, bool fightFirst, bool seen,
               unsigned long now) {
    const uint8_t* bombs = BridgeGlobal(kBombsGlobal);
    const bool attacker = team == GlobalInt(kAttackTeamGlobal);
    int32_t count = 0;
    if (!bombs || !ReadMemory(bombs, &count) || count != kBombCount || (!attacker && team != GlobalInt(kDefendTeamGlobal))) return false;
    Spot spots[kBombCount];
    bool known[kBombCount] = {};
    int armed = -1, nearest = -1;
    for (int i = 0; i < kBombCount; ++i) {
        const uint8_t* entry = bombs + 4 + i * kBombBytes;
        int32_t node = -1, isArmed = 0;
        Place place;
        if (!ReadMemory(entry + kBombSiteNode, &node) || !ReadMemory(entry + kBombArmed, &isArmed) || !NodePlace(node, &place)) continue;
        spots[i] = SpotOf(place);
        known[i] = true;
        if (isArmed) armed = i;
        if (nearest < 0 || Between(spots[i], here) < Between(spots[nearest], here)) nearest = i;
    }
    int bomb = armed;
    bool work = !attacker;  // an armed bomb: defenders defuse it, attackers stand by it
    if (armed < 0 && attacker) {
        if (nearest < 0 || ordinal % 3 == 2 || GlobalInt(kBombTriesGlobal, 0) <= 0) return false;
        bomb = nearest;
        // (The site it is already going for is kept: the nearer one changes as the bot walks.)
        for (int i = 0; i < kBombCount; ++i) {
            if (known[i] && member.doing == Doing::Goal && member.modeGoal == kGoalBomb + i * 2 + 1) bomb = i;
        }
        work = true;
    } else if (armed < 0) {
        if (ordinal % 3 == 2 || !known[ordinal % kBombCount]) return false;
        bomb = ordinal % kBombCount;
        work = false;
    }
    // Lab ("bombtest"): the walk and the fight are left out, so that the planting and the defusing themselves can be
    // watched: the first bot of a team with work at a site is set on it, and nobody stands by an armed bomb.
    const bool test = LabOption("bombtest");
    if (test && armed >= 0 && attacker) return false;
    if (test && work && ordinal == 0 && Between(here, spots[bomb]) > kBombReach && now - member.labSetAt >= kLabSetEveryMs) {
        member.labSetAt = now;
        Log("squad: lab: %s is set on bomb site %d", member.name, bomb);
        SetBodyAt(thread, handle, {spots[bomb].x, spots[bomb].y, spots[bomb].z + 1.0f}, (int)member.slot);
        return true;
    }
    const float fightWithin = Between(here, spots[bomb]) > kBombGuard ? kWorkFightWithin : kGoalFightWithin;
    if (!test && (work ? seen && member.lastDistance <= fightWithin : fightFirst)) return false;
    char what[40];
    snprintf(what, sizeof what, "bomb site %d to %s", bomb, !work ? "guard it" : attacker ? "plant" : "defuse");
    if (!GoForGoal(thread, member, handle, here, kGoalBomb + bomb * 2 + work, what, spots[bomb], work ? kBombReach : kBombGuard, now)) {
        member.atGoalSince = 0;  // (the work takes its time at the site: a bot that was pushed away begins again)
        return true;
    }
    if (!work) return true;
    if (!member.atGoalSince) member.atGoalSince = now;
    if (now - member.atGoalSince < (attacker ? kPlantMs : kDefuseMs)) return true;
    // (Two bots done in the same round of thoughts both told the mode script: it has not yet said "armed" then.)
    static unsigned long toldAt = 0;
    if (now - toldAt < kBombToldMs) return true;
    const uint32_t args[2] = {handle, (uint32_t)(kBombItemBase + bomb + (attacker ? 0 : kBombDefuse))};
    const uint32_t done = (uint32_t)Call(thread, kOnInteractionSucceeded).Int();
    const bool told = done && BridgeRaise(done, args, 2);
    if (told) toldAt = now;
    Log("squad: %s %s the bomb at site %d: %s", member.name, attacker ? "plants" : "defuses", bomb, told ? "done" : "the mode script could not be told");
    if (!told) member.noGoalUntil = now + kGoalLeaveMs;
    member.atGoalSince = 0;
    member.doing = Doing::Nothing;
    return told;
}

// Gang Wars' hidden target round, the defenders: two of three bots stay by their team's target (its own team knows
// who it is from the start); the target itself and the third bot fight as usual. True when the bot is busy with that.
const float kGuardWithin = 6.0f;
bool GuardTarget(void* thread, Member& member, uint32_t handle, const Spot& here, int team, int ordinal, unsigned long now) {
    if (team != GlobalInt(kDefendTeamGlobal) || GlobalInt(kAttackTeamGlobal) != 1 - team || ordinal % 3 == 2) return false;
    const int target = GlobalInt(kTargetGlobal);
    SlotInfo info;
    if (target < 0 || target >= (int)kSlots || (uint32_t)target == member.slot) return false;
    if (!BridgeSlot((uint32_t)target, &info) || !info.active || !info.alive || info.joinState != 0 || info.team != team) return false;
    GoForGoal(thread, member, handle, here, kGoalGuard + target, "its team's hidden target to guard it", Where(thread, BridgeSlotHandle((uint32_t)target)),
              kGuardWithin, now);
    return true;
}

// Gang Wars: what the mode asks of the bot now: a bag it carries is brought home, a bag on the ground is fetched, a
// territory is taken or held. That comes before opponents who are neither in sight nor near (`opponent`: it has one
// to go for); with a bag on its back only an opponent right in front of it comes first. True when the bot is busy
// with one of these.
bool PlayGoal(void* thread, Member& member, uint32_t handle, const Spot& here, bool opponent, unsigned long now) {
    if (BrainEscorts(member)) return false;  // (it stays with the human, who carries a bag: brain.inc)
    SlotInfo mine;
    if (!BridgeSlot(member.slot, &mine) || mine.team < 0 || mine.team > 1) return false;
    Spot spot;
    float within = 0;
    const int mission = GlobalInt(kMissionGlobal + kMissionKind / 4);
    const bool grab = mission >= kMissionGrab && mission <= kMissionGrabLast;
    // (Delivery: each team carries its own bag to the one drop-off of the moment; an opponent's bag picked up is the
    // mode's interception. A bag the mode script does not have the bot carry is taken off it after a while.)
    const bool delivery = mission == kMissionDelivery, bags = grab || delivery;
    const bool holds = bags && Call(thread, kGetWeaponFromHolster, handle, kBagHolster).Int() != 0;
    const bool carries = holds && (!delivery || DeliveryCarrier(member, mine.team));
    if (holds && !carries) {
        if (!member.md.strayBagSince) member.md.strayBagSince = now;
        if (now - member.md.strayBagSince >= 4000) {
            Call(thread, kRemoveWeaponFromPed, handle, kBagWeapon);
            Log("squad: %s held a bag the mode script does not have it carry; it is taken off it", member.name);
            member.md.strayBagSince = 0;
        }
    } else {
        member.md.strayBagSince = 0;
    }
    const bool fightFirst = opponent && (carries ? member.lastClear && member.lastDistance <= kCarrierFightWithin : member.lastClear || member.lastDistance <= kGoalFightWithin);
    if (fightFirst && mission != kMissionBomb) return false;
    if (carries) {
        if (delivery ? !DeliveryDropOff(&spot, &within) : !DropOff(mine.team, &spot, &within)) return false;
        if (!GoForGoal(thread, member, handle, here, kGoalDropOff, delivery ? "the drop-off with its team's bag" : "its team's drop-off with a bag", spot, within, now)) return true;
        // (The delivery drop-off is the mode's item 0, a grab drop-off its team's.)
        const uint32_t args[2] = {handle, (uint32_t)(kDropOffItemBase + (delivery ? 0 : mine.team))};
        const uint32_t handedIn = (uint32_t)Call(thread, kOnInteractionSucceeded).Int();
        const bool told = handedIn && BridgeRaise(handedIn, args, 2);
        if (told) Call(thread, kRemoveWeaponFromPed, handle, kBagWeapon);
        if (told && delivery) DeliveryHandedIn();
        Log("squad: %s hands a bag in at its team's drop-off: %s", member.name, told ? "done" : "the mode script could not be told");
        if (!told) member.noGoalUntil = now + kGoalLeaveMs;
        member.doing = Doing::Nothing;
        return told;
    }
    const int ordinal = OrdinalInTeam(member, mine.team);
    if (mission == kMissionBomb) return PlayBombs(thread, member, handle, here, mine.team, ordinal, fightFirst, opponent && member.lastClear, now);
    if (mission == kMissionTarget) return GuardTarget(thread, member, handle, here, mine.team, ordinal, now);
    GroundBag ground[kMaxBags];
    const int bagCount = bags && ordinal % 3 != 2 ? GroundBags(ground, kMaxBags) : 0;
    int nearest = -1;
    // (The bag it is already after is kept: the nearest one changes as the bot walks, and each change began a new way.)
    const bool afterBag = member.doing == Doing::Goal && member.modeGoal == kGoalBag;
    for (int i = 0; i < bagCount; ++i) {
        if (afterBag && Between(SpotOf(ground[i].at), member.routeGoal) <= kSameBag) {
            nearest = i;
            break;
        }
        if (nearest < 0 || Between(SpotOf(ground[i].at), here) < Between(SpotOf(ground[nearest].at), here)) nearest = i;
    }
    if (nearest >= 0) {
        if (!GoForGoal(thread, member, handle, here, kGoalBag, "a bag on the ground", SpotOf(ground[nearest].at), kBagReach, now)) return true;
        const bool taken = TakeBag(ground[nearest].object, BridgeBody(member.slot));
        Log("squad: %s picks a bag up: %s", member.name, taken ? "done" : "the game does not let it");
        if (!taken) member.noGoalUntil = now + kGoalLeaveMs;
        member.doing = Doing::Nothing;
        return taken;
    }
    char what[24];
    const bool turf = mission == kMissionTurf || mission == kMissionTotalTurf;
    int territory = turf ? TurfFor(thread, member, ordinal, mine.team, here, &spot, &within, now) : -1;
    if (territory < 0) territory = TerritoryFor(thread, ordinal, mine.team, here, &spot, &within);
    if (territory < 0) return false;
    snprintf(what, sizeof what, "territory %d", territory);
    if (BrainRally(thread, member, handle, here, spot, now)) return true;  // (the best gather short of it first: brain.inc)
    GoForGoal(thread, member, handle, here, territory, what, spot, within, now);
    return true;
}

// Run and Stun: a runner keeps away from a stunner that comes close (a stun and a strike would make it a stunner
// too); from farther off it shoots at the stunner like at any opponent. It runs the open way that leads most
// directly away. False: no stunner is close, or the runner is cornered and fights.
const float kRunFromWithin = 9.0f, kRunUntil = 14.0f, kRunAwayAtLeast = 0.2f;
const unsigned long kRunAgainMs = 1200;
bool RunFromStunner(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t stunner, unsigned long now) {
    const bool running = member.doing == Doing::Running && member.target == stunner;
    if (member.lastDistance > (running ? kRunUntil : kRunFromWithin)) return false;
    if (running && now - member.lastOrder < kRunAgainMs) return true;
    const Spot threat = Where(thread, BridgeSlotHandle(stunner));
    float awayX = here.x - threat.x, awayY = here.y - threat.y;
    const float length = std::sqrt(awayX * awayX + awayY * awayY);
    if (length < 0.1f) return false;
    awayX /= length, awayY /= length;
    float best = kRunAwayAtLeast;
    Spot to{};
    for (int way = 0; way < kLookWays; ++way) {
        const float angle = (float)way * 6.2831853f / kLookWays, score = std::cos(angle) * awayX + std::sin(angle) * awayY;
        if (score <= best) continue;
        const Spot end{here.x + kLookAhead * std::cos(angle), here.y + kLookAhead * std::sin(angle), here.z};
        if (!Call(thread, kHasPedClearLosToSphere, handle, end.x, end.y, end.z, 0.5f).Bool()) continue;
        best = score;
        to = end;
    }
    if (best <= kRunAwayAtLeast) {
        if (running) Log("squad: %s is cornered by the stunner in slot %u and fights", member.name, (unsigned)stunner);
        return false;
    }
    if (!running) Log("squad: %s runs from the stunner in slot %u (%.0f m away)", member.name, (unsigned)stunner, member.lastDistance);
    Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, MindOn() && !LabOption("nosprint") ? 4 : 3, 20000);
    member.doing = Doing::Running;
    member.target = stunner;
    member.lastOrder = now;
    member.routeCount = 0;
    member.exploringSince = 0;
    return true;
}

// The game only keeps the map loaded around the human player (and, not reliably with many bots, around bodies with
// the load flag of NewBody). Where it is not loaded there is no floor: a body set there by the game at a round start
// falls without end, and the game throws a body away that fell far enough, which a match's end does not survive
// (seen 2026-11-29: a whole team fell at a round start on the docks, the game crashed when the match ended).
// So: a body that drops with nothing under it, or that the game holds frozen for a floor that does not come, is set
// on the nearest place where bodies appear that has floor now. True when the body was moved.
bool HasFloor(const Spot& at) {
    float ground = 0;
    const int found = GroundUnder(at.x, at.y, at.z + kProbeFrom, &ground);
    return found < 0 || (found > 0 && ground > at.z - kFloorWithin);
}

// The lab player to `at` (on its ground), what it was doing dropped (the learning tour, the survey): only in a game the
// lab started (lab.h LabGame). False when it was not moved.
bool MoveLabPlayer(void* thread, const Spot& at) {
    if (!LabGame() || !g.player) return false;
    Call(thread, kClearPedTasksImmediately, g.player);
    SetBodyAt(thread, g.player, {at.x, at.y, at.z + 0.5f}, 0);
    return true;
}

// Lab aid with learn: the game keeps a map's floor loaded only near the human, so on a big map the exploring bots
// that get far from the standing lab player stand frozen and learn nothing (55th Battalion HQ, 2026-12-01: 11 points
// in 5 minutes). Every kTourMs the lab player is moved to the place farthest from where it has been, of the places
// where bodies appeared and the walk map's points; frozen bots are then set on a place with floor near it (Floored),
// and the bots explore the ground around it.
void LearnTour(void* thread, unsigned long now) {
    if (!g.learn || !g.player || !Living(thread, g.player)) return;
    const Spot here = Where(thread, g.player);
    if (!g.tourAt) {
        g.tourAt = now;
        g.tourBeen[0] = here;
        g.tourBeenCount = 1;
        return;
    }
    if (now - g.tourAt < kTourMs) return;
    g.tourAt = now;
    // The candidate farthest from every place been at (the place just left counts too).
    auto farness = [&](const Spot& at) {
        float nearest = BetweenFlat(at, here);
        for (int i = 0; i < g.tourBeenCount; ++i) nearest = std::min(nearest, BetweenFlat(at, g.tourBeen[i]));
        return nearest;
    };
    Spot best{};
    float bestFar = 0.0f;
    for (int i = 0; i < g.placeCount; ++i) {
        const float far = farness(g.places[i]);
        if (far > bestFar) bestFar = far, best = g.places[i];
    }
    const int points = WalkMapPoints(), step = points > 400 ? points / 400 : 1;
    for (int i = 0; i < points; i += step) {
        const Spot at = WalkMapSpot(i);
        const float far = TakenOut(at) ? 0.0f : farness(at);
        if (far > bestFar) bestFar = far, best = at;
    }
    if (bestFar < 15.0f) return;  // (all known ground is near places been at already)
    if (!MoveLabPlayer(thread, best)) return;
    g.tourBeen[g.tourBeenCount < kTourMemory ? g.tourBeenCount++ : g.tourStops % kTourMemory] = best;
    ++g.tourStops;
    Log("squad: lab: learning tour stop %d: the lab player is moved to (%.1f, %.1f, %.1f), %.0f m from every place it has been (%d point(s) known)",
        g.tourStops, best.x, best.y, best.z, bestFar, points);
}

// Whether the level has floor under a dropping body, by the game's own line probe (the one cover and steps use):
// the ground probe of the mode script found none for bodies that were only jumping down a storey on map 42 (r398c:
// 7 bodies set on one spawn place on a roof, where three of them then stood for minutes). -1 when it cannot run.
const float kFloorDeep = 30.0f;  // a body over floor no deeper than this under it is dropping onto it, not out of the map
int FloorBelow(const Spot& at) {
    const float from[3] = {at.x, at.y, at.z + kProbeFrom}, to[3] = {at.x, at.y, at.z - kFloorDeep};
    LineHit hit;
    return LineProbe(from, to, kProbeLevel, &hit);
}

bool EndStuckBody(void* thread, Member& member, uint32_t handle, int tries, const char* how);
bool Floored(void* thread, Member& member, uint32_t handle, unsigned long now) {
    const Spot at = Where(thread, handle);
    const float before = member.height;  // (where it stood at its last thought)
    // The game is asked for the map's floor around every bot each time it thinks, the way the mode script asks for
    // it around a player it sets somewhere (lab file MP3Kex.nocoll: not asked, to compare).
    if (g.askFloor) Call(thread, kRequestCollisionAtCoord, at.x, at.y, at.z);
    const bool dropped = member.heightAt && now - member.heightAt < kDropSeenMs && at.z < member.height - kDropStep;
    member.height = at.z;
    member.heightAt = now;
    float lowest = member.spawnKnown ? member.spawnSpot.z : at.z, ground = 0;
    for (int i = 0; i < g.placeCount; ++i) lowest = g.places[i].z < lowest ? g.places[i].z : lowest;
    const bool waiting = Call(thread, kIsPedWaitingForWorldCollision, handle).Bool();
    const bool oldFall = LabOption("oldfall");
    if (!waiting) member.waitingSince = 0;
    else if (!member.waitingSince) member.waitingSince = now;
    const char* why = at.z < lowest - kFellBelow ? "fell out of the world"
                      : dropped && GroundUnder(at.x, at.y, at.z + kProbeFrom, &ground) == 0 && (oldFall || FloorBelow(at) == 0)
                          ? "falls where the map has no floor"
                      : waiting && now - member.waitingSince >= kNoFloorWaitMs ? "is frozen where the map's floor does not come" : nullptr;
    if (!why) return false;
    // A point of the walk map near where it stood before it dropped (a place bodies have walked from, not a spawn place
    // that may be a pocket nobody walks out of); else the nearest place with floor. A body that waits frozen is only
    // moved when there is one.
    // (A hole in the map's floor: the walked place right at its edge took the body straight back in, and so did every
    // route over it. r578c Rook fell 4 times in 15 s at (33,-41) and then hung, set on, at a spawn place until his body
    // was ended; Vega 5 times at (37,-46). The body is set on a walked place kFallAway from the hole at least, and the
    // walk map's and nav mesh's links over it are shut a while. Lab word oldhole: as before.)
    const bool hole = dropped && !oldFall && !LabOption("oldhole") && std::strcmp(why, "falls where the map has no floor") == 0;
    if (hole) {
        const Spot edge{at.x, at.y, before};
        const int shut = WalkMapShutNear(edge, kHoleShut, kHoleShutMs) + NavShutNear(edge, kHoleShut, now, kHoleShutMs);
        if (++g.holesShut <= kHolesLogged) Log("squad: %s fell through a hole in the map's floor at (%.1f, %.1f, %.1f): %d way(s) over it shut for %lu s", member.name, at.x, at.y, before, shut, kHoleShutMs / 1000);
        g.holes[g.holesShut % kHolesKept] = edge;
        g.holesUntil[g.holesShut % kHolesKept] = now + kHoleShutMs;
        // (Set back near a hole, a body fell again within 2 s and then hung where it was set until it was ended, 25 to
        // 30 s out of play: r581c Ossian and Rook at (28-38, -38..-46), r583c Sable 3 falls and Vega 3 falls in 3 s, the
        // walked places there lie below the floor's edge. A second fall soon after the first ends the body, as a
        // player's fall out of the world would, and it comes back where bodies appear; walked places near any hole
        // kept are passed over.)
        const bool again = member.fellAt && now - member.fellAt < kFallAgainMs;
        member.fellAt = again ? 0 : now;
        if (again) return EndStuckBody(thread, member, handle, 2, "falls through the map's floor again");
    }
    Spot avoid[kHolesKept];
    int avoidCount = 0;
    for (int i = 0; hole && i < kHolesKept; ++i)
        if (now < g.holesUntil[i]) avoid[avoidCount++] = g.holes[i];
    const Spot* to = nullptr;
    const int walked = dropped && !oldFall ? WalkMapPointNear(Spot{at.x, at.y, before}, hole ? kFallAway : 0.0f, kFallBackWithin, kHopHeight, avoid, avoidCount, kFallAway) : -1;
    const Spot walkedTo = WalkMapSpot(walked);
    if (walked >= 0) {
        to = &walkedTo;
    } else {
        for (int i = 0; i < g.placeCount; ++i) {
            if (Between(g.places[i], at) < kSamePlace || !HasFloor(g.places[i])) continue;
            if (!to || BetweenFlat(g.places[i], at) < BetweenFlat(*to, at)) to = &g.places[i];
        }
    }
    if (!to && !waiting) to = member.spawnKnown ? &member.spawnSpot : g.placeCount ? &g.places[Dice(g.placeCount)] : nullptr;
    if (!to) return false;
    Log("squad: %s %s at (%.1f, %.1f, %.1f) and is set on (%.1f, %.1f, %.1f), %s", member.name, why, at.x, at.y, at.z, to->x, to->y, to->z,
        walked >= 0 ? "a walked place near where it stood" : "where bodies appear and the map has floor");
    ClearNow(thread, handle);
    SetBodyAt(thread, handle, *to, (int)member.slot);
    member.routeCount = 0;
    member.doing = Doing::Nothing;
    member.target = kSlots;
    member.progressAt = 0;
    member.waitingSince = member.heightAt = 0;
    member.standSince = member.movedAt = now;
    return true;
}

// A body no try frees: r576c Marlowe (log 481-512, film 5:00-5:24) hung at one place through hang tries 17 to 28, each
// "on its feet again" and then hung again, rifle down, speed 0, and was shot dead there 7 hits later; in r507c and r512c
// only death freed such a body. Past kStuckTriesMost tries at one place its body is ended, as a fall would end it, and
// it comes back where bodies appear. Lab word keepfrozen: the tries go on as before.
// (Nine tries were 22 s: r589cx Rook (film 0:34-0:57, log 221-244) stood arms spread on a post after a vault, 1.5 m
// up, 24 s in plain view before his body was ended; he was back running 5.5 s after. Five tries are about 10 s.)
const int kHangTriesMost = 5, kFrozenTriesMost = 3;
const unsigned long kDyingMostMs = 10000;
bool EndStuckBody(void* thread, Member& member, uint32_t handle, int tries, const char* how) {
    if (LabOption("keepfrozen")) return false;
    const int health = Call(thread, kGetPedHealth, handle).Int();
    Log("squad: %s %s after %d tries and is past freeing: its body is ended so that it comes back (health %d)", member.name, how, tries, health);
    ++g.stuckBodiesEnded;
    ClearNow(thread, handle);
    Call(thread, kApplyDamageToPed, handle, std::max(health, 1), 0);
    member.airTries = member.frozenTries = 0;
    member.airSince = member.frozenAt = 0;
    member.holdUntil = 0;
    return true;
}

// A body the game holds "in the air" while it does not move: set on the floor after a fall (Floored) or carried over a
// rail by hand (NavVault), it keeps its falling pose, arms spread and no gun in hand, and walks nowhere until it dies
// (r504c Rook 200 s, r507c Quinn 120 s, r512c Vega: "body: in the air on foot, speed 0.0" at every stuck check; a
// knock-down did not free it). Tries in turn, kHangTryMs apart, each logged: a drop from a little above where it stands
// (the game's own landing), the game's jump, a knock-down. Lab word oldhang: as before.
const unsigned long kHangMs = 1500, kHangTryMs = 1500, kHangForgetMs = 15000;
const float kHangStill = 0.1f, kHangDrop = 0.6f, kHangLeft = 2.0f;
bool Hangs(void* thread, Member& member, uint32_t handle, unsigned long now) {
    if (LabOption("oldhang") || member.carryUntil || member.tk.diveStep != 0 || !Call(thread, kIsPedInAir, handle).Bool() ||
        Call(thread, kGetPedSpeed, handle).Float() >= kHangStill) {
        if (member.airSince && member.airTries) {
            Log("squad: %s is on its feet again after %d try(s) (%.1f s held in the air)", member.name, member.airTries, (float)(now - member.airSince) / 1000.0f);
        }
        member.airSince = 0;
        // (r519c: Marlowe, stood up after lying 10 s, hung at one place four times in 9 s, each time "on its feet again"
        // after the first kind of try, which was all it ever got. Tries are kept while it stays at the place a while;
        // the next hang there takes the next kind. Lab word hangreset: as before.)
        if (member.airTries && (LabOption("hangreset") || now - member.hangAt >= kHangForgetMs || Between(Where(thread, handle), member.hangSpot) > kHangLeft)) {
            member.airTries = 0;
        }
        return false;
    }
    if (!member.airSince) member.airSince = now;
    if (now - member.airSince < kHangMs || (member.hangAt >= member.airSince && now - member.hangAt < kHangTryMs)) return false;
    const Spot at = Where(thread, handle);
    member.hangSpot = at, member.hangAt = now;
    if (member.airTries >= kHangTriesMost && EndStuckBody(thread, member, handle, member.airTries, "hangs in the air")) return true;
    const int kind = member.airTries++ % 3;
    ClearNow(thread, handle);
    if (kind == 0) PlaceBody(thread, handle, at.x, at.y, at.z + kHangDrop);
    else if (kind == 1) Call(thread, kTaskJump, handle, true);
    else Call(thread, kSetPedToRagdoll, handle, kFrozenFallMs, kFrozenFallMs, 0, 0, 0, 0, 0);
    ++g.hangTries;
    Log("squad: %s hangs in the air at (%.1f, %.1f, %.1f) for %.1f s without moving; try %d: %s", member.name, at.x, at.y, at.z,
        (float)(now - member.airSince) / 1000.0f, member.airTries, kind == 0 ? "a drop from a little above" : kind == 1 ? "the game's jump" : "a knock-down");
    member.routeCount = 0;
    member.lastOrder = 0;
    member.progressAt = 0;
    member.holdUntil = now + 600, member.holdWhy = "kHangTry";
    return true;
}

// A body that takes no orders in a fight: r571c Rook stood 21.8 s with its arms spread and no gun in hand, on strafe
// and evade legs that went nowhere, hit again and again, never firing (film 1:02-1:24, log 248.5-271), right after
// "on its feet again" from a hang: no longer "in the air", so Hangs left it, and the stuck check leaves a fighting bot
// alone. After kFrozenStillMs on fight legs without a step it tries, kFrozenTryMs apart: its tasks cleared and its gun
// put in its hand again, then a knock-down (the lying check stands it up). Lab word oldfrozen: as before.
const unsigned long kFrozenStillMs = 4000, kFrozenTryMs = 2000, kFrozenForgetMs = 20000;
const int kFrozenLogged = 20;
bool Frozen(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (member.frozenTries && (Between(here, member.frozenSpot) > kHangLeft || now - member.frozenAt >= kFrozenForgetMs)) {
        if (Between(here, member.frozenSpot) > kHangLeft && g.stillTries <= kFrozenLogged)
            Log("squad: %s moves again after %d try(s) to free it (%.1f s)", member.name, member.frozenTries, (float)(now - member.frozenAt) / 1000.0f);
        member.frozenTries = 0;
    }
    const bool onLegs = member.doing == Doing::Shooting && member.mi.leg == kLegMove;
    if (!onLegs || LabOption("oldfrozen") || !member.stillSince || now - member.stillSince < kFrozenStillMs || EverybodyHeld(now) || member.tk.coverPose ||
        member.tk.diveStep != 0 || member.carryUntil || (member.frozenAt && now - member.frozenAt < kFrozenTryMs)) {
        return false;
    }
    if (member.frozenTries >= kFrozenTriesMost && EndStuckBody(thread, member, handle, member.frozenTries, "takes no orders on its fight legs")) return true;
    const int kind = member.frozenTries++ % 2;
    member.frozenAt = now, member.frozenSpot = here;
    ClearNow(thread, handle);
    if (kind == 0 && member.weapon) Call(thread, kGiveWeaponToPedHand, handle, member.weapon->hash, kStartAmmo, 0);
    else if (kind == 1) Call(thread, kSetPedToRagdoll, handle, kFrozenFallMs, kFrozenFallMs, 0, 0, 0, 0, 0);
    if (++g.stillTries <= kFrozenLogged)
        Log("squad: %s takes no orders on its fight legs: no step in %.1f s; try %d: %s", member.name, (float)(now - member.stillSince) / 1000.0f,
            member.frozenTries, kind == 0 ? "its tasks cleared and its gun in its hand again" : "a knock-down");
    member.mi.legUntil = 0;
    member.lastOrder = 0;
    member.holdUntil = now + 600, member.holdWhy = "kFrozenTry";
    return true;
}

// A body past healing: below kHealthNone (at it the game still holds a live body; see Recover). Lab word oldfloor: at it too.
bool Gone(int health) {
    return health < kHealthNone || (health == kHealthNone && LabOption("oldfloor"));
}

// Health as a part of full: 1 = unhurt, 0 = about to go down.
float Well(int health) {
    return std::min(1.0f, std::max(0.0f, (float)(health - kHealthNone) / (float)(kFullHealth - kHealthNone)));
}

// The bot's health comes back the way a player's does (see kRecoverAfterMs). Should the game turn out to do that
// for a bot's body by itself, this notices (health that rose without us) and stops for the match.
void Recover(void* thread, Member& member, uint32_t handle, unsigned long now) {
    const int health = Call(thread, kGetPedHealth, handle).Int();
    // (A small rise only: a body that becomes Max or Passos is given its health in one go by the mode script.)
    if (member.health && health > member.health && health - member.health <= 40 && !member.special && !g.gameRecovers) {
        g.gameRecovers = true;
        Log("squad: the game gives a bot's health back by itself (%s: %d to %d); the plugin leaves that to the game", member.name, member.health, health);
    }
    if (!member.health || health < member.health) member.hurtAt = now, member.recoverOwed = 0;
    member.health = health;
    const unsigned long since = member.recoverAt ? std::min(now - member.recoverAt, 1000UL) : 0;
    member.recoverAt = now;
    // (How soon and how fast goes with what it carries, as a player's does: its weight class and items, toolkit.inc.)
    // (A body the game holds at exactly kHealthNone is alive: r523c's followed bots stood, ran and fought at 100 for 60 s
    // in all, Quinn 30 s with a painkiller in its pocket, and neither this nor Painkiller ever looked at them. Lab word
    // oldfloor: as before.)
    if (!g.recover || g.gameRecovers || member.special || health >= kFullHealth || Gone(health) || now - member.hurtAt < member.tk.regenDelay) return;
    member.recoverOwed += member.tk.regenRate * (float)since / 1000.0f;
    const int more = (int)member.recoverOwed;
    if (more <= 0) return;
    member.recoverOwed -= (float)more;
    member.health = std::min(health + more, kFullHealth);
    Call(thread, kSetPedHealth, handle, member.health, 0);
}

// A place near the bot that the opponent cannot see and that does not lie past them: one of the places where
// bodies appear (the match's spawn points, learned as it is played). False when there is none.
bool HidingPlace(void* thread, const Spot& here, uint32_t threatHandle, const Spot& threat, Spot* to) {
    float best = kBackOffFar;
    bool found = false;
    for (int i = 0; i < g.placeCount; ++i) {
        const Spot& place = g.places[i];
        const float away = Between(here, place);
        if (away < kBackOffNear || away >= best || std::fabs(place.z - here.z) > kOtherFloor) continue;
        if (Between(place, threat) < away) continue;  // (nearer to them than to us: the way there leads past them)
        if (Call(thread, kHasPedClearLosToSphere, threatHandle, place.x, place.y, place.z, 0.5f).Bool()) continue;
        best = away, *to = place, found = true;
    }
    return found;
}

// How a shoot-out with this opponent looks: the bot's health against theirs, and who has company. Below zero the
// opponent is ahead.
float Odds(const Member& member, int theirHealth) {
    return Well(member.health) - Well(theirHealth) + kOddsPerBody * (float)(member.friendsNear - (member.foesSeen - 1));
}

void EndBackOff(Member& member, const char* why) {
    Log("squad: %s comes back from backing off (%s; health %d)", member.name, why, member.health);
    member.backOffUntil = 0;
    member.doing = Doing::Nothing;
    member.modeGoal = -1;
    member.routeCount = 0;
    member.lastOrder = 0;
}

// Judging a fight: see kBackOffBelow. `target` is the opponent ChooseTarget picked (kSlots: none). True while the
// bot is backing off; its fight is then left alone.
bool BackOff(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    if (member.backOffUntil) {
        if (member.doing != Doing::Goal || member.modeGoal != kGoalBackOff) {  // (something else took over: a goal of the mode, a new body)
            member.backOffUntil = 0;
            return false;
        }
        if (now >= member.backOffUntil) return EndBackOff(member, "long enough"), false;
        if (Well(member.health) >= kBackOffWell) return EndBackOff(member, "well again"), false;
        if (target != kSlots && member.lastDistance <= kBackOffFrom) return EndBackOff(member, "an opponent is upon it"), false;
        const unsigned long pause = member.noGoalUntil;  // (a way that fails here says nothing about the mode's goals)
        const bool there = GoForGoal(thread, member, handle, here, kGoalBackOff, "a place out of sight", member.backOffTo, kBackOffThere, now);
        member.noGoalUntil = pause;
        // There: it waits, and fights whoever comes into its sight.
        if (there && target != kSlots && member.lastClear) return EndBackOff(member, "an opponent has found it"), false;
        if (!there && member.doing != Doing::Goal) return EndBackOff(member, "no way to its place"), false;
        return true;
    }
    if (target == kSlots || now < member.backOffNotBefore || !member.lastClear || member.lastDistance < kBackOffFrom) return false;
    if (member.special || g.runAndStun || LabOption("nobackoff") || Well(member.health) >= kBackOffBelow) return false;
    const uint32_t targetHandle = BridgeSlotHandle(target);
    const int theirHealth = Call(thread, kGetPedHealth, targetHandle).Int();
    const float odds = Odds(member, theirHealth);
    if (odds >= kBackOffOdds) return false;
    // Decided once for this fight.
    member.backOffNotBefore = now + kBackOffEveryMs;
    // A sore bot (a score to settle) presses on, but only in a fight it could still win: blind review 1 (r389c) saw a
    // bot at a third of its health run into the open at its killer and die at once.
    if (BanterTemper(member.slot, now).hurry > 1.0f && odds >= kBackOffOdds - kSoreOdds) {
        Log("squad: %s is losing to the player in slot %u (health %d against %d) and is too sore to back off", member.name, (unsigned)target,
            member.health, theirHealth);
        return false;
    }
    if (Dice(100) * 100 >= member.skill->backOffNerve * member.traits->nerve) return false;
    Spot to{};
    if (!HidingPlace(thread, here, targetHandle, Where(thread, targetHandle), &to)) {
        Log("squad: %s is losing to the player in slot %u (health %d against %d) and has nowhere to back off to", member.name, (unsigned)target,
            member.health, theirHealth);
        return false;
    }
    Log("squad: %s backs off from the player in slot %u (health %d against %d, %d opponent(s) in sight, %d team mate(s) near) to (%.1f, %.1f, %.1f), %.0f m away",
        member.name, (unsigned)target, member.health, theirHealth, member.foesSeen, member.friendsNear, to.x, to.y, to.z, Between(here, to));
    member.backOffUntil = now + kBackOffMs;
    member.backOffTo = to;
    member.backOffFrom = target;
    ToolkitSmoke(thread, member, handle, here, now);
    BrainSay(member, "Hurt, falling back!", false, now);
    FallBackPartner(member, to, target, now);  // (its partner covers it: brain.inc)
    const unsigned long pause = member.noGoalUntil;
    GoForGoal(thread, member, handle, here, kGoalBackOff, "a place out of sight", to, kBackOffThere, now);
    member.noGoalUntil = pause;
    return true;
}

Member* MemberIn(uint32_t slot) {
    for (int i = 0; i < g.count; ++i) {
        if (g.members[i].slot == slot) return &g.members[i];
    }
    return nullptr;
}

int TeamOf(uint32_t slot) {
    SlotInfo info;
    return BridgeSlot(slot, &info) && info.active ? info.team : -1;
}

// Painkillers, as the mode script gives them to a player: none at the start of a life when health comes back by
// itself (one can then be had from a fallen fighter: Loot), kPillsAtStart when it does not. A bot takes
// one the way Rockstar's own bot script does: when its health is below kPillBelow.
const int kPillsHeld = 1, kPillsHeldWithBottle = 3, kPillBelow = 200;
const unsigned long kPillAfterMs = 700;
void Painkiller(void* thread, Member& member, uint32_t handle, unsigned long now) {
    if (member.pills <= 0 || member.special || Gone(member.health) || member.health >= kPillBelow || now - member.hurtAt < kPillAfterMs) return;
    --member.pills;
    Log("squad: %s takes a painkiller (health %d; %d left)", member.name, member.health, member.pills);
    SpecEvent(member, "took a painkiller");
    member.health = kFullHealth;
    Call(thread, kSetPedHealth, handle, kFullHealth, 0);
}

// A bot without an opponent goes to where a fighter fell a short while ago and takes the painkiller they left, when
// it has room for one. A scavenger goes a long way for it.
const float kLootReach = 2.0f, kLootNear = 15.0f, kLootFar = 35.0f;
const unsigned long kLootWithinMs = 45000, kLootAgainMs = 20000, kLootAfterHitMs = 4000, kLootStuckMs = 30000;
bool Loot(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    const bool after = member.doing == Doing::Goal && member.modeGoal == kGoalLoot;
    int nearest = -1;
    const int holds = member.tk.items & kItemPills ? kPillsHeldWithBottle : kPillsHeld;  // (the pill bottle item: toolkit.inc)
    // (Not under fire: blind review 2, r393c, saw a bot loot a body while it was being shot, and die.)
    const bool shotAt = member.dm.hitAt && now - member.dm.hitAt < kLootAfterHitMs;
    if (!LabOption("noloot") && !member.special && member.pills < holds && now >= member.lootNotBefore && !shotAt) {
        float best = PersonaOf(member) == Persona::Scavenger ? kLootFar : kLootNear;
        for (int i = 0; i < kFallenKept; ++i) {
            const Squad::Fallen& one = g.fallen[i];
            if (!one.when || one.looted || now - one.when > kLootWithinMs || std::fabs(one.at.z - here.z) > kOtherFloor) continue;
            const float away = Between(here, one.at);
            if (away < best) best = away, nearest = i;
        }
    }
    if (nearest < 0) {
        if (after) member.doing = Doing::Nothing;
        return false;
    }
    const unsigned long pause = member.noGoalUntil;  // (a way that fails here says nothing about the mode's goals)
    const bool there = GoForGoal(thread, member, handle, here, kGoalLoot, "what a fallen fighter left behind", g.fallen[nearest].at, kLootReach, now);
    member.noGoalUntil = pause;
    if (!there) {
        if (member.doing != Doing::Goal) member.lootNotBefore = now + kLootAgainMs;
        return member.doing == Doing::Goal;
    }
    g.fallen[nearest].looted = true;
    ++member.pills;
    ToolkitAdrenaline(member, kAdrenalineLoot);
    Call(thread, kAddAmmoToPed, handle, member.weapon->hash, kStartAmmo / 2, 0);
    Log("squad: %s takes a painkiller and bullets from where a fighter fell", member.name);
    SpecEvent(member, "looted a body (painkiller, bullets)");
    member.doing = Doing::Nothing;
    return false;
}

// Teamwork (the setting, from the third skill up; a team player always): the bots of a team work in pairs, in the
// order they stand in it: the first with the second, and so on. The second of a pair stays with the first; the
// first of the first pair stays with the human player when that one is on its team. A bot that sees nobody goes for
// the opponent its partner is fighting, and for a while after its partner fell, for the one who did it. The two
// best skills also come to the fight of any team mate near enough to hear the call.
const float kFollowNear = 6.0f, kFollowFar = 15.0f, kCallWithin = 40.0f;
const unsigned long kFollowAgainMs = 15000, kAvengeMs = 20000, kAvengerMs = 45000;
bool Teamwork(const Member& member) {
    if (LabOption("noteamwork")) return false;
    return PersonaOf(member) == Persona::TeamPlayer || (SettingsNow().teamwork && member.skill - kSkills >= 2);
}

Member* Partner(const Member& member, int team) {
    const int wanted = OrdinalInTeam(member, team) ^ 1;
    for (int i = 0; i < g.count; ++i) {
        Member& other = g.members[i];
        if (&other != &member && TeamOf(other.slot) == team && OrdinalInTeam(other, team) == wanted) return &other;
    }
    return nullptr;
}

// Whom it stays with, and where they are. False: nobody (no team, the first of a pair without the human, a partner
// that is down).
bool LeadSpot(void* thread, const Member& member, Spot* where) {
    if (BrainLead(thread, member, where)) return true;  // (escorting the human with a bag: brain.inc)
    const int team = TeamOf(member.slot);
    if (team < 0 || (g.openSeason && team == 0)) return false;
    const int ordinal = OrdinalInTeam(member, team);
    if (ordinal & 1) {
        const Member* lead = Partner(member, team);
        if (!lead || lead->step != Step::Fighting || lead->hurt) return false;
        *where = lead->at;
        return true;
    }
    if (ordinal != 0 || TeamOf(0) != team || !g.player || !Living(thread, g.player)) return false;
    *where = Where(thread, g.player);
    return true;
}

bool Follow(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Spot lead{};
    const bool wanted = Teamwork(member) && now >= member.followNotBefore && LeadSpot(thread, member, &lead);
    const float away = wanted ? Between(here, lead) : 0;
    const float near = BrainEscorts(member) ? 3.5f : kFollowNear, far = BrainEscorts(member) ? 7.0f : kFollowFar;
    if (!wanted || away <= (member.following ? near : far)) {
        if (member.following) member.following = false, member.doing = Doing::Nothing;
        return false;
    }
    member.following = true;
    const unsigned long pause = member.noGoalUntil;
    const bool there = GoForGoal(thread, member, handle, here, kGoalPartner, "the one it stays with", lead, near, now);
    member.noGoalUntil = pause;
    if (there || member.doing != Doing::Goal) {
        member.following = false;
        if (!there) member.followNotBefore = now + kFollowAgainMs;
        member.doing = Doing::Nothing;
        return false;
    }
    return true;
}

// The opponent a team mate is fighting that this bot would come for: its partner's, or (the two best skills) that
// of any bot of its team within calling distance. kSlots: none.
uint32_t Called(const Member& member, int team, const Spot& here) {
    if (team < 0 || (g.openSeason && team == 0) || !Teamwork(member)) return kSlots;
    const uint32_t play = BrainCalled(member, team);  // (a play of its team's commander, or the human's target: brain.inc)
    if (play != kSlots) return play;
    const Member* partner = Partner(member, team);
    if (partner && partner->step == Step::Fighting && partner->target != kSlots && partner->lastClear) return partner->target;
    if (member.skill - kSkills < kSkillCount - 2) return kSlots;
    for (int i = 0; i < g.count; ++i) {
        const Member& mate = g.members[i];
        if (&mate == &member || mate.step != Step::Fighting || mate.target == kSlots || !mate.lastClear || TeamOf(mate.slot) != team) continue;
        if (Between(mate.at, here) <= (member.tk.items & kItemWalkie ? 2.0f : 1.0f) * kCallWithin) return mate.target;  // (a walkie-talkie: twice as far)
    }
    return kSlots;
}

// Who leads the score among the others (a duelist goes for that one), once somebody has kLeaderKills. kSlots: nobody.
const int kLeaderKills = 3;
uint32_t Leader(uint32_t notSlot, int team) {
    uint32_t leader = kSlots;
    int most = kLeaderKills - 1;
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        if (slot == notSlot || !g.tallied[slot] || g.kills[slot] <= most || (team >= 0 && TeamOf(slot) == team)) continue;
        most = g.kills[slot], leader = slot;
    }
    return leader;
}

// An anchor without an opponent: it goes to one of the places it knows and holds it for a while, then another.
const unsigned long kHoldMs = 35000, kHoldAgainMs = 20000;
const float kObjectiveFights = 8.0f;  // an objective player on its way to a goal fights an opponent only from this near
const float kHoldWithin = 2.5f;
bool Hold(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (PersonaOf(member) != Persona::Anchor || member.traits != &kTraits[(int)Persona::Anchor] || g.learn || g.placeCount < 2 || now < member.anchorNotBefore) return false;
    if (!member.anchorUntil || now >= member.anchorUntil) {
        member.anchorUntil = 0;
        for (int tries = 0; tries < 4 && !member.anchorUntil; ++tries) {
            const Spot& place = g.places[Dice((uint32_t)g.placeCount)];
            if (Between(place, here) < kPlaceFarEnough) continue;
            member.anchorAt = place;
            member.anchorUntil = now + kHoldMs;
        }
        if (!member.anchorUntil) return false;
    }
    const unsigned long pause = member.noGoalUntil;
    const bool there = GoForGoal(thread, member, handle, here, kGoalHold, "a place to hold", member.anchorAt, kHoldWithin, now);
    member.noGoalUntil = pause;
    if (!there && member.doing != Doing::Goal) {
        member.anchorUntil = 0;
        member.anchorNotBefore = now + kHoldAgainMs;
        return false;
    }
    return true;
}

const float kFlankFrom = 12.0f, kFlankWide = 8.0f;
bool Flanks(const Member& member, uint32_t target) {
    if (LabOption("noflank")) return false;
    if (BrainFlanks(member, target)) return true;  // (its judgement, play or role: brain.inc)
    if (PersonaOf(member) == Persona::Flanker && member.traits != &kTraits[0]) return true;
    if (!Teamwork(member) || member.skill - kSkills < kSkillCount - 2) return false;
    for (int i = 0; i < g.count; ++i) {
        const Member& mate = g.members[i];
        if (&mate != &member && mate.step == Step::Fighting && mate.target == target && mate.doing == Doing::Shooting && TeamOf(mate.slot) == TeamOf(member.slot) &&
            TeamOf(member.slot) >= 0) {
            return true;
        }
    }
    return false;
}

// Tricks of strong players (the setting; the two best skills): going in right after its own grenade, and going to
// where an opponent it has just killed will come from.
bool Tricks(const Member& member) {
    return SettingsNow().tricks && !LabOption("notricks") && member.skill - kSkills >= kSkillCount - 2;
}

// Where the fighting is: the newest place a fighter fell a short while ago that is not right here.
const unsigned long kFightFreshMs = 40000, kHuntSpotMs = 20000;
bool FightPlace(const Spot& here, unsigned long now, Spot* where) {
    unsigned long newest = 0;
    for (const Squad::Fallen& one : g.fallen) {
        if (!one.when || now - one.when > kFightFreshMs || one.when <= newest || Between(one.at, here) < kPlaceFarEnough) continue;
        newest = one.when, *where = one.at;
    }
    // (No fresh fight: where fights tend to happen on this map, from its profile: brain.inc.)
    return newest != 0 || BrainHotPlace(here, where);
}

// Taking cover: a bot of the fourth skill up that is hurt in a shoot-out is handed to the game's own cover task (the
// one its story enemies fight from), with its opponent as the one to fight from there. It stays while the game says
// it is in cover, for kCoverMs at most, or until it is well again; then it fights on in the open. Whether that task
// finds cover for a bot on a multiplayer map is learned per match: after kCoversToJudge bots that never got into
// cover it is no longer tried there. True while the bot is in the game's hands.
const float kCoverBelow = 0.55f, kCoverTrialBelow = 0.95f;  // (the trial: any hurt bot)
const unsigned long kCoverMs = 7000, kCoverReachMs = 3000, kCoverAgainMs = 12000;
const int kCoversToJudge = 4;
// ---- Native trials (lab words) --------------------------------------------------------------------------------
// nativecover: the game's cover task with what its story enemies have and these bodies never had: the cover clips
// loaded for the body (SET_PED_TO_LOAD_COVER), a cover search radius, its opponent as the cover target; once in cover
// it is asked to blindfire. Counted, so a lab match tells whether the game's own cover can serve the bots.
// navtrial: whether the game's nav mesh is there for these bodies: its regions' word, a request for all of it, and
// one bot's nav mesh order followed for eight seconds (the game's own bot script walks on it, payne_mp_bot).
const uint32_t kSetPedToLoadCover = 0xCF94BA97, kSetPedMaxCoverSearchRadius = 0x69B6D9F0, kSetPedCoverTargetPed = 0x895736EF,
               kIsPedUsingMp3CoverTask = 0x3ACBC86C, kSetPedCoverRequestBlindfire = 0x9FF457F8, kIsPedBlindfiringInCover = 0x12A8D4BA,
               kSetPedCanPeekInCover = 0xC1DAE216, kAreAllNavmeshRegionsLoaded = 0x34C4E789, kLoadAllPathNodes = 0xC66E28C3,
               kGetNavmeshRouteDistanceRemaining = 0xD9281778;
const float kNativeCoverRadius = 20.0f;
const int kNavTrialTries = 4;
const unsigned long kBlindAfterMs = 1200;

void NativeCoverSetUp(void* thread, const Member& member, uint32_t handle) {
    if (!LabOption("nativecover")) return;
    const bool loads = Call(thread, kSetPedToLoadCover, handle, 1).ok;
    const bool radius = Call(thread, kSetPedMaxCoverSearchRadius, handle, kNativeCoverRadius).ok;
    const bool peeks = Call(thread, kSetPedCanPeekInCover, handle, 1).ok;
    if (member.lives <= 1) Log("squad: native cover: %s: cover clips %s, search radius %s, peeking %s", member.name, loads ? "asked" : "refused",
                               radius ? "set" : "refused", peeks ? "allowed" : "refused");
}

void NavTrialStep(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Squad& q = g;
    if (q.navTrial >= 3 || (q.navTrial && member.slot != q.navTrialSlot && q.navTrial != 1)) return;
    if (q.navTrial == 2 && (member.hurt || member.step != Step::Fighting)) {
        // (It went down on the way: what it did is no answer. Another try, with whoever comes next.)
        Log("squad: nav trial: %s went down on the way; tried again (%d of %d)", member.name, q.navTrialTries, kNavTrialTries);
        q.navTrial = q.navTrialTries >= kNavTrialTries ? 3 : 1, q.navTrialAt = now;
        return;
    }
    if (q.navTrial == 0) {
        const CommandResult before = Call(thread, kAreAllNavmeshRegionsLoaded);
        const CommandResult load = Call(thread, kLoadAllPathNodes, 1);
        Log("squad: nav trial: all nav mesh regions loaded: %s; asked to load all path nodes: %s", !before.ok ? "no answer" : before.Bool() ? "yes" : "no",
            !load.ok ? "no answer" : load.Bool() ? "yes" : "no");
        q.navTrial = 1, q.navTrialAt = now;
        return;
    }
    if (q.navTrial == 1) {
        if (now - q.navTrialAt < 3000 || member.hurt || member.step != Step::Fighting || member.lastClear || q.placeCount < 2) return;
        const Spot here = Where(thread, handle);
        int farthest = -1;
        for (int i = 0; i < q.placeCount; ++i) {
            if (farthest < 0 || Between(q.places[i], here) > Between(q.places[farthest], here)) farthest = i;
        }
        if (farthest < 0 || Between(q.places[farthest], here) < 15.0f) return;
        const CommandResult after = Call(thread, kAreAllNavmeshRegionsLoaded);
        q.navTrialFrom = here, q.navTrialTo = q.places[farthest], q.navTrialSlot = member.slot;
        ClearNow(thread, handle);
        Call(thread, kTaskFollowNavMeshToCoord, handle, q.navTrialTo.x, q.navTrialTo.y, q.navTrialTo.z, 2, 20000, 0.25f, 0, 0);
        member.holdUntil = now + 8500, member.holdWhy = "8500", member.lastOrder = now;
        Log("squad: nav trial: regions loaded now: %s; %s is sent by the nav mesh from (%.1f, %.1f, %.1f) to (%.1f, %.1f, %.1f), %.0f m",
            !after.ok ? "no answer" : after.Bool() ? "yes" : "no", member.name, here.x, here.y, here.z, q.navTrialTo.x, q.navTrialTo.y, q.navTrialTo.z,
            Between(here, q.navTrialTo));
        q.navTrial = 2, q.navTrialAt = now, ++q.navTrialTries;
        return;
    }
    if (now - q.navTrialAt < 1000) return;
    q.navTrialAt = now;
    uint32_t* distanceCell = nullptr;
    uint32_t* doneCell = nullptr;
    const uint32_t distance = ScriptCell(0, &distanceCell), done = ScriptCell(0, &doneCell);
    int answer = -1;
    float left = -1.0f;
    if (distance && done) {
        answer = Call(thread, kGetNavmeshRouteDistanceRemaining, handle, distance, done).Int();
        memcpy(&left, distanceCell, sizeof left);
    }
    const Spot here = Where(thread, handle);
    Log("squad: nav trial: %s is %.1f m from its start, %.1f m from the goal; the game's route: answer %d, %.1f m left, finished %u", member.name,
        Between(here, q.navTrialFrom), Between(here, q.navTrialTo), answer, left, doneCell ? *doneCell : 0u);
    if (now >= member.holdUntil) {
        // (Moved well on toward the goal: the nav mesh carries these bodies here. Else another try, at most a few.)
        const bool carried = Between(here, q.navTrialTo) < Between(q.navTrialFrom, q.navTrialTo) - 10.0f;
        Log("squad: nav trial: try %d: %s", q.navTrialTries, carried ? "the nav mesh carried the bot on toward its goal" : "the bot got no nearer its goal");
        q.navTrial = carried || q.navTrialTries >= kNavTrialTries ? 3 : 1, q.navTrialAt = now;
        member.lastOrder = 0;
    }
}

bool TakeCover(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t targetHandle, unsigned long now) {
    if (member.coverUntil) {
        const bool in = Call(thread, kIsPedInCover, handle).Bool();
        if (LabOption("nativecover")) {
            if (!member.coverTaskSeen && Call(thread, kIsPedUsingMp3CoverTask, handle).Bool()) member.coverTaskSeen = true, ++g.coverTaskSeen;
            if (in && !member.blindAsked && now - member.coverSince >= kBlindAfterMs) {
                Call(thread, kSetPedCoverRequestBlindfire, handle);
                member.blindAsked = true, ++g.blindAsked;
            }
            if (member.blindAsked && !member.blindSeen && Call(thread, kIsPedBlindfiringInCover, handle).Bool()) member.blindSeen = true, ++g.blindSeen;
        }
        if (in && !member.coverIn) {
            member.coverIn = true;
            if (++g.coversTaken <= 5) Log("squad: %s is in cover %lu ms after it was sent (health %d)", member.name, now - member.coverSince, member.health);
        }
        const bool reaching = !member.coverIn && now - member.coverSince < kCoverReachMs;
        const bool trial = LabOption("nativecover");  // (the trial keeps it there its whole time, hurt or not: to see the game's cover at work)
        if (now < member.coverUntil && (in || reaching) && (trial || Well(member.health) < kBackOffWell)) return true;
        if (trial) {
            Log("squad: native cover: %s leaves after %lu ms: in cover %s, the game's cover task %s, blindfire %s (health %d)", member.name, now - member.coverSince,
                member.coverIn ? "yes" : "no", member.coverTaskSeen ? "seen running" : "never seen", member.blindSeen ? "seen" : member.blindAsked ? "asked, not seen" : "not asked",
                member.health);
        }
        if (!member.coverIn && g.coversTried >= kCoversToJudge && !g.coversTaken && !g.coverOff && !trial) {
            g.coverOff = true;
            Log("squad: the game's cover task put none of %d bots into cover on this map; it is not tried again in this match", g.coversTried);
        }
        member.coverUntil = 0;
        member.coverNotBefore = now + kCoverAgainMs;
        member.lastOrder = 0;
        return false;
    }
    // (A co-op partner takes cover whatever its skill: Dead Men Walking's enemies fight from cover too.)
    if (g.coverOff || LabOption("nocover") || (member.skill - kSkills < 3 && !g.md.coop) || member.special || now < member.coverNotBefore) return false;
    if (!member.lastClear || !member.health || Well(member.health) >= (LabOption("nativecover") ? kCoverTrialBelow : kCoverBelow)) return false;
    if (LabOption("nativecover")) {
        Call(thread, kSetPedCoverTargetPed, handle, targetHandle);
        member.coverTaskSeen = member.blindAsked = member.blindSeen = false;
        Log("squad: native cover: %s is sent into the game's cover at (%.1f, %.1f, %.1f), health %d, its opponent %.0f m away", member.name, here.x, here.y, here.z,
            member.health, member.lastDistance);
    }
    Call(thread, kTaskCombatMoveToCoverCoords, handle, here.x, here.y, here.z, targetHandle);
    ++g.coversTried;
    member.coverSince = now;
    member.coverUntil = now + kCoverMs;
    member.coverIn = false;
    return true;
}

// A shoot-out is not fought standing still. After a burst a bot moves on before the next one: a few steps to one
// side of its line of fire with its gun on the opponent (the game's walk-while-aiming task, the one its story
// enemies get). How often, how far and how cleverly is a matter of skill (Skill):
//  - every bot steps aside; the lower steps do it after some of their bursts only, to the left and the right in turn;
//  - from the third step up a bot also keeps the distance that suits its weapon: closer with a shotgun, away from
//    an opponent that is upon it with a rifle, and nobody can tell which side it takes next;
//  - from the fourth it turns round when it is hit on the move;
//  - the top three go to where the opponent cannot see them when they are hurt, and come out again gun up
//    (GoesToHide).
// On a map where that task moves nobody a plain walk is used instead: learned per match (kMovesToJudge).
const unsigned long kMoveTakesMs = 1500;
const float kMoveThere = 0.8f, kMovedAtLeast = 0.7f, kMoveBias = 0.6f;
const float kRangeNear = 0.3f, kRangeFar = 0.75f;  // the distance that suits a weapon, as parts of its shooting distance
const float kHurtHides = 0.75f;  // health, as a part of full, below which a bot that has learned to breaks the line of sight
const float kHolderHides = 0.9f;  // ... and a corridor holder (CoverLover) below this
const int kHolderHidesStep = 3;   // a corridor holder waits out of sight at least as long as a bot of this skill step
const int kHitTurns = 10;       // health lost on the move that makes it turn round
const int kMovesToJudge = 4;

// The way of a move on the flat (length 1): on this side of the line of fire `toward` (1 left, -1 right) and this much
// along it (1 toward the opponent, -1 away). False when the two cancel out.
bool MoveWay(float towardX, float towardY, int side, float along, float* x, float* y) {
    const float wayX = -towardY * (float)side + towardX * along, wayY = towardX * (float)side + towardY * along;
    const float length = std::sqrt(wayX * wayX + wayY * wayY);
    if (length < 0.1f) return false;
    *x = wayX / length, *y = wayY / length;
    return true;
}

// A place to move to: `step` away, on this side of the line of fire (1 left, -1 right) and this much along it (1
// toward the opponent, -1 away). False when there is no floor there or something stands in the way.
bool MovePlace(void* thread, uint32_t handle, const Spot& here, float towardX, float towardY, int side, float along, float step, Spot* to) {
    float x, y;
    if (!MoveWay(towardX, towardY, side, along, &x, &y)) return false;
    const Spot place{here.x + x * step, here.y + y * step, here.z};
    if (!HasFloor(place) || !Call(thread, kHasPedClearLosToSphere, handle, place.x, place.y, place.z, 0.5f).Bool()) return false;
    *to = place;
    return true;
}

// True while a move between two bursts is under way: the bot gets no other order then. `sameTarget`: it was
// already fighting this opponent at its last thought.
bool FightMove(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t targetHandle, int targetHealth,
               bool sameTarget, unsigned long now) {
    bool turn = false;
    if (member.moveUntil) {
        turn = member.skill->turnsWhenHit && member.health && member.health <= member.moveHealth - kHitTurns;
        if (!member.moveFired && Call(thread, kIsPedShooting, handle).Bool()) member.moveFired = true;
        if (sameTarget && !turn && now < member.moveUntil && BetweenFlat(here, member.moveTo) > kMoveThere) return true;
        const float moved = BetweenFlat(here, member.moveFrom);
        ++g.moves;
        g.movedMetres += moved;
        if (moved < kMovedAtLeast) ++g.movesNowhere;
        if (targetHealth < member.moveTargetHealth) ++g.movesThatHurt;
        if (member.moveFired) ++g.movesFired;
        if (LabOption("movelog")) {
            Log("squad: %s moved %.1f m to the %s in %lu ms, %s; its health %d to %d, the opponent's %d to %d%s", member.name, moved,
                member.moveSide > 0 ? "left" : "right", now - (member.moveUntil - kMoveTakesMs), member.moveFired ? "firing" : "not seen firing",
                member.moveHealth, member.health, member.moveTargetHealth, targetHealth, turn ? "; hit, it turns round" : "");
        }
        if (!g.movePlain && g.moves >= kMovesToJudge && g.movesNowhere * 4 >= g.moves * 3) {
            g.movePlain = true;
            Log("squad: the game's walk-while-aiming task got bots nowhere in %d of %d moves; from now on they walk plainly between bursts",
                g.movesNowhere, g.moves);
        }
        member.moveUntil = 0;
        member.lastOrder = 0;  // (the next burst comes at once)
        if (!turn || !sameTarget) return false;
    } else {
        // Time for a move: when a standing burst has run its time; thought about once per burst.
        if (!sameTarget || member.doing != Doing::Shooting || !member.burstAt || member.moveThoughtAt == member.burstAt) return false;
        if (now - member.burstAt < ToolkitBurstMs(member)) return false;
        member.moveThoughtAt = member.burstAt;
        if (Dice(100) >= (PersonaOf(member) == Persona::Newcomer ? member.skill->moves / 2 : member.skill->moves)) return false;
    }
    if (LabOption("standfight") || (g.runAndStun && member.special)) return false;
    const Spot there = Where(thread, targetHandle);
    float towardX = there.x - here.x, towardY = there.y - here.y;
    const float length = std::sqrt(towardX * towardX + towardY * towardY);
    if (length < 0.5f) return false;
    towardX /= length, towardY /= length;
    const bool wild = PersonaOf(member) == Persona::Wildcard;
    int side = turn || !(member.skill->mindsRange || wild) ? -member.moveSide : Dice(2) ? 1 : -1;
    float along = 0;
    const float suits = member.weapon->shootWithin * member.traits->stands;
    if (member.skill->mindsRange) {
        if (member.lastDistance > suits * kRangeFar) along = kMoveBias;
        else if (member.lastDistance < suits * kRangeNear) along = -kMoveBias;
    }
    along = std::max(-1.0f, std::min(1.0f, along + member.traits->leans));
    const float step = wild ? member.skill->step * (0.6f + 0.1f * (float)Dice(9)) : member.skill->step;
    Spot to{};
    bool found = false;
    for (int i = 0; i < 4 && !found; ++i) {
        const int tried = i & 1 ? -side : side;
        if (!MovePlace(thread, handle, here, towardX, towardY, tried, along, i < 2 ? step : step * 0.5f, &to)) continue;
        side = tried, found = true;
    }
    // No room to either side (a walkway, a stair): a step toward the opponent, or back from them.
    for (int i = 0; i < 2 && !found; ++i) {
        const float way = (along < 0) == (i == 0) ? -1.0f : 1.0f;
        if (!MovePlace(thread, handle, here, towardX, towardY, 0, way, step * 0.6f, &to)) continue;
        found = true;
    }
    if (!found) {
        ++g.movesNoRoom;
        return false;
    }
    if (g.movePlain || LabOption("moveplain")) {
        Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, 3, (int)kMoveTakesMs);
    } else if (LabOption("moveshoot")) {
        // (Lab: the game's go-there-while-shooting task, which its own scripts never use. The values are a guess.)
        Call(thread, kTaskGoToCoordWhileShooting, handle, to.x, to.y, to.z, 3, 0.5f, 40.0f, targetHandle, 1);
    } else {
        // (The values after the opponent are the ones the story's scripts pass for their enemies.)
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, 3, 1, 0.5f, 0, 1, 0);
    }
    member.moveSide = side;
    member.moveFrom = here;
    member.moveTo = to;
    member.moveUntil = now + kMoveTakesMs;
    member.moveFired = false;
    member.moveHealth = member.health;
    member.moveTargetHealth = targetHealth;
    return true;
}

// A bot that is sent somewhere and is still within a few steps of the same spot much later is caught in the map (a
// link that does not lead on, a ledge it climbs and drops off again): every single step looks like progress to the
// checks for standing still. It lets its opponent be for a while and starts again from another place where a body
// appeared. Only when the human sees neither the bot nor that place.
const float kNowhereRoom = 7.0f;
const unsigned long kNowhereMs = 40000, kNowhereLeavesMs = 45000;

bool GoesNowhere(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    const bool roams = (member.doing == Doing::Exploring || member.doing == Doing::ClosingIn || member.doing == Doing::Walking ||
                        member.doing == Doing::Trail || member.doing == Doing::Straight) && !member.following;
    if (!roams || !member.nowhereSince || Between(here, member.nowhereSpot) > kNowhereRoom || EverybodyHeld(now) || g.learn) {
        member.nowhereSpot = here;
        member.nowhereSince = now;
        return false;
    }
    if (now - member.nowhereSince < kNowhereMs || g.placeCount < 2 || LabOption("nonowhere")) return false;
    const bool watched = g.player && !HumanOutOfPlay() && Living(thread, g.player);
    if (watched && Call(thread, kHasPedClearLosToPed, g.player, handle).Bool()) return false;
    const Spot* to = nullptr;
    for (int i = 0; i < 8 && !to; ++i) {
        const Spot& place = g.places[Dice((uint32_t)g.placeCount)];
        if (Between(place, here) < 3.0f * kNowhereRoom) continue;
        if (watched && Call(thread, kHasPedClearLosToSphere, g.player, place.x, place.y, place.z, 0.5f).Bool()) continue;
        to = &place;
    }
    if (!to) return false;
    Log("squad: %s has got nowhere near (%.1f, %.1f, %.1f) for %lu s (%s); it starts again at (%.1f, %.1f, %.1f), where a body appeared",
        member.name, member.nowhereSpot.x, member.nowhereSpot.y, member.nowhereSpot.z, (now - member.nowhereSince) / 1000, DoingText(member),
        to->x, to->y, to->z);
    ClearNow(thread, handle);
    SetBodyAt(thread, handle, *to, (int)member.slot);
    if (member.target < kSlots) member.leaveAloneUntil[member.target] = now + kNowhereLeavesMs;
    member.stalls = 0;
    member.routeCount = 0;
    member.doing = Doing::Nothing;
    member.target = kSlots;
    member.progressAt = 0;
    member.movedAt = now;
    member.nowhereSince = 0;
    ++g.nowhere;
    return true;
}

// Cover by a bot's own judgement. The game's cover task puts none of these bodies into cover, so a hurt bot of the
// better skills uses what the map gives it. It looks for the nearest place its opponent cannot see: the place it
// hid in a moment ago, a step to either side, a place that somebody has walked to from where it stands (the walk
// map knows the way: round a corner, through a door), or failing those two steps off or straight back. It runs
// there, ducks with its gun toward the opponent, reloads, takes a painkiller if it has one, and comes out again
// to fire a burst; still hurt, it goes back in. It gives the place up when the opponent comes round or close, and
// at once when it is well again.
const float kHideWell = 0.85f, kHideBreak = 5.0f;
const float kHolderWell = 0.97f;  // a corridor holder (who hides below kHolderHides) counts as healed only at this
const unsigned long kEvadeWaitsMs = 2500;  // out of an unseen shooter's line (situation 3), it waits there at most this long
const float kHideWithin = 9.0f;            // how long a way it takes to a place out of sight
const float kHideApart = 1.5f;             // a place along a walked way lies at least this far from where it stands
const float kHideRunsAt = 3.0f;            // the metres a second it is trusted to make on that way
const unsigned long kHideSoughtMs = 1200;  // a place is looked for this often at most
const unsigned long kHideKnownMs = 30000;  // the place it hid in last is tried first for this long
const int kHideWallLooks = 4;              // places out of sight looked at for a wall per search (GoesToHide)
const int kHideReach = 24, kHideSights = 14;  // per search: walk map points looked at, looks from the opponent's eyes
const unsigned long kDuckTakesMs = 700;    // after this long a body told to duck is down
const float kCoverStepThere = 0.3f;         // a step up to the cover's wall is done this near its end
// Cover in a fight whatever its health (GoesToHide): players reload behind cover and break the line of a shooter who
// hits them from afar. Once per reload and once per hit the dice say whether this bot does, per skill in a hundred.
const float kCoverFightFrom = 9.0f;  // only with the opponent at least this far
// Hiding while the one it hides from walks up on it (review 21, r515c: Calla crouched behind a container 6 s as the
// shooter came from 16 m to 6 m round its open side, gun quiet, and died there): a player meets them with the gun up
// before they are on top of it. Out of hiding once they are within kHideMeets and kHideClosed nearer than when it hid.
// Lab word oldambush: as before (only within kHideBreak), and blindfire as before (cover.inc).
const float kHideMeets = 10.0f, kHideClosed = 4.0f;
const float kHideWayGain = 0.5f;               // a way to a place out of sight that gets no shorter by this ...
const unsigned long kHideWayStallMs = 1500;    // ... for this long has stalled (Hides)
const int kHideStallsLogged = 16;
const int kHideMeetsLogged = 12;
const int kReloadCoverPct[] = {0, 15, 30, 45, 55, 60};
const int kHitCoverPct[] = {0, 10, 20, 30, 40, 45};
const int kHolderCoverPct = 80;      // a corridor holder
const int kCoverFightsLogged = 8;    // the first of a match each get a line (lab word coverlog: all)
const unsigned long kHitCoverWithinMs = 1500;
const unsigned long kOpenRunGapMs = 15000, kOutgunnedHitMs = 1000, kOutgunnedGapMs = 4000;  // seen from beyond its reach: out of sight at most this often (Think)
const int kOpenRunsLogged = 40;
const unsigned long kCoverFightMs[] = {2500, 3000, 3500, 4000, 4500, 5000};  // it waits there at least this long
static_assert(std::size(kReloadCoverPct) == kSkillCount && std::size(kHitCoverPct) == kSkillCount && std::size(kCoverFightMs) == kSkillCount,
              "cover in a fight per skill");

// Cover the players' way (cover.inc, included after mind.inc): the pose a hiding place calls for, held once there,
// blindfire from it, let go when it leaves.
const float kBlindSpread = 2.5f;  // a blindfire shot's spread, times an aimed one's (mind.inc RunBullet)
float CoverGunUp(const Member& member);
bool CoverArrive(void* thread, Member& member, uint32_t handle, uint32_t targetHandle, const Spot& here, unsigned long now);
float WallAhead(const Spot& here, float heading, float* hidden);
const float kWallNone = 99.0f;  // WallAhead: no wall within its looks
const float kWallSnug = 0.95f;  // a wall this near (or nearer) is the body's own cover: no step
// Whether this bot takes the players' cover poses (cover.inc CoverClipsFor, before its clips are known to be loaded).
bool CoverClipsWanted(const Member& member) { return !member.special && !LabOption("nocoverclip"); }
bool CoverHold(void* thread, Member& member, uint32_t handle, uint32_t target, uint32_t targetHandle, const Spot& here, unsigned long now);
void CoverLeave(void* thread, Member& member, uint32_t handle);
bool CoverLover(const Member& member);  // (brain.inc: a corridor holder, an anchor)
// At a reload or a hit (mind.inc), the dice say whether this bot goes to cover in its fight (GoesToHide reads it).
void OweCover(Member& member, bool reload, unsigned long now) {
    if (!member.lastClear || !member.health || member.lastDistance < kCoverFightFrom) return;
    const int step = (int)(member.skill - kSkills);
    if (Dice(100) >= (uint32_t)(CoverLover(member) ? kHolderCoverPct : reload ? kReloadCoverPct[step] : kHitCoverPct[step])) return;
    member.mi.coverOwedUntil = reload ? std::max(member.mi.reloadUntil, now + kHitCoverWithinMs) : now + kHitCoverWithinMs;
    member.mi.coverForReload = reload;
}
bool CoverKeeps(const Member& member, unsigned long now);

void StandUp(void* thread, Member& member, uint32_t handle) {
    CoverLeave(thread, member, handle);
    if (member.ducked) Call(thread, kSetPedDucking, handle, 0);
    member.ducked = false;
    member.hideUntil = 0;
}

// Whether the opponent, standing `there` and `apart` from the bot, cannot see this place, and it is not so near
// them that the bot would have to fight at once. Each look from the opponent's eyes is taken off `sights`.
bool OutOfSight(void* thread, uint32_t targetHandle, const Spot& there, float apart, const Spot& place, int* sights) {
    if (*sights <= 0 || Between(place, there) < std::max(kHideBreak + 1.0f, 0.6f * apart)) return false;
    --*sights;
    return !Call(thread, kHasPedClearLosToSphere, targetHandle, place.x, place.y, place.z, 0.5f).Bool();
}

// Whether a cover spot of the cover map (covermap.h) fits against the opponent standing `there`: not so near them that
// it must fight at once, its body out of their sight behind the cover (crouched behind low cover), and open to them
// where it fires from (a standing head over low cover; a side of high cover it leans out of). Each look from the
// opponent's eyes is taken off `sights`. (The owner, 2026-12-06: "cover behind a table, where behind it is a wall. So,
// covering towards a dead wall. No point.")
const float kCrouchedUp = -0.35f, kRisenUp = 0.55f, kLeanAside = 0.75f;
bool CoverSpotFits(void* thread, uint32_t targetHandle, const Spot& there, float apart, const Spot& place, CoverKind kind, int* sights) {
    if (*sights <= 1 || Between(place, there) < std::max(kHideBreak + 1.0f, 0.6f * apart)) return false;
    *sights -= 2;
    auto seen = [&](float x, float y, float up, float radius) { return Call(thread, kHasPedClearLosToSphere, targetHandle, x, y, place.z + up, radius).Bool(); };
    if (kind == CoverKind::Low) return !seen(place.x, place.y, kCrouchedUp, 0.3f) && seen(place.x, place.y, kRisenUp, 0.25f);
    if (seen(place.x, place.y, 0.0f, 0.5f)) return false;
    const float heading = HeadingTo(place, there);
    for (const float side : {90.0f, -90.0f}) {
        if ((side > 0.0f && kind == CoverKind::HighRight) || (side < 0.0f && kind == CoverKind::HighLeft)) continue;
        Spot out{};
        LookPoint(heading + side, place.x, place.y, &out.x, &out.y, kLeanAside);
        if (seen(out.x, out.y, kRisenUp, 0.25f)) return true;
    }
    return false;
}

// A hurt bot that its opponent can see looks for a place out of their sight and sets off for it. True: it is on
// its way (Hides takes it from there).
bool GoesToHide(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    PerfScope perfScope(PerfPart::Hide);
    // (A corridor holder, brain.inc CoverLover, keeps to cover: it goes there after any real hit, and waits there as
    // long as a bot of the middle skill at least.)
    const bool holder = CoverLover(member);
    const int skillStep = (int)(member.skill - kSkills);
    unsigned long waits = holder ? std::max(kHideMs[skillStep], kHideMs[kHolderHidesStep]) : kHideMs[skillStep];
    if (!waits || member.hideUntil || member.special || now < member.hideNotBefore || LabOption("nohide")) return false;
    // Situation 3 of the rework (mind.inc MindHit): hit by someone it does not see, it gets out of their line to cover
    // whatever its health (after the flick round, when one gives the shooter away it fights instead), and not for long.
    Mind& mi = member.mi;
    const bool unseen = now < mi.evadeOwedUntil && target == mi.whoHit && !member.lastClear && member.lastDistance >= kHideBreak + 1.0f &&
                        !(mi.leg == kLegSpray && now < mi.fireUntil);
    // Cover in a fight (the owner, 2026-12-06: "I dont see them taking cover or blindfiring"; r364c: 8 poses in a match
    // of 7 bots, all of them hurt ones): a reload, or a hit from afar, sends a healthy bot to cover too, now and then.
    // (Owed at the reload or the hit itself: OweCover.)
    const bool fightCover = !unseen && now < mi.coverOwedUntil && member.lastClear && member.health && member.lastDistance >= kCoverFightFrom;
    const bool reloading = fightCover && mi.coverForReload;
    if (!unseen && !fightCover &&
        (!member.lastClear || !member.health || Well(member.health) >= (holder ? kHolderHides : kHurtHides) || member.lastDistance < kHideBreak + 1.0f))
        return false;
    if (unseen) mi.evadeOwedUntil = 0, ++g.mi.evadesOwed, waits = std::min(waits, kEvadeWaitsMs);
    if (fightCover) {
        mi.coverOwedUntil = 0;
        // (A healthy bot in cover in a fight stays there its fight-cover time, not the hurt bot's wait out of sight: up to
        // 11 s standing still with nobody in view. r467c Rook 11.6 s after "to reload", r469c Quinn 10 and 12 s after
        // "gets out of their sight first"; review 17 #2, idle with no threat.)
        waits = kCoverFightMs[skillStep];
        if (reloading) ++g.coverReloads;
        if (++g.coverFights <= kCoverFightsLogged || LabOption("coverlog")) {
            Log("squad: %s goes to cover in its fight with the player in slot %u, %.0f m off (%s; health %d)", member.name, (unsigned)target,
                member.lastDistance, reloading ? "to reload" : "after a hit from afar", member.health);
        }
    }
    member.hideNotBefore = now + kHideSoughtMs;
    const Spot there = Where(thread, targetHandle);
    float towardX = there.x - here.x, towardY = there.y - here.y;
    const float apart = std::sqrt(towardX * towardX + towardY * towardY);
    if (apart < 0.5f) return false;
    towardX /= apart, towardY /= apart;
    const float step = member.skill->step;
    const int first = Dice(2) ? 1 : -1;
    int sights = kHideSights;
    Spot to{};
    int way[kRouteHolds + 1], wayCount = 0;  // the walk map's (or nav data's) points to the place, the one it stands at first (none: straight there)
    Spot wayAt[kRouteHolds + 1];
    const char* how = nullptr;
    int* counted = nullptr;
    // A place out of sight is taken at once only when a wall hides it within WallAhead's looks (cover.inc), so that
    // it can take a player's cover pose there; else the search goes on, for at most kHideWallLooks places, and the
    // first place found is taken in the end. (r378c: 16 hiding places in a match had no wall within 6 m, 2 poses.)
    struct Found {
        Spot to{};
        const char* how = nullptr;
        int* counted = nullptr;
        int wayCount = 0;
        Spot wayAt[kRouteHolds + 1];
        float hidden = 0.0f;
    } firstFound;
    int wallLooks = 0;
    float hidden = 0.0f;  // the chosen place's last spot short of its wall (0: no wall, or not looked)
    const bool poses = CoverClipsWanted(member);
    auto take = [&](const Spot& place, const char* what, int* count) {
        // (A wall counts only where a player fires from it, at the spot right at it: low cover, or high cover with an
        // edge (covermap.h CoverProbe). r382c: 24 bots reached a dead wall, no pose in the match.)
        float behind = 0.0f;
        bool wall = false;
        if (poses && wallLooks < kHideWallLooks) {
            ++wallLooks;
            const float heading = HeadingTo(place, there);
            if (WallAhead(place, heading, &behind) < kWallNone) {
                Spot atWall{0.0f, 0.0f, place.z};
                LookPoint(heading, place.x, place.y, &atWall.x, &atWall.y, behind);
                wall = CoverMapFiresFrom(CoverProbe(atWall, heading));
                if (!wall) ++g.hidesDeadWall;
            }
        }
        if (!firstFound.how) {
            firstFound.to = place, firstFound.how = what, firstFound.counted = count, firstFound.wayCount = wayCount, firstFound.hidden = wall ? behind : 0.0f;
            std::copy(wayAt, wayAt + wayCount, firstFound.wayAt);
        }
        if (wall || !poses) {
            to = place, how = what, counted = count, hidden = wall ? behind : 0.0f;
            if (wall) ++g.hidesAtWall;
        } else if (wallLooks >= kHideWallLooks) {  // (looked at enough: the first place found)
            to = firstFound.to, how = firstFound.how, counted = firstFound.counted, hidden = firstFound.hidden, wayCount = firstFound.wayCount;
            std::copy(firstFound.wayAt, firstFound.wayAt + wayCount, wayAt);
        }
        return how != nullptr;
    };
    // The place it hid in last.
    if (member.hidAt && now - member.hidAt < kHideKnownMs && member.hideTarget == target && BetweenFlat(here, member.hidPlace) <= step + 1.0f &&
        std::fabs(member.hidPlace.z - here.z) < 1.0f && BetweenFlat(here, member.hidPlace) > kMoveThere &&
        Call(thread, kHasPedClearLosToSphere, handle, member.hidPlace.x, member.hidPlace.y, member.hidPlace.z, 0.5f).Bool() &&
        OutOfSight(thread, targetHandle, there, apart, member.hidPlace, &sights)) {
        take(member.hidPlace, "back where it hid before", &g.hidesBack);
    }
    // A cover spot of the cover map within reach on the walk map: cover toward the opponent that a player fires from
    // (CoverSpotFits), the nearest by way first.
    if (!how && poses && CoverMapGood() && PointRoutes() && RouteRoom() && !LabOption("nocovermap")) {
        int reach[kHideReach];
        const int reached = WalkMapReach((int)member.slot, here, kHideWithin, reach, kHideReach);
        for (int i = 0; i < reached && !how && sights > 1; ++i) {
            const Spot place = WalkMapSpot(reach[i]);
            const CoverKind kind = CoverMapAt(reach[i], HeadingTo(place, there));
            if (!CoverMapFiresFrom(kind) || BetweenFlat(here, place) < kHideApart || !CoverSpotFits(thread, targetHandle, there, apart, place, kind, &sights)) continue;
            wayCount = WalkMapWayTo(reach[i], way, kRouteHolds + 1);
            for (int k = 0; k < wayCount; ++k) wayAt[k] = WalkMapSpot(way[k]);
            if (wayCount >= 2) take(place, "a cover spot of the cover map", &g.hidesCoverMap);
        }
        if (!how) wayCount = 0;
    }
    // A step to a side, straight or falling back.
    for (int i = 0; i < 4 && !how; ++i) {
        Spot place{};
        if (!MovePlace(thread, handle, here, towardX, towardY, i & 1 ? -first : first, i < 2 ? 0.0f : -kMoveBias, step, &place)) continue;
        if (OutOfSight(thread, targetHandle, there, apart, place, &sights)) take(place, "a step aside", &g.hidesAside);
    }
    // On the nav data: the nearest places by way that its sight table hides from the opponent (and the game's own sight
    // line agrees), along the way the search went there (on foot: the game's moves cannot vault).
    if (!how && NavReady() && PointRoutes() && RouteRoom()) {
        const int from = NavPointAt(here, 2.0f);
        int reach[kHideReach];
        const int reached = from >= 0 ? NavReach(from, kHideWithin, reach, nullptr, kHideReach, true, now) : 0;
        for (int i = 0; i < reached && !how && sights > 0; ++i) {
            if (NavSeenFrom(reach[i], there, false)) continue;
            const Spot place = NavSpot(reach[i]);
            if (BetweenFlat(here, place) < kHideApart) continue;
            wayCount = NavReachWay(reach[i], way, kRouteHolds + 1);
            if (wayCount < 2 || way[wayCount - 1] != reach[i] || !OutOfSight(thread, targetHandle, there, apart, place, &sights)) continue;
            for (int k = 0; k < wayCount; ++k) wayAt[k] = NavSpot(way[k]);
            take(place, "behind cover of the nav data", &g.hidesNav);
        }
        if (!how) wayCount = 0;
    }
    // Where somebody has walked to from here, the nearest by way first.
    if (!how && PointRoutes() && RouteRoom()) {
        int reach[kHideReach];
        const int reached = WalkMapReach((int)member.slot, here, kHideWithin, reach, kHideReach);
        for (int i = 0; i < reached && !how && sights > 0; ++i) {
            const Spot place = WalkMapSpot(reach[i]);
            if (BetweenFlat(here, place) < kHideApart || !OutOfSight(thread, targetHandle, there, apart, place, &sights)) continue;
            wayCount = WalkMapWayTo(reach[i], way, kRouteHolds + 1);
            for (int k = 0; k < wayCount; ++k) wayAt[k] = WalkMapSpot(way[k]);
            if (wayCount >= 2) take(place, "along a walked way", &g.hidesByWay);
        }
        if (!how) wayCount = 0;
    }
    // Two steps off to a side, or straight back.
    for (int i = 0; i < 6 && !how; ++i) {
        Spot place{};
        const int side = i >= 4 ? 0 : i & 1 ? -first : first;
        const float along = i >= 4 ? -1.0f : i < 2 ? 0.0f : -kMoveBias;
        const float far = std::min(kHideWithin, i == 4 ? step : 2.0f * step);
        if (!MovePlace(thread, handle, here, towardX, towardY, side, along, far, &place)) continue;
        if (OutOfSight(thread, targetHandle, there, apart, place, &sights)) take(place, i >= 4 ? "straight back" : "two steps aside", &g.hidesAside);
    }
    if (!how && firstFound.how) {
        to = firstFound.to, how = firstFound.how, counted = firstFound.counted, hidden = firstFound.hidden, wayCount = firstFound.wayCount;
        std::copy(firstFound.wayAt, firstFound.wayAt + wayCount, wayAt);
    }
    if (!how) {
        ++g.hidesNone;
        if (LabOption("movelog")) Log("squad: %s (health %d) finds no place out of the sight of the player in slot %u", member.name, member.health, (unsigned)target);
        return false;
    }
    // (A healthy bot sent to cover in a fight goes only where a wall hides it: else it fights on. Review 18 (r471c):
    // bots stood 3 to 6 s on open grass "in cover", 31 of 34 such places had no wall within 6 m toward the opponent;
    // a player crouches behind something or keeps moving.)
    if (fightCover && hidden <= 0.0f) {
        if (++g.coverOpenSkipped <= kCoverFightsLogged || LabOption("coverlog"))
            Log("squad: %s finds no wall to take cover at in its fight with the player in slot %u (%s, open ground): it fights on", member.name,
                (unsigned)target, how);
        return false;
    }
    ++*counted;
    // The place is taken right at the wall that hides it, as a player takes cover (cover.inc WallAhead, at the height
    // the place was judged at): the last spot short of the wall toward the opponent. (r375c-r377c: most hiding places
    // were metres from any wall, so the cover pose was taken in the open or not at all.)
    Spot wallTo = to;
    float closer = 0.0f;
    {
        if (hidden > kWallSnug - 0.5f) {
            closer = hidden;
            LookPoint(HeadingTo(to, there), to.x, to.y, &wallTo.x, &wallTo.y, closer);
            ++g.tk.coverSnaps;
            if (LabOption("coverlog")) Log("squad: %s hides %.1f m nearer the opponent, right at the wall that hides it (%s)", member.name, closer, how);
        }
    }
    if (!wayCount) to = wallTo;
    float length = BetweenFlat(here, to);
    bool straight = true;  // the way there is one straight line
    if (wayCount) {
        // Along the way: from the point it stands at when it is off the first stretch (round a corner the straight
        // line to the stretch's end may lead through the wall), else from the stretch's end.
        const Spot a = wayAt[0], b = wayAt[1];
        const bool onStretch = OffLine(here, a, b) <= kOnStretch || BetweenFlat(here, a) <= kAtRoutePoint;
        straight = onStretch && wayCount == 2;
        Call(thread, kTaskFlushRoute);
        Spot from = here;
        length = 0;
        for (int i = onStretch ? 1 : 0; i < wayCount; ++i) {
            const Spot point = wayAt[i];
            Call(thread, kTaskExtendRoute, point.x, point.y, point.z);
            length += Between(from, point);
            from = point;
        }
        if (closer > 0.0f && wayCount - (onStretch ? 1 : 0) < kRouteHolds) {  // (the game's route holds kRouteHolds points)
            Call(thread, kTaskExtendRoute, wallTo.x, wallTo.y, wallTo.z);
            length += closer;
            straight = false;
            to = wallTo;
        }
        Call(thread, kTaskFollowPointRoute, handle, 3, 0);
    } else if (length <= step + 0.5f && !g.movePlain && !LabOption("moveplain")) {
        // (The values after the opponent are the ones the story's scripts pass for their enemies.)
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, 3, 1, 0.5f, 0, 1, 0);
    } else {
        Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, 3, 20000);
    }
    const unsigned long takes = std::max(kMoveTakesMs, 500 + (unsigned long)(length / kHideRunsAt * 1000.0f));
    if (LabOption("movelog")) {
        Log("squad: %s (health %d) goes out of the sight of the player in slot %u: %s, %.1f m of way to (%.1f, %.1f, %.1f)", member.name,
            member.health, (unsigned)target, how, length, to.x, to.y, to.z);
    }
    member.hideUntil = now + takes + waits;
    member.hideEvades = unseen || fightCover;
    member.tk.coverStepped = 0;
    member.hideTarget = target;
    member.hideTargetAt = member.lastDistance;
    member.hideWayLeft = length, member.hideWayAt = now;
    member.hideFrom = here;
    member.hideStraight = straight;
    member.moveFrom = here;
    member.moveTo = to;
    member.moveUntil = now + takes;
    member.routeCount = member.orderedCount = 0;
    member.lastOrder = now;
    return true;
}

// Why a bot leaves its place out of sight (in this order when more than one is true).
enum class HideWhy { Healed, Seen, Near, Other, TimeUp };
const char* const kHideWhyText[] = {"its health is back", "it is seen there", "the opponent is near", "another opponent sees it", "time is up"};

// True while the bot is on its way out of sight or waits there.
bool Hides(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    if (!member.hideUntil) return false;
    // (A step up to its cover's wall, CoverArrive, is short: it is there only when right at its end.)
    const bool arrived = !member.moveUntil || now >= member.moveUntil || BetweenFlat(here, member.moveTo) <= (member.tk.coverStepped ? kCoverStepThere : kMoveThere);
    // Whether it is seen there is judged once its body is down: low cover hides a crouching body, not a standing one.
    const bool settled = member.ducked && now - member.duckedAt >= kDuckTakesMs;
    // (Combat first, plan P1: away from a cover pose, an opponent it sees and could shoot finds it unhidden: it fights.
    // r408c: Vega "hid" 10 s in the open, no wall within 6 m, healing, an opponent 20 m off in view, gun quiet; the
    // fire log's quiet gun stopped in this hiding 228 times of 677. Engages; lab word oldorder: as before.)
    const bool open = member.engaged && !member.tk.coverPose && !LabOption("oldorder");
    const bool found = (settled && member.lastClear) || open;
    // (Another opponent is no reason to come out while that one cannot see it either.)
    const bool other = target != member.hideTarget && member.lastClear;
    // (Healed is no reason to leave a pose just taken: the owner saw no blindfire in a whole match, 2026-12-06, as a
    // bot's health came back over kHideWell before its first chance to fire blind. CoverKeeps holds it there.)
    const bool healed = !member.hideEvades && Well(member.health) >= (CoverLover(member) ? kHolderWell : kHideWell) && !CoverKeeps(member, now),
               near = member.lastDistance < kHideBreak && target == member.hideTarget;
    const bool meets = !near && target == member.hideTarget && member.lastDistance <= kHideMeets &&
                       member.lastDistance + kHideClosed <= member.hideTargetAt && !LabOption("oldambush");
    if (other || now >= member.hideUntil || healed || near || meets || found) {
        const HideWhy why = healed ? HideWhy::Healed : found ? HideWhy::Seen : near || meets ? HideWhy::Near : other ? HideWhy::Other : HideWhy::TimeUp;
        ++g.hideWhy[(int)why];
        if (meets && !healed && !found) {
            ++g.hideMeets;
            if (g.hideMeets <= kHideMeetsLogged)
                Log("squad: %s comes out to meet the player in slot %u closing in on its hiding place (%.0f m, %.0f m when it hid)", member.name,
                    (unsigned)target, member.lastDistance, member.hideTargetAt);
        }
        // Out again to fire, the way it came, when the opponent is still where they were; else it fights from here.
        const bool out = target == member.hideTarget && !member.lastClear && member.lastDistance >= kHideBreak && member.hideStraight &&
                         BetweenFlat(here, member.moveTo) <= kMoveThere;
        if (LabOption("movelog")) {
            Log("squad: %s (health %d) %s (%s)", member.name, member.health, out ? "steps out again to fire" : "gives its place out of sight up",
                kHideWhyText[(int)why]);
        }
        // (A place the opponent has found, or that it never got to, is no place to come back to.)
        if (found || BetweenFlat(here, member.moveTo) > kMoveThere) member.hidAt = 0;
        else member.hidPlace = member.moveTo, member.hidAt = now;
        StandUp(thread, member, handle);
        member.moveUntil = 0;
        member.lastOrder = 0;
        // (Still hurt, it may go back in after a burst.)
        member.hideNotBefore = now + member.skill->burstMs + kHideSoughtMs;
        if (!out) return false;
        const float length = BetweenFlat(here, member.hideFrom);
        const unsigned long takes = std::max(kMoveTakesMs, 500 + (unsigned long)(length / kHideRunsAt * 1000.0f));
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, member.hideFrom.x, member.hideFrom.y, member.hideFrom.z, targetHandle, 3, 1, 0.5f, 0, 1, 0);
        member.hideNotBefore += takes;
        member.moveFrom = here;
        member.moveTo = member.hideFrom;
        member.moveUntil = now + takes;
        member.hideWayLeft = length, member.hideWayAt = now;
        member.moveFired = false;
        member.moveHealth = member.health;
        member.moveTargetHealth = member.targetHealth;
        member.lastClearAt = now;  // (it knows where they are: it shoots as it comes out)
        return true;
    }
    // A way to its place that has stopped getting shorter (review 22, r523c: Rook walked into a fence on his way out of
    // sight, 1.0 m/s against it, for 10 s; a hiding bot is "shooting", so the stuck check never looked at it). Out of
    // their sight already, it takes this spot; seen, it gives the place up. Lab word oldhidewalk: as before.
    if (!arrived && !member.ducked && member.moveUntil && !LabOption("oldhidewalk")) {
        const float left = BetweenFlat(here, member.moveTo);
        if (left < member.hideWayLeft - kHideWayGain) {
            member.hideWayLeft = left, member.hideWayAt = now;
        } else if (now - member.hideWayAt >= kHideWayStallMs) {
            const bool seen = member.lastClear && target == member.hideTarget;
            if (++g.hideStalls <= kHideStallsLogged) {
                Log("squad: %s gets no nearer its place out of sight (%.1f m left for %.1f s): %s", member.name, left, (float)(now - member.hideWayAt) / 1000.0f,
                    seen ? "seen, it gives the place up" : "out of sight here, it takes this spot");
            }
            member.moveUntil = 0;
            member.hidAt = 0;
            if (seen) {
                member.hideUntil = 0;
                member.lastOrder = 0;
                member.hideNotBefore = now + kHideSoughtMs;
                return false;
            }
            member.moveTo = here;
        }
    }
    if ((arrived || !member.moveUntil) && !member.ducked) {
        if (CoverArrive(thread, member, handle, targetHandle, here, now)) return true;  // (a step up to its wall first)
        member.moveUntil = 0;
        member.ducked = true;
        member.duckedAt = now;
        ++g.hides;
        Call(thread, kSetPedDucking, handle, 1);
        Call(thread, kTaskAimGunAtPed, handle, targetHandle, (int)(member.hideUntil - now), 0);
        Call(thread, kReloadPedWeapons, handle);
        member.duckAskAt = now + kDuckTakesMs;
        if (LabOption("movelog")) {
            Log("squad: %s (health %d) waits out of the sight of the player in slot %u (at most %lu s)", member.name, member.health, (unsigned)target,
                (member.hideUntil - now) / 1000);
        }
    } else if (member.ducked) {
        if (member.duckAskAt && now >= member.duckAskAt) {
            member.duckAskAt = 0;
            if (Call(thread, kIsPedDucking, handle).Bool()) ++g.ducksSeen;
        }
        CoverHold(thread, member, handle, target, targetHandle, here, now);
    }
    return true;
}

#include "toolkit.inc"
#include "damage.inc"
#include "dive.inc"
#include "flight.inc"
#include "brain.inc"
#include "modes.inc"
#include "mind.inc"
#include "cover.inc"
#include "style.inc"
#include "hardcover.inc"
#include "arch.inc"
#include "spectate.inc"
#include "drill.inc"
#include "trace.inc"

const double kSlowThinkMs = 15.0;  // a think that takes this long is told of in the log (most take 1 to 6 ms)

// Whether a new body is armed now (see kArmAfterMs). (The mode script's own weapon does not go into a bot body's
// hand: the first lab match with the hand as a sign, 2026-12-03 on level 54, armed none of 37 bodies early.)
bool ArmNow(void* thread, const Member& member, unsigned long now) {
    const unsigned long in = now - member.bodySince;
    if (in < kArmSoonestMs) return false;
    const bool loaded = member.wanted && Call(thread, kHasWeaponLoaded, member.wanted->hash).Bool();
    if (in >= kArmAfterMs) {
        if (g.armed - g.armedEarly < 3 && !Classic("armlate")) {
            Log("squad: %s is armed after %lu s: %s", member.name, kArmAfterMs / 1000, loaded ? "its weapon was loaded" : "its weapon was not loaded");
        }
        return true;
    }
    return loaded && !Classic("armlate");
}

// A body armed early, a moment later: when the bot's own weapon is not in its hand (given too soon after the body
// came, or another came after it), it is given again.
void HandLook(void* thread, Member& member, uint32_t handle, unsigned long now) {
    if (!member.handLookAt || now < member.handLookAt) return;
    member.handLookAt = 0;
    if (member.special || member.tk.happyGun || member.tk.ownWeapon) return;  // (another weapon on purpose)
    const int held = Call(thread, kGetWeaponFromHand, handle, 0, 0).Int();
    const uint32_t inHand = held ? (uint32_t)Call(thread, kGetWeaponType, held).Int() : 0;
    if (inHand == member.weapon->hash) return;
    ToolkitGiveAgain(thread, member, handle);
    if (++g.handFixes <= 3) Log("squad: %s had 0x%08X in its hand a moment after it was armed; given %s again", member.name, (unsigned)inHand, member.weapon->name);
}

// Combat first (plan P1, 2026-12-10; CS:GO's bot tree attacks the enemy it sees before it heals or roams): an opponent
// in sight within its gun's reach is fought, not hidden from, covered from or held for, while the bot is not
// reloading and not badly hurt. Nine blind reviews named "doesn't shoot back / doesn't shoot what it sees" first; the
// fire log (r404c-r407c) had the gun quiet "not fighting" with the target in sight 3 to 10 times as often as it
// fired, nearly all while hiding, going to cover or holding. Lab word oldorder: as before.
const float kEngageWell = 0.4f;
const float kAnswerReachTimes = 1.6f;  // how far past its gun's reach a bot fires back at the one who hit it  // health, as a part of full, below which hiding and cover still come first
const int kEngagesLogged = 12;
bool Engages(Member& member, uint32_t target, float firesWithin, unsigned long now) {
    const bool engages = target != kSlots && MindOn() && !member.special && !g.runAndStun && !LabOption("oldorder") && member.lastClear &&
                         member.lastDistance <= firesWithin && now >= member.mi.reloadUntil && Well(member.health) >= kEngageWell;
    if (engages && !member.engaged) {
        ++g.engages;
        if (g.engages <= kEngagesLogged || LabOption("coverlog"))
            Log("squad: %s takes on the player in slot %u it sees, %.0f m off (health %d), before hiding, cover or holding", member.name,
                (unsigned)target, member.lastDistance, member.health);
    }
    member.engaged = engages;
    return engages;
}

// A dead end (review 10, r410c, and r415c: a bot that spawned in a walled corner or a channel was stopped six to eight
// times in 25 s within a few metres, each stop handled alone: one link left out, a step aside, a jump; the reviewer saw
// it nose to the same brick corner three times). The third stop within kTrapNear in kTrapMs: the nav links round the
// place go for a while, the opponent it was routing to is left alone a moment, and it explores another way (Explore
// looks round for open ground). Lab word notrap: as before.
// (r425c: 16 of 30 such dead ends had the bot stopped at the same place again within 20 s. The links shut were those
// round the bot itself, so no nav way started where it stood and the walk map, untouched, sent it back into the same
// crate pillar: Vega 10 s nose to it. Now the links shut are those ahead of it, the way it could not go, in both maps,
// and it first backs off a couple of steps the way it came, as a player does.)
const int kTrapStops = 3;
const float kTrapNear = 4.0f, kTrapShut = 5.0f;
const float kTrapAhead = 2.0f, kTrapAheadShut = 1.5f, kTrapBack = 2.0f;  // shut round the place this far ahead; back off this far
const unsigned long kTrapBackMs = 900;
const unsigned long kTrapMs = 30000, kTrapShutMs = 60000, kTrapLeaveMs = 8000;
// (Review 17, r462c: a bot closing in on an opponent a few metres off behind a wall, out of sight, pressed into that
// wall for 5 to 9 s, its route through it: Sable at a graffiti wall with the opponent 4 m off, Marlowe nose to a
// container with the opponent 5 to 7 m off; the reviewer read it as seeing through walls. A wall between it and an
// opponent that near ends the way through it at the first stop: it backs off and goes round, the opponent kept.)
const float kTrapFoeNear = 15.0f;  // (10 m missed Vega, r465c: first stop with the opponent 13 m off, 3.9 s more at the wall)
bool FoeBehindWall(const Member& member) {
    return member.target != kSlots && !member.lastClear && member.lastDistance <= kTrapFoeNear;
}
bool Trapped(Member& member, const Spot& here, unsigned long now) {
    if (LabOption("notrap")) return false;
    if (FoeBehindWall(member)) {
        member.trapStops = 0;
        return true;
    }
    member.trapStop[member.trapStops % 3] = here, member.trapStopAt[member.trapStops % 3] = now;
    ++member.trapStops;
    int near = 0;
    for (int i = 0; i < 3 && i < member.trapStops; ++i)
        if (now - member.trapStopAt[i] <= kTrapMs && Between(here, member.trapStop[i]) <= kTrapNear) ++near;
    if (near < kTrapStops) return false;
    member.trapStops = 0;
    return true;
}

// A mark in a thought: for the slow-thought log, and kept for the followed bot's thought log (spectate.inc).
void ThinkMark(Member& member, const char* label) {
    PerfSlowMark(label);
    member.thoughtMark = label;
}

void Think(void* thread, Member& member, uint32_t handle, unsigned long now) {
    PerfScope perfScope(PerfPart::Think);
    PerfSlowScope slowScope(kSlowThinkMs, "think", member.name);
    if (member.vaultAt && now >= member.vaultAt) {
        member.vaultAt = 0;
        PlaceBody(thread, handle, member.vaultTo.x, member.vaultTo.y, member.vaultTo.z);
        member.standSpot = member.stillSpot = member.vaultTo;
        member.standSince = member.stillSince = member.movedAt = now;
    }
    if (member.grenadeLandsAt && now >= member.grenadeLandsAt) {
        member.grenadeLandsAt = member.grenadeReleaseAt = 0;
        GrenadeLands(thread, member, handle, member.tk.grenade ? member.tk.grenade : kGrenade, member.grenadePlace, member.grenadeFuse, now);
    }
    member.lastThink = now;
    member.thinkAt = 0;
    member.thoughtMark = "its start";
    // A fighter that is going down takes no more orders: a new task would get in the way of its death.
    const bool hurt = Call(thread, kGetPedHealth, handle).Int() <= 0 || Call(thread, kIsPedInjured, handle).Bool();
    if (hurt != member.hurt) {
        member.hurt = hurt;
        member.hurtSince = hurt ? (now ? now : 1) : 0;
        if (hurt) Log("squad: %s is going down (life %d)", member.name, member.lives);
    }
    // A body that goes down and never dies: d003 Quinn stood upright at health 0, "going down", from 275 s to the
    // match's end (7.4 minutes, one bot out of play; once in 686 lab runs). A death takes well under a second; past
    // kDyingMostMs the body is ended as a stuck one is, again every kDyingMostMs while it still stands.
    if (hurt && now - member.hurtSince >= kDyingMostMs && now - member.hurtEndedAt >= kDyingMostMs && Living(thread, handle)) {
        member.hurtEndedAt = now;
        EndStuckBody(thread, member, handle, (int)((now - member.hurtSince) / kDyingMostMs), "stands going down at health 0, not dying,");
    }
    if (hurt) return;
    if (g.md.coop && CoopHeld(thread, member, handle, now)) return;  // (Dead Men Walking: held captured, modes.inc)
    Recover(thread, member, handle, now);
    Painkiller(thread, member, handle, now);
    ToolkitEarly(thread, member, handle, now);
    ThinkMark(member, "its health and kit");
    if (Floored(thread, member, handle, now)) return;
    if (Hangs(thread, member, handle, now)) return;
    // Knocked over: no orders while it lies. A body that never gets up again is stood up where it lies.
    if (Call(thread, kIsPedRagdoll, handle, 0).Bool()) {
        if (!member.lyingSince) member.lyingSince = now, member.upAsked = false;
        if (!member.upAsked && now - member.lyingSince >= kLyingStillMs && Call(thread, kGetPedSpeed, handle).Float() < kLyingStillSpeed &&
            !LabOption("slowgetup")) {
            member.upAsked = true;
            Call(thread, kSetPedToAnimated, handle, 1);
            if (++g.upAsked <= 8) Log("squad: %s lies still after %.1f s knocked over; the game is asked to stand it up", member.name, (float)(now - member.lyingSince) / 1000.0f);
        }
        if (now - member.lyingSince < kLyingTooLongMs) return;
        const Spot lies = Where(thread, handle);
        Log("squad: %s lay at (%.1f, %.1f, %.1f) for %lu s and is stood up", member.name, lies.x, lies.y, lies.z, (now - member.lyingSince) / 1000);
        Call(thread, kReviveInjuredPed, handle);
        Call(thread, kSetPedHealth, handle, kFullHealth, 0);
        member.health = kFullHealth;
        PlaceBody(thread, handle, lies.x, lies.y, lies.z + 1.0f);
        member.movedAt = now;
    }
    member.lyingSince = 0;
    if (now >= member.upIgnoreUntil && Call(thread, kIsPedGettingUp, handle).Bool()) {
        if (!member.upSince) member.upSince = now;
        member.standSince = member.movedAt = now;
        if (now - member.upSince < kGettingUpTooLongMs) return;
        const Spot at = Where(thread, handle);
        Log("squad: %s was getting up at (%.1f, %.1f, %.1f) for %lu s and is cut out of it", member.name, at.x, at.y, at.z, (now - member.upSince) / 1000);
        ClearNow(thread, handle);
        member.upSince = 0;
        member.upIgnoreUntil = now + kUpIgnoredMs;
        member.lastOrder = 0;
        member.routeCount = 0;
        return;
    }
    member.upSince = 0;
    ThinkMark(member, "its fall, lying and getting up");
    // (Staying where it threw from is over once it is hit there: review 4, r398c, a bot stood 4 s after a throw and
    // took four hits. It fights on the move again, mind.inc HitLately.)
    if (now < member.throwStayUntil && HitSince(member, member.grenadeReleaseAt, now)) {
        member.holdUntil = member.throwStayUntil = 0;
        if (++g.throwStaysCut <= kThrowStaysLogged) Log("squad: %s is hit where it threw from and moves on", member.name);
    }
    // (Once the arm is down it fights from where it stands until the grenade goes off, when the one it threw at was in
    // sight: r564c Rook threw at a player 23 m off in plain sight and stood 4.8 s, gun quiet, with them in view. Its
    // fight legs move as any other's: standing legs there died 14% more, r577c-r579c split arms. Lab word quietstay:
    // it waits with its gun quiet, as before.)
    if (now < member.throwStayUntil && member.holdUntil == member.throwStayUntil && now >= member.grenadeReleaseAt && member.target != kSlots &&
        member.lastClear && !LabOption("quietstay")) {
        member.holdUntil = 0;
        if (++g.throwStaysFought <= kThrowStaysLogged)
            Log("squad: %s fights from where it threw, %.1f s until its grenade goes off", member.name, (float)(member.throwStayUntil - now) / 1000.0f);
    }
    if (now < member.throwStayUntil && member.holdUntil == member.throwStayUntil && now >= member.grenadeReleaseAt + kThrowShiftAfterMs) ThrowShift(thread, member, handle, now);
    if (now < member.holdUntil) {
        if (member.couldShootMs) member.thinkAt = member.holdUntil;  // (its reaction is due: thought at once after the move)
        return;
    }
    const Spot here = Where(thread, handle);
    member.at = here;
    ThinkMark(member, "a move that holds its orders");
    if (ToolkitKillRoll(thread, member, handle, here, now)) return;
    if (member.jumpAt) {
        Log("squad: %s tried a %s at (%.1f, %.1f, %.1f): %.1f m on, %.1f m up", member.name, member.jumpClimbs ? "climb" : "jump", member.jumpFrom.x,
            member.jumpFrom.y, member.jumpFrom.z, BetweenFlat(here, member.jumpFrom), here.z - member.jumpFrom.z);
        member.jumpAt = 0;
    }
    if (!member.movedAt || Call(thread, kGetPedSpeed, handle).Float() >= kStuckSpeed) member.movedAt = now;
    const bool sent = member.doing != Doing::Nothing && member.doing != Doing::Shooting && member.doing != Doing::Melee;
    if (GoesNowhere(thread, member, handle, here, now)) return;
    // (Standing still, not walking slowly: a bot on a steep stair has points above it too.)
    if (!member.stillSince || Between(here, member.stillSpot) > kVaultStill) member.stillSpot = here, member.stillSince = now;
    if (Frozen(thread, member, handle, here, now)) return;
    ThinkMark(member, "where it is");
    if (sent && now - member.stillSince >= kVaultAfterMs && !EverybodyHeld(now) && Vault(thread, member, handle, here, now)) return;
    ThinkMark(member, "the vault search");
    if (!sent || !member.standSince || Between(here, member.standSpot) > kStandRoom || EverybodyHeld(now)) {
        member.standSpot = here;
        member.standSince = now;
    } else if (now - member.standSince >= kStoodTooLongMs || (now - member.standSince >= PressedMs() && PressedStill(member, now) && Pressing(thread, member, handle, here))) {
        Log("squad: %s has stood at (%.1f, %.1f, %.1f) for %.1f s although sent somewhere", member.name, here.x, here.y, here.z,
            (float)(now - member.standSince) / 1000.0f);
        const bool foeBehind = FoeBehindWall(member);
        if (Trapped(member, here, now)) {
            ++g.trapsLeft;
            if (member.target != kSlots && !foeBehind) member.leaveAloneUntil[member.target] = now + kTrapLeaveMs;
            const int blockedAt = WalkingTo(member);
            float dx = 0, dy = 0;
            if (blockedAt >= 0) dx = member.routeAt[blockedAt].x - here.x, dy = member.routeAt[blockedAt].y - here.y;
            if (dx * dx + dy * dy < 0.01f) {  // (no point it walked to: the way it faces)
                const float heading = Call(thread, kGetPedHeading, handle).Float() / 57.29578f;
                dx = -std::sin(heading), dy = std::cos(heading);
            }
            const float length = std::sqrt(dx * dx + dy * dy);
            member.routeCount = 0;
            member.lastOrder = 0;
            member.standSince = now;
            member.doing = Doing::Nothing;
            if (!std::isfinite(length) || length < 0.01f) {
                const int shut = NavShutNear(here, kTrapShut, now, kTrapShutMs);
                Log("squad: %s was stopped %d times within %.0f m in %lu s: a dead end; %d nav link(s) within %.0f m are left out for %lu s and it "
                    "looks for another way",
                    member.name, kTrapStops, kTrapNear, kTrapMs / 1000, shut, kTrapShut, kTrapShutMs / 1000);
                Explore(thread, member, handle, here, now);
                return;
            }
            dx /= length, dy /= length;
            const Spot ahead{here.x + dx * kTrapAhead, here.y + dy * kTrapAhead, here.z};
            const int navShut = NavShutNear(ahead, kTrapAheadShut, now, kTrapShutMs);
            const int walkShut = WalkMapShutNear(ahead, kTrapAheadShut, kTrapShutMs);
            if (foeBehind) {
                Log("squad: %s is stopped by a wall between it and the player in slot %u (%.0f m off, out of its line of fire); %d nav and %d walk map "
                    "link(s) ahead of it are left out for %lu s and it backs off to go round",
                    member.name, member.target, member.lastDistance, navShut, walkShut, kTrapShutMs / 1000);
            } else {
                Log("squad: %s was stopped %d times within %.0f m in %lu s: a dead end; %d nav and %d walk map link(s) ahead of it are left out "
                    "for %lu s and it backs off to look for another way",
                    member.name, kTrapStops, kTrapNear, kTrapMs / 1000, navShut, walkShut, kTrapShutMs / 1000);
            }
            Call(thread, kTaskGoStraightToCoord, handle, here.x - dx * kTrapBack, here.y - dy * kTrapBack, here.z, 2, 20000);
            member.holdUntil = now + kTrapBackMs, member.holdWhy = "kTrapBackMs";
            member.routeLeg = -1;
            member.orderedCount = 0;
            return;
        }
        // (A body it was going to loot lies beyond what stopped it: another one, or none, for a while.)
        if (member.doing == Doing::Goal && member.modeGoal == kGoalLoot) member.lootNotBefore = now + kLootStuckMs;
        const int walkingTo = WalkingTo(member);
        if (walkingTo >= 0) {
            const Spot to = member.routeAt[walkingTo];
            Log("squad: ... its order was %s to (%.1f, %.1f, %.1f), %.1f m away, %.1f m up (route point %d of %d, next %d, order %lu ms ago); "
                "it faces %.0f, the way there is %.0f; speed %.2f",
                PointRoutes() ? "a point route, now on its way" : "straight", to.x, to.y, to.z, BetweenFlat(here, to), to.z - here.z, walkingTo,
                member.routeCount, member.routeNext, now - member.lastOrder,
                Call(thread, kGetPedHeading, handle).Float(), std::atan2(-(to.x - here.x), to.y - here.y) * 57.29578f,
                Call(thread, kGetPedSpeed, handle).Float());
        }
        Log("squad: ... it is %s; body %lu s old, health %d%s%s%s%s%s%s%s%s", DoingText(member), (now - member.bodySince) / 1000,
            Call(thread, kGetPedHealth, handle).Int(), Call(thread, kIsPedInCombat, handle).Bool() ? ", in combat" : "",
            Call(thread, kIsPedInMeleeCombat, handle).Bool() ? ", in melee" : "", Call(thread, kIsPedFleeing, handle).Bool() ? ", fleeing" : "",
            Call(thread, kIsPedRagdoll, handle, 0).Bool() ? ", ragdoll" : "", Call(thread, kIsPedGettingUp, handle).Bool() ? ", getting up" : "",
            Call(thread, kIsPedInAir, handle).Bool() ? ", in the air" : "", Call(thread, kIsPedWaitingForWorldCollision, handle).Bool() ? ", waiting for collision" : "",
            Call(thread, kIsPedInjured, handle).Bool() ? ", injured" : "");
        {
            float ground = 0;
            const int found = GroundUnder(here.x, here.y, here.z + kProbeFrom, &ground);
            Log("squad: ... ground probe says %s (ground at %.1f, the body's place is %.1f above it); the human is %.0f m away",
                found < 0 ? "nothing (probe not usable)" : found ? "floor" : "no floor", ground, here.z - ground,
                g.player ? Between(here, Where(thread, g.player)) : -1.0f);
        }
        LogOrders(member.slot, now);
        if (walkingTo >= 0 && Call(thread, kGetPedSpeed, handle).Float() < kNotMovingSpeed) {
            const Spot to = member.routeAt[walkingTo];
            float off = std::fabs(Call(thread, kGetPedHeading, handle).Float() - std::atan2(-(to.x - here.x), to.y - here.y) * 57.29578f);
            off = std::isfinite(off) ? std::fmod(off, 360.0f) : 0.0f;  // (no loop: a huge value would never come down)
            if (off > 180.0f) off = 360.0f - off;
            if (off > kNotTurned && BetweenFlat(here, to) > kAtPoint) {
                Log("squad: ... it has not even turned that way: it does not answer orders and is cut out of what it is doing");
                ClearNow(thread, handle);
                member.standSince = now;
                member.lastOrder = 0;
                member.routeLeg = -1;
                member.orderedCount = 0;
                return;
            }
        }
        // Another body in the way (two bots that meet in a narrow place, or the human standing about): a step to
        // the right, as the other bot does, and the map is not to blame.
        float nearest = kBodyInTheWay;
        const char* who = nullptr;
        // (Not the lab's own player under spectate: it has no collision and is kept under the camera, right by the
        // filmed bot, so every stop of that bot was taken for the human in its way and only stepped aside: r418c, Rook
        // stood 23 times in one place, 67 s; r417c, 6 s at a ledge it should have climbed. Lab word humanway: as before.)
        const bool humanCounts = g.player && (!HumanOutOfPlay() || LabOption("humanway"));
        if (humanCounts && Between(here, Where(thread, g.player)) < nearest) nearest = Between(here, Where(thread, g.player)), who = "the human";
        for (int i = 0; i < g.count; ++i) {
            const Member& other = g.members[i];
            if (&other == &member || other.step != Step::Fighting) continue;
            const float away = Between(here, Where(thread, BridgeSlotHandle(other.slot)));
            if (away < nearest) nearest = away, who = other.name;
        }
        if (who && walkingTo >= 0) {
            const Spot to = member.routeAt[walkingTo];
            const float dx = to.x - here.x, dy = to.y - here.y, length = std::sqrt(dx * dx + dy * dy);
            if (length > 0.1f) {
                Log("squad: ... %s is in its way (%.1f m): it steps aside", who, nearest);
                Call(thread, kTaskGoStraightToCoord, handle, here.x + (dy * kStepAside + dx * 0.5f) / length, here.y + (-dx * kStepAside + dy * 0.5f) / length,
                     here.z, 3, 20000);
                member.standSince = now;
                member.holdUntil = now + kStepAsideMs, member.holdWhy = "a step aside from a body in its way";
                member.lastOrder = 0;
                member.routeLeg = -1;
                member.orderedCount = 0;
                return;
            }
        }
        member.standSince = now;
        BeCareful(member, now);  // (the link it stands on goes at once, in Unstick)
        member.lastOrder = 0;
        if (Unstick(thread, member, handle, true, now)) return;
    }
    ThinkMark(member, "the stuck check");
    if (!member.armed) {
        if (!ArmNow(thread, member, now)) return;
        Arm(thread, member, handle, here);
        const unsigned long waited = now - member.bodySince;
        ++g.armed, g.armedMs += waited;
        if (waited < kArmAfterMs) ++g.armedEarly, member.handLookAt = now + kHandLookMs;
    }
    HandLook(thread, member, handle, now);
    if (g.payneKiller || g.runAndStun) {
        SlotInfo mine;
        const int team = BridgeSlot(member.slot, &mine) ? mine.team : -1;
        TakeSide(thread, member, handle, team);
        if (g.payneKiller) {
            if (team == 1 && !member.special) ArmSpecial(thread, member, handle);
        } else if (team >= 0 && (team == 1) != member.special) {
            ArmForRunAndStun(thread, member, handle, team == 1);
            if (!member.armed) return;
        }
    }

    // Dead Men Walking: the human's partner against the mode script's own enemies (modes.inc).
    if (g.md.coop && !g.learn) {
        CoopPartner(thread, member, handle, here, now);
        return;
    }
    if (g.parade) {
        member.target = kSlots;
        member.doing = Doing::Exploring;
        if (g.player && now - member.lastOrder >= kChaseAgainMs) {
            CommandResult spot = Call(thread, kGetOffsetFromPed, g.player, ((float)member.slot - 2.0f) * 1.5f, 4.0f, 0.0f);
            const Spot there{spot.Float(0), spot.Float(1), spot.Float(2)};
            if (Between(here, there) > 1.5f) Call(thread, kTaskFollowNavMeshToCoord, handle, there.x, there.y, there.z, 3, 20000, 0.25f, 0, 0);
            member.lastOrder = now;
        }
        return;
    }
    ThinkMark(member, "its arms and mode");
    const uint32_t target = g.learn ? kSlots : ChooseTarget(thread, member, handle, here, now);
    member.choseAt = now;
    ThinkMark(member, "the target choice");
    // (Lab word hitlog: what a bot hit a moment ago goes for. Review 5, r399c: bots on their way to a strong position
    // ran on through five hits with no target, and the log said nothing of them.)
    if (g.hitLog && member.dm.hitAt && now - member.dm.hitAt < kHitAlertsMs) {
        Log("squad: hitlog: %s, hit %.1f s ago by slot %d, takes slot %d (%s, %.0f m) while %s%s%s", member.name, (float)(now - member.dm.hitAt) / 1000.0f,
            now < member.mi.whoHitUntil ? (int)member.mi.whoHit : -1, target == kSlots ? -1 : (int)target, member.lastClear ? "in sight" : "not in sight",
            member.lastDistance, DoingText(member), target == kSlots ? "; its hitter: " : "", target == kSlots ? member.hitterSkipped : "");
    }
    if (MindOn()) MindEntry(member, target, now), MindSaw(thread, member, target, now);
    if (!g.learn) ToolkitBurst(thread, member, handle, here, target, now), ToolkitSideSwap(thread, member, handle, target, now);
    ThinkMark(member, "the senses");
    // (Lab words style1..style4, stylemix: one of four bot logics takes the fight and drives the body through the pad;
    // Think goes on only to close in on one it does not see. style.inc.)
    if (StyleThink(thread, member, handle, here, target, now)) return;
    const bool styled = member.st.style != kStyleNone, arched = IsArch(member.st.style);
    // (An objective player goes for its mode's goal and fights only who is upon it.)
    const bool minds = target != kSlots && !(PersonaOf(member) == Persona::Objective && member.traits != &kTraits[0] && member.lastDistance > kObjectiveFights);
    if (!g.deathmatch && !g.learn && now >= member.noGoalUntil && PlayGoal(thread, member, handle, here, minds, now)) return;
    // (Hit by the one it sees: it fires back first, then hides, backs off or breaks off: mind.inc AnswersFirst.)
    const bool answers = MindOn() && AnswersFirst(member, target, now);
    if (answers) AnswerCounted(member, target, now);
    // (Combat first, plan P1: an opponent it sees within its gun's reach is fought before it hides, takes cover or
    // holds an angle, as CS:GO's bots attack before anything else. Engages.)
    // (A scope or a match barrel lets it stand and shoot from farther, a suppressor from less far: toolkit.inc.)
    const float standsWithin = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
    // A bot that fights on the move (mind.inc) fires at an opponent in its line of fire anywhere within its gun's reach,
    // closing in as it fires: it no longer runs at them with its gun down until it is near enough to stand and shoot.
    const float firesWithin = MindOn() && !Classic("oldrange") ? std::max(standsWithin, member.weapon->range * member.tk.rangeTimes) : standsWithin;
    const bool fights = answers || Engages(member, target, firesWithin, now);
    if (!answers && !styled && BackOff(thread, member, handle, here, target, now)) return;
    if (g.runAndStun && !member.special && target != kSlots && RunFromStunner(thread, member, handle, here, target, now)) return;
    if (target == kSlots || now >= member.hideUntil + 1000) {
        if (member.hideUntil || member.ducked) StandUp(thread, member, handle);
    }
    ThinkMark(member, "the goal and backing off");
    if (target == kSlots) {
        ToolkitStand(thread, member, handle);
        if (!g.learn && (Loot(thread, member, handle, here, now) || ModesIdle(thread, member, handle, here, now) || BrainIdle(thread, member, handle, here, now) || Follow(thread, member, handle, here, now) ||
                         Hold(thread, member, handle, here, now))) {
            return;
        }
        ThinkMark(member, "the idle choices");
        Explore(thread, member, handle, here, now);
        return;
    }
    member.following = false;
    const uint32_t targetHandle = BridgeSlotHandle(target);
    const bool sameTarget = target == member.target && member.doing != Doing::Exploring && member.doing != Doing::Nothing;
    if (!sameTarget) {
        Call(thread, kRegisterTarget, handle, targetHandle);
        member.progressAt = 0;
    }
    member.exploringSince = 0;
    if (member.lastClear) member.lastClearAt = now, member.lastClearWhom = target;
    // Hit from where it was not looking: it turns on them (mind.inc).
    if (MindOn() && !styled && (MindFlick(thread, member, handle, here, target, now) || MindSpraying(member, targetHandle, now))) {
        member.doing = Doing::Shooting;
        member.target = target;
        return;
    }
    // Under fire from some way off: a shootdodge (dive.inc) or a roll out of the line of fire (toolkit.inc).
    if (!styled && (ToolkitDive(thread, member, handle, here, targetHandle, now) || ToolkitRoll(thread, member, handle, here, targetHandle, now))) {
        member.doing = Doing::Shooting;
        member.target = target;
        return;
    }
    ThinkMark(member, "the flick, dive and roll");
    // (An architecture throws its own grenades: arch.inc.)
    if (!arched && ThrowGrenade(thread, member, handle, here, target, targetHandle, now)) {
        ToolkitStand(thread, member, handle);
        return;
    }
    ThinkMark(member, "the grenade");
    // (The native cover trial hands hurt bots to the game's cover task before their own hiding.)
    const bool nativeFirst = LabOption("nativecover") && !g.runAndStun;
    if (!styled && nativeFirst && !fights && TakeCover(thread, member, handle, here, targetHandle, now)) {
        ToolkitStand(thread, member, handle);
        member.doing = Doing::Shooting;
        member.target = target;
        member.moveUntil = 0;
        return;
    }
    // Seen from beyond its gun's reach (its opponent has a clear line to it): out of their sight first, as a player
    // with a short gun does, instead of a run at them across open ground. Review 15 (r450c): Vega sprinted at opponents
    // in view from 33 to 53 m with an Uzi, was hit 3 or 4 times before a shot, and went 0 and 9. Once per kOpenRunGapMs.
    // Lab word openrun: as before.
    // (Hit by that opponent just now, out-gunned at that range: out of their sight at once, not up to 15 s later. Blind
    // review 21, r515c: Vega with a sawn-off took nine hits from 28 m on a catwalk, closing in along a learned route with
    // the gun quiet, before it went for cover. Lab word oldoutgun: the gap as before.)
    const bool outgunned = member.dm.hitAt && now - member.dm.hitAt < kOutgunnedHitMs && member.mi.whoHit == target &&
                           member.lastDistance > firesWithin * kAnswerReachTimes && !LabOption("oldoutgun");
    if (!fights && !styled && !g.runAndStun && member.lastClear && member.lastDistance > firesWithin && member.lastDistance >= kCoverFightFrom &&
        now - member.openRunAt >= (outgunned ? kOutgunnedGapMs : kOpenRunGapMs) && !member.hideUntil && !LabOption("openrun") &&
        (outgunned || Call(thread, kHasPedClearLosToPed, targetHandle, handle).Bool())) {
        if (outgunned) {
            ++g.outgunned;
            if (g.outgunned <= kOpenRunsLogged)
                Log("squad: %s is hit by the player in slot %u from %.0f m, beyond its gun's reach: out of their sight at once", member.name,
                    (unsigned)target, member.lastDistance);
        }
        member.openRunAt = now;
        member.mi.coverOwedUntil = now + kHitCoverWithinMs;
        member.mi.coverForReload = false;
        if (++g.openRuns <= kOpenRunsLogged) {
            Log("squad: %s is in sight of the player in slot %u, %.0f m off, beyond its gun's reach (%.0f m): it gets out of their sight first", member.name,
                (unsigned)target, member.lastDistance, firesWithin);
        }
    }
    if (!styled && (Hides(thread, member, handle, here, target, targetHandle, now) ||
        (!g.runAndStun && !fights && GoesToHide(thread, member, handle, here, target, targetHandle, now)))) {
        ToolkitStand(thread, member, handle);
        member.doing = Doing::Shooting;
        member.target = target;
        return;
    }
    ThinkMark(member, "hiding");
    if (!(g.runAndStun) && !styled && !nativeFirst && !fights && TakeCover(thread, member, handle, here, targetHandle, now)) {
        ToolkitStand(thread, member, handle);
        member.doing = Doing::Shooting;
        member.target = target;
        member.moveUntil = 0;
        return;
    }

    // How it takes this fight (brain.inc): holding an angle, waiting, breaking off and lying in wait are the brain's.
    ThinkMark(member, "the cover task");
    if (!styled && !fights && BrainFight(thread, member, handle, here, target, targetHandle, now)) return;
    ThinkMark(member, "the brain's fight");

    // Shoot or close in?
    const bool wasShooting = sameTarget && (member.doing == Doing::Shooting || member.doing == Doing::Melee);
    // (Hit by the one it sees, it fires back past its gun's usual reach too: review 10, r410c, hits at 25 to 38 m went
    // unanswered, the gun quiet while closing in. Lab word oldanswer: as before.)
    // (Nor does it walk on along its route with an opponent in plain sight just past its gun's reach: it fires from up to
    // kAnswerReachTimes that, as players do with any gun. r503c: 1171 frames with the target in sight on a learned route,
    // gun quiet; review 15, Vega's Uzi at 49 m. Lab word nearfire: as before.)
    const float answersWithin = (answers && !LabOption("oldanswer")) || !LabOption("nearfire") ? firesWithin * kAnswerReachTimes : firesWithin;
    bool shoot = member.lastClear && member.lastDistance <= answersWithin;
    if (!shoot && wasShooting && now - member.lastClearAt < kLostSightMs && member.lastDistance <= firesWithin + kShootSlack) shoot = true;
    if (styled) shoot = false;  // (its style fights; Think only closes in: style.inc)

    // Shooting that hurts nobody (the target stands behind a railing, or too far for this bot's aim) must not go on
    // for ever: after a while the bot pushes closer for a few seconds, then shoots again.
    const int targetHealth = Call(thread, kGetPedHealth, targetHandle).Int();
    if (!wasShooting || targetHealth <= member.effectFrom - kRealHurt) member.effectAt = now, member.effectFrom = targetHealth;
    // (Hurting its opponent earns adrenaline, as a player's hits do.)
    if (wasShooting && targetHealth > 0 && member.targetHealth > targetHealth) ToolkitAdrenaline(member, kAdrenalinePer40 * (float)(member.targetHealth - targetHealth) / 40.0f);
    member.targetHealth = targetHealth;
    // (A sore bot loses patience sooner: banter.h.)
    const unsigned long patience = (unsigned long)(kNoEffectMs / BanterTemper(member.slot, now).hurry);
    if (wasShooting && shoot && now >= member.pushUntil && now - member.effectAt >= patience && member.lastDistance > kChargeTo) {
        member.pushUntil = now + kPushMs;
        member.charges = member.lastDistance <= kPushTo + 1.0f;
        member.effectAt = now, member.effectFrom = targetHealth;
        // (Twice in a row at arm's length: no miss explains that, something stands between that the sight test does not
        // see. r398c: two bots shot at each other 2 m apart for three minutes, neither hurt. It leaves that one alone a
        // while: ChooseTarget. Lab word keepbare: as before.)
        const bool again = member.noEffectWhom == target && now - member.noEffectAt <= 2 * patience + kPushMs;
        member.noEffectWhom = target, member.noEffectAt = now;
        const bool giveUp = again && member.lastDistance <= kBareWithin && !LabOption("keepbare");
        if (giveUp) {
            member.leaveAloneUntil[target] = now + kBareLeaveMs;
            member.pushUntil = 0, member.noEffectWhom = kSlots;
        }
        Log("squad: %s has shot at slot %u for %lu s without hurting them (%.0f m away); %s", member.name, (unsigned)target,
            patience / 1000, member.lastDistance, giveUp ? "leaves them alone a while" : member.charges ? "goes right up to them" : "pushes closer");
    }
    if (member.pushAfter && now >= member.pushAfter) {  // (its grenade has gone off: in after it)
        member.pushAfter = 0;
        member.pushUntil = now + kPushMs;
        member.charges = false;
    }
    // (A bot that fights on the move pushes in firing, its legs toward them: mind.inc. Before, it ran in with its gun
    // down: the owner's "runs at me without firing". Lab word oldpush.)
    const bool pushing = Pushing(member, now);
    if (pushing && (!MindOn() || Classic("oldpush"))) shoot = false;

    // A bot needs a moment to react before its first shot: longer when the opponent turned up away from where it faces
    // (surprised). It thinks again the moment that is over, not at its next turn (the turns are half a second apart:
    // every bot took that long at least, the scorecard's reactions of 0.7 to 2 s, 2026-12-02).
    if (!shoot || target != member.couldShootWhom) member.couldShootSince = 0;
    if (shoot && !wasShooting) {
        if (!member.couldShootSince) {
            const float toward = HeadingTo(member.at, Where(thread, targetHandle));
            const bool surprised = MindOff(Call(thread, kGetPedHeading, handle).Float(), toward) > kSurpriseOff &&
                                   !(now < member.mi.lookUntil && MindOff(member.mi.lookHeading, toward) <= kSurpriseOff);
            member.couldShootSince = now, member.couldShootWhom = target;
            member.couldShootMs = ToolkitReactMs(member, surprised, now);
            if (surprised) ++g.mi.surprises;
        }
        if (now - member.couldShootSince < member.couldShootMs) {
            if (!Classic("oldreact")) member.thinkAt = member.couldShootSince + member.couldShootMs;
            return;
        }
        if (member.couldShootMs) {  // (counted once; late: the thought owed at its reaction's end came later than meant)
            const unsigned long took = now - member.couldShootSince;
            ++g.mi.reactions, g.mi.reactionMs += took, g.mi.reactionPlannedMs += member.couldShootMs;
            if (took > member.couldShootMs + 150) ++g.mi.reactionsLate;
            member.couldShootMs = 0;
        }
    }

    ThinkMark(member, "the reaction");
    Doing doing;
    if (shoot) {
        // (A stunner of Run and Stun stuns from a few metres and then goes in to strike: only a strike brings a
        // runner over to the stunners.)
        const float strikeWithin = g.runAndStun && member.special ? member.weapon->shootWithin : member.traits->strikes;
        doing = member.lastDistance <= strikeWithin && now - member.lastMelee >= kMeleeEveryMs ? Doing::Melee : Doing::Shooting;
        // (Review 22, r523c: Rook swung twice at a player 1-2 m off who had stepped round him, his body 150-160 degrees
        // off them, and was shot down with his rifle pointed away. A player strikes only at one in front of them;
        // one beside or behind is turned on and shot (the fight's fast turn). Lab word blindstrike: as before.)
        if (doing == Doing::Melee && member.doing != Doing::Melee && !LabOption("blindstrike") &&
            FacingOff(thread, handle, here, Where(thread, targetHandle)) > kStrikeFaces) {
            doing = Doing::Shooting;
            if (++g.strikesTurned <= kStrikesTurnedLogged) {
                Log("squad: %s does not strike at the player in slot %u beside or behind it (%.1f m): it turns and shoots", member.name, (unsigned)target,
                    member.lastDistance);
            }
        }
        // (The strike is let finish, and no longer: review 9, r406c, three bots stood face to face 1.5 s after a strike
        // and were shot. Past kMeleeSwingMs it holds only while the game still has the body in its melee. Lab word
        // longstrike: the whole kMeleeTakesMs, as before.)
        const unsigned long struck = now - member.lastOrder;
        const bool swinging = member.doing == Doing::Melee && (struck < kMeleeSwingMs || LabOption("longstrike") || Call(thread, kIsPedInMeleeCombat, handle).Bool());
        if (sameTarget && member.doing == Doing::Melee && struck < kMeleeTakesMs && swinging) {
            doing = Doing::Melee;  // let the strike finish
        } else if (doing == Doing::Melee) {
            ToolkitStand(thread, member, handle);
            // (From behind, or at an opponent nearly down: the grab finisher, toolkit.inc.)
            if (!ToolkitGrapple(thread, member, handle, target, targetHandle, targetHealth, now)) {
                Call(thread, kTaskMeleeLite, handle, targetHandle, 1);
                member.lastMelee = member.lastOrder = now;
                LabShowcase(member, kShowMelee, now);
            }
        } else if (MindOn()) {
            ThinkMark(member, "the fight");
            MindFight(thread, member, handle, here, target, targetHandle, sameTarget, now);  // (on the move and firing: mind.inc)
        } else if (FightMove(thread, member, handle, here, targetHandle, targetHealth, sameTarget && member.doing == Doing::Shooting, now)) {
            ToolkitStand(thread, member, handle);  // (on the move between two bursts)
        } else if (!sameTarget || member.doing != Doing::Shooting || now - member.lastOrder >= ToolkitBurstMs(member) + ToolkitPauseMs(member, now)) {
            Call(thread, kAddAmmoToPed, handle, member.weapon->hash, kStartAmmo / 10, 0);
            if (FireTrial(now) >= 0) SetFire(thread, member, handle, now);
            ToolkitCrouch(thread, member, handle, standsWithin, now);
            SetSure(thread, member, handle, target, now);
            Call(thread, kTaskShootAtPed, handle, targetHandle, (int)ToolkitBurstMs(member), kFiringPattern, 1, 0, 0);
            member.lastOrder = member.burstAt = now;
        }
        member.progressAt = 0;
    } else {
        ThinkMark(member, member.lastClear ? "closing in on one it sees" : "closing in");
        member.moveUntil = 0;
        ToolkitStand(thread, member, handle);
        // Closing in: with the game's attack move, then a plain walk on the nav mesh, then along the walk map, then
        // in a straight line. Each gets a few seconds to get the bot somewhere. Without a nav mesh the first two
        // do nothing, so there it starts with the walk map.
        const bool wasMoving = sameTarget && (member.doing == Doing::ClosingIn || member.doing == Doing::Walking ||
                                              member.doing == Doing::Trail || member.doing == Doing::Straight);
        if (!sameTarget) member.trailFails = 0, member.careful = false;
        // (With nav data of its own for the level the bot takes its routes on it: round open ground, out of the sight of
        // where its opponent was last seen.)
        if (NoNavMesh() || NavReady()) doing = member.trailFails < kTrailTries ? Doing::Trail : Doing::Straight;
        else if (wasMoving && member.doing != Doing::ClosingIn && !member.lastClear) doing = member.doing;
        else doing = Doing::ClosingIn;
        if (!wasMoving) member.progressAt = 0;
        if (!wasMoving || doing != member.doing) member.moveSince = now;
        // (Honest senses: an opponent out of sight is looked for where it was last known to be; there, with nobody to
        // be seen, it is forgotten and the bot looks round.)
        const Spot real = Where(thread, targetHandle);
        Spot there = real;
        int thereWalker = (int)target;  // (a remembered place is gone to as a place, not on the opponent's own trail)
        if (HonestSenses() && !member.lastClear && Knows(member, target, now)) {
            there = member.mi.know[target];
            thereWalker = -1;
            // (Still noticing them: one who really is that near is not given up on.)
            if (BetweenFlat(here, there) <= kSearchedWithin && std::fabs(here.z - there.z) <= kOtherFloor && Between(here, real) > kFootstepsWithin) {
                Log("squad: %s is where it last knew slot %u to be (%s %.1f s ago): nobody there", member.name, (unsigned)target,
                    kKnowWords[member.mi.knowHow[target]], (float)(now - member.mi.knowAt[target]) / 1000.0f);
                Forget(member, target);
                member.target = kSlots;
                member.doing = Doing::Nothing;
                return;
            }
        }
        // A flanker comes at an opponent it cannot see from the side; so does one of the best with teamwork when a
        // team mate already has that opponent under fire. The side stays the same for the whole approach.
        Spot toward = there;
        if (!member.lastClear && member.lastDistance > kFlankFrom && Flanks(member, target)) {
            const float dx = there.x - here.x, dy = there.y - here.y, length = std::sqrt(dx * dx + dy * dy);
            const float wide = BrainFlankWide(member), side = (float)BrainFlankSide(member);
            const Spot beside{there.x - dy / length * wide * side, there.y + dx / length * wide * side, there.z};
            if (length > 1.0f && HasFloor(beside)) toward = beside;
        }
        ThinkMark(member, "the flank");
        if (doing == Doing::Trail && !FollowTrail(thread, member, handle, here, there, thereWalker, now)) doing = Doing::Straight;
        ThinkMark(member, "its way there");
        if (doing == Doing::Straight && !member.lastClear && std::fabs(there.z - here.z) > kOtherFloor) {
            // No way known, and a straight line does not lead to another floor: look for a way by exploring.
            member.leaveAloneUntil[target] = now + kLeaveAloneMs;
            Explore(thread, member, handle, here, now);
            return;
        }
        const bool byRoute = doing == Doing::ClosingIn || doing == Doing::Walking;
        bool nowhere = GettingNowhere(member, here, now, byRoute);
        if (!nowhere && !member.lastClear && Stalled(member, member.moveSince, now)) {
            nowhere = true;
            member.progressAt = now;
            if (byRoute) RouteFailed();
        }
        if (nowhere && Unstick(thread, member, handle, doing == Doing::Trail, now)) return;
        if (nowhere) {
            member.moveSince = now;  // the next way of moving gets its own time
            if (doing == Doing::ClosingIn) {
                doing = Doing::Walking;
                Log("squad: %s is getting nowhere closing in on slot %u (%.0f m away); tries walking the nav mesh", member.name,
                    (unsigned)target, member.lastDistance);
            } else if (doing == Doing::Walking) {
                doing = FollowTrail(thread, member, handle, here, there, thereWalker, now) ? Doing::Trail : Doing::Straight;
                Log("squad: %s is getting nowhere walking up to slot %u (%.0f m away); tries %s", member.name, (unsigned)target,
                    member.lastDistance, doing == Doing::Trail ? "a learned route" : "a straight line");
            } else if (doing == Doing::Trail) {
                ++member.trailFails;  // (Unstick blamed the link it was stopped on)
            } else {
                Log("squad: %s cannot get to the player in slot %u (%.0f m away) and leaves them alone for %lu s", member.name,
                    (unsigned)target, member.lastDistance, kLeaveAloneMs / 1000);
                member.leaveAloneUntil[target] = now + kLeaveAloneMs;
                Explore(thread, member, handle, here, now);
                return;
            }
        }
        // (A straight line at an opponent it does not see, on a level with nav data, is what is left when no way is
        // known: most often the links it was stopped on are left out a while, and the line runs into the wall between
        // them: p002 drill 22, 12 presses in one hunt, the bot walking at the wall again and again. Straight only when
        // the game's probe finds the line clear; else the way through the links left out; else another way, exploring.)
        if (doing == Doing::Straight && NavReady() && !member.lastClear && !StraightClear(here, toward)) {
            const bool routed = FollowTrail(thread, member, handle, here, there, thereWalker, now, true);
            if (++g.straightBlocked <= kStraightBlockedLogged) {
                Log("squad: %s has no way to slot %u (%.0f m away) and a straight line there meets a wall: %s", member.name, (unsigned)target,
                    member.lastDistance, routed ? "it takes the way through the links left out" : "it looks for another way");
            }
            if (!routed) {
                member.leaveAloneUntil[target] = now + kNoWayLeaveMs;
                Explore(thread, member, handle, here, now);
                return;
            }
            doing = Doing::Trail;
        }
        if (doing != Doing::Trail && (!sameTarget || doing != member.doing || now - member.lastOrder >= kChaseAgainMs)) {
            if (doing == Doing::Walking) {
                Call(thread, kTaskFollowNavMeshToCoord, handle, toward.x, toward.y, toward.z, TravelPace(member, now), 20000, 0.25f, 0, 0);
            } else if (doing == Doing::Straight) {
                Call(thread, kTaskGoStraightToCoord, handle, toward.x, toward.y, toward.z, TravelPace(member, now), 20000);
            } else {
                Call(thread, kTaskAttackMoveWhileAimingAtPed, handle, toward.x, toward.y, toward.z, targetHandle, 1,
                     member.lastClear && !pushing ? member.weapon->stopShort * member.traits->stands : kStopShortBlocked, -1.0f, -1.0f, 3);
            }
            member.lastOrder = now;
        }
        if (doing != member.doing && (doing == Doing::Trail || member.doing == Doing::Trail)) {
            Log("squad: %s %s to slot %u (%.0f m away; walk map %d point(s))", member.name,
                doing == Doing::Trail ? "follows a learned route" : "has no learned route", (unsigned)target, member.lastDistance, WalkMapPoints());
        }
    }
    const bool shootingBefore = member.doing == Doing::Shooting || member.doing == Doing::Melee;
    const bool shootingNow = doing == Doing::Shooting || doing == Doing::Melee;
    if (!sameTarget || shootingBefore != shootingNow) {
        Log("squad: %s %s the player in slot %u (%.0f m away, line of fire %s; %s)", member.name, shootingNow ? "shoots at" : "closes in on",
            (unsigned)target, member.lastDistance, member.lastClear ? "clear" : "blocked", SenseOf(member, target, now));
    }
    member.doing = doing;
    member.target = target;
}

// Lab aid: a newly loaded build of this library takes over the bots the last build brought into the running match.
void TakeOver(void* thread, unsigned long now) {
    if (!BridgeRecallBots(now)) return;
    for (uint32_t slot = 1; slot < kSlots && g.count < kMaxBots; ++slot) {
        const char* name = BridgeBotName(slot);
        SlotInfo info;
        if (!name || !BridgeSlot(slot, &info)) continue;
        Member& member = g.members[g.count++];
        member = Member{};
        member.slot = slot;
        member.name = name;
        member.who = CharacterOf(name);
        member.traits = TraitsFor(member.who);
        member.skill = SkillWanted(slot);
        member.since = now;
        member.target = kSlots;
        member.lives = 1;
        const uint32_t handle = BridgeSlotHandle(slot);
        if (info.joinState != 0) member.step = Step::Joining;
        else if (Living(thread, handle)) NewBody(thread, member, handle, now), member.adopted = true;
        else member.step = Step::Down;
        if (member.step != Step::Joining) BanterJoined(slot, name, now);
        Log("squad: took over %s in player slot %u (%s)", name, (unsigned)slot,
            member.step == Step::Joining ? "joining" : member.step == Step::Down ? "down" : "fighting");
    }
    // (A match that already has bots is past its setting up: more may join at once.)
    if (g.count) g.playerPlaced = true, g.placedAt = now;
}

// Native finish (batch 5): a bot that leaves in a huff, and the one that comes in its place a while later.
const unsigned long kReplaceAfterMs = 20000, kReplaceSpanMs = 15000, kReplaceRetryMs = 10000;
const int kReplaceTries = 3;

// Whether the match lets a bot leave now: the versus modes where a player who leaves is simply gone (not Gang Wars'
// rounds, Payne Killer's specials, Run and Stun's stunners or a co-op match).
bool QuitAllowed() {
    return BridgeTableKnown() && !g.md.coop && !g.payneKiller && !g.runAndStun && g.round < 0 && !g.md.lms && !BridgeLeaving() && g.player;
}

void Vendetta(uint32_t holder, int target, const char* why);

const unsigned long kQuitTriesMs = 10000;  // (a body that is being made again cannot leave at that moment)

void RageQuit(void* thread, Member& member, unsigned long now) {
    if (!QuitAllowed() || !BridgeLeave(thread, member.slot)) {
        if (now - member.quitSince < kQuitTriesMs) return;
        member.quitSince = 0;
        Log("squad: %s wanted to leave in a huff, but the match did not let it; it stays", member.name);
        return;
    }
    member.quitSince = 0;
    Vendetta(member.slot, -1, "it left");
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        if (g.vendetta[slot] == (int)member.slot) Vendetta(slot, -1, "its target left");
        if (g.vendettaNext[slot] == (int)member.slot) g.vendettaNext[slot] = -1;
    }
    BanterLeft(member.slot);
    member.step = Step::Away;
    member.since = now;
    member.target = kSlots;
    member.backAt = now + kReplaceAfterMs + Dice(kReplaceSpanMs);
    ++g.quits;
    Log("squad: %s left the match in a huff (slot %u); another bot comes in %lu s", member.name, (unsigned)member.slot, (member.backAt - now) / 1000);
}

// A character that is not in the match (nor the one that left).
const Character* Newcomer(const Member& leaving) {
    const int start = (int)Dice((uint32_t)kCharacterCount);
    for (int tries = 0; tries < kCharacterCount; ++tries) {
        const Character* one = &kCharacters[(start + tries) % kCharacterCount];
        bool used = one == leaving.who;
        for (int i = 0; i < g.count && !used; ++i) used = g.members[i].who == one;
        if (!used) return one;
    }
    return nullptr;
}

void Replace(void* thread, Member& member, unsigned long now) {
    const Character* who = Newcomer(member);
    const char* left = member.name;
    if (!who || !g.player || BridgeLeaving() || Call(thread, kSevPlayerIsValidSlot, member.slot).Bool() ||
        !PutIn(thread, member, member.slot, who, (int)(&member - g.members), g.player, now)) {
        if (++g.replaceFails >= kReplaceTries) {
            Log("squad: no bot could take %s's place in slot %u; the match goes on with one bot fewer", left, (unsigned)member.slot);
            member.backAt = ~0ul;
        } else {
            member.backAt = now + kReplaceRetryMs;
        }
        return;
    }
    ++g.replaced;
    Log("squad: %s takes the place of %s, who left", member.name, left);
    BridgeKeepNote(now);
}

void WorkOn(void* thread, Member& member, unsigned long now) {
    LabBot labBot(member.slot);
    g_orderNow = now;
    if (member.step == Step::Away) {
        if (member.backAt != ~0ul && (long)(now - member.backAt) >= 0) Replace(thread, member, now);
        return;
    }
    if (member.step != Step::Joining && BanterQuits(member.slot, now)) member.quitSince = now ? now : 1;
    if (member.quitSince) {
        RageQuit(thread, member, now);
        if (member.step == Step::Away) return;
    }
    const uint32_t handle = BridgeSlotHandle(member.slot);
    const bool living = Living(thread, handle);
    switch (member.step) {
        case Step::Joining: {
            // In the match once the mode script has set the bot's row to "allowed to play" (for a bot that joined
            // during the opening camera: a few seconds after the game starts).
            SlotInfo info;
            if (!living && !Call(thread, kDoesPedExist, handle).Bool()) {
                // Its body was taken out while it was still joining (the quit question answered no during the opening
                // camera): the bridge makes it again the way it brings back a dead bot (BridgeRespawnStep): at the
                // spawn point the mode script chose, once the script holds it for alive; before that, by asking the
                // script to respawn it.
                BridgeRespawnStep(thread, member.slot, now - member.since);
                break;
            }
            if (!living || !BridgeSlot(member.slot, &info) || !info.active || info.joinState != 0) break;
            Log("squad: %s is in the match after %lu s", member.name, (now - member.since) / 1000);
            BanterJoined(member.slot, member.name, now);
            RecordsRead();
            {
                const Record& record = g_records[member.who - kCharacters];
                if (SettingsNow().regulars && record.lost - record.won >= kRivalBehind) {
                    Log("squad: %s remembers the human: killed them %d time(s), was killed %d time(s)", member.name, record.won, record.lost);
                    BanterRival(member.slot, 0, now);
                }
            }
            NewBody(thread, member, handle, now);
            break;
        }
        case Step::Fighting:
            if (BridgeSwapping(member.slot)) {
                // A hero's body change under way (modes.inc): the old body goes without a death, and the new one
                // carries on the same life.
                BridgeSwapStep(thread, member.slot);
                if (BridgeSwapping(member.slot)) break;
                const uint32_t fresh = BridgeSlotHandle(member.slot);
                if (Living(thread, fresh)) {
                    Log("squad: %s carries on in its new body (life %d)", member.name, member.lives);
                    NewBody(thread, member, fresh, now);
                    break;
                }
            }
            if (!living) {
                Log("squad: %s is down after %lu s (life %d)", member.name, (now - member.bodySince) / 1000, member.lives);
                ToolkitDown(member);
                member.step = Step::Down;
                member.since = now;
                member.target = kSlots;
                break;
            }
            if (DrillOwns(member) && DrillWork(thread, member, handle, now)) break;  // (the playground's bots: drill.inc)
            if (DamageWatch(thread, member, handle, now) && MindOn()) MindHit(thread, member, handle, now);
            MindTick(thread, member, handle, member.at, now);
            if (LabOption("navtrial")) NavTrialStep(thread, member, handle, now);
            // (In a shoot-out a bot thinks twice as often: its moves between bursts are short.)
            if (now - member.lastThink >= (member.doing == Doing::Shooting ? kThinkEveryMs / 2 : kThinkEveryMs) || (member.thinkAt && now >= member.thinkAt)) {
                Think(thread, member, handle, now);
                MindLapse(thread, member, handle, now);
            } else if (!member.hurt && !member.upSince && now >= member.holdUntil && member.routeCount && !member.routeEnd &&
                       (member.doing == Doing::Trail || member.doing == Doing::Goal || (member.doing == Doing::Exploring && member.exploreOnTrail))) {
                const Spot here = Where(thread, handle);
                WalkRoute(thread, member, handle, here, now);
            }
            break;
        case Step::Down: {
            // (While the bridge still owes the new body, the old one can read as alive for a moment as it goes.)
            SlotInfo info;
            if (living && BridgeSlot(member.slot, &info) && !info.bodyOwed) {
                ++member.lives;
                Log("squad: %s is back after %lu s (life %d)", member.name, (now - member.since) / 1000, member.lives);
                NewBody(thread, member, handle, now);
                break;
            }
            BridgeRespawnStep(thread, member.slot, now - member.since);
            break;
        }
        case Step::Away:
            break;
    }
}

void Report(void* thread, uint32_t player) {
    BridgeLogRows();
    BridgeWatchIdle(thread);
    g.askFloor = !LabFileThere(L"MP3Kex.nocoll");
    if (!g.deathmatch && !g.md.coop && (g.gameMode < 0 || g.gameMode == kGameModeGangWars)) {
        // Gang Wars: the round and what it asks for (the story, and with it the kinds of rounds, differs per match).
        static const char* const kKinds[] = {"hidden target", "bomb", "kidnap", "siege (checkpoints)", "transit (checkpoint)", "team deathmatch",
                                             "finale team deathmatch", "last man standing", "finale last man standing", "total turf", "turf",
                                             "delivery", "grab (bags)", "grab weapon", "grab drugs"};
        const int kind = GlobalInt(kMissionGlobal + kMissionKind / 4, -1), round = GlobalInt(kRoundGlobal + 1, -1), rounds = GlobalInt(kRoundGlobal + 2, -1);
        const bool sound = kind >= 0 && kind < (int)(sizeof kKinds / sizeof kKinds[0]) && round >= 0 && rounds >= 1 && rounds <= 12 && round < rounds;
        if (sound && (kind != g.roundKind || round != g.round)) {
            g.roundKind = kind;
            g.round = round;
            Log("squad: Gang Wars round %d of %d is a %s round (attacking team %d, defending team %d)", round + 1, rounds, kKinds[kind],
                GlobalInt(kAttackTeamGlobal, -1), GlobalInt(kDefendTeamGlobal, -1));
        }
        // (Lab option "bombslow": a bomb round runs at the clock's own pace in a match that is otherwise sped up, so
        // that a fuse lasts long enough for a defender to reach the bomb.)
        if (LabOption("bombslow")) BridgeClockFor(sound && kind == kMissionBomb ? 1 : 0);
    }
    Spot human{};
    const bool humanBody = player && Call(thread, kDoesPedExist, player).Bool();
    if (humanBody) {
        human = Where(thread, player);
        Log("squad: the human player's fighter is at (%.1f, %.1f, %.1f), health %d", human.x, human.y, human.z,
            Call(thread, kGetPedHealth, player).Int());
    }
    for (int i = 0; i < g.count; ++i) {
        const Member& member = g.members[i];
        const uint32_t handle = BridgeSlotHandle(member.slot);
        if (!Call(thread, kDoesPedExist, handle).Bool()) {
            Log("squad: %s (slot %u) has no body", member.name, (unsigned)member.slot);
            continue;
        }
        Spot at = Where(thread, handle);
        const float hx = at.x - human.x, hy = at.y - human.y, hz = at.z - human.z;
        char busy[96] = "";
        if (g.chatty) {
            snprintf(busy, sizeof busy, "%s%s%s%s%s", Call(thread, kIsPedInCombat, handle).Bool() ? ", in combat" : "",
                     Call(thread, kIsPedInMeleeCombat, handle).Bool() ? ", in melee" : "", Call(thread, kIsPedFleeing, handle).Bool() ? ", fleeing" : "",
                     Call(thread, kIsPedRagdoll, handle, 0).Bool() ? ", ragdoll" : "", Call(thread, kIsPedGettingUp, handle).Bool() ? ", getting up" : "");
        }
        Log("squad: %s (slot %u) %s, health %d, at (%.1f, %.1f, %.1f), speed %.1f, %.0f m from the human, target slot %d, %.0f m, %s%s%s%s", member.name, (unsigned)member.slot,
            member.step == Step::Joining ? "joining" : member.step == Step::Down ? "down" : member.step == Step::Away ? "away" : DoingText(member),
            Call(thread, kGetPedHealth, handle).Int(), at.x, at.y, at.z, Call(thread, kGetPedSpeed, handle).Float(),
            humanBody ? std::sqrt(hx * hx + hy * hy + hz * hz) : -1.0f, member.target == kSlots ? -1 : (int)member.target,
            member.lastDistance, member.lastClear ? "clear" : "blocked", Call(thread, kIsPedInWater, handle).Bool() ? ", in water" : "",
            Call(thread, kIsPedWaitingForWorldCollision, handle).Bool() ? ", FROZEN: waiting for the map's collision" : "", busy);
        if (member.step == Step::Joining) LabLogArms(member.name, member.slot);
        float ground = 0;
        if (member.step == Step::Fighting && GroundUnder(at.x, at.y, at.z + kProbeFrom, &ground) == 0) {
            Log("squad: ... the map has no floor loaded under %s", member.name);
        }
    }
}

// Lab aid (paths.h): keeps the human's fighter right behind the bot in this slot, looking the same way. A number
// of kWatchFace + slot puts it in front of the bot instead, looking at it (to see what the bot looks like).
void Watch(void* thread, uint32_t player, uint32_t watch) {
    const bool face = watch >= kWatchFace;
    const uint32_t slot = face ? watch - kWatchFace : watch;
    const uint32_t bot = BridgeSlotHandle(slot);
    if (!player || !IsOurs(slot) || !Living(thread, bot) || !Living(thread, player)) return;
    CommandResult spot = face ? Call(thread, kGetOffsetFromPed, bot, 0.5f, 2.4f, 0.0f) : Call(thread, kGetOffsetFromPed, bot, 0.0f, -2.5f, 0.0f);
    Call(thread, kSetPedCoordsNoOffset, player, spot.Float(0), spot.Float(1), spot.Float(2));
    float heading = Call(thread, kGetPedHeading, bot).Float() + (face ? 180.0f : 0.0f);
    if (heading >= 360.0f) heading -= 360.0f;
    Call(thread, kSetPedHeading, player, heading);
    if (face) {
        Call(thread, kSetGameplayCamRelativeHeading, 0.0f, 1.0f, 0);
        Call(thread, kSetGameplayCamRelativePitch, 0.0f, 1.0f, 0);
    }
}

// Every living fighter on the ground adds to the walk map as it moves (walkmap.h). A fighter in the air (a jump, a
// fall, a dive) breaks its trail: a bot cannot walk that.
void LeaveTrail(void* thread, int walker, uint32_t handle, unsigned long now) {
    if (!handle || !Living(thread, handle) || Call(thread, kGetPedHealth, handle).Int() <= 0 || Call(thread, kIsPedInAir, handle).Bool()) {
        WalkMapLost(walker);
        return;
    }
    const Spot here = Where(thread, handle);
    WalkMapWalked(walker, here, now);
    // Trails that pass near each other are joined where the fighter, standing on a point, sees a near point of
    // another trail (a few looks each time).
    int near[kSightLooks];
    const int count = WalkMapSightCandidates(walker, here, near, kSightLooks);
    for (int i = 0; i < count; ++i) {
        const Spot at = WalkMapSpot(near[i]);
        if (Call(thread, kHasPedClearLosToSphere, handle, at.x, at.y, at.z, 0.3f).Bool()) WalkMapSightLink(walker, near[i]);
    }
}

}  // namespace

// Who killed whom, for the bots' moods (banter.h): read off the mode script's own score. When one player's deaths
// and exactly one other's kills went up between two looks, that was a kill.
// After being killed by the same opponent twice in a row, a bot of the three best skills changes what it carries
// to answer it: a rifle against one who got it from afar, a shotgun against one who got it from close by.
const float kKilledFromFar = 25.0f, kKilledFromNear = 8.0f;
void KitAfterDeath(Member& member) {
    if (member.skill - kSkills < kSkillCount - 3 || member.sameKiller < 2 || LabOption("nokitchange")) return;
    const int kit = member.killedFrom >= kKilledFromFar ? kRifle : member.killedFrom <= kKilledFromNear ? kShotgun : kAnyKit;
    if (kit == kAnyKit || kit == member.kit || KitOf(*member.weapon) == kit) return;
    member.kit = kit;
    Log("squad: %s was killed twice in a row by the player in slot %u from %.0f m and comes back with a %s", member.name, (unsigned)member.lastKiller,
        member.killedFrom, kit == kRifle ? "rifle" : "shotgun");
}

// Vendettas (versus modes, "vendettas = on"): a bot that keeps dying to the same opponent may declare one on it, a
// moment after it died (the time a player takes on the dead screen), if its mood says so. The mode script shows it
// to everybody and settles it: the holder kills its target (won) or the target kills the holder (lost). The game
// raises those events only on the holder's computer, so for a bot they are raised here (bridge.h). A Vendetta the
// human declares on a bot is the game's own; the bot only learns of it.
namespace {
const unsigned long kVendettaAfterMs = 2000, kVendettaSpanMs = 3000, kVendettaHuntMs = 30000;
const int kVendettasOnOne = 2;  // bots that may hold one on the same target at a time

void Vendetta(uint32_t holder, int target, const char* why) {
    if (holder >= kSlots || g.vendetta[holder] == target) return;
    if (target < 0) Log("squad: slot %u's Vendetta on slot %d is over (%s)", (unsigned)holder, g.vendetta[holder], why);
    g.vendetta[holder] = target;
}

void VendettaKill(uint32_t killer, uint32_t victim, unsigned long now) {
    const char* killerName = BridgeBotName(killer);
    const char* victimName = BridgeBotName(victim);
    // Settled.
    if (IsOurs(killer) && g.vendetta[killer] == (int)victim) {
        const bool raised = BridgeVendettaEvent(VendettaEvent::Won, killer, victim);
        ++g.vendettasWon;
        Log("squad: %s won its Vendetta on slot %u%s", killerName, (unsigned)victim, raised ? "" : " (the mode script was not told)");
        BanterVendetta(killer, VendettaLine::Won, victimName, now);
        Vendetta(killer, -1, "won");
    }
    if (IsOurs(victim) && g.vendetta[victim] == (int)killer) {
        const bool raised = BridgeVendettaEvent(VendettaEvent::Lost, victim, killer);
        ++g.vendettasLost;
        Log("squad: %s lost its Vendetta on slot %u%s", victimName, (unsigned)killer, raised ? "" : " (the mode script was not told)");
        BanterVendetta(victim, VendettaLine::Lost, killerName, now);
        Vendetta(victim, -1, "lost");
        return;
    }
    // A new one? (Against the same opponent: it has killed the bot more often than the mode's number of kills, and
    // the bot has hardly paid it back.)
    const int needed = BridgeVendettaKills();
    if (needed > 0) g.vendettaMode = true;
    if (!IsOurs(victim) || needed <= 0 || !SettingsNow().vendettas || LabOption("novendettas") || g.vendetta[victim] >= 0 || g.vendettaNext[victim] >= 0) return;
    const int team = TeamOf(victim);
    if (team >= 0 && TeamOf(killer) == team) return;
    const int theirs = g.pairKills[killer][victim], mine = g.pairKills[victim][killer];
    if (theirs <= needed || mine * 2 >= theirs) return;
    int holders = 0;
    for (uint32_t slot = 0; slot < kSlots; ++slot) holders += g.vendetta[slot] == (int)killer || g.vendettaNext[slot] == (int)killer;
    if (holders >= kVendettasOnOne || !(LabOption("vendettanow") || BanterWantsVendetta(victim))) return;
    g.vendettaNext[victim] = (int)killer;
    g.vendettaAt[victim] = now + kVendettaAfterMs + Dice(kVendettaSpanMs);
}

// Each round of work: a Vendetta that is due is declared; the human's own is looked at.
void Vendettas(unsigned long now) {
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        const uint32_t holder = member.slot;
        const int target = g.vendettaNext[holder];
        if (target < 0 || (long)(now - g.vendettaAt[holder]) < 0) continue;
        g.vendettaNext[holder] = -1;
        SlotInfo info;
        if (member.step == Step::Away || !BridgeSlot((uint32_t)target, &info) || !info.active) continue;
        if (!BridgeVendettaEvent(VendettaEvent::Declared, holder, (uint32_t)target)) {
            Log("squad: %s would declare a Vendetta on slot %d, but the mode script's event is not there", member.name, target);
            continue;
        }
        Vendetta(holder, target, "");
        ++g.vendettasDeclared;
        Log("squad: %s declares a Vendetta on slot %d (killed by it %d time(s), killed it %d time(s))", member.name, target,
            g.pairKills[target][holder], g.pairKills[holder][target]);
        const char* targetName = BridgeBotName((uint32_t)target);
        BanterVendetta(holder, VendettaLine::Declared, targetName, now);
        if (IsOurs((uint32_t)target)) BanterVendetta((uint32_t)target, VendettaLine::OnMe, member.name, now);
        // (It goes after its target for a while.)
        member.avenge = (uint32_t)target;
        member.avengeUntil = now + kVendettaHuntMs;
    }
    const int human = BridgeVendettaOf(0);
    if (human != g.humanVendetta) {
        g.humanVendetta = human;
        if (human > 0 && IsOurs((uint32_t)human)) {
            ++g.vendettasOnBots;
            Log("squad: the human declared a Vendetta on %s", BridgeBotName((uint32_t)human));
            BanterVendetta((uint32_t)human, VendettaLine::OnMe, nullptr, now);
        }
    }
}

}  // namespace

void Tally(void* thread, unsigned long now) {
    uint32_t killer = kSlots, victims[kSlots];
    int killers = 0, victimCount = 0;
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        SlotInfo info;
        const bool there = BridgeSlot(slot, &info) && info.active;
        const int kills = there ? info.kills : 0, deaths = there ? info.deaths : 0;
        if (g.tallied[slot] && there) {
            if (kills > g.kills[slot]) killer = slot, ++killers;
            if (deaths > g.deaths[slot]) victims[victimCount++] = slot;
        }
        g.tallied[slot] = there;
        g.kills[slot] = kills;
        g.deaths[slot] = deaths;
    }
    // Where they fell.
    Spot fell[kSlots];
    bool fellKnown[kSlots] = {};
    for (int i = 0; i < victimCount; ++i) {
        const uint32_t body = BridgeSlotHandle(victims[i]);
        if (!body || !Call(thread, kDoesPedExist, body).Bool()) continue;
        fell[i] = Where(thread, body), fellKnown[i] = true;
        g.fallen[g.fallenCount++ % kFallenKept] = {fell[i], now ? now : 1, false};
    }
    if (killers != 1) return;
    const uint32_t killerBody = BridgeSlotHandle(killer);
    const bool killerThere = killerBody && Call(thread, kDoesPedExist, killerBody).Bool();
    const Spot killerAt = killerThere ? Where(thread, killerBody) : Spot{};
    Member* winner = MemberIn(killer);
    for (int i = 0; i < victimCount; ++i) {
        ++g.pairKills[killer][victims[i]];
        VendettaKill(killer, victims[i], now);
        BanterKill(killer, BridgeBotName(killer), victims[i], BridgeBotName(victims[i]), now);
        BrainKill(killer, victims[i], fellKnown[i] ? &fell[i] : nullptr, killerThere ? &killerAt : nullptr);
        TraceKill(killer, victims[i], now);
        SpecKill(killer, victims[i]);
        if (winner) {
            LabBot labBot(winner->slot);
            ToolkitKill(thread, *winner, fellKnown[i] ? &fell[i] : nullptr, now);
        }
        // (The human has the first player slot.)
        if (winner && victims[i] == 0) ++g_records[winner->who - kCharacters].won, g_recordsChanged = true;
        // (tricks) The winner knows where that one will come from.
        if (winner && Tricks(*winner) && g.appearedKnown[victims[i]]) {
            winner->huntSpot = g.appeared[victims[i]];
            winner->huntSpotUntil = now + kHuntSpotMs;
        }
        Member* loser = MemberIn(victims[i]);
        if (!loser) continue;
        if (killer == 0) ++g_records[loser->who - kCharacters].lost, g_recordsChanged = true;
        loser->sameKiller = loser->lastKiller == killer ? loser->sameKiller + 1 : 1;
        loser->lastKiller = killer;
        loser->killedFrom = fellKnown[i] && killerThere ? Between(fell[i], killerAt) : 0;
        {
            LabBot labBot(loser->slot);
            KitAfterDeath(*loser);
        }
        const int team = TeamOf(loser->slot);
        // An avenger goes after the one who killed it; a partner after the one who killed its partner.
        if (PersonaOf(*loser) == Persona::Avenger && loser->traits != &kTraits[0] && TeamOf(killer) != team) {
            loser->avenge = killer, loser->avengeUntil = now + kAvengerMs;
        } else if (team < 0 && PersonaOf(*loser) == Persona::Avenger && loser->traits != &kTraits[0]) {
            loser->avenge = killer, loser->avengeUntil = now + kAvengerMs;
        }
        Member* partner = team >= 0 && Teamwork(*loser) ? Partner(*loser, team) : nullptr;
        if (partner && Teamwork(*partner) && TeamOf(killer) != team) partner->avenge = killer, partner->avengeUntil = now + kAvengeMs;
    }
}

bool SquadRoster(int index, const char** name, int* level, const char** crew) {
    const int wanted = SquadLobbyBots();
    if (index < 0 || index >= wanted || index >= kMaxBots) return false;
    // (The host lobby's list stays during a match: only once the lobby is back after it is the last match over.)
    if (g.match && !g_rosterShown && LobbyVisits() != g.lobbyVisits) g_rosterFor = -1, g_rosterShown = true;
    if (!g_rosterSeed) g_rosterSeed = (uint32_t)time(nullptr);  // (else every game opened with the same drawn bots)
    DrawRoster(wanted, g_rosterSeed += 7919u);
    const Character& who = kCharacters[g_roster[index]];
    *name = who.name;
    *level = LevelOf(SkillWanted((uint32_t)index + 1), who.name);  // (bots take the player slots after the human's)
    *crew = SettingsNow().crews ? who.crew : "";
    return true;
}

const char* SquadBotCrew(uint32_t slot) {
    const Member* member = SettingsNow().crews && !LabOption("nocrews") ? MemberIn(slot) : nullptr;
    return member ? member->who->crew : "";
}

// Experience from a match with bots (settings "xp"): off, as the game gives it, or by how good the bots are (the
// bot the award is about, else the bots of the match on average), from the weakest skill to the strongest.
const float kXpScale[] = {0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.1f};
const char* const kXpWords[] = {"off", "normal", "scaled"};
const int kXpLogged = 12;

int SquadExperience(uint32_t about, int amount, const char* kind) {
    if (!g.match || !g.count || amount <= 0) return amount;
    const XpChoice xp = SettingsNow().xp;
    const Member* bot = about < kSlots ? MemberIn(about) : nullptr;
    float factor = 1.0f;
    if (xp == XpChoice::Off) {
        factor = 0;
    } else if (xp == XpChoice::Scaled) {
        const int most = (int)(sizeof kXpScale / sizeof kXpScale[0]) - 1;
        if (bot) {
            factor = kXpScale[std::min(most, (int)(bot->skill - kSkills))];
        } else {
            float sum = 0;
            for (int i = 0; i < g.count; ++i) sum += kXpScale[std::min(most, (int)(g.members[i].skill - kSkills))];
            factor = sum / (float)g.count;
        }
    }
    const int given = factor <= 0 ? 0 : std::max(1, (int)((float)amount * factor + 0.5f));
    ++g.xpAwards;
    g.xpAsked += amount;
    g.xpGiven += given;
    if (g.xpAwards <= kXpLogged || LabOption("xplog")) {
        Log("squad: progress: the mode script gives the human %d experience (%s)%s%s: %d of it counts (xp %s)%s", amount, kind, bot ? " about " : "",
            bot ? bot->name : "", given, kXpWords[(int)xp], g.xpAwards == kXpLogged && !LabOption("xplog") ? "; the rest of this match only in its summary" : "");
    }
    return given;
}

int SquadBotLevel(uint32_t slot) {
    for (int i = 0; i < g.count; ++i) {
        if (g.members[i].slot == slot) return LevelOf(g.members[i].skill, g.members[i].name);
    }
    return 0;
}

// Even teams: in a team mode one bot more (or one less at the most bots), so that with the human both teams have
// as many players. The lobby's count and the match use the same rule.
int EvenTeams(int wanted, int mode) {
    if (wanted <= 0 || !MatchHasTeams(mode) || !SettingsNow().even || LabOption("noeven") || (wanted + 1) % 2 == 0) return wanted;
    return wanted < kMaxBots ? wanted + 1 : wanted - 1;
}

// (The lobby asks many times a second, once for each row and line: worked out again at most every 250 ms.)
int SquadLobbyBots() {
    const auto kLobbyBotsFor = std::chrono::milliseconds(250);
    static std::chrono::steady_clock::time_point at{};
    static int bots = 0;
    const auto now = std::chrono::steady_clock::now();
    if (at != std::chrono::steady_clock::time_point{} && now - at < kLobbyBotsFor) return bots;
    at = now;
    const int wanted = SquadWanted(), mode = MatchGameMode();
    bots = mode == kGameModeCoop && !LabOption("nocoop") ? std::min(wanted, kCoopPartners) : EvenTeams(wanted, mode);
    return bots;
}

int SquadWanted() {
    for (int n = kMaxBots; n >= 1; --n) {
        char word[12];
        snprintf(word, sizeof word, "bots%d", n);
        if (LabOption(word)) return n;
    }
    return LabOption("nobots") ? 0 : SettingsNow().bots;
}

// Lab ("dodge" in peek.h): the game's shootdodge task for a bot's body, and what the body does in the seconds after.
const uint32_t kTaskShootDodge = 0x1DBC90B4;
const int kBodyDodgeByte = 0x485;  // the task's command only goes on for a body with this byte set
const unsigned long kLabFollowMs = 5000, kLabFollowEveryMs = 250;
struct Followed {
    uint32_t slot = 0;
    unsigned long until = 0, next = 0;
} g_followed;

void LabFollow(void* thread, unsigned long now) {
    if (now >= g_followed.until || now < g_followed.next) return;
    g_followed.next = now + kLabFollowEveryMs;
    const uint32_t handle = BridgeSlotHandle(g_followed.slot);
    if (!Call(thread, kDoesPedExist, handle).Bool()) return;
    const Spot at = Where(thread, handle);
    Log("squad: lab: slot %u at (%.1f, %.1f, %.1f), speed %.1f, facing %.0f, health %d%s%s%s", (unsigned)g_followed.slot, at.x, at.y, at.z,
        Call(thread, kGetPedSpeed, handle).Float(), Call(thread, kGetPedHeading, handle).Float(), Call(thread, kGetPedHealth, handle).Int(),
        Call(thread, kIsPedInAir, handle).Bool() ? ", in the air" : "", Call(thread, kIsPedRagdoll, handle, 0).Bool() ? ", ragdoll" : "",
        Call(thread, kIsPedGettingUp, handle).Bool() ? ", getting up" : "");
}

void SquadLabFollow(uint32_t slot, unsigned long now) {
    for (int i = 0; i < g.count; ++i) {
        if (g.members[i].slot == slot) g.members[i].holdUntil = now + kLabFollowMs, g.members[i].holdWhy = "kLabFollowMs";
    }
    g_followed = {slot, now + kLabFollowMs, 0};
}

void SquadLabDodge(void* thread, uint32_t slot, bool flag, float a, float b, bool force, unsigned long now) {
    const uint32_t handle = BridgeSlotHandle(slot);
    if (!thread || !IsOurs(slot) || !Living(thread, handle)) {
        Log("squad: lab: no living bot in slot %u", (unsigned)slot);
        return;
    }
    uint8_t bot = 0xFF;
    uint8_t* body = BridgeBody(slot);
    if (body) ReadMemory(body + kBodyDodgeByte, &bot);
    // ("force": the byte is set for the length of the command's own call, to see what the task does with a body
    // that is not a player's.)
    const bool set = force && body && bot == 0 && IsWritableMemory(body + kBodyDodgeByte, 1);
    if (set) body[kBodyDodgeByte] = 1;
    const CommandResult did = Call(thread, kTaskShootDodge, handle, flag, a, b);
    if (set) body[kBodyDodgeByte] = 0;
    Log("squad: lab: shootdodge task for slot %u (%d, %.2f, %.2f): %s; the body's byte is %02X%s", (unsigned)slot, flag ? 1 : 0, a, b,
        did.ok ? "called" : "not a command", bot, set ? ", set for the call" : "");
    SquadLabFollow(slot, now);
}

// What the bots did in the present match, for the log: once per match, at its end, or earlier when the lobby is back
// or this library is taken out (a match that is left by the pause menu ends for the squad only when the next starts).
void Summary() {
    if (g.summed) return;
    g.summed = true;
    TraceClose("the match was summed up", g.lastWork);
    CareerMatchEnd();
    StyleSummary();
    DrillSummary();
    if (g.moves) {
        Log("squad: shoot-outs of that match: %d move(s) between bursts, %.0f m in all; %d got the bot nowhere, during %d the opponent lost health, in %d the bot was seen firing, %d time(s) there was no room to move%s",
            g.moves, g.movedMetres, g.movesNowhere, g.movesThatHurt, g.movesFired, g.movesNoRoom, g.movePlain ? "; plain walks were used" : "");
    }
    if (g.coversTried) {
        Log("squad: cover in that match: %d bot(s) sent, %d got into cover; the game's cover task seen running %d time(s), blindfire asked %d time(s), "
            "seen %d time(s)%s", g.coversTried, g.coversTaken, g.coverTaskSeen, g.blindAsked, g.blindSeen, LabOption("nativecover") ? " (native cover trial)" : "");
    }
    if (g.armed) {
        Log("squad: new bodies in that match: %d armed, %d of them before %lu s as the game had their weapon loaded; armed %.1f s after they came on average; "
            "%d had another weapon in their hand a moment later and were given theirs again",
            g.armed, g.armedEarly, kArmAfterMs / 1000, (float)g.armedMs / 1000.0f / (float)g.armed, g.handFixes);
    }
    if (NavReady()) {
        Log("squad: nav data in that match: %d route(s) found on it, %d time(s) none (the walk map then), %d step(s) aside from what stopped a bot, %d link(s) left out a while as "
            "a bot could not get along (%d closed way(s)); %d vault(s) over waist-high walls with the players' clip, %d with the game's climb; %d way(s) not looked for again "
            "as just found missing",
            g.navRoutes, g.navNoRoute, g.asides, g.navShut, g.closedWays, g.navVaults, g.navVaultsJumped, g.noWayAgain);
    }
    if (g.count) {
        Log("squad: native finish in that match: experience %d award(s), %d asked, %d counted (xp %s); Vendettas: %d declared by bots, %d won, %d lost, "
            "%d declared on bots by the human; %d bot(s) left in a huff, %d came in their place%s",
            g.xpAwards, g.xpAsked, g.xpGiven, kXpWords[(int)SettingsNow().xp], g.vendettasDeclared, g.vendettasWon, g.vendettasLost, g.vendettasOnBots,
            g.quits, g.replaced, g.vendettaMode || g.vendettasDeclared ? "" : " (no Vendettas in this mode)");
    }
    if (g.count) ToolkitSummary(), DiveSummary(), FlightSummary(), MindSummary(), CoverSummary();
    if (g.count) BrainSummary(), ModesSummary();
    if (g.routeOrders) {
        Log("squad: in that match bots got %d point route order(s); of those looked at again %d moved the bot and %d left it standing%s", g.routeOrders,
            g.routeMoved, g.routeStood, g.routeTaskOff ? " (straight orders were used after that)" : "");
        Log("squad: the game's pool of point routes: %d place(s), at most %d in use; %d order(s) went straight as it was nearly full, %d as it could not be read",
            g.routePoolSize, g.routePoolMost, g.routeRoomRefused, g.routeRoomUnknown);
    }
    if (g.hides || g.nowhere || g.hidesNone) {
        Log("squad: in that match hurt bots went for a place out of sight %d time(s) (%d a step or two aside, %d along a walked way, %d back "
            "where they hid before) and waited there %d time(s), ducked %d time(s) by the game's word; %d time(s) they found no such place; "
            "%d time(s) a bot that got nowhere started again elsewhere; they came out with their health back %d time(s), seen there %d, "
            "opponent near %d, another opponent seeing them %d, time up %d; %d of those places came from the nav data",
            g.hidesAside + g.hidesByWay + g.hidesBack + g.hidesNav, g.hidesAside, g.hidesByWay, g.hidesBack, g.hides, g.ducksSeen, g.hidesNone, g.nowhere,
            g.hideWhy[0], g.hideWhy[1], g.hideWhy[2], g.hideWhy[3], g.hideWhy[4], g.hidesNav);
    }
    if (g.coverFights) Log("squad: in that match healthy bots went to cover in a fight %d time(s), %d of them to reload", g.coverFights, g.coverReloads);
    if (g.coverOpenSkipped) Log("squad: in that match %d cover(s) in a fight were passed over: no wall there, open ground", g.coverOpenSkipped);
    if (g.hidesAtWall) Log("squad: in that match %d hiding place(s) were chosen for a wall that hides them", g.hidesAtWall);
    if (g.hidesDeadWall) Log("squad: in that match %d hiding place(s) were passed over for a dead wall", g.hidesDeadWall);
    if (g.hidesCoverMap) Log("squad: in that match %d hiding place(s) were cover spots of the cover map", g.hidesCoverMap);
}

void SquadSummary() {
    if (g.match) Summary();
}

// A match whose mode script still works, with nobody being taken out of it.
bool MatchLive(unsigned long now) { return g.match && !BridgeLeaving() && now - g.lastWork <= 1000; }

bool SquadLabPlayerNear(void* thread, float x, float y, float within) {
    if (!thread || !g.player || !Living(thread, g.player)) return false;
    const Spot here = Where(thread, g.player), aim{x, y, here.z};
    Spot best{};
    float bestFar = within;
    auto consider = [&](const Spot& at) {
        const float far = BetweenFlat(at, aim);
        if (far < bestFar && !TakenOut(at)) bestFar = far, best = at;
    };
    for (int i = 0; i < g.placeCount; ++i) consider(g.places[i]);
    for (int i = 0, points = WalkMapPoints(); i < points; ++i) consider(WalkMapSpot(i));
    return bestFar < within && BetweenFlat(best, here) >= kSamePlace && MoveLabPlayer(thread, best);
}

bool SquadMatchRunning(unsigned long now) { return MatchLive(now) && !g.summed; }

void SquadFrame(void* thread, unsigned long now) {
    if (!g.count || !MatchLive(now)) return;
    PerfScope perfScope(PerfPart::SquadFrame);
    TraceFrame(thread, now);
    CarryFrame(thread, now);
    MindFrame(thread, now);
    StyleFrame(thread, now);
    SpectateFrame(thread, now);
    DrillFrame(thread, now);
}

void SquadWork(void* thread, unsigned long now) {
    PerfScope perfScope(PerfPart::Squad);
    // This work only runs from a mode script's event loop in an offline LAN session, and a mode script only runs
    // while its match does.
    if (g.match && (now - g.lastWork > kScriptQuietMs || LobbyVisits() != g.lobbyVisits)) {
        Log("squad: the mode script was quiet for %lu s%s, so that match is over (%d bot(s) were in)", (now - g.lastWork) / 1000,
            LobbyVisits() != g.lobbyVisits ? " and the lobby was back" : "", g.count);
        Summary();
        SpectateEnd(thread);
        BridgeMatchOver();
        WalkMapSave();
        CoverMapSave();
        RecordsSave();
        ProfileSave();
        MatchMeEnd();
        if (!g_rosterShown) g_rosterFor = -1;  // (others come to the next match, unless the lobby showed them already)
        g_rosterShown = false;
        g = Squad{};
        LooksForget();
    }
    // (The player is being taken out of the match, or the pause menu asks whether to quit: the bots' bodies are
    // gone. A match that was left ends above once the next one starts.)
    BridgeWatchSession(thread);
    BridgeLobbyStep(thread);
    g.lastWork = now;
    if (BridgeLeaving()) {
        ToolkitSlowMotionOff(thread, false, "the player leaves");
        if (g_spec.film[0]) SpectateEnd(thread);
        return;
    }
    LabFollow(thread, now);
    if (!g.match) {
        g.match = true;
        // (A match that ended inside a bot's Bullet Time left the game's time slowed: back to normal before anything.)
        const CommandResult scale = Call(thread, kGetTimeScale);
        if (scale.ok && std::isfinite(scale.Float()) && std::fabs(scale.Float() - 1.0f) > 0.01f) {
            Log("squad: the game's time ran at %.2f as the match began", scale.Float());
            ToolkitSlowMotionOff(thread, true, "a new match");
        }
        TraceMatchStart();
        g.lobbyVisits = LobbyVisits();
        g.wanted = SquadWanted();
        g.dice = (uint32_t)now;
        g.parade = LabOption("parade");
        g.humanOut = LabGame() && (LabOption("showcase") || LabOption("spectate") || LabOption("drill"));
        g.fireLog = g.humanOut && LabOption("spectate") && LabOption("firelog");
        g.hitLog = LabOption("hitlog");
        g.bulletClock = LabOption("bulletclock");
        g.learn = LabOption("learn");
        WalkMapChecking(g.learn);
        g.chatty = LabOption("chatty");
        g.classic = SettingsNow().classicBrain;
        if (g.classic) Log("squad: the classic brain (brain = classic): 1.2.0's senses, aim, reactions and ways, without the nav data");
        g.level = Call(thread, kGetIndexOfCurrentLevel).Int();
        g.payneKiller = MatchIsPayneKiller();
        if (g.payneKiller) Log("squad: this match is a Payne Killer");
        g.gameMode = MatchGameMode();
        g.runAndStun = MatchIsRunAndStun();
        if (g.runAndStun) Log("squad: this match is a Run and Stun");
        g.deathmatch = g.gameMode == kGameModeDeathmatch;
        // (Deathmatch only, where the styles play (StyleOf). A lab game goes by its words: its split tests compare
        // those, and a run without them is the old way.)
        g.recommended = !g.classic && !SettingsNow().oldMind && !LabGame() && g.deathmatch && !g.payneKiller && !g.runAndStun;
        if (g.recommended) Log("squad: the recommended bots (mind = recommended): the planner mind, hard cover, vaults on fight ways, calm strafing");
        CareerMatchStart(thread);
        if (const int was = g.wanted; (g.wanted = EvenTeams(was, g.gameMode)) != was) {
            Log("squad: even teams: %d bot(s) instead of %d, %d players a team", g.wanted, was, (g.wanted + 1) / 2);
        }
        ModesCoopCheck(now);  // (Dead Men Walking by its game mode: one partner, and no Gang Wars reading of its globals)
        {
            // A player's health comes back in this match (HEALTH REGENERATION on, and not hardcore aiming, as the
            // mode script asks): then a bot's does too.
            const int mode = Call(thread, kNetworkGetGameMode).Int();
            const int health = Call(thread, kLobbyGetOptionValue, mode, kOptionHealth).Int(), aim = Call(thread, kLobbyGetOptionValue, mode, kOptionAim).Int();
            g.regenerates = health == 1 && aim != kAimHardcore;
            g.tk.aim = aim;  // (soft lock, free aim or hardcore: how sharp the bots are, toolkit.inc)
            g.recover = g.regenerates && !LabOption("norecover");
            Log("squad: game mode %d (lobby match: %d), health regeneration option %d, aiming option %d: a bot's health %s", mode, g.gameMode, health, aim,
                g.recover ? "comes back as a player's does" : "does not come back");
        }
        // The bots' looks are asked for now, so that the game has them loaded when the bots come in (bots take the
        // lowest free player slots, the human has the first).
        for (int i = 0; g.deathmatch && !LabOption("nolooks") && i < g.wanted; ++i) LookForBot(thread, (uint32_t)i + 1, i, BotLookSide(), HumanModel(thread));
        if (g.wanted && SettingsNow().bursts) Call(thread, kRequestWeapon, kHappyGun);  // (Trigger Happy lends it)
        wchar_t folder[260];
        LogicFolder(L"nav", folder);
        char why[120];
        if (Classic("nonav")) {
            NavClose();
            Log("squad: bots find their ways on the walk map (%s)", g.classic ? "the classic brain" : "lab word nonav");
        } else if (NavOpen(folder, g.level, why)) Log("squad: nav data of level %d: %d point(s), %d link end(s); bots find their ways on it", g.level, NavPoints(), NavLinks());
        else Log("squad: %s; bots find their ways on the walk map", why);
        LogicFolder(L"walk", folder);
        WalkMapOpen(folder, g.level);
        CoverMapOpen(folder, g.level);
        SpectateLeftover();
        BrainMatchStart();
        if (WalkMapPutBack()) Log("squad: walk map: %d level link(s) that bots had taken out one way are put back (older file)", WalkMapPutBack());
        if (WalkMapNoNavMesh()) {
            g.navScore = kNavWorst;
            g.navPoorLogged = true;
            Log("squad: an earlier match found no nav mesh on this level; bots use the walk map from the start");
        }
        Log("squad: a LAN match's mode script is running; %d bot(s) wanted; level %d, walk map %s: %d point(s), %d link(s)",
            g.wanted, g.level, WalkMapFromReady() ? "shipped with the mod" : "from earlier matches", WalkMapPoints(), WalkMapLinks());
        TakeOver(thread, now);
    }

    const uint32_t player = (uint32_t)Call(thread, kGetPlayerPed, Call(thread, kGetPlayerId).Int()).Int();
    g.player = player;
    if (player && LabOption("healthlog")) {  // lab aid: how fast a player's health comes back
        const int health = Call(thread, kGetPedHealth, player).Int();
        if (health < g.playerHealth && !g.playerHurtSince) g.playerHurtSince = now, g.playerHurtFrom = g.playerHealth;
        if (health != g.playerHealth) Log("squad: the human's health %d (was %d)", health, g.playerHealth);
        if (health <= 0 && g.playerHealth > 0 && g.playerHurtSince) {
            Log("squad: the human went down %lu ms after the first hit (from health %d; way of firing %d)", now - g.playerHurtSince, g.playerHurtFrom, FireTrial(now));
        }
        if (health <= 0 || health >= g.playerHurtFrom) g.playerHurtSince = 0;
        g.playerHealth = health;
    }
    DamageWatchHuman(thread, player, now);
    LearnTour(thread, now);
    // Lab aid "humanlive": the human's health is put back while the human stands idle in a test (Dead Men Walking's
    // enemies take an idle human down in the first wave, and the match ends with it). The lab file MP3Kex.letdie
    // stops it during a match (to see the partner free a captured human).
    // (The lab file MP3Kex.humanlive turns it on during a match.)
    if (player && (LabOption("humanlive") || LabFileThere(L"MP3Kex.humanlive")) && !LabFileThere(L"MP3Kex.letdie")) {
        const uint32_t kSetPedHealthLab = 0x0A325D05;
        const int health = Call(thread, kGetPedHealth, player).Int();
        if (health > 0 && health < 150) Call(thread, kSetPedHealthLab, player, 200, 0);
        // (Lab word humangod: no hit takes the human down either, so a sniper's one shot does not end a picture run: r361.)
        if (health > 0 && LabOption("humangod")) Call(thread, kSetPedInvincible, player, 1);
    }
    // Lab aid "botslive": the same for the bots (to see a partner free a captured human in Dead Men Walking).
    const bool botsLive = LabOption("botslive") || LabFileThere(L"MP3Kex.botslive");  // (or the lab file, during a match)
    for (int i = 0; botsLive && i < g.count; ++i) {
        const uint32_t kSetPedHealthLab = 0x0A325D05;
        const uint32_t body = BridgeSlotHandle(g.members[i].slot);
        const int health = body && Call(thread, kDoesPedExist, body).Bool() ? Call(thread, kGetPedHealth, body).Int() : 0;
        if (health > 0 && health < 150) Call(thread, kSetPedHealthLab, body, 200, 0);
    }
    if (!player || !Living(thread, player)) g.playerSince = 0;
    else if (!g.playerSince) g.playerSince = now ? now : 1, g.appeared[0] = Where(thread, player), g.appearedKnown[0] = true;
    // Bots only join once the mode script has set the human on its first place in the map. Before that the script
    // is still setting the match up: four bots that joined a Gang Wars match in those seconds got no team, and the
    // match never left its loading screen (2026-11-29, a map that took longer to load).
    if (g.playerSince && !g.playerPlaced) {
        const Spot at = Where(thread, player);
        if (!g.playerSeen) {
            g.playerSeen = true;
            g.playerFirst = at;
        } else if (Between(at, g.playerFirst) > kPlacedFar || now - g.playerSince >= kJoinAnywayMs) {
            g.playerPlaced = true;
            g.placedAt = now;
            Log("squad: %s; the bots join now", Between(at, g.playerFirst) > kPlacedFar ? "the mode script has set the human on its first place"
                                                                                       : "the human has not been moved for a while");
        }
    }

    // (Which mode script this is shows once its player table is found: the script asks for the players' names when it
    // starts. A co-op match takes one partner; modes.inc.)
    ModesCoopCheck(now);
    const bool tableKnown = BridgeTableKnown() || now - g.placedAt >= kTableWaitMs;
    if (g.count < g.wanted && g.playerSince && g.playerPlaced && tableKnown && now - g.placedAt >= kFirstJoinAfterMs && now - g.lastJoin >= kJoinEveryMs) {
        BringOneIn(thread, player, now);
    }
    if (g.payneKiller) {
        int specials = 0, players = 0;
        for (uint32_t slot = 0; slot < kSlots; ++slot) {
            SlotInfo info;
            if (!BridgeSlot(slot, &info) || !info.active) continue;
            if (info.team == 1) ++specials;
            if (!info.joinState) ++players;
        }
        // (The places are only looked after once a bot plays: before that the mode script is still setting up.)
        bool playing = false;
        for (int i = 0; i < g.count; ++i) playing = playing || g.members[i].step != Step::Joining;
        // Everybody fights everybody only until the first special is chosen (the match's first kill). After that the
        // others are one team against Max and Passos, also while a new special changes over (the mode script hides
        // and moves them for a few seconds): treating that moment as a free-for-all had bots kill their own team mates,
        // the human among them (owner, 2026-12-05).
        if (specials > 0 || SpecialChosen()) g.specialsSeen = true;
        // (r531c, a lab Payne Killer: Passos and Max, both bots, died at 235 and 250 s, nobody became a special again,
        // and the bots, all on the one team, stood together for 470 s with nobody to fight. With no Max and no Passos in
        // the match for kNoSpecialMs, everybody fights everybody again until the mode script names one. Lab word
        // oldpk: as before.)
        if (specials > 0 || !g.specialsSeen || LabOption("oldpk")) g.noSpecialSince = 0;
        else if (!g.noSpecialSince) g.noSpecialSince = now;
        const bool stalled = g.noSpecialSince && now - g.noSpecialSince >= kNoSpecialMs;
        const int places = playing ? KeepSpecialPlaces(players) : kSpecialCount;
        const bool open = (!g.specialsSeen && specials < places) || stalled;
        if (open != g.openSeason && stalled) Log("squad: Payne Killer: no Max or Passos for %lu s", (now - g.noSpecialSince) / 1000);
        if (open != g.openSeason) Log("squad: Payne Killer: %s", open ? "no special yet, everybody fights everybody" : "the specials are chosen, the others stand together");
        g.openSeason = open;
    }
    BanterQuitAllowed(QuitAllowed());
    for (int i = 0; i < g.count; ++i) WorkOn(thread, g.members[i], now);
    if (!g.md.coop) Vendettas(now);
    ToolkitMatchTick(thread, player, now);
    LabFastClock();
    ToolkitDiveTick(thread, now);
    ToolkitFlightTick(thread, now);
    ShowcaseTick(thread, player, now);
    SpectateTick(thread, player, now);
    DrillTick(thread, player, now);
    if (!g.md.coop) BrainTick(thread, now);  // (no teams of bots and opponents in co-op)
    ModesTick(thread, now);
    LooksWork(thread, now);
    if (now - g.lastTally >= kTallyEveryMs) {
        g.lastTally = now;
        Tally(thread, now);
    }
    const int watch = LogicWatchSlot(now);
    if (now - g.lastFeed >= kFeedEveryMs) {
        g.lastFeed = now;
        if (watch > 0) Watch(thread, player, (uint32_t)watch);
        LeaveTrail(thread, 0, watch > 0 ? 0 : player, now);
        {
            // (The cover map is looked at a little at a time: a map's few thousand points in a few minutes of a match.)
            PerfScope coverScope(PerfPart::CoverMap);
            // (Lab word covermapfast: eight times as many, a map in a minute or two, to make the cover files the mod
            // ships for every map, and so a filmed match has its cover from the start: blind review 1 saw none.)
            if (!LabOption("nocovermap")) CoverMapStep(kCoverMapProbes * (LabOption("covermapfast") ? kCoverMapFastTimes : 1));
        }
        for (int i = 0; i < g.count; ++i) {
            const Member& member = g.members[i];
            LeaveTrail(thread, (int)member.slot, member.step == Step::Fighting && !member.hurt ? BridgeSlotHandle(member.slot) : 0, now);
        }
    }
    if (now - g.lastSave >= kSaveEveryMs) {
        g.lastSave = now;
        PerfScope saveScope(PerfPart::WalkSave);
        WalkMapSave();
        CoverMapSave();
        RecordsSave();
        ProfileSave();
        Log("squad: walk map of level %d: %d point(s), %d link(s)", g.level, WalkMapPoints(), WalkMapLinks());
    }
    if (now - g.lastReport >= kReportEveryMs) {
        g.lastReport = now;
        // The human's own experience, as the game counts it: logged at the start of a match and whenever it changes,
        // so that a look at the log tells whether a match with bots counted.
        const int playerId = Call(thread, kGetPlayerId).Int();
        const int experience = Call(thread, kGetNetworkPlayerXp, playerId, 1).Int();
        if (experience != g.experience) {
            if (g.experience < 0) Log("squad: progress: the human has %d experience at the start of this match (rank %d)", experience, Call(thread, kGetPlayerRank, playerId).Int());
            else Log("squad: progress: the human's experience went from %d to %d (rank %d)", g.experience, experience, Call(thread, kGetPlayerRank, playerId).Int());
            g.experience = experience;
        }
        BridgeKeepNote(now);
        CareerTick(thread, now);
        // (Where every bot is and what it does: every 30 s in play, every 5 s with the lab word "report5".)
        static unsigned long reportedAt = 0;
        if (LabOption("report5") || LabOption("chatty") || now - reportedAt >= 30000) reportedAt = now, Report(thread, player);
    }
}

}  // namespace kex
