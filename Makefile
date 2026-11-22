# Koi Pond: an ambient koi pond for AGA Amigas (A1200/A4000/CD32,
# Kickstart 3.0+). Needs bebbo's m68k-amigaos-gcc and Python 3 with numpy
# and Pillow for the garden painter.
#
#   make            build/KoiPond + KoiPond.info
#   make adf        build/KoiPond.adf, a bootable floppy to share
#   make ecs        build/KoiPondECS: the OCS/ECS version (A500, Kickstart 1.3+)
#   make preview    run the pond on this machine; frames in build/frames
#   make sounds     the synthesised sounds as WAV files in build/sounds
#   make test       c2p and renderer checks on this machine
#   make doc        docs/koipond.pdf, how both versions work (pdflatex)

PROGRAM := KoiPond
CC      := m68k-amigaos-gcc
CFLAGS  := -std=gnu99 -Wall -Wno-missing-braces -O2 -m68020 -mtune=68030 \
           -msoft-float -fomit-frame-pointer -mcrt=nix20 -Isrc
# libnix for the 68000, whose startup doesn't quit on a 68000 as the
# 68020 one does: launch.c then hands over to KoiPondECS there
LDFLAGS := -m68000 -msoft-float -mcrt=nix20

CORE := src/sim.c src/scene.c src/raster.c src/c2p.c src/fixmath.c src/light.c src/synth.c src/dragon.c
SRCS := $(CORE) src/launch.c src/main.c src/sound.c src/about.c
GEN  := build/gen/pond_data.c
OBJS := $(SRCS:src/%.c=build/obj/%.o) build/obj/gen/pond_data.o build/obj/gen/build.o
HEADERS := $(wildcard src/*.h)

HOSTCC     := cc
HOSTCFLAGS := -DHOST_STATS -O2 -Wall -Wno-missing-braces -Wno-unused-function -Ihost -Isrc

all: build/$(PROGRAM) build/$(PROGRAM).info

# No -lamiga here: the driver adds it after libnix
build/$(PROGRAM): $(OBJS)
	$(CC) -o $@ $(OBJS) $(LDFLAGS)

build/obj/%.o: src/%.c $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

build/obj/launch.o: src/launch.c
	@mkdir -p $(dir $@)
	$(CC) $(subst -m68020,-m68000,$(CFLAGS)) -c -o $@ $<

build/obj/gen/%.o: build/gen/%.c src/pond.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(GEN): support/mkpond.py
	@mkdir -p $(dir $@)
	python3 support/mkpond.py $@ build/garden.png

# the commit being built, for the info panel; rewritten only when it
# changes, so an unchanged tree doesn't relink
build/gen/build.c: FORCE
	@mkdir -p $(dir $@)
	@v=$$(git describe --always --dirty --exclude='*' 2>/dev/null || echo unknown); \
	 d=$$(git log -1 --format=%cs 2>/dev/null); \
	 printf 'const char koi_build[] = "%s%s";\n' "$$v" "$${d:+ ($$d)}" > $@.new; \
	 if cmp -s $@.new $@; then rm $@.new; else mv $@.new $@; fi

build/$(PROGRAM).info: art/icon.png support/mkicon.py
	@mkdir -p build
	python3 support/mkicon.py art/icon.png $@

adf: build/KoiPond.adf

build/KoiPond.adf: build/$(PROGRAM) build/$(PROGRAM).info build/KoiPondECS build/KoiPondECS.info support/mkadf.sh \
                   support/startup-sequence support/disk-readme.txt art/readme.png support/mkicon.py
	support/mkadf.sh $@

# ---- OCS/ECS: 68000, Kickstart 1.3, sliced Extra Half-Brite
ECS_CFLAGS := -std=gnu99 -Wall -Wno-missing-braces -O2 -m68000 -msoft-float \
              -fomit-frame-pointer -mcrt=nix13 -DKOI_ECS -Isrc -Isrc/ecs
ECS_SRCS := src/sim.c src/fixmath.c src/dragon.c src/sound.c src/about.c \
            src/ecs/main_ecs.c src/ecs/draw_ecs.c
ECS_OBJS := $(ECS_SRCS:src/%.c=build/obj-ecs/%.o) build/obj-ecs/gen/pond_ecs_data.o \
            build/obj-ecs/gen/ecs_made.o build/obj-ecs/gen/build.o
ECS_GEN  := build/gen/pond_ecs_data.c

ecs: build/KoiPondECS build/KoiPondECS.info

# the garden and the sounds load straight into chip RAM
build/KoiPondECS: $(ECS_OBJS) support/chiphunk.py
	$(CC) -o $@ $(ECS_OBJS) -m68000 -msoft-float -mcrt=nix13 -Wl,-Map=build/KoiPondECS.map
	python3 support/chiphunk.py $@ build/KoiPondECS.map

build/obj-ecs/%.o: src/%.c $(HEADERS) $(wildcard src/ecs/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(ECS_CFLAGS) -c -o $@ $<

build/obj-ecs/gen/%.o: build/gen/%.c src/ecs/pond_ecs.h
	@mkdir -p $(dir $@)
	$(CC) $(ECS_CFLAGS) -c -o $@ $<

$(ECS_GEN): support/mkpond.py support/mkpond_ecs.py
	@mkdir -p $(dir $@)
	python3 support/mkpond.py --ecs $@ build/garden-ecs.png

# the sounds and the dragonfly sprites, made here: a 68000 would take
# minutes over them
build/gen/ecs_made.c: build/host/mkecsdata
	build/host/mkecsdata $@

build/host/mkecsdata: host/mkecsdata.c src/synth.c src/dragon.c $(HEADERS) $(GEN)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ host/mkecsdata.c src/synth.c src/dragon.c src/fixmath.c $(GEN)

# Workbench 1.3's pens: 0 blue, 1 white, 2 black, 3 orange
build/KoiPondECS.info: art/icon.png support/mkicon.py
	python3 support/mkicon.py --pens 0,2,1,0 art/icon.png $@

build/host/preview: host/preview.c $(CORE) $(GEN) $(HEADERS)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ host/preview.c $(filter-out src/c2p.c,$(CORE)) $(GEN)

build/host/synthtest: host/synthtest.c src/synth.c src/synth.h $(GEN)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ host/synthtest.c src/synth.c $(GEN)

sounds: build/host/synthtest
	@mkdir -p build/sounds
	build/host/synthtest build/sounds

build/host/c2ptest: host/c2ptest.c src/c2p.c $(HEADERS)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ host/c2ptest.c

preview: build/host/preview
	@mkdir -p build/frames
	rm -f build/frames/*.ppm
	build/host/preview build/frames 1200 100

test: build/host/c2ptest build/host/preview
	build/host/c2ptest
	@mkdir -p build/frames
	build/host/preview build/frames 2000 100000

doc: docs/koipond.pdf

docs/koipond.pdf: docs/koipond.tex docs/img/aga.png docs/img/ecs.png
	cd docs && pdflatex -interaction=nonstopmode -halt-on-error koipond.tex >/dev/null && \
	  pdflatex -interaction=nonstopmode -halt-on-error koipond.tex >/dev/null

clean:
	rm -rf build docs/koipond.aux docs/koipond.log docs/koipond.out docs/koipond.toc

FORCE:

.PHONY: all adf ecs doc preview sounds test clean FORCE
