# Host build of the tests. g++, not oscar64. host_vec.cc checks
# that the inline vec_fastmul8p8 in vec.h matches the 6502 routine it stands
# in for; without that the results below say nothing about the real target.
HOST_CC = g++

# The flight model is a build-time choice (docs/flight.md 1). FLIGHT_AOA=1
# selects the angle-of-attack model, anything else the arcade one, and the
# suite has to pass either way - flight_test.cc carries both sets of
# expectations because for several cases they are opposites.
#
#   make test               the arcade model, which is what ships
#   make test FLIGHT_AOA=1  the angle-of-attack model
#   make test-both          one after the other
FLIGHT_AOA ?= 0
ifeq ($(FLIGHT_AOA),1)
FLIGHT_MODEL = -D__FLIGHT_AOA__
endif

HOST_CFLAGS = -O2 -std=c++17 -Wall -Wno-unknown-pragmas -I.. $(FLIGHT_MODEL)

# --- The 16-bit narrowing check -------------------------------------------
#
# oscar64's int is 16 bits and the host's is 32, so an intermediate that wraps
# on the 6510 does not wrap here and a host test can pass against arithmetic the
# target never did. int16.h has the measurements; check_narrowing.py counts the
# places the divergence could hide and fails when the count moves.
#
# Negation on its own is excluded. -x of an int16_t gives the same answer at
# both widths - including at -32768, where it is its own negative - so the 50-odd
# sites clang reports for it are noise. It is the shift or add *after* a negation
# that overflows, and that is reported on its own.
#
# clang-only flags, so they are probed rather than assumed: on a compiler that
# does not take them the check prints a line and passes, because the alternative
# is a test suite that will not build on Linux.
NARROW_FLAGS = -Wimplicit-int-conversion -Wno-implicit-int-conversion-on-negation
# One baseline per flight model: the two code paths have different narrowing
# sites, and a single ratchet cannot tell "the other model was built" from "a
# new narrowing appeared", which is the only thing it exists to catch.
ifeq ($(FLIGHT_AOA),1)
NARROW_BASELINE = narrowing-aoa.baseline
else
NARROW_BASELINE = narrowing.baseline
endif
NARROW_CHECK = python3 ../../tools/check_narrowing.py
# -Werror is load bearing: clang only *warns* on an unknown -W option, so
# without it the probe passes on a compiler that ignores the flags and the scan
# then reports zero narrowings - which the ratchet reads as every site having
# been fixed. gcc errors on its own, but the probe has to hold for both.
NARROW_SUPPORTED = $(HOST_CC) $(NARROW_FLAGS) -Werror -fsyntax-only -x c++ /dev/null

# --- The on-target suite ---------------------------------------------------
#
# target_test.cc is built by oscar64 and run in VICE, because the cases in it
# have no host equivalent: they are the ones where the 6510's 16-bit int is the
# thing under test. See its header, and int16.h for why the host cannot stand in.
#
# Both tools are optional. Without oscar64 or x64sc the target rules print a
# line and pass, so the other nine suites still run on a machine that has
# neither. TARGET_TEST= turns it off outright.
TARGET_TEST ?= target-test
OSCAR64_DIR ?= $(if $(wildcard ../../../oscar64-opt/oscar64-turbo/bin/oscar64),../../../oscar64-opt/oscar64-turbo,../../../oscar64-turbo)
OSCAR64 ?= $(if $(wildcard $(OSCAR64_DIR)/bin/oscar64),$(OSCAR64_DIR)/bin/oscar64,oscar64)
# Mirrors OSCAR64_INCLUDE in c64o/Makefile, one directory deeper.
OSCAR64_INCLUDE ?= $(OSCAR64_DIR)/include
# -Os -Op -Oa -Oz -Oo keeps the 20 test harnesses + reference tables inside $0860-$D000.
TARGET_CFLAGS = -ii=$(OSCAR64_INCLUDE) -D__OSCAR64__ -g -xz -Os -Op -Oa -Oz -Oo $(FLIGHT_MODEL)

FLIGHT_TEST_SRC = flight_test.cc host_vec.cc ../flight.cc ../timer.cc ../career.cc ../failure.cc \
		../pmission.cc ../world_map.cc ../vec.cc ../vec_lut.cc ../fmath.cc ../msg.cc
FLIGHT_TEST_HDRS = ../flight.h ../mission.h ../timer.h ../career.h ../failure.h ../vec.h ../fmath.h ../msg.h

