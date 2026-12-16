# Gameplay Improvement Ideas (`ideas.md`)

Backlog of concrete gameplay ideas that fit the current engine and RAM budgets (in `fpilot.prg` ~110 B free for code and data, plus ~100 B of `bss2` for variables only; ~13.5 KB in `ppilot.prg`).

---

## Combat feedback & readability (`fpilot`)

1. **Dedicated gunsight bitmap for `fpilot` (0 runtime bytes, 0 cycles)**
   - Sprite block 80 (`$D400`) holds the front-view orientation mark. Generating a subtle crosshair/reticle bitmap for `fpilot` in `tools/generate_sprites.py` makes deflection shooting clearer at zero runtime cost.

2. **Quick-peek views (~60–100 B)**
   - Checking behind you in Missions 05 and 10 currently requires toggling `4` then `2`; supporting momentary look-around or a quick-return to forward view would make defensive flying smoother.

---

## Mission twists (`fpilot`)

3. **03 Ambush: a pair jumps the player once both parked aircraft are down**
   - Nothing shoots back in 03 today. A second wave of hunters, placed around the player like 04's and 05's, costs one byte in `kOpponentWaves` if it reuses one of their rows.

4. **02 Bomber Raid and 06 Big Week: an escorted wave**
   - One bomber and one hunting fighter in the same pair, as 01 has, so the player has to choose. A row of its own (~20 B); the fighter flies `kOpponentEscort` faster than the bomber by itself. `opponent_step()`'s offset test takes a row with a hunter in it to be all hunters: as a later wave it has to look at each slot.

5. **01 Recon Intercept: the recon reacts**
   - On the first hit it dives and speeds up, turning the interception into a chase.

---

## Flight & missions (`ppilot`)

6. **Activate crosswind (`kMissionWindX` / `kMissionWindY`, ~100–150 B)**
   - `kMissionWindX` and `kMissionWindY` already exist in `c64o/mission.h` and `c64o/pmission.cc` as zero placeholders.
   - Applying a small per-step drift in `flight.cc` (for `ppilot`, which has ~13.5 KB free) adds crosswind landings and navigation drift to missions such as *Ferry Flight*, *Airshow*, and *Fuel Challenge*.
