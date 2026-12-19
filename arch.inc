// Max Payne 3 KEX, squad.cpp: four bot ARCHITECTURES on one body (lab words arch1..arch4, archmix; lab games,
// Deathmatch only). Included after style.inc.
//
// Why (2026-12-17, the owner on round 1's four styles: "I didnt really mean 4 styles, but 4 programming architectures
// for bots", and "Style Stick seemed strongest and Moves quite good after that"): round 1 put four fighting styles on
// top of Think, which still decided everything around the fight. Here four different ways of building a bot's mind
// each own the whole bot after the shared senses (ChooseTarget): when to fight, push, back off, reload, throw, take
// cover, flank, hunt and roam. The body is the same for all four (one body, four minds): the pad of style.inc with
// Stick's steering and Moves' playbook as its skills, so the films show the minds and not the legs.
//
// 1 tree: a behaviour tree (a table of selectors, sequences, chains with memory, shuffles, conditions, timers and
//   actions), ticked from its root every thought: the first branch that can run, runs.
// 2 scores: utility AI: every option scored from response curves of the situation, momentum for the one under way,
//   rest for the one just done; the best wins every thought.
// 3 planner: goal-oriented action planning with A*: a goal by priority (survive, ready, kill, find), the cheapest plan
//   of up to four steps over the world's state, run step by step and planned again when it breaks.
// 4 player: a virtual player: its mind acts on what its eyes gave it a reaction ago (not only the first shot), picks
//   skills by habit (open, trade, shift, evade, reload, throw, hunt, roam), and its hands have a player's limits: a
//   keyboard (eight ways round its view), a crosshair that turns like a hand (a spring: fast, a little overshoot,
//   late on a jink), and a trigger pressed in bursts only while the crosshair is on them.
//
// Shared and the same for all four (said so in the report): the senses and target choice, the body's own recovery
// (Think's prelude: falls, vaults, stuck bodies, painkillers), the walk to an opponent out of sight (Think's closing
// in: the skill "hunt") and the walk with nobody about (Explore: "roam").

const float kArchFarBy = 6.0f, kArchCrowdWithin = 25.0f;
const int kArchLoggedMost = 40;              // decision lines per architecture in the log (all for the filmed bot)
const unsigned long kArchGaveMs = 3000;      // the planner: what a step gave that the senses cannot see lasts this long
const unsigned long kArchBarredMs = 5000;    // ... an action that failed is left out of plans this long
const unsigned long kArchPlanOldMs = 8000;   // ... a plan is made again when it is this old
const int kPlanDeep = 4, kPlanNodesMost = 96;
const char* const kSkillNames[kSkCount] = {"-",      "strafe", "dance", "arc",   "swing", "push",   "back off", "peek", "dive",
                                           "roll",   "strike", "grenade", "cover", "flank", "reload", "hunt",     "roam"};

bool SpecFollows(const Member& member);  // (spectate.inc)

// What a mind works with at a thought.
struct ArchCtx {
    void* thread = nullptr;
    Member* member = nullptr;
    ArchState* ar = nullptr;
    uint32_t handle = 0, target = kSlots, targetHandle = 0;
    Spot here{}, there{};
    unsigned long now = 0;
    ArchSense s;
    float tx = 0, ty = 1;       // the way to its opponent (unit, flat)
    int kind = kArchTree;
    bool dry = false;           // the self test: a skill asked for is only noted (did); the game is not touched
    int did = kSkNone;
};

int ArchIndex(int kind) { return kind - kArchTree; }

// ---- The senses as facts ------------------------------------------------------------------------------------------

ArchSense ArchSenses(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, uint32_t target, uint32_t targetHandle,
                     unsigned long now) {
    ArchSense s;
    const Mind& mi = member.mi;
    const Kit& kit = member.tk;
    s.health = Well(member.health);
    const int size = MagSize(member), left = mi.magLeft > 0 ? mi.magLeft : size;  // (0: not fired yet, a full magazine)
    s.hitAgo = member.dm.hitAt ? (float)(now - member.dm.hitAt) : 1e9f;
    s.ideal = StyleIdeal(member);
    uint32_t f = 0;
    if (s.health < 0.4f) f |= kAfHurt;
    if (s.health >= 0.7f) f |= kAfWell;
    if (HitLately(member, now)) f |= kAfHit;
    if (StyleNewHit(member)) f |= kAfHitNew;
    const bool loading = now < mi.reloadUntil;
    if (loading) f |= kAfLoading;
    else if (size > 0 && left * 3 <= size * 2) f |= left * 4 <= size ? kAfLow | kAfDry : kAfLow;
    if (targetHandle) {
        const float d = s.d = member.lastDistance;
        f |= kAfTarget;
        s.seenAgo = member.lastClearWhom == target && member.lastClearAt ? (float)(now - member.lastClearAt) : 1e9f;
        if (member.lastClear) f |= kAfSee;
        if (StyleFights(member, target, now)) f |= kAfEngaged;
        if (member.lastClear || Knows(member, target, now)) f |= kAfKnown;
        if (d < kPlanNear) f |= kAfNear;
        if (d > s.ideal + kArchFarBy) f |= kAfFar;
        if (d <= member.weapon->range * kit.rangeTimes) f |= kAfInRange;
        if (StyleStrikeNear(thread, member, handle, here, targetHandle, now)) f |= kAfStrike;
        if (!member.lastClear && (f & kAfKnown) && s.seenAgo >= (float)kThrowHiddenMs && s.seenAgo <= (float)kThrowSeenWithinMs && GrenadeReady(member, now))
            f |= kAfGren;
        if (member.lastClear && d >= kDiveFrom && d <= kDiveTo && kit.diveStep == kDiveNone && (!kit.lastDiveAt || now - kit.lastDiveAt >= kDiveEveryMs)) f |= kAfDive;
        if (mi.whoHit == target && now < mi.whoHitUntil && kit.drop >= 5 && d >= kRollFrom && d <= kRollTo && (!kit.rollAt || now - kit.rollAt >= kRollEveryMs))
            f |= kAfRoll;
        Spot foes[kSlots];
        const int count = StyleOtherFoes(member, target, now, foes);
        for (int i = 0; i < count; ++i) {
            if (BetweenFlat(foes[i], here) <= kArchCrowdWithin) ++s.others;
        }
        if (s.others) f |= kAfCrowd;
        if (StyleHidden(here, there)) f |= kAfHidden;
    }
    s.facts = f;
    return s;
}

// ---- The body's skills ----------------------------------------------------------------------------------------------

// The move of Moves' playbook a skill plays.
int ArchMove(int skill) {
    switch (skill) {
        case kSkDance: return kMoveAdad;
        case kSkArc: return kMoveArc;
        case kSkSwing: return kMoveSwing;
        case kSkPush: return kMovePush;
        case kSkBackoff: return kMoveBackReload;
        case kSkPeek: return kMoveCrouchPop;
        default: return kMoveNone;
    }
}

// A skill begins: false when it cannot now (no fight for a fight move, the toolkit refused a dive, no place to take
// cover at ...): the mind picks another.
bool ArchStart(ArchCtx& c, int skill) {
    Member& m = *c.member;
    ArchState& ar = *c.ar;
    StyleState& st = m.st;
    Mind& mi = m.mi;
    const uint32_t f = c.s.facts;
    const unsigned long now = c.now;
    const bool engaged = (f & kAfEngaged) != 0;
    ar.atSince = 0, ar.until = now;
    switch (skill) {
        case kSkStrafe:
            if (!engaged) return false;
            ar.until = now + MindSpan(1200, 2000);
            return true;
        case kSkDance:
        case kSkArc:
        case kSkSwing:
        case kSkPeek:
        case kSkPush:
            if (!engaged || (skill == kSkPeek && c.s.d < 8.0f) || (skill == kSkPush && c.s.d <= 6.0f)) return false;
            MoveBegin(st, ArchMove(skill));
            ar.until = now + MoveSpan(ArchMove(skill));
            return true;
        case kSkBackoff:
            if (!engaged) return false;
            MoveBegin(st, kMoveBackReload);
            ar.until = now < mi.reloadUntil ? mi.reloadUntil : now + StyleReloadNow(c.thread, m, c.handle, now);
            return true;
        case kSkDive: {
            if (!c.targetHandle) return false;
            mi.forceDiveUntil = now + kForceDiveMs;
            const bool dove = ToolkitDive(c.thread, m, c.handle, c.here, c.targetHandle, now);
            mi.forceDiveUntil = 0;
            if (!dove) return false;
            ++g.st.dives[c.kind];
            ar.until = now + 700;
            return true;
        }
        case kSkRoll:
            if (!c.targetHandle || !ToolkitRoll(c.thread, m, c.handle, c.here, c.targetHandle, now)) return false;
            ++g.st.rolls[c.kind];
            ar.until = now + 900;
            return true;
        case kSkStrike:
            if (!c.targetHandle || !StyleStrike(c.thread, m, c.handle, c.here, c.target, c.targetHandle, now)) return false;
            ar.until = now + kMeleeSwingMs;
            return true;
        case kSkGrenade:
            if (!c.targetHandle || !ThrowGrenade(c.thread, m, c.handle, c.here, c.target, c.targetHandle, now)) return false;
            ++g.st.grenades[c.kind];
            ar.until = now + 1200;
            return true;
        case kSkCover:
        case kSkFlank: {
            if (!c.targetHandle) return false;
            if (skill == kSkCover && HardOn()) {
                // (Hard cover, hardcover.inc: a wall to hide behind, the players' pose, peeks and blindfire.)
                const bool push = (f & kAfWell) && !(f & kAfHit) && c.s.d > c.s.ideal;
                if (HardStart(c.thread, m, c.handle, c.here, c.there, c.target, c.targetHandle, push, now, &ar.until)) {
                    ar.wait = MindSpan(4500, 8000);
                    return true;
                }
            }
            int place = PlanPlace(m, skill == kSkFlank ? kActFlank : kActCover, c.here, c.there, c.target, now);
            if (place < 0 && skill == kSkCover) place = PlanPlace(m, kActRetreat, c.here, c.there, c.target, now);
            if (place < 0) return false;
            PadPoint(st, place, skill == kSkFlank ? "flanks" : "takes cover");
            st.arrivedAt = 0;
            ar.until = now + 2000 + (unsigned long)(BetweenFlat(c.here, NavSpot(place)) * 450.0f);
            ar.wait = MindSpan(2000, 3000);
            return true;
        }
        case kSkReload:
            if (now < mi.reloadUntil) {
                ar.until = mi.reloadUntil;
                return true;
            }
            if (mi.magLeft <= 0 || mi.magLeft >= MagSize(m)) return false;  // (full)
            ar.until = now + StyleReloadNow(c.thread, m, c.handle, now);
            return true;
        case kSkHunt: return c.targetHandle != 0;
        case kSkRoam: return true;
        default: return false;
    }
}

