#include "banter.h"

#include <cstdio>
#include <cstring>

#include "chat.h"
#include "lab.h"
#include "log.h"
#include "perf.h"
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
// (Tuned 2026-11-30 after the first Deathmatch with 7 bots: about one death a bot every 70 s; with 0.75 and 0.85 a
// simulation of that match reached the huff in about 1 match of 9 before its dice, and the match had none.)
const float kSoreFrom = 0.45f, kHuntFrom = 0.65f;
const unsigned long kGrudgeMs = 60000, kHuntMs = 25000;
const int kHuntOneIn = 6;      // of the deaths above kHuntFrom
// Leaving in a huff: from this temper, after dying to the same opponent again, with this many deaths in the match,
// one time in this many (and one bot a match at most). The line comes at once, the bot goes a moment later.
const float kQuitFrom = 0.70f;
const int kQuitDeaths = 5, kQuitOneIn = 3;
const unsigned long kQuitAfterMinMs = 1500, kQuitAfterSpanMs = 2500;
// Declaring a Vendetta: from this temper or this grudge.
const float kVendettaTemper = 0.3f, kVendettaGrudge = 0.6f;
// The setting "temper" (calm, normal, hot): how much of each rise counts. Calm bots never get sore or hold a grudge.
const float kTemperShare[] = {0.0f, 1.0f, 1.6f};
const int kStreak = 3;

// The lines. "%s" takes the other bot's name; lines with it are only used when the other is a bot.
enum Kind { Hello, Kill, KillSore, Died, DiedSore, Again, Revenge, Streak, Bye, ByeSore, Rival, Quit, VDeclared, VWon, VLost, VOnMe, kKinds };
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
    {"i'm done", "nope. bye", "this is pointless", "rigged. i'm out", "whatever, i'm out", "not playing this", "enjoy %s", "gl, i'm gone"},
    {"vendetta.", "you're mine", "marked", "i'm coming for you", "vendetta on you %s", "%s. you and me.", "watch your back", "your turn"},
    {"vendetta settled", "paid in full", "told you", "and that's that", "even now %s", "done.", "settled", "that's the one"},
    {"not over", "next time", "fine. for now", "ugh", "lucky again", "this isn't done %s", "again?!", "whatever"},
    {"bring it", "come get me", "good luck with that", "ok then", "sure %s", "try it", "waiting", "cute"},
};
const float kChance[kKinds] = {0.30f, 0.20f, 0.30f, 0.25f, 0.35f, 0.50f, 0.60f, 0.40f, 0.45f, 0.50f, 0.70f, 1.0f, 0.70f, 0.70f, 0.50f, 0.50f};
const int kSaltOneIn = 4;  // tone "salty": a calm winner too uses a sore winner's line this often
const unsigned long kTypingMinMs = 1200, kTypingSpanMs = 2800;
// The chat stays sparse whatever the number of bots: a fresh line only kGapMs after the one before (a line that waits
// longer than kStaleMs is dropped, as a player does not say it that late either), a bot's own lines kOwnGapMs apart.
// Answers go sooner: a small conversation (React).
const unsigned long kGapMs = 25000, kReplyGapMs = 2500, kOwnGapMs = 60000, kStaleMs = 9000;
const int kMostWaiting = 6;
const unsigned long kCalloutGapMs = 60000;  // team callouts in the chat: one a minute at most, from those who talk

// Who talks at all. Many players never type in a match; some now and then; a few often (a bot's kind follows its
// name, so the same bot is the same kind in every match).
enum class Talker { Silent, Rare, Chatty };
const int kSilentPct = 45, kRarePct = 30;   // of bots; the rest are chatty
const float kTalkerShare[] = {0.0f, 0.35f, 1.0f};
Talker TalkerOf(const char* name) {
    uint32_t sum = 0x811C9DC5u;
    for (const char* c = name; c && *c; ++c) sum = (sum ^ (uint8_t)*c) * 16777619u;
    const uint32_t pick = (sum >> 7) % 100;
    return pick < (uint32_t)kSilentPct ? Talker::Silent : pick < (uint32_t)(kSilentPct + kRarePct) ? Talker::Rare : Talker::Chatty;
}

