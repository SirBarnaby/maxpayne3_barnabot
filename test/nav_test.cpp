// Native test of the nav data reader and its searches (nav.cpp): writes a small level file, reads it back and checks
// routes round open ground, links left out (and those that pass a place), the way search, the sight table and broken files.
// Built and run by test/run.sh (g++ -include wshim.h).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "nav.h"

using namespace kex;

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++g_failed;
    }
}

template <typename T>
void Put(std::vector<uint8_t>& out, T value) {
    const uint8_t* at = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), at, at + sizeof value);
}

struct TestPoint {
    float x, y, z;
    uint8_t sight;  // the same both ways and in every direction (quarter metres)
    std::vector<int> to;
    std::vector<uint8_t> kind;
};

// A 5 x 3 grid 2 m apart (x 0 to 8, y 0 to 4) on one floor; the middle row (y 2) is open ground, the others are
// closed in. Point 15 lies past a waist-high wall east of (8, 0), reached by a vault; point 16 is a landing 3 m up
// reached by a link fighters were seen to walk (a stair the survey cannot tell). Point 17, far off, is joined to
// nothing. Point 18 is a ledge 2.5 m up right over (4, 0), also by a seen link: a jump or a climb no bot makes.
std::vector<TestPoint> Layout() {
    std::vector<TestPoint> p;
    for (int iy = 0; iy < 3; ++iy) {
        for (int ix = 0; ix < 5; ++ix) p.push_back(TestPoint{ix * 2.0f, iy * 2.0f, 0.0f, (uint8_t)(iy == 1 ? 160 : 8), {}, {}});
    }
    auto link = [&](int a, int b, uint8_t kind) {
        p[(size_t)a].to.push_back(b), p[(size_t)a].kind.push_back(kind);
        p[(size_t)b].to.push_back(a), p[(size_t)b].kind.push_back(kind);
    };
    for (int iy = 0; iy < 3; ++iy) {
        for (int ix = 0; ix < 5; ++ix) {
            const int i = iy * 5 + ix;
            if (ix < 4) link(i, i + 1, kNavWalk);
            if (iy < 2) link(i, i + 5, kNavWalk);
        }
    }
    p.push_back(TestPoint{10.0f, 0.0f, 0.0f, 8, {}, {}});
    link(4, 15, kNavVaultLink);
    p.push_back(TestPoint{0.0f, -4.5f, 3.0f, 8, {}, {}});
    link(0, 16, kNavSeen);
    p.push_back(TestPoint{20.0f, 20.0f, 0.0f, 8, {}, {}});
    p.push_back(TestPoint{4.0f, -1.0f, 2.5f, 8, {}, {}});
    link(2, 18, kNavSeen);
    return p;
}

std::vector<uint8_t> Encode(const std::vector<TestPoint>& points, int level) {
    std::vector<uint8_t> out;
    size_t links = 0;
    for (const TestPoint& p : points) links += p.to.size();
    out.insert(out.end(), {'K', 'X', 'N', 'V'});
    Put<uint32_t>(out, 1);
    Put<int32_t>(out, level);
    Put<uint32_t>(out, (uint32_t)points.size());
    Put<uint32_t>(out, (uint32_t)links);
    Put<float>(out, 0.5f);
    uint32_t first = 0;
    for (const TestPoint& p : points) {
        Put(out, p.x), Put(out, p.y), Put(out, p.z);
        Put<uint16_t>(out, kNavStand);
        for (int k = 0; k < 2 * kNavDirections; ++k) Put<uint8_t>(out, p.sight);
        Put<uint32_t>(out, first);
        Put<uint16_t>(out, (uint16_t)p.to.size());
        Put<uint16_t>(out, 0);
        first += (uint32_t)p.to.size();
    }
    for (const TestPoint& p : points) {
        for (size_t k = 0; k < p.to.size(); ++k) {
            const TestPoint& q = points[(size_t)p.to[k]];
            const float length = std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y)) + std::fabs(p.z - q.z);
            Put<uint32_t>(out, (uint32_t)p.to[k]);
            Put<uint8_t>(out, p.kind[k]);
            Put<uint8_t>(out, 0);
            Put<uint16_t>(out, (uint16_t)std::lround(length * 100));
            const bool vault = p.kind[k] == kNavVaultLink;
            Put<float>(out, vault ? (p.x + q.x) / 2 : NAN), Put<float>(out, vault ? (p.y + q.y) / 2 : NAN), Put<float>(out, vault ? 0.9f : NAN);
        }
    }
    return out;
}

void Write(const char* path, const std::vector<uint8_t>& bytes) {
    FILE* f = std::fopen(path, "wb");
    std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
}

