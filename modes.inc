// Max Payne 3 KEX, batch 4: the modes (included by squad.cpp after brain.inc, before Think).
//
// - Hero looks: a bot that becomes Payne Killer's Max or Passos, or Run and Stun's first stunner, gets the look the
//   mode script only gives the player at this PC (SEV_MP_SETPLAYERMODEL_SLOTHASH runs for the local player only):
//   its living body is changed for one of the hero's avatar (BridgeSwapBody), and its own look comes back with its
//   next body once it is no hero any more.
// - Gang Wars' delivery round: each team's bag is carried to the one drop-off of the moment (the round the plugin did
//   not know so far: bots only fought in it); an opponent's bag picked up is the mode's interception.
// - Gang Wars' turf rounds (turf, total turf): the team's bots spread over the territories it wants, in turn, instead
//   of all going for the nearest one.
// - Last man standing rounds (Gang Wars' team rounds without respawns): a bot stays with a team mate, takes no duel
//   alone, its team pushes sooner when it has more alive, and the team's last one holds out at a strong place.
//
// Lab words: noherolook (no hero looks), nodefer (bridge: the step back to the lobby at once), lmslog.

// ---- Hero looks -------------------------------------------------------------------------------------------------

const uint32_t kSaciLook = 0x230A8922;        // Run and Stun's first stunner (the mode script's look for that player)
const uint32_t kNoTransition = 9;             // a special's transition step when none is under way
const int kHeroTries = 8;                     // tries, a second apart, before a body change is given up
const uint32_t kGetPedHeadingNow = 0xD8D707C6;

const char* HeroName(const Member& member, uint32_t look) {
    if (look == kSaciLook) return "the first stunner";
    if (g.md.coop) return g.md.coopLookMax ? "Max" : "Passos";
    const uint8_t* table = Specials();
    uint32_t first = 0;
    if (table && ReadMemory(table + 4 + kSpecialLook * 4, &first) && first == look) return "Max";
    (void)member;
    return "Passos";
}

// The hero look the bot should wear now: 0 when it is no hero (or the match gives no looks).
// (The mode script's change into a special is followed to its end, transition step 9, before the body is changed. For
// a bot the script's own change can stop short of that step, as it waits on things only the player at this PC does:
// then the look comes kHeroStepWaitMs after the bot was seen active as the special. In the owner's Payne Killer of
// 2026-12-05 no hero look was asked for at all.)
const unsigned long kHeroStepWaitMs = 3000;
uint32_t HeroWanted(Member& member, unsigned long now) {
    if (g.md.coop) return LabOption("noherolook") || LabOption("nolooks") ? 0 : g.md.coopLook;
    if (!g.deathmatch || LabOption("noherolook") || LabOption("nolooks")) return 0;
    if (g.payneKiller) {
        const uint8_t* table = Specials();
        for (int i = 0; table && i < kSpecialCount; ++i) {
            const uint8_t* entry = table + 4 + i * kSpecialWords * 4;
            uint32_t player = kSlots, state = 0, look = 0, step = 0;
            if (!ReadMemory(entry + kSpecialPlayer * 4, &player) || !ReadMemory(entry + kSpecialState * 4, &state) ||
                !ReadMemory(entry + kSpecialLook * 4, &look) || !ReadMemory(entry + kSpecialStep * 4, &step)) {
                return 0;
            }
            if (player != member.slot || state != kSpecialActive || look <= 0xFFFF) continue;
            if (!member.md.heroActiveSince) {
                member.md.heroActiveSince = now;
                Log("squad: %s is %s in the mode script's table (its change-over step %u)", member.name, i ? "Passos" : "Max", (unsigned)step);
            }
            // (Once the mode script's change into the special is over: it hides and moves the player before that.)
            if (step == kNoTransition || now - member.md.heroActiveSince >= kHeroStepWaitMs) return look;
            return 0;
        }
        member.md.heroActiveSince = 0;
        return 0;
    }
    if (g.runAndStun) {
        const uint8_t* table = BridgeGlobal(kSpecialsGlobal);
        uint32_t first = kSlots;
        if (table && ReadMemory(table + 4 + kSpecialPlayer * 4, &first) && first == member.slot && TeamOf(member.slot) == 1) return kSaciLook;
    }
    return 0;
}

