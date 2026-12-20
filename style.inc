// Max Payne 3 KEX, squad.cpp: four bot logics on one shared pad (lab words style1..style4, stylemix; lab games,
// Deathmatch only). Included after cover.inc.
//
// Why (2026-12-16, the owner: "The behavioural bugs ... are symptomatic of a faulty concept"): Think gives one-shot
// orders with holds from ~40 rules in priority order, two to four times a second, and the body stands between them.
// Here a style decides what it wants (a way or a place to move along, or a stand with the gun up) and a shared pad
// drives the body from the frame hook ten times a game second: one stream of the game's aim-move orders toward a point
// a few metres ahead, re-sent when the way turns, the point is near, or the body stalls; the gun fires every frame its
// opponent is in sight and the reaction is over (mind.inc's aim model and bullets); the body is turned onto the aim by
// the fast turn (TurnStep). House rules the pad keeps for every style (the reviewers' rules of thumb): never still in a
// fight unless the style means it, and then not for long (H2); a hit is turned on and fired back at (H3); with nobody
// about it explores toward the fighting, never parks (H4); a reload once the fight is over (H5).
//
// 1 Stick: continuous steering; a way summed from forces (keep its range, strafe and jink, off other opponents' lines).
// 2 Spots: utility-scored places of the nav data within reach (sight of the opponent, low cover, range, exposure to the
//   others, open ground, way); fights from each with pops from its cover, then moves on.
// 3 Plans: goal-oriented action planning (F.E.A.R.): facts of the fight, actions with what they need and give, the
//   cheapest plan of up to three steps to the goal (their fall, or cover when hurt); flanks, flushes, ambushes.
// 4 Moves: a pro's playbook of short timed moves chained one into the next (strafe dance, crouch peek, dive entry,
//   roll out, wide swing, push, back off to reload, arc), picked by the situation, never one move three times.
//
// Lab words arch1..arch4, archmix (arch.inc): four architectures for the whole bot on the same pad, with Stick's
// steering and Moves' playbook as their body's skills.

const char* const kStyleWords[kStyleCount] = {"style0", "style1", "style2", "style3", "style4", "arch1", "arch2", "arch3", "arch4"};
const char* const kStyleNames[kStyleCount] = {"today's", "stick", "spots", "plans", "moves", "tree", "scores", "planner", "player"};
const float kStyleReachTimes = 1.3f;          // a style fights an opponent it sees up to this times its gun's reach
const unsigned long kStyleLostMs = 2500;      // ... and one it lost sight of this long ago at most
const unsigned long kStyleReactForgetMs = 3000;
// The film under any style word (spectate.inc): a picture every kSpecStyleFrameMs of game time, and the camera on the
// next bot (a fighting one first; stylemix: the next style in turn) every kSpecStyleSwitchMs.
const unsigned long kSpecStyleFrameMs = 100, kSpecStyleSwitchMs = 60000;
// ... under an arch word the camera stays on one bot long enough for a clip of a minute and a half (archmix: less,
// so all four are filmed in one match).
const unsigned long kSpecArchSwitchMs = 200000, kSpecArchMixSwitchMs = 150000;
// The virtual player's keys (arch4): a key is held at least this long before another is pressed.
const unsigned long kKeysHoldMs = 140;

// The pad.
const unsigned long kPadEveryMs = 100;        // its legs are looked at this often (game time)
const float kPadAhead = 3.5f;                 // the point it sends the body toward, this far ahead
const float kPadTurnCos = 0.82f;              // a new order when the way turns more than ~35 degrees
const float kPadNear = 1.3f;                  // ... or the point is this near
const unsigned long kPadOrderMostMs = 1500;   // ... or the order is this old
const unsigned long kPadStallMs = 700;        // ... or the body went less than kPadStallMoved since an order this old
const float kPadStallMoved = 0.4f;
const float kPadStill = 0.4f;                 // m/s: slower is still
const unsigned long kPadStillMostMs = 700;    // H2: still this long in a fight without meaning to, the pad moves it
const unsigned long kPadForcedMs = 800;       // ... a strafe this long
const unsigned long kPadAimMs = 1500, kPadAimAgainMs = 1200;  // standing: the aim task this long, sent again this often
const unsigned long kPadStandMostMs = 3000;   // no stand longer than this (the style must want it again)
const unsigned long kPadStandGraceMs = 300;   // ... past its end it waits this long for the style's next thought
const float kPadArrived = 0.9f, kPadPathNext = 1.2f;
const int kPadStallsMost = 3;                 // stalls in a row before the body's task is cleared

void ThinkMark(Member& member, const char* label);  // (squad.cpp)

// The match's style word, read once (the lab words of a game do not change while it runs): 0 none, 1-8 the style or
// architecture every bot plays, kStyleMix stylemix, kArchMix archmix.
int StyleWord() {
    if (g.st.word < 0) {
        g.st.word = LabOption("stylemix") ? kStyleMix : LabOption("archmix") ? kArchMix : kStyleNone;
        for (int s = kStyleStick; s < kStyleCount && !g.st.word; ++s) {
            if (LabOption(kStyleWords[s])) g.st.word = s;
        }
        if (!g.st.word && g.recommended) g.st.word = kArchPlanner;  // (the setting mind = recommended: Recommended)
    }
    return g.st.word;
}

// Any style word, style0 (today's logic with the styles' film) too.
bool StyleWords() {
    if (g.st.words < 0) g.st.words = StyleWord() || LabOption(kStyleWords[kStyleNone]) ? 1 : 0;
    return g.st.words > 0;
}

bool IsArch(int style) { return style >= kArchTree && style < kStyleCount; }

// The next kind of a mix after `now` (the camera's turn): stylemix 1 2 3 4 1 ..., archmix 5 6 7 8 5 ...
int StyleMixNext(int word, int now) {
    const int base = word == kArchMix ? kArchTree : kStyleStick;
    return base + (now >= base && now < base + 4 ? (now - base + 1) % 4 : 0);
}

// The style a bot plays (kStyleNone: Think's own way). Lab word stylemix: slot 1 plays style 1, slot 2 style 2, ...;
// archmix: slot 1 the tree, slot 2 scores, slot 3 the planner, slot 4 the player, slot 5 the tree ...
int StyleOf(const Member& member) {
    if (!g.deathmatch || g.payneKiller || g.learn || g.md.coop || g.parade || g.runAndStun) return kStyleNone;
    const int word = StyleWord();
    if (word == kStyleMix) return kStyleStick + (int)((member.slot + 3) % 4);
    if (word == kArchMix) return kArchTree + (int)((member.slot + 3) % 4);
    return word;
}

// Lab word botprobe: whether the game's bot-player natives have handlers, and their first bytes (nothing is called).
// The project never tried them: if real they would drive a body as a player is driven (buttons and sticks).
void StyleBotProbe() {
    if (g.st.probed) return;
    g.st.probed = true;
    if (!LabOption("botprobe")) return;
    static const struct {
        uint32_t hash;
        const char* name;
    } kBotNatives[] = {{0x2ED349DE, "NETWORK_SET_BOT_PLAYER"}, {0x3D8F266F, "BOT_SET_INPUT"}, {0x03C4F17C, "BOT_UPDATE_INPUT"},
                       {0x834490D1, "TASK_SET_PLAYER_CONTROL"}, {0x0D77CC34, "SIMULATE_PLAYER_INPUT_GAIT"}};
    for (const auto& one : kBotNatives) {
        const auto* code = (const uint8_t*)NativeHandler(one.hash);
        if (!code) {
            Log("style: botprobe: %s (0x%08X) has no handler", one.name, one.hash);
            continue;
        }
        Log("style: botprobe: %s (0x%08X) handler at %p, first bytes %02X %02X %02X %02X %02X %02X %02X %02X", one.name, one.hash, (const void*)code, code[0],
            code[1], code[2], code[3], code[4], code[5], code[6], code[7]);
    }
}

// ---- The pad ----------------------------------------------------------------------------------------------------

// What a style asks of the pad.
void PadWay(StyleState& st, float x, float y, const char* why) {
    const float length = std::sqrt(x * x + y * y);
    if (!(length > 0.01f)) return;
    st.want = kPadMove, st.wantByPlace = false, st.wantX = x / length, st.wantY = y / length, st.why = why;
}
void PadPlace(StyleState& st, const Spot& place, const char* why) {
    if (!st.wantByPlace || BetweenFlat(place, st.wantPlace) > 0.5f) st.arrivedAt = 0, st.pathCount = st.pathNext = 0;
    st.want = kPadMove, st.wantByPlace = true, st.wantPlace = place, st.why = why;
}
// ... a place that is a nav point the last NavReach reached: its way along the links too.
void PadPoint(StyleState& st, int point, const char* why) {
    PadPlace(st, NavSpot(point), why);
    st.pathCount = NavReachWay(point, st.path, (int)(sizeof st.path / sizeof st.path[0]));
    st.pathNext = 0, st.linkStallsAt = -1;
}
void PadStand(StyleState& st, bool crouch, unsigned long ms, unsigned long now, const char* why) {
    if (st.want != kPadStand || st.wantCrouch != crouch) st.padOrderAt = 0;
    st.want = kPadStand, st.wantCrouch = crouch, st.standUntil = now + std::min(ms, kPadStandMostMs), st.why = why, st.standOverTold = false;
}

