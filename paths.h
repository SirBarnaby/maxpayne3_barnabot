// Max Payne 3 KEX: where the logic library keeps files of its own.
#pragma once

namespace kex {
// The full path of the file `name` next to the plugin. `out` holds 260 characters.
void LogicFile(const wchar_t* name, wchar_t* out);

// The full path of the folder `name` next to the plugin, ending in a backslash; the folder is made when missing.
// `out` holds 260 characters.
void LogicFolder(const wchar_t* name, wchar_t* out);

// Lab aid: the number in the file "MP3Kex.watch" next to the plugin (looked for once a second and removed when read).
// It is the player slot of a bot to watch: the human's fighter is then kept right behind that bot, so that a picture
// of the game shows what the bot is doing. 0, or no file ever: nobody.
int LogicWatchSlot(unsigned long now);

}  // namespace kex