void ModesHero(void* thread, Member& member, unsigned long now) {
    Modes& m = member.md;
    const bool swapping = BridgeSwapping(member.slot);
    const uint32_t want = member.step == Step::Fighting || swapping ? HeroWanted(member, now) : 0;
    if (want && want != m.heroHash) {
        m.heroHash = want, m.heroSwapped = false, m.heroTries = 0, m.heroTriedAt = 0;
        ++g.md.heroAsked;
        Log("squad: %s is %s now: the look the game gives that player is asked for", member.name, HeroName(member, want));
    }
    if (!want && m.heroHash && !swapping) {
        // No hero any more (it died, or a new round began): its own look from its next body on.
        const int number = (int)(&member - g.members);
        const uint32_t own = LookForBot(thread, member.slot, number, BotLookSide(), HumanModel(thread));
        if (m.heroSwapped) {
            BridgeSetBody(member.slot, own ? own : m.ownModel);
            ++g.md.heroBack;
        }
        Log("squad: %s is no hero any more: %s", member.name, m.heroSwapped ? "its own look comes back with its next body" : "its look had not been changed");
        m.heroHash = 0, m.heroSwapped = false, m.heroTries = 0, m.ownModel = 0;
        return;
    }
    if (!want || m.heroSwapped || member.step != Step::Fighting || m.heroTries >= kHeroTries || now - m.heroTriedAt < 1000) return;
    // Not in the middle of a shoot-out (the body is gone for a moment), unless it has waited a while.
    if (member.doing == Doing::Shooting && member.lastClear && m.heroTries < kHeroTries / 2) {
        m.heroTriedAt = now, ++m.heroTries;
        return;
    }
    m.heroTriedAt = now;
    ++m.heroTries;
    bool ready = false;
    const uint32_t model = LookHero(thread, member.slot, want, &ready);
    const char* why = nullptr;
    if (!model) {
        m.heroTries = kHeroTries;
        why = "the game has no avatar for it";
    } else if (ready) {
        const uint32_t handle = BridgeSlotHandle(member.slot);
        const Spot at = Where(thread, handle);
        const uint32_t before = (uint32_t)Call(thread, kGetPedModel, handle).Int();
        if (before == model) {
            // (It wears the hero's body already: a body change that ended while the hero was asked for again.)
            m.heroSwapped = true;
            if (g.md.coop) BridgeSetBody(member.slot, model);
            Log("squad: %s has %s's body already", member.name, HeroName(member, want));
            return;
        }
        if (BridgeSwapBody(thread, member.slot, model, at.x, at.y, at.z, Call(thread, kGetPedHeadingNow, handle).Float())) {
            m.heroSwapped = true;
            m.ownModel = before;
            ++g.md.heroSwaps;
            if (g.md.coop) BridgeSetBody(member.slot, model);  // (and every body after it: the partner stays that hero)
            Log("squad: %s's body is changed for %s's (model 0x%08X)", member.name, HeroName(member, want), (unsigned)model);
            return;
        }
        why = "its body could not be changed";
    } else {
        why = "the game has not loaded the look";
    }
    if (m.heroTries >= kHeroTries) {
        ++g.md.heroFailed;
        Log("squad: %s keeps its own look as %s: %s", member.name, HeroName(member, want), why);
    }
}

// ---- Gang Wars: delivery and turf -------------------------------------------------------------------------------

// Delivery: the drop-off of the moment is one of the round's territories (the mode script's list, global 5793, and
// which of them, global 5809; -1 between drop-offs); the bag each team carries is noted per team (global 5811).
const int kDeliveryDropGlobal = 5809, kDeliveryCarrierGlobal = 5811;

bool DeliveryDropOff(Spot* where, float* within) {
    const int drop = GlobalInt(kDeliveryDropGlobal, -1);
    const uint8_t* list = BridgeGlobal(kDropOffsGlobal);
    const uint8_t* table = BridgeGlobal(kTerritoriesGlobal);
    int32_t entries = 0, count = 0, index = -1, there = 0, node = -1;
    if (drop < 0 || !list || !table || !ReadMemory(list, &entries) || entries < 1 || entries > kTerritoryCount || drop >= entries || !ReadMemory(table, &count) ||
        count != kTerritoryCount || !ReadMemory(list + 4 + drop * 4, &index) || index < 0 || index >= kTerritoryCount) {
        return false;
    }
    const uint8_t* entry = table + 4 + index * kTerritoryBytes;
    Place place;
    if (!ReadMemory(entry + kTerritoryThere, &there) || there != 1 || !ReadMemory(entry + kTerritoryNode, &node) || !NodePlace(node, &place)) return false;
    const float radius = NodeRadius(node);
    *where = SpotOf(place);
    *within = radius > 2.0f * kDropOffEdge ? radius - kDropOffEdge : kDropOffEdge;
    return true;
}

// Delivery: true when the mode script has the bot down as its team's carrier (a bag on its back that it may hand in).
bool DeliveryCarrier(const Member& member, int team) {
    return team >= 0 && team <= 1 && GlobalInt(kDeliveryCarrierGlobal + 1 + team, -1) == (int)member.slot;
}

void DeliveryHandedIn() { ++g.md.deliveries; }

// Turf and total turf: of the territories the team wants (not its own, or opponents inside), sorted with the ones
// to defend first and then by how near the team is, each bot takes one in turn (one in three keeps hunting, as in
// TerritoryFor). -1 when there are fewer than two to share: TerritoryFor decides then.
// A territory once chosen is kept a while: the order of the near and the far ones swaps as the team's middle
// moves, and a bot went to and fro between two of them every few seconds (first Gang Wars test). A territory to
// defend still comes first.
const unsigned long kTurfKeepMs = 20000;

