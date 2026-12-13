// Max Payne 3 KEX, batch 3: the team brain (included by squad.cpp after toolkit.inc, right before Think). State in
// brain_state.inc.
//
// Three levels decide what a bot does, checked in this order: reflexes (cover, a roll, getting unstuck: Think and the
// toolkit), duty (the mode's goals and the commander's plays) and its own choice (how it takes a fight, where it goes).
// What is here:
//  - The fight judgement (BrainFight): when a bot comes upon an opponent it weighs one advantage number (health, how
//    well its weapon suits the range, friends and opponents near, height, cover, being unseen, a Burst in hand, the
//    objective, danger places) against its nerve (skill, persona, mood) and takes the fight one of six ways: commit,
//    hold an angle, flank, break off toward something useful, wait for a third party, or lie in wait. Decided once
//    per fight and held for a while; the reasons go to the log.
//  - Roles (from the fourth skill up, teamwork on): point, partner, support, flanker, anchor, overwatch. Anchor and
//    overwatch hold strong positions when nobody is about.
//  - Each team's commander (the two best skills): pin and flank, collapsing on a called contact, crossfire holds,
//    moving by bounds, gathering and hitting together (in Gang Wars on the territory it goes for), falling back in
//    pairs. The human is part of the plan: the first pair of its team backs its target and escorts it when it carries
//    a bag.
//  - Strong positions: places fights are won from, learned as bots and the human play, plus the walk map's high points
//    on a new map and the perches of the map's profile. Claimed, held for a while, left.
//  - The map's profile (a file per level in the "walk" folder): heat (where fights happen, fading over matches), the
//    strong positions, and hand-written lines ("hand perch x y z", "hand danger x y z reach", "hand route x y z").
//  - Team callouts in the team chat, after a decision is made and true to it.
//  - Match Me: the difficulty that follows the human's results (MP3Kex.matchme next to the plugin).
// Lab words: nojudge judgelog holdstill noroles noplays playlog nostrong noprofile nocallouts matchme.

const uint32_t kTaskAimGunAtCoord = 0xFBF44AD3;  // (body, x, y, z, ms, 0) (name hash; arguments as the game's other aim task)
const uint32_t kClearPedTasks = 0xDE3316AB;      // (body) the gentle one: the body finishes its step

int StepOf(const Member& member) { return (int)(member.skill - kSkills); }

bool Acts(const Member& member, Persona persona) {
    return PersonaOf(member) == persona;
}

// A match where teams play against each other (not Deathmatch, not Payne Killer's open season).
bool TeamGame(int team) {
    return team >= 0 && team <= 1 && !g.deathmatch && !(g.openSeason && team == 0);
}

bool RolesFor(const Member& member) {
    return !LabOption("noroles") && Teamwork(member) && StepOf(member) >= 3 && TeamGame(TeamOf(member.slot));
}

bool CarriesSniper(const Member& member) {
    return member.weapon && !strncmp(member.weapon->name, "SNIPER", 6);
}

// A sniper rifle up close (blind review 2, r393c: a bot killed with a heavy sniper rifle at 1 to 5 m after its melees
// and never put it away): a player switches to the sidearm, with the game's own switch (not at once), and back to the
// rifle once the fight is far again or over. No shot while the switch plays. Lab word nosideswap: it keeps the rifle.
const float kSideUpClose = 7.0f, kSideBackFrom = 16.0f;
const unsigned long kSideSwitchMs = 700, kSideBackAfterMs = 3000;
void SideSwitch(void* thread, Member& member, uint32_t handle, const Weapon* to, unsigned long now) {
    member.weapon = to;
    Call(thread, kSetCurrentPedWeapon, handle, to->hash, 0);
    Call(thread, kSetPedCombatRangeMax, handle, to->range);
    member.mi.reloadUntil = std::max(member.mi.reloadUntil, now + kSideSwitchMs);
    member.mi.magLeft = 0;  // (its magazine is the other gun's: MindRunFire fills it)
    member.tk.sideSince = now;
}
// A shotgun the other way (blind review 10, r410c: a bot with a shotgun took fights at 25 to 38 m and fired in 6 of
// 576 samples, four of its five deaths with no shot or one): the sidearm past the shotgun's reach, the shotgun again
// once the opponent is near or gone. Lab word keepshotgun: it keeps the shotgun.
const float kShotgunNearAgain = 10.0f;
// (Review 21, r515c: Rook went shotgun, pistol, shotgun, pistol in 6 s, 137.6 to 143.4, a switch's 700 ms without fire
// each time, under fire: the way back on a lost target and out again on the next sight had no rest. A player keeps
// the gun in hand a while: no switch either way within kSwapRestMs of the last, but for the shotgun again up close.
// Lab word oldswap: as before.)
const unsigned long kSwapRestMs = 6000;
bool CarriesShotgun(const Member& member) {
    return member.weapon && !strncmp(member.weapon->name, "SHOTGUN", 7);
}
void ToolkitSideSwap(void* thread, Member& member, uint32_t handle, uint32_t target, unsigned long now) {
    Kit& kit = member.tk;
    if (member.special || kit.happyGun || kit.ownWeapon || !kit.side || kit.diveStep != kDiveNone || kit.coverPose) return;
    if (!kit.longGun) {
        if (target == kSlots || !member.lastClear) return;
        const bool sniperClose = member.lastDistance <= kSideUpClose && CarriesSniper(member) && !LabOption("nosideswap");
        const bool shotgunFar = member.lastDistance > member.weapon->range && CarriesShotgun(member) && kit.side->range > member.weapon->range &&
                                !LabOption("keepshotgun");
        if (!sniperClose && !shotgunFar) return;
        if (shotgunFar && kit.sideSince && now - kit.sideSince < kSwapRestMs && !LabOption("oldswap")) return;
        kit.longGun = member.weapon;
        SideSwitch(thread, member, handle, kit.side, now);
        ++g.tk.sideSwaps;
        if (g.tk.sideSwaps <= 8 || LabOption("burstlog")) {
            Log("squad: %s switches to its sidearm %s %s (%.0f m)", member.name, kit.side->name, shotgunFar ? "past its shotgun's reach" : "up close",
                member.lastDistance);
        }
        SpecEvent(member, "switched to its sidearm");
        return;
    }
    const bool shotgun = !strncmp(kit.longGun->name, "SHOTGUN", 7);
    const bool back = target == kSlots || (shotgun ? member.lastDistance <= kShotgunNearAgain : member.lastDistance >= kSideBackFrom);
    if (!back || now - kit.sideSince < kSideBackAfterMs) return;
    if (target == kSlots && now - kit.sideSince < kSwapRestMs && !LabOption("oldswap")) return;
    SideSwitch(thread, member, handle, kit.longGun, now);
    kit.longGun = nullptr;
    SpecEvent(member, shotgun ? "switched back to its shotgun" : "switched back to its rifle");
}

// Where nobody plays in teams (Deathmatch, Payne Killer's open season) a sniper or a marksman keeps to the high, long
// places and an anchor to the strong ones near the fights, as an overwatch and an anchor do in a team: they no longer
// roam the map with a rifle meant for one place.
// And every match has its corridor holders, whatever the bots' kinds: about one bot in three (by player slot, so a
// match of seven has two) keeps to the strong places where the fighting is thickest (ChooseStrong weighs the heat for
// them), as an anchor, and keeps to cover there (CoverLover: it hides after any real hit and fires blind most). In a
// team game a bot that has a role of its team's already keeps that. The owner, 2026-12-05: "Often I see everyone running
// around. But each match should have SOME bots who try to hold the most contested corridors, and perhaps THEY could be the
// ones who use cover a bit more than others." Lab word noholders.
const uint32_t kHolderEvery = 3, kHolderSlot = 2;
bool CorridorHolder(const Member& member) {
    return !LabOption("noholders") && !member.special && member.slot % kHolderEvery == kHolderSlot && StepOf(member) >= 1;
}

Role FreeHoldRole(const Member& member) {
    if (LabOption("noroles") || StepOf(member) < 1) return Role::None;
    if (TeamGame(TeamOf(member.slot))) return CorridorHolder(member) && !RolesFor(member) ? Role::Anchor : Role::None;
    if (StepOf(member) >= 2 && (CarriesSniper(member) || Acts(member, Persona::Marksman))) return Role::Overwatch;
    if ((StepOf(member) >= 2 && Acts(member, Persona::Anchor)) || CorridorHolder(member)) return Role::Anchor;
    return Role::None;
}

// A bot that keeps to cover: a corridor holder, an anchor by kind or by its team's role.
bool CoverLover(const Member& member) {
    return CorridorHolder(member) || Acts(member, Persona::Anchor) || (member.br.role == Role::Anchor && RolesFor(member));
}

bool PlaysFor(const Member& member) {
    return !LabOption("noplays") && Teamwork(member) && StepOf(member) >= 4 && TeamGame(TeamOf(member.slot));
}

float HeadingTo(const Spot& from, const Spot& to) {
    return std::atan2(-(to.x - from.x), to.y - from.y) * 57.29578f;
}

float AngleOff(float a, float b) {
    float off = std::fabs(a - b);
    off = std::isfinite(off) ? std::fmod(off, 360.0f) : 0.0f;  // (no loop: a huge value would never come down)
    return off > 180.0f ? 360.0f - off : off;
}

// "north", "south-east high", ...: the way from one place to another, for the team chat.
const char* Compass(const Spot& from, const Spot& to, char* out, size_t size) {
    static const char* const kWays[] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    const float angle = std::atan2(to.x - from.x, to.y - from.y) * 57.29578f;  // 0 north (+y), 90 east (+x)
    const int way = (int)std::floor(((angle < 0 ? angle + 360.0f : angle) + 22.5f) / 45.0f) % 8;
    const float up = to.z - from.z;
    snprintf(out, size, "%s%s", kWays[way], up > 3.0f ? " high" : up < -3.0f ? " low" : "");
    return out;
}

// How a bot names an opponent in the team chat: a bot by its name, the human never by name.
const char* WhoIs(uint32_t slot) {
    const char* name = slot ? BridgeBotName(slot) : nullptr;
    return name ? name : "him";
}

// A line in the team chat. `urgent`: part of a play that needs both lines (the team's own pause is skipped).
const unsigned long kCalloutEveryMs = 10000, kTeamCalloutEveryMs = 3000;
void BrainSay(Member& member, const char* text, bool urgent, unsigned long now) {
    const int team = TeamOf(member.slot);
    if (!TeamGame(team) || LabOption("nocallouts") || !SettingsNow().chat) return;
    if (member.br.lastCallout && now - member.br.lastCallout < kCalloutEveryMs) return;
    BrainMatch::Commander& commander = g.br.team[team];
    if (!urgent && commander.lastCall && now - commander.lastCall < kTeamCalloutEveryMs) return;
    member.br.lastCallout = commander.lastCall = now ? now : 1;
    ++g.br.callouts;
    BanterCallout(member.slot, text, true, now);
}

// ---- Heat, strong positions and the map's profile -----------------------------------------------------------

