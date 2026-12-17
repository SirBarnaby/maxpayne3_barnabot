#!/usr/bin/env python3
"""Max Payne 3 KEX: a comparing review of one spectate film (the faster test loop, part 5).

The film follows one bot at a time (lab word spectate, spectate.inc), about 150 s each. In a split match (lab words
"<word>-a" to "-f") the camera takes the other arm of the first split word at each change, so the film holds players
of both arms. Blind reviewers see every followed player of the match side by side and score each one; scoring the
arms against each other inside one match is sharper than one whole-match score that sits at 3 out of 10.

  build   cuts the film into contact sheets per followed player (tools/film_sheets.sh, ImageMagick) in <out>/kit/,
          with the match log and a comparing brief made from the one-player brief. Each reviewer gets kit/ only.
          The arms of each player go to <out>/key.json, beside kit/ and never in it (nor thought.txt).
  score   reads the reviewers' replies (their last lines "SCORES: ..." and "RANKING: ...") and the key: per split
          word, the mean score of the old way (the arm the word acted on) and of the new way, and how many pairs of
          an old-way and a new-way player the reviewers ranked the new one more human. --ledger adds one row per
          reviewer and player to a CSV; ab.py pools that ledger over runs like any other ruler
          (ab.py reviews.csv --word <word> --about score).

Bringing a film to the cloud: on the PC, tar the film folder (plugins\\shots\\film\\<name>, about 45 MB) into
KEX lab\\xfer\\ and stage that one file; the run's folder (results\\<run>, with MP3Kex.full.log and request.txt)
gives the arms.

Usage:  review_kit.py build <film folder> <out> --brief <one-player brief.md> --run <results folder>
        review_kit.py score <out> <reply files...> [--ledger reviews.csv]
        review_kit.py --selftest
"""
from __future__ import annotations

import argparse
import csv
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ab import arm_word, report  # noqa: E402  (the arms' scores judged like any other ruler)
from scorecard import arm_parts, read_run  # noqa: E402

SHEETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "film_sheets.sh")
NUMBER = re.compile(r"\d+(?:\.\d+)?")


# (The reviewers' replies are read by hand, not by patterns that can take long on a long reply.)
def is_word(c: str) -> bool:
    return c.isalnum() or c == "_"


def headed_lines(text: str, head: str):
    """What follows `head` (any case) where a line starts with it, past the marks around it ("**SCORES:** ..."), up to
    the end of that line. The marks may run over line ends: "RANKING:" on a line of its own reads the next line."""
    found, n, done = [], len(text), 0
    for start in [0] + [i + 1 for i, c in enumerate(text) if c == "\n"]:
        if start < done:
            continue  # (inside what an earlier heading took)
        i = start
        while i < n and not is_word(text[i]):
            i += 1
        if text[i:i + len(head)].upper() != head:
            continue
        j = k = i + len(head)
        while k < n and not is_word(text[k]):
            k += 1
        if k == n:  # (no words after the heading at all: the last mark that is not a line end, to its line's end)
            k = max((p for p in range(j, n) if text[p] != "\n"), default=n)
            if k == n:
                continue
        end = text.find("\n", k)
        end = n if end < 0 else end
        found.append(text[k:end])
        done = end
    return found


def one_score(part: str):
    """("Rook", 3.0) from "Rook 3/10", "Rook: 3" or "Rook=3.5"; None when the part has no name and score."""
    text = part.strip()
    head, slash, tail = text.rpartition("/")
    if slash and tail.strip() == "10":
        text = head.rstrip()
    i = len(text)
    while i and (text[i - 1].isdigit() or text[i - 1] == "."):
        i -= 1
    # (The longest number at the end, after a name of at least one character: "Rook.3" is Rook's 3.)
    q = next((q for q in range(max(i, 1), len(text)) if NUMBER.fullmatch(text[q:])), None)
    if q is None:
        return None
    name = text[:q].rstrip()
    if name[-1:] in (":", "="):
        name = name[:-1].rstrip()
    return name, float(text[q:])

