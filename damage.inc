// Max Payne 3 KEX: how bots take damage (included by squad.cpp before Think).
//
// A bot's body is one of the game's AI people, not a player, and the game kills those with one hit to the head (its
// "critical hit"): a single revolver round dropped a full-health bot, which no player suffers. Bots' bodies are told
// not to suffer critical hits, and a hit to the head is made to cost what it costs a player: the game's own damage
// once more, times kHeadExtra. Every loss of health is also kept for the bot's own judgement: how much it lost in the
// last seconds (being hit a lot changes how it fights: mind.inc).
// Lab words: crits (the game's critical hits stay on), dmglog (every hit to a bot or the human: amount, the part of
// the body, health and armour; the human's top speed), noheadextra.

const uint32_t kSetPedSuffersCriticalHits = 0x6F6FC7E6;  // (body, yes/no)
const uint32_t kGetPedLastDamageBone = 0xAB933841;       // (body, &bone) -> yes/no
const uint32_t kClearPedLastDamageBone = 0x56CB715E;     // (body)
const uint32_t kGetPedMaxHealth = 0xA45B6C8D;            // (body)
const uint32_t kSetPedMaxHealth = 0x5533F60B;            // (body, health)
const uint32_t kGetPedBoneCoords = 0x4579CAB1;           // (body, bone, x, y, z) -> place
const uint32_t kApplyDamageToPed = 0x4DC27FCF;           // (body, amount, yes/no)
// The game's number for the head's bone, as the damage bone reads it: measured in a 15-bot match (356 hits), the
// highest bone hit by far (0.55 m above the body's place on average; the next ones, the shoulders, 0.37 m), hit in
// about one hit of six.
const int kHeadBones[] = {65488};
// A player hit in the head loses this much more than the game's plain damage (the multiplayer rule: a head hit hurts
// more, a helmet takes some of that away; a single round from most guns does not kill a healthy player).
const float kHeadExtra = 0.8f;
const unsigned long kHurtWindowMs = 3000;
const int kPlayerHealth = 200;
const unsigned long kSpawnHealMs = 10000;  // how far back "lost a lot lately" looks

bool IsHeadBone(int bone) {
    for (const int head : kHeadBones) {
        if (bone == head) return true;
    }
    return false;
}

// The part of the body the body's last damage hit, or -1 when the game does not say.
int LastDamageBone(void* thread, uint32_t handle) {
    uint32_t* cell = nullptr;
    const uint32_t address = ScriptCell(0xFFFFFFFFu, &cell);
    if (!address || !cell) return -1;
    if (!Call(thread, kGetPedLastDamageBone, handle, address).Bool()) return -1;
    const int bone = (int)*cell;
    Call(thread, kClearPedLastDamageBone, handle);
    return bone;
}

// A player's body has 200 health and goes down at 0; one of the game's AI people goes down at 100 (it is "injured"
// there and dies). So a bot's body gets 300: the same 200 to lose as a player (seen on the PC 12-01: the human went
// from 200 to 0, the bots from 200 to 100 with half the hits).
void DamageNewBody(void* thread, Member& member, uint32_t handle) {
    if (!LabOption("crits")) Call(thread, kSetPedSuffersCriticalHits, handle, 0);
    if (!LabOption("halfhealth") && Call(thread, kGetPedMaxHealth, handle).Int() < kFullHealth) {
        Call(thread, kSetPedMaxHealth, handle, kFullHealth);
        Call(thread, kSetPedHealth, handle, kFullHealth, 0);
    }
    member.dm = Damage{};
    member.dm.health = Call(thread, kGetPedHealth, handle).Int();
    if (LabOption("dmglog") && g.dm.bodiesLogged < 3) {
        ++g.dm.bodiesLogged;
        Log("squad: dmglog: %s's new body: health %d of %d, armour %d", member.name, member.dm.health, Call(thread, kGetPedMaxHealth, handle).Int(),
            Call(thread, kGetPedArmour, handle).Int());
    }
}

