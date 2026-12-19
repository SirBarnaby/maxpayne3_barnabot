#!/usr/bin/env python3
"""Max Payne 3 KEX: one scorecard row per bot per lab run (the faster test loop, part 2).

Reads a lab run's plugin log (results\\<run>\\MP3Kex.full.log, or plugins\\MP3Kex.log) and, when there is one, the
match trace the same run wrote (lab word "trace": plugins\\traces\\trace-*.txt, format in trace.inc) and prints, for
every bot, the giveaways the blind reviewers keep naming as numbers per minute of the bot's own play, so that runs,
builds and the two halves of a split match can be compared bot by bot:

  from the log (every run has it):
    hits        hits taken a minute alive                       ("<bot> is hit (health ...)")
    hitsquiet   of those, hits while its brain was not shooting (the hit line's last word)
    stops4      stops of 4 s or more although sent somewhere    ("<bot> has stood at (...) for N s ...")
    stoods      seconds stood although sent somewhere, a minute
    wedged      wedges, put-backs, give-ups and dead ends       (the stuck ladder's lines)
    deaths      deaths a minute alive
    answer      share of "hit N s ago" lines (N <= 1.5) where the bot was shooting back
    kills       kills a minute alive, from the game's own scoreboard ("bridge: slot N: ... kills K deaths D ...")
    won         the share of its fights to the death that it won: kills / (kills + deaths) on that scoreboard, over
                every match of the run; left empty under 4 such fights. This is the ruler for "do they play better":
                the others count giveaways, and a bot can lose every one of them by keeping out of fights. In a split
                match one arm's kills are the other arm's deaths, which is what an A/B test of the arms should read.
  from the trace (runs with the lab word "trace"):
    still4      stops of 4 s or more under 0.3 m/s while alive and not down, a minute
    slowaim     seconds a minute at 0.5 to 1.6 m/s with the line to its target not clear (the "metronome walk")
    quiet       share of samples with its target's line clear and no shot in the second around them
    stillhit    hits taken while it had stood still for the 0.5 s before, a minute
    reply       median seconds from a first hit (none in the 5 s before) to its next shot, 5 s at most
    coldreply   of its cold first hits (no hit in the 5 s and no shot of its own in the 2 s before), the share it fired
                back at within 5 s (lab r575c/r576c 50-55%; the stand-in, with bodies that turn as asked, 90%)
    coldoff     at those hits, how far its body faced off its target, median degrees over the 2 s after (lab: the
                quiet ones 34-58, the ones that fire back 3-5; its gun fires only within 30)
    crouch, cover, dives, rolls   a minute

Arms of a split match (lab words "<word>-a" to "<word>-f", lab.h LabSplitOn): every row says which arm of each split
test the bot played ("longhold=on": the word acted on it), so tools/ab.py can compare the arms inside one run.

Usage:  scorecard.py <run folder or log>... [--trace <trace file>] [--run <name>] [--ledger <file>]
        scorecard.py --selftest
"""
from __future__ import annotations

import argparse
import csv
import io
import math
import os
import re
import sys
from dataclasses import dataclass, field

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import trace_score  # noqa: E402  (the trace parser)

STAMP = re.compile(r"^\[\s*(\d+\.\d+)\] (.*)$")
# (A bot is in from its first of these: brought in, or the status line of a bot still joining.)
JOIN = re.compile(r"^squad: (\w[\w' -]*?)(?: is bot \d+ of \d+, in player slot (\d+)| \(slot (\d+)\) joining)")
HIT = re.compile(r"^squad: hitlog: (\w[\w' -]*?) is hit \(health (-?\d+)\): by slot (-?\d+); its target (-?\d+) \(([^)]*)\), (.*)$")
ANSWER = re.compile(r"^squad: hitlog: (\w[\w' -]*?), hit (\d+\.\d) s ago by slot (-?\d+), takes slot (-?\d+) \(([^,]*), (\d+) m\) while ([^;]*)")
STOOD = re.compile(r"^squad: (\w[\w' -]*?) has stood at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) for (\d+\.\d) s although sent somewhere")
DOWN = re.compile(r"^squad: (\w[\w' -]*?) is down after (\d+) s \(life (\d+)\)")
BACK = re.compile(r"^squad: (\w[\w' -]*?) is back after")
STUCK = re.compile(r"^squad: (\w[\w' -]*?) (?:is wedged at|gives up the|was stopped \d+ times within .*a dead end|is put back)")
BUILD = re.compile(r"^logic: build of (.*)$")
BOARD = re.compile(r"^bridge: slot \d+: active 1 .*? kills (\d+) deaths (\d+) .*? name '([^']*)'")
ARMS = re.compile(r"^lab: split arms of (\w[\w' -]*?) \(slot (\d+)\): (\S+)")
FILM = re.compile(r"spectate: film (L(\d+)_\d+)")
ARM_WORD = re.compile(r"(?<![\w-])([a-z0-9]+)-([a-f])(?![\w-])")
DUD_SIGNS = ("the session cannot be read",)
STOP_LONG_S = 4.0
STOP_JOIN_M = 1.0           # "has stood" lines this close together, in place and in time, are one stop
STOP_JOIN_S = 3.0
ANSWER_WITHIN_S = 1.5
WON_FEWEST = 4              # kills + deaths on the scoreboard below this: too few fights to say who won them
MATCH_SHORTEST_S = 420.0    # a run whose match lasted less is a dud (front event, session lost)