// Free to take the pad's orders: no move of its own under way (a jump, a roll, a throw, a dive, a vault, a strike, a
// cover pose), not knocked over or getting up.
bool PadFree(void* thread, const Member& member, uint32_t handle, unsigned long now) {
    if (now < member.holdUntil || member.tk.diveStep != kDiveNone || member.carryUntil || member.vaultAt || member.tk.coverPose) return false;
    if (member.doing == Doing::Melee && now - member.lastMelee < kMeleeTakesMs) return false;
    return !Call(thread, kIsPedRagdoll, handle, 0).Bool() && !Call(thread, kIsPedGettingUp, handle).Bool();
}

// Floor at `place`, and a knee-high line to it from the body (each kPadKnee over its floor) clear of the level: the
// game's sight test below runs from the eyes and passes over a low wall or a rail, which the body then pressed against
// (q26 level 41: 14 presses on the pad's steps; drill 03 8.5 s at a knee-high wall 0.4 m off). The line follows the
// floor's rise, so stairs and ramps stay open. Probe not usable: as HasFloor.
const float kPadKnee = 0.45f;
bool PadStepClear(const Spot& here, const Spot& place) {
    float ground = place.z - kNavBody;
    if (!HasFloor(place, &ground)) return false;
    const float from[3] = {here.x, here.y, here.z - kNavBody + kPadKnee}, to[3] = {place.x, place.y, ground + kPadKnee};
    LineHit hit;
    return LineProbe(from, to, kProbeLevel, &hit) != 1;
}

// A point `far` ahead along (x, y) with floor and nothing in the way, or the nearest way round (turned up to 125
// degrees, `side` first). The way it found into (x, y).
bool PadCarrot(void* thread, uint32_t handle, const Spot& here, float* x, float* y, float far, int side, Spot* to) {
    static const float kTurns[] = {0.0f, 30.0f, -30.0f, 60.0f, -60.0f, 90.0f, -90.0f, 125.0f, -125.0f};
    for (const float turn : kTurns) {
        const float a = turn * (float)side / 57.29578f, c = std::cos(a), s = std::sin(a);
        const float wx = *x * c - *y * s, wy = *x * s + *y * c;
        Spot place{here.x + wx * far, here.y + wy * far, here.z};
        const int point = NavReady() ? NavPointAt(place, 1.5f) : -1;
        if (point >= 0) place.z = NavSpot(point).z;
        if (!PadStepClear(here, place) || !Call(thread, kHasPedClearLosToSphere, handle, place.x, place.y, place.z, 0.5f).Bool()) continue;
        *x = wx, *y = wy, *to = place;
        return true;
    }
    return false;
}

void PadOrderMove(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& to, float x, float y, unsigned long now) {
    StyleState& st = member.st;
    ToolkitStand(thread, member, handle);
    if (st.aimWhom) {
        Call(thread, kTaskGoToCoordWhileAimingAtPed, handle, to.x, to.y, to.z, st.aimWhom, kRunGunPace, AimQuiet() ? 0 : 1, 0.5f, 0, AimStraight() ? 0 : 1, 0);
    } else {
        Call(thread, kTaskGoStraightToCoord, handle, to.x, to.y, to.z, kRunGunPace, 20000);
    }
    st.padTo = to, st.padFrom = here, st.padX = x, st.padY = y, st.padOrderAt = now ? now : 1, st.padStanding = false;
    ++g.st.orders[st.style];
}

// A body that stalls twice on the way to the same point of its way, near the link there, could not get along that link:
// it counts for later ways and routes (nav stops) and is left out of them for a while, as DropLink does for routes.
// q26/q30 level 41 drill 09: a run for cover pressed 8.5 s at a wall its way's link went through, ran for the same
// cover 6 s later and pressed there again.
const float kPadLinkNear = 1.0f;
void PadLinkStalled(StyleState& st, const Spot& here, unsigned long now) {
    if (LabOption("drill") && st.wantByPlace && g.st.stallsTold++ < 40) {
        const bool on = st.pathNext >= 1 && st.pathNext < st.pathCount;
        const Spot from = on ? NavSpot(st.path[st.pathNext - 1]) : Spot{}, to = on ? NavSpot(st.path[st.pathNext]) : Spot{};
        Log("style: lab: a stall at (%.1f, %.1f, %.1f) on its way to (%.1f, %.1f, %.1f): way point %d of %d, link (%.1f, %.1f, %.1f) > (%.1f, %.1f, %.1f) "
            "kind %d, %.1f m off it, stall %d there", here.x, here.y, here.z, st.wantPlace.x, st.wantPlace.y, st.wantPlace.z, st.pathNext, st.pathCount,
            from.x, from.y, from.z, to.x, to.y, to.z, on ? NavLinkKind(st.path[st.pathNext - 1], st.path[st.pathNext], nullptr) : -1,
            on ? OffLine(here, from, to) : -1.0f, st.linkStallsAt == st.pathNext ? st.linkStalls + 1 : 1);
    }
    if (!st.wantByPlace || st.pathNext < 1 || st.pathNext >= st.pathCount) return;
    if (st.linkStallsAt != st.pathNext) st.linkStallsAt = st.pathNext, st.linkStalls = 0;
    const int a = st.path[st.pathNext - 1], b = st.path[st.pathNext];
    if (++st.linkStalls != 2 || OffLine(here, NavSpot(a), NavSpot(b)) > kPadLinkNear) return;
    NavStopped(a, b);
    NavShut(a, b, now, kNavShutMs);
    // (The rest of the way went on through that link: straight for the place from here, round what is in the way;
    // q34 drill 09 stalled 4 times more on a link already left out.)
    st.pathCount = st.pathNext, st.linkShutAt = now ? now : 1;
    if (++g.st.linksStalled <= 20) {
        const Spot from = NavSpot(a), to = NavSpot(b);
        Log("style: a body stalled twice on its way's link from (%.1f, %.1f, %.1f) to (%.1f, %.1f, %.1f): left out of ways and routes for %lu s",
            from.x, from.y, from.z, to.x, to.y, to.z, kNavShutMs / 1000);
    }
}

void PadOrderStand(void* thread, Member& member, uint32_t handle, unsigned long now) {
    StyleState& st = member.st;
    if (st.wantCrouch) ToolkitCrouchNow(thread, member, handle, now);
    else ToolkitStand(thread, member, handle);
    if (st.padStanding && now - st.padOrderAt < kPadAimAgainMs) return;
    if (st.aimWhom) {
        Call(thread, kTaskAimGunAtPed, handle, st.aimWhom, (int)kPadAimMs, 0);
    } else {
        const Spot& at = st.wantPlace;
        Call(thread, kTaskAimGunAtCoord, handle, at.x, at.y, at.z, (int)kPadAimMs, 0);
    }
    if (!st.padStanding) ++g.st.stands[st.style];
    st.padStanding = true, st.padOrderAt = now ? now : 1, st.padFrom = Where(thread, handle);
    ++g.st.orders[st.style];
}

// The gun, every frame: the body turned onto its opponent (the fast turn), and a round whenever the gun's rate, the
// magazine, the aim and the line allow (mind.inc MindRunFire), once its reaction is over.
void PadGun(void* thread, Member& member, uint32_t handle, unsigned long now) {
    StyleState& st = member.st;
    if (!st.aimWhom || member.tk.diveStep != kDiveNone || member.tk.coverPose || now < member.holdUntil || member.carryUntil || !Living(thread, st.aimWhom)) return;
    const Spot here = Where(thread, handle), there = Where(thread, st.aimWhom);
    if (!st.slowTurn && FacingOff(thread, handle, here, there) > kGunCone * 0.5f) TurnStep(thread, member, handle, here, there, now);
    if (now < st.fireFrom || !member.lastClear || member.target != st.aimSlot || member.doing == Doing::Melee) return;
    if (st.holdFire) return;  // (the virtual player's trigger is up: arch.inc PlayerFrame)
    Mind& mi = member.mi;
    mi.legWhom = st.aimWhom;
    if (mi.trackWhom != st.aimWhom) mi.trackWhom = st.aimWhom, mi.trackSince = now;
    const MindLeg was = mi.leg;
    mi.leg = st.padStanding ? kLegStand : kLegMove;  // (the aim model's spread: standing is steadier)
    const int before = g.mi.bulletsFired;
    MindRunFire(thread, member, handle, now);
    mi.leg = was;
    if (g.mi.bulletsFired != before) ++g.st.shots[st.style];
}

