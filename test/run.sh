#!/bin/bash
# Builds and runs the tests that need no game on the build machine (Linux g++): settings file, bot chat simulator, network guard rules,
# walk map, nav data, aim model; then the self tests of the cloud tools (nav data builder, survey reader, trace scorecard), and the
# check that the lab's switch files never act in the owner's own games (lab_gate_test.py). The others (solo, body, pattern,
# gamecode, ghost, profileguard) are built by hand as their first lines say.
set -euo pipefail
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
FLAGS="-std=c++20 -O1 -Wall -Wextra -Werror -Wno-unused-result"
g++ $FLAGS -Ifakewin -I.. -o "$OUT/settings_test" settings_test.cpp ../settings.cpp
g++ $FLAGS -I.. -o "$OUT/banter_test" banter_test.cpp ../banter.cpp
g++ $FLAGS -I.. -o "$OUT/netpolicy_test" netpolicy_test.cpp
g++ $FLAGS -I.. -include wshim.h -o "$OUT/walkmap_test" walkmap_test.cpp ../walkmap.cpp
g++ $FLAGS -I.. -include wshim.h -o "$OUT/nav_test" nav_test.cpp ../nav.cpp ../walkmap.cpp
g++ $FLAGS -I.. -o "$OUT/aim_test" aim_test.cpp
mkdir -p /tmp/kexwalktest /tmp/kexnavtest
# (Each test runs, whatever the one before it did; the script fails when any of them does.)
failed=0
for test in settings_test banter_test netpolicy_test walkmap_test nav_test aim_test; do
  (cd "$OUT" && "./$test" | tail -1) || failed=1
done
for tool in nav_build survey_map trace_score; do
  if out="$(python3 ../tools/$tool.py --selftest 2>&1)"; then echo "$tool: ${out%%$'\n'*}"; else echo "$tool: FAILED"; echo "$out" | tail -5; failed=1; fi
done
if out="$(python3 lab_gate_test.py 2>&1)"; then echo "${out##*$'\n'}"; else echo "$out" | tail -8; failed=1; fi
rm -rf "$OUT"
exit $failed
