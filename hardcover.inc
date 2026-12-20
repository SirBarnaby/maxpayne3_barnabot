// Max Payne 3 KEX, squad.cpp: hard cover for the arch body (lab word hard; included after style.inc, before arch.inc).
//
// The owner, 2026-12-18: "I never saw anyone seeking hard cover ... on the keyboard I press Q and the system puts me
// into cover and I can blind fire and I can peek and I can vault over cover. This is what I want, with correct
// animations." The arch body's cover skill only walked to a nav point and stood there (a007, a011: "poses taken 0";
// film a007 1:36-2:01, upright behind a tank). The game's own cover task still puts no bot in cover, even at a cover
// point made for it (ADD_SPATIALDATA_COVER_POINT, lab p001), so this is a player's cover built from the players' own
// cover clips (cover.inc, proven in pictures r377c-r385c), the way a player plays it:
//   1. Seek: a nav place within kHcWithin of way whose wall hides it from the opponent: crouched behind low cover (it
//      sees them standing) or standing at high cover; at the range its gun likes, out of the other opponents' sight,
//      not in the open, forward when it pushes. It runs there along the nav links, vaulting what is in the way.
//   2. Snap: at the place the wall is looked at with the game's own probe toward the opponent (WallAhead, CoverProbe):
//      a step up to a wall a little way off (at most kHcStepsMost), low cover, a corner to lean out of, or no pose (no
//      wall, a dead wall): the place is given up and another sought.
//   3. In cover: the pose (CoverHold: crouched behind low cover or pressed to the corner, turned to the opponent at the
//      game's pace), a reload there when its magazine is low, blindfire over the top or round the corner now and then
//      (CoverHold's own rule: only at an opponent it knows is near).
//   4. Peek: out of the pose to fire aimed: up over low cover, or a step out of the corner, its gun on them (the pad's
//      gun fires as for any stand), for a moment by skill; then back into the pose.
//   5. Leave: flanked (the opponent sees its crouched body there), the opponent near, gone or not seen for long, or its
//      time up (then the mind sends it on to the next cover); or over the top: with the opponent hurt or reloading and
//      itself well, a vault over low cover toward them (the players' vault clip, VaultCarry).
// Lab words: hard (this body), hardlog (every step in the log). Split words hard-a .. hard-f work as for any word.

const uint32_t kHcIsPedReloading = 0x961E1745;  // IS_PED_RELOADING (ped)
const float kHcWithin = 14.0f;              // way to a cover place, metres
const float kHcNearest = 6.0f;              // never a cover place this near the opponent
const float kHcLeaveNear = 5.0f;            // the opponent this near: out to fight
const int kHcStepsMost = 2;
const unsigned long kHcGoExtraMs = 3000;    // a way to cover takes at most its length at 1.6 m/s plus this
const unsigned long kHcSettleMostMs = 3000; // no pose this long after it got there: given up
const unsigned long kHcBadMs = 30000;       // a place with no pose is not chosen again for this long
const unsigned long kHcSeenMostMs = 700;    // seen crouched behind its cover this long: flanked, it leaves
const unsigned long kHcLostMs = 6000;       // the opponent not seen for this long: it leaves to look for them
const float kHcVaultPast = 1.6f;            // a vault over its cover lands this far past the wall
const float kHcWallFar = 2.6f;              // a place's wall at most this far toward the opponent
const float kHcNearEnough = 2.5f;          // held up this near its place: it looks for the wall from there
const unsigned long kHcStepMs = 2500;       // a step up to the wall may take this long
const int kHcWallLooks = 8;                 // places looked at with the probe, best first            // a vault over its cover lands this far past the wall
const int kHcLogged = 30;
// The peek's length and the wait between peeks, by skill (Fugitive .. New York Minute).
const unsigned long kHcPeekMs[] = {800, 900, 1000, 1150, 1300, 1450};
const unsigned long kHcPeekGapMs[] = {3200, 2800, 2400, 2000, 1700, 1400};
static_assert(sizeof kHcPeekMs / sizeof kHcPeekMs[0] == kSkillCount, "peek length per skill");
static_assert(sizeof kHcPeekGapMs / sizeof kHcPeekGapMs[0] == kSkillCount, "peek gap per skill");

