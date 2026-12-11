// Max Payne 3 KEX, squad.cpp: how a bot fights and moves, the way players of this game do (included after damage.inc).
//
// The cycle, every thought (Think) of a living bot:
//   1. Senses: what it sees (the way it faces, and where it last looked aside: MindLook), whom it hears, who just hit
//      it (MindHit). Sight lines are asked once per pair and tick (ClearSight).
//   2. Threat: the opponent to fight is the one it already fights, unless one in sight is much nearer (MindThreat in
//      ChooseTarget) or someone hits it from where it was not looking (whoHit): it turns on them.
//   3. Reflexes: hit from unseen, it flicks round and sprays at them after its reaction time (MindFlick); hit hard
//      lately, it changes how it fights (a dive out, or wide steps away: MindHit); a strong bot that comes round a
//      corner into a fight it knows is there comes in diving (MindEntry).
//   4. Fight (MindFight): never standing still to aim. It fights in legs of a second or two: running across the line
//      of fire or keeping its weapon's distance with its gun up, the plugin pulling the trigger at the gun's own rate
//      frame by frame (run and gun: MindFrame), through the whole magazine, a reload on the run, and on; now and then a
//      roll out of the line of fire; a weak bot now and then standing for a burst, a strong one at range now and then a
//      few aimed shots at the head. Only the weakest fires short bursts. Its aim settles on a new opponent over a
//      moment (sure shots come more often the longer it tracks them). A leg that gets nowhere (a wall) is cut short.
//   5. Travel: sprinting when nobody is expected; on the way with its eyes open (it looks left, right and to where it
//      last saw somebody, as a player checks corners) and at a run once somebody is about (TravelPace, MindLook).
// The skill (kMindSkills) makes all of this slower, rarer and plainer for weak bots and quicker and wiser for strong
// ones. The ways of firing on the move are judged per match by how often the body is seen firing, frame by frame
// (MindJudge); the game's fire command is judged against real bullets the same way (MindRunFire).
// Lab words: nomind (the earlier fighting: standing bursts and a step between them), mindlog, way0/way1/way2/way3 (one
// way of firing on the move: run and gun, walk-while-aiming, walk-while-shooting, steps and bursts), runbullets (run
// and gun with real bullets from the first shot), nolook, nosprint, sprintall, notap, noflick, nochange,
// tapunderfire (head shots under fire too, as before), standspray (a spray at an unseen shooter stands), aimfire (the
// aiming task of run and gun and of a moving spray fires too, as in 1.2.0; also with brain = classic), quietturns (run
// and gun's aiming task with and without fire of its own in turn).

const uint32_t kTaskLookAtCoord = 0x7B784DD8;           // (body, x, y, z, ms, flags)
const uint32_t kHasPedBeenDamagedByPed = 0xEA58F6FB;    // (body, other, 0)
const uint32_t kClearPedLastDamageEntity = 0xBDB4D36B;  // (body)
const uint32_t kTaskShootAtCoord = 0x601C22E3;          // (body, x, y, z, ms, firing pattern, yes/no, yes/no): as TASK_SHOOT_AT_PED
const int kSprintPace = 4;   // the aiming and moving tasks' sprint: on the way only, never with the gun (gun.inc)
const int kRunGunPace = 3;   // ... and their run, the pace of every leg of a fight

struct MindSkill {
    int standPct;                      // a leg is a standing burst instead of fire on the move
    unsigned long legFrom, legTo;      // how long a leg on the move lasts
    float stepTimes;                   // its skill's step, times this
    unsigned long settleMs;            // its aim settles on a new opponent over this long ...
    int settleFrom;                    // ... with this part (of 100) of its sure shots at first
    int tapPct;                        // at range, a leg is a few aimed shots at the head instead
    unsigned long flickMs;             // hit from unseen: it turns on them after this long ...
    int flickPct;                      // ... this often ...
    unsigned long sprayMs;             // ... and sprays this long
    unsigned long lookFrom, lookTo;    // on the way: a look aside this often
    int lookKnownPct;                  // ... at where it last saw an opponent instead of a plain side
    int sprintPct;                     // a way is sprinted when nobody is expected
    int changePct;                     // hit hard: it changes how it fights
    int entryPct;                      // round a corner into a fight it knows: it dives in
};
const MindSkill kMindSkills[] = {
    // stand  leg ms      step  settle from tap flick  %  spray  look ms     known sprint change entry
    // (Owner 2026-12-09: "the movement should never stop": a standing leg is a rare habit of the weakest only, and a
    // hit from out of sight is always answered from Dead on Arrival up. Their game of 2026-12-07 had 153 standing
    // bursts in 9 minutes and 16 of 46 hits from out of sight not answered.)
    {8, 1500, 2300, 0.80f, 2600, 30, 0, 900, 80, 900, 3000, 4500, 0, 45, 15, 0},     // Fugitive
    {0, 1300, 2000, 0.90f, 2000, 40, 0, 700, 90, 1100, 2400, 3800, 10, 60, 30, 0},   // Hard-Boiled
    {0, 1100, 1800, 1.00f, 1600, 50, 0, 550, 100, 1200, 1800, 3000, 25, 75, 45, 0},  // Dead on Arrival
    {0, 950, 1600, 1.00f, 1200, 55, 0, 420, 100, 1300, 1400, 2400, 40, 90, 60, 10},  // Hardcore
    {0, 800, 1400, 1.10f, 900, 60, 15, 320, 100, 1400, 1000, 1900, 55, 100, 75, 30}, // Old School
    {0, 700, 1250, 1.15f, 700, 65, 25, 250, 100, 1500, 800, 1600, 65, 100, 85, 40},  // New York Minute
};
static_assert(sizeof kMindSkills / sizeof kMindSkills[0] == kSkillCount, "one mind per skill");

const float kTapFrom = 14.0f;          // head shots only from this far (nearer, a player sprays)
const unsigned long kTapMs = 700, kStepBurstStepMs = 700;
const int kWayJudge = 8;               // legs of a way before it is judged
const float kWayFiresAtLeast = 0.35f;  // ... the part of them that must fire a round
const float kWayNowhereAtMost = 0.75f; // ... and the part that may go nowhere
const unsigned long kWhoHitMs = 3500, kContactMs = 6000, kChangeEveryMs = 6000, kEvadeMs = 3000, kForceDiveMs = 1500;
const int kChangeLoss = 60;            // health lost in kHurtWindowMs that makes it change how it fights
const float kEntryFrom = 5.0f, kEntryTo = 16.0f;
const unsigned long kEntryLostMs = 8000;  // it lost sight of them at most this long ago
const float kLookFar = 12.0f;
const float kRunGunStepTimes = 1.7f;
const unsigned long kNowhereCutMs = 700;  // a leg on the move that has gone less than kNowhereMoved this long is cut short
const unsigned long kStandUpMs = 500;     // ... (longer by this when it began crouched: the body stands up first)
const float kNowhereMoved = 0.4f;
const unsigned long kStallLookMs = 600, kStallAfterMs = 1200;  // ... and one that moved less than kStallMoved in a look
const float kStallMoved = 0.5f;                                 // (after the first kStallAfterMs) is cut short too
const unsigned long kFrameEveryMs = 12;   // MindFrame at most this often (the game's scripts wait more than once a frame)
const int kForceToJudge = 40;             // the game's fire command: tries before it is judged ...
const uint32_t kForceSeenFrames = 6;     // ... seen firing within this many frames after it was given
// What a match learned about run and gun is kept for the next matches of this launch (the fire command).
bool g_runBulletsLearned = false;
const float kForceSeenAtLeast = 0.6f;     // ... and the part of them that must be seen firing (the aiming task fires by
                                          // itself too: about one frame in twelve, measured, so chance alone gives ~0.4)
// The weakest bots' bursts while running: rounds, then a pause.
const int kWeakBurstFrom = 3, kWeakBurstTo = 5;
const unsigned long kWeakBurstPauseMs = 450;
const int kWalkAtPct[] = {50, 35, 25, 12, 5, 2};  // a leg on the move goes straight at the opponent (the rework plan's skill table)
static_assert(sizeof kWalkAtPct / sizeof kWalkAtPct[0] == kSkillCount, "walking at the opponent, per skill");
// Situation 2: an opponent at least this far off that does not aim its way is shot at from a crouch, steadily, this
// often (per skill; the weakest do not think of it).
const float kUnnoticedFrom = 12.0f;
const int kUnnoticedPct[] = {0, 15, 35, 50, 60, 70};
// Down the sights at range, as players do: a long gun (rifle, sniper) on an opponent this far off walks with its gun
// up rather than running and firing from the hip, its steps shorter; a sniper on its own stands and aims. The stronger,
// the more often (lab words noads, adslog).
const float kAdsFrom = 18.0f, kAdsStepTimes = 0.6f;
const int kAdsPct[] = {0, 20, 35, 50, 60, 70};
static_assert(sizeof kAdsPct / sizeof kAdsPct[0] == kSkillCount, "down the sights per skill");
const unsigned long kSteadyMs = 2000;  // ... a leg of them at most this long (then it looks again)
const float kPushAlong = 0.8f;         // a leg while it pushes in on an opponent it has not hurt goes this much toward them
// A-D strafing (2026-12-09): within this far of an opponent it sees, this often per skill, a leg of 0.45 to 1.1 s
// straight across the line of fire, at most this far, the same side as the last one this often (in a hundred).
const float kStrafeTo = 30.0f, kStrafeStepMost = 3.2f;
const int kStrafePct[] = {20, 35, 50, 60, 65, 70};
static_assert(sizeof kStrafePct / sizeof kStrafePct[0] == kSkillCount, "strafing per skill");
const int kStrafeSameSidePct = 22;
const unsigned long kStrafeLegFromMs = 450, kStrafeLegToMs = 1100;
const unsigned long kBoxedInMs = 600;  // no room to move: a burst this long at most, then it looks again
// Return fire (2026-12-09): a shot held back this long while the body has not come round (its leg's aiming task faces
// elsewhere) ends the leg, and the next leg's aiming task turns it on the opponent.
const unsigned long kHeldTurnMs = 700;  // (longer than most strafe legs: those end by themselves)
const unsigned long kStillLookMs = 100;
const float kStillBodySpeed = 0.4f;
static_assert(sizeof kUnnoticedPct / sizeof kUnnoticedPct[0] == kSkillCount, "crouched shots at an unaware opponent, per skill");
// Situation 3: hit by someone it does not see, it gets out of their line to cover this often (the weakest do not).
const int kEvadeUnseenPct[] = {0, 20, 40, 60, 75, 90};
static_assert(sizeof kEvadeUnseenPct / sizeof kEvadeUnseenPct[0] == kSkillCount, "ways out of an unseen shooter's line, per skill");
const unsigned long kEvadeOwedMs = 2500;
// Fire back first (blind review 2, r393c: one bot shot back at 7 of its 22 hits within a second; a hit from afar sent
// it to cover, backing off, out of sight or to loot at once, its back to the shooter). Hit by the one it sees, a bot
// trades fire for this long (from the first hit of the exchange: kAnswerQuietMs without a hit starts a new one)
// before it hides, backs off or breaks off. A dive or a roll is still an answer. Lab word noanswer: the old way.
const unsigned long kAnswerQuietMs = 3000;
const unsigned long kAnswerFirstMs[] = {600, 800, 1000, 1200, 1300, 1400};
static_assert(sizeof kAnswerFirstMs / sizeof kAnswerFirstMs[0] == kSkillCount, "fire back first, per skill");
bool AnswersFirst(const Member& member, uint32_t target, unsigned long now) {
    const Mind& mi = member.mi;
    if (target == kSlots || !member.lastClear || !mi.answerFrom || now >= mi.whoHitUntil || mi.whoHit != target || LabOption("noanswer")) return false;
    return now - mi.answerFrom < kAnswerFirstMs[member.skill - kSkills];
}
// A quiet gun's reason, counted only while the film's fire log is on (spectate.inc SpecFireLog).
void Held(Mind& mi, HeldKind kind) {
    if (g.fireLog) ++mi.held[kind];
}
// The exchange's first answer is counted (and logged, a few a match, or all with lab word coverlog).
void AnswerCounted(Member& member, uint32_t target, unsigned long now) {
    Mind& mi = member.mi;
    if (mi.answerTold == mi.answerFrom) return;
    mi.answerTold = mi.answerFrom;
    if (++g.answers <= 12 || LabOption("coverlog")) {
        Log("squad: %s fires back at the player in slot %u first (hit by them %.1f s ago, %.0f m off)", member.name, (unsigned)target,
            (float)(now - mi.answerFrom) / 1000.0f, member.lastDistance);
    }
}
// The plugin's own bullets from a standing body are steadier, and steadier again from a crouch.
const float kStandSpread = 0.75f, kCrouchSpread = 0.85f, kSpraySpread = 1.4f;
const float kSniperMoveSpread = 2.5f;  // a sniper rifle fired on the move (blind review 2, r393c: kills at a run, 8 to 27 m)

const MindSkill& MindOf(const Member& member) { return kMindSkills[member.skill - kSkills]; }
int MagSize(const Member& member);
Spot AimPoint(void* thread, uint32_t targetHandle, const Spot& at, bool head);
unsigned long MindSpan(unsigned long from, unsigned long to) { return from + (to > from ? Dice((uint32_t)(to - from + 1)) : 0); }
float MindOff(float a, float b) {
    float off = std::fabs(a - b);
    off = std::isfinite(off) ? std::fmod(off, 360.0f) : 0.0f;
    return off > 180.0f ? 360.0f - off : off;
}
bool MindOn() { return !LabOption("nomind"); }
int MindAmmo(void* thread, const Member& member, uint32_t handle) { return Call(thread, kGetAmmoInPedWeapon, handle, member.weapon->hash).Int(); }

// The way of firing on the move in use (a lab word can fix one).
bool MindWayFixed() { return LabOption("way0") || LabOption("way1") || LabOption("way2") || LabOption("way3"); }
MindWay MindWayNow() {
    if (LabOption("way0")) return kWayRunGun;
    if (LabOption("way1")) return kWayAimFire;
    if (LabOption("way2")) return kWayShootMove;
    if (LabOption("way3")) return kWayStepBurst;
    return g.mi.way;
}
const char* const kWayNames[] = {"run and gun", "walk-while-aiming with fire", "walk-while-shooting", "steps between standing bursts"};
static_assert(sizeof kWayNames / sizeof kWayNames[0] == kWayCount, "a name per way");

