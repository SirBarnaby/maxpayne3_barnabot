#include "settings.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

#include "log.h"

namespace kex {

namespace {
const int kMostBots = 15;
const DWORD kLookEveryMs = 500;
const char kFileText[] =
    "; Max Payne 3 KEX: bots for LAN matches. A change counts from the next match on.\r\n"
    "; The bot rows of the LAN lobby's MATCH SETTINGS screen write this file too.\r\n"
    "\r\n"
    "; How many bots join a LAN match: 0 to 15.\r\n"
    "bots = %d\r\n"
    "\r\n"
    "; How good they are, from easy to hard: fugitive, hardboiled, deadonarrival, hardcore, oldschool,\r\n"
    "; newyorkminute, mixed (some of each), or matchme (follows your results).\r\n"
    "skill = %s\r\n"
    "\r\n"
    "; The bots write in the game's text chat: on or off.\r\n"
    "chat = %s\r\n"
    "\r\n"
    "; How easily a bot gets sore and goes after the one who keeps killing it: calm, normal or hot.\r\n"
    "temper = %s\r\n"
    "\r\n"
    "; Some bots carry a grenade and throw it at opponents behind cover or standing together: on or off.\r\n"
    "grenades = %s\r\n"
    "\r\n"
    "; How the bots talk in the chat: clean or salty (about the play, never about the person).\r\n"
    "tone = %s\r\n"
    "\r\n"
    "; Bots of a team work in pairs and come to each other's fights: on or off.\r\n"
    "teamwork = %s\r\n"
    "\r\n"
    "; The two best kinds of bot use the tricks of strong players: on or off.\r\n"
    "tricks = %s\r\n"
    "\r\n"
    "; How strongly bots without an opponent are drawn to where the fighting is: low, normal or high.\r\n"
    "focus = %s\r\n"
    "\r\n"
    "; A bot that has had enough may hunt one opponent across the map, and one a match may leave in a huff: on or off.\r\n"
    "rogue = %s\r\n"
    "\r\n"
    "; Most bots are the same ones every match and remember how it went against you; the others change: on or off.\r\n"
    "regulars = %s\r\n"
    "\r\n"
    "; Some bots carry a crew tag: on or off.\r\n"
    "crews = %s\r\n"
    "\r\n"
    "; Bots play Bursts (Bullet Time, Big Dog, ...) with adrenaline from kills, as players do: on or off.\r\n"
    "bursts = %s\r\n"
    "\r\n"
    "; Bots taunt with their voice after a kill: on or off.\r\n"
    "taunts = %s\r\n"
    "\r\n"
    "; Bots have moods (sore losers, grudges, hunting one opponent, leaving in a huff): on or off.\r\n"
    "mood = %s\r\n"
    "\r\n"
    "; What kind of players the bots are: mixed (each its own way), plain, rushers, marksmen, flankers, anchors,\r\n"
    "; brawlers or objective.\r\n"
    "kinds = %s\r\n"
    "\r\n"
    "; In a team mode, one bot more or less so that both teams have as many players: on or off.\r\n"
    "even = %s\r\n"
    "\r\n"
    "; The experience the game gives you in a match with bots: off, normal or scaled (by how good the bots are).\r\n"
    "xp = %s\r\n"
    "\r\n"
    "; Bots come and go between matches and talk in the lobby: on or off.\r\n"
    "lobby = %s\r\n"
    "\r\n"
    "; Bots declare Vendettas the way players do: on or off.\r\n"
    "vendettas = %s\r\n"
    "\r\n"
    "; Your LAN career: starts as a copy of your online experience, then only LAN matches add to it, kept in\r\n"
    "; MP3Kex.career between launches (your online save is never written): on or off.\r\n"
    "career = %s\r\n"
    "\r\n"
    "; offline keeps the game off Rockstar's servers by itself (no firewall rule needed; read when the game starts);\r\n"
    "; online leaves the game as it is (story or online play with the plugin installed: bots stay off then).\r\n"
    "network = %s\r\n"
    "\r\n"
    "; How the bots move, see and aim: new, or classic (as in 1.2.0, without the nav data, the newer senses, aim and\r\n"
    "; reactions).\r\n"
    "brain = %s\r\n"
    "\r\n"
    "; How the bots fight in Deathmatch: recommended (the planner mind, hard cover with peeks and blindfire, vaults on\r\n"
    "; their fight ways, calm strafing), or old (the bots of before 2026-12-19).\r\n"
    "mind = %s\r\n";
const char* const kSkillWords[kSkillChoices] = {"fugitive", "hardboiled", "deadonarrival", "hardcore", "oldschool", "newyorkminute", "mixed", "matchme"};
// The words of earlier versions of this file.
const struct {
    const char* word;
    SkillChoice skill;
} kOldSkillWords[] = {{"novice", SkillChoice::Fugitive}, {"normal", SkillChoice::DeadOnArrival}, {"expert", SkillChoice::OldSchool}};
const char* const kTemperWords[] = {"calm", "normal", "hot"};
const char* const kToneWords[] = {"clean", "salty"};
const char* const kFocusWords[] = {"low", "normal", "high"};
const char* const kKindsWords[kKindsChoices] = {"mixed", "plain", "rushers", "marksmen", "flankers", "anchors", "brawlers", "objective"};
const char* const kXpWords[] = {"off", "normal", "scaled"};
const char* OnOff(bool on) { return on ? "on" : "off"; }

wchar_t g_path[MAX_PATH] = L"";
Settings g_now;
FILETIME g_written{};
DWORD g_lastLook = 0;
bool g_looked = false;

bool Write(const Settings& settings, DWORD how) {
    HANDLE file = CreateFileW(g_path, GENERIC_WRITE, 0, nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    char text[6144];
    const int length = snprintf(text, sizeof text, kFileText, settings.bots, kSkillWords[(int)settings.skill], OnOff(settings.chat),
                                kTemperWords[(int)settings.temper], OnOff(settings.grenades), kToneWords[(int)settings.tone], OnOff(settings.teamwork),
                                OnOff(settings.tricks), kFocusWords[(int)settings.focus], OnOff(settings.rogue), OnOff(settings.regulars),
                                OnOff(settings.crews), OnOff(settings.bursts), OnOff(settings.taunts), OnOff(settings.mood),
                                kKindsWords[(int)settings.kinds], OnOff(settings.even), kXpWords[(int)settings.xp], OnOff(settings.lobby),
                                OnOff(settings.vendettas), OnOff(settings.career), settings.networkOnline ? "online" : "offline",
                                settings.classicBrain ? "classic" : "new", settings.oldMind ? "old" : "recommended");
    DWORD put = 0;
    WriteFile(file, text, (DWORD)length, &put, nullptr);
    CloseHandle(file);
    return true;
}

// The value of "name = value" in the text, lower case and without the spaces, hyphens and underscores inside it
// ("Hard-Boiled" reads as "hardboiled"), or false.
bool Value(const char* text, const char* name, char* out, size_t size) {
    const size_t nameLen = strlen(name);
    for (const char* line = text; line && *line; line = strchr(line, '\n')) {
        while (*line == '\n' || *line == '\r' || *line == ' ' || *line == '\t') ++line;
        if (_strnicmp(line, name, nameLen) != 0) continue;
        const char* p = line + nameLen;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p != '=') continue;
        ++p;
        while (*p == ' ' || *p == '\t') ++p;
        size_t n = 0;
        for (; n + 1 < size; ++p) {
            if (*p == ' ' || *p == '\t' || *p == '-' || *p == '_') continue;
            if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) break;
            out[n++] = (char)(*p >= 'A' && *p <= 'Z' ? *p - 'A' + 'a' : *p);
        }
        out[n] = 0;
        return n > 0;
    }
    return false;
}

void Read() {
    HANDLE file = CreateFileW(g_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        g_now = Settings{};
        if (Write(g_now, CREATE_NEW)) Log("settings: wrote a fresh MP3Kex.ini");
        return;
    }
    char text[8192] = {};
    DWORD got = 0;
    ReadFile(file, text, sizeof text - 1, &got, nullptr);
    CloseHandle(file);

    Settings read;
    char value[24];
    if (Value(text, "bots", value, sizeof value)) {
        int bots = atoi(value);
        read.bots = bots < 0 ? 0 : bots > kMostBots ? kMostBots : bots;
    }
    if (Value(text, "skill", value, sizeof value)) {
        for (int i = 0; i < kSkillChoices; ++i) {
            if (!strcmp(value, kSkillWords[i])) read.skill = (SkillChoice)i;
        }
        for (const auto& old : kOldSkillWords) {
            if (!strcmp(value, old.word)) read.skill = old.skill;
        }
    }
    if (Value(text, "chat", value, sizeof value)) read.chat = strcmp(value, "off") != 0;
    if (Value(text, "temper", value, sizeof value)) {
        for (int i = 0; i < 3; ++i) {
            if (!strcmp(value, kTemperWords[i])) read.temper = (TemperChoice)i;
        }
    }
    if (Value(text, "grenades", value, sizeof value)) read.grenades = strcmp(value, "off") != 0;
    if (Value(text, "tone", value, sizeof value)) read.tone = strcmp(value, "clean") ? ToneChoice::Salty : ToneChoice::Clean;
    if (Value(text, "teamwork", value, sizeof value)) read.teamwork = strcmp(value, "off") != 0;
    if (Value(text, "tricks", value, sizeof value)) read.tricks = strcmp(value, "off") != 0;
    if (Value(text, "focus", value, sizeof value)) {
        for (int i = 0; i < 3; ++i) {
            if (!strcmp(value, kFocusWords[i])) read.focus = (FocusChoice)i;
        }
    }
    if (Value(text, "rogue", value, sizeof value)) read.rogue = strcmp(value, "off") != 0;
    if (Value(text, "regulars", value, sizeof value)) read.regulars = strcmp(value, "off") != 0;
    if (Value(text, "crews", value, sizeof value)) read.crews = strcmp(value, "off") != 0;
    if (Value(text, "bursts", value, sizeof value)) read.bursts = strcmp(value, "off") != 0;
    if (Value(text, "taunts", value, sizeof value)) read.taunts = strcmp(value, "off") != 0;
    if (Value(text, "mood", value, sizeof value)) read.mood = strcmp(value, "off") != 0;
    if (Value(text, "kinds", value, sizeof value)) {
        for (int i = 0; i < kKindsChoices; ++i) {
            if (!strcmp(value, kKindsWords[i])) read.kinds = (KindsChoice)i;
        }
    }
    if (Value(text, "even", value, sizeof value)) read.even = strcmp(value, "off") != 0;
    if (Value(text, "xp", value, sizeof value)) {
        for (int i = 0; i < 3; ++i) {
            if (!strcmp(value, kXpWords[i])) read.xp = (XpChoice)i;
        }
    }
    if (Value(text, "lobby", value, sizeof value)) read.lobby = strcmp(value, "off") != 0;
    if (Value(text, "vendettas", value, sizeof value)) read.vendettas = strcmp(value, "off") != 0;
    if (Value(text, "career", value, sizeof value)) read.career = strcmp(value, "off") != 0;
    if (Value(text, "network", value, sizeof value)) read.networkOnline = strcmp(value, "online") == 0;
    if (Value(text, "brain", value, sizeof value)) read.classicBrain = strcmp(value, "classic") == 0;
    if (Value(text, "mind", value, sizeof value)) read.oldMind = strcmp(value, "old") == 0;
    if (!g_looked || !(read == g_now)) {
        Log("settings: MP3Kex.ini asks for %d bot(s), skill %s, chat %s (%s), temper %s, grenades %s, teamwork %s, tricks %s, focus %s, rogue %s, "
            "regulars %s, crews %s, bursts %s, taunts %s, mood %s, kinds %s, even teams %s, xp %s, lobby %s, vendettas %s, career %s, network %s, brain %s, mind %s",
            read.bots, kSkillWords[(int)read.skill], OnOff(read.chat), kToneWords[(int)read.tone], kTemperWords[(int)read.temper], OnOff(read.grenades),
            OnOff(read.teamwork), OnOff(read.tricks), kFocusWords[(int)read.focus], OnOff(read.rogue), OnOff(read.regulars), OnOff(read.crews),
            OnOff(read.bursts), OnOff(read.taunts), OnOff(read.mood), kKindsWords[(int)read.kinds], OnOff(read.even), kXpWords[(int)read.xp],
            OnOff(read.lobby), OnOff(read.vendettas), OnOff(read.career), read.networkOnline ? "online" : "offline", read.classicBrain ? "classic" : "new",
            read.oldMind ? "old" : "recommended");
    }
    g_now = read;
}
}  // namespace

const char* SkillWord(SkillChoice skill) {
    const int i = (int)skill;
    return i >= 0 && i < kSkillChoices ? kSkillWords[i] : "?";
}

void SettingsInit(void* library) {
    DWORD len = GetModuleFileNameW((HMODULE)library, g_path, MAX_PATH);
    while (len > 0 && g_path[len - 1] != L'\\') --len;
    swprintf(g_path + len, MAX_PATH - len, L"MP3Kex.ini");
    g_looked = false;
}

const Settings& SettingsNow() {
    const DWORD now = GetTickCount();
    if (!g_path[0] || (g_looked && now - g_lastLook < kLookEveryMs)) return g_now;
    g_lastLook = now;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    const bool there = GetFileAttributesExW(g_path, GetFileExInfoStandard, &data) != 0;
    if (!g_looked || !there || CompareFileTime(&data.ftLastWriteTime, &g_written) != 0) {
        g_written = data.ftLastWriteTime;
        Read();
        g_looked = true;
    }
    return g_now;
}

void SettingsSave(const Settings& settings) {
    if (!g_path[0] || !Write(settings, CREATE_ALWAYS)) return;
    g_looked = false;  // read back at the next look, which also writes the log line
}

}  // namespace kex
