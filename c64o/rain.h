#ifndef RAIN_H
#define RAIN_H

#include <stdint.h>

#include "world.h"

// Rain, lightning and thunder, ppilot only (docs/missions.md section 4): with
// the fog, as they want a sky without clouds or sun, whose sprites they take.
#if defined(__ENABLE_FOG__) && defined(__OSCAR64__)
#define __ENABLE_RAIN__

#include "color.h"
#include "mem.h"
#include "spritedef.h"
#include "sprites_asm.h"
#include "vic.h"

// The streaks' sprite blocks, in the 1 KB under I/O that the title and the map
// use and nothing in flight does: a patch of streaks for each of the needles'
// 16 angles (spritedef.h), from upright on clockwise.
static const uint8_t kRainBlock = kTitleSpriteBlock;
static const uint8_t kRainAngles = kSpriteDefArmCount;
// Refreshes a streak takes from the middle of the view out of it.
static const uint8_t kRainSteps = 16;

// From this step on they are near, and twice the size.
static const uint8_t kRainNear = 6;

// The sprites' corners when their middle is the view's, far and near: X halved,
// as it is everywhere here, and Y.
static const uint8_t kRainMidX = (24 + 160 - kSpriteDefArmCenterX) / 2;
static const uint8_t kRainMidY = 50 + 56 - kSpriteDefArmCenterY;
static const uint8_t kRainNearMidX = kRainMidX - kSpriteDefArmCenterX / 2;
static const uint8_t kRainNearMidY = kRainMidY - kSpriteDefArmCenterY;
// Where they are in view: X below kRainWidth, Y in the kRainHeight lines from
// kRainTopY, the last of which ends flush with the panel (mem.h).
static const uint8_t kRainWidth = 176;
static const uint8_t kRainTopY = 30;
static const uint8_t kRainNearTopY = 9;
static const uint8_t kRainHeight = 112;

// The mission's kMissionRain (mission.h).
extern uint8_t rain_level;
// FLIGHT_EV_THUNDER when it is heard, for sim_run() to take.
extern uint8_t rain_events;

// What the main line tells the raster interrupt. Which way the streaks go:
// 1 out of the middle of the view, 0xFF into it, or 0 all the same way, by
// rain_dx and rain_dy a refresh, as block rain_art.
extern volatile uint8_t rain_go;
extern volatile uint8_t rain_dx;
extern volatile uint8_t rain_dy;
extern volatile uint8_t rain_art;
extern volatile uint8_t rain_frozen;
// The flicker still to come, a bit a refresh from bit 0, 1 lit.
extern volatile uint8_t rain_flash[2];

// The interrupt's own.
extern uint8_t rain_lit;
extern uint8_t rain_rng;
extern uint8_t rain_at[8];   // angle * kRainSteps + step
extern uint8_t rain_side[8]; // nonzero for the opposite angle
extern uint8_t rain_x[8];
extern uint8_t rain_y[8];
extern uint8_t rain_ptr[8];
extern uint8_t rain_big[8];
extern uint8_t rain_tmp;
extern uint8_t rain_last;
extern uint8_t rain_msbx;
extern uint8_t rain_shown;
extern uint8_t rain_twice;

// Where the sprite goes at each rain_at.
extern uint8_t rain_tab_x[kRainAngles * kRainSteps];
extern uint8_t rain_tab_y[kRainAngles * kRainSteps];
extern const uint8_t kRainFree[9];
extern const uint8_t kRainArt[kRainSteps];
extern const uint8_t kRainBig[kRainSteps];
extern const uint8_t kRainSky[2];

// At a mission's start.
void rain_start(uint8_t level);
// Draws the streaks, which the title and the map draw over.
void rain_draw_art(void);
// Once a frame: which way it falls, and the lightning.
void rain_frame(void);

static_assert(offsetof(ColorScheme, ground) == 3 &&
                  offsetof(ColorScheme, grndobj) == 4 &&
                  offsetof(ColorScheme, rain) == 44,
              "rain_irq() ColorScheme offsets");
