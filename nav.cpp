#include "nav.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <vector>

namespace kex {

namespace {

const char kMagic[4] = {'K', 'X', 'N', 'V'};
const uint32_t kVersion = 1;
const size_t kHeaderBytes = 24, kPointBytes = 54, kLinkBytes = 20;
const int kMostPoints = 200000, kMostLinks = 2000000;
const float kCell = 4.0f;           // the grid that finds points near a place (m)
const float kOpenFrom = 20.0f;      // a direction in which a standing body sees this far is open
const float kSameFloor = 1.5f;      // a body this much higher or lower than a point's body place stands on its floor
const float kSeenFloors = 3.0f;     // the sight table holds for threats no more than this much higher or lower
const float kSeenSlack = 1.0f;      // ... and a little farther than it says (the table counts in steps)
const int kShutLonger = 2;          // a link left out again is left out four times as long as the last time, this many times over
const float kShutScan = 6.0f;       // links that pass a place are looked for from points this near it (the longest walk links are shorter)
// A link fighters were seen to take (kNavSeen) that rises or drops more than a step: a bot walks it when it is a stair
// (no steeper than kSeenSlopeMost) or a ledge its climb takes (nav.h kVaultUp, kVaultReach). Else it is a jump, a drop
// over a rail or a climb no bot makes, and routes leave it out: the playground's p003 (level 40) found bots pressed
// under ledges 1.4-2.5 m up and at a rail above a 1.6 m drop on such links. 58 of level 40's 5296 seen links, 33 of
// level 41's 4766.
const float kSeenSlopeMost = 0.8f;

struct Point {
    float x = 0, y = 0, z = 0;  // z: the floor
    uint16_t flags = 0;
    uint8_t stand[kNavDirections] = {}, crouch[kNavDirections] = {};
    uint32_t first = 0;
    uint16_t count = 0;
    float open = 0;
};

struct Link {
    uint32_t to = 0;
    uint8_t kind = 0;
    uint8_t room = 0;  // survey steps to the nearest wall along its line (nav_room.py; 0 not known)
    bool steep = false;  // a link fighters were seen to take that a bot cannot walk or climb (SeenSteep): no route uses it
    float length = 0;  // m
    Spot via{};        // a vault's crossing (NaN otherwise)
};

bool SeenSteep(const Point& from, const Point& to) {
    const float rise = to.z - from.z, flat = std::hypot(to.x - from.x, to.y - from.y);
    if (std::fabs(rise) <= kVaultUpLeast || (flat > 0.01f && std::fabs(rise) / flat <= kSeenSlopeMost)) return false;
    return !(rise > 0.0f && rise <= kVaultUp && flat <= kVaultReach);
}

struct Data {
    float step = 0.5f;  // the survey's step (m)
    std::vector<Point> points;
    std::vector<Link> links;
    // The points of each grid cell: cellFirst[c] to cellFirst[c + 1] in cellPoints.
    float minX = 0, minY = 0;
    int nx = 0, ny = 0;
    std::vector<int> cellFirst, cellPoints;
    // Per link: until when it was left out of routes the last time, and how often this match (0: never); how often a
    // bot could not get along it, this match and the ones before (NavStopped, kept in the level's stops file).
    struct Shut {
        unsigned long until = 0;
        uint8_t times = 0, stops = 0;
    };
    std::vector<Shut> shut;
    // The joined part of the level each point lies in: no route leads from one part to another, and a search that
    // tried would look at every point of the part it starts in (5 ms on a big level).
    std::vector<int> part;
    // The search's own room, kept from call to call.
    std::vector<float> cost;
    std::vector<int> parent;
    std::vector<uint32_t> stamp;
    std::vector<int8_t> threatSeen;
    std::vector<uint32_t> threatStamp;
    uint32_t search = 0;
    uint32_t reachSearch = 0;  // the search of the last NavReach (NavReachWay reads its parents)
};
Data g_nav;

template <typename T>
T Take(const uint8_t*& at) {
    T value;
    std::memcpy(&value, at, sizeof value);
    at += sizeof value;
    return value;
}

int CellOf(float x, float y) {
    int cx = (int)std::floor((x - g_nav.minX) / kCell), cy = (int)std::floor((y - g_nav.minY) / kCell);
    if (cx < 0 || cy < 0 || cx >= g_nav.nx || cy >= g_nav.ny) return -1;
    return cy * g_nav.nx + cx;
}

void BuildGrid() {
    Data& d = g_nav;
    float maxX = -1e30f, maxY = -1e30f;
    d.minX = d.minY = 1e30f;
    for (const Point& p : d.points) {
        d.minX = std::fmin(d.minX, p.x), d.minY = std::fmin(d.minY, p.y);
        maxX = std::fmax(maxX, p.x), maxY = std::fmax(maxY, p.y);
    }
    d.nx = (int)((maxX - d.minX) / kCell) + 1;
    d.ny = (int)((maxY - d.minY) / kCell) + 1;
    d.cellFirst.assign((size_t)d.nx * d.ny + 1, 0);
    for (const Point& p : d.points) ++d.cellFirst[(size_t)CellOf(p.x, p.y) + 1];
    for (size_t c = 1; c < d.cellFirst.size(); ++c) d.cellFirst[c] += d.cellFirst[c - 1];
    d.cellPoints.assign(d.points.size(), 0);
    std::vector<int> fill(d.cellFirst.begin(), d.cellFirst.end() - 1);
    for (size_t i = 0; i < d.points.size(); ++i) d.cellPoints[(size_t)fill[(size_t)CellOf(d.points[i].x, d.points[i].y)]++] = (int)i;
}

float Flat2(float ax, float ay, float bx, float by) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by); }

