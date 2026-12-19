// Max Payne 3 KEX, squad.cpp: the shootdodge, as players do it (ToolkitDive, ToolkitDiveTick).
// Included inside squad.cpp's own namespace, after toolkit.inc.
//
// The game's own shootdodge task refuses any body in a network game (its worker returns when a network game is in
// progress), and the player's shootdodge command is for the human only. So a bot's dive is built from the same pieces
// the players' own one shows: the multiplayer bodies' clips (MPED_PSTL_CORE / MPED_RIFLE_CORE: the launch in six
// directions, the crash onto the back, lying aimed; GETUPS_PSTL / GETUPS_RIFLE: the quick getups), its gun firing on
// the way, lying on the ground a moment still firing, then up again. Steps:
//   1. Launch: from a body that faces its opponent already (gun.inc), the launch clip of the way it dives (left, right,
//      forward, back, back left, back right; aimed up or down when the opponent is well above or below). Fires from
//      150 ms on, while its gun is on them.
//   2. Crash: the landing on the back, aimed forward (its last frame held); it keeps firing.
//   3. Down: lying on its back aimed over its feet (looped), a stronger bot a little longer, firing, as players do;
//      up at once when it is hit lying there, or when the dive went nowhere (into a wall).
//   4. Getup: the quick getup, to a side or forward. Then the bot is handed back to its fight.
// Seen on the PC (12-01): the launch clip carries the body 2 to 4 m (a dive into a wall stays put), and the game's
// "fire now" command fires nothing while a clip plays. So:
//   - A bot is pushed instead (the game's velocity, its clip movement off) only after six dives in a row went
//     nowhere; when pushing goes nowhere six times too, bots stop diving for that match.
//   - Its gun fires real bullets from the gun at the opponent (the bot owns them), by gun.inc's rule.
// Lab words: nodive (none), diveall (any bot, often: to watch them), divelog (each dive in the log), divepush (push
// from the first dive), diveforcefire (try the game's fire command again, judged on two dives), divenohold (the clips
// without holding their last frame), nodivefire (no shots), divestay (lying its time, hit or not).

const uint32_t kSetPedForceFire = 0x7FD3A5E9, kSetUseAnimatedVelocity = 0x92FE3DB8, kSetPedVelocity = 0xD34337FB;
const uint32_t kHasPedAnimFinished = 0xBB6C6A0B, kGetPedAnimTotalTime = 0xB8945721, kGetPedAnimCurrentTime = 0x1BAAE533;
const int kAnimHoldLast = 64;  // TASK_PLAY_ANIM: keep the clip's last frame (the story's knock-out collapse uses it to stay down)
const int kAnimLoop = 16;      // TASK_PLAY_ANIM: over and over (lab r250)

// The ways a bot dives, as the clips name them, with the direction in the bot's own frame (it faces its opponent):
// forward is toward the opponent, side +1 its left (MovePlace's sides).
struct DiveWay {
    const char* name;
    float along;
    int side;
};
const DiveWay kDiveWays[] = {{"left", 0, 1}, {"right", 0, -1}, {"fwd", 1, 0}, {"bkw", -1, 0}, {"bkwl", -1, 1}, {"bkwr", -1, -1}};
const int kDiveWayCount = (int)(sizeof kDiveWays / sizeof kDiveWays[0]);
const char* const kGetupWays[] = {"fwd", "left", "right", "backleft", "backright"};

