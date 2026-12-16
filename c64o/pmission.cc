#include "mission.h"

const uint8_t kWaypointDefault = 1;
static const uint8_t kWaypointMin1000ft = 0;
static const uint8_t kWaypointLanded1 = 1;
static const uint8_t kWaypointLake1 = 2;
static const uint8_t kWaypointLanded2a = 5;
static const uint8_t kWaypointUpsideDown2 = 6;
static const uint8_t kWaypointLanded2b = 7;
static const uint8_t kWaypointCity1 = 8;
static const uint8_t kWaypointLanded2c = 11;
static const uint8_t kWaypointField1 = 12;
static const uint8_t kWaypointLanded2d = 15;
static const uint8_t kWaypointTown1 = 16;
static const uint8_t kWaypointLanded2e = 17;

const uint8_t kMissionWpX[kMissionWpCount] = {
    0x00, // 00 (Min 1000ft)
    0x20, // 01 (Runway 1)
    0x10, // 02 (Lake 1)
    0x40, // 03 (Lake 2)
    0x58, // 04 (Lake 3)
    0x60, // 05 (Runway 2)
    0x60, // 06 (Runway 2 upside down)
    0x60, // 07 (Runway 2)
    0x10, // 08 (City 1)
    0x68, // 09 (City 2)
    0x70, // 10 (City 3)
    0x60, // 11 (Runway 2)
    0x30, // 12 (Field 1)
    0x08, // 13 (Field 2)
    0x38, // 14 (Field 3)
    0x60, // 15 (Runway 2)
    0x68, // 16 (Town 1)
    0x60, // 17 (Runway 2)
};

const uint8_t kMissionWpY[kMissionWpCount] = {
    0x00, // 00 (Min 1000ft)
    0x3F, // 01 (Runway 1)
    0xD0, // 02 (Lake 1)
    0xE0, // 03 (Lake 2)
    0x10, // 04 (Lake 3)
    0xBF, // 05 (Runway 2)
    0xBF, // 06 (Runway 2 upside down)
    0xBF, // 07 (Runway 2)
    0x68, // 08 (City 1)
    0x98, // 09 (City 2)
    0xE8, // 10 (City 3)
    0xBF, // 11 (Runway 2)
    0x88, // 12 (Field 1)
    0xA0, // 13 (Field 2)
    0xB0, // 14 (Field 3)
    0xBF, // 15 (Runway 2)
    0x98, // 16 (Town 1)
    0xBF, // 17 (Runway 2)
};

const MissionWaypointConstraint kMissionWpConstraint[kMissionWpCount] = {
    WP_MIN_1000FT,  // 00 (Min 1000ft)
    WP_LANDED,      // 01 (Runway 1)
    WP_NOTHING,     // 02 (Lake 1)
    WP_NOTHING,     // 03 (Lake 2)
    WP_NOTHING,     // 04 (Lake 3)
    WP_LANDED,      // 05 (Runway 2)
    WP_UPSIDE_DOWN, // 06 (Runway 2)
    WP_LANDED,      // 07 (Runway 2)
    WP_MIN_3000FT,  // 08 (City 1)
    WP_MIN_3000FT,  // 09 (City 2)
    WP_MIN_3000FT,  // 10 (City 3)
    WP_LANDED,      // 11 (Runway 2)
    WP_MAX_250FT,   // 12 (Field 1)
    WP_MAX_250FT,   // 13 (Field 2)
    WP_MAX_250FT,   // 14 (Field 3)
    WP_LANDED,      // 15 (Runway 2)
    WP_NOTHING,     // 16 (Town 1)
    WP_LANDED,      // 17 (Runway 2)
};

