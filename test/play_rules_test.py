#!/usr/bin/env python3
"""Max Payne 3 KEX: the faults the owner reported on 2026-12-09 stay fixed (a check of the logic library's code).

The owner's own game of 2026-12-07 counted 153 standing bursts in 9 minutes, 16 of 46 hits from out of sight not
answered, every death screen mark on the same spot of the right hip, and New York Minute bots on the single best
weapon of their kind. This reads the code and fails when:

  - a skill above Fugitive stands for a burst by choice (kMindSkills' first column), or a skill from Dead on Arrival
    up does not always turn on a shooter it did not see (its flick column under 100);
  - the A-D strafing leg or the count of fighting bots standing still while firing is gone;
  - the death record is given the body's own place instead of the hit's (DeathRecordHit must use RecordPlace);
  - Bullet Time is kept back because of who the opponent is (a test of slot 0, the human, in its case);
  - the strong bots' weapon choice takes the single best of its kind again (WeaponWanted must use WeaponTakenBy);
  - the spectate film's lab player is not left out of the bots' targets, or the film's request file is written
    outside the spectate code;
  - a giveaway of blind review 1 (r389c) comes back: a closed way tried again and again, careful walking for good,
    sore bots that never back off, rolls after kills with nobody else about, an untrustworthy match log.

Usage:  play_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import ROOT, all_sources, body_of


def mind_rows(text: str) -> list[list[str]]:
    block = re.search(r"const MindSkill kMindSkills\[\] = \{(.*?)\n\};", text, re.S)
    if not block:
        return []
    return [re.findall(r"[\d.]+f?", row.split("//")[0]) for row in re.findall(r"^\s*\{([^}]*)\},", block.group(1), re.M)]


def check() -> list[str]:
    problems: list[str] = []
    mind = (ROOT / "mind.inc").read_text()
    rows = mind_rows(mind)
    if len(rows) != 6:
        problems.append(f"mind.inc: kMindSkills has {len(rows)} rows, 6 expected")
    for skill, row in enumerate(rows):
        stand, flick = int(row[0]), int(row[8])
        if skill > 0 and stand:
            problems.append(f"mind.inc: skill {skill} stands for a burst in {stand}% of its legs (owner 2026-12-09: the movement never stops)")
        if skill >= 2 and flick < 100:
            problems.append(f"mind.inc: skill {skill} turns on an unseen shooter only {flick}% of the time")
    for needed in ("kStrafePct", "strafeLegs", "stillFiringMs", "heldTurns"):
        if needed not in mind:
            problems.append(f"mind.inc: {needed} is gone (A-D strafing, the still-while-firing count, held shots turning the body)")
    damage = (ROOT / "damage.inc").read_text()
    record = body_of(damage, "void DeathRecordHit(")
    if "RecordPlace(" not in record or re.search(r"Spot at = Where\(thread, player\)", record):
        problems.append("damage.inc: DeathRecordHit must give the game the hit's own place (RecordPlace), not the body's")
    toolkit = (ROOT / "toolkit.inc").read_text()
    bt = re.search(r"case Burst::BulletTime:(.*?)break;", toolkit, re.S)
    if not bt or re.search(r"target != 0|Against\(member, 0\)", bt.group(1)):
        problems.append("toolkit.inc: Bullet Time is chosen by who the opponent is (it is for the bot's own good)")
    squad = (ROOT / "squad.cpp").read_text()
    wanted = body_of(squad, "const Weapon* WeaponWanted(")
    if "WeaponTakenBy(" not in wanted or "kMetaPicks" not in wanted:
        problems.append("squad.cpp: WeaponWanted no longer spreads the strong bots over the best few weapons")
    if not re.search(r'slot == 0 && HumanOutOfPlay\(\)\) continue;', squad):
        problems.append("squad.cpp: the spectate film's lab player is not left out of the bots' targets")
    for path in all_sources():
        if path.name in ("spectate.inc", "film.cpp") or not re.search(r'L?"MP3Kex\.film"', path.read_text()):
            continue
        problems.append(f"{path.name}: names MP3Kex.film; only the spectate code (lab word spectate) writes it")
    # Blind review 1 (r389c): the giveaways of that footage stay fixed.
    drop = body_of(squad, "void DropLink(")
    if "closed ? kClosedWide" not in drop:
        problems.append("squad.cpp: DropLink no longer leaves out a closed way (bots ran into the same shutter for 75 s)")
    if not re.search(r"const bool walk = member\.careful && now - member\.carefulAt < kCarefulWalkMs;", squad) or "careful = true;" in squad:
        problems.append("squad.cpp: a careful route walks for good again (bots crept 20 s toward unseen opponents)")
    if "odds >= kBackOffOdds - kSoreOdds" not in squad:
        problems.append("squad.cpp: a sore bot never backs off again (it ran at its killer at a third of its health)")
    kill = body_of(toolkit, "void ToolkitKill(")
    if "winner.foesSeen > 1" not in kill:
        problems.append("toolkit.inc: a bot rolls after a kill with nobody else about (every roll of r389c was one)")
    spectate = (ROOT / "spectate.inc").read_text()
    if "Stale(file.ftLastWriteTime)" not in (ROOT / "film.cpp").read_text() or "SpectateLeftover();" not in squad:
        problems.append("film.cpp/squad.cpp: a film request left by a closed lab game is obeyed again (r392c filmed over r391c)")
    if "FiredWithin(member.slot" not in spectate or "# time 0 = clock" not in spectate:
        problems.append("spectate.inc: the match log's firing column or its clock line is gone (the reviewer could not trust them)")
    if "bool Spectating() { return g.humanOut && LabOption(\"spectate\"); }" not in spectate:
        problems.append("spectate.inc: Spectating() must ask for the lab word in a game the lab started (g.humanOut)")
    if not re.search(r'g\.humanOut = LabGame\(\) && \(LabOption\("showcase"\) \|\| LabOption\("spectate"\)\);', squad):
        problems.append("squad.cpp: g.humanOut must be set only in a game the lab started (LabGame)")
    # Blind review 2 (r393c): the giveaways of that footage stay fixed.
    think = body_of(squad, "void Think(")
    for call in ("BackOff(", "GoesToHide(", "BrainFight("):
        if not re.search(r"!(answers|fights) && [^;]*?" + re.escape(call), think):
            problems.append(f"squad.cpp: Think calls {call[:-1]} during the answer (hit by the one it sees, a bot fires back before it hides, backs off or breaks off)")
    if "AnswersFirst(member, target, now)" not in think or "bool AnswersFirst(" not in mind:
        problems.append("squad.cpp/mind.inc: the fire-back-first rule (AnswersFirst) is gone (15 of 22 hits on one bot got no shot back)")
    if "kLootAfterHitMs" not in body_of(squad, "bool Loot("):
        problems.append("squad.cpp: Loot no longer waits until the bot is out of fire (a bot looted a body while being shot)")
    if "now - member.standSince >= PressedMs() && PressedStill(" not in squad or "kPressedOldMs : kPressedMs" not in squad:
        problems.append("squad.cpp: a bot pressed against something on its route waits 8 s again (8 s into a closed gate)")
    melee = re.search(r"const unsigned long kMeleeEveryMs = (\d+)", squad)
    if not melee or int(melee.group(1)) > 2500:
        problems.append("squad.cpp: kMeleeEveryMs over 2.5 s (a bot stood shoulder to shoulder with its opponent after a strike)")
    for name in ("int MagSize(", "unsigned long ShotEveryMs("):
        if "GunClassOf(" not in body_of(mind, name):
            problems.append(f"mind.inc: {name.split('(')[0].split()[-1]} treats sniper rifles as assault rifles again (16 kills from 9 s of M82 fire)")
    if "kSniperMoveSpread" not in body_of(mind, "bool RunBullet("):
        problems.append("mind.inc: a sniper rifle fired on the move is as sure as one fired standing again")
    if "ToolkitSideSwap(thread, member, handle, target, now)" not in think:
        problems.append("squad.cpp: a sniper no longer switches to its sidearm up close")
    if "if (!KeepsLoadout(member)) member.wanted = WeaponWanted(member);" not in squad:
        problems.append("squad.cpp: a bot changes its gun with every life again")
    if "kSpecNewBodyMs" not in spectate:
        problems.append("spectate.inc: a new body's first health read is logged as a hit again")
    # Blind review 3 (r397c): the giveaways of that footage stay fixed.
    if "GunLineClear(member, gunAim, targetHandle, at, now)" not in body_of(mind, "bool RunBullet("):
        problems.append("mind.inc: RunBullet fires without looking at its gun's own line again (a sniper shot into a helicopter for two minutes)")
    if "member.mi.gunBlockedWhom" not in body_of(squad, "uint32_t ChooseTarget("):
        problems.append("squad.cpp: a blocked gun line no longer sends the bot for another line (ChooseTarget)")
    if "kSetPedToAnimated" not in body_of(squad, "void Think("):
        problems.append("squad.cpp: a knocked-over bot lying still is not stood up by the game any more (it lay 10 s)")
    # Blind review 4 (r398c): the giveaways of that footage, and what its log showed, stay fixed.
    brain = (ROOT / "brain.inc").read_text()
    floored = body_of(squad, "bool Floored(")
    if "FloorBelow(at) == 0" not in floored or "WalkMapPointNear(" not in floored:
        problems.append("squad.cpp: a body dropping a storey is moved as if it fell out of the map again, onto a spawn place (7 bodies on a roof pocket)")
    if 'BlindHold(member, here, watch, "the angle it holds")' not in brain or 'BlindHold(member, here, hot, "a strong position")' not in brain:
        problems.append("brain.inc: a bot holds an angle or a strong position with its gun on a wall again (40 s facing a fence)")
    if "kFreePostMs" not in brain:
        problems.append("brain.inc: a holder in a game of every player for themselves holds a place 35 to 45 s again")
    if "!HitLately(member, now)" not in body_of(mind, "void MindStartLeg(") or "!hitStanding && !heldLong" not in mind:
        problems.append("mind.inc: a bot stands firing while it is hit again (3 s, four hits)")
    if "HitSince(member, member.grenadeReleaseAt, now)" not in body_of(squad, "void Think("):
        problems.append("squad.cpp: a bot stays where it threw from while it is hit again (4 s, four hits, dead)")
    if "kBareWithin" not in squad or "leaveAloneUntil[target] = now + kBareLeaveMs" not in squad:
        problems.append("squad.cpp: two bots that cannot hurt each other at arm's length shoot on for minutes again")
    # Blind review 5 (r399c).
    if '"it is under fire"' not in brain or 'HitLately(member, now) && !LabOption("holdunderfire")' not in brain:
        problems.append("brain.inc: a bot under fire walks off to hold an angle again (hit at 19 m, 11 m walk, no shot)")
    if "slot != hitBy || LabOption(\"hitleave\")" not in body_of(squad, "uint32_t ChooseTarget("):
        problems.append("squad.cpp: an opponent left alone hides from the bot it is shooting again (ran on through five hits)")
    if "keepsPost ? b.postBurnt : b.lastPost" not in brain:
        problems.append("brain.inc: a holder in a game of every player for themselves takes the same strong position again (110 s on one spot)")
    # Blind review 7 (r401c): 42 s still while shot, and not a line in the log.
    think = body_of(squad, "void Think(")
    if "member.choseAt = now;" not in think or 'ThinkMark(member, "its fall, lying and getting up")' not in think:
        problems.append("squad.cpp: the thought log no longer says where a bot's thought stops (42 s still, no line)")
    if "SpecThoughtLog(thread, member, body, now)" not in (ROOT / "spectate.inc").read_text():
        problems.append("spectate.inc: the followed bot's stuck thought is not logged again")
    # r403c thought log: 3 minutes turning toward a ledge it never faced, its thought stopped at the climb each time.
    if "ClimbGivenUp(member, here, to, now)" not in body_of(squad, "bool Vault(") or "ClimbGivenUp(member, here, to, now)" not in body_of(squad, "bool NavVault("):
        problems.append("squad.cpp: a bot turns toward a climb it never faces for minutes again (no stuck check, no shot)")
    # Blind review 8 (r404c): a sniper followed one opponent behind a fence for 2 minutes without a shot.
    if "member.leaveAloneUntil[member.target] = now + kGunBlocksLeaveMs" not in body_of(mind, "bool GunLineClear("):
        problems.append("mind.inc: a bot keeps after an opponent its gun's line never reaches again (2 minutes, 0 shots)")
    # Review 8 (r404c): three bots in turn stood under one route start behind a shutter, every new route began there.
    if "BadStart(member, member.routeAt[0], now)" not in body_of(squad, "int PlanRoute(") or "member.badStart[slot] = first" not in body_of(squad, "void DropLink("):
        problems.append("squad.cpp: every new route starts again at a point the bot could not walk to (pressed against a shutter)")
    # Review 9 (r406c): three bots froze face to face 1.5 s after a strike and were shot.
    if "struck < kMeleeTakesMs && swinging" not in body_of(squad, "void Think("):
        problems.append("squad.cpp: a bot stands still 1.5 s after every strike again (face to face, shot)")
    # Plan P1 (combat first): an opponent in sight within reach is fought before hiding, cover or holding an angle.
    if "const bool fights = answers || Engages(member, target, firesWithin, now);" not in think or "!fights && BrainFight(" not in think or "!fights && GoesToHide(" not in think:
        problems.append("squad.cpp: a bot hides, takes cover or holds an angle again with an opponent in sight it could shoot (gun quiet, 'not fighting')")
    if "const bool found = (settled && member.lastClear) || open;" not in body_of(squad, "bool Hides("):
        problems.append("squad.cpp: a bot 'hides' in the open again with an opponent in sight it could shoot (10 s, healing, gun quiet)")
    if "member.lastDistance <= answersWithin" not in think:
        problems.append("squad.cpp: a bot hit from past its gun's reach does not fire back again (hits at 25 to 38 m unanswered)")
    if "CarriesShotgun(member)" not in body_of(brain, "void ToolkitSideSwap("):
        problems.append("brain.inc: a bot keeps a shotgun in fights at 25 to 38 m again (6 shots in 576 samples)")
    if "kPressedMs = 900" not in squad:
        problems.append("squad.cpp: a bot pushes into a wall or closed door 2.5 s and more again before it takes another way")
    if "if (Trapped(member, here, now)) {" not in think:
        problems.append("squad.cpp: a bot stopped again and again in one small place handles each stop alone again (25 s in a dead end)")
    if "WalkMapShutNear(ahead, kTrapAheadShut, kTrapShutMs)" not in think or "here.x - dx * kTrapBack" not in think:
        problems.append("squad.cpp: a dead end shuts only the links round the bot again, and the walk map sends it back into the same wall (r425c, 16 of 30)")
    if "(!HumanOutOfPlay() || LabOption(\"humanway\"))" not in think:
        problems.append("squad.cpp: the lab's out-of-play player under the camera is taken for a body in the filmed bot's way again (67 s stuck)")
    if '!LabOption("slowturn")) TurnStep(' not in (ROOT / "mind.inc").read_text():
        problems.append("mind.inc: a bot hit from behind turns at the game's slow pace again (body 80-140 degrees off 600 ms later)")
    if "kCloudMs = 9000" not in (ROOT / "toolkit.inc").read_text():
        problems.append("toolkit.inc: a bot's smoke hides an opponent long after the game's smoke has gone again (12 s aiming at a visible foe, no shot)")
    if "g_looker = new std::thread(" not in (ROOT / "uitick.cpp").read_text() or "g_looker->join()" not in (ROOT / "uitick.cpp").read_text():
        problems.append("uitick.cpp: keepfocus waits for the first script work again, so a lab game that comes to the front in the menus never reaches a match")
    if "!ClimbAhead(thread, handle, here)" not in body_of(squad, "bool Unstick("):
        problems.append("squad.cpp: a bot stopped by a wall tries a blind climb first again (over half do nothing: 1.2 s more face to the wall)")
    if "straightRun ? member.goal" not in body_of(squad, "bool Pressing("):
        problems.append("squad.cpp: a bot that runs straight into a wall while exploring stands 3 s face to it again before anything frees it")
    if "member.lastDistance > firesWithin && member.lastDistance >= kCoverFightFrom" not in think:
        problems.append("squad.cpp: a bot seen from beyond its gun's reach runs at its opponent across open ground again (review 15: 0 and 9)")
    if "FiredWithin(slot, kSneakyShotShowsMs, now)" not in body_of((ROOT / "toolkit.inc").read_text(), "bool ToolkitSneakedPast("):
        problems.append("toolkit.inc: a bot on Sneaky that fires the plugin's bullets is never noticed again (6 hits taken, no turn)")
    if 'b.holdEnds && now >= b.holdEnds && b.peekPhase == 0 && !member.lastClear' not in (ROOT / "brain.inc").read_text():
        problems.append("brain.inc: a bot holds an angle crouched 9 to 12 s with nobody in sight again (the longest filmed stops, r540c-r543c)")
    if "now >= b.postEnds && !(holder && TeamGame(team)) && member.foesSeen == 0 && !targetInSight" not in (ROOT / "brain.inc").read_text():
        problems.append("brain.inc: a bot stands 12 to 18 s at a strong position with nobody in sight again (r559c Rook 15.9 s, read as frozen)")
    if "member.holdUntil == member.throwStayUntil && now >= member.grenadeReleaseAt && member.target != kSlots" not in squad or \
            "now < member.throwStayUntil" in (ROOT / "mind.inc").read_text():
        problems.append("squad.cpp: a bot stands with its gun quiet after a throw at a player in plain sight again (r564c Rook 4.8 s at 23 m), or only on standing legs (died 14% more, r577c-r579c)")
    if "if (Frozen(thread, member, handle, here, now)) return;" not in squad or "kGiveWeaponToPedHand, handle, member.weapon->hash" not in body_of(squad, "bool Frozen("):
        problems.append("squad.cpp: a fighting body that takes no orders (arms spread, no gun) stands frozen under fire again (r571c Rook 21.8 s)")
    if "member.airTries >= kHangTriesMost && EndStuckBody(" not in body_of(squad, "bool Hangs(") or "member.frozenTries >= kFrozenTriesMost && EndStuckBody(" not in body_of(squad, "bool Frozen("):
        problems.append("squad.cpp: a body no try frees cycles its tries forever again, a statue under fire (r576c Marlowe hang tries 17 to 28)")
    if "ThrowShift(thread, member, handle, now);" not in squad or "toward + turn" not in body_of(squad, "bool ThrowShift("):
        problems.append("squad.cpp: a bot stands about 4 s on the spot it threw from with nobody in view again (review 26: Rook, Quinn)")
    if "!keepsPost && Between(here, g.br.strong[index].at) < kPostTooNear" not in (ROOT / "brain.inc").read_text():
        problems.append("brain.inc: a bot takes a strong position where it already stands and stands 4-6 s in the open after a kill (review 26 Dutch)")
    if "if (again) return EndStuckBody(" not in body_of(squad, "bool Floored(") or "avoid, avoidCount, kFallAway)" not in body_of(squad, "bool Floored("):
        problems.append("squad.cpp: a body that falls through the floor again is set back by the hole and hangs 25-30 s out of play (r581c Ossian/Rook, r583c Sable/Vega)")
    if "WalkMapShutNear(edge, kHoleShut, kHoleShutMs)" not in body_of(squad, "bool Floored(") or "hole ? kFallAway : 0.0f" not in body_of(squad, "bool Floored("):
        problems.append("squad.cpp: a body that fell through a hole is set back at its edge and routed over it again (r578c Rook 4 falls in 15 s)")
    if "|| hopFailed) && !EverybodyHeld(now)" not in body_of(squad, "bool Unstick("):
        problems.append("squad.cpp: a bot set on a walk map point that stops again at once runs the whole climb and step-aside ladder again (14 s, review 23)")
    if "now - member.stillSince >= PressedMs()" not in body_of(squad, "bool PressedStill("):
        problems.append("squad.cpp: pressing against a wall is judged by the body's speed again (a body running on the spot says 5 m/s: 8 s at a crate)")
    if "if (FoeBehindWall(member))" not in body_of(squad, "bool Trapped("):
        problems.append("squad.cpp: a bot presses into the wall between it and a near opponent out of sight again (5 to 9 s, read as a wallhack)")
    if ": kCoverFightMs[skillStep];" not in body_of(squad, "bool GoesToHide("):
        problems.append("squad.cpp: a healthy bot waits up to 11 s still in cover in a fight again (the hurt bot's wait)")
    if "if (fightCover && hidden <= 0.0f && !LabOption(\"opencover\"))" not in body_of(squad, "bool GoesToHide("):
        problems.append("squad.cpp: a healthy bot takes 'cover' in a fight on open ground with no wall again (3-6 s still on grass)")
    if "LookSample(thread, member, body);" not in body_of((ROOT / "mind.inc").read_text(), "void MindFrame("):
        problems.append("mind.inc: the lab no longer measures how long still bots face a wall (the 'squad: look:' line)")
    if "LookPoint(HeadingTo(here, to), here.x, here.y, &toward.x, &toward.y, kClimbTurnFar);" not in body_of(squad, "bool TurnsToClimb("):
        problems.append("squad.cpp: the turn toward a climb walks to the ledge point itself again (reached at once, the body never turns)")
    if "std::thread g_looker" in (ROOT / "uitick.cpp").read_text():
        problems.append("uitick.cpp: a global std::thread again: a game that quits by itself aborts in its destructor (r493c-r495c)")
    if '|| !LabOption("nearfire") ? firesWithin * kAnswerReachTimes' not in squad:
        problems.append("squad.cpp: a bot walks on with an opponent in plain sight just past its gun's range again, gun quiet")
    if "char text[1024]" not in (ROOT / "lab.cpp").read_text():
        problems.append("lab.cpp: lab words past 199 characters of MP3Kex.quiet are cut off again without a word (r430c fastturn, r440c nofront)")
    dive = (ROOT / "dive.inc").read_text()
    if "kIsPedPlayingAnim, handle, dictText, clipText" not in body_of(dive, "bool DiveClipDone("):
        problems.append("dive.inc: a shootdodge's steps run to their longest times again (4 s a dodge, 2 to 3 s lying with the gun quiet)")
    if "MindTurnStart(thread, member, handle, who, now);" not in body_of((ROOT / "mind.inc").read_text(), "void MindHit("):
        problems.append("mind.inc: hits from behind are no longer measured (how far round the bot turned 600 ms later)")
    if "? kGetupMostMs : kGetupQuickMs" not in dive:
        problems.append("dive.inc: a bot takes 1.3 to 1.6 s to get up from a shootdodge again")
    if 'snprintf(word, sizeof word, "map%d", i);' not in (ROOT / "tour.cpp").read_text():
        problems.append("tour.cpp: a lab run can no longer pin its map (lab word mapN); each run's first map is random again")
    if "kSetPedToRagdoll, handle, kFrozenFallMs" not in squad or "member.putSpot = *to, member.putAt = now" not in squad:
        problems.append("squad.cpp: a frozen body (arms spread, no gun) is put back where it appeared again and again for minutes (r504c, r507c)")
    if "member.mi.leg != kLegNone && member.lastDistance <= member.weapon->range" not in (ROOT / "toolkit.inc").read_text():
        problems.append("toolkit.inc: Trigger Happy and other shooting Bursts start with nobody to shoot again (review 21)")
    if "(outgunned ? kOutgunnedGapMs : kOpenRunGapMs)" not in squad:
        problems.append("squad.cpp: a bot hit from beyond its gun's reach walks on into the fire for up to 15 s again (review 21, Vega nine hits)")
    if "if (Hangs(thread, member, handle, now)) return;" not in squad:
        problems.append("squad.cpp: a body held 'in the air' after a fall stands frozen, arms spread, until it dies again (r504c, r507c, r512c)")
    if "member.lastDistance + kHideClosed <= member.hideTargetAt" not in squad:
        problems.append("squad.cpp: a hiding bot waits crouched while its opponent walks right up to it again (review 21, Calla)")
    if "if (!knows && !oldWay)" not in (ROOT / "cover.inc").read_text():
        problems.append("cover.inc: bots fire blind at players they have not seen, 30 m off, again (review 21)")
    if "shotgunFar && kit.sideSince && now - kit.sideSince < kSwapRestMs" not in (ROOT / "brain.inc").read_text():
        problems.append("brain.inc: a bot flips shotgun and sidearm every second or two under fire again (review 21, Rook)")
    if "now - member.hangAt >= kHangForgetMs" not in squad:
        problems.append("squad.cpp: a body that hangs at one place again and again gets only the first kind of try each time (r519c, Marlowe)")
    if "now - member.hideWayAt >= kHideWayStallMs" not in squad:
        problems.append("squad.cpp: a bot on its way out of sight presses into a fence for seconds again (review 22, Rook)")
    if "health >= kFullHealth || Gone(health)" not in squad or "Gone(member.health) || member.health >= kPillBelow" not in squad:
        problems.append("squad.cpp: a body held at 100 health never heals or takes its painkiller again (review 22, Quinn 30 s)")
    if "const bool clear = blastFrom > kThrowBlastClear" not in squad:
        problems.append("squad.cpp: a bot stands 4-5 s after every grenade throw again, however far the grenade went (review 22, r527c Rook)")
    if "FacingOff(thread, handle, here, Where(thread, targetHandle)) > kStrikeFaces" not in squad:
        problems.append("squad.cpp: a bot swings at a player standing behind it again instead of turning and shooting (review 22, Rook)")
    if "const bool open = (!g.specialsSeen && specials < places) || stalled;" not in squad:
        problems.append("squad.cpp: in Payne Killer the bots stand together for minutes with nobody to fight once Max and Passos are gone (r531c)")
    if "its thought stops after %s" not in (ROOT / "spectate.inc").read_text():
        problems.append("spectate.inc: the fire log no longer says where the quiet bot's thought stopped")
    if "LabFirstSplitArm(g.members[i].slot) != armNow" not in body_of(spectate, "bool SpecPickNext("):
        problems.append("spectate.inc: the camera of a split match follows one arm three turns of four again (r574c order)")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print(problem)
    print(f"play_rules_test: {'ok' if not problems else 'FAILED'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
