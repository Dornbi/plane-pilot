#ifndef CAREER_H
#define CAREER_H

#include <stdint.h>

#include "bool.h"
#include "mission.h"

// Pilot career ranks, medals, best times, and base-32 logbook code for ppilot
// (docs/ideas.md #12 and #14). Compiled for ppilot only so fpilot keeps its
// RAM budget untouched.
#ifndef __FPILOT__

static const uint8_t kCareerRankCount = 5;
// 4-letter A-Z logbook code ("XXXX\0"): encodes completed mission count
// (0..25), total wings (0..75), and an ~8-bit dual checksum.
static const uint8_t kCareerCodeChars = 4;
static const uint8_t kCareerCodeBufLen = 5;

// Fastest completed flight time per mission in seconds (0 = none yet).
extern uint16_t career_best_time[kMissionCount];

// Medal earned on the most recent completed flight (0..3) and whether that
// completion promoted the pilot to a new rank.
extern uint8_t career_last_medal;
extern bool career_promoted;

// Sum of medals (0..3 each) across all missions (max 3 * kMissionCount).
uint8_t career_total_wings(void);

// Current pilot rank index (0..kCareerRankCount-1).
uint8_t career_rank(void);

// Uppercase rank title for rank 0..kCareerRankCount-1.
const char *career_rank_name(uint8_t rank);

// Number of missions currently unlocked in the menu (before Ctrl-M override).
uint8_t career_open_missions(void);

// Resets per-flight debrief medal state at mission start.
void career_flight_reset(void);

// Evaluates landing quality, par/schedule time, and fuel on mission completion;
// updates mission_completed[], career_best_time[], career_last_medal, and
// career_promoted.
void career_on_complete(void);

// Encodes completed count and total wings into out[0..4] ("XXXX").
void career_encode(char *out);

// Decodes a 4-letter A-Z code (ignoring spaces/hyphens, case-insensitive) into
// mission_completed[]. Returns true on valid checksum.
bool career_decode(const char *code);

// Interactive Career Logbook & Code entry screen (opened from menu with C).
void career_run(void);

#pragma compile("career.cc")

#endif

#endif
