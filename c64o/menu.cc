#include "menu.h"

#include <string.h>

#include "color.h"
#ifndef __FPILOT__
#include "career.h"
#endif
#include "gfx.h"
#include "help.h"
#include "keys.h"
#include "mem.h"
#include "mission.h"
#include "music.h"
#include "print.h"
#include "screen.h"
#include "title.h"
#include "vic.h"

// The routines below only run on screen transitions (menu, help, map) or at
// startup, never inside the per-frame simulation loop, so the outliner's
// size-for-a-JSR trade costs nothing that matters here. It stays off
// globally so the renderer and the raster IRQ handlers keep their
// straight-line code.
#pragma optimize(push, 0, size, outline)

static const uint8_t kMissionRowStep = 4;

static const uint8_t kMissionRowStart = 6;
static const uint8_t kVisibleMissions = 4;

// The missions open from the start; each one completed (any check mark,
// mission.h) opens the next. The rest are listed, greyed out, and the cursor
// goes over them, but they cannot be flown. Screenshot builds
// (tools/make_shots.sh) have them all open, to reach any mission, and so does
// Ctrl-M in the menu, for development, until the machine is reset.
static const uint8_t kMenuOpenAtStart = 3;
#ifdef __MAX_RAM__
#pragma bss(bss2)
#endif
static uint8_t _menu_open;
static bool _menu_all_open;
static uint8_t _menu_prev_toggles;
#ifdef __MAX_RAM__
#pragma bss(bss)
#endif

static void _menu_count_open(void) {
#ifdef __SHOT__
  _menu_open = kMissionCount;
#elif !defined(__FPILOT__)
  _menu_open = _menu_all_open ? kMissionCount : career_open_missions();
#else
  uint8_t n = _menu_all_open ? kMissionCount : kMenuOpenAtStart;
  for (uint8_t i = 0; i < kMissionCount; ++i) {
    if (mission_completed[i]) {
      ++n;
    }
  }
  _menu_open = n < kMissionCount ? n : kMissionCount;
#endif
}

// Greying out, by raster: the text of these pages is $D021 showing through
// the font (screen_begin_text_page()), so a band of the screen in grey is a
// change of $D021 at its top. One band a visible mission, from the blank row
// above it, and a last one back to white from the blank row below the list,
// which also covers the top of the next frame. The menu's loop makes the
// changes itself, waiting for each line after the frame's work: in the
// middle of a blank row, so a line or two late never shows.
static const uint8_t kMenuBands = kVisibleMissions + 1;
static const uint8_t kMenuBandLine[kMenuBands] = {
    kRasterScreenYStart + (kMissionRowStart - 1) * 8 + 4,
    kRasterScreenYStart + (kMissionRowStart - 1 + kMissionRowStep) * 8 + 4,
    kRasterScreenYStart + (kMissionRowStart - 1 + 2 * kMissionRowStep) * 8 + 4,
    kRasterScreenYStart + (kMissionRowStart - 1 + 3 * kMissionRowStep) * 8 + 4,
    kRasterScreenYStart + (kMissionRowStart - 1 + 4 * kMissionRowStep) * 8 + 4,
};
static uint8_t _menu_band_color[kMenuBands] = {
    kColorWhite, kColorWhite, kColorWhite, kColorWhite, kColorWhite,
};

// After the frame's work, before screen_notice_frame()'s wait for its end.
// At least the line rather than the line: work that ran late changes the
// colour late instead of waiting a frame for it.
static void _menu_bands(void) {
  for (uint8_t b = 0; b < kMenuBands; ++b) {
    const uint8_t line = kMenuBandLine[b];
    while (vic.raster < line) {
    }
    vic.color_back = _menu_band_color[b];
  }
}

