// Max Payne 3 KEX: state of arch.inc (included by squad.cpp after style_state.inc, before Member).
//
// Four bot architectures (lab words arch1..arch4, archmix): one body (the pad and the skills of Stick and Moves, the
// same for all four) under four minds: 1 a behaviour tree, 2 a utility scorer, 3 a goal planner with A*, 4 a virtual
// player. The facts each mind reads, the skills each mind can ask for, and what each mind remembers between thoughts.

// What a bot knows of its situation at a thought (ArchSenses), as bits.
enum ArchFact : uint32_t {
    kAfTarget = 1u << 0,    // its senses gave it an opponent
    kAfSee = 1u << 1,       // ... in its line of fire now
    kAfEngaged = 1u << 2,   // ... a fight it has: seen within its reach, lost from sight a moment ago, or its hitter
    kAfKnown = 1u << 3,     // ... it knows where they are (seen or heard lately)
    kAfNear = 1u << 4,      // ... within kPlanNear (style.inc)
    kAfFar = 1u << 5,       // ... farther than the range it likes plus kArchFarBy
    kAfInRange = 1u << 6,   // ... within its gun's reach
    kAfStrike = 1u << 7,    // ... at arm's length in front of it, a strike ready
    kAfHurt = 1u << 8,      // its health under 40%
    kAfWell = 1u << 9,      // ... 70% or more
    kAfHit = 1u << 10,      // hit lately (HitLately)
    kAfHitNew = 1u << 11,   // a hit since its last thought
    kAfDry = 1u << 12,      // a quarter of its magazine or less
    kAfLow = 1u << 13,      // a third of its magazine gone or more
    kAfLoading = 1u << 14,  // a reload under way
    kAfGren = 1u << 15,     // a grenade at one it lost behind something would go (ThrowGrenade's own ask, roughly)
    kAfDive = 1u << 16,     // a dive would go (distance, the dive's rest)
    kAfRoll = 1u << 17,     // a roll would go (just hit by its opponent, distance, the roll's rest)
    kAfCrowd = 1u << 18,    // another opponent known within kArchCrowdWithin
    kAfHidden = 1u << 19,   // where it stands, its opponent does not see it crouched
};

// The body's skills: Stick's steering and Moves' playbook, with the rest a whole bot needs.
enum ArchSkill : int {
    kSkNone, kSkStrafe, kSkDance, kSkArc, kSkSwing, kSkPush, kSkBackoff, kSkPeek, kSkDive, kSkRoll, kSkStrike, kSkGrenade,
    kSkCover, kSkFlank, kSkReload, kSkHunt, kSkRoam, kSkCount
};
// What a skill says when it is asked again: it could not (begin, or go on), it goes on, it is over.
enum ArchRun : int { kRunFailed, kRunRunning, kRunDone };
// Who moves the body after the thought: the pad (the skill), Think's own way to the opponent, or Explore.
enum ArchBody : int { kBodyPad, kBodyHunt, kBodyRoam };

// The numbers behind the facts (a thought's senses).
struct ArchSense {
    uint32_t facts = 0;
    float d = 0;               // the opponent's distance (m)
    float health = 1;          // 0..1
    float hitAgo = 1e9f;       // ms since it was last hit
    float seenAgo = 1e9f;      // ms since it last saw its opponent
    int others = 0;            // other opponents known within kArchCrowdWithin
    float ideal = 15;          // the range it likes (StyleIdeal)
};

const int kTreeNodesMost = 80, kTreeKidsMost = 10;
const int kPlanStepsMost = 4;
const int kPlayerSeenMost = 8, kPlayerTrackMost = 24;

struct TreeMem {
    int tick = -2;             // the thought it was last ticked at
    int at = 0;                // Chain: the child under way; Shuffle: the child under way (-1 none)
    unsigned long until = 0;   // Timer: it passes again then
};

// A percept of the virtual player (arch 4): what its eyes gave it at a thought, used a reaction later.
struct ArchPercept {
    unsigned long at = 0;
    ArchSense s;
};

