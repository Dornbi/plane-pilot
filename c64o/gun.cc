#include "gun.h"

#include "color.h"
#include "damage.h"
#include "flight.h"
#include "gun_asm.h"
#include "mem.h"
#include "mission.h"
#include "spritedef.h"
#include "sprites.h"
#include "vec.h"
#include "world.h"

// docs/projectiles.md. The rounds are state and the sprite is a view of one
// of them: every round is flown and hit-tested each step whether or not it
// is drawn, and each frame at most one is offered to the stack.
//
// A round never gets more than a kilometre or so from the player, so it is
// kept relative to the eye, in sixteenths of a metre - int16 is good to
// 2 km - rather than in the world's 24.8 half metres. Every step the eye's
// own movement is taken off them all. That keeps everything below 16-bit:
// with world positions the module was twice the size.
//
// By axis and then by round, the axes x, y and z as everywhere, in one flat
// striped array each (gun_asm.cc): round r's axis c is [c * kRoundMax + r],
// one index register and no multiply, where [3][kRoundMax] cost a third more
// code.

// Muzzle velocity, kGunMuzzle (gun.h), 48 m a step: slower than a real gun,
// so a tracer is seen for a dozen frames rather than two
// (docs/projectiles.md §2).
// Where a round starts, in the aircraft's frame: 20 m ahead of the eye -
// clear of the renderer's 8 m near cull - 4 m out on the wing that fires it
// and 1.5 m below, so it enters from the lower left or right.
static const int16_t kGunAhead = 20 * 16;
static const int16_t kGunWing = 4 * 16;
static const int16_t kGunDrop = 3 * 8;
// Inwards per step, so that the two streams cross the boresight 200 m ahead:
// 4 m in 200 is a fiftieth of the muzzle velocity.
static const int16_t kGunConverge = kGunMuzzle / 50;
// Model steps between the player's rounds while the trigger is held. Each
// is from the other wing.
static const uint8_t kGunInterval = 2;

#pragma bss(bss2)
uint8_t gun_player_hits;
// Counted down a digit at a time, which is what the panel draws: no binary to
// decimal step between the two. Ten for every two rounds, so the units digit
// stays 0 and only the digits above it count. 120 rounds, 600 on the counter
// (60 until 2026-12-16), is about 46 s of fire: one every kGunInterval steps
// comes to 2.5-2.7 a second on the emulator. And after it, 09's: none
// (gun_rearm()). Two counters laid over one another, the second at an offset.
static const uint8_t kGunAmmoStart[4] = {6, 0, 0, 0};
static const uint8_t kGunAmmoNone = 1;
static const uint8_t kGunAmmoTens = kGunAmmoDigits - 2;
uint8_t gun_ammo[kGunAmmoDigits];
bool gun_ammo_shown;
uint8_t gun_tally[kGunTallies * kGunTallyDigits];
// 1 after an odd number of hits, the last of them not in the tally yet.
static uint8_t _gun_hit_half;
#ifdef __FPILOT_EXTENDED__
// Ground flak burst countdown (whole steps) and flash stage (3=yellow,
// 2=orange, 1=dark grey).
static uint8_t _gun_flak_t;
static uint8_t _gun_flak_flash;
#endif
#pragma bss(bss)

static __noinline uint16_t _gun_abs(int16_t v) {
  return (uint16_t)(v < 0 ? -v : v);
}

static int16_t _gun_asr5(int16_t v) { return v >> 5; }

static __noinline int16_t _gun_dot(int16_t a, int16_t b, int16_t c, int16_t d) {
  return vec_fastmul8p8(a, b) + vec_fastmul8p8(c, d);
}

