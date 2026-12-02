#include "perf.h"

#include <windows.h>

#include <atomic>
#include <cstdio>

#include "gamecode.h"
#include "log.h"

namespace kex {

namespace {

const unsigned long kReportEveryMs = 10000;
const char* const kNames[] = {"squad", "think", "target", "menu", "lobby rows", "chat", "board", "bridge", "walk save", "unlock keys", "bridge waits", "session watch", "lobby step", "session read", "session ui", "session tail", "frame", "trace"};
static_assert(sizeof kNames / sizeof kNames[0] == (int)PerfPart::Count, "a name per part");

struct Part {
    std::atomic<uint64_t> total{0}, longest{0};
    std::atomic<uint32_t> count{0};
};
Part g_parts[(int)PerfPart::Count];
std::atomic<uint32_t> g_commands{0};
// Frames: each script waits once a frame; the script thread that waited most often in the last report's time marks
// them. (Script threads only, one at a time: the game runs its scripts on one thread.)
struct Waiter {
    const void* thread = nullptr;
    uint32_t calls = 0;
};
Waiter g_waiters[8];
const void* g_frameThread = nullptr;
uint64_t g_lastFrame = 0, g_frameLongest = 0, g_frameTotal = 0;
uint32_t g_frames = 0;
double g_gameSeconds = 0;
int g_gameSteps = 0;
unsigned long g_lastReport = 0;
// Time per script command (by its hash), for the costliest ones in the report. Filled on the script thread; the
// report reads it a moment late, which is fine for a report.
struct CommandTime {
    uint32_t hash;
    uint32_t calls;
    uint64_t ticks;
};
const int kCommandTimes = 256;  // (a power of two: open addressing)
CommandTime g_commandTimes[kCommandTimes];
std::atomic<long> g_reporting{0};

double TicksPerMs() {
    static const double perMs = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return (double)f.QuadPart / 1000.0;
    }();
    return perMs;
}

}  // namespace

uint64_t PerfNow() {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (uint64_t)c.QuadPart;
}

double PerfMs(uint64_t ticks) { return (double)ticks / TicksPerMs(); }

void PerfAdd(PerfPart part, uint64_t ticks) {
    Part& p = g_parts[(int)part];
    p.total.fetch_add(ticks, std::memory_order_relaxed);
    p.count.fetch_add(1, std::memory_order_relaxed);
    uint64_t was = p.longest.load(std::memory_order_relaxed);
    while (ticks > was && !p.longest.compare_exchange_weak(was, ticks, std::memory_order_relaxed)) {
    }
}

bool PerfFrameThread(const void* scriptThread) { return scriptThread == g_frameThread; }

void PerfCommand() { g_commands.fetch_add(1, std::memory_order_relaxed); }

void PerfCommandTook(uint32_t hash, uint64_t ticks) {
    for (uint32_t i = 0, at = (hash * 2654435761u) >> 24; i < kCommandTimes; ++i, at = (at + 1) & (kCommandTimes - 1)) {
        CommandTime& c = g_commandTimes[at];
        if (c.hash != hash && c.calls) continue;
        c.hash = hash, ++c.calls, c.ticks += ticks;
        return;
    }
}

void PerfFrame(const void* scriptThread, float gameSeconds) {
    Waiter* free = nullptr;
    bool counted = false;
    for (Waiter& w : g_waiters) {
        if (w.thread == scriptThread) {
            ++w.calls, counted = true;
            break;
        }
        if (!w.thread && !free) free = &w;
    }
    if (!counted && free) free->thread = scriptThread, free->calls = 1;
    if (scriptThread != g_frameThread) return;
    const uint64_t now = PerfNow();
    if (g_lastFrame) {
        const uint64_t took = now - g_lastFrame;
        ++g_frames;
        g_frameTotal += took;
        if (took > g_frameLongest) g_frameLongest = took;
        if (gameSeconds >= 0) g_gameSeconds += gameSeconds, ++g_gameSteps;
    }
    g_lastFrame = now;
}

void PerfReport(unsigned long nowMs) {
    if (!g_lastReport) g_lastReport = nowMs;
    if (nowMs - g_lastReport < kReportEveryMs) return;
    if (g_reporting.exchange(1)) return;
    const double seconds = (double)(nowMs - g_lastReport) / 1000.0, perMs = TicksPerMs();
    g_lastReport = nowMs;
    char line[1400];
    int used = snprintf(line, sizeof line, "perf: per second of play:");
    double all = 0;
    for (int i = 0; i < (int)PerfPart::Count; ++i) {
        Part& p = g_parts[i];
        const uint64_t total = p.total.exchange(0), longest = p.longest.exchange(0);
        const uint32_t count = p.count.exchange(0);
        if (!count) continue;
        const double ms = (double)total / perMs / seconds;
        if (i != (int)PerfPart::Think && i != (int)PerfPart::Choose && i != (int)PerfPart::Rows && i != (int)PerfPart::Trace) all += ms;  // (parts measured inside others)
        if (used < (int)sizeof line - 80) used += snprintf(line + used, sizeof line - used, " %s %.2f ms (%.0f a second, longest %.2f ms);", kNames[i], ms, count / seconds, (double)longest / perMs);
    }
    unsigned long asked = 0, known = 0;
    MemoryQueryCounts(&asked, &known);
    used += snprintf(line + used, sizeof line - used, " together %.1f ms; %.0f commands, Windows asked about memory %.0f times (%.0f answered from the last look)", all,
                     g_commands.exchange(0) / seconds, asked / seconds, known / seconds);
    Log("%s", line);
    // The costliest commands.
    {
        CommandTime top[6] = {};
        for (CommandTime& c : g_commandTimes) {
            if (!c.calls) continue;
            for (int i = 0; i < 6; ++i) {
                if (c.ticks <= top[i].ticks) continue;
                for (int j = 5; j > i; --j) top[j] = top[j - 1];
                top[i] = c;
                break;
            }
            c = CommandTime{};
        }
        if (top[0].calls) {
            int n = snprintf(line, sizeof line, "perf: costliest commands per second of play:");
            for (const CommandTime& c : top) {
                if (c.calls && n < (int)sizeof line - 80) n += snprintf(line + n, sizeof line - n, " %08X %.2f ms (%.0f a second);", c.hash, (double)c.ticks / perMs / seconds, c.calls / seconds);
            }
            Log("%s", line);
        }
    }
    // Frames (the counters are the script thread's; read here a moment late is fine for a report).
    if (g_frameThread && g_frames) {
        const double avg = (double)g_frameTotal / perMs / g_frames, real = (double)g_frameTotal / perMs / 1000.0;
        char clock[48] = "";
        if (g_gameSteps && real > 0) snprintf(clock, sizeof clock, "; the game's clock ran %.2f times real time", g_gameSeconds / real);
        Log("perf: game frames: %.1f a second, %.1f ms on average, longest %.1f ms%s", g_frames / seconds, avg, (double)g_frameLongest / perMs, clock);
    }
    Waiter* most = nullptr;
    for (Waiter& w : g_waiters) {
        if (w.thread && (!most || w.calls > most->calls)) most = &w;
    }
    if (most && most->thread != g_frameThread) g_frameThread = most->thread, g_lastFrame = 0;
    for (Waiter& w : g_waiters) w = Waiter{};
    g_frames = 0;
    g_frameTotal = g_frameLongest = 0;
    g_gameSeconds = 0;
    g_gameSteps = 0;
    g_reporting.store(0);
}

}  // namespace kex
