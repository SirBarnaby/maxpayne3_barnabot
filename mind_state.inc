// Max Payne 3 KEX: state of mind.inc (included by squad.cpp before Member).

// How a fight is moved through (mind.inc): the game's walk-while-aiming task with its fire flag (as the story's
// enemies get it), the game's walk-while-shooting task, or short aimed steps between standing bursts. Judged per match
// by the rounds each one actually fires (kWayJudge).
enum MindWay : int { kWayAimFire, kWayShootMove, kWayStepBurst, kWayCount };
// What one leg of a fight is.
enum MindLeg : int { kLegNone, kLegMove, kLegStand, kLegTap, kLegSpray };

struct Mind {
    // The fight's legs: what the present one is, until when, to where, and the rounds the gun had when it began.
    MindLeg leg = kLegNone;
    MindWay legWay = kWayAimFire;
    unsigned long legAt = 0, legUntil = 0;
    Spot legFrom, legTo;
    int legSide = 1, legAmmo = -1;
    int legLooks = 0, legFiring = 0;    // looks at the body during the leg, and how many saw it firing (MindTick)
    uint32_t legWhom = 0;               // the body it was fighting on this leg
    bool stepNext = false;              // kWayStepBurst: a step comes next, else a burst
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
    MindWay way = kWayAimFire;          // the way in use
    bool wayJudged[kWayCount] = {};
    int flicks = 0, hitsUnseen = 0, changes = 0, changeDives = 0, changeEvades = 0, entryDives = 0, switches = 0;
    int looks = 0, sprintOrders = 0, runOrders = 0;
    // Speed on the way, by pace (3 run, 4 sprint): samples and their sum.
    int speedSamples[2] = {};
    float speedSum[2] = {};
    // Sight-line answers asked this tick and the ones served from the cache (perf).
    int losAsked = 0, losCached = 0;
};
