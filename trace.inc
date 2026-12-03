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
//   O t slot order x y z                                                     an order given to a bot's body (see TraceOrder)
//   N t slot name                                                            a bot's name, when it first shows (and on change)
// t is milliseconds since the trace began. For the human, target/doing/leg/way/lof/sees are -1.
// leg: the fight leg under way (mind.inc MindLeg: 1 on the move, 2 standing, 3 head shots, 4 a spray; 5 standing for
// aimed shots at an opponent that has not noticed the bot, situation 2), or 0 when the bot's latest thought did not
// keep one (it hides, dives, throws or travels). Traces before 2026-12-03 afternoon kept the last leg's number then.
// flags (hex): see kTrace* below. sees: whether the bot could see the human: 1 when the human is ahead of it (within
// kTraceViewDeg of where it faces), within kTraceSightWithin and the line between them is clear; 0 when not; -1 when
// not known (the human or the bot down). The line comes from the bot's own last sight test of the human when that is
// fresh, else from the trace's own test, at most every kTraceOwnSightMs for a bot (a test costs about 0.1-0.2 ms). The
// bots never see the trace's answers: the trace must not change what it measures.

const unsigned long kTraceEveryMs = 100, kTraceSightFreshMs = 450, kTraceOwnSightMs = 200, kTraceFlushMs = 2000;
const float kTraceViewDeg = 60.0f, kTraceSightWithin = 90.0f;
const size_t kTraceFlushAt = 48 * 1024;
enum : uint32_t {
    kTraceDucking = 0x1, kTraceCover = 0x2, kTraceAir = 0x4, kTraceRagdoll = 0x8, kTraceGettingUp = 0x10, kTraceMelee = 0x20,
    kTraceDiving = 0x40, kTraceBulletTime = 0x80, kTraceProne = 0x100, kTraceReloading = 0x200, kTraceSprinting = 0x400,
    kTraceAiming = 0x800, kTraceDown = 0x1000, kTraceShooting = 0x2000, kTraceRolling = 0x4000, kTraceVaulting = 0x8000,
    kTraceAimedAt = 0x10000,  // the human's aim is locked on this fighter
    kTraceHiding = 0x20000,   // a bot on its way out of its opponent's sight, or waiting there (squad.cpp Hides)
    kTraceNoticed = 0x40000   // a bot that counts itself aimed at by the human just now (mind.inc AimsAtMe; trace version 2 on)
};
const int kTraceSteadyLeg = 5;  // (the leg field's number for situation 2's standing leg)
// Commands looked up once per match; their answers go into the trace only when the game has them (the usual script
// names, hashed as the game hashes them). r278 (2026-12-02): the game has the camera, reloading, vaulting and both
// targetting commands; it has no IS_PED_PRONE, IS_PED_SPRINTING or IS_PLAYER_FREE_AIMING (sprint is told from speed).
enum TraceCmd { kCmdCamera, kCmdProne, kCmdReload, kCmdSprint, kCmdVault, kCmdAiming, kCmdAimingAt, kTraceCmds };
const struct {
    uint32_t hash;
    const char* word;  // (in the file's head and the log)
} kTraceCmd[kTraceCmds] = {
    {0x13A010B5, "camera"},     // GET_GAMEPLAY_CAM_ROT (2) -> pitch, roll, yaw (checked: yaw in degrees)
    {0x02C2A6C3, "prone"},      // IS_PED_PRONE (body)
    {0x961E1745, "reloading"},  // IS_PED_RELOADING (body)
    {0x4F3E0633, "sprinting"},  // IS_PED_SPRINTING (body)
    {0xC3169BDA, "vaulting"},   // IS_PED_VAULTING (body)
    {kIsPlayerTargettingAnything, "aiming"},  // IS_PLAYER_TARGETTING_ANYTHING (player)
    {kIsPlayerTargettingPed, "aiming at"},    // IS_PLAYER_TARGETTING_PED (player, body)
};

struct TraceState {
    bool tried = false;  // this match's trace was looked at (the file opened, or not wanted)
    unsigned long startedAt = 0, lastSample = 0, lastFlush = 0;
    bool has[kTraceCmds] = {};
    int shots[kSlots] = {};          // shots since the last sample: frames the body began firing in, and the plugin's own bullets
    bool shotLast[kSlots] = {};      // ... whether it fired in the frame before
    const char* doing[kSlots] = {};  // a bot's last word for what it does
    const char* named[kSlots] = {};  // the name last written for a slot
    uint32_t lastOrder[kSlots] = {};  // the last order written for a slot, and its place
    float lastOrderAt[kSlots][3] = {};
    unsigned long ownSightAt[kSlots] = {};  // the trace's own sight tests of the human: when, and the answer
    int ownSight[kSlots] = {};
    long long samples = 0, ownSights = 0;
};
TraceState g_trace;  // (small: reset by assigning a fresh one)
LabFile g_traceFile;