// A way is judged once it has had enough legs: one whose legs mostly fire nothing (or go nowhere) gives way to the next.
void MindJudge() {
    const MindWay way = g.mi.way;
    // (Run and gun fires real bullets whenever the bot has a line on its target, so its firing is not in doubt: a leg
    // without a shot is one without a line, common in a match's first seconds. It is judged on its legs going
    // somewhere only, and over more legs: 8 legs once threw it out at a match's start, 2026-12-01.)
    const bool runGun = way == kWayRunGun;
    if (g.mi.wayJudged[way] || g.mi.legs[way] < (runGun ? 3 * kWayJudge : kWayJudge) || MindWayFixed()) return;
    g.mi.wayJudged[way] = true;
    const float fired = (float)g.mi.legsFired[way] / (float)g.mi.legs[way], nowhere = (float)g.mi.legsNowhere[way] / (float)g.mi.legs[way];
    const char* const* kNames = kWayNames;
    const bool bad = (!runGun && fired < kWayFiresAtLeast) || nowhere > kWayNowhereAtMost;
    if (bad && way + 1 < kWayCount) {
        g.mi.way = (MindWay)(way + 1);
        Log("squad: mind: %s fired in %.0f%% of %d legs and went nowhere in %.0f%%; bots fight with %s from now on", kNames[way], fired * 100.0f,
            g.mi.legs[way], nowhere * 100.0f, kNames[g.mi.way]);
    } else {
        Log("squad: mind: %s fired in %.0f%% of %d legs and went nowhere in %.0f%%; %s", kNames[way], fired * 100.0f, g.mi.legs[way], nowhere * 100.0f,
            bad ? "the last way, kept" : "kept");
    }
}

// The leg that is under way ends: what it fired and how far it went go into the match's measure.
void MindEndLeg(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Mind& mi = member.mi;
    if (mi.leg == kLegNone) return;
    (void)thread, (void)handle;
    const int rounds = mi.legFiring;  // (frames that saw it firing)
    const int looks = mi.legLooks;
    const int shots = mi.legShots;
    mi.legLooks = mi.legFiring = mi.legShots = 0;
    const unsigned long took = now - mi.legAt;
    switch (mi.leg) {
        case kLegMove: {
            const float moved = BetweenFlat(here, mi.legFrom);
            // (A leg went nowhere only when it had the time to go somewhere: one that another thought cut short at
            // once, a dive or a roll, did not.)
            const bool nowhere = moved < kMovedAtLeast && took >= kNowhereCutMs;
            ++g.mi.legs[mi.legWay];
            g.mi.legMs[mi.legWay] += took;
            g.mi.rounds[mi.legWay] += rounds;
            g.mi.legLooks[mi.legWay] += looks;
            g.mi.metres[mi.legWay] += moved;
            if (rounds || shots) ++g.mi.legsFired[mi.legWay];
            if (nowhere) ++g.mi.legsNowhere[mi.legWay];
            if (mi.legWay == kWayRunGun) {
                const int v = mi.legStraight ? 1 : 0;
                g.mi.aim.Add(v, moved, took);
                if (nowhere) ++g.mi.aimNowhere[v];
                g.mi.quiet.Add(mi.legQuiet ? 1 : 0, moved, took);
            }
            if (mi.legWay == g.mi.way) MindJudge();
            break;
        }
        case kLegStand:
            ++g.mi.stands;
            g.mi.standMs += took;
            g.mi.standRounds += rounds;
            g.mi.standLooks += looks;
            if (rounds) ++g.mi.standsFired;
            break;
        case kLegTap:
            ++g.mi.taps;
            g.mi.tapRounds += rounds;
            if (rounds) ++g.mi.tapsFired;
            if (!g.mi.tapOff && g.mi.taps >= 3 && !g.mi.tapsFired) {
                g.mi.tapOff = true;
                Log("squad: mind: the game's shoot-at-a-place task fired nothing in 3 aimed head shots; bots keep to their other ways");
            }
            break;
        default:
            break;
    }
    mi.leg = kLegNone;
}

// Before a leg: how sure its shots are (its skill's sure shots, coming in as its aim settles on this opponent).
void MindSure(void* thread, Member& member, uint32_t handle, uint32_t target, unsigned long now) {
    const MindSkill& ms = MindOf(member);
    const unsigned long tracked = now - member.mi.trackSince;
    const float settled = (tracked >= ms.settleMs ? 1.0f : ((float)ms.settleFrom + (100.0f - (float)ms.settleFrom) * (float)tracked / (float)ms.settleMs) / 100.0f) /
                          std::max(1.0f, member.mi.aimTimes);  // (its last shot's error: a fast opponent is no sure shot)
    const int trial = FireTrial(now);
    const bool sure = trial >= 0 ? trial == 2
                                 : LabOption("perfect") || (!LabOption("noperfect") && (float)Dice(100) < (float)ToolkitSure(member, target, now) * settled);
    Call(thread, kSetPedPerfectAccuracyOverride, handle, sure ? 1 : 0);
}

// A place for a leg on the nav data (bot rework M1, fight moves on the mesh): about `step` away in the wanted direction
// (as MovePlace: `side` across the line of fire, `along` toward the opponent), that the body walks to in about a straight
// line (its way along the nav links is hardly longer than the line), and from where it still sees the opponent (the
// sight table; `hide`: from where it does not). False when the level has no nav data or nothing fits.
const float kLegWayLonger = 1.3f;   // a leg's way along the links may be this much longer than the straight line
const float kLegAhead = 0.55f;      // ... and must go this much in the wanted direction (the cosine)
bool NavLegPlace(const Spot& here, const Spot& foe, float towardX, float towardY, int side, float along, float step, bool hide, unsigned long now,
                 Spot* to) {
    if (!NavReady() || LabOption("nonavlegs")) return false;
    const int from = NavPointAt(here, 2.0f);
    if (from < 0) return false;
    float wantX, wantY;
    if (!MoveWay(towardX, towardY, side, along, &wantX, &wantY)) return false;
    int points[128];
    float way[128];
    const int count = NavReach(from, step * 1.6f, points, way, 128, true, now);  // (the aiming task walks: no vaults)
    int best = -1;
    float bestScore = -1e9f;
    for (int i = 1; i < count; ++i) {
        const Spot at = NavSpot(points[i]);
        const float dx = at.x - here.x, dy = at.y - here.y, flat = std::sqrt(dx * dx + dy * dy);
        if (flat < step * 0.5f || flat > step * 1.4f || way[i] > flat * kLegWayLonger + 0.5f) continue;
        const float ahead = (dx * wantX + dy * wantY) / flat;
        if (ahead < kLegAhead) continue;
        const bool seen = NavSeenFrom(points[i], foe, false);
        float score = ahead - 0.5f * std::fabs(flat - step) / step + (seen != hide ? 0.6f : 0.0f) + 0.1f * (float)Dice(100) / 100.0f;
        if (hide && (NavFlags(points[i]) & kNavCover)) score += 0.3f;
        if (score > bestScore) bestScore = score, best = points[i];
    }
    if (best < 0) return false;
    *to = NavSpot(best);
    return true;
}

// A place for a leg `step` m across the line to the opponent at `there` (toward: the unit way to them) and `along` it
// (minus: away): from the nav data on side `*side` of that line, then on the other (out of the opponent's sight when
// `hide`), else where the ground allows (MovePlace) the same way round, `tries` times (from the third on half as far).
// Side 0 is along the line itself. *side becomes the side of the place found. The answer says where the place came from.
enum class PlaceFrom : uint8_t { Nowhere, Nav, Ground };
PlaceFrom AcrossPlace(void* thread, uint32_t handle, const Spot& here, const Spot& there, float towardX, float towardY, int* side, float along,
                 float step, bool hide, int tries, unsigned long now, Spot* to) {
    for (int i = 0; i < (*side ? 2 : 1); ++i) {
        const int tried = i ? -*side : *side;
        if (!NavLegPlace(here, there, towardX, towardY, tried, along, step, hide, now, to)) continue;
        *side = tried;
        return PlaceFrom::Nav;
    }
    for (int i = 0; i < tries; ++i) {
        const int tried = i & 1 ? -*side : *side;
        if (!MovePlace(thread, handle, here, towardX, towardY, tried, along, i < 2 ? step : step * 0.5f, to)) continue;
        *side = tried;
        return PlaceFrom::Ground;
    }
    return PlaceFrom::Nowhere;
}

// The aiming task's way of going on this leg: straight, not by the game's own routes (as the story gives it). The lab
// tried both in turn over three matches (2026-12-03): straight 1.29, 1.03 and 1.82 m/s, by the routes 0.90, 0.64 and
// 0.92, with no more legs going nowhere. Lab words: aimroute (by the routes, as 1.2.0), aimturns (both in turn again).
bool AimStraight() {
    if (Classic("aimroute")) return false;
    if (LabOption("aimturns")) return g.mi.aim.Next();
    return true;
}

// Whether the aiming task of a leg is given fire of its own (the plugin fires the leg's bullets either way). In the
// morning's lab matches (2026-12-03) the body stood still for a quarter of its run and gun time, mostly while it had a
// clear line, as if the task stopped it to shoot. Given in turn, with and without (level 40, 7 bots, that afternoon),
// the legs without went 1.16 m/s against 0.79 and the body was still at 16% of the looks against 21%: so the task
// has none. Classic or lab word aimfire: it fires, as in 1.2.0. Lab word quietturns: with and without in turn
// (MindSummary).
const float kStandsStill = 0.3f;  // m/s; slower is standing still (as the trace's scorecard has it)
bool TaskFires() { return Classic("aimfire"); }
bool AimQuiet() {
    if (LabOption("quietturns")) return g.mi.quiet.Next();
    return !TaskFires();
}

// Whether the opponent in `slot` aims at this bot just now, as far as a player could tell: a bot that fights it with a
// clear line, or the human shooting its way or with its aim locked on it (brain.inc HumanLook).
bool AimsAtMe(const Member& member, uint32_t slot, unsigned long now) {
    if (slot == 0) return g.br.humanAimsAt == member.slot && now < g.br.humanAimsAtUntil;
    const Member* other = MemberIn(slot);
    return other && other->target == member.slot && other->lastClear && other->doing == Doing::Shooting;
}

// Whether the opponent is on to the bot: it was hit lately, or the opponent aims its way. Situation 2 (aimed shots from
// a crouch at an opponent some way off) is for one that is not, and ends once it is.
bool Alerted(const Member& member, uint32_t target, unsigned long now) { return now - member.hurtAt <= kHitAlertsMs || AimsAtMe(member, target, now); }

// A standing or spraying leg's fire for `ms`: the gun up at the opponent, and the plugin's own bullets at the gun's
// rate until fireUntil (MindFrame). The game's shoot task fired in one standing burst in five (measured 2026-12-02);
// the classic brain, or lab word standtask, has it fire instead, as 1.2.0 did.
const unsigned long kAimLongerMs = 300;  // (the gun stays up a little past the last shot)
void StandFire(void* thread, Mind& mi, uint32_t handle, uint32_t targetHandle, unsigned long ms, unsigned long now) {
    if (Classic("standtask")) Call(thread, kTaskShootAtPed, handle, targetHandle, (int)ms, kFiringPattern, 1, 0, 0);
    else Call(thread, kTaskAimGunAtPed, handle, targetHandle, (int)(ms + kAimLongerMs), 0);
    mi.fireUntil = now + ms;
}

// A new leg of the fight.
// Hit a moment ago: a player keeps moving then (review 4, r398c: a bot stood firing 3 s while hit four times). A
// standing leg is not begun, and one under way ends at the hit (MindFight). Lab word standhit: as before.
const unsigned long kHitMovesMs = 2500;
bool HitLately(const Member& member, unsigned long now) {
    return member.dm.hitAt && now - member.dm.hitAt < kHitMovesMs && !LabOption("standhit");
}
bool HitSince(const Member& member, unsigned long since, unsigned long now) { return member.dm.hitAt > since && HitLately(member, now); }

