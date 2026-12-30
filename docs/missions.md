# Missions (`missions.md`)

Plane Pilot (`c64o/pmission.cc`) and Fighter Pilot (`c64o/fmission.cc`) ship **25** and **16 missions** (12 when compiled with vanilla `oscar64`, `FPILOT_EXTENDED=0`) over the same 32 × 16-cell repeating world (`c64o/world_map.cc`). Shared declarations live in `c64o/mission.h` and checks in `_flight_check_mission_waypoints()` (`c64o/flight.cc`). See [project.md](project.md) and [flight.md](flight.md).

---

## 1. Units & world wrap

| Quantity | Stored as | One unit is |
| --- | --- | --- |
| Position `x`, `y` | `flight_eye_* >> 16` | 128 m (1 **world unit**); a map cell is 8 × 8 units (1,024 m) |
| Altitude `z` | `flight_eye_z` | `0x020000` = 1,000 ft (256 m); ground floor is `0x2000` |
| Airspeed | `flight_speed` | `0x0800` trim, `0x0400` clean stall; 256 = 1 m/step |
| Fuel | `flight_fuel` | burns `flight_throttle` per whole step; full tank `0x21FFF` (`start_fuel = 0x22`) |

- **World wrap:** `kWorldMap` is 16 rows × 32 columns of 8 world units, so **x repeats every 128 units** (16.4 km) and **y repeats every 256 units** (32.8 km). Waypoint distances take the short way around each period.
- **Wind:** `kMissionWindX` / `kMissionWindY`, 1/32 m a whole step (`ppilot` only, §4).

---

## 2. Waypoint constraints & HUD messages

`MissionWaypointConstraint` in `c64o/mission.h`. Positional waypoints match within ±16 world units in x and y (±4 for `WP_LANDED`, a runway). `(0, 0)` means "anywhere".

| Constraint | Satisfied when | HUD nag (`_flight_join` appends `" FOR MISSION"`) |
| --- | --- | --- |
| `WP_NOTHING` | in the box | — |
| `WP_LANDED` | on ground, `flight_speed <= 0x0010` | `fpilot`: `LAND ON RUNWAY FOR MISSION` |
| `WP_MIN_1000FT` | `z >= 0x020000` | `CLIMB ABOVE 1000FT FOR MISSION` |
| `WP_MIN_3000FT` | `z >= 0x060000` | `CLIMB ABOVE 3000FT FOR MISSION` |
| `WP_MAX_250FT` | `z <= 0x008000` | `GO BELOW 250FT FOR MISSION` |
| `WP_UPSIDE_DOWN` | `up.z < -128` (>120° roll) **and** `z <= 0x008000` | `FLY LOW INVERTED FOR MISSION` |
| `WP_TARGETS_DOWN` | `opponent_targets_down()`: shot down, though still falling (`fpilot` only) | — |
| `WP_GATE` | tighter ±8 box **and** `z <= 0x008000` (`ppilot` only; shows split delta vs par) | `GO BELOW 250FT FOR MISSION` |
| `WP_TOUCH_AND_GO` | `model_on_ground` on runway, no need to halt (`ppilot` only) | `TOUCH DOWN ON RUNWAY FOR MISSION` |

- **Completion messages:** `WAYPOINT <n> REACHED` (`ppilot`), `NEXT GOAL COMPLETED` / `GOALS COMPLETED!` (`fpilot`), and `MISSION COMPLETE!` (`FLIGHT_MISSION_COMPLETED`). Flight continues after completion.
- **Refuel & rearm:** Coming to a full stop on a runway (`model_on_ground && flight_speed == 0`) refills `flight_fuel = kFlightFullFuel` (`0x21FFF`) and in `fpilot` calls `gun_rearm()` (0 rounds in unarmed mission 09).

---

## 3. Plane Pilot missions (`c64o/pmission.cc`)

`ppilot.prg` pairs each mission with a viewport/map **colour scheme** ([color_schemes.md](color_schemes.md)) and up to 4 navpoints (`N`). "Ideal fuel" is straight-line distance at cheapest cruise (thr 16); "Flown" and "Time" (~6.25 steps/s) are upper bounds from an autopilot restricted to real key presses.

