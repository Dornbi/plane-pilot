#include "rain.h"

#ifdef __ENABLE_RAIN__

#include <string.h>

#include "chardefs.h"
#include "flight.h"
#include "fmath.h"
#include "sound_asm.h"
#include "view.h"

#include <c64/memmap.h>

// Slower than this, standing or rolling to a stop, it falls straight down.
static const int16_t kRainSlow = 0x0200;

#pragma bss(bss2)
uint8_t rain_level;
uint8_t rain_events;
volatile uint8_t rain_go;
volatile uint8_t rain_dx;
volatile uint8_t rain_dy;
volatile uint8_t rain_art;
volatile uint8_t rain_frozen;
volatile uint8_t rain_flash[2];
uint8_t rain_lit;
uint8_t rain_rng;
uint8_t rain_at[8];
uint8_t rain_side[8];
uint8_t rain_x[8];
uint8_t rain_y[8];
uint8_t rain_ptr[8];
uint8_t rain_big[8];
uint8_t rain_tmp;
uint8_t rain_last;
uint8_t rain_msbx;
uint8_t rain_shown;
uint8_t rain_twice;

// The storm's clocks, in frames: to the next strike, and to the last one's
// thunder.
static uint8_t _rain_wait;
static uint8_t _rain_thunder;
static uint8_t _rain_seed;
#pragma bss(bss)

uint8_t rain_tab_x[kRainAngles * kRainSteps];
uint8_t rain_tab_y[kRainAngles * kRainSteps];

// The sprites the frame uses, by how many there are.
const uint8_t kRainFree[9] = {0x00, 0x01, 0x03, 0x07, 0x0F,
                              0x1F, 0x3F, 0x7F, 0xFF};
// What a sprite looks like on its way out: the short needle, then a patch of
// streaks, then the same at twice the size.
const uint8_t kRainArt[kRainSteps] = {
    kSpriteDefShortArmBitmap, kSpriteDefShortArmBitmap,
    kSpriteDefShortArmBitmap, kRainBlock,
    kRainBlock, kRainBlock, kRainBlock, kRainBlock,
    kRainBlock, kRainBlock, kRainBlock, kRainBlock,
    kRainBlock, kRainBlock, kRainBlock, kRainBlock};
const uint8_t kRainBig[kRainSteps] = {0, 0, 0, 0, 0, 0, 1, 1,
                                      1, 1, 1, 1, 1, 1, 1, 1};
const uint8_t kRainSky[2] = {0xFF, 0x00};

// 2048 cos((i - 8) * 11.25 degrees): an angle's cosine is at i + 8, and its
// sine at i.
static const int16_t kRainCos[kRainAngles + 8] = {
    0,    400,  784,   1138,  1448,  1703,  1892,  2009,
    2048, 2009, 1892,  1703,  1448,  1138,  784,   400,
    0,    -400, -784,  -1138, -1448, -1703, -1892, -2009};

#pragma optimize(push, outline)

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
      const bool near = s >= kRainNear;
      rain_tab_x[at] = (near ? kRainNearMidX : kRainMidX) + (uint8_t)(x >> 7);
      int16_t dy = y >> 7;
      if (dy > 120) {
        dy = 120;
      } else if (dy < -120) {
        dy = -120;
      }
      rain_tab_y[at] = (near ? kRainNearMidY : kRainMidY) - (uint8_t)dy;
      x += (x >> 3) + (x >> 5);
      y += (y >> 3) + (y >> 5);
      ++at;
    }
  }
}

void rain_start(uint8_t level) {
  rain_level = level;
  rain_events = 0;
  rain_flash[0] = 0;
  rain_flash[1] = 0;
  if (rain_lit) {
    // Left in mid-flash, perhaps for a mission without rain, whose interrupt
    // would not put the light out.
    rain_lit = 0;
    memset(kCharRam + kCharSolid11 * 8, 0xFF, 8);
    vic.color_back1 = color_scheme.ground;
    vic.color_back2 = color_scheme.grndobj;
  }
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
    rain_y[i] = kRainNearTopY + (i << 3) + (i << 2);
    rain_at[i] = (uint8_t)(i << 5) + i + 2;
    rain_side[i] = i & 1;
    rain_ptr[i] = kRainBlock;
    rain_big[i] = 1;
  }
}

