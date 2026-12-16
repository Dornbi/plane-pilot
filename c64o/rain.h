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
#include "sprites_asm.h"
#include "vic.h"

// How far the streaks fall each screen refresh, in raster lines, 0 to freeze
// them; as long as one is, so that they run into each other.
static const uint8_t kRainFall = 14;
// The first and the last line a streak sprite starts on. Y-expanded: the first
// puts it wholly above the viewport, the last ends it flush with the panel
// (mem.h kSpritesOffLeadExpandY).
static const uint8_t kRainTopVY = 8;
static const uint8_t kRainBottomVY = 120;

// The sprite blocks, in the 1 KB under I/O that the title and the map use and
// nothing in flight does: kRainVariants streak patterns for each lean, then
// the bolt's two.
static const uint8_t kRainLeans = 3; // down to the left, straight, to the right
static const uint8_t kRainVariants = 3;
static const uint8_t kRainBlock = kTitleSpriteBlock;
static const uint8_t kRainBoltBlock = kRainBlock + kRainLeans * kRainVariants;

// The mission's kMissionRain (mission.h).
extern uint8_t rain_level;
// FLIGHT_EV_THUNDER when it is heard, for sim_run() to take.
extern uint8_t rain_events;

// All below is the raster interrupt's, apart from rain_fall, rain_fan and
// rain_flash, which the main line writes.
extern volatile uint8_t rain_fall;
// The lean (0 to kRainLeans - 1) in the left, middle and right of the view.
extern volatile uint8_t rain_fan[3];
// The flicker still to come, a bit a refresh from bit 0, 1 lit.
extern volatile uint8_t rain_flash[2];
extern uint8_t rain_lit;
extern uint8_t rain_rng;
extern uint8_t rain_x[8]; // half the sprite's X
extern uint8_t rain_y[8];
extern uint8_t rain_ptr[8];
extern uint8_t rain_dx[8];
extern uint8_t rain_tmp;
extern uint8_t rain_last;
extern uint8_t rain_msbx;

extern const uint8_t kRainMask[8];
extern const uint8_t kRainVariant[8];
extern const uint8_t kRainLeanPtr[kRainLeans];
extern const uint8_t kRainLeanDx[kRainLeans];
extern const uint8_t kRainSky[2];

// At a mission's start.
void rain_start(uint8_t level);
// Draws the streaks, which the title and the map draw over.
void rain_draw_art(void);
// Once a frame, between sprites_stack_reset() and sprites_stack_commit():
// which way it falls, and the lightning.
void rain_frame(void);

static_assert(offsetof(ColorScheme, ground) == 3 &&
                  offsetof(ColorScheme, grndobj) == 4 &&
                  offsetof(ColorScheme, rain) == 44,
              "rain_irq() ColorScheme offsets");
static_assert(kRainTopVY == 8 && kRainBottomVY == 120,
              "rain_irq() constants");

// The terrain handler's, after sprites_show_terrain_sprites(): moves the
// streaks on and puts them on every sprite above the last the frame uses.
// At the refresh rate, 50 a second, and not the frame's 10: at 10 they jump.
// With the DMA of seven tall sprites it takes 15% of the machine, which the
// little there is to draw in rain pays for: 11 to 12 frames a second. Absolute
// addresses only, for the reason _sprites_program_frame() gives (sprites.cc).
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
        lda #15;                // kRainFlashSky
        sta $d021;
    L_rn_dark:

        lda _sprites_frames + 36;       // .last
        ldx mem_using_alt_buffer;
        bne L_rn_frame;
        lda _sprites_frames + 73;
    L_rn_frame:
        sta rain_last;
        lda #0;
        sta rain_msbx;

        ldx #7;
    L_rn_loop:
        lda rain_fall;
        beq L_rn_place;
        clc;
        adc rain_y, x;
        cmp #121;               // kRainBottomVY + 1
        bcc L_rn_down;
        sbc #113;               // back up to kRainTopVY
        sta rain_y, x;
        // A new place across: x = 5x + 29, the top 11/16 of it.
        lda rain_rng;
        asl;
        asl;
        clc;
        adc rain_rng;
        clc;
        adc #29;
        sta rain_rng;
        lsr;
        lsr;
        sta rain_tmp;
        lsr;
        lsr;
        clc;
        adc rain_tmp;
        eor #$ff;
        sec;
        adc rain_rng;
        sta rain_x, x;
        ldy #0;
        cmp #68;
        bcc L_rn_lean;
        iny;
        cmp #94;
        bcc L_rn_lean;
        iny;
    L_rn_lean:
        lda rain_fan, y;
        tay;
        lda kRainLeanDx, y;
        sta rain_dx, x;
        lda kRainLeanPtr, y;
        clc;
        adc kRainVariant, x;
        sta rain_ptr, x;
        bne L_rn_place;
    L_rn_down:
        sta rain_y, x;
        lda rain_x, x;
        clc;
        adc rain_dx, x;
        sta rain_x, x;
    L_rn_place:
        txa;
        asl;
        tay;
        lda rain_x, x;
        asl;
        sta $d000, y;
        bcc L_rn_no_msb;
        lda rain_msbx;
        ora kBit, x;
        sta rain_msbx;
    L_rn_no_msb:
        lda rain_y, x;
        sta $d001, y;
        lda color_scheme + 44;  // rain
        sta $d027, x;
        lda rain_ptr, x;
        sta $ebf8, x;           // kScreenRamMain + 1016
        sta $eff8, x;           // kScreenRamAlt + 1016
        dex;
        cpx rain_last;
        beq L_rn_placed;
        jmp L_rn_loop;
    L_rn_placed:

        lda kRainMask, x;
        tay;
        ora $d01d;
        sta $d01d;
        tya;
        ora $d017;
        sta $d017;
        tya;
        eor #$ff;
        and $d010;
        ora rain_msbx;
        sta $d010;
        tya;
        ora $d015;
        sta $d015;
    L_rn_done:
  }
  // clang-format on
}

#pragma compile("rain.cc")

#endif

#endif
