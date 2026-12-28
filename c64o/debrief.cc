#include "debrief.h"

#include "flight.h"
#include "gfx.h"
#include "keys.h"
#include "mem.h"
#include "mission.h"
#include "print.h"
#include "screen.h"
#ifdef __FPILOT__
#include "damage.h"
#include "gun.h"
#include "opponent.h"
#else
#include "career.h"
#include "failure.h"
#include "timer.h"
#endif

#include <string.h>

// A screen transition, never per frame: the outliner's trade is free here.
#pragma optimize(push, 0, size, outline)

static const uint8_t kDebriefCol = 2;
// The answers' right edge, one past their last column: words and numbers
// alike end against it, as the labels start kDebriefCol in from the left.
static const uint8_t kDebriefRight = 40 - kDebriefCol;

static const uint8_t kDebriefRowTitle = 2;
static const uint8_t kDebriefRowGoals = 5;

// Prints text either centered on the 40-column screen or right-aligned to
// kDebriefRight on `row`.
static __noinline void _debrief_align(uint8_t row, const char *text,
                                      bool center) {
  const uint8_t len = (uint8_t)strlen(text);
  print_lines(row, center ? (uint8_t)((40 - len) >> 1)
                          : (uint8_t)(kDebriefRight - len),
              text);
}

static __noinline void _debrief_wait_release(void) {
  do {
    keys_poll();
  } while (key_pressed(KSCAN_Q) || (joy2_state & kJoyFire));
}

// Q or Port 2 Fire leaves the debrief: wait for release before and after.
static __noinline void _debrief_wait(void) {
  _debrief_wait_release();
  do {
    gfx_wait_vsync();
    keys_poll();
  } while (!key_pressed(KSCAN_Q) && !(joy2_state & kJoyFire));
  _debrief_wait_release();
}

#ifdef __FPILOT__

static const uint8_t kDebriefRowAircraft = kDebriefRowGoals + 1;
static const uint8_t kDebriefRowTallies = kDebriefRowGoals + 3;
static const uint8_t kDebriefRowDown = kDebriefRowTallies + kGunTallies;
static const uint8_t kDebriefRowAccuracy = kDebriefRowDown + 1;
static const uint8_t kDebriefRowRating = kDebriefRowAccuracy + 2;

// A plane, one per enemy shot down: '*' in the font (generate_gfx_chars.py),
// which nothing else prints. A mission sends at most three pairs, so six of
// them end well clear of the label.
static const uint8_t kDebriefPlane = '*';

// The whole page but the answers, from row 0 at kDebriefCol: a '\t' pads to
// column 11. Keep the rows above in step with its lines.
// clang-format off
static const char kDebriefText[] =
    "\t MISSION DEBRIEF\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "GOALS\n"
    "YOUR AIRCRAFT\n"
    "\n"
    "ROUNDS FIRED\n"
    "ROUNDS ON TARGET\n"
    "ENEMIES SHOT DOWN\n"
    "ACCURACY\n"
    "\n"
    "RATING\n"
    "\n"
    "\n"
    "\tQ / FIRE FOR MENU";
// clang-format on

// The answers. First by flight_current_wp, how far the goals were got: not
// met, met, and then home as well - the mission completed (flight.cc).
// Then from kDebriefAircraft by _debrief_aircraft(), and from kDebriefRating
// by _debrief_rating().
static const uint8_t kDebriefAircraft = 3;
static const uint8_t kDebriefRating = 9;
static const char *const kDebriefAnswers[] = {
    "NOT COMPLETED",
    "COMPLETED",
    "COMPLETED, LANDED",
    "UNDAMAGED",     // no hits
    "A FEW HOLES",   // within the armour, nothing broken
    "DAMAGED",       // one or two failures
    "BADLY DAMAGED", // three or four
    "SWISS CHEESE",  // shot down
    "WRECKED",       // crashed any other way
    "ACE",           // completed + landed, undamaged, >=25% or unarmed
    "VETERAN",       // completed + landed, at most armour hits
    "SURVIVOR",      // completed + landed with failures
    "PASS",          // goals completed, did not land
    "INCOMPLETE",    // returned early without goals
    "FAILED",        // crashed or shot down
};