void MindStartLeg(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    PerfScope perfScope(PerfPart::Leg);
    Mind& mi = member.mi;
    const MindSkill& ms = MindOf(member);
    int ammo = MindAmmo(thread, member, handle);
    if (ammo < kStartAmmo / 2) {
        Call(thread, kAddAmmoToPed, handle, member.weapon->hash, kStartAmmo / 2, 0);
        ammo = MindAmmo(thread, member, handle);
    }
    mi.legAmmo = ammo;
    mi.legAt = now;
    mi.legFrom = here;
    mi.legWhom = targetHandle;
    if (FireTrial(now) >= 0 || !LabOption("nocustomfire")) SetFire(thread, member, handle, now);
    MindSure(thread, member, handle, target, now);
    const MindWay way = MindWayNow();
    const bool evading = now < mi.evadeUntil;
    // A few aimed shots at the head (the strong ones, at range, when the game's task fires), only while the opponent is
    // not on to the bot: standing to aim at the head while hit or aimed at, bots stood still under fire 8 s a match on
    // level 59 (2026-12-03 lab). Then it fights on the move. Lab word tapunderfire: they stand for them anyway.
    const bool tap = !evading && ms.tapPct && !g.mi.tapOff && !LabOption("notap") && member.lastDistance >= kTapFrom && Dice(100) < (uint32_t)ms.tapPct;
    // (Since 2026-12-09 the head shots at range, the aimed shots at an unaware opponent and a sniper's aim are all taken
    // on the move, down the sights: the leg below, and the aim model's head shots do the rest. Lab word oldstand: they
    // stand for them, as before.)
    const bool oldStand = LabOption("oldstand");
    const bool standTap = tap && oldStand;
    if (tap && !standTap) ++g.mi.tapsMoving;
    if (standTap && Alerted(member, target, now) && !LabOption("tapunderfire")) {
        ++g.mi.tapsUnderFire;
    } else if (standTap) {
        const Spot aim = AimPoint(thread, targetHandle, Where(thread, targetHandle), true);
        ToolkitStand(thread, member, handle);
        Call(thread, kSetPedPerfectAccuracyOverride, handle, 1);
        Call(thread, kTaskShootAtCoord, handle, aim.x, aim.y, aim.z, (int)kTapMs, kFiringPattern, 1, 0);
        mi.leg = kLegTap;
        mi.legUntil = now + kTapMs;
        member.lastOrder = member.burstAt = now;
        return;
    }
    // Situation 2 of the rework: an opponent some way off that has not noticed it (it aims elsewhere), while the bot
    // is not under fire and sees no other: aimed shots from a crouch rather than on the run (the stronger, the more often).
    const bool oldLegs = Classic("oldlegs");  // (1.2.0's legs: no walking straight at, no closing in, standing bursts among several)
    const bool steady = !evading && member.foesSeen <= 1 && member.lastDistance >= kUnnoticedFrom && !Classic("nosteady") &&
                        !Alerted(member, target, now) && Dice(100) < (uint32_t)kUnnoticedPct[member.skill - kSkills];
    const bool unnoticed = steady && oldStand;
    // A standing burst: the weak ones' habit; one in two legs with the plainest way. Never with several opponents in
    // sight (situation 5: keep moving).
    const bool stepBurst = way == kWayStepBurst;
    const bool longGun = CarriesSniper(member) || KitOf(*member.weapon) == kRifle;
    const bool ads = (!evading && longGun && !LabOption("noads") && member.lastDistance >= kAdsFrom && Dice(100) < (uint32_t)kAdsPct[member.skill - kSkills]) ||
                     (tap && !standTap) || (steady && !unnoticed);
    const bool sniperAims = ads && CarriesSniper(member) && member.foesSeen <= 1 && oldStand;
    if (ads) ++g.mi.adsLegs;
    const bool stand = LabOption("standfight") || (g.runAndStun && member.special) || unnoticed || sniperAims ||
                       (!evading && !HitLately(member, now) && (oldLegs || member.foesSeen <= 1) &&
                        (stepBurst ? !mi.stepNext : Dice(100) < (uint32_t)ms.standPct));
    if (!stand) {
        // On the move, gun up and firing: to a side of the line of fire, keeping the weapon's distance (the third skill
        // up), the other side when it was hit on the last leg (the fourth up), anybody's guess which side for the
        // strong ones; wide and away while it evades.
        const Spot there = Where(thread, targetHandle);
        float towardX = there.x - here.x, towardY = there.y - here.y;
        const float length = std::sqrt(towardX * towardX + towardY * towardY);
        if (length >= 0.5f) {
            towardX /= length, towardY /= length;
            const bool hitOnLeg = member.skill->turnsWhenHit && member.dm.hitAt >= mi.legAt - 1500;
            const bool guess = member.skill->mindsRange || PersonaOf(member) == Persona::Wildcard;
            int side = hitOnLeg || !guess ? -mi.legSide : Dice(2) ? 1 : -1;
            if (!side) side = Dice(2) ? 1 : -1;  // (after a leg straight at the opponent)
            float along = 0;
            const float suits = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
            if (member.skill->mindsRange) {
                if (member.lastDistance > suits * kRangeFar) along = kMoveBias;
                else if (member.lastDistance < suits * kRangeNear) along = -kMoveBias;
            }
            // Farther than it would stand and shoot from: it closes in as it fires, across the line of fire. The weak
            // ones now and then walk straight at their opponent instead, a beginner's habit (kWalkAtPct).
            if (!oldLegs && member.lastDistance > suits) along = std::max(along, kMoveBias);
            const bool walksAt = !oldLegs && !evading && Dice(100) < (uint32_t)kWalkAtPct[member.skill - kSkills];
            if (walksAt) side = 0, along = 1.0f;
            // (Shooting that hurt nobody for a while: it pushes in on them, still firing: squad.cpp's push.)
            if (!evading && Pushing(member, now)) along = std::max(along, kPushAlong), ++g.mi.pushLegs;
            along = std::max(-1.0f, std::min(1.0f, along + member.traits->leans));
            float step = member.skill->step * ms.stepTimes * (0.75f + 0.05f * (float)Dice(11));
            if (way == kWayRunGun && !ads) step *= kRunGunStepTimes;  // (it runs, as players do, rather than stepping)
            if (ads) step *= kAdsStepTimes;
            if (evading) along = -0.6f, step *= 1.4f;
            // A-D strafing while it trades fire at mid range (owner 2026-12-09: "A-D movement patterns are useful when
            // facing an enemy, and even if they ADS, they should move around"): a short leg across the line of fire,
            // the other side next, now and then the same side again so the rhythm is not a clock. Lab word nostrafe.
            const bool strafe = !evading && !walksAt && member.lastClear && member.lastDistance <= kStrafeTo && !LabOption("nostrafe") &&
                                Dice(100) < (uint32_t)kStrafePct[member.skill - kSkills];
            if (strafe) {
                side = Dice(100) < kStrafeSameSidePct ? (mi.legSide ? mi.legSide : 1) : (mi.legSide ? -mi.legSide : (Dice(2) ? 1 : -1));
                along = std::max(-0.25f, std::min(0.25f, along));
                step = std::min(step, kStrafeStepMost) * (ads ? 0.8f : 1.0f);
                ++g.mi.strafeLegs;
            }
            Spot to{};
            const PlaceFrom from = AcrossPlace(thread, handle, here, there, towardX, towardY, &side, along, step, evading, 4, now, &to);
            if (from == PlaceFrom::Nav) ++g.mi.navLegs;  // (fight legs only, not sprays: MindSummary)
            bool found = from != PlaceFrom::Nowhere;
            for (int i = 0; i < 2 && !found; ++i) {
                const float toward = (along < 0) == (i == 0) ? -1.0f : 1.0f;
                found = MovePlace(thread, handle, here, towardX, towardY, 0, toward, step * 0.6f, &to);
            }
            if (found) {
                mi.legFromCrouch = member.tk.crouched && !oldLegs;
                ToolkitStand(thread, member, handle);
                // (The aiming task's run, never its sprint: a sprinting body faces the way it runs and its gun is down. Run and
                // gun once took the sprint for being faster, 4.1 m/s against 2.9 (2026-12-03), and its bullets then left
                // bodies running away from their opponent: "firing with their backs", the owner, 2026-12-04.)
                mi.legStraight = way == kWayRunGun && AimStraight();
                mi.legQuiet = way == kWayRunGun && AimQuiet();
                if (way == kWayShootMove) Call(thread, kTaskGoToCoordWhileShooting, handle, to.x, to.y, to.z, 3, 0.5f, 40.0f, targetHandle, 1);
                else if (ads) Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, kSlowPace, mi.legQuiet ? 0 : 1, 0.5f, 0, mi.legStraight ? 0 : 1, 0);
                else Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, kRunGunPace, mi.legQuiet ? 0 : 1, 0.5f, 0, mi.legStraight ? 0 : 1, 0);
                if (ads && LabOption("adslog")) Log("squad: %s walks down its sights at slot %u, %.0f m away", member.name, (unsigned)target, member.lastDistance);
                mi.legCheckAt = now, mi.legCheckSpot = here;
                mi.leg = kLegMove;
                mi.legWay = way;
                mi.legTo = to;
                mi.legSide = side;
                const unsigned long legMs = strafe ? MindSpan(kStrafeLegFromMs, kStrafeLegToMs) : MindSpan(ms.legFrom, ms.legTo);
                mi.legUntil = now + (stepBurst ? kStepBurstStepMs : way == kWayRunGun && !strafe ? legMs * 3 / 2 : legMs);
                if (way == kWayRunGun && mi.magLeft <= 0) mi.magLeft = MagSize(member);
                mi.stepNext = false;
                member.lastOrder = now;
                return;
            }
            ++g.movesNoRoom;
        }
    }
    // Standing (crouched behind something when it can, or on purpose at an unaware opponent): its gun up at them and
    // the plugin's own bullets at the gun's rate for the burst (StandFire), its whole magazine for all but the weakest.
    const float standsWithin = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
    if (unnoticed) {
        ToolkitCrouchNow(thread, member, handle, now);
        ++g.mi.unnoticedLegs;
    } else {
        ToolkitCrouch(thread, member, handle, standsWithin, now);
    }
    // (Boxed in with no room to move, rather than standing by choice: only a short burst, then it looks for room again.)
    const bool boxedIn = !stand;
    if (boxedIn) ++g.mi.boxedIn;
    const unsigned long burst = unnoticed ? std::min(ToolkitBurstMs(member), kSteadyMs) : boxedIn ? std::min(ToolkitBurstMs(member), kBoxedInMs) : ToolkitBurstMs(member);
    StandFire(thread, mi, handle, targetHandle, burst, now);
    mi.leg = kLegStand;
    mi.legSteady = unnoticed;
    mi.legUntil = now + burst + (boxedIn ? 0 : ToolkitPauseMs(member, now));
    mi.stepNext = true;
    member.lastOrder = member.burstAt = now;
}

// Run and gun: the gun's own rate of fire, its magazine and its reload, by the kind of gun; weak bots pull the trigger
// a little slower.
// (Sniper rifles and machine guns are rifles to KitOf, but fired like them a heavy sniper rifle emptied 25 rounds at
// 8 a second: blind review 2, r393c, saw 16 kills in 2.5 minutes from about 9 s of fire. Their own rate, magazine and
// hit now: GunClass.)
enum class GunClass { Other, Sniper, HeavySniper, MachineGun };
GunClass GunClassOf(const Weapon& weapon) {
    if (!strcmp(weapon.name, "SNIPER_M82")) return GunClass::HeavySniper;
    if (!strncmp(weapon.name, "SNIPER", 6)) return GunClass::Sniper;
    if (!strncmp(weapon.name, "MG_", 3)) return GunClass::MachineGun;
    return GunClass::Other;
}
int MagSize(const Member& member) {
    const int dual = member.tk.dual ? 2 : 1;
    switch (GunClassOf(*member.weapon)) {
        case GunClass::Sniper:
        case GunClass::HeavySniper: return 10;
        case GunClass::MachineGun: return 100;
        default: break;
    }
    switch (KitOf(*member.weapon)) {
        case kPistol: return 15 * dual;
        case kShotgun: return 8;
        case kRifle: return 25;
        default: return 30 * dual;
    }
}
unsigned long ShotEveryMs(const Member& member) {
    unsigned long ms = 95;
    switch (GunClassOf(*member.weapon)) {
        case GunClass::Sniper: ms = 480; break;
        case GunClass::HeavySniper: ms = 700; break;
        case GunClass::MachineGun: ms = 105; break;
        default:
            switch (KitOf(*member.weapon)) {
                case kPistol: ms = member.tk.dual ? 140 : 210; break;
                case kShotgun: ms = 700; break;
                case kRifle: ms = 125; break;
                default: break;
            }
    }
    static const int kSlower[] = {140, 125, 115, 108, 103, 100};  // in a hundred, by skill
    return ms * (unsigned long)kSlower[member.skill - kSkills] / 100 + Dice(40);
}
unsigned long ReloadMs(const Member& member) {
    switch (KitOf(*member.weapon)) {
        case kPistol: return member.tk.dual ? 2200 : 1500;
        case kShotgun: return 2600;
        case kRifle: return 2300;
        default: return 1900;
    }
}

// ---- The aim model (bot rework M4, aim.h) ---------------------------------------------------------------------------
static_assert(kAimSkills == kSkillCount, "aim model per skill");

float AimDice() { return (float)Dice(1000) / 1000.0f - 0.5f; }

// The place a bullet goes for: the head of the opponent's body where it really is (standing, crouched, diving, over
// low cover), or the chest a little below it; over the body's place when the game gives no head.
const float kChestBelowHead = 0.3f;  // (the head bone sits 0.55 m over a standing body's place, the shoulders 0.37: damage.inc)
Spot AimPoint(void* thread, uint32_t targetHandle, const Spot& at, bool head) {
    const CommandResult bone = Call(thread, kGetPedBoneCoords, targetHandle, kHeadBones[0], 0.0f, 0.0f, 0.0f);
    if (bone.ok) {
        const Spot top{bone.Float(0), bone.Float(1), bone.Float(2)};
        if (Between(top, at) < 1.5f) return head ? top : Spot{at.x, at.y, top.z - kChestBelowHead};
    }
    return Spot{at.x, at.y, at.z + (head ? kHeadUp : kChestUp)};
}

// Where the opponent and the bot were at its last shot: how fast the opponent crosses the line of fire (`x`, `y`: the
// line on the flat, of length 1) and how fast the bot itself moves. Shots come a tenth to two thirds of a second apart;
// after a longer pause the speeds are not known.
void AimLook(Mind& mi, uint32_t targetHandle, const Spot& from, const Spot& at, float x, float y, unsigned long now) {
    const float dt = (float)(now - mi.aimAt) / 1000.0f;
    const bool same = mi.aimWhom == targetHandle;
    if (same && dt < 0.05f) return;
    if (same && dt <= 1.0f) {
        const float cross = ((at.y - mi.aimThem.y) * x - (at.x - mi.aimThem.x) * y) / dt;
        if (std::fabs(cross) >= kJukeFrom && std::fabs(mi.aimCross) >= kJukeFrom && (cross > 0) != (mi.aimCross > 0)) {
            mi.jukeAt = now;
            ++g.mi.aimJukes;
        }
        mi.aimCross = cross;
        mi.aimOwn = BetweenFlat(from, mi.aimMe) / dt;
    } else {
        mi.aimCross = mi.aimOwn = 0;
    }
    mi.aimWhom = targetHandle, mi.aimThem = at, mi.aimMe = from, mi.aimAt = now;
}

