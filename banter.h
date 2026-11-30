// Max Payne 3 KEX: what the bots feel and say (logic library).
//
// Each bot has a character that stays with its name (how talkative, how sore a loser, how much it holds a grudge)
// and a mood that moves with the match: dying raises its temper, more so twice in a row to the same opponent or
// right after spawning; kills and time calm it. The mood shows in the game's own text chat (chat.h) and bends its
// play a little (squad.cpp asks BanterTemper): it prefers the opponent who last killed it, pushes sooner when
// sore, and now and then, when really sore, hunts that one opponent across the map for a short while.
// Off with "chat = off" in MP3Kex.ini (the lines only; the moods stay). "tone = clean" leaves out the lines of a
// sore winner or loser; "rogue = off" keeps a bot from hunting one opponent across the map and from leaving a match
// in a huff (one bot a match at most, and only where the match allows it: squad.cpp brings another in after a while).
// "mood = off": no moods at all (every bot is even-tempered, says no sore line and holds no grudge).
// Lobby life ("lobby = on"): in the host lobby the bots of the next match say hello as they come, goodbye when they
// are no longer in it, and some say they are ready.
#pragma once
#include <cstdint>

namespace kex {

// Everything here: script thread. `now` is the caller's clock in ms; slots are the match's player slots.

// A bot came into the match.
void BanterJoined(uint32_t slot, const char* name, unsigned long now);
// A bot's new body appeared.
void BanterSpawned(uint32_t slot, unsigned long now);
// A bot that came into the match remembers losing to the person in slot `person` in earlier matches: it starts
// with a grudge against them, and says so instead of hello.
void BanterRival(uint32_t slot, uint32_t person, unsigned long now);
// One kill. A name is null when that slot holds a person.
void BanterKill(uint32_t killer, const char* killerName, uint32_t victim, const char* victimName, unsigned long now);
// The match ended: the bots say goodbye, then every mood is forgotten.
void BanterMatchOver(unsigned long now);
// A bot calls out what it does (a Burst it plays) in the chat: a moment later, in its team's chat when `team`.
// Only with "chat = on"; no mood or chance in it.
void BanterCallout(uint32_t slot, const char* text, bool team, unsigned long now);
// Puts the lines that are due into the chat. Call often, in a match and in the lobby.
void BanterWork(unsigned long now);

// Vendettas (squad.cpp keeps them, the mode script shows them): what a bot says when it declares one on `other`
// (a bot's name, or null for a person), settles it, loses it, or learns that one was declared on it.
enum class VendettaLine { Declared, Won, Lost, OnMe };
void BanterVendetta(uint32_t slot, VendettaLine line, const char* other, unsigned long now);
// A bot's mood says it would declare a Vendetta on the one who keeps killing it (its grudge and temper decide).
bool BanterWantsVendetta(uint32_t slot);

// Leaving in a huff: whether the match lets a bot leave now (squad.cpp says so all the time; one bot a match).
void BanterQuitAllowed(bool allowed);
// True once, a moment after a bot that has had enough said so: squad.cpp takes it out of the match then.
bool BanterQuits(uint32_t slot, unsigned long now);
// The bot in this slot is gone from the match (left in a huff): its mood is forgotten.
void BanterLeft(uint32_t slot);

// Lobby life: call often while the host lobby shows (`hostLobby`) and not; `names` are the bots of the next match.
void BanterLobby(bool hostLobby, const char* const* names, int count, unsigned long now);

// How a bot's mood bends its play now.
struct Temper {
    uint32_t nemesis = 16;  // the slot it would rather fight, 16 = none
    bool hunting = false;   // it goes after the nemesis wherever that is
    float hurry = 1.0f;     // above 1: it closes in sooner when its shots do nothing
};
Temper BanterTemper(uint32_t slot, unsigned long now);

}  // namespace kex