MSG_TEST_SRC = msg_test.cc ../msg.cc
MSG_TEST_HDRS = ../msg.h

MAP_TEST_SRC = map_test.cc ../pmission.cc ../world_map.cc
MAP_TEST_HDRS = ../mission.h ../world.h

# sound_test links sound.cc alone. The flight globals it reads are defined in
# the test itself rather than pulled in from flight.cc, which keeps this a test
# of the register mapping and lets it set input combinations directly.
SOUND_TEST_SRC = sound_test.cc ../sound.cc ../sound_asm.cc
SOUND_TEST_HDRS = ../sound.h ../sound_asm.h ../sid.h ../flight.h

# mul_test links nothing: it replays the arithmetic of the four call sites that
# were converted from mul16/mul16by8 to vec_fastmul8p8 against the products they
# replaced. Copies of the expressions rather than the real functions, since
# render.cc and box.cc do not build on the host, so it has to be kept in step
# with them by hand - the comment at the top of mul_test.cc says why it earns
# that cost.
# music_test links music.cc and the generated musicdef.cc. sound_volume is
# defined by the test itself rather than pulled in from sound.cc, which keeps
# this a test of the player and lets it set the V-key setting directly.
MUSIC_TEST_SRC = music_test.cc ../music.cc ../musicdef.cc
MUSIC_TEST_HDRS = ../music.h ../musicdef.h ../sound.h ../sid.h

MUL_TEST_SRC = mul_test.cc
MUL_TEST_HDRS = ../vec.h

# sprites_test #includes ../sprites.cc rather than linking it: the band
# handlers are `inline`, which is how oscar64 folds them into the raster IRQs,
# and means there is no out-of-line copy for the host linker to find. That is
# also why sprites.cc is a header dependency here. vic.h and mem.h point their
# register and screen RAM addresses at arrays in the test when __OSCAR64__ is
# not defined, the same way sid.h already does for the SID.
SPRITES_TEST_SRC = sprites_test.cc ../spritedef.cc ../fmath.cc
SPRITES_TEST_HDRS = ../sprites.h ../sprites.cc ../sprites_asm.h ../spritedef.h ../vic.h \
		../mem.h ../msg.h ../view.h ../color.h ../roll.h ../fmath.h

# poly_test includes ../poly.cc rather than linking it: the projection and
# both clippers are static, and it is the projection that is under test. The
# unused-function warning is for _poly_trace_edge_dda, which poly.cc keeps as
# the alternative to the bresenham tracer.
POLY_TEST_SRC = poly_test.cc ../vec.cc ../vec_lut.cc ../fmath.cc
POLY_TEST_HDRS = ../poly.h ../poly.cc ../poly_asm.h ../vec.h ../mem.h ../chardefs.h

# asm_c_test holds the host C counterparts of world_asm (_world_draw_box_points)
# and render_asm (_render_snap_center_asm, _render_flush_span) in world.cc and
# render.cc.
ASM_C_TEST_SRC = asm_c_test.cc ../world.cc ../world_map.cc ../render.cc \
		../roll.cc ../spritedef.cc ../vec.cc ../vec_lut.cc ../fmath.cc
ASM_C_TEST_HDRS = ../world.h ../world_asm.h ../render.h ../render_asm.h \
		../roll.h ../vec.h ../mem.h ../chardefs.h ../gfx.h ../color.h

CPU_TEST_SRC = cpu_test.cc
CPU_TEST_HDRS = ../cpu.h ../cpu.cc ../cia.h

# planes_test holds planes.cc to lib/planes.py. Its cases are generated from the
# Python reference for every build rather than checked in: four thousand of
# them, a third of a megabyte, and they must follow lib/planes.py anyway.
PLANES_TEST_SRC = planes_test.cc ../planes.cc
PLANES_TEST_HDRS = ../planes.h ../planes_asm.h ../planedef.h ../vec.h planes_cases.h

# planes_edge_test holds planes.cc to what the screen should show rather than to
# the reference: the ink of every frame through the layout switches, the
# hysteresis, the slide and the cache. Its header says what is checked.
PLANES_EDGE_TEST_SRC = planes_edge_test.cc ../planes.cc
PLANES_EDGE_TEST_HDRS = ../planes.h ../planes_asm.h ../planedef.h ../vec.h

