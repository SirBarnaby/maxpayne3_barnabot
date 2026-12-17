// Max Payne 3 KEX, squad.cpp: lab word spectate (lab games only): footage of one bot at a time for a reviewer who does
// not know the project (included after cover.inc).
//
// The lab's own player is taken out of play: invisible, unhurt, without collision, frozen near the camera (the game
// keeps a level's rooms loaded only near the human), and out of every bot's senses, targets and Bullet Time
// (HumanOutOfPlay), so the bots play among themselves as they would. The lab's camera (cover.inc LabCam) follows one bot
// from behind its right shoulder, eased every frame and pulled in when the level stands between, and moves on to the
// next bot every kSpecSwitchMs. While it is on, plugins\MP3Kex.film asks the loader for a picture every kSpecFrameMs
// (film.cpp), and a match log in game words goes beside the pictures (match.txt, kSpecSampleMs a line): time, picture,
// player, health, armour, weapon, speed, stance, firing, opponents in view and the nearest, events. The events come
// from where they happen (LabShowcase, the Bursts, painkillers, Tally's kills). The HUD is hidden: it is the
// spectator's own. Nothing in either file is the project's own wording.
const unsigned long kSpecSwitchMs = 150000, kSpecSampleMs = 250, kSpecFrameMs = 250, kSpecHumanEveryMs = 1000, kSpecNewBodyMs = 1500;
const float kSpecBack = 2.9f, kSpecRight = 0.75f, kSpecUp = 0.75f, kSpecLookAhead = 4.0f, kSpecLookUp = 0.45f, kSpecFov = 55.0f;
const float kSpecEase = 7.0f, kSpecJump = 6.0f, kSpecWallGap = 0.3f;
const float kSpecHumanUnder = 1.2f, kSpecHumanFollow = 4.0f;
const int kSpecProbeEvery = 3;  // the level probe between bot and camera every this many frames
const uint32_t kSetPedVisible = 0xD599744F, kSetPedCollision = 0xDB1B8AAC, kSetPedCanBeTargetted = 0x75C49F74, kPointCamAtCoord = 0x914BC21A,
               kDisplayHud = 0xD10E4E31, kIsPedReloading = 0x961E1745;

struct Spectate {
    int index = -1;              // the place in g.members of the bot followed
    unsigned long since = 0;     // when the camera took it
    unsigned long filmSince = 0, sampleAt = 0, humanAt = 0, frameAt = 0, fireLogAt = 0, thoughtLogAt = 0;
    bool eased = false, hudLogged = false;
    int frames = 0;
    Spot camAt{}, lookAt{}, wantAt{};
    int health = -1;
    char film[40] = "";
    char events[240] = "";       // what happened since the last line
    FILE* log = nullptr;
    FILE* thought = nullptr;  // thought.txt beside match.txt: what the followed bot was doing (never given to the reviewer)
    int lines = 0, switches = 0;
} g_spec;

bool HumanOutOfPlay() { return g.humanOut; }
// (A lab game closed while it filmed leaves its request behind; the next game must not film into that folder. The
// loader also ignores a request older than its game.)
void SpectateLeftover() {
    if (!g_spec.film[0]) LabRequest(L"MP3Kex.film", nullptr);
}
bool Spectating() { return g.humanOut && LabOption("spectate"); }
// (Under a style word, style.inc: ten pictures a game second, and the camera moves on every minute; under an arch word,
// arch.inc, long enough for a clip of a minute and a half of one bot.)
unsigned long SpecFrameMs() { return StyleWords() ? kSpecStyleFrameMs : kSpecFrameMs; }
unsigned long SpecSwitchMs() {
    const int word = StyleWord();
    if (word == kArchMix) return kSpecArchMixSwitchMs;
    if (IsArch(word)) return kSpecArchSwitchMs;
    return StyleWords() ? kSpecStyleSwitchMs : kSpecSwitchMs;
}

Spot SpecLerp(const Spot& a, const Spot& b, float k) { return Spot{a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k}; }

// Whether the camera follows this bot (arch.inc logs all its decisions).
bool SpecFollows(const Member& member) { return g_spec.index >= 0 && g_spec.index < g.count && &g.members[g_spec.index] == &member; }

// An event of a bot, for the followed bot's next line of the match log (game words only).
void SpecEvent(const Member& member, const char* text) {
    if (!g_spec.log || g_spec.index < 0 || g_spec.index >= g.count || &g.members[g_spec.index] != &member) return;
    const size_t used = strlen(g_spec.events);
    if (used + strlen(text) + 3 < sizeof g_spec.events) snprintf(g_spec.events + used, sizeof g_spec.events - used, "%s%s", used ? "; " : "", text);
}

