// Max Payne 3 KEX: the bots' aim model (bot rework M4), without game calls, so the cloud can test it (test/aim_test.cpp).
//
// Every bullet of the plugin's own on a bot's feet comes from one model (a shootdodge keeps its own scatter, dive.inc),
// after the Counter-Strike and Quake III bots and the studies of
// how people aim (the rework plan): an error that drifts from shot to shot rather than jumping about, wider while the
// aim settles on a new opponent, wider the faster the opponent crosses the line of fire and for a moment after it turns
// back, wider while the bot itself runs and just after it is hit. It aims at the chest; the stronger bots at the head
// when the opponent is near and slow and their aim has settled. mind.inc's RunBullet keeps the state and fires.
#pragma once
#include <algorithm>
#include <cmath>

namespace kex {

const int kAimSkills = 6;  // Fugitive to New York Minute, as squad.cpp's kSkills
const float kAimSpread[kAimSkills] = {0.95f, 0.75f, 0.62f, 0.5f, 0.4f, 0.32f};  // m across at 10 m: a steady shot at a still opponent
const float kOldSpread[kAimSkills] = {1.2f, 0.95f, 0.8f, 0.65f, 0.52f, 0.42f};  // (1.2.0's spread, for the lab word "oldaim")
const float kCrossFull = 5.0f;                                                   // m/s across the line of fire: a full run ...
const float kCrossTimes[kAimSkills] = {2.0f, 1.8f, 1.6f, 1.4f, 1.3f, 1.2f};     // ... the error against it (the plan's skill table)
const float kJukeFrom = 1.5f;        // across this fast one way and then the other: a turn back ...
const unsigned long kJukeMs = 400;   // ... throws its aim off this long ...
const float kJukeTimes = 1.35f;      // ... this much
const float kOwnRunTimes = 1.3f;     // its own run at kCrossFull
const unsigned long kFlinchMs = 450; // just hit: its aim is off this long ...
const float kFlinchTimes = 1.5f;     // ... this much
// Suppressing fire at an opponent it does not see (situation 3: hit from out of sight, it sprays where the shots came
// from): the strong bots at the likeliest spot, the weak ones in its general direction (the rework plan).
const float kBlindTimes[kAimSkills] = {3.0f, 2.6f, 2.2f, 1.8f, 1.5f, 1.3f};
const int kHeadPct[kAimSkills] = {0, 8, 20, 40, 60, 80};  // of its shots go for the head when it can (the plan: never ... whenever it can)
const float kHeadWithin = 25.0f, kHeadSlowerThan = 2.0f, kHeadSettled = 0.8f;
const float kHeadUp = 0.6f, kChestUp = 0.25f;  // over the body's place
const float kAimUp = 0.4f;           // the error up and down, as a part of the error across (a gun swings across more)
const float kAimDrift = 0.55f;       // the part of the last shot's error that stays in the next ...
const float kAimStep = 1.86f;        // ... (so the drifting error spreads as much as a new one each shot would)
const float kPelletSpread = 0.45f;   // a shotgun's own spread of its pellets, m at 10 m
const float kBulletPast = 2.0f;      // the bullet goes to a point this far past the place aimed at (it never stops short)

// How far off a shot goes, over a steady shot at a still opponent: `cross` the opponent's speed across the line of
// fire (m/s, either way), `own` the bot's own speed, `blind` suppressing fire at an opponent out of sight.
inline float AimTimes(int skill, float cross, float own, bool turnedBack, bool justHit, bool blind = false) {
    float times = 1.0f + (kCrossTimes[skill] - 1.0f) * std::min(1.0f, std::fabs(cross) / kCrossFull);
    if (turnedBack) times *= kJukeTimes;
    times *= 1.0f + (kOwnRunTimes - 1.0f) * std::min(1.0f, own / kCrossFull);
    if (justHit) times *= kFlinchTimes;
    if (blind) times *= kBlindTimes[skill];
    return times;
}

// The error's spread across, in metres at `length` m: `stance` (standing steadier, spraying wilder), `times`
// (AimTimes), `settled` (0 on a new opponent to 1 once its aim has settled: half as wide again at first).
inline float AimSpreadAt(int skill, bool old, float stance, float times, float settled, float length) {
    return (old ? kOldSpread[skill] : kAimSpread[skill]) * stance * times * (1.6f - 0.6f * settled) * std::max(0.6f, length / 10.0f);
}

// The next drifting error (in parts of the spread) from the last one and a die between -0.5 and 0.5.
inline float AimDrift(float last, float die) { return kAimDrift * last + (1.0f - kAimDrift) * kAimStep * die; }

// Whether the bot may go for the head: near, the opponent slow across its line, its aim settled.
inline bool AimMayHead(float length, float cross, float settled) {
    return length <= kHeadWithin && std::fabs(cross) < kHeadSlowerThan && settled >= kHeadSettled;
}

}  // namespace kex