// Answers. A line said in the chat may be answered by another bot (the one it was about first), and that answer once
// more by the first: "%s" takes the name of the bot that is answered (always a bot: the human is never named).
const char* const kReplies[kKinds][8] = {
    {"hey", "o/", "yo", "hi %s", "evening", "sup", nullptr, nullptr},                                              // Hello
    {"rematch", "next time", "yeah yeah", "you got lucky", "gg", "wait till i respawn", "ok ok", "fair"},           // Kill
    {"lol", "calm down %s", "relax", "it's one kill", "says you", "ok buddy", "big talk", "easy there"},             // KillSore
    {"thanks", "ty", "np", "had to", "sorry not sorry", "lol", "you're welcome", nullptr},                          // Died
    {"excuses", "sure it was lag", "cope", "it's always lag", "lol", "same here honestly", "my ping is fine", "uh huh"},  // DiedSore
    {"lol", "they've got your number", "rip %s", "farming you", "ouch", "again lol", nullptr, nullptr},             // Again
    {"fair enough", "ok we're even", "lol", "here we go", "this again", nullptr, nullptr, nullptr},                 // Revenge
    {"someone stop %s", "on it", "not for long", "calm down", "nerf %s", "i'll handle it", "lol", "who let them cook"},  // Streak
    {"gg", "gg wp", "ggs", "one more", "yeah gg", "rematch?", "gg all", "see ya"},                                  // Bye
    {"lol", "it's just a game", "salty", "gg anyway", "relax", "next one then", nullptr, nullptr},                  // ByeSore
    {"oh no", "lol", "round two then", "here we go", nullptr, nullptr, nullptr, nullptr},                           // Rival
    {"bye", "rip", "lol", "one less", "rage quit", "see ya", "and gone", "o7"},                                     // Quit
    {"ooh", "lol", "drama", "get them", "popcorn", nullptr, nullptr, nullptr},                                      // VDeclared
    {"nice", "ouch", "lol", "gg", nullptr, nullptr, nullptr, nullptr},                                              // VWon
    {"lol", "unlucky", "ouch", nullptr, nullptr, nullptr, nullptr, nullptr},                                        // VLost
    {"lol", "good luck", "they're coming for you", nullptr, nullptr, nullptr, nullptr, nullptr},                    // VOnMe
};
const float kReplyChance[kKinds] = {0.35f, 0.45f, 0.55f, 0.30f, 0.55f, 0.40f, 0.30f, 0.45f, 0.50f, 0.40f, 0.30f, 0.60f, 0.40f, 0.30f, 0.30f, 0.30f};
const char* const kComebacks[] = {"whatever", "we'll see", "keep telling yourself that", "lol", "sure", "watch me", "talk is cheap", "ok"};
const float kComebackChance = 0.35f;

struct Mind {
    bool in = false;
    char name[24] = "";
    const Character* character = &kCharacters[0];
    float temper = 0;
    unsigned long calmedAt = 0, spawnedAt = 0, saidAt = 0;
    uint32_t lastKiller = kSlots;  // who killed it last
    uint32_t nemesis = kSlots;
    unsigned long nemesisUntil = 0, huntUntil = 0;
    int streak = 0, deaths = 0;
    unsigned long quitAt = 0;  // it has had enough and leaves then (0: it stays)
};
struct Waiting {
    unsigned long due;
    char name[24], text[64];
    bool team;
    int kind;          // what kind of line it is (-1: a callout or a lobby line without answers)
    int level;         // 0 a fresh line, 1 an answer, 2 an answer to the answer
    char about[24];    // the bot the line was about or answers ("": nobody or a person)
};

Mind g_minds[kSlots];
Waiting g_waiting[kMostWaiting];
int g_waitingCount = 0;
unsigned long g_lastLine = 0;
uint32_t g_dice = 0x9E3779B9u;
bool g_saidOff = false;
bool g_quitAllowed = false, g_quitDone = false;  // this match lets one bot leave in a huff; one has
float g_peakTemper = 0;                           // the highest temper of the match, and whose (for the summary)
char g_peakName[32] = "";