// A kill the game counted (Tally): the followed bot's own, or its death.
void SpecKill(uint32_t killer, uint32_t victim) {
    if (!g_spec.log || g_spec.index < 0 || g_spec.index >= g.count) return;
    const Member& member = g.members[g_spec.index];
    const Member* other = MemberIn(member.slot == killer ? victim : killer);
    char text[64];
    if (member.slot == killer) snprintf(text, sizeof text, "killed %s", other ? other->name : "someone");
    else if (member.slot == victim) snprintf(text, sizeof text, "died (killed by %s)", other ? other->name : "someone");
    else return;
    SpecEvent(member, text);
}

// The film's folder and its match log, opened once the camera first takes a bot.
void SpecFilmStart(unsigned long now) {
    if (g_spec.film[0]) return;
    snprintf(g_spec.film, sizeof g_spec.film, "L%d_%lu", g.level, now / 1000);
    wchar_t folder[260], name[64], file[300];
    swprintf(name, 64, L"shots\\film\\%hs", g_spec.film);
    LogicFolder(L"shots", folder);  // (each made when missing, the outer first)
    LogicFolder(L"shots\\film", folder);
    LogicFolder(name, folder);
    swprintf(file, 300, L"%lsmatch.txt", folder);
    g_spec.log = _wfopen(file, L"wb");
    // (Time 0 is the clock reading below; the loader's frames.txt gives each picture's reading of the same clock.)
    if (g_spec.log) {
        fprintf(g_spec.log, "# time 0 = clock %lu\n", now);
        fputs("time s | player | health | armour | weapon | speed m/s | stance | firing | opponents in view | nearest opponent m | events\n", g_spec.log);
    }
    swprintf(file, 300, L"%lsthought.txt", folder);
    g_spec.thought = _wfopen(file, L"wb");
    if (g_spec.thought) fputs("time s | player | doing | thought stops after | last order, s ago | target, m, in line | fight leg (a ADS, r run and gun, s strafe, e evade, w shoot-move, b burst), s left | quiet gun looks since the last line (v no sight, r reload, g body not facing, k leg or pause, f not fighting, l line blocked, w gun off the aim, t the gun's rate)\n", g_spec.thought);
    char request[64];
    snprintf(request, sizeof request, "%s %lu", g_spec.film, SpecFrameMs());
    LabRequest(L"MP3Kex.film", request);
    g_spec.filmSince = now ? now : 1;
    Log("squad: spectate: film %s, a picture every %lu ms and a match line every %lu ms", g_spec.film, SpecFrameMs(), kSpecSampleMs);
}

// The next bot to follow: the one after the last in the squad's order that has a living body. In a split match it is
// one of the other arm of the first split word when there is one, so the film holds both arms for a comparing
// reviewer (r574c's order Rook, Marlowe, Quinn, Sable gave three of four turns to slots 1 3 5).
bool SpecPickNext(void* thread, unsigned long now) {
    const int armNow = g_spec.index >= 0 && g_spec.index < g.count ? LabFirstSplitArm(g.members[g_spec.index].slot) : -1;
    int pick = -1;
    // (Under a style word: a bot in a fight first; under stylemix or archmix one of the next kind in turn, so the film
    // holds all four.)
    const bool styles = StyleWords();
    if (styles) {
        const int styleNow = g_spec.index >= 0 && g_spec.index < g.count ? g.members[g_spec.index].st.style : kStyleNone;
        const int word = StyleWord();
        const int wantStyle = word == kStyleMix || word == kArchMix ? StyleMixNext(word, styleNow) : kStyleNone;
        int best = -1;
        for (int step = 1; step <= g.count; ++step) {
            const int i = (g_spec.index + step + g.count) % g.count;
            const Member& one = g.members[i];
            if (one.step != Step::Fighting || !Living(thread, BridgeSlotHandle(one.slot))) continue;
            const int score = (wantStyle && StyleOf(one) == wantStyle ? 4 : 0) + (one.st.fight ? 2 : 0) + (one.target != kSlots ? 1 : 0);
            if (score > best) best = score, pick = i;
        }
    } else {
        for (int step = 1; step <= g.count; ++step) {
            const int i = (g_spec.index + step + g.count) % g.count;
            if (g.members[i].step != Step::Fighting || !Living(thread, BridgeSlotHandle(g.members[i].slot))) continue;
            if (pick < 0) pick = i;
            if (armNow < 0 || LabFirstSplitArm(g.members[i].slot) != armNow) {
                pick = i;
                break;
            }
        }
    }
    if (pick < 0) return false;
    if (g_spec.index >= 0) ++g_spec.switches;
    g_spec.index = pick, g_spec.since = now, g_spec.eased = false, g_spec.health = -1;
    const int style = StyleOf(g.members[pick]);
    if (styles) Log("squad: spectate: the camera follows %s (style %d, %s)", g.members[pick].name, style, kStyleNames[style]);
    else Log("squad: spectate: the camera follows %s", g.members[pick].name);
    return true;
}