bool TraceWanted() { return LabOption("trace") || LabFileThere(L"MP3Kex.trace"); }

// Asks one of the commands above about a body or the player, when the game has it.
template <typename... Args>
bool TraceAsk(void* thread, TraceCmd cmd, Args... args) {
    return g_trace.has[cmd] && Call(thread, kTraceCmd[cmd].hash, args...).Bool();
}

unsigned long TraceTime(unsigned long now) { return now - g_trace.startedAt; }

// The trace of the present match ends (the match summed up, or the library taken out); the next match opens the next.
void TraceClose(const char* why, unsigned long now) {
    if (g_traceFile.IsOpen()) {
        g_traceFile.Print("# end (%s) after %lu ms, %lld sample(s)\n", why, TraceTime(now), g_trace.samples);
        g_traceFile.Close();
        const double seconds = (double)TraceTime(now) / 1000.0;
        Log("trace: closed (%s): %lld sample(s), %.1f MB; %lld sight test(s) of its own (%.1f a second)", why, g_trace.samples,
            (double)g_traceFile.Bytes() / 1048576.0, g_trace.ownSights, seconds > 0 ? (double)g_trace.ownSights / seconds : 0.0);
    }
    g_trace = TraceState{};
    g_trace.tried = true;  // (until the next match starts: TraceMatchStart)
}

// A match begins: its trace is opened at its first frame, when wanted. (The one before was closed when that match
// was summed up.)
void TraceMatchStart() { g_trace = TraceState{}; }

void TraceOpen(unsigned long now) {
    g_trace.tried = true;
    if (!TraceWanted()) return;
    char name[96], stamp[96];
    if (!g_traceFile.Open("trace", g.level, name, stamp, sizeof name)) {
        Log("trace: could not make the trace file %s", name);
        return;
    }
    g_trace.startedAt = now;
    g_trace.lastFlush = now;
    char head[160] = "", log[160] = "";
    size_t inHead = 0, inLog = 0;
    for (int i = 0; i < kTraceCmds; ++i) {
        g_trace.has[i] = NativeHandler(kTraceCmd[i].hash) != nullptr;
        inHead += (size_t)snprintf(head + inHead, sizeof head - inHead, " %s %d", kTraceCmd[i].word, g_trace.has[i]);
        inLog += (size_t)snprintf(log + inLog, sizeof log - inLog, "%s%s %d", i ? ", " : "", kTraceCmd[i].word, g_trace.has[i]);
    }
    g_traceFile.Print("# mp3kex-trace 2\n# logic build %s %s\n# local time %s\n", __DATE__, __TIME__, stamp);
    g_traceFile.Print("# level %d game mode %d deathmatch %d payne killer %d bots wanted %d skill %s\n", g.level, g.gameMode, g.deathmatch ? 1 : 0,
                      g.payneKiller ? 1 : 0, g.wanted, SkillWord(SettingsNow().skill));
    g_traceFile.Print("# commands:%s\n", head);
    g_traceFile.Print("# S t slot x y z heading health flags target doing leg way lof sees shots\n");
    Log("trace: writing this match to traces\\%s (%s)", name, log);
}

// One of the plugin's own bullets for this slot's body (run and gun, a dive).
void TraceShot(uint32_t slot) {
    if (slot < kSlots) ++g_trace.shots[slot];
}

void TraceKill(uint32_t killer, uint32_t victim, unsigned long now) { g_traceFile.Print("K %lu %u %u\n", TraceTime(now), killer, victim); }

// An order is written when it is another kind than the slot's last, or the same kind to another place: a fight's
// legs are one move order after another, and each shows. (Traces before 2026-12-03 evening wrote an order only when
// its kind changed.)
const float kTraceOrderMoved = 0.5f;
void TraceOrder(uint32_t slot, uint32_t hash, float x, float y, float z) {
    if (!g_traceFile.IsOpen() || slot >= kSlots) return;
    float* const last = g_trace.lastOrderAt[slot];
    if (g_trace.lastOrder[slot] == hash && Between({last[0], last[1], last[2]}, {x, y, z}) < kTraceOrderMoved) return;
    g_trace.lastOrder[slot] = hash;
    last[0] = x, last[1] = y, last[2] = z;
    const char* name = OrderName(hash);
    g_traceFile.Print("O %lu %u %s %.2f %.2f %.2f\n", TraceTime(g_orderNow), slot, name ? name : "?", x, y, z);
}

