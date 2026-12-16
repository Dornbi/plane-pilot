#ifndef VEC_LUT_H
#define VEC_LUT_H

#include <stdint.h>

#if defined(__FPILOT__) && defined(__MAX_RAM__)
#include "mem.h"
// The low half is built at power on rather than loaded (vec_lut.cc).
#define VEC_SQR_LO_BUILT
extern uint8_t vec_sqr_lo[512];
void vec_init_sqr(void);
#else
extern const uint8_t vec_sqr_lo[];
inline void vec_init_sqr(void) {}
#endif
extern const uint8_t vec_sqr_hi[];

#endif