#pragma optimize(push, 0, size, outline)
void gun_reset(void) {
  uint8_t z = sizeof(_gun_z);
  do {
    ((uint8_t *)&_gun_z)[--z] = 0;
  } while (z != 0);
  // Counted down through kFlightEye: written out, the three 32-bit copies
  // were twelve byte moves, 60 B.
  uint8_t c = 3, k = sizeof(_gun_eye);
  do {
    --c;
    const uint8_t *e = (const uint8_t *)kFlightEye[c];
    uint8_t b = sizeof(int32_t);
    do {
      --b;
      ((uint8_t *)_gun_eye)[--k] = e[b];
    } while (b != 0);
  } while (c != 0);
  _gun_last = kRoundNone;
  gun_player_hits = 0;
#ifdef __FPILOT_EXTENDED__
  _gun_flak_t = 12;
  _gun_flak_flash = 0;
#endif
  for (uint8_t i = 0; i < sizeof(gun_tally); ++i) {
    gun_tally[i] = 0;
  }
  damage_reset();
  gun_rearm();
  gun_ammo_shown = false;
}

void gun_rearm(void) {
  // 09 is flown unarmed, on the ground too: no rounds at all.
  const uint8_t *a = kGunAmmoStart;
  if (flight_active_mission_idx == kMissionUnarmed) {
    a += kGunAmmoNone;
  }
  for (uint8_t i = 0; i < kGunAmmoDigits; ++i) {
    if (gun_ammo[i] != a[i]) {
      gun_ammo[i] = a[i];
      gun_ammo_shown = false;
    }
  }
}
#pragma optimize(pop)

#ifndef __OSCAR64__
// Axis c of the eye's step, `eye_lo` being the low 16 bits of flight_eye_* on
// that axis: what it moved, in sixteenths, into _gun_moved[c]. What the shift
// loses is kept in _gun_eye, so nothing drifts; the eye moves at most 15 m a
// step, so the difference fits int16 before the shift.
static __noinline void _gun_track(uint8_t c, uint16_t eye_lo) {
  int16_t d = (int16_t)(eye_lo - (uint16_t)_gun_eye[c]);
  _gun_moved[c] = _gun_asr5(d);
  _gun_eye[c] += (int16_t)(d & ~31);
  _gun_t[c] = 0;
}

static inline void _gun_track_all(void) {
  _gun_track(0, (uint16_t)flight_eye_x);
  _gun_track(1, (uint16_t)flight_eye_y);
  _gun_track(2, (uint16_t)flight_eye_z);
}

// Axis c of _gun_p less the eye, in sixteenths of a metre the short way
// round - x repeats every 128 units, y every 256 - into _gun_t[c]; false if
// it is farther than ~2 km, past what int16 holds.
static __noinline bool _gun_rel(uint8_t c) {
  int32_t d = _gun_p[c] - _gun_eye[c];
  uint8_t u = (uint8_t)(d >> 16);
  if (c == 0) {
    u &= 0x7F;
    if (u & 0x40) {
      u |= 0x80;
    }
  }
  int8_t s = (int8_t)u;
  if (s < -15 || s > 14) {
    return false;
  }
  // A unit is 2,048 sixteenths; the 1/256 half metres below it, 65,536.
  _gun_t[c] = (int16_t)(((int16_t)s << 11) + (int16_t)((uint16_t)d >> 5));
  return true;
}

static __noinline bool _gun_rel3_to(void) {
  for (uint8_t c = 0; c < 3; ++c) {
    if (!_gun_rel(c)) {
      return false;
    }
  }
  return true;
}

static inline bool _gun_rel2(void) { return _gun_rel(2); }
#endif

// A free slot, or failing one the oldest round's. For an opponent's round,
// the oldest of the opponents' rounds only, or kRoundNone: enemy fire never
// takes a round the player has in flight.
static uint8_t _gun_slot(bool enemy) {
  uint8_t slot = kRoundNone, oldest = 0;
  for (uint8_t r = 0; r < kRoundMax; ++r) {
    uint8_t age = _round_age[r];
    if (age == 0) {
      return r;
    }
    if (age > oldest && !(enemy && _round_owner[r] == kRoundPlayer)) {
      oldest = age;
      slot = r;
    }
  }
  return slot;
}

