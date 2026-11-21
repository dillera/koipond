#!/usr/bin/env bash
# Boot the A1200/68030 Workbench 3.1 image from fujinet-nio-workspace in
# Amiberry, with build/share mounted as KOI: (KoiPond and its icon).
set -euo pipefail
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
WS="${WS:-$HERE/../fujinet-nio-workspace}"
AMIBERRY="${AMIBERRY:-/Applications/Amiberry.app/Contents/MacOS/Amiberry}"
KICK="${KICK:-$HERE/../FujiBerryNIO/assets/kick31.rom}"
HDF="${HDF:-$WS/images/amigaos3.1-run.hdf}"
SPEED="${SPEED:-max}"

mkdir -p "$HERE/build/share"
cp "$HERE/build/KoiPond" "$HERE/build/KoiPond.info" "$HERE/build/share/"
exec "$AMIBERRY" --log --config "$WS/configs/amiga/base-68030.uae" -G \
  -r "$KICK" -W "DH0:$HDF" \
  -s chipset=aga -s chipmem_size=4 -s fastmem_size=8 -s cpu_speed="$SPEED" \
  -s "filesystem2=ro,DH1:KOI:$HERE/build/share,0" "$@"
