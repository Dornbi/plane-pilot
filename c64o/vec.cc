#include "vec.h"

#include <stdint.h>

// Per-frame path: the outliner (-Oo) would trade cycles for bytes here.
#pragma optimize(push, nooutline)

#ifndef __OSCAR64__
vec3_t vec_v;
int16_t vec_sx;
int16_t vec_sy;
#endif

static inline uint8_t _lobyte(int16_t a) { return a & 0xff; }
static inline int8_t _hibyte(int16_t a) { return (a >> 8) & 0xff; }
static inline int16_t _optmul(int8_t a, int16_t b) {
  if (a == 0) {
    return 0;
  } else if (a == 1) {
    return b;
  } else if (a == -1) {
    return -b;
  } else {
    return a * b;
  }
}

// PERF: using this -> -100 bytes, +1700 cycles (when tilted).
int16_t _unused_vec_fastmul8p8_32(int16_t a, int16_t b) {
  // vec_asm.c is faster but also increases code size.
  if (!_lobyte(b)) {
    return _optmul(_hibyte(b), a);
  }
  if (!_lobyte(a)) {
    return _optmul(_hibyte(a), b);
  }
  return ((int32_t)a * b) >> 8;
}

uint16_t _unused_vec_fastsqr8p8(int16_t a) {
  // vec_asm.c is faster but also increases code size.
  if (!_lobyte(a)) {
    return _optmul(_hibyte(a), a);
  }
  return ((int32_t)a * a) >> 8;
}

#include "vec_lut.h"

static inline uint16_t _get_sqr_div4(uint16_t x) {
  return ((uint16_t)vec_sqr_hi[x] << 8) | vec_sqr_lo[x];
}

inline void vec_add(vec3_t *dest, const vec3_t *src) {
  dest->x += src->x;
  dest->y += src->y;
  dest->z += src->z;
}

inline void vec_sub(vec3_t *dest, const vec3_t *src) {
  dest->x -= src->x;
  dest->y -= src->y;
  dest->z -= src->z;
}

#ifndef __OSCAR64__
// __noinline: six call sites, all once a frame; inlined it cost 221 bytes.
__noinline void vec_negate(vec3_t *v) {
  v->x = -v->x;
  v->y = -v->y;
  v->z = -v->z;
}
#endif // !__OSCAR64__

__forceinline uint16_t vec_fastsqr8p8u(uint16_t a) {
  uint8_t h = _hibyte(a);
  uint8_t l = _lobyte(a);

  // --- Special Case: High byte is 0 ---
  // Result is simply L^2
  if (h == 0) {
    return _get_sqr_div4(l) >> (8 - 2);
  }

  // --- Special Case: Low byte is 0 ---
  // Result is (H*256)^2 = H^2 * 65536
  if (l == 0) {
    return _get_sqr_div4((uint16_t)h << 1) << 8;
  }

  // --- General Case: Difference of Squares ---

  // 1. Compute L^2 and H^2
  uint16_t l2 = _get_sqr_div4(l) >> 6;
  uint16_t h2 = _get_sqr_div4((uint16_t)h << 1) << 8;

  // 2. Compute cross product 2*H*L using Difference of Squares
  // Since T(x) = x^2/4, then T(h+l) - T(h-l) = hl
  uint16_t sum = (uint16_t)h + l;
  uint16_t diff = (h > l) ? (h - l) : (l - h);
  uint16_t hl = _get_sqr_div4(sum) - _get_sqr_div4(diff);

  // 3. Combine parts
  // (H^2 << 16) + (2HL << 8) + L^2
  return h2 + (hl << 1) + l2;
}

#ifndef __OSCAR64__
uint16_t vec_fastsqr8p8(int16_t a) {
  if (a > 0) {
    return vec_fastsqr8p8u((uint16_t)a);
  } else {
    return vec_fastsqr8p8u(-a);
  }
}
#endif // !__OSCAR64__

