#include "opponent.h"

#ifdef __OSCAR64__
#include <c64/memmap.h>
#else
// Host builds have no banking: test/opponent_test.cc's array stands in for
// bank 3, RAM under I/O included.
#define mmap_set(m)
#endif

#include "color.h"
#include "flight.h"
#include "fmath.h"
#include "gun.h"
#include "mem.h"
#include "mission.h"
#include "msg.h"
#include "opponent_asm.h"
#include "planedef.h"
#include "planes.h"
#include "sprites.h"
#include "vec.h"
#include "view.h"
#include "world.h"

// docs/planes.md §13: two aircraft, each flying a fixed path.

// Two slots (opponent.h kOpponentMax), each with every sprite it can use: two
// sets of four blocks fill $D000-$D3FF, and the dot has a block of its own
// below it (mem.h). The rendering loop below takes them in turns, which is
// written for two.

// --- Sprite blocks ----------------------------------------------------------
//
// The dot at $CFC0, plain RAM off the end of the main region (mem.h
// kOpponentDotBlock). Then $D000-$D3FF, RAM under I/O that the VIC in bank 3
// reads, time-shared with the map view's screen RAM and the title aircraft
// (mem.h, docs/planes.md §5): each slot's two sets of four, front and back,
// for up to 2 x 2 sprites (kView below).
static const uint8_t kOpponentBlockDot = kOpponentDotBlock;
static const uint8_t kOpponentSetBlocks = 4;
static const uint8_t kOpponentBlockFirst[kOpponentMax] = {
    kTitleSpriteBlock, kTitleSpriteBlock + 2 * kOpponentSetBlocks};
static_assert(kTitleSpriteBlock + kOpponentMax * 2 * kOpponentSetBlocks <=
                  (0xD400 - 0xC000) / 64,
              "opponent blocks run past $D3FF into the sprite bitmaps");

#ifdef __OSCAR64__
static uint8_t *const kOpponentBank = (uint8_t *)0xC000;
#else
// Host builds point this at an ordinary array, like mem.h's screen pointers.
extern uint8_t *kOpponentBank;
#endif

static inline uint8_t *_opponent_block(uint8_t block) {
  return kOpponentBank + ((uint16_t)block << 6);
}

// Opponents are drawn bigger than the model: fighter kn 156 (~20 m span),
// bomber kn 204 (~26 m span, +31% larger so bombers read clearly from afar).
// Multiples of four for kViewFar.
static const uint8_t kOpponentKn = 156;
static const uint8_t kOpponentBomberKn = 204;
static_assert(kOpponentKn % 4 == 0 && kOpponentBomberKn % 4 == 0,
              "kViewFar divides it by four");

// The view an aircraft is drawn in: the viewport's centre and the last line a
// sprite may start on, plain and Y-expanded (mem.h), with the cap and the
// numerator _opponent_set_view() picks for each slot. One view written over
// rather than three that differ in those two.
static planes_view_t _opponent_view = {kScreenWidthPixels / 2,
                                       kViewportEndYPixels / 2,
                                       kSpriteVisibleEndYPixels - 1,
                                       kViewportEndYPixels -
                                           kSpritesOffLeadExpandY - 1,
                                       (uint8_t)kPlaneKMax,
                                       kOpponentKn};
static_assert(kSpriteVisibleEndYPixels - 1 == 91 &&
                  kViewportEndYPixels - kSpritesOffLeadExpandY - 1 == 70,
              "the DMA cuts moved: check planes.h's description of them");

// kView: the model's own size cap, so the aircraft grows to 2 x 2 sprites
// and holds its size from ~66 m.
//
// kViewTwo (`two`): held to two sprites at every attitude, so it stops
// growing at ~115 m (planes.h kPlaneKMaxTwoSprites). For an aircraft that
// has to share the stack's seven sprites with another (_opponent_cap()).
// Farther than ~115 m it draws exactly what kView does, k never reaching
// either cap, so it can be handed to an aircraft at range for nothing - not
// even a redraw.
//
// kViewFar (`far`): for an aircraft from 16 units, ~2 km, out. Its
// camera-space position is in half metres rather than eighth metres
// (_opponent_world_delta()), so a quarter of the numerator gives the same k,
// and the same picture - the dot, or a silhouette the size of one. The dot
// needs no cap; two sprites' is the safe one.
static inline void _opponent_set_view(bool far, bool two, bool bomber = false) {
  _opponent_view.kmax = far || two ? kPlaneKMaxTwoSprites : (uint8_t)kPlaneKMax;
  uint8_t kn = bomber ? kOpponentBomberKn : kOpponentKn;
  _opponent_view.kn = far ? (uint8_t)(kn >> 2) : kn;
}

// --- Paths ------------------------------------------------------------------
//
// Each aircraft holds its path's height, and in level flight its path's
// speed (the flight model below). It flies straight at its next waypoint,
// and turns at one fixed rate when the waypoint is off its nose. Once the
// waypoint is within kOpponentReach it heads for the next. After the last, a
// loop starts again at the first and a one-way path's aircraft is gone: it has
// left the map. It steers at a point, not along the line between two: reacting
// to the player would only change the point.
//
// Positions in 8.8 world units, 128 m each, so that flight_eye_x = x << 8;
// the height likewise, flight_eye_z = z << 8. x is north and +y west, as
// everywhere. No leg, the start to the first waypoint included, may be 64
// units or more along either axis (_opponent_toward()).
enum opponent_kind_t {
  kOpponentNone = 0,
  kOpponentLoop,
  kOpponentOneWay,
  // On the ground where it starts, and stays: no waypoints, no airspeed.
  kOpponentParked,
};
// opponent_path_t::kind holds the above in its low two bits, and above them
// the aircraft's role, its behaviour (docs/opponent_ai.md §3) and its starting
// heading. kOpponentNone is the whole byte 0: a slot with no aircraft has none
// of them.
static const uint8_t kOpponentKindMask = 0x03;
// The role: what the aircraft does once it attacks. A fighter goes for the
// player with its forward guns; a bomber keeps its path, and its rear gunner
// fires - whether it attacks or not.
static const uint8_t kOpponentFighter = 0 << 2;
static const uint8_t kOpponentBomber = 1 << 2;
// The behaviour: when it attacks. Never on a path; once fired upon or once
// the player is within kOpponentSpot, provoked; from the start, hunting; or
// after its last waypoint, a pass.
static const uint8_t kOpponentPath = 0 << 3;
static const uint8_t kOpponentProvoked = 1 << 3;
static const uint8_t kOpponentHunt = 2 << 3;
static const uint8_t kOpponentPass = 3 << 3;
static const uint8_t kOpponentBehaviourMask = 3 << 3;
// Bit 5: it gives up, and is gone, once it is attacking and the player is
// more than kOpponentGiveUp off on either axis across the ground - 09's
// hunters, outrun, and 07's patrols, evaded.
static const uint8_t kOpponentStray = 1 << 5;
// The heading it starts on, level and always along an axis: quarter turns
// left of north, as fmission.cc's kMissionStartTurns, in the top two bits.
static const uint8_t kOpponentHeadShift = 6;
static const uint8_t kOpponentNorth = 0 << kOpponentHeadShift;
static const uint8_t kOpponentWest = 1 << kOpponentHeadShift;
static const uint8_t kOpponentSouth = 2 << kOpponentHeadShift;
static const uint8_t kOpponentEast = 3 << kOpponentHeadShift;
// No waypoint fails the mission.
static const uint8_t kOpponentNoFail = 0xFF;
// The navpoint of the missions' WP_TARGETS_DOWN waypoint, which follows the
// targets: navpoint 1. Every mission has it first, then home (fmission.cc),
// and flight.cc names them TARGET and HOME BASE by number for the same reason
// (test/fpilot_test.cc checks the order).
static const uint8_t kOpponentNav = 0;
// What a pair's two aircraft share, a row of kOpponentPairs: the number of
// waypoints, the one that fails the mission and the airspeed. Both slots'
// paths are alike in them, so they are stored once.
struct opponent_pair_t {
  uint8_t count;
  // The waypoint whose reaching fails the mission, or kOpponentNoFail.
  uint8_t fail;
  // Airspeed in the model's units (flight.md): the player flies level at
  // 1,476 on half throttle and ~2,500 on full below 4,000 ft, 2,350 at
  // 5,000; it climbs at 1,450-1,600 and stalls at 1,024.
  int16_t speed;
};
// And what is each slot's own.
struct opponent_path_t {
  // opponent_kind_t, role, behaviour and starting heading.
  uint8_t kind;
  // Its first waypoint's index in kOpponentWpX/Y: a path's waypoints are
  // there in order, its pair's count of them, so no path pays for a longer
  // one's.
  uint8_t wp;
  uint16_t start_x, start_y;
  uint16_t z;
};

// Path p's starting heading, into h: the level unit vector, 8.8, of the
// quarter turns in its kind's top bits.
static inline void _opponent_start_head(const opponent_path_t *p, vec3_t *h) {
  uint8_t t = p->kind >> kOpponentHeadShift;
  h->x = kMissionQuarterCos[t] << 8;
  h->y = kMissionQuarterCos[t + 3] << 8;
  // z stays the 0 _opponent_send() cleared it to: nothing sets it.
}

// Heights on flight.cc's scale, 1,000 ft to 0x0200; the ground is at 0.
static const uint16_t kOpponent5000Ft = 0x0A00;
static const uint16_t kOpponent3000Ft = 0x0600;
static const uint16_t kOpponent3500Ft = 0x0700;
static const uint16_t kOpponent2000Ft = 0x0400;