// (2026-12-09, owner: "Prone should be rare. Perhaps bots can have a threshold of when to deem a prone is a good idea":
// about 40% fewer, at most one each 15 s, a shorter time on the ground. Their game of 2026-12-07 had 22 shootdodges
// and 32 dives asked for in 9 minutes with 7 bots.)
const int kDiveChance[] = {1, 2, 4, 5, 7, 9};  // in a hundred, each think while it may dive (the weakest seldom: dumber, not without it)
const float kDiveAdrenaline = 0.5f;  // (in Burst segments)
static_assert(sizeof kDiveChance / sizeof kDiveChance[0] == kSkillCount, "dive chance per skill");
const float kDiveFrom = 4.0f, kDiveTo = 24.0f, kDiveRoom = 3.5f, kDiveMoved = 1.5f, kDivePushSpeed = 6.0f, kDivePushLift = 2.6f;
const float kDiveHigh = 2.2f;  // opponent this much above or below: the launch aimed up or down
const unsigned long kDiveEveryMs = 15000, kDiveSpacingMs = 1500, kDiveAfterRollMs = 3000, kDiveTickMs = 90, kDiveFireFromMs = 150;
const unsigned long kLaunchLeastMs = 450, kLaunchMostMs = 1100, kCrashLeastMs = 350, kCrashMostMs = 1000, kGetupLeastMs = 450, kGetupMostMs = 1400;
// Lab word dive2 (owner 2026-12-18: "shoot dodges are broken by the animations"; film a003 108.9 s: the body drops to
// the ground in 0.5 s, 0.34 m up at most, while the launch clip plays its flight): the push carries the body through the
// air as long as the launch clip flies it, a player's shootdodge of kDiveRoom (3.5 m) and 0.6 m up (CarryFrame's arc),
// the crash clip only once it comes down.
const unsigned long kDive2AirMs = 700, kDive2CarryFromMs = 60;
bool Dive2() { return LabOption("dive2"); }
// Lab word divephase (with dive2): the launch clip lasts about 1.27 s and the game had played only half of it after
// 1.2 s (r432c-r439c "launch clip: total time 1266.667, current 0.53 to 0.93"), so a 0.7 s dive2 flight crashed while
// the body was still upright in its take-off (h019 film, Quinn 397.6-399.0: upright, then lying). Through the flight
// the clip's phase is set from kDivePhaseFrom to kDivePhaseTo by kDivePhaseAt of the flight, then its last frame held:
// the flat body in the air is the clip's END (r376c's picture was the held last frame of a launch run to its end; h023
// and h025 drove the phase only to 0.6 by 500 ms and every picture showed the upright take-off).
const uint32_t kSetPedAnimCurrentTime = 0xF1C753D6;  // SET_PED_ANIM_CURRENT_TIME (ped, dict, clip, phase 0..1)
const float kDivePhaseFrom = 0.3f, kDivePhaseTo = 0.99f, kDivePhaseAt = 0.5f;
const unsigned long kGetupQuickMs = 850;  // up from the ground at the latest after this (lab word slowdive: kGetupMostMs)
const unsigned long kDiveHoldMost = 5000;  // the bot takes no orders for at most this long
// The launch clips carry the body (proven on the PC 12-01: 2 to 4 m, a dive into a wall stays put), so a body is
// pushed instead only after this many dives in a row went nowhere; the game's fire command fires nothing while a clip
// plays (proven 12-01), so dives fire bullets unless the lab word "diveforcefire" asks to try it again.
const int kDivesToJudge = 2, kDivesToJudgeMove = 6;

enum DiveStep : int { kDiveNone, kDiveLaunch, kDiveCrash, kDiveDown, kDiveGetup };

bool DiveDicts(const Member& member, AnimDict* core, AnimDict* getup) {
    const bool pistol = Sidearm(member);
    *core = pistol ? kAnimPistolCore : kAnimRifleCore;
    *getup = pistol ? kAnimPistolGetup : kAnimRifleGetup;
    return g.tk.animReady[*core] && g.tk.animReady[*getup];
}
const char* DiveKit(const Member& member) { return Sidearm(member) ? "pstl" : "rifle"; }

// Plays a clip of the dive: once, keeping its last frame (`hold`), or over and over (`loop`: lying, aimed).
enum class ClipWay { Once, Hold, Loop };
bool PlayDiveClip(void* thread, uint32_t handle, AnimDict dict, const char* clip, ClipWay way) {
    const uint32_t dictText = ScriptText(kAnimDicts[dict]), clipText = ScriptText(clip);
    const int flags = way == ClipWay::Loop ? kAnimLoop : kAnimOnce | (way == ClipWay::Hold && !LabOption("divenohold") ? kAnimHoldLast : 0);
    return dictText && clipText && Call(thread, kTaskPlayAnim, handle, dictText, clipText, 8.0f, -8.0f, -1, flags).ok;
}