// General case for multiplication.
// Note from Claude: this has up-to-a-few-LSB truncation error.
static inline int16_t _vec_fastmul8p8(int16_t a, int16_t b) {
  // --- 1. Sign Handling ---
  // Since vec_fastsqr8p8u is unsigned, we work with absolute values
  int8_t sign = 1;
  uint16_t ua, ub;

  if (a < 0) {
    ua = -a;
    sign = -sign;
  } else {
    ua = a;
  }
  if (b < 0) {
    ub = -b;
    sign = -sign;
  } else {
    ub = b;
  }

  // --- 2. Quarter-Square Identity ---
  // Identity: ab = ((a+b)^2 - (a-b)^2) / 4
  //
  // Note: In 8.8 fixed point:
  // (A/256 * B/256) = ( (A+B)^2/256^2 - (A-B)^2/256^2 ) / 4
  // Since vec_fastsqr8p8u(x) returns x^2/256, we just need to divide
  // the difference of the results by 4 to get the final 8.8 result.

  uint16_t sum = ua + ub;
  uint16_t diff = (ua > ub) ? (ua - ub) : (ub - ua);

  uint16_t sq_sum = vec_fastsqr8p8u(sum);
  uint16_t sq_diff = vec_fastsqr8p8u(diff);

  // The division by 4 (>> 2) aligns the result back to 8.8
  int16_t res = (int16_t)((sq_sum - sq_diff) >> 2);

  return (sign < 0) ? -res : res;
}

// Helper to perform 8x8 unsigned multiply using  the tables
// x * y = T(x+y) - T(x-y)
static inline uint16_t _mul8x8_u(uint8_t x, uint8_t y) {
  uint16_t sum = (uint16_t)x + y;
  uint16_t diff = (x > y) ? (x - y) : (y - x);
  return _get_sqr_div4(sum) - _get_sqr_div4(diff);
}

// Special case when a == int8_t (lobyte is zero)
// PERF: cycles: -700 (when tilted) bytes: +200
static int16_t _vec_fastmul8p0(int8_t h, int16_t b) {
  // --- 1. Sign Handling ---
  int sign = 1;
  uint8_t uh;
  uint16_t ub;

  if (h < 0) {
    uh = -h;
    sign = -sign;
  } else {
    uh = h;
  }
  if (b < 0) {
    ub = -b;
    sign = -sign;
  } else {
    ub = b;
  }

  // --- 2. Optimized Decomposition ---
  // Since a = H * 256, then a * b / 256 = H * b.
  // H * b = H * (b_hi << 8 + b_lo) = (H * b_hi << 8) + (H * b_lo)
  uint8_t b_hi = (uint8_t)(ub >> 8);
  uint8_t b_lo = (uint8_t)(ub & 0xFF);

  uint16_t term_hi = _mul8x8_u(uh, b_hi);
  uint16_t term_lo = _mul8x8_u(uh, b_lo);

  // Combine results: term_hi is shifted to the high byte position
  int16_t res = (int16_t)((term_hi << 8) + term_lo);

  return (sign < 0) ? -res : res;
}

int16_t _unused_vec_fastmul8p8(int16_t a, int16_t b) {
  // These early exits handle identity properties and zeros.
  if (!_lobyte(a)) {
    int8_t ah = _hibyte(a);
    if (ah == 0) {
      return 0;
    } else if (ah == 1) {
      return b;
    } else if (ah == -1) {
      return -b;
    } else {
      return _vec_fastmul8p0(ah, b);
    }
  }
  if (!_lobyte(b)) {
    int8_t bh = _hibyte(b);
    if (bh == 0) {
      return 0;
    } else if (bh == 1) {
      return a;
    } else if (bh == -1) {
      return -a;
    } else {
      return _vec_fastmul8p0(bh, a);
    }
  }
  return _vec_fastmul8p8(a, b);
}