// Every point in the cells that a circle of `within` m round (x, y) touches.
template <typename Visit>
void ForNear(float x, float y, float within, Visit visit) {
    const Data& d = g_nav;
    if (d.points.empty()) return;
    const int x0 = (int)std::floor((x - within - d.minX) / kCell), x1 = (int)std::floor((x + within - d.minX) / kCell);
    const int y0 = (int)std::floor((y - within - d.minY) / kCell), y1 = (int)std::floor((y + within - d.minY) / kCell);
    for (int cy = y0 < 0 ? 0 : y0; cy <= y1 && cy < d.ny; ++cy) {
        for (int cx = x0 < 0 ? 0 : x0; cx <= x1 && cx < d.nx; ++cx) {
            const int c = cy * d.nx + cx;
            for (int k = d.cellFirst[(size_t)c]; k < d.cellFirst[(size_t)c + 1]; ++k) visit(d.cellPoints[(size_t)k]);
        }
    }
}

bool Usable(int point) { return point >= 0 && point < (int)g_nav.points.size(); }

void NewSearch() {
    Data& d = g_nav;
    if (d.cost.size() != d.points.size()) {
        d.cost.assign(d.points.size(), 0);
        d.parent.assign(d.points.size(), -1);
        d.stamp.assign(d.points.size(), 0);
        d.threatSeen.assign(d.points.size(), 0);
        d.threatStamp.assign(d.points.size(), 0);
        d.search = d.reachSearch = 0;
    }
    if (++d.search == 0) {  // (wrapped: every stamp is stale again)
        std::fill(d.stamp.begin(), d.stamp.end(), 0);
        std::fill(d.threatStamp.begin(), d.threatStamp.end(), 0);
        d.search = 1;
        d.reachSearch = 0;
    }
}

// The way a search found to `end` along the parents it left: point numbers from its start, the first `most` of them
// when longer (the ones past `most` are skipped), into `out`.
int WayBack(int end, int* out, int most) {
    const Data& d = g_nav;
    int length = 0;
    for (int i = end; i >= 0; i = d.parent[(size_t)i]) ++length;
    int i = end;
    for (int skip = length - most; skip > 0; --skip) i = d.parent[(size_t)i];
    const int kept = length < most ? length : most;
    for (int k = kept - 1; k >= 0; --k) {
        out[k] = i;
        i = d.parent[(size_t)i];
    }
    return kept;
}

