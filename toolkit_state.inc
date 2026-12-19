// Max Payne 3 KEX, squad.cpp: what a bot has of the player's toolkit (toolkit.inc), kept per bot and per match.
// Included inside squad.cpp's own namespace, before Member and Squad.

// Bursts, the game's multiplayer streaks. The game keeps a Burst per network player (its record hangs off the
// player's body), so bots, which are not network players, get the same ones made here. Grounded is left out: it
// works on the game's own radar and ticker, which bots do not use.
enum class Burst : int { None = -1, BulletTime, Paranoia, Sneaky, BigDog, TriggerHappy, Intuition, WeaponDealer, DoubleDealer, FreshBlood, Unstoppable, Count };
const int kBurstKinds = (int)Burst::Count;

// Grenades besides the frag (kGrenade); the flash grenade is what Run and Stun's stunners carry holstered.
const uint32_t kFlashGrenade = 0xB5028882, kFireGrenade = 0x169E41B2, kSmokeGrenade = 0x89957454, kGasGrenade = 0x9EE23BF3, kBetty = 0x7F689A91;

// Items a player takes into a match besides the weapons, as a bot's bits (Kit::items); what each does is with
// kItems in toolkit.inc.
enum : uint32_t {
    kItemSutures = 1, kItemPills = 2, kItemWalkie = 4, kItemFirstAid = 8, kItemInjector = 16, kItemWatch = 32, kItemIdCard = 64, kItemListener = 128,
    kItemHelmet = 256, kItemGasMask = 512, kItemHollowPoints = 1024
};