// Each tick for a living bot: what it lost since the last look. True when it lost some.
bool DamageWatch(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Damage& d = member.dm;
    const int health = Call(thread, kGetPedHealth, handle).Int();
    if (d.health && health < d.health) {
        int lost = d.health - health;
        const int bone = LastDamageBone(thread, handle);
        // (The mode script gives a fighter that has just come into the map a player's 200: the bot's body gets its
        // 300 back, no hit taken. Seen on the PC 12-01.)
        if (bone < 0 && health == kPlayerHealth && member.bodySince && now - member.bodySince < kSpawnHealMs && !LabOption("halfhealth")) {
            Call(thread, kSetPedHealth, handle, kFullHealth, 0);
            d.health = kFullHealth;
            ++g.dm.spawnHeals;
            d.spawnHealAt = now;
            return false;
        }
        const bool head = IsHeadBone(bone);
        int extra = 0;
        if (head && health > kHealthNone && !LabOption("noheadextra")) {
            extra = std::min((int)((float)lost * kHeadExtra + 0.5f), health - kHealthNone);
            if (extra > 0) {
                Call(thread, kApplyDamageToPed, handle, extra, 0);
                ++g.dm.headExtras;
            }
        }
        lost += extra;
        if (head) ++g.dm.headHits;
        ++g.dm.hits;
        g.dm.lost += lost;
        // (The last few seconds of losses, for the bot's judgement.)
        d.recent[d.recentNext % kRecentHits] = {now, lost};
        ++d.recentNext;
        d.hitAt = now;
        if (LabOption("dmglog")) {
            // (How high the hit bone sits above the body's place, to learn which of the game's bone numbers is the head.)
            const Spot at = Where(thread, handle);
            const CommandResult boneAt = bone >= 0 ? Call(thread, kGetPedBoneCoords, handle, bone, 0.0f, 0.0f, 0.0f) : CommandResult{};
            Log("squad: dmglog: %s lost %d (%s, bone %d at %+.2f m%s), health %d -> %d, armour %d", member.name, lost, head ? "HEAD" : "body", bone,
                bone >= 0 && boneAt.ok ? boneAt.Float(2) - at.z : 0.0f, extra ? ", head extra given" : "", d.health, health - extra,
                Call(thread, kGetPedArmour, handle).Int());
        }
        d.health = health - extra;
        return true;
    }
    d.health = health;
    return false;
}

// Health lost in the last kHurtWindowMs.
int RecentLoss(const Member& member, unsigned long now) {
    int lost = 0;
    for (const auto& hit : member.dm.recent) {
        if (hit.at && now - hit.at <= kHurtWindowMs) lost += hit.amount;
    }
    return lost;
}

// Lab word dmglog: the human's hits and top speed, the same way.
void DamageWatchHuman(void* thread, uint32_t player, unsigned long now) {
    if (!player || !LabOption("dmglog")) return;
    const int health = Call(thread, kGetPedHealth, player).Int();
    if (!g.dm.humanHealth) {
        Log("squad: dmglog: the human's body: health %d of %d, armour %d", health, Call(thread, kGetPedMaxHealth, player).Int(), Call(thread, kGetPedArmour, player).Int());
    }
    if (g.dm.humanHealth && health < g.dm.humanHealth) {
        const int bone = LastDamageBone(thread, player);
        Log("squad: dmglog: the human lost %d (%s, bone %d), health %d -> %d, armour %d", g.dm.humanHealth - health, IsHeadBone(bone) ? "HEAD" : "body", bone,
            g.dm.humanHealth, health, Call(thread, kGetPedArmour, player).Int());
    }
    g.dm.humanHealth = health;
    const float speed = Call(thread, kGetPedSpeed, player).Float();
    if (speed > g.dm.humanTop) g.dm.humanTop = speed;
    if (now - g.dm.speedAt >= 10000) {
        if (g.dm.speedAt) Log("squad: dmglog: the human's top speed in the last 10 s: %.2f m/s", g.dm.humanTop);
        g.dm.speedAt = now;
        g.dm.humanTop = 0;
    }
}