// The missions (fmission.cc). Runway 1, home, is at (0x20, 0x3F), runway 2 at
// (0x60, 0xBF) and the city at (0x10, 0x68). Each puts its targets on screen
// within 10 s of the start, but for those that come from behind (04, 09, 10)
// or are to be avoided (07), and the first shots - the player's or theirs -
// within a minute of it, or half of one for 09 and 10
// (test/mission_test.cc).
//
// 01, Recon: a bomber, so brown when near, on a path, whose rear gunner
// fires at a player on its tail. At 5,000 ft and 1,750, faster than the player
// climbs and slower than it flies level up there. It comes in from the north
// edge heading south, the player 770 m behind it and 500 ft under; then over
// the city at ~5.4 min and out over the south edge at ~6.2 min, gone with the
// mission failed. Its gunner is the challenge: straight on at its tail he
// opens fire after ~15 s, and a pilot who stays under his cone has it down in
// a few minutes (test/mission_test.cc). Its escort, a fighter hunting from
// 1.5 km behind the player, level with the recon and kOpponentEscort faster,
// catches up while the player is busy with it; both must go down. Twice that
// much faster, it was there so soon that the recon mostly got away. *Until 2026-12-16* the player met it
// head-on from 2,500 ft below, and the climb and the chase after it took
// three minutes before anyone fired.
//
// 02, Bombers: two at 1,500, in loose formation - the second 75 m to the
// left of, 100 m behind and 500 ft above the first, at 3,500 ft to its
// 3,000 - come south towards
// runway 1, the player 1 km behind them and 500 ft under the first, pass 500 m
// north of it, turn for the city and reach it after ~4.4 min, which fails the
// mission. Then they leave over the south edge. Their rear gunners fire
// at a player behind them from the start; from more than ~10 degrees below
// they cannot. Then a second pair on the same way from the same place, which
// the player turns back north to meet. At 1,400: at 1,500 it mostly reached
// the city before test/mission_test.cc's pilot had caught and downed it.
//
// 03, Ambush: two on the ground beside the south end of runway 2, side by
// side 100 m apart, both 75 m off its west edge at y 0xC0 and facing it, and
// the player coming in from the west between them, 1.8 km out. Their
// centres are 5 m up, about where a ~20 m aircraft's (kOpponentKn) is on
// its wheels. With both destroyed, 04's second pair comes for the player:
// shooting after ~23 s. 05's, half as far off, shot down a player still low
// from the strafing.
//
// 04, Scramble: a pass, then a hunt, from the player's start on runway 1.
// Both at 2,000, as fast as 05's hunters, and 48 m up: behind the player
// parked on runway 1, low and level and heading north, so they overtake
// alongside the runway. The first 200 m behind the player's 0x1C and 48 m
// left of its centreline at 0x3F and a half - 32 m beyond the runway's left
// edge; the second on the other side, 48 m right of it, and 384 m behind.
// Each flies on north to its one waypoint, 8 units from its start and
// ~600 m past the player, ~16 s after the start, and there turns back for
// the player, following and shooting at it: strafing it if it is still on
// the ground, ~50 s after the start. 1,500 and ~2.5 km out at first, which
// took them ~90 s to turn and left a player who had taken off and flown
// north far ahead, never to be seen again.
//
// 05, Head on: two fighters hunting from the start, at 2,000, side by side
// 128 m apart, 2.3 km north of the player and 50 m above its 3,000 ft,
// heading south at it. No waypoints: hunters steer for the player.
//
// 04 and 05 send a second pair once the first is down: 04's from 3 km west of
// the player at 2,000 ft heading east, and 05's from 1.5 km south of it at
// 3,000 ft heading north; both hunt from the start. Their rows' starts are
// offsets from the player, x and y, wherever it is when they are sent
// (opponent_step()): from fixed points, as they were, they took a minute to
// reach one that had followed the first pair away. 04's at 2 km, with the
// pair that shot the player up only just down, was much harder.
//
// 06, Big week: a bomber pair three times over (kOpponentWaves), on 02's
// last two waypoints. They come south at 1,750 from 3.3 km north of the city,
// 02's formation, cross it after ~30 s and leave over the south edge after
// ~80 s. The player starts 2.6 km south of them, 320 m to the side and
// 1,000 ft under them, heading north. Two of them must go down: three, at fifteen
// hits each, is more than the time they are there allows.
//
// 07, Way home: two patrols in turn, each a pair in trail at 1,700 on a line
// it flies back and forth, Provoked: attacking once fired upon or once the
// player is within kOpponentSpot, and giving up out of kOpponentGiveUp
// (kOpponentStray). The first across the way home from runway 2's side, 6 km
// of x 0x48, the second 1.2 km west of runway 1, on 4 km of y 0x48 - where
// the approach passes it. Flown straight home, the first sees the player at
// ~40 s and gives up, and the second sees it on the approach. The
// goal is to land: fmission.cc starts it at that.
//
// 08, Turkey shoot: a fighter pair in trail, 400 m apart, flying runway 2's
// circuit, 4 km by 1.8 km, at 1,000 ft and 1,600, on a path they never
// leave: three pairs in turn, five of the six to go down. 120 rounds are a
// tight fit for 50 hits; landing on runway 2 rearms. The player starts on the
// circuit, 900 m behind the second.
//
// 09, Unarmed escape: a pair hunting from either side, 1 km north and 1 km
// south of the player and 2 km ahead of it, the one heading south and the
// other north, at 1,800 against its 2,176 and full throttle's ~2,500. They
// turn in across its way: flown straight home at full throttle it takes one
// to four hits, at cruise doing nothing it is shot down. Outrun by
// kOpponentGiveUp they give up: ~2.7 min at full throttle, under a minute
// short of home. Farther than that ahead, they would give up at the start.
// The player has no rounds (gun.cc). *Until 2026-11-07* the pair started
// 450 m behind it, inside their guns' reach, and hit it at once.
//
// 10, Combat patrol: at 6,000 ft, a pair at 2,400 hunting from 1.2 km behind:
// just under full throttle's ~2,500, as the arcade flight model has no dive
// past it to extend in. At 2,700 they caught a player running from them.
// Then 05's second pair, 3,000 ft under where the fight began: another at
// 6,000 ft and 2,400 was beaten once in 255 flights (test/mission_test.cc).
//
// 11, Gauntlet: 05's two pairs and 04's second one, all six to go down, met
// from the side rather than head-on. 120 rounds are few for six.
//
// 12, Bingo fuel: 07's second patrol, 1.2 km west of runway 1, but not giving
// up: it is between the player and home, which has under half a tank. Then
// 04's second pair.
//
// The pairs are rows, of kOpponentPairs and kOpponentPaths alike, and
// kOpponentWaves says which each mission sends.
#ifdef __FPILOT_EXTENDED__
static const uint8_t kOpponentRows = 16;
#else
static const uint8_t kOpponentRows = 15;
#endif
static const opponent_pair_t kOpponentPairs[kOpponentRows] = {
    {4, 3, 1750},               // 0: 01's recon and escort.
    {3, 1, 1500},               // 1: 02's bombers.
    {0, kOpponentNoFail, 0},    // 2: 03's parked pair.
    {1, kOpponentNoFail, 2000}, // 3: 04's pass.
    {0, kOpponentNoFail, 2000}, // 4: 04's second pair, from the west.
    {0, kOpponentNoFail, 2000}, // 5: 05's head-on pair.
    {0, kOpponentNoFail, 2000}, // 6: 05's second pair, from the south.
    {2, kOpponentNoFail, 1750}, // 7: 06's bombers.
    {2, kOpponentNoFail, 1700}, // 8: 07's first patrol.
    {2, kOpponentNoFail, 1700}, // 9: 07's second patrol.
    {4, kOpponentNoFail, 1600}, // 10: 08's square.
    {0, kOpponentNoFail, 1800}, // 11: 09's hunters.
    {0, kOpponentNoFail, 2400}, // 12: 10's hunters (boom-and-zoom aces).
    {2, kOpponentNoFail, 1800}, // 13: 12's patrol.
    {3, 1, 1400},               // 14: 02's second bombers.
#ifdef __FPILOT_EXTENDED__
    {0, kOpponentNoFail, 1950}, // 15: 14's runway 2 flak defenders.
#endif
};
static const opponent_path_t kOpponentPaths[kOpponentRows][kOpponentMax] = {
    // 0: 01's recon, and its escort.
    {{kOpponentOneWay | kOpponentBomber | kOpponentPath | kOpponentSouth, 0,
      0x7E00, 0x6000, kOpponent5000Ft},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentSouth, 0,
      0x9000, 0x6000, kOpponent5000Ft}},
    // 1: 02's bombers.
    {{kOpponentOneWay | kOpponentBomber | kOpponentHunt | kOpponentSouth, 4,
      0x4800, 0x4000, kOpponent3000Ft},
     {kOpponentOneWay | kOpponentBomber | kOpponentHunt | kOpponentSouth, 7,
      0x48C8, 0x3F6A, kOpponent3500Ft}},
    // 2: 03's parked pair.
    {{kOpponentParked | kOpponentFighter | kOpponentPath | kOpponentEast, 0,
      0x5C9C, 0xC096, 0x000A},
     {kOpponentParked | kOpponentFighter | kOpponentPath | kOpponentEast, 0,
      0x5D64, 0xC096, 0x000A}},
    // 3: 04's pass.
    {{kOpponentOneWay | kOpponentFighter | kOpponentPass | kOpponentNorth, 10,
      0x1A70, 0x3FE0, 0x0060},
     {kOpponentOneWay | kOpponentFighter | kOpponentPass | kOpponentNorth, 11,
      0x1900, 0x3F20, 0x0060}},
    // 4: 04's second pair, from the west: an offset from the player.
    {{kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentEast, 0,
      0x0000, 0x1800, kOpponent2000Ft},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentEast, 0,
      0x0000, 0x1900, kOpponent2000Ft}},
    // 5: 05's head-on pair.
    {{kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentSouth, 0,
      0x4200, 0x9000, 0x0660},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentSouth, 0,
      0x4200, 0x9100, 0x0660}},
    // 6: 05's second pair, from the south: an offset from the player.
    {{kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentNorth, 0,
      0xF400, 0x0000, 0x0660},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentNorth, 0,
      0xF400, 0x0100, 0x0660}},
    // 7: 06's bombers, on 02's last two waypoints.
    {{kOpponentOneWay | kOpponentBomber | kOpponentPath | kOpponentSouth, 5,
      0x1A00, 0x6800, kOpponent3000Ft},
     {kOpponentOneWay | kOpponentBomber | kOpponentPath | kOpponentSouth, 8,
      0x1AC8, 0x676A, kOpponent3500Ft}},
    // 8: 07's first patrol (3.2 km south of start, room to flank around it).
    {{kOpponentLoop | kOpponentFighter | kOpponentProvoked | kOpponentStray |
          kOpponentWest,
      12, 0x4300, 0x7000, kOpponent3000Ft},
     {kOpponentLoop | kOpponentFighter | kOpponentProvoked | kOpponentStray |
          kOpponentWest,
      12, 0x4300, 0x6E00, kOpponent3000Ft}},
    // 9: 07's second patrol.
    {{kOpponentLoop | kOpponentFighter | kOpponentProvoked | kOpponentStray |
          kOpponentSouth,
      14, 0x3800, 0x4800, kOpponent2000Ft},
     {kOpponentLoop | kOpponentFighter | kOpponentProvoked | kOpponentStray |
          kOpponentSouth,
      14, 0x3A00, 0x4800, kOpponent2000Ft}},
    // 10: 08's square.
    {{kOpponentLoop | kOpponentFighter | kOpponentPath | kOpponentNorth, 16,
      0x6000, 0xB800, 0x0200},
     {kOpponentLoop | kOpponentFighter | kOpponentPath | kOpponentNorth, 16,
      0x5D00, 0xB800, 0x0200}},
    // 11: 09's hunters, wider and outside frame-0 FOV (2.2 km E, +/-1.5 km N/S).
    {{kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentStray |
          kOpponentSouth,
      0, 0x2C00, 0x8F00, kOpponent2000Ft + 0x20},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentStray |
          kOpponentNorth,
      0, 0x1400, 0x8F00, kOpponent2000Ft + 0x20}},
    // 12: 10's hunters.
    {{kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentNorth, 0,
      0x3700, 0xA000, 0x0C40},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentNorth, 0,
      0x3700, 0xA100, 0x0C40}},
    // 13: 12's patrol, on the line of 07's second.
    {{kOpponentLoop | kOpponentFighter | kOpponentProvoked | kOpponentSouth,
      14, 0x3400, 0x4800, kOpponent2000Ft},
     {kOpponentLoop | kOpponentFighter | kOpponentProvoked | kOpponentSouth,
      14, 0x3600, 0x4800, kOpponent2000Ft}},
    // 14: 02's second bombers, the first's way over again.
    {{kOpponentOneWay | kOpponentBomber | kOpponentHunt | kOpponentSouth, 4,
      0x4800, 0x4000, kOpponent3000Ft},
     {kOpponentOneWay | kOpponentBomber | kOpponentHunt | kOpponentSouth, 7,
      0x48C8, 0x3F6A, kOpponent3500Ft}},
#ifdef __FPILOT_EXTENDED__
    // 15: 14's runway 2 flak defenders, heading west into the approaching player.
    {{kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentWest, 0,
      0x6000, 0xBF00, kOpponent2000Ft + 0x20},
     {kOpponentLoop | kOpponentFighter | kOpponentHunt | kOpponentWest, 0,
      0x5F00, 0xBF00, kOpponent2000Ft + 0x20}},
#endif
};

// The waves: each mission's rows in the order sent, one byte a pair - its
// row - with kOpponentLastWave on the mission's last, and on its first the
// aircraft that must go down, kOpponentNeedShift up, where it is not all of
// them (opponent_targets_down()). The next pair comes once none of the last
// is flying or falling and its smoke is gone (opponent_step()).
static const uint8_t kOpponentLastWave = 0x80;
static const uint8_t kOpponentNeedShift = 4;
static const uint8_t kOpponentRowMask = 0x0F;
static const uint8_t kOpponentWaves[] = {
    0 | kOpponentLastWave, // 01
    1,
    14 | kOpponentLastWave, // 02
    2,
    4 | kOpponentLastWave, // 03
    3,
    4 | kOpponentLastWave, // 04
    5,
    6 | kOpponentLastWave, // 05
    7 | 2 << kOpponentNeedShift,
    7,
    7 | kOpponentLastWave, // 06
    8,
    9 | kOpponentLastWave, // 07
    10 | 5 << kOpponentNeedShift,
    10,
    10 | kOpponentLastWave, // 08
    11 | kOpponentLastWave, // 09
    12,
    6 | kOpponentLastWave, // 10
    5,
    4,
    6 | kOpponentLastWave,  // 11
    13,
    4 | kOpponentLastWave, // 12
#ifdef __FPILOT_EXTENDED__
    1,
    4 | kOpponentLastWave, // 13: night bombers + west interceptors
    15,
    4 | kOpponentLastWave, // 14: runway 2 flak defenders + west fighters
    12 | kOpponentLastWave, // 15: high-altitude boom-and-zoom ace duel
    7 | 4 << kOpponentNeedShift,
    6 | kOpponentLastWave, // 16: night raid bombers + south escorts (all 4)
#endif
};
static_assert(kOpponentRows <= kOpponentRowMask + 1, "a row fits its bits");

// Every path's waypoints, at its opponent_path_t::wp: 01's recon, 02's two
// bombers - whose last two each 06's take - 04's one each, 07's patrols' two
// each and 08's square. A pair in trail shares its leader's.
// test/opponent_test.cc appends its own paths' after the missions', through
// OPPONENT_TEST_WP_N/X/Y; nothing else does.
static const uint8_t kOpponentWpCount = 20;
#ifndef OPPONENT_TEST_WP_N
#define OPPONENT_TEST_WP_N 0
#define OPPONENT_TEST_WP_X
#define OPPONENT_TEST_WP_Y
#endif
__striped static const uint16_t
    kOpponentWpX[kOpponentWpCount + OPPONENT_TEST_WP_N] = {
        0x5C00, 0x3000, 0x1000, 0x0000, 0x2800,
        0x1000, 0x0000, 0x28C8, 0x10C8, 0x00C8,
        0x2270, 0x2100, 0x4300, 0x4300, 0x1800,
        0x3800, 0x7000, 0x7000, 0x5000, 0x5000 OPPONENT_TEST_WP_X};
