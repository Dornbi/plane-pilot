# Per-Mission Colour Schemes (`color_schemes.md`)

Shipped in **`ppilot.prg`** (all 8 schemes + fog/rain + map palettes) and in **`fpilot.prg`** when built with `FPILOT_EXTENDED=1` (lean 3-scheme Earth / Dusk / Night viewport palettes; `make -C c64o COLOR_SCHEMES=` or vanilla `oscar64` builds with `FPILOT_EXTENDED=0` compile all `COLOR_*` macros to the Earth constants in `c64o/color.h`, `c64o/world.h`, `c64o/map.cc`).

`kGfxDotGround = 8` (a dedicated sentinel separate from colour indices `0..7`) in both builds so Night's green dots do not collide with ground-coloured dots.

---

## 1. Mission-to-scheme mapping (`c64o/pmission.cc` `kMissionScheme`)

| Scheme | Missions |
| --- | --- |
| **Earth** (0) | 01 Airborne, 02 Getting Down, 03 Solo Flight, 06 Lake Patrol, 09 Crop Duster, 11 Crosswind |
| **Desert** (1) | 04 Find the Runway, 05 Ferry Flight, 12 Rough Air, 15 Deadstick |
| **Dusk** (2) | 07 Airshow, 10 Fuel Challenge |
| **Night** (3) | 08 Aerial Recon, 18 Storm Run |
| **Fog** (4) | 13 Lost in Fog, 14 Blind Approach |
| **Rain** (5) | 17 Mail Run |
| **Rain, desert** (6) | 16 Evening Rain |
| **Dawn Rain** (7) | 23 Dawn Rain (transitions `Night → Dawn Rain → Rain` on the clock at `00:45` and `01:30`) |

### Fighter Pilot mapping (`c64o/fmission.cc` `kMissionScheme`, `FPILOT_EXTENDED=1`)

| Scheme | Missions |
| --- | --- |
| **Earth** (0) | 01 Recon Intercept, 02 Bomber Raid, 04 Scramble, 05 Head On, 06 Big Week, 08 Turkey Shoot, 11 Gauntlet |
| **Dusk** (1) | 03 Ambush, 07 Way Home, 10 Combat Patrol, 12 Bingo Fuel, 14 Flak Alley, 15 Ace Duel |
| **Night** (2) | 09 Unarmed Escape, 13 Night Intercept, 16 Night Raid (uses Night Fighter contrast sprites & halved spot range) |

---

## 2. Viewport palettes (`kColorSchemes[7]` in `pmission.cc`)

In MCCM, colour-RAM slots (`sky8`, `grad1_8`, `dot[]`, `obj[]`) are limited to C64 colours `0..7` (bit 3 = multicolour flag `| 0x08`). Status messages use the inverted font on a black strip, so message text renders in `$D021` (`grad2`).

| Field | Earth (0) | Desert (1) | Dusk (2) | Night (3) |
| --- | --- | --- | --- | --- |
| `sky8` (col RAM) | `6` blue `\| 8` | `6` blue `\| 8` | **`4` purple `\| 8`** | `0` black `\| 8` |
| `grad1_8` (col RAM) | `3` cyan `\| 8` | `7` yellow `\| 8` | `7` yellow `\| 8` | `2` red `\| 8` |
| `grad2` (`$D021`) | `14` lt blue | `15` lt grey | `10` lt red | **`11` dk grey** |
| `ground` (`$D022`) | `5` green | `8` orange | **`11` dk grey** | **`9` brown** |
| `grndobj` (`$D023`) | `8` orange | `9` brown | `8` orange | `15` lt grey |
| `cloud` (sprite) | `1` white | `1` white | `1` white | `12` med grey |
| `sun` (sprite) | `7` yellow | `7` yellow | `7` yellow | `1` white |
| `fin` (sprite, offset 7) | `15` lt grey | `15` lt grey | **`12` med grey** | `12` med grey |
| `rain` (sprite) | `15` lt grey | `15` lt grey | `15` lt grey | `14` lt blue |
| `dot[0..6]` tweaks | default | default | default | cyan→green, yellow→red |
| `obj[0..8]` tweaks | default | default | town/city→yellow | yellow fields→red, town/city→yellow, **runway stays `0` black** |

