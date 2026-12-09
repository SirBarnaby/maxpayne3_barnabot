#!/bin/bash
# Max Payne 3 KEX lab: contact sheets of a spectate film for its reviewer (lab word spectate, squad.cpp spectate.inc).
# The film is plugins\shots\film\<name>\f00001.jpg and on (a picture every 250 ms) with match.txt beside it. Each sheet
# holds 16 pictures, every second one (two a second, so 8 s a sheet), 4 by 4 at 320x180, each marked with its time;
# sheets go to <out>/sheet_NNN.jpg, with the match log copied beside them. A short video (film.mp4, 4 pictures a
# second) is made too when ffmpeg is there. Needs ImageMagick (montage).
#
# Usage: film_sheets.sh <film folder> <out folder> [first second] [last second]
set -euo pipefail
FILM="$1"
OUT="$2"
FROM="${3:-0}"
TO="${4:-100000}"
EVERY=2      # every second picture: 2 a second
PER=16       # pictures a sheet
mkdir -p "$OUT"
cp "$FILM/match.txt" "$OUT/match.txt" 2>/dev/null || true
mapfile -t frames < <(ls "$FILM" | grep -E '^f[0-9]{5}\.jpg$' | sort)
picked=()
for f in "${frames[@]}"; do
  n=$((10#${f:1:5}))
  t=$(( (n - 1) / 4 ))
  if (( (n - 1) % EVERY == 0 && t >= FROM && t <= TO )); then picked+=("$f"); fi
done
sheet=0
for ((i = 0; i < ${#picked[@]}; i += PER)); do
  args=()
  for f in "${picked[@]:i:PER}"; do
    n=$((10#${f:1:5}))
    ms=$(( (n - 1) * 250 ))
    args+=(-label "$(printf '%d:%02d.%d' $((ms / 60000)) $(((ms / 1000) % 60)) $(((ms % 1000) / 100)))" "$FILM/$f")
  done
  sheet=$((sheet + 1))
  montage "${args[@]}" -tile 4x4 -geometry 320x180+2+2 -pointsize 14 -background '#111' -fill white -quality 80 "$OUT/$(printf 'sheet_%03d.jpg' "$sheet")"
done
if command -v ffmpeg >/dev/null 2>&1; then
  ffmpeg -loglevel error -y -framerate 4 -pattern_type glob -i "$FILM/f*.jpg" -c:v libx264 -pix_fmt yuv420p -crf 26 "$OUT/film.mp4" || true
fi
echo "film_sheets: ${#frames[@]} picture(s), ${#picked[@]} on $sheet sheet(s) in $OUT"
