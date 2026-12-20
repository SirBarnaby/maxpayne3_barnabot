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
// Lab words: nocoverclip (no poses: the old crouch), noblindfire, blindalways, coverlog.

enum CoverPose { kCoverNone, kCoverLowLeft, kCoverLowRight, kCoverHighLeft, kCoverHighRight, kCoverPoses };
// The clips' names after "mped_<gun>_cvr_": the pose held, and the blindfire from it, the settled ("setl") clip looped
// (the right lean's come at 45 degrees, the left one's at 60: the sets the game ships). Seen in the lab's pictures
// (r354 and r356): the hide clips crouch the body behind low cover or stand it at a corner; the settled
// blindfire keeps it down behind low cover and turns it out round a corner, gun first; the "po_start" clips stand the
// body up whatever it was doing, so they are not used.
const char* const kCoverHide[kCoverPoses] = {"", "edge_left_low_hide", "edge_right_low_hide", "lean_left_hi_hide", "lean_right_hi_hide"};
const char* const kCoverBlind[kCoverPoses] = {"", "edgebfire_left_low_po_setl_45", "edgebfire_right_low_po_setl_45", "leanbfire_left_hi_po_setl_60",
                                              "leanbfire_right_hi_po_setl_45"};
const char* const kCoverPoseText[kCoverPoses] = {"", "low cover, edge on its left", "low cover, edge on its right", "a corner on its left", "a corner on its right"};
const float kBlindUpLow = 0.75f;     // a blindfire shot over low cover leaves from this high over the body's place
const float kBlindWithin = 35.0f;    // blindfire only at an opponent this near (lab word oldambush; else kBlindNear)
// Blindfire at nothing (review 21, r515c: Rook fired blind at a player 32 m off whom it had not seen, Vega at 24 m): a
// player fires blind at one who is near and whom they know is there: seen, or hit by them, within kBlindKnownMs.
const float kBlindNear = 20.0f;
const unsigned long kBlindKnownMs = 4000;
const int kBlindLogged = 20;
const unsigned long kBlindOutMs = 350, kBlindMsLeast = 900, kBlindMsMost = 2200, kBlindEveryMs = 3500;
const int kBlindPct[] = {10, 25, 40, 50, 60, 65};  // in a hundred per look, by skill; a corridor holder kBlindHolderPct
// The first look from a new hiding place always fires blind when it can (the owner saw none in a match, 2026-12-06);
// the pose is held at least kCoverLeastMs, healed or not, and kCoverAfterBlindMs past a blindfire (CoverKeeps).
const unsigned long kCoverLeastMs = 3500, kCoverAfterBlindMs = 1200, kBlindFirstMs = 500;
const unsigned long kCoverTurnHelpMs = 600;  // the aim task alone turns the body this long before the fast turn helps (CoverHold)
static_assert(sizeof kBlindPct / sizeof kBlindPct[0] == kSkillCount, "blindfire chance per skill");
const int kBlindHolderPct = 80;
const int kCoverLogged = 4;

bool CoverClipsFor(const Member& member, AnimDict* dict, const char** gun) {
    const bool sidearm = Sidearm(member);
    *dict = sidearm ? kAnimDefaultCover : kAnimRifleCover;
    *gun = sidearm ? "dflt" : "rifle";
    return g.tk.animReady[*dict] && CoverClipsWanted(member);
}

bool CoverClip(void* thread, uint32_t handle, AnimDict dict, const char* gun, const char* what, ClipWay way) {
    char clip[72];
    snprintf(clip, sizeof clip, "mped_%s_cvr_%s", gun, what);
    return PlayDiveClip(thread, handle, dict, clip, way);
}

float CoverGunUp(const Member& member) {
    return member.tk.coverPose == kCoverLowLeft || member.tk.coverPose == kCoverLowRight ? kBlindUpLow : 0.0f;
}

