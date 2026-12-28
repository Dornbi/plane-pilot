#include "rain.h"

#ifdef __ENABLE_RAIN__

#include "box.h"
#include "flight.h"
#include "fmath.h"
#include "gfx.h"
#include "render.h"
#include "sound_asm.h"
#include "vec.h"
#include "view.h"

// Slower than this, standing or rolling to a stop, it falls straight down.
static const int16_t kRainSlow = 0x0200;

#pragma bss(bss2)
uint8_t rain_level;
uint8_t rain_events;
volatile uint8_t rain_go;
volatile uint8_t rain_dx;
volatile uint8_t rain_dy;
volatile uint8_t rain_art;
volatile uint8_t rain_off_x;
volatile uint8_t rain_off_y;
volatile uint8_t rain_frozen;
uint8_t rain_flip_span;
volatile uint8_t rain_lit[2];
uint8_t rain_rng;
uint8_t rain_at[8];
uint8_t rain_side[8];
uint8_t rain_x[8];
uint8_t rain_y[8];
uint8_t rain_ptr[8];
uint8_t rain_tmp;
uint8_t rain_last;
uint8_t rain_msbx;
uint8_t rain_shown;

// The storm's clocks, in frames, or 12ths of a second if those are shorter: to
// the next strike, and to the last one's thunder.
static uint8_t _rain_wait;
static uint8_t _rain_thunder;
static uint8_t _rain_tick;
// The flicker still to come, a bit a tick of those from bit 0, 1 lit, and
// whether the sky is.
static uint8_t _rain_flash;
static bool _rain_sky_lit;
// The scheme's own sky.
static uint8_t _rain_sky8;
static uint8_t _rain_grad1_8;
static uint8_t _rain_seed;
#pragma bss(bss)

uint8_t rain_tab_x[kRainAngles * kRainSteps];
uint8_t rain_tab_y[kRainAngles * kRainSteps];

// The sprites the frame uses, by how many there are.
const uint8_t kRainFree[9] = {0x00, 0x01, 0x03, 0x07, 0x0F,
                              0x1F, 0x3F, 0x7F, 0xFF};
// How far above dead ahead the rain comes from, in pixels, by flight_speed in
// 1/2 of its high byte: it falls as fast as ever, so the slower the aircraft
// the steeper. 13 at a cruise and 20 on approach.
static const uint8_t kRainAboveSpeeds = 32;
static const uint8_t kRainAbove[kRainAboveSpeeds] = {
    54, 54, 54, 54, 53, 44, 37, 32, 28, 25, 23, 21,
    19, 18, 17, 15, 15, 14, 13, 12, 12, 11, 11, 10,
    10, 9, 9, 9, 8, 8, 8, 8};
// The short needle at first, and then the long one.
const uint8_t kRainArt[kRainSteps] = {
    kSpriteDefShortArmBitmap, kSpriteDefShortArmBitmap,
    kSpriteDefShortArmBitmap, kSpriteDefLongArmBitmap,
    kSpriteDefLongArmBitmap,  kSpriteDefLongArmBitmap,
    kSpriteDefLongArmBitmap,  kSpriteDefLongArmBitmap,
    kSpriteDefLongArmBitmap,  kSpriteDefLongArmBitmap,
    kSpriteDefLongArmBitmap,  kSpriteDefLongArmBitmap,
    kSpriteDefLongArmBitmap,  kSpriteDefLongArmBitmap,
    kSpriteDefLongArmBitmap,  kSpriteDefLongArmBitmap};

// 2048 cos((i - 8) * 11.25 degrees): an angle's cosine is at i + 8, and its
// sine at i.
static const int16_t kRainCos[kRainAngles + 8] = {
    0,    400,  784,   1138,  1448,  1703,  1892,  2009,
    2048, 2009, 1892,  1703,  1448,  1138,  784,   400,
    0,    -400, -784,  -1138, -1448, -1703, -1892, -2009};

#pragma optimize(push, 0, size, outline)

static uint8_t _rain_rand(void) {
  _rain_seed = (uint8_t)((_rain_seed << 2) + _rain_seed + 29);
  return _rain_seed ^ (_rain_seed >> 4);
}

// Out of the middle of the view, 24 pixels from it at first and then 5/32
// further at every step: what comes straight on seems to speed up like that.
static void _rain_build_tables(void) {
  uint8_t at = 0;
  for (uint8_t a = 0; a < kRainAngles; ++a) {
    // 1/128 of X's two pixels, and of Y's one.
    int16_t x = kRainCos[a];
    x = (x >> 1) + (x >> 2);
    int16_t y = kRainCos[a + 8];
    y += y >> 1;
    for (uint8_t s = 0; s < kRainSteps; ++s) {
      rain_tab_x[at] = kRainMidX + (uint8_t)(x >> 7);
      int16_t dy = y >> 7;
      if (dy > 120) {
        dy = 120;
      } else if (dy < -120) {
        dy = -120;
      }
      rain_tab_y[at] = kRainMidY - (uint8_t)dy;
      x += (x >> 3) + (x >> 5);
      y += (y >> 3) + (y >> 5);
      ++at;
    }
  }
}