// The searches' (cost, point) pairs still to look at, the cheapest first.
struct Heap {
    std::vector<std::pair<float, int>> items;
    void Push(float key, int point) {
        items.emplace_back(key, point);
        std::push_heap(items.begin(), items.end(), std::greater<>());
    }
    std::pair<float, int> Pop() {
        std::pop_heap(items.begin(), items.end(), std::greater<>());
        const std::pair<float, int> top = items.back();
        items.pop_back();
        return top;
    }
};
Heap g_heap;

bool SeenByThreat(int point, const NavCosts& costs) {
    Data& d = g_nav;
    if (!costs.threatCount) return false;
    if (d.threatStamp[(size_t)point] != d.search) {
        d.threatStamp[(size_t)point] = d.search;
        bool seen = false;
        for (int t = 0; t < costs.threatCount && !seen; ++t) seen = NavSeenFrom(point, costs.threats[t], false);
        d.threatSeen[(size_t)point] = seen ? 1 : 0;
    }
    return d.threatSeen[(size_t)point] != 0;
}

// The link from a to b (its number), -1 when there is none.
int LinkOf(int a, int b) {
    if (!Usable(a) || !Usable(b)) return -1;
    const Point& p = g_nav.points[(size_t)a];
    for (uint32_t k = p.first; k < p.first + p.count; ++k) {
        if ((int)g_nav.links[k].to == b) return (int)k;
    }
    return -1;
}

bool LinkShut(uint32_t k, unsigned long now) {
    const Data::Shut& s = g_nav.shut[k];
    return s.times && (long)(now - s.until) < 0;
}

// One way of a link out of routes from `now`: for `forMs`, four times that when it was left out once before this
// match, and so on (what the survey cannot see, a prop or a barrier, is still there when the time is up). A link out
// already keeps its time. How long it is out from now.
unsigned long ShutLink(int k, unsigned long now, unsigned long forMs) {
    if (k < 0) return 0;
    Data::Shut& s = g_nav.shut[(size_t)k];
    if (!LinkShut((uint32_t)k, now)) {
        s.until = now + (forMs << (2 * std::min<int>(s.times, kShutLonger)));
        if (s.times < 255) ++s.times;
    }
    return s.until - now;
}

// The level's stops file (NavStopsOpen): the links bots could not get along in earlier matches.
const int kStopsMost = 3, kStopsVersion = 1;
wchar_t g_stopsFile[300] = L"";
int g_stopsLevel = 0;
bool g_stopsChanged = false;

}  // namespace

