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
static const char kProfFill[] = SCREEN_STR("fill ");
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



#ifdef __FPILOT__
#pragma bss(tscratch)
#endif
static uint8_t _buf_h, _buf_w1;     // height, and width - 1
static uint8_t _bottom_adj;         // offset of the lower row of blocks, less 64
static uint8_t _lo[42], _hi[42];    // each row's extent while a polygon is traced
static uint8_t _fs, _fn;            // the polygon: first vertex, end/count

static uint8_t _y0, _y1;
static uint8_t _sl, _sh, _xbh, _t;
#ifdef __FPILOT__
#pragma bss(bss)
#endif

// Reuse vec.h's per-call zero-page scratch inside L_fill_poly (after L_fl_copy
// finishes reading vec_proj_mul_a/b; vec_mul8 only touches vec_mul8_b,
// vec_mul8_lo, and vec_proj_recip).
#define _xbl vec_proj_tmp1
#define _base vec_proj_mul_a
#define _jb vec_proj_mul_a + 1
#define _pb vec_proj_mul_b
#define _row vec_proj_mul_b + 1
#define _fi vec_sx
#define _dy vec_sx + 1
#define _xt vec_sy
#define _yt vec_sy + 1
#define _xe frac_q0
#define _dxl frac_q1
#define _dxh frac_r0

// kPlaneRecip is striped, its high bytes kPlaneRecipCount after the low ones,
// and starts at dy kPlaneRecipFirst; the inline assembler takes only a
// literal offset - so the fill spells them 39 - 3 and -3, and this holds the
// generator to them.
static_assert(kPlaneRecipCount == 39 && kPlaneRecipFirst == 3,
              "update kPlaneRecip + 36 and - 3 in the fill");

