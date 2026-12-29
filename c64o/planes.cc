#include "planes.h"

#include <stdint.h>
#include <string.h>

#include "planedef.h"
#include "planes_asm.h"
#if defined(__FPILOT__) && defined(__OSCAR64__) && !defined(__TARGET_TEST__)
#include "mem.h"
#endif

// Per-frame path: the outliner (-Oo) would trade cycles for bytes here.
#pragma optimize(push, nooutline)

// A profiling build (-D__PLANES_PROFILE__, with benchmark.h's counters on)
// times each step of planes_render() onto the screen.
#ifdef __PLANES_PROFILE__
#include "benchmark.h"
#define PROFILE_START() bm_start()
#define PROFILE_END(row, label) bm_end((row) * 40 + 20, label)
static const char kProfLayout[] = SCREEN_STR("layout ");
static const char kProfKey[] = SCREEN_STR("key ");
static const char kProfMags[] = SCREEN_STR("mags ");
static const char kProfPairs[] = SCREEN_STR("pairs ");
static const char kProfVerts[] = SCREEN_STR("verts ");
static const char kProfBody[] = SCREEN_STR("body ");
static const char kProfFill[] = SCREEN_STR("fill ");
#ifndef __OSCAR64__
static const char kProfCentre[] = SCREEN_STR("centre ");
#endif
#else
#define PROFILE_START()
#define PROFILE_END(row, label)
#endif

// A port of render() in lib/planes.py. The comments name the step there; the
// reasons are in docs/planes.md and not repeated here. Three things are the
// port's own (docs/planes.md section 11):
//
// - It works in bytes. The size cap keeps every vertex within about 41 px of
//   the centre, so the products are signed bytes, the vertices relative to
//   the centre unsigned ones offset by 128, and once placed in the buffer
//   plain unsigned ones.
// - It relies on the cap for the silhouette fitting its layout -- which
//   lib/planes.py only guards against, and tests/test_planes.py
//   (TestSizeClamp) shows never happens -- so it anchors on the box alone,
//   and fills without clipping to the buffer's sides.
// - A frame with the last one's scale and axes skips the projection.
//
// On the C64 the inner projection, layout, placement and fill steps are
// assembly, in planes_asm.cc; the C for them here is the host's (planes_asm.h).

static const uint8_t kCols = 24;
static const uint8_t kRows = 21;
static const uint8_t kBias = 128;

// fpilot keeps the per-call arrays in the screen's dead rows, over the
// terrain's own scratch (mem.h tscratch): written before they are read, every
// call, and dead between calls.
#ifdef __FPILOT__
#pragma bss(tscratch)
#endif
uint8_t _planes_vx[kPlaneVertMax], _planes_vy[kPlaneVertMax];
// The fuselage's stations: centre and radius (planes_asm.h).
uint8_t _planes_sx[kPlaneBodyCount], _planes_sy[kPlaneBodyCount];
uint8_t _planes_sr[kPlaneBodyCount];
uint8_t _planes_vert_count;
// planes_asm.h's: the pairs' products.
int8_t _planes_tx[32], _planes_ty[32];
#ifdef __FPILOT__
#pragma bss(bss)
#endif

// Magnitudes times k (planes_asm.h), and _px_k the k they hold, 0 for none.
// They depend on nothing else, so they are kept while the distance holds;
// so are the pairs' magnitudes times k. fpilot keeps them in bss2, which
// mem_init() clears (mem.h), and the main region's room for its code.
#ifdef __FPILOT__
#pragma bss(bss2)
#endif
uint8_t _planes_px[kPlaneMagCount];
static uint8_t _px_k;
uint8_t _planes_pv[16];
#ifdef __FPILOT__
#pragma bss(bss)
#endif

// ---------------------------------------------------------------------------
// Fixed point, as lib/planes.py spells it, on vec.h's byte multiply, exact
// fraction and exact division. lib/planes.py's fdiv is vec_div8p8's
// trunc(a * 256 / b): the centre, and the fuselage's unit normal.

