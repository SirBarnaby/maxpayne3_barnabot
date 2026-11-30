#include "banter.h"

#include <cstdio>
#include <cstring>

#include "chat.h"
#include "lab.h"
#include "log.h"
#include "settings.h"

namespace kex {

namespace {

const uint32_t kSlots = 16;
const int kChatRank = 10;

// A character. All three from 0 to 1.
struct Character {
    float talkative, sore, grudge;
};
const Character kCharacters[] = {
    {0.8f, 0.7f, 0.9f}, {0.3f, 0.2f, 0.3f}, {0.6f, 0.9f, 0.6f}, {0.9f, 0.3f, 0.5f}, {0.2f, 0.6f, 1.0f},
    {0.5f, 0.5f, 0.5f}, {0.7f, 0.1f, 0.2f}, {0.4f, 0.8f, 0.8f}, {1.0f, 0.5f, 0.4f}, {0.1f, 0.3f, 0.7f},
};

// How the temper moves (0 calm to 1 beside itself). The steps are estimates from the research notes.
const float kPerDeath = 0.10f, kSameKillerAgain = 0.20f, kDiedSoonAfterSpawn = 0.15f, kPerKill = -0.15f, kPerRevenge = -0.30f;
const unsigned long kSoonAfterSpawnMs = 5000, kCalmEveryMs = 10000;
const float kCalmStep = 0.03f;
const float kSoreFrom = 0.45f, kHuntFrom = 0.75f;
const unsigned long kGrudgeMs = 60000, kHuntMs = 25000;
const int kHuntOneIn = 6;      // of the deaths above kHuntFrom
// The setting "temper" (calm, normal, hot): how much of each rise counts. Calm bots never get sore or hold a grudge.
const float kTemperShare[] = {0.0f, 1.0f, 1.6f};
const int kStreak = 3;

// The lines. "%s" takes the other bot's name; lines with it are only used when the other is a bot.
enum Kind { Hello, Kill, KillSore, Died, DiedSore, Again, Revenge, Streak, Bye, ByeSore, Rival, kKinds };
const char* const kLines[kKinds][8] = {
    {"hf", "gl all", "lets go", "evening", "o/", "ready", "this map again", "hello hello"},
    {"gg", "close one", "good fight", "nice try", "that was tight", "got you", "phew", "almost had me %s"},
    {"sit down", "too slow", "next", "that all?", "stay down", "walked right into it", "too easy %s", "back to spawn"},
    {"nice shot", "ok that was good", "well played", "ha, got me", "fair", "didn't see that coming", "good one %s", "clean"},
    {"lucky", "really", "sure, why not", "that gun is broken", "lag", "from behind, of course", "ok %s", "i was reloading"},
    {"you again", "stop it", "ok i see how it is", "again?!", "this is getting personal", "%s. noted.", "leave me alone", "every time"},
    {"payback", "told you", "we're even", "remember me?", "that's for earlier", "there it is", "how does it feel %s", "finally"},
    {"on a roll", "anyone else?", "three and counting", "can't touch this", "keep them coming", "warming up", "who's next", "too hot"},
    {"gg", "gg all", "good game", "one more?", "gg wp", "rematch", "that was fun", "good games"},
    {"whatever", "gg i guess", "bad map", "next one is mine", "not my day", "spawns were awful", "sure. gg.", "rematch. now."},
    {"you again", "round two", "i remember last time", "not today", "back for more?", "this time it's different", "oh good, it's you", "unfinished business"},
};
const float kChance[kKinds] = {0.45f, 0.30f, 0.40f, 0.35f, 0.50f, 0.70f, 0.80f, 0.60f, 0.70f, 0.70f, 0.90f};
const int kSaltOneIn = 4;  // tone "salty": a calm winner too uses a sore winner's line this often
const unsigned long kTypingMinMs = 1200, kTypingSpanMs = 2800;
const unsigned long kGapMs = 4500, kOwnGapMs = 12000, kStaleMs = 9000;
const int kMostWaiting = 4;

struct Mind {
    bool in = false;
    char name[24] = "";
    const Character* character = &kCharacters[0];
    float temper = 0;
    unsigned long calmedAt = 0, spawnedAt = 0, saidAt = 0;
    uint32_t lastKiller = kSlots;  // who killed it last
    uint32_t nemesis = kSlots;
    unsigned long nemesisUntil = 0, huntUntil = 0;
    int streak = 0;
};
struct Waiting {
    unsigned long due;
    char name[24], text[64];
    bool team;
};

Mind g_minds[kSlots];
Waiting g_waiting[kMostWaiting];
int g_waitingCount = 0;
unsigned long g_lastLine = 0;
uint32_t g_dice = 0x9E3779B9u;
bool g_saidOff = false;

uint32_t Dice(uint32_t sides) {
    g_dice ^= g_dice << 13;
    g_dice ^= g_dice >> 17;
    g_dice ^= g_dice << 5;
    return sides ? g_dice % sides : 0;
}
bool Roll(float chance) { return Dice(1000) < (uint32_t)(chance * 1000.0f); }

float Clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

bool Salty() { return SettingsNow().tone == ToneChoice::Salty && !LabOption("clean"); }

// A line of that kind, about `other` (a bot's name, or null for a person), to be said by `mind` after a moment.
void Say(Mind& mind, Kind kind, const char* other, unsigned long now) {
    if (!SettingsNow().chat || LabOption("nochat")) return;
    if (g_waitingCount >= kMostWaiting || (mind.saidAt && now - mind.saidAt < kOwnGapMs)) return;
    if (!Roll(kChance[kind] * (0.4f + mind.character->talkative))) return;
    const char* line = nullptr;
    for (int tries = 0; tries < 8 && !line; ++tries) {
        const char* one = kLines[kind][Dice(8)];
        if (!strstr(one, "%s") || other) line = one;
    }
    if (!line) return;
    Waiting& waiting = g_waiting[g_waitingCount++];
    waiting.due = now + kTypingMinMs + Dice(kTypingSpanMs);
    snprintf(waiting.name, sizeof waiting.name, "%s", mind.name);
    snprintf(waiting.text, sizeof waiting.text, line, other ? other : "");
    waiting.team = false;
    mind.saidAt = now;
}

void Calm(Mind& mind, unsigned long now) {
    while (now - mind.calmedAt >= kCalmEveryMs) {
        mind.calmedAt += kCalmEveryMs;
        mind.temper = Clamp(mind.temper - kCalmStep);
    }
}

}  // namespace

void BanterJoined(uint32_t slot, const char* name, unsigned long now) {
    if (slot >= kSlots) return;
    Mind& mind = g_minds[slot];
    mind = Mind{};
    mind.in = true;
    snprintf(mind.name, sizeof mind.name, "%s", name);
    uint32_t sum = 0;
    for (const char* c = name; *c; ++c) sum = sum * 31 + (uint8_t)*c;
    mind.character = &kCharacters[sum % (sizeof kCharacters / sizeof kCharacters[0])];
    mind.calmedAt = mind.spawnedAt = now;
    g_dice ^= sum + (uint32_t)now;
    Say(mind, Hello, nullptr, now);
}

void BanterRival(uint32_t slot, uint32_t person, unsigned long now) {
    if (slot >= kSlots || person >= kSlots || !g_minds[slot].in) return;
    Mind& mind = g_minds[slot];
    if (kTemperShare[(int)SettingsNow().temper] > 0) mind.nemesis = person, mind.nemesisUntil = now + 2 * kGrudgeMs;
    // (In place of its hello, should that still be waiting.)
    for (int i = 0; i < g_waitingCount; ++i) {
        if (!strcmp(g_waiting[i].name, mind.name)) g_waiting[i--] = g_waiting[--g_waitingCount];
    }
    mind.saidAt = 0;
    Say(mind, Rival, nullptr, now);
}

void BanterSpawned(uint32_t slot, unsigned long now) {
    if (slot < kSlots && g_minds[slot].in) g_minds[slot].spawnedAt = now;
}

void BanterKill(uint32_t killer, const char* killerName, uint32_t victim, const char* victimName, unsigned long now) {
    if (killer >= kSlots || victim >= kSlots || killer == victim) return;
    Mind& loser = g_minds[victim];
    if (loser.in) {
        Calm(loser, now);
        const bool again = loser.lastKiller == killer;
        const float share = kTemperShare[(int)SettingsNow().temper];
        loser.temper = Clamp(loser.temper + (kPerDeath + (again ? kSameKillerAgain : 0) +
                                             (now - loser.spawnedAt < kSoonAfterSpawnMs ? kDiedSoonAfterSpawn : 0)) * (0.5f + loser.character->sore) * share);
        loser.lastKiller = killer;
        loser.streak = 0;
        if (share > 0 && Roll(0.3f + 0.7f * loser.character->grudge)) loser.nemesis = killer, loser.nemesisUntil = now + kGrudgeMs;
        if (SettingsNow().rogue && loser.temper >= kHuntFrom && loser.nemesis == killer && Dice(kHuntOneIn) == 0) {
            loser.huntUntil = now + kHuntMs;
            Log("banter: %s has had enough and goes after slot %u for a while (temper %.2f)", loser.name, (unsigned)killer, loser.temper);
        }
        Say(loser, again ? Again : loser.temper >= kSoreFrom && Salty() ? DiedSore : Died, killerName, now);
    }
    Mind& winner = g_minds[killer];
    if (winner.in) {
        Calm(winner, now);
        const bool revenge = winner.lastKiller == victim;
        const bool sore = Salty() && (winner.temper >= kSoreFrom || Dice(kSaltOneIn) == 0);
        winner.temper = Clamp(winner.temper + (revenge ? kPerRevenge : kPerKill));
        ++winner.streak;
        if (revenge) winner.lastKiller = kSlots;
        if (winner.nemesis == victim) winner.nemesis = kSlots, winner.huntUntil = 0;
        Say(winner, revenge ? Revenge : winner.streak >= kStreak && winner.streak % kStreak == 0 ? Streak : sore ? KillSore : Kill, victimName, now);
    }
}

void BanterMatchOver(unsigned long now) {
    for (Mind& mind : g_minds) {
        if (!mind.in) continue;
        mind.saidAt = 0;
        Say(mind, mind.temper >= kSoreFrom && Salty() ? ByeSore : Bye, nullptr, now);
        mind = Mind{};
    }
}

void BanterCallout(uint32_t slot, const char* text, bool team, unsigned long now) {
    if (!SettingsNow().chat || LabOption("nochat") || slot >= kSlots || !g_minds[slot].in || g_waitingCount >= kMostWaiting) return;
    Waiting& waiting = g_waiting[g_waitingCount++];
    waiting.due = now + 200 + Dice(500);
    snprintf(waiting.name, sizeof waiting.name, "%s", g_minds[slot].name);
    snprintf(waiting.text, sizeof waiting.text, "%s", text);
    waiting.team = team;
}

void BanterWork(unsigned long now) {
    if (!g_waitingCount || now - g_lastLine < kGapMs) return;
    int first = 0;
    for (int i = 1; i < g_waitingCount; ++i) {
        if ((long)(g_waiting[i].due - g_waiting[first].due) < 0) first = i;
    }
    if ((long)(now - g_waiting[first].due) < 0) return;
    const Waiting line = g_waiting[first];
    g_waiting[first] = g_waiting[--g_waitingCount];
    if (now - line.due > kStaleMs) return;  // nobody answers that late
    if (ChatSay(line.name, line.text, line.team, kChatRank)) {
        g_lastLine = now;
        Log("banter: %s: %s", line.name, line.text);
    } else if (!g_saidOff) {
        g_saidOff = true;
        Log("banter: no chat window to put a line in (said once)");
    }
}

Temper BanterTemper(uint32_t slot, unsigned long now) {
    Temper temper;
    if (slot >= kSlots || !g_minds[slot].in) return temper;
    Mind& mind = g_minds[slot];
    Calm(mind, now);
    if (mind.nemesis < kSlots && now >= mind.nemesisUntil) mind.nemesis = kSlots;
    temper.nemesis = mind.nemesis;
    temper.hunting = mind.nemesis < kSlots && now < mind.huntUntil;
    temper.hurry = 1.0f + mind.temper;
    return temper;
}

}  // namespace kex
