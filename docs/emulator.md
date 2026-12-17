# Running Headless in VICE (`x64sc`)

Automated tests, screenshots, and cycle benchmarks run the real `.prg` binaries in cycle-exact `x64sc` (VICE 3.x) without human input.

## Setup

Install VICE so `x64sc` is on `PATH` (on macOS, add `/Applications/vice-x86_64-gtk3-*/bin` or `/Applications/vice-arm64-gtk3-*/bin`; on headless Linux, `xvfb-run` wraps `x64sc` automatically when `DISPLAY` is unset).

All scripts pass `-default` so `~/.config/vice/vicerc` never leaks user settings into test runs, plus `-sounddev dummy -warp -keybuf ""`.

### Avoiding focus steal on macOS

`make prg` launches `x64sc` twice on a passing `target_test` (five times on failure), and `make_shots.sh` / `bench.sh` launch it once per scene. On macOS, `x64sc` activates to the foreground on launch; `tools/vice_nofocus.sh` (which compiles `tools/vice_nofocus.m` once into `out/vice_nofocus.dylib` and injects it via `DYLD_INSERT_LIBRARIES`) suppresses activation so the terminal keeps focus.

## Reading C64 memory: `tools/vice_dump.sh`

`vice_dump.sh` runs a `.prg` in `x64sc`, breaks on an instruction via `-moncommands`, prints a global's bytes with `m`, and quits:

```bash
tools/vice_dump.sh <prg> <break-addr> <dump-start> <dump-end> [hits]
```

Typical workflow:
1. Build with `-g` (`c64o/Makefile` already passes `-g`) so oscar64 emits `.lbl` / `.asm` / `.map`.
2. Look up the break address (e.g. a function entry or a `nop` marker) and the variable's address in `.lbl` or `.map`.
3. Pass `hits` (default 1) to skip earlier iterations (`ignore 1 <hits-1>`).

### Timing caveats

- **`x64sc` is cycle-exact** (unlike `x64`, which is line-accurate); always use `x64sc` for timing and raster-split checks.
- **CIA2 timer init:** `bm_init()` starts CIA2 timers A+B as a chained 32-bit countdown. It is active in `ppilot.prg` (built with `-D__ENABLE_DEBUG__`), and a no-op in `fpilot.prg` or `DEBUG=` builds — custom probes (`tools/bench.cc`, `c64o/proto/cycles_probe.cc`) call `bm_init()` directly or compile with `-D__ENABLE_DEBUG__`.
- **Two frames minimum:** Measure after at least one warm-up frame so `box_prepare()` and `COL` (which lags `TOT` by one frame) are in steady state.

## On-target tests: `tools/run_target_test.sh`

`make -C c64o test` compiles [c64o/test/target_test.cc](../c64o/test/target_test.cc) with oscar64 and runs it in `x64sc`:
- On pass, `vice_dump.sh` runs **twice** (reading `g_cases` and `g_failures` at `target_done`).
- On failure, it runs three more times to read the failing test ID, actual value, and expected value.
- If `oscar64` or `x64sc` is missing, the script skips cleanly so the 16 host C++ suites still run.

## Deterministic screenshots: `tools/vice_shot.sh` and `tools/make_shots.sh`

`vice_shot.sh` drives `x64sc` with `-limitcycles` and `-exitscreenshot` (always exit cleanly — never `kill` VICE mid-frame).

`tools/make_shots.sh` (`make shots`) builds a special instrumented binary (`tools/shot.cc` + `tools/shot_bake.cc`) that jumps straight to a named scene, lets it settle for a fixed cycle count, and captures a raw PNG that `tools/shot_crt.py` processes into `screens/*.png`.

- Captures **17 scenes**: 13 `ppilot` scenes (title/menu, help, map, debug, 7 flight views/schemes, `fog` posed on final in mission 13's fog, and `rain` flown live in mission 18's storm) and 4 `fpilot` combat scenes (`ffront`, `fside`, `frear`, `fdebrief`).
- **15 of 17 scenes are byte-identical** across repeated runs; `menu` (title flyby timing) and `debug` (live cycle counters) vary from run to run.
- Because oscar64 aborts on very long paths, `make_shots.sh` compiles in a short temp directory (`SHOT_BUILD_DIR`, default `/tmp/ppilot-shots`).
- Use `SHOT_SCHEME=<0..3>` in `tools/shot.cc` to preview a colour scheme on any flight pose.

## Clips: `tools/make_video.sh` and `tools/vice_record.py`

`tools/make_video.sh [out.mov]` records `screens/screen03_crt.mov`, 100 s, in the same CRT look as the stills. Its `SEGMENTS` table lists stretches of `make_shots.sh` scenes, each a scene, a first frame and a frame count, in this order:

