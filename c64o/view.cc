#include "view.h"

#include <string.h>

#include "color.h"

#ifdef __OSCAR64__
#include <oscar.h>
#else
static inline void oscar_expand_lzo(char *dst, const char *src) {}
#endif

#include "color.h"
#include "flight.h"
#include "gfx.h"
#include "mem.h"
#include "vec.h"
#include "world.h"

// Zero-initialised, so in bss2 (mem.h), which costs the .prg and the main
// region nothing: mem_init() clears it, and nothing uses these before that.
#pragma bss(bss2)
view_state_t view_state; // VIEW_UNKNOWN
static view_state_t view_bitmap_state;
static_assert(VIEW_UNKNOWN == 0, "view_state starts out zeroed");
#pragma bss(bss)

// Each game has its own dashboard art (the root Makefile's ppanel and fpanel
// targets), at the same layout: gfx.cc pokes the same lamp cells in both.
// png2koa.py compresses the three slices of the .koa that are used here
// (bitmap from row 12 col 32, screen and color RAM from row 14) itself, into
// the same format `#embed ... lzo` makes, so they expand with the same
// oscar_expand_lzo(). Its compressor finds a smaller parse than oscar64's.
#pragma data(data_compr)
#ifdef __FPILOT__
static const char kViewPanelBitmapCompressed[] = {
#embed "fpanel_bitmap.lzo"
};

static const char kViewPanelScreenCompressed[] = {
#embed "fpanel_screen.lzo"
};

static const char kViewPanelColorCompressed[] = {
#embed "fpanel_color.lzo"
};
#else
static const char kViewPanelBitmapCompressed[] = {
#embed "ppanel_bitmap.lzo"
};

static const char kViewPanelScreenCompressed[] = {
#embed "ppanel_screen.lzo"
};

static const char kViewPanelColorCompressed[] = {
#embed "ppanel_color.lzo"
};
#endif
#pragma data(data)

void view_update_cam() {
  uint8_t i = sizeof(mat3_t);
  do {
    --i;
    ((uint8_t *)&world_cam)[i] = ((const uint8_t *)&flight_cam)[i];
  } while (i != 0);
  if (view_state == VIEW_CENTER) {
    return;
  }
  if (view_state == VIEW_BACK) {
    // Looking back: half a turn about `up`, which negates both of the other
    // two. Negating only one would mirror the world rather than turn round in
    // it -- the handedness has to survive, or every polygon comes out wound
    // the wrong way.
    vec_negate(&world_cam.front);
    vec_negate(&world_cam.left);
    return;
  }
  i = sizeof(vec3_t);
  do {
    --i;
    ((uint8_t *)&world_cam.front)[i] = ((const uint8_t *)&flight_cam.left)[i];
    ((uint8_t *)&world_cam.left)[i] = ((const uint8_t *)&flight_cam.front)[i];
  } while (i != 0);
  vec_negate(view_state == VIEW_LEFT ? &world_cam.left : &world_cam.front);
}

// Panel rebuilding runs only when the view changes (a keypress), never from
// the per-frame render path, so the outliner's trade is free here.
#pragma optimize(push, 0, size, outline)

static char *const kViewBitmapDst = (char *)0xF000;
// Where the panel's own eleven rows start inside that bitmap. The expansion
// above it covers a little more, because the embedded slice of the koala
// begins at a round address rather than at a row boundary, but everything
// before this is behind the char-mode viewport and never seen.
static char *const kViewBitmapPanel = (char *)0xE000 + 320 * kViewportHeight;
static char *const kViewScreenDst = (char *)0xEE30;
static char *const kViewColorDst = (char *)0xDA30;

