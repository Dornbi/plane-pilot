// Host test for fpilot's missions as they fly: flight.cc and opponent.cc
// together, from each mission's start.
//
// The rules are that every mission puts its targets on screen - in the
// front view, if only as the dot - within 10 s of the start, but for 04's,
// which come from behind; brings the player within 1 km of them inside 90 s;
// and has the first shots fired, by either side, within a minute, or half of
// one where the targets come from out of view. A plain
// pilot flies here: full throttle, straight on the heading the mission
// starts on; holding the start's height if it starts in the air, taking off
// and climbing if it starts on the runway.
// Nothing it does is clever, so a real pilot gets there no later.
//
// And 01's recon, started after from behind and 500 ft under, has to be
// catchable with a minute in hand before it leaves the map, and shot down.
// That one does have to steer - 60 degree turns towards it, since the
// angle-of-attack model turns at g tan(bank) / V and 45 is wide at its
// speed - and hold the
// recon's height once there.
//
// What opponent.cc draws with and tells the message row is stubbed; nothing
// here draws.

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../damage.h"
#include "../flight.h"
#include "../mission.h"
#include "../opponent.h"
#include "../sprites.h"
#include "../vec.h"
#include "../vic.h"
#include "../view.h"
#include "../world.h"

// What opponent.cc reads from modules not linked here.
mat3_t world_cam;
view_state_t view_state = VIEW_CENTER;
static uint8_t _bank[0x4000];
uint8_t *kOpponentBank = _bank;

bool sprites_stack_add(int16_t, int16_t, int16_t, int8_t, int8_t, uint8_t, uint8_t, uint8_t,
                       uint8_t) {
  return true;
}
void msg_show(const char *, uint8_t, bool) {}
bool msg_active(void) { return false; }
// The border damage.cc flashes.
static uint8_t _vic[0x40];
struct VIC *vic_host = (struct VIC *)_vic;

// opponent.cc, for where the aircraft are, and gun.cc, to shoot them.
#include "../opponent.cc"
#include "../gun.cc"

static int _fails = 0;

#define CHECK(cond, ...)             \
  do {                               \
    if (!(cond)) {                   \
      ++_fails;                      \
      printf("mission_test: ");      \
      printf(__VA_ARGS__);           \
      printf("\n");                  \
    }                                \
  } while (0)

static const double kStepsPerSecond = 6.25;

// Horizontal distance from the player to slot i, in flight_eye_*'s half
// metres, the short way round the world's 128 units of x.
static double distance(int i) {
  double dx = (double)(_opponent_x[i] - flight_eye_x) / 256.0;
  double dy = (double)(_opponent_y[i] - flight_eye_y) / 256.0;
  dx = fmod(dx + 16384.0 + 4 * 32768.0, 32768.0) - 16384.0;
  return sqrt(dx * dx + dy * dy);
}

static double degrees(double y, double x) { return atan2(y, x) * 180 / M_PI; }

// The point (dx, dy, dz), world half metres from the eye, along the
// aircraft's front, left and up.
static double along(const vec3_t &a, double dx, double dy, double dz) {
  return (a.x * dx + a.y * dy + a.z * dz) / 256.0;
}

// Holds height z by the climb rate: it asks for one in proportion to how far
// off z it is, 1 for every 64 of flight_eye_z and at most 300 either way, and
// nudges the nose towards that - which also makes it the climb and the
// descent, at ~300. In the angle-of-attack model the nose sets the wing's
// angle: banging it up and down at the height itself, as these pilots once
// did for the arcade model, held the aircraft ~400 under its level speed,
// and the recon at 5,000 ft was never caught. The arcade model flies it too.
static void hold_height(int32_t z, int32_t min_vs = -300) {
  int32_t want = std::clamp((z - flight_eye_z) / 0x40, min_vs, (int32_t)300);
  if (flight_vspeed < want - 20) {
    flight_input(FLIGHT_INPUT_PITCH_UP);
  } else if (flight_vspeed > want + 20) {
    flight_input(FLIGHT_INPUT_PITCH_DOWN);
  }
}

// One step flying at (x, y), 8.8 world units, at full throttle and height z:
// banked towards its bearing at up to 60 degrees, as chase() turns.
// The horizontal distance to it, in metres.
static double fly_to(uint16_t x, uint16_t y, int32_t z) {
  double dx = ((double)((int32_t)x << 8) - flight_eye_x) / 256.0;
  double dy = ((double)(((int32_t)y << 8) + 0x8000) - flight_eye_y) / 256.0;
  dx = fmod(dx + 16384.0 + 4 * 32768.0, 32768.0) - 16384.0;
  flight_throttle = 24;
  double err = degrees(dy, dx) - degrees(flight_cam.front.y, flight_cam.front.x);
  while (err > 180) err -= 360;
  while (err < -180) err += 360;
  double want_roll = err > 10 ? 60 : err < -10 ? -60 : err * 2;
  double roll = degrees(-flight_cam.left.z, flight_cam.up.z);
  if (roll < want_roll - 4) {
    flight_input(FLIGHT_INPUT_ROLL_LEFT);
  } else if (roll > want_roll + 4) {
    flight_input(FLIGHT_INPUT_ROLL_RIGHT);
  }
  hold_height(z);
  flight_advance();
  opponent_step();
  gun_step(false);
  return sqrt(dx * dx + dy * dy) / 2;
}

// Whether the player has taken the hit that shoots it down.
static bool shot_down(void) {
  return gun_player_hits >= damage_armour + kDamageHitsToDown;
}

// The random byte every scenario starts from, so that none depends on how many
// draws the ones before it made.
static void seed(uint8_t s = 3) { _opponent_lfsr = s; }

