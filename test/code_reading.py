"""Max Payne 3 KEX: reading the plugin's C++ code, for the checks that need no game (lab_gate_test.py,
gun_rules_test.py, quit_rules_test.py): the logic library's files, its functions and their bodies, the script
commands it calls, and the hashes the game registers those commands under."""
from __future__ import annotations

import pathlib
import re
from typing import Iterator

ROOT = pathlib.Path(__file__).resolve().parent.parent
FUNCTION_HEAD = re.compile(r"^[A-Za-z_][\w:<>,*& ]*?\b([\w:~]+)\([^;]*$")
NOT_FUNCTIONS = ("namespace", "struct", "class", "enum", "static_assert")


def logic_sources() -> list[pathlib.Path]:
    """The files of the logic library: its .cpp files as build.sh lists them, and every .inc (squad.cpp takes them in)."""
    build = (ROOT / "build.sh").read_text()
    line = next(l for l in build.splitlines() if "MP3KexLogic.dll" in l and ".cpp" in l)
    return [ROOT / name for name in re.findall(r"\b(\w+\.cpp)\b", line)] + sorted(ROOT.glob("*.inc"))


def all_sources() -> list[pathlib.Path]:
    """Every C++ file of the plugin and its logic library, and every .inc."""
    return sorted(ROOT.glob("*.cpp")) + sorted(ROOT.glob("*.inc"))


def functions(text: str) -> list[tuple[int, int, str, str]]:
    """(first line, last line, name, body) of every function that starts at the left edge and ends with a '}' there."""
    lines = text.splitlines()
    found, start, name = [], None, ""
    for i, line in enumerate(lines):
        head = FUNCTION_HEAD.match(line)
        if start is None and head and not line.startswith(NOT_FUNCTIONS):
            start, name = i, head.group(1)
        elif start is not None and line.startswith("}"):
            found.append((start, i, name, "\n".join(lines[start : i + 1])))
            start = None
    return found


def function_at(funcs: list[tuple[int, int, str, str]], line: int) -> str:
    """The name of the function around the line (0-based); "" outside any."""
    return next((name for first, last, name, _ in funcs if first <= line <= last), "")


def body_of(text: str, head: str) -> str:
    """The function whose first line starts with `head` and opens its body (a declaration ends with ';' instead)."""
    m = re.search("^" + re.escape(head) + r"[^\n;]*\{\n.*?^\}", text, re.S | re.M)
    return m.group(0) if m else ""


def call_args(text: str, start: int) -> list[str]:
    """The arguments of the call whose '(' is at `start`, split at its own commas."""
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


def calls(text: str) -> Iterator[tuple[int, list[str]]]:
    """(line, 0-based; arguments) of every script command call, Call(thread, command, ...), in the text."""
    for m in re.finditer(r"\bCall\(", text):
        yield text.count("\n", 0, m.start()), call_args(text, m.end() - 1)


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


def constants(text: str, value: int) -> set[str]:
    """Names given this value in the text ("kName = 0x...")."""
    return {m.group(1) for m in re.finditer(r"\b(k\w+)\s*=\s*(0x[0-9A-Fa-f]+)\b", text) if int(m.group(2), 16) == value}


def number(text: str, name: str) -> float | None:
    """The number a constant of this name is given ("kName = 1.5f"), or None."""
    m = re.search(r"\b" + re.escape(name) + r"\s*=\s*(-?[\d.]+)f?\b", text)
    return float(m.group(1)) if m else None
