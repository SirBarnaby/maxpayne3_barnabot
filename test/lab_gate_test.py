#!/usr/bin/env python3
"""Max Payne 3 KEX: the lab's switch files never act in the owner's own games (a check of the logic library's code).

On 2026-12-04 the lab's survey tour, whose file MP3Kex.tour the lab had left next to the plugin, ran in two of the
owner's own matches: it moved their player every 3 s and set their match to the map it was surveying. Since then a
lab switch file counts only in a game the lab started (lab.h LabGame), and the start's log names the ones it left
alone. This reads the logic library's code and fails when:

  - a file "MP3Kex.<name>" is named that is neither one of the lab's switch files (logicmain.cpp kLabSwitchFiles) nor
    one of the plugin's own files listed here: each new file is one or the other, decided when it is added;
  - a lab switch file is read in a function that does not ask LabGame(), unless the function returns before the read
    when a lab word is missing ("if (!LabOption(...)) return": the lab's words come from its own start file, so they
    too are there only in a game the lab started). LabFile and LabFileThere ask LabGame themselves; taking a lab file
    away (a line "_wremove(path);" after its name) is no read;
  - the human's fighter is moved to a place of the plugin's own anywhere but MoveLabPlayer, MoveLabPlayer or the
    survey's start does not ask LabGame(), or the start of the library does not log what it found (SayLabGame);
  - the game's timers are sped up (FastClockRate) anywhere but toolkit.inc's LabFastClock, or that does not go by the
    lab words fastclock2 .. fastclock5 / fastclockramp (FastClockAsked), or the library's stop does not take the
    answers out of the import tables again (FastClockStop in KexLogicStop).

Usage:  lab_gate_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import ROOT, body_of, functions, logic_sources

# The plugin's own files (not lab switches), with what they are.
OWN_FILES = {
    "MP3Kex.ini": "the owner's settings",
    "MP3Kex.career": "the LAN career",
    "MP3Kex.rivals": "the regulars' memory of the human",
    "MP3Kex.matchme": "the matchme skill's memory",
    "MP3Kex.unlocklaunch": "the profile guard's mark",
    "MP3Kex.quiet": "the lab's own start file, what LabGame looks for",
    "MP3Kex.key": "the key request file, written only under the lab word awake",
    "MP3Kex.film": "the footage request file, written only by the spectate code (spectate.inc) under the lab word spectate in a lab game",
    "MP3Kex.asi": "the plugin itself, whose import table the lab's fastclock answers (fastclock.cpp, lab words only)",
    "MP3Kex.shot": "the picture request file, written only by LabShot (damage.inc), under the lab words deathshot, burstshot, showcase and drill in a lab game",
}

# Ways a lab switch file is read that ask LabGame() themselves, and a function's early way out without a lab word.
GATED_READERS = ("LabFile(", "LabFileThere(")
LAB_WORD_GUARD = re.compile(r'if \(!LabOption\("[\w-]+"\)\) return\b')


def gated(funcs: list[tuple[int, int, str, str]], lines: list[str], line: int) -> bool:
    """Whether the function around `line` asks LabGame(), or returns before `line` when a lab word is missing."""
    for first, last, _, body in funcs:
        if first <= line <= last:
            return "LabGame()" in body or any(LAB_WORD_GUARD.search(l) for l in lines[first:line])
    return False


def lab_switch_files() -> set[str]:
    text = (ROOT / "logicmain.cpp").read_text()
    block = re.search(r"kLabSwitchFiles\[\]\s*=\s*\{(.*?)\};", text, re.S)
    if not block:
        raise SystemExit("lab_gate_test: kLabSwitchFiles not found in logicmain.cpp")
    return set(re.findall(r'L"(MP3Kex\.[\w.-]+)"', block.group(1)))


def list_lines(text: str) -> range:
    """The lines of logicmain.cpp's kLabSwitchFiles list (the names there are the list, not reads)."""
    lines = text.splitlines()
    first = next((i for i, l in enumerate(lines) if "kLabSwitchFiles[]" in l), -1)
    if first < 0:
        return range(0)
    last = next(i for i in range(first, len(lines)) if "};" in lines[i])
    return range(first, last + 1)