// From 1/2048 pixels, modulo 32, to pixels: n steps along (dx, dy), back if n
// is negative, plotting on the way if there is a block to.
static uint16_t _rain_pen_x, _rain_pen_y;
static void _rain_walk(uint16_t dx, uint16_t dy, int8_t n, uint8_t *block) {
  if (n < 0) {
    dx = 0 - dx;
    dy = 0 - dy;
    n = -n;
  }
  while (n != 0) {
    if (block) {
      const uint8_t px = _rain_pen_x >> 11;
      const uint8_t py = _rain_pen_y >> 11;
      if (px < 24 && py < kSpriteHeightPixels) {
        const uint8_t o = (uint8_t)(py + py + py + (px >> 3));
        block[o] |= kBit[(px & 7) ^ 7];
      }
    }
    _rain_pen_x += dx;
    _rain_pen_y += dy;
    --n;
  }
}

// The patch, before it is turned: each streak's way across from the middle, the
// way on to its end, and its length.
static const uint8_t kRainStreaks = 4;
static const int8_t kRainAcross[kRainStreaks] = {-9, -3, 4, 9};
static const int8_t kRainOn[kRainStreaks] = {-1, -8, 1, -6};
static const uint8_t kRainLong[kRainStreaks] = {6, 8, 8, 6};

// A patch for each angle. Drawn, not stored, as the blocks have to be written
// again after every title and map.
void rain_draw_art(void) {
  if (rain_level == 0) {
    return;
  }
  mmap_set(MMAP_RAM);
  uint8_t *block = kTitleSpriteData;
  memset(block, 0, 64 * kRainAngles);
  for (uint8_t a = 0; a < kRainAngles; ++a) {
    const uint16_t dx = (uint16_t)kRainCos[a];
    const uint16_t dy = 0 - (uint16_t)kRainCos[a + 8];
    for (uint8_t n = 0; n < kRainStreaks; ++n) {
      _rain_pen_x = (kSpriteDefArmCenterX << 11) + 1024;
      _rain_pen_y = (kSpriteDefArmCenterY << 11) + 1024;
      _rain_walk(0 - dy, dx, kRainAcross[n], nullptr);
      _rain_walk(dx, dy, kRainOn[n], nullptr);
      _rain_walk(dx, dy, kRainLong[n], block);
    }
    block += 64;
  }
  mmap_set(MMAP_NO_ROM);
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
    rain_art = kRainBlock;
  } else if (view_state == VIEW_LEFT) {
    // To the rear, and a little down.
    rain_go = 0;
    rain_dx = (uint8_t)-10;
    rain_dy = 4;
    rain_art = kRainBlock + 7;
  } else if (view_state == VIEW_RIGHT) {
    rain_go = 0;
    rain_dx = 10;
    rain_dy = 4;
    rain_art = kRainBlock + 9;
  } else {
    rain_go = view_state == VIEW_BACK ? 0xFF : 1;
  }
  if (rain_level < 2 || flight_paused) {
    return;
  }
  if (_rain_thunder != 0 && --_rain_thunder == 0) {
    rain_events = FLIGHT_EV_THUNDER;
  }
  if (--_rain_wait == 0) {
    // The thunder half a second to two seconds behind, and the next one 5 to
    // 18 seconds on.
    const uint8_t r = _rain_rand();
    _rain_thunder = 5 + (r & 15);
    _rain_wait = 60 + (_rain_rand() >> 1);
    // Two long flashes and a short one, or two long ones. Never more than
    // three in a second, for those whom flicker harms.
    rain_flash[1] = (r & 0x20) ? 0x0E : 0x31;
    rain_flash[0] = (r & 0x20) ? 0x07 : 0xC3;
  }
}

#pragma optimize(pop)

#endif