int TurfFor(void* thread, Member& member, int ordinal, int team, const Spot& here, Spot* where, float* within, unsigned long now) {
    const uint8_t* table = BridgeGlobal(kTerritoriesGlobal);
    int32_t count = 0;
    if (!table || !ReadMemory(table, &count) || count != kTerritoryCount || ordinal % 3 == 2) return -1;
    Spot middle{};
    int mates = 0;
    for (int i = 0; i < g.count; ++i) {
        const Member& mate = g.members[i];
        if (mate.step != Step::Fighting || TeamOf(mate.slot) != team) continue;
        middle.x += mate.at.x, middle.y += mate.at.y, middle.z += mate.at.z;
        ++mates;
    }
    if (mates) middle.x /= (float)mates, middle.y /= (float)mates, middle.z /= (float)mates;
    else middle = here;
    struct Want {
        int index;
        Spot at;
        float radius, distance;
        bool defend;
    } wants[kTerritoryCount];
    int n = 0;
    for (int i = 0; i < kTerritoryCount; ++i) {
        const uint8_t* entry = table + 4 + i * kTerritoryBytes;
        int32_t there = 0, node = -1, on = 0, owner = -1, inside[3] = {};
        uint32_t blip = 0;
        if (!ReadMemory(entry + kTerritoryThere, &there) || !ReadMemory(entry + kTerritoryNode, &node) || !ReadMemory(entry + kTerritoryOn, &on) ||
            !ReadMemory(entry + kTerritoryOwner, &owner) || !ReadMemory(entry + kTerritoryInside, &inside) || !ReadMemory(entry + kTerritoryBlip, &blip)) {
            return -1;
        }
        if (there != 1 || on != 1 || !blip || inside[0] != 2) continue;
        const bool defend = owner == team && inside[1 + (1 - team)] > 0;
        if (owner == team && !defend) continue;
        Place place;
        Spot spot;
        if (NodePlace(node, &place)) {
            spot = SpotOf(place);
        } else {
            CommandResult at = Call(thread, kGetBlipCoords, blip);
            spot = {at.Float(0), at.Float(1), at.Float(2)};
        }
        if (spot.x == 0.0f && spot.y == 0.0f) continue;
        wants[n++] = {i, spot, NodeRadius(node), Between(spot, middle), defend};
    }
    if (n < 2) return -1;
    // (A plain insertion sort: there are at most kTerritoryCount.)
    for (int i = 1; i < n; ++i) {
        for (int j = i; j > 0; --j) {
            const Want& a = wants[j - 1];
            const Want& b = wants[j];
            if (a.defend == b.defend ? a.distance <= b.distance : a.defend) break;
            const Want swap = wants[j - 1];
            wants[j - 1] = wants[j];
            wants[j] = swap;
        }
    }
    const int turn = ordinal - ordinal / 3;  // (the hunters are not counted)
    int chosen = turn % n;
    Modes& m = member.md;
    for (int i = 0; i < n; ++i) {
        if (wants[i].index != m.turf || now - m.turfSince >= kTurfKeepMs) continue;
        if (!wants[0].defend || wants[i].defend) chosen = i;  // (kept, unless another one is to be defended)
        break;
    }
    const Want& pick = wants[chosen];
    if (pick.index != m.turf) m.turf = pick.index, m.turfSince = now;
    *where = pick.at;
    *within = turn >= kTerritoryCrowd * n ? pick.radius + kTerritoryRing : pick.radius > 2.0f ? pick.radius * 0.5f : kTerritoryHold;
    if (member.modeGoal != pick.index && chosen != 0) ++g.md.turfSpread;
    return pick.index;
}

// ---- Last man standing ------------------------------------------------------------------------------------------

// Counted every second: is this a round without respawns, and who is alive on each team.
void ModesCount(unsigned long now) {
    if (now - g.md.countedAt < 1000) return;
    g.md.countedAt = now;
    const int mission = g.deathmatch ? -1 : GlobalInt(kMissionGlobal + kMissionKind / 4, -1);
    const bool lms = (mission == kMissionTeamLms || mission == kMissionFinaleLms) && !LabOption("nolms");
    int alive[2] = {};
    for (uint32_t slot = 0; lms && slot < kSlots; ++slot) {
        SlotInfo info;
        if (BridgeSlot(slot, &info) && info.active && info.joinState == 0 && info.alive && info.team >= 0 && info.team <= 1) ++alive[info.team];
    }
    if (lms && !g.md.lms) {
        ++g.md.lmsRounds;
        Log("squad: a last man standing round: bots stay with a team mate, take no duel alone, push when they are more and hold out when last");
    }
    if (lms && (alive[0] != g.md.alive[0] || alive[1] != g.md.alive[1]) && (LabOption("lmslog") || g.md.lmsRounds <= 2)) {
        Log("squad: last man standing: team 0 has %d alive, team 1 has %d", alive[0], alive[1]);
    }
    g.md.lms = lms;
    g.md.alive[0] = alive[0], g.md.alive[1] = alive[1];
}

// What a round without respawns adds to a bot's advantage in a fight (brain.inc's Judge): its team's lead in
// fighters alive, and a duel without a team mate near is worth less.
float ModesStakes(const Member& member) {
    if (!g.md.lms) return 0;
    const int team = TeamOf(member.slot);
    if (team < 0 || team > 1) return 0;
    const float lead = 0.05f * (float)(g.md.alive[team] - g.md.alive[1 - team]);
    return std::min(0.2f, std::max(-0.2f, lead)) - (member.friendsNear == 0 ? 0.15f : 0.0f);
}

// The commander's gathered push (brain.inc): sooner, and with fewer bots, when the team has more alive.
bool ModesPushSooner(int team) {
    return g.md.lms && team >= 0 && team <= 1 && g.md.alive[team] >= g.md.alive[1 - team] + 2;
}

