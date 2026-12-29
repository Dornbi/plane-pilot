#include "planes_asm.h"

#include <stddef.h>
#include <stdint.h>

#include "planedef.h"

// The remaining hot assembly routines of planes.cc (planes_asm.h): centre
// projection/scale (sharing divisor c->x across three vec_frac8 calls),
// axis products (inlining quarter-square high-byte lookup with zero-byte
// fast-skips), and polygon scanline fill (planes_fill). The other 9 routines
// live in pure C in planes.cc.

// Per-frame path: the outliner (-Oo) would trade cycles for bytes here.
#pragma optimize(push, nooutline)

#ifdef __PLANES_PROFILE__
#include "benchmark.h"
static const char kProfCentre[] = SCREEN_STR("centre ");
#endif

#include "vec_lut.h"

// Struct-field and constant assertions for the assembly routines below.
static_assert(kPlaneShown == 0 && kPlaneBehindCamera == 1 &&
                  kPlaneOutOfRange == 2,
              "planes_asm hidden constants");
static_assert((kPlaneMaxRadius << 1) == 136, "planes_asm 2 * kPlaneMaxRadius");
static_assert(offsetof(vec3_t, x) == 0 && offsetof(vec3_t, y) == 2 &&
                  offsetof(vec3_t, z) == 4 && offsetof(mat3_t, front) == 0 &&
                  offsetof(mat3_t, left) == 6 && offsetof(mat3_t, up) == 12,
              "vec3_t/mat3_t layout changed");
static_assert(kPlaneVertCount == 16 && kPlaneBodyCount == 3 &&
                  kPlaneVertMax == 30,
              "planes_asm polygon counts");
static_assert(offsetof(planes_layout_t, level) == 0 &&
                  offsetof(planes_layout_t, ys) == 1 &&
                  offsetof(planes_layout_t, cols) == 2 &&
                  offsetof(planes_layout_t, rows) == 3 &&
                  offsetof(planes_layout_t, ox) == 4 &&
                  offsetof(planes_layout_t, oy) == 5 &&
                  offsetof(planes_layout_t, slid) == 6 &&
                  sizeof(planes_layout_t) == 8,
              "planes_layout_t layout changed");
static_assert(offsetof(planes_state_t, lay) == 0 &&
                  offsetof(planes_state_t, key_valid) == 8 &&
                  offsetof(planes_state_t, key_count) == 9 &&
                  offsetof(planes_state_t, key_band) == 10 &&
                  offsetof(planes_state_t, key_x) == 11 &&
                  offsetof(planes_state_t, key_y) == 41 &&
                  offsetof(planes_state_t, k) == 71 &&
                  offsetof(planes_state_t, axes) == 72,
              "planes_state_t layout changed");
static_assert(offsetof(planes_view_t, cx0) == 0 &&
                  offsetof(planes_view_t, cy0) == 2 &&
                  offsetof(planes_view_t, kmax) == 8 &&
                  offsetof(planes_view_t, kn) == 9,
              "planes_view_t layout changed");
static_assert(offsetof(planes_frame_t, hidden) == 0 &&
                  offsetof(planes_frame_t, slid) == 10 &&
                  offsetof(planes_frame_t, clamped) == 11 &&
                  offsetof(planes_frame_t, cached) == 12 &&
                  offsetof(planes_frame_t, k) == 13 &&
                  offsetof(planes_frame_t, d) == 14 &&
                  offsetof(planes_frame_t, cx) == 15 &&
                  offsetof(planes_frame_t, cy) == 17,
              "planes_frame_t layout changed");

// ---------------------------------------------------------------------------
// Products.

// One axis's pairs, for _planes_axis_products(): the loop bounds, and each
// screen component's magnitude split into a low byte and a 256, with a mask
// that is $00 for a negative component and $FF for a positive one.
// fpilot keeps these per-call statics in the screen's dead rows (mem.h
// tscratch), as planes.cc does its arrays.
#ifdef __FPILOT__
#pragma bss(tscratch)
#endif
static uint8_t _ap, _ap_end;
static uint8_t _ay_lo, _ay_hi, _ay_m, _az_lo, _az_hi, _az_m;
static uint8_t _foff, _bn;
#ifdef __FPILOT__
#pragma bss(bss)
#endif