// A skill at a thought: what it asks of the body now, and whether it goes on.
ArchRun ArchTick(ArchCtx& c, int skill) {
    Member& m = *c.member;
    ArchState& ar = *c.ar;
    StyleState& st = m.st;
    const uint32_t f = c.s.facts;
    const unsigned long now = c.now;
    const bool engaged = (f & kAfEngaged) != 0, over = now >= ar.until;
    switch (skill) {
        case kSkStrafe:
            if (!engaged) return kRunFailed;
            if (over) return kRunDone;
            if (f & kAfHitNew) StickHit(st, now);
            StickSteer(m, c.target, c.here, c.there, now);
            return kRunRunning;
        case kSkDance:
        case kSkArc:
        case kSkSwing:
        case kSkPeek:
        case kSkPush:
            if (!engaged) return kRunFailed;
            if (over || (skill == kSkPeek && (f & kAfHitNew)) || (skill == kSkPush && c.s.d <= c.s.ideal)) return kRunDone;
            MovePad(m, ArchMove(skill), c.s.d, c.tx, c.ty, now);
            return kRunRunning;
        case kSkBackoff:
            if (over || !engaged) return kRunDone;  // (the reload goes on by itself)
            MovePad(m, kMoveBackReload, c.s.d, c.tx, c.ty, now);
            return kRunRunning;
        case kSkDive: return m.tk.diveStep != kDiveNone || !over ? kRunRunning : kRunDone;
        case kSkRoll:
        case kSkStrike:
        case kSkGrenade: return over ? kRunDone : kRunRunning;
        case kSkCover:
            if (ar.hcStage != kHcNone) return HardTick(c.thread, m, c.handle, c.here, c.there, c.target, c.targetHandle, f, now, ar.until, ar.wait);
            if (!st.arrivedAt) return over ? kRunFailed : kRunRunning;  // (the pad takes it there, gun on them if in a fight)
            if (!ar.atSince) {
                ar.atSince = now ? now : 1;
                StyleReload(c.thread, m, c.handle, now);
            }
            if (now - ar.atSince >= ar.wait) return kRunDone;
            PadStand(st, true, ar.wait - (now - ar.atSince), now, "waits in cover");
            return kRunRunning;
        case kSkFlank:
            if ((f & kAfSee) || st.arrivedAt) return kRunDone;
            return over ? kRunFailed : kRunRunning;
        case kSkReload:
            if (now >= m.mi.reloadUntil) return kRunDone;
            ar.body = c.targetHandle ? kBodyHunt : kBodyRoam;  // (it walks on as it would while the reload plays)
            return kRunRunning;
        case kSkHunt:
            if (!c.targetHandle) return kRunFailed;
            if (engaged) return kRunDone;
            ar.body = kBodyHunt;
            return kRunRunning;
        case kSkRoam:
            if (c.targetHandle) return kRunDone;
            ar.body = kBodyRoam;
            return kRunRunning;
        default: return kRunFailed;
    }
}

// A mind asks for a skill: the one under way goes on; another (or the same once it is over) begins, cutting short the
// one under way.
ArchRun ArchDo(ArchCtx& c, int skill) {
    if (c.dry) {
        c.did = skill;
        return kRunRunning;
    }
    ArchState& ar = *c.ar;
    const int k = ArchIndex(c.kind);
    // (Hard cover is seen through, as a player's: a mind's change of heart does not pull the body out of it halfway;
    // it leaves for its own reasons, HardTick's. h001: 33 of 128 cut short, one 0.75 s after its pose. A grenade or a
    // strike still goes.)
    if (skill != ar.skill && !ar.over && ar.hcStage != kHcNone && skill != kSkGrenade && skill != kSkStrike) {
        ++g.ar.hcKept;
        skill = ar.skill;
    }
    if (skill != ar.skill || ar.over) {
        if (!ar.over && ar.skill != kSkNone) ++g.ar.cut[k];
        if (ar.hcStage != kHcNone) HardEnd(c.thread, *c.member, c.handle, kHcCut, c.now);
        ar.skill = skill, ar.over = true;
        if (!ArchStart(c, skill)) {
            ar.failedAt[skill] = c.now ? c.now : 1;
            ++g.ar.refused[k][skill];
            return kRunFailed;
        }
        ar.over = false;
        ++g.ar.begun[k][skill];
    }
    const ArchRun run = ArchTick(c, skill);
    if (run != kRunRunning) {
        ar.over = true;
        if (run == kRunFailed) ar.failedAt[skill] = c.now ? c.now : 1, ++g.ar.broke[k][skill];
        else ar.doneAt[skill] = c.now ? c.now : 1, ++g.ar.done[k];
    }
    return run;
}

// The mind's decision in words: the film's thought column, and a log line when its `key` (the decision without its
// numbers; the text itself when none) changed: the first kArchLoggedMost of each architecture, and every one of the
// bot the camera follows.
void ArchSay(ArchCtx& c, const char* text, const char* key = nullptr) {
    if (c.dry) return;
    ArchState& ar = *c.ar;
    Member& m = *c.member;
    snprintf(ar.text, sizeof ar.text, "%s: %s", kStyleNames[c.kind], text);
    if (!key) key = text;
    if (strcmp(ar.told, key) == 0) return;
    snprintf(ar.told, sizeof ar.told, "%s", key);
    const int k = ArchIndex(c.kind);
    ++g.ar.decisions[k];
    if (g.ar.logged[k] >= kArchLoggedMost && !SpecFollows(m) && !LabOption("archlog")) return;
    ++g.ar.logged[k];
    if (c.targetHandle) {
        Log("arch: %s (%s) %s (slot %u, %.0f m, %s)", m.name, kStyleNames[c.kind], text, (unsigned)c.target, c.s.d,
            (c.s.facts & kAfSee) ? "in sight" : "out of sight");
    } else {
        Log("arch: %s (%s) %s (nobody about)", m.name, kStyleNames[c.kind], text);
    }
}

// ---- 1 The tree: a behaviour tree --------------------------------------------------------------------------------

enum TreeKind : uint8_t { kTnSelector, kTnSequence, kTnChain, kTnShuffle, kTnCond, kTnTimer, kTnDo };
struct TreeNode {
    TreeKind kind = kTnDo;
    const char* name = "";       // "" for a node the path does not name
    uint32_t all = 0, none = 0;  // Cond: the facts it needs, and those it must not have
    int skill = kSkNone;         // Do: the skill
    unsigned long ms = 0;        // Timer: it passes once this often
    int parent = -1;
    int kids[kTreeKidsMost] = {};
    int count = 0;
};
struct Tree {
    TreeNode nodes[kTreeNodesMost];
    int count = 0, root = -1;
    bool bad = false;            // the table did not fit (the self test says so)
} g_tree;

int TreeAdd(TreeKind kind, const char* name, std::initializer_list<int> kids, uint32_t all = 0, uint32_t none = 0, int skill = kSkNone, unsigned long ms = 0) {
    if (g_tree.count >= kTreeNodesMost || kids.size() > (size_t)kTreeKidsMost) {
        g_tree.bad = true;
        return 0;
    }
    const int n = g_tree.count++;
    TreeNode& node = g_tree.nodes[n];
    node.kind = kind, node.name = name, node.all = all, node.none = none, node.skill = skill, node.ms = ms;
    for (const int kid : kids) {
        node.kids[node.count++] = kid;
        g_tree.nodes[kid].parent = n;
    }
    return n;
}
int TreeIf(uint32_t all, uint32_t none = 0) { return TreeAdd(kTnCond, "", {}, all, none); }
int TreeEvery(unsigned long ms) { return TreeAdd(kTnTimer, "", {}, 0, 0, kSkNone, ms); }
int TreeDo(int skill) { return TreeAdd(kTnDo, kSkillNames[skill], {}, 0, 0, skill); }
int TreeOf(TreeKind kind, const char* name, std::initializer_list<int> kids) { return TreeAdd(kind, name, kids); }

