#!/usr/bin/env bash
# Time KoiPondECS stage by stage on a real-speed A500 (ECS, 68000, KS1.3,
# 512K chip + 512K slow): boots a floppy that runs "KoiPondECS PROF" (or
# the arguments given) with its output in build/prof/prof.txt, waits for
# the run to finish, then closes the emulator.
#   host/a500prof.sh [args...]      e.g. host/a500prof.sh STATS
set -euo pipefail
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
WS="${WS:-$HERE/../fujinet-nio-workspace}"
AMIBERRY="${AMIBERRY:-/Applications/Amiberry.app/Contents/MacOS/Amiberry}"
XDFTOOL="${XDFTOOL:-$(command -v xdftool || echo "$WS/tools/amiga_emulator/.venv/bin/xdftool")}"
ARGS="${*:-PROF}"
OUT="$HERE/build/prof"
ADF="$HERE/build/prof.adf"
ROMS="$HERE/build/a500-roms"

mkdir -p "$OUT" "$ROMS"
rm -f "$OUT/prof.txt" "$ADF"
cp "${KICK:-$HERE/../FujiBerryNIO/assets/kickstart.rom}" "$ROMS/kickstart.rom"
printf 'KoiPondECS >KOI:prof.txt %s\nEndCLI >NIL:\n' "$ARGS" > "$OUT/startup"
"$XDFTOOL" "$ADF" create + format "KoiProf" ofs + boot install + makedir S \
  + write "$HERE/build/KoiPondECS" KoiPondECS + write "$OUT/startup" S/Startup-Sequence >/dev/null

"$AMIBERRY" --config "$WS/configs/amiga/base-68000.uae" -G -r "$ROMS/kickstart.rom" -0 "$ADF" \
  -s chipset=ecs -s chipmem_size=1 -s bogomem_size=${SLOW:-2} -s fastmem_size=0 -s cpu_speed=real \
  -s "filesystem2=rw,DH1:KOI:$OUT,-128" >/dev/null 2>&1 &
EMU=$!
trap 'kill $EMU 2>/dev/null || true' EXIT
# PROF ends by itself; anything else runs for PROF_SECS
for _ in $(seq 1 "${PROF_SECS:-600}"); do
  sleep 1
  if [[ "$ARGS" == STATS* ]] && grep -q "frames and" "$OUT/prof.txt" 2>/dev/null; then break; fi
  if [[ "$ARGS" == PROF* ]] && grep -q "^9 koi" "$OUT/prof.txt" 2>/dev/null &&
     [[ $(sed -n '/^9 koi/,$p' "$OUT/prof.txt" | wc -l) -ge 10 ]]; then
    break
  fi
done
sleep 2
cat "$OUT/prof.txt" 2>/dev/null || echo "no output"