// Whether a dive's clip is over. The game's HAS_PED_ANIM_FINISHED and its clip times answer nothing for these clips
// (0, 0 and "not finished" in every lab log since r370c), so each step ran to its longest time and a shootdodge took
// about 4 s, the last 2 to 3 s lying or getting up with the gun quiet (review 11, r417c: Rook lay 2.7 s with an
// enemy in view). IS_PED_PLAYING_ANIM does answer (cover.inc's pictures): a clip it no longer plays is over. Lab word
// slowdive: each step its longest time, as before.
const uint32_t kIsPedPlayingAnim = 0x0C504868;
bool DiveClipDone(void* thread, uint32_t handle, AnimDict dict, const char* clip) {
    const uint32_t dictText = ScriptText(kAnimDicts[dict]), clipText = ScriptText(clip);
    if (!dictText || !clipText) return false;
    if (Call(thread, kHasPedAnimFinished, handle, dictText, clipText).Bool()) return true;
    return !LabOption("slowdive") && !Call(thread, kIsPedPlayingAnim, handle, dictText, clipText).Bool();
}

// How often a gun of this kind fires on the way, in ms.
unsigned long DiveShotEvery(const Member& member) {
    switch (KitOf(*member.weapon)) {
        case kPistol: return 230;
        case kShotgun: return 650;
        case kRifle: return 140;
        default: return 110;
    }
}

void DiveShot(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Kit& kit = member.tk;
    if (LabOption("nodivefire") || !kit.diveWhom || !Living(thread, kit.diveWhom)) return;
    if (LabOption("diveforcefire") && !g.tk.diveBullets) {
        ++kit.diveShots;
        Call(thread, kSetPedForceFire, handle);
        return;
    }
    // A real bullet from its gun at the opponent's body, as close as its skill shoots; the bot owns it. Only while the
    // gun is on them (gun.inc): a body flying past them, or lying aimed over its feet, holds its fire once they are off
    // to its side.
    const Spot from = Where(thread, handle), at = Where(thread, kit.diveWhom);
    if (BetweenFlat(from, at) < 0.5f) return;
    const GunAim gunAim = GunOn(thread, member, handle, from, at, now);
    if (!gunAim.On()) return;
    const float spread = 0.7f - 0.1f * (float)(member.skill - kSkills);
    auto scatter = [&]() { return ((float)Dice(1000) / 1000.0f - 0.5f) * 2.0f * spread; };
    const int gun = KitOf(*member.weapon);
    const int damage = gun == kPistol ? 20 : gun == kRifle ? 22 : gun == kShotgun ? 9 : 14;
    const int pellets = gun == kShotgun ? kPellets : 1;
    Spot aims[kPellets];
    for (int i = 0; i < pellets; ++i) aims[i] = {at.x + scatter(), at.y + scatter(), at.z + 0.3f + scatter() * 0.5f};
    // (The gun is held this high over the body's place: launched, half up; lying on its back, just over the ground.)
    if (!GunShot(thread, member, gunAim, aims, pellets, damage, kit.diveStep == kDiveLaunch ? 0.5f : 0.1f, now)) return;
    ++kit.diveShots;
    FiredNow(member.slot, now);
    TraceShot(member.slot);
}

