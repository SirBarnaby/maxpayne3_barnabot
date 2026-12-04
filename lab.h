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

// Logic library: true in a game the lab started, that is when the lab's file "MP3Kex.quiet" lay next to the plugin as
// the library was loaded (the lab writes it before it starts the game and takes it away once the game is gone). The
// lab's switch files next to the plugin (MP3Kex.tour, MP3Kex.trace, MP3Kex.noidle, ...) count only then, and only then
// does the plugin ever move the human's fighter: a switch file left behind must never act in the owner's own games
// (2026-12-04: the survey tour, left on after the lab, moved the owner's player every 3 s in two of their matches).
bool LabGame();

}  // namespace kex