const uint8_t kMissionWpBegin[kMissionCount] = {
    kWaypointMin1000ft,   // 01
    kWaypointLanded1,     // 02
    kWaypointMin1000ft,   // 03
    kWaypointLanded1,     // 04
    kWaypointLanded2a,    // 05
    kWaypointLake1,       // 06
    kWaypointUpsideDown2, // 07
    kWaypointCity1,       // 08
    kWaypointField1,      // 09
    kWaypointLanded2a,    // 10
    kWaypointLanded1,     // 11
    kWaypointLanded2a,    // 12
    kWaypointLanded2a,    // 13
    kWaypointLanded1,     // 14
    kWaypointLanded2a,    // 15
    kWaypointLanded1,     // 16
    kWaypointTown1,       // 17
    kWaypointLanded2a,    // 18
};
const uint8_t kMissionWpEnd[kMissionCount] = {
    kWaypointMin1000ft + 1, // 01
    kWaypointLanded1 + 1,   // 02
    kWaypointLanded1 + 1,   // 03
    kWaypointLanded1 + 1,   // 04
    kWaypointLanded2a + 1,  // 05
    kWaypointLanded2a + 1,  // 06
    kWaypointLanded2b + 1,  // 07
    kWaypointLanded2c + 1,  // 08
    kWaypointLanded2d + 1,  // 09
    kWaypointLanded2a + 1,  // 10
    kWaypointLanded1 + 1,   // 11
    kWaypointLanded2a + 1,  // 12
    kWaypointLanded2a + 1,  // 13
    kWaypointLanded1 + 1,   // 14
    kWaypointLanded2a + 1,  // 15
    kWaypointLanded1 + 1,   // 16
    kWaypointLanded2e + 1,  // 17
    kWaypointLanded2a + 1,  // 18
};

const char *const kMissionTitles[kMissionCount] = {
    "01 AIRBORNE",        // 01
    "02 GETTING DOWN",    // 02
    "03 SOLO FLIGHT",     // 03
    "04 FIND THE RUNWAY", // 04
    "05 FERRY FLIGHT",    // 05
    "06 LAKE PATROL",     // 06
    "07 AIRSHOW",         // 07
    "08 AERIAL RECON",    // 08
    "09 CROP DUSTER",     // 09
    "10 FUEL CHALLENGE",  // 10
    "11 CROSSWIND",       // 11
    "12 ROUGH AIR",       // 12
    "13 LOST IN FOG",     // 13
    "14 BLIND APPROACH",  // 14
    "15 DEADSTICK",       // 15
    "16 EVENING RAIN",    // 16
    "17 MAIL RUN",        // 17
    "18 STORM RUN",       // 18
};

const char *const kMissionDesc[kMissionCount] = {
    "HANDS ON THE THROTTLE! LIFT THE\n"    // 01
    "PLANE AND CLIMB TO 1000FT.",          //
    "YOU ARE ON FINAL APPROACH.\n"         // 02
    "LAND SAFELY!",                        //
    "PUT IT ALL TOGETHER! GET AIRBORNE,\n" // 03
    "CLIMB TO 1000FT AND LAND AGAIN.",     //
    "WHERE AM I? FIND THE RUNWAY\n"        // 04
    "AND GET ON THE GROUND.",              //
    "NAVIGATE TO THE OTHER FIELD\n"        // 05
    "AND LAND SAFELY.",                    //
    "VISIT THREE LAKES ON YOUR WAY\n"      // 06
    "TO THE LAST NAVPOINT, THEN LAND.",    //
    "PLEASE THE CROWD! MAKE A LOW PASS\n"  // 07
    "UPSIDEDOWN ABOVE THE RUNWAY.\n",      //
    "FLY AT LEAST 3000FT OVER ALL\n"       // 08
    "CITIES ON THE MAP",                   //
    "TOUCH ALL FIELDS ON THE MAP.\n"       // 09
    "MAKE SURE TO STAY BELOW 250FT.",      //
    "YOU ARE ALMOST OUT OF FUEL.\n"        // 10
    "GET TO THE NEAREST FIELD AND LAND.",  //
    "STRONG WIND FROM THE WEST. POINT\n"   // 11
    "INTO IT TO STAY LINED UP, AND LAND.", //
    "GUSTS FROM THE WEST WILL THROW\n"     // 12
    "YOU ABOUT. LAND AT THE NAVPOINT.",    //
    "YOU CAN ONLY SEE ABOUT A MILE. USE\n" // 13
    "THE COMPASS TO FIND THE RUNWAY.",     //
    "CLOUD DOWN TO 500FT. FLY ON YOUR\n"   // 14
    "INSTRUMENTS TO FIND THE RUNWAY.",     //
    "THE ENGINE IS DEAD. YOU HAVE 3000FT\n" // 15
    "TO GLIDE TO THE RUNWAY AND LAND.",    //
    "A WET EVENING, AND WIND FROM THE\n"   // 16
    "EAST. FIND THE RUNWAY AND LAND.",     //
    "FLY THE MAIL TO THE TOWN THROUGH\n"   // 17
    "THE RAIN, THEN LAND AT THE FIELD.",   //
    "RUSH MEDICINE THROUGH THE STORM.\n"   // 18
    "MIND THE GUSTS, AND LAND SAFELY!",    //
};

