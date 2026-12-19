#!/usr/bin/env python3
"""Max Payne 3 KEX: keep, drop or more runs, for a lab A/B test (the faster test loop, part 3).

Reads the ledger tools/scorecard.py writes (one row per bot per run) and compares the two arms of one test. Two kinds
of test are read:

  split   one match carries both arms: the lab word "<word>-a" (to "-f") made half of the bots play the old way
          ("<word>=on" in the row's arm column). The arms are compared inside each run, so whatever made one match
          rougher than another (the fights, the human's place, the map's mood) is the same for both.
  pair    the old way: runs with the word against runs without it (--old <runs> --new <runs>).

For each ruler it prints the difference new minus old (the new way is the arm WITHOUT the word), its 90% range, and a
word: "better" or "worse" when the range leaves zero on that side, "same" otherwise. The summary line says KEEP when a
ruler the test is about (--about, default all) is better and none is worse, DROP when the about-rulers' ranges rule
out a gain of --least (default 10%), else MORE RUNS, with the number of runs the present spread asks for.

Bots differ by slot (a bot's skill and style go with its slot: in 199 matches with nothing split, slot 3 won 62% of
its fights to the death and slot 2 40%), so a split test is read per side, the slots the word acted on, and needs both
sides: runs with "<word>-a" and runs with "<word>-b". With one side only the answer is MORE RUNS, whatever the numbers.
"won" (fights won, from the game's scoreboard) is the ruler for "do they play better"; at the spread of the lab's
matches a 5-point change in it takes about 15 matches to see.

A word that switches the NEW way on (hard, calm, ...) instead of bringing the old way back: add --adds.

Usage:  ab.py <ledger.csv> --word <word> [--adds] [--about won,stoods] [--least 0.1]
        ab.py <ledger.csv> --old r540c,r542c --new r541c,r543c [--about ...]
        ab.py --selftest
"""
from __future__ import annotations

import argparse
import csv
import io
import math
import os
import random
import statistics
import sys
from statistics import NormalDist

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scorecard import RULERS, arm_parts  # noqa: E402  (every ruler and its good direction, defined once)

Z90 = 1.645
# Student's t for a 90% two-sided range by degrees of freedom: with 2 runs the range is 3.8 times the normal one, so a
# verdict on a few runs or a few bots must not use Z90 (two runs' spread alone once looked like a decision).
T90 = {1: 6.314, 2: 2.920, 3: 2.353, 4: 2.132, 5: 2.015, 6: 1.943, 7: 1.895, 8: 1.860, 9: 1.833, 10: 1.812, 12: 1.782,
       15: 1.753, 20: 1.725, 30: 1.697, 60: 1.671}


def t90(df: float) -> float:
    """Student's t quantile for a 90% two-sided range (between table rows: straight in 1/df)."""
    if not math.isfinite(df) or df > 60:
        return Z90
    df = max(1.0, df)
    keys = sorted(T90)
    for lo, hi in zip(keys, keys[1:]):
        if lo <= df <= hi:
            w = (1 / df - 1 / lo) / (1 / hi - 1 / lo)
            return T90[lo] + w * (T90[hi] - T90[lo])
    return T90[keys[-1]]


def number(text):
    try:
        return float(text)
    except (TypeError, ValueError):
        return None


def arm_word(row, word):
    return arm_parts(row.get("arm") or "").get(word)


def by_run(rows):
    """{run: [rows]} without the duds, read once."""
    out = {}
    for r in rows:
        if not r.get("dud"):
            out.setdefault(r["run"], []).append(r)
    return out


def values(rows, ruler):
    return [x for x in (number(r.get(ruler)) for r in rows) if x is not None]


def sides_of(runs, word):
    """{side: its other side} over the runs of a split test, a side being the slots the word acted on in a run, e.g.
    (1, 3, 5, 7), and its other side the slots it did not act on there. Empty when the rows carry no slots."""
    out = {}
    for rows in runs.values():
        try:
            on = tuple(sorted({int(r["slot"]) for r in rows if arm_word(r, word) == "on"}))
            off = tuple(sorted({int(r["slot"]) for r in rows if arm_word(r, word) == "off"}))
        except (KeyError, TypeError, ValueError):
            return {}
        if on and off:
            out[on] = off
    return out