// The player's aircraft, as an index into kDebriefAnswers past
// kDebriefAircraft: from the hits it took (damage.h) - the armour's, then a
// failure a hit, then shot down - or a crash.
static uint8_t _debrief_aircraft(void) {
  if (flight_status == FLIGHT_CRASH_SHOT_DOWN || damage_down()) {
    return 4;
  }
  if (flight_crashed()) {
    return 5;
  }
  const uint8_t h = gun_player_hits;
  if (h == 0) {
    return 0;
  }
  if (h <= damage_armour) {
    return 1;
  }
  return (uint8_t)(h - damage_armour) <= 2 ? 2 : 3;
}

// Reads the four significant digits of a tally (the fifth is always 0, since
// rounds are counted in tens). Shifts and adds only - no multiply runtime.
static __noinline uint16_t _debrief_tally_val(uint8_t base) {
  uint16_t v = 0;
  for (uint8_t j = 0; j < kGunTallyDigits - 1; ++j) {
    v = (uint16_t)(v + (uint16_t)(v << 2));
    v = (uint16_t)((uint16_t)(v << 1) + gun_tally[base + j]);
  }
  return v;
}

void debrief_run(void) {
  screen_begin_text_page();

  const uint8_t aircraft = _debrief_aircraft();
  print_lines(0, kDebriefCol, kDebriefText);
  _debrief_align(kDebriefRowTitle, kMissionTitles[flight_active_mission_idx],
                 true);
  _debrief_align(kDebriefRowGoals, kDebriefAnswers[flight_current_wp], false);
  _debrief_align(kDebriefRowAircraft,
                 kDebriefAnswers[kDebriefAircraft + aircraft], false);

  // The tallies, a row each, right-aligned: leading zeros stay blank, but
  // never the last digit.
  uint8_t i = 0;
  for (uint8_t row = kDebriefRowTallies;
       row < kDebriefRowTallies + kGunTallies; ++row) {
    uint8_t *dst = mem_screen_row_ptrs[row] + (kDebriefRight - kGunTallyDigits);
    bool lead = true;
    for (uint8_t j = 0; j < kGunTallyDigits; ++j) {
      const uint8_t v = gun_tally[i++];
      if (v != 0 || j == kGunTallyDigits - 1) {
        lead = false;
      }
      if (!lead) {
        dst[j] = (uint8_t)('0' + v);
      }
    }
  }

  // The aircraft shot down, as that many planes leftwards from the right
  // edge, or a 0 like the tallies' when there are none.
  uint8_t *down = mem_screen_row_ptrs[kDebriefRowDown];
  uint8_t col = kDebriefRight - 1;
  uint8_t n = opponent_shot_down;
  if (n == 0) {
    down[col] = '0';
  } else {
    do {
      down[col--] = kDebriefPlane;
    } while (--n);
  }

  // Hit rate (0..100, or "--" if no shots fired) without linking multiply or
  // divide; counts directly into decimal tens and ones.
  uint16_t fired = _debrief_tally_val(kGunTallyFired);
  uint16_t hits = _debrief_tally_val(kGunTallyHits);
  uint8_t *acc = mem_screen_row_ptrs[kDebriefRowAccuracy] + (kDebriefRight - 3);
  uint8_t pct = 0;
  if (fired == 0) {
    acc[1] = '-';
    acc[2] = '-';
  } else {
    uint16_t num = 0;
    for (uint8_t k = 100; k != 0; --k) {
      num += hits;
    }
    uint8_t tens = 0, ones = 0;
    while (num >= fired) {
      num -= fired;
      ++pct;
      if (++ones == 10) {
        ones = 0;
        ++tens;
      }
    }
    if (tens >= 10) {
      acc[0] = '1';
      tens = 0;
    }
    if (pct >= 10) {
      acc[1] = (uint8_t)('0' + tens);
    }
    acc[2] = (uint8_t)('0' + ones);
  }

  uint8_t rating;
  if (aircraft >= 4) {
    rating = 5; // FAILED
  } else if (flight_current_wp < 2) {
    rating = (uint8_t)(4 - flight_current_wp); // 0 -> INCOMPLETE, 1 -> PASS
  } else if (aircraft == 0 && (fired == 0 || pct >= 25)) {
    rating = 0; // ACE
  } else {
    rating = aircraft <= 1 ? 1 : 2; // VETERAN / SURVIVOR
  }
  _debrief_align(kDebriefRowRating, kDebriefAnswers[kDebriefRating + rating],
                 false);

  _debrief_wait();
}

#else