// The lab's own player out of play, put back each second (a new body after a death too), and kept a little under the
// camera.
void SpecHuman(void* thread, uint32_t player, unsigned long now) {
    if (!player || now - g_spec.humanAt < kSpecHumanEveryMs) return;
    g_spec.humanAt = now;
    Call(thread, kSetPedInvincible, player, 1);
    Call(thread, kSetPedVisible, player, 0);
    Call(thread, kSetPedCollision, player, 0);
    Call(thread, kSetPedCanBeTargetted, player, 0);
    const Spot under{g_spec.camAt.x, g_spec.camAt.y, g_spec.camAt.z - kSpecHumanUnder};
    if (g_spec.eased && Between(Where(thread, player), under) > kSpecHumanFollow) {
        Call(thread, kFreezePedPosition, player, 0);
        MoveLabPlayer(thread, under);
    }
    Call(thread, kFreezePedPosition, player, 1);
}

// Lab word firelog: once a second, why the followed bot's gun stayed quiet while it had an opponent in sight
// (Mind::held, counted each MindFrame look), beside the shots it fired. Blind review 2 (r393c) saw bots take hit after
// hit without a shot back. Every bot's counts start again each second; only the followed one's are written.
const unsigned long kSpecFireLogMs = 1000;
void SpecFireLog(const Member& followed, unsigned long now) {
    if (now - g_spec.fireLogAt < kSpecFireLogMs) return;
    g_spec.fireLogAt = now;
    const Mind& mi = followed.mi;
    int quiet = 0;
    for (const int one : mi.held) quiet += one;
    if (quiet && g.fireLog) {
        Log("squad: spectate: %s's gun, last second: %d shot(s); quiet for no sight %d, reload or switch %d, body not facing %d (up to %.0f deg), a leg "
            "or pause without fire %d, not fighting %d, line blocked %d (%s; its thought stops after %s; hold %ld ms on, set by %s)",
            followed.name, mi.heldShots, mi.held[kHeldSight], mi.held[kHeldReload], mi.held[kHeldGun], mi.heldOff, mi.held[kHeldLeg],
            mi.held[kHeldNotFighting], mi.held[kHeldLine], DoingText(followed), followed.thoughtMark,
            now < followed.holdUntil ? (long)(followed.holdUntil - now) : 0L, followed.holdWhy);
    }
    for (int i = 0; i < g.count && g.fireLog; ++i) {
        Mind& one = g.members[i].mi;
        std::fill(one.held, one.held + kHeldKinds, 0);
        one.heldShots = 0, one.heldOff = 0.0f;
    }
}

// Lab word hitlog: once a second while the followed bot thinks but has reached no target choice for 3 s, where its
// thought stops and what holds it. Review 7 (r401c): a bot stood 42 s in a corner and was shot dead without a move,
// and the log had no line of it at all (no target choice after the hits, no "has stood" line).
const unsigned long kSpecStuckThoughtMs = 3000;
void SpecThoughtLog(void* thread, const Member& followed, uint32_t body, unsigned long now) {
    if (!g.hitLog || !followed.lastThink || now - followed.lastThink > kSpecStuckThoughtMs || followed.hurt) return;
    if (now - followed.choseAt < kSpecStuckThoughtMs || now - followed.bodySince < kSpecStuckThoughtMs) return;
    if (now - g_spec.thoughtLogAt < kSpecFireLogMs) return;
    g_spec.thoughtLogAt = now;
    Log("squad: thoughtlog: %s has reached no target choice for %.1f s; its thought stops after %s; it is %s, hold %ld ms on, ragdoll %d, "
        "getting up %d, armed %d, speed %.1f, still %.1f s",
        followed.name, (float)(now - followed.choseAt) / 1000.0f, followed.thoughtMark, DoingText(followed),
        now < followed.holdUntil ? (long)(followed.holdUntil - now) : 0L, Call(thread, kIsPedRagdoll, body, 0).Bool() ? 1 : 0,
        Call(thread, kIsPedGettingUp, body).Bool() ? 1 : 0, followed.armed ? 1 : 0, Call(thread, kGetPedSpeed, body).Float(),
        followed.stillSince ? (float)(now - followed.stillSince) / 1000.0f : 0.0f);
}

