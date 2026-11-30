// Max Payne 3 KEX: who are we running in? Logs the game executable's identity and the session's surroundings.
#pragma once

namespace kex {

// True when the executable is the build this plugin was written against.
bool LogExeIdentity();

void LogCommandLine();
void LogModules(const char* when);
void LogRockstarProcesses();

}  // namespace kex