const float kHeatCell = 8.0f, kHeatFades = 0.85f;
void HeatAdd(const Spot& at, float amount) {
    const int x = (int)std::floor(at.x / kHeatCell), y = (int)std::floor(at.y / kHeatCell);
    BrainMatch& b = g.br;
    b.profileChanged = true;
    int coolest = -1;
    for (int i = 0; i < b.heatCount; ++i) {
        if (b.heat[i].x == x && b.heat[i].y == y) {
            HeatCell& cell = b.heat[i];
            cell.z = (cell.z * cell.heat + at.z * amount) / (cell.heat + amount);  // (the floor the fighting is on)
            cell.heat += amount;
            return;
        }
        if (coolest < 0 || b.heat[i].heat < b.heat[coolest].heat) coolest = i;
    }
    if (b.heatCount < kHeatKept) coolest = b.heatCount++;
    else if (b.heat[coolest].heat >= amount) return;
    b.heat[coolest] = HeatCell{x, y, at.z, amount};
}

Spot HeatSpot(const HeatCell& cell) {
    return {((float)cell.x + 0.5f) * kHeatCell, ((float)cell.y + 0.5f) * kHeatCell, cell.z};
}

float HeatNear(const Spot& at) {
    const int x = (int)std::floor(at.x / kHeatCell), y = (int)std::floor(at.y / kHeatCell);
    for (int i = 0; i < g.br.heatCount; ++i) {
        if (g.br.heat[i].x == x && g.br.heat[i].y == y) return g.br.heat[i].heat;
    }
    return 0;
}

// A place where fighting tends to happen (heat, and the profile's favourite places), drawn by weight, not right here.
bool BrainHotPlace(const Spot& here, Spot* where) {
    if (LabOption("noprofile")) return false;
    float total = 0;
    for (int i = 0; i < g.br.heatCount; ++i) {
        if (Between(HeatSpot(g.br.heat[i]), here) >= kPlaceFarEnough) total += g.br.heat[i].heat;
    }
    const float routeWeight = 2.0f;
    for (int i = 0; i < g.br.routeCount; ++i) {
        if (Between(g.br.route[i], here) >= kPlaceFarEnough) total += routeWeight;
    }
    if (total <= 0.5f) return false;
    float pick = total * (float)Dice(1000) / 1000.0f;
    for (int i = 0; i < g.br.heatCount; ++i) {
        const Spot spot = HeatSpot(g.br.heat[i]);
        if (Between(spot, here) < kPlaceFarEnough) continue;
        if ((pick -= g.br.heat[i].heat) <= 0) return *where = spot, true;
    }
    for (int i = 0; i < g.br.routeCount; ++i) {
        if (Between(g.br.route[i], here) < kPlaceFarEnough) continue;
        if ((pick -= routeWeight) <= 0) return *where = g.br.route[i], true;
    }
    return false;
}

// The hottest place within `within` of a spot (false: none known).
bool HottestNear(const Spot& at, float within, Spot* where) {
    float best = 0.5f;
    bool found = false;
    for (int i = 0; i < g.br.heatCount; ++i) {
        const Spot spot = HeatSpot(g.br.heat[i]);
        if (g.br.heat[i].heat > best && Between(spot, at) <= within) best = g.br.heat[i].heat, *where = spot, found = true;
    }
    return found;
}

bool InDanger(const Spot& at) {
    for (int i = 0; i < g.br.dangerCount; ++i) {
        if (Between(g.br.danger[i], at) <= g.br.dangerReach[i]) return true;
    }
    return HeatNear(at) >= 6.0f;
}

const float kStrongSame = 3.0f;
int StrongNote(const Spot& at, int kills, int sights, float bonus, bool hand) {
    if (LabOption("nostrong")) return -1;
    BrainMatch& b = g.br;
    const float score = (float)kills + 0.25f * (float)sights + bonus + (hand ? 3.0f : 0.0f);
    b.profileChanged = true;
    int lowest = -1;
    for (int i = 0; i < b.strongCount; ++i) {
        Strong& one = b.strong[i];
        if (Between(one.at, at) <= kStrongSame) {
            one.kills += kills, one.sights += sights, one.score += score, one.hand = one.hand || hand;
            return i;
        }
        if (!one.hand && (lowest < 0 || one.score < b.strong[lowest].score)) lowest = i;
    }
    if (b.strongCount < kStrongKept) lowest = b.strongCount++;
    else if (lowest < 0 || b.strong[lowest].score >= score) return -1;
    Strong fresh;
    fresh.at = at, fresh.score = score, fresh.kills = kills, fresh.sights = sights, fresh.hand = hand;
    b.strong[lowest] = fresh;
    return lowest;
}

// On a map nothing has been learned on yet: the walk map's points that stand well above most of it.
bool SeedStrong() {
    if (g.br.strongCount >= 6 || LabOption("nostrong")) return true;
    const int points = WalkMapPoints();
    if (points < 20) return false;
    float heights[512];
    int count = 0;
    const int step = points / 512 + 1;
    for (int i = 0; i < points && count < 512; i += step) heights[count++] = WalkMapSpot(i).z;
    std::sort(heights, heights + count);
    const float middle = heights[count / 2];
    int added = 0;
    for (int i = 0; i < points && added < 10; i += step) {
        const Spot spot = WalkMapSpot(i);
        if (spot.z < middle + 3.0f) continue;
        bool near = false;
        for (int j = 0; j < g.br.strongCount && !near; ++j) near = Between(g.br.strong[j].at, spot) < 12.0f;
        if (near) continue;
        StrongNote(spot, 0, 0, 0.5f, false);
        ++added;
    }
    if (added) Log("squad: brain: %d high place(s) of the walk map taken as strong positions to start with (the map is new to the bots)", added);
    return true;
}

