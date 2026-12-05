// Max Payne 3 KEX: state of damage.inc (included by squad.cpp before Member).
const int kRecentHits = 8;
struct Damage {
    int health = 0;  // at the last look (0: not looked yet)
    struct Hit {
        unsigned long at = 0;
        int amount = 0;
    } recent[kRecentHits];
    int recentNext = 0;
    unsigned long hitAt = 0;  // the last hit
};
struct DamageMatch {
    int hits = 0, headHits = 0, headExtras = 0, lost = 0, spawnHeals = 0;
    int bodiesLogged = 0;
    int humanHealth = 0;
    float humanTop = 0;
    int recorded = 0, unrecorded = 0, humanDeaths = 0;  // bot hits on the human put in the game's death record (DeathRecordHit)
    unsigned long deathShotAt = 0;                      // lab word deathshot: when to take the dead screen's picture
    unsigned long burstShotAt = 0;                      // lab word burstshot: when to take a picture of the HUD after a bot's Burst
    int burstShots = 0;
    unsigned long speedAt = 0;
};