// The way across the line from the body to its aim, to the `side` (1 left, -1 right), into (x, y); false without one.
bool PadAcross(void* thread, const StyleState& st, const Spot& here, int side, float* x, float* y) {
    if (!st.aimWhom) return false;
    const Spot there = Where(thread, st.aimWhom);
    return MoveWay(there.x - here.x, there.y - here.y, side, 0.0f, x, y);
}

// A turn of `off` degrees the short way round (-180 to 180).
float ShortTurn(float off) { return std::fmod(off + 540.0f, 360.0f) - 180.0f; }

// The virtual player's keys (arch4): a way snapped to the nearest of the eight ways of a keyboard round its `view`; a
// new key only once the last was held kKeysHoldMs.
void PadKeys(StyleState& st, float view, float* x, float* y, unsigned long now) {
    const float off = ShortTurn(HeadingTo(Spot{0, 0, 0}, Spot{*x, *y, 0}) - view);
    const float key = std::round(off / 45.0f) * 45.0f;
    if (!st.keysAt || (key != st.keysAngle && now - st.keysAt >= kKeysHoldMs)) {
        if (st.keysAt) ++g.ar.keyChanges;
        st.keysAngle = key, st.keysAt = now ? now : 1;
    }
    LookPoint(view + st.keysAngle, 0, 0, x, y, 1.0f);
}

// Lab word padvault: the pad's ways (a place to fight from, cover, a flank) may cross waist-high walls by the nav
// data's vault links, as a player's would, where they were walked round before (vaults came only on hunt and roam routes,
// a001-a011: the fight's ways never vaulted).
bool PadVaults() { return g.recommended || LabOption("padvault"); }

// Lab word calm, the move layer's variant B (as players move, not a jink every second): strafe legs of 1.4 to 3.2 s;
// at a leg's end two times in five it stops to aim 0.7 to 1.5 s (crouched past kCalmLowFrom); a hit ends that at once.
bool CalmOn() { return g.recommended || LabOption("calm"); }
const float kCalmLowFrom = 18.0f;

// Lab word calm, once a minute of the match (the game is closed at a lab run's end, before match summaries).
void CalmTell(unsigned long now) {
    ArchMatch& m = g.ar;
    if (now - m.calmToldAt < 60000 || !(m.calmFightMs[0] + m.calmFightMs[1])) return;
    m.calmToldAt = now;
    const float on = (float)m.calmFightMs[1] / 60000.0f, off = (float)m.calmFightMs[0] / 60000.0f;
    Log("calm: so far: side flips a fighting minute: calm %.1f (%d in %.1f min), others %.1f (%d in %.1f min); stops to aim %d",
        on > 0 ? (float)m.calmFlips[1] / on : 0.0f, m.calmFlips[1], on, off > 0 ? (float)m.calmFlips[0] / off : 0.0f, m.calmFlips[0], off, m.calmPlants);
}

// The link to its way's next point is a vault link not yet crossed: where it crosses into `via`.
bool PadVaultNext(const StyleState& st, Spot* via) {
    if (st.pathNext < 1 || st.pathNext >= st.pathCount) return false;
    return NavLinkKind(st.path[st.pathNext - 1], st.path[st.pathNext], via) == kNavVaultLink;
}

// Over the wall once its body is at the crossing: turned to the far side first (the game's pace), then the players'
// vault clip and the carry (VaultCarry). True while it turns or vaults. A vault it cannot face is given up
// (ClimbGivenUp) and the way goes on past the point.
bool PadVault(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    StyleState& st = member.st;
    Spot via{};
    if (member.carryUntil || !PadVaults() || !PadVaultNext(st, &via)) return false;
    const int from = st.path[st.pathNext - 1], into = st.path[st.pathNext];
    if (BetweenFlat(here, via) > kNavVaultFrom || std::fabs(here.z - NavSpot(from).z) > 1.2f) return false;
    const Spot to = NavSpot(into);
    if (ClimbGivenUp(member, here, to, now)) {
        ++st.pathNext;
        return false;
    }
    if (TurnsToClimb(thread, member, handle, here, to, now)) return true;
    const bool clip = VaultCarry(thread, member, handle, here, to, into, now);
    ++st.pathNext;
    st.padOrderAt = 0;
    const int vaults = ++g.ar.padVaults;
    if (vaults <= 12 || LabOption("vaultlog") || SpecFollows(member)) {
        Log("style: %s vaults a waist-high wall at (%.1f, %.1f, %.1f) on its way while it %s%s", member.name, via.x, via.y, via.z, st.why,
            clip ? ", the players' vault" : ", the game's climb (no clip)");
    }
    return true;
}

// The legs, every kPadEveryMs: the body kept on the style's way, or standing as it wants; a stall is gone round; a body
// left still in a fight is moved (H2).
void PadLegs(void* thread, Member& member, uint32_t handle, unsigned long now) {
    StyleState& st = member.st;
    const int s = st.style;
    const Spot here = Where(thread, handle);
    const float speed = Call(thread, kGetPedSpeed, handle).Float();
    // (The match's measures: time in fights, still in them, metres gone.)
    if (st.lastHere.x != 0.0f || st.lastHere.y != 0.0f) {
        const float moved = BetweenFlat(here, st.lastHere);
        if (moved < 3.0f) g.st.metres[s] += moved;
    }
    st.lastHere = here;
    g.st.fightMs[s] += kPadEveryMs;
    g.ar.calmFightMs[CalmOn() ? 1 : 0] += kPadEveryMs;
    CalmTell(now);
    if (speed < kPadStill) g.st.stillMs[s] += kPadEveryMs;
    if (!PadFree(thread, member, handle, now)) {
        st.padOrderAt = 0, st.stillSince = 0;  // (an order at once when it is free again)
        return;
    }
    float x = 0, y = 0, far = kPadAhead;
    bool exact = false;  // (the point is a nav point of its way: no look for floor or what is in the way)
    Spot to{};
    const bool standing = st.want == kPadStand && now < st.standUntil + kPadStandGraceMs;
    // H2: still in a fight without meaning to (a stand it no longer renews, or an order that does not move it): the pad
    // strafes it across its opponent's line.
    if (!standing && speed < kPadStill && st.padOrderAt && now - st.padOrderAt >= kPadStallMs) {
        if (!st.stillSince) st.stillSince = now;
    } else {
        st.stillSince = 0;
    }
    if (st.stillSince && now - st.stillSince >= kPadStillMostMs && now >= st.forcedUntil) {
        st.forcedUntil = now + kPadForcedMs, st.forcedSide = -st.forcedSide, st.stillSince = 0, st.padOrderAt = 0;
        ++g.st.leftStill[s];
        if (g.st.leftStill[s] <= 10 || LabOption("stylelog")) {
            Log("style: %s (%s) is still in a fight while it %s: the pad moves it", member.name, kStyleNames[s], st.why);
        }
        if (++st.padStalls >= kPadStallsMost) {
            ClearNow(thread, handle);
            st.padStalls = 0;
            ++g.st.unstuck[s];
            Log("style: %s (%s) did not move for %d orders in a row: its task is cleared", member.name, kStyleNames[s], kPadStallsMost);
        }
    }
    if (now < st.forcedUntil && st.aimWhom) {
        PadAcross(thread, st, here, st.forcedSide, &x, &y);
    } else if (standing) {
        PadOrderStand(thread, member, handle, now);
        return;
    } else if (st.want == kPadStand || (st.wantByPlace && st.arrivedAt)) {
        // (A stand that ran out, or a place reached and nothing new wanted yet: a strafe until the style says more.)
        if (PadAcross(thread, st, here, st.side, &x, &y)) far = 2.5f;
        if (st.want == kPadStand && !st.standOverTold) st.standOverTold = true, ++g.st.leftStill[s];
        if (x == 0.0f && y == 0.0f) {
            PadOrderStand(thread, member, handle, now);
            return;
        }
    } else if (st.wantByPlace) {
        // (Along its way's nav points, the next one not yet reached; then straight to the place.)
        if (PadVault(thread, member, handle, here, now)) return;
        const bool vaults = PadVaults();
        Spot via{};
        while (st.pathNext < st.pathCount && BetweenFlat(here, NavSpot(st.path[st.pathNext])) < kPadPathNext && !(vaults && PadVaultNext(st, &via))) ++st.pathNext;
        const Spot next = st.pathNext < st.pathCount ? NavSpot(st.path[st.pathNext]) : st.wantPlace;
        const float left = BetweenFlat(here, st.wantPlace);
        if (left < kPadArrived) {
            if (!st.arrivedAt) st.arrivedAt = now ? now : 1;
            PadOrderStand(thread, member, handle, now);
            return;
        }
        x = next.x - here.x, y = next.y - here.y;
        const float length = std::sqrt(x * x + y * y);
        if (length < 0.05f) return;
        x /= length, y /= length;
        if (length <= kPadAhead + 0.5f) far = length, to = next, exact = st.pathNext < st.pathCount;
    } else {
        x = st.wantX, y = st.wantY;
        if (st.keys) PadKeys(st, member.ar.view, &x, &y, now);
    }
    if (x == 0.0f && y == 0.0f) return;
    // (A new order only when the body stalled, the way turned, the point is near or the order is old.)
    bool stalled = false;
    if (st.padOrderAt && !st.padStanding) {
        stalled = now - st.padOrderAt >= kPadStallMs && BetweenFlat(here, st.padFrom) < kPadStallMoved;
        const bool turned = x * st.padX + y * st.padY < kPadTurnCos;
        if (!stalled && !turned && now - st.padOrderAt < kPadOrderMostMs && BetweenFlat(here, st.padTo) >= kPadNear) return;
    }
    if (stalled) {
        st.padSide = -st.padSide;
        ++g.st.stalls[s];
        PadLinkStalled(st, here, now);
        exact = false;  // (its own way's point did not take it on: round what is in the way)
    } else if (!st.stillSince) {
        st.padStalls = 0;
    }
    if (!exact) {
        // (Boxed in that way from here a moment ago: the same probes would find nothing again.)
        if (now < st.boxedTill && BetweenFlat(here, st.boxedAt) < 0.3f && x * st.boxedX + y * st.boxedY >= kPadTurnCos && far <= st.boxedFar) {
            PadOrderStand(thread, member, handle, now);
            return;
        }
        if (!PadCarrot(thread, handle, here, &x, &y, far, st.padSide, &to)) {
            st.padSide = -st.padSide;
            if (!PadCarrot(thread, handle, here, &x, &y, std::min(far, 1.5f), st.padSide, &to)) {
                st.boxedAt = here, st.boxedX = x, st.boxedY = y, st.boxedFar = far, st.boxedTill = now + kPadAimAgainMs;
                PadOrderStand(thread, member, handle, now);
                return;
            }
        }
    }
    PadOrderMove(thread, member, handle, here, to, x, y, now);
}

