# Opponent AI, Damage & Debrief (`opponent_ai.md`)

Shipped in `fpilot.prg` (`-D__FPILOT__`, guarded by `__ENABLE_OPPONENT__`). Covers opponent roles, missions/waves, flight model, steering/strafing/break-off, enemy guns, collisions/falling, player damage (`damage.cc`), and the mission debrief screen (`debrief.cc`). See [planes.md](planes.md) for 3D sprite rendering and [projectiles.md](projectiles.md) for the shared projectile/smoke system.

---

## 1. Overview

`fpilot.prg` runs up to **two active opponents** at once across **16 combat missions** (12 in vanilla `oscar64` builds with `FPILOT_EXTENDED=0`, including multi-wave missions of up to 3 pairs = 6 enemies):
- **Roles:** **Fighter** (fast, agile, hunts/strafes, forward nose gun, dark grey near; medium grey in Dusk and Night) and **Bomber** (slower, wider turns, aimed rear gunner, brown near; orange at night).
- **Behaviours:** `Path` (follows waypoints), `Provoked` (flies path until hit, near-missed within 40 m, or player closes within 2 km — 1 km at night — then hunts), `Hunt` (pursues player immediately; high-speed aces `>= 2200` fly vertical boom-and-zoom passes), `Pass` (strafes parked airfield then transitions to hunt), plus `kOpponentStray` flag (gives up pursuit past 2.5 km).

---

## 2. Architecture & files