enum HcStage : int { kHcNone, kHcGo, kHcSettle, kHcHide, kHcPeek, kHcBack };
enum HcWhy : int { kHcDone, kHcSeen, kHcNear, kHcLost, kHcCut, kHcNoPose, kHcVaulted, kHcStalled, kHcWhys };
const char* const kHcWhyNames[kHcWhys] = {"its time up", "flanked", "the opponent near", "the opponent gone", "cut short", "no pose there",
                                          "vaulted over", "no way there"};

bool HardOn() { return g.recommended || LabOption("hard"); }
bool HardLog() { return LabOption("hardlog"); }

void HardSay(const Member& member, int count, const char* format, ...) __attribute__((format(printf, 3, 4)));
void HardSay(const Member& member, int count, const char* format, ...) {
    if (count > kHcLogged && !HardLog() && !SpecFollows(member)) return;
    char text[256];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    Log("hard: %s %s", member.name, text);
}

bool HardBad(const ArchState& ar, const Spot& at, unsigned long now) {
    for (int i = 0; i < kHcBadKept; ++i) {
        if (ar.hcBadAt[i] && now - ar.hcBadAt[i] < kHcBadMs && BetweenFlat(at, ar.hcBad[i]) < 2.5f) return true;
    }
    return false;
}

// The best cover place against the opponent at `there`: its nav point (its way into st.path by PadPoint), -1 none.
int HardPlace(const Member& member, const Spot& here, const Spot& there, uint32_t target, bool push, unsigned long now) {
    const int from = NavReady() ? NavPointAt(here, 3.0f) : -1;
    if (from < 0) return -1;
    int out[kSpotLook];
    float way[kSpotLook];
    const int count = NavReach(from, kHcWithin, out, way, kSpotLook, !PadVaults(), now);  // (as every pad way: style.inc)
    const float ideal = StyleIdeal(member), range = member.weapon->range * member.tk.rangeTimes, dNow = BetweenFlat(here, there);
    Spot foes[kSlots];
    const int foeCount = StyleOtherFoes(member, target, now, foes);
    int pick[kSpotLook];
    float score[kSpotLook];
    int picks = 0;
    for (int i = 0; i < count; ++i) {
        const int p = out[i];
        const Spot at = NavSpot(p);
        const float d = BetweenFlat(at, there);
        if (d < kHcNearest || d > std::max(range, 12.0f) || HardBad(member.ar, at, now)) continue;
        if (NavSeenFrom(p, there, true)) continue;   // (no cover from them at all)
        const bool low = NavSeenFrom(p, there, false);  // (crouched it is hidden, standing it fires over the top)
        const bool marked = (NavFlags(p) & kNavCover) != 0;
        if (!low && !marked && way[i] > 0.5f) continue;  // (high cover only where the nav data marks a wall)
        float s = (low ? 4.0f : 2.5f) + (marked ? 1.5f : 0.0f);
        s -= std::fabs(d - ideal) / 6.0f;
        s -= 0.15f * way[i];
        s -= 2.0f * NavOpenness(p);
        s -= 1.5f * (float)StyleSeenBy(p, at, foes, foeCount, 35.0f);
        if (push) s += 0.2f * (dNow - d);
        for (int k = 0; k < member.st.lastSpotCount && k < kStylePath; ++k) {
            if (BetweenFlat(at, member.st.lastSpots[k]) < 2.5f) s -= 3.0f;
        }
        pick[picks] = p, score[picks] = s + (float)Dice(40) / 100.0f, ++picks;
    }
    // (Best first, the wall looked at with the game's probe: h001 gave up 45 of 128 places at arrival, "no wall" or
    // "no pose there": hidden by the ground's lie or a wall off to the side. A place counts only with a wall the pose
    // can be taken at, within the steps up to it.)
    for (int looks = 0; looks < kHcWallLooks && picks > 0; ++looks) {
        int top = 0;
        for (int i = 1; i < picks; ++i) top = score[i] > score[top] ? i : top;
        const int p = pick[top];
        pick[top] = pick[--picks], score[top] = score[picks];
        const Spot at = NavSpot(p);
        const float heading = HeadingTo(at, there);
        float hidden = 0.0f;
        const float wall = WallAhead(at, heading, &hidden);
        if (wall > kHcWallFar) continue;
        Spot snug = at;
        LookPoint(heading, at.x, at.y, &snug.x, &snug.y, hidden);
        const CoverKind kind = CoverProbe(snug, heading);
        if (kind != CoverKind::None && CoverMapFiresFrom(kind)) return p;
    }
    return -1;
}