// The tree, built once. The root's branches in priority order: strike, dodge, save itself, reload under fire, reload,
// lost sight, fight, hunt, roam.
void TreeBuild() {
    if (g_tree.count) return;
    const uint32_t fight = kAfEngaged | kAfSee;
    const int strike = TreeOf(kTnChain, "strike", {TreeIf(kAfStrike), TreeDo(kSkStrike)});
    const int dodge = TreeOf(kTnChain, "dodge", {TreeIf(kAfHitNew | kAfRoll), TreeEvery(5000), TreeDo(kSkRoll)});
    const int save = TreeOf(kTnChain, "save itself", {TreeIf(kAfTarget | kAfHurt | kAfHit, kAfHidden), TreeEvery(8000), TreeDo(kSkCover)});
    const int underFire = TreeOf(kTnChain, "reload under fire", {TreeIf(kAfEngaged | kAfDry), TreeDo(kSkBackoff)});
    const int reload = TreeOf(kTnChain, "reload", {TreeIf(kAfLow, kAfEngaged | kAfLoading), TreeDo(kSkReload)});
    const int lost = TreeOf(kTnSequence, "lost sight",
                            {TreeIf(kAfEngaged, kAfSee), TreeOf(kTnSelector, "",
                                                                {TreeOf(kTnChain, "", {TreeIf(kAfGren), TreeEvery(10000), TreeDo(kSkGrenade)}),
                                                                 TreeOf(kTnChain, "", {TreeIf(kAfFar), TreeDo(kSkPush)}), TreeDo(kSkStrafe)})});
    const int combo = TreeOf(kTnShuffle, "combo",
                             {TreeOf(kTnChain, "", {TreeDo(kSkDance), TreeDo(kSkArc)}), TreeOf(kTnChain, "", {TreeDo(kSkSwing), TreeDo(kSkDance)}),
                              TreeOf(kTnChain, "", {TreeDo(kSkPeek), TreeDo(kSkStrafe)}), TreeOf(kTnChain, "", {TreeDo(kSkArc), TreeDo(kSkDance), TreeDo(kSkSwing)}),
                              TreeOf(kTnChain, "", {TreeDo(kSkStrafe), TreeDo(kSkPeek)})});
    const int fightNode = TreeOf(kTnSequence, "fight",
                                 {TreeIf(fight), TreeOf(kTnSelector, "",
                                                        {TreeOf(kTnChain, "close in", {TreeIf(kAfFar), TreeDo(kSkPush)}),
                                                         TreeOf(kTnChain, "entry", {TreeIf(kAfHit | kAfDive), TreeDo(kSkDive)}),
                                                         TreeOf(kTnChain, "many", {TreeIf(kAfCrowd), TreeDo(kSkStrafe)}), combo, TreeDo(kSkStrafe)})});
    const int hunt = TreeOf(kTnSequence, "hunt",
                            {TreeIf(kAfTarget), TreeOf(kTnSelector, "",
                                                       {TreeOf(kTnChain, "", {TreeIf(kAfGren), TreeEvery(10000), TreeDo(kSkGrenade)}),
                                                        TreeOf(kTnChain, "flank", {TreeIf(kAfKnown | kAfWell), TreeEvery(12000), TreeDo(kSkFlank)}), TreeDo(kSkHunt)})});
    g_tree.root = TreeOf(kTnSelector, "", {strike, dodge, save, underFire, reload, lost, fightNode, hunt, TreeDo(kSkRoam)});
}

// One node at a thought. Selector and Sequence look at their children afresh every thought (a better branch takes over
// at once); Chain and Shuffle remember the child under way while they are ticked thought after thought.
ArchRun TreeTick(ArchCtx& c, int n) {
    ArchState& ar = *c.ar;
    const TreeNode& node = g_tree.nodes[n];
    TreeMem& mem = ar.mem[n];
    if (mem.tick != ar.ticks - 1 && mem.tick != ar.ticks) mem.at = node.kind == kTnShuffle ? -1 : 0;  // (not ticked last thought: afresh)
    mem.tick = ar.ticks;
    const uint32_t f = c.s.facts;
    switch (node.kind) {
        case kTnCond: return (f & node.all) == node.all && !(f & node.none) ? kRunDone : kRunFailed;
        case kTnTimer:
            if (c.now < mem.until) return kRunFailed;
            mem.until = c.now + node.ms;
            return kRunDone;
        case kTnDo:
            ar.leaf = n;
            return ArchDo(c, node.skill);
        case kTnSelector:
            for (int i = 0; i < node.count; ++i) {
                const ArchRun run = TreeTick(c, node.kids[i]);
                if (run != kRunFailed) return run;
            }
            return kRunFailed;
        case kTnSequence:
            for (int i = 0; i < node.count; ++i) {
                const ArchRun run = TreeTick(c, node.kids[i]);
                if (run != kRunDone) return run;
            }
            return kRunDone;
        case kTnChain:
            for (int i = mem.at; i < node.count; ++i) {
                const ArchRun run = TreeTick(c, node.kids[i]);
                if (run == kRunRunning) {
                    mem.at = i;
                    return run;
                }
                if (run == kRunFailed) {
                    mem.at = 0;
                    return run;
                }
            }
            mem.at = 0;
            return kRunDone;
        case kTnShuffle: {
            if (mem.at < 0) mem.at = (int)Dice((uint32_t)node.count);
            for (int t = 0; t < node.count; ++t) {
                const int i = (mem.at + t) % node.count;
                const ArchRun run = TreeTick(c, node.kids[i]);
                if (run == kRunRunning) {
                    mem.at = i;
                    return run;
                }
                if (run == kRunDone) {
                    mem.at = -1;
                    return run;
                }
            }
            mem.at = -1;
            return kRunFailed;
        }
    }
    return kRunFailed;
}

void TreeThink(ArchCtx& c) {
    TreeBuild();
    ArchState& ar = *c.ar;
    ++ar.ticks, ar.leaf = -1;
    TreeTick(c, g_tree.root);
    if (ar.leaf < 0) return;
    // (The path of the leaf that ran: its named nodes from the root down, "fight > combo > dance"; and its branch.)
    const char* names[12];
    int depth = 0;
    for (int n = ar.leaf; n >= 0 && depth < 12; n = g_tree.nodes[n].parent) {
        if (g_tree.nodes[n].parent == g_tree.root) {
            const TreeNode& root = g_tree.nodes[g_tree.root];
            for (int i = 0; i < root.count; ++i) {
                if (root.kids[i] == n && !c.dry) ++g.ar.treeBranch[i];
            }
        }
        if (g_tree.nodes[n].name[0]) names[depth++] = g_tree.nodes[n].name;
    }
    char text[96] = "";
    for (int i = depth - 1, used = 0; i >= 0 && used < (int)sizeof text - 24; --i) {
        used += snprintf(text + used, sizeof text - used, "%s%s", i < depth - 1 ? " > " : "", names[i]);
    }
    ArchSay(c, text);
}

// ---- 2 Scores: utility -------------------------------------------------------------------------------------------

enum ScoreIn : uint8_t {
    kInSee, kInEngaged, kInTarget, kInNoTarget, kInDist, kInHealth, kInHit, kInCrowd, kInGren, kInDive, kInRoll, kInStrike, kInHidden,
    kInKnown, kInDryOrLoading, kInLowOrLoading
};
enum ScoreCurve : uint8_t { kCvStep, kCvLinear, kCvInverse, kCvBell, kCvLogistic, kCvInvSquare };
struct Consider {
    ScoreIn in;
    ScoreCurve curve;
    float a, b;  // step: the threshold; linear: a x + b; bell: centre and width; logistic: middle and steepness
};
struct ScoreOption {
    const char* name;
    int skill;
    float weight;
    unsigned long restMs;  // after it is done, it counts less (kScoreRest) this long
    int count;
    Consider c[4];
};
const float kScoreMomentum = 1.3f, kScoreRest = 0.6f;
const unsigned long kScoreFailedMs = 3000;
const ScoreOption kScoreOptions[] = {
    {"strike", kSkStrike, 3.0f, 0, 1, {{kInStrike, kCvStep, 0.5f, 0}}},
    {"roll", kSkRoll, 2.2f, 0, 2, {{kInRoll, kCvStep, 0.5f, 0}, {kInHit, kCvLogistic, 0.5f, 10.0f}}},
    {"dive", kSkDive, 1.6f, 0, 3, {{kInSee, kCvStep, 0.5f, 0}, {kInDive, kCvStep, 0.5f, 0}, {kInHit, kCvLinear, 0.7f, 0.3f}}},
    {"cover", kSkCover, 1.8f, 6000, 4, {{kInTarget, kCvStep, 0.5f, 0}, {kInHealth, kCvInvSquare, 0, 0}, {kInHit, kCvLinear, 1.0f, 0}, {kInHidden, kCvLinear, -0.7f, 1.0f}}},
    {"back off", kSkBackoff, 1.7f, 0, 2, {{kInEngaged, kCvStep, 0.5f, 0}, {kInDryOrLoading, kCvStep, 0.5f, 0}}},
    {"reload", kSkReload, 1.5f, 0, 2, {{kInEngaged, kCvInverse, 0, 0}, {kInLowOrLoading, kCvStep, 0.5f, 0}}},
    {"grenade", kSkGrenade, 1.5f, 10000, 1, {{kInGren, kCvStep, 0.5f, 0}}},
    {"push", kSkPush, 1.0f, 2500, 3, {{kInSee, kCvStep, 0.5f, 0}, {kInDist, kCvLogistic, 0.55f, 12.0f}, {kInHealth, kCvLinear, 0.5f, 0.5f}}},
    {"chase", kSkPush, 0.8f, 2500, 2, {{kInEngaged, kCvStep, 0.5f, 0}, {kInSee, kCvInverse, 0, 0}}},
    {"strafe", kSkStrafe, 0.9f, 2500, 2, {{kInSee, kCvStep, 0.5f, 0}, {kInCrowd, kCvLinear, 0.5f, 0.5f}}},
    {"dance", kSkDance, 1.0f, 2500, 2, {{kInSee, kCvStep, 0.5f, 0}, {kInDist, kCvBell, 0.3f, 0.2f}}},
    {"arc", kSkArc, 0.9f, 2500, 2, {{kInSee, kCvStep, 0.5f, 0}, {kInDist, kCvBell, 0.45f, 0.2f}}},
    {"swing", kSkSwing, 0.85f, 2500, 3, {{kInSee, kCvStep, 0.5f, 0}, {kInDist, kCvBell, 0.35f, 0.2f}, {kInCrowd, kCvInverse, 0, 0}}},
    {"peek", kSkPeek, 0.9f, 2500, 3, {{kInSee, kCvStep, 0.5f, 0}, {kInDist, kCvLogistic, 0.5f, 12.0f}, {kInHit, kCvInverse, 0, 0}}},
    {"flank", kSkFlank, 0.8f, 10000, 4, {{kInTarget, kCvStep, 0.5f, 0}, {kInEngaged, kCvInverse, 0, 0}, {kInKnown, kCvStep, 0.5f, 0}, {kInHealth, kCvLinear, 1.0f, 0}}},
    {"hunt", kSkHunt, 0.6f, 0, 2, {{kInTarget, kCvStep, 0.5f, 0}, {kInEngaged, kCvInverse, 0, 0}}},
    {"roam", kSkRoam, 0.5f, 0, 1, {{kInNoTarget, kCvStep, 0.5f, 0}}},
};
const int kScoreOptionCount = (int)(sizeof kScoreOptions / sizeof kScoreOptions[0]);