// The first dives of a match: did the clip carry the body, did the gun fire? The other way is taken when not.
void JudgeDive(void* thread, Member& member, uint32_t handle) {
    Kit& kit = member.tk;
    KitMatch& tk = g.tk;
    const float moved = BetweenFlat(Where(thread, handle), kit.diveFrom);
    const int how = kit.divePushed ? 1 : 0;
    ++tk.divesJudged[how];
    if (moved >= kDiveMoved) ++tk.divesMoved[how];
    tk.diveMetres += moved;
    const int spent = kit.diveAmmo - Call(thread, kGetAmmoInPedWeapon, handle, member.weapon->hash).Int();
    const bool bullets = tk.diveBullets || !LabOption("diveforcefire");
    if (kit.diveShots >= 2) {
        ++tk.divesFired[bullets ? 1 : 0];
        if (spent > 0) ++tk.divesSpent[bullets ? 1 : 0];
    }
    tk.diveShots += kit.diveShots;
    if (LabOption("divelog") || tk.divesJudged[0] + tk.divesJudged[1] <= 2) {
        Log("squad: %s's shootdodge %s: %.1f m (%s), launch %lu ms, on the ground %lu ms, %d shot(s) asked, %d round(s) left the gun (%s)", member.name,
            kDiveWays[kit.diveWay].name, moved, how ? "pushed" : "the clip's own movement", kit.diveLaunchMs, kit.diveDownMs, kit.diveShots, spent,
            bullets ? "bullets" : "the game's fire command");
    }
    if (moved >= kDiveMoved) tk.divesStill = 0;
    else ++tk.divesStill;
    if (!tk.divePush && !how && tk.divesStill >= kDivesToJudgeMove) {
        tk.divePush = true;
        Log("squad: the launch clip moved none of %d diving bots in a row; the next dives are pushed", tk.divesStill);
        tk.divesStill = 0;
    } else if (!tk.diveOff && how && tk.divesStill >= kDivesToJudgeMove) {
        tk.diveOff = true;
        Log("squad: pushing moved none of %d diving bots either; bots do not shootdodge in this match", tk.divesJudged[1]);
    }
    if (!tk.diveBullets && !bullets && tk.divesFired[0] >= kDivesToJudge && tk.divesSpent[0] == 0) {
        tk.diveBullets = true;
        Log("squad: the game's fire command fired no round during %d dives; the next dives fire bullets at the opponent", tk.divesFired[0]);
    }
}

void EndDive(void* thread, Member& member, uint32_t handle, unsigned long now, bool judge) {
    Kit& kit = member.tk;
    if (judge) JudgeDive(thread, member, handle);
    member.carryUntil = 0;  // (dive2's carry ends with the dive: knocked over in the air, it falls where it is)
    const unsigned long took = now - kit.lastDiveAt;
    ++g.tk.divesTimed, g.tk.diveTookMs += took;
    if (LabOption("divelog")) {
        Log("squad: %s's shootdodge took %lu ms from launch to its feet: launch %lu, landing %lu, lying %lu, getting up %lu", member.name, took,
            kit.diveLaunchMs, kit.diveCrashMs, kit.diveLyingMs, kit.diveStep == kDiveGetup ? now - kit.diveStepAt : 0ul);
    }
    if (kit.divePushed) Call(thread, kSetUseAnimatedVelocity, handle, 1);
    kit.diveStep = kDiveNone;
    kit.divePushed = false;
    member.holdUntil = now;
    member.lastOrder = 0;  // (the fight goes on at once)
}

