// Max Payne 3 KEX: the cover map, the walk map's points that a player would take cover at.
//
// The owner, 2026-12-06: "Cover places are weird. For example, cover behind a table, where behind it is a wall. So,
// covering towards a dead wall. No point. ... Perhaps you can nodegraph good cover spots, for all maps". A bot judged
// its cover only where it happened to hide. The cover map looks at every point of the walk map (walkmap.h) once, with
// the game's own level probe (worldprobe.h), in eight ways round it: a wall within reach at low cover's height is
// cover that way; it is high cover when the wall also stands over a standing head, else low cover (a body crouches
// behind it and rises over it to fire); high cover counts only with an edge to lean out of (a side clear of the wall
// and the way ahead past it open). Low cover with nothing over it and high cover with an edge are the places a player
// fires from; high cover without an edge is a dead wall. What is found is kept in a file per level beside the walk
// map's ("walk" folder, levelN.cover; the mod's own in "ready"), so a map is looked at only once.
// Script thread only (the probe's rule).
#pragma once
#include <cstdint>

#include "walkmap.h"

namespace kex {

enum class CoverKind : uint8_t { None, Low, HighDead, HighLeft, HighRight, HighBoth };

// After WalkMapOpen: the cover map of this level, from its file (or the mod's), points not looked at yet.
void CoverMapOpen(const wchar_t* folder, int level);
// Looks at the next points of the walk map, with at most `probes` probes. False when the probe cannot run.
bool CoverMapStep(int probes);
// Writes the file when something was found since the last time.
void CoverMapSave();
// The cover at a walk map point toward a heading (degrees, the game's way: 0 north, 90 west), the nearest of its
// eight ways within 30 degrees; None when it was not looked at yet or there is none.
CoverKind CoverMapAt(int point, float heading);
// The cover right at `at` (a body's place, kNavBody over its floor) toward a heading, looked at now with the same
// looks as the map's (at most 6 probes); None when no wall is within reach or the probe cannot run.
CoverKind CoverProbe(const Spot& at, float heading);
// Whether a player could fire from that cover toward the heading: low, or high with an edge.
inline bool CoverMapFiresFrom(CoverKind kind) { return kind == CoverKind::Low || kind >= CoverKind::HighLeft; }
// Points looked at, and points with any cover a player fires from.
int CoverMapLooked();
int CoverMapGood();

}  // namespace kex
