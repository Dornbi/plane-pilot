# Plane Pilot — data generation and build entry points.
#
# The Python tools live in tools/ and the C64 sources in c64o/.
# Every target can be run from any directory; the tools anchor their own
# paths to the repo root.

PYTHON ?= python3

# Canonical flags for the generators. These are not defaults inside the
# scripts, so they belong here rather than in anyone's shell history.
CHARDEFS_FLAGS = --include-alternates --proportional-dither --min-box-width=4 --debug
RENDER_CENTERS = 160,100;160,96;164,100
PANEL_FLAGS = --bg-color 0 --optimize-slots \
	--embed 4098:3904 --embed 8562:440 --embed 9562:440 \
	--pin-color-ram 10@15,21 --pin-color-ram 10@15,22 \
	--pin-color-ram 10@15,14 \
	--pin-color-ram 10@17,14 --pin-color-ram 10@18,14 \
	--pin-slots 1,12,15@12,22-39 --pin-slots 1,12,15@13,0-39 \
	--pin-slots 1,12,15@17,17-22
# fpilot's panel adds the ammo counter's window, which the digits are copied
# into.
FPANEL_FLAGS = $(PANEL_FLAGS) --pin-slots 1,12,15@18,6-8

# The programs c64o/Makefile builds. `make release` publishes these from
# c64o/ (build output, gitignored) to bin/ (checked in, what README links to).
PROGRAMS = ppilot fpilot polydemo vecdemo vectest

.PHONY: help data chardefs gfx-chars sprites clouds planes map-tiles map-tiles-draft panel ppanel fpanel music map-preview cloud-preview render demo shots prg pram fram release deploy test clean

help:
	@echo "Data generation:"
	@echo "  make data        - regenerate all generated C64 data (chardefs, gfx-chars, sprites, map-tiles, music)"
	@echo "  make chardefs    - chardefs/boxdefs for Python and C, plus all reference frames"
	@echo "  make gfx-chars   - c64o/gfx_chars.bin"
	@echo "  make sprites     - c64o/spritedef.{bin,h,cc}, c64o/titledef.{bin,h},"
	@echo "                     lib/spritedef.py and lib/titledef.py"
	@echo "  make clouds      - c64o/clouddef.{h,cc} and lib/clouddef.py"
	@echo "  make map-tiles   - c64o/mapdefs.{cc,h} from gfx/ppilot_map_tiles.png"
	@echo "  make panel       - both instrument panels: make ppanel fpanel"
	@echo "  make ppanel      - c64o/ppanel.koa and .lzo from gfx/ppilot_panel_40.png"
	@echo "  make fpanel      - c64o/fpanel.koa and .lzo from gfx/fpilot_panel_40.png"
	@echo "  make music       - c64o/musicdef.{cc,h} and docs/sid-intro-theme.html from lib/music.py"
	@echo "  make planes      - c64o/planedef.h, the opponent model, from lib/planes.py"
	@echo ""
	@echo "Preview and build:"
	@echo "  make cloud-preview - render out/cloud_preview.png and report the cloud density"
	@echo "  make map-preview - render out/map_preview.png from the current map tiles"
	@echo "  make render      - render all roll angles to out/rendered_frames"
	@echo "  make demo        - interactive roll/pitch demo (needs pygame)"
	@echo "  make shots       - regenerate screenshots in screens/ via tools/make_shots.sh"
	@echo "  make prg         - build the C64 binaries via c64o/Makefile (needs oscar64),"
	@echo "                     then report the ppilot.prg and fpilot.prg sizes"
	@echo "  make pram        - report RAM usage breakdown by feature from c64o/ppilot.map"
	@echo "  make fram        - the same for c64o/fpilot.map"
	@echo "  make release     - build, then publish the .prg files to bin/"
	@echo "  make deploy      - build, then copy ppilot.prg and fpilot.prg to Google Drive"
	@echo ""
	@echo "  make test        - run the Python test suite"
	@echo "  make clean       - remove out/ and the c64o/ build output"

# --- Data generation -------------------------------------------------------

data: chardefs gfx-chars sprites clouds map-tiles music

chardefs:
	$(PYTHON) tools/generate_all.py $(CHARDEFS_FLAGS)

gfx-chars:
	$(PYTHON) tools/generate_gfx_chars.py

sprites:
	$(PYTHON) tools/generate_sprites.py

# Cloud placement constants, emitted for the C64 build and for Python from the
# four numbers at the top of the script. Retune the density there and rerun
# this, then check it with `make cloud-preview` - see docs/clouds.md §7.
clouds:
	$(PYTHON) tools/generate_clouds.py

# The tile sheet gfx/ppilot_map_tiles.png is the source of truth: edit it in
# GIMP, then run this. map-tiles-draft only lays down the first version and
# refuses to clobber an existing sheet without --force.
map-tiles:
	$(PYTHON) tools/generate_map_tiles.py

music:
	$(PYTHON) tools/generate_music.py

