#!/bin/bash
# Builds the stand-in game (sim.h): the logic library's bot code for Linux, 32-bit like the game (so a pointer fits
# a command's 4-byte slot), with the stand-in world. Needs g++-multilib. Usage: sim/build.sh [out file]
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-/tmp/kexsim}"
TMP="$(mktemp -d)"
# (The game's command hashes as the logic library names them, read from its sources each build.)
grep -ohE "\bk[A-Z][A-Za-z0-9]+ = 0x[0-9A-Fa-f]{8}" *.cpp *.inc *.h | sort -u | awk -F' = ' '{printf "constexpr uint32_t %s = %s;\n", $1, $2}' > "$TMP/hashes.inc"
FLAGS="-m32 -std=c++20 -O1 -w -D__cdecl= -D__stdcall= -D__thiscall= -D__fastcall= -Itest/fakewin -I. -Isim -I$TMP -include test/wshim.h -DKEXSIM_ROOT=\"$PWD\""
pids=()
for f in squad body settings walkmap covermap banter pattern survey worldprobe tour nav labsplit sim/world sim/stubs sim/main; do
  g++ $FLAGS -c "$f.cpp" -o "$TMP/$(basename "$f").o" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
g++ -m32 -o "$OUT" "$TMP"/*.o
rm -rf "$TMP"
echo "kexsim: built $OUT"