// Lobby life: the lines of the lobby wait here until they are due, then go to the chat like the others.
const int kLobbyKept = 16, kLobbyBots = 16;
struct LobbyLine {
    unsigned long due;
    char name[24], text[32];
    bool idle;  // the lobby's own talk (may be answered)
};
LobbyLine g_lobbyLines[kLobbyKept];
int g_lobbyLineCount = 0;
bool g_lobbyShown = false;
char g_lobbyNames[kLobbyBots][24] = {};  // the bots the lobby had at the last look
int g_lobbyCount = 0;
bool g_lobbyFirst = true;  // no lobby has been seen yet in this game
const char* const kLobbyHello[] = {"hi", "hey all", "o/", "evening", "yo", "hello", "sup", "back", "hey hey", "hiya", "heyo", "sup all",
                                   "hey guys", "yo yo", "evening all", "made it"};
const char* const kLobbyBye[] = {"gtg", "cya", "bye all", "that's me for tonight", "gn", "o/", "later", "brb food", "dinner, bye", "gotta run",
                                 "last one for me", "peace"};
const char* const kLobbyReady[] = {"ready", "rdy", "r", "ready when you are", "go go", "let's go", "waiting on host", "ready up", "start it",
                                   "any time now", "come on host", "ready ready"};
template <size_t N> const char* Pick(const char* const (&lines)[N]);
unsigned long g_lobbyIdleAt = 0;  // the lobby's next own line

bool Moods() { return SettingsNow().mood && !LabOption("nomood"); }

uint32_t Dice(uint32_t sides) {
    g_dice ^= g_dice << 13;
    g_dice ^= g_dice >> 17;
    g_dice ^= g_dice << 5;
    return sides ? g_dice % sides : 0;
}
bool Roll(float chance) { return Dice(1000) < (uint32_t)(chance * 1000.0f); }
template <size_t N> const char* Pick(const char* const (&lines)[N]) { return lines[Dice((uint32_t)N)]; }

float Clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

bool Salty() { return SettingsNow().tone == ToneChoice::Salty && !LabOption("clean"); }

// A line of that kind, about `other` (a bot's name, or null for a person), to be said by `mind` after a moment.
void Say(Mind& mind, Kind kind, const char* other, unsigned long now, bool sure = false) {
    if (!SettingsNow().chat || LabOption("nochat")) return;
    if (g_waitingCount >= kMostWaiting || (!sure && mind.saidAt && now - mind.saidAt < kOwnGapMs)) return;
    const float share = LabOption("chatall") ? 1.0f : kTalkerShare[(int)TalkerOf(mind.name)];
    if (!sure && !Roll(kChance[kind] * (0.4f + mind.character->talkative) * share)) return;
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
    waiting.kind = kind;
    waiting.level = 0;
    snprintf(waiting.about, sizeof waiting.about, "%s", other ? other : "");
    mind.saidAt = now;
}

// The lobby's own talk between matches (answered like the rest).
const int kLobbyIdle = kKinds;  // (a kind of its own, after the match's kinds)
const char* const kLobbyIdleLines[] = {"which map?", "dockyard pls", "not this map again", "anyone else lagging?", "teams?", "host pick something good",
                                       "who's hosting next", "need a better gun", "finally unlocked the fal", "one more then i'm off", "what mode is next",
                                       "gang wars next?", "coffee break", "last game was wild", "shotguns are op", "snipers ruin this map",
                                       "my aim is off today", "new loadout, don't laugh", "hoping for no campers", "warming up"};
const char* const kLobbyIdleReplies[] = {"idk", "host decides", "sure", "lol", "same", "nah", "yes pls", "nope", "fine by me", "+1", "agreed", "doubt it",
                                         "maybe", "why not", "true", "we'll see"};
const unsigned long kLobbyIdleFromMs = 35000, kLobbyIdleSpanMs = 45000;

bool g_lobbyShownForReact = false;
char g_lobbyNamesForReact[16][24] = {};
int g_lobbyCountForReact = 0;