const uint8_t kMissionStartX[kMissionCount] = {
    0x1C, // 01
    0x10, // 02
    0x1C, // 03
    0x10, // 04
    0x1C, // 05
    0x08, // 06
    0x40, // 07
    0x10, // 08
    0x10, // 09
    0x50, // 10
    0x08, // 11
    0x40, // 12
    0x40, // 13
    0x70, // 14: 6 km south of runway 1, across the edge of the world
    0x44, // 15
    0x00, // 16
    0x38, // 17
    0x30, // 18
};

const uint8_t kMissionStartY[kMissionCount] = {
    0x3F, // 01
    0x3F, // 02
    0x3F, // 03
    0x5F, // 04
    0x3F, // 05
    0xB8, // 06
    0xBF, // 07
    0x50, // 08
    0x88, // 09
    0x90, // 10
    0x3F, // 11
    0x80, // 12
    0x9F, // 13
    0x3F, // 14
    0xB4, // 15
    0x46, // 16
    0x78, // 17
    0x60, // 18
};

const uint8_t kMissionStartZ[kMissionCount] = {
    0x00, // 01
    0x02, // 02
    0x00, // 03
    0x04, // 04
    0x00, // 05
    0x04, // 06
    0x04, // 07
    0x04, // 08
    0x01, // 09
    0x04, // 10
    0x03, // 11
    0x04, // 12
    0x02, // 13
    0x03, // 14
    0x06, // 15
    0x03, // 16
    0x03, // 17
    0x04, // 18
};

const uint8_t kMissionStartSpeed[kMissionCount] = {
    0x00, // 01
    0x60, // 02
    0x00, // 03
    0x60, // 04
    0x00, // 05
    0x60, // 06
    0x60, // 07
    0x60, // 08
    0x50, // 09
    0x50, // 10
    0x60, // 11
    0x60, // 12
    0x60, // 13
    0x60, // 14
    0x70, // 15
    0x60, // 16
    0x60, // 17
    0x60, // 18
};

const uint8_t kMissionStartThrottle[kMissionCount] = {
    0x00, // 01
    0x02, // 02
    0x00, // 03
    0x14, // 04
    0x00, // 05
    0x14, // 06
    0x14, // 07
    0x14, // 08
    0x14, // 09
    0x10, // 10
    0x0A, // 11
    0x14, // 12
    0x14, // 13
    0x0A, // 14
    0x00, // 15
    0x10, // 16
    0x14, // 17
    0x14, // 18
};

