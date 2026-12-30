# Gameplay Improvement Ideas (`ideas.md`)

Backlog of concrete gameplay ideas that fit the current engine and RAM budgets (in `fpilot.prg` ~366 B free in main for code and data, plus ~77 B of `bss2` for variables; in `ppilot.prg` ~9.5 KB allocatable — 8.7 KB at `$AE00` + 527 B `bss2` — plus 1 KB at `$D000–$D3FF` unused during flight).

---

## Plane Pilot (`ppilot`) — Clock & dynamic world

1. **Timed missions: Air Race & Island Hopper (~250–400 B) — *Implemented***
   - **Air Race:** Low-altitude pylon gates (`WP_MAX_250FT`, tighter box radius) with HUD split deltas against par/best time using `timer_goal_digits` (`missions.md` §3).
   - **Island Hopper:** Sequential full-stop or touch-and-go landings across runways against gold/silver/bronze par times.

2. **Scheduled timetable flights ("on time", not just fast) (~250–400 B) — *Implemented***
   - Commuter / mail runs where each runway or town has a target arrival window on the panel clock (e.g. `02:00 ± 15 s`). Arriving early requires economical loitering or a proper traffic circuit; falling behind forces high throttle at steep fuel cost.

3. **Time-of-day transitions driven by the clock (~350–500 B) — *Implemented (Mission 23 Dawn Rain)***
   - `color_scheme` is already a mutable 45-byte RAM struct (`pmission.cc`). Advancing `Earth → Dusk → Night` (or `Night → Dusk → Earth` at dawn) at clock milestones (`box_invalidate()`, `render_sky_rows = 0`) turns the clock into a natural "beat sundown before the unlit field goes dark" deadline.

4. **Evolving weather fronts on the clock (~300–450 B)**
   - Step `world_fog`, `world_ceiling`, `rain_level`, and wind/gusts at set clock times: a clear VFR departure that deteriorates into a low-ceiling rainstorm if the pilot dawdles, or a socked-in destination requiring a timed fuel-conserving hold until `"WEATHER CLEARING"`.

5. **Dead-reckoning IFR challenge (~200–350 B)**
   - Optional realism toggle or fog/sea mission where `M` shows only the static paper chart (no live aircraft sprite) and nav lamps are dark, so navigation relies on compass heading, airspeed, wind crab, and leg timing on the panel clock.

---

## Plane Pilot (`ppilot`) — Mechanics, traffic & world cues

6. **Precision mail / supply drop on `Space` / Fire (~400–700 B)**
   - `Space` / Joy 2 Fire is currently unused during flight in `ppilot` (`sim.cc`). Releasing a mailbag or relief crate simulated with gravity + aircraft velocity + wind drift (`kMissionWindX/Y`) and drawn as 1 falling viewport sprite gives low passes (17 Mail Run, 18 Storm Run, bush missions) an active skill mechanic.

7. **Thermals & soaring / glider cross-country (~350–550 B)**
   - Deterministic updraft columns under `clouds.cc` cumulus cells (or over sunlit yellow fields) that add climb lift, deflect the VSI needle `+`, and shift Voice 2 wind pitch. Enables an unpowered sailplane mission (`start_fuel = 0`, 1,500 ft start) where you thermal under clouds before dusk kills lift.

8. **Mid-flight emergencies & random failures (~350–600 B) — *Implemented***
   - Port/adapt `damage.cc`-style failures triggered at a clock timestamp mid-cruise (or via a menu "Random Failures" toggle): oil leak with a ~45 s clock countdown to engine seizure, fuel leak, jammed flaps/gear, or frozen altimeter/compass in cloud.

9. **Peaceful 3D air traffic, formation & SAR (~2.5–3.8 KB, reusing `planes.cc`)**
   - `planes.cc` + `planes_asm.cc` (~3.5 KB) fits comfortably in `ppilot`'s 8.7 KB main tail, and `$D000–$D3FF` (16 sprite blocks) is completely free during `ppilot` flight. Stripping combat/guns leaves a ~1 KB civilian traffic driver for:
     - **Formation airshow:** Hold within 150 m of a lead aircraft around a timed circuit.
     - **Active traffic pattern:** Sequence behind another aircraft on final (`"RUNWAY OCCUPIED"` / collision hazard).
     - **Search & rescue:** Visually spot a downed aircraft (`kOpponentParked`) in desert or fog without a navpoint lock, then drop supplies or land nearby.

10. **Vertical 3D world sprites: windsock, PAPI, pylons & balloons (~400–900 B)**
    - Add vertical billboard objects via `sprites_stack_add()`: twin air-race pylons to fly between, a runway threshold windsock / PAPI glide-slope light cue for night and blind approaches, or drifting hot-air balloons at 1,000–2,500 ft for a photo/slalom mission.

11. **Audio localizer / marker beacon in IMC (~250–400 B)**
    - Use idle SID Voice 3 during fog/cloud missions (13, 14) for a subtle Morse/localizer pulse whose cadence steadies on runway centreline, plus outer/inner marker beeps at 2 km and 500 m out.

---

## Plane Pilot (`ppilot`) — Scoring, sandbox & career

12. **Landing quality grader, medals & best times (~600–900 B + 36 B `bss2`) — *Implemented***
    - Score landings in `debrief.cc` on touchdown sink rate (`GREASER` / `FIRM` / `HARD`), centreline offset, fuel remaining, and clock time vs par. Persist Bronze/Silver/Gold wings (`1..3` marks on `menu.cc`) and session-best `mm:ss` per mission.