__striped static const uint16_t
    kOpponentWpY[kOpponentWpCount + OPPONENT_TEST_WP_N] = {
        0x6000, 0x6400, 0x6800, 0x6800, 0x4000,
        0x6800, 0x6800, 0x3F6A, 0x676A, 0x676A,
        0x3FE0, 0x3F20, 0x8A00, 0x5C00, 0x4800,
        0x4800, 0xB800, 0xC600, 0xC600, 0xB800 OPPONENT_TEST_WP_Y};

// What the message says when the mission fails: 01's recon gets away, or
// the city is bombed - 02's reach it, or too few of 06's go down.
static const char *const kOpponentFailText[2] = {
    "MISSION FAILED - RECON ESCAPED",
    "MISSION FAILED - CITY BOMBED",
};

// Within this of the player on both axes across the ground, in half metres,
// a Provoked aircraft sees it and attacks: 2 km. Farther than this on
// either, one that strays gives up: 2.5 km.
static const uint16_t kOpponentSpot = 4000;
static const uint16_t kOpponentGiveUp = 5000;

// The turn: vec_turn3_xy()'s small angle, 8 / 256 rad, 1.8 degrees a model
// step at flight_step_shift 0. At 5.9 m a step that is a turn of ~190 m
// radius, a quarter circle in 50 steps. At a larger shift the same angle
// once every 1 << shift steps, not a smaller one every step: below 8 the
// angle's product with a small component truncates to nothing, and the turn
// would come out slower the faster the machine. A fighter in ATTACK turns
// twice as fast, `turn` 2 rather than 1: a turn of about half the radius.
static const int16_t kOpponentTurn = 8;
// Closer than this on both axes, in half metres, and the waypoint is
// reached. No less than the turn's radius: a waypoint inside the circle the
// aircraft is turning on would be circled for ever, and every such circle
// passes within a radius of it.
static const int16_t kOpponentReach = 512;
// --- The flight model (docs/opponent_ai.md §4) -----------------------------
//
// Level, or climbing or descending at one of three slopes, a level each:
// 1/8, 1/4 and 1/2, ~7, ~14 and ~27 degrees, so that the climb rate is the
// speed shifted. The speed keeps to a range by role, and is pulled back to
// the path's speed, the default, by kOpponentLevelAccel a step - the thrust
// and the drag - while a climb takes kOpponentClimbCost off it at level 1,
// twice that a level steeper, and a descent adds as much: gravity. Level 1
// is therefore sustained, settling a step's cost below or above the
// default; the steeper levels run the speed to the end of its range, where
// too slow it cannot climb, nor too fast descend.
//
// The costs are about g sin(slope) at 6.25 steps a second, the speed's
// units being ~41 to 1 m/s: 1.2 m/s2 at level 1 is 8 a step.
static const int16_t kOpponentClimbCost = 8;
static const int16_t kOpponentLevelAccel = 8;
// By climb level + 3, -3 to 3: what a whole step of it does to the speed;
// -4 times this is the 8.8 slope. And after them kOpponentDive's, for its
// slope only, of 3/4: _opponent_fall() never takes a whole step of it.
#ifndef __OSCAR64__
static const int8_t kOpponentClimbSpeed[8] = {
    4 * kOpponentClimbCost, 2 * kOpponentClimbCost,  kOpponentClimbCost,     0,
    -kOpponentClimbCost,    -2 * kOpponentClimbCost, -4 * kOpponentClimbCost,
    6 * kOpponentClimbCost};
#endif
static_assert(kOpponentClimbCost == 8 && kOpponentLevelAccel == 8,
              "8.8 slope is -4 * kOpponentClimbSpeed; opponent_asm.cc");
// Within this of its path's height, in half metres, an aircraft on its path
// flies level: 20 m.
static const int16_t kOpponentPathBand = 40;
static_assert(kOpponentPathBand == 40, "opponent_asm.cc path band");
// The speed's range by role (kOpponentFighter, kOpponentBomber >> 2). The
// fighter's floor is above the player's 1,024 stall.
#ifndef __OSCAR64__
__striped static const uint16_t kOpponentMinSpeed[2] = {1300, 1100};
__striped static const uint16_t kOpponentMaxSpeed[2] = {2800, 2000};
#endif
static_assert(kOpponentClimbCost % kOpponentLevelAccel == 0,
              "the speed moves in whole kOpponentLevelAccel (_opponent_fly())");

// The pitch drawn by climb level + 3: the sine and cosine of the slope's
// angle, atan(1/8), atan(1/4) and atan(1/2), 8.8. Level's cosine (256) is
// unused: _opponent_axes() skips _opponent_rot() there.
// And after them, kOpponentDive's: ~37 degrees nose down, shot down - a
// slope of 3/4, the one _opponent_fall() descends at, so sine 0.6 and
// cosine 0.8.
// kOpponentPitchSin[8] lives in opponent_asm.cc (shared with _opponent_axes).
#ifndef __OSCAR64__
static const uint8_t kOpponentPitchCos[8] = {229, 248, 254, 0,
                                             254, 248, 229, 205};
#endif
static const int8_t kOpponentDive = 4;

// The bank drawn, in stages of 15 degrees, by the stage + 4: cos and sin, 8.8.
// A path's turn rolls to 30 degrees, a hunter's to 60 (_opponent_roll()). The
// sine is the one _opponent_rot() takes, turning left and up towards the turn;
// wings-level's cosine (256) is unused.
#ifndef __OSCAR64__
static const uint8_t kOpponentBankCos[9] = {128, 181, 222, 247, 0,
                                            247, 222, 181, 128};
__striped static const int16_t kOpponentBankSin[9] = {
    222, 181, 128, 66, 0, -66, -128, -181, -222};
#endif

// ATTACK's floors (docs/opponent_ai.md §5), in half metres: a hunter climbs
// back above kOpponentFloor, and stops descending within kOpponentFloorMargin
// of it - more than a step's steepest descent, ~11 at the fighter's
// greatest speed - so it never goes under.
static const int16_t kOpponentFloor = 120;
static const int16_t kOpponentFloorMargin = 16;
// The temporary floor of a strafing run at a player on the ground, 30 m.
static const int16_t kOpponentStrafeFloor = 60;

// The guns (docs/opponent_ai.md §6): a fighter in ATTACK fires a burst of
// three rounds, one every second whole step, from the start of each
// kOpponentGunCycle whole steps that finds the player in front of its nose:
// ~0.8 s of fire and ~3.4 s to the next burst. A bomber's rear gunner keeps
// the same cycle, and fires its burst's rounds at a player behind it.
static const uint8_t kOpponentGunCycle = 26;
// The rear gunner's reach, in half metres on each axis: ~600 m.
static const int16_t kOpponentGunnerReach = 1200;
// Every round's scatter, in the 8.8 of the direction it is fired along, 4
// being ~0.9 degrees: by three random bits for x and for y, so that across
// the line of fire it is up to ~6 degrees, and two for z. At 300 m about
// one round in eight lands, closer in more (test/mission_test.cc).
__striped static const int16_t kOpponentScatter[8] = {-28, -20, -12, -4,
                                                      4,   12,  20,  28};

// The pixel size, planes_frame_t::d, from which an aircraft is drawn in
// kColorOpponentNear: about 620 m at kOpponentKn, and below
// kOpponentNearD - 1, ~720 m, back to kColorOpponentFar.
static const uint8_t kOpponentNearD = 8;

// Smoke: one sprite, behind the last aircraft hit, which gun.cc draws
// (docs/projectiles.md §5). kOpponentNoSmoke when none has been: 0, so that
// the zeroed bss means none.
static const uint8_t kOpponentNoSmoke = 0;
// Frames the smoke lasts: ~2 s after a hit, ~5 s where a downed aircraft
// fell, at the 6-8 a second a stock C64 renders. Frames rather than model
// steps, so a faster machine shows it for less time, not for more frames.
static const uint8_t kSmokeHit = 14;
static const uint8_t kSmokeDown = 35;

// Radio callout cadence (rendered frames, ~7-10 fps on stock C64) and geometry
// thresholds (half-metres).
static const uint8_t kCalloutUnseen = 50;
// 60 ticks of 10 frames = 600 frames (>= 60 s at 10 fps, ~75 s at 8 fps),
// scaled by flight_step_shift.
static const uint8_t kCheckSixCooldown = 60;
static const uint8_t kCheckSixTickFrames = 10;
// Firing distance (~600 m = 1200 half-metres, matching gun reach).
static const uint8_t kCheckSixRangeHi = 5;   // < 1280 half-metres (~640 m)
static const int16_t kCalloutAltBand = 160;  // 80 m (~310 ft)

// --- State ------------------------------------------------------------------

#pragma bss(bss2)
static bool _opponent_on[kOpponentMax];
static const opponent_path_t *_opponent_path[kOpponentMax];
// Both slots' row of kOpponentPairs: a pair is sent whole.
static const opponent_pair_t *_opponent_pair;
// The mission, whether it has failed, and bit i: slot i was shot down, after
// kOpponentHitsToDown hits, a bomber kOpponentBomberHits more. A downed slot
// is neither drawn nor a target.
static uint8_t _opponent_mission;
static bool _opponent_failed;
// The mission's next pair, its index in kOpponentWaves; whether the pair up
// is its last; the aircraft that must go down, or 0 for every one it sends;
// and how many have, each from the hit that shot it down on.
static uint8_t _opponent_wave;
static bool _opponent_last;
static uint8_t _opponent_need;
static uint8_t _opponent_kills;
uint8_t opponent_shot_down;
bool opponent_hidden;
//
// And above those, in the same byte rather than two more: bit i <<
// kOpponentFalling, slot i has been shot down and is falling, in a steep
// dive - and with bit i << kOpponentSpin, spinning - until it hits the
// ground, and only then down. Neither flying nor firing meanwhile, and no
// more hits counted.
// _opponent_down, _opponent_pullup, and _opponent_firing live in
// opponent_asm.cc (bss2).
static const uint8_t kOpponentFalling = 2;
static const uint8_t kOpponentSpin = 4;
// Bit i: slot i is in ATTACK, its mode against the player; clear, it is in
// PATH (docs/opponent_ai.md §3). A hunting slot starts in it.
static uint8_t _opponent_attack;
#ifdef __FPILOT_EXTENDED__
// Bit i: slot i (a high-speed boom-and-zoom ace) is zooming straight and
// climbing for altitude before rolling back over into a diving attack.
static uint8_t _opponent_bnz;
#endif
// An 8-bit xorshift, never 0 once opponent_reset() has run: the rear
// gunners' scatter, and the player's damage (damage.cc).
static uint8_t _opponent_lfsr;
// 1 + the slot trailing smoke - the last one hit - or kOpponentNoSmoke; the
// frames it has left; and the hit/impact flash countdown (2 = yellow, 1 =
// orange, 0 = dark grey).
static uint8_t _opponent_smoke;
static uint8_t _opponent_smoke_t;
static uint8_t _opponent_smoke_flash;
// Target radio callout timers (frames), viewport visibility mask, pending new
// wave flag, and formatted line buffer (bss2).
static uint8_t _opponent_callout_t;
static uint8_t _opponent_six_t;
static uint8_t _opponent_six_sub;
static uint8_t _opponent_in_view;
static bool _opponent_new_wave;
static char _opponent_callout_buf[32];
// _opponent_fresh, _opponent_xyz, _opponent_planes, _opponent_shown, and the
// shared tscratch vectors live in opponent_asm.cc (opponent_asm.h).
static_assert(sizeof(_opponent_fresh) < 256,
              "_opponent_send() clears it by a byte count");
// The airspeed, which the path's speed is now only the default of.
// _opponent_speed lives in opponent_asm.cc (bss2).
// Counts model steps, for the turns at a larger flight_step_shift.
static uint8_t _opponent_substep;
uint8_t opponent_box[kOpponentMax];
// _opponent_pending and _opponent_vis live in opponent_asm.cc (bss2).
// How many of slot i's frames free for a redraw have gone to refills in a
// row (_opponent_draw()).
static uint8_t _opponent_refills[kOpponentMax];
#pragma bss(tscratch)
// opponent_add_sprites()'s: which slots are in view, which of those are in
// the far range (_opponent_world_delta()), and whether a redraw is in flight
// this frame. Statics rather than locals so oscar64's zero page temporaries
// stay inside $0060 (mem.h, tools/check_zeropage.py).
static uint8_t _opponent_seen;
static uint8_t _opponent_far;
static bool _opponent_busy;
#pragma bss(bss)

