#include "career.h"

#ifndef __FPILOT__

#include <string.h>

#include "failure.h"
#include "flight.h"
#include "timer.h"

#ifdef __OSCAR64__
#include "gfx.h"
#include "keys.h"
#include "mem.h"
#include "print.h"
#include "screen.h"
#endif

// Cold completion scoring, code encode/decode, and logbook UI: never in the
// per-frame render path, so outline for size.
#pragma optimize(push, 0, size, outline)

#pragma bss(bss2)
uint16_t career_best_time[kMissionCount];
uint8_t career_last_medal;
bool career_promoted;
#pragma bss(bss)

// Rank thresholds in total wings (0..3 per mission, max 75 across 25 missions).
static const uint8_t kRankWings[kCareerRankCount] = {0, 6, 18, 36, 54};
// Bonus mission unlock headroom granted by rank on top of (3 + completed).
static const uint8_t kRankBonusOpen[kCareerRankCount] = {0, 2, 4, 25, 25};

static const char *const kRankNames[kCareerRankCount] = {
    "STUDENT", "PRIVATE", "COMMERCIAL", "BUSH PILOT", "CAPTAIN",
};

// Mod-26 cascade salts for the 4-letter A-Z logbook code.
static const uint8_t kCodeSalt[kCareerCodeChars] = {7, 19, 11, 23};

uint8_t career_total_wings(void) {
  uint8_t total = 0;
  for (uint8_t i = 0; i < kMissionCount; ++i) {
    uint8_t m = mission_completed[i];
    if (m > kMissionMedalGold) {
      m = kMissionMedalGold;
    }
    total = (uint8_t)(total + m);
  }
  return total;
}

uint8_t career_rank(void) {
  uint8_t wings = career_total_wings();
  uint8_t r = 0;
  for (uint8_t i = 1; i < kCareerRankCount; ++i) {
    if (wings >= kRankWings[i]) {
      r = i;
    }
  }
  return r;
}

const char *career_rank_name(uint8_t rank) {
  if (rank >= kCareerRankCount) {
    rank = (uint8_t)(kCareerRankCount - 1);
  }
  return kRankNames[rank];
}

uint8_t career_open_missions(void) {
  uint8_t done = 0;
  for (uint8_t i = 0; i < kMissionCount; ++i) {
    if (mission_completed[i] != 0) {
      ++done;
    }
  }
  uint8_t r = career_rank();
  uint8_t open = (uint8_t)(3 + done + kRankBonusOpen[r]);
  return open > kMissionCount ? kMissionCount : open;
}

void career_flight_reset(void) {
  career_last_medal = 0;
  career_promoted = false;
}

// Missions with demanding landing conditions accept a FIRM/SMOOTH (grade >= 2)
// touchdown for Gold instead of requiring a dead-center GREASER.
static bool _career_tough_landing(uint8_t m) {
  return m == 10 || m == 11 || m == 13 || m == 14 || m == 17 ||
         m == kMissionEngineTrouble || m == kMissionCaptainCheck;
}

