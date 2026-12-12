#include "walkmap.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

namespace kex {

namespace {
const int kMaxPoints = 16000, kMaxLinks = 8, kMaxBlocked = 8, kWalkers = 16;
const float kStep = 2.0f;         // a new point when the walker is this far from its last one
// ... unless a known point is this near (flat), then that one is used. (It was 1 m once: a door is about that wide,
// and a trail that took a point beside the door frame for its own led bots into the frame.)
const float kSame = 0.6f;
// A link says "a body can walk the straight line between these two points". So the way a walker really went between
// two points of its trail may not leave that line by more than this: where it does (round a door frame, onto a
// stair), a point is set at the bend.
const float kBend = 0.4f;
const int kTrailKept = 24;        // places remembered since the walker's last point, to see such a bend
// (On its level only: a walker on the ground beside a raised part 0.7 m high took the point up there for its own,
// and its next step along the ground was learned as a link up the wall.)
const float kSameHeight = 0.45f;
const float kLinkAtMost = 4.5f;   // a longer step than this was not one walk
const float kLinkHeight = 1.6f;
const unsigned long kGapMs = 1200;  // a trail not fed for this long is broken
const float kJoinWithin = 3.0f;   // a route starts and ends at a point this near
const float kJoinHeight = 1.6f;
const float kGoalJoinWithin = 12.0f, kGoalJoinHeight = 3.0f;  // ... and failing that, ends at the nearest point this near
const float kSightWithin = 3.2f;  // points this near, on the same level and in plain sight, are linked by sight
const float kSightHeight = 0.35f;
const float kSeenCosts = 2.5f;     // a link only seen counts this many times its length when a route is chosen
const float kSameWay = 0.64f;      // two links leave a point the same way when within about 50 degrees (cosine)
const float kCheckCosts = 0.4f;    // ... and this many times while the map is being checked: such links are walked first
const int kNone = -1;
// 2: with what could not be walked, 3: seen links told apart, 4: (that list started again), 5: (level walked links
// that were taken out one way are put back once)
const int kFileVersion = 5;
const float kLedge = 0.6f;  // a link that rises less than this is level: nothing a body could not get back up
// When no way is known, a route may also step between two near points that nobody has linked yet: a guess. A bot
// that walks it makes it a real link, a bot that cannot gets it remembered as not walkable.
const float kGuessWithin = 2.6f;
const float kGuessCosts = 6.0f;
const float kNearerBy = 2.0f;  // a way that only leads nearer the goal is worth taking when it leads this much nearer
const int kCells = 4096;       // (a power of two)

struct Point {
    Spot at;
    uint16_t links[kMaxLinks];
    uint8_t count = 0;
    uint8_t seen = 0;  // bit k: link k was only seen (by sight), nobody has walked it yet
    // Points that a bot could not walk to from here although a link said so: not linked again by sight.
    uint16_t blocked[kMaxBlocked];
    uint8_t blockedCount = 0;
};

struct Walker {
    int point = kNone;
    Spot last;
    unsigned long lastAt = 0;
    Spot trail[kTrailKept];  // where it has been since it left `point`, oldest first
    int trailCount = 0;
};

Point* g_points = nullptr;  // kMaxPoints of them
int g_count = 0;
bool g_changed = false;
bool g_checking = false;  // routes prefer links that were only seen
Walker g_walkers[kWalkers];
wchar_t g_file[300] = L"";
// The same map as shipped with the mod ("ready" folder beside the walk files), read when there is no file of the
// player's own yet; learning always writes the player's own file.
wchar_t g_ready[320] = L"";
bool g_fromReady = false;

// Route search (A*): scratch arrays, one entry per point.
float* g_cost = nullptr;
int* g_from = nullptr;
uint8_t* g_state = nullptr;  // 0 new, 1 open, 2 done
int* g_heap = nullptr;
float* g_rank = nullptr;
// Points by place, for the guesses: the first point of each cell and the next one in the same cell.
int g_cellFirst[kCells];
int* g_cellNext = nullptr;

bool Ready() {
    if (g_points) return true;
    g_points = (Point*)calloc(kMaxPoints, sizeof(Point));
    g_cost = (float*)calloc(kMaxPoints, sizeof(float));
    g_rank = (float*)calloc(kMaxPoints, sizeof(float));
    g_from = (int*)calloc(kMaxPoints, sizeof(int));
    g_heap = (int*)calloc(kMaxPoints, sizeof(int));
    g_cellNext = (int*)calloc(kMaxPoints, sizeof(int));
    g_state = (uint8_t*)calloc(kMaxPoints, 1);
    return g_points && g_cost && g_rank && g_from && g_heap && g_cellNext && g_state;
}

int Nearest(const Spot& at, float within, float height) {
    int best = kNone;
    float bestAt = within;
    for (int i = 0; i < g_count; ++i) {
        const Spot& p = g_points[i].at;
        if (std::fabs(p.z - at.z) > height) continue;
        const float d = BetweenFlat(p, at);
        if (d <= bestAt) best = i, bestAt = d;
    }
    return best;
}

bool Linked(int a, int b) {
    for (int i = 0; i < g_points[a].count; ++i) {
        if (g_points[a].links[i] == b) return true;
    }
    return false;
}

void LinkOneWay(int a, int b, bool walked) {
    Point& p = g_points[a];
    for (int i = 0; i < p.count; ++i) {
        if (p.links[i] != b) continue;
        if (walked && (p.seen & (1u << i))) {
            p.seen = (uint8_t)(p.seen & ~(1u << i));
            g_changed = true;
        }
        return;
    }
    if (p.count >= kMaxLinks) return;
    if (walked) p.seen = (uint8_t)(p.seen & ~(1u << p.count));
    else p.seen = (uint8_t)(p.seen | (1u << p.count));
    p.links[p.count++] = (uint16_t)b;
    g_changed = true;
}

// Takes link number i out of the point; the last link takes its place.
void UnlinkAt(Point& p, int i) {
    --p.count;
    p.links[i] = p.links[p.count];
    const bool lastSeen = p.seen & (1u << p.count);
    p.seen = (uint8_t)((p.seen & ~(1u << i) & ~(1u << p.count)) | (lastSeen && i != p.count ? 1u << i : 0u));
    g_changed = true;
}

void UnlinkOneWay(int a, int b) {
    Point& p = g_points[a];
    for (int i = 0; i < p.count; ++i) {
        if (p.links[i] != b) continue;
        UnlinkAt(p, i);
        break;
    }
    // Remembered, the oldest forgotten when full.
    for (int i = 0; i < p.blockedCount; ++i) {
        if (p.blocked[i] == b) return;
    }
    if (p.blockedCount == kMaxBlocked) {
        memmove(p.blocked, p.blocked + 1, sizeof p.blocked[0] * (kMaxBlocked - 1));
        --p.blockedCount;
    }
    p.blocked[p.blockedCount++] = (uint16_t)b;
    g_changed = true;
}

// Links shut for now. A level link that somebody has walked and that a bot now cannot walk is most often shut for
// this round only (Gang Wars closes parts of a map to a team with barriers nobody sees; a body may stand in a door):
// it is left out of routes for a while and stays in the map.
struct Shut {
    uint16_t a, b;
    unsigned long until;
};
const int kMaxShut = 128;
Shut g_shut[kMaxShut];
int g_shutCount = 0, g_shutNext = 0;
int g_putBack = 0;  // links put back when the present file was read (see WalkMapOpen)
// The point the last WalkMapReach started from, while its ways still stand (kNone after any other search).
int g_reachedFrom = kNone;
unsigned long g_now = 0;

bool ShutNow(int a, int b) {
    for (int i = 0; i < g_shutCount; ++i) {
        if (g_shut[i].a == a && g_shut[i].b == b && g_now < g_shut[i].until) return true;
    }
    return false;
}

void ShutOneWay(int a, int b, unsigned long until) {
    for (int i = 0; i < g_shutCount; ++i) {
        if (g_shut[i].a == a && g_shut[i].b == b) {
            g_shut[i].until = until;
            return;
        }
    }
    Shut& shut = g_shut[g_shutCount < kMaxShut ? g_shutCount++ : g_shutNext++ % kMaxShut];
    shut.a = (uint16_t)a;
    shut.b = (uint16_t)b;
    shut.until = until;
}

bool Blocked(int a, int b) {
    for (int i = 0; i < g_points[a].blockedCount; ++i) {
        if (g_points[a].blocked[i] == b) return true;
    }
    return false;
}

void Unblock(int a, int b) {
    Point& p = g_points[a];
    for (int i = 0; i < p.blockedCount; ++i) {
        if (p.blocked[i] != b) continue;
        memmove(p.blocked + i, p.blocked + i + 1, sizeof p.blocked[0] * (size_t)(p.blockedCount - i - 1));
        --p.blockedCount;
        return;
    }
}

// `walked`: somebody really walked it from a to b, which takes back an earlier "could not walk" that way. The way
// back counts as walked too, unless a bot found out that it cannot be walked: a drop from a ledge leads down only,
// and every later drop would otherwise bring the way up back.
void LinkBothWays(int a, int b, bool walked) {
    if (!walked) {
        if (Blocked(a, b) || Blocked(b, a)) return;
        LinkOneWay(a, b, false);
        LinkOneWay(b, a, false);
        return;
    }
    Unblock(a, b);
    LinkOneWay(a, b, true);
    if (!Blocked(b, a)) LinkOneWay(b, a, true);
}

void HeapPush(int& size, int point) {
    int i = size++;
    while (i > 0) {
        const int up = (i - 1) / 2;
        if (g_rank[g_heap[up]] <= g_rank[point]) break;
        g_heap[i] = g_heap[up];
        i = up;
    }
    g_heap[i] = point;
}

int HeapPop(int& size) {
    const int top = g_heap[0], last = g_heap[--size];
    int i = 0;
    for (;;) {
        int down = 2 * i + 1;
        if (down >= size) break;
        if (down + 1 < size && g_rank[g_heap[down + 1]] < g_rank[g_heap[down]]) ++down;
        if (g_rank[last] <= g_rank[g_heap[down]]) break;
        g_heap[i] = g_heap[down];
        i = down;
    }
    g_heap[i] = last;
    return top;
}
}  // namespace

float Between(const Spot& a, const Spot& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float BetweenFlat(const Spot& a, const Spot& b) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

namespace {
// The note's file: the map's name with ".nonav" behind it.
bool NoNavFile(const wchar_t* base, const wchar_t* mode) {
    if (!base[0]) return false;
    wchar_t note[340];
    swprintf(note, sizeof note / sizeof note[0], L"%ls.nonav", base);
    FILE* file = _wfopen(note, mode);
    if (file) fclose(file);
    return file != nullptr;
}
}  // namespace

bool WalkMapNoNavMesh() { return NoNavFile(g_file, L"rb") || NoNavFile(g_ready, L"rb"); }
void WalkMapNoteNoNavMesh() { NoNavFile(g_file, L"wb"); }
bool WalkMapFromReady() { return g_fromReady; }

void WalkMapOpen(const wchar_t* folder, int level) {
    if (!Ready()) return;
    WalkMapSave();
    g_count = 0;
    g_changed = false;
    for (Walker& walker : g_walkers) walker = Walker{};
    g_shutCount = g_shutNext = 0;
    g_putBack = 0;
    g_reachedFrom = kNone;
    swprintf(g_file, sizeof g_file / sizeof g_file[0], L"%lslevel%d.txt", folder, level);
    swprintf(g_ready, sizeof g_ready / sizeof g_ready[0], L"%lsready\\level%d.txt", folder, level);
    FILE* file = _wfopen(g_file, L"rb");
    g_fromReady = !file;
    if (!file) file = _wfopen(g_ready, L"rb");
    if (!file) {
        g_fromReady = false;
        return;
    }
    int version = 0, fileLevel = 0, count = 0;
    if (fscanf(file, "KEXWALK %d %d %d", &version, &fileLevel, &count) == 3 && version >= 1 && version <= kFileVersion && count <= kMaxPoints) {
        for (int i = 0; i < count; ++i) {
            Point& p = g_points[i];
            int links = 0;
            if (fscanf(file, "%f %f %f %d", &p.at.x, &p.at.y, &p.at.z, &links) != 4 || links < 0 || links > kMaxLinks) break;
            p.count = p.seen = 0;
            bool whole = true;
            for (int k = 0; k < links; ++k) {
                int to = 0;
                if (fscanf(file, "%d", &to) != 1) {
                    whole = false;
                    break;
                }
                // A link only seen is written as minus (number + 1). Files from before that was told apart: all seen.
                const bool seen = to < 0 || version < 3;
                if (to < 0) to = -to - 1;
                if (to >= count || to == i) continue;
                if (seen) p.seen = (uint8_t)(p.seen | (1u << p.count));
                p.links[p.count++] = (uint16_t)to;
            }
            p.blockedCount = 0;
            int blocked = 0;
            if (whole && version >= 2) whole = fscanf(file, "%d", &blocked) == 1 && blocked >= 0 && blocked <= kMaxBlocked;
            for (int k = 0; k < blocked && whole; ++k) {
                int to = 0;
                whole = fscanf(file, "%d", &to) == 1;
                if (whole && to >= 0 && to < count && to != i) p.blocked[p.blockedCount++] = (uint16_t)to;
            }
            // Older builds took links out for the wrong reasons too (a round start holds every bot where it is, a
            // step down cannot be walked up again), and that cut whole parts of a map off: forgotten once.
            if (version < 4 && p.blockedCount) p.blockedCount = 0, g_changed = true;
            if (!whole) break;
            g_count = i + 1;
        }
        // A file cut short: links to points that were not read are dropped.
        for (int i = 0; i < g_count; ++i) {
            Point& p = g_points[i];
            for (int k = 0; k < p.count;) {
                if (p.links[k] >= g_count) UnlinkAt(p, k);
                else ++k;
            }
            for (int k = 0; k < p.blockedCount;) {
                if (p.blocked[k] >= g_count) p.blocked[k] = p.blocked[--p.blockedCount];
                else ++k;
            }
        }
        // Until version 4 a bot that stood for any reason (a round's barrier, another body, its own getting up)
        // took the walked link it stood on out one way for good. Where the way back is still there, was walked and
        // is level, the link is put back once.
        int putBack = 0;
        for (int i = 0; i < g_count && version == 4; ++i) {
            Point& p = g_points[i];
            for (int k = 0; k < p.blockedCount;) {
                const int to = p.blocked[k];
                const Point& q = g_points[to];
                bool back = false;
                for (int j = 0; j < q.count; ++j) back = back || (q.links[j] == i && !(q.seen & (1u << j)));
                if (!back || std::fabs(q.at.z - p.at.z) >= kLedge || Linked(i, to) || p.count >= kMaxLinks) {
                    ++k;
                    continue;
                }
                p.blocked[k] = p.blocked[--p.blockedCount];
                LinkOneWay(i, to, true);
                ++putBack;
            }
        }
        if (putBack) g_changed = true;
        g_putBack = putBack;
    }
    fclose(file);
}

void WalkMapSave() {
    if (!g_points || !g_changed || !g_file[0]) return;
    wchar_t temp[320];
    swprintf(temp, sizeof temp / sizeof temp[0], L"%ls.new", g_file);
    FILE* file = _wfopen(temp, L"wb");
    if (!file) return;
    int level = 0;
    const wchar_t* name = wcsrchr(g_file, L'\\');
    if (name) swscanf(name, L"\\level%d", &level);
    fprintf(file, "KEXWALK %d %d %d\n", kFileVersion, level, g_count);
    for (int i = 0; i < g_count; ++i) {
        const Point& p = g_points[i];
        fprintf(file, "%.2f %.2f %.2f %d", p.at.x, p.at.y, p.at.z, (int)p.count);
        for (int k = 0; k < p.count; ++k) fprintf(file, " %d", (p.seen & (1u << k)) ? -(int)p.links[k] - 1 : (int)p.links[k]);
        fprintf(file, " %d", (int)p.blockedCount);
        for (int k = 0; k < p.blockedCount; ++k) fprintf(file, " %d", (int)p.blocked[k]);
        fputc('\n', file);
    }
    const bool written = !ferror(file);
    fclose(file);
    if (!written) return;
    _wremove(g_file);
    if (_wrename(temp, g_file) == 0) g_changed = false;
}

namespace {
// How far the place lies from the straight line between two others (flat).
float OffSegment(const Spot& place, const Spot& a, const Spot& b) {
    const float bx = b.x - a.x, by = b.y - a.y, px = place.x - a.x, py = place.y - a.y;
    const float length2 = bx * bx + by * by;
    float t = length2 > 0.0001f ? (px * bx + py * by) / length2 : 0.0f;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float dx = px - t * bx, dy = py - t * by;
    return std::sqrt(dx * dx + dy * dy);
}

// The known point at this place, or a new one there; kNone when the map is full.
int PointAt(const Spot& here) {
    int at = Nearest(here, kSame, kSameHeight);
    if (at != kNone || g_count >= kMaxPoints) return at;
    at = g_count++;
    g_points[at].at = here;
    g_points[at].count = g_points[at].blockedCount = g_points[at].seen = 0;
    g_changed = true;
    return at;
}

// The walker has walked from its last point to this one.
void StepTo(Walker& w, int at) {
    if (w.point != kNone && at != w.point) {
        const Spot& from = g_points[w.point].at;
        const Spot& to = g_points[at].at;
        if (Between(from, to) <= kLinkAtMost && std::fabs(from.z - to.z) <= kLinkHeight) LinkBothWays(w.point, at, true);
    }
    w.point = at;
    w.trailCount = 0;
}
}  // namespace

void WalkMapWalked(int walker, const Spot& here, unsigned long now) {
    if (!g_points || walker < 0 || walker >= kWalkers) return;
    g_now = now;
    Walker& w = g_walkers[walker];
    if (w.lastAt && (now - w.lastAt > kGapMs || Between(here, w.last) > kLinkAtMost)) w.point = kNone, w.trailCount = 0;
    w.last = here;
    w.lastAt = now ? now : 1;
    int at = Nearest(here, kSame, kSameHeight);
    if (w.point == kNone) {  // a trail begins
        if (at == kNone) at = PointAt(here);
        if (at != kNone) StepTo(w, at);
        return;
    }
    if (at == w.point) return;
    // The way since the last point has left the straight line from that point to here: a point where the walker was
    // a moment ago, when it was still on a straight line from the last one.
    const Spot end = at != kNone ? g_points[at].at : here;
    bool bends = false;
    for (int i = 0; i < w.trailCount && !bends; ++i) bends = OffSegment(w.trail[i], g_points[w.point].at, end) > kBend;
    if (bends) {
        const int corner = PointAt(w.trail[w.trailCount - 1]);
        if (corner == kNone) {  // (the map is full: the trail ends here, and no link is made across what was not kept)
            w.point = kNone, w.trailCount = 0;
            return;
        }
        StepTo(w, corner);
        if (at == corner) return;
    }
    if (at == kNone) {
        if (Between(here, g_points[w.point].at) < kStep) {
            // (A slow walker fills the list before it has gone a step's length: every other place is forgotten.)
            if (w.trailCount == kTrailKept) {
                for (int i = 0; i < kTrailKept / 2; ++i) w.trail[i] = w.trail[2 * i + 1];
                w.trailCount = kTrailKept / 2;
            }
            w.trail[w.trailCount++] = here;
            return;
        }
        at = PointAt(here);
        if (at == kNone) {
            w.point = kNone, w.trailCount = 0;
            return;
        }
    }
    StepTo(w, at);
}

void WalkMapLost(int walker) {
    if (walker >= 0 && walker < kWalkers) g_walkers[walker] = Walker{};
}

namespace {
// The point a route for this walker starts or ends at: the last point of its own trail when that is near (it was
// really there, a merely near point may lie behind a wall), else the nearest point.
int JoinPoint(int walker, const Spot& at) {
    if (walker >= 0 && walker < kWalkers) {
        const int own = g_walkers[walker].point;
        // (Not the point on the ledge that the walker has just fallen from.)
        if (own != kNone && own < g_count && Between(g_points[own].at, at) <= kJoinWithin && std::fabs(g_points[own].at.z - at.z) <= kJoinHeight) return own;
    }
    return Nearest(at, kJoinWithin, kJoinHeight);
}

// The point a route for this walker starts at: one on the level it stands on when there is one (from a point on a
// raised part beside it, or on the stairs over it, the first step of the route cannot be walked).
int StartPoint(int walker, const Spot& at) {
    if (walker >= 0 && walker < kWalkers) {
        const int own = g_walkers[walker].point;
        if (own != kNone && own < g_count && Between(g_points[own].at, at) <= kJoinWithin && std::fabs(g_points[own].at.z - at.z) <= kSameHeight) return own;
    }
    const int level = Nearest(at, kJoinWithin, kSameHeight);
    return level != kNone ? level : JoinPoint(walker, at);
}
}  // namespace

namespace {
int Cell(const Spot& at, int dx, int dy) {
    const int x = (int)std::floor(at.x / kGuessWithin) + dx, y = (int)std::floor(at.y / kGuessWithin) + dy;
    return (int)(((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u) & (uint32_t)(kCells - 1));
}

void SortIntoCells() {
    for (int& first : g_cellFirst) first = kNone;
    for (int i = 0; i < g_count; ++i) {
        const int cell = Cell(g_points[i].at, 0, 0);
        g_cellNext[i] = g_cellFirst[cell];
        g_cellFirst[cell] = i;
    }
}

// A step up that no body walks: it rises a ledge's height or more and more than kSteepUp times what it covers on the
// flat (about 40 degrees; stairs are less steep). Such links come from drops off a ledge, walked down only.
const float kSteepUp = 0.85f;
bool TooSteepUp(const Spot& from, const Spot& to) {
    const float rise = to.z - from.z;
    return rise >= kLedge && rise > kSteepUp * BetweenFlat(from, to);
}

// One step of the search: `next` can be reached from `at` at this cost.
void Reach(int& size, int at, int next, float cost, int goal) {
    if (g_state[next] == 2 || (g_state[next] == 1 && cost >= g_cost[next])) return;
    g_cost[next] = cost;
    g_rank[next] = cost + Between(g_points[next].at, g_points[goal].at) * (g_checking ? kCheckCosts : 1.0f);
    g_from[next] = at;
    g_state[next] = 1;
    if (size < kMaxPoints) HeapPush(size, next);
}

// The cheapest way from `start` to `goal` along the links (A*), left in g_from. With `guess`, steps between near
// points without a link count too. False: there is none; g_state then says which points can be reached at all.
bool Search(int start, int goal, bool guess) {
    g_reachedFrom = kNone;
    memset(g_state, 0, (size_t)g_count);
    if (guess) SortIntoCells();
    int size = 0;
    g_cost[start] = 0;
    g_rank[start] = Between(g_points[start].at, g_points[goal].at);
    g_from[start] = kNone;
    g_state[start] = 1;
    HeapPush(size, start);
    while (size > 0) {
        const int at = HeapPop(size);
        if (g_state[at] == 2) continue;
        g_state[at] = 2;
        if (at == goal) return true;
        const Point& p = g_points[at];
        const float seenCosts = g_checking ? kCheckCosts : kSeenCosts;
        for (int k = 0; k < p.count; ++k) {
            const int next = p.links[k];
            if ((g_shutCount && ShutNow(at, next)) || TooSteepUp(p.at, g_points[next].at)) continue;
            Reach(size, at, next, g_cost[at] + Between(p.at, g_points[next].at) * ((p.seen & (1u << k)) ? seenCosts : 1.0f), goal);
        }
        if (!guess) continue;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int next = g_cellFirst[Cell(p.at, dx, dy)]; next != kNone; next = g_cellNext[next]) {
                    const Spot& q = g_points[next].at;
                    if (next == at || g_state[next] == 2 || std::fabs(q.z - p.at.z) > kLinkHeight || BetweenFlat(p.at, q) > kGuessWithin) continue;
                    if (Linked(at, next) || Blocked(at, next) || TooSteepUp(p.at, q)) continue;
                    Reach(size, at, next, g_cost[at] + Between(p.at, q) * kGuessCosts, goal);
                }
            }
        }
    }
    return false;
}
}  // namespace

