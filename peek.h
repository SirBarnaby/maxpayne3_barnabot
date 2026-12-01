// Max Payne 3 KEX: lab aid that shows pieces of the game's data in the log and can change single bytes of it.
//
// With the lab option "peek", the file "MP3Kex.peek" next to the plugin is looked for once a second, done line by
// line and removed. Lines:
//   <where> <bytes>     hex dump. <where> is "lobby" (the lobby object), "mode" (the list of matches chosen in the
//                       lobby), "manager" (the holder of the game modes) or a hex address, then any number of
//                       "+<hex>" (step on) and "*" (follow the pointer there). Example: "mode+40* 80".
//   find <text>         where this text stands in the game's working memory (first 24 places)
//   findw <text>        the same for text kept with two bytes a letter
//   poke <where> <hex bytes>   writes bytes into the game's data (refused for anything but plain data)
//   findp <where>       where a pointer to that address stands (first 24 places)
//   findi <number>      every place in the game's data that holds this 4-byte number (kept, up to 8192)
//   refind <number>     of those, the places that hold this number now (change it in the game between the two)
//   ui isa <piece> | ui show <piece> <0|1> | ui text <piece> <text> | ui raw <piece> <text>
//   ui exists <piece> | ui sel <list> | ui get <property> <piece> | ui set <property> <piece> <b|i|f> <value>
//                       the game's own menu commands on a named piece of a menu
#pragma once
namespace kex {
// Call a few times a second, on the script thread.
// Without a script thread (null; from the menu work while no match runs) the "ui exists/sel/get/set" lines are
// refused.
void PeekWork(void* scriptThread, unsigned long nowMs);
}  // namespace kex
