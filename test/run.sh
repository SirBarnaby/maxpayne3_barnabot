#!/bin/bash
# Builds and runs the tests that need no game on the build machine (Linux g++): settings file, bot chat simulator, network guard rules,
# walk map, nav data, aim model; then the self tests of the cloud tools (nav data builder, survey reader, trace scorecard), and the
# check that the lab's switch files never act in the owner's own games (lab_gate_test.py), that bots fight the way a
# player's body can (gun_rules_test.py: bullets from the gun the way the body faces, no turns in no time, no sprint in
# a fight, rolls only when hit) and that the bots' bodies are out of the physics world before a match the player leaves
# is cleared (quit_rules_test.py), that the four bot architectures keep to their rules (arch_rules_test.py), that hard
# cover, the pad's vaults, dive2 and btfilm keep to theirs (hard_rules_test.py), and that
# the SonarQube findings fixed on 2026-12-17 stay fixed (sonar_rules_test.py);
# the checks read the code with code_reading.py. The others (solo, body, pattern, gamecode, ghost, profileguard) are built by hand as
# their first lines say.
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
# (The walk map and nav tests write in folders of their own inside the run folder, which only this run uses.)
mkdir -p "$OUT/kexwalktest" "$OUT/kexnavtest"
# (Each test runs, whatever the one before it did; the script fails when any of them does.)
failed=0
for test in settings_test banter_test netpolicy_test walkmap_test nav_test aim_test; do
  (cd "$OUT" && "./$test" | tail -1) || failed=1
done
for tool in nav_build nav_room survey_map trace_score scorecard ab review_kit; do
  if out="$(python3 ../tools/$tool.py --selftest 2>&1)"; then echo "$tool: ${out%%$'\n'*}"; else echo "$tool: FAILED"; echo "$out" | tail -5; failed=1; fi
done
for check in lab_gate_test gun_rules_test quit_rules_test play_rules_test style_rules_test arch_rules_test hard_rules_test sonar_rules_test; do
  if out="$(python3 $check.py 2>&1)"; then echo "${out##*$'\n'}"; else echo "$out" | tail -8; failed=1; fi
done
# The stand-in game (sim/): the bots' logic runs a 2-minute match in under a second; it must end and see kills.
if echo 'int main(){}' | g++ -m32 -x c++ - -o "$OUT/m32" 2>/dev/null; then
  if bash ../sim/build.sh "$OUT/kexsim" >/dev/null 2>&1 && out="$("$OUT/kexsim" --seconds 120 --folder "$OUT/simrun" bots7 2>&1)" \
     && grep -q "sim: match over" "$OUT/simrun/MP3Kex.full.log" && grep -q "sim: .* is killed by" "$OUT/simrun/MP3Kex.full.log"; then
    echo "kexsim: a 2-minute stand-in match ran, $(grep -c 'is killed by' "$OUT/simrun/MP3Kex.full.log") kill(s)"
    # (Each of the four bot architectures, and all four in one match: the self test passes, each mind's summary is
    # written, and its bots kill.)
    for arch in arch1 arch2 arch3 arch4 archmix; do
      log="$OUT/sim_$arch/MP3Kex.full.log"
      if "$OUT/kexsim" --seconds 120 --folder "$OUT/sim_$arch" bots7 onegun "$arch" >/dev/null 2>&1 && grep -q "arch: self test: ok" "$log" \
         && grep -q "arch: summary .*: skills begun" "$log" && grep -q "sim: .* is killed by" "$log"; then
        echo "kexsim $arch: self test ok, $(grep -c 'arch: summary .*: skills begun' "$log") mind(s), $(grep -c 'is killed by' "$log") kill(s)"
      else echo "kexsim $arch: FAILED"; grep -m3 "self test\|FAULT" "$log" 2>/dev/null; failed=1; fi
    done
    # (The owner's own game, no lab words: the setting mind = recommended gives the planner mind with hard cover, the
    # pad's vaults and calm strafing.)
    log="$OUT/sim_own/MP3Kex.full.log"
    if "$OUT/kexsim" --seconds 120 --folder "$OUT/sim_own" bots7 owngame >/dev/null 2>&1 && grep -q "the recommended bots (mind = recommended): the planner" "$log" \
       && grep -q "arch: summary planner" "$log" && grep -q "hard: summary" "$log" && grep -q "calm: so far" "$log" && grep -q "sim: .* is killed by" "$log"; then
      echo "kexsim owngame: the recommended bots play, $(grep -c 'is killed by' "$log") kill(s)"
    else echo "kexsim owngame: FAILED"; grep -m3 "recommended\|arch: summary\|FAULT" "$log" 2>/dev/null; failed=1; fi
    # (A body down at health 0 that the game never lets die, as d003's Quinn: the logic ends it and the bot comes back.)
    log="$OUT/sim_undying/MP3Kex.full.log"
    if "$OUT/kexsim" --seconds 120 --folder "$OUT/sim_undying" bots7 owngame undying >/dev/null 2>&1 && grep -q "sim: .* goes down and does not die" "$log" \
       && grep -q "stands going down at health 0, not dying" "$log" && grep -q "sim: .* is killed by the damage the logic applies" "$log"; then
      echo "kexsim undying: the body that would not die is ended"
    else echo "kexsim undying: FAILED"; grep -m3 "undying\|going down" "$log" 2>/dev/null; failed=1; fi
  else echo "kexsim: FAILED"; echo "$out" | tail -5; failed=1; fi
else echo "kexsim: skipped (no 32-bit g++: apt install g++-multilib)"; fi
rm -rf "$OUT"
exit $failed