| # | Title | Scheme | Objective | Start | Dist | Ideal | Flown | Time |
| ---: | --- | --- | --- | --- | ---: | ---: | ---: | ---: |
| 01 | Airborne | Earth | Climb to 1,000 ft | Runway 1, parked | — | — | 6% | 1 min |
| 02 | Getting Down | Earth | Land on Runway 1 | Final, 1,000 ft, 2 km out | 16 u | 3% | 2% | 1 min |
| 03 | Solo Flight | Earth | Climb to 1,000 ft, then land | Runway 1, parked | 4 u | 1% | 65% | 9–15 min |
| 04 | Find the Runway | Desert | Find Runway 1 and land | 2,000 ft, 4.5 km away | 36 u | 7% | 9% | 3 min |
| 05 | Ferry Flight | Desert | Runway 1 to Runway 2 | Runway 1, parked | 145 u | 27% | 35% | 8 min |
| 06 | Lake Patrol | Earth | 3 lakes, then land on Runway 2 | 2,000 ft, airborne | 211 u | 39% | 40% | 9 min |
| 07 | Airshow | Dusk | Low inverted pass over Runway 2, then land | 2,000 ft, 4 km out | 32 u | 6% | 40% | 11 min |
| 08 | Aerial Recon | Night | 3 cities above 3,000 ft, then land | 2,000 ft, airborne | 249 u | 46% | 50% | 10 min |
| 09 | Crop Duster | Earth | 3 fields below 250 ft, then land | 500 ft, airborne | 172 u | 32% | 27% | 6 min |
| 10 | Fuel Challenge | Dusk | Reach Runway 2 and land | 2,000 ft, tank `0x05` | 50 u | **62%** | 77% | 4 min |
| 11 | Crosswind | Earth | Land on Runway 1 in a steady west wind | Final, 1,500 ft, 3 km out | 24 u | — | — | 1 min |
| 12 | Rough Air | Desert | Land on Runway 2 in a gusting west wind | 2,000 ft, airborne | 71 u | — | — | 3 min |
| 13 | Lost in Fog | Fog | Find Runway 2 and land | 1,000 ft, airborne | 45 u | — | — | 2 min |
| 14 | Blind Approach | Fog | Land on Runway 1, cloud base 500 ft | Final, 1,500 ft, 6 km out | 48 u | — | — | 1–2 min |
| 15 | Deadstick | Desert | Glide to Runway 2 and land | 3,000 ft, empty tank, 4 km out | 30 u | — | — | 2 min |
| 16 | Evening Rain | Rain, desert | Land on Runway 1 in rain and a steady east wind | 1,500 ft, 4 km out | 33 u | — | — | 1 min |
| 17 | Mail Run | Rain | Over Town 1 in rain, then land on Runway 2 | 1,500 ft, airborne | 98 u | — | — | 3 min |
| 18 | Storm Run | Night | Land on Runway 2 through a thunderstorm and a gusting west wind | 2,000 ft, airborne | 107 u | — | — | 4 min |
| 19 | Air Race | Earth | 3 tight low gates (`WP_GATE`, split deltas vs par), then land on Runway 2 | 1,000 ft, airborne | 163 u | — | — | 4–5 min |
| 20 | Island Hopper | Desert | Touch-and-go on Runway 1, then land on Runway 2 in a light west wind | Final, 1,000 ft | 159 u | — | — | 4–5 min |
| 21 | Air Mail | Earth | Scheduled timetable: Town 1 at `01:20`, land Runway 2 at `02:50` (±20 s) | 1,500 ft, airborne | 87 u | — | — | 3 min |
| 22 | Engine Trouble | Desert | Oil leak strikes at `00:20` (seizes 35 s later); climb & glide to Runway 2 | 2,000 ft, airborne | 46 u | — | — | 2–3 min |
| 23 | Dawn Rain | Night → Dawn Rain → Rain | Pass Town 1 and land on Runway 2 in rain as dawn breaks (`00:45`, `01:30`) | 1,500 ft, airborne | 115 u | — | — | 3–4 min |
| 24 | Radio Out | Night | Nav radio fails at `00:10`; fly by compass & map via City 1 to Runway 1 | 2,000 ft, airborne | 101 u | — | — | 3–4 min |
| 25 | Captain Check | Dusk | 4-stage checkride in gusts: touch-and-go R1, gate Field 1, invert & land R2 | Final, 1,000 ft | 178 u | — | — | 5 min |

Notes:
- **01 / 03:** First waypoint is `(0, 0)` (anywhere), so the climb counts anywhere.
- **02:** Starts 16 u out at 1,000 ft (8.5:1 approach vs 6.13:1 sea-level / 4.982:1 high-alt best power-off glide at `front.z = -50`), so power is needed all the way down.
- **07:** Inverted lift is negative, leaving ~8 s between the 250 ft ceiling and ground; roll in above the runway and roll out after the pass.
- **09:** Uses 3 of the 8 field cells (numbered on navpoints); flying in the upper half of `0x2000..0x8000` avoids `< 0x4000` descent warnings.
- **15:** The dead engine is an empty tank, which nothing but standing on a runway fills. The runway is in reach with the nose from about 14° to 21° down, and not at 5° or 25°.
- **10:** Direct route uses 62% of the `0x05` tank; tight circuit lands with ~23% spare, wide pattern arrives dead-stick.