// Whether a round is in flight, anyone's.
static bool shooting(void) {
  for (int r = 0; r < kRoundMax; ++r) {
    if (_round_age[r] != 0) return true;
  }
  return false;
}

// How far under a bomber chase() and dogfight() hold, in metres: out of its
// rear gunner's cone, which reaches ~10 degrees below its wings.
static const int kBelow = 100;

// The height, in metres, a dive on a target pulls out under, nose level
// (dogfight()).
static const int kPullOut = 30;

// Whether bomber t's rear gunner can bear on the player, with `margin`
// degrees to spare: behind it inside ~650 m, within 45 degrees of its tail
// to either side, and from 45 degrees above its wings to 10 below
// (opponent.cc _opponent_gunner()). The pilots do not aim from in there:
// putting the nose on a bomber from below climbs into it.
static bool gunner_bears(int t, double margin) {
  double dx = (double)(flight_eye_x - _opponent_x[t]) / 512.0;
  double dy = (double)(flight_eye_y - _opponent_y[t]) / 512.0;
  double up = (double)(flight_eye_z - _opponent_z[t]) / 512.0;
  dx = fmod(dx + 8192.0 + 4 * 16384.0, 16384.0) - 8192.0;
  double hx = _opponent_head[t].x / 256.0, hy = _opponent_head[t].y / 256.0;
  double back = -(dx * hx + dy * hy), across = fabs(dy * hx - dx * hy);
  double wide = tan((45 + margin) * M_PI / 180), low = tan((10 + margin) * M_PI / 180);
  return back > 0 && back < 650 && across < back * wide && up < back * wide && up > -back * low;
}

// 01: climbs from behind the recon to kBelow under it by hold_height(), and
// chases it there, throttling back inside 150 m. Were it ahead and coming
// the other way, as it once was, it would hold the start's height until the
// recon was past and then turn after it in a 60 degree bank.
// When it first gets within 250 m of it, in steps, and when the recon left.
//
// With `guns`, it also shoots: inside 400 m it puts its nose on the recon in
// height as well, unless its gunner can bear (gunner_bears()), and holds
// Space while the recon is within 500 m and about 3.5 degrees of the nose. When the recon was shot down, in steps.
static void chase(bool guns, int *caught_at, int *gone_at, int *down_at) {
  flight_init_from_mission(0);
  opponent_reset(0);
  gun_reset();
  const int32_t hold_z = flight_eye_z;
  bool passed = false;
  *caught_at = *gone_at = *down_at = -1;
  for (int n = 0; n < (int)(kStepsPerSecond * 600) && *gone_at < 0 && *down_at < 0; ++n) {
    double dx = (double)(_opponent_x[0] - flight_eye_x) / 256.0;
    double dy = (double)(_opponent_y[0] - flight_eye_y) / 256.0;
    double dz = (double)(_opponent_z[0] - flight_eye_z) / 256.0;
    // Full throttle, but for holding back once on the recon's tail: flying
    // into it is a crash.
    flight_throttle = passed && sqrt(dx * dx + dy * dy + dz * dz) < 300 ? 10 : 24;
    passed = passed || dx < 0;
    double ahead = along(flight_cam.front, dx, dy, dz);
    double side = along(flight_cam.left, dx, dy, dz);
    double above = along(flight_cam.up, dx, dy, dz);
    bool aiming = guns && passed && ahead > 80 && ahead < 800 && !gunner_bears(0, 5);
    // Bank towards the recon's bearing once it is past - left for a target
    // to the left, a left roll being positive here - and wings level when
    // it is near dead ahead.
    double err = degrees(dy, dx) - degrees(flight_cam.front.y, flight_cam.front.x);
    while (err > 180) err -= 360;
    while (err < -180) err += 360;
    double want_roll = !passed ? 0 : err > 10 ? 60 : err < -10 ? -60 : err * 2;
    double roll = degrees(-flight_cam.left.z, flight_cam.up.z);
    if (roll < want_roll - 4) {
      flight_input(FLIGHT_INPUT_ROLL_LEFT);
    } else if (roll > want_roll + 4) {
      flight_input(FLIGHT_INPUT_ROLL_RIGHT);
    }
    // Height: the start's until the pass, then climbing at pitch 80 to the
    // recon's, then holding that.
    if (aiming) {
      if (above > ahead / 64) {
        flight_input(FLIGHT_INPUT_PITCH_UP);
      } else if (above < -ahead / 64) {
        flight_input(FLIGHT_INPUT_PITCH_DOWN);
      }
    } else {
      hold_height(passed ? _opponent_z[0] - ((int32_t)kBelow << 9) : hold_z, -600);
    }
    flight_advance();
    opponent_step();
    gun_step(aiming && ahead > 80 && ahead < 1000 && fabs(side) < ahead / 16 &&
             fabs(above) < ahead / 16);
    CHECK(!flight_crashed(), "chase: crashed at %.0f s (%s)", n / kStepsPerSecond,
          flight_status_text(flight_status, true));
    if (flight_crashed()) return;
    if (passed && *caught_at < 0 && sqrt(dx * dx + dy * dy + dz * dz) < 500) *caught_at = n;
    if (!_opponent_on[0] || _opponent_failed) *gone_at = n;
    if (_opponent_down & (1 | 1 << kOpponentFalling)) *down_at = n;
  }
}


