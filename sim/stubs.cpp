// Max Payne 3 KEX stand-in game: what the logic library takes from the plugin and the game besides the game's
// commands (world.cpp answers those). Each stand-in does the least that lets the bots' own work run: the human is a
// lab player out of play, every bot plays in a lab game, and nothing reaches game memory or game code.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <set>
#include <string>

#include "bridge.h"
#include "career.h"
#include "chat.h"
#include "command.h"
#include "fastclock.h"
#include "gamecode.h"
#include "gamedata.h"
#include "gangwars.h"
#include "lab.h"
#include "log.h"
#include "looks.h"
#include "natives.h"
#include "paths.h"
#include "perf.h"
#include "sim.h"
#include "tracefile.h"

namespace sim {
std::set<std::string> g_words;
std::string g_folder = "kexsim-run/";  // (in the working folder; --folder sets another)
FILE* g_log = nullptr;
unsigned long g_now = 0;
std::mt19937 g_random;
}  // namespace sim

namespace kex {

void Log(const char* fmt, ...) {
    char text[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    FILE* out = sim::g_log ? sim::g_log : stdout;
    fprintf(out, "[%10.3f] %s\n", sim::g_now / 1000.0, text);
}

// The lab: every word of the run, and the split words the way logicmain.cpp reads them (sim::ReadSplit).
// (The stand-in's word owngame plays the owner's own game: the settings act, not the lab's words. It is the stand-in's
// own word, never one the lab or the plugin reads.)
bool LabGame() { return !LabOption("owngame"); }
bool LabFileThere(const wchar_t*) { return false; }

void LogicFile(const wchar_t* name, wchar_t* out) { swprintf(out, 260, L"%s%ls", sim::g_folder.c_str(), name); }
void LogicFolder(const wchar_t* name, wchar_t* out) {
    char narrow[260];
    wcstombs(narrow, name, sizeof narrow);
    for (char* c = narrow; *c; ++c) if (*c == '\\') *c = '/';
    const std::string path = sim::g_folder + narrow + "/";
    std::error_code failed;
    std::filesystem::create_directories(path, failed);
    if (failed) fprintf(stderr, "sim: cannot make %s\n", path.c_str());
    swprintf(out, 260, L"%s", path.c_str());
}
int LogicWatchSlot(unsigned long) { return 0; }
bool LogicLabKey(unsigned, unsigned) { return false; }

// The game's code and memory: none here.
const uint8_t* CheckedCode(uint32_t, const char*) { return nullptr; }
PatternResult FindInGameCode(const char*) { return PatternResult{}; }
bool IsGameMemory(const void*, size_t) { return false; }
bool IsProtectedGameCode(const void*) { return false; }
bool IsReadableMemory(const void*, size_t) { return false; }
bool IsWritableMemory(const void*, size_t) { return false; }
NativeFn NativeHandler(uint32_t) { return nullptr; }
int GameLobbyState() { return 0; }
uint8_t* ListCurrentMatch(uint32_t) { return nullptr; }
unsigned LobbyVisits() { return 1; }
int MatchGameMode() { return 0; }
bool MatchHasTeams(int) { return false; }
bool MatchIsPayneKiller() { return false; }
bool MatchIsRunAndStun() { return false; }
uint8_t* ModeOption(uint32_t, int, int, int*) { return nullptr; }
uint32_t ScriptCell(uint32_t value, uint32_t** cell) {
    if (cell) *cell = nullptr;
    return value;
}
uint32_t ScriptText(const char*) { return 0; }

// Gang Wars bags and places: none.
int GroundBags(GroundBag*, int) { return 0; }
bool TakeBag(uint8_t*, uint8_t*) { return false; }
bool NodePlace(int, Place*) { return false; }
float NodeRadius(int) { return 0.0f; }

// Career, chat and looks: nothing to show.
void CareerMatchStart(void*) {}
void CareerMatchEnd() {}
void CareerTick(void*, unsigned long) {}
bool ChatSay(const char* name, const char* message, bool, int) {
    Log("sim: chat: %s: %s", name, message);
    return true;
}
uint32_t LookForBot(void*, uint32_t, int, LookSide, uint32_t) { return 0; }
void LookGo(uint32_t) {}
uint32_t LookHero(void*, uint32_t, uint32_t, bool* ready) {
    if (ready) *ready = true;
    return 0;
}
void LooksForget() {}
void LooksOnNewBody(void*, uint32_t, uint32_t) {}
void LooksWork(void*, unsigned long) {}

// Timing: the stand-in game's clock.
uint64_t PerfNow() { return sim::g_now * 1000ull; }
double PerfMs(uint64_t ticks) { return ticks / 1000.0; }
void PerfAdd(PerfPart, uint64_t) {}
void PerfSlowStart() {}
void PerfSlowEnd(double, const char*, const char*) {}
void PerfSlowMark(const char*) {}
// The lab's faster clock (fastclock.cpp answers the game's import tables): the stand-in game has none.
bool FastClockRate(int) { return false; }

// The lab's trace file (tracefile.cpp writes through Windows calls): plain files in the run's folder.
bool LabFile::Open(const char* kind, int level, char* name, char* stamp, size_t size) {
    snprintf(name, size, "%s-sim-L%d.txt", kind, level);
    snprintf(stamp, size, "2026-01-01 00:00:00");
    const std::string path = sim::g_folder + name;
    handle_ = fopen(path.c_str(), "wb");
    used_ = 0, bytes_ = 0;
    return handle_ != nullptr;
}
void LabFile::Print(const char* format, ...) {
    if (!handle_) return;
    va_list args;
    va_start(args, format);
    const int n = vfprintf(static_cast<FILE*>(handle_), format, args);
    va_end(args);
    if (n > 0) bytes_ += n;
}
void LabFile::Flush() {
    if (handle_) fflush(static_cast<FILE*>(handle_));
}
void LabFile::Close() {
    if (handle_) fclose(static_cast<FILE*>(handle_));
    handle_ = nullptr;
}

}  // namespace kex