bool NavOpen(const wchar_t* folder, int level, char* why) {
    NavClose();
    why[0] = 0;
    wchar_t path[300];
    std::swprintf(path, sizeof path / sizeof path[0], L"%lslevel%d.nav", folder, level);
    FILE* file = _wfopen(path, L"rb");
    if (!file) {
        std::snprintf(why, 120, "no nav data for level %d", level);
        return false;
    }
    std::vector<uint8_t> bytes;
    uint8_t chunk[65536];
    size_t got;
    while ((got = std::fread(chunk, 1, sizeof chunk, file)) > 0) bytes.insert(bytes.end(), chunk, chunk + got);
    std::fclose(file);
    const uint8_t* at = bytes.data();
    if (bytes.size() < kHeaderBytes || std::memcmp(at, kMagic, 4) != 0) {
        std::snprintf(why, 120, "level%d.nav is not nav data", level);
        return false;
    }
    at += 4;
    const uint32_t version = Take<uint32_t>(at);
    const int32_t fileLevel = Take<int32_t>(at);
    const uint32_t count = Take<uint32_t>(at), linkCount = Take<uint32_t>(at);
    const float step = Take<float>(at);  // (the survey's step: the unit of a link's room)
    if (version != kVersion || fileLevel != level || count == 0 || count > (uint32_t)kMostPoints || linkCount > (uint32_t)kMostLinks ||
        bytes.size() != kHeaderBytes + (size_t)count * kPointBytes + (size_t)linkCount * kLinkBytes) {
        std::snprintf(why, 120, "level%d.nav does not fit (version %u, level %d, %u points, %u links, %zu bytes)", level, version, fileLevel, count,
                      linkCount, bytes.size());
        return false;
    }
    Data& d = g_nav;
    d.step = step > 0.05f && step < 5.0f ? step : 0.5f;
    d.points.resize(count);
    for (Point& p : d.points) {
        p.x = Take<float>(at), p.y = Take<float>(at), p.z = Take<float>(at);
        p.flags = Take<uint16_t>(at);
        std::memcpy(p.stand, at, kNavDirections), at += kNavDirections;
        std::memcpy(p.crouch, at, kNavDirections), at += kNavDirections;
        p.first = Take<uint32_t>(at);
        p.count = Take<uint16_t>(at);
        Take<uint16_t>(at);  // (piece)
        int open = 0;
        for (int k = 0; k < kNavDirections; ++k) open += p.stand[k] * 0.25f >= kOpenFrom;
        p.open = (float)open / kNavDirections;
    }
    d.links.resize(linkCount);
    for (Link& l : d.links) {
        l.to = Take<uint32_t>(at);
        l.kind = Take<uint8_t>(at);
        l.room = Take<uint8_t>(at);
        l.length = Take<uint16_t>(at) / 100.0f;
        l.via.x = Take<float>(at), l.via.y = Take<float>(at), l.via.z = Take<float>(at);
    }
    for (const Point& p : d.points) {
        if ((size_t)p.first + p.count > d.links.size()) {
            std::snprintf(why, 120, "level%d.nav has links out of range", level);
            NavClose();
            return false;
        }
    }
    for (const Link& l : d.links) {
        if (l.to >= count || l.kind > kNavSeen) {
            std::snprintf(why, 120, "level%d.nav has a broken link", level);
            NavClose();
            return false;
        }
    }
    for (const Point& p : d.points) {
        for (uint32_t k = p.first; k < p.first + p.count; ++k) {
            Link& l = d.links[k];
            l.steep = l.kind == kNavSeen && SeenSteep(p, d.points[l.to]);
        }
    }
    BuildGrid();
    d.shut.assign(d.links.size(), Data::Shut{});
    d.part.assign(count, -1);
    std::vector<int> todo;
    int parts = 0;
    for (uint32_t first = 0; first < count; ++first) {
        if (d.part[first] >= 0) continue;
        d.part[first] = parts;
        todo.push_back((int)first);
        while (!todo.empty()) {
            const Point& p = d.points[(size_t)todo.back()];
            todo.pop_back();
            for (uint32_t k = p.first; k < p.first + p.count; ++k) {
                const uint32_t b = d.links[k].to;
                if (!d.links[k].steep && d.part[b] < 0) d.part[b] = parts, todo.push_back((int)b);
            }
        }
        ++parts;
    }
    return true;
}

void NavClose() {
    NavStopsSave();
    g_stopsFile[0] = 0;
    Data& d = g_nav;
    d.points.clear();
    d.links.clear();
    d.cellFirst.clear();
    d.cellPoints.clear();
    d.shut.clear();
    d.part.clear();
    d.cost.clear();
    d.reachSearch = 0;  // (its parents were the old level's: NavReachWay finds nothing until the next NavReach)
}

bool NavReady() { return !g_nav.points.empty(); }
int NavPoints() { return (int)g_nav.points.size(); }
int NavLinks() { return (int)g_nav.links.size(); }

Spot NavSpot(int point) {
    if (!Usable(point)) return Spot{};
    const Point& p = g_nav.points[(size_t)point];
    return Spot{p.x, p.y, p.z + kNavBody};
}

