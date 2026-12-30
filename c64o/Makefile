OSCAR64_DIR ?= $(if $(wildcard ../../oscar64-opt/oscar64-turbo/bin/oscar64),../../oscar64-opt/oscar64-turbo,../../oscar64-turbo)
OSCAR64_INCLUDE ?= $(OSCAR64_DIR)/include
OSCAR64 ?= $(if $(wildcard $(OSCAR64_DIR)/bin/oscar64),$(OSCAR64_DIR)/bin/oscar64,oscar64)

# Which flight model ppilot and fpilot are built with (docs/flight.md 1). The
# arcade model ships, in both. The angle-of-attack model shipped from
# 2026-10 to 2026-11-05 and is still in flight.cc, behind __FLIGHT_AOA__, and
# still covered by the host suite - `make -C c64o/test test-both` - but it
# cannot fly a loop (docs/flight.md 9), so it is back to the arcade one.
#
#   make prg               the arcade model
#   make prg FLIGHT_AOA=1  both with the angle-of-attack model
FLIGHT_AOA ?= 0
ifeq ($(FLIGHT_AOA),1)
FLIGHT_MODEL = -D__FLIGHT_AOA__
endif

# A stamp holding the model the last build used, so that switching the flag
# rebuilds. Without it make sees the same sources and hands back the binary it
# already had - which is a silent wrong answer, and the worst kind for a flag
# whose whole purpose is comparing the two.
FLIGHT_STAMP = .flight_model
$(shell [ "$$(cat $(FLIGHT_STAMP) 2>/dev/null)" = "$(FLIGHT_AOA)" ] || \
	echo "$(FLIGHT_AOA)" > $(FLIGHT_STAMP))

PPILOT_PROGRAM = ppilot
# Fighter Pilot: a different game on the same engine, with air-to-air combat
# and missions of its own. Also built from ppilot.cc, with -D__FPILOT__, which
# swaps pmission.cc for fmission.cc (mission.h), puts its own name on the menu,
# embeds fpanel's art for ppanel's (view.cc) and adds the other aircraft
# (opponent.h, docs/planes.md). The flight model is FLIGHT_AOA's, as
# ppilot's.
#
# No debug view: it is built without $(DEBUG) whatever that is set to, so the
# D key, the stage counters behind it and the code that prints them are not
# in it. That is about 1.9 KB, which opponents and combat need more.
FPILOT_PROGRAM = fpilot
# The instrument panel art, compressed by the root Makefile's ppanel and fpanel
# targets (png2koa.py --lzo-out) rather than by #embed. Each also embeds
# a slice of its .koa itself, the digits of the panel's counter (gfx.cc).
PPANEL_LZO = ppanel_bitmap.lzo ppanel_screen.lzo ppanel_color.lzo
FPANEL_LZO = fpanel_bitmap.lzo fpanel_screen.lzo fpanel_color.lzo
PPILOT_SRC = \
		bcd.cc \
		bcd.h \
		benchmark.h \
		benchmark.cc \
		bool.h \
		box.h \
		box.cc \
		box_asm.h \
		box_asm.cc \
		boxdefs.h \
		boxdefs.cc \
		chardefs.h \
		chardefs.cc \
		cia.h \
		cpu.h \
		cpu.cc \
		clouddef.h \
		clouddef.cc \
		clouds.h \
		clouds.cc \
		clouds_asm.h \
		clouds_asm.cc \
		color.h \
		fmath.h \
		fmath.cc \
		gfx.h \
		gfx.cc \
		gfx_chars.bin \
		help.h \
		help.cc \
		keys.h \
		keys.cc \
		landmarks.h \
		landmarks.cc \
		mem.h \
		mem.cc \
		map.h \
		map.cc \
		mapdefs.h \
		mapdefs.cc \
		menu.h \
		menu.cc \
		flight.h \
		flight.cc \
		mission.h \
		pmission.cc \
		fmission.cc \
		music.h \
		music.cc \
		musicdef.h \
		musicdef.cc \
		msg.h \
		msg.cc \
		panel.h \
		panel.cc \
		panel_asm.h \
		panel_asm.cc \
		ppilot.cc \
		poly.h \
		poly.cc \
		poly_asm.h \
		poly_asm.cc \
		render.h \
		render.cc \
		render_asm.h \
		render_asm.cc \
		roll.h \
		roll.cc \
		print.h \
		print.cc \
		screen.h \
		screen.cc \
		sid.h \
		sim.h \
		sim.cc \
		sound.h \
		sound.cc \
		sound_asm.h \
		sound_asm.cc \
		spritedef.h \
		spritedef.cc \
		spritedef.bin \
		timer.h \
		timer.cc \
		career.h \
		career.cc \
		failure.h \
		failure.cc \
		debrief.h \
		debrief.cc \
		sprites.h \
		sprites.cc \
		sprites_asm.h \
		title.h \
		title.cc \
		titledef.h \
		titledef.bin \
		ftitledef.bin \
		vec.h \
		vec.cc \
		vec_asm.cc \
		vec_lut.h \
		vec_lut.cc \
		vic.h \
		view.h \
		view.cc \
		rain.h \
		rain.cc \
		world.h \
		world.cc \
		world_asm.h \
		world_asm.cc \
		world_map.cc

