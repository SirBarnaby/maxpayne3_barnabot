// Runs on the build machine: MP3Kex.ini (settings.cpp) written fresh, saved and read back, read by hand-written lines.
// g++ -std=c++20 -Ifakewin -I.. settings_test.cpp ../settings.cpp; run in an empty folder.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <unistd.h>

#include "../settings.h"
#include "windows.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

namespace kex {
void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("\n");
}
}  // namespace kex
using namespace kex;

static void Later() { g_fakeTick += 600; usleep(20000); }
static void Text(const char* text) {
    FILE* f = fopen("MP3Kex.ini", "wb");
    fputs(text, f);
    fclose(f);
    Later();
}
static bool FileHas(const char* line) {
    char text[8192] = {};
    FILE* f = fopen("MP3Kex.ini", "rb");
    if (!f) return false;
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    return strstr(text, line) != nullptr;
}

int main() {
    remove("MP3Kex.ini");
    SettingsInit(nullptr);
    // A missing file is written with the defaults.
    const Settings first = SettingsNow();
    CHECK(first == Settings{});
    CHECK(FileHas("bots = 3\r\n") && FileHas("vendettas = on\r\n") && FileHas("xp = scaled\r\n") && FileHas("kinds = mixed\r\n"));
    CHECK(FileHas("career = on\r\n") && FileHas("network = offline\r\n"));
    // Every field survives a save and a read.
    Settings mine;
    mine.bots = 11;
    mine.skill = SkillChoice::MatchMe;
    mine.chat = false;
    mine.temper = TemperChoice::Hot;
    mine.grenades = false;
    mine.tone = ToneChoice::Clean;
    mine.teamwork = false;
    mine.tricks = false;
    mine.focus = FocusChoice::High;
    mine.rogue = false;
    mine.regulars = false;
    mine.crews = false;
    mine.bursts = false;
    mine.taunts = false;
    mine.mood = false;
    mine.kinds = KindsChoice::Objective;
    mine.even = false;
    mine.xp = XpChoice::Off;
    mine.lobby = false;
    mine.vendettas = false;
    mine.career = false;
    mine.networkOnline = true;
    mine.classicBrain = true;
    mine.oldMind = true;
    SettingsSave(mine);
    Later();
    CHECK(SettingsNow() == mine);
    for (int k = 0; k < kKindsChoices; ++k) {
        mine.kinds = (KindsChoice)k;
        mine.xp = (XpChoice)(k % 3);
        SettingsSave(mine);
        Later();
        CHECK(SettingsNow() == mine);
    }
    // A file of an older version: the lines it does not have are read as the defaults.
    Text("bots = 5\r\nskill = expert\r\nchat = off\r\n");
    Settings old = SettingsNow();
    CHECK(old.bots == 5 && old.skill == SkillChoice::OldSchool && !old.chat);
    CHECK(old.mood && old.kinds == KindsChoice::Mixed && old.even && old.xp == XpChoice::Scaled && old.lobby && old.vendettas);
    CHECK(old.career && !old.networkOnline && !old.classicBrain && !old.oldMind);  // (no mind line: the recommended bots)
    // Written by hand: case, hyphens and spaces inside a word, numbers out of range.
    Text("Bots=40\nskill = Hard-Boiled\nKINDS = Rushers\nxp = Normal\nmood = off\neven = off\nlobby=off\nvendettas = off\n");
    Settings hand = SettingsNow();
    CHECK(hand.bots == 15 && hand.skill == SkillChoice::HardBoiled && hand.kinds == KindsChoice::Rushers && hand.xp == XpChoice::Normal);
    CHECK(!hand.mood && !hand.even && !hand.lobby && !hand.vendettas && hand.chat);
    Text("career = off\nnetwork = Online\nbrain = Classic\nmind = Old\n");
    CHECK(!SettingsNow().career && SettingsNow().networkOnline && SettingsNow().classicBrain && SettingsNow().oldMind);
    Text("bots = -2\nkinds = nonsense\nxp = lots\nnetwork = maybe\n");
    Settings odd = SettingsNow();
    CHECK(odd.bots == 2 && odd.kinds == KindsChoice::Mixed && odd.xp == XpChoice::Scaled && !odd.networkOnline);  // (a hyphen is dropped, as in Hard-Boiled)
    // Within half a second the file is not looked at again.
    Text("bots = 7\n");
    CHECK(SettingsNow().bots == 7);
    FILE* f = fopen("MP3Kex.ini", "wb");
    fputs("bots = 9\n", f);
    fclose(f);
    CHECK(SettingsNow().bots == 7);
    remove("MP3Kex.ini");
    printf(g_failed ? "settings_test: %d FAILED\n" : "settings_test: all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