void planes_fill(const planes_state_t *state, uint8_t *back) {
#ifdef __PLANES_PROFILE__
  bm_start();
#endif
  // clang-format off
  __asm {
        lda state;
        sta vec_proj_mul_a;
        lda state + 1;
        sta vec_proj_mul_a + 1;
        lda back;
        sta _blk;
        lda back + 1;
        sta _blk + 1;

        // cols (1 or 2) and rows (1 or 2) -> height, w1, bottom_adj, and
        // blocks << 6 bytes cleared at (_blk) (64, 128, or 256 via Y = 0).
        ldx #23;
        ldy #0;
        sty _bottom_adj;
        ldy #2;                 // lay.cols
        lda (vec_proj_mul_a), y;
        sta _t;
        cmp #2;
        bne L_fl_cols1;
        ldx #47;
        lda #64;
        sta _bottom_adj;
    L_fl_cols1:
        stx _buf_w1;

        ldy #3;                 // lay.rows
        lda (vec_proj_mul_a), y;
        ldx #21;
        cmp #2;
        bne L_fl_rows1;
        ldx #42;
    L_fl_rows1:
        stx _buf_h;

        ldx _t;                 // cols
        cpx #2;
        bne L_fl_blks;
        asl;                    // blocks = rows << 1
    L_fl_blks:
        // blocks in {1, 2, 4} -> Y in {64, 128, 0 (= 256)}, a multiple of 8.
        lsr;
        ror;
        ror;
        tay;
        lda #0;
    L_fl_clr:
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        dey;
        sta (_blk), y;
        bne L_fl_clr;

        // Skip fill when ((uint16_t)lay.slid >> (ys == 2)) >= _buf_h.
        ldy #6;                 // lay.slid
        lda (vec_proj_mul_a), y;
        sta _t;
        iny;                    // lay.slid + 1
        lda (vec_proj_mul_a), y;
        tax;
        ldy #1;                 // lay.ys
        lda (vec_proj_mul_a), y;
        cmp #2;
        bne L_fl_slid_chk;
        txa;
        lsr;
        tax;
        ror _t;
    L_fl_slid_chk:
        txa;
        bne L_fl_exit_jmp;
        lda _t;
        cmp _buf_h;
        bcs L_fl_exit_jmp;

        ldy #9;                 // key_count
        lda (vec_proj_mul_a), y;
        bne L_fl_has_verts;
    L_fl_exit_jmp:
        jmp L_fl_exit;

    L_fl_has_verts:
        sta _bn;
        lda vec_proj_mul_a;
        clc;
        adc #11;                // offsetof(planes_state_t, key_x)
        sta vec_proj_mul_a;
        tax;
        lda vec_proj_mul_a + 1;
        adc #0;
        sta vec_proj_mul_a + 1;
        sta vec_proj_mul_b + 1;
        txa;
        clc;
        adc #30;                // kPlaneVertMax -> key_y
        sta vec_proj_mul_b;
        bcc L_fl_ky_ok;
        inc vec_proj_mul_b + 1;
    L_fl_ky_ok:
        ldy _bn;
        dey;
    L_fl_copy:
        lda (vec_proj_mul_a), y;
        sta _planes_lx, y;
        lda (vec_proj_mul_b), y;
        sta _planes_ly, y;
        dey;
        bpl L_fl_copy;

        // Wing (0, 6), tailplane (6, 6), fin (12, 4), then fuselage/octagon.
        lda #0;
        sta _fs;
        lda #6;
        sta _fn;
        jsr L_fill_poly;

        lda #6;
        sta _fs;
        lda #6;
        sta _fn;
        jsr L_fill_poly;

        lda #12;
        sta _fs;
        lda #4;
        sta _fn;
        jsr L_fill_poly;

        lda #16;
        sta _fs;
        lda _bn;
        cmp #30;                // kPlaneVertMax
        bne L_fl_last_poly;
        lda #6;                 // 2 * kPlaneBodyCount
        sta _fn;
        jsr L_fill_poly;
        lda #22;
        sta _fs;
    L_fl_last_poly:
        lda _bn;
        sec;
        sbc _fs;
        beq L_fl_skip_last;
        bcc L_fl_skip_last;
        sta _fn;
        jsr L_fill_poly;
    L_fl_skip_last:
        jmp L_fl_exit;

        // Convex polygon fill on _fs and _fn.
    L_fill_poly:
        // The polygon's rows, y0 .. y1; none if it starts below the buffer.
        ldx _fs;
        lda #$ff;
        sta _y0;
        lda #0;
        sta _y1;
        ldy _fn;
    L_rows:
        lda _planes_ly, x;
        cmp _y0;
        bcs L_not_min;
        sta _y0;
    L_not_min:
        cmp _y1;
        bcc L_not_max;
        sta _y1;
    L_not_max:
        inx;
        dey;
        bne L_rows;
        stx _fn;                // _fs + count (one past last vertex)
        lda _y0;
        cmp _buf_h;
        bcc L_visible;
        rts;
    L_visible:
        lda _y1;
        cmp _buf_h;
        bcc L_y1_in;
        ldx _buf_h;
        dex;
        stx _y1;
    L_y1_in:
        ldx _y0;
    L_init:
        lda #$ff;
        sta _lo, x;
        lda #0;
        sta _hi, x;
        cpx _y1;
        inx;
        bcc L_init;

        // Each edge: top and bottom end points, stepping _fi = _fs .. _fn - 1.
        lda _fs;
        sta _fi;
    L_edge:
        ldx _fi;
        ldy _fi;
        iny;
        sty _fi;
        cpy _fn;
        bne L_b_next;
        ldy _fs;
    L_b_next:
        lda _planes_ly, y;
        cmp _planes_ly, x;
        bcs L_a_top;
        stx _t;
        tya;
        tax;
        ldy _t;
    L_a_top:
        lda _planes_ly, x;
        cmp _buf_h;
        bcc L_top_in;
        jmp L_next;
    L_top_in:
        sta _yt;
        lda _planes_lx, x;
        sta _xt;
        lda _planes_lx, y;
        sta _xe;
        lda _planes_ly, y;
        sec;
        sbc _yt;
        sta _dy;
        bne L_slanted;
        // Level: one row, end to end.
        ldx _yt;
        lda _xt;
        ldy _xe;
        jsr L_put;
        jmp L_next;

    L_slanted:
        // dx = xe - xt; skip slope math & multiplies on vertical edges (dx == 0).
        lda _xe;
        sec;
        sbc _xt;
        sta _dxl;
        bne L_dx_nz;
        sta _dxh;
        sta _sl;
        sta _sh;
        tax;
        beq L_first;
    L_dx_nz:
        lda #0;
        sbc #0;
        sta _dxh;
        cmp #$80;
        ror;
        lda _dxl;
        ror;
        sta _sh;
        tax;
        lda #0;
        ror;
        sta _sl;
        ldy _dy;
        dey;
        beq L_first;
        dey;
        beq L_halve;
        // dy 3 and on: slope = trunc(dx * 65536 / dy / 256) from the
        // reciprocal table, |dx| * hi + hi(|dx| * lo), the sign last.
        lda _dxl;
        ldx _dxh;
        bpl L_dx_pos;
        eor #$ff;
        clc;
        adc #1;
    L_dx_pos:
        sta _t;
        ldy _dy;
        lda kPlaneRecip + 36, y;  // striped: the high bytes, see above
        sta vec_mul8_b;
        lda kPlaneRecip - 3, y;
        sta _pb;
        lda _t;
        jsr vec_mul8;
        sta _sh;
        lda vec_mul8_lo;
        sta _sl;
        lda _pb;
        sta vec_mul8_b;
        lda _t;
        jsr vec_mul8;
        clc;
        adc _sl;
        sta _sl;
        lda _sh;
        adc #0;
        sta _sh;
        lda _dxh;
        bpl L_halve;
        sec;
        lda #0;
        sbc _sl;
        sta _sl;
        lda #0;
        sbc _sh;
        sta _sh;
    L_halve:
        lda _sh;
        cmp #$80;
        ror;
        tax;
        lda _sl;
        ror;

    L_first:
        // The top row takes half a step, from xt * 256 + 128. dx's sign says
        // which end of every middle row is the left one; rows only go down, so
        // the first at or below the buffer ends the edge.
        clc;
        adc #128;
        sta _xbl;
        txa;
        adc _xt;
        sta _xbh;
        ldx _yt;
        ldy _xt;
        jsr L_put;

        // The middle rows a whole step each, from the last row's end.
    L_middle:
        ldy _dy;
        dey;
        beq L_last;
        bit _dxh;
        bmi L_mid_neg;
    L_mid_pos:
        inx;
        cpx _buf_h;
        bcs L_next;
        lda _xbh;
        cmp _lo, x;
        bcs L_mp_step;
        sta _lo, x;
    L_mp_step:
        clc;
        lda _xbl;
        adc _sl;
        sta _xbl;
        lda _xbh;
        adc _sh;
        sta _xbh;
        cmp _hi, x;
        bcc L_mp_next;
        sta _hi, x;
    L_mp_next:
        dey;
        bne L_mid_pos;
        beq L_last;
    L_mid_neg:
        inx;
        cpx _buf_h;
        bcs L_next;
        lda _xbh;
        cmp _hi, x;
        bcc L_mn_step;
        sta _hi, x;
    L_mn_step:
        clc;
        lda _xbl;
        adc _sl;
        sta _xbl;
        lda _xbh;
        adc _sh;
        sta _xbh;
        cmp _lo, x;
        bcs L_mn_next;
        sta _lo, x;
    L_mn_next:
        dey;
        bne L_mid_neg;

        // The bottom row ends on the end point.
    L_last:
        inx;
        cpx _buf_h;
        bcs L_next;
        lda _xbh;
        ldy _xe;
        jsr L_put;
    L_next:
        lda _fi;
        cmp _fn;
        beq L_spans;
        jmp L_edge;

        // Each row from its leftmost pixel to its rightmost.
    L_spans:
        ldx _y0;
    L_span_row:
        stx _row;
        lda _hi, x;
        cmp _lo, x;
        bcc L_span_next;
        cmp _buf_w1;
        bcc L_b_in;
        lda _buf_w1;
    L_b_in:
        sta _pb;
        lsr;
        lsr;
        lsr;
        sta _jb;
        // The row's first byte: 3 * row, and in the lower blocks _bottom on
        // from row 21, which is 3 * row + _bottom - 63: the compare's carry
        // is the 1 that _bottom_adj, _bottom - 64, is short of it.
        stx _t;
        txa;
        asl;
        adc _t;
        cpx #21;
        bcc L_upper;
        adc _bottom_adj;
    L_upper:
        sta _base;
        lda _lo, x;
        cmp _buf_w1;
        bcc L_a_in;
        lda _buf_w1;
    L_a_in:
        // The left end's byte into X, its mask into A.
        tay;
        lsr;
        lsr;
        lsr;
        tax;
        tya;
        and #7;
        tay;
        lda kPlaneLeftMask, y;
        cpx _jb;
        beq L_right;
        sta _t;
        lda kPlaneByteOffset, x;
        clc;
        adc _base;
        tay;
        lda (_blk), y;
        ora _t;
        sta (_blk), y;
        lda #$ff;
        inx;
        cpx _jb;
        beq L_right;
    L_full:
        lda kPlaneByteOffset, x;
        clc;
        adc _base;
        tay;
        lda #$ff;
        sta (_blk), y;
        inx;
        cpx _jb;
        bne L_full;
    L_right:
        sta _t;
        lda _pb;
        and #7;
        tay;
        lda kPlaneRightMask, y;
        and _t;
        sta _t;
        lda kPlaneByteOffset, x;
        clc;
        adc _base;
        tay;
        lda (_blk), y;
        ora _t;
        sta (_blk), y;
    L_span_next:
        ldx _row;
        cpx _y1;
        inx;
        bcs L_done;
        jmp L_span_row;
    L_done:
        rts;

        // Widen row X's extent (X < _buf_h) to take pixels A and Y, in either
        // order. Preserves X.
    L_put:
        sty _t;
        cmp _t;
        bcc L_put_ay;
        tay;
        lda _t;
    L_put_ay:
        cmp _lo, x;
        bcs L_put_hi;
        sta _lo, x;
    L_put_hi:
        tya;
        cmp _hi, x;
        bcc L_put_done;
        sta _hi, x;
    L_put_done:
        rts;

    L_fl_exit:
  }
  // clang-format on
#ifdef __PLANES_PROFILE__
  bm_end(6 * 40 + 20, kProfFill);
#endif
}

#undef _xbl
#undef _base
#undef _jb
#undef _pb
#undef _row
#undef _fi
#undef _dy
#undef _xt
#undef _yt
#undef _xe
#undef _dxl
#undef _dxh

#pragma optimize(pop)
