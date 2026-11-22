# Koi Pond

An ambient Amiga program to relax to- a Japanese garden's koi pond at midday.
256 colours on an AGA Amiga, or in 64 on
ECS. The bootable ADF will auto-pick the right version for your system. 

The koi swim, leaves drift down from the maple, dragonflies hover and dip, the
bamboo spout drips, and now and then a bush warbler sings.

You can download a ADF with both versions here:
http://fujinet.diller.org/DISK-IMAGES/AMIGA/KoiPond.adf

It is also available via TNFS at that same location if you are using a Fujinet on your Amiga.


<img width="710" height="582" alt="screenshot- 35" src="https://github.com/user-attachments/assets/8c8bb0ce-22c7-4d36-82dc-68f810f74aef" />


This is version 1.0, of 22 November 2026.

| Key | |
| --- | --- |
| click the water | scatter food |
| 0 to 9 | how many koi: they leave, or arrive, one at a time by the stream under the bridge |
| Ctrl+1 to Ctrl+4 | how many dragonflies: the extra ones fly off, new ones fly in |
| S | sound off and on |
| I | app information: the credits, versions |
| H | show or hide the keys (Esc closes it) |
| Esc, Q, right button | leave |

**KoiPond** needs an **AGA** Amiga (A1200, A4000, CD32) with
**Kickstart 3.0** or later. 

