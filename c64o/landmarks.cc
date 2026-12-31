#include "landmarks.h"

#ifdef __ENABLE_LANDMARKS__

#include <string.h>

#ifdef __OSCAR64__
#include <c64/memmap.h>
#else
#define MMAP_NO_ROM 0x35
#define MMAP_RAM 0x30
static char mmap_set(char pla) { return pla; }
#endif

#ifdef __ENABLE_CLOUDS__
#include "clouds_asm.h"
#endif
#include "color.h"
#include "flight.h"
#include "fmath.h"
#include "mem.h"
#include "rain.h"
#include "spritedef.h"
#include "sprites.h"
#include "vec.h"
#include "world.h"

// 12 sprite blocks at $D000-$D2FF (VIC bank 3 pointers 64..75), time-shared
// with map screen RAM and the menu's title aircraft — completely free during
// ppilot flight and rebuilt by landmarks_init() on every simulation entry.
static const uint8_t kLandmarkDotBlock = kTitleSpriteBlock;        // 64..67
static const uint8_t kLandmarkMedArmBlock = kTitleSpriteBlock + 4; // 68..75

static_assert(kLandmarkMedArmBlock + 8 <= 80,
              "landmark sprites must fit $D000-$D3FF below kSpriteData ($D400)");

#ifdef __OSCAR64__
static uint8_t *const kLandmarkSpriteData = (uint8_t *)0xD000;
#else
static uint8_t _landmark_host_vram[12 * 64];
static uint8_t *const kLandmarkSpriteData = _landmark_host_vram;
#endif

// All 12 landmark sprites (4 solid round runway centerline dots + 8
// medium-short trunk arms) have non-zero pixels strictly in byte 1 (x = 8..15)
// of consecutive rows 7..13. Each descriptor packs (start_row * 3 + 1) in
// bits 0..4 (22..31) and row_count in bits 5..7 (1..7).
#define LM_SPR(row, cnt) ((uint8_t)(((row) * 3 + 1) | ((cnt) << 5)))

static const uint8_t kLandmarkSpriteDesc[12] = {
    // 4 runway centerline dots: 2x1, 2x2, 4x3, 6x4 centred at (12, 10).
    LM_SPR(10, 1), LM_SPR(10, 2), LM_SPR(9, 3), LM_SPR(8, 4),
    // 8 medium-short trunk arms (~7 px, 2 px thick, 0..157.5 deg in 22.5 steps).
    LM_SPR(7, 7), LM_SPR(7, 7), LM_SPR(8, 5), LM_SPR(9, 4),
    LM_SPR(10, 2), LM_SPR(9, 4), LM_SPR(8, 5), LM_SPR(7, 7),
};

static const uint8_t kLandmarkSpriteRows[51] = {
    0x18,                                     // dot 0: 2x1 (1024..2048 m)
    0x18, 0x18,                               // dot 1: 2x2 (512..1024 m)
    0x18, 0x3C, 0x18,                         // dot 2: 4x3 (256..512 m)
    0x3C, 0x7E, 0x7E, 0x3C,                   // dot 3: 6x4 (< 256 m)
    0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, // arm 0 (0 deg)
    0x06, 0x06, 0x0C, 0x0C, 0x0C, 0x18, 0x18, // arm 1 (22.5 deg)
    0x03, 0x06, 0x0C, 0x18, 0x30,             // arm 2 (45 deg)
    0x03, 0x1F, 0x7C, 0x60,                   // arm 3 (67.5 deg)
    0x7F, 0x7F,                               // arm 4 (90 deg)
    0x60, 0x7C, 0x1F, 0x03,                   // arm 5 (112.5 deg)
    0x30, 0x18, 0x0C, 0x06, 0x03,             // arm 6 (135 deg)
    0x18, 0x18, 0x0C, 0x0C, 0x0C, 0x06, 0x06, // arm 7 (157.5 deg)
};

