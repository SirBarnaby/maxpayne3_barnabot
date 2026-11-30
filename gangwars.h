// Max Payne 3 KEX: what Gang Wars' goals need from the game itself (logic library): where a node of the map's
// level data is, the bags that lie on the ground, and the game's own "a fighter takes this bag".
// Script thread only.
#pragma once
#include <cstdint>

namespace kex {

struct Place {
    float x = 0, y = 0, z = 0;
};

// The place of a node of the map's level data (what the mode script reads as ":pos"). False when it has none.
bool NodePlace(int node, Place* out);
// The node's ":radius", 0 when it has none.
float NodeRadius(int node);

struct GroundBag {
    uint8_t* object = nullptr;  // the game's object of the bag
    Place at;
};
// The bags of the grab round that lie on the ground now. Gives how many were written to `out`.
int GroundBags(GroundBag* out, int max);

// The fighter takes the bag, by the game's own function for a pick-up: the bag goes on its back, the mode script
// hears of it, the bag on the ground goes away. False when the game's code is not the researched one or the bag
// cannot be taken now.
bool TakeBag(uint8_t* bag, uint8_t* fighter);

// The map's ground under a place, by the game's own probe (what GET_GROUND_Z_FOR_3D_COORD asks): 1 with its height
// in `ground`, 0 when the map has nothing loaded under that place, -1 when the game's code is not the researched one.
int GroundUnder(float x, float y, float z, float* ground);

// Lab: one log line per pick-up that lies in the world.
void PickupsLog();

}  // namespace kex
