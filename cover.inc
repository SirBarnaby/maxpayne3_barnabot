// Max Payne 3 KEX, squad.cpp: cover the players' way (included after mind.inc; Hides in squad.cpp calls in here).
//
// The game's own cover task puts no bot body into cover on a multiplayer map: the story's gunmen take cover at cover
// points the story levels name ("GenCover", "..._Corner2") through TASK_COMBAT_SNAP_TO_COVER and
// TASK_COMBAT_MOVE_TO_COVER, and the multiplayer levels carry none (no paths.rpf; lab r340: 46 bots sent, 0 in cover).
// A player's body in cover plays the multiplayer cover clips (pc/anim/clip.rpf, MPED_DFLT_COVER for a pistol or a small
// gun, MPED_RIFLE_COVER for a long gun), so a hiding bot plays the same ones itself:
//   - the place its hiding found (GoesToHide) is looked at once it gets there, still standing: when the opponent would
//     see its head over the cover it is low cover (a crouch behind it), else high cover (a lean at a corner); the edge
//     is on the side the opponent can see past (`CoverArrive`);
//   - ducked, it turns to the opponent with the game's aim, and once it faces them it settles into the pose, the clip
//     looped (`CoverHold`); the owner, 2026-12-05: "They seem to be "behind" cover, but dont have cover animations?";
//   - from the pose, now and then, it fires blind over the top or round the corner: the players' blindfire clip, and
//     the plugin's bullets (mind.inc RunBullet, through GunShot's rule) from over the cover, far wider than aimed ones,
//     at the opponent it cannot see. The corridor holders (brain.inc CoverLover) do it most. The owner: "didnt see any
//     blindfire, at all";
//   - when it leaves, the pose is let go (`CoverLeave`).
// Lab words: nocoverclip (no poses: the old crouch), noblindfire, blindalways, coverlog, coverdrill (pictures of each clip
// on the first bot, with the human's view in front of it).

enum CoverPose { kCoverNone, kCoverLowLeft, kCoverLowRight, kCoverHighLeft, kCoverHighRight, kCoverPoses };
// The clips' names after "mped_<gun>_cvr_": the pose held, and the blindfire from it, the settled ("setl") clip looped
// (the right lean's come at 45 degrees, the left one's at 60: the sets the game ships). Seen in the lab's pictures
// (coverdrill, r354 and r356): the hide clips crouch the body behind low cover or stand it at a corner; the settled
// blindfire keeps it down behind low cover and turns it out round a corner, gun first; the "po_start" clips stand the
// body up whatever it was doing, so they are not used.
const char* const kCoverHide[kCoverPoses] = {"", "edge_left_low_hide", "edge_right_low_hide", "lean_left_hi_hide", "lean_right_hi_hide"};
const char* const kCoverBlind[kCoverPoses] = {"", "edgebfire_left_low_po_setl_45", "edgebfire_right_low_po_setl_45", "leanbfire_left_hi_po_setl_60",
                                              "leanbfire_right_hi_po_setl_45"};
const char* const kCoverPoseText[kCoverPoses] = {"", "low cover, edge on its left", "low cover, edge on its right", "a corner on its left", "a corner on its right"};
const float kCoverHeadUp = 0.55f;    // a standing head over the body's place (damage.inc: the head bone)
const float kCoverLowSideUp = 0.15f; // ... a crouching one's chest, for the sides of low cover
const float kCoverEdge = 0.75f;      // the sides looked at this far to the left and right
const float kBlindUpLow = 0.75f;     // a blindfire shot over low cover leaves from this high over the body's place
const float kBlindWithin = 35.0f;    // blindfire only at an opponent this near
const unsigned long kBlindOutMs = 350, kBlindMsLeast = 900, kBlindMsMost = 2200, kBlindEveryMs = 3500;
const int kBlindPct[] = {10, 25, 40, 50, 60, 65};  // in a hundred per look, by skill; a corridor holder kBlindHolderPct
// The first look from a new hiding place always fires blind when it can (the owner saw none in a match, 2026-12-06);
// the pose is held at least kCoverLeastMs, healed or not, and kCoverAfterBlindMs past a blindfire (CoverKeeps).
const unsigned long kCoverLeastMs = 3500, kCoverAfterBlindMs = 1200, kBlindFirstMs = 500;
static_assert(sizeof kBlindPct / sizeof kBlindPct[0] == kSkillCount, "blindfire chance per skill");
const int kBlindHolderPct = 80;
const int kCoverLogged = 4;