// On a level with nav data (bot rework M3, situation 1): vantage points as a good player picks them, places that see
// far over the level in several directions, with cover at hand to drop behind; added once a match to the strong
// positions (which learn from kills and sightings as before).
const int kVantageSeeded = 12, kVantageLooked = 64;  // (the best this many places are looked at, to seed this many apart)
const float kVantageApart = 12.0f, kVantageLine = 15.0f;
int SeedVantage() {
    if (!NavReady() || LabOption("nostrong")) return 0;
    struct Candidate {
        float score;
        int point;
    };
    std::vector<Candidate> best;
    for (int p = 0; p < NavPoints(); ++p) {
        if ((NavFlags(p) & (kNavCover | kNavStand)) != (kNavCover | kNavStand)) continue;
        float view = 0;
        int lines = 0, hidden = 0;
        for (int d = 0; d < kNavDirections; ++d) {
            const float sight = std::min(NavSight(p, d, false), 40.0f);
            view += sight;
            lines += sight >= kVantageLine;
            hidden += NavSight(p, d, true) <= 2.0f;
        }
        if (lines < 3) continue;
        best.push_back(Candidate{view / (kNavDirections * 40.0f) + 0.04f * (float)lines + 0.03f * (float)hidden, p});
    }
    const int count = std::min((int)best.size(), kVantageLooked);
    std::partial_sort(best.begin(), best.begin() + count, best.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    int added = 0;
    Spot taken[kVantageSeeded];
    for (int i = 0; i < count && added < kVantageSeeded; ++i) {
        const Spot at = NavSpot(best[i].point);
        bool near = false;
        for (int k = 0; k < added && !near; ++k) near = Between(taken[k], at) < kVantageApart;
        if (near) continue;
        taken[added++] = at;
        // Once known (from an earlier match, read from the profile), it is kept at its seed's worth, not added to each
        // match: what fights there teach counts more.
        const float worth = 0.8f + best[i].score;
        bool known = false;
        for (int k = 0; k < g.br.strongCount && !known; ++k) {
            Strong& one = g.br.strong[k];
            if (Between(one.at, at) <= kStrongSame) one.score = std::max(one.score, worth), known = true;
        }
        if (!known) StrongNote(at, 0, 0, worth, false);
    }
    return added;
}

// How often a bot with nobody about takes a vantage point near by (per cent of the times it is asked, by skill), how long
// it holds one (this and up to one and a half times more), and how long it roams before the next.
const int kVantagePct[] = {20, 30, 40, 50, 55, 60};
static_assert(sizeof kVantagePct / sizeof kVantagePct[0] == kSkillCount, "vantage chance per skill");
const unsigned long kVantageHoldMs = 10000, kVantageRestMs = 20000, kVantageAgainMs = 8000;
bool HitLately(const Member& member, unsigned long now);  // (mind.inc)
const int kHoldsInRowMost = 2;  // holds in a row against one opponent before it goes in (Judge)
const unsigned long kFreePostMs = 12000;  // a holder in a game of every player for themselves holds 12 to 18 s
const float kVantageWithin = 40.0f;

// The best free strong position within `within` (not one that lies toward `away`, not `skip`); -1: none.
const float kHeatCounts = 6.0f, kHeatWeight = 0.5f;  // heat over this counts no more; each of it adds this to a place's score
int ChooseStrong(const Member& member, const Spot& here, const Spot* away, float within, bool high, unsigned long now, int skip = -1) {
    int best = -1;
    float bestScore = -1e9f;
    for (int i = 0; i < g.br.strongCount; ++i) {
        const Strong& one = g.br.strong[i];
        if (i == skip || (one.claimedUntil > now && one.by != member.slot)) continue;
        const float apart = Between(here, one.at);
        if (apart > within) continue;
        if (away && Between(one.at, *away) < Between(here, *away) - 2.0f) continue;
        // (A place low down is for an anchor or a corridor holder: where the fighting is thickest counts most.)
        const float score = one.score + (high ? (one.at.z - here.z) * 0.1f : std::min(kHeatCounts, HeatNear(one.at)) * kHeatWeight) - apart * 0.02f;
        if (score > bestScore && HasFloor(one.at)) bestScore = score, best = i;
    }
    return best;
}

void Claim(Member& member, int index, unsigned long until) {
    if (index < 0) return;
    g.br.strong[index].claimedUntil = until;
    g.br.strong[index].by = member.slot;
}

void Release(Member& member) {
    if (member.br.post >= 0 && member.br.post < g.br.strongCount && g.br.strong[member.br.post].by == member.slot) g.br.strong[member.br.post].claimedUntil = 0;
    member.br.post = -1;
}

void ProfilePath(wchar_t* out) {
    wchar_t folder[260];
    LogicFolder(L"walk", folder);
    swprintf(out, 260, L"%lslevel%d.brain", folder, g.level);
}

// The map's profile from earlier matches; what was learned fades a little each match.
void ProfileRead() {
    BrainMatch& b = g.br;
    b.profileRead = true;
    if (LabOption("noprofile")) return;
    wchar_t path[260];
    ProfilePath(path);
    FILE* file = _wfopen(path, L"r");
    if (!file) {
        Log("squad: brain: no profile of level %d yet (it is made as the bots play)", g.level);
        return;
    }
    char line[160];
    int heat = 0, strong = 0;
    while (fgets(line, sizeof line, file)) {
        float x = 0, y = 0, z = 0, value = 0, reach = 0;
        int kills = 0, sights = 0;
        if (!strncmp(line, "hand ", 5)) {
            if (b.handLines < kHandKept * 2) {
                snprintf(b.hand[b.handLines], sizeof b.hand[0], "%.*s", (int)strcspn(line, "\r\n"), line);
                ++b.handLines;
            }
            if (sscanf(line, "hand perch %f %f %f", &x, &y, &z) == 3) StrongNote({x, y, z}, 0, 0, 0, true);
            else if (sscanf(line, "hand danger %f %f %f %f", &x, &y, &z, &reach) == 4 && b.dangerCount < kHandKept) b.danger[b.dangerCount] = {x, y, z}, b.dangerReach[b.dangerCount++] = reach;
            else if (sscanf(line, "hand route %f %f %f", &x, &y, &z) == 3 && b.routeCount < kHandKept) b.route[b.routeCount++] = {x, y, z};
        } else if (sscanf(line, "heat %f %f %f %f", &x, &y, &z, &value) == 4) {
            HeatAdd({x, y, z}, value * kHeatFades), ++heat;
        } else if (sscanf(line, "strong %f %f %f %f %d %d", &x, &y, &z, &value, &kills, &sights) == 6) {
            const int index = StrongNote({x, y, z}, 0, 0, value * kHeatFades, false);
            if (index >= 0) b.strong[index].kills = kills, b.strong[index].sights = sights, ++strong;
        }
    }
    fclose(file);
    b.profileChanged = false;
    Log("squad: brain: profile of level %d: %d heat square(s), %d strong position(s), %d hand-written line(s) (%d perch, %d danger, %d route)", g.level, heat,
        strong, b.handLines, b.strongCount - strong, b.dangerCount, b.routeCount);
}

void ProfileSave() {
    BrainMatch& b = g.br;
    if (!b.profileRead || !b.profileChanged || LabOption("noprofile") || g.level < 0) return;
    b.profileChanged = false;
    wchar_t path[260];
    ProfilePath(path);
    FILE* file = _wfopen(path, L"w");
    if (!file) return;
    fprintf(file, "# Max Payne 3 KEX: what the bots know of level %d. Learned lines change after every match.\n", g.level);
    fprintf(file, "# Lines of your own start with \"hand\" and stay as written: hand perch x y z / hand danger x y z reach / hand route x y z\n");
    for (int i = 0; i < b.handLines; ++i) fprintf(file, "%s\n", b.hand[i]);
    for (int i = 0; i < b.heatCount; ++i) {
        if (b.heat[i].heat >= 0.05f) {
            const Spot spot = HeatSpot(b.heat[i]);
            fprintf(file, "heat %.1f %.1f %.1f %.2f\n", spot.x, spot.y, spot.z, b.heat[i].heat);
        }
    }
    for (int i = 0; i < b.strongCount; ++i) {
        const Strong& one = b.strong[i];
        if (!one.hand && one.score >= 0.1f) fprintf(file, "strong %.1f %.1f %.1f %.2f %d %d\n", one.at.x, one.at.y, one.at.z, one.score, one.kills, one.sights);
    }
    fclose(file);
}

// ---- Match Me -------------------------------------------------------------------------------------------------

float g_matchMeRating = 2.0f;  // on the scale of the six skills, 0 to 5
int g_matchMeMatches = 0;
bool g_matchMeRead = false;

void MatchMeRead() {
    if (g_matchMeRead) return;
    g_matchMeRead = true;
    wchar_t path[260];
    LogicFile(L"MP3Kex.matchme", path);
    FILE* file = _wfopen(path, L"r");
    if (!file) return;
    float rating = 2.0f;
    int matches = 0;
    if (fscanf(file, "rating %f matches %d", &rating, &matches) == 2) g_matchMeRating = std::min(5.0f, std::max(0.0f, rating)), g_matchMeMatches = matches;
    fclose(file);
}

bool MatchMeOn() {
    return LabOption("matchme") || SettingsNow().skill == SkillChoice::MatchMe;
}

// The skill of the bot in `slot` with Match Me: around the rating (and how this match goes so far), the bots
// spread a little either side of it.
const Skill* MatchMeSkill(uint32_t slot) {
    MatchMeRead();
    static const float kSpread[] = {0, -1, 1, 0, 1, -1, 0, -1, 1, 0, 1, -1, 0, -1, 1};
    const float value = g_matchMeRating + g.br.live + kSpread[(slot + 14) % 15] * 0.75f;
    const int step = std::min(kSkillCount - 1, std::max(0, (int)std::lround(value)));
    return &kSkills[step];
}

void MatchMeEnd() {
    if (!MatchMeOn() || (!g.br.humanKills && !g.br.humanDeaths)) return;
    const float ratio = (float)(g.br.humanKills + 1) / (float)(g.br.humanDeaths + 1);
    const float change = std::min(0.75f, std::max(-0.75f, (ratio - 1.0f) * 0.5f));
    const float before = g_matchMeRating;
    g_matchMeRating = std::min(5.0f, std::max(0.0f, g_matchMeRating + change));
    ++g_matchMeMatches;
    Log("squad: Match Me: the human killed %d bot(s) and was killed %d time(s) by bots; rating %.2f -> %.2f (%d match(es))", g.br.humanKills,
        g.br.humanDeaths, before, g_matchMeRating, g_matchMeMatches);
    if (LabOption("background")) return;  // (a hidden lab run's human stands still: not the owner's results)
    wchar_t path[260];
    LogicFile(L"MP3Kex.matchme", path);
    FILE* file = _wfopen(path, L"w");
    if (!file) return;
    fprintf(file, "rating %.2f matches %d\n", g_matchMeRating, g_matchMeMatches);
    fclose(file);
}

// ---- Shared pieces of the fight ---------------------------------------------------------------------------------

// Goes for a place of the brain; the opponent it has (`keep`, kSlots none) stays its opponent. True when there;
// `failed`: there is no way.
bool GoBrain(void* thread, Member& member, uint32_t handle, const Spot& here, int goal, const char* what, const Spot& spot, float within, uint32_t keep,
             unsigned long now, bool* failed = nullptr) {
    const unsigned long pause = member.noGoalUntil;  // (a way that fails here says nothing about the mode's goals)
    const bool there = GoForGoal(thread, member, handle, here, goal, what, spot, within, now);
    member.noGoalUntil = pause;
    if (keep != kSlots) member.target = keep;
    if (failed) *failed = !there && member.doing != Doing::Goal;
    return there;
}

// Aims at a place (where an opponent was last seen, where fights happen), with the game's aim task: it turns the body
// at the game's own pace. (Never a heading set outright, a turn in no time: gun.inc.)
void AimAt(void* thread, Member& member, uint32_t handle, const Spot& at, unsigned long now) {
    if (member.br.aimAt && now - member.br.aimAt < 2500) return;
    member.br.aimAt = now;
    if (g.br.aimTried && !g.br.aimWorks) return;
    const CommandResult done = Call(thread, kTaskAimGunAtCoord, handle, at.x, at.y, at.z + 0.6f, 3000, 0);
    if (g.br.aimTried) return;
    g.br.aimTried = true;
    g.br.aimWorks = done.ok;
    if (!done.ok) Log("squad: brain: the game has no aim-at-a-place task; holding bots keep the way they face");
}

void Crouch(void* thread, Member& member, uint32_t handle) {
    if (member.ducked || member.tk.crouched || g.tk.crouchOff || StepOf(member) < 3) return;
    Call(thread, kSetPedDucking, handle, 1);
    member.br.crouched = member.tk.crouched = true;  // (ToolkitStand stands it up again)
}

void Uncrouch(void* thread, Member& member, uint32_t handle) {
    if (!member.br.crouched) return;
    member.br.crouched = false;
    ToolkitStand(thread, member, handle);
}

// Whether the opponent looks this way and nothing stands between: it would see the bot.
bool SeesUs(void* thread, uint32_t targetHandle, const Spot& there, const Spot& here, uint32_t handle) {
    if (!Call(thread, kHasPedClearLosToPed, targetHandle, handle).Bool()) return false;
    return AngleOff(Call(thread, kGetPedHeading, targetHandle).Float(), HeadingTo(there, here)) <= 75.0f;
}

// Everybody for themselves: whether the opponent is busy fighting somebody else (a bot of ours that has another in
// its sights, or the human shooting while facing away from this bot).
bool BusyElsewhere(void* thread, const Member& member, uint32_t target, uint32_t targetHandle, const Spot& there, const Spot& here) {
    if (const Member* other = MemberIn(target)) {
        return other->step == Step::Fighting && other->target != kSlots && other->target != member.slot && other->lastClear && other->doing == Doing::Shooting;
    }
    if (target != 0 || !Call(thread, kIsPedShooting, targetHandle).Bool()) return false;
    return AngleOff(Call(thread, kGetPedHeading, targetHandle).Float(), HeadingTo(there, here)) > 60.0f;
}

// How well the weapon suits this distance, -0.3 to 0.2.
float RangeFit(const Member& member, float distance) {
    const float within = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
    if (distance > within) return -0.15f - std::min(0.15f, (distance - within) / within * 0.15f);
    const int kit = KitOf(*member.weapon);
    if (distance < within * kRangeNear) return kit == kRifle ? -0.1f : kit == kShotgun ? 0.2f : 0.05f;
    return distance <= within * kRangeFar ? 0.15f : 0.0f;
}

void FallBackPartner(Member& member, const Spot& to, uint32_t threat, unsigned long now);

void SetJudged(Member& member, Judged judged, unsigned long now) {
    static const unsigned long kHoldMs[kJudgedKinds] = {0, 10000, 9000, 14000, 10000, 10000, 12000};
    member.br.judged = judged;
    member.br.judgedUntil = now + kHoldMs[(int)judged];
}

const char* JudgedName(Judged judged) {
    static const char* const kNames[kJudgedKinds] = {"nothing", "commits", "holds an angle", "flanks", "breaks off", "waits for a third party", "lies in wait"};
    return kNames[(int)judged];
}

// ---- The fight judgement --------------------------------------------------------------------------------------

const float kCommitAbove = 0.2f, kHoldAbove = -0.25f;
const int kJudgeHurtAgain = 40;

Judged Judge(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, const Spot& there, bool seesUs,
             unsigned long now) {
    Brain& b = member.br;
    const int step = StepOf(member), team = TeamOf(member.slot);
    const bool everybody = !TeamGame(team);
    const float distance = member.lastDistance;
    const int theirHealth = Call(thread, kGetPedHealth, targetHandle).Int();
    // The parts of the advantage.
    const float health = Well(member.health) - Well(theirHealth);
    const float range = RangeFit(member, distance);
    const float numbers = kOddsPerBody * (float)(member.friendsNear - std::max(0, member.foesSeen - 1));
    const float height = here.z - there.z > kOtherFloor ? 0.1f : there.z - here.z > kOtherFloor ? -0.1f : 0.0f;
    const float cover = member.coverIn || member.hideUntil ? 0.1f : 0.0f;
    const float unseen = seesUs ? 0.0f : 0.15f;
    const float burst = member.tk.adrenaline >= 1.0f && member.tk.burst != Burst::None ? 0.1f : 0.0f;
    const float danger = InDanger(here) ? -0.1f : 0.0f;
    float objective = 0;
    const int mission = everybody ? -1 : GlobalInt(kMissionGlobal + kMissionKind / 4, -1);
    if (mission >= kMissionGrab && mission <= kMissionGrabLast) {
        if (Call(thread, kGetWeaponFromHolster, handle, kBagHolster).Int() != 0) objective -= 0.2f;      // (a bag on its back: home first)
        if (Call(thread, kGetWeaponFromHolster, targetHandle, kBagHolster).Int() != 0) objective += 0.4f;  // (the opponent carries one: stop them)
    }
    const float role = b.role == Role::Point ? 0.1f : b.role == Role::Support && member.friendsNear ? 0.05f : 0.0f;
    const float tilt = (BanterTemper(member.slot, now).hurry - 1.0f) * 0.3f;
    const float stakes = ModesStakes(member);  // (a round without respawns: modes.inc)
    const float advantage = health + range + numbers + height + cover + unseen + burst + danger + objective + role + stakes;
    // Its nerve: a cautious bot sees the fight as it is, a bold one better than it is; a sore one better still.
    const float caution = std::min(1.0f, (float)member.skill->backOffNerve * (float)member.traits->nerve / 10000.0f);
    const float sees = advantage + (1.0f - caution) * 0.3f + tilt;
    b.advantage = advantage;
    const bool bold = Acts(member, Persona::Rusher) || Acts(member, Persona::Brawler) || Acts(member, Persona::Duelist);
    const bool holder = Acts(member, Persona::Marksman) || Acts(member, Persona::Anchor) || CarriesSniper(member) || b.role == Role::Overwatch || b.role == Role::Anchor ||
                        CorridorHolder(member);
    const bool flanker = Acts(member, Persona::Flanker) || b.role == Role::Flanker;
    bool mateOnIt = false;
    for (int i = 0; i < g.count && !mateOnIt; ++i) {
        const Member& mate = g.members[i];
        mateOnIt = &mate != &member && !everybody && mate.step == Step::Fighting && mate.target == target && mate.lastClear && TeamOf(mate.slot) == team;
    }
    const bool nearer = distance < b.lastTargetDistance - 0.5f && b.judgedTarget == target;
    Judged judged = Judged::Commit;
    const char* why = "";
    if (step <= 0) {
        why = "the weakest skill takes every fight head on";
    } else if (objective > 0.3f) {
        why = "the opponent carries a bag";
    } else if (distance < 8.0f) {
        why = "the opponent is close";
    } else if (everybody && step >= 3 && !seesUs && distance > 12.0f && BusyElsewhere(thread, member, target, targetHandle, there, here)) {
        judged = Judged::ThirdParty, why = "the opponent is busy with somebody else";
    } else if (step >= 2 && !seesUs && member.lastClear && nearer && distance > 12.0f && distance < 40.0f && !bold && Dice(100) < (uint32_t)(step * 15)) {
        judged = Judged::Ambush, why = "it is not seen and the opponent comes its way";
    } else if (sees >= kCommitAbove) {
        if (flanker && !member.lastClear && step >= 1) judged = Judged::Flank, why = "it is ahead, and a flanker";
        else why = "it is ahead";
    } else if (sees >= kHoldAbove) {
        if (bold) why = "it is even, and bold";
        else if (holder && step >= 1) judged = Judged::HoldAngle, why = "it is even, and keeps its place";
        else if ((flanker || (step >= 2 && mateOnIt)) && !member.lastClear) judged = Judged::Flank, why = flanker ? "it is even, and a flanker" : "it is even, and a team mate has the opponent under fire";
        else if (KitOf(*member.weapon) == kRifle && distance > 15.0f && step >= 1) judged = Judged::HoldAngle, why = "it is even, and has the longer gun";
        else why = "it is even";
    } else {
        if (bold && sees > -0.5f) why = "it is behind, but bold";
        else if (step >= 2 && Well(member.health) >= 0.5f) judged = Judged::BreakContact, why = "it is behind";
        else if (step >= 1 && distance > 12.0f) judged = Judged::HoldAngle, why = "it is behind, and the opponent is not close";
        else why = "it is behind, and has no better way";
    }
    // Under fire a player answers it; nobody walks off to hold an angle or wait while the shots land (review 5, r399c:
    // a bot hit at 19 m walked 11 m to an angle without a shot). Lab word holdunderfire: as before.
    if ((judged == Judged::HoldAngle || judged == Judged::ThirdParty || judged == Judged::Ambush) && HitLately(member, now) && !LabOption("holdunderfire")) {
        judged = Judged::Commit;
        why = "it is under fire";
    }
    // Not for ever in one place: after two holds in a row against the same opponent it goes in.
    if ((judged == Judged::HoldAngle || judged == Judged::ThirdParty) && b.holdsInRow >= kHoldsInRowMost) {
        judged = step >= 2 && !member.lastClear ? Judged::Flank : Judged::Commit;
        why = "it has held long enough";
    }
    b.holdsInRow = judged == Judged::HoldAngle || judged == Judged::ThirdParty ? b.holdsInRow + 1 : 0;
    ++g.br.judgedCount[(int)judged];
    if (LabOption("judgelog") || g.br.judgedCount[(int)judged] <= 3) {
        Log("squad: %s judges its fight with slot %u (%.0f m): advantage %+.2f (health %+.2f, range %+.2f, numbers %+.2f, height %+.2f, cover %+.2f, "
            "unseen %+.2f, Burst %+.2f, danger %+.2f, objective %+.2f, role %+.2f, no respawns %+.2f), as it sees it %+.2f: %s, as %s",
            member.name, (unsigned)target, distance, advantage, health, range, numbers, height, cover, unseen, burst, danger, objective, role, stakes, sees,
            JudgedName(judged), why);
    }
    return judged;
}

// Holding an angle (and waiting out a fight of others): it stays at a good place near by, crouched from the fourth
// skill up, its gun on where the opponent was last seen; it fights from there when the opponent shows within its
// reach. Hit after the hold began, or seen by the opponent with a clear line between them, it fights at once: held on
// crouched, bots stood under fire 22 s a match on level 59 (a fifth of all their standing under fire). Lab word
// holdstill: they hold on, as before.
// Peeking from a held angle, as players do with A and D at a corner: out to the side, gun on the opponent, a moment
// there, back behind the corner, again a few seconds later, the other side first when both sides have room. The
// opponent showing in a peek springs the hold like any sight of them (HoldsAngle). True while a peek has the body.
const float kPeekStep = 1.3f, kPeekRoom = 1.8f;
const unsigned long kPeekOutMs = 1100, kPeekBackMs = 900;
const unsigned long kPeekGapMs[] = {0, 0, 4500, 3500, 2800, 2200};  // (by skill: the weaker two never peek)
static_assert(sizeof kPeekGapMs / sizeof kPeekGapMs[0] == kSkillCount, "peek gap per skill");

bool PeeksOut(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t targetHandle, const Spot& watch, unsigned long now) {
    Brain& b = member.br;
    if (b.peekPhase == 1 && now >= b.peekUntil) {
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, b.holdAt.x, b.holdAt.y, b.holdAt.z, targetHandle, kSlowPace, 0, 0.4f, 0, 1, 0);
        b.peekPhase = 2, b.peekUntil = now + kPeekBackMs;
        member.lastOrder = now;
    }
    if (b.peekPhase == 2 && now >= b.peekUntil) {
        b.peekPhase = 0, b.peekNext = now + kPeekGapMs[StepOf(member)] + Dice(1500);
        return false;
    }
    if (b.peekPhase) {
        member.legSince = member.progressAt = now, member.progressSpot = here;  // (not stuck: it means to stand about here)
        return true;
    }
    const unsigned long gap = kPeekGapMs[StepOf(member)];
    if (!gap || LabOption("nopeek") || BetweenFlat(here, b.holdAt) > 1.0f) return false;
    if (!b.peekNext) b.peekNext = now + gap / 2 + Dice(1000);  // (a moment's look first, from where it got to)
    if (now < b.peekNext) return false;
    // The side to the opponent's left or right that has room; the other side first now and then.
    const float toWatch = std::atan2(-(watch.x - here.x), watch.y - here.y);
    int side = Dice(3) == 0 ? -b.peekSide : b.peekSide;
    float room = RoomToward(here, toWatch + side * 1.5708f, kPeekRoom);
    if (room < kPeekStep) side = -side, room = RoomToward(here, toWatch + side * 1.5708f, kPeekRoom);
    if (room < kPeekStep) {
        b.peekNext = now + gap * 2;  // (no room either side: it holds as it is)
        return false;
    }
    const float angle = toWatch + side * 1.5708f;
    const Spot out{here.x - std::sin(angle) * kPeekStep, here.y + std::cos(angle) * kPeekStep, here.z};
    Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, out.x, out.y, out.z, targetHandle, kSlowPace, 0, 0.4f, 0, 1, 0);
    b.peekSide = -side;  // (next time the other side, as a player alternates)
    b.peekPhase = 1, b.peekUntil = now + kPeekOutMs + Dice(500);
    member.lastOrder = now;
    ++g.br.peeks;
    if (LabOption("peeklog")) Log("squad: %s peeks %s from (%.1f, %.1f), %.1f m of room", member.name, side > 0 ? "left" : "right", here.x, here.y, room);
    return true;
}