// A bot that may answer, other than `speaker`: `prefer` (the one the line was about) when it is about and talks, else
// any that talks; null when none. In a match its bots, in the lobby the lobby's.
const char* Responder(const char* speaker, const char* prefer) {
    const char* names[kSlots + 16];
    int count = 0;
    bool preferHere = false;
    auto consider = [&](const char* name) {
        if (!name[0] || !strcmp(name, speaker) || TalkerOf(name) == Talker::Silent) return;
        if (prefer && prefer[0] && !strcmp(name, prefer)) preferHere = true;
        if (count < (int)(sizeof names / sizeof names[0])) names[count++] = name;
    };
    bool any = false;
    for (const Mind& mind : g_minds) {
        if (mind.in) consider(mind.name), any = true;
    }
    if (!any && g_lobbyShownForReact) {
        for (int i = 0; i < g_lobbyCountForReact; ++i) consider(g_lobbyNamesForReact[i]);
    }
    if (preferHere && Dice(10) < 6) return prefer;
    return count ? names[Dice((uint32_t)count)] : nullptr;
}

void Queue(const char* name, const char* text, int kind, int level, const char* about, unsigned long due) {
    if (g_waitingCount >= kMostWaiting) return;
    Waiting& waiting = g_waiting[g_waitingCount++];
    waiting.due = due;
    snprintf(waiting.name, sizeof waiting.name, "%s", name);
    snprintf(waiting.text, sizeof waiting.text, text, about ? about : "");
    waiting.team = false;
    waiting.kind = kind;
    waiting.level = level;
    snprintf(waiting.about, sizeof waiting.about, "%s", about ? about : "");
}