static __noinline int16_t _abs16(int16_t a) { return a < 0 ? (int16_t)-a : a; }

// lib/planes.py smul(u, r) for a unit component u (|u| <= 256) and 0 <= r < 256:
// u * r / 256 rounded, as the reference forms it from trunc(2|u| r / 256).
static int8_t _smul(int16_t u, uint8_t r) {
  uint16_t m = (uint16_t)_abs16(u);
  uint16_t p = m >= 256 ? (uint16_t)(r << 8) : vec_mul8x8((uint8_t)m, r);
  int8_t q = (int8_t)(((p >> 7) + 1) >> 1);
  return u < 0 ? (int8_t)-q : q;
}

// |(x, y)| within ~3%: max(hi, 7/8 hi + 1/2 lo).
static uint8_t _norm2(int8_t x, int8_t y) {
  uint8_t ax = (uint8_t)(x < 0 ? -x : x), ay = (uint8_t)(y < 0 ? -y : y);
  uint8_t hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax;
  uint8_t n = (uint8_t)(hi - (hi >> 3) + (lo >> 1));
  return n > hi ? n : hi;
}

void _planes_flat(void) {
  for (uint8_t i = 0; i < kPlaneVertCount; ++i) {
    uint8_t f = kPlaneVertFore[i], l = kPlaneVertLeft[i], u = kPlaneVertUp[i];
    _planes_vx[i] = (uint8_t)(kBias + _planes_tx[f] + _planes_tx[l] + _planes_tx[u]);
    _planes_vy[i] = (uint8_t)(kBias + _planes_ty[f] + _planes_ty[l] + _planes_ty[u]);
  }
}

#ifdef __FPILOT__
#pragma bss(tscratch)
#endif
uint8_t _planes_box_x0, _planes_box_x1, _planes_box_y0, _planes_box_y1;
uint8_t _planes_lbx, _planes_lby, _planes_lxs, _planes_lys;
bool _planes_lcached;
#ifdef __FPILOT__
#pragma bss(bss)
#endif

void _planes_box(uint8_t count) {
  uint8_t minx = _planes_vx[0], maxx = _planes_vx[0], miny = _planes_vy[0], maxy = _planes_vy[0];
  for (uint8_t i = 1; i < count; ++i) {
    if (_planes_vx[i] < minx) minx = _planes_vx[i];
    if (_planes_vx[i] > maxx) maxx = _planes_vx[i];
    if (_planes_vy[i] < miny) miny = _planes_vy[i];
    if (_planes_vy[i] > maxy) maxy = _planes_vy[i];
  }
  _planes_box_x0 = minx;
  _planes_box_x1 = maxx;
  _planes_box_y0 = miny;
  _planes_box_y1 = maxy;
}

bool _planes_key(uint8_t *key, uint16_t slid) {
  uint16_t s9 = slid & 0x1FF;
  uint8_t count = _planes_vert_count;
  uint8_t bx = _planes_lbx, by = _planes_lby;
  uint8_t xs = _planes_lxs, ys = _planes_lys;
  bool differ = false;
  for (uint8_t i = 0; i < count; ++i) {
    uint8_t x = (uint8_t)(_planes_vx[i] - bx);
    uint16_t u = (uint16_t)((uint8_t)(_planes_vy[i] - by) + s9);
    if (xs == 2) {
      x >>= 1;
    }
    uint8_t y = ys == 2 ? (uint8_t)(u >> 1) : (uint8_t)u;
    if (x != key[i] || y != key[kPlaneVertMax + i]) {
      key[i] = x;
      key[kPlaneVertMax + i] = y;
      differ = true;
    }
  }
  return differ;
}