@dataclass
class Bot:
    name: str
    slot: int = -1
    arm: str = ""               # "<word>=on|off;..." per split word of the run, "" outside a split match
    alive_min: float = 0.0
    deaths: int = 0
    kills: int = 0              # from the game's scoreboard, every match of the run
    lost: int = 0               # ... and its deaths there (deaths above counts the log's "is down" lines)
    hits: int = 0
    hits_quiet: int = 0
    answers: int = 0
    answers_firing: int = 0
    stops: list = field(default_factory=list)   # [ [x, y, t_last, longest_s] ]
    stuck: int = 0
    joined_at: float = 0.0
    down_since: float = -1.0
    dead_s: float = 0.0
    trace: dict = field(default_factory=dict)


@dataclass
class Run:
    name: str = ""
    build: str = ""
    words: str = ""
    level: str = ""
    film: str = ""
    start: float = 0.0
    end: float = 0.0
    faults: int = 0
    dud: str = ""
    bots: dict = field(default_factory=dict)   # name -> Bot
    logged_arms: dict = field(default_factory=dict)  # slot -> "<word>=on|off;..." as the logic library logged it
    board: dict = field(default_factory=dict)  # bot name -> [kills, deaths of matches over; kills, deaths of the one under way]


def split_on(letter: int, slot: int) -> bool:
    """The logic library's LabSplitOn (lab.h): whether split word letter 0..5 ('a'..'f') acts on the bot in `slot`.
    a/b split by bit 0 of the slot, c/d by bit 1, e/f by bit 2; 7 bots: a = 1 3 5 7, c = 2 3 6 7, e = 4 5 6 7."""
    return slot > 0 and 0 <= letter < 6 and (((slot >> (letter // 2)) & 1) != 0) == (letter % 2 == 0)


def split_words(words: str):
    """The split words of a launch line, letters joined per word: {word: [letter, ...]}, e.g. "longhold-a" ->
    {"longhold": [0]}."""
    out = {}
    for w, letter in ARM_WORD.findall(words):
        out.setdefault(w, []).append("abcdef".index(letter))
    return out


def arms_of(slot: int, splits) -> str:
    """Which arm of each split test the bot in `slot` played: "longhold=on;nearfire=off" ("on": the lab word acted
    on it, so it played the old way that word brings back). The logic library's LabLogArms line says the same."""
    return ";".join(f"{w}={'on' if any(split_on(l, slot) for l in letters) else 'off'}" for w, letters in splits.items())


def arm_parts(arm: str) -> dict:
    """An arm column ("longhold=on;nearfire=off") as {word: "on"|"off"}."""
    return dict(part.split("=", 1) for part in arm.split(";") if "=" in part)


def read_log(lines, name: str = "", words: str = "") -> Run:
    run = Run(name=name, words=words)
    last_t = 0.0
    for raw in lines:
        m = STAMP.match(raw.rstrip("\r\n"))
        if not m:
            continue
        t, text = float(m.group(1)), m.group(2)
        last_t = t
        if "FAULT" in text:
            run.faults += 1
        if any(s in text for s in DUD_SIGNS) and not run.dud:
            run.dud = f"session lost at {t:.0f} s"
        if not text.startswith("squad: "):
            b = BUILD.match(text)
            if b and not run.build:
                run.build = b.group(1).strip()
            arms = ARMS.match(text)
            if arms:
                run.logged_arms[int(arms.group(2))] = arms.group(3)
            board = BOARD.match(text)
            if board:
                kills, deaths = int(board.group(1)), int(board.group(2))
                tally = run.board.setdefault(board.group(3), [0, 0, 0, 0])  # (by name: a slot can change hands)
                if kills < tally[2] or deaths < tally[3]:  # (the scoreboard fell: the next match of the run began)
                    tally[0], tally[1] = tally[0] + tally[2], tally[1] + tally[3]
                tally[2], tally[3] = kills, deaths
            continue
        if not run.film:
            f = FILM.search(text)
            if f:
                run.film, run.level = f.group(1), f.group(2)
        j = JOIN.match(text)
        if j:
            bot = run.bots.setdefault(j.group(1), Bot(name=j.group(1)))
            if bot.slot < 0:
                bot.slot, bot.joined_at = int(j.group(2) or j.group(3)), t
            if not run.start:
                run.start = t
            continue
        h = HIT.match(text)
        if h and h.group(1) in run.bots:
            bot = run.bots[h.group(1)]
            bot.hits += 1
            if not h.group(6).startswith("shooting"):
                bot.hits_quiet += 1
            continue
        a = ANSWER.match(text)
        if a and a.group(1) in run.bots and float(a.group(2)) <= ANSWER_WITHIN_S:
            bot = run.bots[a.group(1)]
            bot.answers += 1
            if a.group(7).startswith("shooting"):
                bot.answers_firing += 1
            continue
        s = STOOD.match(text)
        if s and s.group(1) in run.bots:
            bot = run.bots[s.group(1)]
            x, y, secs = float(s.group(2)), float(s.group(3)), float(s.group(5))
            last = bot.stops[-1] if bot.stops else None
            if last and math.hypot(x - last[0], y - last[1]) <= STOP_JOIN_M and t - last[2] <= STOP_JOIN_S + secs:
                last[2], last[3] = t, max(last[3], secs)
            else:
                bot.stops.append([x, y, t, secs])
            continue
        d = DOWN.match(text)
        if d and d.group(1) in run.bots:
            bot = run.bots[d.group(1)]
            bot.deaths += 1
            bot.down_since = t
            continue
        b = BACK.match(text)
        if b and b.group(1) in run.bots:
            bot = run.bots[b.group(1)]
            if bot.down_since >= 0:
                bot.dead_s += t - bot.down_since
                bot.down_since = -1.0
            continue
        k = STUCK.match(text)
        if k and k.group(1) in run.bots:
            run.bots[k.group(1)].stuck += 1
    run.end = last_t
    splits = split_words(words)
    for bot in run.bots.values():
        if bot.down_since >= 0:
            bot.dead_s += run.end - bot.down_since
        bot.alive_min = max(0.01, (run.end - bot.joined_at - bot.dead_s) / 60.0)
        # (The arms the logic library logged win: they are what it applied. The rule is for logs from before that line.)
        bot.arm = run.logged_arms.get(bot.slot) or arms_of(bot.slot, splits)
        tally = run.board.get(bot.name)
        if tally:
            bot.kills, bot.lost = tally[0] + tally[2], tally[1] + tally[3]
    if not run.dud and run.start and run.end - run.start < MATCH_SHORTEST_S:
        run.dud = f"match only {run.end - run.start:.0f} s"
    if not run.start:
        run.dud = run.dud or "no match"
    return run


def read_trace(path: str, run: Run) -> None:
    """Adds the trace's motion and fire numbers to the run's bots (matched by slot)."""
    with open(path, encoding="utf-8", errors="replace") as f:
        tr = trace_score.parse(f)
    by_slot = {b.slot: b for b in run.bots.values()}
    for slot, samples in tr.samples.items():
        if slot == 0 or not samples:
            continue
        bot = by_slot.get(slot)
        if bot is None:
            continue
        bot.trace = trace_numbers(samples, tr.samples)


COLD_QUIET_S = 2.0      # no shot of its own this long before a first hit: the hit found it not fighting
COLD_FACE_S = 2.0       # its facing is read over this long after the hit


def facing_off(s, foe) -> float:
    """How far the body of sample `s` faces off the place of sample `foe`, in degrees (0 to 180)."""
    want = math.degrees(math.atan2(-(foe.x - s.x), foe.y - s.y)) % 360.0
    return abs((s.heading - want + 180.0) % 360.0 - 180.0)


def cold_hits(samples, others, hits) -> tuple:
    """coldreply and coldoff (see the module text) from a bot's samples and the indexes of its cold first hits."""
    if not hits:
        return "", ""
    shots_t = [s.t for s in samples if s.shots > 0]
    replied, offs = 0, []
    for i in hits:
        t = samples[i].t
        replied += any(t < x <= t + trace_score.REACTION_LIMIT_S for x in shots_t)
        seen = []
        for s in samples[i:]:
            if s.t > t + COLD_FACE_S:
                break
            foe = trace_score.at_time(others.get(s.target, []), s.t) if s.target >= 0 and s.health > 0 else None
            if foe is not None and foe is not s:
                seen.append(facing_off(s, foe))
        if seen:
            offs.append(sorted(seen)[len(seen) // 2])
    return round(replied / len(hits), 3), (round(sorted(offs)[len(offs) // 2], 1) if offs else "")


def trace_numbers(samples, others=None) -> dict:
    """One bot's numbers from its trace samples (trace_score's Sample, speed already worked out), in one pass; `others`
    (slot -> samples, the whole trace) for where its target was."""
    alive_s = slowaim_s = 0.0
    still4 = stillhit = in_sight = quiet = 0
    replies = []
    last_hit_t = -1e9
    waiting_reply = None
    prev = None
    still_since = None
    # (Fire is read from the shots count, not the SHOOTING flag: the plugin's own bullets set no flag.)
    shots_t = [s.t for s in samples if s.shots > 0]
    si = 0
    cold = []    # indexes of its cold first hits
    last_shot = -1e9

    def end_still(t):
        nonlocal still4, still_since
        if still_since is not None and t - still_since >= STOP_LONG_S:
            still4 += 1
        still_since = None

    for idx, s in enumerate(samples):
        down = s.flags & (trace_score.DOWN | trace_score.RAGDOLL | trace_score.GETTING_UP) or s.health <= 0
        if down:
            end_still(prev.t if prev else s.t)
        elif prev is not None and s.joined:
            dt = s.t - prev.t
            alive_s += dt
            if s.speed < trace_score.STILL_SPEED:
                still_since = prev.t if still_since is None else still_since
            else:
                end_still(prev.t)
            if 0.5 <= s.speed <= 1.6 and s.lof != 1:
                slowaim_s += dt
            if 0 < s.health < prev.health:  # a hit (a respawn goes up, not down)
                if still_since is not None and s.t - still_since >= 0.5:
                    stillhit += 1
                if s.t - last_hit_t > 5.0 and waiting_reply is None:
                    waiting_reply = s.t
                if s.t - last_hit_t > 5.0 and s.t - last_shot > COLD_QUIET_S:
                    cold.append(idx)
                last_hit_t = s.t
        if waiting_reply is not None and (s.shots > 0 or s.t - waiting_reply > trace_score.REACTION_LIMIT_S):
            replies.append(min(trace_score.REACTION_LIMIT_S, s.t - waiting_reply))
            waiting_reply = None
        if s.target >= 0 and s.lof == 1 and not down:
            in_sight += 1
            while si < len(shots_t) and shots_t[si] < s.t - trace_score.FIRE_WINDOW_S:
                si += 1
            if not (si < len(shots_t) and shots_t[si] <= s.t + trace_score.FIRE_WINDOW_S):
                quiet += 1
        if s.shots > 0:
            last_shot = s.t
        prev = s
    per_min = 60.0 / alive_s if alive_s > 0 else 0.0
    coldreply, coldoff = cold_hits(samples, others or {}, cold)
    out = {
        "still4": round(still4 * per_min, 3),
        "slowaim": round(slowaim_s * per_min, 2),
        "quiet": round(quiet / in_sight, 3) if in_sight else "",
        "stillhit": round(stillhit * per_min, 3),
        "reply": trace_score.median_or_none(replies) if replies else "",
        "coldreply": coldreply,
        "coldoff": coldoff,
    }
    for name, flag in (("crouch", trace_score.DUCKING), ("cover", trace_score.COVER), ("dives", trace_score.DIVING), ("rolls", trace_score.ROLLING)):
        out[name] = round(trace_score.rises(samples, flag) * per_min, 3)
    return out


# Every ruler once, with its good direction: -1 lower is better, +1 higher is better, 0 not judged (tools/ab.py).
# "score" is a reviewer's 1 to 10 for one player (tools/review_kit.py's ledger), pooled by ab.py like the rest.
RULERS = {
    "hits": -1, "hitsquiet": -1, "stops4": -1, "stoods": -1, "wedged": -1, "deaths": -1, "answer": +1,
    "still4": -1, "slowaim": -1, "quiet": -1, "stillhit": -1, "reply": -1, "coldreply": +1, "coldoff": -1, "crouch": 0, "cover": +1, "dives": 0, "rolls": 0,
    "score": +1, "kills": +1, "won": +1,
}
LOG_FIELDS = ["hits", "hitsquiet", "stops4", "stoods", "wedged", "deaths", "answer", "kills", "won"]
TRACE_FIELDS = ["still4", "slowaim", "quiet", "stillhit", "reply", "coldreply", "coldoff", "crouch", "cover", "dives", "rolls"]
COLUMNS = ["run", "build", "level", "dud", "faults", "bot", "slot", "arm", "alive_min"] + LOG_FIELDS + TRACE_FIELDS


def rows(run: Run):
    for bot in sorted(run.bots.values(), key=lambda b: b.slot):
        m = bot.alive_min
        row = {
            "run": run.name, "build": run.build, "level": run.level, "dud": run.dud, "faults": run.faults, "bot": bot.name,
            "slot": bot.slot, "arm": bot.arm, "alive_min": round(m, 2),
            "hits": round(bot.hits / m, 3),
            "hitsquiet": round(bot.hits_quiet / m, 3),
            "stops4": round(sum(1 for s in bot.stops if s[3] >= STOP_LONG_S) / m, 3),
            "stoods": round(sum(s[3] for s in bot.stops) / m, 2),
            "wedged": round(bot.stuck / m, 3),
            "deaths": round(bot.deaths / m, 3),
            "answer": round(bot.answers_firing / bot.answers, 3) if bot.answers else "",
            "kills": round(bot.kills / m, 3) if bot.kills + bot.lost else "",
            "won": round(bot.kills / (bot.kills + bot.lost), 3) if bot.kills + bot.lost >= WON_FEWEST else "",
        }
        for k in TRACE_FIELDS:
            row[k] = bot.trace.get(k, "")
        yield row


def launch_words(folder: str) -> str:
    request = os.path.join(folder, "request.txt")
    if os.path.isfile(request):
        with open(request, encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("launch "):
                    return line.strip()
    return ""


def log_path(path: str) -> str:
    return os.path.join(path, "MP3Kex.full.log") if os.path.isdir(path) else path


def read_run(path: str, name: str = "") -> Run:
    """A run folder (results\\<run>) or a plugin log, read: the log with the run's launch words."""
    folder = path if os.path.isdir(path) else os.path.dirname(path)
    with open(log_path(path), encoding="utf-8", errors="replace") as f:
        return read_log(f, name=name or os.path.basename(os.path.normpath(folder)), words=launch_words(folder))


def score(path: str, trace: str = "", name: str = "") -> Run:
    folder = path if os.path.isdir(path) else os.path.dirname(path)
    run = read_run(path, name)
    if not trace and os.path.isdir(folder):
        found = sorted(p for p in os.listdir(folder) if p.startswith("trace-") and p.endswith(".txt"))
        trace = os.path.join(folder, found[-1]) if found else ""
    if trace:
        read_trace(trace, run)
    return run


def write_rows(runs, out, header=True):
    w = csv.DictWriter(out, fieldnames=COLUMNS)
    if header:
        w.writeheader()
    for run in runs:
        for row in rows(run):
            w.writerow(row)


SELFTEST_LOG = """[     0.672] logic: build of Dec 12 2026 12:11:19
[   173.641] squad: Rook (slot 1) joining, health 200, at (16.3, 14.7, -0.0), speed 0.0, 2 m from the human, target slot -1, 0 m, blocked
[   173.641] squad: Vega (slot 2) joining, health 200, at (15.2, 17.2, -0.0), speed 0.0, 3 m from the human, target slot -1, 0 m, blocked
[   184.484] squad: spectate: film L40_55853, a picture every 250 ms and a match line every 250 ms
[   187.891] squad: Rook has stood at (4.6, -11.5, -0.7) for 1.0 s although sent somewhere
[   190.641] squad: Rook has stood at (4.6, -11.6, -0.7) for 4.8 s although sent somewhere
[   195.734] squad: hitlog: Vega is hit (health 219): by slot 4; its target 4 (in sight), shooting
[   196.000] squad: hitlog: Vega, hit 0.0 s ago by slot 4, takes slot 4 (in sight, 14 m) while shooting
[   197.000] squad: hitlog: Rook is hit (health 150): by slot 4; its target 2 (not in sight), following a learned route
[   198.000] squad: hitlog: Rook, hit 1.0 s ago by slot 4, takes slot 4 (in sight, 11 m) while following a learned route
[   204.672] squad: Rook is down after 31 s (life 1)
[   214.672] squad: Rook is back after 10 s (life 2)
[   300.000] squad: Rook is wedged at (-7.4, 32.9, 0.4) and is set on the walk map point 1.6 m away
[   500.000] bridge: slot 1: active 1 alive 1 join-state 0 respawn-state 0 stream-state 0 team -1 kills 3 deaths 1 spawn point 0x4B2 events died 0x2C000018 respawn 0x2C00001D stream 0x2C00001A name 'Rook'
[   500.000] bridge: slot 2: active 1 alive 1 join-state 0 respawn-state 0 stream-state 0 team -1 kills 1 deaths 3 spawn point 0x4B2 events died 0x2C000018 respawn 0x2C00001D stream 0x2C00001A name 'Vega'
[   600.000] bridge: slot 1: active 1 alive 1 join-state 0 respawn-state 0 stream-state 0 team -1 kills 6 deaths 2 spawn point 0x4B2 events died 0x2C000018 respawn 0x2C00001D stream 0x2C00001A name 'Rook'
[   600.000] bridge: slot 2: active 1 alive 1 join-state 0 respawn-state 0 stream-state 0 team -1 kills 2 deaths 6 spawn point 0x4B2 events died 0x2C000018 respawn 0x2C00001D stream 0x2C00001A name 'Vega'
[   700.000] bridge: slot 1: active 1 alive 1 join-state 0 respawn-state 0 stream-state 0 team -1 kills 1 deaths 0 spawn point 0x4B2 events died 0x2C000018 respawn 0x2C00001D stream 0x2C00001A name 'Rook'
[   700.000] bridge: slot 2: active 1 alive 1 join-state 0 respawn-state 0 stream-state 0 team -1 kills 0 deaths 1 spawn point 0x4B2 events died 0x2C000018 respawn 0x2C00001D stream 0x2C00001A name 'Vega'
[   773.641] squad: Vega shoots at the player in slot 4 (26 m away, line of fire clear; seen)
"""


def selftest() -> int:
    run = read_log(io.StringIO(SELFTEST_LOG), name="r568c", words="launch 12 bots7 longhold-a hitlog")
    rook, vega = run.bots["Rook"], run.bots["Vega"]
    checks = [
        (run.build == "Dec 12 2026 12:11:19", "build"),
        (run.level == "40" and run.film == "L40_55853", "film and level"),
        (len(rook.stops) == 1 and math.isclose(rook.stops[0][3], 4.8), "one stop of 4.8 s"),
        (rook.deaths == 1 and abs(rook.dead_s - 10.0) < 0.01, "a death of 10 s"),
        (rook.hits == 1 and rook.hits_quiet == 1 and vega.hits == 1 and vega.hits_quiet == 0, "hits"),
        (vega.answers == 1 and vega.answers_firing == 1 and rook.answers == 1 and rook.answers_firing == 0, "answers"),
        (rook.stuck == 1, "stuck"),
        (abs(rook.alive_min - (10.0 - 10.0 / 60)) < 0.01, "minutes alive"),
        (rook.arm == "longhold=on" and vega.arm == "longhold=off", "arms: -a acts on odd slots"),
        ([s for s in range(1, 8) if split_on(0, s)] == [1, 3, 5, 7], "a = 1 3 5 7"),
        ([s for s in range(1, 8) if split_on(1, s)] == [2, 4, 6], "b = 2 4 6"),
        ([s for s in range(1, 8) if split_on(2, s)] == [2, 3, 6, 7], "c = 2 3 6 7"),
        ([s for s in range(1, 8) if split_on(4, s)] == [4, 5, 6, 7], "e = 4 5 6 7"),
        (arms_of(3, split_words("bots7 longhold-a nearfire-d x-1")) == "longhold=on;nearfire=off", "two split words"),
        (arms_of(2, split_words("w-a w-c")) == "w=on", "one word, two letters"),
        (read_log(io.StringIO(SELFTEST_LOG + "[   174.000] lab: split arms of Rook (slot 1): longhold=off\n"), name="r1",
                  words="longhold-a").bots["Rook"].arm == "longhold=off", "the logged arms win"),
        (not run.dud, "a full run is no dud"),
        ((rook.kills, rook.lost, vega.kills, vega.lost) == (7, 2, 2, 7), "the scoreboard over two matches of one run"),
        (all(math.isclose(r["won"], w) for r, w in zip(rows(run), (0.778, 0.222))), "fights won"),
        (math.isclose(next(rows(read_log(io.StringIO(SELFTEST_LOG.split("[   600")[0]), name="y")))["won"], 0.75), "fights won, one match"),
        (next(rows(read_log(io.StringIO(SELFTEST_LOG.split("[   500")[0]), name="z")))["won"] == "", "no scoreboard: no number"),
        (read_log(io.StringIO(SELFTEST_LOG.split("[   300")[0]), name="x").dud.startswith("match only"), "short run is a dud"),
    ]
    out = io.StringIO()
    write_rows([run], out)
    checks.append((out.getvalue().count("\n") == 3, "csv rows"))
    # Cold first hits: slot 1 is hit at 2 s facing south with its target (slot 2) due north, and never fires back;
    # slot 2 is hit at 2 s facing slot 1 and fires 0.5 s later.
    def walk(slot, heading, target, shot_at):
        out = []
        for k in range(60):
            t = k * 0.1
            out.append(trace_score.Sample(t=t, x=0.0, y=0.0 if slot == 1 else 20.0, z=0.0, heading=heading, health=300 if t < 2.0 else 250,
                                          flags=0, target=target, doing=6, sees=-1, shots=1 if abs(t - shot_at) < 0.05 else 0, lof=1,
                                          joined=k > 0))
        return out
    both = {1: walk(1, 180.0, 2, -1.0), 2: walk(2, 180.0, 1, 2.5)}
    one, two = trace_numbers(both[1], both), trace_numbers(both[2], both)
    checks.append((math.isclose(one["coldreply"], 0.0, abs_tol=1e-9) and math.isclose(one["coldoff"], 180.0), "a cold hit facing away, no reply"))
    checks.append((math.isclose(two["coldreply"], 1.0) and math.isclose(two["coldoff"], 0.0, abs_tol=1e-9), "a cold hit facing them, a reply"))
    failed = [what for ok, what in checks if not ok]
    if failed:
        print("scorecard selftest FAILED: " + ", ".join(failed))
        return 1
    print(f"scorecard selftest: {len(checks)} checks passed")
    return 0


def main(argv) -> int:
    if "--selftest" in argv:
        return selftest()
    parser = argparse.ArgumentParser(description="One scorecard row per bot per lab run.")
    parser.add_argument("paths", nargs="+", help="run folders (results\\<run>) or plugin logs")
    parser.add_argument("--trace", default="", help="the run's trace file (one run only)")
    parser.add_argument("--run", default="", help="the run's name (one run only)")
    parser.add_argument("--ledger", default="", help="add the rows to this CSV file instead of printing them")
    args = parser.parse_args(argv[1:])
    one = len(args.paths) == 1
    runs = []
    for p in args.paths:
        if not os.path.isfile(log_path(p)):
            print(f"scorecard: no log in {p}", file=sys.stderr)
            continue
        runs.append(score(p, args.trace if one else "", args.run if one else ""))
    if args.ledger:
        # (A ledger is a CSV file: the path is taken as a whole, and no other kind of file is written.)
        args.ledger = os.path.realpath(args.ledger)
        if not args.ledger.endswith(".csv"):
            print(f"scorecard: a ledger is a .csv file, not {args.ledger}", file=sys.stderr)
            return 2
        fresh = not os.path.exists(args.ledger)
        if not fresh:
            with open(args.ledger, encoding="utf-8") as f:
                if f.readline().strip().split(",") != COLUMNS:
                    print(f"scorecard: {args.ledger} has other columns than this scorecard writes; start a new ledger "
                          "(every run can be scored again from its folder)", file=sys.stderr)
                    return 2
        with open(args.ledger, "a", newline="", encoding="utf-8") as f:
            write_rows(runs, f, header=fresh)
    else:
        write_rows(runs, sys.stdout)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