int WalkMapRoute(int walker, const Spot& from, int toWalker, const Spot& to, int* out, int max, bool guess) {
    if (!g_points || max <= 0) return 0;
    const int start = StartPoint(walker, from);
    int goal = JoinPoint(toWalker, to);
    // (A goal nobody has stood near yet, a drop-off say: the way leads to the nearest known point, the rest is a
    // straight walk.)
    if (goal == kNone) goal = Nearest(to, kGoalJoinWithin, kGoalJoinHeight);
    if (start == kNone || goal == kNone) return 0;
    if (!Search(start, goal, false) && !(guess && Search(start, goal, true))) {
        // No way at all: as near as the bot can get, when that is nearer than it stands. From there it goes straight
        // on, and what it walks is learned.
        const Spot& end = g_points[goal].at;
        int nearest = start;
        for (int i = 0; i < g_count; ++i) {
            if (g_state[i] == 2 && Between(g_points[i].at, end) < Between(g_points[nearest].at, end)) nearest = i;
        }
        if (Between(g_points[nearest].at, end) > Between(g_points[start].at, end) - kNearerBy) return 0;
        goal = nearest;
    }
    int length = 0;
    for (int at = goal; at != kNone; at = g_from[at]) ++length;
    int index = length;
    for (int at = goal; at != kNone; at = g_from[at]) {
        if (--index < max) out[index] = at;
    }
    return length < max ? length : max;
}

