// Max Payne 3 KEX: the lab's watch over the game's list of the things in the world (lab word "worldwatch").
//
// The game keeps every moving thing of a match (bodies, objects, pickups, projectiles, vehicles) in one list: a tree of
// places, its "CWorldRepQuadTree". When it clears a match it goes through that list, takes each thing out of the world
// and deletes it. Five times in the lab (2026-11-29 to 12-04, at a match's end or when the player left it) a thing in
// the list had been destroyed already, and the game crashed on it (the same as the owner's crash on leaving a match,
// 2026-12-04): its "take out of the world" landed on an empty method of the destroyed thing's last class, which took
// one word too many off the stack, and the game then ran the thing's address as code. Nothing in the log said what
// the thing had been, nor when it was destroyed.
//
// This watch looks through the list four times a second in a lab game that asks for it, and logs a destroyed thing as
// soon as it shows up there, with what it was when it was whole, how long it was in the list, and what the plugin
// last did to it (WorldWatchNote). Should the game then crash on it, the fault's lines say the same. It also logs a
// thing listed twice, a thing whose handle leads elsewhere (the game's "take out" would miss it), and a body nobody
// holds: a fighter's body in the world that no event id leads to any more, from its first look until it leaves the
// list. Only reads. Script thread only, except WorldWatchFaultOn.
#pragma once

#include <cstdint>

namespace kex {

// The game's class with this method table, from the table's own type record ("CPed"): its name, null when the table is
// no class of the game's; `destroyed` says whether it is rage's datBase, the table the game's destructors leave in a
// destroyed thing. Reads only; the classes are remembered (shared with the watch). Script thread only.
const char* GameClassOf(uint32_t table, bool* destroyed);

// Whether the watch is on (a lab game with the lab word): a note whose words cost work is made only then.
bool WorldWatchOn();

// A look at the list when the last one is a quarter second old (call it every work round of a match).
void WorldWatchStep(unsigned long now);

// A look now, whatever the time, with the moment named in the log (the bots' bodies are gone, the player leaves).
void WorldWatchLook(const char* moment);

// What the plugin did to a thing of the game (a bot's body made, taken out, marked as a corpse), kept for the watch's
// report of a destroyed thing at that address.
void WorldWatchNote(const void* thing, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

// The fault lines of a lab game with the watch on: what the watch knew of the faulting address (plugin thread, at
// the start and the stop of the logic library).
void WorldWatchFaultOn(bool on);

}  // namespace kex
