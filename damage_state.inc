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
    unsigned long spawnHealAt = 0;  // when the mode script's player health was given back as the bot's own (the body is set up)
};
struct DamageMatch {
    int hits = 0, headHits = 0, headExtras = 0, lost = 0, spawnHeals = 0;
    int bodiesLogged = 0;
    int humanHealth = 0;
    float humanTop = 0;
    unsigned long speedAt = 0;
};
