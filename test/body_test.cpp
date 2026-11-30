// Runs on the build machine: the first-bot-body logic (body.cpp) against a stand-in game world.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../body.h"
#include "../bridge.h"
#include "../command.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

namespace {
struct Ped {
    bool exists = false, dead = false;
    int health = 0;
    float x = 0, y = 0, z = 0, heading = 0;
    uint32_t model = 0;
};
const int kPlayerHandle = 7;
Ped g_player;
std::vector<Ped> g_bodies;  // handle = 100 + index
bool g_createFails = false;
int g_created = 0, g_armed = 0, g_fights = 0;
std::vector<std::string> g_log;

Ped* Find(int handle) {
    if (handle == kPlayerHandle) return &g_player;
    int i = handle - 100;
    return i >= 0 && i < (int)g_bodies.size() ? &g_bodies[i] : nullptr;
}
float F(uint32_t bits) { float v; memcpy(&v, &bits, 4); return v; }
uint32_t U(float v) { uint32_t bits; memcpy(&bits, &v, 4); return bits; }
bool Logged(const char* part) {
    for (const std::string& line : g_log) if (line.find(part) != std::string::npos) return true;
    return false;
}
}  // namespace

namespace kex {
bool LabOption(const char*) { return false; }
uint32_t BridgeJoin(void*, uint32_t, uint32_t, float, float, float, float, const char*) { return 0; }
void BridgeRespawnStep(void*, uint32_t, unsigned long) {}
void BridgeMatchOver() {}
void BridgeLogRows() {}
void Log(const char* fmt, ...) {
    char line[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    printf("  log: %s\n", line);
    g_log.push_back(line);
}

CommandResult CallCommand(void*, uint32_t hash, const uint32_t* a, int count) {
    CommandResult r;
    r.ok = true;
    Ped* ped = count > 0 ? Find((int)a[0]) : nullptr;
    bool there = ped && ped->exists;
    switch (hash) {
        case 0x1CC648EA: r.slot[0] = 3; break;                                   // GET_PLAYER_ID
        case 0x6E31E993: r.slot[0] = a[0] == 3 ? kPlayerHandle : 0; break;       // GET_PLAYER_PED
        case 0xF7C8D072: r.slot[0] = there; break;                               // DOES_PED_EXIST
        case 0xF990EBB2: r.slot[0] = there && ped->dead; break;                  // IS_PED_DEAD
        case 0x25F5E8E1: r.slot[0] = there ? ped->model : 0; break;              // GET_PED_MODEL
        case 0x0ECC91AC: r.slot[0] = there ? ped->health : 0; break;             // GET_PED_HEALTH
        case 0xD8D707C6: r.slot[0] = U(there ? ped->heading : 0); break;         // GET_PED_HEADING
        case 0xE9288F19: if (there) ped->heading = F(a[1]); break;               // SET_PED_HEADING
        case 0x9E3ED6AF:                                                         // GET_PED_COORDS
            if (there) { r.slot[0] = U(ped->x); r.slot[1] = U(ped->y); r.slot[2] = U(ped->z); }
            break;
        case 0xAD515B68:                                                         // GET_OFFSET_FROM_PED_IN_WORLD_COORDS
            if (there) { r.slot[0] = U(ped->x + F(a[1])); r.slot[1] = U(ped->y + F(a[2])); r.slot[2] = U(ped->z + F(a[3])); }
            break;
        case 0x0389EF71: {                                                       // CREATE_PED
            CHECK(count == 8 && a[0] == 26 && a[1] == g_player.model && a[6] == 1 && a[7] == 0);
            ++g_created;
            if (g_createFails) break;
            Ped made{true, false, 100, F(a[2]), F(a[3]), F(a[4]), F(a[5]), a[1]};
            g_bodies.push_back(made);
            r.slot[0] = 100 + (int)g_bodies.size() - 1;
            break;
        }
        case 0xD2103032: CHECK(there && a[1] == 0xD6CA055B && a[2] == 90); ++g_armed; r.slot[0] = 55; break;
        case 0xCB0D8932: CHECK(there && a[1] == kPlayerHandle); ++g_fights; break;
        default: printf("FAIL unexpected command 0x%08X\n", (unsigned)hash); ++g_failed;
    }
    return r;
}
}  // namespace kex

static unsigned long g_now = 1000;
static void Run(unsigned long ms) {
    static int thread;
    for (unsigned long end = g_now + ms; g_now < end; g_now += 250) kex::BodyWork(&thread, g_now);
}

int main() {
    g_player = {true, false, 300, 10, 20, 5, 90, 0xABCD1234};

    printf("the mode script starts running, the player is dead for a while\n");
    g_player.dead = true;
    Run(5000);
    CHECK(g_created == 0);

    printf("the player is alive: fighter after 25 s, armed 6 s later, fights 8 s later\n");
    g_player.dead = false;
    Run(24500);
    CHECK(g_created == 0);
    Run(1000);
    CHECK(g_created == 1 && g_bodies.size() == 1);
    CHECK(g_bodies[0].x == 10 && g_bodies[0].y == 21.5f && g_bodies[0].heading == 270);
    Run(5000);
    CHECK(g_armed == 0);
    Run(1500);
    CHECK(g_armed == 1 && g_fights == 0);
    Run(2500);
    CHECK(g_fights == 1);
    Run(10000);
    CHECK(g_created == 1 && g_armed == 1 && g_fights == 1);

    printf("the fighter dies: the next one comes 6 s later, three in all\n");
    g_bodies[0].dead = true;
    Run(5000);
    CHECK(g_created == 1 && Logged("the fighter died"));
    Run(2000);
    CHECK(g_created == 2);
    g_bodies[1].exists = false;
    Run(8000);
    CHECK(g_created == 3 && Logged("gone from the world"));
    g_bodies[2].dead = true;
    Run(30000);
    CHECK(g_created == 3);

    printf("the match ends and a new one starts: the count starts again; a failed create is counted too\n");
    g_now += 11000;  // the mode script is not running for 11 s
    g_createFails = true;
    Run(1000);
    CHECK(Logged("that match is over (3 fighter(s) were created)"));
    Run(60000);
    CHECK(g_created == 6 && Logged("did not create"));

    printf(g_failed ? "FAILED (%d)\n" : "all body checks passed\n", g_failed);
    return g_failed != 0;
}