// Once a tick (SquadWork): the human out of play, the bot followed, the match log.
void SpectateTick(void* thread, uint32_t player, unsigned long now) {
    if (!Spectating()) return;
    SpecHuman(thread, player, now);
    if (ShowcaseMenuUp(thread, now)) return;
    const bool due = g_spec.index < 0 || g_spec.index >= g.count || now - g_spec.since >= SpecSwitchMs();
    if (due && !SpecPickNext(thread, now)) return;
    SpecFilmStart(now);
    if (!g_spec.log || now - g_spec.sampleAt < kSpecSampleMs) return;
    g_spec.sampleAt = now;
    const Member& member = g.members[g_spec.index];
    const uint32_t body = BridgeSlotHandle(member.slot);
    const bool alive = Living(thread, body);
    const int health = alive ? Call(thread, kGetPedHealth, body).Int() : 0;
    // (A new body reads 200 for a moment before the game gives it its 300: no hit. r393c logged one at each spawn.)
    if (alive && g_spec.health > 0 && health < g_spec.health - 2 && now - member.bodySince >= kSpecNewBodyMs) {
        char text[40];
        snprintf(text, sizeof text, "was hit (-%d)", g_spec.health - health);
        SpecEvent(member, text);
    }
    g_spec.health = health;
    SpecFireLog(member, now);
    if (alive) SpecThoughtLog(thread, member, body, now);
    const char* stance = !alive ? "dead"
                         : member.tk.coverPose ? "in cover"
                         : Call(thread, kIsPedRagdoll, body, 0).Bool() ? "knocked down"
                         : Call(thread, kIsPedGettingUp, body).Bool() ? "getting up"
                         : member.tk.diveStep != kDiveNone ? "shootdodge"
                         : member.tk.crouched ? "crouched"
                                              : "standing";
    // (A shot is a moment: "firing" is any shot since the last line, as the fire record has it.)
    const bool firing = alive && (FiredWithin(member.slot, kSpecSampleMs + 50, now) || Call(thread, kIsPedShooting, body).Bool());
    const bool reloading = alive && !firing && Call(thread, kIsPedReloading, body).Bool();
    char nearest[16] = "-";
    if (member.target != kSlots) snprintf(nearest, sizeof nearest, "%.0f", member.lastDistance);
    const unsigned long t = now - g_spec.filmSince;
    // (In view: the opponents it saw at its last look, and at least the one it fights while its line of fire is clear.)
    const int inView = !alive ? 0 : std::max(member.foesSeen, member.target != kSlots && member.lastClear ? 1 : 0);
    fprintf(g_spec.log, "%.2f | %s | %d | %d | %s | %.1f | %s | %s | %d | %s | %s\n", t / 1000.0, member.name, health,
            alive ? Call(thread, kGetPedArmour, body).Int() : 0, member.weapon ? member.weapon->name : "-", alive ? Call(thread, kGetPedSpeed, body).Float() : 0.0f,
            stance, firing ? "yes" : reloading ? "reloading" : "no", inView, nearest, g_spec.events);
    if (g_spec.thought) {
        unsigned long orderAge = 0;
        const char* order = LastOrderName(member.slot, now, &orderAge);
        const Mind& mi = member.mi;
        const bool legOn = mi.leg != kLegNone && now < mi.legUntil;
        // (Why its gun was quiet since the last line, by kind and the looks counted: Held, mind.inc.)
        static const char kQuietLetters[kHeldKinds + 1] = "vrgkflwt";
        char quiet[64] = "-";
        for (int k = 0, at = 0; k < kHeldKinds && at < (int)sizeof quiet - 12; ++k) {
            if (mi.heldSample[k] > 0) at += snprintf(quiet + at, sizeof quiet - at, "%s%c%d", at ? " " : "", kQuietLetters[k], mi.heldSample[k]);
        }
        fprintf(g_spec.thought, "%.2f | %s | %s | %s | %s %.1f | %s %s %s | %c %d %.1f | %s\n", t / 1000.0, member.name, DoingText(member), member.thoughtMark, order,
                orderAge / 1000.0f, member.target != kSlots ? "yes" : "none", nearest, member.target != kSlots && member.lastClear ? "clear" : "blocked",
                legOn && mi.leg == kLegMove ? mi.legKind : '-', legOn ? (int)mi.leg : 0, legOn ? (mi.legUntil - now) / 1000.0f : 0.0f, quiet);
    }
    for (int i = 0; i < g.count; ++i) std::fill(g.members[i].mi.heldSample, g.members[i].mi.heldSample + kHeldKinds, 0);
    if (++g_spec.lines % 20 == 0) {
        fflush(g_spec.log);
        if (g_spec.thought) fflush(g_spec.thought);
    }
    g_spec.events[0] = 0;
}

