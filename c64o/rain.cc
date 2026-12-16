#include "rain.h"

#ifdef __ENABLE_RAIN__

#include <string.h>

#include "chardefs.h"
#include "flight.h"
#include "fmath.h"
#include "sound_asm.h"
#include "sprites.h"
#include "vec.h"
#include "view.h"

#include <c64/memmap.h>

#pragma bss(bss2)
uint8_t rain_level;
uint8_t rain_events;
volatile uint8_t rain_fall;
volatile uint8_t rain_fan[3];
volatile uint8_t rain_flash[2];
uint8_t rain_lit;
uint8_t rain_rng;
uint8_t rain_x[8];
uint8_t rain_y[8];
uint8_t rain_ptr[8];
uint8_t rain_dx[8];
uint8_t rain_tmp;
uint8_t rain_last;
uint8_t rain_msbx;

// The storm's clocks, in frames: to the next strike, to the last one's
// thunder, and of the bolt on screen.
static uint8_t _rain_wait;
static uint8_t _rain_thunder;
static uint8_t _rain_bolt;
// The way to the bolt, level, 256 about the front.
static vec3_t _rain_bolt_dir;
static uint8_t _rain_seed;
#pragma bss(bss)

// The sprites above index i.
const uint8_t kRainMask[8] = {0xFE, 0xFC, 0xF8, 0xF0, 0xE0, 0xC0, 0x80, 0x00};
const uint8_t kRainVariant[8] = {0, 0, 1, 2, 0, 1, 2, 1};
const uint8_t kRainLeanPtr[kRainLeans] = {kRainBlock,
                                          kRainBlock + kRainVariants,
                                          kRainBlock + 2 * kRainVariants};
// Two screen pixels each: with kRainFall, along the streak.
const uint8_t kRainLeanDx[kRainLeans] = {(uint8_t)-2, 0, 2};
const uint8_t kRainSky[2] = {0xFF, 0x00};

#pragma optimize(push, outline)

static uint8_t _rain_rand(void) {
  _rain_seed = (uint8_t)((_rain_seed << 2) + _rain_seed + 29);
  return _rain_seed ^ (_rain_seed >> 4);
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
  _rain_bolt = 0;
#ifdef __ENABLE_SOUND__
  sound_rain = level;
#endif
  for (uint8_t i = 0; i < 8; ++i) {
    // Spread over the fall, and placed as they come round.
    rain_y[i] = kRainTopVY + (i << 4);
    rain_x[i] = i * 24;
    rain_dx[i] = 0;
    rain_ptr[i] = kRainLeanPtr[1];
  }
}

// --- The art ----------------------------------------------------------------
//
// Drawn, not stored, as the blocks have to be written again after every title
// and map. A streak is kRainStreak rows of one pixel, twice that on screen,
// leaning over by 0 or 2 pixels.

static const uint8_t kRainStreaks = 5;
static const uint8_t kRainStreak = 7;
// Column and row of each streak's top, a pattern after another.
static const uint8_t kRainCol[kRainVariants * kRainStreaks] = {
    3, 9, 14, 19, 21, 5, 2, 12, 16, 20, 7, 4, 11, 18, 15};
static const uint8_t kRainRow[kRainVariants * kRainStreaks] = {
    1, 11, 4, 13, 0, 0, 12, 6, 14, 2, 3, 13, 10, 5, 0};

static void _rain_plot(uint8_t *block, uint8_t x, uint8_t y) {
  uint8_t o = (uint8_t)(y + y + y + (x >> 3));
  block[o] |= kBit[(x & 7) ^ 7];
}

void rain_draw_art(void) {
  if (rain_level == 0) {
    return;
  }
  mmap_set(MMAP_RAM);
  uint8_t *block = kTitleSpriteData;
  memset(block, 0, 64 * kRainLeans * kRainVariants);
  for (uint8_t lean = 0; lean < kRainLeans; ++lean) {
    uint8_t s = 0;
    for (uint8_t v = 0; v < kRainVariants; ++v) {
      for (uint8_t n = 0; n < kRainStreaks; ++n) {
        uint8_t x = kRainCol[s];
        uint8_t y = kRainRow[s];
        for (uint8_t r = 0; r < kRainStreak; ++r) {
          _rain_plot(block, x, y);
          ++y;
          if (r == 1 || r == 4) {
            x += lean;
            --x;
          }
        }
        ++s;
      }
      block += 64;
    }
  }
  mmap_set(MMAP_NO_ROM);
}

