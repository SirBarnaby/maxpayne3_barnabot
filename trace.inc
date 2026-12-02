// Max Payne 3 KEX: the match trace (lab aid for the bot rework, milestone M0). Included by squad.cpp after mind.inc.
//
// With the lab word "trace", or the file MP3Kex.trace next to the plugin, every fighter of a match is written down ten
// times a second into plugins\traces\: where it is, which way it faces, its health and stance, and for a bot what it is
// after and doing. Kills, the bots' orders and what they say they do come in between, as events. The replay viewer
// and the scorecard read these files; normal play writes nothing and costs nothing.
//
// Format (text, one record a line, fields split by single spaces; lines starting with '#' describe the match):
//   S t slot x y z heading health flags target doing leg way lof sees shots   a fighter, every 100 ms
//   C t pitch roll yaw                                                       the human's camera (when the game has it)
//   K t killer victim                                                        a kill (from the score)
//   D t slot text...                                                         a bot's own word for what it does, on change
//   O t slot order x y z                                                     an order given to a bot's body, on change
//   N t slot name                                                            a bot's name, when it first shows (and on change)
// t is milliseconds since the trace began. For the human, target/doing/leg/way/lof/sees are -1.
// flags (hex): see kTrace* below. sees: whether the bot could see the human: 1 when the human is ahead of it (within
// kTraceViewDeg of where it faces), within kTraceSightWithin and the line between them is clear; 0 when not; -1 when
// not known (the human or the bot down). The line comes from the bot's own last sight test of the human when that is
// fresh, else from the trace's own test, at most every kTraceOwnSightMs for a bot (a test costs about 0.1-0.2 ms). The
// bots never see the trace's answers: the trace must not change what it measures.

const unsigned long kTraceEveryMs = 100, kTraceSightFreshMs = 450, kTraceOwnSightMs = 200, kTraceFlushMs = 2000;
const float kTraceViewDeg = 60.0f, kTraceSightWithin = 90.0f;
const size_t kTraceBuffer = 64 * 1024, kTraceFlushAt = 48 * 1024;
enum : uint32_t {
    kTraceDucking = 0x1, kTraceCover = 0x2, kTraceAir = 0x4, kTraceRagdoll = 0x8, kTraceGettingUp = 0x10, kTraceMelee = 0x20,
    kTraceDiving = 0x40, kTraceBulletTime = 0x80, kTraceProne = 0x100, kTraceReloading = 0x200, kTraceSprinting = 0x400,
    kTraceAiming = 0x800, kTraceDown = 0x1000, kTraceShooting = 0x2000, kTraceRolling = 0x4000, kTraceVaulting = 0x8000,
    kTraceAimedAt = 0x10000  // the human's aim is locked on this fighter
};
// Commands looked up once per match; their answers go into the trace only when the game has them (the usual script
// names, hashed as the game hashes them). r278 (2026-12-02): the game has the camera, reloading, vaulting and both
// targetting commands; it has no IS_PED_PRONE, IS_PED_SPRINTING or IS_PLAYER_FREE_AIMING (sprint is told from speed).
const uint32_t kTraceCamRot = 0x13A010B5;       // GET_GAMEPLAY_CAM_ROT (2) -> pitch, roll, yaw (checked: yaw in degrees)
const uint32_t kTraceProneCmd = 0x02C2A6C3;     // IS_PED_PRONE (body)
const uint32_t kTraceReloadCmd = 0x961E1745;    // IS_PED_RELOADING (body)
const uint32_t kTraceSprintCmd = 0x4F3E0633;    // IS_PED_SPRINTING (body)
const uint32_t kTraceVaultCmd = 0xC3169BDA;     // IS_PED_VAULTING (body)
const uint32_t kTraceAimingCmd = 0x456DB50D;    // IS_PLAYER_TARGETTING_ANYTHING (player)
const uint32_t kTraceAimingAtCmd = 0xDBE470DD;  // IS_PLAYER_TARGETTING_PED (player, body)

struct TraceState {
    bool open = false;
    bool tried = false;           // this match's trace was looked at (the file opened, or not wanted)
    unsigned long startedAt = 0, lastSample = 0, lastFlush = 0;
    size_t used = 0;  // in g_traceBuffer
    bool hasCam = false, hasProne = false, hasReload = false, hasSprint = false, hasVault = false, hasAiming = false, hasAimingAt = false;
    int shots[kSlots] = {};          // shots since the last sample: frames the body began firing in, and the plugin's own bullets
    bool shotLast[kSlots] = {};      // ... whether it fired in the frame before
    const char* doing[kSlots] = {};  // a bot's last word for what it does
    const char* named[kSlots] = {};  // the name last written for a slot
    uint32_t lastOrder[kSlots] = {};
    unsigned long ownSightAt[kSlots] = {};  // the trace's own sight tests of the human: when, and the answer
    int ownSight[kSlots] = {};
    long long samples = 0, bytes = 0, ownSights = 0;
};
TraceState g_trace;  // (small: reset by assigning a fresh one; the buffer is kept apart, out of the stack's way)
char g_traceBuffer[kTraceBuffer];
LabFile g_traceFile;