void _planes_tube(int16_t ux, int16_t uy, uint8_t at) {
  int8_t ox[kPlaneBodyCount], oy[kPlaneBodyCount];
  for (uint8_t i = 0; i < kPlaneBodyCount; ++i) {
    ox[i] = _smul(ux, _planes_sr[i]);
    oy[i] = _smul(uy, _planes_sr[i]);
  }
  for (uint8_t i = 0; i < kPlaneBodyCount; ++i, ++at) {
    _planes_vx[at] = (uint8_t)(_planes_sx[i] + ox[i]);
    _planes_vy[at] = (uint8_t)(_planes_sy[i] + oy[i]);
  }
  for (uint8_t i = kPlaneBodyCount; i-- > 0; ++at) {
    _planes_vx[at] = (uint8_t)(_planes_sx[i] - ox[i]);
    _planes_vy[at] = (uint8_t)(_planes_sy[i] - oy[i]);
  }
}

void _planes_fuselage(void) {
  _planes_vert_count = kPlaneVertCount;
  uint8_t *sx = _planes_sx, *sy = _planes_sy, *sr = _planes_sr;
  uint8_t widest = 0;
  for (uint8_t i = 0; i < kPlaneBodyCount; ++i) {
    sx[i] = (uint8_t)(kBias + _planes_tx[kPlaneBodyFore[i]]);
    sy[i] = (uint8_t)(kBias + _planes_ty[kPlaneBodyFore[i]]);
    sr[i] = _planes_px[kPlaneBodyRadius[i]];
    if (sr[i] > sr[widest]) {
      widest = i;
    }
  }
  int8_t fx = (int8_t)(sx[0] - sx[kPlaneBodyCount - 1]);
  int8_t fy = (int8_t)(sy[0] - sy[kPlaneBodyCount - 1]);
  uint8_t n = _norm2(fx, fy);
  if (n > 0) {
    _planes_tube(vec_div8p8((int16_t)-fy, n), vec_div8p8(fx, n), _planes_vert_count);
    _planes_vert_count += 2 * kPlaneBodyCount;
  }
  if (n < (uint16_t)(sr[widest] << 2)) {
    int8_t r = (int8_t)(sr[widest] > 1 ? sr[widest] : 1);
    int8_t h = (int8_t)((vec_mul8x8((uint8_t)r, 106) + 255) >> 8);
    int8_t off[8] = {r, h, (int8_t)-h, (int8_t)-r, (int8_t)-r, (int8_t)-h, h, r};
    uint8_t x = sx[widest], y = sy[widest];
    for (uint8_t i = 0; i < 8; ++i) {
      _planes_vx[_planes_vert_count] = (uint8_t)(x + off[i]);
      _planes_vy[_planes_vert_count] = (uint8_t)(y + off[(i + 6) & 7]);
      ++_planes_vert_count;
    }
  }
}

void _planes_layout(planes_state_t *state, uint8_t level) {
  _planes_box(_planes_vert_count);
  uint8_t minx = _planes_box_x0, maxx = _planes_box_x1;
  uint8_t miny = _planes_box_y0, maxy = _planes_box_y1;
  uint8_t bw = (uint8_t)(maxx - minx), bh = (uint8_t)(maxy - miny);

  uint8_t xs = level == kPlaneLevel1x ? 1 : 2;
  uint8_t ys = 1;
  if (level == kPlaneLevelX &&
      bh > (state->lay.level == kPlaneLevelX && state->lay.ys == 2 ? kPlaneYHold : kPlaneYLimit)) {
    ys = 2;
  }
  bool same = state->lay.level == level && state->lay.ys == ys;
  uint8_t wlim = same && state->lay.cols == 2 ? kPlaneColsHold : (kCols - 1);
  if (xs == 2) {
    wlim <<= 1;
  }
  uint8_t cols = bw > wlim ? 2 : 1;
  uint8_t hlim = same && state->lay.rows == 2 ? kPlaneRowsHold : (kRows - 1);
  if (ys == 2) {
    hlim <<= 1;
  }
  uint8_t rows = bh > hlim ? 2 : 1;
  _planes_lcached = state->key_valid && same && state->lay.cols == cols &&
                    state->lay.rows == rows && state->key_count == _planes_vert_count;

  uint8_t hw = xs == 2 ? kCols : (kCols >> 1);
  if (cols == 2) {
    hw <<= 1;
  }
  uint8_t hh = (rows & ys) == 2   ? (kRows << 1)
               : (rows | ys) == 1 ? (kRows >> 1)
                                  : kRows;
  uint8_t bx = (uint8_t)(((minx + maxx + 1) >> 1) - hw);
  uint8_t by = (uint8_t)(((miny + maxy + 1) >> 1) - hh);

  _planes_lbx = bx;
  _planes_lby = by;
  _planes_lxs = xs;
  _planes_lys = ys;

  state->lay.level = level;
  state->lay.ys = ys;
  state->lay.cols = cols;
  state->lay.rows = rows;
  state->lay.ox = (int8_t)(bx ^ kBias);
  state->lay.oy = (int8_t)(by ^ kBias);
  state->lay.slid = 0;
}