// How far the cover's wall is in front of a place, toward the opponent: a level line of the game's own probe
// (worldprobe) at low cover's height over the ground, out to kWallLook. *hidden: where the body stands right at it
// (kWallStand short of it; 0 when it is that near already). kWallNone when the line meets nothing (or the probe cannot
// run). (Before r380c the wall was judged by the opponent's sight of points past it, which a thick wall or a building
// never lets through: r379c found "no wall" 29 times, 1 pose.)
const float kWallLook = 6.0f, kWallProbeUp = 0.7f, kWallStand = 0.45f;
const int kCoverStepsMost = 2;
const float kCoverStepPace = 1.0f;             // metres a second trusted for a step up to the wall (walking, aiming)
const unsigned long kCoverStepStartMs = 1000;  // ... and the time it takes to set off
float WallAhead(const Spot& here, float heading, float* hidden) {
    *hidden = 0.0f;
    const float from[3] = {here.x, here.y, here.z - kNavBody + kWallProbeUp};
    float to[3] = {0.0f, 0.0f, from[2]};
    LookPoint(heading, from[0], from[1], &to[0], &to[1], kWallLook);
    LineHit hit;
    if (LineProbe(from, to, kProbeLevel, &hit) != 1) return kWallNone;
    const float wall = std::sqrt((hit.x - from[0]) * (hit.x - from[0]) + (hit.y - from[1]) * (hit.y - from[1]));
    *hidden = std::max(0.0f, wall - kWallStand);
    return wall;
}

// Which ends of a low wall are within reach, toward the opponent: the players' low cover clips fire blind round the
// wall's end ("edgebfire_<side>_low"), never over its top, so a pose leans out on the side where the wall ends. A side
// is open when a level line at low cover's height, from kEdgeOut to that side, passes the wall by kEdgePast. Bit 1:
// its left; bit 2: its right. (Before, the side was the dice's: the gun leaned out where the wall went on, the owner's
// "blind firing into places where they can't", 2026-12-19.)
const float kEdgeOut = 0.6f, kEdgePast = 1.0f;
int LowEdges(const Spot& here, float heading, float wall) {
    int open = 0;
    for (int i = 0; i < 2; ++i) {
        float from[3] = {0.0f, 0.0f, here.z - kNavBody + kWallProbeUp}, to[3] = {0.0f, 0.0f, from[2]};
        LookPoint(heading + (i == 0 ? 90.0f : -90.0f), here.x, here.y, &from[0], &from[1], kEdgeOut);  // (90: its left)
        LookPoint(heading, from[0], from[1], &to[0], &to[1], wall + kEdgePast);
        LineHit hit;
        if (LineProbe(from, to, kProbeLevel, &hit) == 0) open |= 1 << i;
    }
    return open;
}

// The pose for a place's cover toward a heading (the wall `wall` m off): low cover leans out where the wall ends (both
// ends or neither: the dice; with neither, BlindGetsOut keeps it from firing blind), high cover where CoverProbe found
// its edge.
int CoverPoseAt(CoverKind kind, const Spot& here, float heading, float wall) {
    if (kind != CoverKind::Low) {
        const bool onLeft = kind == CoverKind::HighLeft || (kind != CoverKind::HighRight && Dice(2) == 0);
        return onLeft ? kCoverHighLeft : kCoverHighRight;
    }
    const int open = LowEdges(here, heading, wall);
    ++(open ? g.tk.lowEdged : g.tk.lowNoEdge);
    const bool onLeft = open == 1 || (open != 2 && Dice(2) == 0);
    return onLeft ? kCoverLowLeft : kCoverLowRight;
}

// Where the clip holds the gun as it fires blind: kEdgeOut out to the pose's side (negative: its left), past the
// cover's edge; 0 while it does not fire blind from a pose (GunShot).
float CoverGunSide(const Member& member) {
    const Kit& kit = member.tk;
    if (!kit.blindUntil || !kit.coverPose) return 0.0f;
    return kit.coverPose == kCoverLowLeft || kit.coverPose == kCoverHighLeft ? -kEdgeOut : kEdgeOut;
}

// The clip's gun as it fires blind from the member's pose, for BlindGetsOut: out to the pose's side (CoverGunSide) and
// kBlindGunAhead in front of the body; for low cover at the wall's own height (the low clips fire round its end, never
// over its top), for a corner at a standing gun's.
Spot BlindGunAt(const Member& member, const Spot& here, float heading) {
    const int pose = member.tk.coverPose;
    const bool low = pose == kCoverLowLeft || pose == kCoverLowRight, left = pose == kCoverLowLeft || pose == kCoverHighLeft;
    const float a = heading * 0.01745329f, side = left ? -kEdgeOut : kEdgeOut;
    return Spot{here.x + std::cos(a) * side - std::sin(a) * kBlindGunAhead, here.y + std::sin(a) * side + std::cos(a) * kBlindGunAhead,
                low ? here.z - kNavBody + kWallProbeUp : here.z + kGunUp};
}