// The C reference for vec_asm.cc's vec_div8p8, with the same results: exact
// (a << 8) / b, truncated toward zero, saturating to +-32767.
// PERF: using this -> +115 bytes, +40-100 cycles per call.
//
// The integer part by shift and subtract, at most seven steps, and the
// fraction of the remainder through vec_fracn, whose |a| < |b| precondition a
// remainder always meets. The assembly folds the integer bits into vec_fracn's
// own loop instead. The sign goes back on branchlessly, s being 0 or -1:
// oscar64 from 1616138 on drops the high byte of `neg ? -q : q` after a call
// (bugs/negate-tail-high-byte).
int16_t _unused_vec_div8p8(int16_t a, int16_t b) {
  uint16_t ua = a < 0 ? (uint16_t)-a : (uint16_t)a;
  uint16_t ub = b < 0 ? (uint16_t)-b : (uint16_t)b;
  uint16_t q;
  if (ua < ub) {
    q = vec_fracn((int16_t)ua, (int16_t)ub, 8);
  } else if (ub == 0) {
    q = a == 0 ? 0 : 32767;
  } else {
    // d = ub << k with d <= ua < 2d, k being the integer part's top bit.
    uint16_t d = ub;
    uint8_t k = 0;
    while (k < 7 && d <= (ua >> 1)) {
      d <<= 1;
      ++k;
    }
    if (k == 7) {
      q = 32767; // an integer part of 128 or more
    } else {
      uint8_t qi = 0;
      for (;;) {
        qi <<= 1;
        if (ua >= d) {
          ua -= d;
          qi |= 1;
        }
        if (k == 0) {
          break;
        }
        --k;
        d >>= 1;
      }
      q = (uint16_t)(((uint16_t)qi << 8) | vec_fracn((int16_t)ua, (int16_t)ub, 8));
    }
  }
  int16_t s = (int16_t)(a ^ b) >> 15;
  return (int16_t)(((int16_t)q ^ s) - s);
}

#ifdef __OSCAR64__
static bool _unused_vec_project(const vec3_t *v) {
  if (v->x <= 8) {
    return false;
  }
  if (v->y < -v->x || v->y > v->x || v->z < -v->x || v->z > v->x) {
    return false;
  }
  vec_sx = (int16_t)(((int32_t)v->y * 256) / v->x);
  vec_sy = (int16_t)(((int32_t)v->z * 256) / v->x);
  return true;
}
#endif

// Left to the outliner (-Oo) down to vec_transform3_inv(): nothing in the
// render reaches these, and the flight model calls them once per model step.
// Only vec_dot(), vec_transform_inv() and vec_turn3_xy() below run per object
// or frame.
#pragma optimize(push, outline)

// A loop over the three components rather than three copies of the test: 63
// bytes instead of 166, for 44 cycles more a call, and it runs only when the
// attitude changes.
static void _limit_vec(vec3_t *v) {
  int16_t *c = &v->x;
  for (uint8_t i = 0; i < 3; ++i) {
    if (c[i] <= -255) {
      c[i] = -256;
    } else if (c[i] >= 255) {
      c[i] = 256;
    }
  }
}

// The squares and the divisions loop over the components, counting a byte
// offset down so that oscar64 reads them (v),y: written out, each was a copy
// of the call and its loads (281 -> 251 B). The sum is the same mod 2^16.
void vec_normalize(vec3_t *v) {
  uint8_t *b = (uint8_t *)v;
  uint16_t L2 = 0;
  uint8_t o = sizeof(vec3_t);
  do {
    o -= 2;
    L2 += vec_fastsqr8p8(*(int16_t *)(b + o));
  } while (o != 0);

  if (L2 == 0) {
    return;
  }
  // Exact fast-path: L2 in [256, 260] -> isqrt(L2 << 6) == 128 -> res == 256,
  // so vec_div8p8(c, 256) followed by _limit_vec is identical to _limit_vec.
  if ((uint16_t)(L2 - 256) <= 4) {
    _limit_vec(v);
    return;
  }

  L2 <<= 6;
  uint16_t res = 0;
  uint16_t bit = (uint16_t)1 << 14;

  while (bit > L2) {
    bit >>= 2;
  }

  while (bit != 0) {
    if (L2 >= res + bit) {
      L2 -= res + bit;
      res = (res >> 1) + bit;
    } else {
      res >>= 1;
    }
    bit >>= 2;
  }

  if (res == 0) {
    return;
  }

  res <<= 1;
  o = sizeof(vec3_t);
  do {
    o -= 2;
    int16_t *c = (int16_t *)(b + o);
    *c = vec_div8p8(*c, res);
  } while (o != 0);

  _limit_vec(v);
}