const int kHcBadKept = 4;  // places with no pose remembered (hardcover.inc)
struct ArchState {
    // The skill under way; its end, when it got there and how long it waits (cover), and what it left to move the body.
    int skill = kSkNone;
    bool over = true;          // it ended (done or failed): asked again, it begins anew
    unsigned long until = 0, atSince = 0, wait = 0;
    int body = kBodyPad;
    unsigned long failedAt[kSkCount] = {}, doneAt[kSkCount] = {};
    char text[96] = "";        // the mind's decision in words (the film's thought column), and the last logged
    char told[96] = "";
    // 1 The tree: each node's memory, the thought count, the leaf that ran last.
    TreeMem mem[kTreeNodesMost];
    int ticks = 0, leaf = -1;
    // 2 Scores: the option that won last.
    int option = -1;
    // 3 The planner: its goal, plan and step; when planned; what its steps gave that the senses cannot see (until when);
    // actions barred after they failed (until when).
    int goal = -1, plan[kPlanStepsMost] = {}, planCount = 0, planStep = 0;
    unsigned long planAt = 0;
    uint32_t gave = 0;
    unsigned long gaveUntil = 0;
    unsigned long barredUntil[32] = {};
    // 4 The player: what it saw (a ring), its habit and since when, trades in a row; its crosshair (heading, turn rate,
    // last frame) and the opponent's places for it (a ring), its trigger (pressed, until), its last evade.
    ArchPercept seen[kPlayerSeenMost];
    int seenNext = 0, seenCount = 0;
    unsigned long seeAt = 0;   // since when its line of fire to the one it aims at is clear (0: not now), for its trigger
    int habit = 0, trades = 0;
    unsigned long evadeAt = 0, throwAt = 0;
    float view = 0, viewRate = 0;
    unsigned long viewAt = 0;
    struct Track { unsigned long at; float x, y; } track[kPlayerTrackMost] = {};
    int trackNext = 0, trackCount = 0;
    uint32_t trackWhom = 0;
    bool trigger = false;
    unsigned long triggerUntil = 0, burstAt = 0;
    unsigned long lagMs = 0;
    // Hard cover (lab word hard, hardcover.inc): the stage, the place (nav point and spot) and the pose it takes there,
    // when the stage began, when it peeks next, the steps up to the wall, the opponent it hides from, peeks so far.
    int hcStage = 0, hcPose = 0, hcSteps = 0, hcPeeks = 0;
    Spot hcSpot;
    unsigned long hcSince = 0, hcStageAt = 0, hcPeekAt = 0, hcSeenSince = 0;
    float hcHeading = 0;            // the way its place's wall was found, when it chose it
    uint32_t hcTarget = 0;
    int hcBadCount = 0;
    Spot hcBad[kHcBadKept];         // places it found no pose at lately (not chosen again for kHcBadMs)
    unsigned long hcBadAt[kHcBadKept] = {};
    // Lab word steady: the opponent it last went for and when it last had them (ArchKeepTarget).
    uint32_t keptTarget = 0;
    unsigned long keptAt = 0;
    bool keeping = false;
};

// The match's counts per architecture (index = kind - kArchTree).
struct ArchMatch {
    bool tested = false;       // the self test ran (once a match)
    bool noon = false;         // lab word noon was looked at
    int begun[4][kSkCount] = {}, done[4] = {}, cut[4] = {}, decisions[4] = {}, logged[4] = {};
    int refused[4][kSkCount] = {}, broke[4][kSkCount] = {};  // failures by skill: it could not begin, it broke off
    int treeBranch[kTreeKidsMost] = {};          // 1: thoughts per branch of the root
    int choices = 0;                             // 2: choices made
    float sumBest = 0, sumMargin = 0;
    int plans[4] = {}, planSteps = 0, planStates = 0, replans[7] = {}, noPlan = 0;  // 3
    unsigned long lagSum = 0;                    // 4
    int lagCount = 0, bursts = 0, keyChanges = 0, habits[8] = {};
    unsigned long burstMs = 0, triggerMs = 0, sightMs = 0;
    // Hard cover (hardcover.inc): places sought and none found, arrivals, steps up to the wall, poses taken, no pose there
    // (no wall, dead wall), peeks out to fire, vaults over the cover, leaves by reason; vaults on the pad's ways.
    int hcSought = 0, hcNone = 0, hcArrived = 0, hcSteps = 0, hcPoses = 0, hcNoWall = 0, hcDead = 0, hcNoClips = 0, hcPeeks = 0, hcVaults = 0;
    int hcLeft[8] = {};
    int hcKept = 0, hcStalls = 0;  // a mind asked for another skill while hard cover ran: it went on
    int padVaults = 0;
    unsigned long hcInMs = 0;
    // Lab word calm (style.inc): side flips and stops to aim, and time in fights, by arm (0 off, 1 calm).
    int calmFlips[2] = {}, calmPlants = 0;
    unsigned long calmFightMs[2] = {}, calmToldAt = 0;
    int steadyKeeps = 0, steadyKept = 0;  // lab word steady: lost opponents kept after, thoughts they were kept
};
