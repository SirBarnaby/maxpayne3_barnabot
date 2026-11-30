// Max Payne 3 KEX: silent runs for hands-off tests.
//
// A file "MP3Kex.quiet" next to the plugin asks for a silent run: the game's sound is muted in Windows' own
// per-program mixer and the plugin gives no beeps. Windows remembers a program's mute, so a file "MP3Kex.muted" is
// left as a note, and the next run without the request takes the mute off again.
#pragma once

namespace kex {

// Call once at start, with the plugin's module handle. Returns true when this is a silent run.
bool QuietInit(void* pluginModule);

}  // namespace kex
