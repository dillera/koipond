# Koi Pond for SGI

The Amiga's koi pond as a garden in OpenGL, for IRIX 6.5 on VPro graphics
(written on a Fuel with a V12). The koi and dragonflies are the Amiga's:
`../src/sim.c`, `dragon.c` and `synth.c` are compiled in unchanged. What's
new is how they're drawn.

Build on the SGI with SGUG-RSE's gcc and GNU make, then run:

    cd sgi
    gmake
    ./koipond

It fills the screen; `-window 1280x800` doesn't, and is quicker. `-h` lists
the other options.

| Key | |
|---|---|
| click | scatter food |
| drag | look round (right drag or wheel: nearer, further) |
| 0 - 9 | how many koi |
| Ctrl 1 - 4 | how many dragonflies |
| V or space, F1 - F5 | another view: garden, above, following a koi, veranda, under water |
| T | midday, dusk, night |
| R | rain |
| S, M | sound; a koto |
| A | take the tour |
| D | frames a second |
| I, H | information, help |
| Esc | leave |

## How it's drawn

- **Water** is a wave equation on a 2-unit grid, pushed by koi, drops,
  leaves and rain. It reflects the garden (drawn upside down into a texture),
  more the lower you look, with the sun's glints lit per pixel by
  `SGIX_fragment_lighting`.
- **The floor** is seen bent through the ripples, under a net of caustics
  in a 3D texture. `mkgarden` paints both at build time.
- **Koi** are skinned along the simulation's spines, with patterns from the
  Amiga's pigments and scales added.

The V12 has no multitexture, so each of these is a pass, and fill rate
limits the frame rate. At full size the ground doesn't fit in texture
memory at 24 bits; `tex.c` then uses 16.

`-shot file.rgb -view n -time n -after secs` draws a picture offscreen,
`-bench frames` times it, and `-record file` writes the sound to a file.

The whole design, pass by pass, is in [docs/sgi-opengl.md](../docs/sgi-opengl.md).