- `c64o/opponent.{h,cc}` — mission/wave loading, state machine, flight model, steering, gun triggers, falling, smoke state, world delta/culling (`_opponent_world_delta`, `_opponent_cull`), and sprite submission.
- `c64o/opponent_asm.{h,cc}` — 6502 `__asm` leaf/hot helpers (`#ifndef __OSCAR64__` C mirrors in `opponent.cc`):
  - `_opponent_toward` (signed wrapped horizontal delta)
  - `_opponent_steer` (6-bit in-place halving + exact `cross`/`dot` via `vec_mul8` in ZP, dropping `opponent_step@stack` to 0 B)
  - `_opponent_pos`, `_opponent_latch_shown`, `_opponent_copy_cs` (indexed copies)
  - `_opponent_move`, `_opponent_ahead`, `_opponent_axes`, `_opponent_roll` (position integration, camera-space body axes, and bank roll via `vec_asm.cc`'s `vec_mul_ab`)
  - `_opponent_ai_step_asm`, `_opponent_fly_and_move_asm`, `_opponent_cap_asm` (per-slot steering/strafe/floor/break-off/guns/turn/bank, speed/climb/ground-crash/horizontal advance, and 2-opponent sprite-budget depth hysteresis/capping)
- `c64o/fmission.cc` — 16 `fpilot` mission briefings (12 when `FPILOT_EXTENDED=0`), start poses, navpoints, lean Earth/Dusk/Night colour schemes, and wave assignments.
- `c64o/damage.{h,cc}` — player armour, 5 progressive system failures, red border hit flash, and shot-down dive trigger.
- `c64o/debrief.{h,cc}` — post-flight debrief screen shown on `Q`.

---

## 3. Data, roles & missions

### `opponent_path_t::kind` bit packing

| Bits | Field | Values |
| --- | --- | --- |
| `0..1` | Path kind | `0` None, `1` Loop, `2` OneWay, `3` Parked |
| `2` | Role | `0` Fighter, `1` Bomber |
| `3..4` | Behaviour | `0` Path, `1` Provoked, `2` Hunt, `3` Pass |
| `5` | `kOpponentStray` | `1` = break off pursuit past `kOpponentGiveUp = 5000` half-metres (2.5 km) |
| `6..7` | Start heading | Quarter turns left of north (`0` N, `1` W, `2` S, `3` E) |

### Tables & wave progression

- `kOpponentRows = 16` (`15` when `FPILOT_EXTENDED=0`, filling the 4-bit row index of a wave byte) path/pair definitions (`kOpponentPaths`, `kOpponentPairs`), sharing `kOpponentWpCount = 20` waypoints.
- `kOpponentWaves` sequences pairs per mission (bit 7 = `kOpponentLastWave`; bits 4–6 encode partial kill quota `_opponent_need`). The next wave spawns once both active slots are downed/gone and smoke has cleared.
- **Later waves of hunters (03, 04, 05, 10, 11, 12, 13, 14, 16) come in around the player:** their row's `start_x`/`start_y` is an offset, to which `opponent_step()` adds the player's position in whole world units. Every other row's start is a place on the map, that of 02's second bombers (row 14) too: they hunt, so that their gunners fire, but a bomber in slot 0 keeps the row where it is. A new mission can therefore reuse rows 4 and 6 as a later wave anywhere.

### Role parameters

| Parameter | Fighter | Bomber |
| --- | --- | --- |
| Speed range (half-m / 16-step scale) | `1300 .. 2800` | `1100 .. 2000` |
| Turn rate (`kOpponentTurn = 8` ≈ 1.8°/step) | `1×` on path, **`2×`** hunting | `1×` |
| Visual bank angle (after 2 turn steps) | 30° path / **60°** hunter | 30° |
| Near sprite colour (`d >= 8`) | `kColorDarkGray` | `kColorBrown` |
| Armament | Forward nose gun (burst of 3) | Aimed rear gunner (burst of 3) |
| Hits to shoot it down | 10 | 15 |
| Hit box, half-side | 9.7 m | 12.6 m |

### Complete 16-mission table (`fmission.cc` + `opponent.cc`)

| # | Mission | Opponents & Waves | Special rules / Goal |
| ---: | --- | --- | --- |
| 01 | Recon Intercept | 1 Bomber (`OneWay`, 5,000 ft, speed 1,750) + 1 `Hunt` fighter, its escort (1.5 km behind the player, speed 2,006) | Recon dives to 4,000 ft & boosts `+150` once ≥ 5 hits; fails if it escapes |
| 02 | Bomber Raid | Wave 1: 2 Bombers (`OneWay`, 3,000/3,500 ft, speed 1,500); Wave 2: 2 more the same way, speed 1,400 | Fails if bombers reach city |
| 03 | Ambush | Wave 1: 2 Parked at Runway 2 (`z = 5 m`); Wave 2: 2 `Hunt` (3 km W of the player) | Dusk scheme; destroy parked targets, down hunters + land |
| 04 | Scramble | Wave 1: 2 `Pass` fighters (2,000 ft); Wave 2: 2 `Hunt` fighters (3 km W of the player) | Starts parked on Runway 1; survive strafe + down waves |
| 05 | Head On | Wave 1: 2 `Hunt` (2.3 km N); Wave 2: 2 `Hunt` (1.5 km S of the player) | Down both hunter waves + land |
| 06 | Big Week | 3 waves × 2 Bombers over city | Quota: down ≥ 2 of 6 + land |
| 07 | Way Home | 2 `Provoked + Stray` patrols in turn | Dusk scheme; starts at wp 1; goal is land at Home Base |
| 08 | Turkey Shoot | 3 waves × 2 `Path` fighters on Runway 2 circuit | Quota: down ≥ 5 of 6 + land |
| 09 | Unarmed Escape | 2 `Hunt + Stray` fighters (2 km ahead, ±1 km flanks) | Night scheme; `kMissionUnarmed` (0 ammo); outrun & land |
| 10 | Combat Patrol | Wave 1: 2 `Hunt` boom-and-zoom aces (6,000 ft, speed 2,400, 1.2 km behind); Wave 2: 2 `Hunt` (1.5 km S of the player) | Dusk scheme; down both hunter waves + land |
| 11 | Gauntlet | 3 waves × 2 `Hunt` fighters (2.3 km ahead; 3 km W; 1.5 km S of the player) | Down all 6 + land |
| 12 | Bingo Fuel | Wave 1: 2 `Provoked` fighters between the player and Runway 1, which do not give up; Wave 2: 2 `Hunt` (3 km W of the player) | Dusk scheme; starts with `0x0E` fuel; down all 4 + land |
| 13 | Night Intercept | Wave 1: 2 Bombers (`OneWay`, city path); Wave 2: 2 `Hunt` (3 km W of the player) | Night scheme (`__FPILOT_EXTENDED__`); fails if bombers reach city |
| 14 | Flak Alley | Wave 1: 2 `Hunt` defenders over Runway 2 (row 15, speed 1,950); Wave 2: 2 `Hunt` (3 km W of the player) | Dusk scheme + live AA flak over Runway 2 (`__FPILOT_EXTENDED__`) |
| 15 | Ace Duel | 2 `Hunt` boom-and-zoom aces (6,000 ft, speed 2,400, 2.4 km ahead head-on) | Dusk scheme (`__FPILOT_EXTENDED__`); down both aces + land |
| 16 | Night Raid | Wave 1: 2 Bombers over city; Wave 2: 2 `Hunt` (1.5 km S of the player) | Night scheme + live AA flak over city; all 4 must be downed (`__FPILOT_EXTENDED__`) |

---

## 4. Opponent flight model

- **Climb levels `−3..+3`:** Vertical slopes `1/8`, `1/4`, `1/2` (~7°, 14°, 27°).
- **Speed dynamics:** `kOpponentClimbCost = 8` (decelerates in climb / accelerates in dive proportional to level) and `kOpponentLevelAccel = 8` toward cruise speed - its pair's, plus `kOpponentEscort = 256` for a fighter paired with a bomber in slot 0 (`_opponent_cruise()`); `kOpponentPathBand = 40` (20 m altitude deadband on path).
- **Attitude smoothing:** Bank and pitch (`kOpponentPitchSin/Cos`, 8 entries including `kOpponentDive = 4` at ~37° nose down for falling) engage after 2 consecutive steps in the same direction, avoiding silhouette twitch. The bank then rolls one 15° stage per whole step (`_opponent_roll()`, `kOpponentBankSin/Cos`, 9 entries) to 30° on a path or 60° hunting, ~0.6 s for the latter, and back to level the same way.
- **Screen axes (`_opponent_axes()`):** Composes level heading with pitch and bank (`_opponent_rot()`) into screen-space `(y, z)` rows only.

---

## 5. Steering, strafing & break-off

- **Horizontal steering (`_opponent_toward()` + `_opponent_steer()`):** Computes wrapped `(dx, dy, dz)`, halves in-place until `|d| <= 63`, and computes exact `cross` and `dot` against the opponent's heading (`kOpponentReach = 512` = 256 m waypoint capture radius). A `kOpponentOneWay` bomber past its final waypoint (`_opponent_next[i] == count`) keeps flying straight along its heading while the player is within `kOpponentGiveUp` (2.5 km) so bombers never vanish mid-chase, and despawns once out of range.
- **Vertical steering (`_opponent_want()`):** Picks desired climb level `−3..+3` from vertical slope thresholds `1/16`, `3/16`, `3/8`.
- **Altitude floors:** Normal floor `kOpponentFloor = 120` (60 m, margin `kOpponentFloorMargin = 16` = 8 m); strafing pass drops to `kOpponentStrafeFloor = 60` (30 m). After a strafe pull-up, the fighter extends straight until `z >= 60 m` and horizontal range `cut > 5` (~1 km) or the player takes off.
- **Collision break-off (`_opponent_break`):** When airborne and ahead of the opponent within `cut <= 1` (~63 m), or head-on within `cut == 2` (~127 m), the opponent climbs/dives at level ±3 away from the player's altitude **and** turns away (`cross = -cross; dot = -1`).
- **Wounded reactions & Mission 01 recon dive:** Once an airborne opponent has taken heavy damage (`hits` in `5..9`, i.e., ≥ 50% fighter / ≥ 67% bomber), `opponent_step()` emits intermittent 6-frame dark-grey smoke puffs whenever no other smoke sprite is active. In Mission 01, once the recon bomber takes ≥ 5 hits (`_opponent_recon_hit()`), it dives from 5,000 ft to 4,000 ft (`0x0800`) and increases cruise speed by `kOpponentReconBoost = 150`.
- **Boom-and-zoom aces (`_opponent_bnz_steer`, `__FPILOT_EXTENDED__`):** High-speed hunting pairs (`speed >= 2200`, i.e., `10 COMBAT PATROL` and `15 ACE DUEL`) track a per-slot `_opponent_bnz` flag. After a close pass (`_opponent_close(i, 500)`) with the player behind their nose or speed dropping below `1800`, they switch to zoom-climb: steering 2 km straight ahead along their current heading (`cut > 4`, suppressing guns) and climbing `+0x0380` above the player until either > 1.1 km clear or ≥ 1,000 ft above, then rolling back into a high-speed diving attack.
- **Night Fighter (`__ENABLE_COLOR_SCHEMES__`):** `ColorScheme` carries per-scheme opponent colours (`opp_far`, `opp_fighter`, `opp_bomber`): Earth uses black / dark grey / brown, Dusk uses black / medium grey / brown, and Night uses purple / medium grey / orange so silhouettes stay readable against dark ground and black sky; in Night scheme (`sky8 == (kColorBlack | 0x08)`), `Provoked` spotting range also halves to `kOpponentSpot >> 1` (1 km).
- **Ground flak (`_gun_flak_step` in `c64o/gun.cc`, `__FPILOT_EXTENDED__`):** On missions 14 (`kMissionFlakRunway2`, around `(0x60, 0xBF)`) and 16 (`kMissionFlakCity`, around `(0x10, 0x68)`), flying airborne within 24 world units (~3 km) and ≤ 6,000 ft triggers periodic AA bursts every 14–29 whole steps. Bursts reuse `_gun_puff` cloud-rung sprites ahead of the nose with a yellow → orange → dark-grey flash (`kSmokeColors`); ~1 in 16 bursts detonates close to the canopy (`32 m`) and calls `damage_hit(++gun_player_hits, true)` (showing `"HIT BY FLAK"` on armour hits, or the damaged system message once armour is breached).

---

## 6. Opponent guns & provoking

- **Fire cycle:** `kOpponentGunCycle = 26` whole steps; fires a **3-round burst** on steps 0, 2, 4.
- **Fighter nose cone:** Active when hunting and not pulling up, `cut <= 4` (~500 m), `dot > 0`, `|cross| < dot >> 3` (~±7°), and `want == climb`.
- **Bomber rear gunner (`_opponent_gunner`):** Active on **any flying bomber** (including `Path` bombers) when player is behind: `1 <= back < 1200` (600 m), `|cross| < back` (±45° horizontal), `-back * 3/16 <= dz < back` (−10° to +45° vertical). Aims along `vec_normalize(d / (2 * back))`.
- **Scatter & velocity:** Both add `kOpponentScatter[8]` (`±4..±28` in 8.8 via 8-bit xorshift `7,5,3` `opponent_random()`), scaled to `kGunMuzzle = 768` (48 m/step), with no own-velocity addition. `gun_step()` polls `opponent_fires(i, _gun_v)` and calls `_gun_fire_from(i)`.
- **Provoking:** A `Provoked` opponent switches to `Hunt` on a hit, a 40 m near miss (`kRoundNear`), or player closing inside `kOpponentSpot = 4000` half-metres (2 km).
- **Radio target callouts (`opponent_callout()` in `sim.cc`):** Called once per rendered frame after `msg_update()`, using `_opponent_in_view` (set in `_opponent_draw()` whenever `sprites_stack_add()` accepts a target into the viewport). Immediately warns `"CHECK SIX!"` (600-frame / ≥1 min cooldown, scaled by `flight_step_shift`) when an out-of-view airborne opponent is directly behind (`6 o'clock`) within firing distance (~600 m in 3D). When waves 2–3 spawn (`_opponent_send()` in `opponent_step()`), waits one render frame to check visibility and, if off-screen, announces `"NEW WAVE AT <clock> O'CLOCK[ HIGH| LOW]"` (clearing silently if already visible). Otherwise, whenever no live target has been visible in the viewport for 50 consecutive frames (`kCalloutUnseen = 50`) and no other message is active, calls `"TARGET <clock> O'CLOCK[ HIGH| LOW]"` (±80 m deadband).

---

## 7. Collisions, ground impact & falling

- **Mid-air collision:** Checked in `gun.cc` (`_gun_collides()`) against `kGunCollide = 192` (±12 m box) at both current position and midpoint with previous step. Triggers `opponent_collide(i)` → destroys opponent slot and sets player `FLIGHT_CRASH_COLLISION`. A falling aircraft is harmless: it comes down slowly in front of whoever shot it down.
- **Ground impact (flying opponent):** `z <= 0` destroys the opponent and shows `"ENEMY CRASHED"` (does not increment gun kills).
- **Shot-down fall (`_opponent_fall`):** On the 10th hit (`kOpponentHitsToDown = 10`), a bomber on the 15th (`kOpponentBomberHits = 5` more: its count starts at −5), increments `opponent_shot_down` and displays `"OPPONENT SHOT DOWN"`. It counts towards the goals from this hit on (`_opponent_kills`, `_opponent_none()`), so the last one brings `GOALS COMPLETED!` while it still falls; the next wave waits for its smoke, so for the ground. Parked targets go down immediately. An airborne one falls smoothly, trailing dark grey smoke (`kSmokeDown = 35`) until `z <= 0`:
  - **Nose:** down one climb level every second whole step, from the level it was flying at through −3 to `kOpponentDive` (~37°), and the descent is always the slope drawn (`_opponent_fly_and_move_asm()` with `_opponent_climb` at that level). ~1.3 s from level flight.
  - **Turn:** on towards the side it was turning to, or left. Diving, 1.8° a step with a 30° bank; spinning (50%), 1.8° more each step up to 25° (`kOpponentFallSteps = 14`, a turn in ~2.4 s), with a 60° bank. Either bank is rolled to a 15° stage a step.
  - `_opponent_gun` counts the steps since the hit.

---

## 8. Player damage (`damage.cc`) & debrief (`debrief.cc`)

### Progressive player damage (`c64o/damage.{h,cc}`)

Enemy hits call `damage_hit(++gun_player_hits)`:
1. **Hit feedback:** Starts a 6-frame red border flash (`kDamageFlash = 6` via `damage_frame()`, red on odd counts, black at 0) and raises `FLIGHT_EV_HIT`.
2. **Armour (`damage_armour`):** First **3 or 4 hits** (`kDamageArmour = 3` + `opponent_random() & 1`) are absorbed by armour with no system failure.
3. **System failures (hits 1–4 past armour):** Each hit picks a distinct failure bit in `damage_bits` and posts a HUD warning:

| Bit | Mask | Effect in `flight.cc` |
| --- | --- | --- |
| `kDamageEngine` | `0x01` | Caps max throttle |
| `kDamageFuel` | `0x02` | Doubles fuel burn rate (`damage_burn()`) |
| `kDamageOil` | `0x04` | Counts down `kDamageOilSteps = 200` whole steps (~32 s), then sets `kDamageSeized` (`0x20`, kills engine) |
| `kDamageHydraulics` | `0x08` | Locks flaps and landing gear |
| `kDamageControls` | `0x10` | Skips every other control input (`damage_toggle`) |

4. **Shot down (5th hit past armour, 8–9 hits total):**
   - **Airborne:** Sets `kDamageDown` (`0x40`) + 50% `kDamageSpin` (`0x80`), shows `"SHOT DOWN!"` until R or Q (`sim.cc`: over every other message but `PAUSED`, the crash's too), locks controls, and `_flight_fall()` dives to `front.z = -222` until ground impact (`FLIGHT_CRASH_SHOT_DOWN`).
   - **On ground:** Crashes immediately (`FLIGHT_CRASH_SHOT_DOWN`) and raises `FLIGHT_EV_CRASH`.

### Mission debrief (`c64o/debrief.{h,cc}`)

Leaving flight with `Q` in `fpilot` opens the debrief screen (`screen_begin_text_page()`, exits on `Q` or Port 2 Fire):
- **Row 2:** Centred mission title (`kMissionTitles`).
- **Row 5 (`GOALS`):** `NOT COMPLETED`, `COMPLETED`, or `COMPLETED, LANDED`.
- **Row 6 (`YOUR AIRCRAFT`):** `UNDAMAGED` (0 hits), `A FEW HOLES` (≤ `damage_armour`), `DAMAGED` (1–2 failures), `BADLY DAMAGED` (3–4 failures), `SWISS CHEESE` (`FLIGHT_CRASH_SHOT_DOWN` or `damage_down()`), or `WRECKED` (other crash).
- **Rows 8–9 (`ROUNDS FIRED` / `ROUNDS ON TARGET`):** 5-digit `gun_tally` (counted in tens).
- **Row 10 (`ENEMIES SHOT DOWN`):** `opponent_shot_down` plane glyphs (`'*'` in custom font; gun kills only — excludes ground crashes & collisions) or `'0'`.
- **Row 11 (`ACCURACY`):** Integer hit rate (`0..100`, or `--` when no rounds fired).
- **Row 13 (`RATING`):** `ACE` (completed + landed, undamaged, ≥25% accuracy or unarmed), `VETERAN` (completed + landed, ≤ armour hits), `SURVIVOR` (completed + landed with failures), `PASS` (goals completed, did not land), `INCOMPLETE` (returned early), or `FAILED` (crashed/shot down).

---

## 9. Memory, timing & tests (pass 152)

| Subsystem | Main (Code + Data) | `bss2` | `tscratch` | ZP |
| --- | ---: | ---: | ---: | ---: |
| `opponent.cc` + `opponent_asm.cc` | **5,953 B** (5,514 + 439) | 260 B | 72 B | 13 B |
| `damage.cc` | **246 B** (232 + 14) | — | — | 1 B |
| `debrief.cc` | **446 B** (312 + 134) | — | — | 0 B |

- **Tests:** `c64o/test/opponent_test.cc`, `mission_test.cc`, `fpilot_test.cc`, `gun_test.cc`, and on-target 6510 `target_test.cc` tests 17, 26, and 31 (`opponent_asm.cc`).
- **Combat frame timings:** see [framerate.md](framerate.md) (`scramble` 153k, `shootdown` 149k, `headon` 93k, `chase` 118k, `strafe` 151k cycles).