void PlayerFrame(void* thread, Member& member, uint32_t handle, unsigned long now);  // (arch.inc)

// Every frame (SquadFrame): each styled bot that has its fight.
void StyleFrame(void* thread, unsigned long now) {
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        StyleState& st = member.st;
        if (!st.fight || member.hurt || member.step != Step::Fighting) continue;  // (st.fight only with a style)
        LabBot labBot(member.slot);
        const uint32_t handle = BridgeSlotHandle(member.slot);
        if (!handle || !Living(thread, handle)) continue;
        if (st.style == kArchPlayer) PlayerFrame(thread, member, handle, now);
        TurnLimit(thread, member, handle, now);
        PadGun(thread, member, handle, now);
        if (now - st.frameAt < kPadEveryMs && now >= st.frameAt) continue;
        st.frameAt = now;
        PadLegs(thread, member, handle, now);
    }
}

// ---- What all styles share -------------------------------------------------------------------------------------

// A fight a style takes: an opponent it sees within reach, lost from sight a moment ago, or one who just hit it.
bool StyleFights(const Member& member, uint32_t target, unsigned long now) {
    if (target == kSlots || !member.weapon) return false;
    if (member.lastDistance > member.weapon->range * member.tk.rangeTimes * kStyleReachTimes) return false;
    if (member.lastClear) return true;
    if (member.mi.whoHit == target && now < member.mi.whoHitUntil) return true;
    return member.lastClearWhom == target && now - member.lastClearAt < kStyleLostMs;
}

// H5: a reload once the fight is over, with a third of the magazine or more gone.
// A reload now, as mind.inc MindShootAt does on an empty magazine; how long it takes.
unsigned long StyleReloadNow(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Mind& mi = member.mi;
    const unsigned long takes = ReloadMs(member);
    Call(thread, kReloadPedWeapons, handle);
    mi.reloadUntil = now + takes, mi.magLeft = MagSize(member);
    ++g.mi.reloads;
    return takes;
}
void StyleReload(void* thread, Member& member, uint32_t handle, unsigned long now) {
    const Mind& mi = member.mi;
    if (now < mi.reloadUntil || mi.magLeft <= 0 || mi.magLeft * 3 > MagSize(member) * 2) return;
    StyleReloadNow(thread, member, handle, now);
}

// A strike would go: one in its line of fire at arm's length, in front of it, the last strike long enough ago.
bool StyleStrikeNear(void* thread, const Member& member, uint32_t handle, const Spot& here, uint32_t targetHandle, unsigned long now) {
    if (!member.lastClear || member.lastDistance > member.traits->strikes || now - member.lastMelee < kMeleeEveryMs) return false;
    return FacingOff(thread, handle, here, Where(thread, targetHandle)) <= kStrikeFaces;
}

// A strike at arm's length, at one in front of it.
bool StyleStrike(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    if (!StyleStrikeNear(thread, member, handle, here, targetHandle, now)) return false;
    ToolkitStand(thread, member, handle);
    Call(thread, kTaskMeleeLite, handle, targetHandle, 1);
    member.lastMelee = member.lastOrder = now;
    member.holdUntil = now + kMeleeSwingMs, member.holdWhy = "style: a strike";
    member.doing = Doing::Melee, member.target = target;
    member.st.padOrderAt = 0;
    ++g.st.melee[member.st.style];
    return true;
}

// The way to the opponent on the flat (unit), and how far.
float StyleToward(const Spot& here, const Spot& there, float* x, float* y) {
    *x = there.x - here.x, *y = there.y - here.y;
    const float length = std::sqrt(*x * *x + *y * *y);
    if (length > 0.05f) *x /= length, *y /= length;
    else *x = 0, *y = 1;
    return length;
}

// The range it likes to fight from with its gun.
float StyleIdeal(const Member& member) { return std::max(8.0f, std::min(22.0f, member.weapon->shootWithin * member.tk.rangeTimes * 0.7f)); }

// A hit since the style last looked (once per hit).
bool StyleNewHit(Member& member) {
    if (member.dm.hitAt == member.st.hitAt) return false;
    member.st.hitAt = member.dm.hitAt;
    return member.dm.hitAt != 0;
}

int StyleOtherFoes(const Member& member, uint32_t target, unsigned long now, Spot* at);

// A push away from the other opponents it knows of within `within` m (their lines of fire), summed into (x, y).
void StyleOthers(const Member& member, uint32_t target, const Spot& here, float within, float weight, unsigned long now, float* x, float* y) {
    Spot foes[kSlots];
    const int count = StyleOtherFoes(member, target, now, foes);
    for (int i = 0; i < count; ++i) {
        const Spot& at = foes[i];
        const float dx = here.x - at.x, dy = here.y - at.y, d = std::sqrt(dx * dx + dy * dy);
        if (d < 0.5f || d > within) continue;
        *x += dx / d * weight * (1.0f - d / within), *y += dy / d * weight * (1.0f - d / within);
    }
}

// What a style asks of the pad, put by the way (tx, ty) to its opponent: `in` toward them (below 0: away), `across`
// to their left of it (below 0: right).
void PadMix(StyleState& st, float tx, float ty, float in, float across, const char* why) { PadWay(st, tx * in - ty * across, ty * in + tx * across, why); }

// In toward its range when farther, out when nearer: at most `most` of the way.
float StyleRadial(const Member& member, float d, float most) { return std::max(-most, std::min(most, (d - StyleIdeal(member)) / 6.0f)); }

// A side that flips (a jink), until a time `from` to `to` ms from now.
void StyleJink(int& side, unsigned long& until, unsigned long now, unsigned long from, unsigned long to) {
    side = -side, until = now + MindSpan(from, to);
    ++g.ar.calmFlips[CalmOn() ? 1 : 0];
}

// Hit while strafing: the other way at once (calm: a longer leg, and no longer stopped to aim).
void StickHit(StyleState& st, unsigned long now) {
    const bool calm = CalmOn();
    st.planted = false;
    StyleJink(st.side, st.sideUntil, now, calm ? 900 : 450, calm ? 1800 : 1350);
}

