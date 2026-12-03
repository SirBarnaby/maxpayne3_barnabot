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
const int kMostShut = 64;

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
    float length = 0;  // m
    Spot via{};        // a vault's crossing (NaN otherwise)
};

struct Shut {
    int a = -1, b = -1;
    unsigned long until = 0;
};

struct Data {
    std::vector<Point> points;
    std::vector<Link> links;
    // The points of each grid cell: cellFirst[c] to cellFirst[c + 1] in cellPoints.
    float minX = 0, minY = 0;
    int nx = 0, ny = 0;
    std::vector<int> cellFirst, cellPoints;
    Shut shut[kMostShut];
    std::vector<uint8_t> shutMark;  // a point with a link left out (a quick test before the list)
    // The search's own room, kept from call to call.
    std::vector<float> cost;
    std::vector<int> parent;
    std::vector<uint32_t> stamp;
    std::vector<int8_t> threatSeen;
    std::vector<uint32_t> threatStamp;
    uint32_t search = 0;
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
        d.search = 0;
    }
    if (++d.search == 0) {  // (wrapped: every stamp is stale again)
        std::fill(d.stamp.begin(), d.stamp.end(), 0);
        std::fill(d.threatStamp.begin(), d.threatStamp.end(), 0);
        d.search = 1;
    }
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
    Take<float>(at);  // (the survey's step)
    if (version != kVersion || fileLevel != level || count == 0 || count > (uint32_t)kMostPoints || linkCount > (uint32_t)kMostLinks ||
        bytes.size() != kHeaderBytes + (size_t)count * kPointBytes + (size_t)linkCount * kLinkBytes) {
        std::snprintf(why, 120, "level%d.nav does not fit (version %u, level %d, %u points, %u links, %zu bytes)", level, version, fileLevel, count,
                      linkCount, bytes.size());
        return false;
    }
    Data& d = g_nav;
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
        Take<uint8_t>(at);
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
    BuildGrid();
    d.shutMark.assign(count, 0);
    return true;
}

void NavClose() {
    Data& d = g_nav;
    d.points.clear();
    d.links.clear();
    d.cellFirst.clear();
    d.cellPoints.clear();
    d.shutMark.clear();
    d.cost.clear();
    for (Shut& s : d.shut) s = Shut{};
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
    if (!Usable(a) || !Usable(b)) return -1;
    const Point& p = g_nav.points[(size_t)a];
    for (uint32_t k = p.first; k < p.first + p.count; ++k) {
        const Link& l = g_nav.links[k];
        if ((int)l.to != b) continue;
        if (via) *via = l.via;
        return l.kind;
    }
    return -1;
}

void NavShut(int a, int b, unsigned long now, unsigned long forMs) {
    if (!Usable(a) || !Usable(b)) return;
    Data& d = g_nav;
    // The pair's own place in the list, else a free one (or one whose time is up), else the one that ends soonest.
    Shut* slot = nullptr;
    for (Shut& s : d.shut) {
        if ((s.a == a && s.b == b) || (s.a == b && s.b == a)) slot = &s;
    }
    for (Shut& s : d.shut) {
        if (!slot && (s.a < 0 || (long)(now - s.until) >= 0)) slot = &s;
    }
    if (!slot) {
        slot = &d.shut[0];
        for (Shut& s : d.shut) {
            if ((long)(s.until - slot->until) < 0) slot = &s;
        }
    }
    *slot = Shut{a, b, now + forMs};
    d.shutMark[(size_t)a] = d.shutMark[(size_t)b] = 1;
}

bool NavShutNow(int a, int b, unsigned long now) {
    const Data& d = g_nav;
    if (!Usable(a) || !Usable(b) || !d.shutMark[(size_t)a] || !d.shutMark[(size_t)b]) return false;
    for (const Shut& s : d.shut) {
        if (((s.a == a && s.b == b) || (s.a == b && s.b == a)) && (long)(now - s.until) < 0) return true;
    }
    return false;
}

int NavRoute(const Spot& from, const Spot& to, const NavCosts& costs, int* out, int most) {
    if (!NavReady() || most <= 0) return 0;
    int start = NavPointAt(from, 3.0f), goal = NavPointAt(to, 3.0f);
    if (start < 0) start = NavPointAt(from, 6.0f);
    if (goal < 0) goal = NavPointAt(to, 6.0f);
    if (start < 0 || goal < 0) return 0;
    Data& d = g_nav;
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
            if ((l.kind == kNavVaultLink && costs.vault < 0) || (d.shutMark[(size_t)a] && NavShutNow(a, b, costs.now))) continue;
            float perMetre = 1.0f + costs.open * d.points[(size_t)b].open;
            if (SeenByThreat(b, costs)) perMetre += costs.seen;
            if (l.kind == kNavSeen) perMetre += costs.guessed;
            const float step = l.length * perMetre + (l.kind == kNavVaultLink ? costs.vault : 0.0f);
            const float total = d.cost[(size_t)a] + step;
            if (d.stamp[(size_t)b] == d.search && d.cost[(size_t)b] <= total) continue;
            d.stamp[(size_t)b] = d.search;
            d.cost[(size_t)b] = total;
            d.parent[(size_t)b] = a;
            g_heap.Push(total + guess(b), b);
        }
    }
    g_heap.items.clear();
    if (!found) return 0;
    int length = 0;
    for (int i = goal; i >= 0; i = d.parent[(size_t)i]) ++length;
    // (The route's first `most` points: walked back from the goal, the ones past `most` are skipped.)
    int i = goal;
    for (int skip = length - most; skip > 0; --skip) i = d.parent[(size_t)i];
    const int kept = length < most ? length : most;
    for (int k = kept - 1; k >= 0; --k) {
        out[k] = i;
        i = d.parent[(size_t)i];
    }
    return kept;
}

int NavReach(int from, float within, int* out, float* way, int most, bool walking, unsigned long now) {
    if (!Usable(from) || most <= 0) return 0;
    Data& d = g_nav;
    NewSearch();
    g_heap.items.clear();
    d.cost[(size_t)from] = 0;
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
            if (total > within || (walking && (l.kind == kNavVaultLink || (d.shutMark[(size_t)a] && NavShutNow(a, b, now))))) continue;
            if (d.stamp[(size_t)b] == d.search && (d.cost[(size_t)b] < 0 || d.cost[(size_t)b] <= total)) continue;
            d.stamp[(size_t)b] = d.search;
            d.cost[(size_t)b] = total;
            g_heap.Push(total, b);
        }
    }
    g_heap.items.clear();
    return count;
}

}  // namespace kex
