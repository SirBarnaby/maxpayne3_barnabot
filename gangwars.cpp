// Max Payne 3 KEX: what Gang Wars' goals need from the game itself. See gangwars.h.
#include "gangwars.h"

#include <windows.h>

#include "gamecode.h"
#include "gamedata.h"
#include "log.h"

namespace kex {
namespace {

// Places in the game's program file (researched build). Functions are checked by their first bytes before use.
// Level data: "the vector / the number under this name in this node".
const uint32_t kNodeVector = 0x827ED0, kNodeFloat = 0x827DD0;
const char kNodeVectorBytes[] = "0F B7 05 ?? ?? ?? ?? 81 EC B0 00 00 00 56 8B B4 24 C0 00 00 00 3B F0 73 6B 8B 8C 24";
const char kNodeFloatBytes[] = "0F B7 05 ?? ?? ?? ?? 81 EC B0 00 00 00 56 8B B4 24 C0 00 00 00 3B F0 73 63 8B 8C 24";
// "The ground under this place": the worker behind the script command GET_GROUND_Z_FOR_3D_COORD.
const uint32_t kGroundProbe = 0x4F0900;
const char kGroundProbeBytes[] = "55 8B EC 83 E4 F0 D9 45 10 83 EC 10 6A 04 6A 00 8D 44 24 17 50 83 EC 0C D9 5C 24 08";
// Pick-ups: the pool they live in, and the three "this fighter takes it" functions (one per way a kind of pick-up
// is taken; the kind says which one it answers to).
const uint32_t kPickupPoolAt = 0x1581728;
const uint32_t kTakeWays[3] = {0x1BD3D0, 0x1BD440, 0x1BD4B0};
const char* const kTakeWayBytes[3] = {
    "55 8B 6C 24 08 57 8B F9 85 ED 74 56 8B 87 D0 04 00 00 85 C0 74 4C 8B 40 04 F6 40 48",
    "53 8B 5C 24 08 57 8B F9 85 DB 74 54 8B 8F D0 04 00 00 85 C9 74 4A 8B 41 04 F6 40 48",
    "53 8B 5C 24 08 57 8B F9 85 DB 74 5F 8B 8F D0 04 00 00 85 C9 74 55 8B 41 04 F6 40 48",
};
const uint32_t kTaken = 0x1BBB60;  // what all three end in
const char kTakenBytes[] = "56 8B F1 8A 86 D8 04 00 00 A8 01 0F 85 18 01 00 00 53 33 DB 38 9E E4 04 00 00 74 1C";
// The game's state object whose mode number decides whether taking a pick-up reports to the protected part.
const uint32_t kGameStateAt = 0x13C5348;
const int kGameStateMode = 0xEC, kModeThatReports = 3;

// A pool: its items, one flag byte per item (bit 7: free), how many, how big.
const int kPoolItems = 0, kPoolFlags = 4, kPoolCount = 8, kPoolItemBytes = 12;
// A pick-up object.
const int kPickupState = 0x24, kPickupMatrix = 0x20, kPickupOwnPlace = 0x10, kMatrixPlace = 0x30;
const int kPickupNetwork = 0x80, kPickupKind = 0x4D0, kPickupPlacement = 0x4D4, kPickupTaken = 0x4D8, kPickupBusy = 0x4E4, kPickupWord = 0x4F0;
const uint32_t kPickupGoing = 0x400;
const int kPickupBytes = 0x4F4;
// Its kind: a record with more data behind +4 (flag byte: bits 0..2 say which ways it is taken, bit 5 "reports").
const int kKindData = 4, kKindHash = 0xC, kDataFlags = 0x48;
const uint8_t kFlagReports = 0x20;
const uint32_t kBagKind = 0xDF56F5BF;

const uint8_t* Image() {
    return (const uint8_t*)GetModuleHandleW(nullptr);
}

template <typename T>
T At(const uint8_t* at, T otherwise = T{}) {
    T value = otherwise;
    ReadMemory(at, &value);
    return value;
}

uint8_t* Pointer(const uint8_t* at) {
    return (uint8_t*)(uintptr_t)At<uint32_t>(at);
}

// Calls `each` with every pick-up object that lies in the world (not a placement's, not on its way out).
template <typename Each>
void ForPickups(Each each) {
    const uint8_t* pool = Pointer(Image() + kPickupPoolAt);
    if (!pool || !IsReadableMemory(pool, 16)) return;
    uint8_t* items = Pointer(pool + kPoolItems);
    const uint8_t* flags = Pointer(pool + kPoolFlags);
    const int count = At<int32_t>(pool + kPoolCount), bytes = At<int32_t>(pool + kPoolItemBytes);
    if (!items || !flags || count <= 0 || count > 4096 || bytes < kPickupBytes || bytes > 0x2000 || !IsReadableMemory(flags, count)) return;
    for (int i = 0; i < count; ++i) {
        uint8_t* pickup = items + (size_t)i * bytes;
        if ((flags[i] & 0x80) || !IsReadableMemory(pickup, kPickupBytes)) continue;
        const uint8_t* kind = Pointer(pickup + kPickupKind);
        if (!kind || !IsReadableMemory(kind, 16) || At<uint32_t>(pickup + kPickupPlacement)) continue;
        if ((At<uint32_t>(pickup + kPickupState) & kPickupGoing) || (At<uint8_t>(pickup + kPickupTaken) & 1)) continue;
        each(i, pickup, kind);
    }
}

Place PickupPlace(const uint8_t* pickup) {
    const uint8_t* matrix = Pointer(pickup + kPickupMatrix);
    const uint8_t* at = matrix ? matrix + kMatrixPlace : pickup + kPickupOwnPlace;
    Place place;
    if (IsReadableMemory(at, 12)) memcpy(&place, at, 12);
    return place;
}

uint8_t KindFlags(const uint8_t* kind) {
    const uint8_t* data = Pointer(kind + kKindData);
    return data ? At<uint8_t>(data + kDataFlags) : 0;
}

}  // namespace

bool NodePlace(int node, Place* out) {
    typedef bool(__cdecl * NodeVectorFn)(float* out, const char* name, int node);
    const uint8_t* code = node >= 0 ? CheckedCode(kNodeVector, kNodeVectorBytes) : nullptr;
    float xyz[4] = {};
    if (!code || !((NodeVectorFn)code)(xyz, ":pos", node)) return false;
    *out = {xyz[0], xyz[1], xyz[2]};
    return true;
}

float NodeRadius(int node) {
    typedef bool(__cdecl * NodeFloatFn)(float* out, const char* name, int node);
    const uint8_t* code = node >= 0 ? CheckedCode(kNodeFloat, kNodeFloatBytes) : nullptr;
    float radius = 0;
    return code && ((NodeFloatFn)code)(&radius, ":radius", node) ? radius : 0.0f;
}

int GroundUnder(float x, float y, float z, float* ground) {
    typedef bool(__cdecl * GroundProbeFn)(float x, float y, float z, float* ground);
    const uint8_t* code = CheckedCode(kGroundProbe, kGroundProbeBytes);
    if (!code) return -1;
    return ((GroundProbeFn)code)(x, y, z, ground) ? 1 : 0;
}

int GroundBags(GroundBag* out, int max) {
    int count = 0;
    ForPickups([&](int, uint8_t* pickup, const uint8_t* kind) {
        if (count < max && At<uint32_t>(kind + kKindHash) == kBagKind) out[count++] = {pickup, PickupPlace(pickup)};
    });
    return count;
}

bool TakeBag(uint8_t* bag, uint8_t* fighter) {
    typedef void(__thiscall * TakeFn)(uint8_t* pickup, uint8_t* fighter);
    if (!bag || !fighter || !IsWritableMemory(bag, kPickupBytes)) return false;
    const uint8_t* kind = Pointer(bag + kPickupKind);
    if (!kind || !IsReadableMemory(kind, 16) || At<uint32_t>(kind + kKindHash) != kBagKind) return false;
    if ((At<uint32_t>(bag + kPickupState) & kPickupGoing) || (At<uint8_t>(bag + kPickupTaken) & 1) || At<uint8_t>(bag + kPickupBusy)) return false;
    const uint8_t flags = KindFlags(kind);
    // The one case in which the game's code reports a pick-up to its protected part: never gone into.
    const uint8_t* state = Pointer(Image() + kGameStateAt);
    if (!state || ((flags & kFlagReports) && At<int32_t>(state + kGameStateMode, kModeThatReports) == kModeThatReports)) return false;
    if (!CheckedCode(kTaken, kTakenBytes)) return false;
    for (int way = 2; way >= 0; --way) {
        if (!(flags & (1 << way))) continue;
        const uint8_t* code = CheckedCode(kTakeWays[way], kTakeWayBytes[way]);
        if (!code) return false;
        ((TakeFn)code)(bag, fighter);
        return true;
    }
    return false;
}

void PickupsLog() {
    const uint8_t* state = Pointer(Image() + kGameStateAt);
    Log("pickups: game state mode %d", state ? At<int32_t>(state + kGameStateMode, -1) : -1);
    int count = 0;
    ForPickups([&](int index, uint8_t* pickup, const uint8_t* kind) {
        const Place at = PickupPlace(pickup);
        Log("pickups: %d at %p kind %08X flags %02X at (%.1f, %.1f, %.1f) state %08X word %08X busy %d network %p", index, pickup,
            (unsigned)At<uint32_t>(kind + kKindHash), KindFlags(kind), at.x, at.y, at.z, (unsigned)At<uint32_t>(pickup + kPickupState),
            (unsigned)At<uint32_t>(pickup + kPickupWord), At<uint8_t>(pickup + kPickupBusy), Pointer(pickup + kPickupNetwork));
        ++count;
    });
    Log("pickups: %d in the world", count);
}

}  // namespace kex
