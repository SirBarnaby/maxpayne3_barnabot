// Max Payne 3 KEX: the bots' nav data (bot rework, milestone M1).
//
// Built in the cloud from level surveys (tools/nav_build.py) and shipped as plugins\nav\level<N>.nav: points on a 2 m
// grid of every floor fighters reach, joined by walk links, vault links (over a waist-high wall, with the place the
// vault crosses) and links fighters were seen to walk that the survey cannot tell (stairs, drops). For each point and
// 16 directions the table holds how far a standing and a crouching body there sees, which is how far it can be seen
// from: open ground, cover and who can see a place are looked up instead of asked of the game. Pure data, no game
// calls; a level without the file keeps the walk map (walkmap.h).
#pragma once
#include <cstdint>

#include "walkmap.h"

namespace kex {

// Point flags and link kinds, as tools/nav_build.py writes them.
const uint16_t kNavStand = 0x1, kNavCover = 0x2, kNavVault = 0x4, kNavEdge = 0x8;
enum NavKind { kNavWalk = 0, kNavVaultLink = 1, kNavSeen = 2 };
const int kNavDirections = 16;
const float kNavBody = 1.0f;  // a body's place stands this high over its floor (as walk map spots)
// A climb onto a ledge (squad.cpp Vault): from kVaultUpLeast to kVaultUp higher, at most kVaultReach off. Routes leave
// out seen links that rise more than a climb takes (nav.cpp SeenSteep).
const float kVaultUpLeast = 0.5f, kVaultUp = 1.4f, kVaultReach = 1.6f;

// Reads the nav data of a level from `folder` (a path ending in a backslash). False when there is none (or it is
// broken: the reason is in `why`, at most 120 characters); the data of the last level is let go either way.
bool NavOpen(const wchar_t* folder, int level, char* why);
void NavClose();
bool NavReady();
int NavPoints();
int NavLinks();

// A point's place (the body's place over its floor), its flags, and how open it is (the part of the 16
// directions in which a standing body there sees 20 m or more: a big open place is near 1).
Spot NavSpot(int point);
uint16_t NavFlags(int point);
float NavOpenness(int point);
// How far a standing or crouching body at the point sees, and is seen from, in a direction (metres).
float NavSight(int point, int direction, bool crouching);
// The direction (0 to 15) of a heading (degrees, the game's: 0 is +y, 90 is -x), and of the way from one place to another.
int NavDirection(float heading);
int NavDirectionTo(const Spot& from, const Spot& to);
// Whether a body at the point (crouching or not) is in the open toward `from`: the table sees that far that way, on
// about the same floor.
bool NavSeenFrom(int point, const Spot& from, bool crouching);

// The point a body at `at` stands at or nearest to on its floor, no more than `within` m off on the flat; -1 none.
int NavPointAt(const Spot& at, float within);

// What a route pays besides its length (metres). Open ground and places a threat sees cost per metre walked there.
struct NavCosts {
    float open = 3.0f;              // times the openness of the place (route sweep 2026-12-03: ways 1% longer, a tenth less open ground)
    float seen = 3.0f;              // when one of the threats sees the place
    float vault = 1.0f;             // a vault, on top of its length (the time it takes; players vault freely); below 0: no vaults
    float guessed = 1.0f;           // a link fighters walked that the survey cannot tell, times its length
    float tight = 1.0f;             // a link that runs beside a wall (its room), per metre; a third of it with a little more room
    float stopped = 8.0f;           // each time a bot could not get along the link, this match or before (NavStopped; at most 3)
    const Spot* threats = nullptr;  // where enemies are known or thought to be
    int threatCount = 0;
    unsigned long now = 0;          // for links left out a while (NavShut)
    bool shutToo = false;           // those links count all the same (a last try for a way)
};

// The cheapest way from the point at `from` to the point at `to` (nearest points when off the data): point numbers into
// `out`, the first `most` of them when longer. 0 when either end is not on the data or no way joins them.
int NavRoute(const Spot& from, const Spot& to, const NavCosts& costs, int* out, int most);
// The link from one point to the next: its kind, -1 when there is none; for a vault the place it crosses (`via`).
int NavLinkKind(int a, int b, Spot* via);
// How far a body walking the straight line of the link from one point to the next is from the nearest wall or drop, at
// the narrowest (m, from the survey; nav_room.py). Below 0: not known (no link, a link fighters were seen to walk, or
// nav data from before 2026-12-05).
float NavLinkRoom(int a, int b);
// A bot could not get along the link: it is left out of routes, both ways, for this long (four times as long when it was
// left out once before this match, sixteen times after that). Returns how long it is out from now; a link out already
// keeps its time.
unsigned long NavShut(int a, int b, unsigned long now, unsigned long forMs);
bool NavShutNow(int a, int b, unsigned long now);
// A bot was stopped on the link (it steps aside the first time, the link is left out a while the next): both ways cost
// NavCosts::stopped more in routes, for each such stop up to three, from now on and in later matches on the level (the
// stops file NavStopsOpen reads and NavStopsSave writes; NavClose saves it). What the survey cannot see, a fence or a
// prop, stops bots at the same link match after match (q01-q15: one link on level 40 in 5 of 11 drill runs).
void NavStopped(int a, int b);
// The level's stops file in `folder` (level<N>.stops), after NavOpen: how many links it had stops for.
int NavStopsOpen(const wchar_t* folder, int level);
void NavStopsSave();
// Leaves out as NavShut every link whose line passes within `within` m of `at` (on the flat, on the floor of a body
// there): what stopped a bot at a place stops a route along any of them. Returns how many links it left out (both ways
// count once).
int NavShutNear(const Spot& at, float within, unsigned long now, unsigned long forMs);

// How far along the links the points are from `from` (at most `within` m of way): up to `most` points into `out`,
// nearest first, and their way lengths into `way` (may be null). For a place to go to in a fight or to hold. `walking`:
// on foot only, no vault links and none shut at `now` (the game's own moves cannot vault).
int NavReach(int from, float within, int* out, float* way, int most, bool walking = false, unsigned long now = 0);
// The way the last NavReach went to `point`, one of the points it gave: point numbers from where it started, the first
// `most` of them when longer, into `out`. 0 when another search has run since or that one did not reach the point.
int NavReachWay(int point, int* out, int most);

}  // namespace kex
