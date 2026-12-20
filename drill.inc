// Max Payne 3 KEX, squad.cpp: the bots' playground (lab word drill, lab games only; included after spectate.inc).
//
// The owner, 2026-12-19: bots take bad cover, their moves look broken, they run into walls, and the film reviews catch
// none of it; "like other games ... a developer map where they can do all sorts of behaviors and get their AI right".
// Max Payne 3 has no level tools, and the faults live in the real maps' walls and edges, so the playground is a lab match
// on a real LAN map turned into a row of short drills:
//   - two bots: the subject and the mark. The mark is set down where the drill wants it and stands there, unhurt, its
//     gun quiet; the subject is set down at the drill's start and plays as it always plays (Think, the pad, the gun,
//     cover): only the situation is the drill's, never what the bot does in it;
//   - a hunt: the mark at the end of a nav route with corners and tight links, out of sight, the subject told where it is
//     (the minimap's way); the drill watches the walk until the subject has the mark in sight, is there, or runs out of
//     time; then the fight: kDrillFightMs of the subject fighting the mark where they met;
//   - every frame the game itself says what the body did (DrillFrame): metres walked, how long it pressed against a wall
//     (the game's line probe at knee and chest height the way it walks, with no step on), how long it scraped along one,
//     how long it stood still when it meant to go; the bot code's own words count for nothing;
//   - each drill ends in one line, PASS or FAIL with its numbers, and pictures from a camera over the subject's shoulder
//     (l<level>dr<NN>_a at the start, _b and _c at its worst moments, _z at the end; plugins\shots);
//   - the routes come from the level's nav data and a fixed seed: the same drills on the same level every run, so a
//     change is judged on the very same walks before and after.
// The lab's own player is out of play (HumanOutOfPlay), kept unseen over the camera so the level stays loaded there.

const unsigned long kDrillFirstMs = 8000;        // both bots in the match this long before the first drill
const unsigned long kDrillSettleMs = 1500;       // after the set-down, before the clock runs (the body lands, arms)
const unsigned long kDrillFloorMostMs = 8000;    // ... longer while the game has not loaded the floor there
const float kDrillFloorBelow = 2.0f;             // the floor under a nav point is at most this far below it
const unsigned long kDrillFightMs = 12000;      // a duel: the mark fights back in it, unhurt (cover and blindfire come of that)
const unsigned long kDrillGapMs = 1200;          // between drills (the last picture)
const unsigned long kDrillHuntExtraMs = 8000;    // a hunt may take its way at kDrillPace plus this
const float kDrillPace = 2.0f;                   // m/s
const unsigned long kDrillHuntMostMs = 35000;
const float kDrillMetWithin = 15.0f;             // the mark in the subject's line of fire this near: met
const float kDrillThereWithin = 2.5f;
const float kDrillWayLeast = 12.0f, kDrillWayMost = 40.0f, kDrillApartLeast = 10.0f, kDrillApartMost = 32.0f;
const int kDrillTries = 120;                     // routes looked at for a drill; the one with most corners and tight links taken
const float kDrillTight = 0.7f;                  // a link with less room beside it than this (NavLinkRoom) is tight
const float kDrillTurn = 40.0f;                  // degrees: a corner on the way
// The wall sensor: level lines of the game's probe from the body the way it goes (or wants to go), at knee and chest
// height over its floor; a wall nearer than kDrillTouch straight ahead (kDrillTouchSide 40 degrees off) touches it.
const float kDrillKnee = -0.55f, kDrillChest = 0.25f;  // over the body's place (its floor + kNavBody)
const float kDrillProbe = 0.8f, kDrillTouch = 0.55f, kDrillTouchSide = 0.45f;
const float kDrillPressSpeed = 0.6f;             // m/s: slower while touching is a press; faster, a scrape
const unsigned long kDrillPressCounts = 300;     // a press this long counts (and is pictured)
const float kDrillStillMoved = 0.35f;            // moved less than this in kDrillStallMs while it meant to go: a stall
const unsigned long kDrillStallMs = 1000;
// A drill passes with less than this pressing and no stall; a hunt also by having the mark in sight or being there, on
// a walk no longer than kDrillLongWay times the route.
const unsigned long kDrillPressPass = 500;
const float kDrillLongWay = 1.6f;
const float kDrillCamBack = 3.4f, kDrillCamRight = 1.1f, kDrillCamUp = 2.3f, kDrillCamFov = 60.0f;
const float kDrillHumanUp = 3.0f;               // the lab's human frozen this far over the camera
const unsigned long kDrillStallNoteMs = 5000;   // a stall this long is described once (DrillNote)
// The turn sensor: the body's heading measured over kDrillTurnWindowMs; faster than kDrillTurnFast deg/s counts as a
// fast turn (the players' clips turn the gun with the body; past this the arms are left behind: the owner, 2026-12-19,
// "when they turn really quickly, their arms get broken"). Aim twist: the body's facing this far off the way to the one
// it fights while it has them in its line of fire.
const unsigned long kDrillTurnWindowMs = 50;
const float kDrillTurnFast = 450.0f, kDrillTwist = 75.0f;
const float kDrillSpin = 900.0f;                 // deg/s: a spin, told once a part with the orders before it
// The arm sensor: the gun arm's way on the flat (the right shoulder's bone to the right hand's: GET_PED_BONE_COORDS,
// numbers found by p003's survey of the bones seen hit) against the way to the one it fights, while it has them in its
// line of fire: past kDrillArmOff the arm points elsewhere than its aim (the owner's "arms get broken" on fast turns).
const int kBoneRightShoulder = 43424, kBoneRightHand = 13502;
const float kDrillArmOff = 50.0f, kDrillArmPicture = 70.0f;
// The blindfire sensor: at each blindfire, the game's probe along the line its shots take (GunShot's muzzle, to the
// mark's chest), and along the line from the place the clip holds the gun (BlindGunAt: out past the cover's edge).
// Shots whose clip's gun meets a wall within kBlindRoom go into the bot's own cover: the owner, 2026-12-19, "blind
// firing into places where they can't blind fire".
// The cover part, after the fight or a hunt out of time: the subject is set down at a place the cover map says a player
// fires from (covermap.h), the mark kDrillCoverOffLeast to kDrillCoverOffMost m beyond the wall, both frozen until the
// floor is in. There the subject's own cover code takes the pose (HardSnap) and holds it, firing blind at the mark it
// knows is there (CoverHold), for kDrillCoverMs; its choice of place is left out. The wall is measured once: its top
// (level lines toward the mark at kDrillWallUps over the floor) and whether it ends kEdgeOut to either side.
const unsigned long kDrillCoverMs = 15000, kDrillCoverStepMs = 1500;
const float kDrillCoverOffLeast = 8.0f, kDrillCoverOffMost = 16.0f;
const int kDrillCoverTries = 400;
const float kDrillWallUps[] = {0.7f, 0.9f, 1.1f, 1.3f, 1.5f, 1.7f};
const float kDrillSolidUps[] = {0.25f, 0.45f, 0.65f}, kDrillSolidAsides[] = {-0.4f, -0.2f, 0.0f, 0.2f, 0.4f}, kDrillSolidPast = 0.6f;
const unsigned long kDrillShotGapMs = 400;      // pictures this far apart at least (the plugin looks every 300 ms)
const int kDrillRouteMost = 64;