// The gun's own line to the opponent's chest, by the game's line probe (blind review 3, r397c: a sniper fired into a
// parked helicopter for two minutes, sparks and holes in its windows; the game's sight line between two bodies looks
// through glass and past props). Probed at most every kGunLineEveryMs per bot. Blocked: no shot; blocked for
// kGunLineGivesUpMs, the opponent counts as out of sight for kGunBlockedMs (ChooseTarget), so the bot moves for
// another line as it does for one it cannot see. Lab word nogunline: not looked at.
const unsigned long kGunLineEveryMs = 250, kGunLineGivesUpMs = 900, kGunBlockedMs = 2500;
const unsigned long kGunBlocksWithinMs = 30000, kGunBlocksLeaveMs = 20000;
const int kGunBlocksMost = 3;
const float kGunLineShort = 0.6f;  // the probe stops this short of the opponent's chest (their own body, what they hold)
bool GunLineClear(Member& member, const GunAim& gun, uint32_t targetHandle, const Spot& at, unsigned long now) {
    Mind& mi = member.mi;
    if (mi.gunLineWhom != targetHandle) mi.gunLineWhom = targetHandle, mi.gunLineAt = 0, mi.gunLineBlockedSince = 0;
    if (!mi.gunLineAt || now - mi.gunLineAt >= kGunLineEveryMs) {
        mi.gunLineAt = now ? now : 1;
        const Spot muzzle = gun.Muzzle(member.tk.crouched ? kGunUpCrouched : kGunUp);
        const float dx = at.x - muzzle.x, dy = at.y - muzzle.y, dz = at.z + kChestUp - muzzle.z, flat = std::sqrt(dx * dx + dy * dy);
        const float ends = flat > kGunLineShort ? (flat - kGunLineShort) / flat : 0.0f;
        const float start[3] = {muzzle.x, muzzle.y, muzzle.z}, end[3] = {muzzle.x + dx * ends, muzzle.y + dy * ends, muzzle.z + dz * ends};
        LineHit hit;
        const bool clear = ends <= 0.0f || LabOption("nogunline") || LineProbe(start, end, kProbeLevel, &hit) != 1;
        mi.gunLineBlockedSince = clear ? 0 : mi.gunLineBlockedSince ? mi.gunLineBlockedSince : now ? now : 1;
    }
    if (!mi.gunLineBlockedSince) return true;
    if (now - mi.gunLineBlockedSince >= kGunLineGivesUpMs && now >= mi.gunBlockedUntil) {
        mi.gunBlockedWhom = targetHandle, mi.gunBlockedUntil = now + kGunBlockedMs;
        mi.legUntil = 0;  // (a new leg at the next thought: the bot goes for another line)
        if (++g.gunLinesBlocked <= 10 || LabOption("coverlog")) {
            Log("squad: %s holds its fire: something solid is between its gun and the player it shoots at (%.0f m); it looks for another line", member.name,
                member.lastDistance);
        }
        // (The same opponent behind something solid again and again: it is left alone a while, as a player gives up a
        // shot through a fence. Review 8, r404c: a sniper followed one opponent behind a fence for 2 minutes, 0 shots,
        // walking the same loop. Lab word keepline: as before.)
        if (mi.gunBlocksWhom != targetHandle || now - mi.gunBlocksFrom > kGunBlocksWithinMs) mi.gunBlocksWhom = targetHandle, mi.gunBlocksFrom = now, mi.gunBlocks = 0;
        if (++mi.gunBlocks >= kGunBlocksMost && member.target < kSlots && BridgeSlotHandle(member.target) == targetHandle && !LabOption("keepline")) {
            member.leaveAloneUntil[member.target] = now + kGunBlocksLeaveMs;
            mi.gunBlocks = 0;
            ++g.gunLinesGivenUp;
            Log("squad: %s leaves the player in slot %u alone for %lu s: its gun's line to them was blocked %d times in %lu s", member.name,
                (unsigned)member.target, kGunBlocksLeaveMs / 1000, kGunBlocksMost, kGunBlocksWithinMs / 1000);
        }
    }
    return false;
}

// A real bullet from its gun at the opponent, as close as the aim model puts it (the game's fire command fires nothing
// for a running body). The bot owns it, so the kill is its own. False, and no shot, while its gun is not on them yet
// (gun.inc: the body still turns their way); asked before anything else, so a shot held back leaves the aim as it was.
// `retryMs` then says when to look again.
bool RunBullet(void* thread, Member& member, uint32_t handle, uint32_t targetHandle, unsigned long now, unsigned long* retryMs) {
    PerfScope perfScope(PerfPart::Bullet);
    *retryMs = kGunNotOnMs;
    const Spot from = Where(thread, handle), at = Where(thread, targetHandle);
    float x = at.x - from.x, y = at.y - from.y;
    const float length = std::sqrt(x * x + y * y);
    if (length < 0.5f) return false;
    const GunAim gunAim = GunOn(thread, member, handle, from, at, now);
    if (g.fireLog) member.mi.heldOff = std::max(member.mi.heldOff, gunAim.Off());
    Mind& mi = member.mi;
    if (!gunAim.On()) {
        *retryMs = gunAim.WaitMs();
        Held(mi, kHeldGun);
        return false;
    }
    const bool justHit = now - member.hurtAt < kFlinchMs, blind = !member.lastClear;
    // (Blindfire from cover, cover.inc: the gun held over or round the cover without a look, far wider, and from over
    // a low wall's top.)
    const bool blindfire = member.tk.blindUntil && now < member.tk.blindUntil;
    // (Its gun's line, not for blindfire over its cover: that goes over what is in the way. A spray at a shooter it
    // does not see is held too while that one's line was found blocked: GunLineClear.)
    const bool lineBlocked = targetHandle == mi.gunBlockedWhom && now < mi.gunBlockedUntil;
    if (!blindfire && (blind ? lineBlocked : !GunLineClear(member, gunAim, targetHandle, at, now))) {
        Held(mi, kHeldLine);
        *retryMs = kGunLineEveryMs;
        return false;
    }
    x /= length, y /= length;
    const bool old = Classic("oldaim");
    if (!old) AimLook(mi, targetHandle, from, at, x, y, now);
    const MindSkill& ms = MindOf(member);
    const int s = member.skill - kSkills;
    const unsigned long tracked = now - mi.trackSince;
    const float settled = tracked >= ms.settleMs ? 1.0f : (float)tracked / (float)ms.settleMs;
    const float stance = mi.leg == kLegStand ? kStandSpread * (member.tk.crouched ? kCrouchSpread : 1.0f) : mi.leg == kLegSpray ? kSpraySpread : 1.0f;
    // (A sniper rifle fired on the move, even down its sights at a walk, is far off: kSniperMoveSpread.)
    const GunClass gunClass = GunClassOf(*member.weapon);
    const bool longOnTheMove = CarriesSniper(member) && mi.leg == kLegMove;
    const float times = (old ? 1.0f : AimTimes(s, mi.aimCross, mi.aimOwn, now - mi.jukeAt < kJukeMs, justHit, blind)) * (blindfire ? kBlindSpread : 1.0f) *
                        (longOnTheMove ? kSniperMoveSpread : 1.0f);
    const float spread = AimSpreadAt(s, old, stance, times, settled, length);
    mi.aimErrSide = old ? AimDice() : AimDrift(mi.aimErrSide, AimDice());
    mi.aimErrUp = old ? AimDice() : AimDrift(mi.aimErrUp, AimDice());
    const bool head = old ? member.skill->mindsRange && Dice(100) < (uint32_t)(ms.tapPct + 5)
                          : AimMayHead(length, mi.aimCross, settled) && Dice(100) < (uint32_t)kHeadPct[s];
    const int gun = KitOf(*member.weapon);
    int damage = gunClass == GunClass::HeavySniper ? 100 : gunClass == GunClass::Sniper ? 75 : gun == kPistol ? 30 : gun == kRifle ? 32 : gun == kShotgun ? 11 : 24;
    // (Hollow points: a sixth more on an opponent without armour.)
    if ((member.tk.items & kItemHollowPoints) && Call(thread, kGetPedArmour, targetHandle).Int() <= 0) damage += damage / 6;
    const int pellets = gun == kShotgun ? kPellets : 1;
    const Spot point = old ? Spot{at.x, at.y, at.z + (head ? kHeadUp : kChestUp)} : AimPoint(thread, targetHandle, at, head);
    const float wide = kPelletSpread * std::max(0.6f, length / 10.0f);
    Spot aims[kPellets];
    for (int i = 0; i < pellets; ++i) {
        const float across = mi.aimErrSide * spread + (pellets > 1 ? AimDice() * wide : 0.0f);
        const float up = (mi.aimErrUp * spread + (pellets > 1 ? AimDice() * wide : 0.0f)) * kAimUp;
        aims[i] = Spot{point.x - y * across, point.y + x * across, point.z + up};
    }
    // (The gun on the opponent may still be off the place aimed at, near and wide: then nothing is fired or counted.)
    if (!GunShot(thread, member, gunAim, aims, pellets, damage, blindfire ? CoverGunUp(member) : 0.0f, now)) return false;
    mi.aimTimes = times;
    ++g.mi.aimShots;
    g.mi.aimTimesSum += times;
    g.mi.aimCrossSum += std::fabs(mi.aimCross);
    g.mi.aimOwnSum += mi.aimOwn;
    if (head) ++g.mi.aimHeads;
    if (justHit) ++g.mi.aimFlinches;
    if (blind) ++g.mi.aimBlind;
    FiredNow(member.slot, now);
    TraceShot(member.slot);
    ++g.mi.bulletsFired;
    return true;
}

// One shot of a running bot's gun, when its time has come: the game's own fire command while that is seen to fire
// (its sound, its flash, its bullet), else a real bullet; the magazine counts down and is reloaded on the run.
void MindRunFire(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Mind& mi = member.mi;
    // (A spray at someone it does not see is suppressing fire where the shots came from: situation 3, RunBullet.)
    if (!member.lastClear && (mi.leg != kLegSpray || Classic("noblind"))) {
        Held(mi, kHeldSight);
        return;
    }
    if (now < mi.reloadUntil) {
        Held(mi, kHeldReload);
        return;
    }
    if (now < mi.nextShotAt) return;  // (the gun's own rate)
    if (!mi.legWhom) {
        Held(mi, kHeldLeg);
        return;
    }
    if (mi.magLeft <= 0) mi.magLeft = MagSize(member);
    const bool weakest = member.skill == kSkills;
    if (weakest && mi.burstLeft <= 0) mi.burstLeft = kWeakBurstFrom + (int)Dice(kWeakBurstTo - kWeakBurstFrom + 1);
    // (The game's fire command was judged in three test matches, 2026-12-01: seen firing 4 of 24, 19 of 40 and 7 of
    // 40 times, no better than the aiming task's own fire. So real bullets are the way; lab "forcefire" judges it again.)
    if (!LabOption("forcefire") || g.mi.runBullets || g_runBulletsLearned) {
        // (Its gun not on them yet, the body still turning: no round leaves the magazine, and the shot is looked at again
        // once the body could have turned onto them.)
        unsigned long retryMs = kGunNotOnMs;
        if (!RunBullet(thread, member, handle, mi.legWhom, now, &retryMs)) {
            mi.nextShotAt = now + retryMs;
            return;
        }
        if (g.fireLog) ++mi.heldShots;
    } else {
        Call(thread, kSetPedForceFire, handle);
        mi.forcedFrame = g.mi.frame;
        if (++g.mi.forceTried == kForceToJudge && (float)g.mi.forceSeen < (float)kForceToJudge * kForceSeenAtLeast) {
            g.mi.runBullets = g_runBulletsLearned = true;
            Log("squad: mind: the game's fire command was seen firing %d of %d times for running bots; they fire real bullets from now on", g.mi.forceSeen,
                g.mi.forceTried);
        } else if (g.mi.forceTried == kForceToJudge) {
            Log("squad: mind: the game's fire command was seen firing %d of %d times for running bots; kept", g.mi.forceSeen, g.mi.forceTried);
        }
    }
    ++g.mi.shotsDriven;
    ++mi.legShots;
    mi.nextShotAt = now + ShotEveryMs(member);
    if (weakest && --mi.burstLeft <= 0) mi.nextShotAt += kWeakBurstPauseMs;
    if (--mi.magLeft <= 0) {
        Call(thread, kReloadPedWeapons, handle);
        mi.reloadUntil = now + ReloadMs(member);
        OweCover(member, true, now);
        mi.magLeft = MagSize(member);
        ++g.mi.reloads;
    }
}

// Run and gun's speed on its legs (the aiming task's run), for the match's summary, and how often the body stood
// still with and without the aiming task's own fire (lab word quietturns).
void RunPaceLook(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Mind& mi = member.mi;
    if (now - mi.legSpeedAt < 500 || now - mi.legAt < 400) return;
    mi.legSpeedAt = now;
    const float speed = Call(thread, kGetPedSpeed, handle).Float();
    if (!(speed >= 0.0f && speed < 20.0f)) return;
    const int q = mi.legQuiet ? 1 : 0;
    g.mi.paceSum += speed;
    ++g.mi.quietLooks[q];
    if (speed < kStandsStill) ++g.mi.quietStill[q];
}

// Whether the bot's latest thought kept its fight leg (a later one that gave another order, a dive, a roll, a run to
// hide, ends the leg: MindLapse).
bool LegKept(const Member& member) { return member.mi.leg != kLegNone && member.mi.foughtAt == member.lastThink; }

// After each thought: a leg it did not keep ends then, so that the leg's time and metres are its own. (Before, it ran
// on in the measure until the bot's next fight thought, through dives, hiding and waiting to react: the "5.2 s a
// leg" of the lab's level 40 match, 2026-12-03, while the bodies ran 3.5 to 3.9 m/s on their legs.)
void MindLapse(void* thread, Member& member, uint32_t handle, unsigned long now) {
    if (member.mi.leg != kLegNone && !LegKept(member)) MindEndLeg(thread, member, handle, member.at, now);
}