#ifndef __OSCAR64__
void vec_cross(const vec3_t *u, const vec3_t *v, vec3_t *res) {
  res->x = vec_fastmul8p8(u->y, v->z) - vec_fastmul8p8(u->z, v->y);
  res->y = vec_fastmul8p8(u->z, v->x) - vec_fastmul8p8(u->x, v->z);
  res->z = vec_fastmul8p8(u->x, v->y) - vec_fastmul8p8(u->y, v->x);
}
#endif // !__OSCAR64__

void vec_orthonormalize(mat3_t *mat) {
  vec_normalize(&mat->front);
  vec_cross(&mat->up, &mat->front, &mat->left);
  vec_normalize(&mat->left);
  vec_cross(&mat->front, &mat->left, &mat->up);
  _limit_vec(&mat->up);
}

// One control step, as a small-angle rotation: the off-diagonal over 256 is the
// angle in radians, so 32 is 7.2 degrees of roll, 16 is 3.6 of pitch and 8 is
// 1.8 of yaw. These are the magnitudes vecdemo and planedemo see. The flight
// model steps with vec_rotate_step() instead, whose angles
// vec_set_rotation_shift() scales to the machine the probe measured
// (docs/flight.md §8), which is why they are powers of two - halving is exact
// and that is what the whole scheme rests on.

// clang-format off
const mat3_t kVecRollLeft = {
  { 256,    0,    0},
  {   0,  256,  -32},
  {   0,   32,  256}};
const mat3_t kVecRollRight = {
  { 256,    0,    0},
  {   0,  256,   32},
  {   0,  -32,  256}};
const mat3_t kVecPitchUp = {
  { 256,    0,   16},
  {   0,  256,    0},
  { -16,    0,  256}};
const mat3_t kVecPitchDown = {
  { 256,    0,  -16},
  {   0,  256,    0},
  {  16,    0,  256}};
const mat3_t kVecYawLeft = {
  { 256,    8,    0},
  {  -8,  256,    0},
  {   0,    0,  256}};
const mat3_t kVecYawRight = {
  { 256,   -8,    0},
  {   8,  256,    0},
  {   0,    0,  256}};
// clang-format on

// vec_rotate_step()'s angle per step, in vec_step_t order: the off-diagonal
// entry that matrix has in its first moved row (vec.h). Built-in magnitudes
// until vec_set_rotation_shift() scales them.
int8_t _vec_step[VEC_STEP_COUNT] = {-32, 32, 16, -16, 8, -8};

void vec_set_rotation_shift(uint8_t shift) {
  // From the built-in magnitudes every time, so this is idempotent - the model
  // may set it again if the probe is ever re-run, and vecdemo never calls it.
  // A loop, not 32 >> shift: that would link oscar64's bitshift table.
  int8_t roll = 32;
  for (uint8_t i = shift; i != 0; --i) {
    roll >>= 1;
  }
  const int8_t pitch = roll >> 1;
  const int8_t yaw = roll >> 2;

  _vec_step[VEC_STEP_ROLL_LEFT] = -roll;
  _vec_step[VEC_STEP_ROLL_RIGHT] = roll;
  _vec_step[VEC_STEP_PITCH_UP] = pitch;
  _vec_step[VEC_STEP_PITCH_DOWN] = -pitch;
  _vec_step[VEC_STEP_YAW_LEFT] = yaw;
  _vec_step[VEC_STEP_YAW_RIGHT] = -yaw;
}

