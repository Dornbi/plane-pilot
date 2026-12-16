# Gameplay Improvement Ideas (`ideas.md`)

Backlog of concrete gameplay ideas that fit the current engine and RAM budgets (in `fpilot.prg` ~390 B free for code and data, plus ~65 B of `bss2` for variables only; ~12.5 KB in `ppilot.prg`).

---

## Combat feedback & readability (`fpilot`)

1. **Dedicated gunsight bitmap for `fpilot` (0 runtime bytes, 0 cycles)**
   - Sprite block 80 (`$D400`) holds the front-view orientation mark. Generating a subtle crosshair/reticle bitmap for `fpilot` in `tools/generate_sprites.py` makes deflection shooting clearer at zero runtime cost.

2. **Quick-peek views (~60–100 B)**
   - Checking behind you in Missions 05 and 10 currently requires toggling `4` then `2`; supporting momentary look-around or a quick-return to forward view would make defensive flying smoother.

---

## Mission twists (`fpilot`)

3. **02 Bomber Raid and 06 Big Week: an escorted wave**
   - One bomber and one hunting fighter in the same pair, as 01 has, so the player has to choose. A row of its own (~20 B); the fighter flies `kOpponentEscort` faster than the bomber by itself. `opponent_step()`'s offset test places a row by its slot 0, a bomber's on the map and a hunter's around the player: as a later wave it has to look at each slot.

4. **01 Recon Intercept: the recon reacts**
   - On the first hit it dives and speeds up, turning the interception into a chase.

---

## Flight & missions (`ppilot`)

5. **Lightning and rain (~150 B and ~500 B)**
   - Wind, gusts, fog and a cloud base are in (missions 11–14, [missions.md](missions.md) §4). Still to come for a storm: lightning, as a flash of the colour registers with thunder after it on the noise voice, and rain, as streak sprites in place of the clouds.

6. **Career mode (~1.5–2.5 KB)**
   - Ranks that unlock missions, scored on the landing, the fuel left and the time, with a short code to write down instead of a disk save: the KERNAL is banked out.