void opponent_invalidate(void) {
  planes_state_t *st = _opponent_planes;
  planes_layout_t *sh = _opponent_shown;
  for (uint8_t i = 0; i < kOpponentMax; ++i, ++st, ++sh) {
    planes_state_init(st);
    sh->level = kPlaneLevelDot;
  }
  uint8_t k = (uint8_t)sizeof(_opponent_vis);
  do {
    ((uint8_t *)&_opponent_vis)[--k] = 0;
  } while (k != 0);
  _opponent_pending = 0;
  _opponent_in_view = 0;
  // Below I/O, so no banking. Written here all the same, not once at boot:
  // it is in no linker region, so nothing loads or clears it.
  planes_dot_bitmap(_opponent_block(kOpponentBlockDot));
}

static_assert(kOpponentMax == 2, "slot i's mask bit is i + 1");

static inline uint8_t _opponent_bit(uint8_t i) { return (uint8_t)(i + 1); }

static __noinline bool _opponent_live(uint8_t i) {
  return _opponent_on[i] && !(_opponent_down & _opponent_bit(i));
}

#ifndef __OSCAR64__
static void _opponent_pos(uint8_t i, int32_t *p) {
  uint8_t *d = (uint8_t *)p;
  uint8_t o = (uint8_t)(i << 2);
  for (uint8_t c = 0; c < 12; ++c, ++o) {
    if (c == 4 || c == 8) {
      o += 4;
    }
    d[c] = ((const uint8_t *)_opponent_xyz)[o];
  }
}
#endif

bool opponent_target(uint8_t i, int32_t *p) {
  if (!_opponent_live(i)) {
    return false;
  }
  _opponent_pos(i, p);
  return true;
}

// Slot i is down: shot down, into the ground, or into the player. It stops
// where it is, is neither drawn nor a target, counts towards
// WP_TARGETS_DOWN if it did not as it fell, and its smoke hangs there
// kSmokeDown frames. `text` is the message, or null for none.
static __noinline void _opponent_destroy(uint8_t i, const char *text) {
  uint8_t bit = _opponent_bit(i);
  _opponent_down |= bit;
  ++_opponent_kills;
  _opponent_smoke = bit;
  _opponent_smoke_t = kSmokeDown;
  _opponent_smoke_flash = 2;
  msg_show(text);
}

static inline bool _opponent_provoked(uint8_t i) {
  return (_opponent_path[i]->kind & kOpponentBehaviourMask) ==
         kOpponentProvoked;
}

bool opponent_calm(uint8_t i) {
  return _opponent_provoked(i) && !(_opponent_attack & _opponent_bit(i));
}

void opponent_provoke(uint8_t i) {
  if (_opponent_provoked(i)) {
    _opponent_attack |= _opponent_bit(i);
    opponent_hidden = false;
  }
}

void opponent_collide(uint8_t i) {
  // Not one that is falling: it comes down slowly, in front of whoever shot
  // it down, and was what nearly every collision was with.
  if (_opponent_down & (uint8_t)(_opponent_bit(i) << kOpponentFalling)) {
    return;
  }
  flight_status = FLIGHT_CRASH_COLLISION;
  _opponent_destroy(i, nullptr);
}

void opponent_strike(uint8_t i) {
  uint8_t bit = _opponent_bit(i);
  if (_opponent_down & (uint8_t)(bit | bit << kOpponentFalling)) {
    return;
  }
  opponent_provoke(i);
  _opponent_smoke = bit;
  _opponent_smoke_t = kSmokeHit;
  _opponent_smoke_flash = 2;
  if (++_opponent_hits[i] == kOpponentHitsToDown) {
    // Shot down: it falls (_opponent_fall()), and is down when it hits the
    // ground - parked, at once. Half of them spin.
    _opponent_down |= (uint8_t)(bit << kOpponentFalling);
    if (opponent_random() & 1) {
      _opponent_down |= (uint8_t)(bit << kOpponentSpin);
    }
    _opponent_firing &= (uint8_t)~bit;
    _opponent_gun[i] = 0;
    ++_opponent_kills;
    ++opponent_shot_down;
    msg_show("OPPONENT SHOT DOWN");
  }
}

uint8_t opponent_smoke(int32_t *p, int16_t *h) {
  if (_opponent_smoke == kOpponentNoSmoke) {
    return 0;
  }
  uint8_t i = (uint8_t)(_opponent_smoke - 1);
  _opponent_pos(i, p);
  h[0] = _opponent_head[i].x;
  h[1] = _opponent_head[i].y;
  return (uint8_t)(1 + _opponent_smoke_flash);
}

// The slots shot down, on the ground or falling, in bits 0 and 1; what is
// above them is not cleared.
static __noinline uint8_t _opponent_dead(void) {
  return _opponent_down | (uint8_t)(_opponent_down >> kOpponentFalling);
}

// Neither slot flying or parked: each gone, or shot down, if still falling.
static __noinline bool _opponent_none(void) {
  uint8_t dead = _opponent_dead();
  return (!_opponent_on[0] || (dead & 1)) && (!_opponent_on[1] || (dead & 2));
}

bool opponent_none_left(void) { return _opponent_last && _opponent_none(); }

bool opponent_targets_down(void) {
  if (_opponent_failed) {
    return false;
  }
  if (_opponent_need != 0) {
    return _opponent_kills >= _opponent_need;
  }
  return opponent_none_left();
}

static inline uint16_t _opponent_hm(const int32_t *p) {
#ifdef __OSCAR64__
  return *(const uint16_t *)((const uint8_t *)p + 1);
#else
  return (uint16_t)(*p >> 8);
#endif
}

static __noinline uint16_t _opponent_mid(uint8_t a, uint8_t b) {
  uint16_t pa = _opponent_hm(&_opponent_xyz[a]);
  uint16_t pb = _opponent_hm(&_opponent_xyz[b]);
  return pa + (uint16_t)((int16_t)(pb - pa) >> 1);
}

// Moves the targets' navpoint onto them: the one still flying or parked, or
// midway between two - half their difference, which is the short way round
// across the world's edges as long as they are close, as a formation is. Where
// there are none left it stays where they were last.
static void _opponent_track(void) {
  bool l0 = _opponent_live(0), l1 = _opponent_live(1);
  if (l0 || l1) {
    // Navpoints are 8.8 world units, positions 24.8 half metres.
    uint8_t a = l0 ? 0 : 1, b = l1 ? 1 : 0;
    flight_nav_point_x[kOpponentNav] = _opponent_mid(a, b);
    flight_nav_point_y[kOpponentNav] =
        _opponent_mid((uint8_t)(a + kOpponentMax), (uint8_t)(b + kOpponentMax));
  }
}

// The mission's next pair, from kOpponentWaves[_opponent_wave], into both
// slots at their start: everything about the last pair is forgotten.
static __noinline void _opponent_send(void) {
  uint8_t w = kOpponentWaves[_opponent_wave++];
  _opponent_last = (w & kOpponentLastWave) != 0;
  _opponent_down = 0;
  _opponent_attack = 0;
#ifdef __FPILOT_EXTENDED__
  _opponent_bnz = 0;
#endif
  _opponent_pullup = 0;
  _opponent_firing = 0;
  w &= kOpponentRowMask;
  const opponent_path_t *p = &kOpponentPaths[w][0];
  opponent_hidden = (p->kind & kOpponentStray) != 0;
  const opponent_pair_t *q = &kOpponentPairs[w];
  _opponent_pair = q;
  uint8_t k = (uint8_t)sizeof(_opponent_fresh);
  do {
    ((uint8_t *)&_opponent_fresh)[--k] = 0;
  } while (k != 0);
  for (uint8_t i = 0; i < kOpponentMax; ++i, ++p) {
    _opponent_on[i] = p->kind != kOpponentNone;
    if ((p->kind & kOpponentBehaviourMask) == kOpponentHunt) {
      _opponent_attack |= _opponent_bit(i);
    }
    _opponent_path[i] = p;
    const uint16_t *sp = &p->start_x;
    uint8_t c = 3, idx = (uint8_t)(i + 2 * kOpponentMax);
    do {
      --c;
      _opponent_xyz[idx] = (int32_t)sp[c] << 8;
      idx -= kOpponentMax;
    } while (c != 0);
    _opponent_start_head(p, &_opponent_head[i]);
    _opponent_speed[i] = q->speed;
    opponent_box[i] = kOpponentBox;
    if (p->kind & kOpponentBomber) {
      opponent_box[i] = kOpponentBomberBox;
      // Its extra hits: the count starts that many below 0.
      _opponent_hits[i] = (uint8_t)-kOpponentBomberHits;
    }
  }
  _opponent_track();
  opponent_invalidate();
}

void opponent_reset(uint8_t mission) {
  _opponent_mission = mission;
  _opponent_failed = false;
  _opponent_lfsr |= 1;
  _opponent_smoke = kOpponentNoSmoke;
  _opponent_callout_t = kCalloutUnseen;
  _opponent_six_t = 0;
  _opponent_six_sub = 0;
  _opponent_new_wave = false;
  _opponent_substep = 0;
  _opponent_kills = 0;
  opponent_shot_down = 0;
  // Past every earlier mission's waves to its own first.
  uint8_t w = 0;
  while (mission != 0) {
    if (kOpponentWaves[w++] & kOpponentLastWave) {
      --mission;
    }
  }
  _opponent_wave = w;
  _opponent_need =
      (uint8_t)((kOpponentWaves[w] & ~kOpponentLastWave) >> kOpponentNeedShift);
  _opponent_send();
}

// Not outlined, so that oscar64 folds it, gun.cc's _gun_abs() and planes.cc's
// and planes_asm.cc's into one: outlined, its negation was a copy of its own.
#pragma optimize(push, nooutline)
static __noinline uint16_t _opponent_abs(int16_t v) {
  return (uint16_t)(v < 0 ? -v : v);
}
#pragma optimize(pop)

// |d| < r, as one unsigned 16-bit compare in line: in opponent_step() and
// _opponent_close(), faster and smaller than two _opponent_abs() calls.
// d + r - 1 stays inside int16: d is _opponent_toward()'s, within +-16,384.
static inline bool _opponent_within(int16_t d, uint16_t r) {
  return (uint16_t)(d + (int16_t)(r - 1)) < (uint16_t)(2 * r - 1);
}

// a * b + c * d, each in 8.8 with b and d no more than 256: every product
// below, which are all two-term dot products, called rather than written out.
static __noinline int16_t _opponent_dot(int16_t a, int16_t b, int16_t c,
                                        int16_t d) {
  return vec_fastmul8p8(a, b) + vec_fastmul8p8(c, d);
}

// A waypoint coordinate, 8.8 units, less a position, 24.8, in half metres
// and wrapped to 32,768 of them, the world's 128 units along x: the half
// metres' two whole bytes, bits 8-23, with bit 23 dropped and bit 22 taken
// as the sign - a byte move and two 16-bit shifts, not seven 32-bit ones.
// Good to 64 units either way, which is why no leg is that long. Along y the
// world is 256 units, and the same 64 holds. The position is
// _opponent_xyz[idx], read here: passed by value, every call copied its four
// bytes into the parameters, and its top one is never read.
#ifndef __OSCAR64__
static int16_t _opponent_toward(uint16_t w, uint8_t idx) {
  int16_t d = (int16_t)((((int32_t)w << 8) - _opponent_xyz[idx]) >> 8);
  return (int16_t)(d << 1) >> 1;
}

static uint8_t _opponent_steer(uint8_t i) {
  int16_t dx = vec_v.x;
  int16_t dy = vec_v.y;
  int16_t dz = vec_v.z;
  uint8_t cut = 0;
  while (!_opponent_within(dx, 64) || !_opponent_within(dy, 64)) {
    dx >>= 1;
    dy >>= 1;
    dz >>= 1;
    ++cut;
  }
  vec_v.x = dx;
  vec_v.y = dy;
  vec_v.z = dz;
  dx <<= 8;
  dy <<= 8;
  int16_t hx = _opponent_head[i].x, hy = _opponent_head[i].y;
  vec_sx = _opponent_dot(dy, hx, -dx, hy);
  vec_sy = _opponent_dot(dx, hx, dy, hy);
  return cut;
}
#endif

#ifndef __OSCAR64__
// What flight.cc's _flight_move_forward() adds along one axis for a level
// aircraft: the airspeed doubled times the heading's component, shifted by
// the step size after the multiply.
static __noinline void _opponent_move(uint8_t i, uint8_t idx, int16_t h) {
  _opponent_xyz[idx] +=
      flight_step_s(vec_fastmul8p8(h, _opponent_speed[i] << 1));
}

// Both axes across the ground, along slot i's heading.
static __noinline void _opponent_ahead(uint8_t i) {
  _opponent_move(i, i, _opponent_head[i].x);
  _opponent_move(i, (uint8_t)(i + kOpponentMax), _opponent_head[i].y);
}
#endif