enum DrillPhase : int { kDrillIdle, kDrillSettle, kDrillHunt, kDrillFight, kDrillCoverSettle, kDrillCover, kDrillJudged };
enum DrillEnd : int { kDrillLate, kDrillMet, kDrillThere, kDrillLost };
const char* const kDrillEnds[] = {"out of time", "had the mark in sight", "got there", "lost its body"};

// What the game showed of the subject in one part of a drill (the hunt or the fight).
struct DrillSense {
    float walked = 0;
    unsigned long pressMs = 0, scrapeMs = 0, stallMs = 0, pressRun = 0, ms = 0;
    int presses = 0, stalls = 0;
    unsigned long worstPress = 0;
    Spot worstAt{};
    unsigned long turnFastMs = 0, twistMs = 0;  // turning faster than kDrillTurnFast; facing past kDrillTwist off its aim
    unsigned long armOffMs = 0;                 // the gun arm past kDrillArmOff off its aim
    float armWorst = 0;
    float turnMost = 0;                        // deg/s, the fastest over a window
    int blinds = 0, blindsWalled = 0;          // blindfires; of them, ones whose shots meet a wall within kBlindRoom
};

struct Drill {
    int subject = -1, mark = -1;  // places in g.members
    int number = 0;               // drills begun
    DrillPhase phase = kDrillIdle;
    unsigned long phaseAt = 0, readyAt = 0, frameAt = 0;
    int route[kDrillRouteMost] = {};
    int routeCount = 0;
    Spot from{}, to{};
    float way = 0;
    int turns = 0, tight = 0, vaults = 0;
    DrillEnd end = kDrillLate;
    unsigned long huntMs = 0;
    float metAt = 0;
    DrillSense hunt, fight, cover;
    DrillSense* now = nullptr;    // the part being watched
    // The cover part: the place, the mark's, the cover map's word for it; the pose taken, when, the steps up to it.
    Spot coverAt{}, coverMark{};
    float coverHeading = 0;
    CoverKind coverKind = CoverKind::None;
    unsigned long posedAt = 0, stepAt = 0, blindEnded = 0;
    int coverSteps = 0;
    int heldFrom = 0, turnsFrom = 0, refusedFrom = 0;  // the match's counts as the part began (blindfire held, looks waiting for the turn, clips refused)
    bool coverLooked = false, coverSet = false;
    Spot last{}, stillFrom{};
    unsigned long stillAt = 0;
    bool stalling = false, stallNoted = false;
    float turnFrom = 0;            // the heading at turnFromAt (the turn sensor's window)
    unsigned long turnFromAt = 0;
    float turnRate = 0;            // deg/s over the last window
    unsigned long blindSeen = 0;   // the subject's blindfire last looked at (its blindUntil)
    bool markFree = false;         // the mark unfrozen for the duel
    bool spinNoted = false;        // a spin (kDrillSpin) of this part told, with the orders before it
    // Pictures: the next one wanted, when the last was asked for.
    char shotWanted[16] = "";
    unsigned long shotAt = 0;
    int shotsOfDrill = 0;
    // The camera.
    Spot camAt{};
    bool camSet = false;
    unsigned long humanAt = 0;
    // The run's tally.
    int huntsPassed = 0, huntsFailed = 0, fightsPassed = 0, fightsFailed = 0, coversPassed = 0, coversFailed = 0, coversPosed = 0;
    int ends[4] = {};
    DrillSense huntSum, fightSum, coverSum;
    float waySum = 0;
} g_drill;

bool DrillOn() { return LabGame() && LabOption("drill"); }

// The subject and the mark are the drill's: Think does not run for the mark at all, nor for the subject while it is
// set down.
bool DrillOwns(const Member& member) {
    if (!DrillOn()) return false;
    const int at = (int)(&member - g.members);
    return at == g_drill.subject || at == g_drill.mark;
}

// A small random number of its own, from the level and the drill's number: the same drills on the same level each run.
uint32_t DrillDice(uint32_t& seed, uint32_t below) {
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return below ? seed % below : 0;
}

// A route for drill `number` on this level: from a nav point to another one 10-32 m off and out of its sight (the nav
// data's sight table), 12-40 m of way, the one with the most corners, tight links and vaults of kDrillTries looked at.
// False when the level has no nav data.
bool DrillPickRoute(int number, unsigned long now) {
    Drill& d = g_drill;
    if (!NavReady() || NavPoints() < 50) return false;
    uint32_t seed = 2463534242u ^ (uint32_t)(g.level * 7919 + number * 104729);
    int best = -1, route[kDrillRouteMost];
    for (int t = 0; t < kDrillTries; ++t) {
        const int a = (int)DrillDice(seed, (uint32_t)NavPoints()), b = (int)DrillDice(seed, (uint32_t)NavPoints());
        if (!(NavFlags(a) & kNavStand) || !(NavFlags(b) & kNavStand)) continue;
        const Spot from = NavSpot(a), to = NavSpot(b);
        const float apart = BetweenFlat(from, to);
        if (apart < kDrillApartLeast || apart > kDrillApartMost || std::fabs(from.z - to.z) > 6.0f) continue;
        if (NavSeenFrom(b, from, false)) continue;  // (a hunt: the mark out of sight where the subject starts)
        NavCosts costs;
        costs.now = now;
        const int count = NavRoute(from, to, costs, route, kDrillRouteMost);
        if (count < 4 || count >= kDrillRouteMost) continue;
        float way = 0, lastHeading = 0;
        int turns = 0, tight = 0, vaults = 0;
        bool headed = false;
        for (int i = 1; i < count; ++i) {
            const Spot p = NavSpot(route[i - 1]), q = NavSpot(route[i]);
            const float step = BetweenFlat(p, q);
            way += step;
            Spot via;
            if (NavLinkKind(route[i - 1], route[i], &via) == kNavVaultLink) ++vaults;
            const float room = NavLinkRoom(route[i - 1], route[i]);
            if (room >= 0.0f && room < kDrillTight) ++tight;
            if (step < 0.5f) continue;
            const float heading = HeadingTo(p, q);
            if (headed && MindOff(heading, lastHeading) > kDrillTurn) ++turns;
            lastHeading = heading, headed = true;
        }
        if (way < kDrillWayLeast || way > kDrillWayMost || way > apart * 2.2f) continue;
        const int score = tight * 2 + turns + vaults * 2;
        if (score <= best) continue;
        best = score;
        std::copy(route, route + count, d.route);
        d.routeCount = count, d.from = from, d.to = to, d.way = way, d.turns = turns, d.tight = tight, d.vaults = vaults;
    }
    return best >= 0;
}

void DrillShot(const char* suffix) {
    Drill& d = g_drill;
    if (d.shotWanted[0] || d.shotsOfDrill >= 6) return;
    snprintf(d.shotWanted, sizeof d.shotWanted, "l%02ddr%02d_%s", g.level % 100, d.number % 100, suffix);  // (the level first: runs on other levels keep theirs)
}

