#!/usr/bin/env python3
"""Max Payne 3 KEX: the bots' bodies are out of the physics world before a match the player leaves is cleared (a check
of the logic library's code).

On 2026-12-04 the game crashed as the owner left a match through the pause menu. The bots' bodies are taken out when
the quit question comes up, but the game deletes them a moment later (0.75 to 3.8 s), and the owner answered in 0.42 s.
Since then (bridge.cpp):

  - TakeOut switches a leaving body's ragdoll off (SET_PED_CAN_RAGDOLL false) before it hands the body to the game,
    and only TakeOut hands a body to the game's "delete corpse" (besides MakeOwedBody, mid-match only, for the corpse
    a bot's new body waits on);
  - every leave goes through that take-out (ClearBotBodies, the quit question, the lab's drill of it), and it takes
    out the body a bot that left the match handed over a moment ago as well as the bots' own (BodyOfBots);
  - the bodies taken out are watched until the game has deleted them all, and those still held are handed over again
    (BodyWatchStep): while the quit question is up, so the log says what the clear met should the player answer
    first, and at a natural end before the step back to the lobby.

On 2026-12-05 the cause was proven: "delete corpse" only marks a body for the game to delete later, and the clear of
the match met a marked body already destroyed (r180 to r310). So a leaving body, and the body of a bot that leaves the
match, is deleted at once with the game's own DELETE_PED (DeleteNow), after "delete corpse" has marked it (a dead body
deleted unmarked leaves a corpse copy of itself behind), and DELETE_PED is called nowhere else. It takes the body's
handle by reference, from a script cell, and a script cell is found in every game (command.cpp: the free end of the
game's own data when no memory within reach is free, which was half of the lab's games).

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
    ("bridge.cpp", "MakeOwedBody"): "a dead bot's corpse left for the game, lab word deadwait only (never while the player leaves)",
}
# Where a body may be handed to the game's DELETE_PED.
DELETE_ALLOWED = {
    ("bridge.cpp", "DeleteNow"): "a leaving body, after the take-out has marked it",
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
    ("void MakeOwedBody(", "TakeOut(thread, handle, true)", "MakeOwedBody leaves a dead body for the game to delete instead of deleting it at once (TakeOut as leaving)"),
    ("void KEX_NATIVE_CALL CorpseHandler(", "TakeOut(call->thread, handle, true)", "a bot's body is left for the game to delete after the mode script laid its corpse down (CorpseHandler)"),
    ("void KEX_NATIVE_CALL CorpseHandler(", "if (game) game(call);", "CorpseHandler does not let the game lay the corpse down first"),
    ("bool DeleteNow(", "ScriptCell(handle)", "DeleteNow does not hand DELETE_PED the handle in a script cell (the command takes it by reference)"),
    ("bool DeleteNow(", "Call(thread, kDeletePed, ref)", "DeleteNow does not call DELETE_PED with the script cell"),
]
# Where script cells and texts come from, and what must hold there (command.cpp).
# The quit crash of 2026-12-06 (owner) and r245, r274, r298, r310, r365c: as a match closes the game walks its world
# tree (CWorldRepQuadTree, the one listener of exe 0x19F9958) and met a destroyed fighter's body left in it (rage's
# datBase table: its method takes a word too many off the stack). The body had been put into the tree twice (r334,
# r365c), and its deletion took out one entry only. The tree guard takes such entries out with the game's own "take
# out" (treeguard.cpp): a look a second, four a second while the session leaves, right before the plugin deletes a body, and at each moment of a leave.
TREE_GUARD_MUST_HOLD = [
    ("bridge.cpp", "void BridgeWatchSession(", "TreeGuardStep(GetTickCount(), state > kSessionInMatch && state <= kSessionLeft)",
     "the world's tree is not looked at every round while the session leaves the match"),
    ("bridge.cpp", "int BodyWatchStep(", 'TreeGuardLook("every bot body gone")', "the world's tree is not looked at once the bots' bodies are gone"),
    ("treeguard.cpp", "void Look(", 'if (Destroyed(g_entries[start].thing, &table))', "the tree guard does not look for destroyed things"),
    ("treeguard.cpp", "void Look(", "if (only || SuspectBefore(g_entries[i]))", "the tree guard takes out a doubled entry seen by one look only"),
    ("treeguard.cpp", "void Look(", "if (g_entries[i].handle == handle) keep = i;", "the tree guard may take out the entry a thing's handle leads to"),
    ("treeguard.cpp", "bool Destroyed(", "GameClassOf(*table, &destroyed)", "the tree guard does not know a destroyed thing by its class (rage's datBase)"),
    ("worldwatch.cpp", "int KindOf(", '!strcmp(kind.name, "datBase@rage")', "a destroyed thing is not known by rage's datBase table"),
    ("bridge.cpp", "bool DeleteNow(", "TreeGuardBeforeDelete(PedOfHandle(handle));", "a body's second entries in the world's tree stay when the plugin deletes it"),
    ("treeguard.cpp", "void TakeOut(", "takeOut(tree, entry.thing, entry.handle)", "the tree guard does not use the game's own take out"),
    ("treeguard.cpp", "uint8_t* Tree(", "CheckedCode(kTreeTakeOut, kTreeTakeOutBytes)", "the tree guard does not check the game's take out is the researched one"),
]
ARENA_MUST_HOLD = [
    ("char* ArenaSlot(", "ArenaNear(g_textBase)", "the script cells are not looked for in free memory within reach first (ArenaNear)"),
    ("char* ArenaSlot(", "ArenaInImage(g_textBase, &g_textSlots)", "no fallback for the script cells when no memory within reach is free (ArenaInImage)"),
    ("char* ArenaSlot(", "% g_textSlots", "the script cells' count does not follow the room found"),
    ("char* ArenaInImage(", "IMAGE_SCN_MEM_WRITE", "the fallback does not check that the game's section is writable"),
    ("char* ArenaInImage(", "kArenaMark", "the fallback does not mark its room as the plugin's"),
    ("char* ArenaInImage(", "if (*p) return nullptr;", "the fallback does not check that its room is free"),
]


def check() -> list[str]:
    problems: list[str] = []
    texts = {path.name: path.read_text() for path in all_sources()}
    bridge = texts["bridge.cpp"]
    for name, command in (("kSetPedCanRagdoll", "SET_PED_CAN_RAGDOLL"), ("kDeletePedCorpse", "DELETE_PED_CORPSE"), ("kIsPedRagdollNow", "IS_PED_RAGDOLL"),
                          ("kDeletePed", "DELETE_PED")):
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
    delete = take.find("if (leaving) DeleteNow(thread, handle)")
    if delete < 0:
        problems.append("bridge.cpp: TakeOut does not delete a leaving body at once (DeleteNow)")
    elif corpse < 0 or delete < corpse:
        problems.append("bridge.cpp: TakeOut deletes a leaving body before \"delete corpse\" has marked it")
    leave = body_of(bridge, "bool BridgeLeave(")
    took, deleted = leave.find("if (!TakeOut(thread, handle))"), leave.find("else if (DeleteNow(thread, handle))")
    if took < 0 or deleted < took:
        problems.append("bridge.cpp: a bot that leaves the match does not have its body deleted at once after TakeOut has marked it")
    if "{kNetworkCreatePedCorpse, CorpseHandler," not in bridge:
        problems.append("bridge.cpp: NETWORK_CREATE_PED_CORPSE is not taken over (CorpseHandler missing from the swaps)")
    for head, holds, broken in MUST_HOLD:
        if holds not in body_of(bridge, head):
            problems.append(f"bridge.cpp: {broken}")
    for file, head, holds, broken in TREE_GUARD_MUST_HOLD:
        if file not in texts or holds not in body_of(texts[file], head):
            problems.append(f"{file}: {broken}")
    command = texts["command.cpp"]
    for head, holds, broken in ARENA_MUST_HOLD:
        if holds not in body_of(command, head):
            problems.append(f"command.cpp: {broken}")
    corpse_names = set().union(*(constants(text, joaat("DELETE_PED_CORPSE")) for text in texts.values()))
    delete_names = set().union(*(constants(text, joaat("DELETE_PED")) for text in texts.values()))
    for name, text in texts.items():
        funcs = functions(text)
        for line, args in calls(text):
            func = function_at(funcs, line)
            if len(args) > 1 and args[1] in corpse_names and (name, func) not in CORPSE_ALLOWED:
                problems.append(f"{name}:{line + 1}: a body handed to the game's delete corpse in {func or 'code'}, not through TakeOut")
            if len(args) > 1 and args[1] in delete_names and (name, func) not in DELETE_ALLOWED:
                problems.append(f"{name}:{line + 1}: a body handed to the game's DELETE_PED in {func or 'code'}, not through DeleteNow")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print("quit_rules_test:", problem)
    print(f"quit_rules_test: {'FAILED' if problems else 'ok'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