// Without an opponent in a round without respawns. The team's last one against two or more holds a strong place,
// crouched, its gun on where fights happen; the others stay with their nearest team mate (a bot or the human).
// True while it does one of these.
bool ModesIdle(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (!g.md.lms || g.learn || g.parade) return false;
    const int team = TeamOf(member.slot);
    if (team < 0 || team > 1) return false;
    Modes& m = member.md;
    bool failed = false;
    if (g.md.alive[team] == 1 && g.md.alive[1 - team] >= 2) {
        if (m.stand < 0 || now >= m.standUntil) {
            if (m.stand >= 0 && m.stand < g.br.strongCount && g.br.strong[m.stand].by == member.slot) g.br.strong[m.stand].claimedUntil = 0;
            m.stand = ChooseStrong(member, here, nullptr, 50.0f, true, now);
            if (m.stand < 0) return false;
            m.standUntil = now + 40000;
            Claim(member, m.stand, m.standUntil);
            ++g.md.lastStands;
            Log("squad: %s is its team's last one against %d: it holds out at a strong place", member.name, g.md.alive[1 - team]);
            BrainSay(member, "Just me left. Holding out.", true, now);
        }
        const Strong& place = g.br.strong[m.stand];
        if (!GoBrain(thread, member, handle, here, kGoalLastStand, "a strong place for its last stand", place.at, 2.0f, kSlots, now, &failed)) {
            if (failed) m.stand = -1, m.standUntil = now + 10000;
            return !failed;
        }
        Crouch(thread, member, handle);
        Spot hot{};
        if (HottestNear(here, 60.0f, &hot) || FightPlace(here, now, &hot)) AimAt(thread, member, handle, hot, now);
        return true;
    }
    // Its nearest team mate.
    Spot mate{};
    float nearest = 1e9f;
    for (int i = 0; i < g.count; ++i) {
        const Member& other = g.members[i];
        if (&other == &member || other.step != Step::Fighting || TeamOf(other.slot) != team) continue;
        const float apart = Between(other.at, here);
        if (apart < nearest) nearest = apart, mate = other.at;
    }
    if (g.player && TeamOf(0) == team && Living(thread, g.player)) {
        const Spot human = Where(thread, g.player);
        if (Between(human, here) < nearest) nearest = Between(human, here), mate = human;
    }
    if (nearest > 1e8f || nearest <= (member.doing == Doing::Goal && member.modeGoal == kGoalStick ? 5.0f : 12.0f)) return false;
    if (member.modeGoal != kGoalStick || now - m.stickAt >= 15000) {
        m.stickAt = now;
        ++g.md.sticks;
        if (LabOption("lmslog") || g.md.sticks <= 3) Log("squad: %s goes to its nearest team mate, %.0f m away (no respawns in this round)", member.name, nearest);
    }
    GoBrain(thread, member, handle, here, kGoalStick, "its nearest team mate", mate, 5.0f, kSlots, now, &failed);
    return !failed;
}

// ---- Dead Men Walking: the partner -----------------------------------------------------------------------------

// The co-op script's enemies are no players: it keeps them in a table of its own (global 3956: a count word, then
// rows of 43 words; word 0 the enemy's handle, word 35 its relationship group, word 41 set while it is in play), and
// the number of rows in use in global 12. Groups 3 and 4 are the gangs that hate the players; group 1 is an enemy
// that has given up, 6 and 7 are on the players' side.
const int kCoopEnemiesGlobal = 3956, kCoopEnemyCountGlobal = 12, kCoopEnemyWords = 43, kCoopEnemyGroup = 35, kCoopEnemyIn = 41, kCoopEnemyMost = 128;
const float kCoopSees = 50.0f;         // an enemy farther than this is not taken on
const float kCoopFromHuman = 45.0f;    // nor one this far from the human (the leash below keeps the partner with the human)
const float kCoopHiddenWithin = 20.0f; // an enemy out of sight only when this near
const float kCoopNear = 7.0f, kCoopNearGoing = 3.5f;  // with nothing to fight it keeps this near the human
const float kCoopBeside = 1.8f, kCoopBehind = 2.5f;
const int kCoopPartners = 1;  // (Dead Men Walking is for two players)
// The partner and the human hold together, as two players do: in a fight it stays within kCoopLeash of the human
// (an enemy farther off is left to come), and from beyond kCoopLeashBack it goes back to the human before it fights
// on. Hurt below kCoopFallBack it takes cover (the game's own cover task) or falls back to the human's side.
const float kCoopLeash = 12.0f, kCoopLeashBack = 18.0f;
const float kCoopFallBack = 0.5f;
const float kCoopHoldWithin = 2.0f;  // this near its place at the leash's end it holds there, gun on the enemy

struct CoopFoeSeen {
    uint32_t handle = 0;
    Spot at{};
    float distance = 0;
    bool clear = false;
};

bool IsCoopFoe(int group) { return group == 3 || group == 4; }

// The update's Dead Men Walking script (versus framework, payne_grit_startup) keeps its enemies in global 6134: ten
// rows of 16 words, the ped first, then "made" (1) and its state (2: in the fight; 1 and 3 are held for spawning
// and released). Every one of them is in relationship group 3 (sub_206D4).
const int kGritEnemiesGlobal = 6134, kGritEnemyWords = 16, kGritEnemyMade = 1, kGritEnemyState = 2, kGritEnemyFighting = 2, kGritEnemyMost = 10;

// The enemy in row `i` of the script's own table, or 0 (one that is not there, or not in the fight).
uint32_t CoopFoeAt(int i) {
    if (BridgeCoop()) {
        const int row = kCoopEnemiesGlobal + 1 + i * kCoopEnemyWords;
        const uint32_t foe = (uint32_t)GlobalInt(row, 0);
        return foe && GlobalInt(row + kCoopEnemyIn, 0) && IsCoopFoe(GlobalInt(row + kCoopEnemyGroup, -1)) ? foe : 0;
    }
    const int row = kGritEnemiesGlobal + 1 + i * kGritEnemyWords;
    const uint32_t foe = (uint32_t)GlobalInt(row, 0);
    return foe && GlobalInt(row + kGritEnemyMade, 0) && GlobalInt(row + kGritEnemyState, -1) == kGritEnemyFighting ? foe : 0;
}