HEAD = """# Reviewer brief: which of these Max Payne 3 players are human?

You are an experienced Max Payne 3 multiplayer player (PC, 2012 to today) and a sharp critic of game AI. You will
review footage of SEVERAL players from ONE LAN Deathmatch, each followed in turn by a spectator camera. Any of them
may be a human or a bot, in any mix. You do not know which, and you must not assume either. Be blunt and specific:
nobody's feelings are involved, and praise you don't mean is useless.

"""
SHEET_NAMES = """- The sheets of each player are named p<N>_<player>_sheet_<NNN>.jpg: N is the player's turn in the film, and
  the sheet numbers run on through the whole film. Players: {players}.
"""
TAIL = """## What to produce

Reply with exactly these sections:

1. PER PLAYER, in film order: VERDICT ("human" or "bot", and your confidence 0 to 100), SCORE 1 to 10 (how human the
   play looks; 10 = indistinguishable from a good human player), and the 3 worst giveaways, each with time stamp(s)
   (m:ss), what you saw, and what a human would have done instead.
2. COMPARE: which player looks most human and which most like a bot, and the moments that decide it. Judge the play,
   not the luck: more kills is not more human, and a player who got a quiet part of the match is judged on what it
   did with it.
3. RULES OF THUMB: up to 5 common-sense rules, in plain game terms, that would remove the worst giveaways you saw.
4. UNSURE: anything you could not judge from the pictures, and what footage would settle it.

End your reply with exactly these two lines, every player once, by the name the match log gives:
SCORES: <name> <score>, <name> <score>, ...
RANKING: <most human> > ... > <most like a bot>

Judge only what the pictures and the log show. If the footage itself is broken (black, frozen, camera inside a
wall), say so under UNSURE and don't hold it against the player.
"""


def segments(match_path: str):
    """The followed players in film order: [(player, first s, last s)], one entry per turn of the camera."""
    out = []
    with open(match_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            cells = [c.strip() for c in line.split("|")]
            if len(cells) < 3:
                continue
            try:  # (the header line has no time)
                t = float(cells[0])
            except ValueError:
                continue
            if out and out[-1][0] == cells[1]:
                out[-1][2] = t
            else:
                out.append([cells[1], t, t])
    return [tuple(s) for s in out]


def section(brief: str, title: str) -> str:
    """One "## title" section of the one-player brief, heading included, up to the next "## "."""
    m = re.search(r"^## " + re.escape(title) + r".*?(?=^## |\Z)", brief, re.M | re.S)
    if not m:
        raise SystemExit(f"review_kit: the brief has no section '{title}'")
    return m.group(0).rstrip() + "\n"


def compare_brief(brief: str, players) -> str:
    return HEAD + section(brief, "What you get") + SHEET_NAMES.format(players=", ".join(players)) + "\n" + \
        section(brief, "How Max Payne 3 multiplayer is played") + "\n" + TAIL


def file_word(text: str) -> str:
    """A name from the film's log made safe for a file name: letters, digits, '-' and '_' only (never a folder)."""
    return re.sub(r"[^A-Za-z0-9_-]", "_", text) or "_"


def build(film: str, out: str, brief_path: str, run_folder: str) -> dict:
    film = os.path.abspath(film)  # (never taken for an option of the sheet maker's commands: it starts with a "/")
    kit = os.path.join(out, "kit")
    os.makedirs(kit, exist_ok=True)
    turns = segments(os.path.join(film, "match.txt"))
    run = read_run(run_folder)  # (each bot's arms: those the logic library logged, else the slot rule)
    key = {"film": os.path.basename(os.path.normpath(film)), "run": run.name, "arms": {n: b.arm for n, b in run.bots.items()},
           "players": list(dict.fromkeys(t[0] for t in turns)), "turns": []}
    sheet = 0
    for n, (player, first, last) in enumerate(turns, 1):
        # (A turn's last second may hold the next player's first picture; the next turn starts on its own second.)
        upto = int(turns[n][1]) - 1 if n < len(turns) else int(last)
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["bash", SHEETS, film, tmp, str(int(first)), str(upto), str(sheet + 1)], check=True,
                           env=dict(os.environ, NOVIDEO="1"), stdout=subprocess.DEVNULL)
            made = sorted(p for p in os.listdir(tmp) if p.startswith("sheet_"))
            for p in made:
                shutil.move(os.path.join(tmp, p), os.path.join(kit, f"p{n}_{file_word(player)}_{p}"))
        key["turns"].append({"player": player, "from": first, "to": last, "sheets": len(made)})
        sheet += len(made)
    shutil.copy(os.path.join(film, "match.txt"), os.path.join(kit, "match.txt"))
    with open(brief_path, encoding="utf-8") as f:
        text = compare_brief(f.read(), key["players"])
    with open(os.path.join(kit, "brief.md"), "w", encoding="utf-8") as f:
        f.write(text)
    with open(os.path.join(out, "key.json"), "w", encoding="utf-8") as f:
        json.dump(key, f, indent=1)
    return key


