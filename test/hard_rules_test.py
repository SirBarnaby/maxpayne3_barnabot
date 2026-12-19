#!/usr/bin/env python3
"""Max Payne 3 KEX: hard cover, vaults on the pad's ways, shootdodge v2 and Bullet Time on film keep to their rules.

The owner asked on 2026-12-18 for bots that take hard cover the way a player does with Q (snap to the wall, blindfire,
peek, vault over it, with the players' own animations), shootdodges that fly, Bullet Time that slows on film and ways
that vault. This reads the code and fails when:

  - hardcover.inc plays its pose or fire any other way than cover.inc's (CoverHold for the pose and blindfire,
    CoverLeave out of it, VaultCarry over the wall): no clips, bullets, headings or teleports of its own;
  - the pad's gun fires while the body is in a cover pose (PadGun returns while member.tk.coverPose is set: a hide clip
    never shoots, only CoverHold's blindfire does);
  - a skill cut short leaves the body in its pose (ArchDo ends hard cover, HardEnd, when the skill changes), or a
    mind's change of heart pulls it out halfway (only a grenade or a strike may), or places are chosen with no wall;
  - the planner's "fight from cover" step can be chosen without the lab word hard (PlanStep.hard, barred in PlanMake);
  - the pad's way runs past a vault link without vaulting (PadLegs: PadVault before the next point is passed, the
    while loop stops at a vault link);
  - BulletTimeOnFilm acts without its lab word, or slow motion on film is not ended with the Burst;
  - dive2's flight is pushed by velocity (the game's run takes the body over: h005) instead of carried (CarryFrame), or
    the crash clip does not wait for the flight (kDive2AirMs between 500 and 1000 ms).

Usage:  hard_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import sys

from code_reading import ROOT, body_of, calls, functions, number

# The game calls hard cover may make itself: ducking, the aim task and a look whether the opponent reloads.
HARD_CALLS = {"kSetPedDucking", "kTaskAimGunAtPed", "kHcIsPedReloading"}


def func(text: str, name: str) -> str:
    """The body of the function `name` (its head may span lines)."""
    return next((body for _, _, found, body in functions(text) if found == name), "")


def check() -> list[str]:
    problems: list[str] = []
    hard = (ROOT / "hardcover.inc").read_text()
    arch = (ROOT / "arch.inc").read_text()
    style = (ROOT / "style.inc").read_text()
    toolkit = (ROOT / "toolkit.inc").read_text()
    dive = (ROOT / "dive.inc").read_text()
    squad = (ROOT / "squad.cpp").read_text()
    for line, args in calls(hard):
        if len(args) < 2 or args[1] not in HARD_CALLS:
            problems.append(f"hardcover.inc:{line + 1}: gives the game {args[1] if len(args) > 1 else '?'} itself (cover.inc's helpers do)")
    for word in ["PlayAnim(", "CoverClip(", "RunBullet(", "kSetPedHeading", "kSetPedCoords"]:
        if word in hard:
            problems.append(f"hardcover.inc: uses {word.rstrip('(')} (the pose, blindfire and carry are cover.inc's and squad.cpp's)")
    tick = func(hard, "HardTick")
    for needed in ["CoverHold(", "HardSnap(", "HardPeek(", "HardPose(", "HardVault(", "HardEnd("]:
        if needed not in tick:
            problems.append(f"hardcover.inc: HardTick lost {needed.rstrip('(')}")
    if "VaultCarry(" not in body_of(hard, "bool HardVault("):
        problems.append("hardcover.inc: HardVault no longer goes over with VaultCarry")
    if "CoverLeave(" not in body_of(hard, "void HardEnd("):
        problems.append("hardcover.inc: HardEnd no longer lets the pose go (CoverLeave)")
    if '#include "hardcover.inc"\n#include "arch.inc"' not in squad:
        problems.append("squad.cpp: hardcover.inc is not included just before arch.inc")
    gun = body_of(style, "void PadGun(")
    lines = gun.split("\n")
    if len(lines) < 3 or "member.tk.coverPose" not in lines[2] or "return;" not in lines[2]:
        problems.append("style.inc: PadGun fires while the body is in a cover pose (its first check must return on member.tk.coverPose)")
    do = body_of(arch, "ArchRun ArchDo(")
    if "ar.hcStage != kHcNone && skill != kSkGrenade" not in do or "skill = ar.skill;" not in do:
        problems.append("arch.inc: ArchDo lets a mind pull the body out of hard cover halfway (h001: 33 of 128 cut short)")
    if "WallAhead(" not in body_of(hard, "int HardPlace(") or "CoverProbe(" not in body_of(hard, "int HardPlace("):
        problems.append("hardcover.inc: HardPlace chooses places without looking for the wall (h001: 45 of 128 gave up at arrival)")
    if "if (ar.hcStage != kHcNone) HardEnd(" not in do:
        problems.append("arch.inc: ArchDo no longer ends hard cover when the skill changes")
    if "return HardTick(" not in body_of(arch, "ArchRun ArchTick(") or "HardStart(" not in body_of(arch, "bool ArchStart("):
        problems.append("arch.inc: the cover skill no longer runs hard cover under the lab word hard")
    if "(kPlanSteps[a].hard && !hard)" not in body_of(arch, "void PlanMake(") or "const bool hard = HardOn();" not in body_of(arch, "void PlanMake("):
        problems.append("arch.inc: the planner's fight from cover can be chosen without the lab word hard")
    legs = body_of(style, "void PadLegs(")
    vault, loop = legs.find("if (PadVault(thread, member, handle, here, now)) return;"), legs.find("while (st.pathNext < st.pathCount")
    if vault < 0 or loop < 0 or vault > loop or "!(vaults && PadVaultNext(st, &via))" not in legs[loop: loop + 200]:
        problems.append("style.inc: PadLegs can pass a vault link on the pad's way without vaulting")
    film = body_of(toolkit, "void BulletTimeOnFilm(")
    if '!LabOption("btfilm")) return;' not in film:
        problems.append("toolkit.inc: BulletTimeOnFilm acts without its lab word btfilm")
    if "g.tk.nativeSlow = g.tk.filmSlow = false;" not in body_of(toolkit, "void ToolkitSlowMotionOff("):
        problems.append("toolkit.inc: the film's slow motion is not ended with the Bullet Time")
    air = number(dive, "kDive2AirMs")
    if air is None or not 500 <= air <= 1000:
        problems.append(f"dive.inc: kDive2AirMs is {air} (500 to 1000 ms: a player's shootdodge flight)")
    tool = body_of(dive, "bool ToolkitDive(")
    if "kit.divePushed = !v2 &&" not in tool or "member.carryUntil = now + kDive2AirMs" not in tool:
        problems.append("dive.inc: dive2 pushes the body by velocity instead of carrying it (CarryFrame)")
    if "if (in < air ||" not in body_of(dive, "void ToolkitDiveTick("):
        problems.append("dive.inc: the crash clip no longer waits for the flight (in < air)")
    calm = body_of(style, "void StickSteer(")
    if "const bool calm = CalmOn();" not in calm or "PadStand(st, st.plantLow" not in calm or "calm ? 1400 : 450" not in calm:
        problems.append("style.inc: StickSteer lost the calm variant (long legs, stops to aim) or acts without its word")
    if "StickHit(st, now)" not in body_of(arch, "ArchRun ArchTick(") or "st.planted = false;" not in body_of(style, "void StickHit("):
        problems.append("arch.inc/style.inc: a hit no longer ends a calm stop to aim at once (StickHit)")
    tick = body_of(dive, "void ToolkitDiveTick(")
    if 'LabOption("divephase")' not in tick or "in < air && LabOption" not in tick:
        problems.append("dive.inc: the launch clip's phase is set without its word divephase or after the flight")
    keep = body_of(arch, "uint32_t ArchKeepTarget(")
    if 'LabOption("steady")' not in keep or "kSteadyKeepMs" not in keep or "Living(thread, BridgeSlotHandle(ar.keptTarget))" not in keep:
        problems.append("arch.inc: ArchKeepTarget keeps a lost opponent without its word, without a time limit or after they died")
    if "ArchKeepTarget(thread, member, ChooseTarget(" not in squad:
        problems.append("squad.cpp: Think no longer passes its target choice through ArchKeepTarget (lab word steady)")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print(problem)
    print(f"hard_rules_test: {'ok' if not problems else 'FAILED'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