bool ToolkitDive(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t targetHandle, unsigned long now) {
    Kit& kit = member.tk;
    KitMatch& tk = g.tk;
    const bool all = LabOption("diveall");
    AnimDict core, getup;
    if (LabOption("nodive") || tk.diveOff || member.special || g.runAndStun || kit.dual || !DiveDicts(member, &core, &getup)) return false;
    if (!all && (!SettingsNow().tricks || LabOption("notricks"))) return false;
    if (kit.diveStep != kDiveNone || member.hideUntil || member.coverUntil || member.moveUntil || member.ducked || !member.lastClear) return false;
    if (kit.lastDiveAt && now - kit.lastDiveAt < (all ? 4000ul : kDiveEveryMs)) return false;
    if ((kit.rollAt && now - kit.rollAt < kDiveAfterRollMs) || (tk.lastDiveAt && now - tk.lastDiveAt < kDiveSpacingMs && !all)) return false;
    if (member.lastDistance < kDiveFrom || member.lastDistance > kDiveTo) return false;
    // (The mind can ask for a dive: hit hard lately, or coming round a corner into a known fight: mind.inc.)
    const bool forced = MindForcesDive(member, now);
    const bool underFire = forced || kit.drop >= 5 || Call(thread, kIsPedShooting, targetHandle).Bool();
    if (!underFire && !all) return false;
    int chance = all || forced ? 100 : kDiveChance[member.skill - kSkills];
    switch (PersonaOf(member)) {
        case Persona::Rusher: case Persona::Flanker: case Persona::Duelist: case Persona::Wildcard: chance = chance * 3 / 2; break;
        case Persona::Marksman: case Persona::Anchor: chance /= 2; break;
        default: break;
    }
    if (!forced && Dice(100) >= (uint32_t)chance) return false;
    const Spot there = Where(thread, targetHandle);
    const float length = BetweenFlat(here, there);
    if (length < 0.5f) return false;
    // The clips launch the body in its own frame, the way it faces: so only from a body that faces its opponent
    // already (never a turn at once: the owner saw bots "instantly flicking", 2026-12-04), and the ways are the body's.
    float heading = 0, towardX = 0, towardY = 0;
    if (!FacesFor(thread, handle, here, there, g.mi.divesNotFacing, &heading)) return false;
    LookPoint(heading, 0.0f, 0.0f, &towardX, &towardY, 1.0f);
    // Which ways: out of the line of fire most of the time; at a rusher's distance forward into the fight; hit hard
    // up close, back and away.
    int order[kDiveWayCount], count = 0;
    const bool rush = (PersonaOf(member) == Persona::Rusher || Dice(4) == 0) && length > 8.0f;
    const bool away = kit.drop >= 15 && length < 10.0f;
    const int first = Dice(2) ? 0 : 1;
    if (rush) order[count++] = 2;
    if (away) order[count++] = 4 + Dice(2), order[count++] = 3;
    order[count++] = first, order[count++] = 1 - first;
    if (!away) order[count++] = 4 + Dice(2);
    int way = -1;
    Spot to{};
    for (int i = 0; i < count && way < 0; ++i) {
        const DiveWay& w = kDiveWays[order[i]];
        if (MovePlace(thread, handle, here, towardX, towardY, w.side, w.along, kDiveRoom, &to)) way = order[i];
    }
    if (way < 0) return false;
    char clip[64];
    const float rise = there.z - here.z;
    snprintf(clip, sizeof clip, "mped_%s_sd_launch_%s%s", DiveKit(member), kDiveWays[way].name, rise > kDiveHigh ? "_aimup" : rise < -kDiveHigh ? "_aimdown" : "");
    ToolkitStand(thread, member, handle);
    // (Lab word diveclear: the body's task cleared first, so the launch clip is its only task. r376c's old brain showed
    // the flat flight in a picture; under the architectures' pad the body stayed upright in the clip: h001, h013, h023.)
    if (LabOption("diveclear")) Call(thread, kClearPedTasksImmediately, handle);
    if (!PlayDiveClip(thread, handle, core, clip, ClipWay::Hold)) return false;
    // The way it flies, flat: the clip's direction turned into the world (for pushing and the look at how far).
    const DiveWay& w = kDiveWays[way];
    float flyX = -towardY * (float)w.side + towardX * w.along, flyY = towardX * (float)w.side + towardY * w.along;
    const float flyLength = std::sqrt(flyX * flyX + flyY * flyY);
    kit.diveX = flyX / flyLength, kit.diveY = flyY / flyLength;
    // dive2: the body carried through the air along an arc to the place the room was found at, frame by frame, while
    // the launch clip plays (CarryFrame, as a vault's carry: the clip keeps its pose). A velocity push hands the body to
    // the game's run instead (h005 pictures: a running body pushed 9 m), and the clip alone moves it 0 to 1.9 m.
    const bool v2 = Dive2();
    kit.divePushed = !v2 && (tk.divePush || LabOption("divepush"));
    if (v2) {
        member.carryFrom = here, member.carryTo = to, member.carryPoint = -1;
        member.carryAt = now + kDive2CarryFromMs, member.carryUntil = now + kDive2AirMs;
    }
    if (kit.divePushed) {
        Call(thread, kSetUseAnimatedVelocity, handle, 0);
        Call(thread, kSetPedVelocity, handle, kit.diveX * kDivePushSpeed, kit.diveY * kDivePushSpeed, kDivePushLift);
    }
    kit.diveStep = kDiveLaunch;
    kit.diveWay = way;
    kit.diveStepAt = kit.lastDiveAt = tk.lastDiveAt = now;
    kit.diveShotAt = now + kDiveFireFromMs;
    kit.diveWhom = targetHandle;
    kit.diveFrom = here;
    kit.divePeak = 0, kit.divePhase = -1, kit.diveProbed = false;
    kit.diveShots = 0;
    kit.diveLaunchMs = kit.diveCrashMs = kit.diveLyingMs = 0;
    kit.diveAmmo = Call(thread, kGetAmmoInPedWeapon, handle, member.weapon->hash).Int();
    snprintf(kit.diveClip, sizeof kit.diveClip, "%s", clip);
    // A stronger bot stays down a little longer, still firing.
    const int skill = member.skill - kSkills;
    kit.diveDownMs = skill >= 4 ? 300 + Dice(400) : skill >= 3 ? 200 + Dice(250) : 150;
    // A shootdodge costs half a Burst segment, as a player's does (the game's multiplayer guide); with less it is a
    // dive all the same.
    kit.adrenaline = std::max(0.0f, kit.adrenaline - kDiveAdrenaline);
    kit.rollAt = now;
    member.holdUntil = now + kDiveHoldMost, member.holdWhy = "kDiveHoldMost";
    member.lastOrder = 0;
    ++tk.dives;
    member.mi.forceDiveUntil = 0;
    ++tk.diveWays[way];
    LabShowcase(member, kShowDodge, now);
    if (LabOption("divelog")) Log("squad: %s shootdodges (%s), %.0f m from its opponent", member.name, clip, length);
    return true;
}