float ScoreClamp(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

float ScoreInput(const ArchSense& s, ScoreIn in) {
    const uint32_t f = s.facts;
    const auto bit = [f](uint32_t b) { return (f & b) ? 1.0f : 0.0f; };
    switch (in) {
        case kInSee: return bit(kAfSee);
        case kInEngaged: return bit(kAfEngaged);
        case kInTarget: return bit(kAfTarget);
        case kInNoTarget: return 1.0f - bit(kAfTarget);
        case kInDist: return ScoreClamp(s.d / 40.0f);
        case kInHealth: return ScoreClamp(s.health);
        case kInHit: return ScoreClamp(1.0f - s.hitAgo / 5000.0f);
        case kInCrowd: return ScoreClamp((float)s.others / 2.0f);
        case kInGren: return bit(kAfGren);
        case kInDive: return bit(kAfDive);
        case kInRoll: return bit(kAfRoll);
        case kInStrike: return bit(kAfStrike);
        case kInHidden: return bit(kAfHidden);
        case kInKnown: return bit(kAfKnown);
        case kInDryOrLoading: return (f & (kAfDry | kAfLoading)) ? 1.0f : 0.0f;
        case kInLowOrLoading: return (f & (kAfLow | kAfLoading)) ? 1.0f : 0.0f;
    }
    return 0.0f;
}

float ScoreCurveOf(const Consider& c, float x) {
    switch (c.curve) {
        case kCvStep: return x >= c.a ? 1.0f : 0.0f;
        case kCvLinear: return ScoreClamp(c.a * x + c.b);
        case kCvInverse: return 1.0f - x;
        case kCvBell: {
            const float z = (x - c.a) / c.b;
            return std::exp(-z * z);
        }
        case kCvLogistic: return 1.0f / (1.0f + std::exp(-c.b * (x - c.a)));
        case kCvInvSquare: return (1.0f - x) * (1.0f - x);
    }
    return 0.0f;
}

// An option's score: its weight times its considerations, each made up a little for their number (so an option with
// four is not beaten by one with one for that alone: Dave Mark's compensation factor).
float ScoreOf(const ScoreOption& o, const ArchSense& s) {
    float score = o.weight;
    const float makeUp = 1.0f - 1.0f / (float)o.count;
    for (int i = 0; i < o.count; ++i) {
        float v = ScoreClamp(ScoreCurveOf(o.c[i], ScoreInput(s, o.c[i].in)));
        v += (1.0f - v) * makeUp * v;
        score *= v;
        if (score <= 0.0f) return 0.0f;
    }
    return score;
}

void ScoresThink(ArchCtx& c) {
    ArchState& ar = *c.ar;
    const unsigned long now = c.now;
    float score[kScoreOptionCount];
    for (int i = 0; i < kScoreOptionCount; ++i) {
        const ScoreOption& o = kScoreOptions[i];
        float v = ScoreOf(o, c.s);
        if (v <= 0.0f) {
            score[i] = 0.0f;
            continue;
        }
        if (i == ar.option && o.skill == ar.skill && !ar.over) v *= kScoreMomentum;
        if (ar.doneAt[o.skill] && now - ar.doneAt[o.skill] < o.restMs) v *= kScoreRest;
        if (ar.failedAt[o.skill] && now - ar.failedAt[o.skill] < kScoreFailedMs) v = 0.0f;
        if (!c.dry) v *= 0.94f + (float)Dice(13) / 100.0f;
        score[i] = v;
    }
    for (int attempt = 0; attempt < 4; ++attempt) {
        int best = -1, second = -1, third = -1;
        for (int i = 0; i < kScoreOptionCount; ++i) {
            if (score[i] <= 0.0f) continue;
            if (best < 0 || score[i] > score[best]) third = second, second = best, best = i;
            else if (second < 0 || score[i] > score[second]) third = second, second = i;
            else if (third < 0 || score[i] > score[third]) third = i;
        }
        if (best < 0) return;
        ar.option = best;
        const ArchRun run = ArchDo(c, kScoreOptions[best].skill);
        if (run == kRunRunning) {
            if (!c.dry) ++g.ar.choices, g.ar.sumBest += score[best], g.ar.sumMargin += score[best] - (second >= 0 ? score[second] : 0.0f);
            char text[96];
            int used = snprintf(text, sizeof text, "%s %.2f", kScoreOptions[best].name, score[best]);
            if (second >= 0) used += snprintf(text + used, sizeof text - used, " over %s %.2f", kScoreOptions[second].name, score[second]);
            if (third >= 0 && score[third] >= 0.01f && used < (int)sizeof text - 24) snprintf(text + used, sizeof text - used, ", %s %.2f", kScoreOptions[third].name, score[third]);
            ArchSay(c, text, kScoreOptions[best].name);  // (a log line when the winner changes: the scores move every thought)
            return;
        }
        score[best] = 0.0f;  // (over or failed: the next best, now)
    }
}

// ---- 3 The planner: goal-oriented action planning with A* -------------------------------------------------------------

enum PlanBit : uint32_t {
    kPbTarget = 1u << 0, kPbKnown = 1u << 1, kPbSee = 1u << 2, kPbInRange = 1u << 3, kPbNear = 1u << 4, kPbAngle = 1u << 5, kPbPressed = 1u << 6,
    kPbLoaded = 1u << 7, kPbSafe = 1u << 8, kPbDown = 1u << 9, kPbGren = 1u << 10, kPbDive = 1u << 11, kPbRoll = 1u << 12, kPbDodged = 1u << 13,
    kPbStrike = 1u << 14
};
// (What steps give that the senses cannot see: kept kArchGaveMs.)
const uint32_t kPlanRemembered = kPbAngle | kPbPressed | kPbDodged;
enum PlanGoal : int { kGoalSurvive, kGoalReady, kGoalKill, kGoalFind, kGoals };
const char* const kGoalNames[kGoals] = {"survive", "ready", "kill", "find"};
const uint32_t kGoalBits[kGoals] = {kPbSafe, kPbLoaded, kPbDown, kPbTarget};
struct PlanStep {
    const char* name;
    int skill;
    uint32_t pre, preNot, add, del;
    float cost;
    bool hard = false;  // only under the lab word hard (hardcover.inc)
};
const PlanStep kPlanSteps[] = {
    {"roam", kSkRoam, 0, kPbTarget, kPbTarget | kPbKnown, 0, 8},
    {"hunt", kSkHunt, kPbTarget, kPbSee, kPbSee | kPbInRange, 0, 6},
    {"flank", kSkFlank, kPbTarget | kPbKnown, kPbSee, kPbSee | kPbInRange | kPbAngle, 0, 7},
    {"grenade", kSkGrenade, kPbTarget | kPbKnown | kPbGren, kPbSee, kPbPressed, kPbGren, 2},
    {"push", kSkPush, kPbSee, kPbInRange, kPbInRange | kPbPressed, 0, 3},
    {"arc", kSkArc, kPbSee, kPbNear, kPbInRange | kPbAngle, 0, 2},
    {"swing", kSkSwing, kPbSee | kPbInRange, kPbAngle, kPbAngle, 0, 2},
    {"peek", kSkPeek, kPbSee | kPbInRange, kPbNear | kPbPressed, kPbPressed, 0, 2},
    {"dance", kSkDance, kPbSee | kPbInRange | kPbAngle, 0, kPbDown, 0, 2},         // (finishers: Down)
    {"strafe", kSkStrafe, kPbSee | kPbInRange | kPbPressed, 0, kPbDown, 0, 2},
    {"dive", kSkDive, kPbSee | kPbInRange | kPbDive, 0, kPbDown, kPbDive, 4},
    {"strafe", kSkStrafe, kPbSee, 0, kPbDown, 0, 6},
    {"strike", kSkStrike, kPbStrike, 0, kPbDown, kPbStrike, 1},
    {"roll", kSkRoll, kPbRoll, 0, kPbDodged, kPbRoll, 1},
    {"cover", kSkCover, kPbTarget, kPbSafe, kPbSafe, kPbSee, 4},
    {"cover", kSkCover, kPbTarget | kPbDodged, kPbSafe, kPbSafe, kPbSee, 1},
    {"fight from cover", kSkCover, kPbSee | kPbInRange, kPbNear, kPbDown, 0, 3.9f, true},  // (about even with the 4.0 two-step fights)
    {"back off", kSkBackoff, kPbSee, kPbLoaded, kPbLoaded, 0, 3},
    {"reload", kSkReload, 0, kPbSee | kPbLoaded, kPbLoaded, 0, 1},
};
const int kPlanStepCount = (int)(sizeof kPlanSteps / sizeof kPlanSteps[0]);
enum PlanWhy : int { kWhyOver, kWhyGoal, kWhyNeeds, kWhyHit, kWhyFailed, kWhyOld, kWhys };
const char* const kWhyNames[kWhys] = {"over", "goal", "needs", "hit", "failed", "old"};

// What a step costs in this situation (never under 1).
float PlanCost(int a, uint32_t f) {
    float cost = kPlanSteps[a].cost;
    switch (kPlanSteps[a].skill) {
        case kSkHunt: cost += (f & kAfHit) ? 2.0f : 0.0f; break;
        case kSkFlank: cost += (f & kAfHurt) ? 4.0f : (f & kAfWell) ? -2.0f : 0.0f; break;
        case kSkPush: cost += (f & kAfHurt) ? 3.0f : 0.0f; break;
        case kSkSwing: cost += (f & kAfCrowd) ? 3.0f : 0.0f; break;
        case kSkPeek: cost += (f & kAfHit) ? 4.0f : 0.0f; break;
        case kSkDive: cost -= (f & kAfHit) ? 3.0f : 0.0f; break;
        case kSkStrafe: cost -= kPlanSteps[a].cost > 4.0f && (f & kAfCrowd) ? 2.0f : 0.0f; break;
        case kSkBackoff: cost += (f & kAfHit) ? 3.0f : 0.0f; break;
        case kSkCover:
            // (Hard cover peeks and fires from its wall: a way to win a fight, best when it is being hit.)
            if (kPlanSteps[a].hard) cost = (f & kAfHit) ? 1.5f : (f & (kAfHurt | kAfCrowd)) ? 2.5f : kPlanSteps[a].cost;
            break;
        default: break;
    }
    return cost < 1.0f ? 1.0f : cost;
}

bool PlanLoaded(uint32_t f) { return !(f & kAfLoading) && !((f & kAfEngaged) ? (f & kAfDry) : (f & kAfLow)); }

// The world's state for planning, from the facts (and what its last steps gave).
uint32_t PlanWorld(const ArchSense& s, const ArchState& ar, unsigned long now) {
    const uint32_t f = s.facts;
    uint32_t w = 0;
    if (f & kAfTarget) w |= kPbTarget;
    if (f & kAfKnown) w |= kPbKnown;
    if (f & kAfEngaged) w |= kPbSee;  // (seen, or lost a moment ago: the fight goes on)
    if (f & kAfInRange) w |= kPbInRange;
    if (f & kAfNear) w |= kPbNear;
    if (PlanLoaded(f)) w |= kPbLoaded;
    if ((f & kAfHidden) || !(f & kAfTarget)) w |= kPbSafe;
    if (f & kAfGren) w |= kPbGren;
    if (f & kAfDive) w |= kPbDive;
    if (f & kAfRoll) w |= kPbRoll;
    if (f & kAfStrike) w |= kPbStrike;
    if (now < ar.gaveUntil) w |= ar.gave;
    return w;
}

// The goal by priority: survive (hurt, hit, seen), ready (a reload due), kill (an opponent), find (nobody).
int PlanGoalOf(uint32_t f) {
    if ((f & (kAfTarget | kAfHurt | kAfHit)) == (kAfTarget | kAfHurt | kAfHit) && !(f & kAfHidden)) return kGoalSurvive;
    if (!PlanLoaded(f)) return kGoalReady;
    return (f & kAfTarget) ? kGoalKill : kGoalFind;
}

// A* over world states from `start` to a state with all of `goal`: at most kPlanDeep steps and kPlanNodesMost states;
// the steps into `out` (their number back, 0 for none); the states looked at into `states`.
int PlanSearch(uint32_t start, uint32_t goal, const float* cost, const bool* barred, int* out, int* states) {
    struct Node {
        uint32_t state;
        float g;
        int parent, step, depth;
        bool closed;
    };
    Node nodes[kPlanNodesMost];
    int count = 0;
    nodes[count++] = Node{start, 0.0f, -1, -1, 0, false};
    for (;;) {
        int best = -1;
        float bestF = 1e9f;
        for (int i = 0; i < count; ++i) {
            if (nodes[i].closed) continue;
            const float f = nodes[i].g + ((nodes[i].state & goal) == goal ? 0.0f : 1.0f);
            if (f < bestF) best = i, bestF = f;
        }
        if (best < 0) break;
        nodes[best].closed = true;
        const Node at = nodes[best];
        if ((at.state & goal) == goal) {
            if (at.depth == 0) break;
            for (int n = best, k = at.depth - 1; n > 0 && k >= 0; n = nodes[n].parent, --k) out[k] = nodes[n].step;
            *states = count;
            return at.depth;
        }
        if (at.depth >= kPlanDeep) continue;
        for (int a = 0; a < kPlanStepCount; ++a) {
            const PlanStep& step = kPlanSteps[a];
            if (barred[a] || (at.state & step.pre) != step.pre || (at.state & step.preNot)) continue;
            const uint32_t next = (at.state | step.add) & ~step.del;
            if (next == at.state) continue;
            const float g2 = at.g + cost[a];
            int same = -1;
            for (int i = 0; i < count; ++i) {
                if (nodes[i].state == next) same = i;
            }
            if (same >= 0) {
                if (g2 >= nodes[same].g) continue;
                nodes[same] = Node{next, g2, best, a, at.depth + 1, false};
            } else if (count < kPlanNodesMost) {
                nodes[count++] = Node{next, g2, best, a, at.depth + 1, false};
            }
        }
    }
    *states = count;
    return 0;
}

// A plan for the goal now: its steps into the bot's plan.
void PlanMake(ArchCtx& c, int goal, int why) {
    ArchState& ar = *c.ar;
    const unsigned long now = c.now;
    float cost[kPlanStepCount];
    bool barred[kPlanStepCount];
    const bool hard = HardOn();
    for (int a = 0; a < kPlanStepCount; ++a) {
        cost[a] = PlanCost(a, c.s.facts) + (c.dry ? 0.0f : (float)Dice(40) / 100.0f);  // (a little chance between equals)
        barred[a] = now < ar.barredUntil[a] || (kPlanSteps[a].hard && !hard);
    }
    int states = 0;
    const int count = PlanSearch(PlanWorld(c.s, ar, now), kGoalBits[goal], cost, barred, ar.plan, &states);
    ar.goal = goal, ar.planCount = count, ar.planStep = 0, ar.planAt = now ? now : 1;
    if (c.dry) return;
    ++g.ar.replans[why];
    if (!count) ++g.ar.noPlan;
    else ++g.ar.plans[goal], g.ar.planSteps += count, g.ar.planStates += states;
}

// The plan in words, the step under way in brackets: "kill: arc > [dance]".
void PlanText(const ArchState& ar, char* text, size_t size) {
    int used = snprintf(text, size, "%s:", kGoalNames[ar.goal >= 0 ? ar.goal : kGoalFind]);
    for (int i = 0; i < ar.planCount && used < (int)size - 16; ++i) {
        const char* name = kPlanSteps[ar.plan[i]].name;
        used += snprintf(text + used, size - used, i == ar.planStep ? "%s [%s]" : "%s %s", i ? " >" : "", name);
    }
}

void PlannerThink(ArchCtx& c) {
    ArchState& ar = *c.ar;
    const unsigned long now = c.now;
    const uint32_t f = c.s.facts;
    const int goal = PlanGoalOf(f);
    int why = -1;
    if (ar.planStep >= ar.planCount) why = kWhyOver;
    else if (goal < ar.goal) why = kWhyGoal;  // (a goal of higher priority; a plan for a higher one is not left for a lower)
    else if ((f & kAfHitNew) && kPlanSteps[ar.plan[ar.planStep]].skill == kSkPeek) why = kWhyHit;
    else if (now - ar.planAt >= kArchPlanOldMs) why = kWhyOld;
    else if (ar.over || ar.skill != kPlanSteps[ar.plan[ar.planStep]].skill) {
        const PlanStep& step = kPlanSteps[ar.plan[ar.planStep]];
        const uint32_t world = PlanWorld(c.s, ar, now);
        if ((world & step.pre) != step.pre || (world & step.preNot)) why = kWhyNeeds;  // (a step not begun yet that no longer can)
    }
    if (why >= 0) PlanMake(c, goal, why);
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (ar.planStep >= ar.planCount) {
            // (No plan reaches the goal: it fights on, closes in or roams.)
            const int skill = (f & kAfEngaged) ? kSkStrafe : (f & kAfTarget) ? kSkHunt : kSkRoam;
            ArchDo(c, skill);
            char text[64];
            snprintf(text, sizeof text, "%s: no plan, %s", kGoalNames[goal], kSkillNames[skill]);
            ArchSay(c, text);
            return;
        }
        const int a = ar.plan[ar.planStep];
        const ArchRun run = ArchDo(c, kPlanSteps[a].skill);
        if (run == kRunRunning) {
            char text[96];
            PlanText(ar, text, sizeof text);
            ArchSay(c, text);
            return;
        }
        if (run == kRunDone) {
            const uint32_t gave = kPlanSteps[a].add & kPlanRemembered;
            if (gave) ar.gave = (now < ar.gaveUntil ? ar.gave : 0) | gave, ar.gaveUntil = now + kArchGaveMs;
            if (++ar.planStep < ar.planCount) continue;
            PlanMake(c, PlanGoalOf(f), kWhyOver);
        } else {
            ar.barredUntil[a] = now + kArchBarredMs;
            PlanMake(c, PlanGoalOf(f), kWhyFailed);
        }
    }
}

