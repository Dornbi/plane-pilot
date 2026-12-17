#include "timer.h"

#ifndef __FPILOT__

#include "flight.h"

uint8_t timer_digits[kTimerDigits];
bool timer_shown;
// Steps left of the current second.
static uint8_t _timer_steps;
// What each digit counts to before it carries: the tens of seconds go to 6.
static const uint8_t kTimerDigitBase[kTimerDigits] = {10, 10, 6, 10};

void timer_reset(void) {
  for (uint8_t i = 0; i < kTimerDigits; ++i) {
    timer_digits[i] = 0;
  }
  _timer_steps = (uint8_t)(kTimerStepsPerSecond << flight_step_shift);
  timer_shown = false;
}

void timer_step(void) {
  if (flight_paused || flight_status != FLIGHT_ONGOING) {
    return;
  }
  if (--_timer_steps != 0) {
    return;
  }
  _timer_steps = (uint8_t)(kTimerStepsPerSecond << flight_step_shift);
  for (uint8_t i = kTimerDigits; i != 0; --i) {
    if (timer_digits[i - 1] + 1 != kTimerDigitBase[i - 1]) {
      ++timer_digits[i - 1];
      // The full digits passed on the way become zeros, and only now that
      // there is a digit to carry into.
      for (; i < kTimerDigits; ++i) {
        timer_digits[i] = 0;
      }
      timer_shown = false;
      return;
    }
  }
}

#endif