void career_on_complete(void) {
  uint8_t m = flight_active_mission_idx;
  if (m >= kMissionCount) {
    return;
  }

  uint8_t last_wp = (uint8_t)(kMissionWpEnd[m] - 1);
  bool needs_land = (kMissionWpConstraint[last_wp] == WP_LANDED);
  uint16_t par = (uint16_t)((uint16_t)kMissionParSec4[m] << 2);

  bool time_gold;
  bool time_silver;
  if (m == kMissionAirMail) {
    time_gold = flight_schedule_ok;
    time_silver = timer_seconds <= (uint16_t)(par + 40);
  } else {
    time_gold = timer_seconds <= par;
    time_silver = timer_seconds <= (uint16_t)(par + 60);
  }

  bool land_gold = true;
  bool land_silver = true;
  if (needs_land) {
    uint8_t need = _career_tough_landing(m) ? 2 : 3;
    land_gold = flight_landing_grade >= need;
    land_silver = flight_landing_grade >= 2;
  }

  // At least ~10% of a full tank left for Gold, except on fuel/dead-engine
  // missions (10 Fuel Challenge, 15 Deadstick, 22 Engine Trouble).
  bool fuel_gold = true;
  if (m != 9 && m != 14 && m != kMissionEngineTrouble) {
    fuel_gold = flight_finish_fuel >= 0x3500;
  }

  uint8_t medal = kMissionMedalBronze;
  if (land_gold && time_gold && fuel_gold) {
    medal = kMissionMedalGold;
  } else if ((land_silver && time_silver) || land_gold || time_gold) {
    medal = kMissionMedalSilver;
  }

  uint8_t prev_rank = career_rank();
  career_last_medal = medal;
  if (medal > mission_completed[m]) {
    mission_completed[m] = medal;
  }
  career_promoted = career_rank() > prev_rank;

  if (timer_seconds != 0 &&
      (career_best_time[m] == 0 || timer_seconds < career_best_time[m])) {
    career_best_time[m] = timer_seconds;
  }
}

static uint8_t _mod26(uint8_t v) {
  while (v >= 26) {
    v = (uint8_t)(v - 26);
  }
  return v;
}

static uint8_t _add26(uint8_t a, uint8_t b) {
  uint8_t s = (uint8_t)(a + b);
  return s >= 26 ? (uint8_t)(s - 26) : s;
}

static uint8_t _sub26(uint8_t a, uint8_t b) {
  return a >= b ? (uint8_t)(a - b) : (uint8_t)(a + 26 - b);
}

// Dual checksum over (p0 = done 0..25, p1 = wings/3 0..25, p2 = w_mod3 + 3*chk1):
// chk2 uses weights (2, 5, 2) mod 26 so every single-letter typo after the
// cascade changes (chk2 - p3) by +-3*Delta or -Delta (all coprime to 26),
// guaranteeing 100% single-letter typo detection.
static uint8_t _code_chk1(uint8_t p0, uint8_t p1, uint8_t w_mod3) {
  return (uint8_t)((p0 ^ (uint8_t)(p1 << 1) ^ (uint8_t)(w_mod3 + 5)) & 7);
}

static uint8_t _code_chk2(uint8_t p0, uint8_t p1, uint8_t p2) {
  // Max sum: 2*25 + 5*25 + 2*23 + 13 = 234 (fits in uint8_t).
  uint8_t s = (uint8_t)((uint8_t)(p0 << 1) + (uint8_t)((uint8_t)(p1 << 2) + p1) +
                        (uint8_t)(p2 << 1) + 13);
  return _mod26(s);
}

void career_encode(char *out) {
  uint8_t done = 0;
  for (uint8_t i = 0; i < kMissionCount; ++i) {
    if (mission_completed[i] != 0) {
      ++done;
    }
  }
  uint8_t wings = career_total_wings();
  uint8_t w_div3 = 0;
  while (wings >= 3) {
    wings = (uint8_t)(wings - 3);
    ++w_div3;
  }
  uint8_t w_mod3 = wings;
  uint8_t chk1 = _code_chk1(done, w_div3, w_mod3);
  uint8_t p[4];
  p[0] = done;
  p[1] = w_div3;
  p[2] = (uint8_t)(w_mod3 + chk1 + (uint8_t)(chk1 << 1));
  p[3] = _code_chk2(p[0], p[1], p[2]);

  uint8_t prev = 0;
  for (uint8_t i = 0; i < kCareerCodeChars; ++i) {
    uint8_t c = _add26(p[i], _add26(prev, kCodeSalt[i]));
    out[i] = (char)('A' + c);
    prev = c;
  }
  out[kCareerCodeChars] = 0;
}