uint16_t NavFlags(int point) { return Usable(point) ? g_nav.points[(size_t)point].flags : 0; }
float NavOpenness(int point) { return Usable(point) ? g_nav.points[(size_t)point].open : 0.0f; }

float NavSight(int point, int direction, bool crouching) {
    if (!Usable(point)) return 0;
    const Point& p = g_nav.points[(size_t)point];
    direction &= kNavDirections - 1;
    return (crouching ? p.crouch[direction] : p.stand[direction]) * 0.25f;
}

int NavDirection(float heading) {
    if (!std::isfinite(heading)) return 0;
    float h = std::fmod(heading, 360.0f);
    if (h < 0) h += 360.0f;
    return (int)std::floor(h / (360.0f / kNavDirections) + 0.5f) & (kNavDirections - 1);
}

int NavDirectionTo(const Spot& from, const Spot& to) { return NavDirection(std::atan2(-(to.x - from.x), to.y - from.y) * 57.29578f); }

bool NavSeenFrom(int point, const Spot& from, bool crouching) {
    if (!Usable(point)) return false;
    const Spot at = NavSpot(point);
    if (std::fabs(from.z - at.z) > kSeenFloors) return false;
    const float flat = BetweenFlat(at, from);
    if (flat < 0.5f) return true;
    return NavSight(point, NavDirectionTo(at, from), crouching) + kSeenSlack >= flat;
}

int NavPointAt(const Spot& at, float within) {
    int best = -1;
    float bestScore = within * within + 1e-3f;
    ForNear(at.x, at.y, within, [&](int i) {
        const Point& p = g_nav.points[(size_t)i];
        const float dz = p.z + kNavBody - at.z;
        if (std::fabs(dz) > kSameFloor) return;
        const float score = Flat2(p.x, p.y, at.x, at.y) + dz * dz;
        if (score < bestScore) bestScore = score, best = i;
    });
    return best;
}

int NavLinkKind(int a, int b, Spot* via) {
    const int k = LinkOf(a, b);
    if (k < 0) return -1;
    if (via) *via = g_nav.links[(size_t)k].via;
    return g_nav.links[(size_t)k].kind;
}

float NavLinkRoom(int a, int b) {
    const int k = LinkOf(a, b);
    if (k < 0 || !g_nav.links[(size_t)k].room) return -1.0f;
    // (Room 1: the wall is beside the column the line crosses, about half a step from its middle.)
    return ((float)g_nav.links[(size_t)k].room - 0.5f) * g_nav.step;
}

unsigned long NavShut(int a, int b, unsigned long now, unsigned long forMs) {
    const unsigned long there = ShutLink(LinkOf(a, b), now, forMs), back = ShutLink(LinkOf(b, a), now, forMs);
    return std::max(there, back);
}

bool NavShutNow(int a, int b, unsigned long now) {
    const int k = LinkOf(a, b);
    return k >= 0 && LinkShut((uint32_t)k, now);
}

void NavStopped(int a, int b) {
    for (const int k : {LinkOf(a, b), LinkOf(b, a)}) {
        if (k < 0 || g_nav.shut[(size_t)k].stops >= kStopsMost) continue;
        ++g_nav.shut[(size_t)k].stops;
        g_stopsChanged = true;
    }
}