// Sets a body down at `at`, its tasks cleared (it turns its own way: no heading is set outright, gun.inc); the subject
// gets a fresh life there (NewBody), the mark stands frozen.
void DrillSetDown(void* thread, Member& member, uint32_t handle, const Spot& at, bool fresh, unsigned long now) {
    Call(thread, kFreezePedPosition, handle, 0);
    ClearNow(thread, handle);
    Call(thread, kRequestCollisionAtCoord, at.x, at.y, at.z);
    SetBodyAt(thread, handle, at, (int)member.slot);
    Call(thread, kSetPedHealth, handle, 300, 0);
    Call(thread, kSetLoadCollisionForPedFlag, handle, 1);
    Call(thread, kFreezePedPosition, handle, 1);  // (the subject's is let go once its floor is in, kDrillSettle)
    if (!fresh) {
        Call(thread, kSetPedInvincible, handle, 1);
        return;
    }
    // (The subject is kept at full health, not invincible: a body that takes no orders can still be ended by the
    // bot's own code. What the last drill left is gone: who it left alone, p001.)
    Call(thread, kSetPedInvincible, handle, 0);
    NewBody(thread, member, handle, now);
    std::fill(std::begin(member.leaveAloneUntil), std::end(member.leaveAloneUntil), 0ul);
}

void DrillBegin(void* thread, unsigned long now) {
    Drill& d = g_drill;
    Member& subject = g.members[d.subject];
    Member& mark = g.members[d.mark];
    const uint32_t s = BridgeSlotHandle(subject.slot), m = BridgeSlotHandle(mark.slot);
    if (!DrillPickRoute(d.number, now)) {
        if (d.number == 0) Log("drill: no nav data on level %d: no drills", g.level);
        d.phase = kDrillJudged, d.phaseAt = now + 60000;  // (looked at again in a minute)
        return;
    }
    DrillSetDown(thread, mark, m, d.to, false, now);
    DrillSetDown(thread, subject, s, d.from, true, now);
    d.hunt = DrillSense{}, d.fight = DrillSense{}, d.now = nullptr;
    d.phase = kDrillSettle, d.phaseAt = now, d.camSet = false, d.shotsOfDrill = 0, d.end = kDrillLate, d.metAt = 0;
    Log("drill: %02d hunt on level %d: from (%.1f, %.1f, %.1f) to the mark at (%.1f, %.1f, %.1f): %.1f m of way, %d corner(s), %d tight link(s), %d vault(s)",
        d.number, g.level, d.from.x, d.from.y, d.from.z, d.to.x, d.to.y, d.to.z, d.way, d.turns, d.tight, d.vaults);
}

void DrillTellPart(const char* part, const DrillSense& sense, bool pass, const char* more) {
    const Drill& d = g_drill;
    Log("drill: %02d %s: %s: pressed against a wall %.1f s in %d time(s); scraped along one %.1f s; stood still meaning to go %.1f s in %d time(s); walked %.1f m in %.1f s%s",
        d.number, part, pass ? "PASS" : "FAIL", sense.pressMs / 1000.0f, sense.presses, sense.scrapeMs / 1000.0f, sense.stallMs / 1000.0f, sense.stalls,
        sense.walked, sense.ms / 1000.0f, more);
    Log("drill: %02d %s: turns: fastest %.0f deg/s, %.1f s faster than %.0f; facing over %.0f deg off its aim %.1f s; the gun arm over %.0f deg off its aim %.1f s "
        "(worst %.0f); %d blindfire(s), %d into a wall", d.number, part, sense.turnMost, sense.turnFastMs / 1000.0f, kDrillTurnFast, kDrillTwist, sense.twistMs / 1000.0f,
        kDrillArmOff, sense.armOffMs / 1000.0f, sense.armWorst, sense.blinds, sense.blindsWalled);
    if (sense.worstPress >= kDrillPressCounts) {
        Log("drill: %02d %s: its worst press %.1f s at (%.1f, %.1f, %.1f)", d.number, part, sense.worstPress / 1000.0f, sense.worstAt.x, sense.worstAt.y, sense.worstAt.z);
    }
}

void DrillAdd(DrillSense& sum, const DrillSense& part) {
    sum.walked += part.walked, sum.pressMs += part.pressMs, sum.scrapeMs += part.scrapeMs, sum.stallMs += part.stallMs, sum.ms += part.ms;
    sum.presses += part.presses, sum.stalls += part.stalls;
    sum.turnFastMs += part.turnFastMs, sum.twistMs += part.twistMs, sum.turnMost = std::max(sum.turnMost, part.turnMost);
    sum.armOffMs += part.armOffMs, sum.armWorst = std::max(sum.armWorst, part.armWorst);
    sum.blinds += part.blinds, sum.blindsWalled += part.blindsWalled;
}

void DrillJudgeHunt() {
    Drill& d = g_drill;
    const DrillSense& h = d.hunt;
    const bool reached = d.end == kDrillMet || d.end == kDrillThere;
    const float ratio = d.way > 0.1f ? h.walked / d.way : 0.0f;
    // (Met before the end of the route: no long way, it needed only part of it.)
    const bool longWay = d.end == kDrillThere && ratio > kDrillLongWay;
    const bool pass = reached && h.pressMs < kDrillPressPass && h.stalls == 0 && !longWay;
    char more[160];
    snprintf(more, sizeof more, "; %s after %.1f s; %.2f times the route's %.1f m", kDrillEnds[d.end], d.huntMs / 1000.0f, ratio, d.way);
    if (d.end == kDrillMet) {
        const size_t used = strlen(more);
        snprintf(more + used, sizeof more - used, " (met %.0f m off)", d.metAt);
    }
    DrillTellPart("hunt", h, pass, more);
    ++(pass ? d.huntsPassed : d.huntsFailed);
    ++d.ends[d.end];
    DrillAdd(d.huntSum, h);
    d.waySum += d.way;
}

void DrillJudgeFight() {
    Drill& d = g_drill;
    const DrillSense& f = d.fight;
    const bool pass = f.pressMs < kDrillPressPass && f.stalls == 0;
    DrillTellPart("fight", f, pass, "");
    ++(pass ? d.fightsPassed : d.fightsFailed);
    DrillAdd(d.fightSum, f);
}

void DrillSummary() {
    const Drill& d = g_drill;
    if (!d.number) return;
    const int hunts = d.huntsPassed + d.huntsFailed, fights = d.fightsPassed + d.fightsFailed;
    Log("drill: summary: %d drill(s) on level %d; hunts %d PASS, %d FAIL (%d had the mark in sight, %d got there, %d out of time, %d lost the body); "
        "fights %d PASS, %d FAIL",
        d.number, g.level, d.huntsPassed, d.huntsFailed, d.ends[kDrillMet], d.ends[kDrillThere], d.ends[kDrillLate], d.ends[kDrillLost], d.fightsPassed, d.fightsFailed);
    if (hunts) {
        Log("drill: summary: hunts: pressed %.1f s a hunt (%d presses), scraped %.1f s, stalls %.2f a hunt, %.2f m walked per m of route", d.huntSum.pressMs / 1000.0f / hunts,
            d.huntSum.presses, d.huntSum.scrapeMs / 1000.0f / hunts, (float)d.huntSum.stalls / hunts, d.waySum > 0 ? d.huntSum.walked / d.waySum : 0.0f);
    }
    if (fights) {
        Log("drill: summary: fights: pressed %.1f s a fight (%d presses), scraped %.1f s, stalls %.2f a fight, %.1f m walked a fight", d.fightSum.pressMs / 1000.0f / fights,
            d.fightSum.presses, d.fightSum.scrapeMs / 1000.0f / fights, (float)d.fightSum.stalls / fights, d.fightSum.walked / fights);
        Log("drill: summary: fights: turns faster than %.0f deg/s %.1f s a fight (fastest %.0f), facing over %.0f deg off its aim %.1f s a fight, the gun arm over "
            "%.0f deg off its aim %.1f s a fight; %d blindfire(s), %d of them into a wall within %.1f m", kDrillTurnFast, d.fightSum.turnFastMs / 1000.0f / fights,
            d.fightSum.turnMost, kDrillTwist, d.fightSum.twistMs / 1000.0f / fights, kDrillArmOff, d.fightSum.armOffMs / 1000.0f / fights, d.fightSum.blinds,
            d.fightSum.blindsWalled, kBlindRoom);
    }
    if (d.coversPassed + d.coversFailed) {
        Log("drill: summary: cover: %d PASS, %d FAIL; %d pose(s) taken; %d blindfire(s), %d of them into a wall within %.1f m; pressed %.1f s in all",
            d.coversPassed, d.coversFailed, d.coversPosed, d.coverSum.blinds, d.coverSum.blindsWalled, kBlindRoom, d.coverSum.pressMs / 1000.0f);
    }
}

