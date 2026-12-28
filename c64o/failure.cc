#include "failure.h"

#ifndef __FPILOT__

#include "flight.h"
#include "mission.h"
#include "msg.h"
#include "timer.h"

#pragma optimize(push, 0, size, outline)

#pragma bss(bss2)
uint8_t failure_bits;

static uint8_t _fail_pending;
static uint16_t _fail_at_sec;
static uint8_t _fail_oil_sec;
static uint16_t _fail_last_sec;
#pragma bss(bss)

static const uint8_t kFailTable[5] = {
    kFailOil, kFailEngine, kFailFuel, kFailGearStuck, kFailRadio,
};

static const char *const kFailMsgs[5] = {
    "OIL LEAK - 35S TO SEIZE",
    "ROUGH ENGINE - HALF POWER",
    "FUEL LEAK",
    "GEAR STUCK DOWN",
    "RADIO FAILURE",
};

static const char *const kFailLabels[6] = {
    "OIL LEAK",
    "ROUGH ENGINE",
    "FUEL LEAK",
    "GEAR STUCK",
    "RADIO OUT",
    "ENGINE SEIZED",
};

void failure_reset(uint8_t mission_idx) {
  failure_bits = 0;
  _fail_pending = 0;
  _fail_at_sec = 0;
  _fail_oil_sec = 0;
  _fail_last_sec = 0;

  if (mission_idx == kMissionEngineTrouble) {
    _fail_pending = kFailOil;
    _fail_at_sec = 20;
  } else if (mission_idx == kMissionRadioOut) {
    _fail_pending = kFailRadio;
    _fail_at_sec = 10;
  }
}

void failure_trigger(uint8_t bit) {
  if ((failure_bits & bit) != 0) {
    return;
  }
  failure_bits |= bit;
  if (bit == kFailOil) {
    _fail_oil_sec = kFailOilSeconds;
  } else if (bit == kFailGearStuck) {
    // Force gear down so the aircraft remains landable despite locked hydraulics.
    flight_gear = 1;
  }
  uint8_t top = (failure_bits & kFailSeized)   ? 0
                : (failure_bits & kFailEngine) ? (uint8_t)(kMaxThrottle / 2)
                                               : kMaxThrottle;
  if (flight_throttle > top) {
    flight_throttle = top;
  }
  for (uint8_t i = 0; i < 5; ++i) {
    if (kFailTable[i] == bit) {
      msg_show(kFailMsgs[i]);
      return;
    }
  }
}

void failure_step(void) {
  if (flight_paused || flight_status != FLIGHT_ONGOING) {
    return;
  }
  if (timer_seconds == _fail_last_sec) {
    return;
  }
  uint16_t delta = (uint16_t)(timer_seconds - _fail_last_sec);
  _fail_last_sec = timer_seconds;

  if (_fail_pending != 0 && timer_seconds >= _fail_at_sec) {
    uint8_t bit = _fail_pending;
    _fail_pending = 0;
    failure_trigger(bit);
  }
  if (_fail_oil_sec != 0) {
    if (delta >= _fail_oil_sec) {
      _fail_oil_sec = 0;
      failure_bits |= kFailSeized;
      flight_throttle = 0;
      msg_show("ENGINE SEIZED");
    } else {
      _fail_oil_sec = (uint8_t)(_fail_oil_sec - (uint8_t)delta);
    }
  }
}

const char *failure_name(void) {
  if (failure_bits & kFailSeized) {
    return kFailLabels[5];
  }
  for (uint8_t i = 0; i < 5; ++i) {
    if (failure_bits & kFailTable[i]) {
      return kFailLabels[i];
    }
  }
  return nullptr;
}

#pragma optimize(pop)

#endif
