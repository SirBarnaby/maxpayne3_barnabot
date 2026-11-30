#include "scripttick.h"

#include <windows.h>

#include <atomic>
#include <cstring>

#include "gamecode.h"
#include "log.h"
#include "natives.h"
#include "session.h"

namespace kex {

namespace {

const uint32_t kSevNextEvent = 0xAFB40502;
const DWORD kWorkEveryMs = 250;

ScriptWork g_work = nullptr;
bool g_ready = false;
std::atomic<NativeFn> g_gameHandler{nullptr};
DWORD g_lastWork = 0;  // script thread only
// The last call of the mode script's event command: when, and from which script thread. For the watch below.
std::atomic<DWORD> g_lastCall{0};
std::atomic<void*> g_lastThread{nullptr};

void KEX_NATIVE_CALL PassOnThenWork(NativeCall* call) {
    NativeFn game = g_gameHandler.load();
    if (game) game(call);
    DWORD now = GetTickCount();
    g_lastThread.store(call->thread);
    g_lastCall.store(now ? now : 1);
    if (now - g_lastWork < kWorkEveryMs) return;
    g_lastWork = now;
    if (!OfflineBlocker()) g_work(call->thread, now);
}

}  // namespace

void ScriptTickInit(bool knownBuild, ScriptWork work) {
    g_work = work;
    g_ready = knownBuild && work && NativesInit();
    Log("script work: %s", g_ready ? "ready (waits for an offline LAN session)" : "not available");
}

int ScriptTickUpdate() {
    static bool on = false;  // plugin thread only
    if (!g_ready) return 0;
    const char* blocker = OfflineBlocker();
    if (!blocker && !on) {
        NativeFn inTable = NativeHandler(kSevNextEvent);
        if (!inTable || inTable == PassOnThenWork) return 0;  // the game has not registered the command yet
        g_gameHandler.store(inTable);
        NativeSetHandler(kSevNextEvent, PassOnThenWork);
        on = true;
        Log("script work: on (the mode scripts' event command now also runs the plugin's work)");
        return 1;
    }
    if (blocker && on) {
        if (NativeHandler(kSevNextEvent) == PassOnThenWork) NativeSetHandler(kSevNextEvent, g_gameHandler.load());
        on = false;
        Log("script work: off, because %s. The game's own handler is back", blocker);
        return -1;
    }
    return 0;
}

unsigned long ScriptTickQuietMs() {
    DWORD last = g_lastCall.load();
    return last ? GetTickCount() - last : 0xFFFFFFFFul;
}

namespace {

template <typename T>
bool Peek(const uint8_t* at, T& value) {
    if (!at || !IsReadableMemory(at, sizeof value)) return false;
    memcpy(&value, at, sizeof value);
    return true;
}

// What the game's event manager and network session say while the mode script gets no events: whether events are
// held back, how many machines an open "gather" still waits for, and the session's own hold flags. Counts and flags
// only, never an id of a machine or a player.
void LogEventState() {
    const uint32_t kManagerAt = 0x13C5360, kSessionAt = 0x1A1296C;  // exe offsets of the two pointers
    auto exe = (const uint8_t*)GetModuleHandleW(nullptr);
    const uint8_t* manager = nullptr;
    const uint8_t* session = nullptr;
    Peek(exe + kManagerAt, manager);
    Peek(exe + kSessionAt, session);
    uint8_t hold = 0xEE, host = 0xEE;
    int32_t state = -1, members = -1, excused = -1;
    uint16_t gathers = 0;
    const uint8_t* records = nullptr;
    uint32_t queues[5] = {};
    if (manager && Peek(manager + 0x8, hold) && Peek(manager + 0x9, host) && Peek(manager + 0xC, state) && Peek(manager + 0xF88, members) &&
        Peek(manager + 0x1010, excused) && Peek(manager + 0x1018, records) && Peek(manager + 0x101C, gathers) && Peek(manager + 0xEF0, queues)) {
        Log("script work: events held %u, host %u, state %d, machines %d, excused %d, open gathers %u, queues %d%d%d%d%d", hold, host, (int)state,
            (int)members, (int)excused, gathers, queues[0] != 0, queues[1] != 0, queues[2] != 0, queues[3] != 0, queues[4] != 0);
        for (uint16_t i = 0; i < gathers && i < 4; ++i) {
            const uint8_t* record = nullptr;
            int32_t answered = -1, byLeave = -1;
            uint8_t flags = 0;
            float left = 0;
            if (!Peek(records + i * 4, record) || !Peek(record + 0x88, answered) || !Peek(record + 0x110, byLeave) || !Peek(record + 0x118, flags) ||
                !Peek(record + 0x11C, left))
                break;
            Log("script work: gather %u: answered %d, of those excused %d, flags %02X, %.1f s left", i, (int)answered, (int)byLeave, flags, left);
        }
    } else {
        Log("script work: the event manager cannot be read");
    }
    uint8_t skip = 0xEE, sessionHold = 0xEE, moving = 0xEE, done = 0xEE, flags = 0xEE;
    int32_t sessionState = -1;
    if (session && Peek(session, sessionState) && Peek(session + 0x9B40, skip) && Peek(session + 0x9B41, sessionHold) && Peek(session + 0x9B42, moving) &&
        Peek(session + 0x9B38, done) && Peek(session + 0x6474, flags))
        Log("script work: session state %d, events skipped %u, held %u, host moving %u, moved %u, flags %02X", (int)sessionState, skip, sessionHold, moving,
            done, flags);
    else
        Log("script work: the session cannot be read");
}

}  // namespace

int SessionStateNow() {
    const uint32_t kSessionAt = 0x1A1296C;  // exe offset of the pointer to the network session
    const uint8_t* session = nullptr;
    int32_t state = -1;
    if (!Peek((const uint8_t*)GetModuleHandleW(nullptr) + kSessionAt, session) || !Peek(session, state)) return -1;
    return state;
}

void ScriptTickWatch() {
    // Plugin thread. When a mode script that was running its event loop goes quiet, write down the first words of
    // its thread object a few times: they hold the script's state and position, which tells where it waits.
    static const DWORD kDumpAfterMs[] = {1500, 6000, 19000, 21000};
    static int dumps = 0;
    DWORD last = g_lastCall.load();
    if (!last) return;
    DWORD quiet = GetTickCount() - last;
    if (quiet < kDumpAfterMs[0]) {
        if (dumps) Log("script work: the mode script is running its event loop again");
        dumps = 0;
        return;
    }
    if (dumps >= 4 || quiet < kDumpAfterMs[dumps]) return;
    ++dumps;
    auto thread = (const uint8_t*)g_lastThread.load();
    uint32_t w[24] = {};
    bool readable = thread && IsReadableMemory(thread, sizeof w);
    if (readable) memcpy(w, thread, sizeof w);
    if (!readable) {
        Log("script work: the mode script has been quiet for %lu s; its thread object %p cannot be read", quiet / 1000, thread);
        return;
    }
    Log("script work: the mode script has been quiet for %lu s; thread %p words 0-11: %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X",
        quiet / 1000, thread, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
    Log("script work: thread words 12-23: %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X", w[12], w[13], w[14],
        w[15], w[16], w[17], w[18], w[19], w[20], w[21], w[22], w[23]);
    LogEventState();
}

}  // namespace kex