// Base pivots for the 8 medium-short trunk arms (~7 px, 22.5 deg steps,
// 0..157.5). Each segment runs from (px, py) to (24 - px, 20 - py), symmetric
// about (12, 10), so dir >= 16 mirrors cleanly through (2 * 12, 2 * 10) just
// like kSpriteDefLongArm / kSpriteDefShortArm.
static const sprite_arm_t kLandmarkMedArm[8] = {
    {12, 13}, // 0 deg
    {11, 13}, // 22.5 deg
    {10, 12}, // 45 deg
    {9, 11},  // 67.5 deg
    {9, 10},  // 90 deg
    {9, 9},   // 112.5 deg
    {10, 8},  // 135 deg
    {11, 7},  // 157.5 deg
};

// Landmark init and sparse per-frame candidate pass: optimize for size.
#pragma optimize(push, 0, size, outline)

void landmarks_init(void) {
  mmap_set(MMAP_RAM);
  memset(kLandmarkSpriteData, 0, 12 * 64);

  const uint8_t *src = kLandmarkSpriteRows;
  uint8_t *blk = kLandmarkSpriteData;
  for (uint8_t i = 0; i < 12; ++i) {
    uint8_t desc = kLandmarkSpriteDesc[i];
    uint8_t off = (uint8_t)(desc & 0x1F);
    for (uint8_t n = (uint8_t)(desc >> 5); n != 0; --n, off += 3) {
      blk[off] = *src++;
    }
    blk += 64;
  }

  mmap_set(MMAP_NO_ROM);
}

// --- Per-frame landmark projection -----------------------------------------

#ifdef __OSCAR64__
#pragma bss(bss2)
#endif
static int16_t _lm_sx;
static int16_t _lm_sy;
#if !defined(__OSCAR64__) || !defined(__ENABLE_CLOUDS__)
static int16_t _lm_dz;
static int16_t _lm_z[3];
static uint8_t _lm_z_valid[3];
#endif
#ifdef __OSCAR64__
#pragma bss(bss)
#endif

static const int16_t kRunwayDotCullU = 2048;
static const int16_t kRunwaySiteCullU = 2560; // cull + 384 m max dot offset

// Trees: visible below 1,000 ft (0x020000 in 24.8), within 1,536 m.
static const uint32_t kTreeMaxAlt = 0x020000;
static const int16_t kTreeCullU = 1536;

static const uint16_t kRunwayX[2] = {4u * 1024u, 12u * 1024u};
static const uint16_t kRunwayY[2] = {8u * 1024u, 24u * 1024u};
static const int16_t kRunwayDotOy = -64;

static __noinline bool _lm_outside(int16_t v, int16_t r) {
  return (uint16_t)(v + r) > (uint16_t)(r << 1);
}

static __noinline uint16_t _lm_down9(uint32_t v) {
  return (uint16_t)(v >> 9);
}

static const int16_t kTreeJitter[8] = {-144, -96, -48, 0, 48, 96, 144, 192};

#if !defined(__OSCAR64__) || !defined(__ENABLE_CLOUDS__)
static int16_t _lm_dot(uint8_t axis) {
  const vec3_t *row = &world_cam.front + axis;
  if (!_lm_z_valid[axis]) {
    _lm_z_valid[axis] = 1;
    _lm_z[axis] = vec_fastmul8p8(row->z, _lm_dz);
  }
  return _lm_z[axis] + vec_fastmul8p8(row->x, vec_v.x) +
         vec_fastmul8p8(row->y, vec_v.y);
}
#endif

// Clockwise 0..31 direction of world-up (0, 0, +1) on screen, matching
// kSpriteDefLongArm / kSpriteDefShortArm (0 = straight up, 8 = right, 16 = down).
static uint8_t _lm_up_dir(void) {
  int16_t up_z = world_cam.up.z;
  int16_t left_z = world_cam.left.z;
  uint8_t q = (uint8_t)((_get_ratio(up_z, left_z) + 4) >> 3);
  if (up_z >= 0) {
    if (left_z <= 0) {
      return q;
    }
    return (uint8_t)((32 - q) & 31);
  }
  if (left_z <= 0) {
    return (uint8_t)(16 - q);
  }
  return (uint8_t)(16 + q);
}