// Feedback after a V press, bottom right, on the same row as the help prompt
// and in the same cell the help screen uses. Transient rather than a permanent
// readout: it is a message, the way the flight loop's is, and a HUD element
// that never changes stops being read after the first look.
//
// Prints nothing at all in a build without sound - sound_volume_label()
// returns null there.
static void _menu_render_items(uint8_t scroll_offset) {
  memset(mem_screen_row_ptrs[4], ' ', kScreenWidth * 19);

  uint8_t row = kMissionRowStart;
  uint8_t visible_count = kMissionCount - scroll_offset;
  if (visible_count > kVisibleMissions) {
    visible_count = kVisibleMissions;
  }

  for (uint8_t v = 0; v < visible_count; ++v) {
    uint8_t i = scroll_offset + v;
    _menu_band_color[v] = i < _menu_open ? kColorWhite : kColorMedGray;
    print_lines(row, 2, kMissionTitles[i]);
    print_lines(row + 1, 4, kMissionDesc[i]);
    // A check mark a level of completion (mission.h), right-aligned:
    // ppilot shows 1/2/3 checkmarks for Bronze/Silver/Gold; fpilot shows 1/2.
    uint8_t done = mission_completed[i];
    mem_screen_row_ptrs[row][38] = done ? '@' : '.';
#ifdef __FPILOT__
    if (kMissionCompleted >= 2 && done >= 2) {
      mem_screen_row_ptrs[row][37] = '@';
    }
#else
    if (done >= 2) {
      mem_screen_row_ptrs[row][37] = '@';
    }
    if (done >= 3) {
      mem_screen_row_ptrs[row][36] = '@';
    }
#endif
    row += kMissionRowStep;
  }

  if (scroll_offset > 0) {
    mem_screen_row_ptrs[4][38] = '(';
  }
  if (scroll_offset + kVisibleMissions < kMissionCount) {
    mem_screen_row_ptrs[22][38] = ')';
  }
}

static __noinline void _menu_draw_mission_cursor(uint8_t selected_mission,
                                                 uint8_t scroll_offset,
                                                 bool draw) {
  uint8_t visible_slot = selected_mission - scroll_offset;
  mem_screen_row_ptrs[kMissionRowStart + visible_slot * kMissionRowStep][0] =
      draw ? '>' : ' ';
}

static void _menu_enter(uint8_t selected_mission, uint8_t scroll_offset) {
  screen_begin_text_page();
  _menu_count_open();

#ifdef __FPILOT__
  print_lines(0, 13, "FIGHTER PILOT");
#else
  print_lines(0, 14, "PLANE PILOT");
  print_lines(2, 2, "RANK:");
  print_lines(2, 8, career_rank_name(career_rank()));
  {
    uint8_t w = career_total_wings();
    uint8_t tens = 0;
    while (w >= 10) {
      w = (uint8_t)(w - 10);
      ++tens;
    }
    print_lines(2, 26, "WINGS:");
    mem_screen_row_ptrs[2][33] = tens ? (uint8_t)('0' + tens) : ' ';
    mem_screen_row_ptrs[2][34] = (uint8_t)('0' + w);
    print_lines(2, 35, "/75");
  }
#endif
#ifdef __FPILOT__
  print_lines(3, 12, "SELECT MISSION:");
#endif

  _menu_render_items(scroll_offset);
  _menu_draw_mission_cursor(selected_mission, scroll_offset, true);

#ifdef __FPILOT__
  print_lines(23, 11, "PRESS H FOR HELP");
#else
  print_lines(23, 7, "H:HELP     C:LOGBOOK CODE");
#endif
  // No volume readout in the initial paint. It is a notice now, not a status
  // line: it appears when V is pressed and clears itself three seconds later.

  // Last, and after the page is painted rather than before: the first thing
  // screen_begin_text_page() above does is clear $D015, so anything armed
  // ahead of it would be switched off again. This is also what re-arms the
  // flyby on the way back from the help screen, which paints over the same
  // page and disables the sprites doing it.
  title_arm();
}

static const uint8_t kMenuKeys[] = {
    KSCAN_I, KSCAN_K, KSCAN_SPACE, KSCAN_RETURN, KSCAN_H,
#ifdef __ENABLE_SOUND__
    KSCAN_V,
#endif
#ifndef __FPILOT__
    KSCAN_C,
#endif
};
static const uint8_t kMenuKeyCount = sizeof(kMenuKeys);

