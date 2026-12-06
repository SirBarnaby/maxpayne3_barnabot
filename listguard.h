// Max Payne 3 KEX: a guard over one of the game's lists that the game walks as a match closes.
//
// The quit crash (owner 2026-12-06, lab r245, r274, r298, r310 since 2026-11-30, always the same callers): as a match
// closes, the game's walk at exe+25A310 calls a method of each thing in the list of the object at exe 0x19F9958 (a
// list of listeners with a mask at +4 and flags at +8). One of them had been destroyed: its method table was rage's
// datBase table, whose method there is an empty one that takes a word too many off the stack, and the game then ran
// the thing's own address as code. The list keeps a thing as a node {thing, next}, and every walk of the game skips a
// node whose thing is null, so a destroyed thing's node is emptied here before the game gets to it, and the log says
// what the thing was when it was whole.
//
// Every game, not only the lab's: a look four times a second, and one at each moment named by the caller (the bots'
// bodies taken out, the session leaving). Script thread only.
#pragma once

namespace kex {

// A look at the list when the last one is a quarter second old.
void ListGuardStep(unsigned long now);

// A look now (the game is clearing a match), with the moment named in the log lines it writes (null: none).
void ListGuardLook(const char* moment);

}  // namespace kex
