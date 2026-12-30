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

// Solid round runway centerline dot widths (4 rungs: 2x1, 2x2, 4x3, 6x4),
// centred at (12, 10).
static const uint8_t kDotStartRow[4] = {10, 10, 9, 8};
static const uint8_t kDotRowCount[4] = {1, 2, 3, 4};
static const uint8_t kDotWidthOff[4] = {0, 1, 3, 6};
static const uint8_t kDotWidths[10] = {
    2,          // 2x1 (far: 1024..2048 m)
    2, 2,       // 2x2 (mid-far: 512..1024 m)
    2, 4, 2,    // 4x3 (mid-near: 256..512 m)
    4, 6, 6, 4, // 6x4 (near: < 256 m)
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

// Transition-only bitmap generation: optimize for size.
#pragma optimize(push, 0, size, outline)

static void _lm_plot(uint8_t *blk, uint8_t x, uint8_t y) {
  if (x < 24 && y < 21) {
    uint8_t off = (uint8_t)((y << 1) + y + (x >> 3));
    blk[off] |= kBit[(x & 7) ^ 7];
  }
}

static void _lm_draw_arm(uint8_t *blk, uint8_t x0, uint8_t y0) {
  uint8_t x1 = (uint8_t)(2 * kSpriteDefArmCenterX - x0);
  uint8_t y1 = (uint8_t)(2 * kSpriteDefArmCenterY - y0);
  int8_t dx = (int8_t)x1 - (int8_t)x0;
  int8_t dy = (int8_t)y1 - (int8_t)y0;
  int8_t sx = dx >= 0 ? 1 : -1;
  int8_t sy = dy >= 0 ? 1 : -1;
  uint8_t adx = (uint8_t)(dx >= 0 ? dx : -dx);
  uint8_t ady = (uint8_t)(dy >= 0 ? dy : -dy);
  bool steep = ady >= adx;
  int8_t err = (int8_t)adx - (int8_t)ady;
  uint8_t x = x0;
  uint8_t y = y0;
  for (;;) {
    _lm_plot(blk, x, y);
    if (steep) {
      _lm_plot(blk, x + 1, y);
    } else {
      _lm_plot(blk, x, y + 1);
    }
    if (x == x1 && y == y1) {
      break;
    }
    int8_t e2 = err << 1;
    if (e2 > -(int8_t)ady) {
      err -= (int8_t)ady;
      x = (uint8_t)((int8_t)x + sx);
    }
    if (e2 < (int8_t)adx) {
      err += (int8_t)adx;
      y = (uint8_t)((int8_t)y + sy);
    }
  }
}

void landmarks_init(void) {
  mmap_set(MMAP_RAM);
  memset(kLandmarkSpriteData, 0, 12 * 64);

  // 4 solid round runway dots at blocks 0..3 ($D000-$D0FF).
  uint8_t *blk = kLandmarkSpriteData;
  for (uint8_t r = 0; r < 4; ++r) {
    uint8_t row = kDotStartRow[r];
    uint8_t cnt = kDotRowCount[r];
    uint8_t wi = kDotWidthOff[r];
    for (uint8_t i = 0; i < cnt; ++i, ++row, ++wi) {
      uint8_t w = kDotWidths[wi];
      uint8_t x = (uint8_t)((24 - w) >> 1);
      for (uint8_t n = 0; n < w; ++n) {
        _lm_plot(blk, x + n, row);
      }
    }
    blk += 64;
  }

  // 8 medium-short trunk arms (~7 px, 2 px thick) at blocks 4..11 ($D100-$D2FF).
  for (uint8_t a = 0; a < 8; ++a) {
    _lm_draw_arm(blk, (uint8_t)kLandmarkMedArm[a].pivot_x,
                 (uint8_t)kLandmarkMedArm[a].pivot_y);
    blk += 64;
  }

  mmap_set(MMAP_NO_ROM);
}

#pragma optimize(pop)

// --- Per-frame landmark projection -----------------------------------------

#pragma optimize(push, nooutline)

static const int16_t kRunwayDotCullU = 2048;
static const int16_t kRunwaySiteCullU = 2560; // cull + 384 m max dot offset

// Trees: visible below 1,000 ft (0x020000 in 24.8), within 1,536 m.
static const uint32_t kTreeMaxAlt = 0x020000;
static const int16_t kTreeCullU = 1536;

static const uint16_t kRunwayX[2] = {4u * 1024u, 12u * 1024u};
static const uint16_t kRunwayY[2] = {8u * 1024u, 24u * 1024u};
static const int16_t kRunwayDotOx[4] = {-384, -128, 128, 384};
static const int16_t kRunwayDotOy = -64;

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

// Projects a world delta (dx, dy) on the ground plane (z = 0) given precomputed
// z terms. Returns forward depth cx (> 8 and <= max_cull) on hit, or 0 if
// culled/off-screen. On hit, writes screen coordinates to *out_sx / *out_sy.
static int16_t _lm_project_ground(int16_t dx, int16_t dy, int16_t max_cull,
                                  int16_t fz_dz, int16_t lz_dz, int16_t uz_dz,
                                  int16_t *out_sx, int16_t *out_sy) {
  if ((uint16_t)(dx + max_cull) > (uint16_t)(max_cull << 1)) {
    return 0;
  }
  if ((uint16_t)(dy + max_cull) > (uint16_t)(max_cull << 1)) {
    return 0;
  }
  int16_t cx = fz_dz + vec_fastmul8p8(world_cam.front.x, dx) +
               vec_fastmul8p8(world_cam.front.y, dy);
  if (cx <= 8 || cx > max_cull) {
    return 0;
  }
  int16_t cz = uz_dz + vec_fastmul8p8(world_cam.up.x, dx) +
               vec_fastmul8p8(world_cam.up.y, dy);
  int16_t vert = (cx >> 2) + 128;
  if ((uint16_t)(cz + vert) > (uint16_t)(vert << 1)) {
    return 0;
  }
  int16_t cy = lz_dz + vec_fastmul8p8(world_cam.left.x, dx) +
               vec_fastmul8p8(world_cam.left.y, dy);
  int16_t lat = (cx >> 1) + (vert >> 1) + 64;
  if ((uint16_t)(cy + lat) > (uint16_t)(lat << 1)) {
    return 0;
  }
  vec_v.x = cx;
  vec_v.y = cy;
  vec_v.z = cz;
  if (!vec_project_once()) {
    return 0;
  }
  *out_sx = (int16_t)kScreenWidthPixels / 2 - vec_sx;
  *out_sy = (int16_t)kViewportEndYPixels / 2 - vec_sy;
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

  const uint16_t ex = (uint16_t)(flight_eye_x >> 9);
  const uint16_t ey = (uint16_t)(flight_eye_y >> 9);
  const int16_t dz = -(int16_t)(flight_eye_z >> 9);

  bool z_valid = false;
  int16_t fz_dz = 0;
  int16_t lz_dz = 0;
  int16_t uz_dz = 0;

  // --- 1. Runway centerline dots (Runway 1 & Runway 2) ---------------------
  for (uint8_t r = 0; r < 2; ++r) {
    int16_t sdx = (int16_t)(((kRunwayX[r] - ex + 0x2000u) & 0x3FFFu) - 0x2000u);
    if ((uint16_t)(sdx + kRunwaySiteCullU) >
        (uint16_t)(kRunwaySiteCullU << 1)) {
      continue;
    }
    int16_t sdy = (int16_t)(((kRunwayY[r] - ey + 0x4000u) & 0x7FFFu) - 0x4000u);
    if ((uint16_t)(sdy + kRunwaySiteCullU) >
        (uint16_t)(kRunwaySiteCullU << 1)) {
      continue;
    }
    if (!z_valid) {
      z_valid = true;
      fz_dz = vec_fastmul8p8(world_cam.front.z, dz);
      lz_dz = vec_fastmul8p8(world_cam.left.z, dz);
      uz_dz = vec_fastmul8p8(world_cam.up.z, dz);
    }
    int16_t dy = sdy + kRunwayDotOy;
    for (uint8_t i = 0; i < 4; ++i) {
      int16_t sx, sy;
      int16_t cx = _lm_project_ground(sdx + kRunwayDotOx[i], dy,
                                      kRunwayDotCullU, fz_dz, lz_dz, uz_dz,
                                      &sx, &sy);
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
      sprites_stack_add(cx, sx, sy, 12, 10, (uint8_t)(kLandmarkDotBlock + rung),
                        kSpriteNoBitmap, COLOR_RWY_DOT, 0);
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

  if (!z_valid) {
    fz_dz = vec_fastmul8p8(world_cam.front.z, dz);
    lz_dz = vec_fastmul8p8(world_cam.left.z, dz);
    uz_dz = vec_fastmul8p8(world_cam.up.z, dz);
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
    if ((uint16_t)(base_dx + kTreeCellCullU) >
        (uint16_t)(kTreeCellCullU << 1)) {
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
      if ((uint16_t)(base_dy + kTreeCellCullU) >
          (uint16_t)(kTreeCellCullU << 1)) {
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
          int16_t jxv = (int8_t)((h >> 5) - 3);
          int16_t jyv = (int8_t)(((h >> 2) & 7) - 3);
          int16_t jx = (int16_t)((jxv << 5) + (jxv << 4));
          int16_t jy = (int16_t)((jyv << 5) + (jyv << 4));
          int16_t sub_dy = base_dy + (sc ? 256 : -256);

          int16_t sx, sy;
          int16_t cx = _lm_project_ground(sub_dx + jx, sub_dy + jy, kTreeCullU,
                                          fz_dz, lz_dz, uz_dz, &sx, &sy);
          if (cx == 0) {
            continue;
          }

          if (cx >= 1024) {
            // Far tree (1024..1536 m): single 2x1 cloud crown on the ground.
            _lm_add_tree_crown(cx, sx, sy, 1, 14);
            continue;
          }

          // Tree inside 1,024 m: roll-rotated 1x arm trunk + 2x1 cloud crown
          // (1x1 or 1x2) bolted to its tip. Never Y-expanded.
          if (up_dir == 0xFF) {
            up_dir = _lm_up_dir();
          }
          int8_t px, py;
          uint8_t trunk_bmp;
          uint8_t mirror;
          uint8_t crown_rung;

          if (cx < 320) {
            uint8_t a = up_dir & 15;
            px = kSpriteDefLongArm[a].pivot_x;
            py = kSpriteDefLongArm[a].pivot_y;
            trunk_bmp = (uint8_t)(kSpriteDefLongArmBitmap + a);
            mirror = up_dir & 16;
            crown_rung = (cx < 160) ? 5 : 4; // 1x2 (26x25) or 1x1 (22x21)
          } else if (cx < 640) {
            uint8_t a = up_dir & 15;
            px = kSpriteDefShortArm[a].pivot_x;
            py = kSpriteDefShortArm[a].pivot_y;
            trunk_bmp = (uint8_t)(kSpriteDefShortArmBitmap + a);
            mirror = up_dir & 16;
            crown_rung = 3; // 1x1 cloud crown (18x17)
          } else {
            uint8_t d = (uint8_t)((up_dir + 1) & 31);
            uint8_t a = (uint8_t)((d >> 1) & 7);
            px = kLandmarkMedArm[a].pivot_x;
            py = kLandmarkMedArm[a].pivot_y;
            trunk_bmp = (uint8_t)(kLandmarkMedArmBlock + a);
            mirror = d & 16;
            crown_rung = 2; // 1x1 cloud crown (14x13)
          }

          if (mirror) {
            px = (int8_t)(2 * kSpriteDefArmCenterX - px);
            py = (int8_t)(2 * kSpriteDefArmCenterY - py);
          }

          // Vector from base pivot (px, py) to arm tip (24 - px, 20 - py).
          // Place crown centre at 1.5x along the trunk so the trunk enters the
          // lower third of the crown with 3-11 px of visible trunk below it.
          int16_t tip_dx = (int16_t)(2 * kSpriteDefArmCenterX - (px << 1));
          int16_t tip_dy = (int16_t)(2 * kSpriteDefArmCenterY - (py << 1));
          int16_t crown_dx = tip_dx + (tip_dx >> 1);
          int16_t crown_dy = tip_dy + (tip_dy >> 1);

          // Crown at depth cx (draws in front of trunk), trunk at cx + 1.
          sprites_stack_add((int16_t)(cx + 1), sx, sy, px, py, trunk_bmp,
                            kSpriteNoBitmap, COLOR_TREE_TRUNK, 0);
          _lm_add_tree_crown(cx, sx + crown_dx, sy + crown_dy, crown_rung, 0);
        }
      }
    }
  }
}

#pragma optimize(pop)

#endif
