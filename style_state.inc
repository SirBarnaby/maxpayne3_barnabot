// Max Payne 3 KEX: state of style.inc (included by squad.cpp before Member).
//
// Lab words style1..style4 and stylemix (lab games, Deathmatch only): four bot logics that take a fight over from
// Think, each driving one shared "pad" (style.inc) ten times a game second from the frame hook instead of giving
// one-shot orders with holds. 1 Stick: continuous steering. 2 Spots: utility-scored places. 3 Plans: goal-oriented
// action planning. 4 Moves: a playbook of chained timed moves.
//
// Lab words arch1..arch4 and archmix (arch.inc, 2026-12-17): four bot ARCHITECTURES on the same pad, each owning the
// whole bot after its senses (fight, lost sight, hunt, roam, reload, grenade, cover, flank): 5 a behaviour tree, 6 a
// utility scorer, 7 a goal planner with A*, 8 a virtual player (late senses, habits, a keyboard and a crosshair).

enum StyleKind : int { kStyleNone, kStyleStick, kStyleSpots, kStylePlans, kStyleMoves, kArchTree, kArchScores, kArchPlanner, kArchPlayer, kStyleCount };
const int kStyleMix = kStyleCount, kArchMix = kStyleCount + 1;  // the match's word (StyleWord): stylemix, archmix

// What a style wants of the pad until it says otherwise: on the move toward a place or along a way, or standing with the
// gun up (crouched or not) until a time.
enum PadWant : int { kPadMove, kPadStand };

// Style 3's facts about the fight (bits) and its actions.
enum PlanFact : uint32_t {
    kFactSee = 1u << 0,      // its opponent is in its line of fire
    kFactNear = 1u << 1,     // ... within kPlanNear
    kFactInRange = 1u << 2,  // ... within its gun's reach
    kFactHurt = 1u << 3,     // it is hurt
    kFactGren = 1u << 4,     // it has a grenade
    kFactCovered = 1u << 5,  // it stands where the opponent does not see it crouched
    kFactKnown = 1u << 6,    // it knows where its opponent is (seen or heard lately)
    kFactDown = 1u << 8,     // its opponent has been hurt by it lately (the goal of a fight)
    kFactCloser = 1u << 9,   // its opponent comes toward it
};
enum PlanAct : int { kActEngage, kActPush, kActApproach, kActFlank, kActFlush, kActAmbush, kActCover, kActRetreat, kActCount };

// Style 4's moves.
enum MoveKind : int { kMoveNone, kMoveAdad, kMoveCrouchPop, kMoveDive, kMoveRoll, kMoveSwing, kMovePush, kMoveBackReload, kMoveArc, kMoveKinds };

const int kStylePath = 4;      // places a style remembers it fought from lately (Spots: not the same place again)
const int kStylePlanMost = 3;  // steps of a plan

