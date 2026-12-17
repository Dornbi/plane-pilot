#include "timer.h"

#ifndef __FPILOT__

#include "flight.h"

static_assert(kTimerGoals == kMaxNavPoints, "a goal time a navpoint");

uint8_t timer_digits[kTimerDigits];
uint8_t timer_goal_digits[kTimerGoals][kTimerDigits];
bool timer_shown;
// Steps left of the current second.
static uint8_t _timer_steps;
// Goals with a time in timer_goal_digits.
static uint8_t _timer_goals;
// What each digit counts to before it carries: the tens of seconds go to 6.
static const uint8_t kTimerDigitBase[kTimerDigits] = {10, 10, 6, 10};

void timer_reset(void) {
  for (uint8_t i = 0; i < kTimerDigits; ++i) {
    timer_digits[i] = 0;
  }
  _timer_steps = (uint8_t)(kTimerStepsPerSecond << flight_step_shift);
  _timer_goals = 0;
  timer_shown = false;
}

void timer_step(void) {
  // The flight meets a goal a step at most, and this runs every step, so one
  // behind is as far as it gets. The last goal ends the mission in the same
  // step (flight.cc), so this comes before the test that stops the clock.
  const uint8_t g = _timer_goals;
  if (g != flight_current_wp && g < kTimerGoals) {
    for (uint8_t i = 0; i < kTimerDigits; ++i) {
      timer_goal_digits[g][i] = timer_digits[i];
    }
    _timer_goals = (uint8_t)(g + 1);
  }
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
