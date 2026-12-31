#include "mission.h"

#include "print.h"

// fpilot's missions. The tables are pmission.cc's, with the same names and the
// same encoding - see mission.h - so everything that reads them is shared;
// all but the start speed and throttle, which follow from the start height.
//
// Interceptions, a scramble, dogfights, waves of bombers, a way home past
// patrols, a turkey shoot, an unarmed escape, a high patrol, three waves of
// fighters and a fight for home on little fuel. What each
// sends against the player is opponent.cc's kOpponentPaths and
// kOpponentWaves, and what fails it, opponent.cc too. Every mission shares
// one slice of the waypoints: its targets down (WP_TARGETS_DOWN) - every
// aircraft it sends, or as many as opponent.cc asks - then home. 07's goal is
// only to land, so it starts at home's.
// Navpoint 1 is on the targets, wherever they are - the one, or midway
// between two - and navpoint 2 is runway 1. flight.cc names them by number
// when they are selected, TARGET and HOME BASE, so every mission keeps that
// order. The targets go down to the guns (gun.cc), ten hits each, or fifteen a
// bomber.

const uint8_t kWaypointDefault = 1;
static const uint8_t kWaypointTargets = 0;
static const uint8_t kWaypointLanded1 = 1;

const uint8_t kMissionWpX[kMissionWpCount] = {
    0x00, // 00 (Targets down, anywhere; the navpoint follows them)
    0x20, // 01 (Runway 1)
};

const uint8_t kMissionWpY[kMissionWpCount] = {
    0x00, // 00 (Targets down, anywhere; the navpoint follows them)
    0x3F, // 01 (Runway 1)
};

const MissionWaypointConstraint kMissionWpConstraint[kMissionWpCount] = {
    WP_TARGETS_DOWN, // 00 (Targets down)
    WP_LANDED,       // 01 (Runway 1)
};

const uint8_t kMissionWpBegin[kMissionCount] = {
    kWaypointTargets, // 01
    kWaypointTargets, // 02
    kWaypointTargets, // 03
    kWaypointTargets, // 04
    kWaypointTargets, // 05
    kWaypointTargets, // 06
    kWaypointLanded1, // 07
    kWaypointTargets, // 08
    kWaypointTargets, // 09
    kWaypointTargets, // 10
    kWaypointTargets, // 11
    kWaypointTargets, // 12
#ifdef __FPILOT_EXTENDED__
    kWaypointTargets, // 13
    kWaypointTargets, // 14
    kWaypointTargets, // 15
    kWaypointTargets, // 16
#endif
};
const uint8_t kMissionWpEnd[kMissionCount] = {
    kWaypointLanded1 + 1, // 01
    kWaypointLanded1 + 1, // 02
    kWaypointLanded1 + 1, // 03
    kWaypointLanded1 + 1, // 04
    kWaypointLanded1 + 1, // 05
    kWaypointLanded1 + 1, // 06
    kWaypointLanded1 + 1, // 07
    kWaypointLanded1 + 1, // 08
    kWaypointLanded1 + 1, // 09
    kWaypointLanded1 + 1, // 10
    kWaypointLanded1 + 1, // 11
    kWaypointLanded1 + 1, // 12
#ifdef __FPILOT_EXTENDED__
    kWaypointLanded1 + 1, // 13
    kWaypointLanded1 + 1, // 14
    kWaypointLanded1 + 1, // 15
    kWaypointLanded1 + 1, // 16
#endif
};

const char *const kMissionTitles[kMissionCount] = {
    "01 RECON INTERCEPT", // 01
    "02 BOMBER RAID",     // 02
    "03 AMBUSH",          // 03
    "04 SCRAMBLE",        // 04
    "05 HEAD ON",         // 05
    "06 BIG WEEK",        // 06
    "07 WAY HOME",        // 07
    "08 TURKEY SHOOT",    // 08
    "09 UNARMED ESCAPE",  // 09
    "10 COMBAT PATROL",   // 10
    "11 GAUNTLET",        // 11
    "12 BINGO FUEL",      // 12
#ifdef __FPILOT_EXTENDED__
    "13 NIGHT INTERCEPT", // 13
    "14 FLAK ALLEY",      // 14
    "15 ACE DUEL",        // 15
    "16 NIGHT RAID",      // 16
#endif
};