// A pose, a vault, a climb, a dive, a fall: the body is not walking, whatever it touches.
bool DrillBusy(void* thread, const Member& member, uint32_t handle, unsigned long now) {
    // (Settled at its cover's wall, hiding or peeking out, the body holds its place: the pad's last step there is no
    // way it means to go. q22 drill 00 "pressed" its low wall through four peeks.)
    return member.tk.coverPose || member.ar.hcStage >= kHcSettle || member.tk.diveStep != kDiveNone || member.carryUntil || member.vaultAt || ClimbTurning(member, now) ||
           Call(thread, kIsPedRagdoll, handle, 0).Bool() || Call(thread, kIsPedGettingUp, handle).Bool();
}

// Whether the subject means to go now: always in the hunt (nothing in it asks for a stand), in the fight while the
// pad sends it somewhere.
bool DrillMeansToGo(const Member& member, unsigned long now) {
    if (g_drill.phase == kDrillHunt) return now >= member.holdUntil;
    if (g_drill.phase != kDrillFight) return false;  // (in cover it holds its place)
    const StyleState& st = member.st;
    return st.fight && st.want == kPadMove && !st.padStanding && now >= member.holdUntil;
}

// The way the body goes, or wants to go when it does not: where it went the last moment, else its order's point.
bool DrillWay(void* thread, const Member& member, uint32_t handle, const Spot& here, float moved, float dx, float dy, float* x, float* y) {
    if (moved > 0.02f) {
        *x = dx / moved, *y = dy / moved;
        return true;
    }
    Spot to{};
    if (member.st.fight && member.st.padOrderAt) to = member.st.padTo;
    else if (member.routeCount && member.routeNext < member.routeCount) to = member.routeAt[member.routeNext];
    else {
        LookPoint(Call(thread, kGetPedHeading, handle).Float(), here.x, here.y, &to.x, &to.y, 1.0f);
    }
    const float wx = to.x - here.x, wy = to.y - here.y, length = std::sqrt(wx * wx + wy * wy);
    if (!(length > 0.05f)) return false;
    *x = wx / length, *y = wy / length;
    return true;
}

// The nearest wall the game's probe meets on the level line from the body at `up` over its place, turned `turn`
// degrees off the way (x, y): its distance on the flat, or a large number.
float DrillWall(const Spot& here, float x, float y, float up, float turn) {
    const float a = turn / 57.29578f, c = std::cos(a), s = std::sin(a);
    const float wx = x * c - y * s, wy = x * s + y * c;
    const float from[3] = {here.x, here.y, here.z + up}, to[3] = {here.x + wx * kDrillProbe, here.y + wy * kDrillProbe, here.z + up};
    LineHit hit;
    if (LineProbe(from, to, kProbeLevel, &hit) != 1) return 99.0f;
    return BetweenFlat(here, Spot{hit.x, hit.y, hit.z});
}

// Lab: which of the probe's test bits meet something at the knee the way it presses or stands, from just past its own
// body: the level probe (kProbeLevel) does not see props, and q27's pictures showed bodies stopped at a gate leaf,
// train seats, chairs and a potted plant.
void DrillTypes(int number, const Spot& here, float x, float y) {
    const float up = here.z + kDrillKnee, start = 0.25f, reach = 1.2f;
    const float from[3] = {here.x + x * start, here.y + y * start, up}, to[3] = {here.x + x * reach, here.y + y * reach, up};
    char out[400];
    size_t used = 0;
    out[0] = 0;
    for (int bit = 0; bit < 16 && used + 32 < sizeof out; ++bit) {
        LineHit hit;
        if (LineProbe(from, to, 1u << bit, &hit) != 1) continue;
        used += (size_t)snprintf(out + used, sizeof out - used, " %u:%.2f/%08X", 1u << bit, BetweenFlat(here, Spot{hit.x, hit.y, hit.z}), hit.what);
    }
    Log("drill: %02d probe bits that meet something at the knee %.2f-%.1f m the way %.0f:%s", number, start, reach, HeadingTo(here, Spot{here.x + x, here.y + y, here.z}),
        used ? out : " none");
}

// What the subject was doing at a press or a long stall, for the log: what it is about, the way it goes (the pad's
// fight step, or the route point it goes for with the kind of link and the room beside it).
void DrillNote(void* thread, const Member& member, uint32_t handle, const Spot& here, unsigned long now, char* out, size_t size) {
    int used = snprintf(out, size, "it is %s, speed %.2f, facing %.0f", DoingText(member), Call(thread, kGetPedSpeed, handle).Float(),
                        Call(thread, kGetPedHeading, handle).Float());
    const auto more = [&](const char* format, auto... args) {
        if (used >= 0 && (size_t)used < size) used += snprintf(out + used, size - used, format, args...);
    };
    if (now < member.holdUntil) more("; held %.1f s more (%s)", (float)(member.holdUntil - now) / 1000.0f, member.holdWhy);
    more("; its last thought %.1f s ago got past \"%s\"; the stood check counts %.1f s", (float)(now - member.lastThink) / 1000.0f, member.thoughtMark,
         member.standSince ? (float)(now - member.standSince) / 1000.0f : 0.0f);
    if (Call(thread, kIsPedGettingUp, handle).Bool()) more("; getting up");
    if (Call(thread, kIsPedInAir, handle).Bool()) more("; in the air");
    if (Call(thread, kIsPedRagdoll, handle, 0).Bool()) more("; knocked over");
    if (member.st.fight && member.st.padOrderAt) {
        more("; the pad's step to (%.1f, %.1f, %.1f), %.1f m off", member.st.padTo.x, member.st.padTo.y, member.st.padTo.z, BetweenFlat(here, member.st.padTo));
        return;
    }
    if (!member.routeCount || member.routeNext >= member.routeCount) {
        more("; no route");
        return;
    }
    const int n = member.routeNext;
    const Spot to = member.routeAt[n];
    more("; %s route point %d of %d at (%.1f, %.1f, %.1f), %.1f m off, %.1f m up, the way there %.0f", member.routeNav ? "nav" : "walk map", n,
         member.routeCount, to.x, to.y, to.z, BetweenFlat(here, to), to.z - here.z, HeadingTo(here, to));
    if (member.routeNav && n > 0) {
        Spot via;
        const int kind = NavLinkKind(member.route[n - 1], member.route[n], &via);
        more(", a %s link with %.1f m of room", kind == kNavVaultLink ? "vault" : kind == kNavSeen ? "seen" : "walk", NavLinkRoom(member.route[n - 1], member.route[n]));
    }
}

