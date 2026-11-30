// Max Payne 3 KEX: loads the logic library (see hostapi.h) and loads it again when its file changes.
#pragma once

namespace kex {

// Plugin thread, a few times a second. `handlersWanted`: whether the logic's command handlers should be swapped in
// (true while script work is on).
void LogicHostTick(bool handlersWanted);

// The script work handed to scripttick.h: passes the call on to the loaded logic library, if any.
void LogicWork(void* scriptThread, unsigned long nowMs);

}  // namespace kex