**Fog (4)** has a white sky, gradient and horizon (`sky8`, `grad1_8`, `grad2` all `1`), and `_color_fog()` (`sim.cc`) shades the ground by altitude, in `$D022`/`$D023` and in the active `color_scheme`: white (`1`) with light grey (`15`) objects from 500 ft up, so that there is no horizon; light grey with medium grey (`12`) below that; and medium grey with dark grey (`11`) below 250 ft. On the way up each step comes 50 ft later. White is colour RAM's only pale colour, so the orientation mark (`mark`) is black in this scheme, white in the others, and the fin dark grey. Its clouds and sun are never drawn (`world_fog`, [missions.md](missions.md) §4).

**Rain (5)** is Earth under black cloud: `sky8` black, `grad2` medium grey, `grad1_8` white along the horizon, brown ground objects and light grey rain. **Rain, desert (6)** has the same sky over Desert's orange ground, with Desert's map.

---

## 3. Map view palettes (`ColorScheme::map[18]`)

The map view ([map.md](map.md)) uses `COLOR_MAP_GROUND` (the scheme's `map_ground`: its `ground`, but medium grey in Fog, whose light grey would hide the white overlay) for `$D021` (bit pair `00`) and `MAP_TILE_COLORS[tile]` for per-tile pairs `10`/`11`. White (`01`, flight path / navpoint digits / compass) and light green (aircraft marker) stay constant across all schemes.

| Scheme | Map `$D021` (`ground`) | Notable tile-colour overrides |
| --- | --- | --- |
| **Earth** | `5` green | Default `kMapTileColors` |
| **Desert** | `8` orange | Brown/orange sand & muted grid |
| **Dusk** | **`11` dk grey** | Dark-grey grid (`0xB0`), warm towns/cities |
| **Night** | **`9` brown** | Black runway with light-grey markings (keeps white navpoint digits visible), dimmed fields/water |

---

## 4. Implementation & RAM footprint

- **Struct (`c64o/color.h`):** `ColorScheme` is **45 bytes** in `ppilot` (8 scalar fields + `dot[7]` + `obj[9]` + `map[18]` + `mark` + `map_ground` + `rain`; `ground`, `grndobj`, and `rain` pinned by `static_assert` in `c64o/rain.h`), and **29 bytes** in `fpilot` (omits `map[18]`, `map_ground`, and `rain`, adding `opp_far`, `opp_fighter`, `opp_bomber`, and `tracer` — white in Dusk, yellow in Earth and Night; `map.cc` keeps Earth's map palette).
- **Storage:** `ppilot` (`c64o/pmission.cc`): `kColorSchemes[8]` (360 B) + `color_scheme` (45 B BSS) + `kMissionScheme[25]` (50 B) = **455 B**. `fpilot` (`c64o/fmission.cc`): `kColorSchemes[3]` (87 B) + `color_scheme` (29 B `bss2`) + `kMissionScheme[16]` (16 B `uint8_t` offsets) = **132 B**.
- **Loading (`sim.cc:_start_mission()`):** Copies the mission's 45-byte scheme into `color_scheme`, calls `box_invalidate()`, and resets `render_sky_rows = 0` so sky colour RAM refreshes cleanly.
- **Read sites:** `render.cc` / `render_asm.cc` (`COLOR_SKY8`, pinned at `color_scheme + 0` in `render_asm.cc`), `box.cc` / `box_asm.cc` (`COLOR_SKY8`, `COLOR_GRAD1_8`), `mem.cc` (`COLOR_GROUND`, `COLOR_GRNDOBJ`), `gfx.cc` (`COLOR_GRAD2`), `msg.cc`, `clouds.cc` (`COLOR_CLOUD`), `world.cc` (`COLOR_SUN`, `COLOR_DOT`, `COLOR_OBJ`), `sprites.cc` (`COLOR_FIN`, `COLOR_MARK`), and `map.cc` (`COLOR_MAP_GROUND`, `MAP_TILE_COLORS`).
- **Previewing:** `tools/shot.cc` accepts `-DSHOT_SCHEME=<0..6>` to render any pose under a specific scheme.
