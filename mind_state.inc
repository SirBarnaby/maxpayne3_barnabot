// Max Payne 3 KEX: state of mind.inc (included by squad.cpp before Member).

// How a fight is moved through (mind.inc): running with the gun up while the plugin pulls the trigger at the gun's own
// rate (run and gun), the game's walk-while-aiming task with its fire flag (as the story's enemies get it), the game's
// walk-while-shooting task, or short aimed steps between standing bursts. Judged per match by how often each one is
// seen firing, frame by frame (kWayJudge).
enum MindWay : int { kWayRunGun, kWayAimFire, kWayShootMove, kWayStepBurst, kWayCount };
// What one leg of a fight is.
enum MindLeg : int { kLegNone, kLegMove, kLegStand, kLegTap, kLegSpray };

// Why a fighting bot's gun stayed quiet (Mind::held): no clear sight, reloading or switching guns, its body not facing
// the opponent, a leg or a pause without fire, not fighting at all (hiding, moving, a goal) with the opponent in sight,
// or something solid between its gun and them (GunLineClear).
enum HeldKind : int { kHeldSight, kHeldReload, kHeldGun, kHeldLeg, kHeldNotFighting, kHeldLine, kHeldWide, kHeldRate, kHeldKinds };
struct Mind {
    // The fight's legs: what the present one is, until when, to where, and the rounds the gun had when it began.
    MindLeg leg = kLegNone;
    MindWay legWay = kWayRunGun;
    char legKind = '-';                // for the film's thought.txt: a ADS walk, r run and gun, s strafe, e evade, w shoot-move, b step burst
    unsigned long legAt = 0, legUntil = 0;
    Spot legFrom, legTo;
    int legSide = 1, legAmmo = -1;
    int legLooks = 0, legFiring = 0;    // frames of the leg, and the frames the body was seen firing (MindFrame)
    int legShots = 0;                   // shots the plugin fired for it on this leg (run and gun)
    uint32_t legWhom = 0;               // the body it was fighting on this leg
    bool stepNext = false;              // kWayStepBurst: a step comes next, else a burst
    // Run and gun: the next shot, the rounds left in the magazine, the reload under way, the frame of its last forced
    // shot (to see whether the game fired it), and the short pause of the weakest bots' bursts.
    unsigned long nextShotAt = 0, reloadUntil = 0;
    unsigned long realFireAt = 0;       // a real fire trial shot then, to be checked (gun.inc); 0: none
    int realAmmo = 0;                   // ... and the gun's rounds before it
    unsigned long gunHeldSince = 0;     // a shot held back since then, its gun not on the place yet (gun.inc); 0: none
    int magLeft = 0, burstLeft = 0;
    uint32_t forcedFrame = 0;
    unsigned long legSpeedAt = 0;       // run and gun: the last look at the body's speed on this leg
    bool legStraight = false;           // ... whether the aiming task was told to go straight (not by the game's routes)
    bool legQuiet = false;              // ... whether the aiming task was given no fire of its own (AimQuiet)
    bool legFromCrouch = false;         // ... whether it began crouched (the body stands up first)
    bool legSteady = false;             // a standing leg aimed from a crouch at an opponent that has not noticed it
    unsigned long fireUntil = 0;        // standing and spraying legs: the plugin fires its bullets until then ...
    unsigned long foughtAt = 0;         // ... while the thought that kept the leg (MindFight) is the bot's latest
    unsigned long evadeOwedUntil = 0;   // shot by someone it does not see: it gets out of their line (situation 3) by then
    unsigned long coverOwedUntil = 0;   // a reload or a hit from afar sends it to cover in its fight until then (squad.cpp OweCover)
    bool coverForReload = false;        // ... for a reload (else for a hit)
    unsigned long legCheckAt = 0;       // ... and the last look at whether the body still moves (a stalled leg is cut)
    Spot legCheckSpot;
    // Its aim settling on one opponent: since when it has had this one in sight.
    uint32_t trackWhom = 0;
    unsigned long trackSince = 0;
    // The aim model (bot rework M4, RunBullet): where the opponent and the bot were at its last shot and when; how fast
    // the opponent crossed its line of fire then (signed: which way) and how fast the bot moved; when the opponent last
    // turned back; the error that drifts from shot to shot (in parts of its spread: across, up); and the last shot's
    // error over a steady one (MindSure reads it).
    Spot aimThem, aimMe;
    unsigned long aimAt = 0, jukeAt = 0;
    uint32_t aimWhom = 0;
    float aimCross = 0, aimOwn = 0, aimErrSide = 0, aimErrUp = 0, aimTimes = 1.0f;
    // Hit by someone it was not fighting or not looking at: it turns on them then (flickAt; 0 = no flick owed).
    uint32_t whoHit = 0xFFFFFFFFu;      // slot of the last one who hit it
    unsigned long whoHitUntil = 0, flickAt = 0;
    unsigned long answerFrom = 0, lastHitAt = 0;  // the first hit of this exchange, and the latest (AnswersFirst)
    unsigned long answerTold = 0;                 // the exchange (answerFrom) whose first answer is counted
    // How far round it turned toward the one who hit it from off to its side or behind (MindTurnWatch): since when,
    // at whom, how far off it faced then, and whether the 600 ms look is logged yet.
    unsigned long turnWatchAt = 0;
    uint32_t turnWatchWhom = 0;
    float turnWatchFrom = 0;
    bool turnWatchSeen = false;
    unsigned long turnStepAt = 0;  // the last fast turn step (TurnStep)
    unsigned long limitAt = 0;     // the last frame its turn was looked at (TurnLimit) ...
    float limitHeading = 0;        // ... and the way it faced then
    int turnWatchSteps = 0;        // fast turn steps since the hit, and the degrees they turned in all (hitlog)
    float turnWatchTurned = 0;
    // Why its gun stayed quiet with an opponent in sight, counted each MindFrame look (lab word firelog: the followed
    // bot's last second in the log, spectate.inc), the shots it did fire, and how far its body faced off at worst.
    int held[kHeldKinds] = {}, heldShots = 0;
    int heldSample[kHeldKinds] = {};  // the same since the film's last line, always counted (spectate.inc thought.txt)
    // The gun's own line to the one it shoots at (GunLineClear): when it was last probed and what it found, since when
    // it has been blocked, and the body it then counts as out of sight until when (ChooseTarget).
    unsigned long gunLineAt = 0, gunLineBlockedSince = 0, gunBlockedUntil = 0;
    unsigned long gunBlocksFrom = 0;  // the first of the blocked lines counted against gunBlocksWhom (GunLineClear)
    uint32_t gunBlocksWhom = 0;
    int gunBlocks = 0;
    uint32_t gunLineWhom = 0, gunBlockedWhom = 0;
    float heldOff = 0.0f;
    // Hit hard lately: it changes how it fights (until evadeUntil: wider steps away; forceDiveUntil: it dives at the
    // next chance), and not again before changeNotBefore.
    unsigned long evadeUntil = 0, forceDiveUntil = 0, changeNotBefore = 0;
    bool wasClear = false;              // it had its opponent in sight at its last thought
    unsigned long lostSightAt = 0;      // ... and when it last lost sight of them
    // On the way somewhere: where it looks besides ahead (the head turns, and what it notices follows), until when;
    // the next look; whether the present way is sprinted.
    float lookHeading = 0;
    unsigned long lookUntil = 0, lookNextAt = 0;
    int lookSide = 1;
    unsigned long contactUntil = 0;     // an opponent was seen or heard lately: no sprinting, eyes open
    unsigned long sprintRollAt = 0;
    bool sprints = false;
    Spot knownSpot;                     // where it last saw an opponent, and when (0: never)
    unsigned long knownAt = 0;
    // What it knows of each opponent (by slot, squad.cpp Know): where, when (0: nothing), how (kKnow*); how far it has
    // noticed one that came into view (1: seen), and when that was last looked at.
    Spot know[kSlots];
    unsigned long knowAt[kSlots] = {};
    uint8_t knowHow[kSlots] = {};
    float notice[kSlots] = {};
    unsigned long noticeAt[kSlots] = {};
    unsigned long radarAt = 0;          // its next glance at the minimap
    unsigned long lookedAt[kNavDirections] = {};  // when it last looked each way (the nav data's directions)
    unsigned long speedAt = 0;          // the last look at its speed (MindMatch)
};

