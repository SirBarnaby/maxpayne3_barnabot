// Max Payne 3 KEX stand-in game: the world, and the game's commands the logic library calls (command.h CallCommand).
//
// Bodies stand, walk their tasks at a pace's speed, turn, aim and shoot. A clear line runs between two bodies when
// they are within World::seeFar and the level's nav sight table, read from both ends, covers the distance between
// them (ClearLine): its walls, roughly. A bullet (SHOOT_SINGLE_BULLET) hits the first body whose upright cylinder it
// passes through (Bullet) and takes the damage it carries; below 100 health a body is dead, as in the game
// (squad.cpp kHealthNone).
// Commands the world does not answer return zeros and are counted (main.cpp prints the most called).
#include <cmath>
#include <cstring>

#include "bridge.h"
#include "command.h"
#include "worldprobe.h"
#include "gangwars.h"
#include "log.h"
#include "nav.h"
#include "sim.h"

namespace sim {
namespace {
#include "hashes.inc"

const float kPi = 3.14159265f;
float Rad(float deg) { return deg * kPi / 180.0f; }
// The game's heading: 0 faces +y, and it grows turning left (toward -x).
float HeadingTo(float dx, float dy) {
    float h = std::atan2(-dx, dy) * 180.0f / kPi;
    return h < 0 ? h + 360.0f : h;
}
float PaceSpeed(float pace) { return pace <= 1.0f ? 1.3f : pace <= 2.0f ? 2.8f : pace <= 3.0f ? 4.4f : 6.0f; }
float F(const uint32_t* s, int i) {
    float v;
    memcpy(&v, &s[i], 4);
    return v;
}
}  // namespace

World g_world;

Body* BodyOf(uint32_t handle) {
    auto it = g_world.bodies.find(handle);
    return it == g_world.bodies.end() ? nullptr : &it->second;
}

bool Dead(const Body& b) { return !b.exists || (b.health < 100 && !b.undying); }

// How far the nav sight table sees from a point toward a place: the most of the direction and its two neighbours (the
// table looks along 16 headings only), or -1 for no point there.
float TableSight(const kex::Spot& from, const kex::Spot& to, bool low) {
    const int point = kex::NavPointAt(from, 4.0f);
    if (point < 0) return -1.0f;
    const int direction = kex::NavDirectionTo(from, to);
    float most = 0.0f;
    for (int k = -1; k <= 1; ++k) most = std::max(most, kex::NavSight(point, direction + k, low));
    return most;
}

// The line is clear when what the two ends' sight tables see toward each other covers the distance between them. Of
// the lab's lines the game's own test called clear (r575c/r576c traces, lof 1), this calls 91% clear; the one end's
// table alone called 35%, and the stand-in's fights came to 5 m.
bool ClearLine(const Body& from, float x, float y, float z, bool lowTarget) {
    const float dx = x - from.x, dy = y - from.y, dz = z - from.z;
    const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (d > g_world.seeFar) return false;
    if (!kex::NavReady() || d < 2.0f) return true;
    const kex::Spot a{from.x, from.y, from.z}, b{x, y, z};
    const float fromA = TableSight(a, b, false), fromB = TableSight(b, a, lowTarget);
    if (fromA < 0 || fromB < 0) return true;
    return fromA + fromB >= d - 1.5f;
}

void Respawn(Body& body) {
    const size_t n = g_world.spawns.size() / 3;
    const size_t at = n ? std::uniform_int_distribution<size_t>(0, n - 1)(g_random) : 0;
    body.x = n ? g_world.spawns[at * 3] : 0, body.y = n ? g_world.spawns[at * 3 + 1] : 0, body.z = n ? g_world.spawns[at * 3 + 2] : 0;
    body.health = 300, body.armour = 0, body.exists = true, body.task = Body::kNone, body.speed = 0, body.diedAt = 0;
    body.heading = (float)std::uniform_int_distribution<int>(0, 359)(g_random);
}

void Damage(Body& hit, int damage, uint32_t by) {
    if (Dead(hit) || hit.invincible || hit.undying) return;
    const int stopped = std::min(hit.armour, damage);  // (armour takes a bullet's damage first, as the game's does)
    hit.armour -= stopped;
    hit.health -= damage - stopped;
    hit.lastDamagedBy = by;
    // (Word undying: the first bot body to fall stands at health 0 and does not die, as the game left d003's Quinn.)
    static bool undyingDone = false;
    if (hit.health < 100 && !undyingDone && g_words.count("undying") && hit.slot != 0) {
        undyingDone = true;
        hit.health = 0, hit.undying = true, hit.task = Body::kNone, hit.speed = 0;
        kex::Log("sim: %s goes down and does not die (undying)", hit.name.c_str());
        return;
    }
    if (hit.health < 100) {
        hit.health = 0, hit.diedAt = g_now ? g_now : 1, hit.task = Body::kNone, hit.speed = 0, ++hit.deaths;
        if (Body* killer = BodyOf(by)) ++killer->kills;
        kex::Log("sim: %s is killed by %s", hit.name.c_str(), BodyOf(by) ? BodyOf(by)->name.c_str() : "someone");
    }
}

// The gun's line (worldprobe.h LineProbe, which the logic asks before a shot): stricter than the sight test, as the
// game's probe meets the props, railings and glass its sight test looks past. The line is clear when one end's sight
// table alone reaches the other end. (So bots give up a blocked line about as often as r575c/r576c's: 10-14 a match.)
bool GunLine(const float* from, const float* to) {
    const kex::Spot a{from[0], from[1], from[2]}, b{to[0], to[1], to[2]};
    const float flat = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
    if (!kex::NavReady() || flat < 2.0f) return true;
    const float fromA = TableSight(a, b, false), fromB = TableSight(b, a, false);
    return fromA < 0 || fromB < 0 || std::max(fromA, fromB) >= flat - 1.5f;
}

// A bullet from one point to another: the first living body whose upright cylinder it passes through (kBodyRadius
// round the body's place, from its feet to the top of its head), the shooter left out. (A 0.5 m ball round the chest
// took 2.4 times the lab's hits a shot: the aim model's misses at 20-40 m are under half a metre.)
const float kBodyRadius = 0.25f, kFeetBelow = 1.0f, kHeadAbove = 0.75f, kDuckedHeadAbove = 0.15f;
void Bullet(const float* from, const float* to, int damage, uint32_t shooter) {
    const float lx = to[0] - from[0], ly = to[1] - from[1], lz = to[2] - from[2];
    const float flat2 = lx * lx + ly * ly;
    if (flat2 < 0.01f) return;
    Body* best = nullptr;
    float bestT = 2.0f;
    for (auto& [handle, b] : g_world.bodies) {
        if (handle == shooter || handle == g_world.human || Dead(b)) continue;
        // (Where the line comes nearest the body's upright axis on the flat, and how high it is there.)
        const float t = ((b.x - from[0]) * lx + (b.y - from[1]) * ly) / flat2;
        if (t < 0 || t > 1) continue;
        const float px = from[0] + lx * t - b.x, py = from[1] + ly * t - b.y, z = from[2] + lz * t;
        if (px * px + py * py > kBodyRadius * kBodyRadius) continue;
        if (z < b.z - kFeetBelow || z > b.z + (b.ducking ? kDuckedHeadAbove : kHeadAbove)) continue;
        if (t < bestT) best = &b, bestT = t;
    }
    if (Body* s = BodyOf(shooter)) s->shotAt = g_now ? g_now : 1;
    if (best) {
        const Body* s = BodyOf(shooter);
        if (!s || ClearLine(*s, best->x, best->y, best->z + 0.4f, best->ducking)) Damage(*best, damage, shooter);
    }
}

// How fast a lab body turns and changes speed (r575c/r576c traces, 100 ms apart: 99% of turns under 460-500 degrees
// a second; speed changes 6.5 m/s a second at the 90th percentile).
const float kTurnSpeed = 480.0f, kSpeedChange = 8.0f;

void WorldFrame(float dt) {
    for (auto& [handle, b] : g_world.bodies) {
        if (Dead(b) || b.frozen) {
            b.speed = 0;
            continue;
        }
        const Body* aim = b.aimAt ? BodyOf(b.aimAt) : nullptr;
        float goX = b.tx, goY = b.ty;
        bool moving = b.task == Body::kGo || b.task == Body::kRoute;
        if (b.task == Body::kRoute) {
            if (b.routeAt * 3 + 2 >= b.route.size()) moving = false, b.task = Body::kNone;
            else goX = b.route[b.routeAt * 3], goY = b.route[b.routeAt * 3 + 1];
        }
        float face = b.heading;  // (the way it wants to face: its walk, or the one it aims at)
        if (moving) {
            const float dx = goX - b.x, dy = goY - b.y, d = std::sqrt(dx * dx + dy * dy);
            // (Speed comes up to the pace's, and down to it, at most kSpeedChange m/s a second: the lab's bodies.)
            const float want = PaceSpeed(b.pace) * (b.ducking ? 0.5f : 1.0f);
            b.speed = b.speed < want ? std::min(want, b.speed + kSpeedChange * dt) : std::max(want, b.speed - kSpeedChange * dt);
            const float step = b.speed * dt;
            if (d <= std::max(0.3f, step)) {
                b.x = goX, b.y = goY;
                if (b.task == Body::kRoute) ++b.routeAt;
                else b.task = aim ? Body::kAim : Body::kNone, b.speed = 0;
            } else {
                b.x += dx / d * step, b.y += dy / d * step;
                if (!aim) face = HeadingTo(dx, dy);
            }
            if (kex::NavReady()) {  // (feet on the floor of the nearest nav point)
                const int p = kex::NavPointAt(kex::Spot{b.x, b.y, b.z}, 3.0f);
                if (p >= 0) b.z = kex::NavSpot(p).z - kex::kNavBody + 1.0f;
            }
        } else {
            b.speed = 0;
        }
        if (aim && !Dead(*aim)) face = HeadingTo(aim->x - b.x, aim->y - b.y);
        // (A body turns at most kTurnSpeed degrees a second.)
        const float off = std::remainder(face - b.heading, 360.0f), most = kTurnSpeed * dt;
        b.heading = std::fmod(b.heading + std::max(-most, std::min(most, off)) + 360.0f, 360.0f);
    }
    for (auto& [handle, b] : g_world.bodies) {  // (a death takes the body away after a while, the bridge brings it back)
        if (b.exists && b.diedAt && g_now - b.diedAt > 6000 && handle != g_world.human) b.exists = false;
    }
}

}  // namespace sim