// For p in _ap .. _ap_end - 1, with v = _planes_pv[p]: r = hi(lo * v), plus v
// if the component reached 256, is trunc(|c| * v / 256), and s = (r ^ m) - m
// is -r for a positive component and r for a negative -- the negated product.
// Quarter-square high-byte multiplies are inlined with zero-byte fast-skips
// (cmp vec_sqr_lo, x sets the borrow for sbc vec_sqr_hi, x without storing the
// low byte).
static void _pair_products(void) {
  // clang-format off
  __asm {
        lda _ay_lo;
        sta vec_proj_tmp1;
        lda _az_lo;
        sta vec_proj_recip;
        ldy _ap;
    L_pair:
        lda _planes_pv, y;
        sta vec_mul8_b;

        lda vec_proj_tmp1;
        beq L_x_hi;
        sec;
        sbc vec_mul8_b;
        bcs L_x_dpos;
        eor #$ff;
        adc #1;
    L_x_dpos:
        tax;
        lda vec_proj_tmp1;
        clc;
        adc vec_mul8_b;
        tay;
        bcs L_x_shi;
        lda vec_sqr_lo, y;
        cmp vec_sqr_lo, x;
        lda vec_sqr_hi, y;
        sbc vec_sqr_hi, x;
        jmp L_x_hi;
    L_x_shi:
        lda vec_sqr_lo + 256, y;
        cmp vec_sqr_lo, x;
        lda vec_sqr_hi + 256, y;
        sbc vec_sqr_hi, x;
    L_x_hi:
        ldx _ay_hi;
        beq L_x_lo;
        clc;
        adc vec_mul8_b;
    L_x_lo:
        ldy _ap;
        eor _ay_m;
        sec;
        sbc _ay_m;
        sta _planes_tx + 16, y;
        eor #$ff;
        clc;
        adc #1;
        sta _planes_tx, y;

        lda vec_proj_recip;
        beq L_y_hi;
        sec;
        sbc vec_mul8_b;
        bcs L_y_dpos;
        eor #$ff;
        adc #1;
    L_y_dpos:
        tax;
        lda vec_proj_recip;
        clc;
        adc vec_mul8_b;
        tay;
        bcs L_y_shi;
        lda vec_sqr_lo, y;
        cmp vec_sqr_lo, x;
        lda vec_sqr_hi, y;
        sbc vec_sqr_hi, x;
        jmp L_y_hi;
    L_y_shi:
        lda vec_sqr_lo + 256, y;
        cmp vec_sqr_lo, x;
        lda vec_sqr_hi + 256, y;
        sbc vec_sqr_hi, x;
    L_y_hi:
        ldx _az_hi;
        beq L_y_lo;
        clc;
        adc vec_mul8_b;
    L_y_lo:
        ldy _ap;
        eor _az_m;
        sec;
        sbc _az_m;
        sta _planes_ty + 16, y;
        eor #$ff;
        clc;
        adc #1;
        sta _planes_ty, y;

        iny;
        sty _ap;
        cpy _ap_end;
        beq L_pair_done;
        jmp L_pair;
    L_pair_done:
  }
  // clang-format on
}

static __noinline void _unpack_yz(int16_t y, int16_t z) {
  // clang-format off
  __asm {
        ldy #0;
        lda y;
        ldx y + 1;
        bpl L_yz_yp;
        dey;
        eor #$ff;
        clc;
        adc #1;
        pha;
        txa;
        eor #$ff;
        adc #0;
        tax;
        pla;
    L_yz_yp:
        sty _ay_m;
        sta _ay_lo;
        stx _ay_hi;

        ldy #0;
        lda z;
        ldx z + 1;
        bpl L_yz_zp;
        dey;
        eor #$ff;
        clc;
        adc #1;
        pha;
        txa;
        eor #$ff;
        adc #0;
        tax;
        pla;
    L_yz_zp:
        sty _az_m;
        sta _az_lo;
        stx _az_hi;
  }
  // clang-format on
}

void _planes_axis_products(const mat3_t *axes) {
  _planes_tx[0] = 0;
  _planes_ty[0] = 0;
  _ap = 1;
  const vec3_t *a = &axes->front;
  for (uint8_t i = 1; i < 4; ++i, ++a) {
    _unpack_yz(a->y, a->z);
    _ap_end = kPlaneAxisPairs[i];
    _pair_products();
  }
}

static __zeropage uint8_t *_blk;    // frame pointer in planes_centre