struct StyleState {
    int style = kStyleNone;
    bool fight = false;           // the style has the fight (its last thought): the pad drives the body
    bool told = false;            // its style was logged for this bot
    uint32_t aimWhom = 0;         // the body its gun is on (0: none)
    uint32_t aimSlot = 0;         // ... and that one's slot
    unsigned long fireFrom = 0;   // its reaction is over then: no shot before (ToolkitReactMs)
    uint32_t reactWhom = 0;       // ... for this opponent
    // The pad: what is wanted of it ...
    PadWant want = kPadStand;
    Spot wantPlace;               // a place to go to (wantByPlace), else a way along wantX/wantY
    bool wantByPlace = false;
    int path[16] = {};            // ... and the nav points of the way there (NavReachWay), the next one to reach
    int pathCount = 0, pathNext = 0;
    float wantX = 0, wantY = 0;
    bool wantCrouch = false;      // standing: crouched
    unsigned long standUntil = 0; // standing: until then (then the pad moves it, whatever the style says)
    bool standOverTold = false;   // ... a stand that ran out was counted (H2)
    const char* why = "";         // what the style does, for the log and the film's thought
    // ... and what it did: the point it last sent the body toward, when, which way, and the body's place then.
    Spot padTo, padFrom, lastHere;
    unsigned long padOrderAt = 0, frameAt = 0;
    float padX = 0, padY = 0;
    bool padStanding = false;
    int padSide = 1;              // the side it tries first round what stands in its way
    int padStalls = 0;            // orders in a row that moved the body nowhere
    int linkStalls = 0, linkStallsAt = -1;  // stalls on the way to path point linkStallsAt (PadLinkStalled)
    unsigned long linkShutAt = 0;  // when PadLinkStalled last left its way's link out
    unsigned long stillSince = 0; // the body under kPadStill since then in a fight (0: it moves)
    unsigned long forcedUntil = 0;// the pad's own strafe (the body was left still) until then
    int forcedSide = 1;
    unsigned long arrivedAt = 0;  // it reached wantPlace then (0: not yet)
    unsigned long hitAt = 0;      // the last hit its style looked at (StyleNewHit)
    bool slowTurn = false;        // lab word slowturn: no fast turn onto its aim (read at its thought)
    // The pad's last look for a way that found none: from where, which way, how far (not looked again from there).
    Spot boxedAt;
    float boxedX = 0, boxedY = 0, boxedFar = 0;
    unsigned long boxedTill = 0;
    // Style 1, Stick: which side it strafes to, until when.
    int side = 1;
    unsigned long sideUntil = 0;
    bool planted = false, plantLow = false;  // lab word calm: it stopped to aim (crouched) until sideUntil
    // Style 2, Spots: the place it fights from (nav point, -1 none), when it chose it, until when, and its pops there.
    int spot = -1;
    unsigned long spotAt = 0, spotUntil = 0, popUntil = 0;
    bool spotCover = false;       // the place hides it crouched and shows it standing (low cover)
    bool popUp = false;           // up and firing (else down behind its cover)
    int pops = 0, popsMost = 0;
    Spot lastSpots[kStylePath];
    int lastSpotCount = 0;
    // Style 3, Plans: the plan (actions), the step under way, when it began, the facts when planned.
    int plan[kStylePlanMost] = {};
    int planCount = 0, planStep = 0;
    unsigned long planAt = 0, actAt = 0, actUntil = 0;
    uint32_t planFacts = 0;
    uint32_t barred = 0;          // actions that failed lately (no place for them, no throw), until barredUntil
    unsigned long barredUntil = 0;
    int actSpot = -1;
    float lastDistance = 0;       // the opponent's distance at the last thought (closing in or not)
    // Style 4, Moves: the move under way, when it began, until when, its side, its phase, and the last ones.
    int move = kMoveNone;
    unsigned long moveUntil = 0, phaseUntil = 0;
    int moveSide = 1, movePhase = 0;
    int sameMoves = 0;            // ... the same move again this many times in a row
    // Arch 4, the virtual player's hands on the pad: its trigger up (PadGun holds the gun), and its keys (PadLegs snaps
    // a way to the eight ways of a keyboard round its view, kept at least kKeysHoldMs).
    bool holdFire = false;
    bool keys = false;
    float keysAngle = 0;          // the key held, degrees off its view (a multiple of 45)
    unsigned long keysAt = 0;     // ... since then
};

// The match's counts per style (StyleSummary).
struct StyleMatch {
    bool logged = false;          // the lab words were told of once
    bool probed = false;          // lab word botprobe: the game's bot natives were looked at (or the word is not given)
    int word = -1;                // the style word of the match (StyleWord): -1 not read yet, 0 none, 1-8 a style or arch, kStyleMix, kArchMix
    int words = -1;               // ... and whether any style word is given, style0 too (StyleWords): -1 not read yet
    int bots[kStyleCount] = {};
    int thoughts[kStyleCount] = {}, orders[kStyleCount] = {}, stands[kStyleCount] = {};
    int shots[kStyleCount] = {}, stalls[kStyleCount] = {}, unstuck[kStyleCount] = {};
    int linksStalled = 0;  // way links a fighting body stalled on twice (PadLinkStalled)
    int stallsTold = 0;    // (lab: the drill's stall lines)
    int leftStill[kStyleCount] = {};  // the pad moved a body its style had left still in a fight (rule H2)
    int melee[kStyleCount] = {}, grenades[kStyleCount] = {}, rolls[kStyleCount] = {}, dives[kStyleCount] = {};
    int spots = 0, spotsCover = 0, pops = 0;           // style 2
    int plans = 0, acts[kActCount] = {};                // style 3
    int moves[kMoveKinds] = {};                         // style 4
    unsigned long fightMs[kStyleCount] = {}, stillMs[kStyleCount] = {};  // time in fights, and still in them
    float metres[kStyleCount] = {};                     // way gone in fights
};