bool TraceWanted() { return LabOption("trace") || LabFileThere(L"MP3Kex.trace"); }

void TraceFlush() {
    if (!g_trace.open || !g_trace.used) return;
    g_traceFile.Write(g_traceBuffer, g_trace.used);
    g_trace.used = 0;
}

void TraceWrite(const char* text, size_t length) {
    if (!g_trace.open || length > kTraceBuffer) return;
    if (g_trace.used + length > kTraceBuffer) TraceFlush();
    memcpy(g_traceBuffer + g_trace.used, text, length);
    g_trace.used += length;
    g_trace.bytes += (long long)length;
}

void TracePrint(const char* format, ...) __attribute__((format(printf, 1, 2)));
void TracePrint(const char* format, ...) {
    if (!g_trace.open) return;
    char line[512];
    va_list args;
    va_start(args, format);
    const int length = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (length > 0) TraceWrite(line, std::min((size_t)length, sizeof line - 1));
}

unsigned long TraceTime(unsigned long now) { return now - g_trace.startedAt; }

// The trace of the present match ends (match over, the lobby back, the library taken out). `again`: a new match may
// open the next one.
void TraceClose(const char* why, unsigned long now) {
    if (g_trace.open) {
        TracePrint("# end (%s) after %lu ms, %lld sample(s)\n", why, TraceTime(now), g_trace.samples);
        TraceFlush();
        g_traceFile.Close();
        const double seconds = (double)TraceTime(now) / 1000.0;
        Log("trace: closed (%s): %lld sample(s), %.1f MB; %lld sight test(s) of its own (%.1f a second)", why, g_trace.samples,
            (double)g_trace.bytes / 1048576.0, g_trace.ownSights, seconds > 0 ? (double)g_trace.ownSights / seconds : 0.0);
    }
    g_trace = TraceState{};
    g_trace.tried = true;  // (until the next match starts: TraceMatchStart)
}

// A match begins: its trace is opened at its first frame, when wanted.
void TraceMatchStart(unsigned long now) {
    if (g_trace.open) TraceClose("a new match began", now);
    g_trace = TraceState{};
}

const char* const kTraceSkillWords[] = {"fugitive", "hardboiled", "deadonarrival", "hardcore", "oldschool", "newyorkminute", "mixed", "matchme"};

void TraceOpen(unsigned long now) {
    g_trace.tried = true;
    if (!TraceWanted()) return;
    char name[96], stamp[96];
    if (!g_traceFile.Open("trace", g.level, name, stamp, sizeof name)) {
        Log("trace: could not make the trace file %s", name);
        return;
    }
    g_trace.open = true;
    g_trace.startedAt = now;
    g_trace.lastFlush = now;
    g_trace.hasCam = NativeHandler(kTraceCamRot) != nullptr;
    g_trace.hasProne = NativeHandler(kTraceProneCmd) != nullptr;
    g_trace.hasReload = NativeHandler(kTraceReloadCmd) != nullptr;
    g_trace.hasSprint = NativeHandler(kTraceSprintCmd) != nullptr;
    g_trace.hasVault = NativeHandler(kTraceVaultCmd) != nullptr;
    g_trace.hasAiming = NativeHandler(kTraceAimingCmd) != nullptr;
    g_trace.hasAimingAt = NativeHandler(kTraceAimingAtCmd) != nullptr;
    const int skill = (int)SettingsNow().skill;
    TracePrint("# mp3kex-trace 1\n# logic build %s %s\n# local time %s\n", __DATE__, __TIME__, stamp);
    TracePrint("# level %d game mode %d deathmatch %d payne killer %d bots wanted %d skill %s\n", g.level, g.gameMode, g.deathmatch ? 1 : 0,
               g.payneKiller ? 1 : 0, g.wanted, skill >= 0 && skill < kSkillChoices ? kTraceSkillWords[skill] : "?");
    TracePrint("# commands: camera %d prone %d reloading %d sprinting %d vaulting %d aiming %d aiming at %d\n", g_trace.hasCam, g_trace.hasProne,
               g_trace.hasReload, g_trace.hasSprint, g_trace.hasVault, g_trace.hasAiming, g_trace.hasAimingAt);
    TracePrint("# S t slot x y z heading health flags target doing leg way lof sees shots\n");
    Log("trace: writing this match to traces\\%s (camera %d, prone %d, reloading %d, sprinting %d, vaulting %d, aiming %d, aiming at %d)", name,
        g_trace.hasCam, g_trace.hasProne, g_trace.hasReload, g_trace.hasSprint, g_trace.hasVault, g_trace.hasAiming, g_trace.hasAimingAt);
}

