#!/usr/bin/env python3
"""Max Payne 3 KEX: a bot fights the way a player's body can (a check of the logic library's code).

On 2026-12-04 the owner saw bots "firing with their backs, instantly flicking" and rolling "a bit too often". The causes:
the plugin's bullets left from a point on the line to the opponent whatever way the body faced; run and gun had learned
to sprint (a sprinting body faces the way it runs); five fight moves set the body's heading outright, a turn in no time;
and bots rolled on a dice as well as when hit. Since then (gun.inc):

  - every bullet of the plugin's own leaves through GunShot, which fires only while the body faces the place within
    kGunCone, from a muzzle in front of the body;
  - nothing sets a body's heading outright except where a body is placed (made, put back at its spawn point) or the
    lab's watch moves the human's own fighter: a fight turns a body with the game's own tasks;
  - no fight leg is given the sprint (the aiming and moving tasks' pace 4);
  - a roll, a dive and a throw go only from a body that faces the right way already (FacingOff, kFaceCone), and rolls
    come only after a hit, at most kRollMost in a hundred and kRollEveryLeastMs apart.

This reads the code and fails when any of that is broken.

Usage:  gun_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

SET_HEADING = 0xE9288F19     # SET_PED_HEADING
SHOOT_BULLET = 0xCB7415AC    # SHOOT_SINGLE_BULLET_BETWEEN_COORDS
# Where a heading may be set outright: (file, function) and why.
HEADING_ALLOWED = {
    ("body.cpp", "Create"): "the human's own fighter as it is made",
    ("bridge.cpp", "ResurrectHandler"): "a living bot's body put at the spawn point the mode script chose",
    ("squad.cpp", "Watch"): "the lab's watch, which moves the human's fighter (lab games only)",
}
GUN_CONE_MOST = 45.0         # degrees: the gun rule may not be loosened beyond this
FACE_CONE_MOST = 45.0
ROLL_MOST = 25               # in a hundred, for the strongest bot
ROLL_EVERY_LEAST_MS = 8000
FACING_MOVES = {"toolkit.inc": ["ToolkitRoll"], "dive.inc": ["ToolkitDive"], "squad.cpp": ["ThrowGrenade", "TurnsToClimb"]}


def sources() -> list[pathlib.Path]:
    """Every C++ file of the plugin and its logic library, and every .inc (squad.cpp takes them in)."""
    return sorted(ROOT.glob("*.cpp")) + sorted(ROOT.glob("*.inc"))


def functions(text: str) -> list[tuple[int, int, str, str]]:
    """(first line, last line, name, body) of every function that starts at the left edge and ends with a '}' there."""
    lines = text.splitlines()
    found, start, name = [], None, ""
    for i, line in enumerate(lines):
        head = re.match(r"^[A-Za-z_][\w:<>,*& ]*?\b([\w:~]+)\([^;]*$", line)
        if start is None and head and not line.startswith(("namespace", "struct", "class", "enum", "static_assert")):
            start, name = i, head.group(1)
        elif start is not None and line.startswith("}"):
            found.append((start, i, name, "\n".join(lines[start : i + 1])))
            start = None
    return found


def function_at(funcs: list[tuple[int, int, str, str]], line: int) -> str:
    return next((name for first, last, name, _ in funcs if first <= line <= last), "")


def constants(text: str, value: int) -> set[str]:
    """Names given this command hash in the text ("kName = 0x...")."""
    return {m.group(1) for m in re.finditer(r"\b(k\w+)\s*=\s*(0x[0-9A-Fa-f]+)\b", text) if int(m.group(2), 16) == value}


def call_args(text: str, start: int) -> list[str]:
    """The arguments of the Call( that opens at `start`, split at its own commas."""
    depth, arg, args = 0, "", []
    for ch in text[start:]:
        if ch == "(":
            depth += 1
            if depth == 1:
                continue
        elif ch == ")":
            depth -= 1
            if depth == 0:
                args.append(arg.strip())
                return args
        if ch == "," and depth == 1:
            args.append(arg.strip())
            arg = ""
        elif depth >= 1:
            arg += ch
    return args


def number(text: str, name: str) -> float | None:
    m = re.search(r"\b" + re.escape(name) + r"\s*=\s*(-?[\d.]+)f?\b", text)
    return float(m.group(1)) if m else None


def check() -> list[str]:
    problems: list[str] = []
    texts = {path.name: path.read_text() for path in sources()}
    shoot_names = set().union(*(constants(t, SHOOT_BULLET) for t in texts.values()))
    heading_names = set().union(*(constants(t, SET_HEADING) for t in texts.values()))
    sprint_names = {"kSprintPace"}

    for name, text in texts.items():
        funcs = functions(text)
        lines = text.splitlines()
        for number_, line in enumerate(lines):
            for m in re.finditer(r"\bCall\(", line):
                offset = sum(len(l) + 1 for l in lines[:number_]) + m.start() + len("Call")
                args = call_args(text, offset)
                if len(args) < 2:
                    continue
                where, func = f"{name}:{number_ + 1}", function_at(funcs, number_)
                if args[1] in shoot_names and not (name == "gun.inc" and func == "GunShot"):
                    problems.append(f"{where}: a bullet fired in {func or 'code'} outside gun.inc's GunShot (its rule: the gun on the place)")
                if args[1] in heading_names and (name, func) not in HEADING_ALLOWED:
                    problems.append(f"{where}: a body's heading set outright in {func or 'code'} (a turn in no time); turn it with the game's tasks")
                if args[1] == "kTaskGoToCoordWhileAimingAtPed" and len(args) > 7 and (args[7] in sprint_names or args[7] == "4"):
                    problems.append(f"{where}: the aiming and moving task given the sprint ({args[7]}) in {func}")
                if args[1] == "kTaskGoToCoordWhileShooting" and len(args) > 6 and (args[6] in sprint_names or args[6] == "4"):
                    problems.append(f"{where}: the shooting and moving task given the sprint ({args[6]}) in {func}")
        for m in re.finditer(r"\blegPace\s*=\s*([^;]+);", text):
            if m.group(1).strip() not in ("kRunGunPace", "3"):
                problems.append(f"{name}: a fight leg's pace set to {m.group(1).strip()} (only kRunGunPace: never the sprint)")

    gun = texts.get("gun.inc", "")
    shot = re.search(r"^bool GunShot\([^\n;]*\{\n.*?^\}", gun, re.S | re.M)
    if not shot or not re.search(r"MindOff\(heading, HeadingTo\(from, aims\[0\]\)\) <= kGunCone", shot.group(0)):
        problems.append("gun.inc: GunShot lost its rule (no shot unless the body's heading is within kGunCone of the place)")
    cone, face = number(gun, "kGunCone"), number(gun, "kFaceCone")
    if cone is None or cone > GUN_CONE_MOST:
        problems.append(f"gun.inc: kGunCone is {cone} degrees (at most {GUN_CONE_MOST})")
    if face is None or face > FACE_CONE_MOST:
        problems.append(f"gun.inc: kFaceCone is {face} degrees (at most {FACE_CONE_MOST})")
    mind = texts.get("mind.inc", "")
    run, sprint = number(mind, "kRunGunPace"), number(mind, "kSprintPace")
    if run is None or sprint is None or run >= sprint:
        problems.append(f"mind.inc: kRunGunPace ({run}) is not below the sprint ({sprint})")

    for name, moves in FACING_MOVES.items():
        text = texts.get(name, "")
        for move in moves:
            body = re.search(r"^\w[\w ]*\b" + move + r"\([^\n;]*\{\n.*?^\}", text, re.S | re.M)
            if not body or "FacingOff(" not in body.group(0) or "kFaceCone" not in body.group(0):
                problems.append(f"{name}: {move} does not wait for a body that faces the right way (FacingOff, kFaceCone)")

    toolkit = texts.get("toolkit.inc", "")
    chances = re.search(r"kRollChance\[\]\s*=\s*\{([^}]*)\}", toolkit)
    if not chances or any(int(x) > ROLL_MOST for x in re.findall(r"\d+", chances.group(1))):
        problems.append(f"toolkit.inc: kRollChance holds a chance over {ROLL_MOST} in a hundred")
    every = number(toolkit, "kRollEveryMs")
    if every is None or every < ROLL_EVERY_LEAST_MS:
        problems.append(f"toolkit.inc: kRollEveryMs is {every} (at least {ROLL_EVERY_LEAST_MS})")
    roll = re.search(r"^bool ToolkitRoll\([^\n;]*\{\n.*?^\}", toolkit, re.S | re.M)
    if not roll or "mi.whoHit" not in roll.group(0):
        problems.append("toolkit.inc: ToolkitRoll rolls without being hit by its opponent (mi.whoHit)")
    if re.search(r"\bMindIdleRoll\b|\bkIdleRollPerMille\b", "\n".join(texts.values())):
        problems.append("the unprompted roll (MindIdleRoll) is back")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print("gun_rules_test:", problem)
    print(f"gun_rules_test: {'FAILED' if problems else 'ok'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
