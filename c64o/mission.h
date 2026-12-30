#ifndef MISSION_H
#define MISSION_H

#include <stdint.h>

#include "bool.h"
#include "color.h"

enum MissionWaypointConstraint {
  WP_NOTHING = 0,
  WP_LANDED = 1,
  WP_MIN_1000FT = 2,
  WP_MIN_3000FT = 3,
  // 0x008000, which is 250ft on the altitude scale where 1000ft is 0x020000.
  WP_MAX_250FT = 4,
  // Inverted, and low enough for it to be a pass rather than a distant roll:
  // both halves are in flight.cc, next to the altitude they share.
  WP_UPSIDE_DOWN = 5,
  // fpilot: every aircraft the mission sent is down (opponent.cc), anywhere.
  // Its position in the tables is (0, 0) as for any waypoint met anywhere,
  // but it still gets a navpoint: opponent.cc keeps that on the targets.
  WP_TARGETS_DOWN = 6,
  // ppilot: tight low-altitude race gate (+/-8 units, <= 250 ft) and runway
  // touch-and-go (wheels on runway, no need to halt).
  WP_GATE = 7,
  WP_TOUCH_AND_GO = 8,
};

// The mission table is the one thing ppilot and fpilot do not share: the rest
// of this header is the same for both, and so is every reader of it. fpilot is
// ppilot.cc built with -D__FPILOT__ (c64o/Makefile), and its missions live in
// fmission.cc, whose tables have the same names and layout as the ones
// in pmission.cc, ppilot's. Only the counts differ.
#ifdef __FPILOT__
static const uint8_t kMissionWpCount = 2;
#ifdef __FPILOT_EXTENDED__
static const uint8_t kMissionCount = 16;
// Missions with live ground flak bursts (gun.cc):
// 14 FLAK ALLEY over enemy Runway 2, 16 NIGHT RAID over the city.
static const uint8_t kMissionFlakRunway2 = 13;
static const uint8_t kMissionFlakCity = 15;
#else
static const uint8_t kMissionCount = 12;
#endif
#else
static const uint8_t kMissionWpCount = 32;
static const uint8_t kMissionCount = 25;
// Missions with special clock-driven rules (ppilot only).
static const uint8_t kMissionAirRace = 18;      // 19 AIR RACE (split deltas)
static const uint8_t kMissionIslandHopper = 19; // 20 ISLAND HOPPER
static const uint8_t kMissionAirMail = 20;      // 21 AIR MAIL (scheduled)
static const uint8_t kMissionEngineTrouble = 21;// 22 ENGINE TROUBLE (oil leak)
static const uint8_t kMissionDawnRain = 22;     // 23 DAWN RAIN (night->day)
static const uint8_t kMissionRadioOut = 23;     // 24 RADIO OUT (nav failure)
static const uint8_t kMissionCaptainCheck = 24; // 25 CAPTAIN CHECK (4-stage)
#endif
// The missions with a start row of their own: all of them.
static const uint8_t kMissionStarts = kMissionCount;
#ifdef __FPILOT__
// The mission flown with no rounds (gun.cc): 09.
static const uint8_t kMissionUnarmed = 8;
#endif

// Waypoints across all missions.
extern const uint8_t kMissionWpX[kMissionWpCount]; // flight_eye_x = x << 16;
extern const uint8_t
    kMissionWpY[kMissionWpCount]; // flight_eye_y = (y << 16) + 0x8000;
extern const MissionWaypointConstraint kMissionWpConstraint[kMissionWpCount];
extern const uint8_t kWaypointDefault;

extern const char *const kMissionTitles[kMissionCount];
extern const char *const kMissionDesc[kMissionCount];