# The opponent-sprite model and renderer constants for c64o/planes.cc, from the
# reference in lib/planes.py. The host and on-target tests regenerate their own
# cases from the same reference; this is the one checked-in output.
planes:
	$(PYTHON) tools/generate_planes.py

map-tiles-draft:
	$(PYTHON) tools/make_map_tiles_draft.py

# The instrument panels: ppanel for ppilot, fpanel for fpilot
# (view.cc picks one by __FPILOT__). Both share one layout and one set of
# flags, so the lamps below sit in the same cells of either. --embed names the
# three byte ranges view.cc actually embeds, so the optimizer works on what
# reaches the binary and nothing else, and --lzo-out writes each of them
# compressed, for view.cc to embed as is: png2koa's compressor beats the one
# behind `#embed ... lzo` by about 2%, in the same format.
#
# The five --pin-color-ram cells are the indicator lamps: nav left and right,
# stall, flaps, gear. gfx.cc switches those by storing light red or black into
# color RAM, so light red has to be the color RAM color there and nowhere else
# in the cell; without the pin the slot optimizer is free to put it in either
# screen RAM nibble instead. Keep in sync with the lamp pointers in gfx.cc -
# tests/test_png2koa.py checks that they still agree.
#
# The --pin-slots cells are the other half of the same problem: gfx.cc copies
# bitmap bytes from the off-screen head (row 12 cols 22-31, the ammo digits;
# row 12 cols 32-39 and row 13, the heading strips) into the HDG window (row
# 17 cols 17-22) and fpilot's AMMO window (row 18 cols 6-8). A copy carries
# bit pairs, not colors, so every one of those cells has to map 01, 10 and 11
# to white, grey and light grey. The encoder only does that by itself when a
# cell happens to use all three; the digit 0 has no grey in it.
panel: ppanel fpanel

ppanel:
	$(PYTHON) tools/png2koa.py gfx/ppilot_panel_40.png gfx/ppilot_panel_40.koa \
		out/ppilot_panel_40_pepto.png $(PANEL_FLAGS) \
		--lzo-out c64o/ppanel_bitmap.lzo --lzo-out c64o/ppanel_screen.lzo \
		--lzo-out c64o/ppanel_color.lzo
	cp gfx/ppilot_panel_40.koa c64o/ppanel.koa

fpanel:
	$(PYTHON) tools/png2koa.py gfx/fpilot_panel_40.png gfx/fpilot_panel_40.koa \
		out/fpilot_panel_40_pepto.png $(FPANEL_FLAGS) \
		--lzo-out c64o/fpanel_bitmap.lzo --lzo-out c64o/fpanel_screen.lzo \
		--lzo-out c64o/fpanel_color.lzo
	cp gfx/fpilot_panel_40.koa c64o/fpanel.koa

# --- Preview and build -----------------------------------------------------

map-preview:
	$(PYTHON) tools/render_map_preview.py

cloud-preview:
	$(PYTHON) tools/render_cloud_preview.py

render:
	$(PYTHON) tools/render_all.py --centers "$(RENDER_CENTERS)" --debug

demo:
	$(PYTHON) tools/flight_demo.py

shots:
	./tools/make_shots.sh

prg:
	$(MAKE) -C c64o

pram:
	$(PYTHON) tools/analyze_ram.py c64o/ppilot.map

fram:
	$(PYTHON) tools/analyze_ram.py c64o/fpilot.map

# Publish the freshly built binaries. bin/ is the only copy anyone downloads,
# so this is the step that keeps it from drifting behind c64o/.
release: prg
	@mkdir -p bin
	@for p in $(PROGRAMS); do \
		if [ ! -f "c64o/$$p.prg" ]; then \
			echo "release: c64o/$$p.prg missing — build failed?" >&2; exit 1; \
		fi; \
		if cmp -s "c64o/$$p.prg" "bin/$$p.prg"; then \
			echo "  unchanged  bin/$$p.prg"; \
		else \
			cp "c64o/$$p.prg" "bin/$$p.prg"; \
			echo "  published  bin/$$p.prg ($$(wc -c < bin/$$p.prg) bytes)"; \
		fi; \
	done
	@echo "Review with: git status bin/"

GDRIVE_BUILD ?= $(HOME)/Google Drive/My Drive/Programozas/build

deploy: prg
	@mkdir -p "$(GDRIVE_BUILD)"
	@for p in ppilot fpilot; do \
		if [ ! -f "c64o/$$p.prg" ]; then \
			echo "deploy: c64o/$$p.prg missing — build failed?" >&2; exit 1; \
		fi; \
		cp "c64o/$$p.prg" "$(GDRIVE_BUILD)/$$p.prg"; \
		echo "  copied  $(GDRIVE_BUILD)/$$p.prg ($$(wc -c < "$(GDRIVE_BUILD)/$$p.prg") bytes)"; \
	done

# --- Housekeeping ----------------------------------------------------------

test:
	$(PYTHON) -m unittest discover -s tests

clean:
	rm -rf out
	$(MAKE) -C c64o clean
	rm -f c64o/*.prg
