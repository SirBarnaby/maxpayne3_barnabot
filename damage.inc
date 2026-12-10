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
const float kHelmetKeeps = 0.3f;  // of that extra, what a head hit still costs a bot wearing a helmet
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
        // (The mode script gives a fighter that has just come into the map a player's 200 once it holds a weapon: the
        // bot's body gets its 300 back, no hit taken. Seen on the PC 12-01 and 12-03.)
        if (bone < 0 && health == kPlayerHealth && member.bodySince && now - member.bodySince < kSpawnHealMs && !LabOption("halfhealth")) {
            Call(thread, kSetPedHealth, handle, kFullHealth, 0);
            d.health = kFullHealth;
            ++g.dm.spawnHeals;
            return false;
        }
        const bool head = IsHeadBone(bone);
        int extra = 0;
        if (head && health > kHealthNone && !LabOption("noheadextra")) {
            const float times = member.tk.items & kItemHelmet ? kHeadExtra * kHelmetKeeps : kHeadExtra;
            extra = std::min((int)((float)lost * times + 0.5f), health - kHealthNone);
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

// The dead screen's hit marks. The game keeps a record of the shots that hit each player (exe 0xC30960 writes one:
// victim, shooter, damage, the part of the body, place, bullets, weapon, time, flags), and the dead screen draws a
// mark on its figure for each shot of the player's last life (the spectator script: DEATHRECORD_GET_NUM_SHOTS and
// UI_ADD_MP_HITMARK). The game writes a shot only when both bodies are players' (exe 0xC30D90 asks each body whether
// it is a player's), so a bot's hits never reached it and the screen stayed empty (owner 2026-12-05). A bot's hit on
// the human is written the same way here. (Lab word norecord: not; hitmarkdrill: every hit of the human's n-th life
// is written as part n, to learn the game's numbering from the pictures that deathshot takes of the dead screen.)
const uint32_t kAddShot = 0x830960;  // cdecl (victim, shooter, damage, part, const float place[3], bullets, weapon, time, flags)
const char kAddShotBytes[] = "55 8B EC 83 E4 F0 51 83 7D 0C 00 53 8B 5D 08 56 57 0F 85 08 01 00 00 80 BB ?? ?? ??";
const uint32_t kGameClock = 0x146C454;  // the game's own clock in ms, as its shot records take it (read only)
const uint32_t kRecordDamagedByPed = 0xEA58F6FB, kRecordClearDamageEntity = 0xBDB4D36B, kSlotToPlayerNumber = 0x18E183E8;
// Where the dead screen's figure marks a hit is the hit's own place in the world: the game's damage code hands its
// record the bullet's hit point (exe 0x63A360 and 0x6788A9 call the record's writer 0xC30D90 with it), and the record
// keeps it in eighths of a metre (0xC30AC0). Its part number is 1 at both of the game's own calls. The plugin handed
// it the body's own place for every hit until 2026-12-09, so every mark sat on the same spot of the right hip
// (owner: "It shows only right leg damage, and always in the same spot"). Now: the hit bone's place, a few centimetres
// either way as bullets land, or the chest when the game names no bone.
const int kRecordPartGame = 1;
const float kRecordChestUp = 0.35f, kRecordScatter = 0.06f;
const unsigned long kDeathShotMs = 2500, kDeathShotMenuMs = 400;

// (Lab word hitmarkdrill: life n of the human gets part n, from 0, or from 7 or 14 with hitmarkfrom7 / hitmarkfrom14,
// and deathshot pictures each. r392c: the dead screen draws every mark on the right hip whatever place it is given
// (the world's, the body's own, turned to the body), so the part must be what places it.)
int RecordPart() {
    if (!LabOption("hitmarkdrill")) return kRecordPartGame;
    const int from = LabOption("hitmarkfrom14") ? 14 : LabOption("hitmarkfrom7") ? 7 : 0;
    return (from + g.dm.humanDeaths) % 21;
}

Spot RecordPlace(void* thread, uint32_t player, int bone) {
    const Spot body = Where(thread, player);
    Spot at{body.x, body.y, body.z + kRecordChestUp};
    if (bone >= 0) {
        const CommandResult hit = Call(thread, kGetPedBoneCoords, player, bone, 0.0f, 0.0f, 0.0f);
        if (hit.ok && std::isfinite(hit.Float(0)) && Between(Spot{hit.Float(0), hit.Float(1), hit.Float(2)}, body) < 1.5f) at = Spot{hit.Float(0), hit.Float(1), hit.Float(2)};
    }
    const auto scatter = [] { return ((float)Dice(1001) / 1000.0f - 0.5f) * 2.0f * kRecordScatter; };
    return Spot{at.x + scatter(), at.y + scatter(), at.z + scatter()};
}

void DeathRecordHit(void* thread, uint32_t player, int lost, int bone) {
    if (LabOption("norecord")) return;
    uint32_t shooter = kSlots;
    for (int i = 0; i < g.count && shooter == kSlots; ++i) {
        const uint32_t body = BridgeSlotHandle(g.members[i].slot);
        if (body && Call(thread, kRecordDamagedByPed, player, body, 0).Bool()) shooter = g.members[i].slot;
    }
    Call(thread, kRecordClearDamageEntity, player);
    const Member* bot = MemberIn(shooter);
    typedef void(__cdecl * AddShotFn)(uint32_t, uint32_t, float, int, const float*, int, uint32_t, uint32_t, int);
    const uint8_t* add = CheckedCode(kAddShot, kAddShotBytes);
    uint32_t clock = 0;
    if (!bot || !add || !ReadMemory(add - kAddShot + kGameClock, &clock)) {
        if (++g.dm.unrecorded <= 3) Log("squad: the human's hit (%d) is not in the game's record: %s", lost, !bot ? "no bot did it" : "the game's code is not as researched");
        return;
    }
    const CommandResult number = Call(thread, kSlotToPlayerNumber, 0u);
    const uint32_t victim = number.ok && number.Int() >= 0 && number.Int() < 32 ? (uint32_t)number.Int() : 0;
    Spot at = RecordPlace(thread, player, bone);
    // (Lab word hitmarkab, r390c: with the hit's world place the marks still bunch on the right hip. Each life of the
    // human gets one way of giving the place, and deathshot pictures each: 0 the world's place, 1 from the body's own
    // place on the world's axes, 2 the same turned to the body's heading (x right, y ahead).)
    const int way = LabOption("hitmarkab") ? g.dm.humanDeaths % 3 : 0;
    const Spot body = Where(thread, player);
    if (way > 0) {
        const float dx = at.x - body.x, dy = at.y - body.y, dz = at.z - body.z;
        if (way == 1) {
            at = Spot{dx, dy, dz};
        } else {
            const float h = Call(thread, kGetPedHeading, player).Float() * 0.0174533f, c = std::cos(h), n = std::sin(h);
            at = Spot{dx * c + dy * n, -dx * n + dy * c, dz};
        }
    }
    alignas(16) float place[4] = {at.x, at.y, at.z, 0.0f};
    const int part = RecordPart();
    ((AddShotFn)add)(victim, shooter, (float)lost, part, place, 1, bot->weapon ? bot->weapon->hash : 0, clock, 0);
    if (++g.dm.recorded <= 3 || LabOption("hitmarkdrill") || LabOption("hitmarkab")) {
        Log("squad: %s's hit on the human (%d, part %d, bone %d, place (%.2f, %.2f, %.2f) given the %s way, body at (%.1f, %.1f, %.1f)) is in the game's record (player number %u)",
            bot->name, lost, part, bone, at.x, at.y, at.z, way == 0 ? "world's" : way == 1 ? "body's" : "body-turned", body.x, body.y, body.z, (unsigned)victim);
    }
}

// A lab request file next to the plugin, for the loader: `text` written into it, or the file taken away (nullptr).
// Only in a game the lab started: MP3Kex.shot (a picture: LabShot) and MP3Kex.film (footage: spectate.inc).
void LabRequest(const wchar_t* file, const char* text) {
    if (!LabGame()) return;
    wchar_t path[260];
    LogicFile(file, path);
    if (!text) {
        _wremove(path);
        return;
    }
    if (FILE* f = _wfopen(path, L"wb")) {
        fputs(text, f);
        fclose(f);
    }
}

bool ShowcaseMenuUp(void* thread, unsigned long now);  // (cover.inc)

// A lab picture (the plugin's own picture file, MP3Kex.shot: frameshot.cpp takes it at the next frame). Only lab words
// in a game the lab started call this (deathshot here, coverdrill in cover.inc); never in the owner's game.
void LabShot(const char* name) { LabRequest(L"MP3Kex.shot", name); }

// The human's hits, for the game's record; lab word dmglog: also their log and the human's top speed.
void DamageWatchHuman(void* thread, uint32_t player, unsigned long now) {
    if (!player) return;
    const bool log = LabOption("dmglog");
    const int health = Call(thread, kGetPedHealth, player).Int();
    if (!g.dm.humanHealth && log) {
        Log("squad: dmglog: the human's body: health %d of %d, armour %d", health, Call(thread, kGetPedMaxHealth, player).Int(), Call(thread, kGetPedArmour, player).Int());
    }
    if (g.dm.humanHealth && health < g.dm.humanHealth) {
        const int bone = LastDamageBone(thread, player);
        if (log) {
            Log("squad: dmglog: the human lost %d (%s, bone %d), health %d -> %d, armour %d", g.dm.humanHealth - health, IsHeadBone(bone) ? "HEAD" : "body", bone,
                g.dm.humanHealth, health, Call(thread, kGetPedArmour, player).Int());
        }
        DeathRecordHit(thread, player, g.dm.humanHealth - health, bone);
        if (health <= kHealthNone || Call(thread, kIsPedDead, player).Bool()) {
            ++g.dm.humanDeaths;
            if (LabOption("deathshot") && LabGame()) g.dm.deathShotAt = now + kDeathShotMs;
        }
    }
    if (g.dm.burstShotAt && now >= g.dm.burstShotAt) {
        // (Lab: the HUD a moment after a bot's Burst went through the game, to see the game's "used" message.)
        g.dm.burstShotAt = 0;
        char name[16];
        snprintf(name, sizeof name, "burst%02d", ++g.dm.burstShots);
        LabShot(name);
    }
    if (g.dm.deathShotAt && now >= g.dm.deathShotAt) {
        // (Lab: a picture of the dead screen, by the plugin's own picture file; never in the owner's game. r394c: the
        // game's pause menu covered both pictures, so the picture waits while Esc closes it.)
        if (ShowcaseMenuUp(thread, now)) {
            g.dm.deathShotAt = now + kDeathShotMenuMs;
        } else {
            g.dm.deathShotAt = 0;
            char name[16];
            snprintf(name, sizeof name, "death%02d", g.dm.humanDeaths);
            LabShot(name);
        }
    }
    g.dm.humanHealth = health;
    if (!log) return;
    const float speed = Call(thread, kGetPedSpeed, player).Float();
    if (speed > g.dm.humanTop) g.dm.humanTop = speed;
    if (now - g.dm.speedAt >= 10000) {
        if (g.dm.speedAt) Log("squad: dmglog: the human's top speed in the last 10 s: %.2f m/s", g.dm.humanTop);
        g.dm.speedAt = now;
        g.dm.humanTop = 0;
    }
}