// ---- 4 The player: a virtual player ------------------------------------------------------------------------------

enum PlayerHabit : int { kHabitRoam, kHabitHunt, kHabitOpen, kHabitTrade, kHabitShift, kHabitEvade, kHabitReload, kHabitThrow, kHabits };
const char* const kHabitNames[kHabits] = {"roam", "hunt", "open", "trade", "shift", "evade", "reload", "throw"};
const unsigned long kPlayerEvadeEveryMs = 8000, kPlayerThrowEveryMs = 10000, kPlayerViewStaleMs = 500;
const float kPlayerSpringW = 14.0f, kPlayerSpringDamp = 0.75f, kPlayerTurnMost = 540.0f, kPlayerLead = 0.7f;

// Its eyes: a thought's percept into the ring.
void PlayerSee(ArchState& ar, const ArchPercept& p) {
    ar.seen[ar.seenNext] = p;
    ar.seenNext = (ar.seenNext + 1) % kPlayerSeenMost;
    if (ar.seenCount < kPlayerSeenMost) ++ar.seenCount;
}

// What its mind has to go on: the newest percept at least `lag` old (else the oldest it has).
const ArchPercept* PlayerLate(const ArchState& ar, unsigned long now, unsigned long lag) {
    const ArchPercept* best = nullptr;
    const ArchPercept* oldest = nullptr;
    for (int i = 0; i < ar.seenCount; ++i) {
        const ArchPercept& p = ar.seen[i];
        if (!oldest || p.at < oldest->at) oldest = &p;
        if (now - p.at >= lag && (!best || p.at > best->at)) best = &p;
    }
    return best ? best : oldest;
}