bool CoverClipsFor(const Member& member, AnimDict* dict, const char** gun) {
    const bool sidearm = Sidearm(member);
    *dict = sidearm ? kAnimDefaultCover : kAnimRifleCover;
    *gun = sidearm ? "dflt" : "rifle";
    return g.tk.animReady[*dict] && !member.special && !LabOption("nocoverclip");
}

bool CoverClip(void* thread, uint32_t handle, AnimDict dict, const char* gun, const char* what, ClipWay way) {
    char clip[72];
    snprintf(clip, sizeof clip, "mped_%s_cvr_%s", gun, what);
    return PlayDiveClip(thread, handle, dict, clip, way);
}

float CoverGunUp(const Member& member) {
    return member.tk.coverPose == kCoverLowLeft || member.tk.coverPose == kCoverLowRight ? kBlindUpLow : 0.0f;
}

// At its hiding place, still standing: which pose the place calls for.
void CoverArrive(void* thread, Member& member, uint32_t targetHandle, const Spot& here) {
    Kit& kit = member.tk;
    kit.coverWanted = kit.coverPose = kCoverNone;
    kit.blindUntil = kit.coverSince = kit.blindEndedAt = 0;
    kit.blindYet = false;
    AnimDict dict;
    const char* gun;
    if (!targetHandle || !CoverClipsFor(member, &dict, &gun)) return;
    const Spot there = Where(thread, targetHandle);
    const float heading = HeadingTo(here, there);
    const bool low = Call(thread, kHasPedClearLosToSphere, targetHandle, here.x, here.y, here.z + kCoverHeadUp, 0.25f).Bool();
    Spot left{0.0f, 0.0f, here.z + (low ? kCoverLowSideUp : kCoverHeadUp)}, right = left;
    LookPoint(heading + 90.0f, here.x, here.y, &left.x, &left.y, kCoverEdge);
    LookPoint(heading - 90.0f, here.x, here.y, &right.x, &right.y, kCoverEdge);
    const bool leftOpen = Call(thread, kHasPedClearLosToSphere, targetHandle, left.x, left.y, left.z, 0.25f).Bool();
    const bool rightOpen = Call(thread, kHasPedClearLosToSphere, targetHandle, right.x, right.y, right.z, 0.25f).Bool();
    const bool onLeft = leftOpen != rightOpen ? leftOpen : Dice(2) == 0;
    kit.coverWanted = low ? (onLeft ? kCoverLowLeft : kCoverLowRight) : (onLeft ? kCoverHighLeft : kCoverHighRight);
}

// Leaving its hiding place: the pose is let go (the game finishes the clip's step; the next order takes over).
void CoverLeave(void* thread, Member& member, uint32_t handle) {
    Kit& kit = member.tk;
    const bool on = kit.coverPose != kCoverNone;
    kit.coverWanted = kit.coverPose = kCoverNone;
    kit.blindUntil = kit.coverSince = 0;
    if (on) Call(thread, kClearPedTasks, handle);
}

// Whether the bot stays in its pose although healed: for kCoverLeastMs after it settled, while it fires blind, and a
// moment after.
bool CoverKeeps(const Member& member, unsigned long now) {
    const Kit& kit = member.tk;
    if (!kit.coverPose) return false;
    return now - kit.coverSince < kCoverLeastMs || kit.blindUntil || (kit.blindEndedAt && now - kit.blindEndedAt < kCoverAfterBlindMs);
}