// Out of cover: the pose let go, the body up, the place remembered (not the same one again at once).
void HardEnd(void* thread, Member& member, uint32_t handle, int why, unsigned long now) {
    ArchState& ar = member.ar;
    if (ar.hcStage == kHcNone) return;
    const int was = ar.hcStage;
    if (why == kHcNoPose) {
        const int i = ar.hcBadCount++ % kHcBadKept;
        ar.hcBad[i] = ar.hcSpot, ar.hcBadAt[i] = now ? now : 1;
    }
    CoverLeave(thread, member, handle);
    if (member.ducked) Call(thread, kSetPedDucking, handle, 0);
    member.ducked = false;
    member.tk.coverWanted = kCoverNone;
    StyleState& st = member.st;
    st.lastSpots[st.lastSpotCount % kStylePath] = ar.hcSpot;
    ++st.lastSpotCount;
    if (was >= kHcHide && ar.hcSince) g.ar.hcInMs += now - ar.hcSince;
    ar.hcStage = kHcNone;
    ++g.ar.hcLeft[why];
    HardSay(member, g.ar.hcLeft[why], "leaves its cover: %s (%d peek(s))", kHcWhyNames[why], ar.hcPeeks);
}

// The skill begins: a cover place found and the run there begun. False when there is none.
bool HardStart(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle, bool push,
               unsigned long now, unsigned long* until) {
    ArchState& ar = member.ar;
    HardEnd(thread, member, handle, kHcCut, now);
    ++g.ar.hcSought;
    const int place = HardPlace(member, here, there, target, push, now);
    if (place < 0) {
        ++g.ar.hcNone;
        HardSay(member, g.ar.hcNone, "finds no cover place within %.0f m against the player in slot %u (%.0f m off)", kHcWithin, (unsigned)target,
                BetweenFlat(here, there));
        return false;
    }
    ar.hcStage = kHcGo, ar.hcSpot = NavSpot(place), ar.hcSteps = 0, ar.hcPeeks = 0, ar.hcTarget = targetHandle;
    ar.hcStageAt = now ? now : 1, ar.hcSince = 0, ar.hcSeenSince = 0;
    ar.hcHeading = HeadingTo(ar.hcSpot, there);
    PadPoint(member.st, place, "runs for cover");
    const float way = BetweenFlat(here, ar.hcSpot);
    *until = now + kHcGoExtraMs + (unsigned long)(way / 1.6f * 1000.0f);
    HardSay(member, g.ar.hcSought, "runs for cover %.1f m off, %.0f m from the player in slot %u%s", way, BetweenFlat(ar.hcSpot, there), (unsigned)target,
            push ? " (forward)" : "");
    return true;
}

// Into its pose (at the snap and back from a peek): ducked, the aim task turning it to the opponent at the game's pace,
// until CoverHold settles the players' clip (kHcSettle); the next peek a skill's gap away.
void HardPose(void* thread, Member& member, uint32_t handle, unsigned long now) {
    ArchState& ar = member.ar;
    member.tk.coverWanted = ar.hcPose;
    member.ducked = true;
    member.duckedAt = now;
    Call(thread, kSetPedDucking, handle, 1);
    Call(thread, kTaskAimGunAtPed, handle, ar.hcTarget, (int)kHcSettleMostMs, 0);
    ar.hcStage = kHcSettle, ar.hcStageAt = now ? now : 1;
    ar.hcPeekAt = now + kHcPeekGapMs[StepOf(member)] + Dice(900);
}

