#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#include "bool.h"

// Start of character range where uncompression starts.
static const uint8_t kGfxCharStart = 32;

// Start of character range with 16 characters used to draw single pixels.
static const uint8_t kGfxQuadGroundSparse = 128;
static const uint8_t kGfxQuadGround = 144;
static const uint8_t kGfxQuad11Sparse = 160;
static const uint8_t kGfxQuad11 = 176;
static const uint8_t kGfxQuadMixedSparse = 192;
static const uint8_t kGfxQuadMixed = 208;
static const uint8_t kGfxGroundPoints = 224;
static const uint8_t kGfxColorPoints = 240;

// Init the fixed characters.
void gfx_init_chars(void);

// Phase-lock CIA1 Timer A to the 63-cycle PAL scanline (once at boot).
void gfx_sync_cia(void);

// Init raster interrupts.
void gfx_init_raster_irqs(void);
#if defined(__ENABLE_COLOR_SCHEMES__) && !defined(__FPILOT__)
// Screen refreshes, counted by the terrain handler while the raster interrupts
// run: what paces the frames of a mission in fog (sim.cc).
extern volatile uint8_t gfx_ticks;
#endif

// Stop raster interrupts.
void gfx_stop_raster_irqs(void);

// Blocks until one vertical blank has passed: waits for the raster to reach
// line 255, then waits for it to leave line 255 again.
//
// Only for the screens that do not render every frame - menu, help, and the
// map - where it is a 50 Hz pacing tick and nothing more. All three run with
// the raster interrupts stopped, which this relies on: a handler that
// straddled line 255 would make the first loop miss the line and cost a whole
// frame. The simulation keeps its interrupts, so it uses the window below.
void gfx_wait_vsync(void);

// The lines of the flip window after its first (see gfx.cc).
static const uint8_t kGfxFlipWindowSpan = 80;

// True while the raster is inside the safe flip window (see gfx.cc).
bool gfx_in_flip_window(void);

// Blocks until the raster is somewhere it is safe to swap the screen buffers
// and rewrite the viewport's color RAM. Unlike gfx_wait_vsync() this is a
// window, not a line, so it usually returns without waiting at all and can
// never be stepped over by a long interrupt handler. See gfx.cc for the two
// deadlines that define it. Interrupt-safe; used by mem_switch_buffer().
void gfx_wait_flip_window(void);

// The dot colour that means "ground": the dot is drawn with kGfxGroundPoints,
// in $D022, and colour RAM is left alone. Not a colour RAM colour (those are
// 0 to 7 in multicolour mode), so no scheme's dot colour can be mistaken for
// it - it used to be kColorGround, green, which Night's dots use.
static const uint8_t kGfxDotGround = 0x08;

// Draw a single point that vec_viewport_project() projected.
// If color is kGfxDotGround, it uses kGfxGroundPoints; otherwise it uses
// kGfxColorPoints and sets the color ram to color.
// @param vec_sx, vec_sy
void gfx_draw_projected(uint8_t color);

// Update the heading bitmap on the instrument panel.
// Skips the copy when the heading is unchanged since the last draw.
void gfx_update_heading_bitmap(uint8_t heading);

// Last heading drawn into the panel bitmap; 0xFF forces a redraw.
extern uint8_t _gfx_heading_bitmap_cache;

// Forces the next gfx_update_heading_bitmap and gfx_update_counter to redraw.
// Must be called whenever the panel bitmap is re-expanded over the heading
// strip and the counter.
void gfx_invalidate_panel_bitmap(void);

// The panel's digit counter: fpilot's ammo (gun.h), ppilot's mission timer
// (timer.h). Its window is one row of char cells in the bitmap at $E000, and
// GFX_COUNTER_ADDR is its first. Macros, not constants, because
// panel_asm.cc's assembly takes them too. GFX_COUNTER_GAP digits in, a cell
// of the panel art is left as it is: ppilot's clock has its colon there.
#ifdef __FPILOT__
#define GFX_COUNTER gun_ammo
#define GFX_COUNTER_SHOWN gun_ammo_shown
// AMMO: row 18 columns 6-8. A gap as far in as the digits is none, and
// compiles to nothing.
#define GFX_COUNTER_ADDR 0xF6B0
#define GFX_COUNTER_DIGITS 3
#define GFX_COUNTER_GAP 3
#else
#define GFX_COUNTER timer_digits
#define GFX_COUNTER_SHOWN timer_shown
// The clock, mm:ss: row 17 columns 5-6 and 8-9, the colon in 7.
#define GFX_COUNTER_ADDR 0xF568
#define GFX_COUNTER_DIGITS 4
#define GFX_COUNTER_GAP 2
#endif
// The left view keeps the panel's first kCopyWidthChars columns, moved to the
// right edge (kFillWidthChars cells on): in both the window is still there
// with its first two digits, and the rest cut off.
#define GFX_COUNTER_LEFT_DIGITS 2
static const uint8_t kGfxCounterDigits = GFX_COUNTER_DIGITS;

// Embedded 80-byte glyph table for the counter's digits 0-9.
extern const char kGfxDigitGlyphs[];

// Draws GFX_COUNTER into the panel's counter window if it has changed since
// the last draw (GFX_COUNTER_SHOWN).
void gfx_update_counter(void);

// Toggle various indicators;
static const uint8_t kGfxNumNavpoints = 2;
void gfx_update_nav_heading(uint8_t heading);
void gfx_update_stall(bool stall);
void gfx_update_flap(bool flap);
void gfx_update_gear(bool gear);

#pragma compile("gfx.cc")

#endif