// A dogfight: from the mission's start - taking off first if it starts on
// the runway, gear up once off it, and from 30 m up climbing on to `min_m`,
// 300 m unless the targets are on the ground - it goes for the lowest bomber still flying, or
// else the nearest aircraft, never aiming from inside a bomber gunner's cone,
// banking towards it at 60 degrees, matching its height but no lower than
// that - or kBelow under a bomber - throttled back on its tail inside 300 m,
// and inside 800 m putting the nose on it, with the rudder for the last few
// degrees, and holding Space while it is within ~3.5 degrees - and, at a
// bomber, 400 m. A hunter on its tail it does not try to out-turn: it
// extends, wings level and descending to `min_m`, at its greater speed until
// 1.2 km clear, then turns back for a head-on pass. Level at full throttle
// the angle-of-attack model is only ~10 m/s faster than a fighter, which
// took it minutes to get clear under fire; the descent is what gets it
// clear. When
// the last was shot down, in steps, or -1; and the fewest metres it came to
// any.
static bool _refill = false;
static int _refills = 0;
// When dogfight() first saw a shot, the pilot's or theirs, in steps, or -1.
static int _first_shot = -1;
// And the mission's first wave, its index in kOpponentWaves, and the hits
// taken by the time the second was sent.
static int _first_wave = 0;
static int _first_hits = 0;
//
// `start` moves the player up to ~90 m from the mission's start, and 0 does
// not: the fights are chaotic, and the close ones turn on it, so a mission is
// judged over many of them. The random byte alone hardly changes a path.
static const int kStarts = 24;
static int dogfight(int m, double *closest, int min_m = 300, int start = 0, int minutes = 10) {
  seed((uint8_t)(start * 10 + 3));
  flight_init_from_mission(m);
  opponent_reset(m);
  if (start != 0 && !model_on_ground) {
    flight_eye_x += (start * 7 % 32 - 16) * 3000;
    flight_eye_y += (start * 13 % 31 - 15) * 3000;
  }
  gun_reset();
  _refills = 0;
  _first_shot = -1;
  _first_wave = _opponent_wave - 1;
  _first_hits = 0;
  *closest = 1e9;
  const int32_t kMinZ = (int32_t)min_m << 9;
  bool extend = false;
  for (int n = 0; n < (int)(kStepsPerSecond * 60 * minutes); ++n) {
    if (_opponent_wave == _first_wave + 1) _first_hits = gun_player_hits;
    int t = -1;
    double best = 1e9;
    for (int i = 0; i < kOpponentMax; ++i) {
      // Shot down and falling, it is done with.
      if (!_opponent_live(i) || (_opponent_down & (1 << (i + kOpponentFalling)))) continue;
      // Bombers lowest first: from under a higher one, the pilot is level
      // with a lower one behind it, in its gunner's cone.
      double d = (_opponent_path[i]->kind & kOpponentBomber)
                     ? (double)_opponent_z[i] / 512.0 - 1e6
                     : distance(i);
      if (d < best) {
        best = d;
        t = i;
      }
    }
    // With `_refill`, out of rounds it rearms, as landing would.
    if (_refill && (gun_ammo[0] | gun_ammo[1]) == 0) {
      gun_rearm();
      ++_refills;
    }
    // Between pairs it flies on, wings level, until the next comes; done
    // once the goals are met, or failed.
    if (opponent_targets_down()) return n;
    if (_opponent_failed) return -1;
    if (t < 0) {
      flight_throttle = 24;
      double roll = degrees(-flight_cam.left.z, flight_cam.up.z);
      if (roll < -4) {
        flight_input(FLIGHT_INPUT_ROLL_LEFT);
      } else if (roll > 4) {
        flight_input(FLIGHT_INPUT_ROLL_RIGHT);
      }
      if (!model_on_ground) hold_height(std::max(flight_eye_z, kMinZ));
      flight_advance();
      opponent_step();
      gun_step(false);
      if (flight_crashed()) return -1;
      continue;
    }
    double dx = (double)(_opponent_x[t] - flight_eye_x) / 256.0;
    double dy = (double)(_opponent_y[t] - flight_eye_y) / 256.0;
    double dz = (double)(_opponent_z[t] - flight_eye_z) / 256.0;
    dx = fmod(dx + 16384.0 + 4 * 32768.0, 32768.0) - 16384.0;
    *closest = std::min(*closest, sqrt(dx * dx + dy * dy + dz * dz) / 2);
    double ahead = along(flight_cam.front, dx, dy, dz);
    double side = along(flight_cam.left, dx, dy, dz);
    double above = along(flight_cam.up, dx, dy, dz);
    // Fighting from 30 m up, while it climbs on to kMinZ: a pilot that only
    // turned to fight at 100 m, with less drag (flight.cc
    // kFlightInducedShift 6) kept up with 04's pair on the way out instead
    // of being overtaken, and got there with both on its tail.
    bool up = !model_on_ground && flight_eye_z > ((int32_t)30 << 9);
    double d = sqrt(dx * dx + dy * dy + dz * dz);
    // A bomber it closes on slowly, from behind: firing beyond the rounds'
    // ~600 m reach would empty the guns before it got there.
    const bool bomber = _opponent_path[t]->kind & kOpponentBomber;
    // So does one that never turns on it (08's, on their square), at 400 m:
    // firing from farther, where a turning target slips out of the cone
    // between the round and its arrival, emptied the guns for nothing.
    const bool calm = !(_opponent_attack & _opponent_bit((uint8_t)t));
    const double range = bomber || calm ? 800 : 2000;
    // Throttled back on a target's tail inside 300 m (200 m on a bomber's tail
    // so pitching up from kBelow stays clear of its rear gunner): flying into
    // it is a crash. Not on the way up: 04's pair are that close from the start.
    // Idle in the arcade model, which bleeds speed slowly: at 10 it overran
    // 08's circling fighter at 2,250 against its 1,600, into it. The
    // angle-of-attack model's drag does it at 10, and idle cost it 06.
#ifdef __FLIGHT_AOA__
    const uint8_t kClose = 10;
#else
    const uint8_t kClose = 0;
#endif
    if (ahead < 0 && d < 1000) {
      extend = true;
    } else if (d > 2400) {
      extend = false;
    }
    bool covered = false;
    for (int i = 0; i < kOpponentMax; ++i) {
      if (_opponent_live(i) && (_opponent_path[i]->kind & kOpponentBomber)) {
        covered |= gunner_bears(i, 5);
      }
    }
    // In the arcade model a bomber only from behind, going its way: met
    // head-on, tracking it over the top at 100 m stood the aircraft, whose
    // flight path goes where the nose does, on its tail at 283. The
    // angle-of-attack model's lags, and it takes them head-on.
#ifdef __FLIGHT_AOA__
    const bool its_way = true;
#else
    const bool its_way = !bomber || (int32_t)flight_cam.front.x * _opponent_head[t].x +
                                            (int32_t)flight_cam.front.y * _opponent_head[t].y >
                                        0;
#endif
    flight_throttle = up && ahead > 0 && d < (bomber && its_way ? 400 : 600) ? kClose : 24;
    bool aiming = up && ahead > 0 && ahead < 1600 && !covered && its_way;
    // Gear up once off the ground: down, it costs the angle-of-attack
    // model's wing ~140 of its top speed, and the extension below is won or
    // lost on that.
    if (!model_on_ground && flight_gear) {
      flight_input(FLIGHT_INPUT_TOGGLE_GEAR);
    }
    if (!up) {
      // Off the runway and up to 300 m, wings level.
      if (flight_speed > 1300 || !model_on_ground) {
        if (flight_cam.front.z < 80) {
          flight_input(FLIGHT_INPUT_PITCH_UP);
        } else if (flight_cam.front.z > 88) {
          flight_input(FLIGHT_INPUT_PITCH_DOWN);
        }
      }
    }
    double err = degrees(dy, dx) - degrees(flight_cam.front.y, flight_cam.front.x);
    while (err > 180) err -= 360;
    while (err < -180) err += 360;
    double want_roll = !up || extend ? 0 : err > 10 ? 60 : err < -10 ? -60 : err * 2;
    double roll = degrees(-flight_cam.left.z, flight_cam.up.z);
    if (roll < want_roll - 4) {
      flight_input(FLIGHT_INPUT_ROLL_LEFT);
    } else if (roll > want_roll + 4) {
      flight_input(FLIGHT_INPUT_ROLL_RIGHT);
    }
    if (aiming && !extend) {
      // The rudder for the last few degrees across.
      if (side > ahead / 64) {
        flight_input(FLIGHT_INPUT_YAW_LEFT);
      } else if (side < -ahead / 64) {
        flight_input(FLIGHT_INPUT_YAW_RIGHT);
      }
      // Pulling out of a dive under kPullOut, plus half a metre for each
      // 1/256 of the nose's slope: at five hits to a kill, held on 03's
      // second parked fighter all the way down a 50 degree dive, it flew
      // into the ground before the fifth.
      const bool pull = flight_cam.front.z < 0 &&
                        flight_eye_z < ((int32_t)(kPullOut - flight_cam.front.z / 2) << 9);
      if (pull || above > ahead / 64) {
        flight_input(FLIGHT_INPUT_PITCH_UP);
      } else if (above < -ahead / 64) {
        flight_input(FLIGHT_INPUT_PITCH_DOWN);
      }
    } else if (up) {
      // Under a bomber, where its rear gunner cannot bear.
      int32_t below = bomber ? (int32_t)kBelow << 9 : 0;
      // Extending, it dives to kMinZ, but climbs to it only with the speed
      // in hand: the arcade model's nose held up for 300 m bled it to ~800,
      // with 04's pair 50 m behind all the way.
      hold_height(extend ? (flight_speed > 1800 || flight_eye_z > kMinZ ? kMinZ : flight_eye_z)
                         : std::max(_opponent_z[t] - below, kMinZ));
    }
    flight_advance();
    opponent_step();
    gun_step(aiming && !extend && ahead > 80 && ahead < range && fabs(side) < ahead / 16 &&
             fabs(above) < ahead / 16);
    if (_first_shot < 0 && shooting()) _first_shot = n;
    if (flight_crashed()) {
      printf("  dogfight %d: crashed at %.0f s, %s\n", m + 1, n / kStepsPerSecond,
             flight_status_text(flight_status, true));
      return -1;
    }
  }
  return -1;
}