// At each blindfire of the subject: where its shots can go (see kBlindRoom).
void DrillBlind(void* thread, const Member& member, uint32_t handle, const Spot& here, DrillSense& s, unsigned long now) {
    Drill& d = g_drill;
    const Kit& kit = member.tk;
    if (!kit.blindUntil || kit.blindUntil == d.blindSeen || now >= kit.blindUntil) return;
    d.blindSeen = kit.blindUntil;
    const uint32_t target = member.target < kSlots ? BridgeSlotHandle(member.target) : 0;
    if (!target || !Living(thread, target)) return;
    const Spot there = Where(thread, target);
    const Spot chest{there.x, there.y, there.z + kChestUp};
    const float heading = Call(thread, kGetPedHeading, handle).Float();
    // (GunShot's muzzle for blindfire is the clip's gun: BlindGunAt.)
    const Spot gun = BlindGunAt(member, here, heading);
    float room = 0.0f;
    const bool walled = !BlindGetsOut(member, here, heading, there, &room);
    ++s.blinds;
    if (walled) ++s.blindsWalled;
    Log("drill: %02d blindfire from %s at the one it fights %.0f m off, %.0f deg off its facing: the line from the clip's gun meets something "
        "after %.1f m%s%s",
        d.number, kCoverPoseText[kit.coverPose], Between(here, there), MindOff(heading, HeadingTo(here, there)), room,
        room >= Between(gun, chest) - 0.5f ? " (the whole way)" : "", walled ? ": INTO A WALL" : "");
    if (walled) DrillShot("w");
}

// The turn and arm sensors, every frame of a drill part (see kDrillTurnFast, kDrillArmOff).
void DrillTurns(void* thread, const Member& member, uint32_t handle, const Spot& here, DrillSense& s, bool busy, unsigned long dt, unsigned long now) {
    Drill& d = g_drill;
    const float heading = Call(thread, kGetPedHeading, handle).Float();
    if (!d.turnFromAt || now - d.turnFromAt > 4 * kDrillTurnWindowMs) d.turnFrom = heading, d.turnFromAt = now;
    if (now - d.turnFromAt >= kDrillTurnWindowMs) {
        d.turnRate = MindOff(heading, d.turnFrom) / ((float)(now - d.turnFromAt) / 1000.0f);
        s.turnMost = std::max(s.turnMost, d.turnRate);
        if (d.turnRate > kDrillTurnFast) s.turnFastMs += now - d.turnFromAt;
        if (d.turnRate > kDrillSpin && !d.spinNoted) {
            // (Who turned it: p005 drill 00 spun 280 deg in 80 ms as the planner chose "swing", gun on the mark.)
            d.spinNoted = true;
            char note[560];
            DrillNote(thread, member, handle, here, now, note, sizeof note);
            Log("drill: %02d spins %.0f deg/s, from %.0f to %.0f: %s", d.number, d.turnRate, d.turnFrom, heading, note);
            LogOrders(member.slot, now);
        }
        d.turnFrom = heading, d.turnFromAt = now;
    }
    const uint32_t target = member.target < kSlots ? BridgeSlotHandle(member.target) : 0;
    if (!target || !member.lastClear || busy || !Living(thread, target)) return;
    const float aim = HeadingTo(here, Where(thread, target)), twist = MindOff(heading, aim);
    if (twist > kDrillTwist) s.twistMs += dt;
    const CommandResult shoulder = Call(thread, kGetPedBoneCoords, handle, kBoneRightShoulder, 0.0f, 0.0f, 0.0f);
    const CommandResult hand = Call(thread, kGetPedBoneCoords, handle, kBoneRightHand, 0.0f, 0.0f, 0.0f);
    if (!shoulder.ok || !hand.ok) return;
    const Spot from{shoulder.Float(0), shoulder.Float(1), shoulder.Float(2)}, to{hand.Float(0), hand.Float(1), hand.Float(2)};
    if (BetweenFlat(from, to) < 0.15f) return;  // (the arm straight up or down: no way on the flat)
    const float arm = HeadingTo(from, to), off = MindOff(arm, aim);
    if (off > kDrillArmOff) s.armOffMs += dt;
    if (off <= s.armWorst) return;
    s.armWorst = off;
    if (off < kDrillArmPicture) return;
    Log("drill: %02d the gun arm points %.0f deg off its aim: turning %.0f deg/s, facing %.0f (%.0f off the aim), the arm %.0f, the aim %.0f; speed %.1f", d.number, off,
        d.turnRate, heading, twist, arm, aim, Call(thread, kGetPedSpeed, handle).Float());
    DrillShot("r");
}