// Whether a held gun would watch a wall: the game's line probe from the eyes toward the place watched meets something
// within kViewAtLeast (nearer than the place itself). Review 4 (r398c): a sniper held a strong position 40 s with its
// gun on a corrugated fence, the opponent's last place far behind it. Logs why, for the first few. Lab word blindhold:
// such holds are kept, as before.
const float kViewAtLeast = 5.0f;
const int kBlindHoldsLogged = 12;
const unsigned long kHoldStillFromMs = 4000, kHoldStillMoreMs = 2500;
const float kPostTooNear = 3.0f;  // a strong position this near where it stands is passed over (BrainPost)
const int kHoldsCutLogged = 40;
const unsigned long kBlindPostMs = 120000;  // a strong position found blind is offered to nobody this long
bool BlindHold(const Member& member, const Spot& here, const Spot& watch, const char* what) {
    if (LabOption("blindhold")) return false;
    const Spot eye{here.x, here.y, here.z + (member.tk.crouched ? kGunUpCrouched : kHeadUp)}, aim{watch.x, watch.y, watch.z + kHeadUp};
    const float far = Between(eye, aim), look = std::min(kViewAtLeast, far - 1.0f);
    if (look <= 0.0f) return false;
    // (Only the first kViewAtLeast metres matter: anything met on them is the wall the gun would watch.)
    const float t = look / far;
    const float from[3] = {eye.x, eye.y, eye.z}, to[3] = {eye.x + (aim.x - eye.x) * t, eye.y + (aim.y - eye.y) * t, eye.z + (aim.z - eye.z) * t};
    LineHit hit;
    if (LineProbe(from, to, kProbeLevel, &hit) != 1) return false;
    if (++g.br.blindHolds <= kBlindHoldsLogged) {
        Log("squad: %s leaves %s: its gun would watch a wall %.1f m off, not the place %.0f m away", member.name, what, Between(eye, Spot{hit.x, hit.y, hit.z}), far);
    }
    return true;
}