int CoopFoeRows() {
    if (BridgeCoop()) return std::min(std::min(GlobalInt(kCoopEnemyCountGlobal, 0), GlobalInt(kCoopEnemiesGlobal, 0)), kCoopEnemyMost);
    return std::min(GlobalInt(kGritEnemiesGlobal, 0), kGritEnemyMost);
}

// The enemy to fight: one in sight before one out of sight, the nearer before the farther, and the one it fights
// already unless another is clearly nearer.
bool CoopFoe(void* thread, Member& member, uint32_t handle, const Spot& here, bool humanThere, const Spot& human, CoopFoeSeen* out) {
    const int count = CoopFoeRows();
    CoopFoeSeen best, current;
    bool haveBest = false, haveCurrent = false;
    int seen = 0;
    for (int i = 0; i < count; ++i) {
        const uint32_t foe = CoopFoeAt(i);
        if (!foe) continue;
        if (!Living(thread, foe) || Call(thread, kGetPedHealth, foe).Int() <= 0) continue;
        ++seen;
        const Spot at = Where(thread, foe);
        const float distance = Between(at, here);
        // (The one it fights already is followed a little farther.)
        if (distance > kCoopSees || (humanThere && Between(at, human) > kCoopFromHuman + (foe == member.md.coopFoe ? 10.0f : 0.0f))) continue;
        CoopFoeSeen one;
        one.handle = foe, one.at = at, one.distance = distance;
        one.clear = Call(thread, kHasPedClearLosToPed, handle, foe).Bool();
        if (!one.clear && distance > kCoopHiddenWithin) continue;
        if (foe == member.md.coopFoe) current = one, haveCurrent = true;
        if (!haveBest || (one.clear && !best.clear) || (one.clear == best.clear && distance < best.distance)) best = one, haveBest = true;
    }
    g.md.coopMostEnemies = std::max(g.md.coopMostEnemies, seen);
    if (haveCurrent && (current.clear || !best.clear) && current.distance <= best.distance * kKeepTargetTimes + kKeepTargetPlus) best = current;
    if (!haveBest) return false;
    *out = best;
    return true;
}

// With nothing to fight for a while, the log says where the mode's enemies are (how many live, the nearest and
// whether the partner sees it): a lull between waves, or enemies that hold back out of its reach.
void CoopQuietNote(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Modes& m = member.md;
    if (m.coopFoe || !m.coopQuietSince) m.coopQuietSince = now;
    if (now - m.coopQuietSince < 15000 || (m.coopQuietSaid && now - m.coopQuietSaid < 30000)) return;
    m.coopQuietSaid = now;
    int alive = 0;
    float nearest = 1e9f;
    bool nearestSeen = false;
    for (int i = 0, count = CoopFoeRows(); i < count; ++i) {
        const uint32_t foe = CoopFoeAt(i);
        if (!foe || !Living(thread, foe) || Call(thread, kGetPedHealth, foe).Int() <= 0) continue;
        ++alive;
        const float distance = Between(Where(thread, foe), here);
        if (distance < nearest) nearest = distance, nearestSeen = Call(thread, kHasPedClearLosToPed, handle, foe).Bool();
    }
    if (alive) {
        Log("squad: %s has had no enemy to take on for %lu s: %d live in the mode's table, the nearest %.0f m away (%s)", member.name,
            (now - m.coopQuietSince) / 1000, alive, nearest, nearestSeen ? "in sight" : "out of sight");
    } else {
        Log("squad: %s has had no enemy to take on for %lu s: none live in the mode's table (between waves)", member.name, (now - m.coopQuietSince) / 1000);
    }
}

// Its place with nothing to fight: beside the human and a little behind, each bot on its own side.
void CoopFollow(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& human, unsigned long now) {
    Modes& m = member.md;
    const float apart = Between(here, human);
    const bool going = member.doing == Doing::Goal && member.modeGoal == kGoalCoopHuman;
    if (apart <= (going ? kCoopNearGoing : kCoopNear)) {
        member.doing = Doing::Nothing;  // (there: it no longer counts as sent somewhere)
        // Its gun on where the human looks.
        const CommandResult ahead = Call(thread, kGetOffsetFromPed, g.player, 0.0f, 12.0f, 0.5f);
        AimAt(thread, member, handle, Spot{ahead.Float(0), ahead.Float(1), ahead.Float(2)}, now);
        return;
    }
    const CommandResult beside = Call(thread, kGetOffsetFromPed, g.player, member.slot % 2 ? kCoopBeside : -kCoopBeside, -kCoopBehind, 0.0f);
    Spot to{beside.Float(0), beside.Float(1), beside.Float(2)};
    if (!HasFloor(to)) to = human;
    if (!m.coopFollowAt || now - m.coopFollowAt >= 20000) {
        m.coopFollowAt = now;
        ++g.md.coopFollows;
    }
    GoBrain(thread, member, handle, here, kGoalCoopHuman, "its partner, the human", to, 2.0f, kSlots, now);
}

// Dead Men Walking's capture (the update's script): a player who goes down comes back held at a rescue place, hands
// bound, until the partner frees them there or the wave ends. Global 9955: a count word, then a row of 41 words per
// player slot; word 9 is 1 while the player is held (sub_1D847 sets it, the rescue and the wave's end clear it).
const int kGritPlayersGlobal = 9955, kGritPlayerWords = 41, kGritPlayerCaptured = 9;
const float kFreeWithin = 1.6f;            // at the captured one's side
const unsigned long kFreeTakesMs = 2000;   // as long as a player holds the button
const unsigned long kFreeAgainMs = 4000;   // (a rescue that did not take is tried again after this)