// A bot's toolkit. Loadout and effects are for the present life; the adrenaline and the Burst it plays with stay
// for the match (a player keeps full segments through a death).
struct Kit {
    // What it carries (ToolkitGive).
    int weaponLevel = 1;           // its gun's own level, from how long the bot has had it
    uint32_t attachments = 0;      // the game's attachment numbers asked for on its gun, as bits
    uint32_t attachmentsOn = 0;    // ... those the game says it has
    bool dual = false;             // a second sidearm in the left hand (`left`), as a player's left loadout slot
    const struct Weapon* left = nullptr;  // that sidearm: the same as its gun, or another one-handed one (mixed)
    const struct Weapon* side = nullptr;  // the sidearm it carries along with a two-handed gun (switched to up close)
    int leftLevel = 1, sideLevel = 1;     // those weapons' own levels
    uint32_t leftAttachments = 0;  // attachments asked for on the left hand's gun
    uint32_t items = 0;            // kItem... bits
    int armour = 0;                // 0 none, 1 light, 2 medium, 3 heavy
    int weight = 1;                // 0 light, 1 medium, 2 heavy, 3 very heavy: how fast health comes back
    float regenRate = 11.0f;       // health a second, and after how long without damage
    unsigned long regenDelay = 6000;
    int sureBonus = 0;             // added to its skill's sure bursts, of 100
    float rangeTimes = 1.0f, burstTimes = 1.0f, pauseTimes = 1.0f;
    bool suppressed = false;       // its shots are heard from half as far
    const struct Weapon* ownWeapon = nullptr;  // its own gun while Trigger Happy lends it another
    const struct Weapon* longGun = nullptr;    // its sniper rifle while it fights up close with its sidearm (ToolkitSideSwap)
    unsigned long sideSince = 0;               // ... since when
    // Bursts (ToolkitBurst).
    Burst burst = Burst::None;     // the one it plays with, and how many of its three levels it has
    int burstLevels = 0;
    float adrenaline = 0;          // segments, 0 to 3
    Burst active = Burst::None;    // the one running now, its level, and until when
    int activeLevel = 0;
    unsigned long activeUntil = 0, lastBurstAt = 0, noTargetSince = 0;
    bool btOnHuman = false;  // its running Bullet Time has had the human in its sight (the slow motion was played once)
    // What others' Bursts (and the human's bullet time) do to it, until then.
    unsigned long slowUntil = 0, paranoidUntil = 0, sneakyUntil = 0, intuitionUntil = 0, dealerUntil = 0, sureUntil = 0;
    bool slowRate = false;         // its trigger is the slowed one now
    bool happyGun = false, happyRounds = false;  // Trigger Happy: the lent gun, or armour-piercing rounds on its own
    bool stripped = false;         // someone's Weapon Double-Dealer took its attachments for this life
    // A roll out of the line of fire (ToolkitRoll), and the look at how far it got.
    unsigned long rollAt = 0, rollCheckAt = 0;
    unsigned long killRollDue = 0;    // a roll owed after a kill (ToolkitKillRoll), off the line to where its opponent fell
    Spot killRollFrom;
    Spot rollFrom;
    bool rollByAnim = false;
    // A shootdodge (dive.inc): its step (DiveStep) and since when, which way (kDiveWays), at whom, the clip playing,
    // the flat way it flies, whether it is pushed, its shots and the rounds in its gun before, how long it lies.
    int diveStep = 0, diveWay = 0, diveShots = 0, diveAmmo = 0;
    unsigned long diveStepAt = 0, diveShotAt = 0, lastDiveAt = 0, diveDownMs = 0, diveLaunchMs = 0, diveCrashMs = 0, diveLyingMs = 0;
    uint32_t diveWhom = 0;
    Spot diveFrom;
    float divePeak = 0;  // dive2: the highest the body went over its start in the flight (m)
    float divePhase = -1;  // lab word divephase: the launch clip's phase as the game read it at the flight's last tick
    float diveX = 0, diveY = 0;
    bool divePushed = false;
    char diveClip[64] = "";
    int lastHealth = 0, drop = 0;  // its health at the last think, and how much it lost since the one before
    // A grab finisher (ToolkitGrapple).
    unsigned long grappleAt = 0, grappleCheckAt = 0;
    uint32_t grappleWhom = 0;
    int grappleFrom = 0;
    // Firing from a crouch (ToolkitCrouch).
    bool crouched = false;
    unsigned long crouchAskAt = 0;
    // Grenades: the kind it has this life; after the players' throw animation (ToolkitThrowAnim), when the bot takes
    // up its gun again to keep the opponent's head down from where it stands (until its hold ends), and whom at; when it
    // was last turned to its opponent to throw (ThrowGrenade).
    uint32_t grenade = 0;
    unsigned long throwShootAt = 0, throwTurnAt = 0;
    uint32_t throwShootWhom = 0;
    // Its voice (ToolkitSpeak) and a crouch taunt over a fallen opponent.
    const char* voice = nullptr;
    unsigned long voiceAt = 0, voiceCheckAt = 0, swearAt = 0;
    int duckTaunt = 0;
    unsigned long duckTauntAt = 0;
    // Cover the players' way (cover.inc): the pose its hiding place calls for (CoverPose), whether the clip is on, and a
    // blindfire burst over or round the cover: until when, its next shot, and when the next may start.
    int coverWanted = 0, coverPose = 0;
    unsigned long blindUntil = 0, blindShotAt = 0, blindNotBefore = 0;
    unsigned long coverSince = 0;  // when it settled into its pose (0: none)
    unsigned long blindEndedAt = 0;  // when its last blindfire burst ended
    bool blindYet = false;         // it has fired blind from this hiding place
    bool noEdge = false;           // its low cover goes on to both sides: no end to fire blind round (LowEdges)
    int coverStepped = 0;          // steps it has taken up to its cover's wall from this hiding place (CoverArrive)
};

// The animation dictionaries the plugin streams itself (toolkit.inc kAnimDicts): the story gunmen's dodges with a
// pistol or small gun and with a long gun (their rolls), and the multiplayer bodies' grenade throws.
// And the multiplayer bodies' own core and getup dictionaries, for the shootdodge (dive.inc).
// And the bodies' default core (its vault clips, for a pistol or a small gun: squad.cpp NavVault).
// And the players' own cover poses, hide, blindfire (cover.inc): the default set for a pistol or a small gun, the
// long guns' set.
enum AnimDict { kAnimPistolRoll, kAnimRifleRoll, kAnimThrow, kAnimPistolCore, kAnimRifleCore, kAnimPistolGetup, kAnimRifleGetup, kAnimDefaultCore,
                kAnimDefaultCover, kAnimRifleCover, kAnimDictCount };