// Every frame in a match (from the scripts' WAIT, once a frame): what each fighting bot's body does, frame by frame
// (is it firing: the measure of the ways), and the trigger of each running gun.
// Lab word "bulletclock": how long a bot's bullet takes to reach the human, in turn: the game's own fire (its shooting
// task, sure to hit), the plugin's own bullet (GunShot), the plugin's bullet at the bullet speed factor the game gives a
// bot's body (as before MatchBulletSpeed raised it), the plugin's bullet with the game's instant fire forced for that
// shot (SET_INSTANT_FIRE_FORCED: the game's "delayed hit" bullets become instant ones), and the other way, a bullet of
// the human's body at the bot (the speed a player's bullets fly at, to measure the others by). The owner saw bot
// bullets "move very slowly, very easy to dodge" (2026-12-04). A bot 8 to 40 m from the human with a clear line is
// held, turns its gun on them with the game's aim task, waits a moment (its earlier bullets land), and the shot is
// fired; whoever is hit is hit for 1 (the human: lab word humanlive). Measured from the frame the bullet leaves (ours:
// the call; the game's: the first frame the body is seen shooting) to the first frame the game says the one aimed at
// was hurt by the other, so every kind carries the same frame's delay.
const unsigned long kClockEveryMs = 6000, kClockSettleMs = 1500, kClockTurnMs = 3000, kClockWaitMs = 2000;
const float kClockFrom = 8.0f, kClockTo = 40.0f;
enum ClockKind { kClockGameFire, kClockOwnBullet, kClockBotFactor, kClockInstant, kClockHumanBullet };
const char* const kClockKinds[] = {"the game's own fire", "the plugin's bullet", "the plugin's bullet at the game's own speed factor",
                                   "the plugin's bullet, instant fire forced", "the human's bullet at the bot"};
static_assert(sizeof kClockKinds / sizeof *kClockKinds == kClockKindCount, "a name for each kind the clock times");
const uint32_t kSetInstantFireForced = 0x9BBE36A1;  // SET_INSTANT_FIRE_FORCED (on): for every body's fire, until set off

void BulletClockEnd(void* thread, BulletClock& c, unsigned long now, const char* why) {
    if (c.kind == kClockGameFire) Call(thread, kSetPedPerfectAccuracyOverride, c.handle, 0);
    Log("squad: lab: bulletclock: %s from slot %u (%.0f m): %s", kClockKinds[c.kind], (unsigned)c.slot, c.far, why);
    c.phase = BulletClock::kIdle;
    c.nextAt = now + kClockEveryMs;
    c.kind = (c.kind + 1) % kClockKindCount;
    // (The game's own factor is the one a bot fires at unless MatchBulletSpeed raised it: no round of its own then.)
    if (c.kind == kClockBotFactor && (!BotBulletsRaised() || g.botBulletFactor < 0.0f)) c.kind = kClockInstant;
}

// The clock's shot of the plugin's own (kinds kClockOwnBullet to kClockInstant): false when it was not fired.
bool ClockShot(void* thread, const BulletClock& c, Member& member, const GunAim& gunAim, const Spot& at, unsigned long now) {
    const Spot aim = AimPoint(thread, g.player, at, false);
    const float factor = c.kind == kClockBotFactor ? BridgeBulletSpeedFactor(c.handle) : -1.0f;
    if (factor >= 0.0f) Call(thread, kSetBulletVelocityModifier, c.handle, g.botBulletFactor);
    if (c.kind == kClockInstant) Call(thread, kSetInstantFireForced, 1);
    const bool fired = GunShot(thread, member, gunAim, &aim, 1, 1, 0.0f, now);
    if (c.kind == kClockInstant) Call(thread, kSetInstantFireForced, 0);
    if (factor >= 0.0f) Call(thread, kSetBulletVelocityModifier, c.handle, factor);
    return fired;
}

// The clock's shot of the human's body at the bot (kind kClockHumanBullet), with the bot's gun, from a little in front
// of the human's chest: a lab measure only, never a bot's bullet (test/gun_rules_test.py allows it here alone).
void ClockHumanShot(void* thread, const Member& member, const Spot& from, const Spot& to) {
    const float far = std::max(0.5f, BetweenFlat(from, to)), ahead = 0.6f / far;
    Call(thread, kShootSingleBullet, from.x + (to.x - from.x) * ahead, from.y + (to.y - from.y) * ahead, from.z + 0.5f, to.x, to.y, to.z + 0.4f, 1, 1,
         member.weapon->hash, g.player);
}

// The lab human stands where the game put them, often where no bot looks in: in the lab's match of 2026-12-04 no bot
// was 8 to 40 m from them with a clear line in 12 minutes, and the clock timed nothing. After kClockMoveAfterMs
// without one, the lab human is moved onto a place where bodies appear (out in the open) that lies kClockMoveFrom to
// kClockMoveTo m from a living bot, the bots in turn (MoveLabPlayer: in a game the lab started only). True when moved.
const unsigned long kClockMoveAfterMs = 20000;
const float kClockMoveFrom = 12.0f, kClockMoveTo = 30.0f;
bool ClockMoveHuman(void* thread, BulletClock& c, const Spot& at, unsigned long now) {
    for (int i = 0; i < g.count; ++i) {
        const Member& member = g.members[(i + c.moves) % g.count];
        const uint32_t handle = BridgeSlotHandle(member.slot);
        if (!handle || !Living(thread, handle)) continue;
        const Spot bot = Where(thread, handle);
        for (int p = 0; p < g.placeCount; ++p) {
            const Spot& place = g.places[(p + c.moves) % g.placeCount];
            const float far = Between(place, bot);
            if (far < kClockMoveFrom || far > kClockMoveTo || BetweenFlat(place, at) < kSamePlace || !MoveLabPlayer(thread, place)) continue;
            ++c.moves;
            Log("squad: lab: bulletclock: no bot had a clear line to the human for %lu s; the lab human is moved to (%.1f, %.1f, %.1f), %.0f m from %s",
                (now - c.idleSince) / 1000, place.x, place.y, place.z, far, member.name);
            return true;
        }
    }
    return false;
}

void BulletClockFrame(void* thread, unsigned long now) {
    BulletClock& c = g.mi.clock;
    if (c.phase == BulletClock::kIdle && now < c.nextAt) return;
    const uint32_t player = g.player;
    if (!player || !Living(thread, player)) {
        if (c.phase != BulletClock::kIdle) BulletClockEnd(thread, c, now, "the human is down");
        return;
    }
    if (c.phase == BulletClock::kIdle) {
        c.nextAt = now + 500;  // (none fit now: looked at again soon)
        const Spot at = Where(thread, player);
        const unsigned long holdMs = kClockSettleMs + kClockTurnMs + kClockWaitMs;
        for (int i = 0; i < g.count; ++i) {
            Member& member = g.members[(i + c.picks) % g.count];
            const uint32_t handle = BridgeSlotHandle(member.slot);
            if (!handle || member.special || member.hurt || member.tk.diveStep != kDiveNone || !Living(thread, handle)) continue;
            const Spot here = Where(thread, handle);
            const float far = Between(here, at);
            if (far < kClockFrom || far > kClockTo || !ClearSight(thread, member.slot, handle, 0, player)) continue;
            MindEndLeg(thread, member, handle, here, now);
            Call(thread, kTaskAimGunAtPed, handle, player, (int)holdMs, 0);
            member.holdUntil = now + holdMs, member.holdWhy = "holdMs";
            member.lastOrder = now;
            c.slot = member.slot, c.handle = handle, c.far = far;
            c.phase = BulletClock::kTurning, c.phaseAt = now;
            c.idleSince = 0;
            ++c.picks;
            return;
        }
        if (!c.idleSince) c.idleSince = now;
        else if (now - c.idleSince >= kClockMoveAfterMs && ClockMoveHuman(thread, c, at, now)) c.idleSince = now;
        return;
    }
    if (!Living(thread, c.handle)) {
        BulletClockEnd(thread, c, now, "the bot went down");
        return;
    }
    const uint64_t clock = PerfNow();
    if (c.phase == BulletClock::kTurning) {
        if (now - c.phaseAt < kClockSettleMs) return;
        Member* member = MemberIn(c.slot);
        if (!member) {
            BulletClockEnd(thread, c, now, "the bot is gone");
            return;
        }
        const Spot here = Where(thread, c.handle), at = Where(thread, player);
        const GunAim gunAim = GunOn(thread, *member, c.handle, here, at, now);
        if (!gunAim.On()) {
            if (now - c.phaseAt >= kClockSettleMs + kClockTurnMs) BulletClockEnd(thread, c, now, "its gun did not come round");
            return;
        }
        c.far = Between(here, at);
        Call(thread, kClearPedLastDamageEntity, c.kind == kClockHumanBullet ? c.handle : player);
        if (c.kind == kClockHumanBullet) {
            if (!member->weapon) {
                BulletClockEnd(thread, c, now, "the bot has no gun to lend");
                return;
            }
            ClockHumanShot(thread, *member, at, here);
            c.shotAt = clock;
            c.phase = BulletClock::kFlying;
        } else if (c.kind != kClockGameFire) {
            if (!ClockShot(thread, c, *member, gunAim, at, now)) {
                BulletClockEnd(thread, c, now, "the shot was not fired");
                return;
            }
            c.shotAt = clock;
            c.phase = BulletClock::kFlying;
        } else {
            Call(thread, kSetPedPerfectAccuracyOverride, c.handle, 1);
            Call(thread, kTaskShootAtPed, c.handle, player, (int)kClockWaitMs, kFiringPattern, 1, 0, 0);
            c.phase = BulletClock::kFiring;
        }
        c.phaseAt = now;
        return;
    }
    if (c.phase == BulletClock::kFiring) {
        if (Call(thread, kIsPedShooting, c.handle).Bool()) {
            c.shotAt = clock;
            c.phase = BulletClock::kFlying;
            c.phaseAt = now;
        } else if (now - c.phaseAt >= kClockWaitMs) {
            BulletClockEnd(thread, c, now, "the game's task did not fire");
        }
        return;
    }
    const bool hit = c.kind == kClockHumanBullet ? Call(thread, kHasPedBeenDamagedByPed, c.handle, player, 0).Bool() : Call(thread, kHasPedBeenDamagedByPed, player, c.handle, 0).Bool();
    if (hit) {
        const double ms = PerfMs(clock - c.shotAt), speed = ms > 0.5 ? c.far / (ms / 1000.0) : 0.0;
        ++c.rounds[c.kind], ++c.hits[c.kind];
        c.msSum[c.kind] += ms;
        c.speedSum[c.kind] += speed;
        char line[96];
        snprintf(line, sizeof line, "reached %s in %.0f ms (%.0f m/s)", c.kind == kClockHumanBullet ? "the bot" : "the human", ms, speed);
        BulletClockEnd(thread, c, now, line);
    } else if (now - c.phaseAt >= kClockWaitMs) {
        ++c.rounds[c.kind];
        BulletClockEnd(thread, c, now, "no hit within 2 s");
    }
}

void BulletClockSummary() {
    const BulletClock& c = g.mi.clock;
    for (int kind = 0; kind < kClockKindCount; ++kind) {
        if (!c.rounds[kind]) continue;
        Log("squad: lab: bulletclock: %s: %d of %d reached %s, %.0f ms on average, %.0f m/s on average", kClockKinds[kind], c.hits[kind], c.rounds[kind],
            kind == kClockHumanBullet ? "the bot" : "the human",
            c.hits[kind] ? c.msSum[kind] / c.hits[kind] : 0.0, c.hits[kind] ? c.speedSum[kind] / c.hits[kind] : 0.0);
    }
}

// Hit from off to its side or behind: how far round it has turned toward the shooter 600 ms later (lab word hitlog logs
// each), the measure of review 11's worst giveaway (Rook hit three times, 113 to 179 degrees off for 2 s). Lab word
// turndesire: while it is still off, the body is given the shooter's way as the heading it should turn to
// (SET_PED_DESIRED_HEADING: the game turns it at its own pace; never a heading set outright, gun.inc).
const uint32_t kSetPedDesiredHeading = 0x961458F9;  // (body, heading)
const float kTurnWatchFrom = 60.0f;
const unsigned long kTurnLookMs = 600, kTurnWatchMs = 1500;
const uint32_t kTaskTurnPedToFacePed = 0xDE13490F;  // (body, other body, ms, 0)
const float kTurnTaskFrom = 75.0f;
const unsigned long kTurnTaskMs = 500, kTurnTaskHoldMs = 400;
// A player hit from behind turns with the mouse, fast but never in no time (the owner's "instantly flicking",
// 2026-12-04, was a turn in no time; on 2026-12-10 the owner allowed this fast, visible turn as the default). Lab word
// slowturn: as before (the game's own turn pace only). The body is turned toward the shooter at most kFastTurnDegPerS, a
// step each MindFrame look (at most kFastTurnStepMs of it), the last of the way slower; never mid-dive, mid-climb,
// knocked over or getting up. The only place a fight sets a body's heading (gun_rules_test).
const float kFastTurnDegPerS = 450.0f;
const unsigned long kFastTurnStepMs = 50;
void TurnStep(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, unsigned long now) {
    Mind& mi = member.mi;
    const unsigned long since = mi.turnStepAt ? std::min(now - mi.turnStepAt, kFastTurnStepMs) : 0ul;
    mi.turnStepAt = now;
    if (!since || member.tk.diveStep != kDiveNone || member.carryUntil || Call(thread, kIsPedRagdoll, handle, 0).Bool() ||
        Call(thread, kIsPedGettingUp, handle).Bool()) {
        return;
    }
    const CommandResult facing = Call(thread, kGetPedHeading, handle);
    if (!facing.ok || !std::isfinite(facing.Float())) return;
    const float want = HeadingTo(here, there);
    float turn = std::fmod(want - facing.Float() + 540.0f, 360.0f) - 180.0f;  // (-180 to 180: the short way round)
    const float most = std::min(kFastTurnDegPerS * (float)since / 1000.0f, std::fabs(turn) * 0.5f + 2.0f);
    turn = std::max(-most, std::min(most, turn));
    Call(thread, kSetPedHeading, handle, facing.Float() + turn);
    ++g.mi.turnSteps;
    ++mi.turnWatchSteps, mi.turnWatchTurned += std::fabs(turn);
}