// The places of the other opponents it knows of (not `target`) into `at` (kSlots of room); how many.
int StyleOtherFoes(const Member& member, uint32_t target, unsigned long now, Spot* at) {
    int count = 0;
    for (uint32_t s = 0; s < kSlots; ++s) {
        if (s != target && s != member.slot && Knows(member, s, now)) at[count++] = member.mi.know[s];
    }
    return count;
}

// How many of `foes` within `within` m of the nav point `p` (at `place`) see a body standing there.
int StyleSeenBy(int p, const Spot& place, const Spot* foes, int count, float within) {
    int seen = 0;
    for (int i = 0; i < count; ++i) {
        if (Between(foes[i], place) <= within && NavSeenFrom(p, foes[i], false)) ++seen;
    }
    return seen;
}

// ---- Style 1, Stick: continuous steering -------------------------------------------------------------------------

// The steering itself (Stick's, and the architectures' strafe): a jink every half to one and a third seconds; its range
// kept, in when far, out when near, never straight at them nor straight away; off the other opponents' lines.
void StickSteer(Member& member, uint32_t target, const Spot& here, const Spot& there, unsigned long now) {
    StyleState& st = member.st;
    float tx, ty;
    const float d = StyleToward(here, there, &tx, &ty);
    const bool calm = CalmOn();
    if (now >= st.sideUntil) {
        if (calm && !st.planted && Dice(5) < 2) {
            st.planted = true, st.plantLow = d > kCalmLowFrom, st.sideUntil = now + MindSpan(700, 1500);
            ++g.ar.calmPlants;
        } else {
            st.planted = false;
            StyleJink(st.side, st.sideUntil, now, calm ? 1400 : 450, calm ? 3200 : 1350);
        }
    }
    if (st.planted) {
        PadStand(st, st.plantLow, st.sideUntil - now, now, st.plantLow ? "crouches to aim" : "stops to aim");
        return;
    }
    const float radial = StyleRadial(member, d, 0.8f);
    float x = tx * radial - ty * (float)st.side, y = ty * radial + tx * (float)st.side;  // (as PadMix, before the others' push)
    StyleOthers(member, target, here, 20.0f, 0.6f, now, &x, &y);
    PadWay(st, x, y, radial > 0.3f ? "closes in strafing" : radial < -0.3f ? "backs off strafing" : "strafes at its range");
}

void StickThink(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle, unsigned long now) {
    StyleState& st = member.st;
    const bool hit = StyleNewHit(member);
    if (hit) StickHit(st, now);  // (and at once when hit)
    if (hit && ToolkitRoll(thread, member, handle, here, targetHandle, now)) {
        ++g.st.rolls[st.style];
        return;
    }
    StickSteer(member, target, here, there, now);
}

// ---- Style 2, Spots: utility-scored places ------------------------------------------------------------------------

const float kSpotWithin = 16.0f;
const int kSpotLook = 96;
const unsigned long kSpotKeepMs = 1500;
const unsigned long kSpotPopUpFromMs = 700, kSpotPopUpToMs = 1400, kSpotDownFromMs = 500, kSpotDownToMs = 1000;

// The best place to fight `there` from within kSpotWithin of way: seen standing (it can shoot), hidden crouched (low
// cover), at its range, out of the other opponents' sight, not in the open, not far, not one it fought from lately.
int SpotsChoose(const Member& member, const Spot& here, const Spot& there, uint32_t target, bool hurt, unsigned long now, bool* cover) {
    const int from = NavReady() ? NavPointAt(here, 3.0f) : -1;
    if (from < 0) return -1;
    int out[kSpotLook];
    float way[kSpotLook];
    const int count = NavReach(from, kSpotWithin, out, way, kSpotLook, !PadVaults(), now);
    const float ideal = StyleIdeal(member);
    Spot foes[kSlots];
    const int foeCount = StyleOtherFoes(member, target, now, foes);
    int best = -1;
    float bestScore = -1e9f;
    bool bestCover = false;
    for (int i = 0; i < count; ++i) {
        if (way[i] < 2.5f) continue;
        const int p = out[i];
        const Spot at = NavSpot(p);
        const bool seenStanding = NavSeenFrom(p, there, false), seenCrouched = NavSeenFrom(p, there, true);
        const bool low = seenStanding && !seenCrouched;
        float score = seenStanding ? 3.0f : hurt ? 3.0f : -2.0f;
        if (low) score += 4.0f;
        const float d = BetweenFlat(at, there);
        score -= std::fabs(d - ideal) / 6.0f;
        if (d < 5.0f) score -= 3.0f;
        score -= 1.5f * (float)StyleSeenBy(p, at, foes, foeCount, 40.0f);
        score -= 2.0f * NavOpenness(p) + 0.12f * way[i];
        if (at.z > there.z + 1.5f) score += 0.8f;
        if (NavFlags(p) & kNavCover) score += 1.0f;
        for (int k = 0; k < member.st.lastSpotCount && k < kStylePath; ++k) {
            if (BetweenFlat(at, member.st.lastSpots[k]) < 3.0f) score -= 3.0f;
        }
        score += (float)Dice(50) / 100.0f;
        if (score > bestScore) best = p, bestScore = score, bestCover = low;
    }
    *cover = bestCover;
    return best;
}

void SpotsThink(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle, unsigned long now) {
    StyleState& st = member.st;
    const bool hit = StyleNewHit(member);
    const bool at = st.spot >= 0 && st.arrivedAt;
    const bool hurt = Well(member.health) < 0.4f;
    if (at && st.spotCover && hit && st.popUp) {  // (hit while up: down behind its cover at once)
        st.popUp = false, st.popUntil = now + MindSpan(kSpotDownFromMs, kSpotDownToMs);
    }
    // (A new place when it has none, its time there is up, its pops are done, or it is hit at a place without cover;
    // never within kSpotKeepMs of the last choice but for the first: hits on the way do not turn it round.)
    const bool due = st.spot < 0 || now >= st.spotUntil || (at && st.pops >= st.popsMost) || (hit && at && !st.spotCover);
    const bool done = due && (st.spot < 0 || now - st.spotAt >= kSpotKeepMs);
    if (done) {
        if (st.spot >= 0) {
            st.lastSpots[st.lastSpotCount % kStylePath] = NavSpot(st.spot);
            ++st.lastSpotCount;
        }
        bool cover = false;
        const int spot = SpotsChoose(member, here, there, target, hurt, now, &cover);
        st.spot = spot, st.spotCover = cover, st.spotAt = now, st.pops = 0, st.popsMost = 2 + (int)Dice(3), st.popUp = true;
        if (spot >= 0) {
            PadPoint(st, spot, cover ? "goes to a place with low cover" : "goes to a place to fight from");
            st.spotUntil = now + 2000 + (unsigned long)(BetweenFlat(here, NavSpot(spot)) * 450.0f) + 6000;
            ++g.st.spots;
            if (cover) ++g.st.spotsCover;
            if (g.st.spots <= 20 || LabOption("stylelog")) {
                Log("style: %s (spots) takes a place %.0f m off, %.0f m from slot %u%s", member.name, BetweenFlat(here, NavSpot(spot)),
                    BetweenFlat(NavSpot(spot), there), (unsigned)target, cover ? ", low cover" : "");
            }
        } else {  // (no nav data here: a strafe at its range)
            st.spotUntil = now + 1500;
            StickThink(thread, member, handle, here, there, target, targetHandle, now);
            return;
        }
    }
    if (!st.arrivedAt) {
        // (On the way: a grenade at one it lost behind something now and then.)
        if (!member.lastClear && member.grenades > 0 && ThrowGrenade(thread, member, handle, here, target, targetHandle, now)) ++g.st.grenades[st.style];
        return;  // (the pad goes there, gun up)
    }
    if (st.spotCover) {
        // (Pops: up and firing, then down behind the low cover, then up again.)
        if (now >= st.popUntil) {
            st.popUp = !st.popUp;
            st.popUntil = now + (st.popUp ? MindSpan(kSpotPopUpFromMs, kSpotPopUpToMs) : MindSpan(kSpotDownFromMs, kSpotDownToMs));
            if (st.popUp) ++st.pops, ++g.st.pops;
        }
        PadStand(st, !st.popUp, st.popUntil - now, now, st.popUp ? "pops up from its cover" : "is down behind its cover");
        return;
    }
    // (No cover there: it shuffles on its place, side to side, then moves on.)
    if (now >= st.sideUntil) StyleJink(st.side, st.sideUntil, now, 500, 800), ++st.pops;
    float tx, ty;
    StyleToward(here, there, &tx, &ty);
    PadMix(st, tx, ty, 0.0f, (float)st.side, "shuffles on its place");
}