// Slot i's airspeed in level flight: its pair's, and for a fighter beside a
// bomber, an escort, kOpponentEscort more, to catch who follows the bomber.
// Mission 01's recon accelerates to max bomber speed once hit.
static const int16_t kOpponentEscort = 256;
static const int16_t kOpponentReconBoost = 150;
static inline bool _opponent_recon_hit(uint8_t i) {
  // Bomber hits start at (uint8_t)-kOpponentBomberHits (251) and wrap to 0
  // on the 5th hit, so < kOpponentHitsToDown means >= 5 hits taken.
  return _opponent_mission == 0 && i == 0 &&
         _opponent_hits[0] < kOpponentHitsToDown;
}
#ifdef __ENABLE_COLOR_SCHEMES__
static inline bool _opponent_night(void) {
  return color_scheme.sky8 == (kColorBlack | 0x08);
}
#else
static inline bool _opponent_night(void) { return false; }
#endif
static int16_t _opponent_cruise(uint8_t i) {
  int16_t v = _opponent_pair->speed;
  if ((_opponent_path[0]->kind & (uint8_t)~_opponent_path[i]->kind) &
      kOpponentBomber) {
    v += kOpponentEscort;
  } else if (_opponent_recon_hit(i)) {
    v += kOpponentReconBoost;
  }
  return v;
}

#ifndef __OSCAR64__
// One step of the flight model for slot i, asked to climb at level `want`,
// descend below 0, or fly level: on a whole step the limits and the speed,
// then on every step the height, the slope's share of the speed. The move
// across the ground is opponent_step()'s, at the speed this leaves. Tables
// rather than shifts by the level: oscar64 shifts by a variable through a
// table of its own and two copies of the loop.
static __noinline void _opponent_fly(uint8_t i, int8_t want, bool whole) {
  int8_t climb = _opponent_climb[i];
  if (whole) {
    // Unsigned: a speed is never below 0, and oscar64's signed compares
    // cost twice the bytes.
    uint16_t speed = (uint16_t)_opponent_speed[i];
    uint16_t cruise = (uint16_t)_opponent_cruise(i);
    uint8_t role = (uint8_t)((_opponent_path[i]->kind & kOpponentBomber) >> 2);
    climb = want;
    if (climb > 0 ? speed <= kOpponentMinSpeed[role]
                  : climb < 0 && speed >= kOpponentMaxSpeed[role]) {
      climb = 0;
    }
    // Back towards the default a whole kOpponentLevelAccel, never part of
    // one: every change to the speed is a multiple of it, starting from the
    // default, so it lands there exactly.
    if (speed < cruise) {
      speed += kOpponentLevelAccel;
    } else if (speed > cruise) {
      speed -= kOpponentLevelAccel;
    }
    _opponent_speed[i] = (int16_t)speed + kOpponentClimbSpeed[climb + 3];
    if (climb == _opponent_climb[i]) {
      _opponent_pitch[i] = climb;
    }
    _opponent_climb[i] = climb;
  }
  if (climb != 0) {
    _opponent_move(i, (uint8_t)(i + 2 * kOpponentMax),
                   (int16_t)(-kOpponentClimbSpeed[climb + 3] * 4));
  }
}

// _opponent_aim and _opponent_break live in opponent_asm.cc (tscratch).

static_assert(kOpponentFloor + kOpponentFloorMargin < 256,
              "floor heights fit in uint8_t");

static __noinline bool _opponent_below(uint8_t i, uint8_t lim) {
  return (int16_t)_opponent_hm(&_opponent_z[i]) < (int16_t)lim;
}

// The climb level a hunting slot i wants, for the player dz above it and
// dx, dy along the ground, all cut down as opponent_step() cuts them for the
// turn, dx and dy to six bits (docs/opponent_ai.md §5): the level whose
// slope comes nearest the player's, from dz against the distance along the
// ground, max + min / 2 of |dx| and |dy|, all in bytes; or, breaking off,
// the steepest away from it. And above `floor`, in half metres.
static __noinline int8_t _opponent_want(uint8_t i, int8_t dx, int8_t dy,
                                        int16_t dz, uint8_t floor) {
  uint16_t az16 = _opponent_abs(dz);
  uint8_t az = az16 > 255 ? 255 : (uint8_t)az16;
  uint8_t ax = (uint8_t)(dx < 0 ? -dx : dx), ay = (uint8_t)(dy < 0 ? -dy : dy);
  // At most 94: 63 + 31.
  uint8_t h = ax > ay ? (uint8_t)(ax + (ay >> 1)) : (uint8_t)(ay + (ax >> 1));
  uint8_t h16 = h >> 4, h8 = h >> 3;
  // From a slope of 1/16, between level 1's 1/8 and none; 3/16, between
  // 1/8 and 1/4; and 3/8, between 1/4 and 1/2.
  int8_t want = 0;
  if (az > h16) {
    want = 1;
    if (az > (uint8_t)(h8 + h16)) {
      want = 2;
      if (az > (uint8_t)((h >> 2) + h8)) {
        want = 3;
      }
    }
  }
  // Breaking off (_opponent_strafe()): away from the player's height at the
  // steepest, over a player level with it or below.
  if (_opponent_break) {
    want = 3;
    dz = -dz;
  }
  if (dz < 0) {
    want = -want;
  }
  if (_opponent_below(i, floor)) {
    if (want < 1) {
      want = 1;
    }
  } else if (want < 0 &&
             _opponent_below(i, (uint8_t)(floor + kOpponentFloorMargin))) {
    want = 0;
  }
  return want;
}

// A hunting slot i's floor, in half metres, and whether it is pulling up
// (docs/opponent_ai.md §5): `dot` and `across` are the player's along and
// across its nose, and `cut` the halvings that took the player's distance
// along the ground under 64 half metres - under 3, nearer than ~130 m; over
// 5, farther than ~1 km. While the player is on the ground and dead ahead,
// within ~14 degrees, a run, down to kOpponentStrafeFloor. It ends at that
// floor, near the player, or once the player is no longer ahead, and the
// slot pulls up: straight on, up to kOpponentFloor and out to ~1 km, then
// round for the next. Under kOpponentFloor for any other reason it pulls up
// too, and in the air that ends at the floor.
//
// Also whether the player is in its guns' cone, in _opponent_aim: within ~7
// degrees of the nose across, and within ~500 m, the cut no more than 4
// halvings; not while pulling up. _opponent_guns() adds the height. And
// whether it breaks off, in _opponent_break: the player in the air and
// ahead, within ~127 m along the ground, the cut no more than 2, if it is
// coming the other way, or ~63 m if not. A collision is a crash (gun.cc),
// and pure pursuit flies a head-on pass into the player; closing at up to
// ~20 m a step head-on, it needs the room, and in a tail chase, at 2-5, it
// would climb away from a player it should follow.
static __noinline uint8_t _opponent_strafe(uint8_t i, int16_t dot,
                                           uint16_t across, uint8_t cut) {
  uint8_t bit = _opponent_bit(i);
  bool ground = flight_on_ground();
  uint8_t floor = (uint8_t)kOpponentFloor;
  if (_opponent_pullup & bit) {
    if (!_opponent_below(i, kOpponentFloor) && (cut > 5 || !ground)) {
      _opponent_pullup &= (uint8_t)~bit;
    }
  } else if (ground && dot > 0 && across < ((uint16_t)dot >> 2) && cut > 2 &&
             !_opponent_below(i, (uint8_t)(kOpponentStrafeFloor +
                                           kOpponentFloorMargin + 1))) {
    floor = (uint8_t)kOpponentStrafeFloor;
  } else if (_opponent_below(i, kOpponentFloor)) {
    _opponent_pullup |= bit;
  }
  _opponent_aim = !(_opponent_pullup & bit) && cut <= 4 && dot > 0 &&
                  across < ((uint16_t)dot >> 3);
  _opponent_break =
      !ground && dot > 0 &&
      (cut <= 1 ||
       (cut == 2 &&
        _opponent_dot(flight_cam.front.x, _opponent_head[i].x,
                      flight_cam.front.y, _opponent_head[i].y) < 0));
  return floor;
}

// Hunting slot i's gun, on a whole step, wanting climb level `want`: the
// cycle counted down, and _opponent_firing's bit set if a round is due and
// the player is in front of the nose - in _opponent_strafe()'s cone across,
// and in height too, the level it flies being the one that points at the
// player. The guns do not aim. gun.cc fires the round (opponent_fires()):
// a call from here, this deep in opponent_step()'s call graph, cost it its
// zero page temporaries.
static __noinline void _opponent_guns(uint8_t i, int8_t want) {
  uint8_t g = _opponent_gun[i];
  if (g != 0) {
    --g;
  }
  if (_opponent_aim && want == _opponent_climb[i]) {
    if (g == 0) {
      g = kOpponentGunCycle;
    }
    if (g >= kOpponentGunCycle - 4 && !(g & 1)) {
      _opponent_firing |= _opponent_bit(i);
    }
  }
  _opponent_gun[i] = g;
}
#endif
static_assert(kOpponentFloor == 120 && kOpponentFloorMargin == 16 &&
                  kOpponentStrafeFloor == 60 && kOpponentGunCycle == 26 &&
                  kOpponentBomber == kOppFlagBomber,
              "opponent_asm.cc AI step constants");

// The next of _opponent_lfsr's 255 values: xorshift 7, 5, 3. A Galois
// LFSR's next is its last shifted by a bit, and a burst's rounds walked.
__noinline uint8_t opponent_random(void) {
  uint8_t r = _opponent_lfsr;
  r ^= (uint8_t)(r << 7);
  r ^= (uint8_t)(r >> 5);
  r ^= (uint8_t)(r << 3);
  _opponent_lfsr = r;
  return r;
}

// Bomber i's rear gunner (docs/opponent_ai.md §6): whether the player is
// behind it and less than kOpponentGunnerReach back, within 45 degrees of
// the tail to either side, and from 45 degrees above the plane of its wings
// to ~10 below: the gun cannot bear on a player well under it. If so, the
// line to the player, in half metres, in _opponent_aim_d, which
// opponent_fires() aims along. Asked from opponent_fires(), under
// gun_step(): under opponent_step() its multiplies cost that a software
// stack frame.
//
// The eye's three axes come through flight.h's kFlightEye, so that a loop can
// take each off in turn: written out, _opponent_camera()'s three 32-bit
// differences were 104 B.
#pragma bss(tscratch)
static vec3_t _opponent_aim_d;
#pragma bss(bss)
static __noinline bool _opponent_gunner(uint8_t i) {
  // The line to the player, an axis at a time, counted down: oscar64
  // unrolls a for loop over three axes.
  int16_t *d = &_opponent_aim_d.x;
  uint8_t c = 3, k = (uint8_t)(i + 2 * kOpponentMax);
  do {
    --c;
    d[c] = _opponent_toward(_opponent_hm(kFlightEye[c]), k);
    k -= kOpponentMax;
  } while (c != 0);
  int16_t dx = d[0], dy = d[1];
  int16_t hx = _opponent_head[i].x, hy = _opponent_head[i].y;
  // Behind, 1 to kOpponentGunnerReach - 1 back, as one unsigned compare.
  uint16_t back = (uint16_t)(-_opponent_dot(dx, hx, dy, hy));
  if ((uint16_t)(back - 1) >= (uint16_t)(kOpponentGunnerReach - 1)) {
    return false;
  }
  // tan 10 degrees, 0.18, as 3/16; then -under <= dz < back as one compare.
  uint16_t under = (back >> 3) + (back >> 4);
  if (_opponent_abs(_opponent_dot(dy, hx, -dx, hy)) >= back ||
      (uint16_t)(d[2] + under) >= back + under) {
    return false;
  }
  // Inside the cone no component is more than 1.42 times `back`, so over
  // twice it each is a fraction under 0.71, 181 in 8.8: the line well under
  // the 512 long vec_normalize() takes, and exact to the eight bits.
  back <<= 1;
  c = 3;
  do {
    --c;
    d[c] = vec_div8p8(d[c], (int16_t)back);
  } while (c != 0);
  return true;
}

// The round leaves at the muzzle velocity, 3 x 256 in gun.cc's sixteenths
// of a metre a step: three times a unit vector, scattered by
// kOpponentScatter on each axis. A fighter's along its nose, the heading
// with the climb's sine for its z; a bomber's gunner's at the player, along
// the line _opponent_gunner() found, vec_normalize()d. Unscattered, a fighter's
// pure pursuit put every round on a player it was chasing, who moves along the
// line of fire. No multiply: the aircraft's own speed, 3-11 m a step against
// the round's 48, and the climb's cosine, 0.89 at the steepest, are left out,
// which the guns not aiming makes nothing of.
static_assert(kGunMuzzle == 3 * 256, "the round is three times the nose");
bool opponent_fires(uint8_t i, int16_t *v) {
  uint8_t bit = _opponent_bit(i);
  if (!(_opponent_firing & bit)) {
    return false;
  }
  _opponent_firing &= (uint8_t)~bit;
  uint8_t r = opponent_random();
  v[0] = kOpponentScatter[r & 7];
  v[1] = kOpponentScatter[(r >> 3) & 7];
  v[2] = kOpponentScatter[(r >> 6) + 2];
  // The direction the scatter is added to, then the sum tripled an axis at a
  // time, counted down: written out, the three took 31 B more. A fighter's
  // heading has no z (it is level), so the climb's sine goes on its own.
  const int16_t *d = &_opponent_head[i].x;
  if (_opponent_path[i]->kind & kOpponentBomber) {
    if (!_opponent_gunner(i)) {
      return false;
    }
    vec_normalize(&_opponent_aim_d);
    d = &_opponent_aim_d.x;
  } else {
    v[2] += kOpponentPitchSin[(uint8_t)(_opponent_climb[i] + 3)];
  }
  uint8_t c = 3;
  do {
    --c;
    int16_t a = v[c] + d[c];
    v[c] = (a << 1) + a;
  } while (c != 0);
  return true;
}

