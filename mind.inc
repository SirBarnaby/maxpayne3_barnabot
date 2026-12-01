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
//   4. Fight (MindFight): never standing still to aim. It fights in legs of about a second: running sideways or
//      keeping its weapon's distance with its gun up and firing (the game's walk-while-aiming task with its fire flag),
//      a weak bot now and then standing for a burst, a strong one at range now and then a few aimed shots at the head.
//      Every bot empties its magazine; only the weakest fires short bursts (kFire). Its aim settles on a new opponent
//      over a moment (sure shots come more often the longer it tracks them).
//   5. Travel: sprinting when nobody is expected; on the way with its eyes open (it looks left, right and to where it
//      last saw somebody, as a player checks corners) and at a run once somebody is about (TravelPace, MindLook).
// The skill (kMindSkills) makes all of this slower, rarer and plainer for weak bots and quicker and wiser for strong
// ones. The ways of firing on the move are judged per match by how often the body is seen firing (MindJudge).
// Lab words: nomind (the earlier fighting: standing bursts and a step between them), mindlog, way0/way1/way2 (one way
// of firing on the move), nolook, nosprint, sprintall, notap, noflick, nochange.

const uint32_t kTaskLookAtCoord = 0x7B784DD8;           // (body, x, y, z, ms, flags)
const uint32_t kHasPedBeenDamagedByPed = 0xEA58F6FB;    // (body, other, 0)
const uint32_t kClearPedLastDamageEntity = 0xBDB4D36B;  // (body)
const uint32_t kTaskShootAtCoord = 0x601C22E3;          // (body, x, y, z, ms, firing pattern, yes/no, yes/no): as TASK_SHOOT_AT_PED
const int kHeadBone = 1205;
const int kSprintPace = 4;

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
    {45, 1500, 2300, 0.80f, 2600, 30, 0, 900, 55, 900, 3000, 4500, 0, 45, 15, 0},    // Fugitive
    {25, 1300, 2000, 0.90f, 2000, 40, 0, 700, 70, 1100, 2400, 3800, 10, 60, 30, 0},  // Hard-Boiled
    {12, 1100, 1800, 1.00f, 1600, 50, 0, 550, 80, 1200, 1800, 3000, 25, 75, 45, 0},  // Dead on Arrival
    {6, 950, 1600, 1.00f, 1200, 55, 0, 420, 90, 1300, 1400, 2400, 40, 90, 60, 10},   // Hardcore
    {0, 800, 1400, 1.10f, 900, 60, 15, 320, 100, 1400, 1000, 1900, 55, 100, 75, 30},  // Old School
    {0, 700, 1250, 1.15f, 700, 65, 25, 250, 100, 1500, 800, 1600, 65, 100, 85, 40},   // New York Minute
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

const MindSkill& MindOf(const Member& member) { return kMindSkills[member.skill - kSkills]; }
unsigned long MindSpan(unsigned long from, unsigned long to) { return from + (to > from ? Dice((uint32_t)(to - from + 1)) : 0); }
void LookPoint(float heading, float x0, float y0, float* x, float* y) {
    const float r = heading * 0.01745329f;
    *x = x0 - std::sin(r) * kLookFar;
    *y = y0 + std::cos(r) * kLookFar;
}
float MindOff(float a, float b) {
    float off = std::fabs(a - b);
    off = std::isfinite(off) ? std::fmod(off, 360.0f) : 0.0f;
    return off > 180.0f ? 360.0f - off : off;
}
bool MindOn() { return !LabOption("nomind"); }
int MindAmmo(void* thread, const Member& member, uint32_t handle) { return Call(thread, kGetAmmoInPedWeapon, handle, member.weapon->hash).Int(); }

// The way of firing on the move in use (a lab word can fix one).
MindWay MindWayNow() {
    if (LabOption("way0")) return kWayAimFire;
    if (LabOption("way1")) return kWayShootMove;
    if (LabOption("way2")) return kWayStepBurst;
    return g.mi.way;
}

