#!/bin/bash
# Builds the plugin and packs a release: bash package.sh [version]. Writes build/MaxPayne3-KEX-<version>.zip with
# plugins\MP3Kex.asi, plugins\MP3KexLogic.dll, the bots' nav data (plugins\nav, built by tools/nav_build.py), the
# ready walk maps (plugins\walk\ready) for maps without nav data, README.md and LICENSE. The ASI loader is not packed:
# the README says where to get it.
set -euo pipefail
cd "$(dirname "$0")"
VERSION="${1:-dev}"
# (The commit's time stands in for the clock, so that the same commit gives the same files: see build.sh.)
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct)}"
bash build.sh build >/dev/null
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/plugins/walk/ready" "$STAGE/plugins/nav"
cp build/MP3Kex.asi build/MP3KexLogic.dll "$STAGE/plugins/"
cp ready/level* "$STAGE/plugins/walk/ready/"
if compgen -G "nav/level*.nav" >/dev/null; then cp nav/level*.nav "$STAGE/plugins/nav/"; fi
cp README.md LICENSE "$STAGE/"
OUT="$PWD/build/MaxPayne3-KEX-$VERSION.zip"
rm -f "$OUT"
# (Every file dated by the commit and packed in name order, so the zip too comes out the same.)
find "$STAGE" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
(cd "$STAGE" && find README.md LICENSE plugins | LC_ALL=C sort | zip -q -X -@ "$OUT")
sha256sum build/MP3Kex.asi build/MP3KexLogic.dll "$OUT" | sed 's|  .*/|  |'