static int16_t _slide(const planes_view_t *view, int16_t oy, uint8_t ys, uint8_t rows) {
  int16_t cut = ys == 2 ? view->cut2 : view->cut1;
  int16_t over = (int16_t)(oy - cut);
  if (rows == 2) {
    over = (int16_t)(over + (ys == 2 ? (kRows << 1) : kRows));
  }
  return over > 0 ? over : 0;
}

int16_t planes_place(const planes_layout_t *lay, const planes_view_t *view,
                     planes_frame_t *frame) {
  uint8_t level = lay->level;
  frame->level = level;
  if (level == kPlaneLevelDot) {
    frame->xs = frame->ys = frame->cols = frame->rows = 1;
    frame->x = (int16_t)(frame->cx - kPlaneDotX);
    frame->y = (int16_t)(frame->cy - kPlaneDotY);
    frame->slid = 0;
    if (frame->y > view->cut1) {
      frame->hidden = kPlaneBelowCut;
    }
    return 0;
  }
  uint8_t ys = lay->ys, rows = lay->rows;
  frame->xs = level == kPlaneLevel1x ? 1 : 2;
  frame->ys = ys;
  frame->cols = lay->cols;
  frame->rows = rows;
  frame->x = (int16_t)(frame->cx + lay->ox);
  int16_t top = (int16_t)(frame->cy + lay->oy);
  int16_t need = _slide(view, top, ys, rows);
  int16_t slid = need > lay->slid ? need : lay->slid;
  frame->y = (int16_t)(top - slid);
  frame->slid = (uint8_t)slid;
  return need;
}

void _planes_mags(uint8_t k) {
  for (uint8_t m = 0; m < kPlaneMagCount; ++m) {
    // magnitude * k / 256 rounded, as trunc(2 * magnitude * k / 256)
    _planes_px[m] = (uint8_t)(((vec_mul8x8((uint8_t)(kPlaneMags[m] << 1), k) >> 8) + 1) >> 1);
  }
  for (uint8_t p = 1; p < 16; ++p) {
    _planes_pv[p] = _planes_px[kPlanePairMag[p]];
  }
}

#ifndef __OSCAR64__
void _planes_axis_products(const mat3_t *axes) {
  _planes_tx[0] = 0;
  _planes_ty[0] = 0;
  const vec3_t *a = &axes->front;
  for (uint8_t i = 0; i < 3; ++i, ++a) {
    for (uint8_t p = kPlaneAxisPairs[i]; p < kPlaneAxisPairs[i + 1]; ++p) {
      int8_t ox = (int8_t)vec_fastmul8p8(a->y, _planes_pv[p]);
      int8_t oy = (int8_t)vec_fastmul8p8(a->z, _planes_pv[p]);
      _planes_tx[p] = (int8_t)-ox;
      _planes_tx[16 + p] = ox;
      _planes_ty[p] = (int8_t)-oy;
      _planes_ty[16 + p] = oy;
    }
  }
}
#endif

