// Max Payne 3 KEX: the walk map, a map of where fighters have really walked.
//
// Twelve of the game's multiplayer maps have no nav mesh, so on them the game cannot find a route for a bot. The
// plugin learns its own map instead: every fighter on foot (the human player above all, and the bots) leaves a trail
// of points about two metres apart, joined where somebody walked from one to the next. A route for a bot is the
// shortest way along those trails. What is learned is kept in a file per level next to the plugin ("walk" folder),
// so the map grows from match to match. A link that a bot could not walk after all is taken out again.
#pragma once
#include <cstdint>

namespace kex {

struct Spot {
    float x = 0, y = 0, z = 0;
};

float Between(const Spot& a, const Spot& b);
float BetweenFlat(const Spot& a, const Spot& b);

// Starts the map of this level: empty, or what the file in `folder` (path ending in a backslash) has from earlier.
// Without a file of its own there yet, the map shipped with the mod (the "ready" folder in `folder`) is read; what is learned on
// top of it goes to the file of its own.
void WalkMapOpen(const wchar_t* folder, int level);
// Whether the last WalkMapOpen read the map shipped with the mod.
bool WalkMapFromReady();
// How many links the last WalkMapOpen put back (an older file's level links that bots had taken out one way).
int WalkMapPutBack();

// Whether an earlier match (or the ready map shipped with the mod) found the game's own route tasks useless on this
// level (no nav mesh), and the note of that: an empty file beside the map's.
bool WalkMapNoNavMesh();
void WalkMapNoteNoNavMesh();

// Writes the map to its file when it has changed since the last time.
void WalkMapSave();

// A fighter (walker 0 to 15) stands here on the ground now. Call a few times a second while it lives.
void WalkMapWalked(int walker, const Spot& here, unsigned long now);

// The fighter's trail is broken here: it died, got a new body, jumped or fell.
void WalkMapLost(int walker);

// The shortest known way from near `from` to near `to`, as point numbers in `out` (at most `max`, the first ones
// when the way is longer). When the links give none, guesses fill the gaps (`guess`: that search looks at every point
// round every point it reaches, 80 ms on a big map), and failing that the way leads as near as can be got. 0: no way
// known. When a spot is where a walker stands, give the walker too (else -1): its own trail is then the start or the
// end of the way.
int WalkMapRoute(int walker, const Spot& from, int toWalker, const Spot& to, int* out, int max, bool guess = true);

Spot WalkMapSpot(int point);
// The nearest point with links that lies at least `atLeast` and at most `within` from `at` on the flat and no more
// than `height` higher or lower, and not within `avoidWithin` of any of the `avoidCount` spots of `avoid`; -1 when
// there is none.
int WalkMapPointNear(const Spot& at, float atLeast, float within, float height, const Spot* avoid = nullptr, int avoidCount = 0, float avoidWithin = 0);

// The points this fighter can walk to from where it stands along links that somebody has walked, no more than
// `within` metres of way off, the nearest by way first (at most `max`). For a place to step to in a fight.
int WalkMapReach(int walker, const Spot& here, float within, int* out, int max);
// The way to one of those points: the points from the one the fighter stands at (first) to that one (last). 0 when
// the way has more than `max` points, or when another search was made since WalkMapReach.
int WalkMapWayTo(int point, int* out, int max);

// Links by sight. A walker standing on a point of its own trail asks which near points on its level are not linked
// to that point yet (the nearest first, into `out`); the caller checks which of them the fighter can see, and each
// one seen is linked with WalkMapSightLink. A link that turns out not to be walkable is not made by sight again.
int WalkMapSightCandidates(int walker, const Spot& here, int* out, int max);
void WalkMapSightLink(int walker, int point);

// True when the link between the two points was only seen so far. Such a link costs more when a route is chosen, and
// becomes an ordinary one when somebody walks it.
bool WalkMapLinkSeen(int a, int b);
int WalkMapSeenLinks();

// True when the map has a link from the first point to the second. (A route can also hold a step that is only a
// guess: between two near points that nobody has linked yet.)
bool WalkMapLinked(int a, int b);

// A bot could not walk from the first point to the second: the link is taken out that way, and the other way too
// when nobody has walked it. A guess is remembered as not walkable.
// A level link that somebody has walked is left out of routes, both ways, for this long: it stays in the map (most
// often a barrier of the present round shuts it). False when the link is not such a one: then WalkMapUnlink.
bool WalkMapShut(int a, int b, unsigned long forMs);
void WalkMapUnlink(int a, int b);
// Every walked link whose line passes within `within` of `at` (on the flat, about the same floor) is left out of
// routes for `forMs`, as WalkMapShut does for one: a dead end ahead of a bot (squad.cpp Trapped). The number shut.
int WalkMapShutNear(const Spot& at, float within, unsigned long forMs);

// True when a known point lies within this distance.
bool WalkMapKnows(const Spot& at, float within);

// A known point picked by `dice` (any number), -1 when the map is empty.
int WalkMapAnyPoint(uint32_t dice);

// A known point where a trail ends (at most one link), picked by `dice`: beyond it the map is likely unexplored.
int WalkMapAnyEnd(uint32_t dice);

// A known point with a link that was only seen, never walked, picked by `dice`.
int WalkMapAnySeen(uint32_t dice);

// Checking the map (the lab's learning runs): while on, routes prefer links that were only seen, so that bots walk
// them and each one becomes a walked link or is taken out.
void WalkMapChecking(bool on);

int WalkMapPoints();
int WalkMapLinks();

}  // namespace kex
