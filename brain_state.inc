// Max Payne 3 KEX, batch 3: the team brain's state (included by squad.cpp before struct Member). The code is in
// brain.inc.
//
// Per bot (Member::br): how it judged its present fight, its role in its team and the play its team's commander gave
// it, the strong position it holds. Per match (Squad::br): the strong positions and the heat of the map (with the
// map's profile file), each team's commander, what the human is doing, and counts for the match's summary.

// How a bot takes a fight it has come upon (BrainFight): decided once, held for a while.
enum class Judged { None, Commit, HoldAngle, Flank, BreakContact, ThirdParty, Ambush };
const int kJudgedKinds = 7;
// A bot's part in its team (from the fourth skill up, with teamwork on).
enum class Role { None, Point, Partner, Support, Flanker, Anchor, Overwatch };
const int kRoleKinds = 7;
// What its team's commander has it do now (the two best skills).
enum class Play { None, Pin, Flank, Collapse, Crossfire, Bound, Gather, Push, FallBack, Escort, HumanTarget };
const int kPlayKinds = 11;

// Goals of the brain for GoForGoal (above the mode's and the earlier ones, see kGoalBag).
const int kGoalAngle = 900, kGoalBreak = 910, kGoalPost = 920, kGoalCross = 930, kGoalRally = 940, kGoalPush = 950, kGoalFallBack = 960;

struct Brain {
    // The fight judgement.
    Judged judged = Judged::None;
    uint32_t judgedTarget = 16;       // the slot it was judged against (16: nobody)
    unsigned long judgedAt = 0, judgedUntil = 0, sprungAt = 0;
    int judgedHealth = 0, holdsInRow = 0;
    float advantage = 0;
    Spot holdAt;                      // where it holds an angle, waits or lies in wait
    Spot watch;                       // where the opponent was last seen (it aims there)
    bool watchKnown = false;
    int peekPhase = 0, peekSide = 1;  // peeking from a held angle: 0 waits, 1 steps out, 2 steps back (PeeksOut)
    bool holdLooked = false;          // the held angle's view was probed (BlindHold)
    unsigned long holdEnds = 0;       // a still hold with nobody seen ends then (kHoldStillFromMs)
    unsigned long peekUntil = 0, peekNext = 0;
    Spot breakTo;                     // where it breaks off to
    const char* breakWhat = "";
    unsigned long aimAt = 0;          // its last aiming order
    float lastTargetDistance = 0;     // at the last think, to tell whether the opponent comes nearer
    bool crouched = false;            // it ducked for an ambush (its toolkit's crouch flag stands for it)
    // Its role, the play it was given, about whom, until when, from which side, and where.
    Role role = Role::None;
    bool roleLogged = false;
    Play play = Play::None;
    uint32_t playTarget = 16;
    unsigned long playUntil = 0, playAt = 0;
    int playSide = 1;
    Spot playSpot;
    bool playThere = false;
    unsigned long boundHoldUntil = 0, boundNotBefore = 0;  // moving by bounds: the lead holds until then
    // The strong position it holds (index into Squad::br.strong, -1 none) and until when.
    int post = -1, lastPost = -1;     // (the one it held last: a roaming bot moves on to another)
    unsigned long postUntil = 0, postNotBefore = 0, postLookAt = 0, postAt = 0;  // (postAt: when it got there)
    unsigned long postEnds = 0;  // a still post with nobody seen ends then (kHoldStillFromMs)
    int postBurnt = -1;               // (the one it was hit at: a holder takes another)
    unsigned long lastCallout = 0;
};

// A strong position: a place fights are won from, or a perch in the map's profile.
struct Strong {
    Spot at;
    float score = 0;
    int kills = 0, sights = 0;
    bool hand = false;                // from the profile's hand-written lines
    unsigned long claimedUntil = 0;
    uint32_t by = 16;
};
const int kStrongKept = 40, kHeatKept = 220, kHandKept = 24;

// One 8 m square of the map and how much fighting it has seen (this match and, fading, earlier ones).
struct HeatCell {
    int x = 0, y = 0;
    float z = 0, heat = 0;  // the floor the fighting is on, and how much
};

struct BrainMatch {
    Strong strong[kStrongKept];
    int strongCount = 0;
    HeatCell heat[kHeatKept];
    int heatCount = 0;
    Spot danger[kHandKept];           // the profile's hand-written danger places and their reach
    float dangerReach[kHandKept] = {};
    int dangerCount = 0;
    Spot route[kHandKept];            // the profile's hand-written favourite places: bots like to pass them
    int routeCount = 0;
    char hand[kHandKept * 2][96] = {};  // the hand-written lines as they were, written back unchanged
    int handLines = 0;
    bool profileRead = false, profileChanged = false, seeded = false;
    unsigned long seedAt = 0;
    // Each team's commander.
    struct Commander {
        unsigned long lastThink = 0, quietSince = 0, lastCall = 0;
        uint32_t contact = 16;        // the opponent of its present pin, collapse or flank
        unsigned long contactUntil = 0;
        Spot pushTo, rally;           // a gathered push: where to, and where they gather first
        unsigned long pushSince = 0, pushUntil = 0, rallyUntil = 0;
        bool pushGo = false;
        unsigned long crossUntil = 0, noRallyUntil = 0;
        Spot crossAt;
    } team[2];
    // The human: whom it shoots at in a team game (as far as can be told from where it faces), and whether it carries a
    // bag; in every mode, whom it aims at (the same, or the one its aim is locked on) for a bot's sense of being noticed.
    uint32_t humanTarget = 16, humanAimsAt = 16;
    unsigned long humanTargetUntil = 0, humanAimsAtUntil = 0, humanLook = 0;
    bool humanCarries = false;
    // Match Me: the human against the bots in this match.
    int humanKills = 0, humanDeaths = 0;
    float live = 0;                   // added to the rating for bodies that appear from now on
    bool matchMeLogged = false;
    // For the summary.
    int judgedCount[kJudgedKinds] = {}, playCount[kPlayKinds] = {};
    int ambushesSprung = 0, holdsSeen = 0, holdsHit = 0, breaksThere = 0, callouts = 0, claims = 0, aimOff = 0, vantagePoints = 0, vantages = 0, freeHolds = 0, postsLeftHit = 0, peeks = 0, peeksFound = 0, blindHolds = 0, holdsCut = 0, postsCut = 0, postsTooNear = 0;
    bool aimTried = false, aimWorks = false;
};
