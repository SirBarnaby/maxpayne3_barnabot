// Max Payne 3 KEX: a safety copy of the player's profile around a launch that must leave no trace in it.
//
// The "everything unlocked" code (unlock.h) changes what the game holds in memory, and the game writes its memory to
// the profile files whenever it saves. Saving cannot be switched off without changing the game's code, so the
// profile is guarded from outside instead: when the code is used, every profile file is first copied to a new folder
// under "KEX backups" and a mark is left next to the plugin. When the game is closed, and again at its next start
// before it reads its profile, the plugin sees the mark, puts the copied files back and removes the mark. The launch with the code
// is then as if it had never been played. Nothing is ever deleted: what the files held after that launch is kept
// in the same backup folder.
#pragma once

namespace kex {

// The places involved. Each holds 260 characters; folders end in a backslash.
struct ProfileGuardPlaces {
    wchar_t profiles[260];  // ...\Documents\Rockstar Games\Max Payne 3\Profiles\ .
    wchar_t backups[260];   // ...\Documents\Rockstar Games\Max Payne 3\KEX backups\ .
    wchar_t mark[260];      // the mark file next to the plugin
};
// Fills in the places for this PC. `pluginFolder` ends in a backslash. False when Documents cannot be found.
bool ProfileGuardFind(const wchar_t* pluginFolder, ProfileGuardPlaces* places);

// True when a launch with the code has happened and its profile copy has not been put back yet.
bool ProfileGuardOwed(const ProfileGuardPlaces& places);

// Copies the profile and leaves the mark. When the mark is there already, the first copy stays the one that counts
// and nothing is copied. False when the profile could not be copied completely: no mark is left then.
bool ProfileGuardCopy(const ProfileGuardPlaces& places);

// Call at the plugin's start, and when the game's process ends (`quiet`: nothing is written to the log then). When
// the mark is there: puts the copied files back and removes the mark. Returns the number of files put back, 0 when
// there was no mark, -1 when it failed (the mark stays, for another try).
int ProfileGuardPutBack(const ProfileGuardPlaces& places, bool quiet = false);

// A fingerprint of every file in the profile folder (names, sizes and contents), so that a log can show that a run
// left the profile as it was. Returns the number of files (-1 when the folder cannot be read) and the fingerprint.
int ProfileFingerprint(const ProfileGuardPlaces& places, unsigned* fingerprint);

}  // namespace kex
