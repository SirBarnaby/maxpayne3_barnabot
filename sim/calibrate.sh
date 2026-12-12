#!/bin/bash
# Plays N stand-in matches (seeds 1..N) with the lab's words and prints, ruler by ruler, the stand-in's mean a bot-minute
# beside each lab run's (scorecard rows of traced lab runs, tools/scorecard.py). The stand-in is meant for scenario and
# smoke tests; this says how far its whole matches are from the lab's.
# Usage: sim/calibrate.sh <lab scorecard csv> [seeds] [extra kexsim words...]   (kexsim from sim/build.sh, in /tmp/kexsim)
set -euo pipefail
cd "$(dirname "$0")/.."
LAB="$1"; SEEDS="${2:-20}"; shift; shift || true
OUT="$(mktemp -d)"
for s in $(seq 1 "$SEEDS"); do
  /tmp/kexsim --seconds 600 --seed "$s" --folder "$OUT/s$s" bots7 spectate humanlive anyrank covermapfast hitlog trace map0 "$@" >/dev/null 2>&1 &
done
wait
for s in $(seq 1 "$SEEDS"); do
  python3 tools/scorecard.py "$OUT/s$s/MP3Kex.full.log" --trace "$OUT/s$s/trace-sim-L40.txt" --run "s$s"
done | awk 'NR == 1 || !/^run,/' > "$OUT/sim.csv"
python3 - "$LAB" "$OUT/sim.csv" <<'PY'
import csv, statistics as st, sys
def means(path, col):
    by = {}
    for r in csv.DictReader(open(path)):
        if r.get("run") != "run" and r.get(col, "") != "":
            by.setdefault(r["run"], []).append(float(r[col]))
    return [st.mean(v) for v in by.values()]
print(f"{'ruler':10s} {'lab runs':>24s} {'stand-in':>9s} {'sd':>6s} {'x lab':>6s}")
for col in ["hits", "hitsquiet", "deaths", "answer", "still4", "slowaim", "quiet", "stillhit", "reply", "crouch", "stoods", "wedged", "dives", "rolls"]:
    lab, sim = means(sys.argv[1], col), means(sys.argv[2], col)
    if lab and sim:
        ratio = st.mean(sim) / st.mean(lab) if st.mean(lab) else float("nan")
        print(f"{col:10s} {'/'.join(f'{x:.2f}' for x in lab):>24s} {st.mean(sim):9.2f} {st.pstdev(sim):6.2f} {ratio:6.2f}")
PY
echo "(stand-in matches in $OUT)"