// Every frame (SquadFrame): the camera behind the followed bot's right shoulder, looking where it faces.
void SpectateFrame(void* thread, unsigned long now) {
    if (!Spectating() || g_spec.index < 0 || g_spec.index >= g.count) return;
    const float dt = g_spec.frameAt && now > g_spec.frameAt ? std::min(0.1f, (float)(now - g_spec.frameAt) / 1000.0f) : 0.016f;
    g_spec.frameAt = now;
    Call(thread, kDisplayHud, 0);
    if (!g_spec.hudLogged) g_spec.hudLogged = true, Log("squad: spectate: the HUD is hidden for the film");
    const uint32_t body = BridgeSlotHandle(g.members[g_spec.index].slot);
    if (!body || !Call(thread, kDoesPedExist, body).Bool()) return;  // (between lives: the camera holds where it was)
    const uint32_t cam = LabCam(thread, "spectate");
    if (!cam) return;
    const CommandResult want = Call(thread, kGetOffsetFromPed, body, kSpecRight, -kSpecBack, kSpecUp);
    const CommandResult ahead = Call(thread, kGetOffsetFromPed, body, kSpecRight * 0.4f, kSpecLookAhead, kSpecLookUp);
    if (!want.ok || !ahead.ok) return;
    const Spot at = Where(thread, body), from{at.x, at.y, at.z + kSpecUp}, look{ahead.Float(0), ahead.Float(1), ahead.Float(2)};
    // (The level between the bot and the camera, looked at every few frames: the camera comes in to just short of it.)
    Spot to{want.Float(0), want.Float(1), want.Float(2)};
    const float whole = Between(from, to);
    if (++g_spec.frames % kSpecProbeEvery == 0 || !g_spec.eased) {
        const float a[3] = {from.x, from.y, from.z}, b[3] = {to.x, to.y, to.z};
        LineHit hit;
        if (LineProbe(a, b, kProbeLevel, &hit) == 1 && whole > 0.01f) {
            to = SpecLerp(from, to, std::max(0.0f, Between(from, Spot{hit.x, hit.y, hit.z}) - kSpecWallGap) / whole);
        }
        g_spec.wantAt = to;
    } else if (const float kept = Between(from, g_spec.wantAt); whole > 0.01f && kept < whole) {
        to = SpecLerp(from, to, kept / whole);  // (between probes: the last pull-in kept, moved along with the bot)
    }
    if (!g_spec.eased || Between(g_spec.camAt, to) > kSpecJump) {
        g_spec.camAt = to, g_spec.lookAt = look, g_spec.eased = true;
    } else {
        const float k = std::min(1.0f, dt * kSpecEase);
        g_spec.camAt = SpecLerp(g_spec.camAt, to, k);
        g_spec.lookAt = SpecLerp(g_spec.lookAt, look, k);
    }
    Call(thread, kSetCamCoord, cam, g_spec.camAt.x, g_spec.camAt.y, g_spec.camAt.z);
    Call(thread, kPointCamAtCoord, cam, g_spec.lookAt.x, g_spec.lookAt.y, g_spec.lookAt.z);
    LabCamShow(thread, true, kSpecFov);
}

// The match is over (or the player leaves): the camera off, the film closed.
void SpectateEnd(void* thread) {
    if (thread) LabCamShow(thread, false, kSpecFov);
    if (g_spec.film[0]) {
        LabRequest(L"MP3Kex.film", nullptr);
        if (g_spec.log) fclose(g_spec.log);
        if (g_spec.thought) fclose(g_spec.thought);
        Log("squad: spectate: film %s over: %d match line(s), %d change(s) of player", g_spec.film, g_spec.lines, g_spec.switches);
    }
    g_spec = Spectate{};
}