// A line has just appeared in the chat: maybe somebody answers it, and maybe the first answers back.
void React(const Waiting& said, unsigned long now) {
    if (said.kind < 0 || said.level >= 2 || said.team || LabOption("noreplies")) return;
    const unsigned long due = now + 1800 + Dice(3200);
    if (said.level == 1) {
        // (The one answered may answer back: only a bot that talks often, and not every time.)
        const char* first = said.about;
        if (!first[0] || TalkerOf(first) == Talker::Silent) return;
        if (!Roll(kComebackChance * kTalkerShare[(int)TalkerOf(first)])) return;
        Queue(first, kComebacks[Dice(sizeof kComebacks / sizeof kComebacks[0])], said.kind, 2, said.name, due);
        return;
    }
    const char* who = Responder(said.name, said.about);
    if (!who) return;
    const float chance = (said.kind == kLobbyIdle ? 0.45f : kReplyChance[said.kind]) * (LabOption("chatall") ? 1.0f : kTalkerShare[(int)TalkerOf(who)] + 0.2f);
    if (!Roll(chance)) return;
    const char* line = nullptr;
    for (int tries = 0; tries < 8 && !line; ++tries) {
        line = said.kind == kLobbyIdle ? kLobbyIdleReplies[Dice(sizeof kLobbyIdleReplies / sizeof kLobbyIdleReplies[0])] : kReplies[said.kind][Dice(8)];
    }
    if (!line) return;
    Queue(who, line, said.kind, 1, said.name, due);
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
    if (slot >= kSlots || person >= kSlots || !g_minds[slot].in || !Moods()) return;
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
    const bool moods = Moods();
    Mind& loser = g_minds[victim];
    if (loser.in) {
        Calm(loser, now);
        const bool again = loser.lastKiller == killer;
        const float share = moods ? kTemperShare[(int)SettingsNow().temper] : 0.0f;
        loser.temper = Clamp(loser.temper + (kPerDeath + (again ? kSameKillerAgain : 0) +
                                             (now - loser.spawnedAt < kSoonAfterSpawnMs ? kDiedSoonAfterSpawn : 0)) * (0.5f + loser.character->sore) * share);
        loser.lastKiller = killer;
        loser.streak = 0;
        ++loser.deaths;
        if (loser.temper > g_peakTemper) g_peakTemper = loser.temper, snprintf(g_peakName, sizeof g_peakName, "%s", loser.name);
        if (LabOption("moodlog")) Log("banter: %s's temper %.2f after death %d (slot %u%s)", loser.name, loser.temper, loser.deaths, (unsigned)killer, again ? ", again" : "");
        if (share > 0 && Roll(0.3f + 0.7f * loser.character->grudge)) loser.nemesis = killer, loser.nemesisUntil = now + kGrudgeMs;
        if (SettingsNow().rogue && share > 0 && loser.temper >= kHuntFrom && loser.nemesis == killer && Dice(kHuntOneIn) == 0) {
            loser.huntUntil = now + kHuntMs;
            Log("banter: %s has had enough and goes after slot %u for a while (temper %.2f)", loser.name, (unsigned)killer, loser.temper);
        }
        // (Lab word "quitnow": the first bot with 3 deaths leaves, whatever its temper, to see the leaving work.)
        const bool wants = LabOption("quitnow") ? loser.deaths >= 3
                                                : again && loser.temper >= kQuitFrom && loser.deaths >= kQuitDeaths && Dice(kQuitOneIn) == 0;
        if (SettingsNow().rogue && share > 0 && g_quitAllowed && !g_quitDone && !LabOption("noquit") && wants) {
            g_quitDone = true;
            loser.quitAt = now + kQuitAfterMinMs + Dice(kQuitAfterSpanMs);
            Log("banter: %s has had enough of slot %u and leaves the match in a huff (temper %.2f, %d deaths)", loser.name, (unsigned)killer, loser.temper,
                loser.deaths);
            Say(loser, Quit, killerName, now, true);
        } else {
            Say(loser, again && moods ? Again : loser.temper >= kSoreFrom && Salty() ? DiedSore : Died, killerName, now);
        }
    }
    Mind& winner = g_minds[killer];
    if (winner.in) {
        Calm(winner, now);
        const bool revenge = moods && winner.lastKiller == victim;
        const bool sore = moods && Salty() && (winner.temper >= kSoreFrom || Dice(kSaltOneIn) == 0);
        winner.temper = Clamp(winner.temper + (revenge ? kPerRevenge : kPerKill));
        ++winner.streak;
        if (winner.lastKiller == victim) winner.lastKiller = kSlots;
        if (winner.nemesis == victim) winner.nemesis = kSlots, winner.huntUntil = 0;
        Say(winner, revenge ? Revenge : winner.streak >= kStreak && winner.streak % kStreak == 0 ? Streak : sore ? KillSore : Kill, victimName, now);
    }
}

void BanterMatchOver(unsigned long now) {
    if (Moods() && g_peakName[0])
        Log("banter: tempers in that match: highest %.2f (%s); bots go after one opponent from %.2f, leave in a huff from %.2f%s", g_peakTemper,
            g_peakName, kHuntFrom, kQuitFrom, g_quitDone ? " (one did)" : "");
    g_peakTemper = 0, g_peakName[0] = 0;
    for (Mind& mind : g_minds) {
        if (!mind.in) continue;
        mind.saidAt = 0;
        Say(mind, mind.temper >= kSoreFrom && Salty() && Moods() ? ByeSore : Bye, nullptr, now);
        mind = Mind{};
    }
    g_quitAllowed = g_quitDone = false;
}

void BanterCallout(uint32_t slot, const char* text, bool team, unsigned long now) {
    if (!SettingsNow().chat || LabOption("nochat") || slot >= kSlots || !g_minds[slot].in || g_waitingCount >= kMostWaiting) return;
    // (Team callouts too come from those who talk: never from a silent bot, seldom from one that rarely types.)
    // (And seldom at all: with fifteen bots the team chat was all callouts, a line every 15 s.)
    static unsigned long calledAt = 0;
    if (!LabOption("chatall") && ((calledAt && now - calledAt < kCalloutGapMs) || !Roll(kTalkerShare[(int)TalkerOf(g_minds[slot].name)] * 0.3f))) return;
    calledAt = now ? now : 1;
    Waiting& waiting = g_waiting[g_waitingCount++];
    waiting.kind = -1;
    waiting.level = 0;
    waiting.about[0] = 0;
    waiting.due = now + 200 + Dice(500);
    snprintf(waiting.name, sizeof waiting.name, "%s", g_minds[slot].name);
    snprintf(waiting.text, sizeof waiting.text, "%s", text);
    waiting.team = team;
}