// Adds a round, ten, to the tally whose tens digit is gun_tally[i]. A carry
// out of a tally's top digit runs into the tally before it, and out of the
// first one stops: at ten thousand rounds of them, which no flight fires.
static __noinline void _gun_count(uint8_t i) {
  do {
    if (++gun_tally[i] != 10) {
      return;
    }
    gun_tally[i] = 0;
  } while (i-- != 0);
}

// Takes a round off gun_ammo, or returns false if there are none left: ten
// every second round, the second wing's, so the tens digit goes down one,
// borrowing from the hundreds. Ten a round until 2026-12-16, when a kill went
// from five hits to ten (kOpponentHitsToDown). The tallies count the same
// way, five a round, the hits on every second one.
static_assert(kGunAmmoDigits == 3 && kGunAmmoTens == 1,
              "three ammo digits, units fixed at 0");
static bool _gun_take_round(void) {
  if (!_gun_side && (gun_ammo[0] | gun_ammo[1]) != 0) {
    return true;
  }
  if (gun_ammo[1] == 0) {
    if (gun_ammo[0] == 0) {
      return false;
    }
    --gun_ammo[0];
    gun_ammo[1] = 9;
  } else {
    --gun_ammo[1];
  }
  gun_ammo_shown = false;
  _gun_count(kGunTallyFired + kGunTallyDigits - 2);
  return true;
}

// A round from the next wing: offset from the eye along the aircraft's front,
// left and up, and moving at the muzzle velocity along the nose, turned in
// towards the boresight, plus the aircraft's own motion - flight.cc's, along
// the nose in x and y and flight_vspeed in z, in 1/256 half metres a step.
static_assert(kGunMuzzle == 3 * 256, "muzzle product is 3 * fc");

static void _gun_fire(void) {
  uint8_t r = _gun_slot(false);
  // +left is the left wing; each turns in towards the other side.
  int16_t wing = _gun_side ? -kGunWing : kGunWing;
  int16_t in = _gun_side ? kGunConverge : -kGunConverge;
  _gun_side ^= 1;
  int16_t speed2 = flight_speed << 1;
  const int16_t *cam = &flight_cam.front.x;
  uint8_t i = r;
  do {
    int16_t fc = cam[0];
    int16_t lc = cam[3];
    _round_p[i] = _gun_dot(fc, kGunAhead, lc, wing) -
                  vec_fastmul8p8(kGunDrop, cam[6]);
    int16_t own = i >= 2 * kRoundMax ? flight_vspeed : vec_fastmul8p8(fc, speed2);
    _round_v[i] = (fc << 1) + fc + vec_fastmul8p8(in, lc) + _gun_asr5(own);
    ++cam;
    i += kRoundMax;
  } while (i < kRoundAxes);
  _round_age[r] = 1;
  _round_owner[r] = kRoundPlayer;
  _gun_last = r;
}

// A round from opponent slot i, from where it is, at the velocity
// opponent_fires() left in _gun_v. Into a free slot or the oldest of the
// opponents' rounds, never one the player has in flight; not fired if there
// is none.
static void _gun_store_enemy_round(uint8_t r, uint8_t owner) {
  uint8_t k = (uint8_t)(r + 2 * kRoundMax), c = 3;
  do {
    --c;
    _round_p[k] = _gun_t[c];
    _round_v[k] = _gun_v[c];
    k -= kRoundMax;
  } while (c != 0);
  _round_age[r] = 1;
  _round_owner[r] = owner;
}

static void _gun_fire_from(uint8_t i) {
  uint8_t r = _gun_slot(true);
  if (r == kRoundNone || !opponent_target(i, _gun_p) || !_gun_rel3_to()) {
    return;
  }
  _gun_store_enemy_round(r, (uint8_t)(i + 1));
}