**KoiPondECS** runs on any Amiga with
**Kickstart 1.3** or later and **1 MB** of memory: an A500 with the usual
512K trapdoor expansion, an A500+, A600, A2000 and so on (see
[the OCS/ECS version](#the-ocsecs-version)). 

Both start from their
Workbench icons or from a Shell, and the floppy boot runs the right one.
KoiPond started on a machine without AGA (Kickstart 2 or later) starts
KoiPondECS instead; on Kickstart 1.3, start KoiPondECS.

## What's on screen

* **Koi**, nine of them: Kohaku, Sanke, Showa, Tancho, Yamabuki, Platinum,
  Asagi, Chagoi and Kujaku. Each is a chain of twelve spine joints dragged
  by its head, so turns bend the whole fish. The drawn spine carries a
  travelling sine wave that grows toward the tail, and the strength of the
  beat follows how hard the fish is working so a gliding koi barely ripples.
  The body has a width profile and is texture-mapped from a pattern
  generated per fish (value noise in body space, scale reticulation,
  metallic highlights), lit across the back. Pectoral fins paddle, spread
  when slow, fold when fast, and open on the inside of a turn. The tail
  fans behind the peduncle and lags the wave. Fins are translucent, with
  rays. Each koi casts a shadow on the pond floor, further off the nearer
  it swims to the surface, and is tinted by the water the deeper it goes.
* **Behaviour**: wandering with roaming goals chosen away from the other
  koi, bank avoidance from a distance field, giving way to each other
  (unless at different depths, when one passes over the other), loose
  following, changes of pace from glide to burst, rising to nose the
  surface (ripples, sometimes a plop), and feeding.
* **The garden** is painted procedurally by `support/mkpond.py`: moss,
  raked gravel round a stone, boulders, a pebble beach under clear water,
  waterweed, lily pads with flowers, irises, azaleas, a stone lantern, a
  bamboo spout, a zig-zag plank bridge and a red Japanese maple, all with
  cast shadows. Koi pass under the pads, the bridge and the overhangs.
* **Caustics** shimmer across the pond floor, and while a breeze blows,
  bands of **glints** drift slowly down the surface. Both are colour
  cycling: no pixels are redrawn for them.
* **Dragonflies**: red akatombo on hardware sprites, two to start and up
  to four, each a body sprite over a wing sprite, sixteen headings and
  three wing frames. Two can share a pair of sprites when one is lower on
  the screen than the other; with three or four out, now and then one in
  flight sits out a fraction of a second while it passes two at its height.
* **Sound** on Paula's four channels, two a side, all synthesised at
  startup. A small still pond is mostly quiet: every few seconds a drop
  falls from the bamboo spout with a soft "plink" (the ripple you see is
  the drop you hear), sometimes two together; little waves lap the stones
  now and then, and a few tiny drips tinkle. Koi plop at the surface where
  they rise. Beyond the frame a shishi-odoshi knocks, a bush warbler sings
  every few minutes and sparrows chirp now and then. Each sound plays at a slightly different pitch every
  time, on the side where it happens.

## How it works

[docs/koipond.pdf](docs/koipond.pdf) explains both versions in full (its
LaTeX source is `docs/koipond.tex`; `make doc` builds it), and
[docs/how-it-works.md](docs/how-it-works.md) is a shorter tour, the koi's
animation in particular. In short, five Exec tasks share the work:

| Task | Priority | Job |
| --- | --- | --- |
| main (Workbench process) | 0 | screen, window, input, shutdown |
| `koi.sim` | 1 | 50 Hz simulation; publishes world snapshots (double buffered, semaphore) |
| `koi.paint` | -1 | draws each snapshot into a chunky frame, converts changed tiles to planar, flips buffers with `ChangeScreenBuffer` |
| `koi.light` | 5 | every frame: caustic and glint colours (`LoadRGB32`), fades, dragonfly sprites |
| `koi.sound` | 3 | synthesises its samples (at -1), then plays them through audio.device as things happen |

The painter keeps a 320x256 chunky frame in fast RAM. The garden is
static, so each frame only puts back the 32x4 tiles the last frame drew
on, then draws, with the rasteriser noting every tile it touches. Only
those tiles (this frame's and the frame before last's, for the other
buffer) go through the chunky-to-planar converter, a five-pass merge that
writes one longword per bitplane per 32 pixels. Shadows and fin membranes
are polygons filled through lookup tables (`lut_shadow`, `lut_fin`), so
they darken or tint whatever is underneath; a koi's body is one textured
polygon. Everything is integer maths, and `MULSHR` uses the 68020's 64-bit
multiply.

`support/mkpond.py` quantises the painting to 256 colours: a fixed block
holds the caustic and glint cycles and the koi's pigment ramps (plus
versions mixed into deep water), and k-means picks the rest from the
painting and the colours the tables will produce.

## Speed

Measured in Amiberry with `KoiPond STATS` (fixed seed, nine koi):

| Machine | Frames a second |
| --- | --- |
| A1200, 68030 at 14 MHz, cycle-exact, 8 MB fast RAM | about 11 |
| Amiberry at full speed (not cycle-exact) | 49 (the 50 Hz cap) |

It starts with four koi, so it runs faster than this; 0 to 9 change
that. A stock A1200 with no fast RAM will be slower.

## The OCS/ECS version

`KoiPondECS` paints the same garden and koi with the A500's chipset:

* **Sliced Extra Half-Brite**: a lores screen of six bitplanes, 32
  colours and their half-bright twins, with the copper reloading 14 of
  the 32 every eight rows, so the garden gets several hundred colours.
  `support/mkpond_ecs.py` picks each band's colours (k-means, seeded from
  the band above so open water doesn't stripe) and dithers row by row
  against the 64 colours that row really shows. The half-brite plane does
  the shading: shadows, the darker rim along a koi's flanks, a deep koi.
* **Koi drawn by the blitter**: each polygon's edges go in as exclusive-or
  lines, one dot a row, and a fill blit fills between them; the masks are
  then stamped into the bitplanes, never where a pad or the bridge stands
  above the water. A koi's shadow is its body's mask, offset. The rim is
  the body worn back two pixels by blits. Fins are stippled.
* **The 68000**: the simulation steps 12.5 times a second (`SIM_DT`), more
  often than an A500 can draw, and every sum is a 16-bit multiply or
  divide; dragonfly sprites glide between steps. The sounds and sprite
  images are made on the build machine (`host/mkecsdata.c`), and they and
  the garden load straight into chip RAM (`support/chiphunk.py` marks the
  hunk). Double buffering patches the bitplane pointers in the copper
  list, as `ScrollVPort` would rebuild the whole sliced list on 1.3.

It starts with three koi; 0 to 9 change that as on AGA. Measured on a
real-speed A500 (68000, Kickstart 1.3, 512K chip + 512K slow RAM) with
`KoiPondECS STATS 60`: 6 frames a second with three koi, the simulation
keeping time, keys answered at once. A 512K A500 has about 230K free at
a 1.3 Shell; the double-buffered 64-colour display and the garden need
far more, so it wants the second 512K.

`run-amiberry-a500.sh` boots such an A500 with Workbench 1.3.
`host/a500prof.sh` boots a floppy that runs `KoiPondECS PROF` (or STATS)
on it and collects the output: PROF times each stage with 3, 6 and 9 koi.
`host/bench/run.sh` times the simulation and the koi drawing on a
cycle-counted 68000 (Musashi, via `pip install machine68k`), with
`PROFILE=step|snapshot|draw` for where the instructions go.

## Building

Needs bebbo's `m68k-amigaos-gcc` on the `PATH` and Python 3 with numpy
and Pillow.

```
make            # build/KoiPond and build/KoiPond.info
make ecs        # build/KoiPondECS and its icon (1.3 colours)
make adf        # build/KoiPond.adf: a bootable floppy with both
make doc        # docs/koipond.pdf from docs/koipond.tex
make preview    # run the pond on this machine; PPM frames in build/frames
make test       # c2p check, and a run that fails if a dirty tile is missed
```

The floppy boots straight into the pond: KoiPond on an AGA machine with
Kickstart 3, KoiPondECS on anything else. On Workbench it shows both and
a ReadMe (in MultiView). It
holds only this program, its ReadMe, the licence and the source, nothing
from Workbench, so it can be shared freely. `support/mkadf.sh` builds it
with amitools' `xdftool`.

`make sounds` writes each sound as a WAV file in `build/sounds`, and
`pond-30s.wav`, half a minute of the pond as the sound task schedules it,
to audition on the Mac with `afplay`.

`host/preview.c` runs the same simulation and renderer natively, feeding
two emulated display buffers only the tiles `scene_render` reports, so a
missed tile shows up as a mismatch.

## Running in Amiberry

`run-amiberry.sh` boots the Workbench 3.1 A1200 image from a
fujinet-nio-workspace checkout next to this one, with `build/share`
mounted as `KOI:`. Extra arguments go to Amiberry, for example
`-s cycle_exact=false -s cpu_cycle_exact=false -s cpu_memory_cycle_exact=false`
for full speed. The `host/` scripts drive it over Amiberry's IPC socket:
`amimouse.py` points and clicks, `amistats.sh` runs `KOI:KoiPond STATS`
and screenshots the result.

From a Shell, `KoiPond STATS` prints the frame rate and where the time
goes when you leave.

## Licence

GPL version 3; see `LICENSE`.