def read_reply(text: str, players) -> tuple[dict, list]:
    """The reviewer's last SCORES and RANKING lines: ({player: score}, [players, most human first])."""
    known = {p.lower(): p for p in players}
    scores, ranking = {}, []
    found = headed_lines(text, "SCORES")
    for part in found[-1].split(",") if found else []:
        got = one_score(part)
        if got and (player := known.get(got[0].strip(" *`'\".").lower())):
            scores[player] = got[1]
    found = headed_lines(text, "RANKING")
    for part in found[-1].split(">") if found else []:
        if player := known.get(part.strip(" *`'\".").lower()):
            ranking.append(player)
    return scores, ranking


LEDGER = ["film", "run", "reviewer", "player", "arm", "score", "rank"]


def score(out: str, replies, ledger: str = "") -> str:
    with open(os.path.join(out, "key.json"), encoding="utf-8") as f:
        key = json.load(f)
    players = key["players"]
    rows, rankings = [], []
    for path in replies:
        with open(path, encoding="utf-8", errors="replace") as f:
            scores, ranking = read_reply(f.read(), players)
        rankings.append(ranking)
        rows += [{"film": key["film"], "run": key["run"], "reviewer": os.path.basename(path), "player": p,
                  "arm": key["arms"].get(p, ""), "score": scores.get(p, ""), "rank": ranking.index(p) + 1 if p in ranking else ""}
                 for p in players]
    lines = [f"review of {key['film']} ({key['run']}): {len(replies)} reply(ies); players {', '.join(players)}"]
    for n, path in enumerate(replies):
        mine = rows[n * len(players):(n + 1) * len(players)]
        lines.append(f"  {os.path.basename(path)}: " + ", ".join(f"{r['player']} {r['score'] or '?'}" for r in mine)
                     + f"; ranking {' > '.join(rankings[n]) or '(none)'}")
    words = sorted({w for p in players for w in arm_parts(key["arms"].get(p, ""))})
    for word in words:
        old = [p for p in players if arm_word({"arm": key["arms"].get(p, "")}, word) == "on"]
        new = [p for p in players if arm_word({"arm": key["arms"].get(p, "")}, word) == "off"]
        if not old or not new:
            lines.append(f"{word}: the film has no player of the {'old' if not old else 'new'} way")
            continue
        pairs = [(r.index(a) < r.index(b)) for r in rankings for a in new for b in old if a in r and b in r]
        lines.append(f"{word}: old way {', '.join(old)}; new way {', '.join(new)}; "
                     f"the new way ranked more human in {sum(pairs)} of {len(pairs)} pair(s)")
        # (Judged on each player's mean over the reviewers: three reviewers of one player are one sample, not three.)
        means = []
        for p in players:
            given = [float(r["score"]) for r in rows if r["player"] == p and r["score"] != ""]
            if given:
                means.append({"run": key["run"], "arm": key["arms"].get(p, ""), "score": sum(given) / len(given)})
        judged = io.StringIO()
        report(means, word=word, about=["score"], out=judged)
        lines += ["  " + line for line in judged.getvalue().splitlines()]
    if not words:
        lines.append("no split word in this run: scores only")
    if ledger:
        fresh = not os.path.exists(ledger)
        with open(ledger, "a", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=LEDGER)
            if fresh:
                w.writeheader()
            w.writerows(rows)
    return "\n".join(lines)