int WalkMapReach(int walker, const Spot& here, float within, int* out, int max) {
    if (!g_points || max <= 0) return 0;
    const int start = StartPoint(walker, here);
    if (start == kNone) return 0;
    memset(g_state, 0, (size_t)g_count);
    int size = 0, found = 0;
    g_cost[start] = g_rank[start] = 0;
    g_from[start] = kNone;
    g_state[start] = 1;
    HeapPush(size, start);
    while (size > 0 && found < max) {
        const int at = HeapPop(size);
        if (g_state[at] == 2) continue;
        g_state[at] = 2;
        if (at != start) out[found++] = at;
        const Point& p = g_points[at];
        for (int k = 0; k < p.count; ++k) {
            const int next = p.links[k];
            if ((p.seen & (1u << k)) || g_state[next] == 2 || (g_shutCount && ShutNow(at, next)) || TooSteepUp(p.at, g_points[next].at)) continue;
            const float cost = g_cost[at] + Between(p.at, g_points[next].at);
            if (cost > within || (g_state[next] == 1 && cost >= g_cost[next])) continue;
            g_cost[next] = g_rank[next] = cost;
            g_from[next] = at;
            g_state[next] = 1;
            if (size < kMaxPoints) HeapPush(size, next);
        }
    }
    g_reachedFrom = start;
    return found;
}