#ifdef __FPILOT__
#pragma bss(tscratch)
#endif
static uint8_t *_blk;               // the back buffer's first block
static uint8_t _buf_h, _buf_w1;     // height, and width - 1
static uint8_t _bottom;             // offset of the lower row of blocks
static uint8_t _lo[2 * kRows], _hi[2 * kRows];
static int16_t _ef_slope;
static uint16_t _ef_xb;
static uint8_t _ef_xe, _ef_ye, _ef_y, _ef_dy;
static uint8_t _fp_i;
static struct {
  uint8_t s, n, min_y, y1;
} _fp;
#ifdef __FPILOT__
#pragma bss(bss)
#endif

static void _planes_fill_begin(uint8_t *back, uint8_t cols, uint8_t height) {
  _blk = back;
  _buf_h = height;
  _buf_w1 = (uint8_t)((kCols << (cols - 1)) - 1);
  _bottom = (uint8_t)(cols << 6);
}

// Widen row y's extent to take pixels a..b, in either order.
static __noinline void _put(uint8_t y, uint8_t a, uint8_t b) {
  if (y >= _buf_h) {
    return;
  }
  if (a > b) {
    uint8_t t = a;
    a = b;
    b = t;
  }
  if (a < _lo[y]) _lo[y] = a;
  if (b > _hi[y]) _hi[y] = b;
}

// OR pixels a..b of row y; a <= b <= width - 1.
static __noinline void _fill_span(uint8_t y, uint8_t a, uint8_t b) {
  uint8_t base = y < kRows ? (uint8_t)(y * 3) : (uint8_t)(_bottom + (y - kRows) * 3);
  uint8_t *row = _blk + base;
  uint8_t ja = a >> 3, jb = b >> 3;
  uint8_t lm = kPlaneLeftMask[a & 7], rm = kPlaneRightMask[b & 7];
  if (ja == jb) {
    row[kPlaneByteOffset[ja]] |= (uint8_t)(lm & rm);
    return;
  }
  row[kPlaneByteOffset[ja]] |= lm;
  while (++ja < jb) {
    row[kPlaneByteOffset[ja]] = 0xFF;
  }
  row[kPlaneByteOffset[jb]] |= rm;
}

static __noinline void _planes_fill_edge(uint8_t a, uint8_t b) {
  if (_planes_ly[b] < _planes_ly[a]) {
    uint8_t t = a;
    a = b;
    b = t;
  }
  uint8_t xt = _planes_lx[a];
  _ef_y = _planes_ly[a];
  _ef_xe = _planes_lx[b];
  _ef_ye = _planes_ly[b];
  if (_ef_y == _ef_ye) {
    _put(_ef_y, xt, _ef_xe);
    return;
  }
  _ef_dy = (uint8_t)(_ef_ye - _ef_y);
  int16_t dx = (int16_t)_ef_xe - (int16_t)xt;
  int16_t slope = (int16_t)((uint16_t)dx << 7);
  int16_t half;
  if (_ef_dy == 1) {
    half = slope;
  } else {
    if (_ef_dy > 2) {
      slope = vec_fastmul8p8(dx, (int16_t)kPlaneRecip[_ef_dy - kPlaneRecipFirst]);
    }
    half = (int16_t)(slope >> 1);
  }
  _ef_slope = slope;
  _ef_xb = (uint16_t)((xt << 8) + 128 + half);
  _put(_ef_y, xt, (uint8_t)(_ef_xb >> 8));
  while (++_ef_y < _ef_ye) {
    uint8_t prev = (uint8_t)(_ef_xb >> 8);
    _ef_xb = (uint16_t)(_ef_xb + _ef_slope);
    _put(_ef_y, prev, (uint8_t)(_ef_xb >> 8));
  }
  _put(_ef_ye, (uint8_t)(_ef_xb >> 8), _ef_xe);
}

