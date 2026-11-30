#include "body.h"

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "bridge.h"
#include "command.h"
#include "lab.h"
#include "log.h"

namespace kex {

namespace {

// Script commands, by the hash the game registers them under.
const uint32_t kGetPlayerId = 0x1CC648EA, kGetPlayerPed = 0x6E31E993, kDoesPedExist = 0xF7C8D072, kIsPedDead = 0xF990EBB2,
               kGetPedModel = 0x25F5E8E1, kGetPedCoords = 0x9E3ED6AF, kGetPedHeading = 0xD8D707C6,
               kSetPedHeading = 0xE9288F19, kGetOffsetFromPed = 0xAD515B68, kGetPedHealth = 0x0ECC91AC,
               kCreatePed = 0x0389EF71, kSevCreatePed = 0xF9F0D9BB, kGiveWeaponToPedHand = 0xD2103032, kTaskCombatPed = 0xCB0D8932,
               kSetPedHealth = 0x0A325D05, kSetPedCoords = 0x16BE1EC7;

// What the game's developer menu passes when it places a fighter in a multiplayer map.
const int kPedTypeFighter = 26;
// The pistol the mode scripts hand a player, and its ammunition.
const uint32_t kPistol = 0xD6CA055B;
const int kPistolAmmo = 90;

// The player counts as alive from the first moment of a match's opening camera, which runs for about 18 s: the
// fighter must not come before the player can act.
const unsigned long kPlayerSettledMs = 25000, kArmAfterMs = 6000, kFightAfterMs = 8000, kNextBodyAfterMs = 6000,
                    kReportEveryMs = 1000, kReportAnywayMs = 5000;
// The mode script calls this work every 250 ms while its match runs. This long without a call: that script ended.
const unsigned long kScriptQuietMs = 10000;
// Lab options "slow" (the fighter waits this long before it is armed), "frail" (one shot kills it) and "selfkill"
// (its first life ends by itself after this long).
const unsigned long kSlowArmAfterMs = 30000, kSelfKillAfterMs = 15000;
const int kFrailHealth = 110, kFullHealth = 200;
const int kBodiesPerMatch = 3;
// With the lab option "now" the fighter comes this soon (for a new build loaded into a match that already runs).
const unsigned long kSettledNowMs = 3000;
const float kMetresAhead = 1.5f;

enum class Step { NoMatch, WaitForPlayer, Standing, Armed, Fighting, Down, Gone, Finished };

struct Seen {
    bool exists = false, dead = false;
    int health = 0;
    float x = 0, y = 0, z = 0;
};

struct State {
    Step step = Step::NoMatch;
    unsigned long since = 0;       // when the current step began
    unsigned long playerSince = 0; // since when the player has been alive without a break; 0 = not alive
    unsigned long lastReport = 0, lastFullReport = 0;
    unsigned long lastWork = 0;    // when the mode script last ran this work
    int body = 0;                  // the fighter's handle, 0 = none
    int made = 0;                  // fighters created in this match
    unsigned long bodySince = 0;   // when the current fighter was created
    unsigned long lastOrder = 0;   // when the fighter was last told to fight
    int lives = 0;                 // lives of the bot that holds a player slot (lab option "join")
    Seen lastBody, lastPlayer;
    void* thread = nullptr;        // the script thread last seen, for the log
};

State g;

unsigned long SettledMs() { return LabOption("now") ? kSettledNowMs : kPlayerSettledMs; }

// The player slot the lab options "sevid" and "join" give the fighter: 1, or N with the lab option "slotN".
// Slot 0 is the host.
uint32_t LabPlayerSlot() {
    for (uint32_t slot = 2; slot < 16; ++slot) {
        char word[12];
        snprintf(word, sizeof word, "slot%u", (unsigned)slot);
        if (LabOption(word)) return slot;
    }
    return 1;
}

void Enter(Step step, unsigned long now) {
    g.step = step;
    g.since = now;
}

Seen Look(void* thread, int ped) {
    Seen seen;
    if (!ped || !Call(thread, kDoesPedExist, ped).Bool()) return seen;
    seen.exists = true;
    seen.dead = Call(thread, kIsPedDead, ped).Bool();
    seen.health = Call(thread, kGetPedHealth, ped).Int();
    CommandResult at = Call(thread, kGetPedCoords, ped);
    seen.x = at.Float(0);
    seen.y = at.Float(1);
    seen.z = at.Float(2);
    return seen;
}

bool Moved(const Seen& a, const Seen& b) {
    return a.exists != b.exists || a.dead != b.dead || a.health != b.health || std::fabs(a.x - b.x) > 0.5f ||
           std::fabs(a.y - b.y) > 0.5f || std::fabs(a.z - b.z) > 0.5f;
}

void Report(const char* who, const Seen& seen) {
    if (!seen.exists) {
        Log("body: %s is not in the world", who);
    } else {
        Log("body: %s %s, health %d, at (%.1f, %.1f, %.1f)", who, seen.dead ? "is DEAD" : "is alive", seen.health, seen.x, seen.y,
            seen.z);
    }
}

void Create(void* thread, int player, unsigned long now) {
    uint32_t model = (uint32_t)Call(thread, kGetPedModel, player).Int();
    float heading = Call(thread, kGetPedHeading, player).Float();
    CommandResult spot = Call(thread, kGetOffsetFromPed, player, 0.0f, kMetresAhead, 0.0f);
    float facing = heading + 180.0f;
    if (facing >= 360.0f) facing -= 360.0f;
    Log("body: creating fighter %d of %d: model 0x%08X at (%.1f, %.1f, %.1f), facing %.0f", g.made + 1, kBodiesPerMatch,
        (unsigned)model, spot.Float(0), spot.Float(1), spot.Float(2), facing);
    ++g.made;
    if (LabOption("join")) {
        // The fighter takes a player slot: the mode script's own join code runs for it (bridge.h).
        g.body = (int)BridgeJoin(thread, LabPlayerSlot(), model, spot.Float(0), spot.Float(1), spot.Float(2), facing, "KEX Bot");
    } else if (LabOption("sevid")) {
        // The mode scripts know a player's fighter by an "event id": player slot + 1, used as a handle with the top
        // bit set. This creates the fighter under the id of player slot 1, the way the scripts create co-op enemies.
        const uint32_t handle = 0x80000000u | (LabPlayerSlot() + 1);
        Log("body: lab option 'sevid': creating the fighter under event id %u (player slot %u)", LabPlayerSlot() + 1, LabPlayerSlot());
        Call(thread, kSevCreatePed, handle, model, spot.Float(0), spot.Float(1), spot.Float(2), facing, false, false);
        g.body = Call(thread, kDoesPedExist, handle).Bool() ? (int)handle : 0;
    } else {
        CommandResult made = Call(thread, kCreatePed, kPedTypeFighter, model, spot.Float(0), spot.Float(1), spot.Float(2),
                                  facing, true, false);
        g.body = made.ok ? made.Int() : 0;
    }
    if (!g.body) {
        Log("body: the game did not create the fighter");
        Enter(g.made < kBodiesPerMatch ? Step::Gone : Step::Finished, now);
        return;
    }
    Call(thread, kSetPedHeading, g.body, facing);
    if (LabOption("frail")) Call(thread, kSetPedHealth, g.body, kFrailHealth, false);
    g.bodySince = now;
    g.lives = 1;
    Log("body: fighter created, handle 0x%X", (unsigned)g.body);
    g.lastBody = Look(thread, g.body);
    Report("the fighter", g.lastBody);
    Enter(Step::Standing, now);
}

}  // namespace

void BodyWork(void* thread, unsigned long now) {
    // This work only runs from a mode script's event loop in an offline LAN session, and a mode script only runs
    // while its match does. (The lobby's "match started" state lasts a fraction of a second, so it cannot be used.)
    if (g.step != Step::NoMatch && now - g.lastWork > kScriptQuietMs) {
        Log("body: the mode script was quiet for %lu s, so that match is over (%d fighter(s) were created)",
            (now - g.lastWork) / 1000, g.made);
        BridgeMatchOver();
        g = State{};
    }
    g.lastWork = now;
    if (g.step == Step::NoMatch) {
        Log("body: a LAN match's mode script is running; waiting for the player to be alive for %lu s", SettledMs() / 1000);
        Enter(Step::WaitForPlayer, now);
    }
    if (thread != g.thread) {
        g.thread = thread;
        Log("body: working on script thread %p", thread);
    }

    int player = Call(thread, kGetPlayerPed, Call(thread, kGetPlayerId).Int()).Int();
    Seen playerNow = Look(thread, player);
    bool playerAlive = playerNow.exists && !playerNow.dead;
    if (!playerAlive) g.playerSince = 0;
    else if (!g.playerSince) g.playerSince = now ? now : 1;

    Seen bodyNow = Look(thread, g.body);
    if (now - g.lastReport >= kReportEveryMs) {
        g.lastReport = now;
        // Every few seconds also without a change: the lines show that the mode script is still running.
        bool anyway = now - g.lastFullReport >= kReportAnywayMs;
        if (anyway) {
            g.lastFullReport = now;
            BridgeLogRows();
        }
        if (anyway || Moved(playerNow, g.lastPlayer)) Report("the player", playerNow);
        if (g.body && (anyway || Moved(bodyNow, g.lastBody))) Report("the fighter", bodyNow);
        g.lastPlayer = playerNow;
        if (g.body) g.lastBody = bodyNow;
    }

    bool hasBody = g.step == Step::Standing || g.step == Step::Armed || g.step == Step::Fighting;
    if (hasBody && (!bodyNow.exists || bodyNow.dead)) {
        Log("body: the fighter %s after %lu s", bodyNow.exists ? "died" : "is gone from the world", (now - g.bodySince) / 1000);
        if (LabOption("join")) {
            // A bot in a player slot is not replaced: it respawns as a player does.
            BridgeLogRows();
            Enter(Step::Down, now);
            return;
        }
        g.body = 0;
        g.lastBody = Seen{};
        Enter(g.made < kBodiesPerMatch ? Step::Gone : Step::Finished, now);
        return;
    }

    switch (g.step) {
        case Step::WaitForPlayer:
        case Step::Gone:
            if (g.step == Step::Gone && now - g.since < kNextBodyAfterMs) break;
            if (playerAlive && now - g.playerSince >= SettledMs()) Create(thread, player, now);
            break;
        case Step::Down:
            if (bodyNow.exists && !bodyNow.dead) {
                ++g.lives;
                g.bodySince = now;
                Log("body: the bot is back in the match after %lu s (life %d)", (now - g.since) / 1000, g.lives);
                if (LabOption("frail")) Call(thread, kSetPedHealth, g.body, kFrailHealth, false);
                BridgeLogRows();
                Enter(Step::Standing, now);
                break;
            }
            BridgeRespawnStep(thread, LabPlayerSlot(), now - g.since);
            break;
        case Step::Standing:
            if (g.lives == 1 && LabOption("selfkill")) {
                if (now - g.since < kSelfKillAfterMs) break;
                Log("body: lab option 'selfkill': ending the bot's first life");
                Call(thread, kSetPedHealth, g.body, 0, false);
                break;
            }
            if (now - g.since < (g.lives == 1 && LabOption("slow") ? kSlowArmAfterMs : kArmAfterMs)) break;
            if (LabOption("frail") && g.lives > 1) Call(thread, kSetPedHealth, g.body, kFullHealth, false);
            Log("body: giving the fighter a pistol");
            Log("body: pistol handle %d", Call(thread, kGiveWeaponToPedHand, g.body, kPistol, kPistolAmmo, 0).Int());
            Enter(Step::Armed, now);
            break;
        case Step::Armed:
            if (now - g.since < kFightAfterMs - kArmAfterMs || !playerAlive) break;
            if (LabOption("passive")) {
                Log("body: lab option 'passive': the fighter gets no order to fight");
            } else {
                if (LabOption("near")) {
                    // Lab: the mode script spawns a bot far from the player; this brings it face to face.
                    CommandResult spot = Call(thread, kGetOffsetFromPed, player, 0.0f, kMetresAhead, 0.0f);
                    Call(thread, kSetPedCoords, g.body, spot.Float(0), spot.Float(1), spot.Float(2), false);
                    Log("body: lab option 'near': fighter moved to (%.1f, %.1f, %.1f)", spot.Float(0), spot.Float(1), spot.Float(2));
                }
                Log("body: telling the fighter to fight the player");
                Call(thread, kTaskCombatPed, g.body, player);
            }
            g.lastOrder = now;
            Enter(Step::Fighting, now);
            break;
        case Step::Fighting:
            // A fighter's order ends with its target. When the player is back in the match, it gets the order again.
            if (LabOption("passive") || !playerAlive || g.playerSince <= g.lastOrder || now - g.playerSince < kArmAfterMs) break;
            Log("body: the player is back; telling the fighter to fight again");
            Call(thread, kTaskCombatPed, g.body, player);
            g.lastOrder = now;
            break;
        case Step::Finished:
        case Step::NoMatch:
            break;
    }
}

}  // namespace kex