int WalkMapWayTo(int point, int* out, int max) {
    if (!g_points || g_reachedFrom == kNone || point < 0 || point >= g_count || g_state[point] != 2) return 0;
    int length = 0;
    for (int at = point; at != kNone && length <= max; at = g_from[at]) ++length;
    if (length > max) return 0;
    int index = length;
    for (int at = point; at != kNone && index > 0; at = g_from[at]) out[--index] = at;
    return index == 0 && out[0] == g_reachedFrom ? length : 0;
}

int WalkMapSightCandidates(int walker, const Spot& here, int* out, int max) {
    if (!g_points || walker < 0 || walker >= kWalkers || max <= 0) return 0;
    const int own = g_walkers[walker].point;
    if (own == kNone || own >= g_count || BetweenFlat(g_points[own].at, here) > kSame) return 0;
    const Point& p = g_points[own];
    if (p.count >= kMaxLinks) return 0;
    int found = 0;
    float distance[8];
    if (max > 8) max = 8;
    for (int i = 0; i < g_count; ++i) {
        if (i == own) continue;
        const Point& q = g_points[i];
        if (std::fabs(q.at.z - p.at.z) > kSightHeight || q.count >= kMaxLinks) continue;
        const float d = Between(p.at, q.at);
        if (d > kSightWithin || Linked(own, i) || Blocked(own, i) || Blocked(i, own)) continue;
        // the nearest ones first
        if (found == max && distance[max - 1] <= d) continue;
        int at = found < max ? found++ : max - 1;
        while (at > 0 && distance[at - 1] > d) {
            distance[at] = distance[at - 1];
            out[at] = out[at - 1];
            --at;
        }
        distance[at] = d;
        out[at] = i;
    }
    return found;
}