void MindTurnStart(void* thread, Member& member, uint32_t handle, uint32_t who, unsigned long now) {
    Mind& mi = member.mi;
    if (mi.turnWatchAt && now - mi.turnWatchAt < kTurnWatchMs) return;
    const uint32_t whom = BridgeSlotHandle(who);
    if (!whom || !Living(thread, whom)) return;
    const float off = FacingOff(thread, handle, Where(thread, handle), Where(thread, whom));
    mi.turnWatchAt = 0;
    if (off <= kTurnWatchFrom) return;
    mi.turnWatchAt = now ? now : 1, mi.turnWatchWhom = whom, mi.turnWatchFrom = off, mi.turnWatchSeen = false, mi.turnStepAt = 0;
    mi.turnWatchSteps = 0, mi.turnWatchTurned = 0;
    // Lab word turntask: the game's own turn on the spot toward the shooter (TASK_TURN_PED_TO_FACE_PED; r425c: bodies
    // turned 28 degrees on average in 600 ms on their own, r426c with turndesire 44). Not mid-dive, mid-climb or
    // knocked over; the fight's next leg starts once the turn has had its moment.
    if (LabOption("turntask") && off > kTurnTaskFrom && member.tk.diveStep == kDiveNone && !member.carryUntil && !Call(thread, kIsPedRagdoll, handle, 0).Bool()) {
        Call(thread, kTaskTurnPedToFacePed, handle, whom, (int)kTurnTaskMs, 0);
        member.holdUntil = std::max(member.holdUntil, now + kTurnTaskHoldMs), member.holdWhy = "kTurnTaskHoldMs";
        member.lastOrder = now;
        mi.legUntil = 0;
        ++g.mi.turnTasks;
    }
}
void MindTurnWatch(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Mind& mi = member.mi;
    if (!mi.turnWatchAt) return;
    if (now - mi.turnWatchAt >= kTurnWatchMs || !Living(thread, mi.turnWatchWhom)) {
        mi.turnWatchAt = 0;
        return;
    }
    const Spot here = Where(thread, handle), there = Where(thread, mi.turnWatchWhom);
    const float off = FacingOff(thread, handle, here, there);
    if (!mi.turnWatchSeen && now - mi.turnWatchAt >= kTurnLookMs) {
        mi.turnWatchSeen = true;
        ++g.mi.turnHits, g.mi.turnFromSum += mi.turnWatchFrom, g.mi.turnLaterSum += off;
        if (g.hitLog) {
            // (The fast turn's steps and what they turned in all: a body turned far more than it ended up turned was
            // turned back by its own task.)
            Log("squad: hitlog: %s, hit from %.0f degrees off, faces %.0f off its shooter %lu ms later (%s; %d fast turn step(s), %.0f degrees in all)",
                member.name, mi.turnWatchFrom, off, now - mi.turnWatchAt, DoingText(member), mi.turnWatchSteps, mi.turnWatchTurned);
        }
    }
    if (off > kGunCone && member.tk.diveStep == kDiveNone && LabOption("turndesire")) Call(thread, kSetPedDesiredHeading, handle, HeadingTo(here, there));
    if (off > kGunCone && !LabOption("slowturn")) TurnStep(thread, member, handle, here, there, now);
}

bool WallInFace(const Spot& here, float heading) {
    const float from[3] = {here.x, here.y, here.z - kNavBody + kLookEyeUp};
    float to[3] = {0.0f, 0.0f, from[2]};
    LookPoint(heading, from[0], from[1], &to[0], &to[1], kLookWallNear);
    LineHit hit;
    return LineProbe(from, to, kProbeLevel, &hit) == 1;
}

// Measure only (lab ruler for reviews 14-19, "faces a wall with no threat"): a living bot standing still, with no
// opponent in sight and not in a cover pose, is looked at every kLookSampleMs: does a wall stand within kLookWallNear
// at eye height the way its body faces? The time is counted by where its last thought stopped (or "hiding").
const unsigned long kLookSampleMs = 250, kLookLogEveryMs = 120000;
void LookSample(void* thread, Member& member, uint32_t handle) {
    if (member.health <= 0 || member.special || member.tk.coverPose || member.tk.diveStep != kDiveNone || member.carryUntil) return;
    if (member.target != kSlots && member.lastClear) return;  // (an opponent in sight: its fight faces it)
    if (Call(thread, kGetPedSpeed, handle).Float() >= kStillBodySpeed) return;
    MindMatch& m = g.mi;
    m.lookStillMs += kLookSampleMs;
    const CommandResult facing = Call(thread, kGetPedHeading, handle);
    if (!facing.ok || !std::isfinite(facing.Float())) return;
    if (!WallInFace(Where(thread, handle), facing.Float())) return;
    m.lookWallMs += kLookSampleMs;
    const char* mark = member.hideUntil ? "hiding" : member.thoughtMark;
    int k = 0;
    while (k < m.lookWallKinds && std::strcmp(m.lookWallBy[k].mark, mark) != 0) ++k;
    if (k == m.lookWallKinds) {
        if (k == (int)(sizeof m.lookWallBy / sizeof m.lookWallBy[0])) --k, mark = "other";  // (the last row takes the rest)
        else ++m.lookWallKinds;
        m.lookWallBy[k].mark = mark;
    }
    m.lookWallBy[k].ms += kLookSampleMs;
}
void LookLog() {
    const MindMatch& m = g.mi;
    if (!m.lookStillMs) return;
    char by[600];
    int used = 0;
    by[0] = 0;
    for (int k = 0; k < m.lookWallKinds && used < (int)sizeof by - 80; ++k)
        used += std::snprintf(by + used, sizeof by - used, "%s%s %.0f s", k ? ", " : "", m.lookWallBy[k].mark, m.lookWallBy[k].ms / 1000.0);
    Log("squad: look: bots stood still with no opponent in sight %.0f s, %.0f s of it (%.0f%%) facing a wall within %.1f m; by thought: %s; "
        "%d turn(s) from a wall to an open line (%d step(s); ended facing it %d, by a fight %d, set off %d, time up %d), %d hiding aim(s) along an open line",
        m.lookStillMs / 1000.0, m.lookWallMs / 1000.0, 100.0 * (double)m.lookWallMs / (double)m.lookStillMs, kLookWallNear, by, m.openLooks,
        m.openLookSteps, m.openLookEnds[0], m.openLookEnds[1], m.openLookEnds[2], m.openLookEnds[3], m.hideLooks);
}

// Which way a bot standing still at `here` looks when the way it faces has a wall within kLookWallNear (reviews 14-19:
// "nose to a wall / corner with no threat", "crouched aiming at a blank wall"): a player looks where somebody could come
// from. kOpenLookRays headings round it are probed at eye height out to kOpenLookFar; the longest open line wins, the
// one nearer `threat` (where an opponent was last seen, or the one it hides from) counted kOpenLookThreat metres more at
// most. False when no line is open kOpenLookMin metres (a pocket: nothing better to face).
const int kOpenLookRays = 12;
const float kOpenLookMin = 3.0f, kOpenLookThreat = 5.0f;
bool OpenLookHeading(const Spot& here, const Spot* threat, float* heading, float* open) {
    const float from[3] = {here.x, here.y, here.z - kNavBody + kLookEyeUp};
    const float toward = threat ? HeadingTo(here, *threat) : 0.0f;
    float best = -1.0f;
    for (int i = 0; i < kOpenLookRays; ++i) {
        const float ray = toward + 360.0f * (float)i / (float)kOpenLookRays;
        float to[3] = {0.0f, 0.0f, from[2]};
        LookPoint(ray, from[0], from[1], &to[0], &to[1], kOpenLookFar);
        LineHit hit;
        const int met = LineProbe(from, to, kProbeLevel, &hit);
        if (met < 0) return false;  // (the probe cannot run)
        const float clear = met == 1 ? std::sqrt((hit.x - from[0]) * (hit.x - from[0]) + (hit.y - from[1]) * (hit.y - from[1])) : kOpenLookFar;
        const float score = clear + (threat ? kOpenLookThreat * 0.5f * (1.0f + std::cos((float)i / (float)kOpenLookRays * 6.2831853f)) : 0.0f);
        if (clear >= kOpenLookMin && score > best) best = score, *heading = ray, *open = clear;
    }
    return best >= 0.0f;
}

// A bot standing still with no opponent in sight whose face is at a wall turns (fast turn steps, TurnStep) to look
// along the most open line, the one toward where it last saw an opponent first. Not in a cover pose (that faces its
// wall), not mid-fight, -dive, -carry or -turn toward a shooter; once a stop. Lab words walllook or oldlook (with the hiding rules): as before.
const unsigned long kOpenLookStillMs = 600, kOpenLookTurnMs = 1200, kOpenLookAgainMs = 4000, kOpenLookKnownMs = 15000;
const int kOpenLooksLogged = 12;
void OpenLook(void* thread, Member& member, uint32_t handle, bool sample, unsigned long now) {
    Mind& mi = member.mi;
    const bool calm = member.health > 0 && !member.special && !member.tk.coverPose && member.tk.diveStep == kDiveNone && !member.carryUntil &&
                      !(member.target != kSlots && member.lastClear) && now >= mi.fireUntil && !mi.turnWatchAt && member.doing != Doing::Melee;
    if (mi.openLookUntil) {
        const Spot here = Where(thread, handle);
        const float off = FacingOff(thread, handle, here, mi.openLookTo);
        const bool moved = Call(thread, kGetPedSpeed, handle).Float() >= kStillBodySpeed, faces = off <= kGunCone;
        if (!calm || now >= mi.openLookUntil || moved || faces) {
            mi.openLookUntil = 0, mi.openLookNotBefore = now + kOpenLookAgainMs;
            const int why = faces ? 0 : !calm ? 1 : moved ? 2 : 3;
            ++g.mi.openLookEnds[why];
            if (LabOption("hitlog") && g.mi.openLookEnds[why] <= kOpenLooksLogged) {
                static const char* const kWhy[] = {"faces it", "a fight or a hit came first", "it set off", "time is up"};
                Log("squad: %s's look along an open line ends: %s, %.0f degrees off it", member.name, kWhy[why], off);
            }
            return;
        }
        TurnStep(thread, member, handle, here, mi.openLookTo, now);
        ++g.mi.openLookSteps;
        return;
    }
    if (!sample || !calm || now < mi.openLookNotBefore || member.hideUntil || LabOption("walllook") || LabOption("oldlook")) return;
    if (!member.stillSince || now - member.stillSince < kOpenLookStillMs || Call(thread, kGetPedSpeed, handle).Float() >= kStillBodySpeed) return;
    const CommandResult facing = Call(thread, kGetPedHeading, handle);
    if (!facing.ok || !std::isfinite(facing.Float())) return;
    const Spot here = Where(thread, handle);
    if (!WallInFace(here, facing.Float())) return;
    mi.openLookNotBefore = now + kOpenLookAgainMs;
    const bool known = mi.knownAt && now - mi.knownAt < kOpenLookKnownMs;
    float heading = 0.0f, open = 0.0f;
    if (!OpenLookHeading(here, known ? &mi.knownSpot : nullptr, &heading, &open)) return;
    LookPoint(heading, here.x, here.y, &mi.openLookTo.x, &mi.openLookTo.y, kOpenLookFar);
    mi.openLookTo.z = here.z;
    mi.openLookUntil = now + kOpenLookTurnMs;
    mi.turnStepAt = 0;
    if (++g.mi.openLooks <= kOpenLooksLogged || LabOption("hitlog")) {
        Log("squad: %s stands still facing a wall with nobody in sight (%s): turns %.0f degrees to look along an open line %.0f m long%s", member.name,
            member.thoughtMark, std::fabs(std::fmod(heading - facing.Float() + 540.0f, 360.0f) - 180.0f), open,
            known ? ", toward where it last saw an opponent" : "");
    }
}

void MindFrame(void* thread, unsigned long now) {
    if (!MindOn()) return;
    static unsigned long last = 0;
    if (now - last < kFrameEveryMs) return;
    last = now;
    ++g.mi.frame;
    if (g.bulletClock) BulletClockFrame(thread, now);
    // (Every kStillLookMs: how long fighting bots stand still while they fire, the owner's "stopping dead in their
    // tracks but still shooting", 2026-12-09. Below kStillBodySpeed counts as still.)
    static unsigned long stillAt = 0;
    const bool stillLook = now - stillAt >= kStillLookMs;
    if (stillLook) stillAt = now;
    static unsigned long lookAt = 0, lookLogAt = 0;
    const bool lookSample = now - lookAt >= kLookSampleMs;
    if (lookSample) lookAt = now;
    if (!lookLogAt || now < lookLogAt) lookLogAt = now;
    if (now - lookLogAt >= kLookLogEveryMs) lookLogAt = now, LookLog();
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        Mind& mi = member.mi;
        if (member.hurt || member.step == Step::Joining) continue;
        if (lookSample || mi.openLookUntil) {
            const uint32_t body = BridgeSlotHandle(member.slot);
            if (body && Living(thread, body)) {
                if (lookSample) LookSample(thread, member, body);
                OpenLook(thread, member, body, lookSample, now);
            }
        }
        if (mi.turnWatchAt) {
            const uint32_t watched = BridgeSlotHandle(member.slot);
            if (watched && Living(thread, watched)) MindTurnWatch(thread, member, watched, now);
        }
        if (mi.leg == kLegNone || member.doing != Doing::Shooting) {
            if (member.target != kSlots && member.lastClear && member.health > 0) Held(mi, kHeldNotFighting);
            continue;
        }
        const uint32_t handle = BridgeSlotHandle(member.slot);
        if (!handle || !Living(thread, handle)) continue;
        const bool shooting = Call(thread, kIsPedShooting, handle).Bool();
        FireLooked(member.slot, shooting, now);
        if (stillLook && !member.tk.coverPose && member.tk.diveStep == kDiveNone) {
            g.mi.fightingMs += kStillLookMs;
            if ((shooting || now < mi.fireUntil) && Call(thread, kGetPedSpeed, handle).Float() < kStillBodySpeed) g.mi.stillFiringMs += kStillLookMs;
        }
        ++mi.legLooks;
        if (shooting) ++mi.legFiring;
        if (mi.forcedFrame && g.mi.frame - mi.forcedFrame <= kForceSeenFrames && shooting) ++g.mi.forceSeen, mi.forcedFrame = 0;
        if (mi.forcedFrame && g.mi.frame - mi.forcedFrame > kForceSeenFrames) mi.forcedFrame = 0;
        if (!LegKept(member)) {  // (the leg's fire ends with the leg)
            Held(mi, kHeldLeg);
            continue;
        }
        if (mi.leg == kLegMove && mi.legWay == kWayRunGun) {
            MindRunFire(thread, member, handle, now);
            RunPaceLook(thread, member, handle, now);
        } else if ((mi.leg == kLegStand || mi.leg == kLegSpray) && now < mi.fireUntil && !Classic("standtask")) {
            MindRunFire(thread, member, handle, now);
        } else {
            Held(mi, kHeldLeg);
        }
    }
}