### Mission timer (`c64o/timer.cc`)

Every mission counts up from 00:00 in the clock window at the panel's top left (row 17: minutes in columns 5–6, the colon drawn in the art in column 7, seconds in 8–9), up to 99:59. `gfx.h` gives the layout (`GFX_COUNTER_*`); `fpilot` draws its ammo with the same code, three digits in row 18, columns 6–8.

- **A second is 10 whole model steps** (`kTimerStepsPerSecond`), and the model steps once a rendered frame, so slow frames and time compression cost the timer and the aircraft the same. A stock C64 draws 10.5 to 14 frames a second over the missions, so the timer runs 5 to 40% ahead of a real clock.
- It stands while paused and on the map and help screens, and for good once the mission is completed or the aircraft crashed. `R` starts it again.
- The left view shows the minutes and the colon only, as it shows the ammo's first two digits.
- Each goal met takes the time the clock shows in that step (`timer_goal_digits`), for the debrief.

### Debrief, medals, failures & career mode (`c64o/debrief.cc`, `c64o/career.cc`, `c64o/failure.cc`)

- **Landing quality & medals (`career.cc`):** Clean touchdowns are graded `GREASER` (smooth sink rate `>= -0x0060` and centered on the strip), `FIRM` (`>= -0x00C0`), or `HARD`. Completing a mission awards **Bronze**, **Silver**, or **Gold** (`mission_completed[i]` = `1..3`, shown as 1–3 `@` marks on the menu) based on landing quality, fuel remaining (captured prior to runway refuel), and time vs par (or `ON TIME` within ±20 s on 21 Air Mail), and records session-best `mm:ss` (`career_best_time[]`).
- **Ranks & logbook code (`career.cc`, `C` on menu):** Total wings (`0..75`) advance pilot rank (*Student → Private → Commercial → Bush Pilot → Captain*), granting bonus mission unlock headroom. Pressing `C` in the menu opens the Pilot Logbook screen with a 4-letter `A–Z` code (encoding missions completed, total wings, and a dual checksum with 100% single-letter typo detection) to restore progress without a disk save.
- **Mid-flight emergencies (`failure.cc`):** Mission 22 triggers a scripted oil leak at `00:20` (35 s to engine seizure), and Mission 24 triggers a nav radio failure at `00:10`.
- **Debrief (`debrief.cc`):** `Q` opens the debrief showing completion status, goals met with per-goal timestamps (and `ON TIME`/`EARLY`/`LATE` on Air Mail), flight time vs par, session best time, landing grade, fuel remaining, medal, pilot rank (or promotion / active emergency), and the current logbook code. `Q` or fire returns to the menu.

---

## 4. Weather (`ppilot`)

Set per mission in `pmission.cc`; `fpilot` has none of it, and 01–10 and 15 are in calm, clear air.

| Table | Unit | Missions | Effect |
| --- | --- | --- | --- |
| `kMissionWindX` / `kMissionWindY` | 1/32 m a whole step, x north, y west | 11 (`y = -48`), 12 and 18 (`y = -32`), 16 (`y = 24`) | Carries an airborne aircraft over the ground (`_flight_wind_step()`, `flight.cc`). Airspeed, lift and the wheels on a runway do not feel it. |
| `kMissionGusts` | flag | 12, 18 | The wind comes and goes between 1/4 and twice its strength in 16 gusts of 8 steps, most arriving with a roll or pitch bump: a full control step, half of one below 250 ft, as a full roll step is the bank limit of a landing. The same gusts every attempt. |
| `kMissionFog` | map cells (1,024 m) | 13, 14 (`2`), 17, 18 (`3`), 16 (`4`, no cap) | Caps the ground grid's radius (`world_fog`), which is 2 to 4 with altitude in clear air, and leaves out the clouds and the sun. |
| `kMissionCeiling` | `flight_eye_z >> 12`, `0x20` = 1,000 ft | 14 (`0x10`, 500 ft) | From there up (`world_in_cloud`) the viewport is all sky with no ground: the panel is all there is to fly by. |
| `kMissionRain` | `1` rain, `2` storm | 16, 17 (`1`), 18 (`2`) | Below. Wants `kMissionFog` set, as the rain takes the clouds' sprites. |