13. **Free Flight customizer (~600–900 B)**
    - Menu item (`00 FREE FLIGHT`) to pick colour scheme (`Earth`/`Desert`/`Dusk`/`Night`), weather (`Clear`/`Wind`/`Gusts`/`Fog`/`Ceiling`/`Rain`/`Storm`), start (`Runway 1`/`Runway 2`/`Cruise`/`Final`), and random failures, turning existing tables into an open sandbox.

14. **Career mode (~1.5–2.5 KB) — *Implemented***
    - Ranks (*Student → Private → Commercial → Bush Pilot → Captain*) that unlock missions, scored on landing quality, fuel left, and flight time, with a short base-32 logbook code to write down instead of a disk save (KERNAL is banked out).

---

## Fighter Pilot (`fpilot`) — Combat feedback & readability

15. **Dedicated gunsight bitmap for `fpilot` (0 runtime bytes, 0 cycles)**
    - Sprite block 80 (`$D400`) holds the front-view orientation mark. Generating a subtle crosshair/stadia reticle (sized to a 20 m fighter span at 200 m convergence) in `tools/generate_sprites.py` makes deflection shooting and range estimation clearer at zero runtime cost.

16. **Distinct enemy tracer colour (~5–15 B)**
    - Player and opponent tracers both draw in `kColorYellow` (`gun.cc`). Drawing enemy-owned rounds in `kColorLightRed` or `kColorWhite` makes fire streaking past from 6 o'clock unmistakable before a hit lands.

17. **Hold-to-glance / quick-peek views (~30–80 B)**
    - Checking behind you in Missions 05 and 10 currently requires pressing `4` then `2`. `_poll_held()` (`sim.cc`) already scans `1..4` every step; snapping `1`/`3`/`4` back to `VIEW_CENTER` on release (or toggling `CENTER ↔ BACK` on `2`) makes defensive flying much smoother.

18. **Live enemy contacts on the `M` tactical map (~70–110 B, 0 VRAM)**
    - `map.cc` uses only sprites 0–1 for the player's green cross while sprites 2–7 sit disabled and the needle bitmaps at `$D7C0–$DFFF` stay intact. Plotting both live opponents on sprites 2–5 as red aircraft crosses with their actual headings turns `M` into a Fighter Command plotting table.

19. **Minimal Night Fighter intercept & Dusk/Night schemes (~200 B) — *Implemented (`FPILOT_EXTENDED=1`)***
    - Lean 25-byte `Earth / Dusk / Night` viewport schemes in `fpilot.prg` (`fmission.cc`), with white/light-grey/orange Night Fighter silhouette contrast, halved provoked spot range, and dedicated night missions (`13 NIGHT INTERCEPT`, `16 NIGHT RAID`) plus live AA flak (`14 FLAK ALLEY`, `16 NIGHT RAID`).

---

## Fighter Pilot (`fpilot`) — Clock, AI & mission twists

20. **Clock-triggered wave reinforcements (~60–90 B)**
    - Waves in `opponent.cc` currently wait until *both* active enemies are downed and smoke clears. Feeding the next wave into an open slot once the clock passes a threshold forces pilots to finish a 1v1 before a fresh wingman arrives.

21. **Countdown deadlines & par-time `ACE` badges (~100–140 B + 24 B `bss2`)**
    - Per-mission countdown mode on 01 Recon Intercept, 02 Bomber Raid, and 04 Scramble (time until escape, city raid, or airfield strafe), plus recording `COMBAT TIME` / `FLIGHT TIME` in `debrief.cc`, requiring par time for `ACE`, and persisting `ACE` (`*` plane glyph) on `menu.cc`.

22. **Timed pit-stop rearm & field patch on Home Base (~60–90 B)**
    - Restrict `gun_rearm()` / refuel to Home Base (Runway 1) instead of any runway, and tick ammo/fuel up over ~6–10 clock seconds while halted (`"REARMING..."`), optionally clearing one non-seized damage bit at completion.

23. **Timed survival / "Hold the Sector" mission (~40–70 B)**
    - Clock-gated objective (`WP_SURVIVE_TIME`) where hunter waves recycle into empty slots until relief arrives at `mm:ss`, or an unarmed decoy mission keeping patrols provoked until the timer expires.

24. **02 Bomber Raid and 06 Big Week: an escorted wave (~20–40 B)**
    - One bomber and one hunting fighter in the same pair, as 01 has, so the player has to choose. A row of its own (~20 B); the fighter flies `kOpponentEscort` faster than the bomber by itself. `opponent_step()`'s offset test places a row by its slot 0, a bomber's on the map and a hunter's around the player: as a later wave it has to look at each slot.

25. **01 Recon Intercept & half-health wounded reactions (~50–90 B) — *Implemented***
    - On 01's first hit, the recon dives and speeds up into a chase. More generally, at half hits (5 fighter / 8 bomber), pulse an intermittent grey smoke puff every ~16 steps and reduce hunter speed/climb (or set `kOpponentStray` to bug out), giving visual target ID in a 2v1 furball.

26. **200 m convergence sweet-spot damage (~35–50 B)**
    - Wing guns converge at 200 m (`gun.cc`), yet all hits deal 1 damage out to 600 m. Counting hits inside `< 220 m` as 2 hits rewards pushing inside bomber rear-gunner range instead of sniping from afar.

27. **Boom-and-zoom high-speed aces (~50–70 B) — *Implemented (`FPILOT_EXTENDED=1`)***
    - Give fast hunter pairs (`speed >= 2300`, e.g. 10 Combat Patrol) a post-pass straight extension and `+3` climb for ~20 steps before turning back in, forcing vertical energy fighting rather than flat turn circles.