void WalkMapSightLink(int walker, int point) {
    if (!g_points || walker < 0 || walker >= kWalkers || point < 0 || point >= g_count) return;
    const int own = g_walkers[walker].point;
    if (own != kNone && own < g_count && own != point) LinkBothWays(own, point, false);
}

bool WalkMapLinked(int a, int b) { return g_points && a >= 0 && b >= 0 && a < g_count && b < g_count && Linked(a, b); }

bool WalkMapLinkSeen(int a, int b) {
    if (!g_points || a < 0 || b < 0 || a >= g_count || b >= g_count) return false;
    const Point& p = g_points[a];
    for (int i = 0; i < p.count; ++i) {
        if (p.links[i] == b) return (p.seen & (1u << i)) != 0;
    }
    return false;
}

int WalkMapSeenLinks() {
    int seen = 0;
    for (int i = 0; i < g_count; ++i) {
        for (int k = 0; k < g_points[i].count; ++k) seen += (g_points[i].seen >> k) & 1;
    }
    return seen / 2;
}

int WalkMapPointNear(const Spot& at, float atLeast, float within, float height, const Spot* avoid, int avoidCount, float avoidWithin) {
    int best = kNone;
    float bestAt = within;
    for (int i = 0; g_points && i < g_count; ++i) {
        const Spot& p = g_points[i].at;
        if (std::fabs(p.z - at.z) > height || g_points[i].count == 0) continue;
        const float d = BetweenFlat(p, at);
        if (d < atLeast || d > bestAt) continue;
        bool near = false;
        for (int k = 0; k < avoidCount && !near; ++k) near = BetweenFlat(p, avoid[k]) < avoidWithin;
        if (!near) best = i, bestAt = d;
    }
    return best;
}

