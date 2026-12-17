#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

#include "bool.h"

// The mission timer, ppilot only: minutes and seconds since the start, counted
// up in the panel's clock window (gfx.h GFX_COUNTER).
#ifndef __FPILOT__

// Whole model steps to a second. The simulation takes one a rendered frame
// (docs/flight.md section 8), and 10 a second is the round number for a stock
// C64, which draws 10 to 14 over ppilot's missions. Counting frames and not
// the raster keeps the time fair: a slow frame costs the aircraft and the
// timer the same, and so does time compression.
static const uint8_t kTimerStepsPerSecond = 10;

// The time as the digits the window shows, m10 m1 : s10 s1, most significant
// first; the colon is drawn in the panel art between them. It stays at 99:59.
static const uint8_t kTimerDigits = 4;
extern uint8_t timer_digits[kTimerDigits];

// Each of the mission's goals (flight_current_wp counts them) with the time
// the clock showed in the step it was met, for the debrief (debrief.h): as
// many as a mission has navpoints at most (kMaxNavPoints, flight.h).
static const uint8_t kTimerGoals = 4;
extern uint8_t timer_goal_digits[kTimerGoals][kTimerDigits];

// False once timer_digits has changed since gfx_update_counter() last drew it,
// or the panel bitmap under it has been redrawn (gfx_invalidate_panel_bitmap).
extern bool timer_shown;

// Back to 0, for the start of a mission.
void timer_reset(void);

// One model step, after flight_advance(): first the time of a goal met in it,
// then the clock. The time stands while the flight is paused, and for good
// once the mission is completed or the aircraft crashed.
void timer_step(void);

#pragma compile("timer.cc")

#endif

#endif
