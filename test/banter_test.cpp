// Runs on the build machine: the bots' moods and chat (banter.cpp) with stand-ins for the chat, the settings and the
// lab words. Lobby life, moods off, leaving in a huff (once a match, only where allowed), Vendetta moods.
// g++ -std=c++20 -I.. banter_test.cpp ../banter.cpp
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "../banter.h"
#include "../perf.h"
#include "../settings.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

namespace {
kex::Settings g_settings;
std::set<std::string> g_words;
struct Said {
    std::string name, text;
};
std::vector<Said> g_said;
}  // namespace

namespace kex {
const Settings& SettingsNow() { return g_settings; }
uint64_t PerfNow() { return 0; }  // (no cost report here)
void PerfAdd(PerfPart, uint64_t) {}
bool LabOption(const char* word) { return g_words.count(word) != 0; }
bool ChatSay(const char* name, const char* message, bool, int) {
    g_said.push_back({name, message});
    return true;
}
void Log(const char* fmt, ...) {
    if (!getenv("BANTER_LOG")) return;
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("\n");
}
}  // namespace kex
using namespace kex;

static unsigned long g_now = 100000;
static void Run(unsigned long ms) {
    for (unsigned long t = 0; t < ms; t += 100) BanterWork(g_now += 100);
}
static int SaidBy(const char* name) {
    int n = 0;
    for (const Said& said : g_said) n += said.name == name;
    return n;
}
static bool SaidOneOf(const char* name, const char* const* lines, int count) {
    for (const Said& said : g_said) {
        if (said.name != name) continue;
        for (int i = 0; i < count; ++i) {
            if (said.text == lines[i]) return true;
        }
    }
    return false;
}

int main() {
    // Lobby life: the first lobby of a game, then a match, a lobby where one bot is gone, another match and a lobby where
    // another came. (Lab word "chatall": the bots that never type would say their hello or bye only now and then. The chat
    // keeps 25 s between fresh lines and drops a line that waited 9 s, so a bye and a hello at once would be one of them.)
    g_words.insert("chatall");
    const char* first[] = {"Rook", "Vega", "Marlowe", "Quinn"};
    BanterLobby(true, first, 4, g_now);
    for (int i = 0; i < 400; ++i) BanterLobby(true, first, 4, g_now), BanterWork(g_now += 100);
    int lobbyLines = (int)g_said.size();
    CHECK(lobbyLines >= 1);
    for (const Said& said : g_said) CHECK(said.name == "Rook" || said.name == "Vega" || said.name == "Marlowe" || said.name == "Quinn");
    static const char* const kBye[] = {"gtg", "cya", "bye all", "that's me for tonight", "gn", "o/", "later", "brb food", "dinner, bye", "gotta run",
                                       "last one for me", "peace"};
    static const char* const kHello[] = {"hi", "hey all", "o/", "evening", "yo", "hello", "sup", "back", "hey hey", "hiya", "heyo", "sup all",
                                         "hey guys", "yo yo", "evening all", "made it"};
    BanterLobby(false, nullptr, 0, g_now);  // the match
    Run(30000);
    g_said.clear();
    const char* second[] = {"Rook", "Vega", "Marlowe"};
    for (int i = 0; i < 400; ++i) BanterLobby(true, second, 3, g_now), BanterWork(g_now += 100);
    CHECK(SaidOneOf("Quinn", kBye, 12));
    BanterLobby(false, nullptr, 0, g_now);
    Run(30000);
    g_said.clear();
    const char* third[] = {"Rook", "Vega", "Marlowe", "Sable"};
    for (int i = 0; i < 400; ++i) BanterLobby(true, third, 4, g_now), BanterWork(g_now += 100);
    CHECK(SaidOneOf("Sable", kHello, 16));
    g_words.erase("chatall");
    // Lobby life off, or chat off: nothing.
    BanterLobby(false, nullptr, 0, g_now);
    g_said.clear();
    g_settings.lobby = false;
    for (int i = 0; i < 300; ++i) BanterLobby(true, first, 4, g_now), BanterWork(g_now += 100);
    CHECK(g_said.empty());
    g_settings.lobby = true;
    BanterLobby(false, nullptr, 0, g_now);

    // Leaving in a huff: a hot-tempered bot that keeps dying to the human (slot 0); lab word "quitnow" takes the dice out.
    g_settings.temper = TemperChoice::Hot;
    g_words.insert("quitnow");
    BanterQuitAllowed(true);
    BanterJoined(1, "Brask", g_now);
    BanterJoined(2, "Calla", g_now);
    BanterSpawned(1, g_now);
    int quits = 0;
    for (int death = 0; death < 12; ++death) {
        g_now += 15000;  // (not soon after a spawn: only the steady rise)
        BanterKill(0, nullptr, 1, "Brask", g_now);
        for (int t = 0; t < 60; ++t) quits += BanterQuits(1, g_now += 100);
        BanterSpawned(1, g_now);
    }
    CHECK(quits == 1);
    CHECK(BanterWantsVendetta(1));
    // One a match: another bot does not leave in the same match.
    for (int death = 0; death < 12; ++death) {
        g_now += 15000;
        BanterKill(0, nullptr, 2, "Calla", g_now);
        for (int t = 0; t < 60; ++t) quits += BanterQuits(2, g_now += 100);
    }
    CHECK(quits == 1);
    BanterMatchOver(g_now);
    Run(30000);

    // Not allowed (Gang Wars, ...): never.
    BanterQuitAllowed(false);
    BanterJoined(3, "Teo", g_now);
    int notAllowed = 0;
    for (int death = 0; death < 12; ++death) {
        g_now += 15000;
        BanterKill(0, nullptr, 3, "Teo", g_now);
        for (int t = 0; t < 60; ++t) notAllowed += BanterQuits(3, g_now += 100);
    }
    CHECK(notAllowed == 0);
    BanterMatchOver(g_now);
    Run(30000);

    // Moods off: no grudge, no hunt, no huff, no Vendetta mood; the bot still talks (one that talks: "chatall").
    g_settings.mood = false;
    g_words.insert("chatall");
    BanterQuitAllowed(true);
    BanterJoined(4, "Juno", g_now);
    int moodless = 0;
    g_said.clear();
    for (int death = 0; death < 12; ++death) {
        g_now += 15000;
        BanterKill(0, nullptr, 4, "Juno", g_now);
        Run(6000);
        moodless += BanterQuits(4, g_now);
    }
    const Temper temper = BanterTemper(4, g_now);
    CHECK(moodless == 0 && temper.nemesis == 16 && !temper.hunting && temper.hurry == 1.0f);
    CHECK(!BanterWantsVendetta(4));
    CHECK(SaidBy("Juno") >= 1);
    static const char* const kSore[] = {"lucky", "really", "sure, why not", "that gun is broken", "lag", "from behind, of course", "i was reloading",
                                        "you again", "stop it", "ok i see how it is", "again?!", "this is getting personal", "leave me alone", "every time"};
    CHECK(!SaidOneOf("Juno", kSore, 14));
    g_words.erase("chatall");
    g_settings.mood = true;
    BanterMatchOver(g_now);
    Run(30000);

    // Chat off: no line at all, moods stay.
    g_settings.chat = false;
    g_said.clear();
    BanterJoined(5, "Hale", g_now);
    for (int death = 0; death < 6; ++death) BanterKill(0, nullptr, 5, "Hale", g_now += 15000), Run(6000);
    CHECK(g_said.empty());
    printf(g_failed ? "banter_test: %d FAILED\n" : "banter_test: all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