# Other aircraft (docs/planes.md): fpilot only, see opponent.h.
OPPONENT_SRC = \
		planedef.h \
		planes.h \
		planes.cc \
		planes_asm.h \
		planes_asm.cc \
		opponent.h \
		opponent.cc \
		opponent_asm.h \
		opponent_asm.cc \
		gun.h \
		gun.cc \
		gun_asm.h \
		gun_asm.cc \
		damage.h \
		damage.cc

POLYDEMO_PROGRAM = polydemo
POLYDEMO_SRC = \
		bcd.cc \
		bcd.h \
		benchmark.h \
		benchmark.cc \
		bool.h \
		cia.h \
		cpu.h \
		cpu.cc \
		fmath.h \
		fmath.cc \
		gfx.h \
		gfx.cc \
		gfx_chars.bin \
		keys.h \
		keys.cc \
		mem.h \
		mem.cc \
		print.h \
		print.cc \
		poly.h \
		poly.cc \
		poly_asm.h \
		poly_asm.cc \
		polydemo.cc \
		sid.h \
		sound.h \
		sound.cc \
		sound_asm.h \
		sound_asm.cc \
		sprites.h \
		sprites.cc \
		sprites_asm.h \
		vec.h \
		vec_asm.cc \
		vec_lut.h \
		vec_lut.cc \
		world.h \
		world.cc \
		world_asm.h \
		world_asm.cc \
		world_map.cc

VECDEMO_PROGRAM = vecdemo
VECDEMO_SRC = 	benchmark.h \
		bcd.cc \
		bcd.h \
		benchmark.cc \
		bool.h \
		print.h \
		print.cc \
		vec.h \
		vec.cc \
		vec_asm.cc \
		vec_lut.h \
		vec_lut.cc \
		vecdemo.cc

VECTEST_PROGRAM = vectest
VECTEST_SRC = 	benchmark.h \
		bcd.cc \
		bcd.h \
		benchmark.cc \
		bool.h \
		print.h \
		print.cc \
		vec.h \
		vec.cc \
		vec_asm.cc \
		vec_lut.h \
		vec_lut.cc \
		vectest.cc

# The opponent-sprite renderer of docs/planes.md on its own: default character
# mode, one aircraft on up to four sprites, keys to fly it, cycles on screen.
# planedef.h is generated from lib/planes.py by `make planes` at the top.
PLANEDEMO_PROGRAM = planedemo
PLANEDEMO_SRC = benchmark.h \
		benchmark.cc \
		bcd.h \
		bcd.cc \
		keys.h \
		keys.cc \
		planedef.h \
		planes.h \
		planes.cc \
		planes_asm.h \
		planes_asm.cc \
		print.h \
		print.cc \
		vec.h \
		vec.cc \
		vec_asm.cc \
		vec_lut.h \
		vec_lut.cc \
		planedemo.cc