// The file holds one line a link: its points, its stops, and its first point's place (a file from other nav data does
// not count).
int NavStopsOpen(const wchar_t* folder, int level) {
    if (!NavReady()) return 0;  // (NavOpen let the last level's file go: NavClose saved it)
    std::swprintf(g_stopsFile, sizeof g_stopsFile / sizeof g_stopsFile[0], L"%lslevel%d.stops", folder, level);
    g_stopsLevel = level;
    FILE* file = _wfopen(g_stopsFile, L"rb");
    if (!file) return 0;
    int version = 0, fileLevel = 0, count = 0, links = 0;
    if (std::fscanf(file, "KEXSTOPS %d %d %d", &version, &fileLevel, &count) == 3 && version == kStopsVersion && fileLevel == level) {
        int a = 0, b = 0, stops = 0;
        float x = 0, y = 0;
        for (int i = 0; i < count && std::fscanf(file, "%d %d %d %f %f", &a, &b, &stops, &x, &y) == 5; ++i) {
            const int k = LinkOf(a, b);
            if (k < 0 || stops < 1 || std::fabs(g_nav.points[(size_t)a].x - x) > 0.05f || std::fabs(g_nav.points[(size_t)a].y - y) > 0.05f) continue;
            g_nav.shut[(size_t)k].stops = (uint8_t)std::min(stops, kStopsMost);
            ++links;
        }
    }
    std::fclose(file);
    return links;
}

void NavStopsSave() {
    if (!g_stopsChanged || !g_stopsFile[0] || !NavReady()) return;
    const Data& d = g_nav;
    int count = 0;
    for (const Data::Shut& s : d.shut) count += s.stops ? 1 : 0;
    wchar_t temp[320];
    std::swprintf(temp, sizeof temp / sizeof temp[0], L"%ls.new", g_stopsFile);
    FILE* file = _wfopen(temp, L"wb");
    if (!file) return;
    std::fprintf(file, "KEXSTOPS %d %d %d\n", kStopsVersion, g_stopsLevel, count);
    for (size_t a = 0; a < d.points.size(); ++a) {
        const Point& p = d.points[a];
        for (uint32_t k = p.first; k < p.first + p.count; ++k) {
            if (d.shut[k].stops) std::fprintf(file, "%d %u %d %.2f %.2f\n", (int)a, d.links[k].to, d.shut[k].stops, p.x, p.y);
        }
    }
    const bool written = !std::ferror(file);
    std::fclose(file);
    if (!written) return;
    _wremove(g_stopsFile);
    if (_wrename(temp, g_stopsFile) == 0) g_stopsChanged = false;
}

int NavShutNear(const Spot& at, float within, unsigned long now, unsigned long forMs) {
    int shut = 0;
    ForNear(at.x, at.y, kShutScan, [&](int a) {
        const Point& p = g_nav.points[(size_t)a];
        for (uint32_t k = p.first; k < p.first + p.count; ++k) {
            const Point& q = g_nav.points[g_nav.links[k].to];
            // The nearest place of the link's line to `at` (on the flat), and whether its floor there is the body's.
            const float dx = q.x - p.x, dy = q.y - p.y, length2 = dx * dx + dy * dy;
            float t = length2 > 1e-6f ? ((at.x - p.x) * dx + (at.y - p.y) * dy) / length2 : 0.0f;
            t = std::fmin(1.0f, std::fmax(0.0f, t));
            const float x = p.x + t * dx, y = p.y + t * dy, z = p.z + t * (q.z - p.z) + kNavBody;
            if (Flat2(x, y, at.x, at.y) > within * within || std::fabs(z - at.z) > kSameFloor || LinkShut(k, now)) continue;
            NavShut(a, (int)g_nav.links[k].to, now, forMs);
            ++shut;
        }
    });
    return shut;
}

