// Max Payne 3 KEX: the layout of the game's world tree (CWorldRepQuadTree), as worldwatch.cpp reads it and
// treeguard.cpp mends it. Researched from the game's own code; offsets are exe offsets.
#pragma once

#include <cstdint>

namespace kex::worldtree {

// The tree, as the game's own "put a thing into the tree" (exe+715030) names it: "mov ecx, [tree]" at +4. (Its "take a
// thing out" follows at exe+715050; the match's clear, exe+714FD0, walks the tree from the same word.)
inline constexpr uint32_t kTreeAdd = 0x715030;
inline constexpr char kTreeAddBytes[] = "8B 44 24 08 8B 0D ?? ?? ?? ?? 56 8B 74 24 08 50 56 E8 ?? ?? ?? ?? 89 46 6C 5E C2 08";
// A place of the tree, as the game's own walk through it (exe+8022B0) reads it: four smaller places from +0x10 on, and
// at +0x24 the holder of its entries (+4 how many, +0xC where they are): 32 bytes an entry, the thing at +0xC.
inline constexpr int kPlaceInner = 0x10, kPlaceEntries = 0x24, kEntriesCount = 0x4, kEntriesAt = 0xC, kEntryBytes = 0x20, kEntryThing = 0xC;
// A thing's place in the tree (+0x6C, set by the tree's "put in" and set to -1 by its "take out"): its handle. The tree's
// number of levels below its first place is at +0x5C. A handle (exe+801C70): the low four bits say how many levels
// down, the bits from 12 up which of the four smaller places to take at each level, two bits a level, the first level
// in the highest bits and the deepest in the lowest.
inline constexpr int kThingInTree = 0x6C, kTreeLevels = 0x5C;
inline constexpr uint32_t kOutOfTree = 0xFFFFFFFFu;

}  // namespace kex::worldtree