// Every frame: what the game shows of the subject (the sensor), the camera, the pictures.
void DrillFrame(void* thread, unsigned long now) {
    Drill& d = g_drill;
    if (!DrillOn() || d.subject < 0 || d.subject >= g.count) return;
    Call(thread, kDisplayHud, 0);
    const Member& member = g.members[d.subject];
    const uint32_t handle = BridgeSlotHandle(member.slot);
    if (!handle || !Living(thread, handle)) return;
    const Spot here = Where(thread, handle);
    const unsigned long dt = d.frameAt && now > d.frameAt ? std::min(now - d.frameAt, 200ul) : 0ul;
    d.frameAt = now;
    if (d.now && dt) {
        DrillSense& s = *d.now;
        const float dx = here.x - d.last.x, dy = here.y - d.last.y, moved = std::sqrt(dx * dx + dy * dy);
        if (moved < 2.0f) s.walked += moved;
        s.ms += dt;
        const float speed = moved / ((float)dt / 1000.0f);
        const bool busy = DrillBusy(thread, member, handle, now), means = !busy && DrillMeansToGo(member, now);
        // Stalls: meant to go and went nowhere for kDrillStallMs.
        if (BetweenFlat(here, d.stillFrom) > kDrillStillMoved || !means) d.stillFrom = here, d.stillAt = now, d.stalling = d.stallNoted = false;
        if (means && now - d.stillAt >= kDrillStallMs) {
            if (!d.stalling) d.stalling = true, ++s.stalls, s.stallMs += kDrillStallMs, DrillShot(s.stalls == 1 ? "s" : "t");
            else s.stallMs += dt;
        }
        if (d.stalling && !d.stallNoted && now - d.stillAt >= kDrillStallNoteMs) {
            d.stallNoted = true;
            char note[560];
            DrillNote(thread, member, handle, here, now, note, sizeof note);
            Log("drill: %02d stands %.1f s at (%.1f, %.1f, %.1f) meaning to go: %s", d.number, (float)(now - d.stillAt) / 1000.0f, here.x, here.y, here.z, note);
            float wx = 0, wy = 0;
            if (DrillWay(thread, member, handle, here, moved, dx, dy, &wx, &wy)) DrillTypes(d.number, here, wx, wy);
        }
        // Touches: the game's probe the way it goes, at knee and chest height, and at the knee 40 degrees either side.
        float x = 0, y = 0;
        bool touch = false;
        if (!busy && DrillWay(thread, member, handle, here, moved, dx, dy, &x, &y)) {
            touch = DrillWall(here, x, y, kDrillKnee, 0.0f) < kDrillTouch || DrillWall(here, x, y, kDrillChest, 0.0f) < kDrillTouch ||
                    DrillWall(here, x, y, kDrillKnee, 40.0f) < kDrillTouchSide || DrillWall(here, x, y, kDrillKnee, -40.0f) < kDrillTouchSide;
        }
        if (touch && means && speed < kDrillPressSpeed) {
            s.pressMs += dt, s.pressRun += dt;
            if (s.pressRun >= kDrillPressCounts && s.pressRun - dt < kDrillPressCounts) {
                ++s.presses;
                DrillShot(s.presses == 1 ? "b" : "c");
                char note[560];
                DrillNote(thread, member, handle, here, now, note, sizeof note);
                Log("drill: %02d presses at (%.1f, %.1f, %.1f), the way %.0f, a wall %.1f m off at the knee, %.1f m at the chest: %s", d.number, here.x, here.y,
                    here.z, HeadingTo(here, Spot{here.x + x, here.y + y, here.z}), DrillWall(here, x, y, kDrillKnee, 0.0f), DrillWall(here, x, y, kDrillChest, 0.0f), note);
                DrillTypes(d.number, here, x, y);
            }
            if (s.pressRun > s.worstPress) s.worstPress = s.pressRun, s.worstAt = here;
        } else {
            s.pressRun = 0;
            if (touch && speed >= kDrillPressSpeed) s.scrapeMs += dt;
        }
        DrillTurns(thread, member, handle, here, s, busy, dt, now);
        DrillBlind(thread, member, handle, here, s, now);
    }
    d.last = here;
    // The camera: over the subject's right shoulder, high enough to see the walls round it, pulled in short of a wall.
    const uint32_t cam = LabCam(thread, "drill");
    if (cam) {
        const CommandResult want = Call(thread, kGetOffsetFromPed, handle, kDrillCamRight, -kDrillCamBack, kDrillCamUp);
        if (want.ok) {
            Spot to{want.Float(0), want.Float(1), want.Float(2)};
            const Spot from{here.x, here.y, here.z + 0.8f};
            const float a[3] = {from.x, from.y, from.z}, b[3] = {to.x, to.y, to.z};
            LineHit hit;
            const float whole = Between(from, to);
            if (LineProbe(a, b, kProbeLevel, &hit) == 1 && whole > 0.01f) to = SpecLerp(from, to, std::max(0.0f, Between(from, Spot{hit.x, hit.y, hit.z}) - 0.3f) / whole);
            const float k = d.camSet && dt ? std::min(1.0f, (float)dt / 1000.0f * 6.0f) : 1.0f;
            d.camAt = d.camSet ? SpecLerp(d.camAt, to, k) : to, d.camSet = true;
            Call(thread, kSetCamCoord, cam, d.camAt.x, d.camAt.y, d.camAt.z);
            Call(thread, kPointCamAtCoord, cam, here.x, here.y, here.z + 0.2f);
            LabCamShow(thread, true, kDrillCamFov);
        }
    }
    if (d.shotWanted[0] && now - d.shotAt >= kDrillShotGapMs && d.phase != kDrillSettle) {
        LabShot(d.shotWanted);
        Log("drill: %02d picture %s", d.number, d.shotWanted);
        d.shotWanted[0] = 0, d.shotAt = now, ++d.shotsOfDrill;
    }
}

// The lab's own player out of play, frozen above the camera (the game keeps a level loaded round the human).
void DrillHuman(void* thread, uint32_t player, unsigned long now) {
    Drill& d = g_drill;
    if (!player || now - d.humanAt < 1000) return;
    d.humanAt = now;
    Call(thread, kSetPedInvincible, player, 1);
    Call(thread, kSetPedVisible, player, 0);
    Call(thread, kSetPedCollision, player, 0);
    Call(thread, kSetPedCanBeTargetted, player, 0);
    // (Above the camera, out of every bot's way: under it, p001's subject was set down into the human's body,
    // knocked over, and took no orders for the rest of the run.)
    const Spot above{d.camAt.x, d.camAt.y, d.camAt.z + kDrillHumanUp};
    if (d.camSet && Between(Where(thread, player), above) > 4.0f) {
        Call(thread, kFreezePedPosition, player, 0);
        MoveLabPlayer(thread, above);
    }
    Call(thread, kFreezePedPosition, player, 1);
}

// A place for the cover part: a walk map point the cover map says a player fires from toward one of its ways, and a
// nav point to stand the mark on that way, beyond the wall. The same places on a level every run (the seed).
bool DrillPickCover(int number) {
    Drill& d = g_drill;
    if (!CoverMapGood() || WalkMapPoints() < 50 || !NavReady()) return false;
    uint32_t seed = 3141592653u ^ (uint32_t)(g.level * 6151 + number * 49157);
    for (int t = 0; t < kDrillCoverTries; ++t) {
        const int p = WalkMapAnyPoint(DrillDice(seed, 1u << 30));
        const float heading = (float)DrillDice(seed, 8) * 45.0f;
        if (p < 0) continue;
        const CoverKind kind = CoverMapAt(p, heading);
        if (!CoverMapFiresFrom(kind)) continue;
        const Spot at = WalkMapSpot(p);
        for (float off = kDrillCoverOffLeast + (float)DrillDice(seed, 4); off <= kDrillCoverOffMost; off += 2.0f) {
            Spot far = at;
            LookPoint(heading, at.x, at.y, &far.x, &far.y, off);
            const int n = NavPointAt(far, 2.5f);
            if (n < 0 || !(NavFlags(n) & kNavStand) || std::fabs(NavSpot(n).z - at.z) > 3.0f) continue;
            d.coverAt = at, d.coverMark = NavSpot(n), d.coverHeading = heading, d.coverKind = kind;
            return true;
        }
    }
    return false;
}

// The wall the subject took its pose at, measured toward the mark: how far, how high (the first of kDrillWallUps the
// level line passes over it), and whether it ends kEdgeOut to its left and right (a line from there, past the
// wall by a body's length, meets nothing at a low wall's height).
void DrillCoverLook(void* thread, const Member& member, uint32_t handle, const Spot& here, const Spot& there) {
    const Drill& d = g_drill;
    const float heading = HeadingTo(here, there), floor = here.z - kNavBody;
    Spot ahead = here;
    LookPoint(heading, here.x, here.y, &ahead.x, &ahead.y, kWallLook);
    const float wall = LineRoom(Spot{here.x, here.y, floor + kWallProbeUp}, Spot{ahead.x, ahead.y, floor + kWallProbeUp});
    float top = -1.0f;
    for (const float up : kDrillWallUps) {
        if (LineRoom(Spot{here.x, here.y, floor + up}, Spot{ahead.x, ahead.y, floor + up}) > wall + 0.3f) {
            top = up;
            break;
        }
    }
    const int edges = LowEdges(here, heading, wall);
    const bool open[2] = {(edges & 1) != 0, (edges & 2) != 0};
    // (How solid it is below low cover's line: of a grid of level lines toward the mark, how many stop at it. A plastic
    // table with chairs round it passed the map's solid rule, q11 drill 09: the numbers to set it by.)
    int stopped = 0, lines = 0;
    for (const float up : kDrillSolidUps) {
        for (const float aside : kDrillSolidAsides) {
            Spot from{0.0f, 0.0f, floor + up}, to{0.0f, 0.0f, floor + up};
            LookPoint(heading + 90.0f, here.x, here.y, &from.x, &from.y, aside);
            LookPoint(heading, from.x, from.y, &to.x, &to.y, wall + kDrillSolidPast);
            ++lines;
            if (LineRoom(from, to) < Between(from, to) - 0.05f) ++stopped;
        }
    }
    const Kit& kit = member.tk;
    const bool left = kit.coverPose == kCoverLowLeft || kit.coverPose == kCoverHighLeft;
    char height[48];
    if (top > 0) snprintf(height, sizeof height, "under %.1f m", top);
    else snprintf(height, sizeof height, "over %.1f m", kDrillWallUps[std::size(kDrillWallUps) - 1]);
    Log("drill: %02d cover: %s at (%.1f, %.1f, %.1f), the mark %.0f m off (the map: %s); the wall %.1f m off, its top %s over the floor; it ends on the "
        "left: %s, on the right: %s%s; below 0.7 m it stops %d of %d lines",
        d.number, kCoverPoseText[kit.coverPose], here.x, here.y, here.z, Between(here, there),
        d.coverKind == CoverKind::Low ? "low" : d.coverKind == CoverKind::HighLeft ? "high, edge left" : d.coverKind == CoverKind::HighRight ? "high, edge right" : "high, both edges",
        wall, height, open[0] ? "yes" : "no", open[1] ? "yes" : "no", open[left ? 0 : 1] ? "" : ": ITS POSE LEANS OUT WHERE THE WALL GOES ON", stopped, lines);
    (void)thread, (void)handle;
}

