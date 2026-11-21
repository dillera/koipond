#!/usr/bin/env bash
# Run KOI:KoiPond STATS in the Amiberry session for N seconds and print
# its stats line (read from a screenshot crop; look at the PNG).
set -euo pipefail
SECS="${1:-25}"
OUT="${2:-/tmp/koistats.png}"
cd "$(dirname -- "${BASH_SOURCE[0]}")/../../fujinet-nio-workspace"
A=scripts/amiga
"$A" type --socket /tmp/amiberry.sock '{ramiga+e}{delay:1.5}KOI:KoiPond stats{return}' >/dev/null
sleep "$SECS"
"$A" type --socket /tmp/amiberry.sock '{escape}' >/dev/null
sleep 3
"$A" ipc --socket /tmp/amiberry.sock SCREENSHOT "$OUT.full.png" >/dev/null
python3 -c "
from PIL import Image; Image.open('$OUT.full.png').crop((76,40,716,160)).save('$OUT')"