void BanterWork(unsigned long now) {
    PerfScope perfScope(PerfPart::Chat);
    for (int i = 0; i < g_lobbyLineCount && g_waitingCount < kMostWaiting; ++i) {
        const LobbyLine& line = g_lobbyLines[i];
        if ((long)(now - line.due) < 0) continue;
        Waiting& waiting = g_waiting[g_waitingCount++];
        waiting.due = now;
        snprintf(waiting.name, sizeof waiting.name, "%s", line.name);
        snprintf(waiting.text, sizeof waiting.text, "%s", line.text);
        waiting.team = false;
        waiting.kind = line.idle ? kLobbyIdle : -1;
        waiting.level = 0;
        waiting.about[0] = 0;
        g_lobbyLines[i--] = g_lobbyLines[--g_lobbyLineCount];
    }
    // Stale lines go; of the due ones an answer comes first (it may follow closely), a fresh line only after the gap.
    for (int i = 0; i < g_waitingCount; ++i) {
        if ((long)(now - g_waiting[i].due) > (long)kStaleMs) g_waiting[i--] = g_waiting[--g_waitingCount];
    }
    int first = -1;
    for (int i = 0; i < g_waitingCount; ++i) {
        const Waiting& one = g_waiting[i];
        if ((long)(now - one.due) < 0 || now - g_lastLine < (one.level ? kReplyGapMs : kGapMs)) continue;
        if (first < 0 || one.level > g_waiting[first].level || (one.level == g_waiting[first].level && (long)(one.due - g_waiting[first].due) < 0)) first = i;
    }
    if (first < 0) return;
    const Waiting line = g_waiting[first];
    g_waiting[first] = g_waiting[--g_waitingCount];
    if (ChatSay(line.name, line.text, line.team, kChatRank)) {
        g_lastLine = now;
        Log("banter: %s: %s%s", line.name, line.text, line.level ? " (an answer)" : "");
        React(line, now);
    } else if (!g_saidOff) {
        g_saidOff = true;
        Log("banter: no chat window to put a line in (said once)");
    }
}

Temper BanterTemper(uint32_t slot, unsigned long now) {
    Temper temper;
    if (slot >= kSlots || !g_minds[slot].in || !Moods()) return temper;
    Mind& mind = g_minds[slot];
    Calm(mind, now);
    if (mind.nemesis < kSlots && now >= mind.nemesisUntil) mind.nemesis = kSlots;
    temper.nemesis = mind.nemesis;
    temper.hunting = mind.nemesis < kSlots && now < mind.huntUntil;
    temper.hurry = 1.0f + mind.temper;
    return temper;
}

void BanterVendetta(uint32_t slot, VendettaLine line, const char* other, unsigned long now) {
    if (slot >= kSlots || !g_minds[slot].in) return;
    Mind& mind = g_minds[slot];
    static const Kind kKindOf[] = {VDeclared, VWon, VLost, VOnMe};
    if (line == VendettaLine::Won) mind.temper = Clamp(mind.temper + kPerRevenge);
    mind.saidAt = 0;
    Say(mind, kKindOf[(int)line], other, now);
}

bool BanterWantsVendetta(uint32_t slot) {
    if (slot >= kSlots || !g_minds[slot].in || !Moods() || kTemperShare[(int)SettingsNow().temper] <= 0) return false;
    const Mind& mind = g_minds[slot];
    return mind.temper >= kVendettaTemper || mind.character->grudge >= kVendettaGrudge;
}

void BanterQuitAllowed(bool allowed) { g_quitAllowed = allowed; }

bool BanterQuits(uint32_t slot, unsigned long now) {
    if (slot >= kSlots || !g_minds[slot].in || !g_minds[slot].quitAt || (long)(now - g_minds[slot].quitAt) < 0) return false;
    g_minds[slot].quitAt = 0;
    return true;
}

