// Max Payne 3 KEX: a guard over the game's world tree, which the game walks as a match closes.
//
// The quit crash (owner 2026-12-06, lab r245, r274, r298, r310, r365c, always the callers +0x25A33B +0x53AFA +0xBB05):
// as a match closes, the game walks its listeners (exe+25A310), the one listener is the world's tree
// (CWorldRepQuadTree), and the tree calls a method of each thing it holds. One of them had been destroyed: its method
// table was rage's datBase table, whose method there takes a word too many off the stack, and the game then ran the
// thing's own address as code. Lab r365c and r334 showed how it gets there: a fighter's body is put into the tree a
// second time while it is in it (the world watch: "holds the thing twice", then "its handle leads elsewhere"); when the
// body is deleted the game takes out only the entry its handle leads to, and the other stays behind, destroyed.
//
// So the tree is looked through here and mended with the game's own "take out" (exe+8024A0, given the place the stale
// entry sits at): an entry whose thing is destroyed goes at once, and a second entry of the same thing at a place its
// handle does not lead to goes once two looks in a row have seen it.
//
// Every game, not only the lab's: a look a second, every round while the session leaves a match, and one at each
// moment named by the caller; and right before the plugin deletes a body, that body's second entries go at once.
// Script thread only (the game's own thread for the tree).
#pragma once

namespace kex {

// A look when the last one is a second old (`leaving`: the session is leaving a match, a quarter second).
void TreeGuardStep(unsigned long now, bool leaving);

// A look now, with the moment named in the log lines it writes.
void TreeGuardLook(const char* moment);

// Right before the plugin deletes this body (DELETE_PED): its second entries in the tree go now.
void TreeGuardBeforeDelete(const void* thing);

}  // namespace kex