// At its place: the wall looked at toward the opponent. A step up to it, the pose chosen (kHcSettle), or none (false).
bool HardSnap(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, unsigned long now) {
    ArchState& ar = member.ar;
    Kit& kit = member.tk;
    AnimDict dict;
    const char* gun;
    if (!CoverClipsFor(member, &dict, &gun)) {
        HardSay(member, ++g.ar.hcNoClips, "has no cover clips ready (%s)", gun);
        return false;
    }
    // (Toward the opponent now; else the way the place's wall was found when it was chosen: h005 gave up 7 places
    // with "no wall" once the opponent had moved.)
    float heading = HeadingTo(here, there), hidden = 0.0f;
    float wall = WallAhead(here, heading, &hidden);
    // (Then a little either side of that way: a body set down 0.3-0.8 m off its place looks past a corner's or a low
    // wall's end, and the drills' cover parts found "no wall" at 2-4 of 12 places the map said a player fires from,
    // q27-q33.)
    static const float kTurns[] = {0.0f, 20.0f, -20.0f, 40.0f, -40.0f};
    for (int i = 0; i < 5 && wall > kHcWallFar; ++i) {
        float hiddenThen = 0.0f;
        const float way = ar.hcHeading + kTurns[i], wallThen = WallAhead(here, way, &hiddenThen);
        if (wallThen <= kHcWallFar) heading = way, wall = wallThen, hidden = hiddenThen;
    }
    if (wall >= kWallNone) {
        ++g.ar.hcNoWall;
        HardSay(member, g.ar.hcNoWall, "finds no wall within %.1f m toward the player it hides from (%.1f m from its place, %d step(s) up taken)", kWallLook,
                BetweenFlat(here, ar.hcSpot), ar.hcSteps);
        return false;
    }
    if (wall > kWallSnug && ar.hcSteps < kHcStepsMost) {
        Spot to{0.0f, 0.0f, here.z};
        LookPoint(heading, here.x, here.y, &to.x, &to.y, hidden);
        ++ar.hcSteps, ++g.ar.hcSteps;
        PadPlace(member.st, to, "steps up to its cover's wall");
        ar.hcSpot = to;
        ar.until = std::max(ar.until, now + kHcStepMs);
        return true;
    }
    const CoverKind kind = CoverProbe(here, heading);
    if (kind == CoverKind::None || !CoverMapFiresFrom(kind)) {
        ++(kind == CoverKind::None ? g.ar.hcNoWall : g.ar.hcDead);
        HardSay(member, g.ar.hcDead + g.ar.hcNoWall, "takes no pose: %s", kind == CoverKind::None ? "the wall is no cover where it stands" : "a dead wall");
        return false;
    }
    ar.hcPose = CoverPoseAt(kind, here, heading, wall);
    kit.blindYet = false;
    member.hideTarget = target;
    ar.hcSpot = here;
    HardPose(thread, member, handle, now);
    ++g.ar.hcArrived;
    HardSay(member, g.ar.hcArrived, "snaps to %s, the wall %.1f m off", kCoverPoseText[ar.hcPose], wall);
    return true;
}

// Out of the pose to fire aimed: up over low cover, or a step out of the corner.
void HardPeek(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, unsigned long now) {
    ArchState& ar = member.ar;
    Kit& kit = member.tk;
    const int pose = kit.coverPose;
    CoverLeave(thread, member, handle);
    kit.coverWanted = kCoverNone;
    member.ducked = false;
    Call(thread, kSetPedDucking, handle, 0);
    ToolkitStand(thread, member, handle);
    StyleState& st = member.st;
    if (pose == kCoverHighLeft || pose == kCoverHighRight) {
        // (The edge is on the side it leans to: a step of a body's width out of the corner, still facing them.)
        float x = 0, y = 0;
        MoveWay(there.x - here.x, there.y - here.y, pose == kCoverHighLeft ? 1 : -1, 0.0f, &x, &y);
        PadPlace(st, Spot{here.x + 0.9f * x, here.y + 0.9f * y, here.z}, "steps out of its corner to fire");
    } else {
        PadStand(st, false, kHcPeekMs[StepOf(member)], now, "rises over its cover to fire");
    }
    ar.hcStage = kHcPeek, ar.hcStageAt = now ? now : 1;
    ++ar.hcPeeks;
    LabShowcase(member, kShowPeek, now);
    HardSay(member, ++g.ar.hcPeeks, "peeks out of %s to fire at the player %.0f m off", kCoverPoseText[pose], BetweenFlat(here, there));
}


