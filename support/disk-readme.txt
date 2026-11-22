Koi Pond 1.0
============

A koi pond in a Japanese garden at midday, seen from above. Nothing to
achieve here, just a place to rest your eyes. There are two versions:

  KoiPond     for AGA Amigas (A1200, A4000, CD32) with Kickstart 3.0+:
              256 colours, translucent fins, textured koi.
  KoiPondECS  for any Amiga from an A500 with Kickstart 1.3 and 1MB:
              64 colours of Extra Half-Brite, with the palette reloaded
              by the copper every eight lines.

Boot from this disk and it starts the right one for your machine, or
double-click either icon from Workbench: KoiPond starts KoiPondECS on
a machine without AGA. (On Kickstart 1.3, double-click KoiPondECS.) Both are smoother with an
accelerator. KoiPond starts with four koi, KoiPondECS with three.

Keys
----

  click     scatter food on the water
  0 - 9     how many koi (they come and go by the stream under the bridge)
  Ctrl 1-4  how many dragonflies
  S         sound on or off
  I         app information: credits, Kickstart, Workbench, version
  H         help
  Esc       leave (right mouse button or Q too)

From a Shell, "KoiPond STATS" prints the frame rate when you leave.

Licence
-------

Koi Pond Amiga by Diller 2026, under the GNU General Public License,
version 3 (see LICENSE). Its source is in the Source drawer; it builds
with bebbo's m68k-amigaos-gcc and Python 3 (numpy, Pillow) on another
machine, as Source/README.md explains.