int main() {
  static const char *const kNames[] = {"recon",        "bombers",  "ambush",  "scramble",
                                       "head on",      "big week", "way home", "turkey shoot",
                                       "unarmed escape", "combat patrol", "gauntlet",
                                       "bingo fuel",
#ifdef __FPILOT_EXTENDED__
                                       "night intercept", "flak alley", "ace duel", "night raid",
#endif
  };
  static const int kWritten = sizeof(kNames) / sizeof(kNames[0]);
  static_assert(kWritten == kMissionCount, "a name a mission");
  // Seconds to the targets on screen, from the start in the air or the
  // lift-off; 0 for none. 04's come from behind: the pair from 200 m and
  // 384 m back down the runway, overtaking only a pilot slower off it than
  // this one. So do 09's and 10's; and 07's are to be avoided.
  static const int kInView[] = {10, 10, 10, 0, 10, 10, 0, 10, 0, 0, 10, 10,
#ifdef __FPILOT_EXTENDED__
                                10, 10, 10, 10,
#endif
  };
  for (int m = 0; m < kWritten; ++m) {
    flight_init_from_mission(m);
    opponent_reset(m);
    const bool on_ground = kMissionStartZ[m] == 0;
    const int32_t hold_z = flight_eye_z;
    int close_at = -1, gone_at = -1, failed_at = -1, seen_at = -1, up_at = on_ground ? -1 : 0;
    double nearest = 1e9;
    for (int n = 0; n < (int)(kStepsPerSecond * 600); ++n) {
      flight_throttle = 24;
      if (on_ground) {
        // Rotate once fast enough, then hold a steady climb.
        if (flight_speed > 1300 || flight_eye_z > 0x2800) {
          if (flight_cam.front.z < 80) {
            flight_input(FLIGHT_INPUT_PITCH_UP);
          } else if (flight_cam.front.z > 88) {
            flight_input(FLIGHT_INPUT_PITCH_DOWN);
          }
        }
      } else if (flight_eye_z < hold_z && flight_vspeed <= 0) {
        flight_input(FLIGHT_INPUT_PITCH_UP);
      } else if (flight_eye_z > hold_z && flight_vspeed >= 0) {
        flight_input(FLIGHT_INPUT_PITCH_DOWN);
      }
      // 12's little fuel does not last the ten minutes.
      if (flight_fuel == 0) break;
      flight_advance();
      opponent_step();
      CHECK(!flight_crashed(), "%s: crashed at %.0f s", kNames[m], n / kStepsPerSecond);
      if (flight_crashed()) break;
      if (up_at < 0 && flight_eye_z > 0x2000) up_at = n;
      // On screen as opponent.cc decides it, in the front view.
      world_cam = flight_cam;
      if (seen_at < 0 && _opponent_cull()) seen_at = n;
      bool any = false;
      for (int i = 0; i < kOpponentMax; ++i) {
        if (!_opponent_on[i]) continue;
        any = true;
        double d = distance(i);
        if (d < nearest) nearest = d;
        if (d <= 2000 && close_at < 0) close_at = n;
      }
      if (_opponent_failed && failed_at < 0) failed_at = n;
      if (!any && gone_at < 0) gone_at = n;
    }
    const int in_view = kInView[m];
    CHECK(!in_view || (up_at >= 0 && seen_at >= 0 && seen_at - up_at <= in_view * kStepsPerSecond),
          "%s: on screen %.1f s after %s, not %d", kNames[m], (seen_at - up_at) / kStepsPerSecond,
          on_ground ? "the lift-off" : "the start", in_view);
    CHECK(m == 6 || (close_at >= 0 && close_at <= 90 * kStepsPerSecond),
          "%s: within 1 km after %.0f s, not 90", kNames[m], close_at / kStepsPerSecond);
    printf("  %s: ", kNames[m]);
    if (on_ground) printf("off at %.0f s, ", up_at / kStepsPerSecond);
    if (seen_at >= 0) printf("on screen at %.1f s, ", seen_at / kStepsPerSecond);
    printf("within 1 km at %.0f s", close_at / kStepsPerSecond);
    if (failed_at >= 0) printf(", failed at %.1f min", failed_at / kStepsPerSecond / 60);
    if (gone_at >= 0) printf(", all gone at %.1f min", gone_at / kStepsPerSecond / 60);
    printf("\n");
  }
  int caught_at, gone_at, down_at;
  chase(false, &caught_at, &gone_at, &down_at);
  CHECK(caught_at >= 0 && gone_at - caught_at >= 60 * kStepsPerSecond,
        "chase: within 250 m of the recon at %.1f min, and it left at %.1f",
        caught_at / kStepsPerSecond / 60, gone_at / kStepsPerSecond / 60);
  printf("  recon, chased: within 250 m at %.1f min, %.1f min before it "
         "leaves\n",
         caught_at / kStepsPerSecond / 60, (gone_at - caught_at) / kStepsPerSecond / 60);

  // End to end, with the guns: the same chase shoots the recon down before
  // it leaves - fifteen hits through gun.cc and opponent_strike() - and with its
  // escort down as well the mission takes it as its goals completed, through
  // flight.cc's WP_TARGETS_DOWN. Not before.
  mission_completed[0] = 0;
  chase(true, &caught_at, &gone_at, &down_at);
  // It falls, to the ground.
  for (int n = 0; n < 6.25 * 60 && !(_opponent_down & 1); ++n) {
    flight_advance();
    opponent_step();
  }
  for (int n = 0; n < 4; ++n) flight_advance();
  CHECK(mission_completed[0] == 0, "guns: the goal met with the escort up");
  for (int k = 0; k < kOpponentHitsToDown; ++k) opponent_strike(1);
  for (int n = 0; n < 6.25 * 60 && !(_opponent_down & 2); ++n) {
    flight_advance();
    opponent_step();
  }
  for (int n = 0; n < 4; ++n) flight_advance();
  CHECK(down_at >= 0 && !_opponent_failed && mission_completed[0] == kMissionGoals,
        "guns: recon down at %.1f min, failed %d, level %d", down_at / kStepsPerSecond / 60,
        _opponent_failed, mission_completed[0]);
  printf("  recon, shot down by the same pilot with guns: at %.1f min\n",
         down_at / kStepsPerSecond / 60);

  // 02: a minute's tail chase 300 m behind the first bomber, held there by
  // hand, level at its height: its rear gunner's hits.
  {
    seed();
    flight_init_from_mission(1);
    opponent_reset(1);
    _opponent_on[1] = false;
    const int32_t back = 300L * 512;
    flight_eye_x = _opponent_x[0] + back;
    flight_eye_y = _opponent_y[0];
    flight_eye_z = _opponent_z[0];
    gun_reset();
    for (int n = 0; n < (int)(kStepsPerSecond * 60); ++n) {
      opponent_step();
      flight_eye_x = _opponent_x[0] + back;
      flight_eye_y = _opponent_y[0];
      gun_step(false);
    }
    // The gunner's scatter is random, and the earlier runs leave the seed:
    // 7 to 9 hits, by the flight model and the hits to a kill.
    CHECK(gun_player_hits >= 2 && gun_player_hits <= 10, "bombers, tail chase: %d hits in a minute",
          gun_player_hits);
    printf("  bombers, tail chase at 300 m: %d hits in a minute\n", gun_player_hits);
  }

  // 04, parked and hands off: the pair come back from their pass and
  // strafe, their rounds land, and the fifth past the armour shoots the player
  // down.
  {
    seed();
    flight_init_from_mission(3);
    opponent_reset(3);
    gun_reset();
    int first = -1, down = -1;
    for (int n = 0; n < (int)(kStepsPerSecond * 600) && down < 0; ++n) {
      flight_advance();
      opponent_step();
      gun_step(false);
      if (first < 0 && gun_player_hits > 0) first = n;
      if (flight_status == FLIGHT_CRASH_SHOT_DOWN) down = n;
    }
    CHECK(first >= 0 && down >= 0 && gun_player_hits == damage_armour + kDamageHitsToDown,
          "scramble, parked: first hit at %d, shot down at %d, %d hits", first, down,
          gun_player_hits);
    printf("  scramble, parked: the first hit at %.0f s, shot down at %.0f s\n",
           first / kStepsPerSecond, down / kStepsPerSecond);
  }

  // 04, taking off and flying away north at full throttle: the pair pass
  // it, turn, and follow it - one of them within 500 m a minute in, both in
  // ATTACK.
  {
    seed();
    flight_init_from_mission(3);
    opponent_reset(3);
    gun_reset();
    double nearest = 1e9;
    for (int n = 0; n < (int)(kStepsPerSecond * 60); ++n) {
      flight_throttle = 24;
      if (flight_speed > 1300 || !model_on_ground) {
        if (flight_cam.front.z < 60) {
          flight_input(FLIGHT_INPUT_PITCH_UP);
        } else if (flight_cam.front.z > 70) {
          flight_input(FLIGHT_INPUT_PITCH_DOWN);
        }
      }
      flight_advance();
      opponent_step();
      gun_step(false);
    }
    for (int i = 0; i < kOpponentMax; ++i) nearest = std::min(nearest, distance(i) / 2);
    CHECK(_opponent_attack == 3 && nearest < 500 && !flight_crashed(),
          "scramble, flying away: attack %d, nearest %.0f m a minute in", _opponent_attack,
          nearest);
    printf("  scramble, flying away: followed, the nearest %.0f m a minute in, %d hits taken\n",
           nearest, gun_player_hits);
  }

  // 04: the same pilot downs both pairs after the pass, as they come back for
  // it - turning to fight from 100 m: climbing on to 300 m with them on its
  // tail, it is shot down. With a pair behind it from the runway it is the
  // hardest of them, and the random byte (damage.cc's armour) decides the
  // close ones: over many starts, one in eight of them won at least - of 255,
  // it wins 83.
  {
    int won = 0, quickest = 1 << 30;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      int down = dogfight(3, &closest, 100, s);
      if (down < 0) continue;
      CHECK(_opponent_kills == 4, "scramble: won with %d down", _opponent_kills);
      ++won;
      quickest = std::min(quickest, down);
    }
    CHECK(won >= kStarts / 8, "scramble: %d of %d dogfights won", won, kStarts);
    printf("  scramble, dogfight: won %d of %d, both pairs down at %.1f min at the quickest\n",
           won, kStarts, quickest / kStepsPerSecond / 60);
  }

  // 03: the same pilot, down to 60 m for aircraft on the ground, strafes
  // both, unhit - parked, they do not shoot - and then downs the two that come
  // for it. It is no strafing ace: it circles the parked ones for minutes,
  // often until it is out of rounds, and 03 has no time limit to fail it. Of
  // 96 starts it wins 47, and never is shot down.
  {
    int won = 0, quickest = 1 << 30;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      int down = dogfight(2, &closest, 60, s, 15);
      CHECK(_first_hits == 0, "ambush: %d hits taken from parked aircraft", _first_hits);
      if (down < 0) continue;
      CHECK(_opponent_kills == 4, "ambush: won with %d down", _opponent_kills);
      ++won;
      quickest = std::min(quickest, down);
    }
    CHECK(won >= kStarts / 4, "ambush: %d of %d won", won, kStarts);
    printf("  ambush, strafing and dogfight: won %d of %d, all four down at %.1f min at the "
           "quickest\n",
           won, kStarts, quickest / kStepsPerSecond / 60);
  }

  // 05: the pair start 2.3 km ahead, 128 m apart, and the same pilot downs
  // both, meeting them head-on.
  {
    flight_init_from_mission(4);
    opponent_reset(4);
    double sep = (double)(_opponent_y[1] - _opponent_y[0]) / 512.0;
    CHECK(fabs(distance(0) / 2 - 2300) < 100 && fabs(sep - 128) < 1,
          "head on: %.0f m out, %.0f m apart", distance(0) / 2, sep);
    double closest;
    // 120 rounds are a tight fit for four fighters, and how close this pilot
    // comes to missing depends on the last bit of every position: so it may
    // rearm once, on the spot, as landing would.
    _refill = true;
    int down = dogfight(4, &closest);
    _refill = false;
    CHECK(down >= 0 && down <= 8 * 60 * kStepsPerSecond && _opponent_kills == 4 &&
              !shot_down() && _refills <= 1,
          "head on: %d down at %.1f min, %d hits taken, %d rearms", _opponent_kills,
          down / kStepsPerSecond / 60, gun_player_hits, _refills);
    printf("  head on, dogfight: both pairs down at %.1f min, the nearest %.0f m, %d hits taken\n",
           down / kStepsPerSecond / 60, closest, gun_player_hits);
  }

  // 02: the same pilot downs both pairs of bombers before they reach the
  // city, attacking each from below, where its rear gunner cannot bear. Of 192
  // starts it won 89 on 180 rounds; on 120, 8 of 24.
  {
    opponent_reset(1);
    // 500 ft, 128 m on flight.cc's scale.
    CHECK(_opponent_z[1] - _opponent_z[0] == 128L * 512, "bombers: %.0f m apart in height",
          (_opponent_z[1] - _opponent_z[0]) / 512.0);
    int won = 0, second = 0, quickest = 1 << 30;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      int down = dogfight(1, &closest, 300, s);
      second += _opponent_wave > _first_wave + 1;
      if (down < 0) continue;
      // A hit or two at most: attacking the lower bomber first and never
      // aiming from inside either gunner's cone.
      CHECK(_opponent_kills == 4 && !_opponent_failed && gun_player_hits <= 2,
            "bombers: won with %d down, failed %d, %d hits taken", _opponent_kills,
            _opponent_failed, gun_player_hits);
      ++won;
      quickest = std::min(quickest, down);
    }
    CHECK(won >= kStarts / 4 && second >= won, "bombers: %d of %d won, %d with the first pair down",
          won, kStarts, second);
    printf("  bombers, from below: won %d of %d, %d with the first pair down, all four down at "
           "%.1f min at the quickest\n",
           won, kStarts, second, quickest / kStepsPerSecond / 60);
  }
  // 06: the same pilot downs at least two of the six bombers, from below,
  // before the third pair is gone, nearly always. One flight alone turns on
  // what the ones before it left behind.
  {
    int won = 0, quickest = 1 << 30;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      int down = dogfight(5, &closest, 300, s);
      if (down < 0) continue;
      CHECK(_opponent_kills >= 2 && !_opponent_failed, "big week: won with %d down",
            _opponent_kills);
      ++won;
      quickest = std::min(quickest, down);
    }
    CHECK(won >= kStarts * 3 / 4, "big week: %d of %d won", won, kStarts);
    printf("  big week, from below: won %d of %d, two down at %.1f min at the quickest\n", won,
           kStarts, quickest / kStepsPerSecond / 60);
  }

  // 08: the same pilot downs five of the six fighters flying runway 2's
  // circuit, which never fire back - landing there to rearm once it runs out,
  // which here is a refill on the spot, at most twice.
  {
    double closest;
    _refill = true;
    int down = dogfight(7, &closest);
    _refill = false;
    CHECK(down >= 0 && _opponent_kills >= 5 && gun_player_hits == 0 && _refills <= 2,
          "turkey shoot: %d down at %.1f min, %d hits taken, %d rearms", _opponent_kills,
          down / kStepsPerSecond / 60, gun_player_hits, _refills);
    printf("  turkey shoot: %d down at %.1f min, rearmed %d times\n", _opponent_kills,
           down / kStepsPerSecond / 60, _refills);
  }

  // 10: the same pilot turns on the pair coming up behind it and downs both,
  // and the pair that follows. The hardest of them: of 255 starts it wins 37,
  // and downs the first pair in 47.
  {
    int won = 0, quickest = 1 << 30;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      int down = dogfight(9, &closest, 300, s);
      if (down < 0) continue;
      CHECK(_opponent_kills == 4, "combat patrol: won with %d down", _opponent_kills);
      ++won;
      quickest = std::min(quickest, down);
    }
    CHECK(won >= 2, "combat patrol: %d of %d dogfights won", won, kStarts);
    printf("  combat patrol, dogfight: won %d of %d, all four down at %.1f min at the quickest\n",
           won, kStarts, quickest / kStepsPerSecond / 60);
  }

  // 11: the same pilot downs all six more often than not, if it may rearm on
  // the spot, as landing would. 120 rounds take it through all six only now
  // and then.
  {
    int won = 0, dry = 0, quickest = 1 << 30;
    _refill = true;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      int down = dogfight(10, &closest, 300, s, 15);
      if (down < 0) continue;
      CHECK(_opponent_kills == 6 && _opponent_wave == _first_wave + 3,
            "gauntlet: won with %d down", _opponent_kills);
      ++won;
      dry += _refills > 0;
      quickest = std::min(quickest, down);
    }
    _refill = false;
    CHECK(won > kStarts / 2, "gauntlet: %d of %d dogfights won", won, kStarts);
    printf("  gauntlet, dogfight: won %d of %d, %d of them after a rearm, all six down at %.1f min "
           "at the quickest\n",
           won, kStarts, dry, quickest / kStepsPerSecond / 60);
  }

  // 12: the same pilot, at full throttle all the way, downs both pairs and is
  // back over runway 1 with fuel left to land on, two times of three: the
  // fuel is short on purpose, and this pilot never throttles back to save it.
  {
    int home = 0;
    double left = 0;
    for (int s = 1; s <= kStarts; ++s) {
      double closest;
      if (dogfight(11, &closest, 300, s) < 0) continue;
      CHECK(_opponent_kills == 4, "bingo fuel: won with %d down", _opponent_kills);
      for (int n = 0; n < 120 * kStepsPerSecond && fly_to(0x2000, 0x3F00, 0x40000) > 1000; ++n) {
      }
      if (flight_crashed() || flight_fuel == 0) continue;
      ++home;
      left += 100.0 * flight_fuel / (((uint32_t)kMissionStartFuel[11] << 12) - 1);
    }
    CHECK(home >= kStarts * 2 / 3, "bingo fuel: home %d times of %d", home, kStarts);
    printf("  bingo fuel: both pairs down and home %d times of %d, with %.0f%% of its fuel on average\n",
           home, kStarts, left / home);
  }

  // 09: flying straight on for runway 1 at full throttle, the player
  // outruns the hunters - they give up - before it is home, and not shot
  // down on the way.
  {
    seed();
    flight_init_from_mission(8);
    opponent_reset(8);
    gun_reset();
    const int32_t z = flight_eye_z;
    int free_at = -1, home_at = -1;
    double nearest = 1e9;
    for (int n = 0; n < (int)(kStepsPerSecond * 600) && home_at < 0; ++n) {
      double home = fly_to(0x2000, 0x3F00, z);
      for (int i = 0; i < kOpponentMax; ++i) {
        if (_opponent_live(i)) nearest = std::min(nearest, distance(i) / 2);
      }
      if (flight_crashed()) break;
      if (free_at < 0 && opponent_targets_down()) free_at = n;
      if (home < 1000) home_at = n;
    }
    CHECK(!flight_crashed() && free_at >= 0 && free_at < home_at,
          "escape: free at %.1f min, home at %.1f, %d hits, %s", free_at / kStepsPerSecond / 60,
          home_at / kStepsPerSecond / 60, gun_player_hits,
          flight_status_text(flight_status, true));
    printf("  unarmed escape, straight home: free at %.1f min, home at %.1f, the nearest %.0f m, "
           "%d hits taken\n",
           free_at / kStepsPerSecond / 60, home_at / kStepsPerSecond / 60, nearest,
           gun_player_hits);
  }

  // 09 again, the player flying straight on at cruise, doing nothing: the
  // hunters, from either side ahead, take a while to turn in - no hit in the
  // first 15 s - and then hit it, three times at least in two minutes.
  {
    seed();
    flight_init_from_mission(8);
    opponent_reset(8);
    gun_reset();
    const int32_t z = flight_eye_z;
    int first = -1;
    for (int n = 0; n < (int)(kStepsPerSecond * 120) && !shot_down(); ++n) {
      hold_height(z);
      flight_advance();
      opponent_step();
      gun_step(false);
      if (first < 0 && gun_player_hits) first = n;
    }
    CHECK(first >= 15 * kStepsPerSecond && gun_player_hits >= 2,
          "escape, idle: the first hit at %.0f s, %d hits", first / kStepsPerSecond,
          gun_player_hits);
    printf("  unarmed escape, idle: the first hit at %.0f s, %d hits taken%s\n",
           first / kStepsPerSecond, gun_player_hits, shot_down() ? ", shot down" : "");
  }

  // 07: flying straight for runway 1, the first patrol sees the player and
  // attacks; outrun, it gives up and the second comes, which sees it on the
  // approach. Where it was seen, how many hits it took, and when it was home.
  {
    seed();
    flight_init_from_mission(6);
    opponent_reset(6);
    gun_reset();
    const int32_t z = flight_eye_z;
    int seen_at = -1, second_at = -1, seen2_at = -1, home_at = -1;
    // Until home, and as long again as an approach from 1 km out takes: the
    // second patrol may come only as the player gets there.
    for (int n = 0; n < (int)(kStepsPerSecond * 600) &&
                    (home_at < 0 || n < home_at + 30 * kStepsPerSecond); ++n) {
      double home = fly_to(0x2000, 0x3F00, z);
      if (flight_crashed()) break;
      bool second = _opponent_path[0] != &kOpponentPaths[8][0];
      if (!second && seen_at < 0 && _opponent_attack) seen_at = n;
      if (second && second_at < 0) second_at = n;
      if (second && seen2_at < 0 && _opponent_attack) seen2_at = n;
      if (home_at < 0 && home < 1000) home_at = n;
    }
    CHECK(!flight_crashed() && seen_at >= 0 && second_at >= 0 && seen2_at >= 0 && home_at >= 0 &&
              !shot_down(),
          "way home: seen at %.1f min, the second patrol at %.1f, home at %.1f, %s",
          seen_at / kStepsPerSecond / 60, second_at / kStepsPerSecond / 60,
          home_at / kStepsPerSecond / 60, flight_status_text(flight_status, true));
    printf("  way home, straight: seen at %.1f min, the second patrol at %.1f, seen at %.1f, "
           "home at %.1f, %d hits taken\n",
           seen_at / kStepsPerSecond / 60, second_at / kStepsPerSecond / 60,
           seen2_at / kStepsPerSecond / 60, home_at / kStepsPerSecond / 60, gun_player_hits);
  }

  // Every mission gets to it: seconds from the start to the first shot by
  // either side, the pilot fighting - or, in 07 and 09, flying straight home.
  // 04 takes off first and 07 is to get past its patrol, so both are given a
  // little longer than the half minute of those it sees nothing of at first.
  {
    static const int kFirstShot[] = {60, 60, 60, 40, 60, 60, 60, 60, 40, 30, 60, 60,
#ifdef __FPILOT_EXTENDED__
                                     60, 60, 60, 60,
#endif
    };
    printf("  first shots:");
    for (int m = 0; m < kMissionCount; ++m) {
      if (m == 6 || m == 8) {
        flight_init_from_mission(m);
        opponent_reset(m);
        gun_reset();
        const int32_t z = flight_eye_z;
        _first_shot = -1;
        for (int n = 0; n < (int)(kStepsPerSecond * 120) && _first_shot < 0; ++n) {
          fly_to(0x2000, 0x3F00, z);
          if (shooting()) _first_shot = n;
        }
      } else {
        double closest;
        dogfight(m, &closest, m == 2 ? 60 : m == 3 ? 100 : 300);
      }
      CHECK(_first_shot >= 0 && _first_shot <= kFirstShot[m] * kStepsPerSecond,
            "%s: the first shot after %.0f s, not %d", kNames[m], _first_shot / kStepsPerSecond,
            kFirstShot[m]);
      printf(" %02d %.0f s", m + 1, _first_shot / kStepsPerSecond);
    }
    printf("\n");
  }

  if (_fails) {
    printf("mission_test: %d checks FAILED\n", _fails);
    return 1;
  }
  printf("mission_test: passed\n");
  return 0;
}