Spot WalkMapSpot(int point) { return g_points && point >= 0 && point < g_count ? g_points[point].at : Spot{}; }

namespace {
// A link that was only seen and cannot be walked: something that can be seen through or over stands there (glass, a
// railing, a desk). The other seen links of point `a` that leave it the same way as the one to `b` go with it.
void UnlinkSeenBeside(int a, int b) {
    Point& p = g_points[a];
    const float dx = g_points[b].at.x - p.at.x, dy = g_points[b].at.y - p.at.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.01f) return;
    for (int i = p.count - 1; i >= 0; --i) {  // downwards: taking a link out moves the last one into its place
        const int c = p.links[i];
        if (!(p.seen & (1u << i)) || c == b) continue;
        const float cx = g_points[c].at.x - p.at.x, cy = g_points[c].at.y - p.at.y;
        const float other = std::sqrt(cx * cx + cy * cy);
        if (other < 0.01f || dx * cx + dy * cy < kSameWay * length * other) continue;
        UnlinkOneWay(a, c);
        UnlinkOneWay(c, a);
    }
}
}  // namespace

int WalkMapPutBack() { return g_putBack; }

bool WalkMapShut(int a, int b, unsigned long forMs) {
    if (!g_points || a < 0 || b < 0 || a >= g_count || b >= g_count) return false;
    if (!Linked(a, b) || WalkMapLinkSeen(a, b) || std::fabs(g_points[b].at.z - g_points[a].at.z) >= kLedge) return false;
    ShutOneWay(a, b, g_now + forMs);
    ShutOneWay(b, a, g_now + forMs);
    return true;
}

