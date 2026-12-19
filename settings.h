// Max Payne 3 KEX: the player's settings for bot matches, from the file "MP3Kex.ini" next to the plugin.
//
//   bots = 3          how many bots join a LAN match (0 to 15)
//   skill = mixed     fugitive, hardboiled, deadonarrival, hardcore, oldschool, newyorkminute (rising), mixed
//                     (one after the other), or matchme (follows your results: MP3Kex.matchme keeps the rating);
//                     the old words novice, normal and expert are still read
//   chat = on         on or off: the bots write in the game's text chat
//   temper = normal   calm, normal or hot: how easily a bot gets sore and goes after the one who keeps killing it
//   grenades = on     on or off: each bot has one grenade a life and throws it at opponents it cannot shoot
//   tone = salty      clean or salty: how the bots talk in the chat
//   teamwork = on     on or off: bots of a team work in pairs and come to each other's fights
//   tricks = on       on or off: the two best kinds of bot use what strong players use (following a grenade in, ...)
//   focus = normal    low, normal or high: how strongly bots without an opponent are drawn to where the fighting is
//   rogue = on        on or off: a bot that has had enough may hunt one opponent, or leave the match in a huff
//   regulars = on     on or off: most bots are the same ones every match, the others change
//   crews = on        on or off: some bots carry a crew tag
//   bursts = on       on or off: bots play Bursts (the multiplayer streaks) with adrenaline from kills, as players do
//   taunts = on       on or off: bots taunt with their voice after a kill (and, with tone salty, over a fallen opponent)
//   mood = on         on or off: off keeps every bot even-tempered (no sore lines, grudges, hunts or leaving in a huff)
//   kinds = mixed     mixed (each bot plays its own way), plain, rushers, marksmen, flankers, anchors, brawlers or objective
//   even = on         on or off: in a team mode one bot more or less, so that both teams have as many players
//   xp = scaled       off, normal or scaled: the experience the game gives you in a match with bots (scaled: by how
//                     good the bots are)
//   lobby = on        on or off: bots come and go between matches and talk in the lobby (hello, ready, goodbye)
//   vendettas = on    on or off: bots declare Vendettas the way players do, and know when you declare one on them
//   career = on       on or off: your LAN career: it starts as a copy of your online experience, then LAN matches add
//                     to it only, kept in MP3Kex.career between launches (your online save is never written)
//   network = offline offline or online: offline keeps the game off Rockstar's servers by itself, no firewall rule
//                     needed (offline.h, read by the plugin at start); online leaves the game as it is
//   brain = new       new or classic: classic brings back how 1.2.0's bots moved, saw and aimed (no nav data, the
//                     earlier senses, aim and reactions), for comparing the two
//   mind = recommended recommended or old: in Deathmatch, recommended bots fight with the planner mind, hard cover
//                     (snap, peek, blindfire), vaults on their fight ways and calm strafing; old brings back the bots
//                     of before 2026-12-19. Lab games go by the lab's words instead.
//
// The file is written with these lines when it is missing, and read again when it changes, so a change counts from
// the next match on. The bot rows of the game's MATCH SETTINGS screen (menu.h) write the same file.
#pragma once

namespace kex {

// Rising; the names are the ones the game gives its own difficulty levels and arcade modes.
enum class SkillChoice { Fugitive, HardBoiled, DeadOnArrival, Hardcore, OldSchool, NewYorkMinute, Mixed, MatchMe };
const int kSkillChoices = 8;
enum class TemperChoice { Calm, Normal, Hot };
enum class ToneChoice { Clean, Salty };
enum class FocusChoice { Low, Normal, High };
// Each its own way, or everybody one way (the order of squad.cpp's personas these stand for is kept there).
enum class KindsChoice { Mixed, Plain, Rushers, Marksmen, Flankers, Anchors, Brawlers, Objective };
const int kKindsChoices = 8;
enum class XpChoice { Off, Normal, Scaled };

struct Settings {
    int bots = 3;
    SkillChoice skill = SkillChoice::DeadOnArrival;
    bool chat = true;
    TemperChoice temper = TemperChoice::Normal;
    bool grenades = true;
    ToneChoice tone = ToneChoice::Salty;
    bool teamwork = true, tricks = true;
    FocusChoice focus = FocusChoice::Normal;
    bool rogue = true, regulars = true, crews = true;
    bool bursts = true, taunts = true;
    bool mood = true;
    KindsChoice kinds = KindsChoice::Mixed;
    bool even = true;
    XpChoice xp = XpChoice::Scaled;
    bool lobby = true, vendettas = true;
    bool career = true;
    bool networkOnline = false;
    bool classicBrain = false;
    bool oldMind = false;  // mind = old
    bool operator==(const Settings&) const = default;
};

// The word the file uses for a skill ("deadonarrival", ...); "?" for none of them.
const char* SkillWord(SkillChoice skill);

// Call once, with the logic library's module handle.
void SettingsInit(void* library);

// The settings as the file has them now (looked at again at most twice a second).
const Settings& SettingsNow();

// Writes the file with these settings. Same thread as SettingsNow.
void SettingsSave(const Settings& settings);

}  // namespace kex
