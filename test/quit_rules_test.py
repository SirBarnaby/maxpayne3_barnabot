#!/usr/bin/env python3
"""Max Payne 3 KEX: the bots' bodies are out of the physics world before a match the player leaves is cleared (a check
of the logic library's code).

On 2026-12-04 the game crashed as the owner left a match through the pause menu (face A: the clear of the match took a
ragdoll apart after its shape was gone). The bots' bodies are taken out when the quit question comes up, but the game
deletes them a moment later (0.75 to 3.8 s), and in a network match its take-out moves only a body on its feet out of
the physics world: two bots had died just before, and the owner answered in 0.42 s. Since then (bridge.cpp):

  - TakeOut switches a leaving body's ragdoll off (SET_PED_CAN_RAGDOLL false) before it hands the body to the game;
  - every leave goes through that take-out (ClearBotBodies, the quit question, the lab's drill of it);
  - while the question is up, the bodies still held are watched and handed over again (QuitWatchStep), so the log
    says what the clear met should the player answer first.

This reads the code and fails when any of that is broken.

Usage:  quit_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def joaat(name: str) -> int:
    """The hash the game registers a script command under."""
    h = 0
    for c in name.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def body_of(text: str, head: str) -> str:
    """The function whose first line starts with `head` and opens its body (a declaration ends with ';' instead)."""
    m = re.search("^" + re.escape(head) + r"[^\n;]*\{\n.*?^\}", text, re.S | re.M)
    return m.group(0) if m else ""


def check() -> list[str]:
    problems: list[str] = []
    bridge = (ROOT / "bridge.cpp").read_text()
    for name, command in (("kSetPedCanRagdoll", "SET_PED_CAN_RAGDOLL"), ("kDeletePedCorpse", "DELETE_PED_CORPSE"), ("kIsPedRagdollNow", "IS_PED_RAGDOLL")):
        m = re.search(r"\b" + name + r"\s*=\s*(0x[0-9A-Fa-f]+)", bridge)
        if not m or int(m.group(1), 16) != joaat(command):
            problems.append(f"bridge.cpp: {name} is not {command} ({joaat(command):#010x})")
    take = body_of(bridge, "bool TakeOut(")
    leaving = re.search(r"if \(leaving\) \{(.*?)\n    \}", take, re.S)
    ragdoll = take.find("Call(thread, kSetPedCanRagdoll, handle, 0)")
    corpse = take.find("Call(thread, kDeletePedCorpse, handle)")
    if not leaving or "kSetPedCanRagdoll, handle, 0" not in leaving.group(1):
        problems.append("bridge.cpp: TakeOut does not switch a leaving body's ragdoll off")
    elif ragdoll < 0 or corpse < 0 or ragdoll > corpse:
        problems.append("bridge.cpp: TakeOut hands the body to the game before its ragdoll is off")
    out = body_of(bridge, "void TakeOutBotBodies(")
    if "TakeOut(thread, handle, true" not in out:
        problems.append("bridge.cpp: TakeOutBotBodies does not take the bodies out as leaving ones")
    if "TakeOutBotBodies(thread" not in body_of(bridge, "void ClearBotBodies("):
        problems.append("bridge.cpp: ClearBotBodies does not go through TakeOutBotBodies")
    watch = body_of(bridge, "void BridgeWatchSession(")
    if "TakeOutForQuestion(thread, false)" not in watch:
        problems.append("bridge.cpp: the quit question does not take the bodies out (TakeOutForQuestion)")
    if "QuitWatchStep(thread" not in watch:
        problems.append("bridge.cpp: the bodies are not watched while the quit question is up (QuitWatchStep)")
    step = body_of(bridge, "void QuitWatchStep(")
    if "BodiesLeft(thread, again" not in step:
        problems.append("bridge.cpp: QuitWatchStep does not hand the bodies still held over again")
    left = body_of(bridge, "int BodiesLeft(")
    if "TakeOut(thread, handle, true)" not in left:
        problems.append("bridge.cpp: BodiesLeft hands bodies over again without the leaving take-out")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print("quit_rules_test:", problem)
    print(f"quit_rules_test: {'FAILED' if problems else 'ok'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