// How far the game's probe goes from `a` toward `b` before it meets something: the distance, or the whole way.
float LineRoom(const Spot& a, const Spot& b) {
    const float from[3] = {a.x, a.y, a.z}, to[3] = {b.x, b.y, b.z};
    LineHit hit;
    if (LineProbe(from, to, kProbeLevel, &hit) != 1) return Between(a, b);
    return Between(a, Spot{hit.x, hit.y, hit.z});
}

// Whether shots fired blind from the pose get out toward the opponent at `there`: the line from the clip's gun to its
// chest meets nothing within kBlindRoom. *room: how far it goes. (The drill's cover part, q01/q02/q025 on map 40: 8
// of 16 bursts went into the bot's own wall, at a corner's face or along a low wall with no end near; the owner,
// 2026-12-19: "blind firing into places where they can't".)
const float kBlindRoom = 2.0f;
bool BlindGetsOut(const Member& member, const Spot& here, float heading, const Spot& there, float* room) {
    const Spot gun = BlindGunAt(member, here, heading), chest{there.x, there.y, there.z + kChestUp};
    *room = LineRoom(gun, chest);
    return *room >= std::min(kBlindRoom, Between(gun, chest) - 0.5f);
}

// At its hiding place, still standing: which pose the place calls for. A player's cover pose is taken right against
// the wall: a place out of sight with its wall farther than kWallSnug is stepped up to first (once; true while it
// steps), and with no wall within kWallLooks it takes no pose (only the crouch). (r375c: the pictures showed bots in
// the pose in the open, a metre or more short of the wall that hid them.)
bool CoverArrive(void* thread, Member& member, uint32_t handle, uint32_t targetHandle, const Spot& here, unsigned long now) {
    Kit& kit = member.tk;
    kit.coverWanted = kit.coverPose = kCoverNone;
    kit.blindUntil = kit.coverSince = kit.blindEndedAt = 0;
    kit.blindYet = false;
    AnimDict dict;
    const char* gun;
    if (!targetHandle || !CoverClipsFor(member, &dict, &gun)) return false;
    const Spot there = Where(thread, targetHandle);
    const float heading = HeadingTo(here, there);
    float hidden = 0.0f;
    const float wall = WallAhead(here, heading, &hidden);
    const bool log = LabOption("coverlog");
    if (wall >= kWallNone) {
        ++g.tk.coverNoWall;
        kit.coverStepped = 0;
        if (log) Log("squad: %s takes no cover pose: no wall within %.1f m toward the player it hides from", member.name, kWallLook);
        return false;
    }
    // (Up to kCoverStepsMost steps: r383c's bots stopped short of the wall after one, 1.5 to 3 m off, as the step's time
    // ran out at a run's pace while it walked aiming.)
    if (wall > kWallSnug && kit.coverStepped < kCoverStepsMost) {  // (then hidden is at least kWallSnug - kWallStand)
        Spot to{0.0f, 0.0f, here.z};
        LookPoint(heading, here.x, here.y, &to.x, &to.y, hidden);
        ++kit.coverStepped;
        ++g.tk.coverSteps;
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, targetHandle, 2, 1, 0.3f, 0, 1, 0);
        member.moveFrom = here;
        member.moveTo = to;
        member.moveUntil = now + kCoverStepStartMs + (unsigned long)(hidden / kCoverStepPace * 1000.0f);
        member.hideUntil = std::max(member.hideUntil, member.moveUntil + 1500);
        member.hideWayLeft = hidden, member.hideWayAt = now;
        if (log) Log("squad: %s steps %.1f m up to its cover's wall (%.1f m off)", member.name, hidden, wall);
        return true;
    }
    kit.coverStepped = 0;
    // The pose from the wall itself, with the cover map's own looks (covermap.h CoverProbe): low cover, or high cover
    // with an edge to lean out of; high cover without one is a dead wall a player could not fire from: no pose. (Before
    // r383c the opponent's sight of the body's head and of points beside it chose: r382c found "a dead wall" 24 times
    // and took no pose at all in a match; the sight line is not the wall's shape.)
    const CoverKind kind = CoverProbe(here, heading);
    if (kind == CoverKind::None) {
        ++g.tk.coverNoWall;
        if (log) Log("squad: %s takes no cover pose: its wall (%.1f m off) is not low or high cover where it stands", member.name, wall);
        return false;
    }
    if (!CoverMapFiresFrom(kind)) {
        ++g.tk.coverDead;
        if (log) Log("squad: %s takes no cover pose: a dead wall (high, no edge to lean out of toward the player it hides from)", member.name);
        return false;
    }
    kit.coverWanted = CoverPoseAt(kind, here, heading, wall);
    return false;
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
        // (The aim task given as it ducked turns it to them at the game's pace: never a heading set outright. It turns
        // the body only until the arms reach: one 35 to 75 degrees off waited the drill's whole 15 s in 3 of 10 cover
        // parts, q055 on map 40, no pose. After kCoverTurnHelpMs the fast turn takes it the rest of the way.)
        int notFacing = 0;
        const Spot there = Where(thread, targetHandle);
        if (!FacesFor(thread, handle, here, there, notFacing)) {
            ++tk.coverTurns;
            if (now - member.duckedAt >= kCoverTurnHelpMs) TurnStep(thread, member, handle, here, there, now);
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
    // Blind only at the opponent it hides from, who does not see it, from not too near and not too far, and whom it
    // knows to be there.
    const bool oldWay = LabOption("oldambush");
    if (now < kit.blindNotBefore || target != member.hideTarget || member.lastClear || member.lastDistance < kHideBreak ||
        member.lastDistance > (oldWay ? kBlindWithin : kBlindNear) || LabOption("noblindfire")) {
        return true;
    }
    const bool knows = (member.mi.knownAt && now - member.mi.knownAt < kBlindKnownMs) ||
                       (member.mi.whoHit == target && member.dm.hitAt && now - member.dm.hitAt < kBlindKnownMs);
    if (!knows && !oldWay) {
        kit.blindNotBefore = now + kBlindEveryMs;
        if (++tk.blindUnknown <= kCoverLogged) {
            Log("squad: %s holds its blindfire: it has not seen the player in slot %u (%.0f m off) for %lu s", member.name, (unsigned)target,
                member.lastDistance, member.mi.knownAt ? (now - member.mi.knownAt) / 1000 : 0);
        }
        return true;
    }
    kit.blindNotBefore = now + kBlindEveryMs;
    float room = 0.0f;
    if (!BlindGetsOut(member, here, Call(thread, kGetPedHeading, handle).Float(), Where(thread, targetHandle), &room)) {
        if (++tk.blindWalled <= kCoverLogged) {
            Log("squad: %s holds its blindfire from %s: its gun would meet a wall %.1f m out", member.name, kCoverPoseText[kit.coverPose], room);
        }
        return true;
    }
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
    if (log || fires <= kBlindLogged) {
        Log("squad: %s fires blind from %s at the player in slot %u, %.0f m off (%lu ms)%s", member.name, kCoverPoseText[kit.coverPose], (unsigned)target,
            member.lastDistance, burst, holder ? " (a corridor holder)" : "");
    }
    return true;
}