bool career_decode(const char *code) {
  uint8_t c[4];
  uint8_t n = 0;
  while (*code != 0) {
    char ch = *code++;
    if (ch == ' ' || ch == '-') {
      continue;
    }
    if (ch >= 'a' && ch <= 'z') {
      ch = (char)(ch - 'a' + 'A');
    }
    if (ch < 'A' || ch > 'Z' || n >= kCareerCodeChars) {
      return false;
    }
    c[n++] = (uint8_t)(ch - 'A');
  }
  if (n != kCareerCodeChars) {
    return false;
  }

  uint8_t p[4];
  uint8_t prev = 0;
  for (uint8_t i = 0; i < kCareerCodeChars; ++i) {
    p[i] = _sub26(c[i], _add26(prev, kCodeSalt[i]));
    prev = c[i];
  }

  if (p[0] > kMissionCount || p[2] >= 24) {
    return false;
  }
  if (p[3] != _code_chk2(p[0], p[1], p[2])) {
    return false;
  }

  uint8_t chk1 = 0;
  uint8_t w_mod3 = p[2];
  while (w_mod3 >= 3) {
    w_mod3 = (uint8_t)(w_mod3 - 3);
    ++chk1;
  }
  if (chk1 != _code_chk1(p[0], p[1], w_mod3)) {
    return false;
  }

  uint8_t done = p[0];
  uint8_t wings = (uint8_t)(p[1] + (uint8_t)(p[1] << 1) + w_mod3);
  uint8_t max_wings = (uint8_t)(done + (uint8_t)(done << 1));
  if (wings < done || wings > max_wings) {
    return false;
  }

  for (uint8_t i = 0; i < kMissionCount; ++i) {
    mission_completed[i] = i < done ? kMissionMedalBronze : 0;
  }
  uint8_t rem = (uint8_t)(wings - done);
  for (uint8_t pass = 0; pass < 2 && rem != 0; ++pass) {
    for (uint8_t i = 0; i < done && rem != 0; ++i) {
      ++mission_completed[i];
      --rem;
    }
  }
  return true;
}

#ifdef __OSCAR64__

static const uint8_t kCodeScan[26] = {
    KSCAN_A, KSCAN_B, KSCAN_C, KSCAN_D, KSCAN_E, KSCAN_F, KSCAN_G,
    KSCAN_H, KSCAN_I, KSCAN_J, KSCAN_K, KSCAN_L, KSCAN_M, KSCAN_N,
    KSCAN_O, KSCAN_P, KSCAN_Q, KSCAN_R, KSCAN_S, KSCAN_T, KSCAN_U,
    KSCAN_V, KSCAN_W, KSCAN_X, KSCAN_Y, KSCAN_Z,
};

static void _career_print_2d(uint8_t *dst, uint8_t v) {
  uint8_t tens = 0;
  while (v >= 10) {
    v = (uint8_t)(v - 10);
    ++tens;
  }
  if (tens != 0) {
    dst[0] = (uint8_t)('0' + tens);
  } else {
    dst[0] = ' ';
  }
  dst[1] = (uint8_t)('0' + v);
}

static void _career_draw_entry(const char *buf, uint8_t len) {
  uint8_t *row = mem_screen_row_ptrs[16] + 18;
  for (uint8_t i = 0; i < kCareerCodeChars; ++i) {
    row[i] = i < len ? (uint8_t)buf[i] : (uint8_t)'.';
  }
}