// A crosshair moved by a hand: a damped spring toward where it wants to aim, turning at most kPlayerTurnMost.
void PlayerSpring(float& view, float& rate, float want, float dt) {
    const float err = ShortTurn(want - view);
    const float accel = kPlayerSpringW * kPlayerSpringW * err - 2.0f * kPlayerSpringDamp * kPlayerSpringW * rate;
    rate = std::max(-kPlayerTurnMost, std::min(kPlayerTurnMost, rate + accel * dt));
    view = ShortTurn(view + rate * dt);
}

// Its trigger: pressed in bursts (longer up close) while `ready` (the crosshair on them, its eyes on them), rests between.
void PlayerTrigger(ArchState& ar, bool ready, float d, unsigned long now) {
    if (ar.trigger) {
        if (!ready || now >= ar.triggerUntil) {
            ar.trigger = false;
            g.ar.burstMs += now - ar.burstAt;
            ar.triggerUntil = now + (d > 22.0f ? MindSpan(200, 400) : MindSpan(120, 280));
        }
    } else if (ready && now >= ar.triggerUntil) {
        ar.trigger = true, ar.burstAt = now;
        ar.triggerUntil = now + (d < 10.0f ? MindSpan(600, 1100) : d <= 22.0f ? MindSpan(350, 700) : MindSpan(150, 350));
        ++g.ar.bursts;
    }
}

// Where its hand takes the crosshair: where they were a reaction ago (the ring of their places), led along their way
// then by kPlayerLead of what they went in a reaction.
void PlayerAimAt(const ArchState& ar, unsigned long now, Spot* aim) {
    int at = -1, oldest = -1;
    for (int i = 0; i < ar.trackCount; ++i) {
        const unsigned long t = ar.track[i].at;
        if (oldest < 0 || t < ar.track[oldest].at) oldest = i;
        if (now - t >= ar.lagMs && (at < 0 || t > ar.track[at].at)) at = i;
    }
    if (at < 0) at = oldest;
    if (at < 0) return;
    int before = -1;
    for (int i = 0; i < ar.trackCount; ++i) {
        const unsigned long t = ar.track[i].at;
        if (t < ar.track[at].at && ar.track[at].at - t >= 100 && (before < 0 || t > ar.track[before].at)) before = i;
    }
    aim->x = ar.track[at].x, aim->y = ar.track[at].y;
    if (before < 0) return;
    const float dt = (float)(ar.track[at].at - ar.track[before].at) / 1000.0f, lead = (float)ar.lagMs / 1000.0f * kPlayerLead;
    aim->x += (ar.track[at].x - ar.track[before].x) / dt * lead;
    aim->y += (ar.track[at].y - ar.track[before].y) / dt * lead;
}

// Its hands, every frame of a fight (StyleFrame, before the pad's gun): the crosshair turned by the hand toward where
// it aims, the keys' view, and the trigger (PadGun holds the gun while it is up).
void PlayerFrame(void* thread, Member& member, uint32_t handle, unsigned long now) {
    ArchState& ar = member.ar;
    StyleState& st = member.st;
    const unsigned long was = ar.viewAt;
    const bool fresh = !was || now < was || now - was > kPlayerViewStaleMs;
    if (fresh) {  // (a new fight: the crosshair is where the body faces)
        const CommandResult facing = Call(thread, kGetPedHeading, handle);
        ar.view = facing.ok && std::isfinite(facing.Float()) ? facing.Float() : 0.0f;
        ar.viewRate = 0, ar.trackCount = 0, ar.trigger = false, ar.seeAt = 0;
    }
    const unsigned long ms = fresh ? 0 : now - was;
    ar.viewAt = now ? now : 1;
    st.holdFire = true;
    const uint32_t whom = st.aimWhom;
    if (!whom || !Living(thread, whom)) return;
    if (whom != ar.trackWhom) ar.trackWhom = whom, ar.trackCount = 0, ar.seeAt = 0;
    const Spot here = Where(thread, handle), there = Where(thread, whom);
    ar.track[ar.trackNext] = {now, there.x, there.y};
    ar.trackNext = (ar.trackNext + 1) % kPlayerTrackMost;
    if (ar.trackCount < kPlayerTrackMost) ++ar.trackCount;
    Spot aim = there;
    PlayerAimAt(ar, now, &aim);
    PlayerSpring(ar.view, ar.viewRate, HeadingTo(here, aim), (float)ms / 1000.0f);
    const float d = BetweenFlat(here, there);
    const bool onAim = AngleOff(ar.view, HeadingTo(here, there)) <= 4.0f + 30.0f / std::max(d, 1.0f);
    // (Its eyes on them a reaction long, timed to the frame: a thought apart would add up to a whole thought to it.)
    if (!member.lastClear) ar.seeAt = 0;
    else if (!ar.seeAt) ar.seeAt = now ? now : 1;
    const bool sees = ar.seeAt && now - ar.seeAt >= ar.lagMs;
    PlayerTrigger(ar, onAim && sees, d, now);
    st.holdFire = !ar.trigger;
    if (member.lastClear) {
        g.ar.sightMs += ms;
        if (ar.trigger) g.ar.triggerMs += ms;
    }
}

// The habit its late eyes call for: roam with nobody, evade when hurt and hit (not too often), seen through; out of a
// fight a throw, a reload or the hunt; in one a reload when dry, an opening from the hunt, a shift when hit trading.
int PlayerHabitNow(ArchState& ar, uint32_t seen, unsigned long now) {
    const int habit = ar.habit;
    if (!(seen & kAfTarget)) return kHabitRoam;
    if ((seen & (kAfHurt | kAfHit)) == (kAfHurt | kAfHit) && !(seen & kAfHidden) && habit != kHabitEvade && now - ar.evadeAt >= kPlayerEvadeEveryMs) {
        ar.evadeAt = now;
        return kHabitEvade;
    }
    if (habit == kHabitEvade || habit == kHabitReload || habit == kHabitThrow) return habit;  // (seen through: PlayerAfter)
    if (!(seen & kAfEngaged)) {
        if ((seen & kAfGren) && now - ar.throwAt >= kPlayerThrowEveryMs) {
            ar.throwAt = now;
            return kHabitThrow;
        }
        if ((seen & kAfLow) && !(seen & kAfLoading)) return kHabitReload;
        return kHabitHunt;
    }
    if (seen & kAfDry) return kHabitReload;
    if (habit != kHabitOpen && habit != kHabitTrade && habit != kHabitShift) return kHabitOpen;
    if ((seen & kAfHitNew) && habit == kHabitTrade) return kHabitShift;
    return habit;
}