// With print.h's PRINT_* words, which print_lines() spells out: each line's
// text is in its comment.
// clang-format off
const char *const kMissionDesc[kMissionCount] = {
    // 01 A RECON PLANE AND ITS ESCORT.
    //    SHOOT DOWN BOTH BEFORE IT ESCAPES!
    "A RECON PLANE" PRINT_AND "ITS ESCORT.\n"
    "SHOOT DOWN BOTH " PRINT_BEFORE " IT ESCAPES!",
    // 02 BOMBERS ARE RAIDING THE CITY!
    //    CATCH THEM BEFORE THEY DO DAMAGE.
    PRINT_BOMBERS "ARE RAIDING" PRINT_THE " CITY!\n"
    "CATCH" PRINT_THE "M " PRINT_BEFORE PRINT_THE "Y DO DAMAGE.",
    // 03 AMBUSH THE ENEMY BASE AND DESTROY
    //    THE PARKED PLANES.
    "AMBUSH" PRINT_THE PRINT_ENEMY "BASE" PRINT_AND "DESTROY\n"
    "THE PARKED PLANES.",
    // 04 BANDITS ARE ATTACKING THE FIELD.
    //    DEFEND IT AS QUICKLY AS YOU CAN!
    "BANDITS ARE ATTACKING" PRINT_THE " FIELD.\n"
    "DEFEND IT AS QUICKLY AS" PRINT_YOU " CAN!",
    // 05 TWO FIGHTERS ARE COMING STRAIGHT
    //    AT YOU. SHOOT THEM DOWN!
    "TWO " PRINT_FIGHTERS PRINT_COMING "STRAIGHT\n"
    "AT" PRINT_YOU ". SHOOT" PRINT_THE "M DOWN!",
    // 06 BOMBERS KEEP COMING AT THE CITY.
    //    SHOOT DOWN AT LEAST TWO OF THEM!
    PRINT_BOMBERS "KEEP " PRINT_COMING "AT" PRINT_THE " CITY.\n"
    PRINT_SHOOT_DOWN "TWO OF" PRINT_THE "M!",
    // 07 FLY HOME AND LAND, AVOIDING
    //    THE ENEMY PATROLS.
    "FLY HOME" PRINT_AND "LAND, AVOIDING\n"
    "THE" PRINT_ENEMY "PATROLS.",
    // 08 FIGHTERS ARE CIRCLING A FIELD.
    //    SHOOT DOWN AT LEAST FIVE!
    PRINT_FIGHTERS "CIRCLING A FIELD.\n"
    PRINT_SHOOT_DOWN "FIVE!",
    // 09 NO AMMO, AND FIGHTERS FROM BOTH
    //    SIDES. OUTRUN THEM, THEN LAND.
    "NO AMMO," PRINT_AND "FIGHTERS FROM BOTH\n"
    "SIDES. OUTRUN" PRINT_THE "M," PRINT_THE "N LAND.",
    // 10 HIGH PATROL.
    //    CHECK YOUR SIX!
    "HIGH PATROL.\nCHECK" PRINT_YOU "R SIX!",
    // 11 FIGHTERS ARE COMING IN WAVES.
    //    SHOOT THEM ALL DOWN!
    PRINT_FIGHTERS PRINT_COMING "IN WAVES.\n"
    "SHOOT" PRINT_THE "M ALL DOWN!",
    // 12 BANDITS OVER HOME AND LITTLE FUEL.
    //    SHOOT THEM DOWN, THEN LAND.
    "BANDITS OVER HOME" PRINT_AND "LITTLE FUEL.\n"
    "SHOOT" PRINT_THE "M DOWN," PRINT_THE "N LAND.",
#ifdef __FPILOT_EXTENDED__
    // 13 BOMBERS IN THE DARK.
    //    CATCH THEM BEFORE THE CITY!
    PRINT_BOMBERS "IN" PRINT_THE " DARK.\n"
    "CATCH" PRINT_THE "M " PRINT_BEFORE PRINT_THE " CITY!",
    // 14 FIGHTERS ARE OVER THE ENEMY BASE.
    //    WATCH OUT FOR HEAVY FLAK!
    PRINT_FIGHTERS "OVER" PRINT_THE PRINT_ENEMY "BASE.\n"
    "WATCH OUT FOR HEAVY FLAK!",
    // 15 TWO HIGH ACES AHEAD.
    //    SHOOT THEM BOTH DOWN!
    "TWO HIGH ACES AHEAD.\n"
    "SHOOT" PRINT_THE "M BOTH DOWN!",
    // 16 NIGHT RAID ON THE CITY!
    //    BRING THEM DOWN IN FLAK.
    "NIGHT RAID ON" PRINT_THE " CITY!\n"
    "BRING" PRINT_THE "M DOWN IN FLAK.",
#endif
};
// clang-format on