// Steps 1-7 for the frame alone: hidden check, view-cone check, screen centre
// (view->cx0 - c->y / c->x, view->cy0 - c->z / c->x), perspective scale k
// (min(kmax, floor(kn * 512 / c->x))), and pixel diameter d (trunc(2R * k / 256)),
// sharing the positive divisor c->x > 64 across all three vec_frac8 calls.
bool planes_centre(const planes_view_t *view, const vec3_t *c,
                   planes_frame_t *frame) {
#ifdef __PLANES_PROFILE__
  bm_start();
#endif
  // _foff steps 0 -> 2 across the two axes (c->y / cx0 / cx, then c->z / cy0 / cy).
  // clang-format off
  __asm {
        lda c;
        sta vec_proj_mul_a;
        lda c + 1;
        sta vec_proj_mul_a + 1;
        lda view;
        sta vec_proj_mul_b;
        lda view + 1;
        sta vec_proj_mul_b + 1;
        lda frame;
        sta _blk;
        lda frame + 1;
        sta _blk + 1;

        lda #0;
        tay;                    // frame->hidden == 0 (kPlaneShown)
        sta (_blk), y;
        ldy #10;                // frame->slid == 10
        sta (_blk), y;
        ldy #12;                // frame->cached == 12
        sta (_blk), y;

        // if (c->x <= 64) { frame->hidden = kPlaneBehindCamera; return false; }
        ldy #1;
        lda (vec_proj_mul_a), y;
        bmi L_pc_behind;
        sta frac_d1;
        dey;
        lda (vec_proj_mul_a), y;
        sta frac_d0;
        ldx frac_d1;
        bne L_pc_x_ok;
        cmp #65;
        bcs L_pc_x_ok;
    L_pc_behind:
        lda #1;                 // kPlaneBehindCamera
    L_pc_hide:
        ldy #0;                 // frame->hidden
        sta (_blk), y;
        lda #0;
        sta vec_proj_tmp1;
        jmp L_pc_done;

    L_pc_x_ok:
        // Cone check + 5. centre across _foff = 0 (c->y, cx0, cx) and 2 (c->z, cy0, cy).
        lda #0;
    L_pc_axis:
        sta _foff;
        tay;
        iny;
        iny;                    // c->y == 2, c->z == 4
        lda (vec_proj_mul_a), y;
        sta frac_r0;
        iny;
        lda (vec_proj_mul_a), y;
        sta vec_proj_tmp1;
        bpl L_pc_abs_pos;
        sec;
        lda #0;
        sbc frac_r0;
        sta frac_r0;
        lda #0;
        sbc vec_proj_tmp1;
    L_pc_abs_pos:
        sta frac_r1;
        ldx frac_r0;
        cpx frac_d0;
        sbc frac_d1;
        bcc L_pc_div;
        lda #2;                 // kPlaneOutOfRange
        bne L_pc_hide;

    L_pc_div:
        jsr vec_frac8;
        ldy _foff;              // view->cx0 == 0, view->cy0 == 2
        bit vec_proj_tmp1;
        bmi L_pc_add_q;
        lda (vec_proj_mul_b), y;
        sec;
        sbc frac_q0;
        tax;
        iny;
        lda (vec_proj_mul_b), y;
        sbc #0;
        jmp L_pc_store_c;
    L_pc_add_q:
        lda (vec_proj_mul_b), y;
        clc;
        adc frac_q0;
        tax;
        iny;
        lda (vec_proj_mul_b), y;
        adc #0;
    L_pc_store_c:
        pha;
        lda _foff;
        clc;
        adc #15;                // frame->cx == 15, frame->cy == 17
        tay;
        txa;
        sta (_blk), y;
        iny;
        pla;
        sta (_blk), y;
        lda _foff;
        eor #2;
        bne L_pc_axis;

        // 6 & 6b. k = min(kmax, c->x > kn ? floor(kn * 512 / c->x) : 0x1ff).
        // Since view->kmax <= 255, any 2 * kn >= c->x has k >= 256 > kmax and
        // clamps immediately; 2 * kn < c->x needs one 8-bit vec_frac8 step.
        ldy #9;                 // view->kn
        lda (vec_proj_mul_b), y;
        asl;
        sta frac_r0;
        lda #0;
        rol;
        sta frac_r1;
        ldx frac_r0;
        cpx frac_d0;
        sbc frac_d1;
        bcs L_pc_clamp;
        jsr vec_frac8;
        ldx frac_q0;
        ldy #8;                 // view->kmax
        lda (vec_proj_mul_b), y;
        cmp frac_q0;
        bcc L_pc_clamp_a;
        lda #0;
        beq L_pc_store_k;
    L_pc_clamp:
        ldy #8;                 // view->kmax
        lda (vec_proj_mul_b), y;
    L_pc_clamp_a:
        tax;
        lda #1;
    L_pc_store_k:
        ldy #11;                // frame->clamped
        sta (_blk), y;
        txa;
        ldy #13;                // frame->k
        sta (_blk), y;

        // 7. d = (2 * kPlaneMaxRadius * kb) >> 8
        sta vec_mul8_b;
        lda #136;               // kPlaneMaxRadius << 1
        jsr vec_mul8;
        ldy #14;                // frame->d
        sta (_blk), y;
        lda #1;
        sta vec_proj_tmp1;

    L_pc_done:
  }
  // clang-format on
#ifdef __PLANES_PROFILE__
  if (vec_proj_tmp1 != 0) {
    bm_end(2 * 40 + 20, kProfCentre);
  }
#endif
  return (bool)vec_proj_tmp1;
}



#pragma optimize(pop)
