#ifndef FAILURE_H
#define FAILURE_H

#include <stdint.h>

#include "bool.h"

// Mid-flight mechanical and instrument emergencies for ppilot (docs/ideas.md
// #8): scripted per mission (22 Engine Trouble, 24 Radio Out).
//
// Compiled for ppilot only so fpilot keeps its own combat damage system
// untouched.
#ifndef __FPILOT__

// Failure bits in failure_bits (layout matches damage.h so flight.cc hooks stay
// identical).
static const uint8_t kFailEngine = 0x01;    // max throttle halved
static const uint8_t kFailFuel = 0x02;      // fuel burns at 2x throttle
static const uint8_t kFailOil = 0x04;       // engine seizes after 35 s
static const uint8_t kFailGearStuck = 0x08; // gear forced down & flaps/gear locked
static const uint8_t kFailRadio = 0x10;     // nav lamps dark (compass/map only)
static const uint8_t kFailSeized = 0x20;    // oil leak finished: throttle max = 0

// Clock seconds from oil leak onset until engine seizure.
static const uint8_t kFailOilSeconds = 35;

extern uint8_t failure_bits;

// Resets active failures and arms any scripted failure for mission_idx.
void failure_reset(uint8_t mission_idx);

// Checks timer_seconds for scheduled/random onset and ticks the oil-leak
// countdown. Call once per model step after timer_step().
void failure_step(void);

// Immediately applies a failure bit (also used by host tests).
void failure_trigger(uint8_t bit);

// Short debrief label for the active failure, or nullptr if none occurred.
const char *failure_name(void);

inline bool failure_radio_out(void) { return (failure_bits & kFailRadio) != 0; }

#pragma compile("failure.cc")

#else

inline void failure_reset(uint8_t mission_idx) { (void)mission_idx; }
inline void failure_step(void) {}
inline bool failure_radio_out(void) { return false; }

#endif

#endif