static void _opponent_forget(uint8_t i);

// Slot i is gone: off the map at the end of a one-way path, or given up
// (kOpponentStray). Not down, and nothing of it on screen.
static __noinline void _opponent_gone(uint8_t i) {
  _opponent_on[i] = false;
  if (_opponent_smoke == _opponent_bit(i)) {
    _opponent_smoke = kOpponentNoSmoke;
  }
  _opponent_forget(i);
}

// Whether the player is within r of slot i on both axes across the ground,
// in half metres. An axis at a time, through kFlightEye: written out, the
// two were 99 B.
static __noinline bool _opponent_close(uint8_t i, uint16_t r) {
  uint8_t c = 0;
  do {
    if (_opponent_abs(_opponent_toward(_opponent_hm(kFlightEye[c]), i)) >= r) {
      return false;
    }
    i += kOpponentMax;
  } while (++c < 2);
  return true;
}

// The mission has failed: said once, and WP_TARGETS_DOWN never comes.
static void _opponent_fail(void) {
  if (!_opponent_failed) {
    _opponent_failed = true;
    msg_show(kOpponentFailText[_opponent_mission != 0],
             3 * MSG_DEFAULT_DURATION);
  }
}

// Slot i's heading, turned clockwise by the small angle s / 256.
static __noinline void _opponent_turn_head(uint8_t i, int16_t s) {
  vec3_t *h = &_opponent_head[i];
  vec_turn_xy(s, h);
  vec_normalize(h);
}

// Slot i's wings a stage, 15 degrees, nearer to `bank`, on a whole step: 60
// degrees take ~0.6 s. Drawn only. At once (until 2026-12-16), a hunter
// circling the player went from its side to nearly its whole outline between
// two pictures.
#ifndef __OSCAR64__
static __noinline void _opponent_roll(uint8_t i, int8_t bank) {
  int8_t b = _opponent_bank[i];
  if (b < bank) {
    ++b;
  } else if (b > bank) {
    --b;
  }
  _opponent_bank[i] = b;
}
#endif

// One step of slot i falling. Nothing about it jumps: the nose goes down a
// level every second whole step, from whatever the aircraft was climbing at to
// kOpponentDive, ~37 degrees - the descent always the slope drawn - so one hit
// in level flight takes ~1.3 s to get there, and one hit climbing arcs over
// the top. It goes on turning the way it was, or left: diving, in a lazy curve
// with a 30 degree bank; spinning, with 60 and faster and faster, to a turn in
// ~2.4 s. A quarter turn a step (until 2026-12-16) was a flicker, and at a
// slope of one and a half it was gone from sight too quickly (2026-11-05).
// Its smoke trails it all the way, and where it hits the ground it is down.
//
// The whole steps since the hit are in _opponent_gun, which it has no more
// use for: from 0 (opponent_strike()) to kOpponentFallSteps.
static const uint8_t kOpponentFallSteps = 14;
static_assert(kOpponentDive == 4, "kOpponentClimbSpeed's eighth");
static_assert(kOpponentTurn == 1 << 3 && kOpponentFallSteps << 3 < 128,
              "a spin's turn fits its byte");
static __noinline void _opponent_fall(uint8_t i, bool whole) {
  uint8_t bit = _opponent_bit(i);
  _opponent_smoke = bit;
  _opponent_smoke_t = kSmokeHit;
  if (whole) {
    uint8_t n = _opponent_gun[i];
    if (n < kOpponentFallSteps) {
      _opponent_gun[i] = ++n;
    }
    int8_t climb = _opponent_climb[i];
    if (climb != kOpponentDive && !(n & 1)) {
      if (--climb < -3) {
        climb = kOpponentDive;
      }
      _opponent_climb[i] = climb;
    }
    _opponent_pitch[i] = climb;
    int8_t bank = 2, s = kOpponentTurn;
    if (_opponent_down & (uint8_t)(bit << kOpponentSpin)) {
      s = (int8_t)(n << 3);
      bank = 4;
    }
    if (_opponent_turn[i] < 0) {
      bank = -bank;
    } else {
      s = -s;
    }
    _opponent_roll(i, bank);
    _opponent_turn_head(i, s);
  }
  // Parked, the only aircraft with no speed, it is down where it stands.
  bool down = _opponent_speed[i] == 0;
  if (!down) {
#ifdef __OSCAR64__
    down = _opponent_fly_and_move_asm(i, 0, 0) != 0;
#else
    _opponent_fly(i, 0, false);
    down = _opponent_z[i] <= 0;
    if (!down) {
      _opponent_ahead(i);
    }
#endif
  }
  if (down) {
    _opponent_down &= (uint8_t)~(bit << kOpponentFalling);
    // Counted when it was shot down (opponent_strike()), not again.
    --_opponent_kills;
    _opponent_destroy(i, nullptr);
  }
}

// Both slots' starts, offsets from the player, to where that is. Only the byte
// of whole units is added: the offsets have no other, and it wraps where the
// world does.
static void _opponent_around_eye(void) {
  for (uint8_t i = 0; i < kOpponentMax; ++i) {
#ifdef __OSCAR64__
    ((uint8_t *)&_opponent_x[i])[2] += ((const uint8_t *)&flight_eye_x)[2];
    ((uint8_t *)&_opponent_y[i])[2] += ((const uint8_t *)&flight_eye_y)[2];
#else
    _opponent_x[i] = (_opponent_x[i] + (flight_eye_x & 0xFF0000L)) & 0xFFFFFFL;
    _opponent_y[i] = (_opponent_y[i] + (flight_eye_y & 0xFF0000L)) & 0xFFFFFFL;
#endif
  }
}

#ifdef __FPILOT_EXTENDED__
// Boom-and-zoom state machine for high-speed ace pairs (speed >= 2200):
// after a close pass or losing speed, zoom straight ahead (2 km along heading,
// so cut > 4 suppresses gun bursts) and climb above the player before rolling
// back over into a diving attack. Outlined for size (runs only on ace pairs).
#pragma optimize(push, 0, size, outline)
static const uint16_t kOpponentBnzSpeed = 2200;
static __noinline void _opponent_bnz_steer(uint8_t i) {
  uint8_t bit = _opponent_bit(i);
  if (_opponent_bnz & bit) {
    // Exit zoom once > 1.1 km clear or >= 512 half-m (~1,000 ft) above player.
    // vec_v.z = player_z - own_z, so own_z >= player_z + 512 means vec_v.z <= -512.
    if (!_opponent_close(i, 2200) || (int8_t)(vec_v.z >> 8) <= -2) {
      _opponent_bnz &= (uint8_t)~bit;
      return;
    }
    vec_v.x = _opponent_head[i].x << 3;
    vec_v.y = _opponent_head[i].y << 3;
    vec_v.z += 0x0380;
  } else if (_opponent_close(i, 500) &&
             ((uint16_t)_opponent_speed[i] < 1800 ||
              _opponent_dot(vec_v.x, _opponent_head[i].x, vec_v.y,
                            _opponent_head[i].y) < 0)) {
    _opponent_bnz |= bit;
  }
}
#pragma optimize(pop)
#endif

void opponent_step(void) {
  if (flight_paused || flight_crashed()) {
    return;
  }
  bool turns = (++_opponent_substep & kFlightSubstepMask) == 0;
  // The smoke runs out: this is one call a frame.
  if (_opponent_smoke != kOpponentNoSmoke) {
    if (_opponent_smoke_flash != 0) {
      --_opponent_smoke_flash;
    }
    if (--_opponent_smoke_t == 0) {
      _opponent_smoke = kOpponentNoSmoke;
    }
  }
  // The pair up is gone: the next, once its smoke has cleared - and one that
  // falls trails smoke to the ground (_opponent_fall()), so not before it is
  // there; or, after the last, too few of them down fails the mission.
  if (_opponent_none()) {
    if (!_opponent_last) {
      if (_opponent_smoke == kOpponentNoSmoke) {
        _opponent_send();
        // Hunters sent later are placed around the player, wherever the last
        // pair left it: their row's start is an offset. One test for both
        // slots: no such row mixes a hunter with anything else. 02's bombers
        // hunt too, for their gunners to fire, but keep to their path.
        if (_opponent_attack != 0 &&
            !(_opponent_path[0]->kind & kOpponentBomber)) {
          _opponent_around_eye();
        }
        _opponent_new_wave = true;
        // Wait one render frame so opponent_add_sprites() populates
        // _opponent_in_view before opponent_callout() decides whether the new
        // wave is off-screen.
        _opponent_callout_t = 2;
      }
    } else if (_opponent_kills < _opponent_need) {
      _opponent_fail();
    }
  }
  for (uint8_t i = 0; i < kOpponentMax; ++i) {
    if (!_opponent_live(i)) {
      continue;
    }
    const opponent_path_t *p = _opponent_path[i];
    uint8_t bit = _opponent_bit(i);
    if (_opponent_down & (uint8_t)(bit << kOpponentFalling)) {
      _opponent_fall(i, turns);
      continue;
    }
    // Parked: it stays where it is.
    if ((p->kind & kOpponentKindMask) == kOpponentParked) {
      continue;
    }
    // Wounded opponents trail intermittent dark-grey smoke puffs once heavily
    // damaged (hits 5..9: >=50% on fighters, >=67% on bombers).
    if (turns && _opponent_smoke == kOpponentNoSmoke &&
        (uint8_t)(_opponent_hits[i] - 5) < 5 &&
        (opponent_random() & 7) == 0) {
      _opponent_smoke = bit;
      _opponent_smoke_t = 6;
      _opponent_smoke_flash = 0;
    }
    // A Provoked aircraft that sees the player attacks; one that strays and
    // has lost it gives up. In Night scheme spotting distance is halved.
    if (!(_opponent_attack & bit)) {
      if (_opponent_provoked(i) &&
          _opponent_close(i, _opponent_night() ? (kOpponentSpot >> 1)
                                               : kOpponentSpot)) {
        _opponent_attack |= bit;
        opponent_hidden = false;
      }
    } else if ((p->kind & kOpponentStray) &&
               !_opponent_close(i, kOpponentGiveUp)) {
      _opponent_gone(i);
      continue;
    }

    // What it steers for, relative, in half metres: a fighter in ATTACK, the
    // player; anything else its waypoint at its path's height. A one-way
    // aircraft past its final waypoint keeps flying straight while the player
    // is within kOpponentGiveUp (2.5 km) so bombers never vanish mid-chase.
    bool hunt = (_opponent_attack & bit) && !(p->kind & kOpponentBomber);
    int16_t dx, dy, dz;
    if (hunt) {
      dx = _opponent_toward(_opponent_hm(&flight_eye_x), i);
      dy = _opponent_toward(_opponent_hm(&flight_eye_y),
                            (uint8_t)(i + kOpponentMax));
      dz = (int16_t)_opponent_hm(&flight_eye_z);
    } else {
      // 01's recon dives from 5,000 ft to 4,000 ft once damaged to try to escape.
      dz = _opponent_recon_hit(i) ? (int16_t)0x0800 : (int16_t)p->z;
      uint8_t w = _opponent_next[i];
      if (w >= _opponent_pair->count) {
        if (!_opponent_close(i, kOpponentGiveUp)) {
          _opponent_gone(i);
          continue;
        }
        dx = _opponent_head[i].x;
        dy = _opponent_head[i].y;
      } else {
        uint8_t k = (uint8_t)(p->wp + w);
        dx = _opponent_toward(kOpponentWpX[k], i);
        dy = _opponent_toward(kOpponentWpY[k], (uint8_t)(i + kOpponentMax));
        if (_opponent_within(dx, kOpponentReach) &&
            _opponent_within(dy, kOpponentReach)) {
          // Reached, and the next one is steered for from the next step on.
          if (w == _opponent_pair->fail) {
            _opponent_fail();
          }
          if (++w == _opponent_pair->count) {
            if ((p->kind & kOpponentBehaviourMask) == kOpponentPass) {
              // The pass is over: the player, from the next step on.
              _opponent_attack |= bit;
              w = 0;
            } else if ((p->kind & kOpponentKindMask) != kOpponentOneWay) {
              w = 0;
            } else if (!_opponent_close(i, kOpponentGiveUp)) {
              // Off the map and out of range.
              _opponent_gone(i);
              continue;
            }
          }
          _opponent_next[i] = w;
        }
      }
    }
    vec_v.x = dx;
    vec_v.y = dy;
    vec_v.z = dz - (int16_t)_opponent_hm(&_opponent_z[i]);
#ifdef __FPILOT_EXTENDED__
    if (hunt && (uint16_t)_opponent_pair->speed >= kOpponentBnzSpeed) {
      _opponent_bnz_steer(i);
    }
#endif
#ifdef __OSCAR64__
    uint8_t flags = (uint8_t)((p->kind & kOpponentBomber) |
                              (hunt ? kOppFlagHunt : 0) |
                              (turns ? kOppFlagTurns : 0));
    int16_t turn_angle = _opponent_ai_step_asm(i, flags);
    if (turn_angle != 0) {
      _opponent_turn_head(i, turn_angle);
    }
    if (_opponent_fly_and_move_asm(i, flags, _opponent_cruise(i))) {
      _opponent_destroy(i, "ENEMY CRASHED");
    }
#else
    dz = vec_v.z;
    // On a path, up or down at level 1 to the path's height.
    int8_t want = 0;
    if (dz > kOpponentPathBand) {
      want = 1;
    } else if (dz < -kOpponentPathBand) {
      want = -1;
    }

    // Steer: the waypoint's side of the nose, from the cross product of the
    // heading and the direction to it, and whether it is near enough dead
    // ahead to fly straight, from that against the dot product: within
    // 1 / 32 rad, 1.8 degrees, wider than one step's turn, so a straight leg
    // stays straight. _opponent_steer() halves (dx, dy, dz) in ZP vec_v until
    // |dx|, |dy| < 64 and forms exact 16-bit cross and dot products in ZP
    // vec_sx and vec_sy.
    uint8_t cut = _opponent_steer(i);
    int16_t cross = vec_sx;
    int16_t dot = vec_sy;
    uint16_t across = _opponent_abs(cross);
    // A hunter's height, whether it pulls up, straight ahead, and its guns.
    bool straight = false;
    if (hunt) {
      uint8_t floor = _opponent_strafe(i, dot, across, cut);
      straight = (_opponent_pullup & bit) != 0;
      want = straight ? 1
                      : _opponent_want(i, (int8_t)vec_v.x, (int8_t)vec_v.y,
                                       vec_v.z, floor);
      // Breaking off, it also turns away from the player, whichever way it
      // is - the other side, and never straight on: on its tail near the
      // ground the floor stops it diving clear, and pure pursuit at the
      // player's own speed held it there until they touched.
      if (_opponent_break) {
        cross = -cross;
        dot = -1;
      }
    } else {
      // A bomber's rear gunner, whatever its behaviour: its cone is
      // opponent_fires()'s. Not a fighter's guns: one whose pass ended this
      // step is in ATTACK already but steered for its waypoint, and the
      // player is behind it.
      _opponent_aim = (p->kind & kOpponentBomber) != 0;
    }
    if (turns) {
      _opponent_guns(i, want);
    }
    int8_t turn = 0;
    if (!straight && (dot < 0 || across > ((uint16_t)dot >> 5))) {
      turn = (int8_t)(hunt ? 2 : 1);
      if (cross < 0) {
        turn = -turn;
      }
      // The small-angle turn of vec_turn3_xy(), anticlockwise for a left
      // turn: h += s * left, which is vec_turn_xy()'s clockwise turn by -s,
      // exactly (vec_fastmul8p8() applies the sign last). The step lengthens
      // the vector a little, and the normalisation puts it back.
      if (turns) {
        _opponent_turn_head(i, (int16_t)(-turn * kOpponentTurn));
      }
    }
    // The wings towards the turn, once it has lasted two steps: the one-step
    // corrections on a leg do not flick them.
    if (turns) {
      _opponent_roll(i, turn == _opponent_turn[i] ? (int8_t)(turn << 1) : 0);
    }
    _opponent_turn[i] = turn;

    _opponent_fly(i, want, turns);
    // Into the ground, however unlikely: down, as if shot down.
    if (_opponent_z[i] <= 0) {
      _opponent_destroy(i, "ENEMY CRASHED");
      continue;
    }

    _opponent_ahead(i);
#endif
  }
  _opponent_track();
}

