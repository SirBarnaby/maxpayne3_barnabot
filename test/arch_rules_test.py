#!/usr/bin/env python3
"""Max Payne 3 KEX: the four bot architectures of arch.inc keep to their rules (a check of the logic library's code).

The owner asked on 2026-12-17 for four different bot architectures side by side (lab words arch1..arch4, archmix):
a behaviour tree, a utility scorer, a goal planner and a virtual player, each owning the whole bot after its senses,
all on one body (style.inc's pad with Stick's steering and Moves' playbook). This reads the code and fails when:

  - arch.inc gives the game anything but a look at a heading (every order goes through the pad and the shared
    helpers: no tasks, turns, bullets or headings of its own);
  - ArchThink loses one of the four minds, its self test, the roam (Explore) or Think's way to an opponent (false);
  - a mind can end a thought without asking for a skill (each calls ArchDo);
  - the tree's last branch is not the roam (a bot with nobody about must never park);
  - the planner's search grows past its bounds (kPlanDeep at most 4 steps, kPlanNodesMost at most 128 states);
  - the virtual player's mind stops acting on late senses (its lag from ToolkitReactMs) or its trigger stops gating the
    pad's gun (PadGun's holdFire, after the turn so the body still turns), or its keys reach the pad's routes;
  - Think throws its own grenades for an architecture's bot (the mind does: !arched);
  - the camera under arch words moves on before a clip of a minute and a half can be cut (at least 120 s);
  - a new body keeps its last life's mind (NewBody resets member.ar).

Usage:  arch_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import ROOT, body_of, call_args, number

ALLOWED_CALLS = {"kGetPedHeading"}


def check() -> list[str]:
    problems: list[str] = []
    arch = (ROOT / "arch.inc").read_text()
    style = (ROOT / "style.inc").read_text()
    squad = (ROOT / "squad.cpp").read_text()
    spectate = (ROOT / "spectate.inc").read_text()
    for m in re.finditer(r"\bCall\(", arch):
        args = call_args(arch, m.end() - 1)
        if len(args) < 2 or args[1] not in ALLOWED_CALLS:
            line = arch.count("\n", 0, m.start()) + 1
            problems.append(f"arch.inc:{line}: gives the game {args[1] if len(args) > 1 else '?'} itself (only the pad and the shared skills may)")
    for word in ["GunShot(", "RunBullet(", "MindRunFire(", "kSetPedHeading", "TurnStep("]:
        if word in arch:
            problems.append(f"arch.inc: uses {word.rstrip('(')} (the pad turns the body and fires the gun)")
    think = body_of(arch, "bool ArchThink(")
    for needed in ["TreeThink(c)", "ScoresThink(c)", "PlannerThink(c)", "PlayerThink(c)", "ArchSelfTest()", "Explore(", "return false;", "StyleEngage("]:
        if needed not in think:
            problems.append(f"arch.inc: ArchThink lost {needed}")
    for mind in ["void TreeTick(", "void ScoresThink(", "void PlannerThink(", "void PlayerThink("]:
        head = mind.replace("void TreeTick(", "ArchRun TreeTick(")
        if "ArchDo(" not in body_of(arch, head):
            problems.append(f"arch.inc: {mind.split()[1].rstrip('(')} no longer asks for a skill (ArchDo)")
    build = body_of(arch, "void TreeBuild(")
    root = re.search(r"g_tree\.root = TreeOf\(kTnSelector, \"\", \{(.*)\}\);", build, re.S)
    if not root or not root.group(1).strip().endswith("TreeDo(kSkRoam)"):
        problems.append("arch.inc: the tree's last branch is not the roam (TreeDo(kSkRoam))")
    deep, most = number(arch, "kPlanDeep"), number(arch, "kPlanNodesMost")
    if deep is None or deep > 4 or most is None or most > 128:
        problems.append(f"arch.inc: the planner's bounds are {deep} steps and {most} states (at most 4 and 128)")
    if "ToolkitReactMs(" not in body_of(arch, "void PlayerThink(") or "PlayerLate(" not in body_of(arch, "void PlayerThink("):
        problems.append("arch.inc: the virtual player's mind no longer acts on what it saw a reaction ago (PlayerLate, ToolkitReactMs)")
    gun = body_of(style, "void PadGun(")
    if "if (st.holdFire) return;" not in gun or gun.find("TurnStep(") > gun.find("if (st.holdFire) return;"):
        problems.append("style.inc: PadGun no longer holds the gun while the virtual player's trigger is up (after the turn)")
    legs = body_of(style, "void PadLegs(")
    keys = legs.find("if (st.keys) PadKeys(")
    if keys < 0 or keys < legs.find("x = st.wantX, y = st.wantY;"):
        problems.append("style.inc: PadLegs no longer snaps only a way-move to the virtual player's keys")
    if "if (IsArch(s)) return ArchThink(" not in body_of(style, "bool StyleThink("):
        problems.append("style.inc: StyleThink no longer hands an architecture's bot to ArchThink")
    if "!arched && ThrowGrenade(" not in body_of(squad, "void Think("):
        problems.append("squad.cpp: Think throws its own grenades for an architecture's bot (missing: !arched && ThrowGrenade()")
    if "member.ar = ArchState{};" not in squad:
        problems.append("squad.cpp: a new body keeps its last life's mind (member.ar = ArchState{})")
    for name in ["kSpecArchSwitchMs", "kSpecArchMixSwitchMs"]:
        value = number(style, name)
        if value is None or value < 120000:
            problems.append(f"style.inc: {name} is {value} (the camera must stay 120 s on a bot for a 90 s clip)")
    if "kSpecArchSwitchMs" not in body_of(spectate, "unsigned long SpecSwitchMs("):
        problems.append("spectate.inc: SpecSwitchMs no longer keeps the camera longer under arch words")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print(problem)
    print(f"arch_rules_test: {'ok' if not problems else 'FAILED'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