static_assert(kRainMidX == 86 && kRainMidY == 96 && kRainWidth == 176 &&
                  kRainTopY == 30 && kRainHeight == 112 &&
                  kRainNearMidX == 80 && kRainNearMidY == 86 &&
                  kRainNearTopY == 9 && kRainNear == 6 &&
                  kRainAngles == 16 && kRainSteps == 16 &&
                  (kRainBlock & 15) == 0,
              "rain_irq() constants");

// The terrain handler's, after sprites_show_terrain_sprites(): moves the
// streaks on and puts them on every sprite the frame has not used. At the
// refresh rate, 50 a second, and not the frame's 10: at 10 they jump. With the
// sprites' DMA it takes 20% of the machine, which the little there is to draw
// in rain pays for: 11 to 12 frames a second.
// Absolute addresses only, for the reason _sprites_program_frame() gives
// (sprites.cc).
inline void rain_irq(void) {
  // clang-format off
  __asm {
        lda rain_level;
        bne L_rn_on;
        jmp L_rn_done;
    L_rn_on:
        // The flicker. The sky is colour RAM's, far too much to change here,
        // but it is all one character: emptied, it shows $D021.
        lsr rain_flash + 1;
        ror rain_flash;
        lda #0;
        rol;
        cmp rain_lit;
        beq L_rn_same;
        sta rain_lit;
        tay;
        lda kRainSky, y;
        ldx #7;
    L_rn_sky:
        sta $e000, x;           // kCharRam + kCharSolid11 * 8
        dex;
        bpl L_rn_sky;
        lda color_scheme + 3;   // ground
        ldx color_scheme + 4;   // grndobj
        cpy #0;
        beq L_rn_ground;
        lda #12;                // kColorMedGray
        ldx #15;                // kColorLightGray
    L_rn_ground:
        sta $d022;
        stx $d023;
    L_rn_same:
        lda rain_lit;
        beq L_rn_dark;
        lda #15;                // kColorLightGray
        sta $d021;
    L_rn_dark:

        // The last sprite the frame uses, 0xFF for none.
        ldy #0;
        lda mem_using_alt_buffer;
        bne L_rn_frame;
        ldy #37;
    L_rn_frame:
        ldx #$ff;
        lda _sprites_frames + 35, y;    // .enable
        beq L_rn_none;
        ldx _sprites_frames + 36, y;    // .last
    L_rn_none:
        stx rain_last;
        lda #0;
        sta rain_msbx;
        sta rain_shown;
        sta rain_twice;

        ldx #7;
    L_rn_loop:
        lda rain_frozen;
        beq L_rn_move;
        jmp L_rn_place;
    L_rn_move:
        lda rain_go;
        bne L_rn_radial;

        // All the same way. Out at the bottom and in at the top, or out at one
        // side and in at the other, at a new place along it.
        lda rain_art;
        sta rain_ptr, x;
        sta rain_big, x;
        clc;
        lda rain_x, x;
        adc rain_dx;
        sta rain_x, x;
        clc;
        lda rain_y, x;
        adc rain_dy;
        sta rain_y, x;
        cmp #121;               // kRainNearTopY + kRainHeight
        bcc L_rn_side;
        sbc #112;               // kRainHeight
        sta rain_y, x;
        jsr L_rn_rand;
        lsr;
        lsr;
        sta rain_tmp;           // the top 11/16 of it, 0 to kRainWidth - 1
        lsr;
        lsr;
        clc;
        adc rain_tmp;
        eor #$ff;
        sec;
        adc rain_rng;
        sta rain_x, x;
    L_rn_side:
        lda rain_x, x;
        cmp #176;               // kRainWidth
        bcc L_rn_to_place;
        ldy rain_dx;
        bmi L_rn_left;
        sbc #176;
        bcs L_rn_across;        // always taken
    L_rn_left:
        sbc #80;                // + kRainWidth
    L_rn_across:
        sta rain_x, x;
        jsr L_rn_rand;
        lsr;
        cmp #112;
        bcc L_rn_tall;
        sbc #64;
    L_rn_tall:
        clc;
        adc #9;                 // kRainNearTopY
        sta rain_y, x;
    L_rn_to_place:
        jmp L_rn_place;

    L_rn_radial:
        bmi L_rn_in;
        inc rain_at, x;
        jsr L_rn_where;
        jsr L_rn_in_view;
        bcc L_rn_place;
        // Out of view: a new one near the middle.
        jsr L_rn_rand;
        and #$03;
        sta rain_tmp;
        jmp L_rn_new;
    L_rn_in:
        dec rain_at, x;
        lda rain_at, x;
        and #$0f;
        cmp #2;
        bcs L_rn_same_way;
        jsr L_rn_rand;
        and #$03;
        eor #$0f;               // from the outside
        sta rain_tmp;
    L_rn_new:
        lda rain_rng;
        asl;
        and #$f0;
        ora rain_tmp;
        sta rain_at, x;
        lda rain_rng;
        and #$80;
        sta rain_side, x;
    L_rn_same_way:
        jsr L_rn_where;

    L_rn_place:
        jsr L_rn_in_view;
        bcs L_rn_next;
        txa;
        asl;
        tay;
        lda rain_x, x;
        asl;
        sta $d000, y;
        lda rain_y, x;
        sta $d001, y;
        bcc L_rn_no_msb;        // the asl's
        lda rain_msbx;
        ora kBit, x;
        sta rain_msbx;
    L_rn_no_msb:
        lda rain_shown;
        ora kBit, x;
        sta rain_shown;
        lda rain_big, x;
        beq L_rn_single;
        lda rain_twice;
        ora kBit, x;
        sta rain_twice;
    L_rn_single:
        lda color_scheme + 44;  // rain
        sta $d027, x;
        lda rain_ptr, x;
        sta $ebf8, x;           // kScreenRamMain + 1016
        sta $eff8, x;           // kScreenRamAlt + 1016
    L_rn_next:
        dex;
        cpx rain_last;
        beq L_rn_placed;
        jmp L_rn_loop;

        // A = the next random byte, also in rain_rng.
    L_rn_rand:
        lda rain_rng;
        asl;
        asl;
        clc;
        adc rain_rng;
        clc;
        adc #29;
        sta rain_rng;
        rts;

        // C = 0 if sprite x is in view.
    L_rn_in_view:
        lda rain_x, x;
        cmp #176;
        bcs L_rn_out;
        lda rain_y, x;
        sec;
        sbc #9;                 // kRainNearTopY
        ldy rain_big, x;
        bne L_rn_tested;
        sec;
        sbc #21;                // and on to kRainTopY
    L_rn_tested:
        cmp #112;
    L_rn_out:
        rts;

        // Where rain_at has sprite x, and what it looks like there.
    L_rn_where:
        lda rain_at, x;
        tay;
        lsr;
        lsr;
        lsr;
        lsr;
        sta rain_tmp;           // the angle
        lda rain_tab_x, y;
        sta rain_x, x;
        lda rain_tab_y, y;
        sta rain_y, x;
        tya;
        and #$0f;
        tay;
        lda kRainBig, y;
        sta rain_big, x;
        lda kRainArt, y;
        ora rain_tmp;
        sta rain_ptr, x;
        lda rain_side, x;
        beq L_rn_there;
        // The opposite way: mirrored through the middle.
        lda rain_big, x;
        bne L_rn_near;
        sec;
        lda #172;               // 2 * kRainMidX
        sbc rain_x, x;
        sta rain_x, x;
        sec;
        lda #192;               // 2 * kRainMidY
        bne L_rn_mirror;        // always taken
    L_rn_near:
        sec;
        lda #160;               // 2 * kRainNearMidX
        sbc rain_x, x;
        sta rain_x, x;
        sec;
        lda #172;               // 2 * kRainNearMidY
    L_rn_mirror:
        sbc rain_y, x;
        sta rain_y, x;
    L_rn_there:
        rts;

    L_rn_placed:
        inx;
        lda kRainFree, x;
        and $d010;
        ora rain_msbx;
        sta $d010;
        lda kRainFree, x;
        and $d01d;
        ora rain_twice;
        sta $d01d;
        lda kRainFree, x;
        and $d017;
        ora rain_twice;
        sta $d017;
        lda $d015;
        ora rain_shown;
        sta $d015;
    L_rn_done:
  }
  // clang-format on
}

#pragma compile("rain.cc")

#endif

#endif