// The skill a habit plays, by what it saw.
int PlayerSkillFor(int habit, const ArchSense& seen) {
    const uint32_t f = seen.facts;
    switch (habit) {
        case kHabitRoam: return kSkRoam;
        case kHabitHunt: return kSkHunt;
        case kHabitThrow: return kSkGrenade;
        case kHabitReload: return (f & kAfEngaged) ? kSkBackoff : kSkReload;
        case kHabitEvade: return kSkCover;
        case kHabitOpen:
            if (f & kAfStrike) return kSkStrike;
            if ((f & (kAfDive | kAfHit)) == (kAfDive | kAfHit)) return kSkDive;
            return (f & kAfFar) ? kSkPush : kSkStrafe;
        case kHabitShift:
            if ((f & (kAfRoll | kAfHitNew)) == (kAfRoll | kAfHitNew)) return kSkRoll;
            return Dice(2) ? kSkArc : kSkSwing;
        default:  // (trade)
            if (seen.d < 12.0f) return kSkDance;
            if (seen.d > 22.0f) return Dice(2) ? kSkPeek : kSkStrafe;
            return Dice(2) ? kSkStrafe : kSkDance;
    }
}

// The habit after its skill ended, by what is so now: trades, a shift after two, back to trading; out of a fight the
// hunt, with nobody about the roam.
int PlayerAfter(ArchState& ar, int habit, uint32_t f) {
    const int fallback = (f & kAfEngaged) ? kHabitTrade : (f & kAfTarget) ? kHabitHunt : kHabitRoam;
    switch (habit) {
        case kHabitRoam: return (f & kAfTarget) ? kHabitHunt : kHabitRoam;
        case kHabitHunt: return (f & kAfEngaged) ? kHabitOpen : fallback;
        case kHabitTrade:
            if (!(f & kAfEngaged)) return fallback;
            if (++ar.trades < 2) return kHabitTrade;
            ar.trades = 0;
            return kHabitShift;
        default: return fallback;
    }
}

void PlayerThink(ArchCtx& c) {
    ArchState& ar = *c.ar;
    const unsigned long now = c.now;
    ArchPercept seen;
    seen.at = now, seen.s = c.s;
    PlayerSee(ar, seen);
    ar.lagMs = c.dry ? 220 : ToolkitReactMs(*c.member, false, now);
    const ArchPercept& late = *PlayerLate(ar, now, ar.lagMs);
    if (!c.dry) g.ar.lagSum += now - late.at, ++g.ar.lagCount;
    int habit = PlayerHabitNow(ar, late.s.facts, now);
    bool pick = habit != ar.habit || ar.over || ar.skill == kSkNone || (habit == kHabitReload && ar.skill != PlayerSkillFor(habit, late.s));
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (habit != ar.habit) {
            ar.habit = habit;
            if (!c.dry) ++g.ar.habits[habit];
        }
        const int skill = pick ? PlayerSkillFor(habit, late.s) : ar.skill;
        if (ArchDo(c, skill) == kRunRunning) {
            char text[96], key[48];
            snprintf(key, sizeof key, "%s: %s", kHabitNames[habit], kSkillNames[skill]);
            snprintf(text, sizeof text, "%s (on what it saw %lu ms ago)", key, now - late.at);
            ArchSay(c, text, key);
            return;
        }
        habit = PlayerAfter(ar, habit, c.s.facts);
        pick = true;
    }
}

// ---- The hook ------------------------------------------------------------------------------------------------------

// Lab word steady (the think layer, h016 film: an opponent dropped out of what it knows for a moment and the mind went
// from hunt to roam and back every 1.5 to 2 s, each time on a new route, and the body turned to and fro on the spot:
// Nadia 5.5 s at a railing, Rook 5.5 s by a route point). A bot of an architecture that loses its opponent goes on
// after them for kSteadyKeepMs from when it last had them (Think's own way there), unless they died or another is taken.
const unsigned long kSteadyKeepMs = 5000;
uint32_t ArchKeepTarget(void* thread, Member& member, uint32_t target, unsigned long now) {
    ArchState& ar = member.ar;
    if (!IsArch(StyleOf(member)) || !LabOption("steady")) return target;
    if (target != kSlots) {
        ar.keptTarget = target, ar.keptAt = now, ar.keeping = false;
        return target;
    }
    if (!ar.keptAt || now - ar.keptAt >= kSteadyKeepMs || !Living(thread, BridgeSlotHandle(ar.keptTarget))) return target;
    if (!ar.keeping) {
        ar.keeping = true;
        if (++g.ar.steadyKeeps <= 12 || LabOption("stylelog")) {
            Log("arch: %s keeps after slot %u, out of what it knows: goes on after them up to %.1f s more", member.name, (unsigned)ar.keptTarget,
                (float)(kSteadyKeepMs - (now - ar.keptAt)) / 1000.0f);
        }
    }
    ++g.ar.steadyKept;
    return ar.keptTarget;
}

void ArchSelfTest();

// Each thought of a bot under an arch word (StyleThink): its mind picks and runs a skill; the body is moved by the pad,
// or by Think's own way to its opponent (false: Think goes on), or by Explore.
bool ArchThink(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    ArchSelfTest();
    StyleState& st = member.st;
    ArchState& ar = member.ar;
    uint32_t targetHandle = target != kSlots ? BridgeSlotHandle(target) : 0;
    if (targetHandle && !Living(thread, targetHandle)) targetHandle = 0;
    ArchCtx c;
    c.thread = thread, c.member = &member, c.ar = &ar, c.handle = handle, c.here = here, c.now = now, c.kind = st.style;
    c.target = targetHandle ? target : kSlots, c.targetHandle = targetHandle;
    if (targetHandle) c.there = StyleThere(member, target, Where(thread, targetHandle), now);
    c.s = ArchSenses(thread, member, handle, here, c.there, c.target, targetHandle, now);
    if (c.s.facts & kAfEngaged) {
        c.there = StyleEngage(thread, member, handle, here, target, targetHandle, now);
    } else {
        st.aimWhom = 0;
        if (now - member.lastClearAt > kStyleReactForgetMs) st.reactWhom = 0;
    }
    if (targetHandle) StyleToward(here, c.there, &c.tx, &c.ty);
    st.keys = st.style == kArchPlayer;
    ar.body = kBodyPad;
    switch (st.style) {
        case kArchTree: TreeThink(c); break;
        case kArchScores: ScoresThink(c); break;
        case kArchPlanner: PlannerThink(c); break;
        default: PlayerThink(c); break;
    }
    // (Nothing under way after the thought: the body is not left standing.)
    if (ar.over) ar.body = !targetHandle ? kBodyRoam : (c.s.facts & kAfEngaged) ? kBodyPad : kBodyHunt;
    ThinkMark(member, ar.text);
    switch (ar.body) {
        case kBodyHunt:
            st.fight = false, st.aimWhom = 0;
            return false;
        case kBodyRoam:
            st.fight = false, st.aimWhom = 0;
            StyleExplore(thread, member, handle, here, now);
            return true;
        default:
            st.fight = true;
            if (!(c.s.facts & kAfEngaged)) member.exploringSince = 0, member.moveUntil = 0;
            if (member.doing != Doing::Melee || now - member.lastMelee >= kMeleeTakesMs) member.doing = Doing::Shooting;
            if (c.target != kSlots) member.target = c.target;
            return true;
    }
}

// ---- The self test and the summary ---------------------------------------------------------------------------------