// Over the top: a vault over low cover toward the opponent (true when it goes).
bool HardVault(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, unsigned long now) {
    const float heading = HeadingTo(here, there);
    float hidden = 0.0f;
    const float wall = WallAhead(here, heading, &hidden);
    if (wall >= kWallNone || wall > 1.4f) return false;
    Spot to{0.0f, 0.0f, here.z};
    LookPoint(heading, here.x, here.y, &to.x, &to.y, wall + kHcVaultPast);
    const int point = NavReady() ? NavPointAt(to, 1.2f) : -1;
    if (point >= 0) to.z = NavSpot(point).z;
    if (!HasFloor(to) || std::fabs(to.z - here.z) > 1.0f) return false;
    // (Nothing over the wall's top in the way: a level line at a standing chest over it.)
    const float from[3] = {here.x, here.y, here.z + 0.5f}, over[3] = {to.x, to.y, to.z + 0.5f};
    LineHit hit;
    if (LineProbe(from, over, kProbeLevel, &hit) == 1) return false;
    HardEnd(thread, member, handle, kHcVaulted, now);
    VaultCarry(thread, member, handle, here, to, point, now);
    HardSay(member, ++g.ar.hcVaults, "vaults over its cover toward the player %.0f m off", BetweenFlat(here, there));
    return true;
}