- **Crab:** 11's wind is 1.5 m a step, about 14° of crab at approach speed. An aircraft that holds north instead drifts ~700 m and misses the landing area.
- **14 has no distance readout,** so it starts far enough out that any descent steeper than about 1:22 leaves the cloud before the runway.
- **Frame pacing:** the model steps once a rendered frame, and fog leaves so little to draw (cloud: nothing) that the aircraft would fly two to four times as fast. `_pace_fog()` (`sim.cc`) holds those missions' frames to at least 4 screen refreshes on a stock C64, counted in `gfx_ticks` by the terrain raster handler.
- **Rain (`rain.cc`):** has every viewport sprite the aircraft's own markings leave: 7 in front (the orientation mark takes one), 8 to the sides, 6 behind (the fin takes two). `rain_irq()`, in the terrain raster handler, moves them every screen refresh, not every frame, so they run smoothly at any frame rate.
  - In flight it comes from ahead and above: out of one point in the front view in 32 directions, 5/32 further at every step (`rain_tab_x`/`rain_tab_y`), into the opposite point in the back view, and to the rear and down past the sides.
  - How far above depends on the airspeed (`kRainAbove`), as the rain falls as fast as ever: 13 pixels at a cruise, 20 on approach, 54 at the slowest. It is the sky's above, so the point moves round as the aircraft banks.
  - Below `kRainSlow`, standing or rolling to a stop, it falls straight down.
  - The streaks are the instruments' needles ([sprite_objects.md](sprite_objects.md)), the short one for the first three steps and then the long one, in the scheme's `rain` colour. The panel reprograms the same sprites below.
- **Lightning:** a flash every 5 to 18 s or so. `rain_light()` has whole frames drawn in other colours, a white sky over grey ground, as the sky's are colour RAM's, per cell and cached in the horizon's boxes; `rain_irq()` switches `$D021`–`$D023` with the buffer. A strike is one flash or two, which keeps it within the usual limit of three a second for photosensitive players. Thunder follows half a second to two seconds later ([sound.md](sound.md) §6).
- **Flip window:** in rain the buffers may flip only up to raster 218 and not 242 (`rain_flip_span`), as the interrupt and its sprites hold up the copy of the colours, which has to be done by the viewport's first line.
- **Cost:** rain takes about 20% of the machine, sprite DMA included; with no clouds and a smaller ground grid those missions still draw 11 to 12 frames a second.
- **Tests:** `flight_test.cc` checks the drift and the gusts, glides 15 to a landing, and flies 11–14 and 16–18 to one with the keys; `target_test.cc` checks the grid's radius in fog on the 6502.

---

## 5. Fighter Pilot missions (`c64o/fmission.cc`)

When built with `oscar64-turbo` (`FPILOT_EXTENDED=1`, auto-detected by `c64o/Makefile`), `fpilot.prg` ships **16 missions** with lean Earth / Dusk / Night viewport colour schemes ([color_schemes.md](color_schemes.md)), live ground flak bursts over defended targets (missions 14 and 16), and high-speed boom-and-zoom aces. Building with vanilla `oscar64` (`FPILOT_EXTENDED=0`) trims those to the 12 core Earth-palette missions while keeping wounded-opponent smoke and Mission 01's recon evasive dive.

Airborne starts launch at cruise (`0x88 << 4 = 2176`, throttle `18`, facing `kMissionStartTurns` quarter turns left of north); parked starts (`start_z == 0`) start idle on Runway 1. All start with full fuel (`0x22`) but 12 (`0x0E`), and with 600 on the ammo counter (120 rounds) but 09 (none).

- **Navpoints:** Two fixed slots — `1: TARGET` (tracks active opponent) and `2: HOME BASE` (Runway 1). `N` locks to `HOME BASE` once `opponent_none_left()`.
- **Two-tier completion:** `kMissionGoals = 1` (`GOALS COMPLETED!`, 1 menu checkmark) when combat/escape goals pass; `kMissionCompleted = 2` (`MISSION COMPLETE!`, 2 checkmarks) after also landing and halting on Runway 1.
- **Debrief (`c64o/debrief.cc`):** Pressing `Q` opens the debrief screen (mission title, `GOALS`, 6-tier `YOUR AIRCRAFT` damage status, 5-digit `ROUNDS FIRED` / `ROUNDS ON TARGET`, `ENEMIES SHOT DOWN` plane glyphs, `ACCURACY`, and `RATING`) before returning to the menu.
- **Time to action:** every mission has its first shots, the player's or theirs, within a minute of the start, and within half of one where the targets come from out of view (04 and 07 are allowed 40 and 45 s). `mission_test.cc` flies each and fails above that; the autopilot gets 17, 21, 23, 35, 15, 33, 40, 22, 19, 15, 15, 25, 21, 12, 15, and 33 s for 01–16.