// flight_fuel = start_fuel << 12 - 1, so one step of this dial is 4096 - a
// quarter of what mission 10 flies on. 0x22 is a full tank; every mission but
// the last one has fuel to spare and the number is not what makes them hard.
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
    // 10. The 49.6 world units from the start to runway 2 cost about 12,700
    // at the cheapest cruise the model has (throttle 16 holds trim speed), so
    // 0x04 - 16,383 - was 78% of the tank spent flying straight there. That
    // left nothing for the circuit: an autopilot flown on a tight pattern
    // landed with 3.7% in hand, a wider one arrived dead-stick, and a wider
    // one still came down short of the field. 0x05 keeps it a fuel challenge
    // and pays for one normal approach.
    0x05,
    0x22, // 11
    0x22, // 12
    0x22, // 13
    0x22, // 14
    0x00, // 15: the dead engine is a dry tank
    0x22, // 16
    0x22, // 17
    0x22, // 18
};

// 11's wind asks for about 14 degrees of crab at approach speed, and carries an
// aircraft that does not bother some 700 m off the runway's line by the time
// it gets there - out of the landing area.
const int8_t kMissionWindX[kMissionCount] = {
    0, // 01
    0, // 02
    0, // 03
    0, // 04
    0, // 05
    0, // 06
    0, // 07
    0, // 08
    0, // 09
    0, // 10
    0, // 11
    0, // 12
    0, // 13
    0, // 14
    0, // 15
    0, // 16
    0, // 17
    0, // 18
};

const int8_t kMissionWindY[kMissionCount] = {
    0, // 01
    0, // 02
    0, // 03
    0, // 04
    0, // 05
    0, // 06
    0, // 07
    0, // 08
    0, // 09
    0, // 10
    -48, // 11
    -32, // 12
    0, // 13
    0, // 14
    0, // 15
    24, // 16
    0, // 17
    -32, // 18
};

const uint8_t kMissionGusts[kMissionCount] = {
    0, // 01
    0, // 02
    0, // 03
    0, // 04
    0, // 05
    0, // 06
    0, // 07
    0, // 08
    0, // 09
    0, // 10
    0, // 11
    1, // 12
    0, // 13
    0, // 14
    0, // 15
    0, // 16
    0, // 17
    1, // 18
};

const uint8_t kMissionFog[kMissionCount] = {
    0, // 01
    0, // 02
    0, // 03
    0, // 04
    0, // 05
    0, // 06
    0, // 07
    0, // 08
    0, // 09
    0, // 10
    0, // 11
    0, // 12
    2, // 13
    2, // 14
    0, // 15
    4, // 16
    3, // 17
    3, // 18
};

// 0x10 is 500 ft. 14 starts 256 m above that and 5.6 km short of the runway's
// threshold, so any descent steeper than about 1:22 comes out of the cloud
// before it; there is no distance to read in there, so it has to be forgiving.
// Out early, the pilot flies on level below it.
const uint8_t kMissionCeiling[kMissionCount] = {
    0x00, // 01
    0x00, // 02
    0x00, // 03
    0x00, // 04
    0x00, // 05
    0x00, // 06
    0x00, // 07
    0x00, // 08
    0x00, // 09
    0x00, // 10
    0x00, // 11
    0x00, // 12
    0x00, // 13
    0x10, // 14
    0x00, // 15
    0x00, // 16
    0x00, // 17
    0x00, // 18
};

const uint8_t kMissionRain[kMissionCount] = {
    0, // 01
    0, // 02
    0, // 03
    0, // 04
    0, // 05
    0, // 06
    0, // 07
    0, // 08
    0, // 09
    0, // 10
    0, // 11
    0, // 12
    0, // 13
    0, // 14
    0, // 15
    1, // 16
    1, // 17
    2, // 18
};

#pragma bss(bss2)
uint8_t mission_completed[kMissionCount]; // zeroed by mem_init()
#pragma bss(bss)

#ifdef __ENABLE_COLOR_SCHEMES__
#include "gfx.h"
#include "mapdefs.h"

ColorScheme color_scheme;