// One of the plugin's own bullets for this slot's body (run and gun, a dive).
void TraceShot(uint32_t slot) {
    if (slot < kSlots) ++g_trace.shots[slot];
}

void TraceKill(uint32_t killer, uint32_t victim, unsigned long now) {
    if (g_trace.open) TracePrint("K %lu %u %u\n", TraceTime(now), killer, victim);
}

void TraceOrder(uint32_t slot, uint32_t hash, float x, float y, float z) {
    if (!g_trace.open || slot >= kSlots || g_trace.lastOrder[slot] == hash) return;
    g_trace.lastOrder[slot] = hash;
    const char* name = OrderName(hash);
    TracePrint("O %lu %u %s %.2f %.2f %.2f\n", TraceTime(g_orderNow), slot, name ? name : "?", x, y, z);
}

uint32_t TraceFlags(void* thread, uint32_t handle, bool human, int playerId) {
    uint32_t flags = 0;
    if (Call(thread, kIsPedDucking, handle).Bool()) flags |= kTraceDucking;
    if (Call(thread, kIsPedInCover, handle).Bool()) flags |= kTraceCover;
    if (Call(thread, kIsPedInAir, handle).Bool()) flags |= kTraceAir;
    if (Call(thread, kIsPedRagdoll, handle).Bool()) flags |= kTraceRagdoll;
    if (Call(thread, kIsPedGettingUp, handle).Bool()) flags |= kTraceGettingUp;
    if (Call(thread, kIsPedInMeleeCombat, handle).Bool()) flags |= kTraceMelee;
    if (g_trace.hasProne && Call(thread, kTraceProneCmd, handle).Bool()) flags |= kTraceProne;
    if (g_trace.hasReload && Call(thread, kTraceReloadCmd, handle).Bool()) flags |= kTraceReloading;
    if (g_trace.hasSprint && Call(thread, kTraceSprintCmd, handle).Bool()) flags |= kTraceSprinting;
    if (g_trace.hasVault && Call(thread, kTraceVaultCmd, handle).Bool()) flags |= kTraceVaulting;
    if (human) {
        if (Call(thread, kGetIsPlayerShootDodging, playerId).Bool()) flags |= kTraceDiving;
        if (Call(thread, kGetIsPlayerInBulletTime, playerId).Bool()) flags |= kTraceBulletTime;
        if (g_trace.hasAiming && Call(thread, kTraceAimingCmd, playerId).Bool()) flags |= kTraceAiming;
    } else if (g_trace.hasAimingAt && Call(thread, kTraceAimingAtCmd, playerId, handle).Bool()) {
        flags |= kTraceAimedAt;
    }
    return flags;
}

// Every frame while a trace is written: who fires (a shot lasts a frame or two, a sample every 100 ms would miss it).
void TraceFrameShots(void* thread) {
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        const uint32_t handle = slot == 0 ? g.player : (MemberIn(slot) ? BridgeSlotHandle(slot) : 0);
        if (!handle || !Call(thread, kDoesPedExist, handle).Bool()) {
            g_trace.shotLast[slot] = false;
            continue;
        }
        const bool firing = Call(thread, kIsPedShooting, handle).Bool();
        if (firing && !g_trace.shotLast[slot]) ++g_trace.shots[slot];
        g_trace.shotLast[slot] = firing;
    }
}