// The cover part's clock (DrillTick): set down, the floor in, the snap (a step up to the wall when the code asks for
// one), then the pose held and blindfire at the mark, kDrillCoverMs.
void DrillCoverTick(void* thread, Member& subject, uint32_t s, uint32_t m, unsigned long now) {
    Drill& d = g_drill;
    const Member& mark = g.members[d.mark];
    const Spot here = Where(thread, s), there = Where(thread, m);
    if (d.phase == kDrillCoverSettle) {
        if (!d.coverSet) {
            // (Once the last part's last picture is taken: the camera follows the subject to its new place.)
            if (d.shotWanted[0] || now - d.shotAt < kShowCamHoldMs) return;
            Member& markMember = g.members[d.mark];
            DrillSetDown(thread, markMember, m, d.coverMark, false, now);
            DrillSetDown(thread, subject, s, d.coverAt, true, now);
            // (Facing the mark, as the pad's gun would have turned it on its way in: with nothing turning it here, 8 of
            // 10 snaps in q01-p014a never settled into the pose.)
            Call(thread, kSetPedHeading, s, HeadingTo(d.coverAt, d.coverMark));
            d.coverSet = true, d.phaseAt = now, d.camSet = false, d.shotsOfDrill = 0;
            return;
        }
        Call(thread, kRequestCollisionAtCoord, d.coverAt.x, d.coverAt.y, d.coverAt.z);
        float ground = 0;
        const bool floor = !Call(thread, kIsPedWaitingForWorldCollision, s).Bool() &&
                           GroundUnder(d.coverAt.x, d.coverAt.y, d.coverAt.z + kProbeFrom, &ground) > 0 && ground > d.coverAt.z - kDrillFloorBelow;
        if (now - d.phaseAt < kDrillSettleMs || (!floor && now - d.phaseAt < kDrillFloorMostMs)) return;
        Call(thread, kFreezePedPosition, s, 0);
        d.phase = kDrillCover, d.phaseAt = now, d.now = &d.cover, d.last = d.stillFrom = here, d.stillAt = now, d.stalling = d.spinNoted = false, d.turnFromAt = 0;
        d.posedAt = d.stepAt = d.blindEnded = 0, d.coverSteps = 0, d.coverLooked = false;
        d.heldFrom = g.tk.blindWalled, d.turnsFrom = g.tk.coverTurns, d.refusedFrom = g.tk.coverClipFailed;
        return;
    }
    // (What its senses would say: the mark is there, out of its line of fire behind the wall, as a player who saw
    // them a moment ago knows.)
    subject.target = mark.slot, subject.lastDistance = Between(here, there), subject.lastClear = false, subject.mi.knownAt = now;
    Know(subject, mark.slot, there, kKnowRadar, now);
    ArchState& ar = subject.ar;
    Kit& kit = subject.tk;
    if (!d.posedAt && ar.hcStage == kHcNone && now >= d.stepAt) {
        if (d.coverSteps > 2) {
            d.posedAt = 1;  // (no pose: given up)
        } else {
            // (The way the map found the wall, as GoesToHide keeps the way it found its place's wall: the mark stands on
            // the nearest nav point, up to 2.5 m aside, and a line toward it can pass a pillar by, q08: 4 "no wall".)
            ar.hcTarget = m, ar.hcHeading = d.coverHeading, ar.hcSteps = d.coverSteps;
            const bool on = HardSnap(thread, subject, s, here, there, mark.slot, now);
            if (on && ar.hcStage == kHcNone) {
                // (A step up to the wall: the code put it on the pad, which does not run here.)
                Call(thread, kTaskGoStraightToCoord, s, ar.hcSpot.x, ar.hcSpot.y, ar.hcSpot.z, 1, 20000);
                ++d.coverSteps, d.stepAt = now + kDrillCoverStepMs;
            } else if (!on) {
                d.posedAt = 1;
                Log("drill: %02d cover: no pose at (%.1f, %.1f, %.1f) toward the mark %.0f m off (the map said a player fires from there)", d.number, here.x, here.y,
                    here.z, Between(here, there));
            }
        }
    }
    if (ar.hcStage == kHcSettle || ar.hcStage == kHcHide) {
        CoverHold(thread, subject, s, mark.slot, m, here, now);
        if (kit.coverPose && ar.hcStage == kHcSettle) ar.hcStage = kHcHide;
        if (kit.coverPose && !d.posedAt) {
            d.posedAt = now;
            ++d.coversPosed;
            DrillShot("p");
        }
        if (kit.coverPose && !d.coverLooked && now - d.posedAt >= 600) d.coverLooked = true, DrillCoverLook(thread, subject, s, here, there);
        // (Every look may fire blind here: the part is about where its blindfire goes, not how often.)
        if (kit.blindEndedAt != d.blindEnded) d.blindEnded = kit.blindEndedAt, kit.blindYet = false;
        if (kit.blindUntil && now - kit.blindShotAt < 300 && now >= kit.blindShotAt) DrillShot("f");
    }
    if (now - d.phaseAt < kDrillCoverMs) return;
    const DrillSense& c = d.cover;
    // (A blindfire held back as the clip's gun would meet a wall is the right thing to do there.)
    const int held = g.tk.blindWalled - d.heldFrom;
    const bool pass = d.posedAt > 1 && c.blinds + held > 0 && c.blindsWalled == 0;
    char more[160];
    if (d.posedAt > 1) snprintf(more, sizeof more, "; took its pose; blindfire held %d time(s) as its gun would meet a wall", held);
    else snprintf(more, sizeof more, "; took no pose (%d look(s) waited for the body to face the mark, %d clip(s) refused)", g.tk.coverTurns - d.turnsFrom,
                  g.tk.coverClipFailed - d.refusedFrom);
    DrillTellPart("cover", c, pass, more);
    ++(pass ? d.coversPassed : d.coversFailed);
    DrillAdd(d.coverSum, c);
    HardEnd(thread, subject, s, kHcDone, now);
    DrillShot("z");
    d.phase = kDrillJudged, d.phaseAt = now, d.now = nullptr;
}