// ---- Style 3, Plans: goal-oriented action planning -----------------------------------------------------------------

const float kPlanNear = 10.0f, kPlanKnownWithin = 35.0f;
// (A plan is looked at again at least every kPlanRethinkMs; a step lasts kActMostMs at most; a failed action is left out
// kActBarredMs.)
const unsigned long kPlanRethinkMs = 4800, kActMostMs = 6000, kActBarredMs = 5000;
const char* const kActNames[kActCount] = {"engage", "push", "approach", "flank", "flush", "ambush", "cover", "retreat"};
struct PlanAction {
    uint32_t needs, needsNot, gives, takes;
    int cost;
};
const PlanAction kPlanActions[kActCount] = {
    {kFactSee | kFactInRange, 0, kFactDown, 0, 2},                                  // engage: fight it out
    {kFactSee, kFactInRange, kFactInRange | kFactNear, 0, 4},                       // push: in under fire
    {kFactKnown, kFactSee, kFactSee | kFactInRange, 0, 7},                          // approach: Think's way there
    {kFactKnown, kFactSee | kFactHurt, kFactSee | kFactInRange, 0, 4},              // flank: round to their side
    {kFactKnown | kFactGren, kFactSee | kFactNear, kFactSee, kFactGren, 4},        // flush: a grenade, then the fight
    {kFactKnown | kFactCloser, kFactSee, kFactSee | kFactInRange, 0, 5},           // ambush: wait for them, aimed
    {kFactHurt | kFactSee, 0, kFactCovered, kFactSee, 2},                           // cover: out of their sight, crouched
    {kFactHurt, kFactCovered, kFactCovered, kFactSee | kFactNear, 3},               // retreat: away, out of sight
};

// The cheapest plan of at most kStylePlanMost steps from `now` to `goal` (all its facts), depth first over every
// order of actions (8^3 at most): the best one so far into `plan`, its length into `best`.
void PlanWalk(uint32_t now, uint32_t goal, uint32_t barred, int depth, int cost, int* steps, int* best, int* bestCost, int* plan) {
    if ((now & goal) == goal && depth > 0) {
        if (cost < *bestCost) {
            *bestCost = cost, *best = depth;
            for (int i = 0; i < depth; ++i) plan[i] = steps[i];
        }
        return;
    }
    if (depth == kStylePlanMost || cost >= *bestCost) return;
    for (int a = 0; a < kActCount; ++a) {
        const PlanAction& act = kPlanActions[a];
        if ((barred >> a) & 1u || (now & act.needs) != act.needs || (now & act.needsNot)) continue;
        const uint32_t next = (now | act.gives) & ~act.takes;
        if (next == now) continue;
        steps[depth] = a;
        PlanWalk(next, goal, barred, depth + 1, cost + act.cost, steps, best, bestCost, plan);
    }
}
int PlanFor(uint32_t facts, uint32_t goal, uint32_t barred, int* plan) {
    int best = 0, bestCost = 1 << 30, steps[kStylePlanMost];
    PlanWalk(facts, goal, barred, 0, 0, steps, &best, &bestCost, plan);
    return best;
}

// An action that failed (no place for it, no throw) is left out of plans for kActBarredMs.
void PlanBar(StyleState& st, int act, unsigned long now) {
    st.barred = (now < st.barredUntil ? st.barred : 0) | 1u << act, st.barredUntil = now + kActBarredMs;
}

// Where it stands (the nav point under it), its opponent at `there` does not see it crouched.
bool StyleHidden(const Spot& here, const Spot& there) {
    const int point = NavReady() ? NavPointAt(here, 2.0f) : -1;
    return point >= 0 && !NavSeenFrom(point, there, true);
}

uint32_t PlanFacts(const Member& member, uint32_t target, const Spot& here, const Spot& there, unsigned long now) {
    uint32_t facts = 0;
    const float d = member.lastDistance;
    if (member.lastClear) facts |= kFactSee;
    if (d <= kPlanNear) facts |= kFactNear;
    if (d <= member.weapon->range * member.tk.rangeTimes) facts |= kFactInRange;
    if (Well(member.health) < 0.4f && HitLately(member, now)) facts |= kFactHurt;
    if (member.grenades > 0) facts |= kFactGren;
    if (Knows(member, target, now) || member.lastClear) facts |= kFactKnown;
    if (member.st.lastDistance > 0.0f && d < member.st.lastDistance - 1.0f && d < 25.0f) facts |= kFactCloser;
    if (StyleHidden(here, there)) facts |= kFactCovered;
    return facts;
}

// A nav point within `within` m of way that serves the action: flank (sees where they are from 50-120 degrees off its
// line to them, 8-22 m from them), cover (hidden from them crouched, within 10 m), retreat (hidden standing, farther from
// them than it is now).
int PlanPlace(const Member& member, int act, const Spot& here, const Spot& there, uint32_t target, unsigned long now) {
    const int from = NavReady() ? NavPointAt(here, 3.0f) : -1;
    if (from < 0) return -1;
    int out[kSpotLook];
    float way[kSpotLook];
    const float within = act == kActFlank ? 26.0f : act == kActCover ? 10.0f : 16.0f;
    const int count = NavReach(from, within, out, way, kSpotLook, !PadVaults(), now);
    const float awayNow = BetweenFlat(there, here), headingHere = HeadingTo(there, here);
    Spot foes[kSlots];
    const int foeCount = StyleOtherFoes(member, target, now, foes);
    int best = -1;
    float bestScore = -1e9f;
    for (int i = 0; i < count; ++i) {
        if (way[i] < 2.0f) continue;
        const int p = out[i];
        const Spot at = NavSpot(p);
        float score = -0.1f * way[i] - NavOpenness(p);
        if (act == kActFlank) {
            const float d = BetweenFlat(there, at), angle = AngleOff(HeadingTo(there, at), headingHere);
            if (angle < 50.0f || angle > 120.0f || d < 8.0f || d > 22.0f || !NavSeenFrom(p, there, false)) continue;
            score += 2.0f - std::fabs(angle - 80.0f) / 30.0f;
        } else if (act == kActCover) {
            if (NavSeenFrom(p, there, true)) continue;
            score += NavSeenFrom(p, there, false) ? 2.0f : 0.0f;  // (low cover: it can fight from it again)
        } else {
            if (NavSeenFrom(p, there, false) || BetweenFlat(at, there) < awayNow) continue;
        }
        score -= 1.5f * (float)StyleSeenBy(p, at, foes, foeCount, 30.0f);
        if (score > bestScore) best = p, bestScore = score;
    }
    return best;
}