static __noinline void _planes_fill_poly(uint8_t s, uint8_t n) {
  _fp.s = s;
  _fp.n = n;
  uint8_t min_y = 255, max_y = 0;
  for (uint8_t i = 0; i < n; ++i) {
    uint8_t y = _planes_ly[s + i];
    if (y < min_y) min_y = y;
    if (y > max_y) max_y = y;
  }
  if (min_y >= _buf_h) {
    return;
  }
  _fp.min_y = min_y;
  uint8_t y1 = max_y < _buf_h ? max_y : (uint8_t)(_buf_h - 1);
  _fp.y1 = y1;
  for (uint8_t y = min_y; y <= y1; ++y) {
    _lo[y] = 255;
    _hi[y] = 0;
  }
  for (_fp_i = 0; _fp_i < _fp.n; ++_fp_i) {
    uint8_t a = (uint8_t)(_fp.s + _fp_i);
    uint8_t b = (uint8_t)(_fp_i + 1 == _fp.n ? _fp.s : a + 1);
    _planes_fill_edge(a, b);
  }
  y1 = _fp.y1;
  for (uint8_t y = _fp.min_y; y <= y1; ++y) {
    uint8_t a = _lo[y], b = _hi[y];
    if (a <= b) {
      _fill_span(y, a < _buf_w1 ? a : _buf_w1, b < _buf_w1 ? b : _buf_w1);
    }
  }
}

void planes_fill(const planes_state_t *state, uint8_t *back) {
  PROFILE_START();
  uint8_t cols = state->lay.cols, rows = state->lay.rows;
  uint8_t blocks = cols == 2 ? (uint8_t)(rows << 1) : rows;
  memset(back, 0, (uint16_t)blocks << 6);
  uint8_t height = rows == 2 ? (kRows << 1) : kRows;
  uint16_t slid = (uint16_t)state->lay.slid;
  if (state->lay.ys == 2) {
    slid >>= 1;
  }
  if (slid < height) {
    uint8_t n = state->key_count;
    const uint8_t *key = state->key_x;
    for (uint8_t i = 0; i < n; ++i) {
      _planes_lx[i] = key[i];
      _planes_ly[i] = key[kPlaneVertMax + i];
    }
    _planes_fill_begin(back, cols, height);
    for (uint8_t p = 0; p < 3; ++p) {
      uint8_t first = kPlanePolyStart[p];
      _planes_fill_poly(first, (uint8_t)(kPlanePolyStart[p + 1] - first));
    }
    uint8_t first = kPlanePolyStart[3];
    if (n == kPlaneVertMax) {
      _planes_fill_poly(first, 2 * kPlaneBodyCount);
      first += 2 * kPlaneBodyCount;
    }
    if (n > first) {
      _planes_fill_poly(first, (uint8_t)(n - first));
    }
  }
  PROFILE_END(6, kProfFill);
}

// ---------------------------------------------------------------------------
// Projection.

// lib/planes.py project_model(), with the products shared, relative to the
// centre.
static void _project(uint8_t k, const mat3_t *axes) {
  PROFILE_START();
  if (k != _px_k) {
    _planes_mags(k);
    _px_k = k;
  }
  PROFILE_END(8, kProfMags);
  PROFILE_START();
  _planes_axis_products(axes);
  PROFILE_END(9, kProfPairs);
  PROFILE_START();
  _planes_flat();
  PROFILE_END(10, kProfVerts);
  PROFILE_START();
  _planes_fuselage();
  PROFILE_END(11, kProfBody);
}

// ---------------------------------------------------------------------------
// Level and layout.

// 0 at or below the first limit, 1 at or below the second, else 2.
static uint8_t _ladder(uint8_t d, uint8_t lim0, uint8_t lim1) {
  return d <= lim0 ? 0 : (d <= lim1 ? 1 : 2);
}

static uint8_t _pick_level(uint8_t prev, uint8_t d) {
  uint8_t up = _ladder(d, kPlaneDDot, kPlaneD1x);
  uint8_t down = _ladder(d, kPlaneDDotDown, kPlaneD1xDown);
  uint8_t level = prev > up ? prev : up;
  return level < down ? level : down;
}