// Ducked in its hiding place (Hides): settles into the pose once it faces the opponent, and fires blind from it now
// and then. True while it does something here.
bool CoverHold(void* thread, Member& member, uint32_t handle, uint32_t target, uint32_t targetHandle, const Spot& here, unsigned long now) {
    Kit& kit = member.tk;
    AnimDict dict;
    const char* gun;
    if (!kit.coverWanted || !CoverClipsFor(member, &dict, &gun)) return false;
    KitMatch& tk = g.tk;
    const bool log = LabOption("coverlog");
    if (!kit.coverPose) {
        if (now - member.duckedAt < kDuckTakesMs) return false;
        // (The aim task given as it ducked turns it to them at the game's pace: never a heading set outright.)
        int notFacing = 0;
        if (!FacesFor(thread, handle, here, Where(thread, targetHandle), notFacing)) {
            ++tk.coverTurns;
            return false;
        }
        if (!CoverClip(thread, handle, dict, gun, kCoverHide[kit.coverWanted], ClipWay::Loop)) {
            ++tk.coverClipFailed;
            kit.coverWanted = kCoverNone;
            return false;
        }
        if (kit.coverWanted >= kCoverHighLeft) Call(thread, kSetPedDucking, handle, 0);  // (a corner's lean is a standing pose)
        kit.coverPose = kit.coverWanted;
        kit.coverSince = now;
        kit.blindNotBefore = now + kBlindFirstMs + Dice(700);
        LabShowcase(member, kShowCover, now);
        const int taken = ++tk.coverPoses[kit.coverPose - 1];
        if (log || taken + tk.coverPoses[(kit.coverPose + 1) % 4] <= kCoverLogged) {
            Log("squad: %s takes cover the players' way: %s (%s clips)", member.name, kCoverPoseText[kit.coverPose], gun);
        }
        return true;
    }
    if (kit.blindUntil) {
        if (now >= kit.blindUntil) {
            kit.blindUntil = 0;
            kit.blindEndedAt = now;
            CoverClip(thread, handle, dict, gun, kCoverHide[kit.coverPose], ClipWay::Loop);
            kit.blindNotBefore = now + kBlindEveryMs + Dice(kBlindEveryMs);
            return true;
        }
        if (now >= kit.blindShotAt) {
            unsigned long retryMs = kGunNotOnMs;
            if (RunBullet(thread, member, handle, targetHandle, now, &retryMs)) {
                ++tk.blindShots;
                kit.blindShotAt = now + DiveShotEvery(member);
            } else {
                kit.blindShotAt = now + retryMs;
            }
        }
        member.thinkAt = std::min(kit.blindShotAt, kit.blindUntil);
        return true;
    }
    // Blind only at the opponent it hides from, who does not see it, from not too near and not too far.
    if (now < kit.blindNotBefore || target != member.hideTarget || member.lastClear || member.lastDistance < kHideBreak ||
        member.lastDistance > kBlindWithin || LabOption("noblindfire")) {
        return true;
    }
    kit.blindNotBefore = now + kBlindEveryMs;
    const bool holder = CoverLover(member);
    if (kit.blindYet && Dice(100) >= (uint32_t)(holder ? kBlindHolderPct : kBlindPct[StepOf(member)]) && !LabOption("blindalways")) return true;
    if (!CoverClip(thread, handle, dict, gun, kCoverBlind[kit.coverPose], ClipWay::Loop)) return true;
    const unsigned long burst = std::min(kBlindMsMost, std::max(kBlindMsLeast, member.skill->burstMs));
    kit.blindShotAt = now + kBlindOutMs;
    kit.blindUntil = kit.blindShotAt + burst;
    member.hideUntil = std::max(member.hideUntil, kit.blindUntil + 600);
    member.thinkAt = kit.blindShotAt;
    const int fires = ++tk.blindfires;
    kit.blindYet = true;
    LabShowcase(member, kShowBlind, now);
    if (holder) ++tk.blindByHolders;
    if (log || fires <= kCoverLogged) {
        Log("squad: %s fires blind from %s at the player in slot %u, %.0f m off (%lu ms)%s", member.name, kCoverPoseText[kit.coverPose], (unsigned)target,
            member.lastDistance, burst, holder ? " (a corridor holder)" : "");
    }
    return true;
}