// True when the plan's step is the Think's own way there (approach): Think goes on.
bool PlansThink(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle, unsigned long now) {
    StyleState& st = member.st;
    const uint32_t facts = PlanFacts(member, target, here, there, now);
    const bool hit = StyleNewHit(member);
    const uint32_t goal = (facts & kFactHurt) ? kFactCovered : kFactDown;
    const uint32_t changed = facts ^ st.planFacts;
    const bool stepOver = st.planStep >= st.planCount || now >= st.actUntil;
    if (stepOver || (changed & (kFactSee | kFactHurt)) || (hit && st.planCount && st.plan[st.planStep] != kActEngage) ||
        now - st.planAt >= kPlanRethinkMs) {
        const uint32_t barred = now < st.barredUntil ? st.barred : 0;  // (actions that failed lately)
        int plan[kStylePlanMost] = {};
        const int count = PlanFor(facts, goal, barred, plan);
        const bool same = count == st.planCount - st.planStep && count > 0 && plan[0] == st.plan[st.planStep];
        if (!same || stepOver) {
            for (int i = 0; i < count; ++i) st.plan[i] = plan[i];
            st.planCount = count, st.planStep = 0, st.planAt = now, st.actAt = 0, st.actSpot = -1;
            ++g.st.plans;
            if (count && (g.st.plans <= 30 || LabOption("stylelog"))) {
                char text[96] = "";
                for (int i = 0, used = 0; i < count && used < (int)sizeof text - 16; ++i)
                    used += snprintf(text + used, sizeof text - used, "%s%s", i ? " > " : "", kActNames[plan[i]]);
                Log("style: %s (plans) plans %s (goal: %s; %.0f m, %s)", member.name, text, goal == kFactCovered ? "cover" : "their fall", member.lastDistance,
                    member.lastClear ? "in sight" : "out of sight");
            }
        }
        st.planFacts = facts;
    }
    st.lastDistance = member.lastDistance;
    if (!st.planCount) {  // (no plan reaches the goal: fight it out on the move)
        StickThink(thread, member, handle, here, there, target, targetHandle, now);
        return false;
    }
    const int act = st.plan[st.planStep];
    if (!st.actAt) {
        st.actAt = now ? now : 1, st.actUntil = now + kActMostMs;
        ++g.st.acts[act];
    }
    float tx, ty;
    const float d = StyleToward(here, there, &tx, &ty);
    const auto next = [&st, now]() { ++st.planStep, st.actAt = 0, st.actUntil = now; };
    switch (act) {
        case kActEngage: {
            // (Fight it out: standing bursts from afar, strafes up close; the step is over when it has hurt them or
            // they are out of sight a while.)
            if (hit || d < 12.0f) {
                if (now >= st.sideUntil || hit) StyleJink(st.side, st.sideUntil, now, 500, 1100);
                PadMix(st, tx, ty, StyleRadial(member, d, 0.6f), (float)st.side, "engages, strafing");
            } else if (now >= st.sideUntil) {
                StyleJink(st.side, st.sideUntil, now, 900, 1500);
                if (d > 18.0f && Dice(3) == 0) PadStand(st, Dice(2) != 0, st.sideUntil - now, now, "engages with a steady burst");
                else PadMix(st, tx, ty, 0.0f, (float)st.side, "engages, sidestepping");
            }
            if ((!member.lastClear && now - member.lastClearAt > 1000) || now - st.actAt > 3500) next();
            break;
        }
        case kActPush:
            PadMix(st, tx, ty, 0.9f, 0.3f * (float)st.side, "pushes in under fire");
            if (d <= member.weapon->range * member.tk.rangeTimes * 0.8f || now - st.actAt > 2500) next();
            break;
        case kActApproach:
            st.fight = false;
            if (member.lastClear) next();
            return true;  // (Think's way there, round walls by its routes)
        case kActFlank:
        case kActCover:
        case kActRetreat: {
            if (st.actSpot == -1) {
                st.actSpot = PlanPlace(member, act, here, there, target, now);
                if (st.actSpot < 0) {
                    PlanBar(st, act, now);
                    st.planCount = 0;  // (no such place: plan again without it)
                    StickThink(thread, member, handle, here, there, target, targetHandle, now);
                    break;
                }
                PadPoint(st, st.actSpot, act == kActFlank ? "flanks" : act == kActCover ? "takes cover" : "falls back out of sight");
                st.actUntil = now + 2000 + (unsigned long)(BetweenFlat(here, NavSpot(st.actSpot)) * 450.0f);
            }
            if (st.arrivedAt) {
                if (act == kActFlank) next();
                else PadStand(st, true, 2500, now, act == kActCover ? "waits in cover" : "waits out of sight"), st.actUntil = std::min(st.actUntil, now + 2500);
            }
            break;
        }
        case kActFlush:
            if (ThrowGrenade(thread, member, handle, here, target, targetHandle, now)) {
                ++g.st.grenades[st.style];
                next();
            } else {
                PlanBar(st, act, now);
                st.planCount = 0;
            }
            break;
        case kActAmbush:
            st.wantPlace = there;
            PadStand(st, true, 2500, now, "waits for them, aimed where they come from");
            if (member.lastClear || now - st.actAt > 3000) next();
            break;
        default:
            next();
    }
    return false;
}

// ---- Style 4, Moves: a playbook of chained timed moves -------------------------------------------------------------

void MoveBegin(StyleState& st, int move);
unsigned long MoveSpan(int move);
void MovePad(Member& member, int move, float d, float tx, float ty, unsigned long now);

const char* const kMoveNames[kMoveKinds] = {"-", "strafe dance", "crouch peek", "dive entry", "roll out", "wide swing", "push", "back off to reload", "arc"};
const unsigned long kMoveChainMs = 150;

int MovesPick(const Member& member, float d, bool hitLately, bool hitByTarget, unsigned long now) {
    const StyleState& st = member.st;
    int weight[kMoveKinds] = {};
    const Mind& mi = member.mi;
    const bool magLow = mi.magLeft > 0 && mi.magLeft * 4 <= MagSize(member) && now >= mi.reloadUntil;
    const bool healthy = Well(member.health) >= 0.6f;
    const Kit& kit = member.tk;
    if (magLow) weight[kMoveBackReload] = 8;
    if (member.lastClear) {
        weight[kMoveAdad] = 5, weight[kMoveArc] = 3, weight[kMoveCrouchPop] = d > 8.0f ? 3 : 0;
        if (d > 6.0f && d < 25.0f) weight[kMoveSwing] = 3;
        if (d > 10.0f && healthy) weight[kMovePush] = 2;
        if (d >= kDiveFrom && d <= kDiveTo && (!kit.lastDiveAt || now - kit.lastDiveAt >= kDiveEveryMs)) weight[kMoveDive] = hitLately ? 5 : 2;
        if (hitByTarget && d >= kRollFrom && d <= kRollTo) weight[kMoveRoll] = 4;
    } else {
        weight[kMoveArc] = 3, weight[kMovePush] = healthy ? 3 : 0, weight[kMoveCrouchPop] = 1, weight[kMoveAdad] = 1;
    }
    if (st.sameMoves >= 1 && st.move > kMoveNone) weight[st.move] = 0;  // (never one move three times in a row)
    int sum = 0;
    for (const int w : weight) sum += w;
    if (sum <= 0) return kMoveAdad;
    int pick = (int)Dice((uint32_t)sum);
    for (int k = 0; k < kMoveKinds; ++k) {
        if (pick < weight[k]) return k;
        pick -= weight[k];
    }
    return kMoveAdad;
}

void MovesThink(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle, unsigned long now) {
    StyleState& st = member.st;
    Mind& mi = member.mi;
    const bool hit = StyleNewHit(member);
    float tx, ty;
    const float d = StyleToward(here, there, &tx, &ty);
    const bool standMove = st.move == kMoveCrouchPop;
    if (st.move == kMoveNone || now + kMoveChainMs >= st.moveUntil || (hit && standMove)) {
        const bool hitByTarget = mi.whoHit == target && now < mi.whoHitUntil;
        int move = MovesPick(member, d, HitLately(member, now), hitByTarget, now);
        // (The moves the toolkit plays: only when it takes them; else the dance.)
        if (move == kMoveDive) {
            mi.forceDiveUntil = now + kForceDiveMs;
            if (ToolkitDive(thread, member, handle, here, targetHandle, now)) ++g.st.dives[st.style];
            else move = kMoveAdad;
            mi.forceDiveUntil = 0;
        } else if (move == kMoveRoll) {
            if (ToolkitRoll(thread, member, handle, here, targetHandle, now)) ++g.st.rolls[st.style];
            else move = kMoveArc;
        }
        st.sameMoves = move == st.move ? st.sameMoves + 1 : 0;
        MoveBegin(st, move);
        const unsigned long ms = move == kMoveBackReload ? StyleReloadNow(thread, member, handle, now) : MoveSpan(move);
        st.moveUntil = now + ms;
        ++g.st.moves[move];
        if (g.st.moves[move] <= 4 || LabOption("stylelog")) {
            Log("style: %s (moves) %s (%.0f m from slot %u, %lu ms)", member.name, kMoveNames[move], d, (unsigned)target, ms);
        }
    }
    MovePad(member, st.move, d, tx, ty, now);
}

// A move of the playbook begins (Moves, and the architectures' skills): its side by chance, its first phase.
void MoveBegin(StyleState& st, int move) { st.move = move, st.moveSide = Dice(2) ? 1 : -1, st.movePhase = 0, st.phaseUntil = 0; }

// How long a move of the playbook lasts (a reload's own time for back off to reload).
unsigned long MoveSpan(int move) {
    switch (move) {
        case kMoveAdad: return MindSpan(1200, 2000);
        case kMoveCrouchPop: return MindSpan(1500, 2200);
        case kMoveDive: return 600;
        case kMoveRoll: return 900;
        case kMoveSwing: return MindSpan(1500, 2500);
        case kMovePush: return MindSpan(1000, 1500);
        default: return MindSpan(1200, 1800);
    }
}