#pragma optimize(push, 0, size, outline)
void planes_state_init(planes_state_t *state) {
  state->lay.level = kPlaneLevelDot;
  state->lay.ys = state->lay.cols = state->lay.rows = 1;
  state->key_valid = false;
  state->key_count = 0;
}
#pragma optimize(pop)

// Byte offsets of (y, z) across front, left and up in mat3_t (x skipped).
static const uint8_t kAxisScreenByte[12] = {2, 3,  4,  5,  8,  9,
                                            10, 11, 14, 15, 16, 17};

// Whether the axes' screen components differ from the ones in `last`, which
// holds them from then on: (y, z) of the front, left and up, byte by byte,
// the x of each skipped.
static bool _new_axes(int16_t *last, const mat3_t *axes) {
  const uint8_t *a = (const uint8_t *)axes;
  uint8_t *l = (uint8_t *)last;
  bool moved = false;
  for (uint8_t i = 0; i < 12; ++i) {
    uint8_t v = a[kAxisScreenByte[i]];
    if (l[i] != v) {
      l[i] = v;
      moved = true;
    }
  }
  return moved;
}

#pragma optimize(push, 0, size, outline)
void planes_dot_bitmap(uint8_t *block) {
  memset(block, 0, kPlaneBlockBytes);
  // Columns 12 and 13 are bits 3 and 2 of the row's middle byte.
  block[3 * kPlaneDotY + 1] = 0x0C;
  block[3 * (kPlaneDotY + 1) + 1] = 0x0C;
}
#pragma optimize(pop)

#ifndef __OSCAR64__
// Steps 1-7 for the frame alone: what is hidden, the centre, the scale and
// the pixel size. Nothing here depends on the state.
bool planes_centre(const planes_view_t *view, const vec3_t *c, planes_frame_t *frame) {
  frame->hidden = kPlaneShown;
  frame->cached = false;
  frame->slid = 0;
  if (c->x <= 64) {
    frame->hidden = kPlaneBehindCamera;
    return false;
  }
  // No range cull of its own: the caller's ranges are the range. A fixed
  // 2 km here, under fpilot's near range - within 16 units on each world
  // axis, so up to ~2.9 km away on a diagonal - hid an aircraft coming in
  // between them. Any int16 x projects: k is a fraction of kn, and the
  // centre's division needs only the two tests below.
  if (_abs16(c->y) >= c->x || _abs16(c->z) >= c->x) {
    frame->hidden = kPlaneOutOfRange;
    return false;
  }

  // 5. centre, 6. perspective scale, 6b. the size cap
  PROFILE_START();
  frame->cx = (int16_t)(view->cx0 - vec_div8p8(c->y, c->x));
  frame->cy = (int16_t)(view->cy0 - vec_div8p8(c->z, c->x));
  // kn * 512 / x: the fraction kn / x to nine bits. vec_fracn() needs it
  // below 1; at or above, k is past any cap, so the nine bits' saturation.
  uint16_t k = c->x > view->kn ? vec_fracn(view->kn, c->x, 9) : 0x1FF;
  frame->clamped = k > view->kmax;
  if (frame->clamped) {
    k = view->kmax;
  }
  uint8_t kb = (uint8_t)k;
  frame->k = kb;
  PROFILE_END(2, kProfCentre);

  // 7. pixel size, from distance alone: R * k / 128, as trunc(2R * k / 256)
  frame->d = (uint8_t)(vec_mul8x8(kPlaneMaxRadius << 1, kb) >> 8);
  return true;
}
#endif

bool planes_begin(planes_state_t *state, planes_frame_t *frame) {
  uint8_t level = _pick_level(state->lay.level, frame->d);

  if (level == kPlaneLevelDot) {
    state->lay.level = kPlaneLevelDot;
    state->lay.ys = state->lay.cols = state->lay.rows = 1;
    state->key_valid = false;
    return false;
  }
  frame->level = level;
  return true;
}