#ifndef __OSCAR64__
// Whether round r, moving one step from where it is, passes within `box`,
// half the side of a box round the point in _gun_t. Tested at four points
// along the step: a round moves up to 63 m a step with the aircraft's own
// speed in it, and would jump a 20 m aircraft, while the points are at most
// 16 m apart, inside the hit box's 20 m side. Caller checks slot live/owner.
static __noinline bool _gun_hits(uint8_t r, int16_t box) {
  uint8_t i = r;
  for (uint8_t c = 0; c < 3; ++c, i += kRoundMax) {
    int16_t d = _gun_t[c] - _round_p[i];
    _gun_d[c] = d;
    int16_t v = flight_step_s(_round_v[i]);
    _gun_q[c] = v >> 2;
    // Out of reach of the whole step on any axis: nowhere near.
    uint16_t lim = _gun_abs(v) + (uint16_t)box;
    if (_gun_abs(d) > lim) {
      return false;
    }
  }
  for (uint8_t n = 0; n < 4; ++n) {
    bool in = true;
    for (uint8_t c = 0; c < 3; ++c) {
      int16_t d = _gun_d[c] - _gun_q[c];
      _gun_d[c] = d;
      if (_gun_abs(d) > (uint16_t)box) {
        in = false;
      }
    }
    if (in) {
      return true;
    }
  }
  return false;
}
#endif

// Whether the opponent at _gun_t is within kGunCollide of the eye on every
// axis, at this step's offset or midway to last step's: closing at up to
// ~26 m a step, head-on at both aircraft's top speeds, it could jump the
// box's 24 m between two steps, but not half that. `prev` says whether
// _gun_prev[k...] holds the last step's; it is overwritten with this one's.
static __noinline bool _gun_collides(uint8_t k, bool prev) {
  bool now = true, mid = prev;
  for (uint8_t c = 0; c < 3; ++c, k += kOpponentMax) {
    int16_t t = _gun_t[c];
    if (_gun_abs(t) > (uint16_t)kGunCollide) {
      now = false;
    }
    if (_gun_abs((int16_t)((t + _gun_prev[k]) >> 1)) > (uint16_t)kGunCollide) {
      mid = false;
    }
    _gun_prev[k] = t;
  }
  return now || mid;
}

#ifndef __OSCAR64__
static uint8_t _gun_step_rounds(void) {
  bool whole = (++_gun_substep & kFlightSubstepMask) == 0;
  int16_t ground = -32767;
  bool have_ground = false;
  if (_gun_puff_t != 0) {
    --_gun_puff_t;
    uint8_t c = 3;
    do {
      --c;
      _gun_puff[c] -= _gun_moved[c];
    } while (c != 0);
  }
  for (uint8_t r = 0; r < kRoundMax; ++r) {
    if (_round_age[r] == 0) {
      continue;
    }
    if (!have_ground) {
      have_ground = true;
      _gun_p[2] = 0;
      if (_gun_rel2()) {
        ground = _gun_t[2];
      }
    }
    uint8_t i = r;
    for (uint8_t c = 0; c < 3; ++c, i += kRoundMax) {
      _round_p[i] += flight_step_s(_round_v[i]) - _gun_moved[c];
    }
    if (_round_p[2 * kRoundMax + r] < ground) {
      _gun_puff[0] = _round_p[r];
      _gun_puff[1] = _round_p[kRoundMax + r];
      _gun_puff[2] = ground;
      _gun_puff_t = kPuffFrames;
      _round_age[r] = 0;
    } else if (whole && ++_round_age[r] > kRoundLife) {
      _round_age[r] = 0;
    }
  }
  if (_gun_last != kRoundNone && _round_age[_gun_last] == 0) {
    _gun_last = kRoundNone;
  }
  return whole;
}
#endif