// Every frame or two in a match: moves each diving bot through its steps and fires its gun.
void ToolkitDiveTick(void* thread, unsigned long now) {
    if (now - g.tk.lastDiveTick < kDiveTickMs) return;
    g.tk.lastDiveTick = now;
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        LabBot labBot(member.slot);
        Kit& kit = member.tk;
        if (kit.diveStep == kDiveNone) continue;
        const uint32_t handle = BridgeSlotHandle(member.slot);
        if (!handle || !Living(thread, handle) || member.hurt) {
            kit.diveStep = kDiveNone;
            kit.divePushed = false;
            member.holdUntil = now;  // (its next body takes orders at once)
            continue;
        }
        // Knocked over on the way (the game's own reaction to a hit): the game gets it up again.
        if (Call(thread, kIsPedRagdoll, handle, 0).Bool()) {
            EndDive(thread, member, handle, now, false);
            continue;
        }
        AnimDict core, getup;
        DiveDicts(member, &core, &getup);
        const unsigned long in = now - kit.diveStepAt;
        if (kit.diveStep != kDiveGetup && now >= kit.diveShotAt) {
            kit.diveShotAt = now + DiveShotEvery(member);
            DiveShot(thread, member, handle, now);
        }
        char clip[64];
        switch (kit.diveStep) {
            case kDiveLaunch: {
                const bool v2 = Dive2();
                const unsigned long air = v2 ? kDive2AirMs : kLaunchLeastMs;
                if (v2) kit.divePeak = std::max(kit.divePeak, Where(thread, handle).z - kit.diveFrom.z);
                if (!kit.diveProbed && in >= 300 && LabOption("diveprobe")) {
                    kit.diveProbed = true;
                    const uint32_t d = ScriptText(kAnimDicts[core]), c = ScriptText(kit.diveClip);
                    Log("squad: %s's dive at %lu ms: clip %s playing %d, phase %.2f, in the air %d, %.2f m over its start, on foot %d", member.name, in, kit.diveClip,
                        Call(thread, kIsPedPlayingAnim, handle, d, c).Bool() ? 1 : 0, Call(thread, kGetPedAnimCurrentTime, handle, d, c).Float(),
                        Call(thread, kIsPedInAir, handle).Bool() ? 1 : 0, Where(thread, handle).z - kit.diveFrom.z, Call(thread, kIsPedOnFoot, handle).Bool() ? 1 : 0);
                }
                if (v2 && in >= kDive2CarryFromMs && in < air && LabOption("divephase")) {
                    const uint32_t d = ScriptText(kAnimDicts[core]), c = ScriptText(kit.diveClip);
                    kit.divePhase = Call(thread, kGetPedAnimCurrentTime, handle, d, c).Float();
                    const float part = std::min(1.0f, (float)in / ((float)air * kDivePhaseAt));
                    if (kit.divePhase < kDivePhaseTo - 0.02f) Call(thread, kSetPedAnimCurrentTime, handle, d, c, kDivePhaseFrom + (kDivePhaseTo - kDivePhaseFrom) * part);
                }
                if (kit.divePushed && in < air) {
                    // (Pushed: the velocity is given again each tick, falling as a thrown body falls.)
                    const float t = (float)in / 1000.0f;
                    Call(thread, kSetPedVelocity, handle, kit.diveX * kDivePushSpeed, kit.diveY * kDivePushSpeed, kDivePushLift - 9.8f * t);
                }
                // (dive2: down when the flight is over, whether or not the clip still plays.)
                if (in < air || (!v2 && in < kLaunchMostMs && !DiveClipDone(thread, handle, core, kit.diveClip))) break;
                if (LabOption("divelog") && g.tk.dives <= 3) {
                    const uint32_t d = ScriptText(kAnimDicts[core]), c = ScriptText(kit.diveClip);
                    Log("squad: %s's launch clip: total time %.3f, current %.3f, finished %d, after %lu ms", member.name,
                        Call(thread, kGetPedAnimTotalTime, handle, d, c).Float(), Call(thread, kGetPedAnimCurrentTime, handle, d, c).Float(),
                        Call(thread, kHasPedAnimFinished, handle, d, c).Bool() ? 1 : 0, in);
                }
                kit.diveLaunchMs = in;
                const Spot here = Where(thread, handle), at = Where(thread, kit.diveWhom);
                if (v2 && (++g.tk.dive2Logged <= 12 || LabOption("divelog"))) {
                    Log("squad: %s's dive2 flight: %.1f m along, %.2f m up at most, %s the players' launch clip, its phase %.2f as read last (-1: not set)", member.name,
                        BetweenFlat(here, kit.diveFrom), kit.divePeak, Call(thread, kIsPedPlayingAnim, handle, ScriptText(kAnimDicts[core]), ScriptText(kit.diveClip)).Bool() ? "in" : "NOT in",
                        kit.divePhase);
                }
                const float rise = at.z - here.z;
                snprintf(clip, sizeof clip, "mped_%s_pronebackcrash_aimforward%s", DiveKit(member), rise > kDiveHigh ? "up" : rise < -kDiveHigh ? "down" : "");
                snprintf(kit.diveClip, sizeof kit.diveClip, "%s", clip);
                PlayDiveClip(thread, handle, core, clip, ClipWay::Hold);
                kit.diveStep = kDiveCrash;
                kit.diveStepAt = now;
                break;
            }
            case kDiveCrash: {
                if (in < kCrashLeastMs || (in < kCrashMostMs && !DiveClipDone(thread, handle, core, kit.diveClip))) break;
                kit.diveCrashMs = in;
                // Lying on its back, aimed at the opponent over its feet, until it gets up (looped: the pose holds).
                const Spot here = Where(thread, handle), at = Where(thread, kit.diveWhom);
                const float rise = at.z - here.z;
                // (A dive that went nowhere, into a wall, does not lie about: it gets up at once. Such dives left bots
                // lying 2 to 3 s under fire in the lab, 2026-12-03. Lab word divestay: they lie their time.)
                if (BetweenFlat(here, kit.diveFrom) < kDiveMoved && kit.diveDownMs && !LabOption("divestay")) kit.diveDownMs = 0, ++g.tk.divesUpNowhere;
                snprintf(clip, sizeof clip, "mped_%s_proneback_aimforward%s", DiveKit(member), rise > kDiveHigh ? "up" : rise < -kDiveHigh ? "down" : "");
                snprintf(kit.diveClip, sizeof kit.diveClip, "%s", clip);
                PlayDiveClip(thread, handle, core, clip, ClipWay::Loop);
                kit.diveStep = kDiveDown;
                kit.diveStepAt = now;
                break;
            }
            case kDiveDown: {
                // (Hit as it lies there: up at once, as a player would be. Lab word divestay: it lies its time.)
                const bool hit = member.dm.hitAt >= kit.diveStepAt && !LabOption("divestay");
                // (Its opponent down: nothing to lie there for. Lab word slowdive: it lies its time.)
                const bool done = !LabOption("slowdive") && !Living(thread, kit.diveWhom);
                if (in < kit.diveDownMs && !hit && !done) break;
                if (in < kit.diveDownMs && hit) ++g.tk.divesUpHit;
                kit.diveLyingMs = in;
                // Up again: forward most of the time, else to a side (as the player's quick getups).
                const char* way = kGetupWays[Dice(3) ? 0 : 1 + Dice(4)];
                snprintf(clip, sizeof clip, "mped_%s_sd_quickgetups_%s", DiveKit(member), way);
                snprintf(kit.diveClip, sizeof kit.diveClip, "%s", clip);
                if (!PlayDiveClip(thread, handle, getup, clip, ClipWay::Once)) {
                    EndDive(thread, member, handle, now, true);
                    break;
                }
                JudgeDive(thread, member, handle);
                kit.diveStep = kDiveGetup;
                kit.diveStepAt = now;
                break;
            }
            case kDiveGetup: {
                // (The quick getup clip is still "played" to its longest time: r421c, 1266 to 1593 ms up from the
                // ground in 11 dodges. A player is on the move again well before: cut at kGetupQuickMs.)
                const unsigned long most = LabOption("slowdive") ? kGetupMostMs : kGetupQuickMs;
                if (in < kGetupLeastMs || (in < most && !DiveClipDone(thread, handle, getup, kit.diveClip))) break;
                EndDive(thread, member, handle, now, false);
                break;
            }
            default:
                kit.diveStep = kDiveNone;
        }
    }
}