uint32_t TraceFlags(void* thread, uint32_t handle, bool human, int playerId) {
    uint32_t flags = 0;
    if (Call(thread, kIsPedDucking, handle).Bool()) flags |= kTraceDucking;
    if (Call(thread, kIsPedInCover, handle).Bool()) flags |= kTraceCover;
    if (Call(thread, kIsPedInAir, handle).Bool()) flags |= kTraceAir;
    if (Call(thread, kIsPedRagdoll, handle).Bool()) flags |= kTraceRagdoll;
    if (Call(thread, kIsPedGettingUp, handle).Bool()) flags |= kTraceGettingUp;
    if (Call(thread, kIsPedInMeleeCombat, handle).Bool()) flags |= kTraceMelee;
    if (TraceAsk(thread, kCmdProne, handle)) flags |= kTraceProne;
    if (TraceAsk(thread, kCmdReload, handle)) flags |= kTraceReloading;
    if (TraceAsk(thread, kCmdSprint, handle)) flags |= kTraceSprinting;
    if (TraceAsk(thread, kCmdVault, handle)) flags |= kTraceVaulting;
    if (human) {
        if (Call(thread, kGetIsPlayerShootDodging, playerId).Bool()) flags |= kTraceDiving;
        if (Call(thread, kGetIsPlayerInBulletTime, playerId).Bool()) flags |= kTraceBulletTime;
        if (TraceAsk(thread, kCmdAiming, playerId)) flags |= kTraceAiming;
    } else if (TraceAsk(thread, kCmdAimingAt, playerId, handle)) {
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
// above). The bots name the human's body BridgeSlotHandle(0), not the player's own body handle.
int TraceSees(void* thread, uint32_t slot, uint32_t handle, const Spot& at, float heading, const Spot& human, unsigned long now) {
    if (BetweenFlat(at, human) > kTraceSightWithin || AngleOff(heading, HeadingTo(at, human)) > kTraceViewDeg) return 0;
    const uint32_t humanBody = BridgeSlotHandle(0);
    const int known = KnownClearSight(0, humanBody, slot, handle, kTraceSightFreshMs);
    if (known >= 0) return known;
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
                g_traceFile.Print("N %lu %u %s\n", t, slot, member->name);
            }
            target = member->target < kSlots ? (int)member->target : -1;
            doing = member->hurt ? 10 : (int)member->doing;
            const Mind& mi = member->mi;
            leg = !LegKept(*member) ? (int)kLegNone : mi.leg == kLegStand && mi.legSteady ? kTraceSteadyLeg : (int)mi.leg;
            if (member->hideUntil) flags |= kTraceHiding;
            if (AimsAtMe(*member, 0, now)) flags |= kTraceNoticed;
            way = (int)mi.legWay;
            lof = member->lastClear ? 1 : 0;
            if (humanAlive && !(flags & kTraceDown)) sees = TraceSees(thread, slot, handle, at, heading, humanAt, now);
            const char* word = DoingText(*member);
            if (word != g_trace.doing[slot]) {
                g_trace.doing[slot] = word;
                g_traceFile.Print("D %lu %u %s\n", t, slot, word);
            }
        }
        g_traceFile.Print("S %lu %u %.2f %.2f %.2f %.0f %d %x %d %d %d %d %d %d %d\n", t, slot, at.x, at.y, at.z, heading, health, flags, target, doing, leg,
                          way, lof, sees, g_trace.shots[slot]);
        g_trace.shots[slot] = 0;
        ++g_trace.samples;
    }
    if (g_trace.has[kCmdCamera] && humanThere) {
        const CommandResult rot = Call(thread, kTraceCmd[kCmdCamera].hash, 2);
        g_traceFile.Print("C %lu %.1f %.1f %.1f\n", t, rot.Float(0), rot.Float(1), rot.Float(2));
    }
}

// Once a frame in a match (SquadFrame), before the bots' own frame work.
void TraceFrame(void* thread, unsigned long now) {
    if (!g_trace.tried) TraceOpen(now);
    if (!g_traceFile.IsOpen()) return;
    PerfScope perfScope(PerfPart::Trace);
    TraceFrameShots(thread);
    if (now - g_trace.lastSample >= kTraceEveryMs) {
        g_trace.lastSample = now;
        TraceSample(thread, now);
    }
    if (now - g_trace.lastFlush >= kTraceFlushMs || g_traceFile.Buffered() >= kTraceFlushAt) {
        g_trace.lastFlush = now;
        g_traceFile.Flush();
    }
}