// The fight, each thought while it has an opponent to shoot at: the leg under way runs its time, then the next.
void MindFight(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, bool sameTarget,
               unsigned long now) {
    Mind& mi = member.mi;
    mi.foughtAt = now;
    if (mi.trackWhom != targetHandle) mi.trackWhom = targetHandle, mi.trackSince = now;
    const bool goingOn = sameTarget && member.doing == Doing::Shooting && mi.leg != kLegNone && mi.legWhom == targetHandle;
    const bool nowhere = mi.leg == kLegMove && now - mi.legAt >= kNowhereCutMs + (mi.legFromCrouch ? kStandUpMs : 0) && BetweenFlat(here, mi.legFrom) < kNowhereMoved;
    if (nowhere && goingOn) ++g.mi.nowhereCut, mi.legSide = -mi.legSide;  // (the other side next)
    // A body that got going and then stopped short of its place (the aiming task stands it to aim, measured on
    // 2026-12-03: six legs in ten) is given its next leg rather than standing out the rest of this one.
    bool stalled = false;
    if (goingOn && !nowhere && mi.leg == kLegMove && now - mi.legCheckAt >= kStallLookMs) {
        stalled = now - mi.legAt >= kStallAfterMs && BetweenFlat(here, mi.legCheckSpot) < kStallMoved && !Classic("nostall");
        mi.legCheckAt = now, mi.legCheckSpot = here;
        if (stalled && mi.legWay == kWayRunGun) ++g.mi.aimStalls[mi.legStraight ? 1 : 0];
    }
    // Situation 2 is over once the opponent turns its gun on the bot, or the bot is hit: it gets moving (situation 4).
    const bool noticed = goingOn && mi.leg == kLegStand && mi.legSteady && Alerted(member, target, now);
    if (noticed) ++g.mi.steadyCut;
    const bool hitStanding = goingOn && mi.leg == kLegStand && HitSince(member, mi.legAt, now);
    if (hitStanding) ++g.mi.standsCutByHit;
    const bool heldLong = goingOn && mi.gunHeldSince && now - mi.gunHeldSince >= kHeldTurnMs && now - mi.legAt >= kHeldTurnMs && !LabOption("noheldturn");
    if (heldLong) ++g.mi.heldTurns, mi.gunHeldSince = 0;
    if (goingOn && !nowhere && !stalled && !noticed && !hitStanding && !heldLong && now < mi.legUntil && !(mi.leg == kLegMove && BetweenFlat(here, mi.legTo) <= kMoveThere)) return;
    MindEndLeg(thread, member, handle, here, now);
    MindStartLeg(thread, member, handle, here, target, targetHandle, now);
}

// Hit: by whom (the game keeps who damaged a body last), whether it saw them, and whether it has been hit hard
// enough lately to change how it fights.
void MindHit(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Mind& mi = member.mi;
    const MindSkill& ms = MindOf(member);
    uint32_t who = kSlots;
    for (uint32_t slot = 0; slot < kSlots && who == kSlots; ++slot) {
        SlotInfo info;
        if (!Against(member, slot) || !BridgeSlot(slot, &info) || !info.active || !info.alive) continue;
        const uint32_t other = BridgeSlotHandle(slot);
        if (other && Call(thread, kHasPedBeenDamagedByPed, handle, other, 0).Bool()) who = slot;
    }
    Call(thread, kClearPedLastDamageEntity, handle);
    if (g.hitLog) {
        Log("squad: hitlog: %s is hit (health %d): by slot %d; its target %d (%s), %s", member.name, member.dm.health, who == kSlots ? -1 : (int)who,
            member.target == kSlots ? -1 : (int)member.target, member.lastClear ? "in sight" : "not in sight", DoingText(member));
    }
    mi.contactUntil = now + kContactMs;
    // Whose way of fighting landed it (a bot's leg at the time).
    for (int i = 0; i < g.count && who != kSlots; ++i) {
        const Mind& by = g.members[i].mi;
        if (g.members[i].slot != who) continue;
        if (by.leg == kLegMove) ++g.mi.hitsBy[by.legWay];
        else if (by.leg == kLegStand) ++g.mi.hitsStand;
        else ++g.mi.hitsOther;
    }
    if (who != kSlots) {
        if (now - mi.lastHitAt > kAnswerQuietMs) mi.answerFrom = now ? now : 1;  // (a new exchange of fire: AnswersFirst)
        mi.lastHitAt = now;
        OweCover(member, false, now);
        // (Fire back first: the cover a hit owes is owed from the end of the answer, so it is not used up by then.)
        if (now < mi.coverOwedUntil && !mi.coverForReload && !LabOption("noanswer")) {
            mi.coverOwedUntil = std::max(mi.coverOwedUntil, mi.answerFrom + kAnswerFirstMs[member.skill - kSkills] + kHitCoverWithinMs);
        }
        mi.whoHit = who;
        mi.whoHitUntil = now + kWhoHitMs;
        MindTurnStart(thread, member, handle, who, now);
        const bool unseen = who != member.target || !member.lastClear;
        const bool busy = member.doing == Doing::Goal && member.skill - kSkills < 2;  // (the weakest stick to a mode's goal)
        if (unseen && !mi.flickAt && !LabOption("noflick") && !busy && Dice(100) < (uint32_t)ms.flickPct) {
            mi.flickAt = now + ms.flickMs + Dice(150);
            ++g.mi.hitsUnseen;
        }
        // (Whoever hit it is thought about once its reaction time has passed, not at the next regular thought.)
        if (who != member.target && !LabOption("noflick")) member.thinkAt = now + ms.flickMs;
        // (Situation 3: out of their line to cover, after the flick round when it gives one: GoesToHide.)
        if (unseen && HonestSenses() && !Classic("noevade") && Dice(100) < (uint32_t)kEvadeUnseenPct[member.skill - kSkills]) {
            mi.evadeOwedUntil = now + ms.flickMs + kEvadeOwedMs;
        }
    }
    const int recent = RecentLoss(member, now);
    if (recent >= kChangeLoss && now >= mi.changeNotBefore && !LabOption("nochange") && member.target != kSlots) {
        mi.changeNotBefore = now + kChangeEveryMs;
        if (Dice(100) < (uint32_t)ms.changePct) {
            ++g.mi.changes;
            const bool dive = member.skill - kSkills >= 2 && Dice(2) && !member.tk.dual;
            if (dive) {
                mi.forceDiveUntil = now + kForceDiveMs;
                ++g.mi.changeDives;
            } else {
                mi.evadeUntil = now + kEvadeMs;
                mi.legUntil = 0;  // (the next leg at once)
                ++g.mi.changeEvades;
            }
            if (LabOption("mindlog")) Log("squad: mind: %s lost %d in %lu s and %s", member.name, recent, kHurtWindowMs / 1000, dive ? "dives out" : "breaks away wide");
        }
    }
}

// Where a spray at an unseen shooter goes on the move (situation 3: fire back at once and get out of their line): a
// step across their line of fire and a little away, out of their sight when the nav data knows such a place. A body
// that stood to spray was the easiest of targets: three quarters of its spraying time still in this morning's lab
// matches (2026-12-03). Classic or lab word standspray: it stands, as 1.2.0 did (and with standtask, whose shoot task
// is for a standing body).
const float kSprayAlong = -0.3f;
bool SprayPlace(void* thread, const Member& member, uint32_t handle, const Spot& here, const Spot& there, unsigned long now, Spot* to) {
    if (Classic("standspray") || Classic("standtask")) return false;
    float towardX = there.x - here.x, towardY = there.y - here.y;
    const float length = std::sqrt(towardX * towardX + towardY * towardY);
    if (length < 0.5f) return false;
    towardX /= length, towardY /= length;
    int side = Dice(2) ? 1 : -1;
    return AcrossPlace(thread, handle, here, there, towardX, towardY, &side, kSprayAlong, member.skill->step * MindOf(member).stepTimes, true, 2, now, to) !=
           PlaceFrom::Nowhere;
}

// Hit from where it was not looking: once its reaction time has passed it turns on them and empties its gun their way,
// seen or not (a player's mad minute: the spread may find them), on the move when it has room (SprayPlace). The aiming
// task turns the body at the game's own pace and the first shots come once its gun is round (gun.inc). (It was set to
// face them outright before, a turn in no time that the owner saw as bots "instantly flicking", 2026-12-04.)
bool MindFlick(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    Mind& mi = member.mi;
    if (!mi.flickAt || now < mi.flickAt) return false;
    mi.flickAt = 0;
    if (target == kSlots || target != mi.whoHit || member.tk.diveStep != kDiveNone) return false;
    const uint32_t targetHandle = BridgeSlotHandle(target);
    if (!Living(thread, targetHandle)) return false;
    MindEndLeg(thread, member, handle, here, now);
    ToolkitStand(thread, member, handle);
    const Spot there = Where(thread, targetHandle);
    Call(thread, kSetPedPerfectAccuracyOverride, handle, 0);
    const MindSkill& ms = MindOf(member);
    Spot to{};
    if (SprayPlace(thread, member, handle, here, there, now, &to)) {
        // (The aiming task keeps the gun on them as it goes; the plugin fires the spray as it does run and gun's.)
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, 3, TaskFires() ? 1 : 0, 0.5f, 0, Classic("aimroute") ? 1 : 0, 0);
        mi.fireUntil = now + ms.sprayMs;
        ++g.mi.sprayMoves;
    } else {
        StandFire(thread, mi, handle, targetHandle, ms.sprayMs, now);
    }
    mi.leg = kLegSpray;
    mi.legAt = now;
    mi.legUntil = now + ms.sprayMs;
    mi.foughtAt = now;
    mi.legWhom = targetHandle;
    mi.legAmmo = MindAmmo(thread, member, handle);
    mi.legFrom = here;
    mi.trackWhom = targetHandle, mi.trackSince = now;
    member.lastOrder = member.burstAt = now;
    ++g.mi.flicks;
    if (LabOption("mindlog")) Log("squad: mind: %s was hit by slot %u from where it was not looking and turns on them", member.name, (unsigned)target);
    return true;
}

// A spray at the one who hit it (MindFlick) goes on for its time: the thoughts in between keep it (situation 3's
// suppressing fire, before it gets out of their line: GoesToHide).
bool MindSpraying(Member& member, uint32_t targetHandle, unsigned long now) {
    Mind& mi = member.mi;
    if (mi.leg != kLegSpray || now >= mi.legUntil || mi.legWhom != targetHandle) return false;
    mi.foughtAt = now;
    return true;
}

// Each thought with an opponent: what it sees of them now, against what it saw before. A strong bot that comes round
// a corner into a fight it lost sight of a moment ago comes in diving.
void MindEntry(Member& member, uint32_t target, unsigned long now) {
    Mind& mi = member.mi;
    const bool clear = member.lastClear && target != kSlots;
    if (clear && !mi.wasClear && mi.lostSightAt && now - mi.lostSightAt <= kEntryLostMs && member.lastClearWhom == target &&
        member.lastDistance >= kEntryFrom && member.lastDistance <= kEntryTo && Dice(100) < (uint32_t)MindOf(member).entryPct) {
        mi.forceDiveUntil = now + kForceDiveMs;
        ++g.mi.entryDives;
        if (LabOption("mindlog")) Log("squad: mind: %s comes round into its fight with slot %u diving (%.0f m)", member.name, (unsigned)target, member.lastDistance);
    }
    if (!clear && mi.wasClear) mi.lostSightAt = now;
    mi.wasClear = clear;
    if (target != kSlots && (clear || member.lastDistance <= kFoeNear)) mi.contactUntil = now + kContactMs;
}

bool MindForcesDive(const Member& member, unsigned long now) { return now < member.mi.forceDiveUntil; }

// The pace of a way: a sprint when nobody is expected (a weak bot does not always), a run once somebody is about.
int TravelPace(Member& member, unsigned long now) {
    Mind& mi = member.mi;
    if (LabOption("nosprint") || !MindOn()) return 3;
    if (now < mi.contactUntil && !LabOption("sprintall")) {
        ++g.mi.runOrders;
        return 3;
    }
    if (now >= mi.sprintRollAt) {
        mi.sprintRollAt = now + 6000;
        mi.sprints = LabOption("sprintall") || Dice(100) < (uint32_t)MindOf(member).sprintPct;
    }
    ++(mi.sprints ? g.mi.sprintOrders : g.mi.runOrders);
    return mi.sprints ? kSprintPace : 3;
}

bool Travelling(const Member& member) {
    switch (member.doing) {
        case Doing::Exploring: case Doing::Walking: case Doing::Trail: case Doing::Straight: case Doing::Goal: case Doing::Running: return true;
        case Doing::ClosingIn: return !member.lastClear;
        default: return false;
    }
}