// Each 8-byte row pattern overlaps the next: row 0 is [0..7], row 1 is [2..9],
// row 2 is [8..15], and rows 3..10 use the solid 0xAA run at [14..21].
// clang-format off
static const uint8_t kViewFillPattern[22] = {
    0xFF, 0xFF, 0xBB, 0xEE, 0xBB, 0xEE, 0xBB, 0xEE,
    0xBB, 0xEE, 0xAA, 0xEE, 0xAA, 0xEE, 0xAA, 0xAA,
    0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA,
};
static const uint8_t kViewFillOffset[4] = {0, 2, 8, 14};
// clang-format on

// The gradient, into `chars` columns of all eleven panel rows starting at
// `dst` in the first of them. The top three rows are the gradient proper and
// everything below is the solid colour it ends on. A side view fills the
// columns the dashboard no longer covers; the back view fills all forty.
static void _view_fill_bitmap(char *dst, uint8_t chars) {
  for (uint8_t row = 0; row < kScreenHeight - kViewportHeight; ++row) {
    const uint8_t *src =
        kViewFillPattern + kViewFillOffset[row < 3 ? row : 3];
    char *p = dst;
    for (uint8_t n = 0; n < chars; ++n) {
      for (uint8_t c = 0; c < 8; ++c) {
        p[c] = (char)src[c];
      }
      p += 8;
    }
    dst += kScreenWidth * 8;
  }
}

// The panel: 40 columns of the eleven rows below the viewport.
static const uint16_t kViewPanelCells =
    kScreenWidth * (kScreenHeight - kViewportHeight);

// Fills the panel's screen and color RAM planes. Passing (0, 0) blacks the
// panel out, whatever the bitmap under it happens to hold.
//
// In multicolor bitmap mode the panel's four bit pairs come from $d021 (00,
// which the split's _gfx_switch_to_panel_top() sets to black on every frame), the
// screen RAM nybbles at $ee30 (01 and 10) and the color RAM at $da30 (11), so
// zeroing those 880 bytes is the whole of it. That is about 6000 cycles,
// comfortably inside one frame, against the two to four frames the bitmap work
// below takes -- and it is what lets that work happen in plain sight, with the
// raster split still running and the viewport still flying. A 1/2/3 view
// switch cannot use screen_blank() for the same job: the split owns $d011 and
// rewrites it three times a frame, and blanking the whole screen mid-flight
// would be a worse artifact than the one it hides.
//
// It also destroys the colors it covers, which is why view_refresh_panel()
// re-expands them from the compressed copy rather than shifting what is on
// screen, the way this file used to.
static __noinline void _view_fill_colors(uint8_t screen_col,
                                         uint8_t color_col) {
  memset(kViewScreenDst, screen_col, kViewPanelCells);
  memset(kViewColorDst, color_col, kViewPanelCells);
}

// A side view keeps kCopyWidthChars of the panel's 40 columns and fills the
// rest with the gradient pattern; the back view has its own path above, since
// it keeps nothing and so has no columns to slide. The bitmap half of that,
// and the color half below it, used to be one loop; they are two so that the
// slow half can run while the panel is blacked out and the fast half can run
// at the end, where it is the frame the finished panel appears in.
static inline void _view_shift_bitmap(bool is_left_view) {
  char *bmp_src = kViewBitmapPanel;
  char *bmp_dst = bmp_src;
  if (is_left_view) {
    bmp_dst += kFillWidthChars * 8;
  } else {
    bmp_src += kFillWidthChars * 8;
  }
  for (uint8_t row = 0; row < kScreenHeight - kViewportHeight; ++row) {
    memcpy(bmp_dst, bmp_src, kCopyWidthChars * 8);
    bmp_dst += kScreenWidth * 8;
    bmp_src += kScreenWidth * 8;
  }
  _view_fill_bitmap(is_left_view ? kViewBitmapPanel
                                 : kViewBitmapPanel + kCopyWidthChars * 8,
                    kFillWidthChars);
}