// What a move of the playbook asks of the pad at a thought, with its opponent `d` m off along (tx, ty).
void MovePad(Member& member, int move, float d, float tx, float ty, unsigned long now) {
    StyleState& st = member.st;
    const float side = (float)st.moveSide;
    const float radial = StyleRadial(member, d, 0.6f);
    switch (move) {
        case kMoveAdad:
            if (now >= st.phaseUntil) StyleJink(st.moveSide, st.phaseUntil, now, CalmOn() ? 600 : 280, CalmOn() ? 1100 : 520);
            PadMix(st, tx, ty, radial * 0.5f, (float)st.moveSide, "dances side to side");
            break;
        case kMoveCrouchPop:
            if (now >= st.phaseUntil) {
                st.movePhase ^= 1;
                st.phaseUntil = now + (st.movePhase ? MindSpan(300, 500) : MindSpan(450, 750));
            }
            PadStand(st, st.movePhase != 0, st.phaseUntil - now, now, st.movePhase ? "ducks" : "peeks up firing");
            break;
        case kMoveSwing:
            PadMix(st, tx, ty, radial, side, "swings wide round them");
            break;
        case kMovePush:
            PadMix(st, tx, ty, 1.0f, 0.25f * side, "pushes in");
            break;
        case kMoveBackReload:
            PadMix(st, tx, ty, -0.8f, 0.6f * side, "backs off reloading");
            break;
        case kMoveArc:
            PadMix(st, tx, ty, 0.5f, 0.85f * side, "arcs in");
            break;
        default:  // (a dive or a roll plays itself: the pad waits for it)
            break;
    }
}

// ---- The hook in Think ---------------------------------------------------------------------------------------------

// Lab word noon: the light of every match the same (midday, frozen), so films of different runs compare. Once a match.
const uint32_t kSetTimeOfDay = 0xAD03186C, kFreezeTimeOfDay = 0x4ED46002, kGetHoursOfDay = 0xD455AF99;
void StyleNoon(void* thread) {
    if (g.ar.noon) return;
    g.ar.noon = true;
    if (!LabOption("noon")) return;
    const int before = Call(thread, kGetHoursOfDay).Int();
    Call(thread, kSetTimeOfDay, 12, 0);
    Call(thread, kFreezeTimeOfDay, 12, 0);
    Log("style: noon: the hour was %d, now %d (frozen at 12:00)", before, Call(thread, kGetHoursOfDay).Int());
}

// The lab words of the match (once) and each bot's style (once a match).
void StyleTell(void* thread, Member& member, int s) {
    if (!g.st.logged) {
        g.st.logged = true;
        const int word = StyleWord();
        Log("style: lab words: %s%s%s; a picture every %lu ms under spectate", word == kStyleMix ? "stylemix (slot n plays style ((n-1) mod 4) + 1)"
                                                                      : word == kArchMix ? "archmix (slot n plays architecture ((n-1) mod 4) + 1)"
                                                                                          : "one style for all",
            LabOption("onegun") ? ", onegun (every bot carries the AK-47)" : "", LabOption("botprobe") ? ", botprobe" : "", kSpecStyleFrameMs);
    }
    StyleBotProbe();
    StyleNoon(thread);
    if (!member.st.told) {
        member.st.told = true;
        ++g.st.bots[s];
        Log("style: %s (slot %u) plays style %d, %s", member.name, (unsigned)member.slot, s, kStyleNames[s]);
    }
}

// Where the opponent at `real` is for it: there when seen (or with the old senses), else where it knows them to be.
Spot StyleThere(const Member& member, uint32_t target, const Spot& real, unsigned long now) {
    return member.lastClear || !HonestSenses() || !Knows(member, target, now) ? real : member.mi.know[target];
}

// With nobody about (H4): its gun loaded, standing, it explores.
void StyleExplore(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    StyleReload(thread, member, handle, now);
    ToolkitStand(thread, member, handle);
    member.target = kSlots;
    Explore(thread, member, handle, here, now);
}

// The pad takes the fight with `target`: its body told of the target, its own walks off, its reaction (ToolkitReactMs,
// longer when it faced away) before the first shot at one that comes into sight, its gun on them. Where they are for it
// (seen, else where it knows them to be).
Spot StyleEngage(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, uint32_t targetHandle, unsigned long now) {
    StyleState& st = member.st;
    if (target != member.target || !st.fight) Call(thread, kRegisterTarget, handle, targetHandle);
    member.exploringSince = 0;
    member.moveUntil = 0;
    const Spot real = Where(thread, targetHandle);
    const Spot there = StyleThere(member, target, real, now);
    if (member.lastClear && st.reactWhom != targetHandle) {
        const bool surprised = FacingOff(thread, handle, here, real) > kSurpriseOff;
        st.reactWhom = targetHandle, st.fireFrom = now + ToolkitReactMs(member, surprised, now);
    } else if (!member.lastClear && now - member.lastClearAt > kStyleReactForgetMs) {
        st.reactWhom = 0;
    }
    st.aimWhom = targetHandle, st.aimSlot = target, st.fight = true;
    return there;
}

bool ArchThink(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now);  // (arch.inc)

// Each thought of a styled bot after its senses (Think): its style takes the fight, or the bot explores when nobody is
// about (H4); false lets Think go on (closing in on one it does not see, by Think's own routes). An architecture (arch
// words) takes the whole bot: ArchThink.
bool StyleThink(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    StyleState& st = member.st;
    st.style = StyleOf(member);
    if (!st.style) {
        st.fight = false;
        return false;
    }
    const int s = st.style;
    StyleTell(thread, member, s);
    ++g.st.thoughts[s];
    st.slowTurn = LabOption("slowturn");
    if (target != kSlots && member.lastClear) member.lastClearAt = now, member.lastClearWhom = target;
    if (IsArch(s)) return ArchThink(thread, member, handle, here, target, now);
    const uint32_t targetHandle = target != kSlots ? BridgeSlotHandle(target) : 0;
    const bool known = target != kSlots && (member.lastClear || Knows(member, target, now)) && member.lastDistance <= kPlanKnownWithin;
    const bool fights = targetHandle && (StyleFights(member, target, now) || (s == kStylePlans && known));
    if (!fights) {
        st.fight = false, st.aimWhom = 0;
        if (target != kSlots) return false;  // (closing in: Think's own way there)
        StyleExplore(thread, member, handle, here, now);
        ThinkMark(member, "style: explores");
        return true;
    }
    const Spot there = StyleEngage(thread, member, handle, here, target, targetHandle, now);
    if (StyleStrike(thread, member, handle, here, target, targetHandle, now)) return true;
    member.doing = Doing::Shooting, member.target = target;
    switch (s) {
        case kStyleStick: StickThink(thread, member, handle, here, there, target, targetHandle, now); break;
        case kStyleSpots: SpotsThink(thread, member, handle, here, there, target, targetHandle, now); break;
        case kStylePlans:
            if (PlansThink(thread, member, handle, here, there, target, targetHandle, now)) {
                st.aimWhom = 0;
                return false;  // (approach: Think's own way there)
            }
            break;
        case kStyleMoves: MovesThink(thread, member, handle, here, there, target, targetHandle, now); break;
        default: break;
    }
    ThinkMark(member, "style: its fight");
    return true;
}

void ArchSummary();  // (arch.inc)

// The match's summary, per style.
void StyleSummary() {
    for (int s = kStyleStick; s < kStyleCount; ++s) {
        if (!g.st.bots[s]) continue;
        const float fight = (float)g.st.fightMs[s] / 1000.0f;
        Log("style: summary %s: %d bot(s), %d thought(s), %.0f s in fights (%.0f%% of it still, %.1f m/s), %d order(s), %d stand(s), %d round(s) fired, "
            "%d stall(s), %d left still and moved by the pad, %d task(s) cleared, %d strike(s), %d grenade(s), %d roll(s), %d dive(s)",
            kStyleNames[s], g.st.bots[s], g.st.thoughts[s], fight, fight > 0 ? 100.0f * (float)g.st.stillMs[s] / (float)g.st.fightMs[s] : 0.0f,
            fight > 0 ? g.st.metres[s] / fight : 0.0f, g.st.orders[s], g.st.stands[s], g.st.shots[s], g.st.stalls[s], g.st.leftStill[s], g.st.unstuck[s],
            g.st.melee[s], g.st.grenades[s], g.st.rolls[s], g.st.dives[s]);
    }
    if (g.st.bots[kStyleSpots]) Log("style: summary spots: %d place(s) taken, %d with low cover, %d pop(s)", g.st.spots, g.st.spotsCover, g.st.pops);
    if (g.st.bots[kStylePlans]) {
        char text[200] = "";
        for (int a = 0, used = 0; a < kActCount && used < (int)sizeof text - 24; ++a)
            used += snprintf(text + used, sizeof text - used, "%s%s %d", a ? ", " : "", kActNames[a], g.st.acts[a]);
        Log("style: summary plans: %d plan(s); steps begun: %s", g.st.plans, text);
    }
    if (g.st.bots[kStyleMoves]) {
        char text[240] = "";
        for (int k = kMoveAdad, used = 0; k < kMoveKinds && used < (int)sizeof text - 32; ++k)
            used += snprintf(text + used, sizeof text - used, "%s%s %d", k > kMoveAdad ? ", " : "", kMoveNames[k], g.st.moves[k]);
        Log("style: summary moves: %s", text);
    }
    ArchSummary();
}