// Projects ground-plane world delta (vec_v.x, vec_v.y, dz) using the shared
// camera-row dot routine. Returns forward depth cx (> 8 and <= max_cull) on
// hit and writes screen coordinates to _lm_sx / _lm_sy, or returns 0 if culled.
static int16_t _lm_project_ground(int16_t max_cull) {
  if (_lm_outside(vec_v.x, max_cull) || _lm_outside(vec_v.y, max_cull)) {
    return 0;
  }
#if defined(__OSCAR64__) && defined(__ENABLE_CLOUDS__)
  int16_t cx = _clouds_dot(0);
#else
  int16_t cx = _lm_dot(0);
#endif
  if (cx <= 8 || cx > max_cull) {
    return 0;
  }
#if defined(__OSCAR64__) && defined(__ENABLE_CLOUDS__)
  int16_t cz = _clouds_dot(2);
#else
  int16_t cz = _lm_dot(2);
#endif
  int16_t vert = (cx >> 2) + 128;
  if (_lm_outside(cz, vert)) {
    return 0;
  }
#if defined(__OSCAR64__) && defined(__ENABLE_CLOUDS__)
  int16_t cy = _clouds_dot(1);
#else
  int16_t cy = _lm_dot(1);
#endif
  int16_t lat = (cx >> 1) + (vert >> 1) + 64;
  if (_lm_outside(cy, lat)) {
    return 0;
  }
  vec_v.x = cx;
  vec_v.y = cy;
  vec_v.z = cz;
  if (!vec_project_once()) {
    return 0;
  }
  _lm_sx = (int16_t)kScreenWidthPixels / 2 - vec_sx;
  _lm_sy = (int16_t)kViewportEndYPixels / 2 - vec_sy;
  return cx;
}

// 512 m sub-cell hash tables (32 + 64 = 96 B, 4 sub-cells per 1,024 m map
// tile): (h & 15) < 3 (~18.75% per sub-cell = ~0.74 trees per open tile)
// averages 0.64 trees / 0.70 sprite slots in view when flying low.
static const uint8_t kTreeHashX[32] = {
    28,  96,  165, 247, 85,  146, 206, 61,  67,  132, 216,
    116, 177, 239, 90,  34,  104, 171, 250, 72,  140, 223,
    122, 185, 232, 83,  43,  111, 160, 241, 79,  157,
};
static const uint8_t kTreeHashY[64] = {
    12,  176, 28,  232, 36,  96,  229, 171, 93,  247, 77,  91,  197,
    79,  70,  250, 82,  86,  254, 42,  162, 254, 167, 45,  243, 21,
    143, 5,   131, 13,  136, 28,  188, 40,  220, 48,  108, 217, 183,
    105, 235, 65,  79,  209, 67,  82,  238, 94,  98,  242, 54,  174,
    242, 179, 57,  255, 9,   155, 17,  143, 1,   148, 40,  176,
};

static void _lm_add_tree_crown(int16_t depth, int16_t sx, int16_t sy,
                               uint8_t rung, int8_t py_override) {
  const sprite_cloud_rung_t *meta = &kSpriteDefCloudRung[rung];
  int8_t py = py_override ? py_override : meta->pivot_y;
  if (!sprites_stack_add(depth, sx, sy, meta->pivot_x, py, meta->bitmap,
                         meta->bitmap2, COLOR_TREE_TOP,
                         kSpriteFlagExpandX | kSpriteFlagAlignDither) &&
      meta->bitmap2 != kSpriteNoBitmap) {
    // If a 1x2 crown clips the bottom panel cut, fall back to the largest 1x1
    // crown (rung 4) so close trees stay visible down to the panel edge.
    const sprite_cloud_rung_t *fb = &kSpriteDefCloudRung[4];
    sprites_stack_add(depth, sx, sy, fb->pivot_x, fb->pivot_y, fb->bitmap,
                      kSpriteNoBitmap, COLOR_TREE_TOP,
                      kSpriteFlagExpandX | kSpriteFlagAlignDither);
  }
}

