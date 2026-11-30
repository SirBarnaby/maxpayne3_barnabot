// Max Payne 3 KEX: what the test lab asked of this run.
//
// The lab (the owner's "KEX lab" folder) writes a file "MP3Kex.quiet" next to the plugin before it starts the game.
// The words in it are options for that one run, for example "background" or "nobody". No file: a normal run.
#pragma once

namespace kex {

// Call once at start, with the plugin's module handle.
void LabInit(void* pluginModule);

// Reads the lab's file again (the options may change between two loads of the logic library).
void LabReload();

// True when the lab's file has this word in it.
bool LabOption(const char* word);

// The full path of a file next to the plugin. `out` holds 260 characters.
void LabPath(const wchar_t* name, wchar_t* out);

}  // namespace kex