// The player's rounds into the opponents: each that hits frees its round
// and strikes the slot. One that misses a slot still waiting to be fired
// upon, but by no more than kRoundNear, provokes it. And each slot into the
// player, which is a crash.
static void _gun_hit_opponents(void) {
  uint8_t near = 0;
  for (uint8_t i = 0; i < kOpponentMax; ++i) {
    if (!opponent_target(i, _gun_p) || !_gun_rel3_to()) {
      continue;
    }
    uint8_t bit = (uint8_t)(i + 1);
    near |= bit;
    if (_gun_collides(i, (_gun_near & bit) != 0)) {
      opponent_collide(i);
      return;
    }
    bool calm = opponent_calm(i);
    for (uint8_t r = 0; r < kRoundMax; ++r) {
      if (_round_age[r] == 0 || _round_owner[r] != kRoundPlayer) {
        continue;
      }
      if (_gun_hits(r, opponent_box[i])) {
        _round_age[r] = 0;
        _gun_hit_half ^= 1;
        if (!_gun_hit_half) {
          _gun_count(kGunTallyHits + kGunTallyDigits - 2);
        }
        opponent_strike(i);
      } else if (calm && _gun_hits(r, kRoundNear)) {
        opponent_provoke(i);
        calm = false;
      }
    }
  }
  _gun_near = near;
}

#ifdef __FPILOT_EXTENDED__
// Live ground AA flak over defended sites on flak-enabled missions (14 over
// enemy Runway 2, 16 over the city). Outlined for size (whole-step only).
#pragma optimize(push, 0, size, outline)
static __noinline void _gun_flak_step(void) {
  if (flight_on_ground()) {
    return;
  }
  uint8_t m = flight_active_mission_idx;
  uint8_t fx, fy;
  if (m == kMissionFlakRunway2) {
    fx = 0x60;
    fy = 0xBF;
  } else if (m == kMissionFlakCity) {
    fx = 0x10;
    fy = 0x68;
  } else {
    return;
  }
  uint8_t dxu = (uint8_t)(((uint8_t)(flight_eye_x >> 16) - fx) & 0x7F);
  uint8_t dyu = (uint8_t)((uint8_t)(flight_eye_y >> 16) - fy);
  if ((dxu >= 24 && dxu <= 104) || (dyu >= 24 && dyu <= 232) ||
      (uint8_t)(flight_eye_z >> 16) > 12) {
    return;
  }
  if (_gun_flak_t != 0) {
    --_gun_flak_t;
    return;
  }
  uint8_t r = opponent_random();
  _gun_flak_t = (uint8_t)(14 + (r & 15));
  bool hit = (r & 0xF0) == 0;
  // Ahead distance in 1/16 m: high byte 2 (32 m) on a near-canopy hit, else
  // 6..13 (96..208 m) ahead along the nose.
  int16_t ahead = (int16_t)((uint16_t)(hit ? 2 : (uint8_t)(6 + (r & 7))) << 8);
  const int16_t *fc = &flight_cam.front.x;
  for (uint8_t c = 0; c < 3; ++c) {
    int16_t jitter = (int16_t)((int8_t)opponent_random()) << 2;
    _gun_puff[c] = vec_fastmul8p8(fc[c], ahead) + jitter;
  }
  _gun_puff_t = 12;
  _gun_flak_flash = 3;
  if (hit) {
    damage_hit(++gun_player_hits, true);
  }
}
#pragma optimize(pop)
#endif