int WalkMapShutNear(const Spot& at, float within, unsigned long forMs) {
    if (!g_points) return 0;
    int shut = 0;
    for (int a = 0; a < g_count; ++a) {
        const Point& p = g_points[a];
        if (std::fabs(p.at.z - at.z) > kJoinHeight) continue;
        for (int i = 0; i < p.count; ++i) {
            const int b = p.links[i];
            if ((b < a && Linked(b, a)) || (p.seen & (1u << i)) || ShutNow(a, b)) continue;  // (each link once; seen ones: WalkMapUnlink)
            const Point& q = g_points[b];
            // The nearest place of the link's line to `at`, on the flat.
            const float dx = q.at.x - p.at.x, dy = q.at.y - p.at.y, length2 = dx * dx + dy * dy;
            float t = length2 > 1e-6f ? ((at.x - p.at.x) * dx + (at.y - p.at.y) * dy) / length2 : 0.0f;
            t = std::fmin(1.0f, std::fmax(0.0f, t));
            const float x = p.at.x + t * dx - at.x, y = p.at.y + t * dy - at.y;
            if (x * x + y * y > within * within) continue;
            ShutOneWay(a, b, g_now + forMs);
            ShutOneWay(b, a, g_now + forMs);
            ++shut;
        }
    }
    return shut;
}