uint8_t menu_run() {
  uint8_t selected_mission = 0;
  uint8_t scroll_offset = 0;

  _menu_enter(selected_mission, scroll_offset);

  // The menu owns the SID from here. _enter_menu() reached
  // gfx_stop_raster_irqs() a moment ago, which silenced the flight driver and
  // masked interrupts, so this is the point where nothing else can be writing
  // $D400. See ../docs/music.md section 3.
  music_start();

  static const uint8_t kMenuKeyI = 0x01;
  static const uint8_t kMenuKeyK = 0x02;
  static const uint8_t kMenuKeySpace = 0x04;
  static const uint8_t kMenuKeyReturn = 0x08;
  static const uint8_t kMenuKeyH = 0x10;
#ifdef __ENABLE_SOUND__
  static const uint8_t kMenuKeyV = 0x20;
  static const uint8_t kMenuKeyC = 0x40;
#else
  static const uint8_t kMenuKeyV = 0x00;
  static const uint8_t kMenuKeyC = 0x20;
#endif
  _menu_prev_toggles = 0;

  while (1) {
    // First in the iteration, so that it runs while the raster is still in the
    // top border - the sprite registers are written straight from the main
    // line here and there is no raster interrupt to hide the writes behind.
    // See title.h.
    title_tick();

    keys_poll();

    uint8_t menu_down = keys_scan(kMenuKeys, kMenuKeyCount);
    if (joy2_state & kJoyUp) {
      menu_down |= kMenuKeyI;
    }
    if (joy2_state & kJoyDown) {
      menu_down |= kMenuKeyK;
    }
    if (joy2_state & kJoyFire) {
      menu_down |= kMenuKeySpace;
    }
    const uint8_t menu_edges = keys_edges(menu_down, &_menu_prev_toggles);

    if (menu_edges & (kMenuKeyI | kMenuKeyK)) {
      _menu_draw_mission_cursor(selected_mission, scroll_offset, false);
      uint8_t old_scroll = scroll_offset;

      if (menu_edges & kMenuKeyI) {
        selected_mission = (selected_mission > 0) ? (selected_mission - 1)
                                                  : (kMissionCount - 1);
      }
      if (menu_edges & kMenuKeyK) {
        selected_mission = (selected_mission < kMissionCount - 1)
                               ? (selected_mission + 1)
                               : 0;
      }
      if (selected_mission < scroll_offset) {
        scroll_offset = selected_mission;
      } else if (selected_mission >= scroll_offset + kVisibleMissions) {
        scroll_offset = selected_mission - kVisibleMissions + 1;
      }

      if (scroll_offset != old_scroll) {
        _menu_render_items(scroll_offset);
      }
      _menu_draw_mission_cursor(selected_mission, scroll_offset, true);
    }

    if ((menu_edges & (kMenuKeySpace | kMenuKeyReturn)) &&
        selected_mission < _menu_open) {
      // Release the SID before the mission starts. The hard cut is deliberate:
      // the tune ending is how the player knows the menu is over.
      music_stop();
      return selected_mission;
    }
    if (menu_edges & kMenuKeyH) {
      // Not bracketed by stop/start. help_run() has its own vsync loop and
      // ticks whatever is already playing, so the tune carries across.
      help_run();
      _menu_enter(selected_mission, scroll_offset);
    }
    if (menu_edges & kMenuKeyV) {
      // music_tick() reads sound_volume every frame and composes it with the
      // tune's per-bar ramp, so this is audible on the next tick without any
      // notification path of its own.
      screen_notice_volume();
    }
#ifndef __FPILOT__
    if (menu_edges & kMenuKeyC) {
      career_run();
      _menu_enter(selected_mission, scroll_offset);
    }
#endif

    // Ctrl-M: every mission open (development).
    if (!_menu_all_open && key_pressed(KSCAN_CONTROL) && key_pressed(KSCAN_M)) {
      _menu_all_open = true;
      _menu_count_open();
      _menu_render_items(scroll_offset);
      _menu_draw_mission_cursor(selected_mission, scroll_offset, true);
    }

    _menu_bands();
    screen_notice_frame();
  }
}

#pragma optimize(pop)
