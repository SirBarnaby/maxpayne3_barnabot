// Max Payne 3 KEX: the game's own line probe (lab aid for the bot rework, milestone M0: walls).
//
// The game's ground probe (gangwars.h GroundUnder) only looks straight down, and a downward probe that starts inside a
// wall goes through it: walls cannot be measured with it. Every probe of the game goes through one core function that
// takes a request (where from, where to, what to test against, how many hits to keep) and fills in the hits; the
// ground probe fills that request with an end straight under its start (researched 2026-12-02 from exe+2F6F90). The
// line probe here fills it the same way with any end: the nearest thing the line meets, as the game sees it.
// Script thread only (the game runs its own probes there; the core needs about 18 KB of stack).
#pragma once

#include <cstdint>

namespace kex {

struct LineHit {
    float x = 0, y = 0, z = 0;   // where the line met something
    float raw[16] = {};          // the game's hit record from +0x10 on (position, then more: for the lab to read)
    uint32_t what = 0;           // the record's first word (the thing that was hit, as the game names it)
};

// What a probe tests against: the game's own choice for its ground probe (the level's collision).
const uint32_t kProbeLevel = 6;

// The nearest thing on the line from `from` to `to`: 1 and `hit` filled in, 0 when the line is clear, -1 when the
// game's code is not the researched code (nothing is called then).
int LineProbe(const float from[3], const float to[3], uint32_t types, LineHit* hit);

// Lab aids (peek "line" and "walls"): one line, with the game's hit record, into the log; and `count` level lines of
// `length` m all round a place, the distance to the first thing on each.
void LineProbeShow(const float from[3], const float to[3], uint32_t types);
void WallRing(float x, float y, float z, int count, float length, uint32_t types);

}  // namespace kex
