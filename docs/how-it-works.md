# Koi Pond: how it works

## What it is

Koi Pond is an ambient Amiga program: a garden pond seen from above, 320x256, with up to nine koi, falling leaves, sprite dragonflies and synthesised sound. `KoiPond` is the AGA version, in 256 colours; `KoiPondECS` paints the same pond on an A500 in sliced Extra Half-Brite (see [The OCS/ECS version](#the-ocsecs-version)). The run time is integer C. The garden, the palette and the lookup tables come from `support/mkpond.py`.

Units: the simulation uses 1/256 px and poses use 1/16 px (`Pt`). Angles are binary (65536 a turn) and `SIN`/`COS` give Q14. Rates and timers are per 50 Hz tick; a step covers `SIM_DT` ticks (1 on AGA, 4 on ECS). The maths keeps to what a 68000 does natively: `MULS16`, `DIVS16`, `UDIV16` and `UMOD16` are single `muls.w`/`divs.w`/`divu.w` instructions, and `RND(n)` is a multiply, not a divide.

## Architecture

| Task | Priority | Job |
| --- | --- | --- |
| main | 0 | screen, window, IDCMP, shutdown (`src/main.c:run`) |
| `koi.sim` | 1 | `WaitTOF`, `sim_step`, publish a snapshot (`src/main.c:sim_task`) |
| `koi.paint` | -1 | render, c2p, `ChangeScreenBuffer` (`src/main.c:paint_task`) |
| `koi.light` | 5 | palette, fades, dragonfly sprites (`src/main.c:light_task`) |
| `koi.sound` | -1, then 3 | synthesise samples, then play them (`src/sound.c`) |

The painter sees only a `World` (`src/koi.h`): a `KoiPose` of outline points per koi, plus ripples, floaters and dragonflies. Two are allocated, and `worldLock` guards `latest` and `reading`. After a tick, if the painter has collected the previous snapshot (`latest < 0`), `sim_task` fills a slot that isn't being read using `sim_snapshot` (which calls `build_pose` per koi), outside the lock. It then publishes the slot as `latest` and sends `SIGBREAKF_CTRL_F`. A slow painter just means skipped snapshots.

The painter renders into the chunky frame, possibly while the last flip is pending. It then waits for that flip's `dbi_SafeMessage`, converts the changed tiles into the back buffer, and flips. If a flip fails, the next two frames use `c2p_full`.

On every `WaitTOF`, `light_task` calls `LoadRGB32`: entries 1 to 30 once faded in, all 256 (scaled) during fades. It then runs `move_sprites`, which calls `ChangeExtSprite` when a heading or wing frame changes and `MoveSprite` every frame. `displayLock` serialises these calls and `ChangeScreenBuffer`. Clicks reach the simulation through a lock-free single-writer ring (`src/sim.c:sim_feed`).

## The garden

`mkpond.py` paints the garden in floating point with 2x supersampling, with cast shadows from three heights (`CAST_OFFSET`) and depth from the pond's signed distance field. The result is quantised to a palette that `src/pond.h` mirrors:

| Entries | Contents |
| --- | --- |
| 0 | black |
| 1-24 | caustics, 4 zones x 6 phases |
| 25-30 | 6 glints |
| 31-75 | 9 pigment ramps x 5 shades |
| 76-120 | the ramps mixed `DEEP_MIX` 0.42 into `DEEP_WATER` |
| 121-255 | k-means |

K-means clusters the painting plus samples of what the tables will produce: shadowed water, ripples, fins over water and over ramps, deeper ramps, and the `MISC` colours. Caustic pixels, a warped Worley network in lit water, become `CAUSTIC_BASE + zone * 6 + phase`, with the zone set by depth. Up to 180 deep-water pixels take the glint entries, numbered by where they lie along the breeze so that they light in bands.

`lut(fn)` maps each entry to the static entry nearest `fn` of its colour, so a caustic stops shimmering under a shadow. The tables are `lut_shadow` (dark core, soft), `lut_ripple`, `lut_fin` (five tints, membrane and ray) and `lut_depth[4]`. In `lut_depth`, level 0 is the identity and levels 1 to 3 mix in deep water at 0.2, 0.42 and 0.62, with level 2 mapping the ramps exactly onto the deep-ramp block.

The above-water mask, `(F_OBJA > 0.5) | ~inside`, is 1 bit a pixel, which `src/scene.c:scene_init` unpacks to bytes and per-tile flags. The swim field is 80x64 cells of 4 px. Each cell holds the signed distance in pixels to the bank, positive in water, capped by the distance to the screen edge less 4 and clipped to ±127. `floor_depth` sits alongside it.

## Rendering a frame

The 320x256 chunky frame (`MEMF_ANY`, so fast RAM if there is any) holds the bare garden except where the last frame drew. `src/scene.c:scene_render` runs these steps:

1. `restore` copies `pond_bg` back over each 32x4 tile flagged in `prev`.
2. It clears `now`. From then on the rasteriser flags the tile of every span (`DIRTY`) and every plot (`DIRTY1`).
3. Only koi whose bounds touch above-water tiles (`near_above`) use masked spans, so they pass under pads, the bridge and overhangs. All other spans skip the test.
4. It draws every koi's shadow, then every koi (fins, tail, body, eyes), deepest first both times.
5. Floating things, ripples, falling things, dragonfly shadows and text follow.
6. It returns `out = now | prev2`, because the buffer being refreshed last showed the frame before last.

In `src/raster.c`, `poly_lut` is an even-odd active-edge fill writing `lut[under]`, used for shadows and fin membranes. `poly_tex` carries u and v down the edges and steps them across spans in 16.16. `src/c2p.c:c2p_tiles` converts only flagged tiles. Each tile row is 32 pixels, so five merge passes give exactly one longword write per bitplane.

## How a koi is animated

### Spine

A koi is `NJ` = 12 joints, head first (`src/sim.c:koi_step`). Each tick the head moves `speed` along `heading`, and each joint after it is pulled back to `seg` from the one before. `seg` is `len * 256 * 73 / 100 / (NJ - 1)`, so the spine covers 73% of the length and the tail fan supplies the rest. Turns bend the whole body along the head's path.

The spacing needs no square root or divide. With `invSeg = 2^22 / seg4sq` precomputed (`seg4sq` being seg², in 1/16 px), `r = d² * invSeg >> 14` is (d/seg)² in 1/256, and a 256-entry table of 1/√r gives seg/d to 0.4%. The joint becomes `prev + d * f`. Only a joint more than twice its spacing off (a big step at 12.5 Hz) falls back to `isqrt` and a divide.

### Travelling wave

The wave is added only to the drawn spine (`src/sim.c:build_pose`), so the chain never feels it. Each joint moves along the normal to its neighbours' direction by:

```
off = (amp * env[i] >> 8) * SIN(phase - i * WAVE_K) >> 14
```

- `env[i] = 24 + 232 * i^2 / (NJ-1)^2`. The wave grows from 24 at the head to 256 at the tail.
- `WAVE_K` 5400 is the lag per joint ("~1 wave a body"), so crests travel tailward.
- `effort` (0 to 256) is `cruise * 256 / 300`, plus 5 times any shortfall of speed below cruise, plus `|turn| / 6`. `amp` eases (1/14 a tick) toward `len * (7 + 22 * effort / 256)`: a gliding koi barely ripples, and one that is accelerating or turning beats hard.
- `phase += 560 + speed * 9 + effort * 2` each tick, so the beat frequency follows speed and effort.

### Outline, snout, eyes

`w[j] = wmax * wprof[j] >> 8`. `wprof` is widest at joint 3, and `wmax` is 10.8% to 12.5% of `len` depending on the fish. The tangents need no atan either: the chain keeps joints `seg` apart, so the difference of a joint's neighbours, scaled by a precomputed 1/(2·seg), is a unit vector short only by the cosine of half the bend. On the waved spine, one Newton step takes out the length the wave's slope adds. The ribs `l` and `r` sit `w` either side along each normal, so the outline bends with the wave. Three snout points sit ahead of joint 0, scaled by the head's half-width: `nose` (230/256 forward), `capl` and `capr` (160/256 forward, 196/256 out). The eyes are single `MISC_EYE` pixels at 60/256 forward and 168/256 out.

### Tail

Four base points run across the last rib, half a width forward. Four tips sit `len * 24 / 100` px out, scaled by `tail_shape` {256, 208, 208, 256}, a forked tail. The fan's axis is the backward tangent swung by `COS(phase - NJ * WAVE_K) * (amp * 150 / len)`. That keeps the fan a quarter-cycle out of step with the sideways sway one joint past the tail; the source calls this lagging the wave. The spread is `3600 + (256 - effort) * 7` (wider when gliding) and flutters ±1/8 at twice the beat rate.

### Pectoral fins

The roots are on ribs 2 and 3, just inside the flank. Each fan's angle from the backward tangent is

```
base + side * -turn * 3 + paddle * SIN(finPhase + s * 16384)
```

where `slow = 200 - speed` (0 to 200), `base = 4200 + slow * 34` and `paddle = 700 + slow * 15`. Slow koi hold their fins wide and paddle them a quarter-cycle apart. At speed 200 and above the fins lie almost folded, with a floor of 1500. The `-turn * 3` term opens the fin on the inside of a turn. `finPhase` steps `1500 - speed * 5` (750 at speed 150 and up). Each fin is a `lut_fin` membrane polygon with `line_lut` rays drawn over it: 3 on a pectoral, 7 on the tail. Seen from above, the pelvic fins hide under the belly, so they aren't posed.

### Pattern

`src/sim.c:gen_koi` gives each koi a 64x16 texture of palette indices (u along the body, v across). Value noise at three cell sizes places the pigment per variety. Kohaku and Sanke patches thin toward the flanks. Showa has black pectoral rays and Sanke a striped tail. Tancho has one red head spot. The scaled varieties get reticulation from a staggered grid, `(u + ((v >> 1) & 1) * 2) % 4`: scale edges drop a shade, and metallic varieties lift the scale centres one. `shade_v` lights the back (0 at the flanks, 4 on the spine), and each texel is `pigment_ramp[pigment][shade]`. `src/scene.c:body` maps the texture onto one 27-vertex polygon. u runs 0.5 at the nose, 1.5 at the caps, then 4.5 to 62.5 along the ribs. v runs 0.5 on the left flank to 15.5 on the right.

### Shadow, depth, order

`depth` runs from 0 (surface) to 256 (floor). The shadow is the outline, tail included, drawn through `lut_shadow[0]` and offset by `shx = 16 + h*118 >> 8` and `shy = 22 + h*160 >> 8`, where `h = floor_depth * (256 - depth) >> 8`. So a koi high over deep water throws its shadow furthest. Body texels go through `lut_depth[depth * 4 / 257]` (level 0 below 36). `sim_snapshot` insertion-sorts the koi deepest first.

## Behaviour

`koi_step` sums a steering request, `want`, in binary angle per tick:

- **Wander:** a random walk that decays 1/64 a tick and is clamped to ±380.
- **Roaming goal:** every 300 to 899 ticks, the koi picks whichever of 24 open spots is furthest from the other koi. The stream under the bridge doesn't count: it leads off the screen.
- **Banks:** the field is read at the head and `13 + speed / 32` px ahead. Below 24 (14 at the head), the koi steers up its gradient, damps its other wishes by `f / 24`, and slows near the edge. Head on to a bank, the way out would flip side to side from tick to tick and cancel, so the koi keeps turning the way it already is. Off the screen the field keeps falling, so its slope still points back in.
- **Giving way:** joints 0, 4 and 8 of a koi close ahead push the koi aside and slow it, more weakly (14, not 40) when their depths differ by 80 or more, so one can pass over.
- **Following:** one koi in three leans 1/24 toward the heading of a koi ahead within 70 px.
- **Turn limit:** `turn` eases 1/8 a tick toward `want`, clamped to `110 + speed * 2`, with more allowed hard against a bank or on the stream.
- **Pace:** when `mood` runs out, the koi glides (45%, cruise 36 to 75), swims (49%, 90 to 159) or bursts (6%, 230 to 309, for 35 to 64 ticks), and `speed` eases there at 1/24 a tick.
- **Surface:** now and then `depthGoal` becomes 0. A koi that gets there noses the surface for 90 to 229 ticks, with ripples and sometimes a plop.
- **Feeding:** a click drops 5 to 7 pellets and makes every koi hungry. A hungry koi picks the nearest floating pellet within 170 px, rises 3 a tick, and eats it within 3 px of its nose once shallower than 50.
- **The stream:** `traffic` moves one koi at a time along four waypoints under the bridge (`K_IN`, `K_OUT`). The koi nearest the stream leaves, or one arrives from off the right edge. A waypoint counts as passed once the koi is level with it. Travellers ignore food and each other. A koi that strays down the stream as far as the third waypoint turns back up it as an arriving one does, so the pond keeps its count.

## Everything else

- **Caustics and glints** (`src/light.c:animated`): each zone's six entries blend from unlit to lit by `max(cos, 0)^2`, a sixth of a turn apart, so bands sweep along the network. Glints follow the breeze (`breeze` in `src/koi.h`), two slow swells with calm between: while it blows, a cos⁴ band moves through the six entries, so bands of glints 96 px apart drift down the pond at about 11 px a second.
- **Ripples:** `lut_ripple` rings grow 9/16 px a tick (`src/raster.c:ring`).
- **Leaves, petals, pellets** (`src/sim.c:floats_step`): they fall with sway and spin, ripple on landing, then circle the pond at about 0.04 px a tick. A falling leaf is drawn larger, over a shadow quad.
- **Dragonflies** (`src/dragon.c`): they dart, hover, dip and perch; Ctrl+1 to Ctrl+4 set how many (two to start), and the extra ones fly off the nearer side or in from off the screen. Each is a body sprite over a wing sprite, with 16 headings and 3 wing frames. They share two body sprites and two wing sprites (2 and 3, 6 and 7 on AGA; 2 and 3, 4 and 5 on ECS), whose buffers the light task fills every frame (`dragon_sprites`): the hardware reads a sprite's next position words on the line after its image ends, so a second image can follow lower down. Taken top to bottom they alternate between the pairs. Three within 17 rows of each other can't all be shown, so one sits that frame out: one off the screen, else one in flight, else the last. To keep that rare they rest at different heights (`crowd`), and with more than two about none gives chase. With four, one in flight drops out about 100 times an hour, almost always for under 0.3 s. The sprite colour base is 32, so their colours come from the koi ramps.
- **Sound** (`src/synth.c`, `src/sound.c`): synthesised at startup on AGA, or on the build machine for ECS (`host/mkecsdata.c`), and played on Paula's four channels, on the side where things happen, at slightly varied pitch. The birds are kept rare so they don't grow tiresome: the warbler every 2 to 6 minutes, sparrows every 45 to 135 seconds. Keys are listed in the README.
- **How many:** the AGA version starts with four koi and the ECS version with three (`sim_set_count`). STATS keeps all nine on AGA.
- **NTSC**: the simulation counts vertical blanks, so on an NTSC machine (60 a second) the pond runs a fifth faster.

## The OCS/ECS version

`src/ecs/main_ecs.c` and `src/ecs/draw_ecs.c` replace the AGA front end and painter; the simulation (`sim.c`, `dragon.c`, `fixmath.c`) and the sound task are shared.

**The screen** is lores Extra Half-Brite: six bitplanes, the sixth halving any of the 32 colours. A user copper list reloads entries 1 to 14 in the blank before every eighth row, so each band of rows has its own 14 garden colours. Entries 15 to 31 are shared by every band: glints (15, 16, though the copper sets those again halfway down each band, so that their brightness can change down the screen), the koi and sprite colours (17 to 27), ripples (28) and the caustics (29 to 31). `support/mkpond_ecs.py` chooses each band's 14 by k-means (with their halves tied in), seeding each band from the one above so open water doesn't stripe, then dithers row by row against the 64 colours that row really shows. The light task animates the shimmer by rewriting the values of the copper's colour moves in place (`SetRGB4` on 1.3 rebuilds every copper list), and the painter flips buffers by rewriting the bitplane pointer moves the same way.

**A frame** (`paint`): the blitter puts the garden back over last frame's rectangles from a chip copy, then each koi is drawn, deepest first:

1. The body outline (every other rib, the snout and the tail fan) goes into a mask plane as exclusive-or blitter lines, one dot a row, each line's top dot cancelled first so a corner toggles once; a descending fill blit fills between the dots.
2. That mask, offset by `shx, shy`, sets plane 5 on the floor: the shadow. A koi passing over another shades it.
3. The pectoral fins are filled the same way, stippled by two blits (even rows, odd rows), and stamped in the fin colour; then the body in its base colour. A stamp is a blit a plane: where the mask is set and the above-water mask (`ecs_above`) isn't, set or clear that plane's bit for the colour.
4. Pattern patches live in body space as rib stations and widths (`ecs_looks`); each run of same-colour patches that keep apart is filled once, ANDed with the body mask, and stamped in planes 0 to 3 (every koi colour has plane 4 set and 5 clear).
5. The rim: the body mask worn back by two pixels (three deeper down) with two shifted-AND blits, subtracted from the body, sets plane 5. A deep koi is half-brite all over.
6. The eyes are two pixels.

Floaters, ripples and dragonfly shadows are plotted by the CPU; text goes through `Text()`.

**Timing**: the simulation runs every fourth frame (12.5 Hz), paced by a vertical-blank counter, above the painter in priority and below the input loop. The light task glides the dragonfly sprites between steps, then lays them out in their chip buffers as on AGA. On a real-speed A500 with 1 MB, three koi draw at about 6 frames a second.