// Lab word coverdrill (lab games only): the first fighting bot stands where it is and plays each cover, vault and climb
// clip in turn, with the human's fighter put in front of it looking at it (Watch), and two pictures of each
// (MP3Kex.shot: coverNN_a, coverNN_b). The pictures show which way a pose faces and whether the clip plays at all.
struct DrillClip {
    AnimDict dict;
    const char* clip;
    ClipWay way;
    bool duck;  // the body told to duck first (as in low cover)
};
const DrillClip kCoverDrill[] = {
    {kAnimDefaultCover, "mped_dflt_cvr_edge_left_low_hide", ClipWay::Loop, true},
    {kAnimDefaultCover, "mped_dflt_cvr_edgebfire_left_low_po_start_45", ClipWay::Hold, true},
    {kAnimDefaultCover, "mped_dflt_cvr_edgebfire_left_low_po_setl_45", ClipWay::Loop, true},
    {kAnimDefaultCover, "mped_dflt_cvr_edgebfire_left_low_po_setl_45", ClipWay::Loop, false},
    {kAnimDefaultCover, "mped_dflt_cvr_edgepeek_left_low_po_start", ClipWay::Hold, true},
    {kAnimDefaultCover, "mped_dflt_cvr_lean_left_hi_hide", ClipWay::Loop, false},
    {kAnimDefaultCover, "mped_dflt_cvr_leanbfire_left_hi_po_setl_60", ClipWay::Loop, false},
    {kAnimDefaultCover, "mped_dflt_cvr_left_low_idle_holsters", ClipWay::Loop, true},
    {kAnimDefaultCore, "mped_dflt_vault_thin_medhigh_aimfwd", ClipWay::Once, false},
    {kAnimPistolCore, "mped_pstl_climb_low_75cm_l_start_fwd", ClipWay::Once, false},
};
const int kCoverDrillCount = (int)(sizeof kCoverDrill / sizeof kCoverDrill[0]);
const unsigned long kDrillFirstMs = 20000, kDrillClipMs = 4000, kDrillShotAMs = 1100, kDrillShotBMs = 2500;
void Watch(void* thread, uint32_t player, uint32_t watch);
void CoverDrillTick(void* thread, uint32_t player, unsigned long now) {
    KitMatch& tk = g.tk;
    if (!LabOption("coverdrill") || !LabGame() || !player || tk.coverDrill > kCoverDrillCount) return;
    Member* bot = nullptr;
    for (int i = 0; i < g.count && !bot; ++i) {
        if (g.members[i].step == Step::Fighting && now - g.members[i].bodySince >= kDrillFirstMs && g.members[i].bodySince) bot = &g.members[i];
    }
    if (!bot) return;
    const uint32_t handle = BridgeSlotHandle(bot->slot);
    if (!handle || !Living(thread, handle)) return;
    bot->holdUntil = now + 600;  // (it stands for the pictures)
    Watch(thread, player, kWatchFace + bot->slot);
    const unsigned long in = tk.coverDrillAt ? now - tk.coverDrillAt : kDrillClipMs;
    const int shown = tk.coverDrill - 1;
    char name[24];
    int& shotsTaken = tk.coverDrillShots;  // (which pictures of the clip shown are taken: bit 1 a, bit 2 b)
    if (shown >= 0 && in >= kDrillShotAMs && !(shotsTaken & 1)) {
        snprintf(name, sizeof name, "cover%02d_a", shown);
        LabShot(name);
        shotsTaken |= 1;
    } else if (shown >= 0 && in >= kDrillShotBMs && !(shotsTaken & 2)) {
        snprintf(name, sizeof name, "cover%02d_b", shown);
        LabShot(name);
        shotsTaken |= 2;
    }
    if (in < kDrillClipMs) return;
    if (tk.coverDrill == kCoverDrillCount) {
        ++tk.coverDrill;
        Log("squad: coverdrill: done (%d clips shown on %s)", kCoverDrillCount, bot->name);
        Call(thread, kClearPedTasks, handle);
        return;
    }
    const DrillClip& next = kCoverDrill[tk.coverDrill];
    Call(thread, kClearPedTasksImmediately, handle);
    Call(thread, kSetPedDucking, handle, next.duck ? 1 : 0);
    const bool played = g.tk.animReady[next.dict] && PlayDiveClip(thread, handle, next.dict, next.clip, next.way);
    Log("squad: coverdrill %d: %s%s on %s: %s", tk.coverDrill, next.clip, next.duck ? " (ducked)" : "", bot->name, played ? "playing" : g.tk.animReady[next.dict] ? "refused" : "dictionary not loaded");
    ++tk.coverDrill;
    tk.coverDrillAt = now;
    shotsTaken = 0;
}