void WalkMapUnlink(int a, int b) {
    if (!g_points || a < 0 || b < 0 || a >= g_count || b >= g_count) return;
    const bool seen = WalkMapLinkSeen(a, b);
    UnlinkOneWay(a, b);
    // A link that somebody walked stays the other way: down a step is not up a step.
    if (!seen) return;
    UnlinkOneWay(b, a);
    UnlinkSeenBeside(a, b);
    UnlinkSeenBeside(b, a);
}

bool WalkMapKnows(const Spot& at, float within) { return g_points && Nearest(at, within, kJoinHeight) != kNone; }

int WalkMapAnyPoint(uint32_t dice) { return g_points && g_count ? (int)(dice % (uint32_t)g_count) : kNone; }

int WalkMapAnyEnd(uint32_t dice) {
    if (!g_points || !g_count) return kNone;
    const int first = (int)(dice % (uint32_t)g_count);
    for (int i = 0; i < g_count; ++i) {
        const int at = (first + i) % g_count;
        if (g_points[at].count <= 1) return at;
    }
    return first;
}

int WalkMapAnySeen(uint32_t dice) {
    if (!g_points || !g_count) return kNone;
    const int first = (int)(dice % (uint32_t)g_count);
    for (int i = 0; i < g_count; ++i) {
        const int at = (first + i) % g_count;
        if (g_points[at].seen) return at;
    }
    return first;
}

void WalkMapChecking(bool on) { g_checking = on; }

int WalkMapPoints() { return g_count; }

int WalkMapLinks() {
    int links = 0;
    for (int i = 0; i < g_count; ++i) links += g_points[i].count;
    return links / 2;
}

}  // namespace kex