void gun_step(bool trigger) {
  if (flight_paused || flight_crashed()) {
    return;
  }
  // The guns' sound (sound.cc), on every call that the trigger holds them
  // firing - each frame, between rounds as well as on them - and not once
  // they are empty. Ahead of the step below, so the last round still sounds.
  if (trigger && _gun_armed && (gun_ammo[0] | gun_ammo[1]) != 0) {
    flight_events |= FLIGHT_EV_GUN;
  }
  // The eye has moved since the last step: take it off every round.
  _gun_track_all();
  // Anyone else's rounds into the player, at the eye, which is 0 in the
  // rounds' frame; then the player's into the opponents; and every round
  // left on a step.
  for (uint8_t r = 0; r < kRoundMax; ++r) {
    if (_round_age[r] != 0 && _round_owner[r] != kRoundPlayer &&
        _gun_hits(r, kRoundHit)) {
      _round_age[r] = 0;
      damage_hit(++gun_player_hits);
    }
  }
  // The opponents' new rounds, from where they are now, relative to the eye
  // just tracked. After the test above, whose point at the eye, 0 in
  // _gun_t, _gun_fire_from() overwrites: before it, every round was tested
  // against its own muzzle, and one fired slowly across the line of sight -
  // head-on - hit as it left. Their first step is not tested, within 50 m
  // of the shooter.
  for (uint8_t i = 0; i < kOpponentMax; ++i) {
    if (opponent_fires(i, _gun_v)) {
      _gun_fire_from(i);
    }
  }
  _gun_hit_opponents();
  // The ground, z 0, in the rounds' frame: a round below it is gone, and
  // leaves its smoke where it went in. Past int16's reach the eye is too high
  // for a round to get down there. Ages, and the trigger, run once a whole
  // step: at a larger flight_step_shift the substeps only share its distance
  // out. The smoke's frames run down every call, which is one a frame.
  if (!_gun_step_rounds()) {
    return;
  }
  damage_step();
#ifdef __FPILOT_EXTENDED__
  _gun_flak_step();
#endif
  // After the rounds have moved, so a new one is drawn where it leaves the
  // wing before its first step takes it 48 m on.
  // Not until the trigger has been let go once since the mission started:
  // Space also starts it from the menu, and is still held on its first
  // frames.
  if (!trigger) {
    _gun_armed = true;
  }
  if (_gun_wait != 0) {
    --_gun_wait;
  } else if (trigger && _gun_armed && _gun_take_round()) {
    _gun_fire();
    _gun_wait = kGunInterval - 1;
  }
}

// --- The tracer ----------------------------------------------------------------
//
// A short line along the round's motion on screen, drawn with the instrument
// needles' bitmaps (spritedef.h kSpriteDefLongArm, kSpriteDefShortArm): 16
// angles over half a turn, and a line needs no more. Centred on the round.

// Depths, in camera space's eighth metres: X-expanded inside ~150 m, the long
// needle out to ~300 m, the short one beyond.
static const int16_t kTracerExpand = 1200;
static const int16_t kTracerLong = 2400;

// The needle bitmap for a line along (dx, dy) on screen, y down: 0..15,
// clockwise from straight up, the arms' order. The angle from the vertical
// is folded to an octant and compared against the tangents of the 11.25
// degree steps' midpoints, x256: no atan, and one byte multiply a compare.
static uint8_t _gun_dir(int16_t dx, int16_t dy) {
  // A line has no direction: fold onto the right half; for dx == 0 or dy == 0,
  // k is 0 or 8, both fixed points of (16 - k) & 15 below.
  if (dx < 0) {
    dx = -dx;
    dy = -dy;
  }
  uint16_t a = _gun_abs(dy), b = (uint16_t)dx;
  while ((a | b) >= 128) {
    a >>= 1;
    b >>= 1;
  }
  // Within 45 degrees of the vertical, count the steps away from it; else
  // count those away from the horizontal, back from 8.
  bool steep = (uint8_t)b <= (uint8_t)a;
  uint8_t n = steep ? (uint8_t)b : (uint8_t)a;
  uint8_t m = steep ? (uint8_t)a : (uint8_t)b;
  uint8_t k = 0;
  for (uint8_t t = 0; t < 4; ++t) {
    if ((uint16_t)(n << 8) > vec_mul8x8(m, kTracerTan[t])) {
      ++k;
    }
  }
  if (!steep) {
    k = (uint8_t)(8 - k);
  }
  return dy < 0 ? k : (uint8_t)((16 - k) & 15);
}