int NavRoute(const Spot& from, const Spot& to, const NavCosts& costs, int* out, int most) {
    if (!NavReady() || most <= 0) return 0;
    int start = NavPointAt(from, 3.0f), goal = NavPointAt(to, 3.0f);
    if (start < 0) start = NavPointAt(from, 6.0f);
    if (goal < 0) goal = NavPointAt(to, 6.0f);
    if (start < 0 || goal < 0) return 0;
    Data& d = g_nav;
    if (d.part[(size_t)start] != d.part[(size_t)goal]) return 0;  // (no way joins them)
    NewSearch();
    const Point& end = d.points[(size_t)goal];
    auto guess = [&](int i) {
        const Point& p = d.points[(size_t)i];
        return std::sqrt(Flat2(p.x, p.y, end.x, end.y) + (p.z - end.z) * (p.z - end.z));
    };
    g_heap.items.clear();
    d.cost[(size_t)start] = 0;
    d.parent[(size_t)start] = -1;
    d.stamp[(size_t)start] = d.search;
    g_heap.Push(guess(start), start);
    bool found = false;
    while (!g_heap.items.empty()) {
        const std::pair<float, int> top = g_heap.Pop();
        const int a = top.second;
        if (top.first > d.cost[(size_t)a] + guess(a) + 1e-3f) continue;  // (an older, dearer entry)
        if (a == goal) {
            found = true;
            break;
        }
        const Point& p = d.points[(size_t)a];
        for (uint32_t k = p.first; k < p.first + p.count; ++k) {
            const Link& l = d.links[k];
            const int b = (int)l.to;
            if (l.steep || (l.kind == kNavVaultLink && costs.vault < 0) || (!costs.shutToo && LinkShut(k, costs.now))) continue;
            float perMetre = 1.0f + costs.open * d.points[(size_t)b].open;
            if (SeenByThreat(b, costs)) perMetre += costs.seen;
            if (l.kind == kNavSeen) perMetre += costs.guessed;
            if (l.room == 1) perMetre += costs.tight;            // (along a wall: bodies scrape and wedge there)
            else if (l.room == 2) perMetre += costs.tight * 0.3f;
            const float step = l.length * perMetre + (l.kind == kNavVaultLink ? costs.vault : 0.0f) + costs.stopped * (float)d.shut[k].stops;
            const float total = d.cost[(size_t)a] + step;
            if (d.stamp[(size_t)b] == d.search && d.cost[(size_t)b] <= total) continue;
            d.stamp[(size_t)b] = d.search;
            d.cost[(size_t)b] = total;
            d.parent[(size_t)b] = a;
            g_heap.Push(total + guess(b), b);
        }
    }
    g_heap.items.clear();
    return found ? WayBack(goal, out, most) : 0;
}

int NavReach(int from, float within, int* out, float* way, int most, bool walking, unsigned long now) {
    if (!Usable(from) || most <= 0) return 0;
    Data& d = g_nav;
    NewSearch();
    d.reachSearch = d.search;
    g_heap.items.clear();
    d.cost[(size_t)from] = 0;
    d.parent[(size_t)from] = -1;
    d.stamp[(size_t)from] = d.search;
    g_heap.Push(0, from);
    int count = 0;
    while (!g_heap.items.empty() && count < most) {
        const std::pair<float, int> top = g_heap.Pop();
        const int a = top.second;
        if (top.first > d.cost[(size_t)a] + 1e-4f) continue;
        out[count] = a;
        if (way) way[count] = top.first;
        ++count;
        d.cost[(size_t)a] = -1.0f;  // (settled: no cheaper way can come)
        const Point& p = d.points[(size_t)a];
        for (uint32_t k = p.first; k < p.first + p.count; ++k) {
            const Link& l = d.links[k];
            const int b = (int)l.to;
            const float total = top.first + l.length;
            if (total > within || (walking && (l.steep || l.kind == kNavVaultLink || LinkShut(k, now)))) continue;
            if (d.stamp[(size_t)b] == d.search && (d.cost[(size_t)b] < 0 || d.cost[(size_t)b] <= total)) continue;
            d.stamp[(size_t)b] = d.search;
            d.cost[(size_t)b] = total;
            d.parent[(size_t)b] = a;
            g_heap.Push(total, b);
        }
    }
    g_heap.items.clear();
    return count;
}

int NavReachWay(int point, int* out, int most) {
    const Data& d = g_nav;
    // (Settled points of that search carry the cost -1, and their parents hold the cheapest way back.)
    if (!Usable(point) || most <= 0 || !d.reachSearch || d.search != d.reachSearch || d.stamp[(size_t)point] != d.search || d.cost[(size_t)point] >= 0) return 0;
    return WayBack(point, out, most);
}

}  // namespace kex