// Where each starts: close enough to its targets that they are on screen,
// if only as the dot, within 10 s of flying straight on, and in gun range
// soon after - the first shots, the player's or theirs, within a minute, or
// half of one where the targets come from out of view (test/mission_test.cc).
// 04, from the runway, and 07, whose patrols are to be avoided, are given a
// little longer. Those in the air at cruise - throttle 18, whose level trim
// is ~2,170 (0x88 << 4), and those at height 0 parked, engine at idle:
// mission.h's kMissionCruiseSpeed and kMissionCruiseThrottle, rather than
// two tables.
// 01 at 4,500 ft heading south, 770 m behind the recon and 500 ft under it:
// 0x84 is 0x04 a world's width on, so that it is north of the recon's 0x7E
// without wrapping. 02 at 2,500 ft heading south, 1 km behind the bombers
// and 500 ft under the lower one. 03 at 1,000 ft heading east, 1.8 km west of
// the parked aircraft at runway 2, midway between them. 04 scrambles: on
// runway 1 heading north, engine at idle, the bandits already about. 05 at
// 3,000 ft heading north, the hunters coming south at it from 2.3 km. 06 at
// 2,000 ft heading north, 1.3 km south of the city, the bombers coming at it.
// 07 at 2,000 ft heading south, 12.9 km from home, the first patrol's line
// 2.6 km ahead, which sees it after ~40 s. 08 at 1,500 ft heading north, on
// the circuit the fighters fly over runway 2, 900 m behind the second.
// 09 at 2,000 ft heading east, 12.4 km west of runway 1, the hunters ahead
// to either side. 10 at 6,000 ft heading north, the hunters behind. 11 at
// 3,000 ft heading west, 05's head-on pair crossing ahead from the north, 2.3
// km off. 12 at 2,000 ft heading east for runway 1, 3.8 km out, the patrol
// crossing between.
const uint8_t kMissionStartX[kMissionStarts] = {
    0x84, // 01
    0x50, // 02
    0x5D, // 03
    0x1C, // 04
    0x30, // 05
    0x06, // 06
    0x5C, // 07
    0x56, // 08
    0x20, // 09
    0x40, // 10
    0x42, // 11
    0x28, // 12
#ifdef __FPILOT_EXTENDED__
    0x50, // 13 (1 km behind night bombers heading south)
    0x60, // 14 (2 km west of enemy runway 2, heading east into flak)
    0x4A, // 15 (2.4 km north of 6,000 ft aces, head-on heading south)
    0x06, // 16 (1.3 km south of city, night bombers coming south)
#endif
};

const uint8_t kMissionStartY[kMissionStarts] = {
    0x5F, // 01
    0x3F, // 02
    0xCE, // 03
    0x3F, // 04
    0x90, // 05
    0x6A, // 06
    0x90, // 07
    0xB8, // 08
    0xA0, // 09
    0xA0, // 10
    0x7E, // 11
    0x5C, // 12
#ifdef __FPILOT_EXTENDED__
    0x3F, // 13
    0xCE, // 14 (2 km west of runway 2 at 0xBF, heading east into flak)
    0xA0, // 15
    0x6A, // 16
#endif
};

const uint8_t kMissionStartTurns[kMissionStarts] = {
    2, // 01
    2, // 02
    3, // 03
    0, // 04
    0, // 05
    0, // 06
    2, // 07
    0, // 08
    3, // 09
    0, // 10
    1, // 11
    3, // 12
#ifdef __FPILOT_EXTENDED__
    2, // 13
    3, // 14
    2, // 15
    0, // 16
#endif
};

const int8_t kMissionQuarterCos[7] = {1, 0, -1, 0, 1, 0, -1};