def check() -> list[str]:
    problems: list[str] = []
    switches = lab_switch_files()
    for path in logic_sources():
        text = path.read_text()
        lines = text.splitlines()
        funcs = functions(text)
        skip = list_lines(text) if path.name == "logicmain.cpp" else range(0)
        for number, line in enumerate(lines):
            for name in re.findall(r'L"(MP3Kex\.[\w.-]+)"', line):
                where = f"{path.name}:{number + 1}"
                if name not in switches and name not in OWN_FILES:
                    problems.append(f"{where}: {name} is neither a lab switch file (kLabSwitchFiles) nor one of the plugin's own files (OWN_FILES)")
                    continue
                if name not in switches or number in skip or any(f'{reader}L"{name}"' in line for reader in GATED_READERS):
                    continue
                if number + 1 < len(lines) and lines[number + 1].strip() == "_wremove(path);":
                    continue
                if not gated(funcs, lines, number):
                    problems.append(f"{where}: the lab switch file {name} is read in a function that does not ask LabGame()")
        if path.name != "squad.cpp" and re.search(r"kClearPedTasksImmediately,\s*g\.player", text):
            problems.append(f"{path.name}: the human's fighter is moved outside squad.cpp's MoveLabPlayer")
    squad = (ROOT / "squad.cpp").read_text()
    moves = [m.start() for m in re.finditer(r"kClearPedTasksImmediately,\s*g\.player", squad)]
    mover = body_of(squad, "bool MoveLabPlayer(")
    mover_at = squad.find(mover)
    if "LabGame()" not in mover:
        problems.append("squad.cpp: MoveLabPlayer is missing or does not ask LabGame()")
    elif any(not (mover_at <= at < mover_at + len(mover)) for at in moves):
        problems.append("squad.cpp: the human's fighter is moved to a place of the plugin's own outside MoveLabPlayer")
    if "LabGame()" not in body_of((ROOT / "survey.cpp").read_text(), "bool SurveyStart("):
        problems.append("survey.cpp: SurveyStart does not ask LabGame() (a survey moves the player)")
    for file, reader in (("bridge.cpp", "bool LabFile("), ("unlock.cpp", "bool AskedByFile("), ("logicmain.cpp", "int LogicWatchSlot("), ("tour.cpp", "void Load(")):
        if "LabGame()" not in body_of((ROOT / file).read_text(), reader):
            problems.append(f"{file}: {reader[:-1]} is missing or does not ask LabGame()")
    toolkit = (ROOT / "toolkit.inc").read_text()
    callers = [path.name for path in logic_sources() for _ in re.finditer(r"FastClockRate\(", path.read_text()) if path.name != "fastclock.cpp"]
    if callers != ["toolkit.inc"] or "FastClockRate(" not in body_of(toolkit, "void LabFastClock("):
        problems.append(f"the game's timers are sped up (FastClockRate) elsewhere than once in toolkit.inc's LabFastClock: {callers}")
    if "FastClockAsked()" not in body_of(toolkit, "void LabFastClock(") or 'LabOption("fastclock' not in body_of(toolkit, "int FastClockAsked("):
        problems.append("toolkit.inc: LabFastClock does not go by the lab words fastclock2 .. fastclock5 (FastClockAsked)")
    if "FastClockStop();" not in body_of((ROOT / "logicmain.cpp").read_text(), "__declspec(dllexport) void KexLogicStop("):
        problems.append("logicmain.cpp: KexLogicStop does not take the fast clock's answers out of the import tables (FastClockStop)")
    if "SayLabGame();" not in (ROOT / "logicmain.cpp").read_text():
        problems.append("logicmain.cpp: the library's start does not log the lab's switch files (SayLabGame)")
    return problems


def main() -> int:
    problems = check()
    for problem in problems:
        print("lab_gate_test:", problem)
    print(f"lab_gate_test: {'FAILED' if problems else 'ok'}: {len(lab_switch_files())} lab switch files, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
