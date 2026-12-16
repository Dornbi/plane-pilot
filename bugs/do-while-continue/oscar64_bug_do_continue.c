// oscar64 miscompile: `continue` in a do-while jumps to the top of the body and
// not to the loop's condition.
//
//   oscar64 -O2 -e oscar64_bug_do_continue.c
//
// Expected: "PASS"   Actual (every level): "FAIL ..."
//
// Each loop gives up after kGuard rounds, so that the wrong code ends too.
#include <stdint.h>
#include <stdio.h>

#ifdef __GNUC__
#define __noinline __attribute__((noinline))
#endif

#define kGuard 50

static const uint8_t flags[8] = {1, 0, 1, 1, 0, 1, 0, 1};

uint8_t rounds;

// Case A: some rounds are skipped. n of them are to run, skipped or not.
__noinline uint8_t case_a(uint8_t n) {
  uint8_t used = 0;
  rounds = 0;
  do {
    if (rounds == kGuard) {
      break;
    }
    ++rounds;
    if (!flags[rounds & 7]) {
      continue;
    }
    ++used;
  } while (--n != 0);
  return used;
}

// Case B: every round is skipped. Without the guard this never ends.
__noinline void case_b(uint8_t n, uint8_t skip) {
  rounds = 0;
  do {
    if (rounds == kGuard) {
      break;
    }
    ++rounds;
    if (rounds > skip) {
      continue;
    }
  } while (--n != 0);
}

int main(void) {
  uint8_t used = case_a(6);
  uint8_t a = rounds;
  case_b(3, 0);
  uint8_t b = rounds;

  if (used == 3 && a == 6 && b == 3) {
    printf("PASS\n");
    return 0;
  }
  printf("FAIL\n");
  printf("A: %d used in %d rounds, not 3 in 6\n", (int)used, (int)a);
  printf("B: %d rounds, not 3\n", (int)b);
  return 1;
}