// A lab comparison of two ways of giving the aiming task on run and gun legs, tried in turn (a lab word): per way
// (0 or 1), legs, metres and time on them.
struct LegTrial {
    int legs[2] = {};
    float metres[2] = {};
    unsigned long ms[2] = {};
    uint32_t turn = 0;
    bool Next() { return (turn++ & 1) != 0; }  // (the way of the next leg: each in turn)
    void Add(int i, float moved, unsigned long took) { ++legs[i], metres[i] += moved, ms[i] += took; }
    float Speed(int i) const { return ms[i] ? metres[i] / ((float)ms[i] / 1000.0f) : 0.0f; }
};

// Lab word bulletclock (mind.inc BulletClockFrame): the bot whose bullet is timed now and the phase of that round, and
// for each kind (mind.inc kClockKinds) the rounds, the hits, and the sums of their times and speeds.
const int kClockKindCount = 5;
struct BulletClock {
    enum Phase { kIdle, kTurning, kFiring, kFlying } phase = kIdle;
    uint32_t slot = 0, handle = 0;
    int kind = 1;  // the kind this round times; the plugin's bullet first
    int picks = 0;  // rounds begun (whose turn among the bots it is)
    int moves = 0;  // times the lab human was moved for a clear line (ClockMoveHuman)
    float far = 0;
    unsigned long nextAt = 0, phaseAt = 0, idleSince = 0;  // (the last: since when no bot has fit)
    uint64_t shotAt = 0;  // (PerfNow)
    int rounds[kClockKindCount] = {}, hits[kClockKindCount] = {};
    double msSum[kClockKindCount] = {}, speedSum[kClockKindCount] = {};
};