void BanterLeft(uint32_t slot) {
    if (slot >= kSlots) return;
    g_minds[slot] = Mind{};
}

namespace {
void LobbySay(const char* name, const char* text, unsigned long due, bool idle = false) {
    if (g_lobbyLineCount >= kLobbyKept) return;
    // (Hello, bye and ready come from those who talk; a silent bot only now and then says hello.)
    if (!LabOption("chatall") && TalkerOf(name) == Talker::Silent && (idle || Dice(4))) return;
    LobbyLine& line = g_lobbyLines[g_lobbyLineCount++];
    line.due = due;
    snprintf(line.name, sizeof line.name, "%s", name);
    snprintf(line.text, sizeof line.text, "%s", text);
    line.idle = idle;
}
bool Among(const char* name, const char (*names)[24], int count) {
    for (int i = 0; i < count; ++i) {
        if (!strcmp(names[i], name)) return true;
    }
    return false;
}
}  // namespace

void BanterLobby(bool hostLobby, const char* const* names, int count, unsigned long now) {
    const bool on = hostLobby && SettingsNow().lobby && SettingsNow().chat && !LabOption("nochat") && !LabOption("nolobbylife");
    if (!on) {
        if (g_lobbyShown) g_lobbyLineCount = 0;  // (the match began: what was still to be said in the lobby is not)
        g_lobbyShown = false;
        g_lobbyShownForReact = false;
        return;
    }
    if (count > kLobbyBots) count = kLobbyBots;
    const bool opened = !g_lobbyShown;
    g_lobbyShown = true;
    // Who came, who went (between matches the bots that are not regulars change; the count can change in MATCH
    // SETTINGS while the lobby shows).
    char now_[kLobbyBots][24] = {};
    for (int i = 0; i < count; ++i) snprintf(now_[i], sizeof now_[i], "%s", names[i] ? names[i] : "");
    int came = 0, went = 0;
    for (int i = 0; i < g_lobbyCount; ++i) {
        if (Among(g_lobbyNames[i], now_, count)) continue;
        if (!g_lobbyFirst) LobbySay(g_lobbyNames[i], Pick(kLobbyBye), now + 800 + Dice(5000)), ++went;
    }
    for (int i = 0; i < count; ++i) {
        if (Among(now_[i], g_lobbyNames, g_lobbyCount)) continue;
        // (When the lobby first opens in a game, some are there already and say nothing.)
        if (!g_lobbyFirst || Dice(10) < 6) LobbySay(now_[i], Pick(kLobbyHello), now + 1500 + Dice(9000)), ++came;
    }
    if (opened && count > 0) {
        const int ready = 1 + (int)Dice(count < 3 ? (uint32_t)count : 3u);
        for (int i = 0; i < ready; ++i) LobbySay(now_[Dice((uint32_t)count)], Pick(kLobbyReady), now + 12000 + Dice(15000));
        g_lobbyIdleAt = now + kLobbyIdleFromMs + Dice(kLobbyIdleSpanMs);
    }
    // The lobby's own talk, now and then, from somebody who talks (it may be answered: React).
    if (count > 0 && (long)(now - g_lobbyIdleAt) >= 0) {
        g_lobbyIdleAt = now + kLobbyIdleFromMs + Dice(kLobbyIdleSpanMs);
        LobbySay(now_[Dice((uint32_t)count)], Pick(kLobbyIdleLines), now, true);
    }
    g_lobbyShownForReact = true;
    memcpy(g_lobbyNamesForReact, now_, sizeof g_lobbyNamesForReact);
    g_lobbyCountForReact = count;
    if (came || went || opened) {
        Log("banter: lobby: %d bot(s) for the next match, %d came, %d went%s", count, came, went, opened ? " (the lobby opened)" : "");
    }
    memcpy(g_lobbyNames, now_, sizeof g_lobbyNames);
    g_lobbyCount = count;
    g_lobbyFirst = false;
}

}  // namespace kex