ifeq ($(origin CC),default)
CC = $(OSCAR64)
endif
# -g is not optional here: it emits the .asm and .map that ZPCHECK reads.
# NUM_IRQS sizes oscar64's raster IRQ tables for the split's three (gfx.cc).
# tools/bench.sh and tools/make_shots.sh repeat these flags.
CFLAGS = -ii=${OSCAR64_INCLUDE} -D__OSCAR64__ -DNUM_IRQS=3 -g -xz
# -Oo runs the outliner over everything; the per-frame render and math files
# opt back out with #pragma optimize(nooutline), since there a JSR/RTS per
# extracted sequence costs more than the bytes are worth.
OPTFLAGS = -O2 -Op -Oa -Oi -Oz -Oo

# Clouds, on by default in both ppilot and ppilotd. Build with CLOUDS= to leave
# them out: world.cc then never includes clouds.h, so the #pragma compile chain
# that pulls in clouds.cc and clouddef.cc is never entered and neither the code
# nor the hash tables reach the binary. Useful for measuring what they cost,
# and for bisecting anything that only misbehaves with sprites on screen.
CLOUDS ?= -D__ENABLE_CLOUDS__
LANDMARKS ?= -D__ENABLE_LANDMARKS__

# Sound and the debug view. Both on by default: ppilot.prg is one binary again,
# so the V key and the D/Z/X keys are all in it. They were two binaries for a
# while - the debug build was the one with the room for the benchmark counters -
# and the flags stayed because the merged build still has to fit. Build with
# SOUND= or DEBUG= to leave one out and measure what it costs, the same dial
# CLOUDS= is. fpilot never has the debug view; see FPILOT_PROGRAM.
SOUND ?= -D__ENABLE_SOUND__

# Viewport colour schemes per mission (docs/color_schemes.md). Always on in
# ppilot; in fpilot, enabled together with ground flak and missions 13-16 when
# FPILOT_EXTENDED=1 (auto-detected for oscar64-turbo >= 12, 0 on older turbo
# builds and vanilla oscar64).
COLOR_SCHEMES ?= -D__ENABLE_COLOR_SCHEMES__
DEBUG ?= -D__ENABLE_DEBUG__

FPILOT_EXTENDED ?= $(shell v=$$($(CC) -v 2>&1 | sed -n 's/.*-turbo\.\([0-9][0-9]*\).*/\1/p' | head -n 1); [ "$${v:-0}" -ge 12 ] && echo 1 || echo 0)
ifeq ($(FPILOT_EXTENDED),1)
FPILOT_EXT_FLAGS = -D__FPILOT_EXTENDED__ $(COLOR_SCHEMES)
endif
FPILOT_EXT_STAMP = .fpilot_ext
$(shell [ "$$(cat $(FPILOT_EXT_STAMP) 2>/dev/null)" = "$(FPILOT_EXTENDED)" ] || \
	echo "$(FPILOT_EXTENDED)" > $(FPILOT_EXT_STAMP))


# mem.h widens the zeropage region below oscar64's default, into space the
# compiler's own spilled temporaries grow into. Nothing in oscar64 checks that,
# and an overrun corrupts globals silently, so every link is followed by this.
PYTHON ?= python3
ZPCHECK = $(PYTHON) ../tools/check_zeropage.py
# Raster handlers run on top of the main line, so they must not touch oscar64's
# runtime zero page. Nothing in the compiler checks that and the failure mode is
# a scrambled screen with no obvious cause, so every link is followed by this
# too. See the header of the script.
IRQCHECK = $(PYTHON) ../tools/check_irq_zp.py
MATHCHECK = $(PYTHON) ../tools/check_mul_div.py
# Until mem_init() banks the ROM out, $A000-$BFFF reads BASIC and $E000-$FFFF
# reads KERNAL, while writes to the same addresses reach the RAM underneath. A
# global the linker happens to place there is therefore written correctly and
# read back as a ROM byte by anything that runs before mem_init(). It cost a
# frozen simulation once; see the header of the script.
ROMCHECK = $(PYTHON) ../tools/check_rom_window.py
# The boot-only code lives in a region of its own and is reused as scratch the
# moment _boot() returns (mem.h kBootScratch), so nothing may call into it
# after that. Nothing in oscar64 knows; see the header of the script.
BOOTCHECK = $(PYTHON) ../tools/check_boot_region.py
RAMANALYSIS = $(PYTHON) ../tools/analyze_ram.py