SELFTEST_MATCH = """# time 0 = clock 1000
time s | player | health | armour | weapon | speed m/s | stance | firing | opponents in view | nearest opponent m | events
0.00 | Rook | 300 | 0 | SMG_MAC10 | 0.0 | standing | no | 0 | - |
0.28 | Rook | 300 | 0 | SMG_MAC10 | 2.0 | standing | no | 0 | - |
150.10 | Quinn | 300 | 0 | SMG_MAC10 | 2.0 | standing | no | 0 | - |
299.90 | Quinn | 300 | 0 | SMG_MAC10 | 2.0 | standing | no | 0 | - |
300.20 | Rook | 300 | 0 | SMG_MAC10 | 2.0 | standing | no | 0 | - |
"""
SELFTEST_BRIEF = """# Reviewer brief

## What you get

- sheets

## How Max Payne 3 multiplayer is played (what a human does)

- move

## What to produce

1. VERDICT
"""


def selftest() -> int:
    checks = []
    with tempfile.TemporaryDirectory() as tmp:
        match = os.path.join(tmp, "match.txt")
        with open(match, "w") as f:
            f.write(SELFTEST_MATCH)
        turns = segments(match)
        checks.append((turns == [("Rook", 0.0, 0.28), ("Quinn", 150.1, 299.9), ("Rook", 300.2, 300.2)], "turns of the camera"))
        text = compare_brief(SELFTEST_BRIEF, ["Rook", "Quinn"])
        checks.append(("- move" in text and "- sheets" in text and "1. VERDICT" not in text and "SCORES:" in text
                       and "Players: Rook, Quinn." in text, "compare brief from the one-player brief"))
        reply = "blah\n**SCORES:** Rook 3/10, quinn: 5, Nobody 9\nRANKING: Quinn > Rook\n"
        checks.append((read_reply(reply, ["Rook", "Quinn"]) == ({"Rook": 3.0, "Quinn": 5.0}, ["Quinn", "Rook"]), "reply lines"))
        out = os.path.join(tmp, "out")
        os.makedirs(out)
        with open(os.path.join(out, "key.json"), "w") as f:
            json.dump({"film": "L40_1", "run": "r1", "arms": {"Rook": "w=on", "Quinn": "w=off"}, "players": ["Rook", "Quinn"],
                       "turns": [{"player": "Rook"}, {"player": "Quinn"}]}, f)
        replies = []
        for n, (r, q, rank) in enumerate([(3, 5, "Quinn > Rook"), (4, 4, "Rook > Quinn"), (2, 6, "Quinn > Rook")]):
            replies.append(os.path.join(tmp, f"reply{n}.md"))
            with open(replies[-1], "w") as f:
                f.write(f"SCORES: Rook {r}, Quinn {q}\nRANKING: {rank}\n")
        ledger = os.path.join(tmp, "reviews.csv")
        summary = score(out, replies, ledger)
        checks.append(("w: old way Rook; new way Quinn; the new way ranked more human in 2 of 3 pair(s)" in summary
                       and "old    3.000  new-old   +2.000" in summary and "+-?" in summary, "arm scores and pairs, one player an arm"))
        with open(ledger) as f:
            checks.append((len(f.read().strip().splitlines()) == 7, "ledger rows"))
    failed = [what for ok, what in checks if not ok]
    if failed:
        print("review_kit selftest FAILED: " + ", ".join(failed))
        return 1
    print(f"review_kit selftest: {len(checks)} checks passed")
    return 0


def main(argv) -> int:
    if "--selftest" in argv:
        return selftest()
    parser = argparse.ArgumentParser(description="A comparing review of one spectate film.")
    sub = parser.add_subparsers(dest="command", required=True)
    b = sub.add_parser("build", help="contact sheets per followed player, the comparing brief and the key")
    b.add_argument("film")
    b.add_argument("out")
    b.add_argument("--brief", required=True, help="the one-player brief (project files mp3-bots/review/brief.md)")
    b.add_argument("--run", required=True, help="the run's results folder with MP3Kex.full.log (each player's arm)")
    s = sub.add_parser("score", help="the arms against each other, from the reviewers' replies")
    s.add_argument("out")
    s.add_argument("replies", nargs="+")
    s.add_argument("--ledger", default="", help="add one row per reviewer and player to this CSV")
    args = parser.parse_args(argv[1:])
    if args.command == "build":
        key = build(args.film, args.out, args.brief, args.run)
        for n, t in enumerate(key["turns"], 1):
            print(f"turn {n}: {t['player']} {t['from']:.0f}-{t['to']:.0f} s, {t['sheets']} sheet(s), arm {key['arms'].get(t['player']) or '-'}")
        return 0
    print(score(args.out, args.replies, args.ledger))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