const uint32_t kFreezePedPosition = 0xA34E3DEA, kSetPedSyncPoint = 0x495AD422, kPedSetActionIntention = 0x6C7E6B6A;
const int kIntentionBound = 63, kIntentionFree = 62;  // (what the script asks of a captured local player, and after)

bool CoopCaptured(uint32_t slot) {
    if (BridgeCoop() || GlobalInt(kGritPlayersGlobal, 0) <= (int)slot) return false;
    return GlobalInt(kGritPlayersGlobal + 1 + (int)slot * kGritPlayerWords + kGritPlayerCaptured, 0) == 1;
}

// Before its turn in Think: a captured bot stands where the script holds it (no orders, nothing that would move it out
// of the rescue place). True while it is held.
bool CoopHeld(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Modes& m = member.md;
    if (!CoopCaptured(member.slot)) {
        if (m.capturedSince) Log("squad: %s is free again after %lu s", member.name, (now - m.capturedSince) / 1000);
        if (m.heldBody && m.heldBody == handle) {
            Call(thread, kFreezePedPosition, handle, 0);
            Call(thread, kPedSetActionIntention, handle, kIntentionFree, 0, 0.0f, 0.0f, 0.0f);
        }
        m.capturedSince = 0;
        m.heldBody = 0;
        return false;
    }
    if (!m.capturedSince) {
        m.capturedSince = now ? now : 1;
        ++g.md.captures;
        m.coopFoe = 0;
        Log("squad: %s is held captured at a rescue place; it waits for the human to free it", member.name);
    }
    // Held the way the script holds a captured player on that player's own computer: on its place (the spawn place
    // the script chose), kneeling with bound hands, and frozen there (the game's own fighting reflexes moved it off).
    if (m.heldBody != handle) {
        m.heldBody = handle;
        float at[3] = {}, heading = 0;
        if (!BridgeBackAt(member.slot, at, &heading) || (!at[0] && !at[1] && !at[2])) {
            const Spot here = Where(thread, handle);
            at[0] = here.x, at[1] = here.y, at[2] = here.z - 1.0f;
            heading = Call(thread, kGetPedHeading, handle).Float();
        }
        const float radians = heading * 0.0174533f;
        Call(thread, kSetPedSyncPoint, handle, at[0], at[1], at[2], heading);
        Call(thread, kPedSetActionIntention, handle, kIntentionBound, 0, std::sin(radians), std::cos(radians), 0.0f);
        Call(thread, kFreezePedPosition, handle, 1);
    }
    member.doing = Doing::Nothing;
    member.target = kSlots;
    member.standSince = member.stillSince = member.movedAt = now;
    member.standSpot = member.stillSpot = Where(thread, handle);
    return true;
}

// The human is held captured: the partner goes to the human's side and frees them. True while it is about that.
bool CoopFreeHuman(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Modes& m = member.md;
    const bool held = g.player && CoopCaptured(0);
    if (held != g.md.humanCaptured) {
        g.md.humanCaptured = held;
        if (held) ++g.md.humanCaptures;
        Log("squad: the human is %s", held ? "held captured at a rescue place" : "free");
    }
    if (!held || LabOption("norescue")) {
        m.freeingSince = 0;
        return false;
    }
    const Spot human = Where(thread, g.player);
    const float apart = Between(here, human);
    if (apart > kFreeWithin) {
        m.freeingSince = 0;
        GoBrain(thread, member, handle, here, kGoalCoopHuman, "the captured human, to free them", human, 1.0f, kSlots, now);
        return true;
    }
    member.doing = Doing::Nothing;
    if (!m.freeingSince) {
        m.freeingSince = now ? now : 1;
        Log("squad: %s is at the captured human's side (%.1f m) and frees them", member.name, apart);
        return true;
    }
    if (now - m.freeingSince < kFreeTakesMs) return true;
    if (BridgeCoopRescue(thread, member.slot, 0)) ++g.md.rescues;
    m.freeingSince = now + kFreeAgainMs - kFreeTakesMs;  // (the next try, should this one not take)
    return true;
}

