#!/usr/bin/env python3
"""Max Payne 3 KEX: the bots' bodies are out of the physics world before a match the player leaves is cleared (a check
of the logic library's code).

On 2026-12-04 the game crashed as the owner left a match through the pause menu (face A: the clear of the match took a
ragdoll apart after its shape was gone). The bots' bodies are taken out when the quit question comes up, but the game
deletes them a moment later (0.75 to 3.8 s), and in a network match its take-out moves only a body on its feet out of
the physics world: two bots had died just before, and the owner answered in 0.42 s. Since then (bridge.cpp):

  - TakeOut switches a leaving body's ragdoll off (SET_PED_CAN_RAGDOLL false) before it hands the body to the game,
    and only TakeOut hands a body to the game's "delete corpse" (besides MakeOwedBody, mid-match only, for the corpse
    a bot's new body waits on);
  - every leave goes through that take-out (ClearBotBodies, the quit question, the lab's drill of it), and it takes
    out the body a bot that left the match handed over a moment ago as well as the bots' own (BodyOfBots);
  - the bodies taken out are watched until the game has deleted them all, and those still held are handed over again
    (BodyWatchStep): while the quit question is up, so the log says what the clear met should the player answer
    first, and at a natural end before the step back to the lobby.

This reads the code and fails when any of that is broken.

Usage:  quit_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import all_sources, body_of, calls, constants, function_at, functions, joaat

# Where a body may be handed to the game's "delete corpse": (file, function) and why.
CORPSE_ALLOWED = {
    ("bridge.cpp", "TakeOut"): "the take-out, which switches a leaving body's ragdoll off first",
    ("bridge.cpp", "MakeOwedBody"): "a dead bot's corpse, so that its new body can be made (never while the player leaves)",
}
# What each function's body must hold, and what is broken when it does not.
MUST_HOLD = [
    ("void TakeOutBotBodies(", "TakeOut(thread, handle, true", "TakeOutBotBodies does not take the bodies out as leaving ones"),
    ("void TakeOutBotBodies(", "BodyOfBots(slot", "TakeOutBotBodies misses the bodies bots left behind (BodyOfBots)"),
    ("void ClearBotBodies(", "TakeOutBotBodies(thread", "ClearBotBodies does not go through TakeOutBotBodies"),
    ("void BridgeWatchSession(", "TakeOutForQuestion(thread, false)", "the quit question does not take the bodies out (TakeOutForQuestion)"),
    ("void BridgeWatchSession(", "BodyWatchStep(thread", "the bodies are not watched while the quit question is up (BodyWatchStep)"),
    ("int BodyWatchStep(", "BodiesLeft(thread, again", "BodyWatchStep does not hand the bodies still held over again"),
    ("int BodiesLeft(", "TakeOut(thread, handle, true)", "BodiesLeft hands bodies over again without the leaving take-out"),
    ("int BodiesLeft(", "BodyOfBots(slot", "BodiesLeft misses the bodies bots left behind (BodyOfBots)"),
    ("void BridgeLobbyStep(", "BodyWatchStep(thread, now, 0)", "the step back to the lobby does not wait for the bodies (BodyWatchStep)"),
    ("bool BodyOfBots(", "g_bodyGoingSince[slot]", "BodyOfBots forgets the bodies bots left behind (g_bodyGoingSince)"),
    ("bool BridgeLeave(", "TakeOut(thread, handle)", "a bot that leaves the match does not hand its body over through TakeOut"),
    ("bool BridgeLeave(", "g_bodyGoingSince[slot]", "a bot that leaves the match does not leave its body to the bots' take-out (g_bodyGoingSince)"),
    ("void MakeOwedBody(", "if (g_leaving) return;", "MakeOwedBody deletes corpses while the player leaves"),
]


def check() -> list[str]:
    problems: list[str] = []
    texts = {path.name: path.read_text() for path in all_sources()}
    bridge = texts["bridge.cpp"]
    for name, command in (("kSetPedCanRagdoll", "SET_PED_CAN_RAGDOLL"), ("kDeletePedCorpse", "DELETE_PED_CORPSE"), ("kIsPedRagdollNow", "IS_PED_RAGDOLL")):
        if name not in constants(bridge, joaat(command)):
            problems.append(f"bridge.cpp: {name} is not {command} ({joaat(command):#010x})")
    take = body_of(bridge, "bool TakeOut(")
    leaving = re.search(r"if \(leaving\) \{(.*?)\n    \}", take, re.S)
    ragdoll = take.find("Call(thread, kSetPedCanRagdoll, handle, 0)")
    corpse = take.find("Call(thread, kDeletePedCorpse, handle)")
    if not leaving or "kSetPedCanRagdoll, handle, 0" not in leaving.group(1):
        problems.append("bridge.cpp: TakeOut does not switch a leaving body's ragdoll off")
    elif ragdoll < 0 or corpse < 0 or ragdoll > corpse:
        problems.append("bridge.cpp: TakeOut hands the body to the game before its ragdoll is off")
    for head, holds, broken in MUST_HOLD:
        if holds not in body_of(bridge, head):
            problems.append(f"bridge.cpp: {broken}")
    corpse_names = set().union(*(constants(text, joaat("DELETE_PED_CORPSE")) for text in texts.values()))
    for name, text in texts.items():
        funcs = functions(text)
        for line, args in calls(text):
            func = function_at(funcs, line)
            if len(args) > 1 and args[1] in corpse_names and (name, func) not in CORPSE_ALLOWED:
                problems.append(f"{name}:{line + 1}: a body handed to the game's delete corpse in {func or 'code'}, not through TakeOut")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print("quit_rules_test:", problem)
    print(f"quit_rules_test: {'FAILED' if problems else 'ok'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