// Once a match, in the log: each mind given set situations (no game touched) picks what it should; the planner's plans,
// the player's late senses, trigger and crosshair hold. "arch: self test: ok (...)" or FAILED with what went wrong.
void ArchSelfTest() {
    if (g.ar.tested) return;
    g.ar.tested = true;
    TreeBuild();
    char failed[240] = "";
    int checks = 0, used = 0;
    const auto fail = [&](const char* mind, const char* what, int got) {
        if (used < (int)sizeof failed - 48) used += snprintf(failed + used, sizeof failed - used, "%s%s %s gave %s", used ? "; " : "", mind, what, kSkillNames[got]);
    };
    if (g_tree.bad || g_tree.root < 0) fail("tree", "table", kSkNone);
    static ArchState ar;
    const uint32_t fight = kAfTarget | kAfSee | kAfEngaged | kAfKnown | kAfInRange | kAfWell;
    struct Case {
        const char* what;
        uint32_t facts;
        float d, health, hitAgo;
        uint32_t want;          // the skills either may give (bits by ArchSkill)
    };
    const auto B = [](int skill) { return 1u << skill; };
    const uint32_t combos = B(kSkDance) | B(kSkArc) | B(kSkSwing) | B(kSkPeek) | B(kSkStrafe);
    const Case cases[] = {
        {"strike", fight | kAfStrike | kAfNear, 2.0f, 1.0f, 1e9f, B(kSkStrike)},
        {"nobody", kAfWell, 0.0f, 1.0f, 1e9f, B(kSkRoam)},
        {"unseen", kAfTarget | kAfKnown | kAfWell, 30.0f, 1.0f, 1e9f, B(kSkFlank)},
        {"dry", fight | kAfDry | kAfLow, 14.0f, 1.0f, 1e9f, B(kSkBackoff)},
        {"far", fight | kAfFar, 36.0f, 1.0f, 1e9f, B(kSkPush)},
        {"fight", fight, 14.0f, 1.0f, 1e9f, combos},
        {"lost", kAfTarget | kAfEngaged | kAfKnown | kAfGren | kAfWell, 18.0f, 1.0f, 1e9f, B(kSkGrenade)},
        {"hurt", kAfTarget | kAfSee | kAfEngaged | kAfKnown | kAfInRange | kAfHurt | kAfHit, 14.0f, 0.25f, 300.0f, B(kSkCover)},
        {"hit", fight | kAfHit | kAfHitNew | kAfRoll, 14.0f, 0.8f, 100.0f, B(kSkRoll)},
    };
    ArchCtx c;
    c.dry = true, c.ar = &ar, c.now = 100000;
    for (const Case& one : cases) {
        c.s = ArchSense{};
        c.s.facts = one.facts, c.s.d = one.d, c.s.health = one.health, c.s.hitAgo = one.hitAgo, c.s.seenAgo = (one.facts & kAfSee) ? 0.0f : 3000.0f;
        for (const int kind : {kArchTree, kArchScores}) {
            ar = ArchState{}, c.did = kSkNone, c.kind = kind;
            if (kind == kArchTree) TreeThink(c);
            else ScoresThink(c);
            ++checks;
            if (!(one.want & (1u << c.did))) fail(kStyleNames[kind], one.what, c.did);
        }
    }
    // (The planner: an opponent known but unseen takes two steps or more to their fall; hurt and hit with a roll at hand,
    // a roll then cover; a reload under way while hit, cover then the reload; nobody, a roam.)
    struct PlanCase {
        const char* what;
        uint32_t facts;
        int goal, first, last, most;
    };
    const PlanCase plans[] = {
        {"unseen", kAfTarget | kAfKnown | kAfWell, kGoalKill, -1, -2, 4},
        {"hurt", kAfTarget | kAfSee | kAfEngaged | kAfKnown | kAfInRange | kAfHurt | kAfHit | kAfRoll, kGoalSurvive, kSkRoll, kSkCover, 2},
        {"loading", kAfTarget | kAfSee | kAfEngaged | kAfKnown | kAfInRange | kAfLoading | kAfHit, kGoalReady, kSkCover, kSkReload, 2},
        {"nobody", 0, kGoalFind, kSkRoam, kSkRoam, 1},
    };
    for (const PlanCase& one : plans) {
        c.s = ArchSense{};
        c.s.facts = one.facts, c.s.d = 20.0f;
        ar = ArchState{}, c.did = kSkNone, c.kind = kArchPlanner;
        PlannerThink(c);
        ++checks;
        const int first = ar.planCount ? kPlanSteps[ar.plan[0]].skill : kSkNone, last = ar.planCount ? kPlanSteps[ar.plan[ar.planCount - 1]].skill : kSkNone;
        const bool finisher = last == kSkDance || last == kSkStrafe || last == kSkDive || last == kSkStrike;
        const bool ok = ar.goal == one.goal && ar.planCount >= 1 && ar.planCount <= one.most && (one.first < 0 ? ar.planCount >= 2 : first == one.first) &&
                        (one.last == -2 ? finisher : last == one.last);
        if (!ok) fail("planner", one.what, first);
    }
    // (The player: its mind acts on what it saw a reaction ago; its trigger gives bursts with rests; its crosshair takes
    // a 90 degree flick in under half a second with little overshoot and no faster than a hand.)
    ar = ArchState{};
    ArchPercept p;
    p.at = 1000, p.s.facts = kAfSee;
    PlayerSee(ar, p);
    p.at = 1250, p.s.facts = 0;
    PlayerSee(ar, p);
    ++checks;
    if (!(PlayerLate(ar, 1300, 220)->s.facts & kAfSee) || (PlayerLate(ar, 1500, 220)->s.facts & kAfSee)) fail("player", "late senses", kSkNone);
    const int bursts = g.ar.bursts;
    const unsigned long burstMs = g.ar.burstMs;
    int presses = 0;
    bool was = false;
    for (unsigned long t = 0; t < 3000; t += 16) {
        PlayerTrigger(ar, true, 15.0f, 5000 + t);
        if (ar.trigger && !was) ++presses;
        was = ar.trigger;
    }
    g.ar.bursts = bursts, g.ar.burstMs = burstMs;
    ++checks;
    if (presses < 3 || presses > 8) fail("player", "trigger", kSkNone);
    float view = 0, rate = 0, most = 0, over = 0;
    for (int i = 0; i < 25; ++i) {
        PlayerSpring(view, rate, 90.0f, 0.016f);
        most = std::max(most, std::fabs(rate)), over = std::max(over, view - 90.0f);
    }
    ++checks;
    if (std::fabs(view - 90.0f) > 6.0f || over > 15.0f || most > kPlayerTurnMost + 0.1f) fail("player", "crosshair", kSkNone);
    if (failed[0]) Log("arch: self test: FAILED (%s)", failed);
    else Log("arch: self test: ok (%d checks: tree %d, scores %d, planner %d, player 3)", checks, (int)(sizeof cases / sizeof cases[0]),
             (int)(sizeof cases / sizeof cases[0]), (int)(sizeof plans / sizeof plans[0]));
}

void ArchSummary() {
    for (int k = 0; k < 4; ++k) {
        const int s = kArchTree + k;
        if (!g.st.bots[s]) continue;
        char text[320] = "";
        for (int skill = kSkStrafe, used = 0; skill < kSkCount && used < (int)sizeof text - 24; ++skill) {
            if (g.ar.begun[k][skill]) used += snprintf(text + used, sizeof text - used, "%s%s %d", used ? ", " : "", kSkillNames[skill], g.ar.begun[k][skill]);
        }
        char why[320] = "";
        int failed = 0;
        for (int skill = kSkStrafe; skill < kSkCount; ++skill) failed += g.ar.refused[k][skill] + g.ar.broke[k][skill];
        for (int skill = kSkStrafe, used = 0; skill < kSkCount && used < (int)sizeof why - 32; ++skill) {
            if (g.ar.refused[k][skill] || g.ar.broke[k][skill])
                used += snprintf(why + used, sizeof why - used, "%s%s %d/%d", used ? ", " : "", kSkillNames[skill], g.ar.refused[k][skill], g.ar.broke[k][skill]);
        }
        Log("arch: summary %s: skills begun: %s; %d done, %d failed, %d cut short; %d decision(s); failed (could not begin/broke off): %s", kStyleNames[s],
            text, g.ar.done[k], failed, g.ar.cut[k], g.ar.decisions[k], why);
    }
    if (g.st.bots[kArchTree] && g_tree.root >= 0) {
        char text[320] = "";
        const TreeNode& root = g_tree.nodes[g_tree.root];
        for (int i = 0, used = 0; i < root.count && used < (int)sizeof text - 32; ++i) {
            used += snprintf(text + used, sizeof text - used, "%s%s %d", i ? ", " : "", g_tree.nodes[root.kids[i]].name, g.ar.treeBranch[i]);
        }
        Log("arch: summary tree: thoughts per branch: %s", text);
    }
    if (g.st.bots[kArchScores] && g.ar.choices) {
        Log("arch: summary scores: %d choice(s), the winner %.2f on average, %.2f over the next", g.ar.choices, g.ar.sumBest / (float)g.ar.choices,
            g.ar.sumMargin / (float)g.ar.choices);
    }
    if (g.st.bots[kArchPlanner]) {
        const int plans = g.ar.plans[0] + g.ar.plans[1] + g.ar.plans[2] + g.ar.plans[3];
        Log("arch: summary planner: plans for survive %d, ready %d, kill %d, find %d; %.1f step(s) and %.0f state(s) a plan; made again: over %d, goal %d, "
            "needs %d, hit %d, failed %d, old %d; no plan %d",
            g.ar.plans[0], g.ar.plans[1], g.ar.plans[2], g.ar.plans[3], plans ? (float)g.ar.planSteps / (float)plans : 0.0f,
            plans ? (float)g.ar.planStates / (float)plans : 0.0f, g.ar.replans[kWhyOver], g.ar.replans[kWhyGoal], g.ar.replans[kWhyNeeds],
            g.ar.replans[kWhyHit], g.ar.replans[kWhyFailed], g.ar.replans[kWhyOld], g.ar.noPlan);
    }
    if (g.st.bots[kArchPlayer]) {
        char text[200] = "";
        for (int h = 0, used = 0; h < kHabits && used < (int)sizeof text - 24; ++h) used += snprintf(text + used, sizeof text - used, "%s%s %d", h ? ", " : "", kHabitNames[h], g.ar.habits[h]);
        Log("arch: summary player: its mind %.0f ms behind its eyes on average; %d burst(s), %.0f ms each; trigger held %.0f%% of the time in sight; %d key "
            "change(s); habits: %s",
            g.ar.lagCount ? (float)g.ar.lagSum / (float)g.ar.lagCount : 0.0f, g.ar.bursts, g.ar.bursts ? (float)g.ar.burstMs / (float)g.ar.bursts : 0.0f,
            g.ar.sightMs ? 100.0f * (float)g.ar.triggerMs / (float)g.ar.sightMs : 0.0f, g.ar.keyChanges, text);
    }    HardSummary();
}
