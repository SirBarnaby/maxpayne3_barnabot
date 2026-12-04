#include "survey.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "command.h"
#include "gangwars.h"
#include "lab.h"
#include "log.h"
#include "perf.h"
#include "squad.h"
#include "tracefile.h"
#include "worldprobe.h"

namespace kex {

namespace {

// The survey runs from the peek work (about 8 times a second in a match), at most this long each time unless the box
// asks for another time: a hidden lab match can spare it (r282: 2 ms a turn left the probes idle 99% of the time,
// 872 s for a rooftop).
const double kSurveyMsPerFrame = 12.0;
// The game keeps a level's collision loaded only around the human and where it is asked for (the bots ask around
// themselves every think, squad.cpp Floored). A probe where nothing is loaded meets only the level's coarse shell
// (r282: the Moderno rooftop's far half came out as street, 170 m down). So the survey asks for collision along the
// row it is on and the row kCollisionAhead m further, on points kCollisionGrid apart, every kCollisionEveryMs, and
// probes a row only once the collision up to it was asked for kSurveyWarmupMs before (2026-12-03: without that wait
// a fast survey outran the loading, and a third of Branco HQ came out empty). (2026-12-02: asking all over the box
// every turn, about 600 asks a second, also worked; the game faulted once as a match was cleared with such a survey
// still running, so the survey now stops with its match. The lab player sent out of some matches was the mode
// script's idle check, survey or not.)
const uint32_t kRequestCollisionAtCoord = 0xCD9805E7;  // REQUEST_COLLISION_AT_COORD (x, y, z)
const float kCollisionGrid = 10.0f, kCollisionAhead = 10.0f;
const unsigned long kCollisionEveryMs = 500;
const unsigned long kSurveyWarmupMs = 4000;
const int kPendingAsks = 16;
const unsigned long kSurveyReportEveryMs = 10000;
const int kMostSurfaces = 12;          // per column
const float kUnderSurface = 0.35f;     // the next probe starts this far under a surface found
const long kMostColumns = 4000000;     // (a 1 km square at 0.5 m)
// Walls (the game's line probe, worldprobe.h): from every surface toward the same surface of the column before it in
// the row and the one before it in the line of rows, level lines at these heights over the floor; a bit for each one
// that meets something. A neighbour counts as the same surface within kSameFloor up or down (a step or a slope).
const float kWallHeights[3] = {0.4f, 0.9f, 1.5f};
const float kSameFloor = 0.6f;
const float kHeadroomUpTo = 3.0f;       // how far up the room over a surface is measured
// The game loads a level's rooms, and keeps their floor, only around the human: collision asked for elsewhere does
// not bring them (2026-12-03: levels 40 and 50 came out with whole rooms missing, 60 m and more from the standing lab
// player, a sixth and a tenth of where fighters walk there). So the lab player goes along with the survey: every
// kPlayerMoveMs to the place where bodies go nearest kPlayerAhead m past the row being done, in the middle of the box,
// or, on a box wider than kOneStopWidth, by turns at two stops across it. (Lab word surveystay: it stays where it is.)
const unsigned long kPlayerMoveMs = 3000;
const float kPlayerAhead = 5.0f, kOneStopWidth = 110.0f, kPlayerReach = 40.0f;

struct Survey {
    SurveyBox box;
    int level = -1;
    long nx = 0, ny = 0, next = 0;  // columns across and along, the next column to do
    long firstRow = 0;
    // A survey that goes on from an earlier match first probes the row before its first one, without writing it down:
    // the first row's walls toward it are measured then (without them no link crossed that row, 2026-12-03).
    long startRow = 0;
    bool stay = false;  // lab word surveystay
    int stop = 0;       // the lab player's stop across the box, and how often it was moved
    long playerMoves = 0;
    unsigned long movedAt = 0;
    bool checked = false;  // the game's probes were found to be the researched code
    bool complete = false;
    long withGround = 0, surfaces = 0;
    long long probes = 0, lines = 0, blocked = 0;
    uint64_t probeTicks = 0, lineTicks = 0;
    unsigned long startedAt = 0, reportedAt = 0, askedAt = 0;
    long long collisionAsks = 0;
    // Collision asked for up to a row, and when; rows before readyRows were asked for long enough to be probed.
    struct Ask {
        long row;
        unsigned long at;
    } pending[kPendingAsks];
    int pendingCount = 0;
    long readyRows = 0;
    unsigned long gateWaits = 0;  // turns the survey waited for collision
};
Survey g_survey;
LabFile g_surveyFile;

// The surfaces of the row being surveyed and of the row before it (for the walls between neighbours).
struct ColumnSurfaces {
    int count = 0;
    float heights[kMostSurfaces];
};
std::vector<ColumnSurfaces> g_rowNow, g_rowBefore;

double MsPerProbe() { return g_survey.probes ? PerfMs(g_survey.probeTicks) / (double)g_survey.probes : 0.0; }
double MsPerLine() { return g_survey.lines ? PerfMs(g_survey.lineTicks) / (double)g_survey.lines : 0.0; }

// One line probe, timed: true when it met something (where in *hitZ).
bool TimedLine(float x0, float y0, float z0, float x1, float y1, float z1, float* hitZ) {
    const float from[3] = {x0, y0, z0}, to[3] = {x1, y1, z1};
    LineHit hit;
    const uint64_t before = PerfNow();
    const bool met = LineProbe(from, to, kProbeLevel, &hit) > 0;
    g_survey.lineTicks += PerfNow() - before;
    ++g_survey.lines;
    if (met) {
        ++g_survey.blocked;
        if (hitZ) *hitZ = hit.z;
    }
    return met;
}

// The surface of a neighbouring column that a body on `z` would walk onto (nearest in height, within kSameFloor),
// or -1.
int SameFloor(const ColumnSurfaces& column, float z) {
    int best = -1;
    for (int i = 0; i < column.count; ++i) {
        const float d = std::fabs(column.heights[i] - z);
        if (d <= kSameFloor && (best < 0 || d < std::fabs(column.heights[best] - z))) best = i;
    }
    return best;
}

// The wall bits between a surface at (x, y, z) and its neighbour's surface at (nx, ny, nz): bit i when the level line
// kWallHeights[i] over the floor meets something. -1 when there is no neighbouring surface.
int WallBits(float x, float y, float z, float nx, float ny, const ColumnSurfaces* neighbour) {
    if (!neighbour) return -1;
    const int at = SameFloor(*neighbour, z);
    if (at < 0) return -1;
    const float nz = neighbour->heights[at];
    int bits = 0;
    for (int i = 0; i < 3; ++i) {
        if (TimedLine(x, y, z + kWallHeights[i], nx, ny, nz + kWallHeights[i], nullptr)) bits |= 1 << i;
    }
    return bits;
}

// The surfaces of one column, from the top down.
int Column(float x, float y, float* heights) {
    int count = 0;
    float z = g_survey.box.ztop;
    while (count < kMostSurfaces) {
        float ground = 0;
        const uint64_t before = PerfNow();
        const int found = GroundUnder(x, y, z, &ground);
        g_survey.probeTicks += PerfNow() - before;
        ++g_survey.probes;
        // Nothing more, or no way down (a probe that answers at or above where it started).
        if (found <= 0 || !std::isfinite(ground) || ground > z + 0.05f || (count && ground >= heights[count - 1] - 0.05f)) break;
        if (ground < g_survey.box.zbottom) break;  // under the box (the probe's own reach is longer)
        heights[count++] = ground;
        z = ground - kUnderSurface;
        if (z < g_survey.box.zbottom) break;
    }
    return count;
}

void Finish(const char* why, unsigned long now) {
    const double seconds = (double)(now - g_survey.startedAt) / 1000.0;
    g_surveyFile.Print("# end (%s): %ld of %ld columns done, %ld with ground, %ld surfaces, %lld probes, %.4f ms a probe, %lld lines (%lld met something), "
                       "%.4f ms a line, %.1f s\n",
                       why, g_survey.next, g_survey.nx * g_survey.ny, g_survey.withGround, g_survey.surfaces, g_survey.probes, MsPerProbe(), g_survey.lines,
                       g_survey.blocked, MsPerLine(), seconds);
    g_surveyFile.Print("# the lab player went along %ld time(s)\n", g_survey.playerMoves);
    g_surveyFile.Close();
    Log("survey: ended (%s): %ld of %ld columns, %ld with ground, %ld surfaces, %lld probes at %.4f ms each, %lld lines at %.4f ms each, %.1f s; "
        "collision asked for %lld time(s), %lu turn(s) waited for it; the lab player went along %ld time(s)",
        why, g_survey.next, g_survey.nx * g_survey.ny, g_survey.withGround, g_survey.surfaces, g_survey.probes, MsPerProbe(), g_survey.lines, MsPerLine(),
        seconds, g_survey.collisionAsks, g_survey.gateWaits, g_survey.playerMoves);
    g_rowNow.clear();
    g_rowBefore.clear();
}

// Asks the game for the collision along the row being surveyed and the row kCollisionAhead m on (see
// kCollisionGrid), at the box's middle height.
void AskForCollision(void* scriptThread, unsigned long now) {
    if (g_survey.askedAt && now - g_survey.askedAt < kCollisionEveryMs) return;
    g_survey.askedAt = now;
    const SurveyBox& b = g_survey.box;
    const float z = 0.5f * (b.ztop + b.zbottom);
    const long rowIndex = g_survey.next / g_survey.nx;
    const float row = b.y0 + (float)rowIndex * b.step;
    const int across = (int)std::floor((b.x1 - b.x0) / kCollisionGrid + 0.5f);  // (the last ask is clamped to x1)
    for (const float y : {row, std::fmin(row + kCollisionAhead, b.y1)})
        for (int i = 0; i <= across; ++i) {
            Call(scriptThread, kRequestCollisionAtCoord, std::fmin(b.x0 + (float)i * kCollisionGrid, b.x1), y, z);
            ++g_survey.collisionAsks;
        }
    const long ahead = std::min(g_survey.ny - 1, rowIndex + (long)std::floor(kCollisionAhead / b.step));
    if (g_survey.pendingCount == kPendingAsks) {  // (full: the oldest counts now)
        g_survey.readyRows = std::max(g_survey.readyRows, g_survey.pending[0].row + 1);
        std::copy(g_survey.pending + 1, g_survey.pending + kPendingAsks, g_survey.pending);
        --g_survey.pendingCount;
    }
    g_survey.pending[g_survey.pendingCount++] = {ahead, now};
}

// Every kPlayerMoveMs: the lab player to the stretch the survey comes to next (see kPlayerMoveMs).
void MoveThePlayerAlong(void* scriptThread, unsigned long now) {
    if (g_survey.stay || (g_survey.movedAt && now - g_survey.movedAt < kPlayerMoveMs)) return;
    g_survey.movedAt = now;
    const SurveyBox& b = g_survey.box;
    const float width = b.x1 - b.x0;
    const bool two = width > kOneStopWidth;
    g_survey.stop = two ? 1 - g_survey.stop : 0;
    const float x = b.x0 + width * (two ? (g_survey.stop ? 0.73f : 0.27f) : 0.5f);
    const float y = std::fmin(b.y0 + (float)(g_survey.next / g_survey.nx) * b.step + kPlayerAhead, b.y1);
    if (SquadLabPlayerNear(scriptThread, x, y, kPlayerReach)) ++g_survey.playerMoves;
}

// The rows whose collision was asked for long enough ago may be probed now.
void TakeReadyRows(unsigned long now) {
    int done = 0;
    while (done < g_survey.pendingCount && now - g_survey.pending[done].at >= kSurveyWarmupMs) {
        g_survey.readyRows = std::max(g_survey.readyRows, g_survey.pending[done].row + 1);
        ++done;
    }
    std::copy(g_survey.pending + done, g_survey.pending + g_survey.pendingCount, g_survey.pending);
    g_survey.pendingCount -= done;
}

// Once, after the warm-up: the game's ground and line probes are the researched code (a probe that is not is never
// called; after one pass the code is not checked again).
const char* ProbesNotResearched() {
    float ground = 0;
    if (GroundUnder(g_survey.box.x0, g_survey.box.y0, g_survey.box.ztop, &ground) < 0) return "the game's ground probe is not the researched code";
    const float from[3] = {g_survey.box.x0, g_survey.box.y0, g_survey.box.ztop}, to[3] = {g_survey.box.x0, g_survey.box.y0, g_survey.box.ztop - 1.0f};
    if (LineProbe(from, to, kProbeLevel, nullptr) < 0) return "the game's line probe is not the researched code";
    return nullptr;
}

}  // namespace

bool SurveyStart(const SurveyBox& box, int level, unsigned long now, long firstRow) {
    // (A survey moves the human's fighter along, see kPlayerMoveMs: only ever in a game the lab started.)
    if (!LabGame()) {
        Log("survey: not started: the lab did not start this game, and a survey moves the player");
        return false;
    }
    if (g_surveyFile.IsOpen()) SurveyStop("a new survey began", now);
    if (!(box.step >= 0.1f) || !(box.x1 > box.x0) || !(box.y1 > box.y0) || !(box.ztop > box.zbottom)) {
        Log("survey: the box %.1f %.1f %.1f %.1f step %.2f, from %.1f down to %.1f makes no sense; not started", box.x0, box.y0, box.x1, box.y1, box.step,
            box.ztop, box.zbottom);
        return false;
    }
    const long nx = (long)std::floor((box.x1 - box.x0) / box.step) + 1, ny = (long)std::floor((box.y1 - box.y0) / box.step) + 1;
    if (nx * ny > kMostColumns) {
        Log("survey: %ld columns is too many (at most %ld); not started", nx * ny, kMostColumns);
        return false;
    }
    if (firstRow < 0 || firstRow >= ny) firstRow = 0;
    char name[96], stamp[96];
    if (!g_surveyFile.Open("survey", level, name, stamp, sizeof name)) {
        Log("survey: could not make the file %s; not started", name);
        return false;
    }
    g_survey = Survey{};
    g_survey.box = box;
    g_survey.level = level;
    g_survey.nx = nx;
    g_survey.ny = ny;
    g_survey.firstRow = firstRow;
    g_survey.startRow = firstRow > 0 ? firstRow - 1 : 0;
    g_survey.stay = LabOption("surveystay");
    g_survey.next = g_survey.startRow * nx;
    g_survey.readyRows = g_survey.startRow;
    g_rowNow.assign((size_t)nx, ColumnSurfaces{});
    g_rowBefore.assign((size_t)nx, ColumnSurfaces{});
    g_survey.startedAt = g_survey.reportedAt = now;
    g_surveyFile.Print("# mp3kex-survey 2\n# logic build %s %s\n# local time %s\n# level %d\n# collision asked for along the row and %.0f m ahead every %.0f m\n",
                       __DATE__, __TIME__, stamp, level, kCollisionAhead, kCollisionGrid);
    g_surveyFile.Print("# box %.2f %.2f %.2f %.2f step %.2f top %.2f bottom %.2f columns %ld x %ld\n", box.x0, box.y0, box.x1, box.y1, box.step, box.ztop,
                       box.zbottom, nx, ny);
    if (firstRow) g_surveyFile.Print("# from row %ld (y %.2f): the rows before were surveyed in an earlier match\n", firstRow, box.y0 + (float)firstRow * box.step);
    g_surveyFile.Print("# x y surfaces from the top down (the game's ground probe; the next probe starts %.2f m under a surface)\n", kUnderSurface);
    g_surveyFile.Print("# E x y, then for each surface of that column: headroom (m, up to %.1f), walls toward x - step, walls toward y - step\n", kHeadroomUpTo);
    g_surveyFile.Print("#   (walls: bit 1, 2, 4 when the level line %.1f, %.1f, %.1f m over the floor meets something; -1 no surface within %.1f m "
                       "there)\n",
                       kWallHeights[0], kWallHeights[1], kWallHeights[2], kSameFloor);
    Log("survey: started into traces\\%s: %ld x %ld columns, %.2f m apart, from %.1f down to %.1f%s", name, nx, ny, box.step, box.ztop, box.zbottom,
        firstRow ? ", going on from an earlier match" : "");
    if (firstRow) Log("survey: from row %ld of %ld", firstRow, ny);
    return true;
}

void SurveyStop(const char* why, unsigned long now) {
    if (g_surveyFile.IsOpen()) Finish(why, now);
}

bool SurveyRunning() { return g_surveyFile.IsOpen(); }

long SurveyRowsDone() { return g_survey.nx ? g_survey.next / g_survey.nx : 0; }

bool SurveyComplete() { return g_survey.complete; }

int SurveyLevel() { return g_survey.level; }

void SurveyStep(void* scriptThread, unsigned long now) {
    if (!g_surveyFile.IsOpen() || !scriptThread) return;
    // (A match that is over, or being left, is no place for probes: its level is being cleared.)
    if (!SquadMatchRunning(now)) {
        Finish("the match is over", now);
        return;
    }
    AskForCollision(scriptThread, now);
    MoveThePlayerAlong(scriptThread, now);
    TakeReadyRows(now);
    if (g_survey.next >= g_survey.readyRows * g_survey.nx) {
        ++g_survey.gateWaits;
        return;
    }
    if (!g_survey.checked) {
        if (const char* why = ProbesNotResearched()) {
            Finish(why, now);
            return;
        }
        g_survey.checked = true;
    }
    const uint64_t start = PerfNow();
    const double budget = g_survey.box.msPerTurn > 0 ? g_survey.box.msPerTurn : kSurveyMsPerFrame;
    const long total = g_survey.nx * g_survey.ny;
    const long ready = std::min(total, g_survey.readyRows * g_survey.nx);
    while (g_survey.next < ready && PerfMs(PerfNow() - start) < budget) {
        const long column = g_survey.next++;
        const long ix = column % g_survey.nx, iy = column / g_survey.nx;
        if (ix == 0 && iy > g_survey.startRow) {  // a new row: the one just done is the one before
            g_rowBefore.swap(g_rowNow);
            for (ColumnSurfaces& c : g_rowNow) c.count = 0;
        }
        const float step = g_survey.box.step;
        const float x = g_survey.box.x0 + (float)ix * step;
        const float y = g_survey.box.y0 + (float)iy * step;
        ColumnSurfaces& here = g_rowNow[(size_t)ix];
        const int count = Column(x, y, here.heights);
        here.count = count;
        if (!count || iy < g_survey.firstRow) continue;  // (the row before a survey that goes on: for the walls toward it)
        ++g_survey.withGround;
        g_survey.surfaces += count;
        char line[200];
        int length = snprintf(line, sizeof line, "%.2f %.2f", x, y);
        for (int i = 0; i < count && length > 0 && length < (int)sizeof line - 12; ++i) length += snprintf(line + length, sizeof line - (size_t)length, " %.2f", here.heights[i]);
        g_surveyFile.Print("%s\n", line);
        // Walls and headroom.
        char walls[400];
        int used = snprintf(walls, sizeof walls, "E %.2f %.2f", x, y);
        for (int i = 0; i < count; ++i) {
            const float z = here.heights[i];
            float top = z + kHeadroomUpTo;
            const bool up = TimedLine(x, y, z + 0.05f, x, y, z + kHeadroomUpTo, &top);
            const int left = WallBits(x, y, z, x - step, y, ix > 0 ? &g_rowNow[(size_t)ix - 1] : nullptr);
            const int back = WallBits(x, y, z, x, y - step, iy > g_survey.startRow ? &g_rowBefore[(size_t)ix] : nullptr);
            if (used > 0 && used < (int)sizeof walls - 24)
                used += snprintf(walls + used, sizeof walls - (size_t)used, " %.1f %d %d", up ? top - z : kHeadroomUpTo, left, back);
        }
        g_surveyFile.Print("%s\n", walls);
    }
    if (g_survey.next >= total) {
        g_survey.complete = true;
        Finish("all columns done", now);
        return;
    }
    if (now - g_survey.reportedAt >= kSurveyReportEveryMs) {
        g_survey.reportedAt = now;
        Log("survey: %.0f%% (%ld of %ld columns), %ld with ground, %.4f ms a probe, %.4f ms a line", 100.0 * (double)g_survey.next / (double)total,
            g_survey.next, total, g_survey.withGround, MsPerProbe(), MsPerLine());
        g_surveyFile.Flush();
    }
}

void SurveyTimeProbes(float x, float y, float z, float radius, int count) {
    if (count < 1) count = 1;
    if (count > 2000) count = 2000;
    int hits = 0, unknown = 0;
    uint64_t ticks = 0, longest = 0;
    for (int i = 0; i < count; ++i) {
        // A sunflower: the points cover the disc evenly.
        const float r = radius * std::sqrt(((float)i + 0.5f) / (float)count), angle = (float)i * 2.3999632f;
        float ground = 0;
        const uint64_t before = PerfNow();
        const int found = GroundUnder(x + r * std::cos(angle), y + r * std::sin(angle), z, &ground);
        const uint64_t took = PerfNow() - before;
        ticks += took;
        if (took > longest) longest = took;
        if (found > 0) ++hits;
        else if (found < 0) ++unknown;
    }
    Log("peek: probes: %d around (%.1f, %.1f) within %.1f m from %.1f down: %d found ground%s; %.4f ms a probe, longest %.4f ms", count, x, y, radius, z, hits,
        unknown ? " (the game's probe is not the researched code)" : "", PerfMs(ticks) / count, PerfMs(longest));
}

}  // namespace kex