def split_estimate(runs, word, ruler, adds=False):
    """New minus old inside each run, joined over the runs: the difference, its 90% half range and the old arm's mean.
    The new way is the arm the word did NOT act on, unless `adds` (the word switches the new way on). The runs are
    joined per side first (the slots the word acted on), and the estimate is the mean of the sides' means: with both
    sides run, what the slots themselves bring cancels instead of counting as the word's effect. With 2+ runs the
    range comes from the spread of the runs' differences (inside each side when every side has 2+); with one run, from
    the bots'."""
    sides, old_all, new_all = {}, [], []
    for rows in runs.values():
        on = values([r for r in rows if arm_word(r, word) == "on"], ruler)
        off = values([r for r in rows if arm_word(r, word) == "off"], ruler)
        if on and off:
            old, new = (off, on) if adds else (on, off)
            side = tuple(sorted({str(r.get("slot", "")) for r in rows if arm_word(r, word) == "on"}))
            sides.setdefault(side, []).append(statistics.mean(new) - statistics.mean(old))
            old_all += old
            new_all += new
    diffs = [d for ds in sides.values() for d in ds]
    if not diffs:
        return None
    base = statistics.mean(old_all)
    mean = statistics.mean(statistics.mean(ds) for ds in sides.values())
    if len(sides) >= 2 and all(len(ds) >= 2 for ds in sides.values()):
        spread = sum(statistics.variance(ds) / len(ds) for ds in sides.values()) / len(sides) ** 2
        return mean, t90(sum(len(ds) - 1 for ds in sides.values())) * math.sqrt(spread), base, len(diffs)
    if len(diffs) >= 2:
        return mean, t90(len(diffs) - 1) * statistics.stdev(diffs) / math.sqrt(len(diffs)), base, len(diffs)
    if len(old_all) >= 2 and len(new_all) >= 2:
        va, vb = statistics.variance(old_all) / len(old_all), statistics.variance(new_all) / len(new_all)
        df = (va + vb) ** 2 / (va ** 2 / (len(old_all) - 1) + vb ** 2 / (len(new_all) - 1)) if va + vb > 0 else math.inf  # (Welch)
        return diffs[0], t90(df) * math.sqrt(va + vb), base, 1
    return diffs[0], math.inf, base, 1


def pair_estimate(runs, old, new, ruler):
    """The old way: the mean over each run's bots, old runs against new runs."""
    a = [statistics.mean(v) for v in (values(runs.get(n, []), ruler) for n in old) if v]
    b = [statistics.mean(v) for v in (values(runs.get(n, []), ruler) for n in new) if v]
    if not a or not b:
        return None
    parts = [statistics.variance(x) / len(x) if len(x) > 1 else math.inf for x in (a, b)]
    spread = sum(parts)
    df = spread ** 2 / sum(v ** 2 / (len(x) - 1) for v, x in zip(parts, (a, b))) if math.isfinite(spread) and spread > 0 else math.inf
    return statistics.mean(b) - statistics.mean(a), t90(df) * math.sqrt(spread), statistics.mean(a), min(len(a), len(b))


def report(rows, word="", old=(), new=(), about=None, least=0.10, out=sys.stdout, adds=False):
    runs = by_run(rows)
    sides = sides_of(runs, word) if word else {}
    # (Sides whose other side never ran. A bot that joined late or left can make a side one slot short, so a side
    # counts as run when another run's word acted on no slot of it.)
    lone = [side for side in sides if not any(set(side).isdisjoint(other) for other in sides)]
    judged = [r for r, way in RULERS.items() if way]
    about = about or judged
    lines, gains, needs = [], {}, []
    for ruler, way in RULERS.items():
        e = split_estimate(runs, word, ruler, adds) if word else pair_estimate(runs, old, new, ruler)
        if e is None:
            continue
        d, half, base, n = e
        # gain: how much better the new way is, in the ruler's good direction
        gain = d * way
        verdict = "-" if not way else "better" if gain - half > 0 else "worse" if gain + half < 0 else "same"
        gains[ruler] = (verdict, gain, half, base)
        rel = f"{100 * d / base:+.0f}%" if base else "  -"
        rng = f"+-{half:.3f}" if math.isfinite(half) else "+-?"
        lines.append(f"  {ruler:10} old {base:8.3f}  new-old {d:+8.3f} {rng:>9} ({rel:>5})  {verdict}")
        if ruler in about and way and math.isfinite(half) and half > 0 and base:
            # runs for a 90% range of +-least*base at today's spread
            needs.append(math.ceil(n * (half / (least * abs(base))) ** 2))
    if word:
        kind, count = f"split test {word}", sum(1 for rs in runs.values() if any(arm_word(r, word) for r in rs))
    else:
        kind, count = f"run pairs old {','.join(old)} / new {','.join(new)}", len([n for n in (*old, *new) if n in runs])
    print(f"{kind}: {count} run(s)", file=out)
    for line in lines:
        print(line, file=out)
    # (The verdict reads several rulers at once. Each range is widened so that the chance of any one of them leaving
    # zero by luck stays 10% (Bonferroni): one split run read on 12 rulers at 90% each "found" a worse one most times.)
    def wide(r, k):
        _, gain, half, _ = gains[r]
        half *= NormalDist().inv_cdf(1 - 0.05 / k) / Z90
        return "better" if gain - half > 0 else "worse" if gain + half < 0 else "same"
    seen = [r for r in about if r in gains and RULERS[r]]
    guard = [r for r in gains if RULERS[r]]
    better = [r for r in seen if wide(r, len(seen)) == "better"]
    worse = [r for r in guard if wide(r, len(guard)) == "worse"]
    no_gain = seen and all(math.isfinite(gains[r][2]) and gains[r][1] + gains[r][2] < least * abs(gains[r][3]) for r in seen)
    if lone:
        slots = " ".join(str(x) for x in lone[0])
        verdict = (f"MORE RUNS: the word acted on slots {slots} and never on the others. Bots differ by slot, so run the "
                   "swapped letter too (-a with -b, -c with -d, -e with -f), as many runs of each")
    elif better and not worse:
        verdict = f"KEEP: better on {', '.join(better)}"
    elif worse and not better:
        verdict = f"DROP: worse on {', '.join(worse)}"
    elif no_gain:
        verdict = f"DROP: a gain of {100 * least:.0f}% or more is ruled out on {', '.join(seen)}"
    else:
        verdict = f"MORE RUNS: about {max(needs) if needs else '?'} run(s) in all to see a {100 * least:.0f}% change" + (
            f" (better on {', '.join(better)}, worse on {', '.join(worse)})" if better or worse else "")
    print(verdict, file=out)
    return verdict