# Report the size of a built .prg. A .prg starts with a two-byte little-endian
# load address, so the image the C64 actually holds is two bytes shorter than
# the file, and the last byte used follows from the start plus that image.
# Read from the file rather than assuming $0801, so the range stays right if
# the start address ever moves. $(1) is the path to the .prg.
define prg_size
	@if [ ! -f "$(1)" ]; then \
		echo "$(1): missing — build failed?" >&2; exit 1; \
	fi; \
	bytes=$$(wc -c < "$(1)" | tr -d ' '); \
	lo=$$(od -An -tu1 -N1 -j0 "$(1)" | tr -d ' '); \
	hi=$$(od -An -tu1 -N1 -j1 "$(1)" | tr -d ' '); \
	start=$$(( hi * 256 + lo )); \
	image=$$(( bytes - 2 )); \
	end=$$(( start + image - 1 )); \
	printf '%-14s %6d bytes on disk, %6d in memory at $$%04X-$$%04X\n' \
		"$(1)" "$$bytes" "$$image" "$$start" "$$end"
endef

all: $(PPILOT_PROGRAM).prg $(FPILOT_PROGRAM).prg $(POLYDEMO_PROGRAM).prg $(VECDEMO_PROGRAM).prg $(VECTEST_PROGRAM).prg $(PLANEDEMO_PROGRAM).prg test
	@echo ""
	$(call prg_size,$(PPILOT_PROGRAM).prg)
	$(call prg_size,$(FPILOT_PROGRAM).prg)

# Standalone, so the size can be checked without provoking a build. Reports
# whatever is on disk now; run `make` first if that might be stale.
size:
	$(call prg_size,$(PPILOT_PROGRAM).prg)
	$(call prg_size,$(FPILOT_PROGRAM).prg)

pram:
	$(RAMANALYSIS) $(PPILOT_PROGRAM).map

fram:
	$(RAMANALYSIS) $(FPILOT_PROGRAM).map

$(PPILOT_PROGRAM).prg: $(PPILOT_SRC) ppanel.koa $(PPANEL_LZO) $(FLIGHT_STAMP)
	$(CC) $(CFLAGS) $(OPTFLAGS) $(SOUND) $(DEBUG) $(CLOUDS) $(LANDMARKS) $(COLOR_SCHEMES) $(FLIGHT_MODEL) -D__MAX_RAM__ -o=$(PPILOT_PROGRAM).prg ppilot.cc
	@$(ZPCHECK) $(PPILOT_PROGRAM).asm
	@$(IRQCHECK) $(PPILOT_PROGRAM).asm
	@$(MATHCHECK) $(PPILOT_PROGRAM).asm
	@$(ROMCHECK) $(PPILOT_PROGRAM).asm
	@$(BOOTCHECK) $(PPILOT_PROGRAM).asm

$(FPILOT_PROGRAM).prg: $(PPILOT_SRC) $(OPPONENT_SRC) fpanel.koa $(FPANEL_LZO) $(FLIGHT_STAMP) $(FPILOT_EXT_STAMP)
	$(CC) $(CFLAGS) $(OPTFLAGS) $(SOUND) $(CLOUDS) $(FLIGHT_MODEL) $(FPILOT_EXT_FLAGS) -D__FPILOT__ -D__MAX_RAM__ -o=$(FPILOT_PROGRAM).prg ppilot.cc
	@$(ZPCHECK) $(FPILOT_PROGRAM).asm
	@$(IRQCHECK) $(FPILOT_PROGRAM).asm
	@$(MATHCHECK) $(FPILOT_PROGRAM).asm
	@$(ROMCHECK) $(FPILOT_PROGRAM).asm
	@$(BOOTCHECK) $(FPILOT_PROGRAM).asm