// A way is judged once it has had enough legs: one whose legs mostly fire nothing (or go nowhere) gives way to the next.
void MindJudge() {
    const MindWay way = g.mi.way;
    if (g.mi.wayJudged[way] || g.mi.legs[way] < kWayJudge || LabOption("way0") || LabOption("way1") || LabOption("way2")) return;
    g.mi.wayJudged[way] = true;
    const float fired = (float)g.mi.legsFired[way] / (float)g.mi.legs[way], nowhere = (float)g.mi.legsNowhere[way] / (float)g.mi.legs[way];
    static const char* const kNames[] = {"walk-while-aiming with fire", "walk-while-shooting", "steps between standing bursts"};
    const bool bad = fired < kWayFiresAtLeast || nowhere > kWayNowhereAtMost;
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
    const int rounds = mi.legFiring;  // (looks that saw it firing)
    const int looks = mi.legLooks;
    mi.legLooks = mi.legFiring = 0;
    const unsigned long took = now - mi.legAt;
    switch (mi.leg) {
        case kLegMove: {
            const float moved = BetweenFlat(here, mi.legFrom);
            ++g.mi.legs[mi.legWay];
            g.mi.legMs[mi.legWay] += took;
            g.mi.rounds[mi.legWay] += rounds;
            g.mi.legLooks[mi.legWay] += looks;
            g.mi.metres[mi.legWay] += moved;
            if (rounds) ++g.mi.legsFired[mi.legWay];
            if (moved < kMovedAtLeast) ++g.mi.legsNowhere[mi.legWay];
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
    const float settled = tracked >= ms.settleMs ? 1.0f : ((float)ms.settleFrom + (100.0f - (float)ms.settleFrom) * (float)tracked / (float)ms.settleMs) / 100.0f;
    const int trial = FireTrial(now);
    const bool sure = trial >= 0 ? trial == 2
                                 : LabOption("perfect") || (!LabOption("noperfect") && (float)Dice(100) < (float)ToolkitSure(member, target, now) * settled);
    Call(thread, kSetPedPerfectAccuracyOverride, handle, sure ? 1 : 0);
}

// A new leg of the fight.
void MindStartLeg(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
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
    // A few aimed shots at the head (the strong ones, at range, when the game's task fires).
    if (!evading && ms.tapPct && !g.mi.tapOff && !LabOption("notap") && member.lastDistance >= kTapFrom && Dice(100) < (uint32_t)ms.tapPct) {
        CommandResult head = Call(thread, kGetPedBoneCoords, targetHandle, kHeadBone, 0.0f, 0.0f, 0.0f);
        const Spot there = Where(thread, targetHandle);
        Spot aim{head.Float(0), head.Float(1), head.Float(2)};
        if (!(Between(aim, there) < 1.5f && aim.z > there.z)) aim = Spot{there.x, there.y, there.z + 0.62f};  // (a bone the game did not give)
        ToolkitStand(thread, member, handle);
        Call(thread, kSetPedPerfectAccuracyOverride, handle, 1);
        Call(thread, kTaskShootAtCoord, handle, aim.x, aim.y, aim.z, (int)kTapMs, kFiringPattern, 1, 0);
        mi.leg = kLegTap;
        mi.legUntil = now + kTapMs;
        member.lastOrder = member.burstAt = now;
        return;
    }
    // A standing burst: the weak ones' habit; one in two legs with the plainest way.
    const bool stepBurst = way == kWayStepBurst;
    const bool stand = LabOption("standfight") || (g.runAndStun && member.special) ||
                       (!evading && (stepBurst ? !mi.stepNext : Dice(100) < (uint32_t)ms.standPct));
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
            float along = 0;
            const float suits = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
            if (member.skill->mindsRange) {
                if (member.lastDistance > suits * kRangeFar) along = kMoveBias;
                else if (member.lastDistance < suits * kRangeNear) along = -kMoveBias;
            }
            along = std::max(-1.0f, std::min(1.0f, along + member.traits->leans));
            float step = member.skill->step * ms.stepTimes * (0.75f + 0.05f * (float)Dice(11));
            if (evading) along = -0.6f, step *= 1.4f;
            Spot to{};
            bool found = false;
            for (int i = 0; i < 4 && !found; ++i) {
                const int tried = i & 1 ? -side : side;
                if (!MovePlace(thread, handle, here, towardX, towardY, tried, along, i < 2 ? step : step * 0.5f, &to)) continue;
                side = tried, found = true;
            }
            for (int i = 0; i < 2 && !found; ++i) {
                const float toward = (along < 0) == (i == 0) ? -1.0f : 1.0f;
                found = MovePlace(thread, handle, here, towardX, towardY, 0, toward, step * 0.6f, &to);
            }
            if (found) {
                ToolkitStand(thread, member, handle);
                if (way == kWayShootMove) Call(thread, kTaskGoToCoordWhileShooting, handle, to.x, to.y, to.z, 3, 0.5f, 40.0f, targetHandle, 1);
                else Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, 3, 1, 0.5f, 0, 1, 0);
                mi.leg = kLegMove;
                mi.legWay = way;
                mi.legTo = to;
                mi.legSide = side;
                mi.legUntil = now + (stepBurst ? kStepBurstStepMs : MindSpan(ms.legFrom, ms.legTo));
                mi.stepNext = false;
                member.lastOrder = now;
                return;
            }
            ++g.movesNoRoom;
        }
    }
    // Standing (crouched behind something when it can): a burst, its whole magazine for all but the weakest.
    const float standsWithin = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
    ToolkitCrouch(thread, member, handle, standsWithin, now);
    Call(thread, kTaskShootAtPed, handle, targetHandle, (int)ToolkitBurstMs(member), kFiringPattern, 1, 0, 0);
    mi.leg = kLegStand;
    mi.legUntil = now + ToolkitBurstMs(member) + ToolkitPauseMs(member, now);
    mi.stepNext = true;
    member.lastOrder = member.burstAt = now;
}