// A new bolt, 24 x 42 pixels over two blocks, from the top down: a run of a
// few rows one way, then another, and a thinner branch off it.
static void _rain_draw_bolt(void) {
  mmap_set(MMAP_RAM);
  uint8_t *block = kTitleSpriteData + 64 * kRainLeans * kRainVariants;
  memset(block, 0, 128);
  uint8_t x = 12;
  uint8_t branch = 0;
  uint8_t fork = 10 + (_rain_rand() & 15);
  uint8_t run = 0;
  uint8_t dx = 0;
  uint8_t branch_dx = 0;
  uint8_t y = 0;
  for (uint8_t row = 0; row < 2 * kSpriteHeightPixels; ++row) {
    if (row == kSpriteHeightPixels) {
      block += 64;
      y = 0;
    }
    if (run == 0) {
      uint8_t r = _rain_rand();
      run = 2 + (r & 3);
      // Towards the middle from either side.
      dx = (r & 0x20) ? 1 : (uint8_t)-1;
      if (x < 6) {
        dx = 1;
      } else if (x > 17) {
        dx = (uint8_t)-1;
      }
    }
    --run;
    x += dx;
    _rain_plot(block, x, y);
    _rain_plot(block, x + 1, y);
    if (row == fork) {
      branch = x;
      branch_dx = (x < 12) ? 1 : (uint8_t)-1;
    }
    if (branch != 0) {
      if ((row & 3) != 3) {
        branch += branch_dx;
      }
      if (branch > 22) {
        branch = 0;
      } else {
        _rain_plot(block, branch, y);
      }
    }
    ++y;
  }
  mmap_set(MMAP_NO_ROM);
}

// --- The frame --------------------------------------------------------------

// Frames the bolt stands.
static const uint8_t kRainBoltFrames = 4;

static void _rain_strike(void) {
  _rain_draw_bolt();
  // Somewhere in view, level.
  const int16_t off = (int16_t)(int8_t)(_rain_rand() & 0x7F) * 2 - 127;
  _rain_bolt_dir.x =
      world_cam.front.x + vec_fastmul8p8(world_cam.left.x, off);
  _rain_bolt_dir.y =
      world_cam.front.y + vec_fastmul8p8(world_cam.left.y, off);
  _rain_bolt_dir.z = 0;
  _rain_bolt = kRainBoltFrames;
  // The thunder half a second to two seconds behind, and the next one 5 to 18
  // seconds on.
  const uint8_t r = _rain_rand();
  _rain_thunder = 5 + (r & 15);
  _rain_wait = 60 + (_rain_rand() >> 1);
}

void rain_frame(void) {
  if (rain_level == 0) {
    return;
  }
  // Away from the middle ahead and towards it behind, straight down when
  // hardly moving, and to the rear out of the sides.
  uint8_t left = 1, mid = 1, right = 1;
  if (flight_speed >= 0x0200) {
    if (view_state == VIEW_LEFT) {
      left = mid = right = 0;
    } else if (view_state == VIEW_RIGHT) {
      left = mid = right = 2;
    } else if (view_state == VIEW_BACK) {
      left = 2;
      right = 0;
    } else {
      left = 0;
      right = 2;
    }
  }
  rain_fan[0] = left;
  rain_fan[1] = mid;
  rain_fan[2] = right;
  rain_fall = flight_paused ? 0 : kRainFall;
  if (rain_level < 2) {
    return;
  }
  if (!flight_paused) {
    if (_rain_thunder != 0 && --_rain_thunder == 0) {
      rain_events = FLIGHT_EV_THUNDER;
    }
    if (_rain_bolt != 0) {
      // The flash a frame after the strike, as its bolt comes on screen: two
      // long flickers and a short one, or the other way round.
      if (_rain_bolt == kRainBoltFrames) {
        const uint8_t other = _rain_thunder & 1;
        rain_flash[1] = other ? 0x0E : 0x31;
        rain_flash[0] = other ? 0x07 : 0xC3;
      }
      --_rain_bolt;
    }
    if (--_rain_wait == 0) {
      _rain_strike();
    }
  }
  if (_rain_bolt == 0 || world_in_cloud) {
    return;
  }
  vec_transform_inv(&world_cam, &_rain_bolt_dir, &vec_v);
  if (vec_project_once()) {
    // Its foot on the horizon, or as low as a sprite goes if that is lower.
    int16_t y = (int16_t)kViewportEndYPixels / 2 - vec_sy;
    if (y > (int16_t)kViewportEndYPixels) {
      y = kViewportEndYPixels;
    }
    sprites_stack_add(0x7FFE, (int16_t)kScreenWidthPixels / 2 - vec_sx, y, 12,
                      4 * kSpriteHeightPixels, kRainBoltBlock,
                      kRainBoltBlock + 1, kColorWhite,
                      kSpriteFlagExpandX | kSpriteFlagExpandY);
  }
}

#pragma optimize(pop)

#endif