bool HoldsAngle(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, const Spot& there,
                float standsWithin, bool seesUs, unsigned long now) {
    Brain& b = member.br;
    const bool still = LabOption("holdstill");
    const bool hit = member.dm.hitAt > b.judgedAt && !still;
    if (hit || (member.lastClear && (member.lastDistance <= standsWithin || (seesUs && !still)))) {
        if (b.judgedAt && b.judgedAt != b.sprungAt) {
            b.sprungAt = b.judgedAt;
            ++(hit ? g.br.holdsHit : g.br.holdsSeen);
            if (b.peekPhase == 1) ++g.br.peeksFound;
        }
        b.peekPhase = 0, b.peekNext = 0;
        Uncrouch(thread, member, handle);
        if (hit) SetJudged(member, Judged::Commit, now);
        return false;
    }
    const Spot watch = b.watchKnown ? b.watch : there;
    if (b.judged == Judged::HoldAngle && PeeksOut(thread, member, handle, here, targetHandle, watch, now)) return true;
    bool failed = false;
    if (!GoBrain(thread, member, handle, here, kGoalAngle, b.judged == Judged::ThirdParty ? "a place to wait from" : "a place to hold an angle from", b.holdAt, 2.0f,
                 target, now, &failed)) {
        if (failed) SetJudged(member, Judged::Commit, now);
        return !failed;
    }
    if (!b.holdLooked) {
        b.holdLooked = true;
        b.holdEnds = now + kHoldStillFromMs + Dice(kHoldStillMoreMs);
        if (BlindHold(member, here, watch, "the angle it holds")) {
            b.holdsInRow = kHoldsInRowMost;  // (not held again against this opponent: it goes in, Judge)
            SetJudged(member, Judged::Commit, now);
            return false;
        }
    }
    // Crouched still with nobody seen, it gives the hold up after 4 to 6.5 s rather than 9 to 12 (kHoldMs): the longest
    // filmed stops in r540c-r543c were such holds (Quinn 10.4 s, Rook 10.1 s, Marlowe 10.6 s, crouched, nobody in view),
    // read as frozen in every review. Lab word longhold: the whole hold as before.
    if (b.holdEnds && now >= b.holdEnds && b.peekPhase == 0 && !member.lastClear && !still && !LabOption("longhold")) {
        if (++g.br.holdsCut <= kHoldsCutLogged)
            Log("squad: %s gives up %s crouched with nobody in sight, %.1f s after it chose it", member.name,
                b.judged == Judged::ThirdParty ? "its wait" : "the angle it holds", (float)(now - b.judgedAt) / 1000.0f);
        b.holdEnds = 0;
        b.holdsInRow = kHoldsInRowMost;
        Uncrouch(thread, member, handle);
        SetJudged(member, Judged::Commit, now);
        return false;
    }
    Crouch(thread, member, handle);
    AimAt(thread, member, handle, watch, now);
    return true;
}

bool BreaksOff(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    Brain& b = member.br;
    if (member.lastDistance <= kBackOffFrom) return SetJudged(member, Judged::Commit, now), false;
    bool failed = false;
    if (GoBrain(thread, member, handle, here, kGoalBreak, b.breakWhat, b.breakTo, 4.0f, target, now, &failed)) {
        ++g.br.breaksThere;
        b.judgedUntil = now;  // (there: judged again, with its friends about it)
        return false;
    }
    if (failed) SetJudged(member, Judged::Commit, now);
    return !failed;
}

// Where to break off to: a team mate (the human too), a strong position, a place the opponent cannot see.
bool BreakPlace(void* thread, Member& member, const Spot& here, uint32_t targetHandle, const Spot& there, unsigned long now) {
    Brain& b = member.br;
    const int team = TeamOf(member.slot);
    const float ours = Between(here, there);
    float best = 40.0f;
    bool found = false;
    if (TeamGame(team)) {
        for (int i = 0; i < g.count; ++i) {
            const Member& mate = g.members[i];
            if (&mate == &member || mate.step != Step::Fighting || mate.hurt || TeamOf(mate.slot) != team) continue;
            const float apart = Between(here, mate.at);
            if (apart >= 8.0f && apart < best && Between(mate.at, there) >= ours - 2.0f) best = apart, b.breakTo = mate.at, found = true;
        }
        if (g.player && TeamOf(0) == team) {
            const Spot human = Where(thread, g.player);
            const float apart = Between(here, human);
            if (apart >= 8.0f && apart < best && Between(human, there) >= ours - 2.0f) b.breakTo = human, found = true;
        }
        if (found) return b.breakWhat = "its team mates", true;
    }
    const int strong = ChooseStrong(member, here, &there, 35.0f, false, now);
    if (strong >= 0 && Between(here, g.br.strong[strong].at) >= 6.0f) return b.breakTo = g.br.strong[strong].at, b.breakWhat = "a strong position", true;
    if (HidingPlace(thread, here, targetHandle, there, &b.breakTo)) return b.breakWhat = "a place out of the opponent's sight", true;
    return false;
}

// Lying in wait: no move, crouched, gun on the opponent, until it is near enough for the weapon, sees the bot, or
// hurts it. Then the bot is ready at once (no time to react).
bool LiesInWait(void* thread, Member& member, uint32_t handle, uint32_t target, uint32_t targetHandle, bool seesUs, float standsWithin, unsigned long now) {
    Brain& b = member.br;
    const float springAt = std::max(8.0f, standsWithin * (KitOf(*member.weapon) == kRifle ? 0.8f : 0.6f));
    const bool lost = !member.lastClear && now - member.lastClearAt > 3000;
    if (member.lastDistance <= springAt || seesUs || (b.judgedHealth && member.health < b.judgedHealth - 10) || lost) {
        Uncrouch(thread, member, handle);
        if (lost) {
            b.judgedUntil = now;
            return false;
        }
        ++g.br.ambushesSprung;
        if (LabOption("judgelog")) Log("squad: %s springs its ambush on slot %u (%.0f m%s)", member.name, (unsigned)target, member.lastDistance, seesUs ? ", it was seen" : "");
        SetJudged(member, Judged::Commit, now);
        member.couldShootSince = now > 5000 ? now - 5000 : 1;
        member.couldShootWhom = target;
        member.lastOrder = 0;
        return false;
    }
    Crouch(thread, member, handle);
    if (!b.aimAt || now - b.aimAt >= 2500) {
        b.aimAt = now;
        Call(thread, kTaskAimGunAtPed, handle, targetHandle, 3000, 0);
    }
    member.doing = Doing::Nothing;
    member.target = target;
    return true;
}

// The pair's covering retreat: its partner backs off and it goes to the same place, gun on the threat.
bool FallsBack(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Brain& b = member.br;
    if (b.play != Play::FallBack) return false;
    if (now >= b.playUntil || Between(here, b.playSpot) <= 3.0f) {
        b.play = Play::None;
        member.lastOrder = 0;
        return false;
    }
    const uint32_t threat = b.playTarget != kSlots ? BridgeSlotHandle(b.playTarget) : 0;
    if (threat && Living(thread, threat) && Call(thread, kHasPedClearLosToPed, handle, threat).Bool()) {
        if (now - member.lastOrder >= 1500) {
            Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, b.playSpot.x, b.playSpot.y, b.playSpot.z, threat, 3, 1, 0.5f, 0, 1, 0);
            member.lastOrder = now;
        }
        member.doing = Doing::Goal;
        member.modeGoal = kGoalFallBack;
        return true;
    }
    bool failed = false;
    GoBrain(thread, member, handle, here, kGoalFallBack, "where its partner falls back to", b.playSpot, 3.0f, kSlots, now, &failed);
    if (failed) b.play = Play::None;
    return !failed;
}

// The fight, after the reflexes (rolls, grenades, cover) and before shooting or closing in. True when the brain has
// the bot this time (holding, waiting, breaking off, lying in wait, falling back).
bool BrainFight(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    Brain& b = member.br;
    // A pinning bot keeps shooting and does not push in: its team mates go round.
    if (b.play == Play::Pin && b.playTarget == target && now < b.playUntil) member.pushUntil = 0, member.effectAt = now;
    if (FallsBack(thread, member, handle, here, now)) return true;
    if (LabOption("nojudge") || member.special || g.runAndStun || g.learn) return false;
    const Spot there = Where(thread, targetHandle);
    if (member.lastClear) b.watch = there, b.watchKnown = true;
    const bool seesUs = SeesUs(thread, targetHandle, there, here, handle);
    const bool hurtAgain = b.judgedHealth && member.health && b.judgedHealth - member.health >= kJudgeHurtAgain && now - b.judgedAt >= 3000;
    if (b.judgedTarget != target) {
        // A new opponent: judged at the next thought, when it can tell whether the opponent comes nearer (its reaction
        // time covers that); it goes at them meanwhile.
        Uncrouch(thread, member, handle);
        b.judgedTarget = target, b.holdsInRow = 0, b.watchKnown = member.lastClear, b.lastTargetDistance = member.lastDistance;
        b.judged = Judged::Commit, b.judgedUntil = now + 400, b.judgedAt = 0, b.judgedHealth = member.health;
        return false;
    }
    if (b.judged == Judged::None || now >= b.judgedUntil || hurtAgain) {
        Uncrouch(thread, member, handle);
        const Judged judged = Judge(thread, member, handle, here, target, targetHandle, there, seesUs, now);
        b.judgedTarget = target;
        b.judgedAt = now ? now : 1;
        b.judgedHealth = member.health;
        b.holdAt = here;
        b.peekPhase = 0, b.peekNext = 0, b.holdLooked = false, b.holdEnds = 0;
        if (judged == Judged::HoldAngle) {
            const int strong = ChooseStrong(member, here, &there, 15.0f, true, now);
            if (strong >= 0) b.holdAt = g.br.strong[strong].at, Claim(member, strong, now + 9000);
        } else if (judged == Judged::ThirdParty) {
            Spot out{};
            if (HidingPlace(thread, here, targetHandle, there, &out) && Between(here, out) <= 15.0f) b.holdAt = out;
        }
        SetJudged(member, judged, now);
        if (judged == Judged::BreakContact) {
            if (!BreakPlace(thread, member, here, targetHandle, there, now)) {
                SetJudged(member, Judged::Commit, now);
            } else {
                char text[64];
                snprintf(text, sizeof text, "%s", !strcmp(b.breakWhat, "its team mates") ? "Falling back to you, cover me!" : "Pulling back!");
                BrainSay(member, text, false, now);
                FallBackPartner(member, b.breakTo, target, now);
            }
        }
    }
    b.lastTargetDistance = member.lastDistance;
    const float standsWithin = member.weapon->shootWithin * member.traits->stands * member.tk.rangeTimes;
    switch (b.judged) {
        case Judged::HoldAngle: return HoldsAngle(thread, member, handle, here, target, targetHandle, there, standsWithin, seesUs, now);
        case Judged::ThirdParty: {
            // The fight of the others has gone far enough (one of them is hurt), or the opponent turns this way.
            const int theirs = Call(thread, kGetPedHealth, targetHandle).Int();
            if (seesUs || Well(theirs) <= 0.55f || member.lastDistance < 8.0f || !BusyElsewhere(thread, member, target, targetHandle, there, here)) {
                if (LabOption("judgelog")) Log("squad: %s joins the fight with slot %u as the third party (health %d)", member.name, (unsigned)target, theirs);
                Uncrouch(thread, member, handle);
                SetJudged(member, Judged::Commit, now);
                return false;
            }
            return HoldsAngle(thread, member, handle, here, target, targetHandle, there, 0.0f, seesUs, now);
        }
        case Judged::BreakContact: return BreaksOff(thread, member, handle, here, target, now);
        case Judged::Ambush: return LiesInWait(thread, member, handle, target, targetHandle, seesUs, standsWithin, now);
        default: return false;
    }
}