// The fight, each thought while it has an opponent to shoot at: the leg under way runs its time, then the next.
void MindFight(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, bool sameTarget,
               unsigned long now) {
    Mind& mi = member.mi;
    if (mi.trackWhom != targetHandle) mi.trackWhom = targetHandle, mi.trackSince = now;
    const bool goingOn = sameTarget && member.doing == Doing::Shooting && mi.leg != kLegNone && mi.legWhom == targetHandle;
    if (goingOn && now < mi.legUntil && !(mi.leg == kLegMove && BetweenFlat(here, mi.legTo) <= kMoveThere)) return;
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
    mi.contactUntil = now + kContactMs;
    if (who != kSlots) {
        mi.whoHit = who;
        mi.whoHitUntil = now + kWhoHitMs;
        const bool unseen = who != member.target || !member.lastClear;
        if (unseen && !mi.flickAt && !LabOption("noflick") && member.doing != Doing::Goal && Dice(100) < (uint32_t)ms.flickPct) {
            mi.flickAt = now + ms.flickMs + Dice(150);
            ++g.mi.hitsUnseen;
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

// Hit from where it was not looking: once its reaction time has passed it turns on them and empties its gun their way,
// seen or not (a player's mad minute: the spread may find them).
bool MindFlick(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    Mind& mi = member.mi;
    if (!mi.flickAt || now < mi.flickAt) return false;
    mi.flickAt = 0;
    if (target == kSlots || target != mi.whoHit || member.tk.diveStep != kDiveNone) return false;
    const uint32_t targetHandle = BridgeSlotHandle(target);
    if (!Living(thread, targetHandle)) return false;
    MindEndLeg(thread, member, handle, here, now);
    ToolkitStand(thread, member, handle);
    Call(thread, kSetPedHeading, handle, HeadingTo(here, Where(thread, targetHandle)));
    Call(thread, kSetPedPerfectAccuracyOverride, handle, 0);
    const MindSkill& ms = MindOf(member);
    Call(thread, kTaskShootAtPed, handle, targetHandle, (int)ms.sprayMs, kFiringPattern, 1, 0, 0);
    mi.leg = kLegSpray;
    mi.legAt = now;
    mi.legUntil = now + ms.sprayMs;
    mi.legWhom = targetHandle;
    mi.legAmmo = MindAmmo(thread, member, handle);
    mi.legFrom = here;
    mi.trackWhom = targetHandle, mi.trackSince = now;
    member.lastOrder = member.burstAt = now;
    ++g.mi.flicks;
    if (LabOption("mindlog")) Log("squad: mind: %s was hit by slot %u from where it was not looking and turns on them", member.name, (unsigned)target);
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

// Each tick of a living bot: on the way somewhere it checks its sides (the head turns; what it notices follows, see
// ChooseTarget) and now and then where it last saw an opponent; its speed is measured by pace.
void MindTick(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Mind& mi = member.mi;
    if (!MindOn() || member.hurt) return;
    if (mi.leg != kLegNone && member.doing == Doing::Shooting) {
        ++mi.legLooks;
        if (Call(thread, kIsPedShooting, handle).Bool()) ++mi.legFiring;
    }
    if (!Travelling(member)) return;
    if (now - mi.speedAt >= 1000) {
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
    } else if (Dice(5) == 0) {
        heading = facing;
    } else {
        mi.lookSide = -mi.lookSide;
        heading = facing + (float)mi.lookSide * (45.0f + (float)Dice(41));
    }
    float x, y;
    LookPoint(heading, here.x, here.y, &x, &y);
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
    if (g.dm.hits) {
        Log("squad: damage: %d hit(s) on bots, %d of them to the head (%d with the head's extra), %d health lost in all; %d body(ies) given their 300 back "
            "after the mode script's 200", g.dm.hits, g.dm.headHits, g.dm.headExtras, g.dm.lost, g.dm.spawnHeals);
    }
    static const char* const kNames[] = {"walk-while-aiming", "walk-while-shooting", "step-and-burst"};
    for (int w = 0; w < kWayCount; ++w) {
        if (!m.legs[w]) continue;
        Log("squad: mind: %s legs %d: seen firing in %d, at %d of %d looks; %.1f m a leg, %d went nowhere", kNames[w], m.legs[w], m.legsFired[w],
            m.rounds[w], m.legLooks[w], m.metres[w] / (float)m.legs[w], m.legsNowhere[w]);
    }
    if (m.stands) {
        Log("squad: mind: standing bursts %d: seen firing in %d, at %d of %d looks; head shots %d, seen firing in %d%s", m.stands, m.standsFired,
            m.standRounds, m.standLooks, m.taps, m.tapsFired, m.tapOff ? ", switched off" : "");
    }
    Log("squad: mind: hit from unseen %d time(s), flicked %d; changed how they fight %d time(s) (%d dives, %d breaks away), %d entry dive(s), %d switch(es) to a "
        "nearer threat; %d look(s) aside; ways sprinted %d, run %d; speed %.1f m/s sprinting (%d looks), %.1f running (%d); sight lines %d asked, %d from the cache",
        m.hitsUnseen, m.flicks, m.changes, m.changeDives, m.changeEvades, m.entryDives, m.switches, m.looks, m.sprintOrders, m.runOrders,
        m.speedSamples[1] ? m.speedSum[1] / (float)m.speedSamples[1] : 0.0f, m.speedSamples[1], m.speedSamples[0] ? m.speedSum[0] / (float)m.speedSamples[0] : 0.0f,
        m.speedSamples[0], m.losAsked, m.losCached);
}