void planes_project_axes(planes_state_t *state, const planes_view_t *view,
                         const mat3_t *axes, planes_frame_t *frame) {
  uint8_t k = frame->k;

  // The scale and axes the last frame projected: the same silhouette, only
  // moved with the centre, and the same layout -- the hysteresis settles in
  // one frame. Only the slide, which depends on where the centre is, can
  // still change what is in the buffer. The axes are kept for the next frame
  // here, hit or miss; a hit leaves them as they were.
  bool moved = _new_axes(state->axes, axes);
  if (state->key_valid && state->k == k && !moved &&
      planes_place(&state->lay, view, frame) == state->lay.slid) {
    frame->cached = true;
    return;
  }

  // 8. body axes are the caller's, 9. the polygons in screen pixels
  _project(k, axes);
#if defined(__FPILOT__) && defined(__OSCAR64__) && !defined(__TARGET_TEST__)
  mem_try_flip();
#endif
  PROFILE_START();
  // 10. bounding box, Y-expansion and layout; 11. slide, don't reject
  _planes_layout(state, frame->level);
  int16_t slid = planes_place(&state->lay, view, frame);
  state->lay.slid = slid;
  state->k = k;
  PROFILE_END(4, kProfLayout);

  // local coordinates, flooring onto expanded pixels; 12. the vertex cache
  // hits if they are all the cached ones. Compared and stored in one pass: a
  // vertex that matches is already stored. y is (u + slid) >> (ys - 1) with u
  // the pixel's line in the unslid buffer, modulo 256 (planes.h).
  PROFILE_START();
  bool cached = _planes_lcached;
  uint8_t band = (uint8_t)((uint16_t)slid >> 7);
  if (state->key_band != band) {
    cached = false;
  }
  if (_planes_key(state->key_x, (uint16_t)slid)) {
    cached = false;
  }
  state->key_count = _planes_vert_count;
  state->key_band = band;
  state->key_valid = true;
  PROFILE_END(5, kProfKey);
  frame->cached = cached;
}

bool planes_reslide(planes_state_t *state, const planes_view_t *view,
                    planes_frame_t *frame, uint8_t when) {
  planes_layout_t *lay = &state->lay;
  int16_t d = (int16_t)(planes_place(lay, view, frame) - lay->slid);
  if (when != kPlaneReslideAlways && d > -2 && (when == kPlaneReslideDeep || d < 2)) {
    return false;
  }
  // Even for a Y-expanded bitmap, so that y = (u + slid) >> 1 moves by half.
  if (lay->ys == 2) {
    d = (int16_t)(d + (d & 1));
    lay->slid = (int16_t)(lay->slid + d);
    d >>= 1;
  } else {
    lay->slid = (int16_t)(lay->slid + d);
  }
  uint8_t *ky = state->key_y;
  uint8_t n = state->key_count, dy = (uint8_t)d;
  while (n != 0) {
    *ky = (uint8_t)(*ky + dy);
    ++ky;
    --n;
  }
  state->key_band = (uint8_t)((uint16_t)lay->slid >> 7);
  return true;
}

void planes_project(planes_state_t *state, const planes_view_t *view,
                    const vec3_t *c, const mat3_t *axes, planes_frame_t *frame) {
  if (planes_centre(view, c, frame)) {
    if (planes_begin(state, frame)) {
      planes_project_axes(state, view, axes, frame);
    } else {
      planes_place(&state->lay, view, frame);
    }
  }
}

void planes_render(planes_state_t *state, const planes_view_t *view,
                   const vec3_t *c, const mat3_t *axes, uint8_t *back,
                   planes_frame_t *frame) {
  planes_project(state, view, c, axes, frame);
  if (frame->hidden == kPlaneShown && frame->level != kPlaneLevelDot && !frame->cached) {
    planes_fill(state, back);
  }
}

#pragma optimize(pop)
