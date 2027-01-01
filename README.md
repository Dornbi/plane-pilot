# Plane Pilot & Fighter Pilot

Plane Pilot and Fighter Pilot are 3D flight simulators for the C64.

https://github.com/user-attachments/assets/13562c73-9a2b-4c31-8942-eb1a028924d9

## History and motivation

Plane Pilot and Fighter Pilot show how modern compilers and AI tools can
be used to create something retro in 2026. It is also an attempt
to push the boundaries of the machine in a somewhat non-typical genre -
3D simulations - something the C64 was absolutely not designed to do.

## Credits

This project would not have been possible without:

- First and foremost, the [oscar64](http://github.com/drmortalwombat/oscar64)
  C cross-compiler from [drmortalwombat](https://github.com/drmortalwombat).
  Make sure to check out his [itch.io](https://drmortalwombat.itch.io/)
  page as well, with many great C64 games!
- Most of the actual testing was done on the VICE emulator.
- Many of the tools and techniques to develop this did not exist back in the 80s.
  Including but not limited to: C was not mature, Python, but even basic things
  like LZO compression.
- While there is a human in charge, and he has even written and optimized a lot
  of the code; the development process has made extensive use of AI coding tools.
  Antigravity and Gemini was involved during early prototyping, and many of the later features were built using Claude Opus 5.

## How to play

There are many online and offline C64 emulators.
One of the easiest: https://ty64.krissz.hu/

Click the web icon and paste either URL:

```
https://github.com/Dornbi/plane-pilot/raw/refs/heads/main/bin/ppilot.prg
```

```
https://github.com/Dornbi/plane-pilot/raw/refs/heads/main/bin/fpilot.prg
```

Alternatively, download the binary and upload it to any of the online or offline emulators:

- [ppilot.prg](bin/ppilot.prg) — Plane Pilot: 25 peaceful missions, career ranks and 4-letter logbook code, per-mission colour schemes, weather, sound effects, music, the arcade flight model, and the debug view behind `D`
- [fpilot.prg](bin/fpilot.prg) — Fighter Pilot: 16 combat missions (Day, Dusk, and Night) against fighters and bombers in waves, boom-and-zoom aces, ground flak, progressive aircraft damage, debrief screen, and no debug view

Emulators:

- https://c64online.com/ (online)
- https://retrogamecoders.com/c64-emulator/ (online)
- [VICE](https://vice-emu.sourceforge.io/) (offline)

## Features

What you can do in Plane Pilot:

- Select and play from 25 distinct peaceful missions with waypoint, race gate, touch-and-go, and timetable objectives
- Fly in crosswind, gusts, fog, low cloud, rain, and thunderstorms — including dawn breaking in rain
- Earn Bronze, Silver, and Gold medals based on landing quality, time, and fuel; advance through 5 pilot ranks and save/restore progress with a 4-letter logbook code (`C` in the menu)
- Interactive main menu and mission selection: the first 3 missions are open, and completions and rank promotions unlock more
- Take off, navigate, land, and taxi on runways with centerline dots and scattered trees around the airfield
- Dynamic flight model: speed, altitude, pitch/roll/yaw, stall recovery, flap lift/drag, gear drag, and fuel consumption
- SID sound effects: engine roar, stall alarm, touchdown squeal, flap/gear clicks, crash sound effects
- Full-screen map view (`M`) showing the terrain, mission waypoints, aircraft location
- Instrument panel
- Look forward, left, right, and back over the tail
- Maintain almost 10 frames per second on standard C64 hardware

Fighter Pilot is the combat version using the same engine:

- Fly 16 combat missions across Day, Dusk, and Night colour schemes
- Dogfight enemy fighters, including high-altitude boom-and-zoom aces
- Intercept bombers with rear gunners and weave through ground flak bursts
- Track wounded opponents trailing smoke and sustain progressive aircraft damage

- Keyboard and Port 2 joystick controls (stick for pitch/roll/menu, fire for guns/confirm)

Instrument panel:

![Instrument panel](screens/panel.png)

## Controls

To fly the plane you can use the following keys:

| Keys            | Action                                |
| --------------- | ------------------------------------- |
| `I` `J` `K` `L` / Joy 2 | Roll and pitch (tap for fine half-step, hold for full rate) |
| `A` `S`         | Yaw                                   |
| `+` `-`         | Throttle up and down                  |
| `F`             | Toggle flaps                          |
| `G`             | Toggle landing gear                   |
| `B`             | Wheel brakes (on ground)              |
| `Space` / Joy 2 Fire | Fire (Fighter Pilot only) / confirm |
| `1` `2` `3` `4` | Look left, forward, right, back       |
| `N`             | Toggle Nav point 1 / 2 (runways)      |
| `M`             | Toggle map view                       |
| `R`             | Reset to starting state               |
| `P`             | Pause / Resume flight                 |
| `T`             | Time compression: 2x / 4x / off       |
| `V`             | Volume: full / low / off (any screen) |
| `D`             | Toggle debug view (Plane Pilot only)  |
| `C`             | Pilot logbook & 4-letter code (Plane Pilot menu) |
| `H`             | Show the help screen                  |
| `Q`             | Quit to menu, by the debrief          |

The help screen (`H`) is also available from the main menu.

## Development

See [docs/development.md](docs/development.md) for more details.

At first only missions 1-3 can be flown, and each mission completed opens the
next. For testing, `Ctrl-M` in the main menu opens every mission until the
machine is reset.

## Updates

### 2026-12-31

Plane Pilot (`ppilot.prg`):

- Added runway centerline dots and scattered ground trees (`c64o/landmarks.cc`),
  with a subsequent RAM footprint optimization.
- Fixed ground off-runway crash handling and Mission 23 briefing text.

Fighter Pilot (`fpilot.prg`):

- Hidden enemy navpoint, map marker, and callouts until first contact in evade
  missions.
- One-way bombers keep flying until out of range, and `16 NIGHT RAID` requires
  all 4 kills.
- Dusk scheme now uses white tracers; Night scheme uses purple for far
  opponents.

Both games:

- Fixed keyboard polling when Port 2 joystick Fire grounds PA4 (`I`/`J`/`K`).

### 2026-12-30

Fighter Pilot (`fpilot.prg`):

- Expanded to 16 combat missions: added `13 NIGHT INTERCEPT`, `14 FLAK ALLEY`,
  `15 ACE DUEL`, and `16 NIGHT RAID`.
- Lean per-mission colour schemes (Earth, Dusk, and Night) across existing and
  new missions, with Night Fighter high-contrast silhouettes and halved enemy
  spotting range.
- Ground anti-aircraft flak bursts over enemy Runway 2 (`14 FLAK ALLEY`) and
  the city (`16 NIGHT RAID`).
- Smarter dogfight AI: wounded opponents trail intermittent smoke puffs,
  Mission 01's recon dives and accelerates once damaged, and high-speed aces
  fly vertical boom-and-zoom passes.
- Automatic `FPILOT_EXTENDED` build gating (`c64o/Makefile`) so vanilla
  `oscar64` still builds a trimmed 12-mission binary cleanly.

### 2026-12-28

Plane Pilot (`ppilot.prg`):

- Expanded to 25 missions: added Air Race (low gates with par split deltas),
  Island Hopper (touch-and-go relay), Air Mail (scheduled timetable),
  Engine Trouble (mid-flight oil leak to engine seizure), Dawn Rain
  (clock-driven transition from Night Rain through Dawn Rain to Daylight Rain),
  Radio Out (nav-radio failure at night), and Captain Check (4-stage finale in
  gusts).
- Landing quality grading (`GREASER` / `FIRM` / `HARD`), Bronze / Silver / Gold
  medals, session best times, and expanded debrief.
- Career mode with 5 pilot ranks (`STUDENT` to `CAPTAIN`), wing counter (`0/75`),
  and a 4-letter `A–Z` logbook code (`C` in the menu) to write down and restore
  progress without a disk save.

### 2026-11-14

Fighter Pilot (`fpilot.prg`), new:

- 10 combat missions, with guns and ammo.
- Enemy fighters and bombers, drawn as filled 3D aircraft.
- Opponent AI for fighters to hunt the players and bombers to shoot from the rear.
- Player can have damage when being hit.
- Sounds for the guns and for being hit.
- Debrief screen.
- No debug view, which frees the RAM for all of the above.

Plane Pilot (`ppilot.prg`):

- Each mission has a colour scheme for the sky, ground, clouds and map view:
  Earth, Desert, Dusk or Night.

Both games:

- Time compression on `T`: 2x, 4x, off.
- Landing and coming to a halt refuels.
- Rearranged and redrawn instrument panels.
- Bugfix: a race in the sprite double buffer made the clouds flicker.
- Faster rendering and a lot of free RAM from many optimisation passes.

### 2026-09-12

- A fourth view, `4`: over the tail, 180 degrees from the nose.
- The back view shows the vertical stabilizer.

### 2026-08-30

- Bugfix: Waypoint matching check and made it work for every copy of the world.
- Bugfix: Fixed Crop Duster margins to make it flyable.
- Bugfix: Added altitude limit for the Airshow pass.
- Bugfix: Increased margin for the Fuel Challenge mission.

### 2026-08-29

- Updated counters on the debug screen.
- Optimized the flight model.

### 2026-08-07

- Missions & Objectives: Added 10 playable missions.
- Engine sound.
- Updated flight physics: takeoff roll, touchdown flare, rollout, flaps, gear, etc.
- Map View: Full-screen map view .
- Messages: On-screen messages.
- Added host tests.

### 2026-07-05

- Added support for polygons: runway, lakes
- There is a 32x16 basic map now (map view coming)
- Added support for side views (left and right)
- Many optimizations and bug fixes

### 2026-04-30

- First release.

## Inspirations

- **Stunt Car Racer** is one of the best 3D games for C64, released in 1989 - served
  as a motivation to create a playable, fast 3D game([YouTube](https://www.youtube.com/watch?v=KMgjmIW8fd8)).
- **Spitfire 40** is a flight sim from 1985 with an unplayably low frame rate - served as
  extra motivation to make it fast ([YouTube](https://www.youtube.com/watch?v=cpq0VzBINno)).
- **Chuck Yeager's Air Combat** is a much more advanced flight sim for DOS/PC from 1991,
  served as an inspiration for the horizon rendering and other features ([YouTube](https://www.youtube.com/watch?v=L1x7229289w)).

## License

Plane Pilot is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.

Copyright (C) 2026 Peter Dornbach. The full text is in [LICENSE](LICENSE).
