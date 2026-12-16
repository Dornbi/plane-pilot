// oscar64 miscompile: an unsigned byte cast to int8_t is still taken for 0..255,
// or for 0..n once it has been tested against n, so that a later test for a
// negative value is dropped.
//
//   oscar64 -O2 -e oscar64_bug_int8_range.c
//
// Expected: "PASS"   Actual: "FAIL ..."
#include <stdint.h>
#include <stdio.h>

#ifdef __GNUC__
#define __noinline __attribute__((noinline))
#endif

uint8_t g;
int32_t pos[3];

// Case A: -32 is less than -15.
__noinline uint8_t case_a(void) {
  int8_t s = (int8_t)g;
  if (s >= 16 || s < -15) {
    return 1;
  }
  return 0;
}

// Case B: the signed high byte of each axis. 2 is out of range, 1 is far.
__noinline uint8_t case_b(void) {
  uint8_t r = 0;
  for (uint8_t c = 0; c < 3; ++c) {
    int32_t d = pos[c];
    uint8_t u = (uint8_t)(d >> 16);
    if (c == 0) {
      u &= 0x7F;
      if (u & 0x40) {
        u |= 0x80;
      }
    }
    int8_t s = (int8_t)u;
    if (s >= 32 || s < -31) {
      return 2;
    }
    if (s >= 16 || s < -15) {
      r = 1;
    }
  }
  return r;
}

static uint8_t b(int32_t x, int32_t y, int32_t z) {
  pos[0] = x;
  pos[1] = y;
  pos[2] = z;
  return case_b();
}

int main(void) {
  g = 0xE0;
  uint8_t a = case_a();
  uint8_t b0 = b(0x7E0000, 0, 0);
  uint8_t b1 = b(0, -0x20000, 0);
  uint8_t b2 = b(0x5E0000, 0, 0);
  uint8_t b3 = b(0, 0, 0x100000);

  if (a == 1 && b0 == 0 && b1 == 0 && b2 == 2 && b3 == 1) {
    printf("PASS\n");
    return 0;
  }
  printf("FAIL\n");
  printf("A: %d, not 1\n", (int)a);
  printf("B: %d %d %d %d, not 0 0 2 1\n", (int)b0, (int)b1, (int)b2, (int)b3);
  return 1;
}
