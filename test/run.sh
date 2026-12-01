#!/bin/bash
# Builds and runs the tests that need no game on the build machine (Linux g++): settings file, bot chat simulator, network guard rules,
# walk map. The others (solo, body, pattern, gamecode, ghost, profileguard) are built by hand as their first lines say.
set -euo pipefail
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
FLAGS="-std=c++20 -O1 -Wall -Wextra -Werror -Wno-unused-result"
g++ $FLAGS -Ifakewin -I.. -o "$OUT/settings_test" settings_test.cpp ../settings.cpp
g++ $FLAGS -I.. -o "$OUT/banter_test" banter_test.cpp ../banter.cpp
g++ $FLAGS -I.. -o "$OUT/netpolicy_test" netpolicy_test.cpp
g++ $FLAGS -I.. -include wshim.h -o "$OUT/walkmap_test" walkmap_test.cpp ../walkmap.cpp
(cd "$OUT" && ./settings_test | tail -1 && ./banter_test | tail -1 && ./netpolicy_test | tail -1 && mkdir -p /tmp/kexwalktest && ./walkmap_test | tail -1)
rm -rf "$OUT"
