#include "timer.h"

#ifndef __FPILOT__

#include "flight.h"

static_assert(kTimerGoals == kMaxNavPoints, "a goal time a navpoint");

uint8_t timer_digits[kTimerDigits];
uint16_t timer_seconds;
uint8_t timer_goal_digits[kTimerGoals][kTimerDigits];
int8_t timer_goal_status[kTimerGoals];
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
  for (uint8_t i = 0; i < kTimerGoals; ++i) {
    timer_goal_status[i] = 0;
  }
  timer_seconds = 0;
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
  if (timer_seconds < 5999) {
    ++timer_seconds;
  }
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

void timer_format_delta(char *dst, int16_t delta_sec) {
  uint16_t a;
  if (delta_sec < 0) {
    *dst++ = '-';
    a = (uint16_t)(-delta_sec);
  } else {
    *dst++ = '+';
    a = (uint16_t)delta_sec;
  }
  if (a > 599) {
    a = 599;
  }
  uint8_t mins = 0;
  while (a >= 60) {
    a = (uint16_t)(a - 60);
    ++mins;
  }
  uint8_t tens = 0;
  while (a >= 10) {
    a = (uint16_t)(a - 10);
    ++tens;
  }
  *dst++ = (char)('0' + mins);
  *dst++ = ':';
  *dst++ = (char)('0' + tens);
  *dst++ = (char)('0' + (uint8_t)a);
  *dst = 0;
}

void timer_format_mmss(char *dst, uint16_t sec) {
  if (sec > 5999) {
    sec = 5999;
  }
  uint8_t m10 = 0;
  while (sec >= 600) {
    sec = (uint16_t)(sec - 600);
    ++m10;
  }
  uint8_t m1 = 0;
  while (sec >= 60) {
    sec = (uint16_t)(sec - 60);
    ++m1;
  }
  uint8_t s10 = 0;
  while (sec >= 10) {
    sec = (uint16_t)(sec - 10);
    ++s10;
  }
  *dst++ = (char)('0' + m10);
  *dst++ = (char)('0' + m1);
  *dst++ = ':';
  *dst++ = (char)('0' + s10);
  *dst++ = (char)('0' + (uint8_t)sec);
  *dst = 0;
}

#endif