- `vrunway` (scene 25, 20 s): posed low and banked, south-west of runway 1, crossing its middle at 45 degrees and rocking the wings: forward view, left (`1`) as it passes, back (`4`) after. Two polls of roll at most this low, or the game warns of the bank angle.
- `vdusk` (30, 8 s): mission 07 flown live, level and then rolled upside down (`L` held 27 polls).
- `vrain` (29, 8 s): mission 18 flown live, in a steep turn, with a lightning strike.
- `fscramble` (31, 12 s): fpilot 04 flown live: off runway 1, then `SHOT_PURSUE` after the bandits over the field, some 90 s on: in a hard turn on one's tail, the bandit on the screen most of the time, three hits and then it goes down.
- `vlake` (27, 12 s): some three minutes from south of runway 1's field to the lake north-east of it, turning either way, a steep turn over the lake; then the map (`M`), with the whole path. `SHOT_GO` clears the path the pose started from.
- `vcloud` (28, 8 s): posed just under the cloud deck in Dusk's colours, steep turns either way, then on level under a cloud.
- `fbombers` (32, 12 s): fpilot 02, `SHOT_PURSUE` after the bombers, whose gunners fire back and hit; then hits on one, and it goes down.
- `vfog` (26, 8 s): mission 13's fog, posed banked and farther out on runway 1's final than `fog`, with a lineup correction each way, the runway coming up out of the murk.
- `vsun` (24, 12 s): posed in Desert's colours, a steep turn to the right through the sun (due west, `world.cc`); then 4 s of the debug view (`D`). The debug view is kept up here because it is not drawn inside a cloud: the screen goes pink and the frames stop.

The posed ones start mission 04 as the stills do, then `SHOT_GO` unfreezes the pose and clears 04's title. Turns are flown as a pilot would, by bank and back stick, never the rudder: `SHOT_BANK_R`, `SHOT_BANK_L` and `SHOT_LEVEL` hold about 60 degrees of bank either way, or level, at the height they start at. `SHOT_PURSUE` is fpilot's chase for the clips: it rolls the first opponent still flying onto the aeroplane's up - into the lift - with up to 60 degrees of bank (90 in Scramble, whose bandits turn hard; 30 below about 100 m, and level below 190 ft, where the game warns of the bank angle), pulls it onto the nose once it is there, and fires when it is close and in the cone; nothing at one that is going down. It aims ahead of the opponent, by its motion since the last step times the rounds' time to it at 48 m a step (`kGunMuzzle`): without the lead nothing hits. Scene 21's `SHOT_DEBRIEF_FIGHT` still aims with the rudder, for its still. Retuning is `VICE_RECORD_EVERY` (below) on a scene's run and a contact sheet of the frames, then the numbers in its script or the table.

Scenes 24-32 have `-` as their file in `make_shots.sh`'s table: they are built only when named, and give no still. `SHOT_BUILD_ONLY=1` builds named scenes without stills, which is how `make_video.sh` builds all of its own.

- `vice_record.py` runs a build in `x64sc` with the binary monitor on, sets exec checkpoints from oscar64's `.lbl`, and at each hit takes the frame VICE has drawn ("display get"), cropped to `vice_shot.sh`'s 384x272. The checkpoints are `_gfx_switch_to_terrain`, the flight's raster interrupt at line 251, and `gfx_wait_vsync`, which paces the menu, help, map and debrief while the interrupts are off. So one hit is one frame, 50 a second, and a run is deterministic. `VICE_RECORD_EVERY=n` keeps every nth frame, numbered by hit, for looking through a long run when tuning a segment. `VICE_RECORD_PEEK=symbol:bytes[,...]` logs those bytes, in hex, with each frame kept, to `peek.txt` beside them: `gun_tally:10` gives the rounds fired and hits, to find a stretch of a fight with hits in it.
- `make_video.sh` records every segment in its own VICE at once, puts each frame through `shot_crt.py`, fades 12 frames in and out at each cut, and ffmpeg makes a 960x540 H.264 `.mov` with the picture between black bars. About two minutes.
- No sound: the binary monitor has no way to it.
- VICE stops, and sends a stopped event, for every monitor command as well; only an unasked checkpoint event is a hit. Its display buffer also comes 4 bytes short of its stated length, in the bottom-right border.

## Cycle benchmarks: `tools/bench.sh`

`tools/bench.sh` builds `fpilot` with `tools/bench.cc` (which pairs `shot.cc`'s deterministic poses and scripted combat inputs with CIA2 `bm_*` accumulation) and dumps total cycles for **10 scenes**:
- Five frozen (`start`, `approach`, `cruise`, `town`, `lake`), 16 frames each.
- Five live combat (`scramble`, `shootdown`, `headon`, `chase`, `strafe`), timed across the active engagement frames.

Options:
- `tools/bench.sh <scene>...` — time a subset of scenes.
- `BENCH_SHOTS=<dir> tools/bench.sh` — also save each scene's rendered PNG (used by `tools/ram_loop.sh` for visual regression checks).

## Live debug panel

For interactive cycle profiling on a running C64 or emulator, press `D` in `ppilot.prg`. See [development.md](development.md#debug-view-d-plane-pilot-only) for the counter table and caveats.