// Lab word showcase (lab games only): pictures of the first kShowMost of each thing a player can do (cover poses,
// blindfire bursts, vaults, climbs, shootdodges, rolls, melee strikes, grenade throws) as bots do it in the fight.
// The human's fighter is put beside the bot, looking at it across its line of fight (the camera then shows the bot
// from the side, in front of its cover or its wall, and the human's own body off to the left of the picture), on the
// first side the bot can see (right, left, else behind it), for the kind's time, and three pictures are taken
// (MP3Kex.shot: sc_<kind>NN_a, _b, _c). The last picture of a blindfire is taken from in front, where the one it
// fires at stands (the gun over the cover). One at a time. (Before 2026-12-06 the human stood behind the bot: the owner
// could not see a vault or a blindfire in those pictures.)
const char* const kShowName[kShowKinds] = {"cover", "blind", "vault", "climb", "dodge", "roll", "melee", "grenade", "peek"};
static_assert(std::size(kShowName) == kShowKinds, "a picture name per kind");
const int kShowMost = 4;
// The pictures' times after the start, per kind: a vault, a climb, a dodge and a roll are over in about a second.
// (At least kShowShotApartMs apart: the plugin looks for a wanted picture every 300 ms, so a name written sooner
// after the last replaces it, r376c. The camera stays kShowCamHoldMs past the last name for the same reason: r376c's
// last pictures showed the human's own view.)
constexpr unsigned long kShowShotMs[kShowKinds][3] = {{400, 1000, 1600}, {450, 850, 1300}, {100, 450, 800}, {150, 500, 900},
                                                  {100, 450, 800},   {100, 450, 800},  {100, 450, 800}, {150, 500, 850}, {350, 750, 1150}};