#ifndef __OSCAR64__
// Transforms _gun_c (initialized to a point relative to the eye in eighth
// metres) into camera space in place one row at a time with depth and
// 45-degree cone rejects interleaved, and projects onto _gun_s, x then y.
static __noinline bool _gun_view(void) {
  vec_v = _gun_c;
  int16_t x = vec_dot(&world_cam.front, &vec_v);
  if (x <= 64) {
    return false;
  }
  int16_t z = vec_dot(&world_cam.up, &vec_v);
  if (_gun_abs(z) >= (uint16_t)x) {
    return false;
  }
  int16_t y = vec_dot(&world_cam.left, &vec_v);
  if (_gun_abs(y) >= (uint16_t)x) {
    return false;
  }
  _gun_c.x = x;
  _gun_c.y = y;
  _gun_c.z = z;
  _gun_s[0] = (kScreenWidthPixels / 2) - vec_div8p8(y, x);
  _gun_s[1] = (kViewportEndYPixels / 2) - vec_div8p8(z, x);
  return true;
}

static bool _gun_view_round(uint8_t r) {
  uint8_t i = r;
  for (uint8_t c = 0; c < 3; ++c, i += kRoundMax) {
    (&_gun_c.x)[c] = _round_p[i] >> 1;
  }
  return _gun_view();
}

static void _gun_vel_round(uint8_t r) {
  uint8_t i = r;
  for (uint8_t c = 0; c < 3; ++c, i += kRoundMax) {
    (&vec_v.x)[c] = _round_v[i] >> 1;
  }
  vec_transform_inv(&world_cam, &vec_v, &vec_v);
}
#endif

// The round worth drawing: the player's newest while firing, else the
// youngest of anyone else's.
static uint8_t _gun_shown(void) {
  if (_gun_last != kRoundNone) {
    return _gun_last;
  }
  uint8_t shown = kRoundNone, youngest = 0xFF;
  for (uint8_t r = 0; r < kRoundMax; ++r) {
    uint8_t age = _round_age[r];
    if (age != 0 && _round_owner[r] != kRoundPlayer && age < youngest) {
      youngest = age;
      shown = r;
    }
  }
  return shown;
}

// Depth in the clouds' 1 m units, like the opponents', so all sort together.
// Both the tracer needle and the single-sprite cloud rungs (1..4) pivot at
// (12, 10) = (kSpriteDefArmCenterX, kSpriteDefArmCenterY).
static __noinline void _gun_offer(uint8_t bitmap, uint8_t color,
                                  uint8_t flags) {
  sprites_stack_add((int16_t)((uint16_t)_gun_c.x >> 3), _gun_s[0], _gun_s[1],
                    kSpriteDefArmCenterX, kSpriteDefArmCenterY, bitmap,
                    kSpriteNoBitmap, color, flags);
}

bool gun_tracer_up(void) { return _gun_shown() != kRoundNone; }

bool gun_puff_up(void) { return _gun_puff_t != 0; }

// --- Smoke --------------------------------------------------------------------
//
// One sprite, behind the aircraft opponent.cc says is smoking, or failing
// that where the last round hit the ground: a cloud blob, dark grey, from
// the cloud ladder's single-sprite rungs, 1 to 4, picked for a ~16 m puff
// rather than the clouds' 96 m - rung 4 inside ~186 m, down to rung 1 past
// ~292 m, tested directly in camera space's eighth metres.
static __striped const uint16_t kSmokeRungX[3] = {(292 + 1) * 8, (228 + 1) * 8,
                                                  (186 + 1) * 8};
