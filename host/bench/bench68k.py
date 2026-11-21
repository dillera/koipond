#!/usr/bin/env python3
"""Cycle counts for the ECS simulation on a 68000 (Musashi via machine68k).

Loads build/bench68k (a hunk executable, host/bench/start.c first) and
times sim_step and sim_snapshot for a few koi counts. CPU cycles only: a
real A500 adds waits for the chip bus, more with six bitplanes shown.

Usage: bench68k.py <exe> [steps]
"""
import struct
import sys
import machine68k as m

exe = sys.argv[1]
steps = int(sys.argv[2]) if len(sys.argv) > 2 else 200
d = open(exe, "rb").read()
u32 = lambda o: struct.unpack(">I", d[o:o + 4])[0]
assert u32(0) == 0x3F3 and u32(4) == 0
first, last = u32(12), u32(16)
n = last - first + 1
sizes = [(u32(20 + 4 * i) & 0x3FFFFFFF) * 4 for i in range(n)]
base, addr = [], 0x10000
for s in sizes:
    base.append(addr)
    addr = (addr + s + 7) & ~7
mach = m.Machine(m.CPUType.M68000, 4096)
mem, cpu = mach.mem, mach.cpu
o, h = 20 + 4 * n, 0
while o < len(d):
    t = u32(o) & 0x3FFFFFFF
    o += 4
    if t in (0x3E9, 0x3EA):
        ln = u32(o) * 4
        mem.w_block(base[h], d[o + 4:o + 4 + ln])
        o += 4 + ln
    elif t == 0x3EB:
        o += 4
    elif t == 0x3EC:
        while True:
            cnt = u32(o)
            o += 4
            if not cnt:
                break
            tgt = u32(o)
            o += 4
            for _ in range(cnt):
                at = base[h] + u32(o)
                mem.w32(at, mem.r32(at) + base[tgt])
                o += 4
    elif t in (0x3F0, 0x3F1):
        if t == 0x3F1:
            o += 4 + u32(o) * 4
        else:
            while u32(o):
                o += 4 + (u32(o) & 0xFFFFFF) * 4 + 4
            o += 4
    elif t == 0x3F2:
        h += 1
    else:
        sys.exit(f"hunk type {t:#x} at {o - 4}")

mach.traps.alloc(lambda op, pc: mach.abort_execute())


def invalid(mode, width, addr):
    sys.exit(f"bad access {mode} {width} at {addr:#x}, pc {cpu.r_pc():#x}")


mem.set_invalid_func(invalid)
mem.w32(0, 0x3F0000)
mem.w32(4, base[0])
cpu.pulse_reset()


def run(cmd, arg=0):
    mem.w32(0x100, cmd)
    mem.w32(0x104, arg)
    return mach.execute(500_000_000).cycles


run(0)
counts = [int(a) for a in sys.argv[3:]] or [0, 1, 3, 6, 9]
for koi in counts:
    run(1, koi)
    for _ in range(50):
        run(2)
    st = sum(run(2) for _ in range(steps)) / steps
    sn = sum(run(3) for _ in range(steps // 4)) / max(1, steps // 4)
    dr = sum(run(4) for _ in range(4)) / 4
    print(f"{koi} koi: sim_step {st:8.0f} cycles ({st / 7093.79:5.2f} ms)   "
          f"snapshot {sn:8.0f} cycles ({sn / 7093.79:5.2f} ms)   "
          f"drawing {dr:8.0f} cycles ({dr / 7093.79:5.2f} ms)")

# PROFILE=snapshot|step: where one call's instructions go, by function
what = __import__("os").environ.get("PROFILE")
if what:
    import collections
    import subprocess
    run(1, counts[-1])
    for _ in range(60):
        run(2)
    hist = collections.Counter()
    cpu.set_instr_hook_callback(lambda pc: hist.update((pc - base[0],)))
    run(3)
    for _ in range(10):
        run({"snapshot": 3, "draw": 4}.get(what, 2))
    cpu.set_instr_hook_callback(None)
    dis = subprocess.run(["m68k-amigaos-objdump", "-d", exe], capture_output=True, text=True).stdout
    funcs, lines = [], {}
    for ln in dis.splitlines():
        if ln.endswith(">:") and " <" in ln:
            funcs.append((int(ln.split()[0], 16), ln.split("<")[1][:-2]))
        elif ln[:1] == " " and ":" in ln:
            try:
                lines[int(ln.split(":")[0], 16)] = ln.split("\t", 2)[-1]
            except ValueError:
                pass
    funcs.sort()
    byf = collections.Counter()
    import bisect
    keys = [f[0] for f in funcs]
    for pc, c in hist.items():
        i = bisect.bisect_right(keys, pc) - 1
        byf[funcs[i][1] if i >= 0 else "?"] += c
    total = sum(hist.values())
    print(f"{total / 10:.0f} instructions a call")
    for f, c in byf.most_common(12):
        print(f"  {100 * c / total:5.1f}%  {f}")
    print("hottest instructions, in address order:")
    hot = sorted(hist.most_common(int(__import__("os").environ.get("HOT", "25"))))
    for pc, c in hot:
        print(f"  {c / 10:6.1f}  {pc:6x}  {lines.get(pc, '')}")