constexpr unsigned long kShowShotApartMs = 340, kShowCamHoldMs = 800;
static_assert(kShowShotMs[2][1] - kShowShotMs[2][0] >= kShowShotApartMs && kShowShotMs[2][2] - kShowShotMs[2][1] >= kShowShotApartMs, "pictures apart");
const float kShowSide = 3.6f, kShowFront = 5.5f;
struct Showcase {
    uint32_t slot = kSlots;
    ShowWhat what = kShowCover;
    unsigned long since = 0;
    unsigned long lastShotAt = 0;  // when the last picture's name was written
    int shots = 0;
    float sideX = kShowSide, sideY = 0.0f;  // where the human stands, as an offset from the bot (chosen at the start)
    int shown[kShowKinds] = {};
} g_show;
const char* const kShowEvent[kShowKinds] = {"took cover", "blind-fired from cover", "vaulted over a wall", "climbed onto a ledge",
                                             "shootdodge", "rolled", "melee strike", "threw a grenade", "peeked out of cover to fire"};
static_assert(std::size(kShowEvent) == kShowKinds, "a film event per kind");
void LabShowcase(const Member& member, ShowWhat what, unsigned long now) {
    SpecEvent(member, kShowEvent[what]);
    if (!LabOption("showcase") || !LabGame() || g_show.slot != kSlots || g_show.shown[what] >= kShowMost || !g.player) return;
    g_show.slot = member.slot, g_show.what = what, g_show.since = now ? now : 1, g_show.shots = 0, g_show.sideX = 0.0f, g_show.sideY = 0.0f;
    Log("squad: showcase: %s%02d of %s", kShowName[what], g_show.shown[what], member.name);
}
// The human put at `x`, `y` from the bot (its right, its front), facing the bot.
void ShowFrom(void* thread, uint32_t player, uint32_t bot, float x, float y) {
    const CommandResult spot = Call(thread, kGetOffsetFromPed, bot, x, y, 0.2f);
    Call(thread, kSetPedCoordsNoOffset, player, spot.Float(0), spot.Float(1), spot.Float(2));
    float heading = Call(thread, kGetPedHeading, bot).Float() + std::atan2(x, -y) * 180.0f / std::numbers::pi_v<float>;
    while (heading >= 360.0f) heading -= 360.0f;
    while (heading < 0.0f) heading += 360.0f;
    Call(thread, kSetPedHeading, player, heading);
    Call(thread, kSetGameplayCamRelativeHeading, 0.0f, 1.0f, 0);
    Call(thread, kSetGameplayCamRelativePitch, -6.0f, 1.0f, 0);
}
// The game's own pause menu can be open over the match in a lab game (r373c: every picture showed it, no key of the
// lab had opened it): Esc closes it, and no picture is taken while it is up.
const uint32_t kIsPauseMenuActive = 0xD3600591;
const unsigned long kShowMenuEscEveryMs = 2000;
bool ShowcaseMenuUp(void* thread, unsigned long now) {
    static unsigned long escAt = 0;
    static int seen = 0;
    if (!Call(thread, kIsPauseMenuActive).Bool()) return false;
    if (now - escAt >= kShowMenuEscEveryMs && LogicLabKey(1, 120)) {
        escAt = now;
        if (++seen <= 10) Log("squad: showcase: the pause menu is open over the match; Esc closes it (%d)", seen);
    }
    return true;
}
// The pictures' own camera (a script camera of the game's, kept for the match): beside the bot at the human's
// would-be place, a little over head height, pointed at the bot's chest, so the human's body is out of the picture
// (r375c: it stood in front of the bot in most of them). 0 when the game gave none: the human is put there instead.
const uint32_t kCreateCam = 0xE9BF2A7D, kSetCamCoord = 0x7A8053AF, kPointCamAtPed = 0x81BC4966, kSetCamActive = 0x064659C2,
               kRenderScriptCams = 0x74337969, kSetCamFov = 0xD3D5D74F;
