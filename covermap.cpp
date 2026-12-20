#include "covermap.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iterator>

#include "log.h"
#include "nav.h"
#include "worldprobe.h"

namespace kex {

namespace {
const int kMaxPoints = 16000;  // (walkmap.cpp's own most)
const int kWays = 8;
const float kWayStep = 360.0f / kWays;
// The looks, over the point's floor (walk map spots stand kNavBody over it): a wall at low cover's height within
// kCoverReach is cover that way; one that also stands at a standing head's height (within kHighMore past the low one)
// is high cover. An edge: a step of kEdgeAside to a side is clear, and from there the way ahead is clear for
// kEdgeAhead past the wall.
const float kLowUp = 0.7f, kHeadUp = 1.6f, kCoverReach = 1.2f, kHighMore = 0.35f, kEdgeAside = 0.75f, kEdgeAhead = 1.4f;
const float kTopIn = 0.15f, kTopApart = 0.6f, kRiseMost = 0.2f;  // Rising
// Solid: low cover must also stop level lines at kSolidUps over the floor, and at kLowUp kSolidAside to either side,
// within kSolidPast of the wall the first line met; kSolidLeast of them. (A chair lets most through: the drill's q05 on
// map 41 pictured a bot crouched behind a plastic chair, the one it hid from in plain sight; its wall sensor met the
// chair with 2 of 5 lines, real low walls and corners with 4 or 5. Railings read solid to every line: not caught.)
const float kSolidUps[] = {0.35f, 0.5f};
const float kSolidAside = 0.3f, kSolidPast = 0.3f;
const int kSolidLeast = 3;
const int kFileVersion = 4;  // (2: stairs are no low cover, r384c; 3: nor gappy things, Solid; 4: nor posts, Wide) (in level<N>.cover<version>)
const uint32_t kLooked = 0x80000000u;

uint32_t* g_cover = nullptr;  // per walk map point: 3 bits a way (CoverKind), kLooked once looked at
float* g_at = nullptr;        // ... and where the point was when it was looked at (x, y, z)
int g_next = 0, g_looked = 0, g_good = 0;
bool g_changed = false, g_noProbe = false, g_doneTold = false;
wchar_t g_file[300] = L"", g_ready[300] = L"";

bool Ready() {
    if (!g_cover) {
        g_cover = (uint32_t*)calloc(kMaxPoints, sizeof(uint32_t));
        g_at = (float*)calloc((size_t)kMaxPoints * 3, sizeof(float));
    }
    return g_cover && g_at;
}

void Ahead(float heading, float x0, float y0, float far, float* x, float* y) {
    const float r = heading * 0.01745329f;
    *x = x0 - std::sin(r) * far;
    *y = y0 + std::cos(r) * far;
}

// The distance to the first thing on a level line from (x, y, z) toward a heading, `far` when none; -1: no probe.
float Room(float x, float y, float z, float heading, float far, int* probes) {
    const float from[3] = {x, y, z};
    float to[3] = {0.0f, 0.0f, z};
    Ahead(heading, x, y, far, &to[0], &to[1]);
    LineHit hit;
    ++*probes;
    const int met = LineProbe(from, to, kProbeLevel, &hit);
    if (met < 0) return -1.0f;
    return met ? std::sqrt((hit.x - x) * (hit.x - x) + (hit.y - y) * (hit.y - y)) : far;
}

// Whether the side of high cover at `side` degrees off the way is an edge to lean out of.
bool EdgeOpen(const Spot& at, float way, float side, float wall, int* probes) {
    const float headZ = at.z - kNavBody + kHeadUp;
    if (Room(at.x, at.y, headZ, way + side, kEdgeAside, probes) < kEdgeAside) return false;
    float x, y;
    Ahead(way + side, at.x, at.y, kEdgeAside, &x, &y);
    return Room(x, y, headZ, way, wall + kEdgeAhead, probes) >= wall + kEdgeAhead;
}

// The ground's height under a point (from a standing head's height down to below the floor); `below` when none.
float Ground(float x, float y, float top, float below, int* probes) {
    const float from[3] = {x, y, top}, to[3] = {x, y, below};
    LineHit hit;
    ++*probes;
    return LineProbe(from, to, kProbeLevel, &hit) == 1 ? hit.z : below;
}

// Whether what stands `low` ahead at low cover's height is ground that goes on rising (stairs, a slope) rather than
// something to crouch behind: its top just past its face, and again kTopApart farther on, kRiseMost higher. (r384c: a
// bot took low cover facing up a flight of stairs.)
bool Rising(const Spot& at, float way, float low, int* probes) {
    const float floor = at.z - kNavBody, top = floor + kHeadUp, below = floor - 0.6f;
    float x, y;
    Ahead(way, at.x, at.y, low + kTopIn, &x, &y);
    const float nearTop = Ground(x, y, top, below, probes);
    Ahead(way, at.x, at.y, low + kTopIn + kTopApart, &x, &y);
    const float farTop = Ground(x, y, top, below, probes);
    return farTop > nearTop + kRiseMost;
}

// Whether what stands `low` ahead at low cover's height is a wall rather than a railing (see kSolidUps).
bool Solid(const Spot& at, float way, float low, int* probes) {
    const float floor = at.z - kNavBody;
    // (The lines' starts, over the floor: two straight on, one to either side; done once the count is settled.)
    struct Line { float side, up; };
    const Line lines[] = {{0.0f, kSolidUps[0]}, {0.0f, kSolidUps[1]}, {90.0f, kLowUp}, {-90.0f, kLowUp}};
    int met = 0, left = (int)std::size(lines);
    for (const Line& line : lines) {
        float x = at.x, y = at.y;
        if (line.side != 0.0f) Ahead(way + line.side, at.x, at.y, kSolidAside, &x, &y);
        const float room = Room(x, y, floor + line.up, way, low + kSolidPast, probes);
        if (room >= 0.0f && room < low + kSolidPast) ++met;
        --left;
        if (met >= kSolidLeast) return true;
        if (met + left < kSolidLeast) return false;
    }
    return false;
}

// Whether high cover that ends on both sides (a pillar, a post) is as wide as a body: level lines at chest height
// kSolidAside to either side stop at it too. (A wooden post, q16 level 41 drill 04: a corner pose beside it, 3 of the
// drill's 15 lines below 0.7 m stopped; walls and wide pillars 12-15.)
bool Wide(const Spot& at, float way, float low, int* probes) {
    for (const float side : {90.0f, -90.0f}) {
        float x, y;
        Ahead(way + side, at.x, at.y, kSolidAside, &x, &y);
        const float room = Room(x, y, at.z - kNavBody + kLowUp, way, low + kSolidPast, probes);
        if (room < 0.0f || room >= low + kSolidPast) return false;
    }
    return true;
}

// The cover at `at` toward `way`: None when no wall stands within kCoverReach at low cover's height; *failed is set
// when the probe cannot run.
CoverKind Classify(const Spot& at, float way, int* probes, bool* failed) {
    const float low = Room(at.x, at.y, at.z - kNavBody + kLowUp, way, kCoverReach, probes);
    if (low < 0.0f) {
        *failed = true;
        return CoverKind::None;
    }
    if (low >= kCoverReach) return CoverKind::None;
    if (Room(at.x, at.y, at.z - kNavBody + kHeadUp, way, low + kHighMore, probes) >= low + kHighMore)
        return Rising(at, way, low, probes) || !Solid(at, way, low, probes) ? CoverKind::None : CoverKind::Low;
    const bool left = EdgeOpen(at, way, 90.0f, low, probes), right = EdgeOpen(at, way, -90.0f, low, probes);
    if (left && right && !Wide(at, way, low, probes)) return CoverKind::None;
    return left && right ? CoverKind::HighBoth : left ? CoverKind::HighLeft : right ? CoverKind::HighRight : CoverKind::HighDead;
}

// Looks at one point; false when the probe cannot run.
bool Look(int point, int* probes) {
    const Spot at = WalkMapSpot(point);
    uint32_t mask = kLooked;
    bool good = false, failed = false;
    for (int k = 0; k < kWays; ++k) {
        const CoverKind kind = Classify(at, (float)k * kWayStep, probes, &failed);
        if (failed) return false;
        mask |= (uint32_t)kind << (3 * k);
        good = good || CoverMapFiresFrom(kind);
    }
    g_cover[point] = mask;
    g_at[3 * point] = at.x, g_at[3 * point + 1] = at.y, g_at[3 * point + 2] = at.z;
    ++g_looked;
    if (good) ++g_good;
    g_changed = true;
    return true;
}

bool Read(const wchar_t* path, int level) {
    FILE* file = _wfopen(path, L"rb");
    if (!file) return false;
    int version = 0, fileLevel = 0, count = 0;
    if (fscanf(file, "KEXCOVER %d %d %d", &version, &fileLevel, &count) != 3 || version != kFileVersion || fileLevel != level) {
        fclose(file);
        return false;
    }
    const int points = WalkMapPoints();
    for (int i = 0; i < count; ++i) {
        int point = 0;
        float x = 0, y = 0, z = 0;
        unsigned mask = 0;
        if (fscanf(file, "%d %f %f %f %x", &point, &x, &y, &z, &mask) != 5) break;
        if (point < 0 || point >= points || !(mask & kLooked)) continue;
        // (Only while the walk map's point is still where it was: a point list from another walk map does not count.)
        const Spot at = WalkMapSpot(point);
        if (std::fabs(at.x - x) > 0.05f || std::fabs(at.y - y) > 0.05f || std::fabs(at.z - z) > 0.05f) continue;
        g_cover[point] = mask;
        g_at[3 * point] = x, g_at[3 * point + 1] = y, g_at[3 * point + 2] = z;
        ++g_looked;
        for (int k = 0; k < kWays; ++k) {
            if (CoverMapFiresFrom((CoverKind)((mask >> (3 * k)) & 7u))) {
                ++g_good;
                break;
            }
        }
    }
    fclose(file);
    return true;
}
}  // namespace

void CoverMapOpen(const wchar_t* folder, int level) {
    if (!Ready()) return;
    CoverMapSave();
    for (int i = 0; i < kMaxPoints; ++i) g_cover[i] = 0;
    g_next = g_looked = g_good = 0;
    g_changed = g_doneTold = false;
    swprintf(g_file, sizeof g_file / sizeof g_file[0], L"%lslevel%d.cover%d", folder, level, kFileVersion);
    swprintf(g_ready, sizeof g_ready / sizeof g_ready[0], L"%lsready\\level%d.cover%d", folder, level, kFileVersion);
    const bool own = Read(g_file, level);
    if (!own) Read(g_ready, level);
    Log("squad: cover map of level %d: %d of %d walk map point(s) looked at already (%s), %d with cover a player fires from", level, g_looked,
        WalkMapPoints(), own ? "its file" : "the mod's file or none", g_good);
}

bool CoverMapStep(int probes) {
    if (!Ready() || g_noProbe) return false;
    const int points = WalkMapPoints();
    int used = 0;
    for (int seen = 0; seen < points && used < probes; ++seen) {
        if (g_next >= points) g_next = 0;
        const int point = g_next++;
        if (g_cover[point] & kLooked) continue;
        if (!Look(point, &used)) {
            g_noProbe = true;
            Log("squad: cover map: the game's level probe cannot be used; no cover map");
            return false;
        }
    }
    if (!used && !g_doneTold && points > 0) {
        g_doneTold = true;
        Log("squad: cover map: every one of the %d walk map point(s) is looked at now; %d with cover a player fires from", points, g_good);
    }
    return true;
}

void CoverMapSave() {
    if (!g_cover || !g_changed || !g_file[0]) return;
    wchar_t temp[320];
    swprintf(temp, sizeof temp / sizeof temp[0], L"%ls.new", g_file);
    FILE* file = _wfopen(temp, L"wb");
    if (!file) return;
    int level = 0;
    const wchar_t* name = wcsrchr(g_file, L'\\');
    if (name) swscanf(name, L"\\level%d", &level);
    fprintf(file, "KEXCOVER %d %d %d\n", kFileVersion, level, g_looked);
    for (int i = 0; i < kMaxPoints; ++i) {
        if (g_cover[i] & kLooked) fprintf(file, "%d %.2f %.2f %.2f %x\n", i, g_at[3 * i], g_at[3 * i + 1], g_at[3 * i + 2], g_cover[i]);
    }
    const bool written = !ferror(file);
    fclose(file);
    if (!written) return;
    _wremove(g_file);
    if (_wrename(temp, g_file) == 0) g_changed = false;
}

CoverKind CoverMapAt(int point, float heading) {
    if (!g_cover || point < 0 || point >= kMaxPoints || !(g_cover[point] & kLooked)) return CoverKind::None;
    float h = std::fmod(heading, 360.0f);
    if (h < 0.0f) h += 360.0f;
    const int k = (int)std::lround(h / kWayStep) % kWays;
    return (CoverKind)((g_cover[point] >> (3 * k)) & 7u);
}

int CoverMapLooked() { return g_looked; }
int CoverMapGood() { return g_good; }

CoverKind CoverProbe(const Spot& at, float heading) {
    int probes = 0;
    bool failed = false;
    const CoverKind kind = Classify(at, heading, &probes, &failed);
    return failed ? CoverKind::None : kind;
}

}  // namespace kex