// After the fight, or a hunt out of time: the cover part, where the level has a cover map.
void DrillToCover(void* thread, unsigned long now) {
    Drill& d = g_drill;
    if (!DrillPickCover(d.number)) {
        d.phase = kDrillJudged, d.phaseAt = now, d.now = nullptr;
        return;
    }
    d.cover = DrillSense{};
    d.coverSet = false;
    d.phase = kDrillCoverSettle, d.phaseAt = now, d.now = nullptr;
    (void)thread;
}

// Once a tick (SquadWork): the drill's clock.
void DrillTick(void* thread, uint32_t player, unsigned long now) {
    Drill& d = g_drill;
    if (!DrillOn()) return;
    DrillHuman(thread, player, now);
    if (ShowcaseMenuUp(thread, now)) return;
    if (d.subject < 0) {
        if (g.count < 2) return;
        for (int i = 0; i < 2; ++i) {
            if (g.members[i].step != Step::Fighting || !g.members[i].bodySince || now - g.members[i].bodySince < kDrillFirstMs) return;
        }
        d.subject = 0, d.mark = 1;
        Log("drill: the subject is %s, the mark %s; %d bot(s) in the match", g.members[0].name, g.members[1].name, g.count);
    }
    Member& subject = g.members[d.subject];
    Member& mark = g.members[d.mark];
    const uint32_t s = BridgeSlotHandle(subject.slot), m = BridgeSlotHandle(mark.slot);
    const bool alive = subject.step == Step::Fighting && Living(thread, s);
    if ((d.phase == kDrillCoverSettle || d.phase == kDrillCover) && !alive) {
        DrillTellPart("cover", d.cover, false, "; lost its body");
        ++d.coversFailed;
        d.phase = kDrillJudged, d.phaseAt = now, d.now = nullptr;
        return;
    }
    if ((d.phase == kDrillHunt || d.phase == kDrillFight || d.phase == kDrillSettle) && !alive) {
        d.end = kDrillLost, d.huntMs = now - d.phaseAt;
        if (d.phase != kDrillFight) DrillJudgeHunt();
        else DrillJudgeFight();
        d.phase = kDrillJudged, d.phaseAt = now, d.now = nullptr;
        return;
    }
    if (alive) Call(thread, kSetPedHealth, s, 300, 0);
    if (m && Living(thread, m)) Call(thread, kSetPedHealth, m, 300, 0), Call(thread, kSetPedInvincible, m, 1);
    switch (d.phase) {
        case kDrillIdle:
            if (alive && mark.step == Step::Fighting && Living(thread, m)) DrillBegin(thread, now);
            break;
        case kDrillSettle: {
            // (Set down far from the camera, a body fell through a floor the game had not loaded yet, p005 drill 08.)
            Call(thread, kRequestCollisionAtCoord, d.from.x, d.from.y, d.from.z);
            float ground = 0;
            const bool floor = !Call(thread, kIsPedWaitingForWorldCollision, s).Bool() && GroundUnder(d.from.x, d.from.y, d.from.z + kProbeFrom, &ground) > 0 &&
                               ground > d.from.z - kDrillFloorBelow;
            if (now - d.phaseAt < kDrillSettleMs || (!floor && now - d.phaseAt < kDrillFloorMostMs)) break;
            if (!floor) Log("drill: %02d its floor at (%.1f, %.1f, %.1f) did not come in %lu s", d.number, d.from.x, d.from.y, d.from.z, kDrillFloorMostMs / 1000);
            Call(thread, kFreezePedPosition, s, 0);
            // (The turn sensor starts again: no turn is read across the set-down.)
            d.phase = kDrillHunt, d.phaseAt = now, d.now = &d.hunt, d.last = d.stillFrom = Where(thread, s), d.stillAt = now, d.stalling = d.spinNoted = false, d.turnFromAt = 0;
            DrillShot("a");
            break;
        }
        case kDrillHunt: {
            const Spot here = Where(thread, s);
            const bool met = subject.target == mark.slot && subject.lastClear && subject.lastDistance <= kDrillMetWithin;
            const bool there = BetweenFlat(here, d.to) <= kDrillThereWithin;
            const unsigned long most = std::min(kDrillHuntMostMs, (unsigned long)(d.way / kDrillPace * 1000.0f) + kDrillHuntExtraMs);
            if (!met && !there && now - d.phaseAt < most) break;
            d.end = met ? kDrillMet : there ? kDrillThere : kDrillLate, d.huntMs = now - d.phaseAt, d.metAt = subject.lastDistance;
            DrillJudgeHunt();
            if (d.end == kDrillLate) {
                DrillShot("z");
                DrillToCover(thread, now);
                break;
            }
            d.phase = kDrillFight, d.phaseAt = now, d.now = &d.fight, d.stillFrom = here, d.stillAt = now, d.stalling = d.spinNoted = false;
            break;
        }
        case kDrillFight:
            if (now - d.phaseAt < kDrillFightMs) break;
            DrillJudgeFight();
            DrillShot("z");
            DrillToCover(thread, now);
            break;
        case kDrillCoverSettle:
        case kDrillCover:
            if (alive && m && Living(thread, m)) DrillCoverTick(thread, subject, s, m, now);
            break;
        case kDrillJudged:
            if ((long)(now - d.phaseAt) < (long)kDrillGapMs || d.shotWanted[0] || now - d.shotAt < kShowCamHoldMs) break;
            ++d.number;
            if (d.number % 5 == 0) DrillSummary();
            d.phase = kDrillIdle;
            break;
    }
}

// In the bots' own work (WorkOn), for a bot of the drill: the mark stands where it was set, unhurt and quiet; the
// subject knows where the mark is (as the minimap shows a player) and plays on as it would. True: the bot's own
// thought is skipped this tick.
bool DrillWork(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Drill& d = g_drill;
    const int at = (int)(&member - g.members);
    if (at == d.mark) {
        Call(thread, kSetPedInvincible, handle, 1);
        if (d.phase != kDrillFight) {
            d.markFree = false;
            // (Held by the drill, not stuck: two bots standing reads as the match's start to EverybodyHeld, and the
            // subject's stood check never fired while it pressed a wall, p003 drill 04, p005 drills 01 and 09.)
            member.movedAt = now;
            // (Its gun quiet too: the pad and the leg of the last duel fired on at the subject through the next hunt,
            // the mark "shooting" in 6 of q08's and 12 of q09's hunt looks.)
            member.st.fight = false, member.mi.leg = kLegNone;
            return true;
        }
        // (The duel: the mark fights back where they met, unhurt; it knows where the subject is.)
        if (!d.markFree) Call(thread, kFreezePedPosition, handle, 0), d.markFree = true;
        const Member& subject = g.members[d.subject];
        const uint32_t s = BridgeSlotHandle(subject.slot);
        if (s && Living(thread, s)) Know(member, subject.slot, Where(thread, s), kKnowRadar, now);
        return false;
    }
    if (d.phase != kDrillHunt && d.phase != kDrillFight) return true;
    const Member& mark = g.members[d.mark];
    const uint32_t m = BridgeSlotHandle(mark.slot);
    if (m && Living(thread, m)) Know(member, mark.slot, Where(thread, m), kKnowRadar, now);
    return false;
}
