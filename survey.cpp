#include "survey.h"

#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

#include "command.h"
#include "gangwars.h"
#include "log.h"
#include "squad.h"
#include "tracefile.h"
#include "worldprobe.h"

namespace kex {

namespace {

// The survey runs from the peek work (about 8 times a second in a match), this long each time: a hidden lab match
// can spare it (r282: 2 ms a turn left the probes idle 99% of the time, 872 s for a rooftop).
const double kSurveyMsPerFrame = 12.0;
// The game keeps a level's collision loaded only around the human and where it is asked for (the bots ask around
// themselves every think, squad.cpp Floored). A probe where nothing is loaded meets only the level's coarse shell
// (r282: the Moderno rooftop's far half came out as street, 170 m down). So the survey asks for collision along the
// row it is on and the row kCollisionAhead m further, on points kCollisionGrid apart, every kCollisionEveryMs, and
// waits kSurveyWarmupMs before its first probe. (Asking all over the box every turn, about 600 asks a second, got
// both rooftop surveys right, but the mode script sent the lab player out of both matches, 2026-12-02 L45 and L43,
// and the game faulted once as that match was cleared with the survey still running; the bots ask about 7 a second.)
const uint32_t kRequestCollisionAtCoord = 0xCD9805E7;  // REQUEST_COLLISION_AT_COORD (x, y, z)
const float kCollisionGrid = 10.0f, kCollisionAhead = 10.0f;
const unsigned long kCollisionEveryMs = 500;
const unsigned long kSurveyWarmupMs = 3000;
const unsigned long kSurveyReportEveryMs = 10000;
const int kMostSurfaces = 12;          // per column
const float kUnderSurface = 0.35f;     // the next probe starts this far under a surface found
const long kMostColumns = 4000000;     // (a 1 km square at 0.5 m)
const size_t kSurveyBuffer = 32 * 1024;
// Walls (the game's line probe, worldprobe.h): from every surface toward the same surface of the column before it in
// the row and the one before it in the line of rows, level lines at these heights over the floor; a bit for each one
// that meets something. A neighbour counts as the same surface within kSameFloor up or down (a step or a slope).
const float kWallHeights[3] = {0.4f, 0.9f, 1.5f};
const float kSameFloor = 0.6f;
const float kHeadroomUpTo = 3.0f;       // how far up the room over a surface is measured

double TicksPerMs() {
    static const double perMs = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return (double)f.QuadPart / 1000.0;
    }();
    return perMs;
}

long long Ticks() {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
}

struct Survey {
    bool on = false;
    SurveyBox box;
    long nx = 0, ny = 0, next = 0;  // columns across and along, the next column to do
    long withGround = 0, surfaces = 0;
    long long probes = 0, probeTicks = 0, lines = 0, lineTicks = 0, blocked = 0;
    unsigned long startedAt = 0, reportedAt = 0, askedAt = 0;
    long long collisionAsks = 0;
    char buffer[kSurveyBuffer];
    size_t used = 0;
};
Survey g_survey;
LabFile g_surveyFile;

// The surfaces of the row being surveyed and of the row before it (for the walls between neighbours).
struct ColumnSurfaces {
    int count = 0;
    float heights[kMostSurfaces];
};
std::vector<ColumnSurfaces> g_rowNow, g_rowBefore;

void SurveyFlush() {
    g_surveyFile.Write(g_survey.buffer, g_survey.used);
    g_survey.used = 0;
}

void SurveyPrint(const char* format, ...) __attribute__((format(printf, 1, 2)));
void SurveyPrint(const char* format, ...) {
    char line[256];
    va_list args;
    va_start(args, format);
    const int length = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (length <= 0) return;
    const size_t n = (size_t)length < sizeof line ? (size_t)length : sizeof line - 1;
    if (g_survey.used + n > kSurveyBuffer) SurveyFlush();
    memcpy(g_survey.buffer + g_survey.used, line, n);
    g_survey.used += n;
}

double MsPerProbe() { return g_survey.probes ? (double)g_survey.probeTicks / TicksPerMs() / (double)g_survey.probes : 0.0; }
double MsPerLine() { return g_survey.lines ? (double)g_survey.lineTicks / TicksPerMs() / (double)g_survey.lines : 0.0; }

// One line probe, timed: 1 met something (where in *hitZ), 0 clear, -1 not the researched code.
int TimedLine(float x0, float y0, float z0, float x1, float y1, float z1, float* hitZ) {
    const float from[3] = {x0, y0, z0}, to[3] = {x1, y1, z1};
    LineHit hit;
    const long long before = Ticks();
    const int found = LineProbe(from, to, kProbeLevel, &hit);
    g_survey.lineTicks += Ticks() - before;
    ++g_survey.lines;
    if (found > 0) {
        ++g_survey.blocked;
        if (hitZ) *hitZ = hit.z;
    }
    return found;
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
// kWallHeights[i] over the floor meets something. -1 when there is no neighbouring surface; -2 when the probe is not
// the researched code.
int WallBits(float x, float y, float z, float nx, float ny, const ColumnSurfaces* neighbour) {
    if (!neighbour) return -1;
    const int at = SameFloor(*neighbour, z);
    if (at < 0) return -1;
    const float nz = neighbour->heights[at];
    int bits = 0;
    for (int i = 0; i < 3; ++i) {
        const int found = TimedLine(x, y, z + kWallHeights[i], nx, ny, nz + kWallHeights[i], nullptr);
        if (found < 0) return -2;
        if (found) bits |= 1 << i;
    }
    return bits;
}

// The surfaces of one column, from the top down. -1 when the game's probe is not the researched code.
int Column(float x, float y, float* heights) {
    int count = 0;
    float z = g_survey.box.ztop;
    while (count < kMostSurfaces) {
        float ground = 0;
        const long long before = Ticks();
        const int found = GroundUnder(x, y, z, &ground);
        g_survey.probeTicks += Ticks() - before;
        ++g_survey.probes;
        if (found < 0) return -1;
        // Nothing more, or no way down (a probe that answers at or above where it started).
        if (found == 0 || !std::isfinite(ground) || ground > z + 0.05f || (count && ground >= heights[count - 1] - 0.05f)) break;
        if (ground < g_survey.box.zbottom) break;  // under the box (the probe's own reach is longer)
        heights[count++] = ground;
        z = ground - kUnderSurface;
        if (z < g_survey.box.zbottom) break;
    }
    return count;
}

void Finish(const char* why, unsigned long now) {
    const double seconds = (double)(now - g_survey.startedAt) / 1000.0;
    SurveyPrint("# end (%s): %ld of %ld columns done, %ld with ground, %ld surfaces, %lld probes, %.4f ms a probe, %lld lines (%lld met something), "
                "%.4f ms a line, %.1f s\n",
                why, g_survey.next, g_survey.nx * g_survey.ny, g_survey.withGround, g_survey.surfaces, g_survey.probes, MsPerProbe(), g_survey.lines,
                g_survey.blocked, MsPerLine(), seconds);
    SurveyFlush();
    g_surveyFile.Close();
    Log("survey: ended (%s): %ld of %ld columns, %ld with ground, %ld surfaces, %lld probes at %.4f ms each, %lld lines at %.4f ms each, %.1f s; "
        "collision asked for %lld time(s)",
        why, g_survey.next, g_survey.nx * g_survey.ny, g_survey.withGround, g_survey.surfaces, g_survey.probes, MsPerProbe(), g_survey.lines, MsPerLine(),
        seconds, g_survey.collisionAsks);
    g_survey.on = false;
    g_rowNow.clear();
    g_rowBefore.clear();
}

}  // namespace

bool SurveyStart(const SurveyBox& box, int level, unsigned long now) {
    if (g_survey.on) SurveyStop("a new survey began", now);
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
    char name[96], stamp[96];
    if (!g_surveyFile.Open("survey", level, name, stamp, sizeof name)) {
        Log("survey: could not make the file %s; not started", name);
        return false;
    }
    g_survey.on = true;
    g_survey.box = box;
    g_survey.nx = nx;
    g_survey.ny = ny;
    g_survey.next = g_survey.withGround = g_survey.surfaces = 0;
    g_survey.probes = g_survey.probeTicks = g_survey.lines = g_survey.lineTicks = g_survey.blocked = g_survey.collisionAsks = 0;
    g_rowNow.assign((size_t)nx, ColumnSurfaces{});
    g_rowBefore.assign((size_t)nx, ColumnSurfaces{});
    g_survey.startedAt = g_survey.reportedAt = now;
    g_survey.askedAt = 0;
    g_survey.used = 0;
    SurveyPrint("# mp3kex-survey 2\n# logic build %s %s\n# local time %s\n# level %d\n# collision asked for along the row and %.0f m ahead every %.0f m\n", __DATE__, __TIME__, stamp, level, kCollisionAhead, kCollisionGrid);
    SurveyPrint("# box %.2f %.2f %.2f %.2f step %.2f top %.2f bottom %.2f columns %ld x %ld\n", box.x0, box.y0, box.x1, box.y1, box.step, box.ztop,
                box.zbottom, nx, ny);
    SurveyPrint("# x y surfaces from the top down (the game's ground probe; the next probe starts %.2f m under a surface)\n", kUnderSurface);
    SurveyPrint("# E x y, then for each surface of that column: headroom (m, up to %.1f), walls toward x - step, walls toward y - step\n", kHeadroomUpTo);
    SurveyPrint("#   (walls: bit 1, 2, 4 when the level line %.1f, %.1f, %.1f m over the floor meets something; -1 no surface within %.1f m "
                "there)\n",
                kWallHeights[0], kWallHeights[1], kWallHeights[2], kSameFloor);
    Log("survey: started into traces\\%s: %ld x %ld columns, %.2f m apart, from %.1f down to %.1f", name, nx, ny, box.step, box.ztop, box.zbottom);
    return true;
}

void SurveyStop(const char* why, unsigned long now) {
    if (g_survey.on) Finish(why, now);
}

// Asks the game for the collision along the row being surveyed and the row kCollisionAhead m on (see
// kCollisionGrid), at the box's middle height.
void AskForCollision(void* scriptThread, unsigned long now) {
    if (g_survey.askedAt && now - g_survey.askedAt < kCollisionEveryMs) return;
    g_survey.askedAt = now;
    const SurveyBox& b = g_survey.box;
    const float z = 0.5f * (b.ztop + b.zbottom);
    const float row = b.y0 + (float)(g_survey.next / g_survey.nx) * b.step;
    for (const float y : {row, std::fmin(row + kCollisionAhead, b.y1)})
        for (float x = b.x0; x <= b.x1 + kCollisionGrid * 0.5f; x += kCollisionGrid) {
            Call(scriptThread, kRequestCollisionAtCoord, std::fmin(x, b.x1), y, z);
            ++g_survey.collisionAsks;
        }
}

void SurveyStep(void* scriptThread, unsigned long now) {
    if (!g_survey.on || !scriptThread) return;
    // (A match that is over, or being left, is no place for probes: its level is being cleared.)
    if (!SquadMatchRunning(now)) {
        Finish("the match is over", now);
        return;
    }
    AskForCollision(scriptThread, now);
    if (now - g_survey.startedAt < kSurveyWarmupMs) return;
    const long long start = Ticks();
    const double budget = kSurveyMsPerFrame * TicksPerMs();
    const long total = g_survey.nx * g_survey.ny;
    while (g_survey.next < total && (double)(Ticks() - start) < budget) {
        const long column = g_survey.next++;
        const long ix = column % g_survey.nx, iy = column / g_survey.nx;
        if (ix == 0 && iy > 0) {  // a new row: the one just done is the one before
            g_rowBefore.swap(g_rowNow);
            for (ColumnSurfaces& c : g_rowNow) c.count = 0;
        }
        const float step = g_survey.box.step;
        const float x = g_survey.box.x0 + (float)ix * step;
        const float y = g_survey.box.y0 + (float)iy * step;
        ColumnSurfaces& here = g_rowNow[(size_t)ix];
        const int count = Column(x, y, here.heights);
        if (count < 0) {
            Finish("the game's ground probe is not the researched code", now);
            return;
        }
        here.count = count;
        if (!count) continue;
        ++g_survey.withGround;
        g_survey.surfaces += count;
        char line[200];
        int length = snprintf(line, sizeof line, "%.2f %.2f", x, y);
        for (int i = 0; i < count && length > 0 && length < (int)sizeof line - 12; ++i) length += snprintf(line + length, sizeof line - (size_t)length, " %.2f", here.heights[i]);
        SurveyPrint("%s\n", line);
        // Walls and headroom.
        char walls[400];
        int used = snprintf(walls, sizeof walls, "E %.2f %.2f", x, y);
        for (int i = 0; i < count; ++i) {
            const float z = here.heights[i];
            float top = z + kHeadroomUpTo;
            const int up = TimedLine(x, y, z + 0.05f, x, y, z + kHeadroomUpTo, &top);
            const int left = WallBits(x, y, z, x - step, y, ix > 0 ? &g_rowNow[(size_t)ix - 1] : nullptr);
            const int back = WallBits(x, y, z, x, y - step, iy > 0 ? &g_rowBefore[(size_t)ix] : nullptr);
            if (up < 0 || left == -2 || back == -2) {
                Finish("the game's line probe is not the researched code", now);
                return;
            }
            if (used > 0 && used < (int)sizeof walls - 24)
                used += snprintf(walls + used, sizeof walls - (size_t)used, " %.1f %d %d", up ? top - z : kHeadroomUpTo, left, back);
        }
        SurveyPrint("%s\n", walls);
    }
    if (g_survey.next >= total) {
        Finish("all columns done", now);
        return;
    }
    if (now - g_survey.reportedAt >= kSurveyReportEveryMs) {
        g_survey.reportedAt = now;
        Log("survey: %.0f%% (%ld of %ld columns), %ld with ground, %.4f ms a probe, %.4f ms a line", 100.0 * (double)g_survey.next / (double)total,
            g_survey.next, total, g_survey.withGround, MsPerProbe(), MsPerLine());
        SurveyFlush();
    }
}

void SurveyTimeProbes(float x, float y, float z, float radius, int count) {
    if (count < 1) count = 1;
    if (count > 2000) count = 2000;
    int hits = 0, unknown = 0;
    double longest = 0;
    long long ticks = 0;
    for (int i = 0; i < count; ++i) {
        // A sunflower: the points cover the disc evenly.
        const float r = radius * std::sqrt(((float)i + 0.5f) / (float)count), angle = (float)i * 2.3999632f;
        float ground = 0;
        const long long before = Ticks();
        const int found = GroundUnder(x + r * std::cos(angle), y + r * std::sin(angle), z, &ground);
        const long long took = Ticks() - before;
        ticks += took;
        if ((double)took > longest) longest = (double)took;
        if (found > 0) ++hits;
        else if (found < 0) ++unknown;
    }
    Log("peek: probes: %d around (%.1f, %.1f) within %.1f m from %.1f down: %d found ground%s; %.4f ms a probe, longest %.4f ms", count, x, y, radius, z, hits,
        unknown ? " (the game's probe is not the researched code)" : "", (double)ticks / TicksPerMs() / count, longest / TicksPerMs());
}

}  // namespace kex
