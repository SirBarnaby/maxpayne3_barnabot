// The bots' aim model (aim.h, bot rework M4) without the game: how often a bot's bullets hit a body at each distance,
// against a still opponent and one crossing its line of fire, for each skill, next to 1.2.0's random spread. A body is
// taken as 0.5 m wide (the bullet hits when its error across is under 0.25 m); the error up and down is small enough
// to stay on the body from the chest. Checks that hits only fall with distance and the opponent's speed and only rise
// with skill, and a few bounds from the rework plan.
//
// Build and run (no game needed; test/run.sh does it):
//   g++ -std=c++20 -O1 -I.. -o /tmp/aim_test aim_test.cpp && /tmp/aim_test
#include <cmath>
#include <cstdio>

#include "aim.h"

using namespace kex;

namespace {

const char* const kSkillNames[kAimSkills] = {"Fugitive", "Hard-Boiled", "Dead on Arrival", "Hardcore", "Old School", "New York Minute"};
const float kDistances[] = {5.0f, 10.0f, 20.0f, 30.0f, 40.0f};
const float kCrossings[] = {0.0f, 2.5f, 5.0f};  // still, a walk across, a run across
const int kDistanceCount = sizeof kDistances / sizeof kDistances[0], kCrossingCount = sizeof kCrossings / sizeof kCrossings[0];
const int kShots = 40000;
const unsigned long kShotMs = 125;        // a rifle's rate
const unsigned long kStrafeTurnMs = 1000;  // the opponent turns back this often when it crosses
const float kOwnSpeed = 1.2f;             // a bot's run and gun, as measured in the lab (2026-12-03)
const float kHalfBody = 0.25f;

unsigned g_seed = 12345u;
float Die() {  // between -0.5 and 0.5, as squad.cpp's Dice(1000) / 1000 - 0.5
    g_seed = g_seed * 1103515245u + 12345u;
    return (float)((g_seed >> 8) % 1000u) / 1000.0f - 0.5f;
}

// The part of the shots of a settled bot that hit, by the aim model.
float HitsNow(int skill, float distance, float crossing) {
    float error = 0;
    int hits = 0;
    for (int i = 0; i < kShots; ++i) {
        const unsigned long at = (unsigned long)i * kShotMs;
        const bool turnedBack = crossing >= kJukeFrom && at % kStrafeTurnMs < kJukeMs;
        const float times = AimTimes(skill, crossing, kOwnSpeed, turnedBack, false);
        error = AimDrift(error, Die());
        if (std::fabs(error * AimSpreadAt(skill, false, 1.0f, times, 1.0f, distance)) < kHalfBody) ++hits;
    }
    return (float)hits / (float)kShots;
}

// The same by 1.2.0's spread: an error each way on the flat, at random, whatever the opponent does.
float HitsBefore(int skill, float distance) {
    int hits = 0;
    for (int i = 0; i < kShots; ++i) {
        const float spread = AimSpreadAt(skill, true, 1.0f, 1.0f, 1.0f, distance);
        const float turn = (float)i * 0.618f;  // (the line of fire's direction on the flat, spread round)
        const float across = (-std::sin(turn) * Die() + std::cos(turn) * Die()) * spread;
        if (std::fabs(across) < kHalfBody) ++hits;
    }
    return (float)hits / (float)kShots;
}

}  // namespace

int main() {
    float hits[kAimSkills][kDistanceCount][kCrossingCount];
    std::printf("hits of a settled bot's bullets on a body (still / walking across / running across; 1.2.0's in brackets)\n");
    std::printf("%-16s", "");
    for (const float distance : kDistances) std::printf("  %5.0f m              ", distance);
    std::printf("\n");
    for (int s = 0; s < kAimSkills; ++s) {
        std::printf("%-16s", kSkillNames[s]);
        for (int d = 0; d < kDistanceCount; ++d) {
            for (int c = 0; c < kCrossingCount; ++c) hits[s][d][c] = HitsNow(s, kDistances[d], kCrossings[c]);
            std::printf("  %3.0f/%3.0f/%3.0f (%3.0f)", 100 * hits[s][d][0], 100 * hits[s][d][1], 100 * hits[s][d][2], 100 * HitsBefore(s, kDistances[d]));
        }
        std::printf("\n");
    }

    int failed = 0;
    const float kNoise = 0.015f;
    for (int s = 0; s < kAimSkills; ++s) {
        for (int d = 0; d < kDistanceCount; ++d) {
            for (int c = 0; c < kCrossingCount; ++c) {
                const float here = hits[s][d][c];
                if (d > 0 && here > hits[s][d - 1][c] + kNoise) ++failed, std::printf("FAIL: %s hits more at %.0f m than nearer\n", kSkillNames[s], kDistances[d]);
                if (c > 0 && here > hits[s][d][c - 1] + kNoise) ++failed, std::printf("FAIL: %s hits a faster opponent more at %.0f m\n", kSkillNames[s], kDistances[d]);
                if (s > 0 && here + kNoise < hits[s - 1][d][c]) ++failed, std::printf("FAIL: %s hits less than the skill below at %.0f m\n", kSkillNames[s], kDistances[d]);
            }
        }
    }
    // (Bounds: the strongest nearly never miss a still body at 10 m; the weakest mostly miss a runner at 30 m; a runner
    // costs the weakest a larger part of their hits than the strongest, as the plan's skill table has it.)
    if (hits[5][1][0] < 0.9f) ++failed, std::printf("FAIL: New York Minute hits a still body at 10 m only %.0f%% of the time\n", 100 * hits[5][1][0]);
    if (hits[0][3][2] > 0.3f) ++failed, std::printf("FAIL: Fugitive hits a runner at 30 m %.0f%% of the time\n", 100 * hits[0][3][2]);
    const float weakKeeps = hits[0][2][2] / hits[0][2][0], strongKeeps = hits[5][2][2] / hits[5][2][0];
    if (weakKeeps >= strongKeeps) ++failed, std::printf("FAIL: a runner at 20 m costs Fugitive no larger part of its hits than New York Minute\n");
    std::printf(failed ? "aim test: %d check(s) FAILED\n" : "aim test: all checks passed\n", failed);
    return failed ? 1 : 0;
}