# opponent_test #includes ../opponent.cc, for its statics, and defines the
# flight, world and mission globals it reads and the sprite stack it writes.
# fpilot's, so __FPILOT__; its sprite blocks are an array (opponent.cc
# kOpponentBank). Not in the narrowing pass: without __FPILOT__ opponent.h
# stubs out the functions opponent.cc defines.
OPPONENT_TEST_SRC = opponent_test.cc ../opponent_asm.cc ../fmission.cc ../planes.cc ../vec.cc ../vec_lut.cc \
		../fmath.cc
OPPONENT_TEST_HDRS = ../opponent.cc ../opponent.h ../opponent_asm.h ../planes.h ../planes_asm.h \
		../planedef.h ../vec.h ../flight.h ../mission.h ../sprites.h ../world.h \
		../mem.h ../color.h

# gun_test #includes ../gun.cc, for its statics, and fakes what it asks of
# opponent.cc and the sprite stack. fpilot's, so __FPILOT__.
GUN_TEST_SRC = gun_test.cc ../gun_asm.cc ../vec.cc ../vec_lut.cc ../fmath.cc ../spritedef.cc
GUN_TEST_HDRS = ../gun.cc ../gun.h ../gun_asm.h ../damage.h ../opponent.h ../vec.h ../flight.h ../sprites.h \
		../spritedef.h ../world.h ../mem.h ../color.h

# fpilot follows FLIGHT_AOA as ppilot does (../Makefile). FPILOT_EXTENDED=1
# tests the turbo 16-mission + Dusk/Night + flak build; FPILOT_EXTENDED=0
# tests the vanilla-oscar64 trimmed 12-mission build.
FPILOT_EXTENDED ?= 1
ifeq ($(FPILOT_EXTENDED),1)
FPILOT_EXT_FLAGS = -D__FPILOT_EXTENDED__ -D__ENABLE_COLOR_SCHEMES__
endif
FPILOT_CFLAGS = $(HOST_CFLAGS) -D__FPILOT__ $(FPILOT_EXT_FLAGS)

# fpilot_test links flight.cc as fpilot builds it, with fmission.cc and
# __FPILOT__, for the two levels of completing a mission; what it would ask
# opponent.cc and tell msg.cc is stubbed.
FPILOT_TEST_SRC = fpilot_test.cc host_vec.cc ../flight.cc ../fmission.cc ../world_map.cc \
		../vec.cc ../vec_lut.cc ../fmath.cc ../damage.cc
FPILOT_TEST_HDRS = ../flight.h ../mission.h ../opponent.h ../vec.h ../fmath.h ../msg.h \
		../damage.h

# mission_test flies fpilot's missions with flight.cc and opponent.cc
# together, from each start, to hold them to reaching the targets in 90 s,
# and shoots the recon down end to end. opponent.cc and gun.cc are #included
# for their statics; their drawing and messages are stubbed.
MISSION_TEST_SRC = mission_test.cc host_vec.cc ../flight.cc ../fmission.cc ../world_map.cc \
		../planes.cc ../opponent_asm.cc ../gun_asm.cc ../vec.cc ../vec_lut.cc ../fmath.cc ../spritedef.cc ../damage.cc
MISSION_TEST_HDRS = ../flight.h ../mission.h ../opponent.h ../opponent.cc ../opponent_asm.h \
		../gun.h ../gun.cc ../gun_asm.h \
		../damage.h \
		../planes.h \
		../vec.h ../fmath.h ../msg.h

all: test

