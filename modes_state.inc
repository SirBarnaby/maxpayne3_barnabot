// Max Payne 3 KEX, batch 4: the modes' state (included by squad.cpp before struct Member). The code is in modes.inc.
//
// Per bot (Member::md): the hero look it wears or is getting, its last stand, its fight as a co-op partner. Per match
// (Squad::md): who is alive on each team in a round without respawns, whether this is a co-op match, and counts for
// the match's summary.

// Gang Wars' kinds of rounds (the mode script's numbers, see Report) that batch 4 plays.
enum : int { kMissionKidnap = 2, kMissionSiege = 3, kMissionTransit = 4, kMissionTeamLms = 7, kMissionFinaleLms = 8, kMissionTotalTurf = 9,
             kMissionTurf = 10, kMissionDelivery = 11 };
// Goals of the modes for GoForGoal (see kGoalBag and the brain's).
const int kGoalStick = 970, kGoalLastStand = 980, kGoalCoopHuman = 990, kGoalCoopFoe = 991;

struct Modes {
    // A hero's look (Payne Killer's Max or Passos, Run and Stun's first stunner): the avatar's slot hash (0: its own
    // look), when its body change was last tried and how often, and whether its body is the hero's now.
    uint32_t heroHash = 0;
    unsigned long heroTriedAt = 0;
    int heroTries = 0;
    bool heroSwapped = false;
    unsigned long heroActiveSince = 0;  // since when the mode script's table has it as an active special (0: not)
    uint32_t ownModel = 0;  // the model of its body before the change (its own look, should the game not give it again)
    // A last man standing round: the strong place of its last stand (index into Squad::br.strong, -1 none), until when.
    int stand = -1;
    unsigned long standUntil = 0;
    unsigned long stickAt = 0;  // when it last went to its nearest team mate
    unsigned long strayBagSince = 0;  // delivery: since when it has held a bag the mode script does not have it carry
    // Turf rounds: the territory it chose (-1 none) and since when (kept a while: see TurfFor).
    int turf = -1;
    unsigned long turfSince = 0;
    // Dead Men Walking: the enemy it fights (the game's handle, 0 none), since when; when it last went after the human.
    uint32_t coopFoe = 0;
    unsigned long coopFoeSince = 0, coopFollowAt = 0, coopHoldAt = 0, coopQuietSince = 0, coopQuietSaid = 0, coopShotAt = 0, coopStallSaid = 0;
    // Dead Men Walking's capture: since when it has been held captured (0: it is free), and since when it has stood
    // beside the captured human to free them (0: it is not there).
    unsigned long capturedSince = 0, freeingSince = 0;
    uint32_t heldBody = 0;  // the body that is held in place (frozen, hands bound) while captured, 0 none
};

struct ModesMatch {
    // A round without respawns (Gang Wars' last man standing rounds): who is alive on each team, counted every second.
    bool lms = false;
    int alive[2] = {};
    unsigned long countedAt = 0;
    // For the summary.
    int heroAsked = 0, heroSwaps = 0, heroFailed = 0, heroBack = 0;
    int deliveries = 0, turfSpread = 0, sticks = 0, lastStands = 0, lmsRounds = 0;
    int lobbyLater = 0;
    // Dead Men Walking (the bridge found the co-op script's player table): bots are the human's partners.
    bool coop = false;
    int coopFights = 0, coopFollows = 0, coopMostEnemies = 0, coopShots = 0;
    int coopHolds = 0, coopLeashBacks = 0, coopFallBacks = 0;  // held its ground by the human; went back to them; fell back hurt
    int captures = 0, humanCaptures = 0, rescues = 0;  // (the bots captured, the human captured, the human freed by a bot)
    bool humanCaptured = false;
    // The partner's hero: the other one of this map's Max and Passos (an avatar slot hash; 0 not known yet), whether
    // that is Max, and how often the map's data was read for it.
    uint32_t coopLook = 0;
    bool coopLookMax = false;
    int coopLookTries = 0;
    unsigned long coopLookAt = 0;
};