// The bot's turn in a Dead Men Walking match (instead of the versus fight in Think): it frees the human when the human
// is held captured, fights the script's enemies near the human, and otherwise keeps with the human.
void CoopPartner(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Modes& m = member.md;
    member.target = kSlots;
    member.following = false;
    if (CoopFreeHuman(thread, member, handle, here, now)) return;
    const bool humanThere = g.player && Living(thread, g.player);
    const Spot human = humanThere ? Where(thread, g.player) : here;
    CoopFoeSeen foe;
    if (!CoopFoe(thread, member, handle, here, humanThere, human, &foe)) {
        CoopQuietNote(thread, member, handle, here, now);
        if (m.coopFoe) {
            m.coopFoe = 0;
            member.couldShootSince = 0;
            ToolkitStand(thread, member, handle);
        }
        if (humanThere) CoopFollow(thread, member, handle, here, human, now);
        else if (member.doing == Doing::Shooting || member.doing == Doing::ClosingIn) member.doing = Doing::Nothing;
        return;
    }
    if (foe.handle != m.coopFoe) {
        m.coopFoe = foe.handle;
        m.coopFoeSince = now;
        member.couldShootSince = 0;
        ++g.md.coopFights;
        Call(thread, kRegisterTarget, handle, foe.handle);
        if (g.md.coopFights <= 6 || LabOption("cooplog")) {
            Log("squad: %s takes on an enemy of the co-op match, %.0f m away (%s), %.0f m from the human", member.name, foe.distance,
                foe.clear ? "in sight" : "out of sight", humanThere ? Between(foe.at, human) : -1.0f);
        }
    }
    member.lastDistance = foe.distance;
    member.lastClear = foe.clear;
    // Hurt: into cover if the game finds some near it, else back to the human's side (it shoots again from there).
    if (humanThere && TakeCover(thread, member, handle, here, foe.handle, now)) {
        member.doing = Doing::Nothing;
        return;
    }
    const float fromHuman = humanThere ? Between(here, human) : 0.0f;
    const bool fallsBack = member.health && Well(member.health) < kCoopFallBack && fromHuman > kCoopNear;
    if (humanThere && (fromHuman > kCoopLeashBack || fallsBack)) {
        if (member.modeGoal != kGoalCoopHuman || member.doing != Doing::Goal) {
            if (fallsBack) ++g.md.coopFallBacks;
            else ++g.md.coopLeashBacks;
            if (g.md.coopFallBacks + g.md.coopLeashBacks <= 4 || LabOption("cooplog")) {
                Log("squad: %s goes back to the human (%.0f m away, health %d)%s", member.name, fromHuman, member.health,
                    fallsBack ? ": hurt, it falls back" : ": the two hold together");
            }
        }
        member.couldShootSince = 0;
        ToolkitStand(thread, member, handle);
        CoopFollow(thread, member, handle, here, human, now);
        return;
    }
    const float standsWithin = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
    // (An enemy chosen and no burst for a while: the log says why, once in a while.)
    if (!m.coopShotAt || m.coopFoeSince > m.coopShotAt) m.coopShotAt = std::max(m.coopShotAt, m.coopFoeSince);
    if (now - m.coopShotAt >= 15000 && (!m.coopStallSaid || now - m.coopStallSaid >= 30000)) {
        m.coopStallSaid = now;
        Log("squad: %s has an enemy %.0f m away (%s, health %d) but fired no burst for %lu s: its reach %.1f m, it is %s, could shoot for %lu ms, "
            "%.0f m from the human, %d fight(s) so far",
            member.name, foe.distance, foe.clear ? "in sight" : "out of sight", Call(thread, kGetPedHealth, foe.handle).Int(), (now - m.coopShotAt) / 1000,
            standsWithin + kShootSlack, DoingText(member), member.couldShootSince ? now - member.couldShootSince : 0UL, fromHuman, g.md.coopFights);
    }
    if (foe.clear && foe.distance <= standsWithin + kShootSlack) {
        if (!member.couldShootSince) member.couldShootSince = now;
        if (now - member.couldShootSince < ToolkitReactMs(member, false, now)) return;
        if (member.doing != Doing::Shooting || now - member.lastOrder >= ToolkitBurstMs(member) + ToolkitPauseMs(member, now)) {
            Call(thread, kAddAmmoToPed, handle, member.weapon->hash, kStartAmmo / 10, 0);
            SetFire(thread, member, handle, now);
            ToolkitCrouch(thread, member, handle, standsWithin, now);
            Call(thread, kTaskShootAtPed, handle, foe.handle, (int)ToolkitBurstMs(member), kFiringPattern, 1, 0, 0);
            member.lastOrder = member.burstAt = now;
            m.coopShotAt = now;
            ++g.md.coopShots;
        }
        member.doing = Doing::Shooting;
        return;
    }
    // Closer, but not away from the human: no farther than the leash's end on the way to the enemy. There it holds,
    // gun on the enemy, and an enemy beyond its reach is left to come.
    member.couldShootSince = 0;
    ToolkitStand(thread, member, handle);
    Spot to = foe.at;
    bool leashed = false;
    if (humanThere) {
        const float dx = foe.at.x - human.x, dy = foe.at.y - human.y;
        const float apart = std::sqrt(dx * dx + dy * dy);
        if (apart > kCoopLeash) {
            const Spot end{human.x + dx / apart * kCoopLeash, human.y + dy / apart * kCoopLeash, human.z};
            to = HasFloor(end) ? end : human;
            leashed = true;
        }
    }
    if (leashed && BetweenFlat(here, to) <= kCoopHoldWithin) {
        if (member.doing != Doing::Nothing || !m.coopHoldAt || now - m.coopHoldAt >= 20000) {
            m.coopHoldAt = now;
            if (++g.md.coopHolds <= 3 || LabOption("cooplog")) {
                Log("squad: %s holds its ground %.0f m from the human; the enemy %.0f m away is left to come", member.name, Between(here, human), foe.distance);
            }
        }
        member.doing = Doing::Nothing;
        AimAt(thread, member, handle, foe.at, now);
        return;
    }
    if (NoNavMesh()) {
        GoBrain(thread, member, handle, here, kGoalCoopFoe, "an enemy of the co-op match", to, leashed ? kCoopHoldWithin : std::max(4.0f, standsWithin * 0.6f), kSlots, now);
        return;
    }
    if (member.doing != Doing::ClosingIn || now - member.lastOrder >= kChaseAgainMs) {
        const float stopShort = leashed ? 0.5f : foe.clear ? member.weapon->stopShort * member.traits->stands : kStopShortBlocked;
        Call(thread, kTaskAttackMoveWhileAimingAtPed, handle, to.x, to.y, to.z, foe.handle, 1, stopShort, -1.0f, -1.0f, 3);
        member.lastOrder = now;
        member.moveSince = now;
    }
    member.doing = Doing::ClosingIn;
}

