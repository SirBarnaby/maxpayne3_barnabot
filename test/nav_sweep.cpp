// Route sweep over real nav data (bot rework M1, "done means"): for each level file in a folder, 500 random trips
// between points of the data, each routed twice: the shortest way (no cost for open ground) and the calm way (the bots'
// default costs). Prints how many trips found a way, how much longer the calm way is (median), how much of the
// shortest way's open ground the calm way still crosses, and what a route costs in time.
//
// Build and run (no game needed):
//   g++ -std=c++20 -O2 -I.. -include wshim.h -o /tmp/nav_sweep nav_sweep.cpp ../nav.cpp ../walkmap.cpp
//   /tmp/nav_sweep <folder with level<N>.nav, ending in a slash> <level>...
// (NAV_OPEN=<cost> in the environment tries another cost for open ground on the calm way.)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <vector>

#include "nav.h"

using namespace kex;

namespace {

const int kTrips = 500;
const int kMostPoints = 8192;

struct Way {
    float length = 0;  // metres along the route
    float open = 0;    // metres weighted by how open each point is
    float tight = 0;   // metres along links that run beside a wall (NavLinkRoom under 0.5 m)
};

Way Measure(const int* route, int count) {
    Way way;
    for (int i = 1; i < count; ++i) {
        const Spot a = NavSpot(route[i - 1]), b = NavSpot(route[i]);
        const float step = Between(a, b);
        way.length += step;
        way.open += step * NavOpenness(route[i]);
        const float room = NavLinkRoom(route[i - 1], route[i]);
        if (room >= 0 && room < 0.5f) way.tight += step;
    }
    return way;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: nav_sweep <folder/> <level>...\n");
        return 2;
    }
    wchar_t folder[400];
    std::mbstowcs(folder, argv[1], 400);
    static int route[kMostPoints];
    int failed = 0;
    for (int arg = 2; arg < argc; ++arg) {
        const int level = std::atoi(argv[arg]);
        char why[120];
        if (!NavOpen(folder, level, why)) {
            std::printf("level %d: %s\n", level, why);
            ++failed;
            continue;
        }
        unsigned seed = 12345u + (unsigned)level;
        auto next = [&]() {
            seed = seed * 1103515245u + 12345u;
            return (int)((seed >> 8) % (unsigned)NavPoints());
        };
        int found = 0, tried = 0;
        std::vector<float> longer;
        double openShortest = 0, openCalm = 0, msShortest = 0, msCalm = 0, worstMs = 0, tightCalm = 0, lengthCalm = 0;
        for (int t = 0; t < kTrips; ++t) {
            const int a = next(), b = next();
            if (a == b) continue;
            ++tried;
            NavCosts shortest;
            shortest.open = 0;
            auto t0 = std::chrono::steady_clock::now();
            const int n0 = NavRoute(NavSpot(a), NavSpot(b), shortest, route, kMostPoints);
            auto t1 = std::chrono::steady_clock::now();
            if (n0 <= 0) continue;
            const Way w0 = Measure(route, n0);
            NavCosts calm;
            if (const char* open = std::getenv("NAV_OPEN")) calm.open = (float)std::atof(open);  // (to try other costs)
            if (const char* tight = std::getenv("NAV_TIGHT")) calm.tight = (float)std::atof(tight);
            const int n1 = NavRoute(NavSpot(a), NavSpot(b), calm, route, kMostPoints);
            auto t2 = std::chrono::steady_clock::now();
            if (n1 <= 0) continue;
            ++found;
            const Way w1 = Measure(route, n1);
            const double ms0 = std::chrono::duration<double, std::milli>(t1 - t0).count(), ms1 = std::chrono::duration<double, std::milli>(t2 - t1).count();
            msShortest += ms0, msCalm += ms1, worstMs = std::max(worstMs, std::max(ms0, ms1));
            if (w0.length > 1.0f) longer.push_back(w1.length / w0.length);
            openShortest += w0.open, openCalm += w1.open;
            tightCalm += w1.tight, lengthCalm += w1.length;
        }
        std::sort(longer.begin(), longer.end());
        const float median = longer.empty() ? 0.0f : longer[longer.size() / 2];
        std::printf("level %d: %d points; %d of %d trips found a way (%.1f%%); the calm way is %.2f times as long (median), crosses %.0f%% of the "
                    "shortest way's open ground, %.0f%% of it beside a wall; a route takes %.3f ms (shortest) and %.3f ms (calm) on average, %.2f ms at most\n",
                    level, NavPoints(), found, tried, tried ? 100.0 * found / tried : 0.0, median, openShortest > 0 ? 100.0 * openCalm / openShortest : 0.0,
                    lengthCalm > 0 ? 100.0 * tightCalm / lengthCalm : 0.0, found ? msShortest / found : 0.0, found ? msCalm / found : 0.0, worstMs);
        if (found * 100 < tried * 99) ++failed;
    }
    NavClose();
    return failed ? 1 : 0;
}