// The mission's result on row 4, goals on row 5, up to 4 goal rows (7..10),
// then time/landing/fuel/medal/rank/code summary.
static const uint8_t kDebriefRowResult = 4;
static const uint8_t kDebriefRowCount = 5;
static const uint8_t kDebriefRowGoal = 7;
static const uint8_t kDebriefRowTime = 12;
static const uint8_t kDebriefRowBest = 13;
static const uint8_t kDebriefRowLanding = 14;
static const uint8_t kDebriefRowFuel = 15;
static const uint8_t kDebriefRowMedal = 16;
static const uint8_t kDebriefRowRank = 17;
static const uint8_t kDebriefRowExtra = 18;
static const uint8_t kDebriefRowCode = 20;
// Where a time starts: mm:ss ends against kDebriefRight.
static const uint8_t kDebriefTimeCol = kDebriefRight - 5;

// The whole page but the answers, from row 0 at kDebriefCol: a '\t' pads to
// column 11. Keep the rows above in step with its lines.
// clang-format off
static const char kDebriefText[] =
    "\t MISSION DEBRIEF\n"
    "\n"
    "\n"
    "\n"
    "MISSION\n"
    "GOALS\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "FLIGHT TIME\n"
    "BEST TIME\n"
    "LANDING\n"
    "FUEL LEFT\n"
    "MEDAL\n"
    "RANK\n"
    "\n"
    "\n"
    "LOGBOOK CODE\n"
    "\n"
    "\n"
    "\tQ / FIRE FOR MENU";
// clang-format on

// What a goal asks for, by its MissionWaypointConstraint, after "WAYPOINT n"
// where it has a navpoint: a plain one only asks to be reached.
static const char *const kDebriefGoal[] = {
    "",                 // 0 WP_NOTHING
    "LANDED",           // 1 WP_LANDED
    "ABOVE 1000FT",     // 2 WP_MIN_1000FT
    "ABOVE 3000FT",     // 3 WP_MIN_3000FT
    "BELOW 250FT",      // 4 WP_MAX_250FT
    "LOW INVERTED",     // 5 WP_UPSIDE_DOWN
    "",                 // 6 WP_TARGETS_DOWN
    "GATE BELOW 250FT", // 7 WP_GATE
    "TOUCH AND GO",     // 8 WP_TOUCH_AND_GO
};
static_assert(WP_TOUCH_AND_GO == 8, "kDebriefGoal follows the constraints");

static const char *const kDebriefLanding[] = {
    "NONE", "HARD", "FIRM", "GREASER",
};

static const char *const kDebriefMedal[] = {
    "NONE", "BRONZE", "SILVER", "GOLD",
};

static char _debrief_waypoint[] = "WP 1 ";
static const uint8_t kDebriefWaypointDigit = 3;
static char _debrief_count[] = "0 OF 0";

// mm:ss from the clock's digits (timer.h) at kDebriefTimeCol, or --:-- for
// none.
static __noinline void _debrief_time(uint8_t row, const uint8_t *digits) {
  uint8_t *dst = mem_screen_row_ptrs[row] + kDebriefTimeCol;
  for (uint8_t i = 0; i < kTimerDigits; ++i) {
    *dst++ = digits ? (uint8_t)('0' + digits[i]) : '-';
    if (i == 1) {
      *dst++ = ':';
    }
  }
}

// Fuel percentage (0..100) from flight_fuel (full = 0x21FFF = 139,263), using
// fuel >> 8 (0..543) divided by ~5.44 via repeated subtraction of 5/6.
static __noinline uint8_t _debrief_fuel_pct(uint32_t fuel) {
  uint16_t f = (uint16_t)(fuel >> 8);
  if (f >= 540) {
    return 100;
  }
  uint8_t pct = 0;
  // 544 / 100 = 5.44 -> subtract 5 or 6 in an alternating 11/25 rhythm.
  uint8_t frac = 0;
  while (f >= 6 && pct < 99) {
    frac = (uint8_t)(frac + 11);
    uint8_t step = 5;
    if (frac >= 25) {
      frac = (uint8_t)(frac - 25);
      step = 6;
    }
    f = (uint16_t)(f - step);
    ++pct;
  }
  return pct;
}