// clang-format off
// Earth is what ppilot always looked like, and what fpilot still does: the
// constants in color.h, KWorldDotColors and kWorldObjColors. The others come
// from the scheme sheet in docs/color_schemes.md, plus two colours it does
// not give: Night's white (lit) runway, and Dusk's dark grey tail fin, which
// in medium grey would vanish into its grey ground. Night's fin stays medium
// grey, the same grey as its clouds. The message box stays black, as it is
// for fpilot (msg.cc): its letters are $D021, grad2, so at night they are
// brown on the black sky.
//
// Every colour RAM field - sky8, grad1_8, dot and obj - is 0 to 7, the
// only colours colour RAM has in multicolour mode. dot[MAP_DOT_GROUND] is
// kGfxDotGround in all of them: those dots are ground, and drawn in $D022.
//
// The map's 18 tiles, each a pair of colours (mapdefs.h), are drawn on the
// ground colour. Each scheme's follow its view: a tile in a colour of the
// view has that colour, and one that would vanish into the ground is moved
// off it.
const ColorScheme kColorSchemes[kColorSchemeCount] = {
    // Earth
    {kColorBlue | 0x08, kColorCyan | 0x08, kColorLightBlue, kColorGreen, kColorOrange,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorBlack, kColorBlack},
     // Map: mapdefs.cc's kMapTileColors.
     {0x00, 0xC0, 0xC0, 0xC0,                         // grid
      0x00, 0xF0, 0x30, 0xE6, 0xD7,                   // dots
      0x0C, 0x8C, 0xC8, 0x7F, 0xF7, 0xE6, 0xE6, 0x80, 0x80},
     kColorWhite, kColorGreen, kColorLightGray},
    // Desert: Earth on orange ground, its fields brown - in orange, as
    // Earth's are, they would vanish into it.
    {kColorBlue | 0x08, kColorCyan | 0x08, kColorLightBlue, kColorOrange, kColorBrown,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorBlack, kColorBlack},
     // Map: fields and towns brown, as in the view; orange would be ground.
     {0x00, 0xC0, 0xC0, 0xC0,
      0x00, 0xF0, 0x30, 0xE6, 0xD7,
      0x0C, 0x9C, 0xC9, 0x7F, 0xF7, 0xE6, 0xE6, 0x90, 0x90},
     kColorWhite, kColorOrange, kColorLightGray},
    // Dusk: a purple sky over grey ground, towns and cities lit.
    {kColorPurple | 0x08, kColorYellow | 0x08, kColorLightRed, kColorDarkGray, kColorOrange,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorYellow, kColorYellow},
     // Map: on grey, the grid dark grey, white dots white, the runway's and
     // the fields' grey light grey; towns and cities lit yellow.
     {0x00, 0xB0, 0xB0, 0xB0,
      0x00, 0x10, 0x30, 0xE6, 0xD7,
      0x0F, 0x8F, 0xF8, 0x7F, 0xF7, 0xE6, 0xE6, 0x87, 0x87},
     kColorWhite, kColorDarkGray, kColorLightGray},
    // Night: a black sky, a white moon, grey clouds over brown ground;
    // towns and cities lit, yellow fields gone dark red.
    {kColorBlack | 0x08, kColorRed | 0x08, kColorDarkGray, kColorBrown, kColorLightGray,
     kColorMedGray, kColorWhite, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorGreen, kColorBlue, kColorRed},
     {kColorBlack, kColorBlack, kColorBlack, kColorRed, kColorRed,
      kColorBlue, kColorBlue, kColorYellow, kColorYellow},
     // Map: as the view - cyan dots green, yellow ones and yellow fields red,
     // fields light grey, towns and cities lit - but the runway black with
     // light grey markings: white, the navpoint digit on it would vanish.
     {0x00, 0xC0, 0xC0, 0xC0,
      0x00, 0xF0, 0x50, 0xE6, 0x52,
      0x0F, 0xFC, 0xCF, 0x2C, 0xC2, 0xE6, 0xE6, 0xF7, 0xF7},
     kColorWhite, kColorBrown, kColorLightBlue},
    // Fog: white all over, from which the ground comes out grey on the way down
    // (_color_fog(), sim.cc). The white is colour RAM's only pale colour, so
    // the mark on it is black, and the tail fin dark grey. No clouds and no sun
    // (world_fog).
    {kColorWhite | 0x08, kColorWhite | 0x08, kColorWhite, kColorWhite, kColorLightGray,
     kColorWhite, kColorWhite, kColorDarkGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorWhite},
     {kColorBlack, kColorBlack, kColorBlack, kColorWhite, kColorWhite,
      kColorBlue, kColorBlue, kColorBlack, kColorBlack},
     // Map: on medium grey, so with a dark grey grid.
     {0x00, 0xB0, 0xB0, 0xB0,
      0x00, 0x10, 0x30, 0xE6, 0xD7,
      0x0F, 0xBF, 0xFB, 0x1F, 0xF1, 0xE6, 0xE6, 0xB0, 0xB0},
     kColorBlack, kColorMedGray, kColorDarkGray},
    // Rain by day: Earth under black cloud, with the light coming in below it.
    {kColorBlack | 0x08, kColorWhite | 0x08, kColorMedGray, kColorGreen, kColorBrown,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorBlack, kColorBlack},
     // Map: mapdefs.cc's kMapTileColors.
     {0x00, 0xC0, 0xC0, 0xC0,                         // grid
      0x00, 0xF0, 0x30, 0xE6, 0xD7,                   // dots
      0x0C, 0x8C, 0xC8, 0x7F, 0xF7, 0xE6, 0xE6, 0x80, 0x80},
     kColorWhite, kColorGreen, kColorLightGray},
    // Rain over the desert: the same sky, and Desert's ground and map.
    {kColorBlack | 0x08, kColorWhite | 0x08, kColorMedGray, kColorOrange, kColorBrown,
     kColorWhite, kColorYellow, kColorMedGray,
     {kColorBlack, kGfxDotGround, kColorBlack, kColorWhite, kColorCyan, kColorBlue, kColorYellow},
     {kColorBlack, kColorBlack, kColorBlack, kColorYellow, kColorYellow,
      kColorBlue, kColorBlue, kColorBlack, kColorBlack},
     // Map: fields and towns brown, as in the view; orange would be ground.
     {0x00, 0xC0, 0xC0, 0xC0,
      0x00, 0xF0, 0x30, 0xE6, 0xD7,
      0x0C, 0x9C, 0xC9, 0x7F, 0xF7, 0xE6, 0xE6, 0x90, 0x90},
     kColorWhite, kColorOrange, kColorLightGray},
};
// clang-format on