const uint8_t kMissionStartZ[kMissionStarts] = {
    0x09, // 01
    0x05, // 02
    0x02, // 03
    0x00, // 04
    0x06, // 05
    0x04, // 06
    0x04, // 07
    0x03, // 08
    0x04, // 09
    0x0C, // 10
    0x06, // 11
    0x04, // 12
#ifdef __FPILOT_EXTENDED__
    0x05, // 13
    0x04, // 14
    0x0C, // 15
    0x04, // 16
#endif
};

// About 15 minutes at full throttle. The longest way home, from runway 2 in
// 03, is ~18 km: ~40,000 of the 139,000 at a cruise of throttle 18. But for
// 12, with under half of it: ~7 minutes at full throttle, of which its two
// fights and the 4 km home take all but a quarter (test/mission_test.cc).
const uint8_t kMissionStartFuel[kMissionCount] = {
    0x22, // 01
    0x22, // 02
    0x22, // 03
    0x22, // 04
    0x22, // 05
    0x22, // 06
    0x22, // 07
    0x22, // 08
    0x22, // 09
    0x22, // 10
    0x22, // 11
    0x0E, // 12
#ifdef __FPILOT_EXTENDED__
    0x22, // 13
    0x22, // 14
    0x22, // 15
    0x22, // 16
#endif
};

#pragma bss(bss2)
uint8_t mission_completed[kMissionCount]; // zeroed by mem_init()
#ifdef __ENABLE_COLOR_SCHEMES__
ColorScheme color_scheme;
#endif
#pragma bss(bss)

#ifdef __ENABLE_COLOR_SCHEMES__
#include "gfx.h"

// Lean Earth / Dusk / Night viewport colour schemes for fpilot (matching
// pmission.cc's palettes without the map-tile or rain fields).
// clang-format off
const ColorScheme kColorSchemes[kColorSchemeCount] = {
    // 0: Earth
    {kColorBlue | 0x08, kColorCyan | 0x08, kColorLightBlue, kColorGreen, kColorOrange,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorBlack, kColorBlack},
     kColorWhite, kColorOpponentFar, kColorOpponentNear, kColorBrown, kColorYellow},
    // 1: Dusk
    {kColorPurple | 0x08, kColorYellow | 0x08, kColorLightRed, kColorDarkGray, kColorOrange,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorYellow, kColorYellow},
     kColorWhite, kColorOpponentFar, kColorMedGray, kColorBrown, kColorWhite},
    // 2: Night
    {kColorBlack | 0x08, kColorRed | 0x08, kColorDarkGray, kColorBrown, kColorLightGray,
     kColorMedGray, kColorWhite, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorGreen, kColorBlue, kColorRed},
     {kColorBlack, kColorBlack, kColorBlack, kColorRed, kColorRed,
      kColorBlue, kColorBlue, kColorYellow, kColorYellow},
     kColorWhite, kColorPurple, kColorMedGray, kColorOrange, kColorYellow},
};
// clang-format on

#define COLOR_SCHEME(n) ((uint8_t)((n) * sizeof(ColorScheme)))
static const uint8_t kSchemeEarth = COLOR_SCHEME(0);
static const uint8_t kSchemeDusk = COLOR_SCHEME(1);
static const uint8_t kSchemeNight = COLOR_SCHEME(2);
#undef COLOR_SCHEME

const uint8_t kMissionScheme[kMissionCount] = {
    kSchemeEarth, // 01 RECON INTERCEPT
    kSchemeEarth, // 02 BOMBER RAID
    kSchemeDusk,  // 03 AMBUSH
    kSchemeEarth, // 04 SCRAMBLE
    kSchemeEarth, // 05 HEAD ON
    kSchemeEarth, // 06 BIG WEEK
    kSchemeDusk,  // 07 WAY HOME
    kSchemeEarth, // 08 TURKEY SHOOT
    kSchemeNight, // 09 UNARMED ESCAPE
    kSchemeDusk,  // 10 COMBAT PATROL
    kSchemeEarth, // 11 GAUNTLET
    kSchemeDusk,  // 12 BINGO FUEL
#ifdef __FPILOT_EXTENDED__
    kSchemeNight, // 13 NIGHT INTERCEPT
    kSchemeDusk,  // 14 FLAK ALLEY
    kSchemeDusk,  // 15 ACE DUEL
    kSchemeNight, // 16 NIGHT RAID
#endif
};
#endif