// Whether this bot comes at `target` from the side (its judgement, its play or its role), and how.
bool BrainFlanks(const Member& member, uint32_t target) {
    const Brain& b = member.br;
    if (b.judged == Judged::Flank && b.judgedTarget == target) return true;
    if (b.play == Play::Flank && b.playTarget == target) return true;
    return b.role == Role::Flanker;
}

int BrainFlankSide(const Member& member) {
    return member.br.play == Play::Flank ? member.br.playSide : member.moveSide;
}

float BrainFlankWide(const Member& member) {
    return member.br.play == Play::Flank ? 12.0f : kFlankWide;
}

// ---- Roles, plays and the commander -------------------------------------------------------------------------

const char* RoleName(Role role) {
    static const char* const kNames[kRoleKinds] = {"none", "point", "partner", "support", "flanker", "anchor", "overwatch"};
    return kNames[(int)role];
}

const char* PlayName(Play play) {
    static const char* const kNames[kPlayKinds] = {"none", "pin", "flank", "collapse", "crossfire", "bounds", "gather", "push", "fall back", "escort", "your target"};
    return kNames[(int)play];
}

void GivePlay(Member& member, Play play, uint32_t target, unsigned long until, unsigned long now) {
    Brain& b = member.br;
    if (b.play != play || b.playTarget != target) {
        ++g.br.playCount[(int)play];
        if (LabOption("playlog")) Log("squad: %s is given the play %s (slot %u)", member.name, PlayName(play), (unsigned)target);
    }
    b.play = play, b.playTarget = target, b.playUntil = until, b.playAt = now, b.playThere = false;
}

void AssignRoles(int team) {
    bool overwatch = false, anchor = false;
    int plain = 0;
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        if (member.step == Step::Joining || TeamOf(member.slot) != team) continue;
        if (!RolesFor(member)) {
            member.br.role = Role::None;
            continue;
        }
        Role role = Role::Support;
        if (Acts(member, Persona::Rusher) || Acts(member, Persona::Duelist) || Acts(member, Persona::Brawler)) role = Role::Point;
        else if (Acts(member, Persona::Marksman) || CarriesSniper(member)) role = Role::Overwatch;
        else if (Acts(member, Persona::Anchor)) role = Role::Anchor;
        else if (Acts(member, Persona::Flanker) || Acts(member, Persona::Wildcard)) role = Role::Flanker;
        else if (Acts(member, Persona::TeamPlayer) || Acts(member, Persona::Grenadier) || Acts(member, Persona::Scavenger)) role = Role::Support;
        else if (OrdinalInTeam(member, team) & 1) role = Role::Partner;
        else {
            static const Role kPlainRoles[] = {Role::Point, Role::Overwatch, Role::Flanker, Role::Anchor, Role::Support};
            role = kPlainRoles[plain++ % 5];
        }
        if (role == Role::Overwatch) role = overwatch ? Role::Support : (overwatch = true, Role::Overwatch);
        else if (role == Role::Anchor) role = anchor ? Role::Support : (anchor = true, Role::Anchor);
        if (role != member.br.role || !member.br.roleLogged) {
            member.br.roleLogged = true;
            Log("squad: %s takes the role of %s in team %d", member.name, RoleName(role), team);
        }
        member.br.role = role;
    }
}

bool Idle(const Member& member) {
    return member.step == Step::Fighting && !member.hurt && member.target == kSlots && member.br.play == Play::None && !member.backOffUntil;
}

// A place for a crossfire on `at`: free strong positions and known places 8 to 25 m from it.
int CrossPlaces(const Spot& at, Spot* out, int most, unsigned long now) {
    int count = 0;
    for (int i = 0; i < g.br.strongCount && count < most; ++i) {
        const float apart = Between(g.br.strong[i].at, at);
        if (apart >= 8.0f && apart <= 25.0f && g.br.strong[i].claimedUntil <= now) out[count++] = g.br.strong[i].at;
    }
    for (int i = 0; i < g.placeCount && count < most; ++i) {
        const float apart = Between(g.places[i], at);
        if (apart >= 8.0f && apart <= 25.0f) out[count++] = g.places[i];
    }
    return count;
}

// Where a team gathers before it pushes `to`: on the way from the team, some 22 m short, on floor.
bool RallyFor(const Spot& from, const Spot& to, Spot* rally) {
    const float length = Between(from, to);
    if (length < 30.0f) return false;
    const float part = (length - 22.0f) / length;
    const Spot straight{from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part, from.z + (to.z - from.z) * part};
    float best = 12.0f;
    bool found = false;
    for (int i = 0; i < g.placeCount; ++i) {
        const float apart = Between(g.places[i], straight);
        if (apart < best) best = apart, *rally = g.places[i], found = true;
    }
    for (int i = 0; i < g.br.strongCount; ++i) {
        const float apart = Between(g.br.strong[i].at, straight);
        if (apart < best) best = apart, *rally = g.br.strong[i].at, found = true;
    }
    if (!found && HasFloor(straight)) *rally = straight, found = true;
    return found;
}

void FallBackPartner(Member& member, const Spot& to, uint32_t threat, unsigned long now) {
    const int team = TeamOf(member.slot);
    Member* partner = TeamGame(team) ? Partner(member, team) : nullptr;
    if (!partner || !PlaysFor(*partner) || partner->step != Step::Fighting || partner->hurt || Between(partner->at, member.at) > 25.0f) return;
    GivePlay(*partner, Play::FallBack, threat, now + 10000, now);
    partner->br.playSpot = to;
    BrainSay(*partner, "Covering you, go!", true, now);
}

// The human: whom it shoots at (the opponent nearest the way it faces, in its sight) or has its aim locked on (the
// game's targetting; free aim locks on nobody), in every mode, and in a team game whether it carries a bag. Before
// 2026-12-03 this was asked in team games only, so in deathmatch a bot shooting at the human from a crouch kept on
// until it was hit, however long the human aimed back (situation 2 ends when the opponent aims at the bot).
const unsigned long kHumanAimsMs = kHitAlertsMs;  // a bot aimed at stays alerted this long (as long as after a hit)
void HumanLook(void* thread, unsigned long now) {
    BrainMatch& b = g.br;
    if (now - b.humanLook < 500 || !g.player || HumanOutOfPlay() || !Living(thread, g.player)) return;
    b.humanLook = now;
    const int team = TeamOf(0);
    const bool teams = TeamGame(team);
    if (teams) {
        const int mission = GlobalInt(kMissionGlobal + kMissionKind / 4, -1);
        b.humanCarries = mission >= kMissionGrab && mission <= kMissionGrabLast && Call(thread, kGetWeaponFromHolster, g.player, kBagHolster).Int() != 0;
    }
    const bool shooting = Call(thread, kIsPedShooting, g.player).Bool();
    const int playerId = Call(thread, kGetPlayerId).Int();
    const bool locks = Call(thread, kIsPlayerTargettingAnything, playerId).Bool();
    if (!shooting && !locks) return;
    const Spot human = Where(thread, g.player);
    const float facing = Call(thread, kGetPedHeading, g.player).Float();
    uint32_t locked = kSlots, ahead[kSlots];
    float aheadOff[kSlots];
    int aheadCount = 0;
    for (uint32_t slot = 1; slot < kSlots; ++slot) {
        SlotInfo info;
        if (!BridgeSlot(slot, &info) || !info.active || !info.alive || info.joinState != 0 || (teams && info.team == team)) continue;
        const uint32_t other = BridgeSlotHandle(slot);
        if (!Living(thread, other)) continue;
        if (locks && locked == kSlots && Call(thread, kIsPlayerTargettingPed, playerId, other).Bool()) locked = slot;
        if (!shooting) {
            if (locked != kSlots) break;  // (the lock was all there was to find)
            continue;
        }
        const Spot theirs = Where(thread, other);
        if (Between(human, theirs) > 50.0f) continue;
        const float off = AngleOff(facing, HeadingTo(human, theirs));
        if (off >= 12.0f) continue;
        ahead[aheadCount] = slot;
        aheadOff[aheadCount++] = off;
    }
    // Whom it shoots at: of the opponents near the way it faces, the nearest to that way in its sight. Sight is asked
    // nearest first and no further than needed (a sight test is one of the costliest commands).
    uint32_t chosen = kSlots;
    while (aheadCount > 0 && chosen == kSlots) {
        int nearest = 0;
        for (int i = 1; i < aheadCount; ++i) {
            if (aheadOff[i] < aheadOff[nearest]) nearest = i;
        }
        if (Call(thread, kHasPedClearLosToPed, g.player, BridgeSlotHandle(ahead[nearest])).Bool()) chosen = ahead[nearest];
        --aheadCount;
        ahead[nearest] = ahead[aheadCount], aheadOff[nearest] = aheadOff[aheadCount];
    }
    if (chosen != kSlots && teams) b.humanTarget = chosen, b.humanTargetUntil = now + 4000;
    const uint32_t aimsAt = locked != kSlots ? locked : chosen;
    if (aimsAt != kSlots) b.humanAimsAt = aimsAt, b.humanAimsAtUntil = now + kHumanAimsMs;
}

// Whom a bot comes for because of a play or the human (kSlots: nobody). Called by Called (squad.cpp).
uint32_t BrainCalled(const Member& member, int team) {
    const Brain& b = member.br;
    const unsigned long now = g.lastWork;
    if ((b.play == Play::Collapse || b.play == Play::Flank || b.play == Play::HumanTarget) && now < b.playUntil && b.playTarget != kSlots) return b.playTarget;
    if (TeamOf(0) == team && Teamwork(member) && OrdinalInTeam(member, team) <= 1 && g.br.humanTarget != kSlots && now < g.br.humanTargetUntil) return g.br.humanTarget;
    return kSlots;
}

// Escorting the human with a bag: the first pair of its team stays right by it.
bool BrainEscorts(const Member& member) {
    return member.br.play == Play::Escort;
}

bool BrainLead(void* thread, const Member& member, Spot* where) {
    if (member.br.play != Play::Escort || !g.player || !Living(thread, g.player)) return false;
    *where = Where(thread, g.player);
    return true;
}