flight_test: $(FLIGHT_TEST_SRC) $(FLIGHT_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o flight_test $(FLIGHT_TEST_SRC)

msg_test: $(MSG_TEST_SRC) $(MSG_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o msg_test $(MSG_TEST_SRC)

map_test: $(MAP_TEST_SRC) $(MAP_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o map_test $(MAP_TEST_SRC)

sound_test: $(SOUND_TEST_SRC) $(SOUND_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -D__ENABLE_SOUND__ -o sound_test $(SOUND_TEST_SRC)

music_test: $(MUSIC_TEST_SRC) $(MUSIC_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -D__ENABLE_SOUND__ -o music_test $(MUSIC_TEST_SRC)

mul_test: $(MUL_TEST_SRC) $(MUL_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o mul_test $(MUL_TEST_SRC)

sprites_test: $(SPRITES_TEST_SRC) $(SPRITES_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o sprites_test $(SPRITES_TEST_SRC)

cpu_test: $(CPU_TEST_SRC) $(CPU_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o cpu_test $(CPU_TEST_SRC)

poly_test: $(POLY_TEST_SRC) $(POLY_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -Wno-unused-function -o poly_test $(POLY_TEST_SRC)

planes_cases.h: ../../tools/generate_planes.py ../../lib/planes.py
	python3 ../../tools/generate_planes.py --cases planes_cases.h

planes_test: $(PLANES_TEST_SRC) $(PLANES_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o planes_test $(PLANES_TEST_SRC)

planes_edge_test: $(PLANES_EDGE_TEST_SRC) $(PLANES_EDGE_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -o planes_edge_test $(PLANES_EDGE_TEST_SRC)

opponent_test: $(OPPONENT_TEST_SRC) $(OPPONENT_TEST_HDRS)
	$(HOST_CC) $(FPILOT_CFLAGS) -o opponent_test $(OPPONENT_TEST_SRC)

fpilot_test: $(FPILOT_TEST_SRC) $(FPILOT_TEST_HDRS)
	$(HOST_CC) $(FPILOT_CFLAGS) -o fpilot_test $(FPILOT_TEST_SRC)

gun_test: $(GUN_TEST_SRC) $(GUN_TEST_HDRS)
	$(HOST_CC) $(FPILOT_CFLAGS) -o gun_test $(GUN_TEST_SRC)

mission_test: $(MISSION_TEST_SRC) $(MISSION_TEST_HDRS)
	$(HOST_CC) $(FPILOT_CFLAGS) -o mission_test $(MISSION_TEST_SRC)

asm_c_test: $(ASM_C_TEST_SRC) $(ASM_C_TEST_HDRS)
	$(HOST_CC) $(HOST_CFLAGS) -Wno-unused-function -D__striped= -o asm_c_test $(ASM_C_TEST_SRC)

# Every suite's sources, for the syntax-only narrowing pass. Kept as one list
# rather than reusing the per-suite variables because the pass does not link and
# does not care which binary a file belongs to - only that it is compiled once
# with the same flags the real build uses.
NARROW_TUS = "$(FLIGHT_TEST_SRC)" "$(SOUND_TEST_SRC)" "$(MUSIC_TEST_SRC)" \
		"$(MUL_TEST_SRC)" "$(SPRITES_TEST_SRC)" "$(CPU_TEST_SRC)" \
		"$(POLY_TEST_SRC)" "$(MSG_TEST_SRC)" "$(MAP_TEST_SRC)" \
		"$(PLANES_TEST_SRC)"

# Collect the warnings from every translation unit into one stream. -Wno-error
# is implicit: this pass never fails the compile, only the count comparison.
define narrow_scan
	for tu in $(NARROW_TUS); do \
		$(HOST_CC) $(HOST_CFLAGS) -Wno-unused-function $(NARROW_FLAGS) \
			-D__ENABLE_SOUND__ -fsyntax-only $$tu 2>&1 || true; \
	done
endef

planes_target_cases.h: ../../tools/generate_planes.py ../../lib/planes.py
	python3 ../../tools/generate_planes.py --target planes_target_cases.h

target_test.prg: target_test.cc int16.h ../vec.h ../vec.cc ../vec_asm.cc ../vec_lut.cc \
		../planes.h ../planes.cc ../planes_asm.h ../planes_asm.cc ../planedef.h \
		../poly_asm.h ../poly_asm.cc ../world_asm.h ../world_asm.cc ../opponent_asm.h ../opponent_asm.cc ../gun_asm.h ../gun_asm.cc \
		../sprites.h ../sprites.cc ../sprites_asm.h ../spritedef.h ../spritedef.cc \
		../clouddef.h ../clouddef.cc ../clouds_asm.h ../clouds_asm.cc \
		../render_asm.h ../render_asm.cc ../box_asm.h ../box_asm.cc
	$(OSCAR64) $(TARGET_CFLAGS) -D__TARGET_TEST__ -o=target_test.prg target_test.cc

target_planes_test.prg: target_test.cc ../vec.h ../vec.cc ../vec_asm.cc ../vec_lut.cc \
		../planes.h ../planes.cc ../planes_asm.h ../planes_asm.cc ../planedef.h \
		../panel_asm.h ../panel_asm.cc \
		../sound_asm.h ../sound_asm.cc ../opponent_asm.h ../opponent_asm.cc \
		../sprites.h ../sprites.cc ../sprites_asm.h ../spritedef.h ../spritedef.cc \
		planes_target_cases.h
	$(OSCAR64) $(TARGET_CFLAGS) -D__TARGET_TEST__ -D__TARGET_TEST_PLANES__ -o=target_planes_test.prg target_test.cc

# The sound test, which no longer fits the planes program: that one's declarations
# with its other tests left out.
target_sound_test.prg: target_test.cc ../vec.h ../vec.cc ../vec_asm.cc ../vec_lut.cc \
		../planes.h ../planes.cc ../planes_asm.h ../planes_asm.cc ../planedef.h \
		../panel_asm.h ../panel_asm.cc \
		../sound_asm.h ../sound_asm.cc ../opponent_asm.h ../opponent_asm.cc \
		../sprites.h ../sprites.cc ../sprites_asm.h ../spritedef.h ../spritedef.cc \
		planes_target_cases.h
	$(OSCAR64) $(TARGET_CFLAGS) -D__TARGET_TEST__ -D__TARGET_TEST_PLANES__ -D__TARGET_TEST_SOUND__ -o=target_sound_test.prg target_test.cc

target-test:
	@if ! command -v $(OSCAR64) >/dev/null 2>&1; then \
		echo "target_test: $(OSCAR64) not found - skipped (the 16-bit cases were not run)"; \
	else \
		$(MAKE) --no-print-directory target_test.prg target_planes_test.prg target_sound_test.prg && \
		../../tools/run_target_test.sh target_test.prg && \
		../../tools/run_target_test.sh target_planes_test.prg && \
		../../tools/run_target_test.sh target_sound_test.prg; \
	fi

narrowing:
	@if ! $(NARROW_SUPPORTED) >/dev/null 2>&1; then \
		echo "narrowing: $(HOST_CC) does not take $(NARROW_FLAGS) - skipped"; \
	else \
		{ $(narrow_scan) ; } | $(NARROW_CHECK) $(NARROW_BASELINE); \
	fi

narrowing-update:
	@if ! $(NARROW_SUPPORTED) >/dev/null 2>&1; then \
		echo "narrowing: $(HOST_CC) does not take $(NARROW_FLAGS) - cannot update"; \
		exit 1; \
	fi
	@{ $(narrow_scan) ; } | $(NARROW_CHECK) --update $(NARROW_BASELINE)

# oscar64 miscompiles a `continue` in a do-while; see the header of the script.
do-continue:
	@python3 ../../tools/check_do_continue.py ../*.cc ../*.h *.cc *.h

test: do-continue flight_test msg_test map_test sound_test music_test mul_test sprites_test cpu_test poly_test planes_test planes_edge_test opponent_test gun_test fpilot_test mission_test asm_c_test narrowing $(TARGET_TEST)
	@./flight_test > output.txt && ./msg_test >> output.txt && ./map_test >> output.txt && ./sound_test >> output.txt && ./music_test >> output.txt && ./mul_test >> output.txt && ./sprites_test >> output.txt && ./cpu_test >> output.txt && ./poly_test >> output.txt && ./planes_test >> output.txt && ./planes_edge_test >> output.txt && ./opponent_test >> output.txt && ./gun_test >> output.txt && ./fpilot_test >> output.txt && ./mission_test >> output.txt && ./asm_c_test >> output.txt && echo "ALL TESTS PASSED (flight_test, msg_test, map_test, sound_test, music_test, mul_test, sprites_test, cpu_test, poly_test, planes_test, planes_edge_test, opponent_test, gun_test, fpilot_test, mission_test, asm_c_test) -> test/output.txt"

# Both models, from clean, because the object files are not model-tagged.
test-both:
	$(MAKE) clean && $(MAKE) test FLIGHT_AOA=0
	$(MAKE) clean && $(MAKE) test FLIGHT_AOA=1

clean:
	rm -rf flight_test msg_test map_test sound_test music_test mul_test sprites_test cpu_test poly_test planes_test planes_edge_test opponent_test gun_test fpilot_test mission_test asm_c_test planes_cases.h planes_target_cases.h output.txt *.dSYM
	rm -f target_test.prg target_test.asm target_test.lbl target_test.map target_test.int target_test.dbj \
		target_planes_test.prg target_planes_test.asm target_planes_test.lbl target_planes_test.map target_planes_test.int target_planes_test.dbj \
		target_sound_test.prg target_sound_test.asm target_sound_test.lbl target_sound_test.map target_sound_test.int target_sound_test.dbj

.PHONY: all test test-both do-continue narrowing narrowing-update target-test flight_test msg_test map_test sound_test music_test mul_test sprites_test poly_test asm_c_test clean