#pragma optimize(push, 0, size, outline)
static __noinline uint8_t _callout_append(uint8_t n, const char *s) {
  while (*s) {
    _opponent_callout_buf[n++] = *s++;
  }
  _opponent_callout_buf[n] = 0;
  return n;
}

static __noinline void _callout_arm_six(void) {
  _opponent_six_t = kCheckSixCooldown;
  _opponent_six_sub = (uint8_t)(kCheckSixTickFrames << flight_step_shift);
}

void opponent_callout(void) {
  if (flight_paused || flight_crashed()) {
    return;
  }
  if (_opponent_six_t != 0 && --_opponent_six_sub == 0) {
    _opponent_six_sub = (uint8_t)(kCheckSixTickFrames << flight_step_shift);
    --_opponent_six_t;
  }
  uint8_t dead = _opponent_dead();
  if ((_opponent_in_view & (uint8_t)~dead) != 0) {
    opponent_hidden = false;
    _opponent_callout_t = kCalloutUnseen;
    _opponent_new_wave = false;
  } else if (_opponent_callout_t != 0) {
    --_opponent_callout_t;
  }
  bool want_periodic = _opponent_callout_t == 0 && !msg_active();
  if ((_opponent_six_t != 0 || _opponent_new_wave) && !want_periodic) {
    return;
  }

  uint8_t skip = dead | _opponent_in_view;
  uint8_t best_i = kOpponentMax;
  uint8_t best_clock = 0;
  uint16_t best_dist = 0xFFFF;
  int16_t best_dz = 0;
  bool best_six = false;
  for (uint8_t i = 0; i < kOpponentMax; ++i) {
    if (!_opponent_on[i] || (skip & _opponent_bit(i)) != 0) {
      continue;
    }
    int16_t tx = _opponent_toward(_opponent_hm(&flight_eye_x), i);
    int16_t ty = _opponent_toward(_opponent_hm(&flight_eye_y),
                                  (uint8_t)(i + kOpponentMax));
    // _opponent_toward returns player - opponent, so < -band means target high.
    int16_t dz = _opponent_toward(_opponent_hm(&flight_eye_z),
                                  (uint8_t)(i + 2 * kOpponentMax));
    uint16_t dist = _opponent_abs(tx) + _opponent_abs(ty);
    int8_t rel = 0;
    if (dist != 0) {
      rel = (int8_t)(_get_heading(tx, ty) + kHeadingMax / 2 -
                     flight_true_heading);
      if (rel >= (int8_t)kHeadingMax) {
        rel -= kHeadingMax;
      } else if (rel < 0) {
        rel += kHeadingMax;
      }
    }
    uint8_t clock = (uint8_t)((uint8_t)(rel + 2) >> 2);
    if (clock == 0) {
      clock = 12;
    }
    bool in_six = clock == 6 && _opponent_speed[i] != 0 &&
                  (uint8_t)(dist >> 8) < kCheckSixRangeHi &&
                  (uint8_t)((uint16_t)(dist + _opponent_abs(dz)) >> 8) <
                      kCheckSixRangeHi;
    if (in_six && _opponent_six_t == 0 && !_opponent_new_wave) {
      opponent_hidden = false;
      msg_show("CHECK SIX!");
      _callout_arm_six();
      _opponent_callout_t = kCalloutUnseen;
      return;
    }
    if (dist < best_dist) {
      best_dist = dist;
      best_i = i;
      best_clock = clock;
      best_dz = dz;
      best_six = in_six;
    }
  }
  if (opponent_hidden || !want_periodic || best_i == kOpponentMax) {
    return;
  }
  if (_opponent_new_wave && best_six) {
    _callout_arm_six();
  }
  uint8_t n = _callout_append(
      0, _opponent_new_wave ? "NEW WAVE AT " : "TARGET ");
  _opponent_new_wave = false;
  if (best_clock >= 10) {
    _opponent_callout_buf[n++] = '1';
    best_clock -= 10;
  }
  _opponent_callout_buf[n++] = (char)('0' + best_clock);
  n = _callout_append(n, " O'CLOCK");
  if (best_dz < -kCalloutAltBand) {
    _callout_append(n, " HIGH");
  } else if (best_dz > kCalloutAltBand) {
    _callout_append(n, " LOW");
  }
  msg_show(_opponent_callout_buf);
  _opponent_callout_t = kCalloutUnseen;
}
#pragma optimize(pop)

// Slot i is off screen, or only the dot, so its block sets no longer show
// what it looks like. Until a new silhouette is filled it is shown as the
// dot, never as the bitmap from the last time it was in view: that can be
// any size, and a chase that looked away and back saw one frame of the
// aircraft as close as it had been.
static __noinline void _opponent_forget(uint8_t i) {
  uint8_t bit = _opponent_bit(i);
  _opponent_shown[i].level = kPlaneLevelDot;
  // A projection still to be filled is a bitmap that was never drawn, so
  // nothing may come from the cache against it.
  if (_opponent_pending & bit) {
    _opponent_pending &= (uint8_t)~bit;
    _opponent_planes[i].key_valid = false;
  }
}

// Seven sprites for the stack (sprites.h kSpriteTerrainSlots), and two
// aircraft at 2 x 2 would take eight: the farther would be dropped whole.
// So while both are in view the farther is held to two sprites, which
// changes nothing unless it is within ~115 m (kViewTwo). The back view's fin
// takes 0 and 1 (sprites.cc kSpriteFinCount), which leaves the stack six.
// The smoke - an aircraft's, or where a round hit the ground - and a tracer
// (gun.cc) take one each: four and two still fit in front with one of them,
// not with both, nor behind with either - and then both aircraft are held
// to two. Which is nearer goes by depth, and changes
// only once the other is an eighth nearer, so that two at about the same
// range do not trade sizes every frame; one in the far range is the farther.
// Sets _opponent_capped when both slots are in view.
#ifndef __OSCAR64__
static __noinline void _opponent_cap(void) {
  uint8_t extra =
      (uint8_t)(_opponent_smoke != kOpponentNoSmoke || gun_puff_up()) +
      (uint8_t)gun_tracer_up();
  bool cap_all = extra > (view_state == VIEW_BACK ? 0 : 1);
  if (_opponent_far == 1 || _opponent_far == 2) {
    _opponent_nearer = _opponent_far & 1;
  } else {
    uint8_t n = _opponent_nearer, o = n ^ 1;
    uint16_t dn = (uint16_t)_opponent_cs[n].x;
    if ((uint16_t)_opponent_cs[o].x < dn - (dn >> 3)) {
      _opponent_nearer = o;
    }
  }
  uint8_t capped = cap_all ? 3 : _opponent_bit(_opponent_nearer ^ 1);
  planes_state_t *st = _opponent_planes;
  for (uint8_t i = 0; i < kOpponentMax; ++i, ++st) {
    uint8_t bit = _opponent_bit(i);
    if ((capped & bit) && !(_opponent_capped & bit)) {
      if (st->lay.level != kPlaneLevelDot && st->lay.cols + st->lay.rows > 2) {
        _opponent_forget(i);
        st->lay.level = kPlaneLevelDot;
        st->key_valid = false;
      }
    }
  }
  _opponent_capped = capped;
}
#endif

// Viewport frustum reach around an aircraft at camera-space depth x > 64:
// every part of it is within r = kPlaneMaxRadius / 2 eighth metres of c, so
// no part is inside an edge at tangent t if |y| - r * (1 + t) > t * x, with
// t = 160 / 256 = 1/2 + 1/8 across and 56 / 256 = 1/4 - 1/32 up and down
// (vec_project()), plus 4 pixels (x / 64) for expanded pixels' rounding.
static const uint16_t kOpponentRadius = kPlaneMaxRadius * kOpponentKn / 128;
static const uint16_t kOpponentReachX = kOpponentRadius * 13 / 8 + 2;
static const uint16_t kOpponentReachZ = kOpponentRadius * 39 / 32 + 2;
static_assert(kOpponentReachX == 135 && kOpponentReachZ == 101,
              "frustum reach constants");