// The toolkit's side of a match.
struct KitMatch {
    int aim = -1;                  // the match's aiming option: 0 soft lock, 1 free aim, 2 hardcore (-1 not read)
    bool grappleOff = false, crouchOff = false, speechOff = false;
    // Rolls, and of those looked at how many moved the bot: [0] by the game's dodge command (lab word taskdodge), [1] by
    // the gunmen's roll.
    int rolls = 0, killRolls = 0, rollsJudged[2] = {}, rollsMoved[2] = {};
    // The animation dictionaries (AnimDict): asked for until there or until the asks are over; the gunmen's roll is
    // given up for the match when it moves nobody (rollAnimOff).
    bool animReady[kAnimDictCount] = {};
    unsigned long animAskAt = 0;
    int animAsks = 0;
    bool animAsksOver = false, rollAnimOff = false;
    int animRolls = 0, throwsAnim = 0;
    // Shootdodges (dive.inc): how many, which ways; of those looked at how many moved the bot, [0] by the clip's own
    // movement, [1] pushed; of those that fired how many spent rounds, [0] by the game's fire command, [1] bullets.
    int dives = 0, diveWays[6] = {}, divesJudged[2] = {}, divesMoved[2] = {}, divesFired[2] = {}, divesSpent[2] = {}, diveShots = 0;
    float diveMetres = 0;
    bool divePush = false, diveOff = false, diveBullets = false;
    int divesStill = 0;  // dives in a row that went nowhere
    int divesTimed = 0;           // shootdodges timed from launch to their feet ...
    unsigned long diveTookMs = 0;  // ... and how long they took in all
    int divesUpHit = 0, divesUpNowhere = 0;  // bots up at once from the ground: hit as they lay there, or the dive went nowhere
    unsigned long lastDiveAt = 0, lastDiveTick = 0;
    // Grenades seen in flight (flight.inc): each kind's model, and how the thrown objects did.
    struct Model {
        uint32_t kind = 0, model = 0;
        bool ready = false;
    } models[6];
    int flights = 0, flightsJudged = 0, flightsFlew = 0, flightsLanded = 0, flightsShort = 0;
    float flightMetres = 0;
    bool flightOff = false, flightSaidNone = false;
    unsigned long lastFlightTick = 0, lastModelAsk = 0;
    int grapples = 0, grapplesHurt = 0, grapplesMissed = 0;
    int crouches = 0, crouchesSeen = 0;
    int voices = 0, voicesPlayed = 0, voiceVariant = 0, voiceTries = 0;
    bool voiceKnown = false;
    int bursts[kBurstKinds] = {};
    int gameBursts = 0;  // Bursts the mode script played too (BridgeUseStreak)
    // Cover the players' way (cover.inc): poses taken by kind (low left, low right, high left, high right), times the
    // pose waited for the body to turn, blindfire bursts and their bullets, climbs onto ledges with the players' clip.
    int coverPoses[4] = {}, coverTurns = 0, coverClipFailed = 0, blindfires = 0, blindShots = 0, blindByHolders = 0, climbClips = 0;
    int blindUnknown = 0;  // blindfires held back: the opponent not seen nor hit by lately (CoverHold)
    int blindNoEdge = 0;   // ... and at low cover that goes on to both sides (no end to fire round)
    int lowEdged = 0, lowNoEdge = 0;  // low poses taken at the wall's end; at a wall that goes on both ways
    int sideSwaps = 0;  // switches from a sniper rifle to the sidearm up close (brain.inc ToolkitSideSwap)
    int coverSteps = 0, coverNoWall = 0;  // steps up to the cover's wall, hiding places with no wall near (no pose)
    int coverSnaps = 0, coverDead = 0;                   // hiding places moved up to the wall that hides them as they were chosen (GoesToHide)
    int attachAsked = 0, attachTaken = 0, armourLogged = 0;
    int smokes = 0, duckTaunts = 0;
    int notLoaded[32] = {};        // per weapon of kWeapons: how often it was not loaded when a body was armed
    struct Cloud {
        Spot at;
        unsigned long until = 0;
    } clouds[6];                   // smoke a bot dropped: nobody sees through it until then
    struct Still {
        Spot at;
        unsigned long since = 0;
    } still[16];                   // where each player has stood since when (campers get gas)
    unsigned long lastLook = 0, humanDodgeUntil = 0;
    bool humanSlow = false;        // the human's bullet time was on at the last look
    unsigned long slowMotionUntil = 0;  // a bot's Bullet Time slows the human's game until then (0: it does not)
    int slowMotions = 0;
    bool filmSlow = false;         // ... for the lab's film (lab word btfilm: BulletTimeOnFilm)
    int filmSlows = 0;
    int dive2Logged = 0;
    bool nativeSlow = false;       // the slow motion is the game's own bullet time on the human (ACTIVATE_BULLET_TIME)
    int nativeSlows = 0;
    bool probesSet = false;        // the lab's probes were set up for this match
};
