#!/usr/bin/env bash
# Build the 68000 simulation benchmark and run it under Musashi:
#   host/bench/run.sh [steps [koi counts...]]
# Needs machine68k (pip install machine68k); PY names its Python.
set -euo pipefail
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$HERE"
m68k-amigaos-gcc -std=gnu99 -Wall -Wno-missing-braces -O2 -m68000 -msoft-float -fomit-frame-pointer \
  -fno-toplevel-reorder -mcrt=nix13 -DKOI_ECS -Isrc -Isrc/ecs -nostartfiles -o build/bench68k \
  "-DCUSTOM=((volatile struct Custom *)0x3f8000)" \
  host/bench/start.c src/sim.c src/fixmath.c src/dragon.c src/ecs/draw_ecs.c build/gen/pond_ecs_data.c
"${PY:-python3}" host/bench/bench68k.py build/bench68k "$@"