void rain_sync_scheme(void) {
  _rain_sky8 = color_scheme.sky8;
  _rain_grad1_8 = color_scheme.grad1_8;
}

void rain_start(uint8_t level) {
  rain_level = level;
  rain_events = 0;
  rain_flip_span = kGfxFlipWindowSpan - (level != 0 ? 24 : 0);
  rain_lit[0] = 0;
  rain_lit[1] = 0;
  _rain_flash = 0;
  _rain_sky_lit = false;
  _rain_sky8 = color_scheme.sky8;
  _rain_grad1_8 = color_scheme.grad1_8;
  _rain_wait = 25;
  _rain_thunder = 0;
#ifdef __ENABLE_SOUND__
  sound_rain = level;
#endif
  if (level == 0) {
    return;
  }
  _rain_build_tables();
  for (uint8_t i = 0; i < 8; ++i) {
    // Spread over the view, whichever way they will go.
    rain_x[i] = i * 21;
    rain_y[i] = kRainTopY + (i << 3) + (i << 2);
    rain_at[i] = (uint8_t)(i << 5) + i + 2;
    rain_side[i] = i & 1;
    rain_ptr[i] = kSpriteDefLongArmBitmap;
  }
}

void rain_frame(void) {
  if (rain_level == 0) {
    return;
  }
  rain_frozen = flight_paused;
  if (flight_speed < kRainSlow) {
    // Straight down.
    rain_go = 0;
    rain_dx = 0;
    rain_dy = 14;
    rain_art = kSpriteDefLongArmBitmap;
  } else {
    uint8_t i = (uint8_t)((uint16_t)flight_speed >> 7);
    if (i >= kRainAboveSpeeds) {
      i = kRainAboveSpeeds - 1;
    }
    const uint8_t above = kRainAbove[i];
    if (view_state == VIEW_LEFT || view_state == VIEW_RIGHT) {
      // To the rear, and down by as much, with the needle to match: one of its
      // angles is 4 pixels in the 20 across.
      const uint8_t down = above >> 2;
      const uint8_t turn = (uint8_t)(down + 2) >> 2;
      rain_go = 0;
      rain_dy = down;
      if (view_state == VIEW_LEFT) {
        rain_dx = (uint8_t)-10;
        rain_art = kSpriteDefLongArmBitmap + 8 - turn;
      } else {
        rain_dx = 10;
        rain_art = kSpriteDefLongArmBitmap + 8 + turn;
      }
    } else {
      // Above is the sky's, whichever way up the aircraft is, and behind, where
      // the rain goes to, it is below.
      int16_t up = above;
      if (view_state == VIEW_BACK) {
        up = -up;
      }
      rain_off_x = (uint8_t)(0 - (vec_fastmul8p8(up, world_cam.left.z) >> 1));
      rain_off_y = (uint8_t)(0 - vec_fastmul8p8(up, world_cam.up.z));
      rain_go = view_state == VIEW_BACK ? 0xFF : 1;
    }
  }
  if (rain_level < 2 || flight_paused ||
      (uint8_t)(gfx_ticks - _rain_tick) < 4) {
    return;
  }
  _rain_tick = gfx_ticks;
  _rain_flash >>= 1;
  if (_rain_thunder != 0 && --_rain_thunder == 0) {
    rain_events = FLIGHT_EV_THUNDER;
  }
  if (--_rain_wait == 0) {
    // The thunder half a second to two seconds behind, and the next one 5 to
    // 18 seconds on.
    const uint8_t r = _rain_rand();
    _rain_thunder = 5 + (r & 15);
    _rain_wait = 60 + (_rain_rand() >> 1);
    // One flash, or a short one and a long one. Never more than three in a
    // second, for those whom flicker harms.
    _rain_flash = (r & 0x20) ? 0x03 : 0x0D;
  }
}

// The sky's colours are colour RAM's, a cell at a time and cached in the
// horizon's boxes, so the whole frame is drawn in other ones. The registers'
// change with the buffer, in rain_irq().
void rain_light(void) {
  if (rain_level < 2) {
    return;
  }
  const bool lit = (_rain_flash & 1) != 0;
  if (lit != _rain_sky_lit) {
    _rain_sky_lit = lit;
    color_scheme.sky8 = lit ? (kColorWhite | 0x08) : _rain_sky8;
    color_scheme.grad1_8 = lit ? (kColorWhite | 0x08) : _rain_grad1_8;
    box_invalidate();
    render_sky_rows = 0;
  }
  rain_lit[mem_using_alt_buffer ? 1 : 0] = lit;
}

#pragma optimize(pop)

#endif
