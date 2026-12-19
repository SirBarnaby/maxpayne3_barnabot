// Max Payne 3 KEX stand-in game (the faster test loop, part 6): the logic library's own code (squad.cpp and the
// files it needs) runs on Linux against a simple world instead of the game. The world answers the game's commands
// the logic library calls (world.cpp), the plugin's and bridge's calls get stand-ins (stubs.cpp, bridge.cpp here),
// and a scenario (main.cpp) runs the match clock. It judges decisions only: animation, bodies and looks exist only in
// the game.
#pragma once
#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace sim {

struct Body {
    uint32_t handle = 0;
    uint32_t slot = 0;
    std::string name;
    bool exists = false;
    float x = 0, y = 0, z = 0, heading = 0;
    int health = 300, armour = 0;
    float speed = 0;               // m/s this frame
    bool ducking = false, frozen = false, invincible = false;
    bool undying = false;          // word undying: down at health 0 but never dead (d003 Quinn), until the logic ends it
    // The task under way: none, walk to a point (or along the route), stand and aim, stand and shoot.
    enum Task { kNone, kGo, kRoute, kAim, kShoot } task = kNone;
    float tx = 0, ty = 0, tz = 0, pace = 0;
    std::vector<float> route;      // x y z ...
    size_t routeAt = 0;
    uint32_t aimAt = 0;            // the handle it aims at while it goes or stands
    unsigned long shotAt = 0;      // its last bullet (IS_PED_SHOOTING)
    unsigned long diedAt = 0;
    uint32_t lastDamagedBy = 0;
    uint32_t weapon = 0;
    int kills = 0, deaths = 0;
};

struct World {
    std::map<uint32_t, Body> bodies;       // by handle
    uint32_t human = 0x80000101u;          // the lab's own player (slot 0), out of play
    int level = 40;
    std::vector<float> spawns;             // x y z of places to come in at (from the level's nav data)
    unsigned long unknownCalls = 0;
    std::map<uint32_t, unsigned long> unknown;  // command hash -> calls the world does not answer
    std::vector<float> routeBuilding;      // TASK_FLUSH_ROUTE / TASK_EXTEND_ROUTE
    float seeFar = 45.0f;                  // a clear line of sight within this distance (no walls in the stand-in)
};

extern World g_world;
extern std::set<std::string> g_words;
extern std::string g_folder;
extern FILE* g_log;
extern unsigned long g_now;
extern std::mt19937 g_random;  // seeded from --seed: the same seed gives the same match

Body* BodyOf(uint32_t handle);
void WorldFrame(float dt);         // moves the bodies along their tasks, turns them
void Respawn(Body& body);

}  // namespace sim