// Lab word showcase (lab games only): pictures of the first kShowMost cover poses, blindfire bursts, vaults and
// climbs of each match as they happen in the fight. The human's fighter is kept behind the bot and to its right,
// looking the way the bot looks, for kShowMs (the camera then shows the bot from behind), and three pictures are taken
// (MP3Kex.shot: sc_<kind>NN_a, _b, _c). One at a time.
const char* const kShowName[kShowKinds] = {"cover", "blind", "vault", "climb"};
const int kShowMost = 4;
const unsigned long kShowMs = 1500, kShowShotMs[3] = {150, 600, 1200};
struct Showcase {
    uint32_t slot = kSlots;
    ShowWhat what = kShowCover;
    unsigned long since = 0;
    int shots = 0;
    int shown[kShowKinds] = {};
} g_show;
void LabShowcase(const Member& member, ShowWhat what, unsigned long now) {
    if (!LabOption("showcase") || !LabGame() || g_show.slot != kSlots || g_show.shown[what] >= kShowMost || !g.player) return;
    g_show.slot = member.slot, g_show.what = what, g_show.since = now ? now : 1, g_show.shots = 0;
    Log("squad: showcase: %s%02d of %s", kShowName[what], g_show.shown[what], member.name);
}
void ShowcaseTick(void* thread, uint32_t player, unsigned long now) {
    if (g_show.slot == kSlots) return;
    const uint32_t bot = BridgeSlotHandle(g_show.slot);
    if (!player || !bot || !Living(thread, bot) || !Living(thread, player) || now - g_show.since >= kShowMs) {
        ++g_show.shown[g_show.what];
        g_show.slot = kSlots;
        return;
    }
    const CommandResult spot = Call(thread, kGetOffsetFromPed, bot, 1.1f, -2.6f, 0.4f);
    Call(thread, kSetPedCoordsNoOffset, player, spot.Float(0), spot.Float(1), spot.Float(2));
    Call(thread, kSetPedHeading, player, Call(thread, kGetPedHeading, bot).Float());
    Call(thread, kSetGameplayCamRelativeHeading, 0.0f, 1.0f, 0);
    Call(thread, kSetGameplayCamRelativePitch, -8.0f, 1.0f, 0);
    if (g_show.shots < 3 && now - g_show.since >= kShowShotMs[g_show.shots]) {
        char name[24];
        snprintf(name, sizeof name, "sc_%s%02d_%c", kShowName[g_show.what], g_show.shown[g_show.what], 'a' + g_show.shots);
        LabShot(name);
        ++g_show.shots;
    }
}

// The match's summary: the corridor holders, the poses taken, blindfire, climbs with the players' clip.
void CoverSummary() {
    const KitMatch& tk = g.tk;
    char holders[160] = "none";
    size_t used = 0;
    for (int i = 0; i < g.count; ++i) {
        if (CorridorHolder(g.members[i]) && used < sizeof holders) used += (size_t)snprintf(holders + used, sizeof holders - used, "%s%s", used ? ", " : "", g.members[i].name);
    }
    Log("squad: cover in that match: corridor holders %s; poses taken %d (low left %d, low right %d, corner left %d, corner right %d; %d look(s) waited for the "
        "body to turn, %d clip(s) refused); %d blindfire burst(s) (%d by corridor holders), %d blind bullet(s); %d climb(s) onto ledges with the players' clip",
        holders, tk.coverPoses[0] + tk.coverPoses[1] + tk.coverPoses[2] + tk.coverPoses[3], tk.coverPoses[0], tk.coverPoses[1], tk.coverPoses[2], tk.coverPoses[3],
        tk.coverTurns, tk.coverClipFailed, tk.blindfires, tk.blindByHolders, tk.blindShots, tk.climbClips);
}
