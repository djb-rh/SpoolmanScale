#!/bin/sh
# Stages a Tab5 release: builds the tab5 environment, gives the two images
# their release names, and writes the checksums and the version file the
# scales read. It publishes nothing; the last lines it prints say how.
#
#     tools/tab5_release.sh
#
# The version is FW_VERSION for BOARD_TAB5 in src/app_config.h, and it is the
# release tag as well: the firmware finds its update at
# releases/download/<tag>/SpoolmanScale-Tab5-<tag>-update.bin.
set -eu
cd "$(dirname "$0")/.."

TAG=$(grep -o '"v[0-9][^"]*-tab5\.[0-9]*"' src/app_config.h | tr -d '"' | head -1)
[ -n "$TAG" ] || { echo "No Tab5 FW_VERSION found in src/app_config.h" >&2; exit 1; }

PIO=${PIO:-pio}
command -v "$PIO" >/dev/null 2>&1 || PIO="$HOME/.platformio/penv/bin/pio"
OUT=.pio/release-tab5
BUILD=.pio/build/tab5

[ -z "$(git status --porcelain)" ] || echo "Note: the working tree has uncommitted changes." >&2

"$PIO" run -e tab5
rm -rf "$OUT"
mkdir -p "$OUT"
FULL="SpoolmanScale-Tab5-$TAG-full.bin"
UPDATE="SpoolmanScale-Tab5-$TAG-update.bin"
cp "$BUILD/firmware.factory.bin" "$OUT/$FULL"
cp "$BUILD/firmware.bin" "$OUT/$UPDATE"
(cd "$OUT" && shasum -a 256 "$FULL" "$UPDATE" > SHA256SUMS.txt)
SHA=$(shasum -a 256 "$OUT/$UPDATE" | cut -d' ' -f1)
SIZE=$(wc -c < "$OUT/$UPDATE" | tr -d ' ')

cat > "$OUT/version_tab5.json" <<JSON
{
  "stable": "$TAG",
  "stable_sha256": "$SHA",
  "stable_size": $SIZE,
  "url": "https://github.com/djb-rh/SpoolmanScale/releases/latest"
}
JSON

cat <<NEXT

Staged $TAG in $OUT:
$(cd "$OUT" && ls -l | sed 1d)

Next, in this order:
  1. Put $OUT/$UPDATE on a scale and see it work.
  2. Commit, push, then publish the release with the tag $TAG:
       gh release create $TAG --target "\$(git rev-parse HEAD)" --title "..." --notes-file notes.md \\
         $OUT/$FULL $OUT/$UPDATE $OUT/SHA256SUMS.txt
  3. Only then copy $OUT/version_tab5.json to the repository root, commit and
     push it. That file is what makes scales in the field offer the update, so
     it must never name a release that is not there yet.
NEXT