// Missions.
// flight_eye_x = start_x << 16
extern const uint8_t kMissionStartX[kMissionStarts];
// flight_eye_y = (start_y << 16) + 0x8000;
extern const uint8_t kMissionStartY[kMissionStarts];
// flight_eye_z = start_z << 16
extern const uint8_t kMissionStartZ[kMissionStarts];
#ifdef __FPILOT__
// fpilot has no speed or throttle tables: a mission starting on the ground
// (start_z 0) starts parked, engine at idle, and one in the air at cruise -
// these two (flight_init_from_mission()).
static const uint8_t kMissionCruiseSpeed = 0x88;
static const uint8_t kMissionCruiseThrottle = 0x12;
#else
// flight_speed = start_speed << 4;
extern const uint8_t kMissionStartSpeed[kMissionStarts];
// flight_throttle = start_throttle;
extern const uint8_t kMissionStartThrottle[kMissionStarts];
#endif
// flight_fuel = (start_fuel << 12) - 1;
extern const uint8_t kMissionStartFuel[kMissionCount];
#ifdef __FPILOT__
// The heading, in quarter turns left of north: 0 north, 1 west, 2 south,
// 3 east.
extern const uint8_t kMissionStartTurns[kMissionStarts];
// The cosine of t quarter turns, in its high byte, for t 0 to 6: t turns left
// of north is the unit vector (Cos[t], Cos[t + 3]) << 8, and its left
// (Cos[t + 1], Cos[t]) << 8. The player's start (flight.cc) and the
// opponents' (opponent.cc).
extern const int8_t kMissionQuarterCos[7];
#endif
#ifndef __FPILOT__
// The weather, ppilot's only (docs/missions.md section 4).
//
// How far the wind carries an airborne aircraft each whole step, in 1/32 m:
// x is north and y is west, so a wind from the west blows towards -y. 32 is
// 1 m a step, which at an approach's 0x0600 asks for 9.5 degrees of crab.
extern const int8_t kMissionWindX[kMissionCount];
extern const int8_t kMissionWindY[kMissionCount];
// Nonzero where that wind comes and goes, and throws the aircraft about.
extern const uint8_t kMissionGusts[kMissionCount];
// How many map cells (1,024 m) of ground are drawn each way, 0 for as many as
// the altitude shows. And the cloud base, flight_eye_z >> 12 - 0x20 is
// 1,000 ft - from which up there is nothing to see, 0 for none. Both want
// the fog's colours, kSchemeFog.
extern const uint8_t kMissionFog[kMissionCount];
extern const uint8_t kMissionCeiling[kMissionCount];
// Rain (rain.h): 0 for none, 1 for rain, 2 with lightning and thunder. It
// wants kMissionFog set, if only to 4, as wide as the ground is ever drawn: the
// clouds and the sun, which that leaves out, are in the rain's sprites.
extern const uint8_t kMissionRain[kMissionCount];
// Gold par time per mission in 4-second units (par_seconds = entry << 2).
extern const uint8_t kMissionParSec4[kMissionCount];
// Optional per-waypoint target time in 2-second units (0 = none): used for
// Air Race gate split deltas and Air Mail scheduled arrival windows.
extern const uint8_t kMissionGoalSec2[kMissionWpCount];
#endif

extern const uint8_t kMissionWpBegin[kMissionCount];
extern const uint8_t kMissionWpEnd[kMissionCount];

// How far each mission has been got, the best of every attempt: 0 not at
// all; in ppilot 1 Bronze, 2 Silver, 3 Gold; in fpilot 1 for its goals
// completed (WP_TARGETS_DOWN) and 2 for the mission, the goals and then home.
// The menu shows one check mark a level.
static const uint8_t kMissionGoals = 1;
#ifdef __FPILOT__
static const uint8_t kMissionCompleted = 2;
#else
static const uint8_t kMissionCompleted = 1;
static const uint8_t kMissionMedalBronze = 1;
static const uint8_t kMissionMedalSilver = 2;
static const uint8_t kMissionMedalGold = 3;
#endif
extern uint8_t mission_completed[kMissionCount];

#ifdef __ENABLE_COLOR_SCHEMES__
// Viewport colour schemes (color.h, docs/color_schemes.md), and the one each
// mission flies in: its byte offset into kColorSchemes, so that picking it
// needs no multiply. _start_mission() (sim.cc) copies it into color_scheme.
#ifdef __FPILOT__
static const uint8_t kColorSchemeCount = 3;
extern const ColorScheme kColorSchemes[kColorSchemeCount];
extern const uint8_t kMissionScheme[kMissionCount];
#else
static const uint8_t kColorSchemeCount = 8;
extern const ColorScheme kColorSchemes[kColorSchemeCount];
extern const uint16_t kMissionScheme[kMissionCount];
// Byte offsets for Dawn Rain's clock-driven transitions (sim.cc).
extern const uint16_t kMissionSchemeDawnRain;
extern const uint16_t kMissionSchemeRain;
#endif
#endif

#ifdef __FPILOT__
#pragma compile("fmission.cc")
#else
#pragma compile("pmission.cc")
#endif

#endif