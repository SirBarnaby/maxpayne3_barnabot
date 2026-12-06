// Max Payne 3 KEX: how much of the game's time the plugin's logic takes, and how the game's frames run.
//
// Every 10 s of a session the log gets one "perf:" line: the time the plugin's work took per second of play (the
// bots' thinking, the menu work, the chat, the lobby rows), the longest single piece, how many of the game's script
// commands were called, how often Windows was asked about memory, and the game's frames: how many a second, the
// longest one, and how the game's own clock kept up with the wall clock (below 1: the game runs slower than real
// time, as it does when a frame takes longer than the game allows for one). Cheap: a counter read per piece.
#pragma once
#include <cstdint>

namespace kex {

// (Route, Hide, Leg, Sight: parts of Think; Bullet: of SquadFrame.)
enum class PerfPart : int {
    Squad, Think, Choose, Menu, Rows, Chat, Board, Bridge, WalkSave, Unlock, Waits, Session, LobbyStep, SessionRead, SessionUi, SessionTail, Frame, Trace,
    SquadFrame, Route, Hide, Leg, Sight, Bullet, Outfit, CoverMap, Count
};

uint64_t PerfNow();
// PerfNow units in milliseconds.
double PerfMs(uint64_t ticks);
void PerfAdd(PerfPart part, uint64_t ticks);
// A game frame was seen (from the scripts' WAIT command; `gameSeconds`: the game's own time step of that frame, or
// a negative number when not read).
void PerfFrame(const void* scriptThread, float gameSeconds);
void PerfCommand();
// One script command took `ticks` (PerfNow units): the costliest commands go into the report.
void PerfCommandTook(uint32_t hash, uint64_t ticks);
// True for the script thread whose WAIT marks the frames (only then is the game's time step worth reading).
bool PerfFrameThread(const void* scriptThread);
// Writes the "perf:" line when its time has come (call often; any thread that does the plugin's work).
void PerfReport(unsigned long nowMs);

// A slow piece of work: PerfSlowStart at its start, PerfSlowEnd at its end. When it took `slowMs` or more, the log gets
// a line (one a second at most): what it was and whose, how long it took, the parts measured inside it and the
// costliest commands it called. (One piece at a time: the game runs its scripts on one thread.)
void PerfSlowStart();
void PerfSlowEnd(double slowMs, const char* what, const char* who);
// A point along the slow piece (a fixed text): when the piece turns out slow, its line also names the stretch between
// two such points that took longest.
void PerfSlowMark(const char* label);

struct PerfScope {
    PerfPart part;
    uint64_t start;
    explicit PerfScope(PerfPart p) : part(p), start(PerfNow()) {}
    ~PerfScope() { PerfAdd(part, PerfNow() - start); }
    PerfScope(const PerfScope&) = delete;
    PerfScope& operator=(const PerfScope&) = delete;
};

struct PerfSlowScope {
    double slowMs;
    const char* what;
    const char* who;
    PerfSlowScope(double ms, const char* piece, const char* whose) : slowMs(ms), what(piece), who(whose) { PerfSlowStart(); }
    ~PerfSlowScope() { PerfSlowEnd(slowMs, what, who); }
    PerfSlowScope(const PerfSlowScope&) = delete;
    PerfSlowScope& operator=(const PerfSlowScope&) = delete;
};

}  // namespace kex
