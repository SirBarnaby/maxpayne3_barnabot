#!/usr/bin/env python3
"""Max Payne 3 KEX: the four bot logics of style.inc keep to their rules (a check of the logic library's code).

The owner asked on 2026-12-16 for four different bot logics side by side (lab words style1..style4, stylemix). They
drive one shared pad from the frame hook. This reads the code and fails when:

  - a style can act outside a lab game or outside Deathmatch (StyleOf must ask the lab words and g.deathmatch, and
    every word must be a lab word: LabOption);
  - a style gives the game an order of its own outside the pad and its buttons (task natives only in the Pad* functions,
    StyleStrike and StyleReload; a turn only through TurnStep; bullets only through MindRunFire);
  - the pad loses a house rule: H2 (a body still in a fight is moved: kPadStillMostMs), the stand's cap
    (kPadStandMostMs at most 3 s), the reaction before the first shot (fireFrom from ToolkitReactMs), or the reload
    once the fight is over (StyleReload);
  - Think hands a styled bot's fight to its old holds (BackOff, BrainFight, GoesToHide, TakeCover must be passed over for
    styled bots) or the hook moves before the senses;
  - mind.inc's frame counts a styled bot's fight as its own (MindFrame must skip st.fight);
  - the style film asks the loader for pictures more often than film.cpp takes (100 ms).

Usage:  style_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import ROOT, body_of, functions, number

PAD_ORDERERS = {"PadOrderMove", "PadOrderStand", "PadLegs", "StyleStrike", "StyleReloadNow"}
# (Headings and bullets anywhere are gun_rules_test's.)
ORDER_NATIVES = ["kTaskGoToCoordWhileAimingAtPed", "kTaskGoStraightToCoord", "kTaskAimGunAtPed", "kTaskAimGunAtCoord", "kTaskMeleeLite",
                 "kReloadPedWeapons", "kTaskShootAtPed", "kSetPedDucking", "kClearPedTasksImmediately"]


def check() -> list[str]:
    problems: list[str] = []
    style = (ROOT / "style.inc").read_text()
    squad = (ROOT / "squad.cpp").read_text()
    mind = (ROOT / "mind.inc").read_text()
    of = body_of(style, "int StyleOf(")
    if "g.deathmatch" not in of or "StyleWord()" not in of or "return kStyleNone;" not in of or "LabOption(" not in body_of(style, "int StyleWord("):
        problems.append("style.inc: StyleOf no longer keeps the styles to lab words and Deathmatch")
    for _, _, name, body in functions(style):
        for native in ORDER_NATIVES:
            if re.search(r"\b" + native + r"\b", body) and name not in PAD_ORDERERS:
                problems.append(f"style.inc: {name} gives the game {native} itself (only the pad and its buttons: {', '.join(sorted(PAD_ORDERERS))})")
        if "GunShot(" in body or "RunBullet(" in body:
            problems.append(f"style.inc: {name} fires a bullet past MindRunFire (the gun's rate, magazine, aim and line)")
    if "MindRunFire(" not in body_of(style, "void PadGun(") or "now < st.fireFrom" not in body_of(style, "void PadGun("):
        problems.append("style.inc: PadGun no longer fires through MindRunFire after the reaction (fireFrom)")
    if "TurnStep(" not in body_of(style, "void PadGun("):
        problems.append("style.inc: PadGun no longer turns the body onto its aim with the fast turn (TurnStep)")
    if "ToolkitReactMs(" not in body_of(style, "Spot StyleEngage(") or "StyleEngage(" not in body_of(style, "bool StyleThink("):
        problems.append("style.inc: StyleThink no longer gives a bot its reaction time before the first shot (StyleEngage, ToolkitReactMs)")
    legs = body_of(style, "void PadLegs(")
    if "kPadStillMostMs" not in legs or "the pad moves it" not in legs:
        problems.append("style.inc: the pad no longer moves a body left still in a fight (H2, kPadStillMostMs)")
    stand_most = number(style, "kPadStandMostMs")
    if stand_most is None or stand_most > 3000:
        problems.append(f"style.inc: kPadStandMostMs is {stand_most} (a stand of at most 3 s)")
    if "StyleExplore(" not in body_of(style, "bool StyleThink(") or "StyleReload(" not in body_of(style, "void StyleExplore("):
        problems.append("style.inc: a styled bot no longer reloads once its fight is over (H5)")
    if "Explore(" not in body_of(style, "bool StyleThink("):
        problems.append("style.inc: a styled bot with nobody about no longer explores (H4: never parks)")
    think = body_of(squad, "void Think(")
    senses = think.find('ThinkMark(member, "the senses");')
    hook = think.find("if (StyleThink(thread, member, handle, here, target, now)) return;")
    if senses < 0 or hook < 0 or hook < senses:
        problems.append("squad.cpp: Think's style hook is gone or comes before the senses")
    for guarded in ["!styled && BackOff(", "!styled && !fights && BrainFight(", "!styled && (Hides(", "!styled && !nativeFirst && !fights && TakeCover(", "!styled && nativeFirst && !fights && TakeCover(",
                    "if (styled) shoot = false;"]:
        if guarded not in think:
            problems.append(f"squad.cpp: Think gives a styled bot's fight to its old way again (missing: {guarded})")
    if "if (member.st.fight) continue;" not in body_of(mind, "void MindFrame("):
        problems.append("mind.inc: MindFrame counts a styled bot's fight as its own (st.fight)")
    if "StyleFrame(thread, now);" not in body_of(squad, "void SquadFrame("):
        problems.append("squad.cpp: SquadFrame no longer runs the pad (StyleFrame)")
    frame = number(style, "kSpecStyleFrameMs")
    if frame is None or frame < 100:
        problems.append(f"style.inc: kSpecStyleFrameMs is {frame} (film.cpp takes a picture every 100 ms at most)")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print(problem)
    print(f"style_rules_test: {'ok' if not problems else 'FAILED'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
