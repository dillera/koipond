#!/usr/bin/env bash
# Build a bootable 880K Koi Pond floppy: both versions with their icons
# (KoiPond for AGA, KoiPondECS for any Amiga), a Startup-Sequence that
# starts the right one, a ReadMe, the licence and the source. It is OFS
# so that Kickstart 1.3 can boot it.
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
cp "$HERE/build/KoiPond" "$HERE/build/KoiPond.info" "$HERE/build/KoiPondECS" "$HERE/build/KoiPondECS.info" "$STAGE/"
cp "$HERE/support/startup-sequence" "$STAGE/S/Startup-Sequence"
cp "$HERE/support/disk-readme.txt" "$STAGE/ReadMe"
python3 "$HERE/support/mkicon.py" "$HERE/art/readme.png" "$STAGE/ReadMe.info" SYS:Utilities/MultiView
cp "$HERE/LICENSE" "$STAGE/LICENSE"
cp -R "$HERE/src" "$HERE/support" "$HERE/host" "$HERE/art" "$STAGE/Source/"
mkdir -p "$STAGE/Source/docs"
cp "$HERE/docs/how-it-works.md" "$STAGE/Source/docs/"     # no room for the PDF
cp "$HERE/Makefile" "$HERE/README.md" "$HERE/run-amiberry.sh" "$HERE/LICENSE" "$STAGE/Source/"
find "$STAGE" -name '__pycache__' -prune -exec rm -rf {} +

"$XDFTOOL" "$OUT" create + format "Koi Pond" ofs + boot install
for f in KoiPond KoiPond.info KoiPondECS KoiPondECS.info ReadMe ReadMe.info LICENSE S Source; do
  "$XDFTOOL" "$OUT" write "$STAGE/$f" "$f"
done
"$XDFTOOL" "$OUT" info