// Dead Men Walking's partner: the other hero of this map. The mode script dresses only the player at this PC
// (payne_grit_startup: GET_GRIT_AVATAR_SLOT_HASH says Max or Passos, then the ":model" of node 0 (Max) or 1 (Passos)
// of the map's grit data, stored query 301 on the match's startup entry, global 6133), so a bot partner kept the
// human's body with the other hero's voice (owner 2026-12-05). The same data is read here for the other node; the
// body is then changed the way Payne Killer's heroes are (ModesHero), and every later body is that hero too.
const int kGritStartupGlobal = 6133, kGritNoNodeGlobal = 2692, kGritHeroesQuery = 301;
const uint32_t kGetGritAvatarSlotHash = 0x4B8657FE, kLevelDataRunStoredQueryNode = 0xEE658568, kLevelDataGetHashFromNode = 0xA0DF848C;
const uint32_t kGritPassos = 0x764123CA;  // (GET_GRIT_AVATAR_SLOT_HASH's Passos; Max is 0x2E6C7CDC)
const int kCoopLookTries = 30;  // reads, a second apart, while the mode script has not chosen its startup entry yet

uint32_t CoopPartnerLook(void* thread, unsigned long now) {
    ModesMatch& d = g.md;
    if (d.coopLook || d.coopLookTries >= kCoopLookTries || (d.coopLookAt && now - d.coopLookAt < 1000)) return d.coopLook;
    d.coopLookAt = now;
    ++d.coopLookTries;
    const int startup = GlobalInt(kGritStartupGlobal, 0);
    if (startup == 0 || startup == GlobalInt(kGritNoNodeGlobal, 0)) {
        if (d.coopLookTries == kCoopLookTries) Log("squad: co-op: the map's hero data was never chosen by the mode script; the partner keeps the usual body");
        return 0;
    }
    // The human's hero (Max when the game does not say): the partner is the other one.
    const bool humanMax = (uint32_t)Call(thread, kGetGritAvatarSlotHash).Int() != kGritPassos;
    const int node = Call(thread, kLevelDataRunStoredQueryNode, startup, kGritHeroesQuery, humanMax ? 1 : 0, 0).Int();
    uint32_t* cell = nullptr;
    const uint32_t out = ScriptCell(0, &cell);
    const uint32_t key = ScriptText(":model");
    if (node == 0 || node == GlobalInt(kGritNoNodeGlobal, 0) || !out || !key) {
        d.coopLookTries = kCoopLookTries;
        Log("squad: co-op: the map's data has no %s to read (node %d); the partner keeps the usual body", humanMax ? "Passos" : "Max", node);
        return 0;
    }
    Call(thread, kLevelDataGetHashFromNode, out, key, node);
    d.coopLook = *cell;
    d.coopLookMax = !humanMax;
    Log("squad: co-op: the human is %s, so the partner is %s of this map (avatar 0x%08X)", humanMax ? "Max" : "Passos", humanMax ? "Passos" : "Max",
        (unsigned)d.coopLook);
    if (!d.coopLook) d.coopLookTries = kCoopLookTries;
    return d.coopLook;
}

// Each tick, before bots join: a co-op match takes one partner at most (Dead Men Walking is for two players), and none
// with the lab word "nocoop".
void ModesCoopCheck(unsigned long now) {
    (void)now;
    if (g.md.coop || !(BridgeCoop() || g.gameMode == kGameModeCoop)) return;
    g.md.coop = true;
    const int before = g.wanted;
    g.wanted = LabOption("nocoop") ? g.count : std::min(g.wanted, std::max(kCoopPartners, g.count));
    Log("squad: this is a Dead Men Walking match (co-op, %s): %d partner bot(s) for the human (%d were wanted); bots fight the mode's enemies",
        g.gameMode == kGameModeCoop ? "by the lobby's game mode" : "by its script's table", g.wanted, before);
}

// ---- Hooks from squad.cpp -------------------------------------------------------------------------------------

void ModesTick(void* thread, unsigned long now) {
    BridgeCoopMode(g.md.coop);
    if (g.md.coop) {
        CoopPartnerLook(thread, now);
        for (int i = 0; i < g.count; ++i) {
            BridgeCoopStep(thread, g.members[i].slot, now);
            ModesHero(thread, g.members[i], now);
        }
        return;
    }
    ModesCount(now);
    for (int i = 0; i < g.count; ++i) ModesHero(thread, g.members[i], now);
}

void ModesSummary() {
    const ModesMatch& d = g.md;
    Log("squad: modes in that match: hero looks %d asked, %d bodies changed, %d not possible, %d own looks back; %d delivery bag(s) handed in; "
        "%d turf choice(s) spread; %d last man standing round(s): %d time(s) to a team mate, %d last stand(s)",
        d.heroAsked, d.heroSwaps, d.heroFailed, d.heroBack, d.deliveries, d.turfSpread, d.lmsRounds, d.sticks, d.lastStands);
    if (d.coop) {
        Log("squad: co-op in that match: %d enemy fight(s) taken on, %d burst(s) fired, %d time(s) back to the human; most enemies in play at once %d; "
            "bots captured %d time(s), the human %d time(s), freed by a bot %d time(s); held its ground %d time(s), went back to the human from a fight "
            "%d time(s), fell back hurt %d time(s)",
            d.coopFights, d.coopShots, d.coopFollows, d.coopMostEnemies, d.captures, d.humanCaptures, d.rescues, d.coopHolds, d.coopLeashBacks,
            d.coopFallBacks);
    }
}