void debrief_run(void) {
  screen_begin_text_page();

  print_lines(0, kDebriefCol, kDebriefText);
  const uint8_t mission = flight_active_mission_idx;
  _debrief_align(kDebriefRowTitle, kMissionTitles[mission], true);

  const uint8_t begin = kMissionWpBegin[mission];
  uint8_t goals = (uint8_t)(kMissionWpEnd[mission] - begin);
  if (goals > kTimerGoals) {
    goals = kTimerGoals;
  }
  const uint8_t met = flight_current_wp;
  _debrief_count[0] = (char)('0' + met);
  _debrief_count[5] = (char)('0' + goals);
  _debrief_align(kDebriefRowCount, _debrief_count, false);
  _debrief_align(kDebriefRowResult,
                 met >= goals ? "COMPLETED" : "NOT COMPLETED", false);

  // A row a goal: what it asked, schedule status if any, and when it was met.
  for (uint8_t i = 0; i < goals; ++i) {
    const uint8_t row = (uint8_t)(kDebriefRowGoal + i);
    uint8_t col = kDebriefCol;
    const uint8_t nav = flight_waypoint_nav[i];
    if (nav != 0) {
      _debrief_waypoint[kDebriefWaypointDigit] = (char)('0' + nav);
      print_lines(row, col, _debrief_waypoint);
      col += (uint8_t)(sizeof(_debrief_waypoint) - 1);
    }
    print_lines(row, col, kDebriefGoal[kMissionWpConstraint[begin + i]]);
    if (i < met && timer_goal_status[i] != 0) {
      const char *st = timer_goal_status[i] == 1  ? "ON TIME"
                       : timer_goal_status[i] < 0 ? "EARLY"
                                                  : "LATE";
      print_lines(row, 25, st);
    }
    _debrief_time(row, i < met ? timer_goal_digits[i] : nullptr);
  }

  // Flight time & par time on the same row.
  char mmss[6];
  timer_format_mmss(mmss, (uint16_t)kMissionParSec4[mission] << 2);
  print_lines(kDebriefRowTime, 21, "PAR");
  print_lines(kDebriefRowTime, 25, mmss);
  _debrief_time(kDebriefRowTime, timer_digits);

  // Best time recorded in this session.
  if (career_best_time[mission] != 0) {
    timer_format_mmss(mmss, career_best_time[mission]);
    print_lines(kDebriefRowBest, kDebriefTimeCol, mmss);
  } else {
    _debrief_time(kDebriefRowBest, nullptr);
  }

  // Landing quality (or WRECKED if crashed).
  const char *land_str =
      flight_crashed() ? "WRECKED" : kDebriefLanding[flight_landing_grade & 3];
  _debrief_align(kDebriefRowLanding, land_str, false);

  // Fuel left (uses pre-refuel snapshot if mission was completed).
  uint8_t pct =
      _debrief_fuel_pct(met >= goals ? flight_finish_fuel : flight_fuel);
  char fuel_buf[8];
  uint8_t fp = 0;
  if (pct == 100) {
    fuel_buf[fp++] = '1';
    fuel_buf[fp++] = '0';
    fuel_buf[fp++] = '0';
  } else {
    uint8_t tens = 0;
    while (pct >= 10) {
      pct = (uint8_t)(pct - 10);
      ++tens;
    }
    if (tens != 0) {
      fuel_buf[fp++] = (char)('0' + tens);
    }
    fuel_buf[fp++] = (char)('0' + pct);
  }
  fuel_buf[fp++] = ' ';
  fuel_buf[fp++] = 'P';
  fuel_buf[fp++] = 'C';
  fuel_buf[fp++] = 'T';
  fuel_buf[fp] = 0;
  _debrief_align(kDebriefRowFuel, fuel_buf, false);

  // Medal & pilot rank.
  _debrief_align(kDebriefRowMedal, kDebriefMedal[career_last_medal & 3], false);
  _debrief_align(kDebriefRowRank, career_rank_name(career_rank()), false);

  if (career_promoted) {
    _debrief_align(kDebriefRowExtra, "PROMOTED!", true);
  } else {
    const char *fn = failure_name();
    if (fn != nullptr) {
      print_lines(kDebriefRowExtra, kDebriefCol, "EMERGENCY");
      _debrief_align(kDebriefRowExtra, fn, false);
    }
  }

  // Always show current logbook code so progress can be jotted down.
  char code[kCareerCodeBufLen];
  career_encode(code);
  _debrief_align(kDebriefRowCode, code, false);

  _debrief_wait();
}

#endif

#pragma optimize(pop)