Full wave tables, AI behaviours, flak, and damage mechanics live in [opponent_ai.md](opponent_ai.md).

| # | Title | Scheme | Start | Opponents / Waves | Goal |
| ---: | --- | --- | --- | --- | --- |
| 01 | Recon Intercept | Earth | Airborne, 770 m behind it, 500 ft under | 1 bomber (5,000 ft, speed 1750; dives to 4,000 ft & boosts `+150` once damaged) + 1 Hunt fighter 1.5 km behind the player | Down both before the bomber escapes + land |
| 02 | Bomber Raid | Earth | Airborne, 1 km behind them, 500 ft under | 2 waves × 2 bombers (3,000/3,500 ft, speed 1500, then 1400) | Down all 4 before the city + land |
| 03 | Ambush | Dusk | Airborne | 2 parked at Runway 2 (`z = 5 m`) + 2 Hunt fighters (3 km west of the player) | Destroy parked targets, down hunters + land |
| 04 | Scramble | Earth | Runway 1, parked | 2 Pass fighters + 2 Hunt fighters (3 km west of the player) | Survive strafe, down waves + land |
| 05 | Head On | Earth | Airborne | 2 Hunt (N) + 2 Hunt (1.5 km south of the player) | Down both hunter waves + land |
| 06 | Big Week | Earth | Airborne | 3 waves × 2 bombers over city | Down ≥ 2 of 6 + land |
| 07 | Way Home | Dusk | Airborne (wp 1), ~40 s short of the first patrol | 2 Provoked+Stray patrols in turn | Return and land at Home Base |
| 08 | Turkey Shoot | Earth | Airborne, on their circuit, 900 m behind | 3 waves × 2 Path fighters at Runway 2 | Down ≥ 5 of 6 + land |
| 09 | Unarmed Escape | Night | Airborne (`kMissionUnarmed`, 0 ammo) | 2 Hunt+Stray fighters ahead/flanking | Outrun hunters and land |
| 10 | Combat Patrol | Dusk | Airborne | 2 Boom-and-Zoom aces (6,000 ft, speed 2400, behind) + 2 Hunt (1.5 km south of the player) | Down both hunter waves + land |
| 11 | Gauntlet | Earth | Airborne, 3,000 ft | 3 waves × 2 Hunt fighters: 05's two pairs, 04's second between them | Down all 6 + land |
| 12 | Bingo Fuel | Dusk | Airborne, 3.8 km from Runway 1, `0x0E` fuel (~6 min at full throttle) | 2 Provoked fighters patrolling 1.2 km west of Runway 1 + 2 Hunt (3 km west of the player) | Down all 4 + land before the tank is dry |
| 13 | Night Intercept | Night | Airborne, 1 km behind bombers, 2,500 ft | Wave 1: 2 night bombers to city + Wave 2: 2 Hunt fighters (3 km west) | Down all 4 before the city + land |
| 14 | Flak Alley | Dusk | Airborne, 2 km west of Runway 2, 2,000 ft | Wave 1: 2 Runway 2 defenders (speed 1950) + Wave 2: 2 Hunt (west), **live flak over Runway 2** | Down all 4 through flak + land |
| 15 | Ace Duel | Dusk | Airborne, 2.4 km north of aces, 6,000 ft | 2 high-altitude Boom-and-Zoom aces (speed 2400, head-on) | Down both aces + land |
| 16 | Night Raid | Night | Airborne, 1.3 km south of city, 2,000 ft | Wave 1: 2 night bombers over city + Wave 2: 2 Hunt (south), **live flak over city** | Down all 4 in flak + land |

---

## 6. Map feature coordinates (`world_map.cc`)

Every waypoint sits on the terrain feature named in its briefing: 2 runways, 3 lakes, 1 city, 2 towns, and 8 field cells.

| Feature | World units `(x, y)` |
| --- | --- |
| Runway | `(32, 64)` · `(96, 192)` |
| Lake | `(16, 208)` · `(64, 224)` · `(88, 16)` |
| City | `(16, 104)` |
| Town | `(104, 152)` · `(112, 232)` |
| Fields | `(56, 176)` · `(104, 112)` · `(48, 136)` · `(64, 96)` · `(72, 56)` · `(8, 160)` · `(48, 24)` · `(120, 72)` |
