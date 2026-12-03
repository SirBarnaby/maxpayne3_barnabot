// Max Payne 3 KEX, stage 5: the bots of a match.
//
// While a LAN match's mode script runs, this brings the wanted number of bots into free player slots (bridge.h),
// one after another, arms each one when the mode script lets it play, keeps each one fighting the nearest living
// opponent with the game's own fighter AI, and walks a dead bot through the mode script's respawn.
// The number comes from the settings file (settings.h), or from the lab option "botsN"; the menu will set it later.
#pragma once

#include <cstdint>

namespace kex {

// How many bots are wanted (0: none, the older single-fighter lab test in body.h runs instead).
int SquadWanted();
// The bots the host lobby shows and the next match brings: SquadWanted, but one partner in Dead Men Walking.
int SquadLobbyBots();

// The level the bot in this player slot shows (1 to 50; it follows from its skill), or 0 for a slot without a bot.
int SquadBotLevel(uint32_t slot);

// Who will play in the next match (or plays in this one): the bot that joins as number `index` (from 0). False past
// the last one. The names are drawn when first asked for and again after each match; `level` goes with the skill
// the settings ask for now.
bool SquadRoster(int index, const char** name, int* level, const char** crew);

// The crew tag the bot in this player slot carries, "" for none (or for a slot without a bot).
const char* SquadBotCrew(uint32_t slot);

// How much of an award of experience the mode script gives the human counts (settings "xp"): `about` is the slot of
// the player it is for (a kill, ...), 16 for none. Logged. Script thread.
int SquadExperience(uint32_t about, int amount, const char* kind);

// The plugin's work on the script thread (see scripttick.h).
void SquadWork(void* scriptThread, unsigned long nowMs);

// Once a frame in a match (from the scripts' WAIT): the fighting bots' triggers and the frame-by-frame look at their
// bodies (mind.inc). Script thread.
void SquadFrame(void* scriptThread, unsigned long nowMs);

// True while a match runs with the player in it: its mode script works, its end is not summed up and nobody is being
// taken out of it. Script thread.
bool SquadMatchRunning(unsigned long nowMs);

// Writes what the bots did in the present match to the log, when that has not been done yet: called when the lobby
// is back and when the library is taken out (a match that was left only ends for the squad when the next starts).
void SquadSummary();

// Lab (peek.h, "follow"): the bot in this player slot gets no orders of its own for a few seconds, and what its body
// does in that time is logged.
void SquadLabFollow(uint32_t slot, unsigned long nowMs);

// Lab (peek.h, "dodge"): gives the bot in this player slot the game's shootdodge task with these arguments, then as
// SquadLabFollow. `force`: for a body the task's command would refuse.
void SquadLabDodge(void* scriptThread, uint32_t slot, bool flag, float a, float b, bool force, unsigned long nowMs);

// Lab (survey.cpp): the lab player is set on the place where bodies appear, or the walk map's point, that lies nearest
// to (x, y) on the flat and no farther than `within` from it, so that the game loads the level around there (it keeps
// a level's rooms and floor loaded only near the human). False when no lab player lives, when there is no such place,
// or when the player stands near it already.
bool SquadLabPlayerNear(void* scriptThread, float x, float y, float within);

}  // namespace kex
