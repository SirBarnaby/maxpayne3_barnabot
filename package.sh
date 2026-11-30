#!/bin/bash
# Builds the plugin and packs a release: bash package.sh [version]. Writes build/MaxPayne3-KEX-<version>.zip with
# plugins\MP3Kex.asi, plugins\MP3KexLogic.dll, the ready walk maps (plugins\walk\ready) for maps without nav data,
# README.md and LICENSE. The ASI loader is not packed: the README says where to get it.
set -euo pipefail
cd "$(dirname "$0")"
VERSION="${1:-dev}"
bash build.sh build >/dev/null
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/plugins/walk/ready"
cp build/MP3Kex.asi build/MP3KexLogic.dll "$STAGE/plugins/"
cp ready/level* "$STAGE/plugins/walk/ready/"
cp README.md LICENSE "$STAGE/"
OUT="$PWD/build/MaxPayne3-KEX-$VERSION.zip"
rm -f "$OUT"
(cd "$STAGE" && zip -q -r -X "$OUT" README.md LICENSE plugins)
sha256sum build/MP3Kex.asi build/MP3KexLogic.dll "$OUT" | sed 's|  .*/|  |'
