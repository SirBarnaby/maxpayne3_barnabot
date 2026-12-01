// Max Payne 3 KEX: state of mind.inc (included by squad.cpp before Member).

// How a fight is moved through (mind.inc): running with the gun up while the plugin pulls the trigger at the gun's own
// rate (run and gun), the game's walk-while-aiming task with its fire flag (as the story's enemies get it), the game's
// walk-while-shooting task, or short aimed steps between standing bursts. Judged per match by how often each one is
// seen firing, frame by frame (kWayJudge).
enum MindWay : int { kWayRunGun, kWayAimFire, kWayShootMove, kWayStepBurst, kWayCount };
// What one leg of a fight is.
enum MindLeg : int { kLegNone, kLegMove, kLegStand, kLegTap, kLegSpray };

struct Mind {
    // The fight's legs: what the present one is, until when, to where, and the rounds the gun had when it began.
    MindLeg leg = kLegNone;
    MindWay legWay = kWayRunGun;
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
    int magLeft = 0, burstLeft = 0;
    uint32_t forcedFrame = 0;
    int legPace = 3;                    // run and gun: the pace the aiming task was given on this leg
    unsigned long legSpeedAt = 0;       // ... and its last look at the body's speed
    // Its aim settling on one opponent: since when it has had this one in sight.
    uint32_t trackWhom = 0;
    unsigned long trackSince = 0;
    // Hit by someone it was not fighting or not looking at: it turns on them then (flickAt; 0 = no flick owed).
    uint32_t whoHit = 0xFFFFFFFFu;      // slot of the last one who hit it
    unsigned long whoHitUntil = 0, flickAt = 0;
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
    unsigned long speedAt = 0;          // the last look at its speed (MindMatch)
};

struct MindMatch {
    // The ways of fighting, as measured: legs, legs that fired at least a round, rounds, time, metres; standing too.
    // (Firing is judged by looking whether the body shoots at each tick: a bot's rounds are not counted down by the game.)
    int legs[kWayCount] = {}, legsFired[kWayCount] = {}, rounds[kWayCount] = {}, legLooks[kWayCount] = {}, legsNowhere[kWayCount] = {};
    unsigned long legMs[kWayCount] = {};
    float metres[kWayCount] = {};
    int stands = 0, standsFired = 0, standRounds = 0, standLooks = 0;
    unsigned long standMs = 0;
    int taps = 0, tapsFired = 0, tapRounds = 0;
    bool tapOff = false;
    MindWay way = kWayRunGun;           // the way in use
    bool wayJudged[kWayCount] = {};
    int flicks = 0, hitsUnseen = 0, changes = 0, changeDives = 0, changeEvades = 0, entryDives = 0, switches = 0;
    int looks = 0, sprintOrders = 0, runOrders = 0;
    // Speed on the way, by pace (3 run, 4 sprint): samples and their sum.
    int speedSamples[2] = {};
    float speedSum[2] = {};
    // Run and gun: frames looked at, shots the plugin fired, how many of the game's fire commands were seen firing,
    // whether real bullets are fired instead (the game's command fired nothing), reloads; hits each way of fighting
    // landed (the hit bot's attacker was on such a leg).
    uint32_t frame = 0;
    int shotsDriven = 0, forceTried = 0, forceSeen = 0, bulletsFired = 0, reloads = 0, idleRolls = 0, nowhereCut = 0;
    bool runBullets = false;
    // Run and gun's pace (the aiming task's 3 or 4, tried in turn until one is clearly faster): speed looks and sums.
    int runPace = 0, paceSamples[2] = {};
    float paceSum[2] = {};
    int hitsBy[kWayCount] = {}, hitsStand = 0, hitsOther = 0;
    // Sight-line answers asked this tick and the ones served from the cache (perf).
    int losAsked = 0, losCached = 0;
};