// Whether the bot (in `slot`, body `handle`, at `at` facing `heading`) could see the human at `human` now (see "sees"
// above). ClearSight keeps a pair under its lower slot, the human's 0, with the bodies as the bots name them: the
// human's is BridgeSlotHandle(0), not the player's own body handle.
int TraceSees(void* thread, uint32_t slot, uint32_t handle, const Spot& at, float heading, const Spot& human, unsigned long now) {
    const float dx = human.x - at.x, dy = human.y - at.y;
    if (dx * dx + dy * dy > kTraceSightWithin * kTraceSightWithin) return 0;
    float off = std::fabs(heading - std::atan2(-dx, dy) * 57.29578f);
    off = std::isfinite(off) ? std::fmod(off, 360.0f) : 0.0f;
    if (off > 180.0f) off = 360.0f - off;
    if (off > kTraceViewDeg) return 0;
    const uint32_t humanBody = BridgeSlotHandle(0);
    const KnownSight& k = g_knownSight[0][slot];
    if (k.at && k.a == humanBody && k.b == handle && g_orderNow - k.at <= kTraceSightFreshMs) return k.clear ? 1 : 0;
    if (g_trace.ownSightAt[slot] && now - g_trace.ownSightAt[slot] < kTraceOwnSightMs) return g_trace.ownSight[slot];
    g_trace.ownSightAt[slot] = now;
    g_trace.ownSight[slot] = Call(thread, kHasPedClearLosToPed, handle, humanBody).Bool() ? 1 : 0;
    ++g_trace.ownSights;
    return g_trace.ownSight[slot];
}

void TraceSample(void* thread, unsigned long now) {
    const unsigned long t = TraceTime(now);
    const int playerId = Call(thread, kGetPlayerId).Int();
    const uint32_t human = g.player;
    const bool humanThere = human && Call(thread, kDoesPedExist, human).Bool();
    const bool humanAlive = humanThere && !Call(thread, kIsPedDead, human).Bool();
    const Spot humanAt = humanAlive ? Where(thread, human) : Spot{};
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        Member* member = slot == 0 ? nullptr : MemberIn(slot);
        if (slot != 0 && !member) continue;
        const uint32_t handle = slot == 0 ? human : BridgeSlotHandle(slot);
        if (!handle || !Call(thread, kDoesPedExist, handle).Bool()) continue;
        const Spot at = Where(thread, handle);
        const float heading = Call(thread, kGetPedHeading, handle).Float();
        const int health = Call(thread, kGetPedHealth, handle).Int();
        uint32_t flags = TraceFlags(thread, handle, slot == 0, playerId);
        if (Call(thread, kIsPedDead, handle).Bool() || (member && member->hurt)) flags |= kTraceDown;
        if (g_trace.shots[slot] > 0) flags |= kTraceShooting;
        if (member && member->tk.diveStep != 0) flags |= kTraceDiving;
        if (member && member->tk.rollAt && now - member->tk.rollAt < 1500) flags |= kTraceRolling;
        int target = -1, doing = -1, leg = -1, way = -1, lof = -1, sees = -1;
        if (member) {
            if (member->name != g_trace.named[slot]) {
                g_trace.named[slot] = member->name;
                TracePrint("N %lu %u %s\n", t, slot, member->name);
            }
            target = member->target < kSlots ? (int)member->target : -1;
            doing = member->hurt ? 10 : (int)member->doing;
            leg = (int)member->mi.leg;
            way = (int)member->mi.legWay;
            lof = member->lastClear ? 1 : 0;
            if (humanAlive && !(flags & kTraceDown)) sees = TraceSees(thread, slot, handle, at, heading, humanAt, now);
            const char* word = DoingText(*member);
            if (word != g_trace.doing[slot]) {
                g_trace.doing[slot] = word;
                TracePrint("D %lu %u %s\n", t, slot, word);
            }
        }
        TracePrint("S %lu %u %.2f %.2f %.2f %.0f %d %x %d %d %d %d %d %d %d\n", t, slot, at.x, at.y, at.z, heading, health, flags, target, doing, leg, way,
                   lof, sees, g_trace.shots[slot]);
        g_trace.shots[slot] = 0;
        ++g_trace.samples;
    }
    if (g_trace.hasCam && humanThere) {
        const CommandResult rot = Call(thread, kTraceCamRot, 2);
        TracePrint("C %lu %.1f %.1f %.1f\n", t, rot.Float(0), rot.Float(1), rot.Float(2));
    }
}

// Once a frame in a match (SquadFrame), before the bots' own frame work.
void TraceFrame(void* thread, unsigned long now) {
    if (!g.match) return;
    if (!g_trace.tried) TraceOpen(now);
    if (!g_trace.open) return;
    PerfScope perfScope(PerfPart::Trace);
    TraceFrameShots(thread);
    if (now - g_trace.lastSample >= kTraceEveryMs) {
        g_trace.lastSample = now;
        TraceSample(thread, now);
    }
    if (now - g_trace.lastFlush >= kTraceFlushMs || g_trace.used >= kTraceFlushAt) {
        g_trace.lastFlush = now;
        TraceFlush();
    }
}