bool Holds(const int* route, int count, int point) {
    for (int i = 0; i < count; ++i) {
        if (route[i] == point) return true;
    }
    return false;
}

}  // namespace

int main() {
    const wchar_t* folder = L"kexnavtest/";
    Write("kexnavtest/level99.nav", Encode(Layout(), 99));
    char why[120];
    Check(NavOpen(folder, 99, why), "the test level reads");
    Check(NavReady() && NavPoints() == 19, "19 points");
    Check(std::fabs(NavSpot(7).x - 4.0f) < 1e-4f && std::fabs(NavSpot(7).z - kNavBody) < 1e-4f, "a point's body place is over its floor");
    Check(std::fabs(NavOpenness(7) - 1.0f) < 1e-4f && NavOpenness(0) < 1e-4f, "the middle row is open, the others not");

    // Points by place.
    Check(NavPointAt(Spot{3.9f, 2.2f, 1.0f}, 3.0f) == 7, "the point at a body's place");
    Check(NavPointAt(Spot{3.9f, 2.2f, 4.0f}, 3.0f) == -1, "no point on another floor");
    Check(NavPointAt(Spot{0.2f, -1.8f, 4.0f}, 3.0f) == 16, "the landing up the stair");

    // Open ground costs more: from the west end of the middle row to its east end the route goes round it.
    int route[64];
    NavCosts costs;
    int count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    Check(count >= 5 && route[0] == 5 && route[count - 1] == 9, "a route from end to end of the middle row");
    Check(!Holds(route, count, 7), "... that keeps off the open middle");
    costs.open = 0;
    count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    Check(count == 5 && Holds(route, count, 7), "without the cost of open ground it goes straight");

    // A threat that sees the south row makes the north row the way.
    const Spot threat{4.0f, -1.0f, 1.0f};
    costs = NavCosts{};
    costs.open = 0;
    costs.threats = &threat;
    costs.threatCount = 1;
    count = NavRoute(Spot{0.0f, 0.0f, 1.0f}, Spot{8.0f, 0.0f, 1.0f}, costs, route, 64);
    Check(count > 0 && route[0] == 0 && route[count - 1] == 4, "a route along the south row's ends");
    Check(NavSeenFrom(7, Spot{4.0f, 15.0f, 1.0f}, false) && !NavSeenFrom(2, Spot{4.0f, 15.0f, 1.0f}, false), "the sight table says who is seen");

    // A link a bot could not walk is left out for a while, then it is back.
    costs = NavCosts{};
    costs.open = 0;
    costs.now = 1000;
    NavShut(6, 7, 1000, 5000);
    Check(NavShutNow(7, 6, 2000) && !NavShutNow(7, 6, 7000), "a link is shut both ways for its time");
    count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    bool across = false;
    for (int i = 0; i + 1 < count; ++i) across |= (route[i] == 6 && route[i + 1] == 7);
    Check(count > 0 && !across, "a route does not take a shut link");
    costs.now = 9000;
    count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    Check(count == 5, "after its time the link is walked again");
    Check(NavShut(6, 7, 10000, 5000) == 20000 && NavShut(7, 6, 12000, 5000) == 18000, "a link left out again is out four times as long, and keeps its time");
    Check(NavShutNow(6, 7, 29000) && !NavShutNow(6, 7, 31000), "... both ways");
    Check(NavShut(6, 7, 40000, 5000) == 80000 && NavShut(6, 7, 200000, 5000) == 80000, "... then sixteen times, and no longer");

    // What stopped a bot: every link that passes just ahead of it goes. Something at (5.1, 2) stops a bot walking east
    // along the middle row: its link from 7 to 8 passes there, the links north and south at x 4 and 6 do not.
    Check(NavShutNear(Spot{5.1f, 2.0f, 4.5f}, 0.3f, 300000, 5000) == 0, "nothing goes on another floor");
    Check(NavShutNear(Spot{5.1f, 2.0f, 1.0f}, 0.3f, 300000, 5000) == 1 && NavShutNow(8, 7, 301000) && !NavShutNow(7, 2, 301000) &&
              !NavShutNow(8, 13, 301000) && !NavShutNow(6, 7, 301000),
          "the links that pass a place go");
    Check(NavShutNear(Spot{5.1f, 2.0f, 1.0f}, 0.3f, 302000, 5000) == 0, "... once");
    Check(NavOpen(folder, 99, why) && !NavShutNow(8, 7, 301000), "a new match starts with every link in");

    // A link a bot could not get along costs more from then on, in later matches too (the level's stops file).
    std::remove("kexnavtest/level99.stops");
    Check(NavStopsOpen(folder, 99) == 0, "no stops file yet");
    costs = NavCosts{};
    costs.open = 0;
    NavStopped(7, 6);
    const auto takes = [&](int a, int b) {
        for (int i = 0; i + 1 < count; ++i) if (route[i] == a && route[i + 1] == b) return true;
        return false;
    };
    count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    Check(count > 0 && !takes(6, 7), "a route goes round a link a bot was stopped on (either way)");
    Check(NavOpen(folder, 99, why) && NavStopsOpen(folder, 99) == 2, "the next match reads its stops back, both ways");
    count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    Check(count > 0 && !takes(6, 7), "... and goes round it again");
    costs.stopped = 0;
    count = NavRoute(Spot{0.0f, 2.0f, 1.0f}, Spot{8.0f, 2.0f, 1.0f}, costs, route, 64);
    Check(count == 5, "... which it would not without the cost");
    NavClose();
    std::remove("kexnavtest/level99.stops");
    Check(NavOpen(folder, 99, why), "the test level reads again");

    // Vaults and stairs.
    Spot via{};
    Check(NavLinkKind(4, 15, &via) == kNavVaultLink && std::fabs(via.x - 9.0f) < 1e-4f && std::fabs(via.z - 0.9f) < 1e-4f, "a vault and where it crosses");
    Check(NavLinkKind(0, 16, nullptr) == kNavSeen && NavLinkKind(0, 15, nullptr) == -1, "a seen link; no link");
    count = NavRoute(Spot{0.0f, 0.0f, 1.0f}, Spot{10.0f, 0.0f, 1.0f}, NavCosts{}, route, 64);
    Check(count > 0 && route[count - 1] == 15 && route[count - 2] == 4, "a route over the wall ends with the vault");
    count = NavRoute(Spot{8.0f, 4.0f, 1.0f}, Spot{0.0f, -4.5f, 4.0f}, NavCosts{}, route, 64);
    Check(count > 0 && route[count - 1] == 16 && route[count - 2] == 0, "a route up the stair");
    Check(NavRoute(Spot{0.0f, 0.0f, 1.0f}, Spot{20.0f, 20.0f, 1.0f}, NavCosts{}, route, 64) == 0, "no route to a part of the level joined to nothing");
    Check(NavRoute(Spot{4.0f, 0.0f, 1.0f}, Spot{4.0f, -1.0f, 3.5f}, NavCosts{}, route, 64) == 0, "no route up a seen link no bot can climb");
    // The first points only, when the route is longer than asked.
    count = NavRoute(Spot{8.0f, 4.0f, 1.0f}, Spot{0.0f, -4.5f, 4.0f}, NavCosts{}, route, 3);
    Check(count == 3 && route[0] == 14, "a long route gives its first points");

    // The way search: everything within 4.1 m of way from the south-west corner, nearest first.
    int reach[32];
    float way[32];
    const int reached = NavReach(0, 4.1f, reach, way, 32);
    Check(reached == 6 && reach[0] == 0 && way[0] == 0.0f, "six points within 4 m of way (the stair counts 5 m)");
    Check(way[reached - 1] <= 4.1f && way[1] <= way[reached - 1], "... nearest first");
    int back[8];
    Check(NavReachWay(2, back, 8) == 3 && back[0] == 0 && back[1] == 1 && back[2] == 2, "the way the search went to a point it reached");
    Check(NavReachWay(2, back, 2) == 2 && back[0] == 0 && back[1] == 1, "... its first points when longer");
    Check(NavReachWay(16, back, 8) == 0, "no way to a point the search did not reach");
    NavRoute(Spot{0.0f, 0.0f, 1.0f}, Spot{8.0f, 0.0f, 1.0f}, NavCosts{}, route, 64);
    Check(NavReachWay(2, back, 8) == 0, "no way once another search has run");

    // A broken file is refused and leaves no data behind.
    std::vector<uint8_t> broken = Encode(Layout(), 98);
    broken.resize(broken.size() - 3);
    Write("kexnavtest/level98.nav", broken);
    Check(!NavOpen(folder, 98, why) && !NavReady() && std::strstr(why, "does not fit"), "a cut file is refused");
    Write("kexnavtest/level97.nav", Encode(Layout(), 96));
    Check(!NavOpen(folder, 97, why) && !NavReady(), "a file of another level is refused");
    Check(!NavOpen(folder, 95, why) && std::strstr(why, "no nav data"), "no file: no nav data");
    Check(NavRoute(Spot{}, Spot{1, 1, 1}, NavCosts{}, route, 64) == 0, "no routes without data");

    std::printf(g_failed ? "nav test: %d check(s) failed\n" : "nav test passed\n", g_failed);
    return g_failed ? 1 : 0;
}