namespace kex {
using sim::Body;
using sim::BodyOf;
using sim::g_world;

CommandResult CallCommand(void*, uint32_t hash, const uint32_t* s, int count) {
    using namespace sim;
    CommandResult r;
    r.ok = true;
    auto put = [&r](int i, float v) { memcpy(&r.slot[i], &v, 4); };
    auto putInt = [&r](int v) { r.slot[0] = (uint32_t)v; };
    Body* b = count > 0 ? BodyOf(s[0]) : nullptr;
    switch (hash) {
        case kDoesPedExist: putInt(b && b->exists); break;
        case kIsPedDead: putInt(!b || sim::Dead(*b)); break;
        case kGetPedHealth: putInt(b ? b->health : 0); break;
        case kGetPedMaxHealth: putInt(300); break;
        // The match's settings as the lab's matches have them (r575c: "health regeneration option 1, aiming option 0").
        case kLobbyGetOptionValue: putInt(count > 1 && s[1] == 3 ? 1 : 0); break;
        case kSetPedHealth:
            if (b) b->health = (int)s[1];
            break;
        case kGetPedArmour: putInt(b ? b->armour : 0); break;
        case kAddArmourToPed: if (b) b->armour += (int)s[1]; break;
        case kGetPedCoords:
            if (b) put(0, b->x), put(1, b->y), put(2, b->z);
            break;
        case kSetPedCoordsNoOffset:
            if (b) b->x = F(s, 1), b->y = F(s, 2), b->z = F(s, 3);
            break;
        case kGetPedHeading: put(0, b ? b->heading : 0.0f); break;
        case kSetPedHeading: if (b) b->heading = F(s, 1); break;
        case kGetPedSpeed: put(0, b ? b->speed : 0.0f); break;
        case kGetOffsetFromPed:
            if (b) {
                const float h = Rad(b->heading), ox = F(s, 1), oy = F(s, 2);
                put(0, b->x + ox * std::cos(h) - oy * std::sin(h)), put(1, b->y + ox * std::sin(h) + oy * std::cos(h)), put(2, b->z + F(s, 3));
            }
            break;
        case kGetPedBoneCoords:
            if (b) put(0, b->x), put(1, b->y), put(2, b->z + (b->ducking ? 0.3f : 0.6f));
            break;
        case kHasPedClearLosToPed: {
            const Body* other = count > 1 ? BodyOf(s[1]) : nullptr;
            putInt(b && other && !sim::Dead(*b) && !sim::Dead(*other) && sim::ClearLine(*b, other->x, other->y, other->z, other->ducking));
            break;
        }
        case kHasPedClearLosToSphere: putInt(b && sim::ClearLine(*b, F(s, 1), F(s, 2), F(s, 3), false)); break;
        case kIsPedShooting: putInt(b && b->shotAt && g_now - b->shotAt < 400); break;
        case kIsPedDucking: putInt(b && b->ducking); break;
        case kSetPedDucking: if (b) b->ducking = s[1] != 0; break;
        case kFreezePedPosition: if (b) b->frozen = s[1] != 0; break;
        case kSetPedInvincible: if (b) b->invincible = s[1] != 0; break;
        case kHasPedBeenDamagedByPed: putInt(b && count > 1 && b->lastDamagedBy == s[1]); break;
        case kGetPlayerId: putInt(0); break;
        case kGetPlayerPed: putInt((int)g_world.human); break;
        case kGetIndexOfCurrentLevel: putInt(g_world.level); break;
        case kGetTimeScale: put(0, 1.0f); break;
        case kHasWeaponLoaded: putInt(1); break;
        case kGetAmmoInPedWeapon: putInt(120); break;
        case kGetWeaponFromHand: putInt(b ? (int)b->weapon : 0); break;
        case kGiveWeaponToPedHand: if (b) b->weapon = s[1]; break;
        case kSetCurrentPedWeapon: if (b) b->weapon = s[1]; break;
        case kGetPedModel: putInt(0x1234); break;
        case kSevPlayerIsValidSlot: putInt(0); break;
        // The tasks: walk to a point (with or without aim and fire), along a route, stand and aim or shoot.
        case kTaskGoStraightToCoord:
        case kTaskFollowNavMeshToCoord:
            if (b) b->task = Body::kGo, b->tx = F(s, 1), b->ty = F(s, 2), b->tz = F(s, 3), b->pace = F(s, 4), b->aimAt = 0;
            break;
        case kTaskGoToCoordWhileAimingAtPed:
        case kTaskAttackMoveWhileAimingAtPed:
            if (b) b->task = Body::kGo, b->tx = F(s, 1), b->ty = F(s, 2), b->tz = F(s, 3), b->aimAt = s[4], b->pace = hash == kTaskGoToCoordWhileAimingAtPed ? (float)s[5] : 1.0f;
            break;
        case kTaskGoToCoordWhileShooting:
            if (b) b->task = Body::kGo, b->tx = F(s, 1), b->ty = F(s, 2), b->tz = F(s, 3), b->pace = (float)s[4], b->aimAt = s[7];
            break;
        case kTaskFlushRoute: g_world.routeBuilding.clear(); break;
        case kTaskExtendRoute: g_world.routeBuilding.insert(g_world.routeBuilding.end(), {F(s, 0), F(s, 1), F(s, 2)}); break;
        case kTaskFollowPointRoute:
            if (b) b->task = Body::kRoute, b->route = g_world.routeBuilding, b->routeAt = 0, b->pace = (float)s[1], b->aimAt = 0;
            break;
        case kTaskAimGunAtPed:
        case kTaskShootAtPed:
        case kTaskCombatPed:
            if (b) b->task = Body::kAim, b->aimAt = s[1], b->speed = 0;
            break;
        case kApplyDamageToPed:
            if (b && b->undying) {
                b->undying = false, b->diedAt = g_now ? g_now : 1, ++b->deaths;
                kex::Log("sim: %s is killed by the damage the logic applies", b->name.c_str());
            } else if (b) {
                sim::Damage(*b, (int)s[1], 0);
            }
            break;
        case kClearPedTasks:
        case kClearPedTasksImmediately:
            if (b) b->task = Body::kNone, b->aimAt = 0;
            break;
        case kShootSingleBullet: {
            const float from[3] = {F(s, 0), F(s, 1), F(s, 2)}, to[3] = {F(s, 3), F(s, 4), F(s, 5)};
            sim::Bullet(from, to, (int)s[6], count > 9 ? s[9] : 0);
            break;
        }
        default:
            ++g_world.unknown[hash];
            ++g_world.unknownCalls;
    }
    return r;
}

// The game's line probe (worldprobe.h), for the gun's line; the lab's look-round aids do nothing here.
int LineProbe(const float from[3], const float to[3], uint32_t, LineHit* hit) {
    if (sim::GunLine(from, to)) return 0;
    if (hit) *hit = LineHit{}, hit->x = to[0], hit->y = to[1], hit->z = to[2];
    return 1;
}
void LineProbeShow(const float*, const float*, uint32_t) {}
void WallRing(float, float, float, int, float, uint32_t) {}

// The ground under a place: the floor of the nearest nav point (the game's own probe in gangwars.cpp).
int GroundUnder(float x, float y, float z, float* ground) {
    const int p = NavReady() ? NavPointAt(Spot{x, y, z}, 4.0f) : -1;
    if (p < 0) return 0;
    *ground = NavSpot(p).z - kNavBody;
    return 1;
}

// ---- the player bridge (bridge.h): bodies by slot -------------------------------------------------------------

namespace {
std::map<uint32_t, uint32_t> g_slotHandle;
std::map<uint32_t, std::string> g_slotName;
std::map<uint32_t, int> g_lives;
// (A player's body handle as the game makes it: the top bit, a count in the middle, the slot plus one in the low
// byte. squad.cpp NoteOrder reads the slot from it.)
uint32_t NewHandle(uint32_t slot) { return 0x80000000u | ((uint32_t)(++g_lives[slot]) << 8) | (slot + 1); }
}  // namespace

uint32_t BridgeJoin(void*, uint32_t slot, uint32_t, float x, float y, float z, float heading, const char* name) {
    const uint32_t handle = NewHandle(slot);
    Body& body = g_world.bodies[handle];
    body.handle = handle, body.slot = slot, body.name = name ? name : "bot";
    sim::Respawn(body);
    (void)x, (void)y, (void)z, (void)heading;  // (the stand-in puts a bot on one of the level's places, not beside the human)
    g_slotHandle[slot] = handle, g_slotName[slot] = body.name;
    return handle;
}
void BridgeRespawnStep(void*, uint32_t slot, unsigned long deadForMs) {
    Body* old = BodyOf(g_slotHandle[slot]);
    if (deadForMs < 4000 || (old && !sim::Dead(*old))) return;
    const uint32_t handle = NewHandle(slot);
    Body& body = g_world.bodies[handle];
    body.handle = handle, body.slot = slot, body.name = g_slotName[slot];
    if (old) body.kills = old->kills, body.deaths = old->deaths, old->exists = false;
    sim::Respawn(body);
    g_slotHandle[slot] = handle;
}
uint32_t BridgeSlotHandle(uint32_t slot) {
    if (slot == 0) return g_world.human;
    auto it = g_slotHandle.find(slot);
    return it == g_slotHandle.end() ? 0 : it->second;
}
bool BridgeSlot(uint32_t slot, SlotInfo* out) {
    const uint32_t handle = BridgeSlotHandle(slot);
    const Body* b = BodyOf(handle);
    if (!b) return false;
    *out = SlotInfo{};
    out->active = true, out->bot = slot != 0, out->alive = !sim::Dead(*b), out->joinState = 0, out->team = -1;
    out->kills = b->kills, out->deaths = b->deaths;
    return true;
}
const char* BridgeBotName(uint32_t slot) {
    auto it = g_slotName.find(slot);
    return it == g_slotName.end() ? nullptr : it->second.c_str();
}
bool BridgeBotScore(uint32_t slot, BotScore* out) {
    (void)slot, (void)out;
    return false;
}
void BridgeSetBody(uint32_t, uint32_t) {}
bool BridgeSwapBody(void*, uint32_t, uint32_t, float, float, float, float) { return false; }
bool BridgeSwapping(uint32_t) { return false; }
void BridgeSwapStep(void*, uint32_t) {}
void BridgeLobbyStep(void*) {}
uint8_t* BridgeBody(uint32_t) { return nullptr; }
uint8_t* BridgeBodyOfEventId(uint32_t) { return nullptr; }
bool BridgeBodyPool(BodyPool*) { return false; }
bool BridgeRaise(uint32_t, const uint32_t*, uint32_t) { return false; }
bool BridgeUseStreak(void*, uint32_t, int, int) { return false; }
void BridgeMatchOver() {}
void BridgeKeepNote(unsigned long) {}
int BridgeRecallBots(unsigned long) { return 0; }
float BridgeBulletSpeedFactor(uint32_t) { return 1.0f; }
void BridgeWhileScriptWaits(void*, unsigned long) {}
const uint8_t* BridgeGlobal(int) { return nullptr; }
bool BridgeTableKnown() { return true; }
bool BridgeCoop() { return false; }
void BridgeCoopMode(bool) {}
void BridgeCoopStep(void*, uint32_t, unsigned long) {}
bool BridgeCoopRescue(void*, uint32_t, uint32_t) { return false; }
bool BridgeBackAt(uint32_t, float*, float*) { return false; }
bool BridgeLeave(void*, uint32_t) { return false; }
int BridgeVendettaKills() { return 0; }
int BridgeVendettaOf(uint32_t) { return -1; }
bool BridgeVendettaEvent(VendettaEvent, uint32_t, uint32_t) { return false; }
void BridgeLogRows() {}
bool BridgeLeaving() { return false; }
void BridgeClockFor(int) {}
void BridgeWatchSession(void*) {}
void BridgeWatchIdle(void*) {}
void BridgeHandlers(bool) {}

}  // namespace kex