void landmarks_add_candidates(void) {
#ifdef __ENABLE_FOG__
  if (world_in_cloud) {
    return;
  }
#endif

  const uint16_t ex = _lm_down9(flight_eye_x);
  const uint16_t ey = _lm_down9(flight_eye_y);
  const int16_t dz = -(int16_t)_lm_down9(flight_eye_z);

#if defined(__OSCAR64__) && defined(__ENABLE_CLOUDS__)
  _clouds_dz = dz;
  _clouds_z_valid[0] = 0;
  _clouds_z_valid[1] = 0;
  _clouds_z_valid[2] = 0;
#else
  _lm_dz = dz;
  _lm_z_valid[0] = 0;
  _lm_z_valid[1] = 0;
  _lm_z_valid[2] = 0;
#endif

  // --- 1. Runway centerline dots (Runway 1 & Runway 2) ---------------------
  for (uint8_t r = 0; r < 2; ++r) {
    int16_t sdx = (int16_t)(((kRunwayX[r] - ex + 0x2000u) & 0x3FFFu) - 0x2000u);
    if (_lm_outside(sdx, kRunwaySiteCullU)) {
      continue;
    }
    int16_t sdy = (int16_t)(((kRunwayY[r] - ey + 0x4000u) & 0x7FFFu) - 0x4000u);
    if (_lm_outside(sdy, kRunwaySiteCullU)) {
      continue;
    }
    int16_t dy = sdy + kRunwayDotOy;
    int16_t ox = -384;
    for (uint8_t i = 0; i < 4; ++i, ox += 256) {
      vec_v.x = sdx + ox;
      vec_v.y = dy;
      int16_t cx = _lm_project_ground(kRunwayDotCullU);
      if (cx == 0) {
        continue;
      }
      uint8_t rung = 0;
      if (cx < 256) {
        rung = 3;
      } else if (cx < 512) {
        rung = 2;
      } else if (cx < 1024) {
        rung = 1;
      }
      sprites_stack_add(cx, _lm_sx, _lm_sy, 12, 10,
                        (uint8_t)(kLandmarkDotBlock + rung), kSpriteNoBitmap,
                        COLOR_RWY_DOT, 0);
    }
  }

  // --- 2. Rarely scattered low-altitude trees (not in rain) ----------------
#ifdef __ENABLE_RAIN__
  if (rain_level != 0) {
    return;
  }
#endif
  if (flight_eye_z >= kTreeMaxAlt) {
    return;
  }

  uint8_t up_dir = 0xFF;
  uint8_t eye_gx = (uint8_t)((uint16_t)(ex + 512u) >> 10);
  uint8_t eye_gy = (uint8_t)((uint16_t)(ey + 512u) >> 10);

  static const int16_t kTreeCellCullU = 1984; // kTreeCullU (1536) + max sub-cell offset (448)
  for (int8_t rx = -2; rx <= 2; ++rx) {
    uint8_t gcx = (uint8_t)((eye_gx + rx) & kWorldMapHeightMask);
    uint16_t cell_x = (uint16_t)gcx << 10;
    int16_t base_dx =
        (int16_t)(((cell_x - ex + 0x2000u) & 0x3FFFu) - 0x2000u);
    if (_lm_outside(base_dx, kTreeCellCullU)) {
      continue;
    }
    const uint8_t *map_row = world_map_row(gcx);

    for (int8_t ry = -2; ry <= 2; ++ry) {
      uint8_t gcy = (uint8_t)((eye_gy + ry) & kWorldMapWidthMask);
      if (world_map_cell(map_row, gcy) != MAP_DOT_GROUND) {
        continue;
      }

      uint16_t cell_y = (uint16_t)gcy << 10;
      int16_t base_dy =
          (int16_t)(((cell_y - ey + 0x4000u) & 0x7FFFu) - 0x4000u);
      if (_lm_outside(base_dy, kTreeCellCullU)) {
        continue;
      }

      // Check the 4 512 m sub-cells inside this open MAP_DOT_GROUND tile.
      uint8_t tx0 = (uint8_t)(gcx << 1);
      uint8_t ty0 = (uint8_t)(gcy << 1);
      for (uint8_t sr = 0; sr < 2; ++sr) {
        uint8_t hx = kTreeHashX[tx0 + sr];
        int16_t sub_dx = base_dx + (sr ? 256 : -256);
        for (uint8_t sc = 0; sc < 2; ++sc) {
          uint8_t h = (uint8_t)(hx + kTreeHashY[ty0 + sc]);
          if ((h & 15) >= 3) {
            continue;
          }

          // Sub-cell jitter in [-144, +192] m (steps of 48 m), keeping every
          // tree inside [-400, +448] m of its open tile.
          int16_t sub_dy = base_dy + (sc ? 256 : -256);

          vec_v.x = sub_dx + kTreeJitter[h >> 5];
          vec_v.y = sub_dy + kTreeJitter[(h >> 2) & 7];
          int16_t cx = _lm_project_ground(kTreeCullU);
          if (cx == 0) {
            continue;
          }

          if (cx >= 1024) {
            // Far tree (1024..1536 m): single 2x1 cloud crown on the ground.
            _lm_add_tree_crown(cx, _lm_sx, _lm_sy, 1, 14);
            continue;
          }

          // Tree inside 1,024 m: roll-rotated 1x arm trunk + 2x1 cloud crown
          // (1x1 or 1x2) bolted to its tip. Never Y-expanded.
          if (up_dir == 0xFF) {
            up_dir = _lm_up_dir();
          }
          const sprite_arm_t *arm;
          uint8_t trunk_bmp;
          uint8_t mirror;
          uint8_t crown_rung;

          if (cx < 640) {
            uint8_t a = up_dir & 15;
            mirror = up_dir & 16;
            if (cx < 320) {
              arm = &kSpriteDefLongArm[a];
              trunk_bmp = (uint8_t)(kSpriteDefLongArmBitmap + a);
              crown_rung = (cx < 160) ? 5 : 4; // 1x2 (26x25) or 1x1 (22x21)
            } else {
              arm = &kSpriteDefShortArm[a];
              trunk_bmp = (uint8_t)(kSpriteDefShortArmBitmap + a);
              crown_rung = 3; // 1x1 cloud crown (18x17)
            }
          } else {
            uint8_t d = (uint8_t)((up_dir + 1) & 31);
            uint8_t a = (uint8_t)((d >> 1) & 7);
            arm = &kLandmarkMedArm[a];
            trunk_bmp = (uint8_t)(kLandmarkMedArmBlock + a);
            mirror = d & 16;
            crown_rung = 2; // 1x1 cloud crown (14x13)
          }
          int8_t px = arm->pivot_x;
          int8_t py = arm->pivot_y;

          if (mirror) {
            px = (int8_t)(2 * kSpriteDefArmCenterX - px);
            py = (int8_t)(2 * kSpriteDefArmCenterY - py);
          }

          // Vector from base pivot (px, py) to arm tip (24 - px, 20 - py).
          // Place crown centre at 1.5x along the trunk so the trunk enters the
          // lower third of the crown with 3-11 px of visible trunk below it.
          int8_t tip_dx = (int8_t)(2 * kSpriteDefArmCenterX - (px << 1));
          int8_t tip_dy = (int8_t)(2 * kSpriteDefArmCenterY - (py << 1));
          int8_t crown_dx = (int8_t)(tip_dx + (tip_dx >> 1));
          int8_t crown_dy = (int8_t)(tip_dy + (tip_dy >> 1));

          // Crown at depth cx (draws in front of trunk), trunk at cx + 1.
          sprites_stack_add((int16_t)(cx + 1), _lm_sx, _lm_sy, px, py,
                            trunk_bmp, kSpriteNoBitmap, COLOR_TREE_TRUNK, 0);
          _lm_add_tree_crown(cx, _lm_sx + crown_dx, _lm_sy + crown_dy,
                             crown_rung, 0);
        }
      }
    }
  }
}

#pragma optimize(pop)

#endif
