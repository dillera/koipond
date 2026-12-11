# Koi Pond for SGI: how it's built

This document covers `sgi/`, the IRIX version of Koi Pond. It turns the Amiga's top-down 320x256 pond into a 3D garden that you can walk round, drawn with OpenGL on an SGI Fuel with VPro V12 graphics. It explains:

- how the Amiga simulation is reused;
- how every layer of a frame is drawn;
- which of the V12's features and limits shaped the design;
- where the time goes.

The Amiga version is described in [how-it-works.md](how-it-works.md).

| | |
|---|---|
| ![The garden at midday](img/sgi-garden.jpg) | ![Night: paper lanterns and fireflies](img/sgi-night.jpg) |
| ![Following a koi at dusk](img/sgi-follow.jpg) | ![Under water](img/sgi-under.jpg) |

The four pictures above are drawn offscreen by the program itself at 1280x800 (`-shot`): the garden at midday, night, following a koi at dusk, and under water.

## The target

| | |
|---|---|
| Machine | SGI Fuel: R16000 at 900 MHz, IRIX 6.5.30 |
| Graphics | VPro V12 (Odyssey), 128 MB, 1920x1154 desktop |
| API | OpenGL 1.2 with SGI extensions, GLX 1.3 |
| Compiler | SGUG-RSE gcc 9.2, `-std=gnu99 -O3 -mips4 -mtune=r12000 -ffast-math` |

Three things about the V12 drive almost every rendering decision:

1. **It has no multitexture.** There is no `ARB_multitexture`, so every layer that needs its own texture is a separate pass over the same pixels. This applies to the floor's picture and the caustics on it, the koi's pattern and the caustics on its back, and the reflection on the water.
2. **It lights per pixel.** `SGIX_fragment_lighting` gives real per-pixel Phong highlights. That is what makes the water glint and the metallic koi shine. The extension has a catch, described [below](#fragment-lighting-and-its-catch).
3. **Fill rate is the bottleneck.** The CPU and the geometry engine have time to spare; most of the frame is spent filling pixels. Each extra pass, blended layer or alpha-tested leaf card costs fill.

The extensions used are:

| Extension | What it's for |
|---|---|
| `SGIX_fragment_lighting` | glints on the water, gloss on the koi and their eyes |
| `EXT_texture3D` | animated caustics, one 3D texture whose third axis is time |
| `SGIS_texture_edge_clamp` | the reflection and the cards, without edge bleed |
| GLX 1.3 pbuffers | offscreen pictures, benchmarks and sound recording |

## Building on IRIX

`sgi/Makefile` builds with RSE's gcc but links against IRIX's own `libGL`, `libGLcore`, `libX11`, `libXext` and `libaudio`.

The V12's `libGL` cannot share a process with RSE's newer Xlib. So the Makefile creates a `shim/` directory. It holds links to `/usr/include/GL`, `/usr/include/X11` and the IRIX `.so` files, and is searched first:

```make
shim:
	mkdir -p shim/include shim/lib
	ln -sf /usr/include/GL /usr/include/X11 shim/include/
	for l in GL GLcore X11 Xext; do ln -sf /usr/lib32/lib$$l.so shim/lib/; done
```

Two linker flags finish the job:

- `-Wl,--allow-shlib-undefined` lets GNU ld link against IRIX libraries without resolving all of their own dependencies.
- `-Wl,-rpath,/usr/lib32:/usr/sgug/lib32` makes `rld` find the IRIX libraries before RSE's.

`mkgarden` is a build-time tool. It paints the two large textures, [ground.rgb and caustic.bw](#textures), into `data/` as verbatim SGI image files, so any IRIX image viewer can open them.

## The simulation, unchanged

The pond's life comes from the Amiga sources, which are compiled in, not rewritten:

```c
/* sgi/life.c */
#include "../src/sim.c"
/* sgi/flies.c */
#include "../src/dragon.c"
```

They are included rather than linked because the drawing code needs to see the simulation's internal arrays: `koi[]`, `flt[]`, `rip[]` and `nextSpout`.

`src/synth.c` and `src/fixmath.c` are compiled as they are. The lookup tables that `support/mkpond.py` normally generates are computed at startup by `tables.c` from the same pond shape. These are `sintab`, `atantab`, `swim_field` and `floor_depth`.

### From the Amiga's units to the world's

The simulation works in the Amiga's 1/256-pixel fixed point, with 65536 binary-angle units to a turn. `life.c:look` converts each koi to floats:

- **Positions.** A world unit is one Amiga pixel. x is east (0 to 320), z is south (it was the Amiga's y), y is up, and the water's surface is at y = 0.
- **Angles.** Binary angles become radians.
- **Joints.** Widths come from the 12 spine joints.
- **Depth.** The Amiga pond is flat, and each koi has only a depth value from 0 to 1. `look` turns that into a real y between just under the surface and just above the floor at that point. The head leads: each joint behind it eases toward the one in front, faster when the koi swims faster, so the body bends as it dives or rises. A koi that is feeding or near the surface lifts its nose.

The 2D pond outline is the Amiga's own. `shape.c` rebuilds it as a signed distance field from ellipses joined by smooth minimum, plus a 51x43 table of wobble sampled from `mkpond.py` (`wobble.h`). The same field gives the terrain height and the pond's depth, and `tables.c` uses it to rebuild the simulation's swim field. The koi therefore swim exactly the pond that is drawn.

### Fixed step, smooth drawing

The simulation steps at 50 Hz, as on the Amiga; frames come at whatever rate the V12 manages. `main.c:advance` accumulates real time and runs whole ticks:

```c
while (acc >= TICK && n++ < 12) {
    life_tick(); flies_tick(); water_tick(rain); fx_tick(); snd_tick();
    acc -= TICK;
}
koi_pose((float)(acc / TICK));
```

`life_tick` keeps the previous and current state of each koi. `life_koi(i, a, &k)` blends between the two, with `a` the fraction of a tick that has passed. Angles are blended the short way round, so motion stays smooth at any frame rate.

Events from the simulation drive the 3D world:

- **Ripples.** Each of the Amiga's ripples, at its first step, becomes a push on the water's height field.
- **Wakes.** A koi near the surface pushes the water at its head, middle and tail, in proportion to its speed.
- **The spout's drop.** It is drawn falling and timed with `life_drip()`, so it lands on the tick its ripple starts.

## A frame

`main.c:frame` draws in this order:

| # | Pass | Why it's there |
|---|---|---|
| 1 | Reflection: sky and garden upside down, into a 512x512 texture | the water's mirror (every 2nd or 4th frame) |
| 2 | Clear depth and stencil (and colour under water) | |
| 3 | Garden display lists | opaque, vertex-lit |
| 4 | Land: the dry ground, one display list | |
| 5 | Sky dome, hills, clouds, sun or moon | drawn late at depth 1, so the depth test throws most of it away |
| 6 | Pond floor, refracted | the ground texture bent by the ripples |
| 7 | Caustics on the floor | 3D texture, multiplied over the floor |
| 8 | Koi shadows on the floor | soft strips cast along the sun |
| 9 | Weeds | waving strips |
| 10 | Koi: body, caustics on the body, eyes, fins | fragment-lit |
| 11 | Dragonflies | |
| 12 | Water surface, or the surface from below | reflection, Fresnel, glints |
| 13 | Lily pads and flowers | |
| 14 | Floating leaves, petals, food, the spout's drop | |
| 15 | Night lights and rain, or sunbeams under water | additive glows |
| 16 | Overlay: fades, help, information, frame rate | |

Above water, every pixel is covered by the garden, land, floor or sky, so the colour buffer is never cleared. Only depth and stencil are cleared, which saves a full-screen fill.

## The water

### A surface that obeys the wave equation

`water.c` keeps a height field over the pond: 162x128 points, 2 units apart, with two buffers that swap each tick. Each wet point is updated as:

```c
lap = (left + right + up + down) - 4 * h;   /* dry neighbours count as level */
next = h + (h - prev) * 0.988f + 0.11f * lap - h * 0.0012f;
```

The terms of the update do these jobs:

- **The Laplacian** spreads the waves.
- **0.988** damps them.
- **The small `-h` term** pulls the surface back to rest.

At the bank, a dry neighbour counts as the point's own height, so waves reflect off the shore instead of leaking into the land. `water_poke` pushes a smooth bump in or out. It is used for koi, drops, leaves, rain (up to five drops a tick) and the Amiga's ripples.

On top of the simulated waves there is a breeze swell: four sine wave trains, added when the surface is shaped, not simulated. Each train is `sin(kx·x + kz·z + ωt)`. Rather than call `sinf` for every vertex and train each frame, `shape_surface` uses the angle-sum identity. It fills one table of sin and cos per train along x and another along z, and then needs only multiplies per vertex:

```c
y  += sx[n][i] * cz[n][j] + cx[n][i] * sz[n][j];      /* sin(a + b) */
c   = cx[n][i] * cz[n][j] - sx[n][i] * sz[n][j];      /* cos(a + b): the slope */
```

Normals come from the central differences of the height field, plus each train's analytic slope.

### Drawing it

The surface is a vertex array of triangle strips, built once in `water_init`. The strips cover only cells with water in them. They also use only every other row of the grid: in perspective the rows bunch up, and halving them was invisible but saved geometry. The per-vertex work in `water_draw` is also skipped for points far from water (`near_wet`).

The surface is drawn as one pass that does three things at once:

1. **Reflection.** The texture is the mirror picture from pass 1. Texture coordinates are projective: each vertex is transformed by the full projection-and-view matrix on the CPU, giving `(x, y, w)` in clip space. `(x/2 + w/2, y/2 + w/2, 0, w)` is then where that vertex lies on screen, which is also where its reflection lies in the mirror picture. The ripple's normal nudges these coordinates, so the reflection wobbles:

   ```c
   wt[o][0] = px * 0.5f + w * (0.5f + nx * 0.30f);
   wt[o][1] = py * 0.5f + w * (0.5f + nz * -0.42f);
   wt[o][3] = w;
   ```

   OpenGL divides by `w` per pixel, so the projection is correct across each triangle.

2. **Fresnel.** Each vertex gets a reflectance from Schlick's approximation, `0.045 + 0.955 (1 - cos θ)^5` (somewhat boosted), as both its colour and its alpha. With `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)` this is a premultiplied blend: the mirror's colour scaled by the Fresnel term, over the floor scaled by one minus it. Looking straight down you see into the pond; at a low angle you see a mirror.

3. **Sun glints.** A fragment light adds a specular highlight to every pixel (see below). It uses shininess 120, colour from the time of day, and zero ambient and diffuse.

### The reflection pass

The mirror is the scene drawn with `glScalef(1, -1, 1)` into a 512x512 corner of the back buffer, and copied to a texture with `glCopyTexSubImage2D`. Clip plane 0 removes anything below the water, so no stone pokes up through its own reflection.

The reflection is cheaper than the main view:

- Parts of the garden marked as not `MIRRORED` are skipped, such as the small plants on the bank. They'd be a few pixels in a rippled reflection.
- It is updated every other frame, and every fourth when looking almost straight down, where little of it shows. A reflection a frame old isn't visible on moving water.

### Fragment lighting and its catch

`SGIX_fragment_lighting` is the V12's per-pixel lighting: a separate set of lights (`GL_FRAGMENT_LIGHT0_SGIX`), material and light model that are evaluated per fragment, with its result combined with the texture by `GL_LIGHT_ENV_MODE_SGIX`.

The catch: in `GL_REPLACE` mode, the V12 replaces the textured colour with the lit colour, and the "fragment colour material" follows only the primary colour. The textured detail is lost. The first koi came out flat white and the water came out milky. The fix depends on the surface:

| Surface | Light env mode | Lighting terms | Effect |
|---|---|---|---|
| koi body | `GL_MODULATE` | ambient + diffuse + specular | the pattern texture lit per pixel |
| water | `GL_ADD` | specular only (zero ambient and diffuse) | glints added on top of the reflection |
| eyes | `GL_REPLACE` | untextured, near-black, shininess 60 | a wet highlight |

The water's glint light sits low, at direction (-0.30, 0.30, -0.90), toward the north wall where the sun is. With it higher, the whole near half of the pond flared white.

### From below

Under water, `water_below` draws the same mesh from beneath, untextured and coloured per vertex. Each vertex's colour depends on the angle between the eye and the surface normal:

- Looking up steeply, you see the sky through **Snell's window**, brightest near the sun.
- At shallower angles the surface is a dim mirror of the pond, in the water's colour.

The normals' sideways components are doubled, so the ripples break up the window's edge. Exponential fog in the water's colour does the rest. Sunbeams (`fx_rays`) are additive quads that slant along the sun's direction. They fade with distance from the eye, so they never show as flat cards.

Crossing the surface, between the under-water view and any other, fades to black and back. The camera, fog and near plane all change at once, and the fade hides the switch.

## The pond floor and the land

`ground.rgb` is one 2048x2048 picture of the whole 520x520-unit garden. It covers the moss, the gravel garden, the pebble beach, sunk and fallen maple leaves, flowers and the pond floor. `mkgarden` paints it with the sunlight already in it:

- **Cast shadows.** Every rock, bush, plank, the lantern, the spout, the walls, the pine and the maple casts a shadow onto the ground. Each shadow is a capsule swept from the object's base to its top along the sun's slant. The maple's shadow is 1500 single leaves, so sunlight comes through it in spots.
- **Slopes.** On land, slopes facing the sun are brightened and those facing away are darkened.
- **Under water.** The floor's colour fades into the water's colour with depth, red first, as in real water. The shadow lookup is moved along the sun's slant by the depth, so underwater shadows fall where they would.

The ground is a 105x105 grid of points 5 units apart, with heights from `terrain_y`. Squares wholly on land are compiled once into a display list. Squares with any water are drawn every frame from an interleaved `T2F_C4UB_V3F` array, because their texture coordinates and colours change:

- **Refraction.** Each wet point's texture coordinates are moved by the water's slope above it, times the depth. The floor seems to sway under the ripples, more where it's deeper.
- **Focusing.** The water's Laplacian at that point brightens the floor under a hump and darkens it under a hollow, as a lens would.

### Caustics

The net of light on the floor is a 3D texture, 128x128x32, 8-bit luminance. Its third axis is time.

`mkgarden` makes it by simulating the light:

1. For each of 32 time steps, it drops a 384x384 grid of rays through a surface made of 14 waves.
2. Each ray is bent by the slope and splatted, bilinearly, where it lands.
3. Where rays bunch up, the light is bright. A small blur and a curve make sharp threads.

Every wave has a whole number of cycles across the tile and makes a whole number of turns in the loop, so the texture tiles in space and loops in time. `GL_REPEAT` on all three axes then makes it endless. The r coordinate is `now * 0.22` and the hardware blends between time slices.

Caustics are a second pass over the floor, with the same vertices:

```c
glBlendFunc(GL_DST_COLOR, GL_ONE);   /* dst = dst * (1 + caustic) */
glDepthFunc(GL_EQUAL);               /* only where the floor already is */
```

The per-vertex colour sets the caustics' strength. It is zero on land and fades in from the bank. The s and t coordinates use the floor's own refraction offsets, so the net moves with the ripples. The same pass is drawn over each koi's back, weighted by how much the normal faces up.

## The koi

### A body around the spine

`koi3d.c` turns each koi's 12-joint spine into a tube.

1. **The swimming wave.** This is the Amiga's `build_pose` wave, with the same constants: a travelling sine of 5400 binary-angle units per joint. Its envelope grows from head to tail as `(24 + 232 i²/121) / 256`. It is applied across the spine.
2. **Refraction.** From above water, each joint is moved by the water's slope times its depth. The koi bend under the ripples, just as the floor does.
3. **Smoothing.** A Catmull-Rom spline through the joints gives two rings per joint. Four snout rings close the head into a rounded nose. The radius follows `sqrt(1 - 0.9985 q³)`, which leaves no hole at the tip.
4. **Rings.** That makes 27 rings in all, each of 14 sides plus a seam vertex. The width comes from the simulation's joint widths. The height comes from a profile (`hprof`): deepest behind the head, slimming toward the tail. The back is a little fuller than the belly.
5. **A frame per ring.** Each ring has its own frame: tangent, left and up. The frame is rolled into turns by up to 0.35 radians, so a koi banks as it turns.
6. **The tail.** The last two rings are pinched (×0.85, ×0.30), so the body closes to an edge where the tail fin starts.

Normals combine the ring's elliptical cross-section with a small tangent term. The term is large at the nose, so the snout shades as a dome rather than a cylinder.

### Skin

Each koi's texture is 256x128 and is painted at startup from the Amiga's own 64x16 pigment map for that fish. Its pattern is therefore the same pattern as on the Amiga, much finer. `paint` takes four steps:

1. **Warping the lookup.** The lookup into the pigment map is warped by two octaves of noise, so patches have organic edges, not 64x16 blocks.
2. **Mixing the pigments.** The four nearest pigments are weighted bilinearly, then each weight is raised to the fourth power and normalised. This keeps the borders between colours sharp but anti-aliased, where plain bilinear filtering would give muddy gradients.
3. **Paling the belly.** Colour lies on the back and pales toward a creamy belly.
4. **Adding detail.** The scales are staggered rows of overlapping arcs from the gills back. They darken their edges, or for metallic varieties (Yamabuki, Platinum, Kujaku) they are given a sheen; Asagi has a net of pale-edged scales. The paint also adds a gill line, nostrils and a darker line down the back.

The skin is drawn with fragment lighting in `GL_MODULATE` mode, using shininess and specular strength per variety: metallic koi are glossier and brighter. Per-vertex colour multiplies in **depth tint**, a per-channel Beer–Lambert term `exp(-k · depth)`. Red is absorbed fastest (k = 1.70), green and blue less (0.80 and 0.85), so deep koi go blue-green as they would in real water.

### Fins, eyes and shadow

- **Fins** are alpha-blended quads with a texture of rays thinning toward a ragged edge, tinted with the Amiga's fin colours for that koi.
  - The **tail** is a forked fan of five rays. It swings behind the body wave with a phase lag and is leant over so that it shows from above.
  - The **dorsal fin** is laid down at speed.
  - The **pectoral fins** paddle with the simulation's fin phase. They spread wide when the koi is slow and fold when it is fast.
  - Smaller **pelvic fins** sit half hidden underneath.
- **Eyes** are a small sphere from a display list, scaled and placed on the head frame.
- **The shadow** is a strip that follows the body and tail. It is projected onto the floor along the sun's slant by the koi's height above the floor, and drawn with a soft-edged texture and polygon offset. It fades as the koi rises and under cloud.

Koi are sorted deepest first each frame, so a fin blends over whatever swims beneath it.

## The garden

`garden.c` builds the stones, walls, zig-zag bridge, stone lantern, bamboo spout, azaleas, irises, bamboo grove, pine and maple from a handful of primitives:

- `beam`, boxes;
- `tube`, tapered cylinders;
- `lathe`, surfaces of revolution, such as the lantern;
- `lump`, noise-displaced ellipsoids, with moss on the upward faces and darker wet stone at the waterline.

Foliage is made of alpha-tested cards: `card` makes one quad facing a given normal and `tuft` makes two crossed quads. They use procedurally painted textures of maple leaves, azalea leaves and flowers, pine needles, bamboo leaves and grass. Every texture in the program is made at startup in `tex.c`, except the two that `mkgarden` paints; there are no image assets.

### Display lists, and stitching strips

Every part is compiled once into a display list. They are listed in a table of `{ make, arg, texture, flags, name }`. The flags decide where each part is drawn:

| Flag | Meaning |
|---|---|
| `MIRRORED` | drawn in the reflection |
| `LEAVES` | drawn with alpha test (`GL_GREATER 0.5`) |
| `WET` | drawn when the camera is under water; only the bridge, the rocks and the far shore are |

On the V12, each `glBegin` costs about as much as a hundred vertices, even inside a display list, and a part such as the rocks or the bamboo is made of hundreds of tiny strips. `strip_begin`, `strip_vertex` and `strip_end` therefore join a part's strips into one long `GL_TRIANGLE_STRIP`. They repeat the last vertex of one strip and the first of the next, making degenerate triangles that draw nothing. `card` and `tuft` likewise emit vertices into a single open `GL_QUADS`. In the end this made no measurable difference to the frame rate, because the frame is limited by fill (see [Performance](#performance)).

The garden is lit with fixed-function vertex lighting: `GL_LIGHT0` is the sun, and colour material takes per-vertex colours. Per-pixel lighting would cost fill that the garden doesn't need.

## The sky and the time of day

`sky.c` holds three moods: midday, dusk and night. Each is a struct of floats: sun and ambient colour, ground tint, zenith and horizon, cloud colour, the water's colour from below, and strengths for caustics, glints, stars, moon, sunniness and lantern glow. The struct is treated as an array of floats and eased toward the target mood every frame, so pressing T cross-fades the whole world over a few seconds.

Rain is mixed in on top. It moves sky, sun, ambient and ground toward a cool grey of the same brightness, dims caustics and glints, hides stars and moon, and fades in the rain streaks and rain sounds.

The sky itself is drawn as follows:

- **The dome** is a hemisphere of strips coloured from horizon to zenith, centred on the eye.
- **Stars** are 700 points that twinkle at night.
- **The sun or moon** is an additive glow over the north wall.
- **Clouds** are a flat sheet of tiling cloud texture that drifts and fades with distance.
- **The hills** are a ring of painted far hills with a snow-capped mountain to the north.

It is drawn after the garden with `glDepthRange(1, 1)` and depth writes off. It is at infinity whenever it's drawn, so the depth test rejects every sky pixel behind something already drawn. Drawn first, it would fill the whole screen and then be painted over.

## Night

At night, `fx.c` adds the following:

- **Paper lanterns.** Five float on the pond, drift round it with the current, push off the banks and each other, and bob on the ripples.
- **Glows.** The lanterns, the stone lantern's six windows and 42 fireflies have camera-facing additive glows. The fireflies pulse slowly, each on its own clock.
- **Light on the ground.** A pool of light lies under each lantern on the water, and a patch from the stone lantern lies on the moss. The patch follows the ground's height so that it lies on the slope.

All of these are drawn with `GL_SRC_ALPHA, GL_ONE` and depth writes off, so they add light and need no sorting. The lanterns also appear in the reflection.

## Sound

`sound.c` plays through the IRIX Audio Library: a 16-bit stereo `ALport` at the default output's rate (48 kHz on the Fuel), with a queue of 11025 frames.

There is no audio thread. Every frame, `snd_pump` asks `alGetFillable` how much room there is and mixes that much. The quarter-second queue rides out slow frames.

The mix has these sources:

- **The Amiga's sounds.** These are the samples that `src/synth.c` makes: drips, laps, a wooden tock, a warbler, a sparrow and a plop. They play when the simulation calls `sound_event`, panned by where on the pond they happen, with a little random pitch.
- **A koto.** Karplus–Strong plucked strings play in the Japanese *in* scale (D, E♭, G, A, B♭), wandering mostly by step in short phrases.
- **Rain.** This is noise through two one-pole filters, with extra drips.
- **Bell crickets at night.** These are two sine oscillators (phase accumulators read through the Amiga's sine table), each gated in a *riiin* rhythm and panned to opposite sides.
- **Air.** Two short cross-fed echoes give the garden some space.

`-record file -after secs` runs the simulation and mixer without a display and writes raw 16-bit stereo, so the mix can be checked without a speaker.

## The window, and testing without one

`main.c` uses Xlib and GLX directly:

- **Full screen** is a window the size of the display, with `_MOTIF_WM_HINTS` set to ask 4Dwm for no frame.
- **Keyboard focus** needs an `XWMHints` input hint, or 4Dwm may not give the window the keyboard.
- **The cursor** hides after a few seconds of stillness.

The program can also render offscreen. `-shot`, `-bench` and `-record` create a GLX 1.3 pbuffer the size of the screen instead of a window. Every picture in this document, and every timing below, came from a pbuffer, without using the Fuel's display:

- `-shot file.rgb -view n -time n -after secs` runs the simulation for that long and writes the frame as an SGI image.
- `-bench frames` times that many frames.
- Building with `-DPROF` puts a `glFinish` and a timer between every pass of the frame and every garden part, and prints milliseconds per pass. This is how the costs above and below were found.

Rendering into a pbuffer also exposed a texture-memory problem. At 1920x1154 the framebuffer takes so much of the V12's 128 MB that a 2048x2048 RGB8 ground texture doesn't fit. Two things make this hard to catch:

- `glTexImage2D` doesn't fail.
- `GL_OUT_OF_MEMORY` appears only after something is drawn with the texture and `glFinish` is called. Until then the ground simply renders white.

`tex_init` therefore uploads the ground, draws a triangle with it, calls `glFinish` and checks `glGetError`. If it failed, it tries again with `GL_RGB5`, then with the largest mip level left out (1024x1024).

## Performance

Milliseconds per frame, measured in a pbuffer on the Fuel with the default settings:

| View | 1920x1154 | 1280x800 |
|---|---|---|
| The garden | 65 | 43 |
| From above | 52 | 35 |
| Following a koi | 65 | 42 |
| From the veranda | 89 | 55 |
| Under water | 55 | 33 |

The veranda is the slowest because it looks across the pond at a low angle, through the most foliage. From above and under water are the quickest. From above, the camera looks down past most of the foliage; under water, only the parts marked `WET` are drawn, and fog hides the rest.

These are the ways the code saves fill and work:

- **Drawing the sky last** at depth 1, and not clearing colour.
- **Updating the reflection less often**, and leaving out small plants.
- **Using every other row of the water mesh**, and skipping per-vertex work away from water.
- **Bilinear mipmapping** (`GL_LINEAR_MIPMAP_NEAREST`). Trilinear costs the V12 about twice as much.
- **Drawing only the `WET` parts under water.**

These changes made no measurable difference, which is how we know the V12 is fill-bound:

- **Lighting.** Turning vertex lighting off made no difference.
- **Colour material.** Dropping it didn't either.
- **Stitching strips** into one per part.
- **A smaller render target.** Drawing at a lower resolution and stretching the result to the screen with `glCopyTexSubImage2D` gained nothing, so it was taken out.

The cost is in the pixels:

- **Alpha-tested leaf cards** overlap many times over.
- **The floor is drawn twice:** once for the picture and once for the caustics.
- **The water** is a blended, per-pixel-lit layer over all of it.

A smaller window is the most effective way to speed it up. `-window 1280x800` runs about half as fast again as full screen.

## Files

| File | What it does |
|---|---|
| `main.c` | X11/GLX window or pbuffer, camera and views, keys and mouse, the frame, the overlay |
| `life.c` | `src/sim.c` compiled in; Amiga units to floats; depth; blending between ticks |
| `flies.c` | `src/dragon.c` compiled in, the same way |
| `tables.c` | the tables `mkpond.py` would have made |
| `shape.c`, `shape.h`, `wobble.h` | the pond's outline, terrain, where everything stands; noise |
| `water.c` | wave equation, surface, reflection, Fresnel, glints; floor, refraction, caustics; land |
| `koi3d.c` | koi bodies, skins, fins, eyes, shadows |
| `garden.c` | everything that stands in the garden, as display lists; pads, lilies, weeds |
| `sky.c` | moods, rain, sky, sun, moon, stars, clouds, hills |
| `fx.c` | floating leaves and food, dragonflies, rain, lanterns, fireflies, sunbeams |
| `tex.c` | SGI image loading, mipmapping, the procedural textures |
| `sound.c` | the mixer and IRIX audio |
| `mkgarden.c` | build time: the ground and the caustics |