struct MindMatch {
    // The ways of fighting, as measured: legs, legs that fired at least a round, rounds, time, metres; standing too.
    // (Firing is judged by looking whether the body shoots at each tick: a bot's rounds are not counted down by the game.)
    int legs[kWayCount] = {}, legsFired[kWayCount] = {}, rounds[kWayCount] = {}, legLooks[kWayCount] = {}, legsNowhere[kWayCount] = {};
    unsigned long legMs[kWayCount] = {};
    float metres[kWayCount] = {};
    int stands = 0, standsFired = 0, standRounds = 0, standLooks = 0;
    unsigned long standMs = 0;
    int taps = 0, tapsFired = 0, tapRounds = 0, tapsUnderFire = 0;  // (the last: head shots not taken, the bot under fire)
    // (2026-12-09: head shots at range taken on the move, A-D strafing legs, short bursts boxed in, legs cut for a held
    // shot so the next leg turns the body, and seconds a fighting bot stood still while it fired, looked at each frame.)
    int tapsMoving = 0, strafeLegs = 0, boxedIn = 0, heldTurns = 0;
    int turnSteps = 0;                   // fast turn steps (TurnStep; lab word slowturn: none)
    int turnLimits = 0;                  // frames a fighting body's turn was held back (TurnLimit)
    int turnHits = 0;                    // hits from more than kTurnWatchFrom off its facing, looked at 600 ms later ...
    float turnFromSum = 0, turnLaterSum = 0;  // ... how far off it faced at the hit, and then
    unsigned long stillFiringMs = 0, fightingMs = 0;
    // Still bodies with no opponent in sight, looked at every kLookSampleMs: how long, and how long of it the body faced
    // a wall within kLookWallNear, by where its last thought stopped (LookSample; reviews 14-19 "nose to a wall").
    unsigned long lookStillMs = 0, lookWallMs = 0;
    struct LookBy {
        const char* mark;
        unsigned long ms;
    } lookWallBy[12] = {};
    int lookWallKinds = 0;
    int quietBy[11] = {}, quietHeld = 0, quietFar = 0;
    LookBy quietMarks[12] = {};  // ... shooting with no leg and no hold: frames by where the last thought stopped
    int quietMarkKinds = 0;
    LookBy quietHolds[12] = {};  // ... under a hold: frames by what set the hold (holdWhy)
    int quietHoldKinds = 0;  // frames with the target in sight and no fight: by doing (0: shooting with no leg)
    bool tapOff = false;
    MindWay way = kWayRunGun;           // the way in use
    bool wayJudged[kWayCount] = {};
    int flicks = 0, sprayMoves = 0, hitsUnseen = 0, changes = 0, changeDives = 0, changeEvades = 0, entryDives = 0, switches = 0;
    int looks = 0, sprintOrders = 0, runOrders = 0;
    int dangerLooks = 0, bendLooks = 0;  // looks along open lines of the nav data, and of them at a bend of the route ahead
    // Speed on the way, by pace (3 run, 4 sprint): samples and their sum.
    int speedSamples[2] = {};
    float speedSum[2] = {};
    // Run and gun: frames looked at, shots the plugin fired, how many of the game's fire commands were seen firing,
    // whether real bullets are fired instead (the game's command fired nothing), reloads; hits each way of fighting
    // landed (the hit bot's attacker was on such a leg).
    uint32_t frame = 0;
    int shotsDriven = 0, forceTried = 0, forceSeen = 0, bulletsFired = 0, reloads = 0, nowhereCut = 0;
    bool runBullets = false;
    // Run and gun's speed (the aiming task's run, pace 3): the sum of the looks at it (quietLooks counts them).
    float paceSum = 0;
    // A bot's own bullets (gun.inc): the shots asked for, by how far the body faced from the place when each was first
    // asked for (within kGunCone, 60, 90 degrees, more: all but the first were held back until the body had turned),
    // those of them fired after a wait and the sum of their waits, and the bullets fired.
    int gunLooks[4] = {}, gunWaited = 0, gunFired = 0;
    int realAsked = 0, realRefused = 0, realRounds = 0, realShooting = 0, realLooked = 0;  // (the real fire trial)
    unsigned long gunWaitMs = 0;
    // The rolls, dives and throws given up because the body did not face the right way (it is never turned at once;
    // FacesFor), and the throws for which it was turned to its opponent with the game's aim first.
    int rollsNotFacing = 0, divesNotFacing = 0, throwsNotFacing = 0, throwTurns = 0;
    int hitsBy[kWayCount] = {}, hitsStand = 0, hitsOther = 0;
    // The aiming task's two ways of going (by the game's routes, straight), tried in turn (bot rework M1), with the legs
    // that went nowhere and those cut short because the body stopped; leg places taken from the nav data.
    LegTrial aim;
    int aimNowhere[2] = {}, aimStalls[2] = {};
    int navLegs = 0;
    // The aiming task with its own fire and without (AimQuiet), tried in turn with lab word quietturns, with looks at the
    // body's speed half a second apart and how many of them found it still.
    LegTrial quiet;
    int quietLooks[2] = {}, quietStill[2] = {};
    // The rework's situations: aimed shots from a crouch at an opponent that had not noticed the bot (2; cut short when
    // it did), ways out of the line of someone unseen who hit it (3), and turns to a more urgent opponent among several
    // in sight (5).
    int unnoticedLegs = 0, steadyCut = 0, standsCutByHit = 0, evadesOwed = 0, urgentSwitches = 0, pushLegs = 0, adsLegs = 0;
    // The aim model (M4): its bullets, the sum of their errors over a steady one's, of the opponents' speeds across the
    // line of fire, and of the bots' own speeds; bullets aimed at the head, thrown off by a turn back, by a hit just
    // taken, fired at an opponent out of sight (suppressing); reactions to a new opponent (and their time), of them
    // surprised.
    int aimShots = 0, aimHeads = 0, aimJukes = 0, aimFlinches = 0, aimBlind = 0, reactions = 0, surprises = 0;
    float aimTimesSum = 0, aimCrossSum = 0, aimOwnSum = 0;
    unsigned long reactionMs = 0, reactionPlannedMs = 0;
    int reactionsLate = 0;
    // Sight-line answers asked this tick and the ones served from the cache (perf).
    int losAsked = 0, losCached = 0;
    BulletClock clock;  // (lab word bulletclock)
};
