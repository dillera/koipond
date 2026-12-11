# Koi Pond for SGI: IRIX 6.5, OpenGL 1.2 (VPro), SGUG-RSE's gcc. Run on the
# IRIX machine, in this directory:  gmake   then  ./koipond
#
# Links IRIX's own X11 and GL: the V12's libGL can't share a process with
# RSE's Xlib, so a directory of links puts IRIX's first.

CC      = /usr/sgug/bin/gcc
CFLAGS  = -std=gnu99 -O3 -mips4 -mtune=r12000 -ffast-math -fno-strict-aliasing -Wall -Wno-unused -Wno-missing-braces \
          -I../host -I../src -Ishim/include -D_SGI_MP_SOURCE
LIBS    = -Lshim/lib /usr/lib32/libaudio.so -lGL -lGLcore -lX11 -lXext -lm \
          -Wl,--allow-shlib-undefined -Wl,-rpath,/usr/lib32:/usr/sgug/lib32
OBJS    = main.o life.o flies.o water.o koi3d.o garden.o sky.o fx.o sound.o tex.o shape.o tables.o fixmath.o synth.o

all: koipond data/ground.rgb

koipond: shim $(OBJS)
	$(CC) -o $@ $(OBJS) $(LIBS)

$(OBJS): koigl.h shape.h wobble.h | shim
%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<
%.o: ../src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<
life.o: ../src/sim.c
flies.o: ../src/dragon.c

shim:
	mkdir -p shim/include shim/lib
	ln -sf /usr/include/GL /usr/include/X11 shim/include/
	for l in GL GLcore X11 Xext; do ln -sf /usr/lib32/lib$$l.so shim/lib/; done

mkgarden: mkgarden.c shape.c shape.h wobble.h
	$(CC) -std=gnu99 -O3 -mips4 -ffast-math -o $@ mkgarden.c shape.c -lm

data/ground.rgb: mkgarden
	mkdir -p data
	./mkgarden data

clean:
	rm -rf *.o koipond mkgarden data shim