static inline void _view_shift_colors(bool is_left_view) {
  const uint8_t src_off = is_left_view ? 0 : kFillWidthChars;
  const uint8_t dst_off = is_left_view ? kFillWidthChars : 0;
  const uint8_t fill_off = is_left_view ? 0 : kCopyWidthChars;
  // Screen and color RAM have the same layout, so it is one pass per plane.
  for (uint8_t plane = 0; plane < 2; ++plane) {
    char *p = plane ? kViewColorDst : kViewScreenDst;
    const char fill_color = plane ? kColorLightGray : kColorMedGray;
    for (uint8_t row = 0; row < kScreenHeight - kViewportHeight; ++row) {
      // The fill leaves color 01 black rather than picking something for it:
      // kViewFillPattern uses only the 10 and 11 pairs, so 01 never appears.
      uint8_t s = src_off;
      uint8_t d = dst_off;
      for (uint8_t c = 0; c < kCopyWidthChars; ++c) {
        p[d++] = p[s++];
      }
      uint8_t f = fill_off;
      for (uint8_t c = 0; c < kFillWidthChars; ++c) {
        p[f++] = fill_color;
      }
      p += kScreenWidth;
    }
  }
}

// Rebuilds the panel for the current view_state, in an order chosen so that
// nothing half-built is ever on screen: black it out, do all the slow work
// under that, and put the colors back last. Every caller is either a screen
// transition, where screen_blank() has the display off anyway, or a 1/2/3/4
// view switch, where the blackout above is the only cover there is.
void view_refresh_panel() {
  if (mem_debug_enabled) {
    return;
  }
  _view_fill_colors(0, 0);

  const view_state_t state = view_state;
  if (state == VIEW_BACK) {
    // Nothing of the dashboard is kept, so there is nothing to expand and
    // nothing to shift: the gradient covers all forty columns, and the two
    // colour memsets replace the whole of _view_shift_colors(). This is the
    // one view switch with no LZO pass in it, so the two to four frames the
    // expansion costs elsewhere are simply not spent here.
    _view_fill_bitmap(kViewBitmapPanel, kScreenWidth);
    // Not VIEW_CENTER, which is what makes leaving this view re-expand the
    // art the fill just wrote over -- the heading strip included.
    view_bitmap_state = VIEW_BACK;
    _view_fill_colors(kColorMedGray, kColorLightGray);
    return;
  }

  // The one genuinely slow step, two to four frames of it, and the reason
  // view_bitmap_state exists: coming from the center view the bitmap still
  // holds the pristine art, so only the shift below is needed.
  if (view_bitmap_state != VIEW_CENTER) {
    oscar_expand_lzo(kViewBitmapDst, kViewPanelBitmapCompressed);
    // The expansion overwrote the heading strip and the ammo counter with the
    // default bitmap.
    gfx_invalidate_panel_bitmap();
  }
  view_bitmap_state = state;
  const bool is_left = (state == VIEW_LEFT);
  if (state != VIEW_CENTER) {
    _view_shift_bitmap(is_left);
  }

  // Colors last, and always from the compressed copy: the blackout destroyed
  // the center art that the shift used to read out of screen and color RAM.
  // Re-expanding it costs two 440-byte LZO passes, which together with the
  // shift is well under a frame, so the finished panel appears in one go
  // rather than being wiped in a column at a time.
  oscar_expand_lzo(kViewScreenDst, kViewPanelScreenCompressed);
  oscar_expand_lzo(kViewColorDst, kViewPanelColorCompressed);
  if (state != VIEW_CENTER) {
    _view_shift_colors(is_left);
  }
}

void view_invalidate_bitmap() { view_bitmap_state = VIEW_UNKNOWN; }

void view_update_view(view_state_t new_state) {
  if (new_state == view_state) {
    return;
  }
  mem_finish_flip();
  view_state = new_state;
  // Unlike every other caller of this, the simulation is still running and the
  // raster split still owns the screen. view_refresh_panel() is written for
  // that case; the old shortcut for "the previous state was already center"
  // now lives inside it, as the view_bitmap_state test.
  view_refresh_panel();
}

#pragma optimize(pop)