static void _career_draw_summary(void) {
  memset(mem_screen_row_ptrs[3], ' ', 4 * kScreenWidth);

  uint8_t done = 0, gold = 0, silver = 0, bronze = 0;
  for (uint8_t i = 0; i < kMissionCount; ++i) {
    uint8_t m = mission_completed[i];
    if (m != 0) {
      ++done;
      if (m >= kMissionMedalGold) {
        ++gold;
      } else if (m == kMissionMedalSilver) {
        ++silver;
      } else {
        ++bronze;
      }
    }
  }

  print_lines(3, 2, "RANK");
  const char *rname = career_rank_name(career_rank());
  print_lines(3, (uint8_t)(38 - (uint8_t)strlen(rname)), rname);

  print_lines(4, 2, "MISSIONS");
  _career_print_2d(mem_screen_row_ptrs[4] + 30, done);
  print_lines(4, 33, "OF");
  _career_print_2d(mem_screen_row_ptrs[4] + 36, kMissionCount);

  print_lines(5, 2, "WINGS");
  _career_print_2d(mem_screen_row_ptrs[5] + 30, career_total_wings());
  print_lines(5, 33, "OF");
  _career_print_2d(mem_screen_row_ptrs[5] + 36, (uint8_t)(3 * kMissionCount));

  print_lines(6, 2, "GOLD / SILVER / BRONZE");
  _career_print_2d(mem_screen_row_ptrs[6] + 28, gold);
  mem_screen_row_ptrs[6][31] = '/';
  _career_print_2d(mem_screen_row_ptrs[6] + 32, silver);
  mem_screen_row_ptrs[6][35] = '/';
  _career_print_2d(mem_screen_row_ptrs[6] + 36, bronze);

  char code[kCareerCodeBufLen];
  career_encode(code);
  print_lines(11, 18, code);
}

static void _career_status(const char *msg) {
  memset(mem_screen_row_ptrs[19], ' ', kScreenWidth);
  if (msg != nullptr) {
    uint8_t len = (uint8_t)strlen(msg);
    print_lines(19, (uint8_t)((40 - len) >> 1), msg);
  }
}

void career_run(void) {
  screen_begin_text_page();
  print_lines(0, 13, "PILOT LOGBOOK");
  print_lines(9, 11, "YOUR LOGBOOK CODE:");
  print_lines(14, 9, "ENTER CODE TO RESTORE:");
  print_lines(22, 5, "TYPE CODE + RETURN  DEL:ERASE");
  print_lines(23, 6, "SPACE / STOP / FIRE FOR MENU");

  char input[kCareerCodeChars + 1];
  uint8_t len = 0;
  input[0] = 0;

  _career_draw_summary();
  _career_draw_entry(input, len);

  keys_wait_release(KSCAN_C);

  uint8_t prev_alpha[4] = {0, 0, 0, 0};
  uint8_t prev_ctrl = 0;
  static const uint8_t kCtrlKeys[4] = {KSCAN_DEL, KSCAN_RETURN, KSCAN_SPACE,
                                       KSCAN_STOP};

  while (1) {
    keys_poll();
    if (joy2_state & kJoyFire) {
      break;
    }

    uint8_t ctrl = keys_edges(keys_scan(kCtrlKeys, 4), &prev_ctrl);
    if (ctrl & (0x04 | 0x08)) {
      break;
    }
    if ((ctrl & 0x01) && len > 0) {
      --len;
      input[len] = 0;
      _career_draw_entry(input, len);
      _career_status(nullptr);
    }
    if (ctrl & 0x02) {
      if (len == 0) {
        break;
      }
      if (len < kCareerCodeChars) {
        _career_status("NEED 4 LETTERS");
      } else if (career_decode(input)) {
        len = 0;
        input[0] = 0;
        _career_draw_summary();
        _career_draw_entry(input, len);
        _career_status("LOGBOOK RESTORED!");
      } else {
        _career_status("INVALID CODE");
      }
    }

    for (uint8_t i = 0; i < 26; ++i) {
      uint8_t byte_idx = (uint8_t)(i >> 3);
      uint8_t bit = (uint8_t)(1 << (i & 7));
      bool down = keys_pressed((enum KeyScanCode)kCodeScan[i]);
      bool was = (prev_alpha[byte_idx] & bit) != 0;
      if (down) {
        prev_alpha[byte_idx] |= bit;
        if (!was && len < kCareerCodeChars) {
          input[len++] = (char)('A' + i);
          input[len] = 0;
          _career_draw_entry(input, len);
          _career_status(nullptr);
        }
      } else {
        prev_alpha[byte_idx] &= (uint8_t)~bit;
      }
    }

    screen_notice_frame();
  }

  while (keys_scan(kCtrlKeys, 4) || (joy2_state & kJoyFire)) {
    keys_poll();
  }
}

#endif // __OSCAR64__

#pragma optimize(pop)

#endif