$(POLYDEMO_PROGRAM).prg: $(POLYDEMO_SRC)
	$(CC) $(CFLAGS) $(OPTFLAGS) -D__DEBUG_CYCLES__ -D__DEBUG_POLY__ -D__MAX_RAM__ polydemo.cc
	@$(ZPCHECK) $(POLYDEMO_PROGRAM).asm
	@$(IRQCHECK) $(POLYDEMO_PROGRAM).asm
	@$(MATHCHECK) $(POLYDEMO_PROGRAM).asm
	@$(ROMCHECK) $(POLYDEMO_PROGRAM).asm
	@$(BOOTCHECK) $(POLYDEMO_PROGRAM).asm

$(VECDEMO_PROGRAM).prg: $(VECDEMO_SRC)
	$(CC) $(CFLAGS) $(OPTFLAGS) -D__DEBUG_CYCLES__ vecdemo.cc
	@$(ZPCHECK) $(VECDEMO_PROGRAM).asm
	@$(MATHCHECK) $(VECDEMO_PROGRAM).asm

$(VECTEST_PROGRAM).prg: $(VECTEST_SRC)
	$(CC) $(CFLAGS) $(OPTFLAGS) -D__DEBUG_CYCLES__ vectest.cc
	@$(ZPCHECK) $(VECTEST_PROGRAM).asm

# planes.cc divides exactly, as lib/planes.py does, through vec_fracn rather
# than the runtime's divide, and multiplies through vec_mul8x8 and
# vec_fastmul8p8: MATHCHECK holds it to what ppilot will need.
$(PLANEDEMO_PROGRAM).prg: $(PLANEDEMO_SRC)
	$(CC) $(CFLAGS) $(OPTFLAGS) -D__DEBUG_CYCLES__ planedemo.cc
	@$(ZPCHECK) $(PLANEDEMO_PROGRAM).asm
	@$(MATHCHECK) $(PLANEDEMO_PROGRAM).asm

# The same, timing each step of planes_render() onto the screen.
planedemo_prof.prg: $(PLANEDEMO_SRC)
	$(CC) $(CFLAGS) $(OPTFLAGS) -D__DEBUG_CYCLES__ -D__PLANES_PROFILE__ -o=planedemo_prof.prg planedemo.cc
	@$(MATHCHECK) planedemo_prof.asm

# Re-run the checks on whatever is already built, without provoking a build.
zpcheck:
	$(ZPCHECK) $(PPILOT_PROGRAM).asm $(FPILOT_PROGRAM).asm \
		$(POLYDEMO_PROGRAM).asm $(VECDEMO_PROGRAM).asm $(VECTEST_PROGRAM).asm
	$(IRQCHECK) $(PPILOT_PROGRAM).asm $(FPILOT_PROGRAM).asm \
		$(POLYDEMO_PROGRAM).asm

mathcheck:
	$(MATHCHECK) $(PPILOT_PROGRAM).asm $(FPILOT_PROGRAM).asm \
		$(POLYDEMO_PROGRAM).asm $(VECDEMO_PROGRAM).asm $(PLANEDEMO_PROGRAM).asm

romcheck:
	$(ROMCHECK) $(PPILOT_PROGRAM).asm $(FPILOT_PROGRAM).asm \
		$(POLYDEMO_PROGRAM).asm

bootcheck:
	$(BOOTCHECK) $(PPILOT_PROGRAM).asm $(FPILOT_PROGRAM).asm \
		$(POLYDEMO_PROGRAM).asm

test flight_test msg_test:
	$(MAKE) -C test $@

clean:
	rm -rf $(PPILOT_PROGRAM).prg $(FPILOT_PROGRAM).prg $(POLYDEMO_PROGRAM).prg $(VECDEMO_PROGRAM).prg $(VECTEST_PROGRAM).prg $(PLANEDEMO_PROGRAM).prg planedemo_prof.prg *.asm *.dbj *.int *.lbl *.map $(FLIGHT_STAMP) $(FPILOT_EXT_STAMP)
	$(MAKE) -C test clean

.PHONY: all size pram fram zpcheck mathcheck romcheck bootcheck test flight_test msg_test clean

# ZPCHECK runs after the link, so a program that fails it already exists on
# disk. Without this, the next make would find the .prg newer than its sources,
# skip the rule, and ship a binary whose check never passed.
.DELETE_ON_ERROR:
