#!/usr/bin/env bash
# Build a bootable 880K Koi Pond floppy: KoiPond and its icon, a
# Startup-Sequence that runs it, a ReadMe, the licence and the source.
# Nothing from Workbench is on it, so it can be shared freely.
#
# Usage: support/mkadf.sh <out.adf>     (run from the repo, after make)
set -euo pipefail
OUT="$1"
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
WS="${WS:-$HERE/../fujinet-nio-workspace}"
XDFTOOL="${XDFTOOL:-$(command -v xdftool || echo "$WS/tools/amiga_emulator/.venv/bin/xdftool")}"
STAGE="$HERE/build/adf"

rm -rf "$STAGE" "$OUT"
mkdir -p "$STAGE/S" "$STAGE/Source"
cp "$HERE/build/KoiPond" "$HERE/build/KoiPond.info" "$STAGE/"
cp "$HERE/support/startup-sequence" "$STAGE/S/Startup-Sequence"
cp "$HERE/support/disk-readme.txt" "$STAGE/ReadMe"
python3 "$HERE/support/mkicon.py" "$HERE/art/readme.png" "$STAGE/ReadMe.info" SYS:Utilities/MultiView
cp "$HERE/LICENSE" "$STAGE/LICENSE"
cp -R "$HERE/src" "$HERE/support" "$HERE/host" "$HERE/art" "$STAGE/Source/"
cp "$HERE/Makefile" "$HERE/README.md" "$HERE/run-amiberry.sh" "$HERE/LICENSE" "$STAGE/Source/"
find "$STAGE" -name '__pycache__' -prune -exec rm -rf {} +

"$XDFTOOL" "$OUT" create + format "Koi Pond" ffs + boot install
for f in KoiPond KoiPond.info ReadMe ReadMe.info LICENSE S Source; do
  "$XDFTOOL" "$OUT" write "$STAGE/$f" "$f"
done
"$XDFTOOL" "$OUT" info
