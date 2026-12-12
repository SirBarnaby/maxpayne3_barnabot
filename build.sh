#!/bin/bash
# Builds MP3Kex.asi (32-bit Windows plugin) and its logic library MP3KexLogic.dll with the MinGW cross compiler: apt install g++-mingw-w64-i686-posix
# CXX and STRIP can be overridden, for example to make a 64-bit build for a test under Wine.
set -euo pipefail
cd "$(dirname "$0")"
OUT="${1:-build}"
CXX="${CXX:-i686-w64-mingw32-g++}"
STRIP="${STRIP:-i686-w64-mingw32-strip}"
mkdir -p "$OUT"
# No link time in the files. A release build (package.sh) also sets SOURCE_DATE_EPOCH to its commit's time, which the
# compiler's build stamp and the strip step take instead of the clock, so the same commit built into the same folder
# gives the same files (a release can be checked by its hash). A plain lab build carries the time it was built.
FLAGS="-std=c++20 -O2 -Wall -Wextra -Werror -shared -static -Wl,--no-insert-timestamp -frandom-seed=mp3kex"
"$CXX" $FLAGS -o "$OUT/MP3Kex.asi" main.cpp log.cpp exeinfo.cpp netwatch.cpp offline.cpp pattern.cpp gamecode.cpp session.cpp lobby.cpp solo.cpp playlist.cpp gamedata.cpp \
  quiet.cpp rotate.cpp natives.cpp scripttick.cpp logichost.cpp crashlog.cpp lab.cpp ghost.cpp frameshot.cpp framegrab.cpp film.cpp profileguard.cpp \
  -lbcrypt -lshell32 -liphlpapi -lws2_32 -lole32 -loleaut32 -lwindowscodecs -luuid -ldxguid -ldwmapi -Wl,--kill-at
"$CXX" $FLAGS -o "$OUT/MP3KexLogic.dll" logicmain.cpp labsplit.cpp body.cpp board.cpp bridge.cpp looks.cpp gangwars.cpp command.cpp squad.cpp perf.cpp career.cpp settings.cpp walkmap.cpp covermap.cpp peek.cpp uitick.cpp menu.cpp unlock.cpp chat.cpp banter.cpp profileguard.cpp gamedata.cpp pattern.cpp tracefile.cpp survey.cpp worldprobe.cpp worldwatch.cpp treeguard.cpp tour.cpp nav.cpp fastclock.cpp -lgdi32 -lshell32 -Wl,--kill-at
"$STRIP" "$OUT/MP3Kex.asi" "$OUT/MP3KexLogic.dll"
ls -la "$OUT/MP3Kex.asi" "$OUT/MP3KexLogic.dll"