void DiveSummary() {
    const KitMatch& tk = g.tk;
    if (!tk.dives) return;
    char ways[128];
    size_t used = 0;
    ways[0] = 0;
    for (int i = 0; i < kDiveWayCount; ++i) {
        if (tk.diveWays[i]) used += (size_t)snprintf(ways + used, sizeof ways - used, "%s%s %d", used ? ", " : "", kDiveWays[i].name, tk.diveWays[i]);
    }
    Log("squad: shootdodges in that match: %d (%s); of those looked at %d of %d moved the bot by the clip, %d of %d pushed, %.1f m on average%s; "
        "%d shot(s) on the way: by the game's command %d of %d dives spent rounds, by bullets %d of %d%s; up from the ground at once %d time(s) as the dive "
        "went nowhere, %d as it was hit lying there; %lu ms from launch to its feet on average",
        tk.dives, ways, tk.divesMoved[0], tk.divesJudged[0], tk.divesMoved[1], tk.divesJudged[1],
        tk.divesJudged[0] + tk.divesJudged[1] ? tk.diveMetres / (float)(tk.divesJudged[0] + tk.divesJudged[1]) : 0.0f, tk.diveOff ? ", given up" : "",
        tk.diveShots, tk.divesSpent[0], tk.divesFired[0], tk.divesSpent[1], tk.divesFired[1], tk.diveBullets ? " (bullets after the first dives)" : "",
        tk.divesUpNowhere, tk.divesUpHit, tk.divesTimed ? tk.diveTookMs / (unsigned long)tk.divesTimed : 0ul);
}