// vec_transform() and vec_transform_inv() are the same nine multiplies, read
// by column and by row. Only vec_transform3() ever wanted the column form,
// and it can transpose while making the matrix copy it needs anyway, so
// ppilot carries one routine instead of two ~350 byte ones. This one is left
// in place for vectest and the host tests; the linker drops it from builds
// that never call it.
void vec_transform(const mat3_t *mat, const vec3_t *u, vec3_t *res) {
  res->x = vec_fastmul8p8(mat->front.x, u->x);
  res->x += vec_fastmul8p8(mat->left.x, u->y);
  res->x += vec_fastmul8p8(mat->up.x, u->z);

  res->y = vec_fastmul8p8(mat->front.y, u->x);
  res->y += vec_fastmul8p8(mat->left.y, u->y);
  res->y += vec_fastmul8p8(mat->up.y, u->z);

  res->z = vec_fastmul8p8(mat->front.z, u->x);
  res->z += vec_fastmul8p8(mat->left.z, u->y);
  res->z += vec_fastmul8p8(mat->up.z, u->z);
}

void vec_transform3(const mat3_t *t, mat3_t *m) {
  // Transposed copy of m: applying it with vec_transform_inv() is the same as
  // applying m with vec_transform(), and the copy has to be made either way.
  mat3_t mc;
  mc.front.x = m->front.x;
  mc.front.y = m->left.x;
  mc.front.z = m->up.x;
  mc.left.x = m->front.y;
  mc.left.y = m->left.y;
  mc.left.z = m->up.y;
  mc.up.x = m->front.z;
  mc.up.y = m->left.z;
  mc.up.z = m->up.z;
  vec_transform_inv(&mc, &t->front, &m->front);
  vec_transform_inv(&mc, &t->left, &m->left);
  vec_transform_inv(&mc, &t->up, &m->up);
}

void vec_transform3_inv(const mat3_t *t, mat3_t *m) {
  vec_transform_inv(t, &m->front, &m->front);
  vec_transform_inv(t, &m->left, &m->left);
  vec_transform_inv(t, &m->up, &m->up);
}

#pragma optimize(pop)

#ifndef __OSCAR64__
__noinline int16_t vec_dot(const vec3_t *a, const vec3_t *b) {
  return vec_fastmul8p8(a->x, b->x) + vec_fastmul8p8(a->y, b->y) +
         vec_fastmul8p8(a->z, b->z);
}

void vec_transform_inv(const mat3_t *mat, const vec3_t *u, vec3_t *res) {
  const int16_t rx = vec_dot(&mat->front, u);
  const int16_t ry = vec_dot(&mat->left, u);
  res->z = vec_dot(&mat->up, u);
  res->x = rx;
  res->y = ry;
}
#endif // !__OSCAR64__

#ifndef __OSCAR64__
// Both components come from the values the vector arrived with, which is what
// the general routine's copy of the whole matrix was for. Two temporaries
// cover it here, since each vector is rotated independently of the other two.
__noinline void vec_turn_xy(int16_t s, vec3_t *v) {
  const int16_t x = v->x;
  const int16_t y = v->y;
  v->x = x + vec_fastmul8p8(s, y);
  v->y = y - vec_fastmul8p8(s, x);
}
#endif // !__OSCAR64__

__forceinline void vec_turn3_xy(int16_t s, mat3_t *m) {
  vec_turn_xy(s, &m->front);
  vec_turn_xy(s, &m->left);
  vec_turn_xy(s, &m->up);
}

void vec_rotate_step(uint8_t step, mat3_t *m) {
  // Roll moves left and up, pitch front and up, yaw front and left.
  int16_t *p = &m->front.x;
  int16_t *q = &m->up.x;
  if (step < VEC_STEP_PITCH_UP) {
    p = &m->left.x;
  } else if (step >= VEC_STEP_YAW_LEFT) {
    q = &m->left.x;
  }
  const int16_t s = _vec_step[step];
  for (uint8_t i = 0; i < 3; ++i) {
    const int16_t a = p[i];
    const int16_t b = q[i];
    p[i] = a + vec_fastmul8p8(s, b);
    q[i] = b - vec_fastmul8p8(s, a);
  }
}
#pragma optimize(pop)