void Commander(void* thread, int team, unsigned long now) {
    BrainMatch::Commander& c = g.br.team[team];
    if (now - c.lastThink < 1000) return;
    c.lastThink = now;
    AssignRoles(team);
    Member* mine[kMaxBots];
    int count = 0;
    Spot middle{};
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        LabBot labBot(member.slot);
        if (member.step != Step::Fighting || member.hurt || TeamOf(member.slot) != team) continue;
        mine[count++] = &member;
        middle.x += member.at.x, middle.y += member.at.y, middle.z += member.at.z;
    }
    if (!count) return;
    middle.x /= (float)count, middle.y /= (float)count, middle.z /= (float)count;
    char way[32], text[96];
    // The human's part: its first pair backs its target and escorts it with a bag.
    for (int i = 0; i < count; ++i) {
        Member& member = *mine[i];
        const bool attached = TeamOf(0) == team && Teamwork(member) && OrdinalInTeam(member, team) <= 1;
        if (attached && g.br.humanCarries) {
            if (member.br.play != Play::Escort) {
                GivePlay(member, Play::Escort, kSlots, now + 3600000, now);
                BrainSay(member, "Got your back, take it home!", false, now);
            }
        } else if (member.br.play == Play::Escort) {
            member.br.play = Play::None;
        }
        if (attached && g.br.humanTarget != kSlots && now < g.br.humanTargetUntil && member.target == kSlots && member.br.play == Play::None) {
            GivePlay(member, Play::HumanTarget, g.br.humanTarget, g.br.humanTargetUntil, now);
            BrainSay(member, "On your target!", false, now);
        }
    }
    // A contact: one bot has an opponent under fire. With two free team mates of the best skills: pin and flank;
    // with one: it comes (collapse).
    Member* caller = nullptr;
    for (int i = 0; i < count && !caller; ++i) {
        Member& member = *mine[i];
        if (member.target != kSlots && member.lastClear && member.doing == Doing::Shooting && member.br.play != Play::Flank) caller = &member;
    }
    if (caller && (caller->target != c.contact || now >= c.contactUntil)) {
        Member* helpers[kMaxBots];
        int helping = 0;
        for (int i = 0; i < count; ++i) {
            Member& member = *mine[i];
            const float reach = (member.tk.items & kItemWalkie ? 2.0f : 1.0f) * 45.0f;
            if (&member == caller || !PlaysFor(member) || member.br.play == Play::Escort || member.br.play == Play::FallBack) continue;
            if ((member.target != kSlots && member.lastClear) || Between(member.at, caller->at) > reach) continue;
            if (member.br.play == Play::Crossfire && Between(member.br.playSpot, caller->at) > 25.0f) continue;
            helpers[helping++] = &member;
        }
        const uint32_t contact = caller->target;
        const Spot there = Where(thread, BridgeSlotHandle(contact));
        if (helping >= 2) {
            c.contact = contact, c.contactUntil = now + 15000;
            if (PlaysFor(*caller)) GivePlay(*caller, Play::Pin, contact, now + 15000, now);
            snprintf(text, sizeof text, "Pinning %s %s, flank!", WhoIs(contact), Compass(caller->at, there, way, sizeof way));
            BrainSay(*caller, text, true, now);
            for (int i = 0; i < helping; ++i) {
                Member& helper = *helpers[i];
                if (i < 2) {
                    GivePlay(helper, Play::Flank, contact, now + 15000, now);
                    helper.br.playSide = i == 0 ? 1 : -1;
                    BrainSay(helper, i == 0 ? "Going round the left." : "Taking the right.", true, now);
                } else {
                    GivePlay(helper, Play::Collapse, contact, now + 15000, now);
                }
            }
        } else if (helping == 1) {
            c.contact = contact, c.contactUntil = now + 12000;
            GivePlay(*helpers[0], Play::Collapse, contact, now + 12000, now);
            snprintf(text, sizeof text, "Contact %s!", Compass(caller->at, there, way, sizeof way));
            BrainSay(*caller, text, true, now);
            BrainSay(*helpers[0], "On my way.", true, now);
        }
        c.quietSince = 0;
    }
    if (caller || !count) {
        c.quietSince = 0;
    } else if (!c.quietSince) {
        c.quietSince = now;
    }
    const unsigned long quiet = c.quietSince ? now - c.quietSince : 0;
    // Plays end.
    for (int i = 0; i < count; ++i) {
        Brain& b = mine[i]->br;
        if (b.play != Play::None && b.play != Play::Escort && now >= b.playUntil) b.play = Play::None;
    }
    // A crossfire hold on where fights happen near the team, after a quiet while.
    Member* idle[kMaxBots];
    int idleCount = 0;
    for (int i = 0; i < count; ++i) {
        if (PlaysFor(*mine[i]) && Idle(*mine[i]) && mine[i]->br.role != Role::Point) idle[idleCount++] = mine[i];
    }
    Spot hot{};
    if (quiet >= 15000 && now >= c.crossUntil && idleCount >= 2 && HottestNear(middle, 45.0f, &hot)) {
        Spot places[24];
        const int found = CrossPlaces(hot, places, 24, now);
        int first = -1, second = -1;
        for (int a = 0; a < found && second < 0; ++a) {
            for (int b2 = a + 1; b2 < found && second < 0; ++b2) {
                const float angle = AngleOff(HeadingTo(hot, places[a]), HeadingTo(hot, places[b2]));
                if (angle >= 60.0f && Between(places[a], places[b2]) >= 6.0f) first = a, second = b2;
            }
        }
        if (second >= 0) {
            c.crossUntil = now + 40000;
            c.crossAt = hot;
            for (int k = 0; k < 2; ++k) {
                Member& holder = *idle[k];
                GivePlay(holder, Play::Crossfire, kSlots, now + 40000, now);
                holder.br.playSpot = places[k ? second : first];
                snprintf(text, sizeof text, "Holding %s.", Compass(holder.br.playSpot, hot, way, sizeof way));
                BrainSay(holder, text, true, now);
            }
            idleCount = 0;
        }
    }
    // A gathered push: after a longer quiet while the free bots of the best skills gather short of where fights
    // happen and go in together (in Gang Wars on the territory they go for: BrainRally).
    // (In a round without respawns a team with more alive pushes sooner, and with fewer: modes.inc.)
    const bool sooner = ModesPushSooner(team);
    if (!c.pushUntil && now >= c.noRallyUntil && quiet >= (sooner ? 8000u : 25000u) && idleCount >= (sooner ? 2 : 3) && BrainHotPlace(middle, &hot) &&
        Between(middle, hot) > 30.0f && RallyFor(middle, hot, &c.rally)) {
        c.pushTo = hot, c.pushSince = now, c.pushUntil = now + 45000, c.rallyUntil = now + 25000, c.pushGo = false;
        for (int i = 0; i < idleCount; ++i) GivePlay(*idle[i], Play::Gather, kSlots, c.pushUntil, now);
        snprintf(text, sizeof text, "Group up %s, then we push.", Compass(idle[0]->at, c.rally, way, sizeof way));
        BrainSay(*idle[0], text, true, now);
    }
    if (c.pushUntil) {
        int gathering = 0, there = 0;
        Member* speaker = nullptr;
        for (int i = 0; i < count; ++i) {
            Member& member = *mine[i];
            if (member.br.play != Play::Gather) continue;
            ++gathering;
            if (Between(member.at, c.rally) <= 6.0f) ++there, speaker = &member;
        }
        if (!c.pushGo && gathering && (there >= std::min(3, gathering) || now >= c.rallyUntil)) {
            c.pushGo = true;
            for (int i = 0; i < count; ++i) {
                if (mine[i]->br.play == Play::Gather) GivePlay(*mine[i], Play::Push, kSlots, c.pushUntil, now);
            }
            if (speaker) BrainSay(*speaker, "Go, go!", true, now);
        }
        if (now >= c.pushUntil || (c.pushGo && !gathering && [&] {
                for (int i = 0; i < count; ++i) {
                    if (mine[i]->br.play == Play::Push) return false;
                }
                return true;
            }())) {
            c.pushUntil = 0;
            c.noRallyUntil = now + 60000;
            for (int i = 0; i < count; ++i) {
                if (mine[i]->br.play == Play::Gather || mine[i]->br.play == Play::Push) mine[i]->br.play = Play::None;
            }
        }
    }
}

// Gang Wars: a bot of the best skills on its way to a territory gathers with its team mates short of it first.
// True while it gathers.
bool BrainRally(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& territory, unsigned long now) {
    const int team = TeamOf(member.slot);
    if (!PlaysFor(member) || Between(here, territory) < 30.0f) return false;
    BrainMatch::Commander& c = g.br.team[team];
    if (!c.pushUntil && now < c.noRallyUntil) return false;
    if (!c.pushUntil || Between(c.pushTo, territory) > 10.0f) {
        Spot rally{};
        if (!RallyFor(here, territory, &rally)) return false;
        c.pushTo = territory, c.rally = rally, c.pushSince = now, c.pushUntil = now + 45000, c.rallyUntil = now + 20000, c.pushGo = false;
        char way[32], text[96];
        snprintf(text, sizeof text, "Group up %s before the push.", Compass(here, rally, way, sizeof way));
        BrainSay(member, text, true, now);
    }
    if (c.pushGo) return false;
    if (member.br.play != Play::Gather) GivePlay(member, Play::Gather, kSlots, c.pushUntil, now);
    bool failed = false;
    if (GoBrain(thread, member, handle, here, kGoalRally, "the place its team gathers", c.rally, 5.0f, kSlots, now, &failed)) {
        AimAt(thread, member, handle, territory, now);
        return true;
    }
    if (failed) member.br.play = Play::None;
    return !failed;
}

