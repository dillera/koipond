#!/usr/bin/env bash
# Boot an A500 (ECS, 68000 at real speed, 512K chip + 512K slow RAM) with
# the Workbench 1.3 image from fujinet-nio-workspace, and build/share
# mounted as KOI: (KoiPondECS and its icon).
set -euo pipefail
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
WS="${WS:-$HERE/../fujinet-nio-workspace}"
AMIBERRY="${AMIBERRY:-/Applications/Amiberry.app/Contents/MacOS/Amiberry}"
HDF="${HDF:-$WS/images/amigaos1.3-run.hdf}"
ROMS="$HERE/build/a500-roms"

# Kickstart 1.3 has no FastFileSystem in ROM: Amiberry loads it from beside
# the ROM for the FFS hard disk image
mkdir -p "$ROMS" "$HERE/build/share"
cp "${KICK:-$HERE/../FujiBerryNIO/assets/kickstart.rom}" "$ROMS/kickstart.rom"
cp "$WS/images/FastFileSystem" "$ROMS/FastFileSystem"
cp "$HERE/build/KoiPondECS" "$HERE/build/KoiPondECS.info" "$HERE/build/share/"
exec "$AMIBERRY" --log --config "$WS/configs/amiga/base-68000.uae" -G \
  -r "$ROMS/kickstart.rom" -W "DH0:$HDF" \
  -s chipset=ecs -s chipmem_size=1 -s bogomem_size=2 -s fastmem_size=0 -s cpu_speed=real \
  -s "filesystem2=ro,DH1:KOI:$HERE/build/share,0" "$@"