const float kShowCamUp = 0.5f, kShowCamFov = 50.0f;
// The lab's one script camera (kept for the match), shared by showcase and spectate (spectate.inc): made at its first
// use, 0 when the game gives none.
struct LabCamera {
    uint32_t cam = 0;
    bool tried = false, on = false;
} g_labCam;
uint32_t LabCam(void* thread, const char* who) {
    if (!g_labCam.tried) {
        g_labCam.tried = true;
        const uint32_t name = ScriptText("DEFAULT_SCRIPTED_CAMERA");
        g_labCam.cam = name ? Call(thread, kCreateCam, name, 0).Int() : 0;
        Log("squad: %s: the lab's camera %s (%u)", who, g_labCam.cam ? "made" : "not given", g_labCam.cam);
    }
    return g_labCam.cam;
}
// The camera shows the game (true) or the game's own camera is back (false).
void LabCamShow(void* thread, bool show, float fov) {
    if (!g_labCam.cam || show == g_labCam.on) return;
    g_labCam.on = show;
    if (show) Call(thread, kSetCamFov, g_labCam.cam, fov);
    Call(thread, kSetCamActive, g_labCam.cam, show ? 1 : 0);
    Call(thread, kRenderScriptCams, show ? 1 : 0, 0, 0, 0);
}
void ShowCamOff(void* thread) { LabCamShow(thread, false, kShowCamFov); }
// The camera at `x`, `y` from the bot (its right, its front), looking at it. False when there is none (the human is
// put there instead).
bool ShowCam(void* thread, uint32_t bot, float x, float y) {
    const uint32_t cam = LabCam(thread, "showcase");
    if (!cam) return false;
    const CommandResult spot = Call(thread, kGetOffsetFromPed, bot, x, y, kShowCamUp);
    Call(thread, kSetCamCoord, cam, spot.Float(0), spot.Float(1), spot.Float(2));
    if (!g_labCam.on) Call(thread, kPointCamAtPed, cam, bot, 0.0f, 0.0f, -0.2f, 0);  // (it keeps pointing at the bot)
    LabCamShow(thread, true, kShowCamFov);
    return true;
}
// Whether a camera at that side of the bot (its own frame, kShowCamUp over its place) sees it: the game's level probe
// from its chest to a third past the camera meets nothing.
bool ShowSideClear(void* thread, uint32_t bot, float x, float y) {
    const CommandResult body = Call(thread, kGetOffsetFromPed, bot, 0.0f, 0.0f, 0.3f);
    const CommandResult past = Call(thread, kGetOffsetFromPed, bot, 1.3f * x, 1.3f * y, kShowCamUp);
    const float from[3] = {body.Float(0), body.Float(1), body.Float(2)}, to[3] = {past.Float(0), past.Float(1), past.Float(2)};
    LineHit hit;
    return LineProbe(from, to, kProbeLevel, &hit) == 0;
}
// Whether the bot shown plays its cover clip as its picture is taken (IS_PED_PLAYING_ANIM): the log line tells a pose
// the picture does not show from one the game never played.
void ShowClipCheck(void* thread, uint32_t bot, const char* name) {
    for (int i = 0; i < g.count; ++i) {
        const Member& member = g.members[i];
        if (member.slot != g_show.slot) continue;
        AnimDict dict;
        const char* gun;
        const int pose = member.tk.coverPose;
        if (!pose || !CoverClipsFor(member, &dict, &gun)) {
            Log("squad: showcase: %s: %s holds no cover pose now", name, member.name);
            return;
        }
        char clip[72];
        snprintf(clip, sizeof clip, "mped_%s_cvr_%s", gun, member.tk.blindUntil ? kCoverBlind[pose] : kCoverHide[pose]);
        const uint32_t dictText = ScriptText(kAnimDicts[dict]), clipText = ScriptText(clip);
        const bool playing = dictText && clipText && Call(thread, kIsPedPlayingAnim, bot, dictText, clipText).Bool();
        Log("squad: showcase: %s: %s %s %s", name, member.name, playing ? "plays" : "does NOT play", clip);
        return;
    }
}
void ShowcaseTick(void* thread, uint32_t player, unsigned long now) {
    if (!LabGame() || !LabOption("showcase")) return;
    if (ShowcaseMenuUp(thread, now)) {
        g_show.slot = kSlots;  // (a move half seen does not count: the next one of its kind is shown)
        ShowCamOff(thread);
        return;
    }
    if (g_show.slot == kSlots) return;
    const uint32_t bot = BridgeSlotHandle(g_show.slot);
    const unsigned long in = now - g_show.since;
    if (g_show.shots >= 3 && now - g_show.lastShotAt < kShowCamHoldMs) return;  // (the last picture is not taken yet)
    if (!player || !bot || !Living(thread, bot) || !Living(thread, player) || g_show.shots >= 3) {
        ++g_show.shown[g_show.what];
        g_show.slot = kSlots;
        ShowCamOff(thread);
        return;
    }
    // The camera's side: the first round the bot that the game's level probe finds clear from its body (and a little
    // past), looked at again whenever the bot has moved so that a wall stands between. (r382c: vault pictures showed
    // the inside of a wall or a bed: the side was chosen once, by the bot's sight, before it went over.)
    if ((g_show.sideX == 0.0f && g_show.sideY == 0.0f) || !ShowSideClear(thread, bot, g_show.sideX, g_show.sideY)) {
        const float sides[][2] = {{kShowSide, 0.4f}, {-kShowSide, 0.4f}, {0.8f, -kShowSide}, {-0.8f, -kShowSide},
                                  {0.7f * kShowSide, 0.7f * kShowSide}, {-0.7f * kShowSide, 0.7f * kShowSide}};
        if (g_show.sideX == 0.0f && g_show.sideY == 0.0f) g_show.sideX = sides[2][0], g_show.sideY = sides[2][1];
        for (const auto& side : sides) {
            if (ShowSideClear(thread, bot, side[0], side[1])) {
                g_show.sideX = side[0], g_show.sideY = side[1];
                break;
            }
        }
    }
    const bool front = g_show.what == kShowBlind && g_show.shots == 2;
    const float x = front ? 0.6f : g_show.sideX, y = front ? kShowFront : g_show.sideY;
    if (!ShowCam(thread, bot, x, y)) ShowFrom(thread, player, bot, x, y);
    if (in >= kShowShotMs[g_show.what][g_show.shots]) {
        char name[24];
        snprintf(name, sizeof name, "sc_%s%02d_%c", kShowName[g_show.what], g_show.shown[g_show.what], 'a' + g_show.shots);
        LabShot(name);
        ++g_show.shots;
        g_show.lastShotAt = now;
        if (g_show.what == kShowCover || g_show.what == kShowBlind) ShowClipCheck(thread, bot, name);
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
        "body to turn, %d clip(s) refused; %d place(s) chosen at their wall, %d step(s) up to the wall, %d place(s) with no wall near, %d dead wall(s); low cover at its wall's end %d, along a wall that goes on %d); "
        "%d blindfire burst(s) (%d by corridor holders, %d held back as the gun would meet a wall), %d blind bullet(s); %d climb(s) onto ledges with the players' clip",
        holders, tk.coverPoses[0] + tk.coverPoses[1] + tk.coverPoses[2] + tk.coverPoses[3], tk.coverPoses[0], tk.coverPoses[1], tk.coverPoses[2], tk.coverPoses[3],
        tk.coverTurns, tk.coverClipFailed, tk.coverSnaps, tk.coverSteps, tk.coverNoWall, tk.coverDead, tk.lowEdged, tk.lowNoEdge, tk.blindfires, tk.blindByHolders,
        tk.blindWalled, tk.blindShots, tk.climbClips);
}
