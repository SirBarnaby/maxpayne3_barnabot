// Native test of the walk map: g++ -std=c++20 -I.. walkmap_test.cpp ../walkmap.cpp (file functions mapped below),
// run in a folder that holds a kexwalktest/ folder (test/run.sh makes one).
#include <cassert>
#include <cstdio>
#include "../walkmap.h"
using namespace kex;
int main() {
    remove("kexwalktest/level7.txt");  // a file left by an earlier run would be loaded
    WalkMapOpen(L"kexwalktest/", 7);
    unsigned long now = 1000;
    // walker 0 walks an L: east 20 m, then north 20 m
    for (float x = 0; x <= 20; x += 0.5f, now += 100) WalkMapWalked(0, {x, 0, 0}, now);
    for (float y = 0; y <= 20; y += 0.5f, now += 100) WalkMapWalked(0, {20, y, 0}, now);
    // walker 1 walks a separate island far away
    for (float x = 100; x <= 110; x += 0.5f, now += 100) WalkMapWalked(1, {x, 50, 0}, now);
    printf("points %d links %d\n", WalkMapPoints(), WalkMapLinks());
    int route[64];
    int n = WalkMapRoute(-1, {0.3f, 0.2f, 0}, -1, {20.2f, 19.6f, 0}, route, 64);
    printf("route %d:", n);
    float len = 0;
    for (int i = 0; i < n; ++i) { Spot s = WalkMapSpot(route[i]); printf(" (%.0f,%.0f)", s.x, s.y); if (i) len += Between(s, WalkMapSpot(route[i-1])); }
    printf("\nlength %.1f\n", len);
    assert(n > 15 && len > 38 && len < 42);
    // no way to the island: the route leads as near as can be got, the end of the L
    n = WalkMapRoute(-1, {0, 0, 0}, -1, {105, 50, 0}, route, 64);
    assert(n > 15 && WalkMapSpot(route[n - 1]).x <= 20.5f && WalkMapSpot(route[n - 1]).y >= 19.0f);
    assert(WalkMapRoute(-1, {0, 0, 5}, -1, {20, 20, 0}, route, 64) == 0);   // another floor
    // a short cut walked later makes the route shorter
    for (float t = 0; t <= 1.0f; t += 0.02f, now += 100) WalkMapWalked(2, {t * 20, t * 20, 0}, now);
    n = WalkMapRoute(-1, {0.3f, 0.2f, 0}, -1, {20.2f, 19.6f, 0}, route, 64);
    len = 0;
    for (int i = 1; i < n; ++i) len += Between(WalkMapSpot(route[i]), WalkMapSpot(route[i-1]));
    printf("after the short cut: %d points, length %.1f\n", n, len);
    assert(len < 30);
    // unlink the middle of the short cut: back to the long way
    WalkMapUnlink(route[n / 2], route[n / 2 + 1]);
    n = WalkMapRoute(-1, {0.3f, 0.2f, 0}, -1, {20.2f, 19.6f, 0}, route, 64);
    len = 0;
    for (int i = 1; i < n; ++i) len += Between(WalkMapSpot(route[i]), WalkMapSpot(route[i-1]));
    printf("after the unlink: %d points, length %.1f\n", n, len);
    assert(len > 38);
    // a teleport does not make a link
    WalkMapWalked(3, {0, 0, 0}, now); now += 100; WalkMapWalked(3, {105, 50, 0}, now);
    n = WalkMapRoute(-1, {0, 0, 0}, -1, {105, 50, 0}, route, 64);
    assert(n > 0 && WalkMapSpot(route[n - 1]).x <= 20.5f);  // (still only as near as can be got)
    // a walker's own trail is where its route starts, even when another point is nearer
    for (float x = 0; x <= 6; x += 0.5f, now += 100) WalkMapWalked(4, {x, -1.6f, 0}, now);   // a second lane beside the first
    n = WalkMapRoute(4, {6, -1.6f, 0}, -1, {0, -1.6f, 0}, route, 64);
    assert(n >= 3 && WalkMapSpot(route[0]).y < -1.0f);
    // links by sight: walker 5 walks a lane 3 m beside the first one; its points see the first lane's points
    for (float x = 0; x <= 8; x += 0.5f, now += 100) {
        WalkMapWalked(5, {x, 3, 0}, now);
        int near[3];
        int count = WalkMapSightCandidates(5, {x, 3, 0}, near, 3);
        for (int i = 0; i < count; ++i) WalkMapSightLink(5, near[i]);
    }
    n = WalkMapRoute(-1, {8, 3, 0}, -1, {8, 0, 0}, route, 64);
    printf("across by sight: %d points\n", n);
    assert(n == 2);
    assert(WalkMapLinkSeen(route[0], route[1]) && WalkMapSeenLinks() > 0);
    {   // a route prefers walked links: from the end of one lane to the start of the other it changes lane once
        int r[64]; int m = WalkMapRoute(-1, {8, 3, 0}, -1, {0, 0, 0}, r, 64); int seen = 0;
        for (int i = 1; i < m; ++i) seen += WalkMapLinkSeen(r[i - 1], r[i]);
        printf("lane change: %d points, %d seen link(s)\n", m, seen);
        assert(seen <= 1);
    }
    // walking a seen link makes it an ordinary one
    WalkMapWalked(6, WalkMapSpot(route[0]), now); now += 100; WalkMapWalked(6, WalkMapSpot(route[1]), now); now += 100;
    assert(!WalkMapLinkSeen(route[0], route[1]) && !WalkMapLinkSeen(route[1], route[0]));
    // a sight link that could not be walked is not made again
    WalkMapUnlink(route[0], route[1]);
    { int near[8]; int count = WalkMapSightCandidates(5, {8, 3, 0}, near, 8); for (int i = 0; i < count; ++i) assert(near[i] != route[1]); }
    {   // a seen link that cannot be walked takes its neighbours along: the seen links that leave the same point the
        // same way (glass, a railing: what blocks one blocks the others). Two lanes 2.2 m apart, each point of the
        // second sees up to three points of the first.
        for (float x = 30; x <= 40; x += 0.5f, now += 100) WalkMapWalked(7, {x, 10, 0}, now);
        for (float x = 30; x <= 40; x += 0.5f, now += 100) {
            WalkMapWalked(8, {x, 12.2f, 0}, now);
            int near[8];
            int count = WalkMapSightCandidates(8, {x, 12.2f, 0}, near, 8);
            for (int k = 0; k < count; ++k) WalkMapSightLink(8, near[k]);
        }
        int r[64]; int m = WalkMapRoute(-1, {34, 12.2f, 0}, -1, {34, 10, 0}, r, 64);
        int before = WalkMapSeenLinks();
        setvbuf(stdout, nullptr, _IONBF, 0);
        printf("glass: route of %d point(s), %d seen link(s) in the map\n", m, before);
        assert(m == 2 && WalkMapLinkSeen(r[0], r[1]));
        WalkMapUnlink(r[0], r[1]);
        printf("glass: %d seen link(s) after one could not be walked\n", WalkMapSeenLinks());
        assert(WalkMapSeenLinks() <= before - 3);
        // the lanes themselves (walked links) are untouched
        assert(WalkMapRoute(-1, {30, 12.2f, 0}, -1, {40, 12.2f, 0}, r, 64) >= 5);
        assert(WalkMapRoute(-1, {30, 10, 0}, -1, {40, 10, 0}, r, 64) >= 5);
    }
    {   // a bend inside one step's length gets a point of its own: round a door frame 1.4 m east, then north. The
        // straight line from the start to the far side would lead through the frame.
        for (float x = 0; x <= 1.4f; x += 0.2f, now += 100) WalkMapWalked(9, {200 + x, 0, 0}, now);
        for (float y = 0.2f; y <= 6; y += 0.2f, now += 100) WalkMapWalked(9, {201.4f, y, 0}, now);
        int r[64]; int m = WalkMapRoute(-1, {200, 0, 0}, -1, {201.4f, 6, 0}, r, 64);
        float worst = 0;
        for (int i = 0; i + 1 < m; ++i) {
            // how far the route's straight lines come from the frame's corner at (200.4, 1.0): they must go round it
            const Spot a = WalkMapSpot(r[i]), b = WalkMapSpot(r[i + 1]);
            for (float t = 0; t <= 1.0f; t += 0.05f) {
                const float x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t;
                const float off = x < 201.4f ? y : 0;   // west of the door's line the walker was never north of y 0
                if (off > worst) worst = off;
            }
        }
        printf("door frame: route of %d point(s), cuts the corner by %.2f m\n", m, worst);
        assert(m >= 4 && worst <= 0.45f);
    }
    {   // what a fighter can reach from where it stands: only along walked links, the nearest by way first, and
        // the way to each. From the door frame's start: the corner comes before the far side of the door.
        int reach[16], way[8];
        const int reached = WalkMapReach(-1, {200, 0, 0}, 7.0f, reach, 16);
        assert(reached >= 3);
        float before = 0;
        for (int i = 0; i < reached; ++i) {
            const int count = WalkMapWayTo(reach[i], way, 8);
            assert(count >= 2 && way[count - 1] == reach[i]);
            float length = 0;
            for (int k = 0; k + 1 < count; ++k) {
                assert(WalkMapLinked(way[k], way[k + 1]) && !WalkMapLinkSeen(way[k], way[k + 1]));
                length += Between(WalkMapSpot(way[k]), WalkMapSpot(way[k + 1]));
            }
            assert(length <= 7.0f && length >= before - 0.001f);
            before = length;
        }
        const Spot far = WalkMapSpot(reach[reached - 1]);
        printf("reach: %d point(s) within 7 m of way from the door frame's start, the farthest at (%.1f, %.1f) after %.1f m\n", reached, far.x, far.y, before);
        assert(far.y > 2.0f && far.x > 201.0f);
        // a way with more points than asked for is not given, and none after another search
        assert(WalkMapWayTo(reach[reached - 1], way, 2) == 0);
        int r[8];
        WalkMapRoute(-1, {200, 0, 0}, -1, {201.4f, 6, 0}, r, 8);
        assert(WalkMapWayTo(reach[0], way, 8) == 0);
        // across the glass (seen links only) nothing is reached: from one lane only that lane's points
        const int lane = WalkMapReach(-1, {34, 12.2f, 0}, 4.0f, reach, 16);
        for (int i = 0; i < lane; ++i) assert(WalkMapSpot(reach[i]).y > 11.0f);
        printf("reach: %d point(s) from the lane beside the glass, none beyond it\n", lane);
        assert(lane >= 2);
    }
    // save, load, same answers
    int points = WalkMapPoints(), links = WalkMapLinks();
    WalkMapSave();
    WalkMapOpen(L"kexwalktest/", 7);
    printf("reloaded: points %d links %d\n", WalkMapPoints(), WalkMapLinks());
    assert(WalkMapPoints() == points && WalkMapLinks() == links);
    n = WalkMapRoute(-1, {0.3f, 0.2f, 0}, -1, {20.2f, 19.6f, 0}, route, 8);
    assert(n == 8);
    // A map shipped with the mod ("ready" folder): read while there is no file of the player's own (on Linux the
    // Windows path's backslash is part of the file's name), and learning writes the player's own file only.
    rename("kexwalktest/level7.txt", "kexwalktest/ready\\level7.txt");
    remove("kexwalktest/level7.txt.nonav");
    if (FILE* note = fopen("kexwalktest/ready\\level7.txt.nonav", "wb")) fclose(note);
    WalkMapOpen(L"kexwalktest/", 7);
    assert(WalkMapFromReady() && WalkMapPoints() == points && WalkMapLinks() == links && WalkMapNoNavMesh());
    WalkMapSave();  // nothing learned yet: no file of its own
    assert(!fopen("kexwalktest/level7.txt", "rb"));
    for (float x = 300; x <= 310; x += 0.5f, now += 100) WalkMapWalked(3, {x, 300, 0}, now);
    WalkMapSave();
    WalkMapOpen(L"kexwalktest/", 7);
    assert(!WalkMapFromReady() && WalkMapPoints() > points);
    printf("ready map: read while there was no own file (%d point(s)), the own file has %d\n", points, WalkMapPoints());
    remove("kexwalktest/ready\\level7.txt");
    remove("kexwalktest/ready\\level7.txt.nonav");
    remove("kexwalktest/level7.txt");
    puts("ok");
}