// The skill at a thought. kRunRunning while it goes there, settles, hides, peeks; kRunDone when it leaves for a
// reason the mind should fight on from (time up, the opponent near or gone, vaulted over); kRunFailed when it could not
// take cover (no way, no pose, flanked).
ArchRun HardTick(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle,
                 uint32_t facts, unsigned long now, unsigned long until, unsigned long wait) {
    ArchState& ar = member.ar;
    Kit& kit = member.tk;
    StyleState& st = member.st;
    if (ar.hcStage == kHcNone) return kRunFailed;
    if (!targetHandle) {
        HardEnd(thread, member, handle, kHcLost, now);
        return kRunDone;
    }
    ar.hcTarget = targetHandle;
    const float d = BetweenFlat(here, there);
    const int step = StepOf(member);
    switch (ar.hcStage) {
        case kHcGo:
            // (Its way's link left out (PadLinkStalled): the place is looked for again, on the ways still open.)
            if (st.linkShutAt && st.linkShutAt >= ar.hcStageAt) {
                HardSay(member, ++g.ar.hcStalls, "does not reach its cover: its way's link is left out, %.1f m short", BetweenFlat(here, ar.hcSpot));
                HardEnd(thread, member, handle, kHcStalled, now);
                return kRunFailed;
            }
            if (!st.arrivedAt) {
                // (Near enough and held up, or out of time: the wall is looked at from where it stands. h005: 21 of 67
                // ways to cover ran out of time, stalled a few metres short; the pad strafed the body instead.)
                const float left = BetweenFlat(here, ar.hcSpot);
                const bool held = st.stillSince != 0 || now < st.forcedUntil;  // (still, or the pad strafes it for that)
                if (left > kHcNearEnough || (now < until && !held)) {
                    if (now < until) return kRunRunning;
                    HardSay(member, ++g.ar.hcStalls, "does not reach its cover: %.1f m short, its way's point %d of %d", left, st.pathNext, st.pathCount);
                    HardEnd(thread, member, handle, kHcStalled, now);
                    return kRunFailed;
                }
            }
            if (!HardSnap(thread, member, handle, here, there, target, now)) {
                HardEnd(thread, member, handle, kHcNoPose, now);
                return kRunFailed;
            }
            return kRunRunning;
        case kHcSettle:
        case kHcHide: {
            if (ar.hcStage == kHcSettle) {
                if (kit.coverPose) {
                    ar.hcStage = kHcHide, ar.hcStageAt = now ? now : 1;
                    if (!ar.hcSince) {
                        ar.hcSince = now ? now : 1;
                        ar.hcPeekAt = now + 600 + Dice(700);
                        ++g.ar.hcPoses;
                        StyleReload(thread, member, handle, now);
                    }
                } else if (now - ar.hcStageAt >= kHcSettleMostMs) {
                        HardEnd(thread, member, handle, kHcNoPose, now);
                    return kRunFailed;
                } else {
                    PadStand(st, true, 600, now, "settles into its cover");
                }
            }
            CoverHold(thread, member, handle, target, targetHandle, here, now);
            // Flanked: its opponent sees its crouched body where it hides (the nav data's sight from their place).
            const int point = member.lastClear && NavReady() ? NavPointAt(here, 1.5f) : -1;
            const bool seen = member.lastClear && (point < 0 || NavSeenFrom(point, there, true));
            if (seen && !kit.blindUntil) {
                if (!ar.hcSeenSince) ar.hcSeenSince = now ? now : 1;
            } else {
                ar.hcSeenSince = 0;
            }
            if (ar.hcSeenSince && now - ar.hcSeenSince >= kHcSeenMostMs) {
                HardEnd(thread, member, handle, kHcSeen, now);
                return kRunFailed;
            }
            if (d < kHcLeaveNear) {
                HardEnd(thread, member, handle, kHcNear, now);
                return kRunDone;
            }
            const bool lost = !member.lastClear && member.lastClearAt && now - member.lastClearAt >= kHcLostMs && !Knows(member, target, now);
            if (lost) {
                HardEnd(thread, member, handle, kHcLost, now);
                return kRunDone;
            }
            if (ar.hcStage != kHcHide || kit.blindUntil) return kRunRunning;
            // Over the top: the opponent hurt or reloading, itself well, behind low cover.
            const bool low = ar.hcPose == kCoverLowLeft || ar.hcPose == kCoverLowRight;
            if (low && (facts & kAfWell) && step >= 2 && d <= 22.0f) {
                const bool opening = (member.targetHealth > 0 && member.targetHealth * 10 < kFullHealth * 4) || Call(thread, kHcIsPedReloading, targetHandle).Bool();
                if (opening && HardVault(thread, member, handle, here, there, now)) return kRunDone;
            }
            if (now - ar.hcSince >= wait) {
                HardEnd(thread, member, handle, kHcDone, now);
                return kRunDone;
            }
            if (now < ar.hcPeekAt || now < member.mi.reloadUntil) return kRunRunning;
            if (!member.lastClear && !Knows(member, target, now)) return kRunRunning;
            HardPeek(thread, member, handle, here, there, now);
            return kRunRunning;
        }
        case kHcPeek: {
            const bool hurt = (facts & kAfHitNew) && (facts & kAfHurt);
            const bool corner = ar.hcPose == kCoverHighLeft || ar.hcPose == kCoverHighRight;
            if (corner && !st.arrivedAt && now - ar.hcStageAt < 800) return kRunRunning;  // (stepping out)
            if (corner && st.arrivedAt) PadStand(st, false, 600, now, "fires from the corner");
            else if (!corner) PadStand(st, false, 600, now, "fires over its cover");
            if (now - ar.hcStageAt < kHcPeekMs[step] && !hurt) return kRunRunning;
            if (corner) {
                PadPlace(st, ar.hcSpot, "back into its corner");
                ar.hcStage = kHcBack, ar.hcStageAt = now ? now : 1;
                return kRunRunning;
            }
            HardPose(thread, member, handle, now);
            return kRunRunning;
        }
        case kHcBack:
            if (!st.arrivedAt && now - ar.hcStageAt < 1200) return kRunRunning;
            HardPose(thread, member, handle, now);
            return kRunRunning;
        default:
            return kRunFailed;
    }
}

void HardSummary() {
    const ArchMatch& m = g.ar;
    if (!m.hcSought && !m.padVaults) return;
    char left[256];
    size_t used = 0;
    left[0] = 0;
    for (int i = 0; i < kHcWhys; ++i) {
        if (m.hcLeft[i] && used < sizeof left) used += (size_t)snprintf(left + used, sizeof left - used, "%s%s %d", used ? ", " : "", kHcWhyNames[i], m.hcLeft[i]);
    }
    Log("hard: summary: cover sought %d (none found %d), places reached %d (steps up to the wall %d), poses taken %d (no wall %d, dead wall %d, no clips %d), "
        "%.1f s in cover in all, %d peek(s) to fire, %d vault(s) over cover, %d vault(s) on the pad's ways, %d other skill(s) held off; left: %s",
        m.hcSought, m.hcNone, m.hcArrived, m.hcSteps, m.hcPoses, m.hcNoWall, m.hcDead, m.hcNoClips, (float)m.hcInMs / 1000.0f, m.hcPeeks, m.hcVaults, m.padVaults, m.hcKept,
        used ? left : "none");
}