#define COLOR_SCHEME(n) ((uint16_t)((n) * sizeof(ColorScheme)))
static const uint16_t kSchemeEarth = COLOR_SCHEME(0);
static const uint16_t kSchemeDesert = COLOR_SCHEME(1);
static const uint16_t kSchemeDusk = COLOR_SCHEME(2);
static const uint16_t kSchemeNight = COLOR_SCHEME(3);
static const uint16_t kSchemeFog = COLOR_SCHEME(4);
static const uint16_t kSchemeRain = COLOR_SCHEME(5);
static const uint16_t kSchemeRainDesert = COLOR_SCHEME(6);
#undef COLOR_SCHEME

const uint16_t kMissionScheme[kMissionCount] = {
    kSchemeEarth,  // 01
    kSchemeEarth,  // 02
    kSchemeEarth,  // 03
    kSchemeDesert, // 04
    kSchemeDesert, // 05
    kSchemeEarth,  // 06
    kSchemeDusk,   // 07
    kSchemeNight,  // 08
    kSchemeEarth,  // 09
    kSchemeDusk,   // 10
    kSchemeEarth,  // 11
    kSchemeDesert, // 12
    kSchemeFog,    // 13
    kSchemeFog,    // 14
    kSchemeDesert, // 15
    kSchemeRainDesert, // 16
    kSchemeRain,   // 17
    kSchemeNight,  // 18
};
#endif
