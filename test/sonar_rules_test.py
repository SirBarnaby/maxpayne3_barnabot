#!/usr/bin/env python3
"""Max Payne 3 KEX: the SonarQube findings fixed on 2026-12-17 stay fixed (a check of the code).

SonarQube Cloud's scan of commit 621c439 found these, and they were fixed:

  - playlist.cpp copied as many option values as the game's memory said into a table of 24 (MakeDeadMenWalking
    reads the count again, after the caller's check), and went on with a null match list: both are checked first;
  - calls that share state between threads or overrun a buffer: strtok, localtime, strcpy, wcscat (the logic runs on
    several game threads);
  - the address text of a refused connection was read past what inet_ntop may have left unfinished (offline.cpp);
  - the stand-in game ran its folders through the shell (a folder name could run a command) and used rand();
  - the tests wrote fixed names in the shared /tmp folder;
  - review_kit.py put a player name from the film's log into a file name (a name with "../" wrote elsewhere), handed
    the film folder to the sheet maker as it came (a name starting with "-" read as an option), and read the
    reviewers' replies with patterns that can take very long on a long reply.

This reads the code and fails when any of that comes back.

Usage:  sonar_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import ROOT, all_sources, body_of

# Calls that must not come back, anywhere in the plugin, its logic library or the stand-in game, and why.
BANNED = {
    r"\bstrtok\s*\(": "strtok keeps its place in one hidden buffer for every thread: strtok_r",
    r"\blocaltime\s*\(": "localtime gives one shared buffer: localtime_s",
    r"\bstrcpy\s*\(": "strcpy does not know the room it writes in",
    r"\bwcscat\s*\(": "wcscat does not know the room it writes in",
    r"\bsrand\s*\(|\bstd::rand\s*\(|[^\w.]rand\s*\(\s*\)": "rand: the stand-in's std::mt19937 (sim::g_random)",
    r"\bsystem\s*\(": "a shell command (a folder name could run one): std::filesystem",
}


def code_only(line: str) -> str:
    """The line without its // comment and its "..." texts."""
    line = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
    return line.split("//", 1)[0]


def main() -> int:
    problems = []
    sources = all_sources() + sorted((ROOT / "sim").glob("*.cpp")) + sorted(ROOT.glob("*.h")) + [ROOT / "sim" / "sim.h"]
    for path in sources:
        for n, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            code = code_only(line)
            for pattern, why in BANNED.items():
                if re.search(pattern, code):
                    problems.append(f"{path.name}:{n}: {why}")

    playlist = (ROOT / "playlist.cpp").read_text()
    make = body_of(playlist, "void MakeDeadMenWalking(")
    guard = make.find("valueCount > (uint32_t)kMaxValues")
    copy = make.find("memcpy(values")
    if guard < 0 or "!matches" not in make[:max(guard, 0) + 60] or copy < 0 or guard > copy:
        problems.append("playlist.cpp MakeDeadMenWalking: the value count and the match list are not checked before the copy")

    offline = (ROOT / "offline.cpp").read_text()
    address = body_of(offline, "bool LocalAddress(")
    if "text + strlen(text)" in address or address.count("inet_ntop(") != address.count("if (!inet_ntop("):
        problems.append("offline.cpp LocalAddress: the address text is read after an inet_ntop that may have failed")

    for test in ("walkmap_test.cpp", "nav_test.cpp"):
        if "/tmp/" in "\n".join(code_only(l) for l in (ROOT / "test" / test).read_text().splitlines()):
            problems.append(f"test/{test}: writes in the shared /tmp folder (the run folder of test/run.sh is its own)")
    if '"/tmp/' in (ROOT / "sim" / "stubs.cpp").read_text():
        problems.append("sim/stubs.cpp: the stand-in's own folder is in the shared /tmp folder")

    kit = (ROOT / "tools" / "review_kit.py").read_text()
    if "file_word(player)" not in kit or re.search(r"f\"p\{n\}_\{player\}", kit):
        problems.append("tools/review_kit.py: a player name goes into a file name as the log gives it")
    build = kit[kit.find("\ndef build("):][:2000].split("\ndef ")[1] if "\ndef build(" in kit else ""
    if "film = os.path.abspath(film)" not in build:
        problems.append("tools/review_kit.py build: the film folder goes to the sheet maker as it came")
    if re.search(r"re\.compile\(r\"\^\\W\*(SCORES|RANKING)", kit):
        problems.append("tools/review_kit.py: the replies are read with the slow SCORES/RANKING patterns again")
    if 'ls -- "$FILM"' not in (ROOT / "tools" / "film_sheets.sh").read_text():
        problems.append("tools/film_sheets.sh: the film folder is listed without '--'")

    for p in problems:
        print(p)
    print(f"sonar_rules_test: {'ok: ' if not problems else ''}{len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