// The look of a good player on the way (bot rework M2): along the longest open lines from where it stands that it has
// not checked for a while (the nav data's sight table), the more so toward where fights were lately and round the bend
// its route takes next; over its shoulder only for the stronger ones. False when the level has no nav data or nothing
// is worth a look.
const float kDangerSight = 6.0f;            // a line this long or longer is where somebody could come from
const unsigned long kLookedFreshMs = 5000;  // a way looked at is worth a look again after this long
const int kLookWastePct[] = {50, 35, 25, 15, 8, 3};  // a look is a plain one to a side (the plan: half of the weakest's are wasted)
static_assert(sizeof kLookWastePct / sizeof kLookWastePct[0] == kSkillCount, "wasted looks per skill");
bool DangerLook(Member& member, const Spot& here, float facing, unsigned long now, float* heading) {
    const int point = NavPointAt(here, 2.0f);
    if (point < 0) return false;
    Mind& mi = member.mi;
    const int ahead = NavDirection(facing);
    for (int k = -2; k <= 2; ++k) mi.lookedAt[(ahead + k) & (kNavDirections - 1)] = now;  // (what it faces it sees anyway)
    int bend = -1;
    if (member.routeCount && member.routeNext + 2 < member.routeCount) {
        const Spot& a = member.routeAt[member.routeNext];
        const Spot& c = member.routeAt[member.routeNext + 2];
        if (OffLine(member.routeAt[member.routeNext + 1], a, c) > 1.0f || OffLine(c, here, a) > 2.0f) bend = NavDirectionTo(here, c);
    }
    const bool strong = member.skill - kSkills >= 3;
    int best = -1;
    float bestScore = 0;
    for (int d = 0; d < kNavDirections; ++d) {
        int off = (d - ahead) & (kNavDirections - 1);
        if (off > kNavDirections / 2) off = kNavDirections - off;
        if (off <= 2 || (off >= 7 && !strong)) continue;
        const float sight = NavSight(point, d, false);
        if (sight < kDangerSight && d != bend) continue;
        float score = std::min(sight, 30.0f) / 30.0f * std::min(1.0f, (float)(now - mi.lookedAt[d]) / (float)kLookedFreshMs);
        if (d == bend) score += 0.6f;
        float x, y;
        LookPoint((float)d * (360.0f / kNavDirections), here.x, here.y, &x, &y, std::min(sight, 25.0f));
        if (HeatNear(Spot{x, y, here.z}) > 0) score *= 1.5f;
        score *= 0.85f + 0.3f * (float)Dice(100) / 100.0f;
        if (score > bestScore) bestScore = score, best = d;
    }
    if (best < 0 || bestScore < 0.1f) return false;
    for (int k = -1; k <= 1; ++k) mi.lookedAt[(best + k) & (kNavDirections - 1)] = now;
    if (best == bend) ++g.mi.bendLooks;
    *heading = (float)best * (360.0f / kNavDirections);
    return true;
}

// Each tick of a living bot: on the way somewhere it checks its sides (the head turns; what it notices follows, see
// ChooseTarget) and now and then where it last saw an opponent; its speed is measured by pace.
// The real fire trial's look at a shot: the gun's rounds went down (a real round left it) and the game's word that the
// body shoots. A running count every 25 shots (a lab match is ended from outside, before its summary).
void RealFireLook(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Mind& mi = member.mi;
    if (!mi.realFireAt || now - mi.realFireAt < kRealFireLookMs) return;
    mi.realFireAt = 0;
    MindMatch& m = g.mi;
    ++m.realLooked;
    if (member.weapon && Call(thread, kGetAmmoInPedWeapon, handle, member.weapon->hash).Int() < mi.realAmmo) ++m.realRounds;
    if (Call(thread, kIsPedShooting, handle).Bool()) ++m.realShooting;
    if (m.realLooked % 25 == 0) {
        Log("squad: real fire trial (%s): %d shot(s) asked of the game, %d refused; of %d looked at, the gun's rounds went down %d time(s), the game said "
            "the body shot %d time(s)", LabOption("realfire") ? "shoot at a place" : "forced fire", m.realAsked, m.realRefused, m.realLooked, m.realRounds,
            m.realShooting);
    }
}

void MindTick(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Mind& mi = member.mi;
    RealFireLook(thread, member, handle, now);
    if (!MindOn() || member.hurt || member.doing == Doing::Shooting) return;
    if (Travelling(member) && now - mi.speedAt >= 1000) {
        mi.speedAt = now;
        const float speed = Call(thread, kGetPedSpeed, handle).Float();
        if (speed > 0.5f && speed < 20.0f) {
            const int pace = mi.sprints && now >= mi.contactUntil ? 1 : 0;
            ++g.mi.speedSamples[pace];
            g.mi.speedSum[pace] += speed;
        }
    }
    if (LabOption("nolook") || now < mi.lookNextAt) return;
    const MindSkill& ms = MindOf(member);
    mi.lookNextAt = now + MindSpan(ms.lookFrom, ms.lookTo);
    const float facing = Call(thread, kGetPedHeading, handle).Float();
    float heading;
    if (mi.knownAt && now - mi.knownAt < 20000 && Between(here, mi.knownSpot) < 45.0f && Dice(100) < (uint32_t)ms.lookKnownPct) {
        heading = HeadingTo(here, mi.knownSpot);
    } else if (Dice(100) >= (uint32_t)kLookWastePct[member.skill - kSkills] && !Classic("oldlook") && DangerLook(member, here, facing, now, &heading)) {
        ++g.mi.dangerLooks;
    } else if (Dice(5) == 0) {
        heading = facing;
    } else if (member.skill - kSkills >= 2 && Dice(5) == 0) {
        heading = facing + 180.0f + (float)((int)Dice(61) - 30);  // (over its shoulder: who follows it)
    } else {
        mi.lookSide = -mi.lookSide;
        heading = facing + (float)mi.lookSide * (45.0f + (float)Dice(41));
    }
    float x, y;
    LookPoint(heading, here.x, here.y, &x, &y, kLookFar);
    const unsigned long lookMs = 700 + Dice(500);
    Call(thread, kTaskLookAtCoord, handle, x, y, here.z + 0.5f, (int)lookMs, 0);
    mi.lookHeading = heading;
    mi.lookUntil = now + lookMs;
    ++g.mi.looks;
}

// Whether an opponent at `toward` (a heading) is where it looks aside just now.
bool MindLooksToward(const Member& member, float toward, unsigned long now) {
    return now < member.mi.lookUntil && MindOff(member.mi.lookHeading, toward) <= member.skill->sees;
}

void MindSaw(void* thread, Member& member, uint32_t target, unsigned long now) {
    if (target == kSlots || !member.lastClear) return;
    member.mi.knownSpot = Where(thread, BridgeSlotHandle(target));
    member.mi.knownAt = now;
}

void MindSummary() {
    const MindMatch& m = g.mi;
    LookLog();
    BulletClockSummary();
    if (g.dm.hits) {
        Log("squad: damage: %d hit(s) on bots, %d of them to the head (%d with the head's extra), %d health lost in all; %d body(ies) given their 300 back "
            "after the mode script's 200", g.dm.hits, g.dm.headHits, g.dm.headExtras, g.dm.lost, g.dm.spawnHeals);
    }
    for (int w = 0; w < kWayCount; ++w) {
        if (!m.legs[w]) continue;
        Log("squad: mind: %s legs %d (%.1f s a leg): fired in %d, seen firing in %d of %d frames; %.1f m a leg, %d went nowhere; %d hit(s) landed", kWayNames[w],
            m.legs[w], (float)m.legMs[w] / 1000.0f / (float)m.legs[w], m.legsFired[w], m.rounds[w], m.legLooks[w], m.metres[w] / (float)m.legs[w],
            m.legsNowhere[w], m.hitsBy[w]);
    }
    if (m.fightingMs) {
        Log("squad: mind: movement: fighting bots stood still while firing %.1f%% of their fighting time (%.0f s of %.0f s); %d A-D strafe leg(s), "
            "%d head-shot leg(s) on the move, %d short burst(s) boxed in, %d leg(s) cut for a held shot so the body turns",
            100.0 * (double)m.stillFiringMs / (double)m.fightingMs, m.stillFiringMs / 1000.0, m.fightingMs / 1000.0, m.strafeLegs, m.tapsMoving, m.boxedIn,
            m.heldTurns);
    }
    if (m.stands || m.taps || m.tapsUnderFire) {
        Log("squad: mind: standing bursts %d: seen firing in %d, in %d of %d frames; %d hit(s) landed; head shots %d, seen firing in %d%s; %d not "
            "taken under fire", m.stands, m.standsFired, m.standRounds, m.standLooks, m.hitsStand, m.taps, m.tapsFired, m.tapOff ? ", switched off" : "",
            m.tapsUnderFire);
    }
    if (m.shotsDriven) {
        Log("squad: mind: run and gun: %d shot(s) pulled, %d as real bullets; the game's fire command seen firing %d of %d times%s; %d reload(s); %d leg(s) "
            "cut short going nowhere; %d hit(s) landed otherwise", m.shotsDriven, m.bulletsFired, m.forceSeen, m.forceTried,
            m.runBullets ? " (given up)" : "", m.reloads, m.nowhereCut, m.hitsOther);
        const int paceLooks = m.quietLooks[0] + m.quietLooks[1];
        Log("squad: mind: run and gun speed: %.1f m/s (%d looks)", paceLooks ? m.paceSum / (float)paceLooks : 0.0f, paceLooks);
        Log("squad: mind: the aiming task by the game's routes: %d leg(s), %.2f m/s, %d went nowhere, %d stopped short; straight: %d leg(s), %.2f m/s, "
            "%d went nowhere, %d stopped short; %d leg place(s) from the nav data", m.aim.legs[0], m.aim.Speed(0), m.aimNowhere[0], m.aimStalls[0],
            m.aim.legs[1], m.aim.Speed(1), m.aimNowhere[1], m.aimStalls[1], m.navLegs);
        if (m.quiet.legs[1]) {
            Log("squad: mind: the aiming task with its own fire: %d leg(s), %.2f m/s, still at %d of %d looks; without: %d leg(s), %.2f m/s, still at %d of %d looks",
                m.quiet.legs[0], m.quiet.Speed(0), m.quietStill[0], m.quietLooks[0], m.quiet.legs[1], m.quiet.Speed(1), m.quietStill[1], m.quietLooks[1]);
        }
    }
    const int gunHeld = m.gunLooks[1] + m.gunLooks[2] + m.gunLooks[3], gunAsked = m.gunLooks[0] + gunHeld;
    if (gunAsked) {
        Log("squad: mind: the bots' own bullets: %d shot(s) asked for, the body facing the place within %.0f degrees %d time(s), within 60 %d, "
            "within 90 %d, further off %d; %d held back until the body had turned (%d of them fired, after %lu ms on average); %d bullet call(s) in all",
            gunAsked, kGunCone, m.gunLooks[0], m.gunLooks[1], m.gunLooks[2], m.gunLooks[3], gunHeld, m.gunWaited,
            m.gunWaited ? m.gunWaitMs / (unsigned long)m.gunWaited : 0ul, m.gunFired);
    }
    if (m.turnHits) {
        Log("squad: mind: %d hit(s) from more than %.0f degrees off its facing: %.0f degrees off on average at the hit, %.0f degrees %lu ms later; "
            "%d turn task(s), %d fast turn step(s)", m.turnHits, kTurnWatchFrom, m.turnFromSum / (float)m.turnHits, m.turnLaterSum / (float)m.turnHits, kTurnLookMs,
            m.turnTasks, m.turnSteps);
    }
    if (g.tk.rolls || m.rollsNotFacing || m.divesNotFacing || m.throwsNotFacing) {
        Log("squad: mind: %d roll(s) out of the line of fire, %d of them right after a kill, the rest just after a hit; given up because the body did "
            "not face the right way: %d roll(s), %d dive(s), %d throw(s) (%d time(s) turned to its opponent to throw)", g.tk.rolls, g.tk.killRolls,
            m.rollsNotFacing, m.divesNotFacing, m.throwsNotFacing, m.throwTurns);
    }
    if (m.aimShots) {
        Log("squad: mind: aim model: %d bullet(s), off by %.2f times a steady shot at a still opponent on average; opponents crossed the line of fire at "
            "%.1f m/s, the bots themselves moved at %.1f m/s; %d at the head, %d thrown off by a turn back, %d by a hit just taken, %d suppressing an "
            "opponent out of sight%s", m.aimShots, m.aimTimesSum / (float)m.aimShots, m.aimCrossSum / (float)m.aimShots, m.aimOwnSum / (float)m.aimShots,
            m.aimHeads, m.aimJukes, m.aimFlinches, m.aimBlind, Classic("oldaim") ? " (1.2.0's aim)" : "");
    }
    if (m.reactions) {
        Log("squad: mind: reactions: %d first shot(s) at a new opponent, %lu ms on average after it could shoot (%lu ms meant, %d late); %d time(s) surprised%s",
            m.reactions, m.reactionMs / (unsigned long)m.reactions, m.reactionPlannedMs / (unsigned long)m.reactions, m.reactionsLate, m.surprises,
            Classic("oldreact") ? " (1.2.0's reactions)" : "");
    }
    if (m.unnoticedLegs || m.evadesOwed || m.urgentSwitches || m.pushLegs || m.adsLegs || m.standsCutByHit) {
        Log("squad: mind: situations: %d crouched aimed leg(s) at an opponent that had not noticed the bot (%d cut short when it did); %d way(s) out of "
            "an unseen shooter's line to cover; %d turn(s) to a more urgent opponent among several; %d leg(s) pushing in, firing, on an opponent it had "
            "not hurt; %d leg(s) down the sights at range; %d standing leg(s) ended by a hit", m.unnoticedLegs, m.steadyCut, m.evadesOwed, m.urgentSwitches,
            m.pushLegs, m.adsLegs, m.standsCutByHit);
    }
    Log("squad: mind: hit from unseen %d time(s), flicked %d (%d spraying on the move); changed how they fight %d time(s) (%d dives, %d breaks away), %d entry dive(s), %d switch(es) to a "
        "nearer threat; %d look(s) aside (%d along open lines of the nav data, %d of them round a bend ahead); ways sprinted %d, run %d; speed %.1f m/s sprinting (%d looks), %.1f running (%d); sight lines %d asked, %d from the cache",
        m.hitsUnseen, m.flicks, m.sprayMoves, m.changes, m.changeDives, m.changeEvades, m.entryDives, m.switches, m.looks, m.dangerLooks, m.bendLooks, m.sprintOrders, m.runOrders,
        m.speedSamples[1] ? m.speedSum[1] / (float)m.speedSamples[1] : 0.0f, m.speedSamples[1], m.speedSamples[0] ? m.speedSum[0] / (float)m.speedSamples[0] : 0.0f,
        m.speedSamples[0], m.losAsked, m.losCached);
}