static uint8_t _opponent_world_delta(uint8_t i) {
  uint8_t range = kOpponentNear;
  uint8_t k = i;
  uint16_t fd[3];
  int8_t fs[3];
  for (uint8_t c = 0; c < 3; ++c, k += kOpponentMax) {
    int32_t d = _opponent_xyz[k] - *kFlightEye[c];
    fd[c] = (uint16_t)d;
    uint8_t u = (uint8_t)(d >> 16);
    if (c == 0) {
      u &= 0x7F;
      if (u & 0x40) {
        u |= 0x80;
      }
    }
    int8_t s = (int8_t)u;
    fs[c] = s;
    if (s >= 32 || s < -31) {
      return kOpponentOut;
    }
    if (s >= 16 || s < -15) {
      range = kOpponentFar;
    }
  }
  for (uint8_t c = 0; c < 3; ++c) {
    uint16_t f = fd[c];
    uint16_t v = ((uint16_t)(uint8_t)fs[c] << 8) | (f >> 8);
    if (range == kOpponentNear) {
      v = (v << 2) | ((uint8_t)f >> 6);
    }
    (&vec_v.x)[c] = (int16_t)v;
  }
  return range;
}

#ifndef __OSCAR64__
static inline uint8_t _opponent_camera(uint8_t i) {
  uint8_t range = _opponent_world_delta(i);
  if (range != kOpponentOut) {
    vec_transform_inv(&world_cam, &vec_v, &_opponent_c);
  }
  return range;
}
#endif

// Slot i's body axes in camera space, in _opponent_axes_m, as planes_project()
// reads them: only their screen components, y and z, which are each a dot
// product with world_cam's left and up. The heading is level, so the front and
// left have no z and the up is the world's, whose products are world_cam's own
// z components. Then the pitch, while climbing or descending: front and up
// turned about the left by the slope's angle (kOpponentPitchSin/Cos), the
// left staying level. Then the bank, while turning: left and up turned about
// the front by up to 60 degrees, towards the turn.
#pragma bss(tscratch)
static planes_frame_t _opponent_f;
#ifndef __OSCAR64__
// The pair _opponent_rot() turns, statics rather than parameters or locals:
// oscar64's zero page temporaries have no room to spare on this chain.
static int16_t _opponent_ra, _opponent_rb;
#endif
#pragma bss(bss)

#ifndef __OSCAR64__
// Turns the pair (_opponent_ra, _opponent_rb) by the angle whose cosine and
// sine, 8.8, are c (< 256) and s (< 256): a' = c a + s b, b' = c b - s a, with
// the < 256 trig factor first so vec_fastmul8p8 takes its short path.
static __noinline void _opponent_rot(uint8_t c, int16_t s) {
  int16_t a = _opponent_ra;
  _opponent_ra = _opponent_dot(c, a, s, _opponent_rb);
  _opponent_rb = _opponent_dot(c, _opponent_rb, -s, a);
}

static void _opponent_axes(uint8_t i) {
  int16_t hx = _opponent_head[i].x, hy = _opponent_head[i].y;
  uint8_t bank = (uint8_t)(_opponent_bank[i] + 4);
  uint8_t pitch = (uint8_t)(_opponent_pitch[i] + 3);
  // y, then z: the products with world_cam's left, then with its up.
  const vec3_t *row = &world_cam.left;
  int16_t *out = &_opponent_axes_m.front.y;
  for (uint8_t c = 0; c < 2; ++c, ++row, ++out) {
    // Nose up, the front rises and the top tips back: front (c h, s), up
    // (-s h, c), h the level heading.
    _opponent_ra = _opponent_dot(row->x, hx, row->y, hy);
    _opponent_rb = row->z;
    if (pitch != 3) {
      _opponent_rot(kOpponentPitchCos[pitch], kOpponentPitchSin[pitch]);
    }
    out[0] = _opponent_ra;
    // Banked left, the left wing goes down and the top towards the left.
    _opponent_ra = _opponent_dot(row->x, -hy, row->y, hx);
    if (bank != 4) {
      _opponent_rot(kOpponentBankCos[bank], kOpponentBankSin[bank]);
    }
    out[3] = _opponent_ra;
    out[6] = _opponent_rb;
  }
}

static inline void _opponent_axes(uint8_t i, mat3_t *axes) {
  _opponent_axes(i);
  *axes = _opponent_axes_m;
}
#endif

// Per-frame path: the outliner (-Oo) would trade cycles for bytes here.
#pragma optimize(push, nooutline)

static_assert(kOpponentMax == 2, "the slots' turns below are written for two");
static_assert(kOpponentReachZ == 101 && kOpponentReachX == 135,
              "opponent_asm.cc _opponent_cull_slot frustum constants");

static __noinline bool _opponent_in_lim(int16_t v, uint16_t lim) {
  return (uint16_t)((uint16_t)v + lim) <= (uint16_t)(lim << 1);
}

// Which aircraft are in view, and where: bit i of the result for slot i, and
// its camera-space position in _opponent_cs[i]. Camera-space x, z and y are
// formed one row at a time with depth and frustum rejects interleaved, so an
// aircraft behind the camera skips six multiplies and one above or below the
// narrow viewport skips three.
static __noinline uint8_t _opponent_cull(void) {
  uint8_t seen = 0, far = 0;
  vec3_t *cs = _opponent_cs;
  for (uint8_t i = 0; i < kOpponentMax; ++i, ++cs) {
    if (!_opponent_on[i]) {
      continue;
    }
    uint8_t bit = _opponent_bit(i);
    if (!(_opponent_down & bit)) {
      uint8_t range = _opponent_world_delta(i);
      if (range != kOpponentOut) {
        int16_t cx = vec_dot(&world_cam.front, &vec_v);
        if (cx > 64) {
          cs->x = cx;
          int16_t cz = vec_dot(&world_cam.up, &vec_v);
          uint16_t half = (uint16_t)cx >> 1;
          uint16_t quar = half >> 1;
          uint16_t eighth = quar >> 1;
          uint16_t u32 = eighth >> 2;
          uint16_t px4 = u32 >> 1;
          if (_opponent_in_lim(
                  cz, (uint16_t)(quar - u32 + px4 + kOpponentReachZ))) {
            cs->z = cz;
            uint16_t lim_y = (uint16_t)(half + eighth + px4 + kOpponentReachX);
            int16_t cy = vec_dot(&world_cam.left, &vec_v);
            if (_opponent_in_lim(cy, lim_y)) {
              cs->y = cy;
              seen |= bit;
              if (range == kOpponentFar) {
                far |= bit;
              }
              continue;
            }
          }
        }
      }
    }
    _opponent_forget(i);
  }
  _opponent_far = far;
  return seen;
}

#ifndef __OSCAR64__
static void _opponent_latch_shown(uint8_t i) {
  _opponent_shown[i] = _opponent_planes[i].lay;
}

static void _opponent_copy_cs(uint8_t i) { _opponent_c = _opponent_cs[i]; }
#endif

// Slot i, in view at _opponent_cs[i]: its redraw, or the half of one that is
// due, and its offer to the stack. `busy` if another slot has a redraw in
// flight this frame; true if this one starts one.
static __noinline bool _opponent_draw(uint8_t i, bool busy) {
  uint8_t bit = _opponent_bit(i);
  bool started = false;
  bool far = (_opponent_far & bit) != 0;
  bool bomber = opponent_box[i] == kOpponentBomberBox;
  _opponent_set_view(far, (_opponent_capped & bit) != 0, bomber);
  _opponent_copy_cs(i);
  bool seen = planes_centre(&_opponent_view, &_opponent_c, &_opponent_f);
  // The bitmap was cut at the panel for where the aircraft was when it was
  // filled. Once it has risen from there it ends above the panel, so it is
  // filled again at once, if need be besides the other slot's redraw: waiting
  // for that (until 2026-12-16), with two aircraft low in view and the nose
  // coming down, left them a dozen lines short.
  if (seen && ((_opponent_pending & bit) ||
               _opponent_shown[i].level != kPlaneLevelDot)) {
    uint8_t when = (_opponent_pending & bit)            ? kPlaneReslideAlways
                   : !busy && _opponent_refills[i] < 3 ? kPlaneReslideOff
                                                        : kPlaneReslideDeep;
    if (planes_reslide(&_opponent_planes[i & 1], &_opponent_view, &_opponent_f,
                       when)) {
      _opponent_pending |= bit;
      ++_opponent_refills[i];
      started = true;
    }
  }
  if (_opponent_pending & bit) {
    mem_finish_flip();
    _opponent_front ^= bit;
    busy = true;
  }
  // The first block of the set on screen.
  uint8_t front = kOpponentBlockFirst[i];
  if (_opponent_front & bit) {
    front += kOpponentSetBlocks;
  }
  if (_opponent_pending & bit) {
    mmap_set(MMAP_RAM);
    planes_fill(&_opponent_planes[i], _opponent_block(front));
    mmap_set(MMAP_NO_ROM);
    _opponent_pending &= (uint8_t)~bit;
    _opponent_latch_shown(i);
  }
  if (!seen) {
    if (!busy) {
      _opponent_forget(i);
    }
    return started;
  }
  // While `busy` is set (just filled, or another slot owns this frame's
  // redraw), planes_centre() alone places what is already on screen where it
  // is now.
  if (!busy) {
    _opponent_refills[i] = 0;
    if (!planes_begin(&_opponent_planes[i], &_opponent_f)) {
      _opponent_forget(i);
      planes_place(&_opponent_planes[i].lay, &_opponent_view, &_opponent_f);
    } else {
      _opponent_axes(i);
      mem_try_flip();
      planes_project_axes(&_opponent_planes[i], &_opponent_view,
                          &_opponent_axes_m, &_opponent_f);
      mem_try_flip();
      if (_opponent_f.cached) {
        _opponent_latch_shown(i);
      } else {
        _opponent_pending |= bit;
        started = true;
      }
    }
  }
  if (busy || started) {
    planes_place(&_opponent_shown[i], &_opponent_view, &_opponent_f);
  }
  if (_opponent_f.hidden != kPlaneShown) {
    return started;
  }

  uint8_t bitmap = kOpponentBlockDot;
  uint8_t bitmap2 = kSpriteNoBitmap;
  uint8_t flags = 0;
  if (_opponent_f.level != kPlaneLevelDot) {
    bitmap = front;
    if (_opponent_f.rows == 2) {
      bitmap2 = (uint8_t)(front + _opponent_f.cols);
    }
    if (_opponent_f.cols == 2) {
      flags |= kSpriteFlagWide;
    }
    if (_opponent_f.xs == 2) {
      flags |= kSpriteFlagExpandX;
    }
    if (_opponent_f.ys == 2) {
      flags |= kSpriteFlagExpandY;
    }
  }
  // The colour, from the pixel size: near from about 8 pixels across, and
  // back to far below 7, so that a chase holding the range on the line does
  // not flicker.
  if (_opponent_f.d >= kOpponentNearD) {
    _opponent_near |= bit;
  } else if (_opponent_f.d < kOpponentNearD - 1) {
    _opponent_near &= (uint8_t)~bit;
  }
  // Near, its own colour is its box's low nibble (opponent.h), or the active
  // colour scheme's per-role colours when colour schemes are enabled.
#ifdef __ENABLE_COLOR_SCHEMES__
  uint8_t color =
      (_opponent_near & bit)
          ? (bomber ? color_scheme.opp_bomber : color_scheme.opp_fighter)
          : color_scheme.opp_far;
#else
  uint8_t color = (_opponent_near & bit) ? opponent_box[i] : kColorOpponentFar;
#endif
  // Depth in the clouds' 1 m units, so that the two sort together.
  if (sprites_stack_add(far ? _opponent_c.x >> 1 : _opponent_c.x >> 3,
                        _opponent_f.x, _opponent_f.y, 0, 0, bitmap, bitmap2,
                        color, flags)) {
    _opponent_in_view |= bit;
  }
  return started;
}

void opponent_add_sprites(void) {
  _opponent_in_view = 0;
  _opponent_seen = _opponent_cull();
  if (_opponent_seen == 3) {
#ifdef __OSCAR64__
    bool smoke = _opponent_smoke != kOpponentNoSmoke || gun_puff_up();
    bool tracer = gun_tracer_up();
    bool cap_all = view_state == VIEW_BACK ? (smoke || tracer)
                                           : (smoke && tracer);
    _opponent_cap_asm(_opponent_far, cap_all ? 1 : 0);
#else
    _opponent_cap();
#endif
  } else {
    _opponent_capped = 0;
    if (_opponent_seen == 0) {
      return;
    }
  }

  // One redraw at a time, across both slots: a slot may start one only on a
  // frame that fills nothing and has not started another, so that the frame
  // pays for one projection or one fill, as it does with one aircraft. A slot
  // kept waiting shows its last bitmap at this frame's centre, as a slot
  // waiting for its fill does. The slot that did not start the last redraw
  // goes first, so the two take turns while both change. The order is fixed
  // before the loop, which sets the next frame's.
  _opponent_busy = _opponent_pending != 0;
  uint8_t first = _opponent_first;
  for (uint8_t n = 0; n < kOpponentMax; ++n) {
    mem_try_flip();
    uint8_t i = n ^ first;
    if ((_opponent_seen & _opponent_bit(i)) &&
        _opponent_draw(i, _opponent_busy)) {
      _opponent_busy = true;
      _opponent_first = i ^ 1;
    }
  }
}

#pragma optimize(pop)
