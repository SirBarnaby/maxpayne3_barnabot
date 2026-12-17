#!/bin/bash
# Max Payne 3 KEX lab: contact sheets of a spectate film for its reviewer (lab word spectate, squad.cpp spectate.inc).
# The film is plugins\shots\film\<name>\f00001.jpg and on (a picture every 250 ms) with match.txt beside it. Each sheet
# holds 16 pictures, every second one (two a second, so 8 s a sheet), 4 by 4 at 320x180, each marked with its time;
# sheets go to <out>/sheet_NNN.jpg, with the match log copied beside them. A short video (film.mp4, 4 pictures a
# second) is made too when ffmpeg is there and NOVIDEO is not set. Needs ImageMagick (montage).
#
# Each picture is marked with its time on the match log's clock: frames.txt (from the loader: picture and clock
# reading) and match.txt's first line ("# time 0 = clock N"). Older films without them count 250 ms a picture.
#
# Usage: film_sheets.sh <film folder> <out folder> [first second] [last second] [first sheet number]
set -euo pipefail
FILM="$1"
OUT="$2"
FROM="${3:-0}"
TO="${4:-100000}"
FIRST="${5:-1}"
EVERY=2      # every second picture: 2 a second
PER=16       # pictures a sheet
mkdir -p "$OUT"
cp "$FILM/match.txt" "$OUT/match.txt" 2>/dev/null || true
# Each picture's time in ms (on the match log's clock when the film has one).
declare -A at
zero=$(sed -n '1s/^# time 0 = clock \([0-9]*\).*/\1/p' "$FILM/match.txt" 2>/dev/null)
# (The game is stopped at the end of a run, so frames.txt can stop short of the pictures, even in mid-line: r574c's
# last 200 pictures had no line. Those go on from the last whole line at the film's own mean pace.)
first_n=0 last_n=1 first_ms=0 last_ms=0 step=250
if [[ -n "$zero" && -f "$FILM/frames.txt" ]]; then
  while read -r f tick; do
    [[ "$f" =~ ^f[0-9]{5}\.jpg$ && "$tick" =~ ^[0-9]+$ ]] || continue
    at[$f]=$(( tick - zero ))
    last_n=$((10#${f:1:5})) last_ms=${at[$f]}
    (( first_n )) || first_n=$last_n first_ms=$last_ms
  done < "$FILM/frames.txt"
fi
(( first_n && last_n > first_n )) && step=$(( (last_ms - first_ms) / (last_n - first_n) ))
mapfile -t frames < <(ls -- "$FILM" | grep -E '^f[0-9]{5}\.jpg$' | sort)
picked=()
for f in "${frames[@]}"; do
  n=$((10#${f:1:5}))
  [[ -n "${at[$f]:-}" ]] || at[$f]=$(( last_ms + (n - last_n) * step ))
  t=$(( ${at[$f]} / 1000 ))
  if (( (n - 1) % EVERY == 0 && t >= FROM && t <= TO )); then picked+=("$f"); fi
done
sheet=$((FIRST - 1))
for ((i = 0; i < ${#picked[@]}; i += PER)); do
  args=()
  for f in "${picked[@]:i:PER}"; do
    ms=$(( ${at[$f]} < 0 ? 0 : ${at[$f]} ))
    args+=(-label "$(printf '%d:%02d.%d' $((ms / 60000)) $(((ms / 1000) % 60)) $(((ms % 1000) / 100)))" "$FILM/$f")
  done
  sheet=$((sheet + 1))
  montage -define jpeg:size=640x360 "${args[@]}" -tile 4x4 -geometry 320x180+2+2 -pointsize 14 -background '#111' -fill white -quality 80 "$OUT/$(printf 'sheet_%03d.jpg' "$sheet")"
done
if [[ -z "${NOVIDEO:-}" ]] && command -v ffmpeg >/dev/null 2>&1; then
  ffmpeg -loglevel error -y -framerate 4 -pattern_type glob -i "$FILM/f*.jpg" -c:v libx264 -pix_fmt yuv420p -crf 26 "$OUT/film.mp4" || true
fi
echo "film_sheets: ${#frames[@]} picture(s), ${#picked[@]} on $sheet sheet(s) in $OUT"