// Without an opponent: the plays (crossfire, gathering, the push), moving by bounds, and the roles' strong positions.
// True when the brain has the bot this time.
bool BrainIdle(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Brain& b = member.br;
    if (b.judgedTarget != kSlots) {  // (the fight is over: the next one is judged afresh)
        Uncrouch(thread, member, handle);
        b.judged = Judged::None, b.judgedTarget = kSlots;
    }
    if (g.learn) return false;
    if (FallsBack(thread, member, handle, here, now)) return true;
    const int team = TeamOf(member.slot);
    bool failed = false;
    switch (b.play) {
        case Play::Crossfire:
            if (GoBrain(thread, member, handle, here, kGoalCross, "its crossfire place", b.playSpot, 2.0f, kSlots, now, &failed)) {
                Crouch(thread, member, handle);
                AimAt(thread, member, handle, g.br.team[team].crossAt, now);
            }
            if (failed) b.play = Play::None;
            return !failed;
        case Play::Gather:
            if (GoBrain(thread, member, handle, here, kGoalRally, "the place its team gathers", g.br.team[team].rally, 5.0f, kSlots, now, &failed)) {
                AimAt(thread, member, handle, g.br.team[team].pushTo, now);
            }
            if (failed) b.play = Play::None;
            return !failed;
        case Play::Push:
            if (GoBrain(thread, member, handle, here, kGoalPush, "the push with its team", g.br.team[team].pushTo, 6.0f, kSlots, now, &failed) || failed) {
                b.play = Play::None;
                return false;
            }
            return true;
        case Play::Collapse:
        case Play::Flank:
        case Play::HumanTarget:
        case Play::Pin:
            b.play = Play::None;  // (nobody to go for any more)
            break;
        default: break;
    }
    // Moving by bounds: the lead of a pair of the best skills holds, gun forward, while its partner catches up.
    if (b.boundHoldUntil) {
        const Member* partner = TeamGame(team) ? Partner(member, team) : nullptr;
        const bool caught = !partner || partner->step != Step::Fighting || Between(partner->at, here) <= kFollowNear + 1.0f;
        if (caught || now >= b.boundHoldUntil || member.doing != Doing::Exploring) {
            b.boundHoldUntil = 0, b.boundNotBefore = now + (caught ? 6000 : 10000);
            member.lastOrder = 0;
            member.doing = Doing::Nothing;  // (a new leg from here)
            return false;
        }
        AimAt(thread, member, handle, member.goal, now);
        member.legSince = member.progressAt = now, member.progressSpot = here;
        return true;
    }
    if (PlaysFor(member) && TeamGame(team) && !(OrdinalInTeam(member, team) & 1) && member.doing == Doing::Exploring) {
        const Member* partner = Partner(member, team);
        if (partner && partner->following && now >= b.boundNotBefore && Between(partner->at, here) > 12.0f) {
            b.boundHoldUntil = now + 5000;
            ++g.br.playCount[(int)Play::Bound];
            if (Dice(3) == 0) BrainSay(member, "Moving up, cover me.", false, now);
            Call(thread, kClearPedTasks, handle);
            AimAt(thread, member, handle, member.goal, now);
            member.legSince = member.progressAt = now, member.progressSpot = here;
            return true;
        }
    }
    // Anchor and overwatch hold a strong position when nobody is about. With the rework's senses any bot now and then
    // takes a vantage point near by and holds it a while (situation 1: be in the right place first), then moves on;
    // the stronger, the more often.
    const Role holds = (b.role == Role::Overwatch || b.role == Role::Anchor) && RolesFor(member) ? b.role : FreeHoldRole(member);
    const bool holder = holds != Role::None;
    if (!holder && (!HonestSenses() || !NavReady())) return false;
    // Hit since it got there (in the fight that followed, too): the place is known now, so it takes another.
    if (holder && b.post >= 0 && b.postAt && member.hurtAt > b.postAt && !LabOption("staypost")) {
        b.postUntil = now, b.postBurnt = b.post;
        ++g.br.postsLeftHit;
    }
    if (b.post < 0 || now >= b.postUntil) {
        if (b.post >= 0) {
            b.lastPost = b.post;
            Release(member);
            b.postNotBefore = now + (holder ? 10000 : kVantageRestMs + Dice(kVantageRestMs));
            return false;
        }
        if (now < b.postNotBefore) return false;
        if (!holder && Dice(100) >= (uint32_t)kVantagePct[StepOf(member)]) {
            b.postNotBefore = now + kVantageAgainMs;
            return false;
        }
        // (A holder of a team keeps to its place unless it was hit there; in a game of every player for themselves it
        // moves on as anybody does: r400c, a sniper took the same strong position again and again and stood 110 s on
        // one spot. Lab word samepost: as before.)
        const bool keepsPost = holder && (TeamGame(team) || LabOption("samepost"));
        const int index = ChooseStrong(member, here, nullptr, holder ? 60.0f : kVantageWithin, holds == Role::Overwatch, now, keepsPost ? b.postBurnt : b.lastPost);
        if (index < 0) {
            b.postBurnt = -1;  // (no other place near: in a while the known one will do again)
            b.postNotBefore = now + kVantageAgainMs;  // (none free near by: no new search, and its floor probes, at every thought)
            return false;
        }
        // (A strong position where it already stands is no move: after its kill at 20 m r594c Dutch "goes for a strong
        // position to hold (1 m away)" and stood 4.6 s in the open aiming at an empty yard (review 26: film 7:59-8:03, log
        // 662.8-667.4). In a game of every player for themselves one within kPostTooNear is passed over. Lab word nearpost:
        // taken as before.)
        if (!keepsPost && Between(here, g.br.strong[index].at) < kPostTooNear && !LabOption("nearpost")) {
            if (++g.br.postsTooNear <= kHoldsCutLogged)
                Log("squad: %s passes over a strong position %.1f m from where it stands", member.name, Between(here, g.br.strong[index].at));
            b.postNotBefore = now + kVantageAgainMs;
            return false;
        }
        b.post = index;
        b.postAt = 0, b.postBurnt = -1;
        // (Every player for themselves: no team to hold for, so a short hold, then on to the fighting. Review 4, r398c:
        // 40 s on one spot read as a bot. Lab word longpost: as long as in a team game.)
        unsigned long holdMs = kVantageHoldMs + Dice(kVantageHoldMs * 3 / 2);
        if (holder && !TeamGame(team) && !LabOption("longpost")) holdMs = kFreePostMs + Dice(kFreePostMs / 2);
        else if (holder) holdMs = holds == Role::Overwatch ? 45000 : 35000;
        b.postUntil = now + holdMs;
        Claim(member, index, b.postUntil);
        ++g.br.claims;
        if (!holder) ++g.br.vantages;
        else if (!TeamGame(TeamOf(member.slot))) ++g.br.freeHolds;
    }
    const Strong& post = g.br.strong[b.post];
    if (!GoBrain(thread, member, handle, here, kGoalPost, "a strong position to hold", post.at, 2.0f, kSlots, now, &failed)) {
        if (failed) Release(member), b.postNotBefore = now + 15000;
        return !failed;
    }
    // There: its gun on where fights happen; what it sees from here counts for the place.
    const bool arrived = !b.postAt;
    if (arrived) b.postAt = now, b.postEnds = now + kHoldStillFromMs + Dice(kHoldStillMoreMs);
    // Standing still at it with nobody seen, it moves on after 4 to 6.5 s, as from a held angle: r559c Rook stood 15.9 s
    // at a strong position in a game of every player for themselves, nobody in view (film 0:21.6-0:37.5). A team's
    // anchor or overwatch keeps its post. (lastClear outlives the target: on the way here the target is none, and r562c
    // cut 0 posts of 142 on a stale "clear".) Lab word longstill: the whole hold as before.
    const bool targetInSight = member.target != kSlots && member.lastClear;
    if (!arrived && b.postEnds && now >= b.postEnds && !(holder && TeamGame(team)) && member.foesSeen == 0 && !targetInSight &&
        !LabOption("longstill")) {
        if (++g.br.postsCut <= kHoldsCutLogged)
            Log("squad: %s leaves %s with nobody in sight, %.1f s after it got there", member.name, holder ? "the strong position it holds" : "its vantage point",
                (float)(now - b.postAt) / 1000.0f);
        b.postEnds = 0;
        b.postUntil = now;
        return false;
    }
    Spot hot{};
    if (HottestNear(here, 60.0f, &hot) || FightPlace(here, now, &hot)) {
        if (arrived && BlindHold(member, here, hot, "a strong position")) {
            // (Claimed by nobody a while, so no bot walks to it again soon: ChooseStrong. Released below as it is left.)
            g.br.strong[b.post].claimedUntil = now + kBlindPostMs, g.br.strong[b.post].by = kSlots;
            b.postUntil = now;
            return false;
        }
        AimAt(thread, member, handle, hot, now);
    }
    if (now - b.postLookAt >= 2000) {
        b.postLookAt = now;
        if (member.foesSeen > 0) StrongNote(post.at, 0, 1, 0, false);
    }
    return true;
}

// ---- Hooks from squad.cpp -------------------------------------------------------------------------------------

void BrainNewBody(Member& member) {
    Release(member);
    Brain& b = member.br;
    b.judged = Judged::None, b.judgedTarget = kSlots, b.judgedHealth = 0, b.holdsInRow = 0, b.crouched = false;
    if (b.play != Play::Escort) b.play = Play::None;
    b.boundHoldUntil = 0, b.postUntil = 0;
}

// A kill: heat where it happened, a strong position where it was won from, and Match Me's count.
void BrainKill(uint32_t killer, uint32_t victim, const Spot* fell, const Spot* from) {
    if (fell) HeatAdd(*fell, 1.0f);
    if (from) HeatAdd(*from, 0.5f);
    if (fell && from && (Between(*fell, *from) >= 10.0f || from->z - fell->z >= 1.5f)) StrongNote(*from, 1, 0, from->z - fell->z >= 1.5f ? 0.5f : 0.0f, false);
    if (killer == 0 && MemberIn(victim)) ++g.br.humanKills;
    if (victim == 0 && MemberIn(killer)) ++g.br.humanDeaths;
    if (MatchMeOn()) {
        const int lead = g.br.humanKills - g.br.humanDeaths;
        const float live = std::min(1.5f, std::max(-1.5f, (float)(lead / 3) * 0.5f));
        if (live != g.br.live) Log("squad: Match Me: the human is %+d against the bots in this match; bots that appear from now on play %+.1f step(s)", lead, live);
        g.br.live = live;
    }
}

void BrainMatchStart() {
    ProfileRead();
    if (MatchMeOn()) {
        MatchMeRead();
        Log("squad: Match Me: rating %.2f from %d earlier match(es) (%s)", g_matchMeRating, g_matchMeMatches, kSkills[std::min(kSkillCount - 1, std::max(0, (int)std::lround(g_matchMeRating)))].title);
    }
}

void BrainTick(void* thread, unsigned long now) {
    if (!g.br.profileRead) return;
    if (!g.br.seeded && (!g.br.seedAt || now - g.br.seedAt >= 30000)) {
        g.br.seedAt = now ? now : 1, g.br.seeded = SeedStrong();
        if (g.br.seeded) g.br.vantagePoints = SeedVantage();
        if (g.br.vantagePoints > 0) Log("squad: brain: %d vantage point(s) of the nav data added to the strong positions", g.br.vantagePoints);
    }
    if (g.learn || g.parade) return;
    HumanLook(thread, now);
    for (int team = 0; team <= 1; ++team) {
        if (TeamGame(team)) Commander(thread, team, now);
    }
}

void BrainSummary() {
    const BrainMatch& b = g.br;
    int judged = 0, plays = 0;
    for (int n : b.judgedCount) judged += n;
    for (int n : b.playCount) plays += n;
    Log("squad: team brain in that match: %d fight(s) judged (commit %d, hold an angle %d (the opponent showed %d, hit there %d), flank %d, break off %d (got there %d), "
        "third party %d, lie in wait %d (sprung %d)); %d play(s) (pin %d, flank %d, collapse %d, crossfire %d, bounds %d, gather %d, push %d, fall back %d, "
        "escort %d, your target %d); %d strong position(s) known (%d vantage point(s) of the nav data), %d claimed, %d vantage hold(s) with nobody about, %d hold(s) by snipers, marksmen and anchors "
        "outside teams, %d place(s) left after a hit there; %d peek(s) from held angles (%d found the opponent); "
        "%d heat square(s); %d team callout(s); aim-at-a-place task %s",
        judged, b.judgedCount[1], b.judgedCount[2], b.holdsSeen, b.holdsHit, b.judgedCount[3], b.judgedCount[4], b.breaksThere, b.judgedCount[5], b.judgedCount[6],
        b.ambushesSprung, plays, b.playCount[1], b.playCount[2], b.playCount[3], b.playCount[4], b.playCount[5], b.playCount[6], b.playCount[7],
        b.playCount[8], b.playCount[9], b.playCount[10], b.strongCount, b.vantagePoints, b.claims, b.vantages, b.freeHolds, b.postsLeftHit, b.peeks, b.peeksFound, b.heatCount, b.callouts,
        !b.aimTried ? "not used" : b.aimWorks ? "works" : "missing (bots keep the way they face)");
}