def selftest() -> int:
    rnd = random.Random(7)
    rows = []
    # 6 split runs of 7 bots, the sides swapped run by run (oldway-a, oldway-b, ...); the word ("old") adds 1
    # stop-second a minute; hits are the same for both arms; odd slots win 20 points more of their fights whatever
    # their arm (the slots' own difference, which is no effect of the word).
    for run in range(6):
        for slot in range(1, 8):
            on = (slot % 2 == 1) == (run % 2 == 0)
            rows.append({"run": f"r{run}", "dud": "", "slot": slot, "arm": f"oldway={'on' if on else 'off'}",
                         "stoods": f"{2.0 + (1.0 if on else 0.0) + rnd.gauss(0, 0.3):.3f}", "hits": f"{6 + rnd.gauss(0, 1):.3f}",
                         "won": f"{0.4 + (0.2 if slot % 2 else 0.0) + rnd.gauss(0, 0.03):.3f}"})
    out = io.StringIO()
    v1 = report(rows, word="oldway", about=["stoods"], out=out)
    out2 = io.StringIO()
    v2 = report(rows, word="oldway", about=["hits"], least=0.5, out=out2)
    checks = [(v1.startswith("KEEP: better on stoods"), "a clear gain is kept"),
              ("stoods" in out.getvalue() and "better" in out.getvalue(), "the stoods line"),
              (v2.startswith("DROP") or v2.startswith("MORE RUNS"), "no gain on hits is not kept")]
    # A one-run split test still gives a range (from the bots).
    one = [r for r in rows if r["run"] == "r0"]
    out3 = io.StringIO()
    report(one, word="oldway", about=["stoods"], out=out3)
    checks.append(("+-?" not in out3.getvalue().split("\n")[1], "one run: range from the bots"))
    # What the slots bring cancels with both sides run, and one side alone gives no verdict.
    out4, out5 = io.StringIO(), io.StringIO()
    v4 = report(rows, word="oldway", about=["won"], out=out4)
    v5 = report([r for r in rows if int(r["run"][1:]) % 2 == 0], word="oldway", about=["won"], out=out5)
    won = next(line for line in out4.getvalue().split("\n") if line.strip().startswith("won"))
    checks.append((won.rstrip().endswith("same") and not v4.startswith("KEEP"), "the slots' own difference is no effect of the word"))
    checks.append((v5.startswith("MORE RUNS: the word acted on slots 1 3 5 7"), "one side only: no verdict"))
    checks.append((report(rows, word="oldway", about=["stoods"], out=io.StringIO(), adds=True).startswith("DROP: worse on stoods"),
                   "--adds: the word's arm is the new way"))
    checks.append((math.isclose(t90(1), 6.314) and math.isclose(t90(math.inf), Z90) and 2.353 > t90(3.5) > 2.132, "Student's t for few runs or bots"))
    failed = [w for ok, w in checks if not ok]
    if failed:
        print("ab selftest FAILED: " + ", ".join(failed))
        print(out.getvalue(), out2.getvalue(), out3.getvalue())
        return 1
    print(f"ab selftest: {len(checks)} checks passed")
    return 0


def main(argv) -> int:
    if "--selftest" in argv:
        return selftest()
    parser = argparse.ArgumentParser(description="Keep, drop or more runs for a lab A/B test.")
    parser.add_argument("ledger", help="the CSV tools/scorecard.py writes")
    parser.add_argument("--word", default="", help="the split word (a split test)")
    parser.add_argument("--old", default="", help="runs of the old way, comma separated (a pair test)")
    parser.add_argument("--new", default="", help="runs of the new way, comma separated (a pair test)")
    parser.add_argument("--adds", action="store_true", help="the word switches the NEW way on (default: it brings the old way back)")
    parser.add_argument("--about", default="", help="the rulers the change is about, comma separated")
    parser.add_argument("--least", type=float, default=0.10, help="the smallest gain worth keeping (0.10 = 10%%)")
    args = parser.parse_args(argv[1:])
    if not args.word and not (args.old and args.new):
        parser.error("give --word, or --old and --new")
    with open(args.ledger, encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    report(rows, word=args.word, old=[x for x in args.old.split(",") if x], new=[x for x in args.new.split(",") if x],
           about=[x for x in args.about.split(",") if x] or None, least=args.least, adds=args.adds)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