// 14 m behind the aircraft along its heading, and 4 m above; or 4 m above
// where a round hit the ground.
static const int16_t kSmokeBack = 14 * 16;
static const int16_t kSmokeUp = 4 * 16;
static const uint8_t kSmokeColors[3] = {kColorDarkGray, kColorOrange,
                                        kColorYellow};

static void _gun_smoke(void) {
  uint8_t color = kColorDarkGray;
  uint8_t smoke = opponent_smoke(_gun_p, _gun_h);
  if (smoke != 0) {
    if (!_gun_rel3_to()) {
      return;
    }
    color = kSmokeColors[smoke - 1];
  } else if (_gun_puff_t != 0) {
    // The puff where the round hit (or a flak burst), with no heading to sit
    // back along: the aircraft's sum below, at a zero offset.
    uint8_t c = 3;
    do {
      --c;
      _gun_t[c] = _gun_puff[c];
    } while (c != 0);
    _gun_h[0] = 0;
    _gun_h[1] = 0;
#ifdef __FPILOT_EXTENDED__
    if (_gun_flak_flash != 0) {
      color = kSmokeColors[_gun_flak_flash - 1];
      --_gun_flak_flash;
    }
#endif
  } else {
    return;
  }
  // A for loop, which oscar64 unrolls: counted down as a do-while, it read
  // _gun_h[1] and wrote _gun_c.y on both passes.
  for (uint8_t c = 0; c < 2; ++c) {
    (&_gun_c.x)[c] = (_gun_t[c] - vec_fastmul8p8(_gun_h[c], kSmokeBack)) >> 1;
  }
  _gun_c.z = (_gun_t[2] + kSmokeUp) >> 1;
  if (!_gun_view()) {
    return;
  }
  uint8_t bitmap = kSpriteDefCloudRung[1].bitmap;
  for (uint8_t k = 0; k < 3; ++k) {
    if ((uint16_t)_gun_c.x < kSmokeRungX[k]) {
      ++bitmap;
    }
  }
  _gun_offer(bitmap, color, kSpriteFlagExpandX | kSpriteFlagAlignDither);
}

void gun_add_sprites(void) {
  _gun_smoke();
  uint8_t r = _gun_shown();
  if (r == kRoundNone || !_gun_view_round(r)) {
    return;
  }
  // Which way it is going on screen, exactly: the screen point is
  // (-y/x, -z/x) scaled, and its rate of change along the velocity v is
  // (y vx - vy x, z vx - vz x) over a positive x squared. Not the difference
  // to where the round will be a step on: a far round moves a pixel or less
  // a step, and whole pixels put its needle anywhere - mostly upright. The
  // velocity in eighth metres too, at most ~500, against a round within
  // ~1.3 km, ~10,000, keeps the products in int16 with room to spare.
  _gun_vel_round(r);
  int16_t nx = -_gun_c.x;
  int16_t dx = _gun_dot(_gun_c.y, vec_v.x, vec_v.y, nx);
  int16_t dy = _gun_dot(_gun_c.z, vec_v.x, vec_v.z, nx);
  uint8_t bitmap = kSpriteDefShortArmBitmap;
  uint8_t flags = 0;
  if ((uint16_t)_gun_c.x < (uint16_t)kTracerLong) {
    bitmap = kSpriteDefLongArmBitmap;
    if ((uint16_t)_gun_c.x < (uint16_t)kTracerExpand) {
      // Expansion doubles x, so the bitmap is the one for half the run: the
      // stretched line comes out along the true one.
      flags = kSpriteFlagExpandX;
      dx >>= 1;
    }
  }
  bitmap += _gun_dir(dx, dy);
  // Everyone's tracers share the scheme's tracer colour (yellow in Earth and
  // Night, white in Dusk so rounds pop against the yellow horizon band).
#ifdef __ENABLE_COLOR_SCHEMES__
  _gun_offer(bitmap, color_scheme.tracer, flags);
#else
  _gun_offer(bitmap, kColorYellow, flags);
#endif
}
