# CharacterVirtual:  5 step, 1 step, hand test

Hero walks on `CharacterVirtual` under the flag, by default **0**. A full pair test bench gave **8/8 ON / 6/8 OFF**, stuck >1 s **0 / 2**ON's new falls **0**. After the last edit, a steep slope and stairs down ON: **2/2** were re-recorded, without getting stuck or falling. Only height gaps are smoothed over the movement along the slope of the support, beyond **100 ms**, only in the `Run`; in `Slide` smoothing off. When the **10 cm** is over, the model catches up immediately. On the slope, the maximum lag decreased **41,734 → 0,00354 cm**, on the stairs down **12,226 → 0 cm**. Physical trajectories were maintained precisely, the **6,236 cm/frame** descent rate did not change. Previous review removed the rise on the mug: the jump of the tavern **12,477 → 0,0012 cm**. The effort limitation reduced the shift of the 122 kg **179,10 → 11,80 cm** table to 3 s; mug passed **287,32 cm**, barrel **78,17 cm**. Previous measurement p95 OFF/ON **0,3575 / 0,3723 ms** (Δ **+0,0148 ms**), FPS **79,35 / 78,42** (−**1,17%**). Real mover adopted with drift **0,332 cm**. Default switching awaits manual test.

## Pair routes

Same starting coordinates, goals, seed 73013, 12:00 time, and real keys held in independent processes. Nearby NPC frozen to the first tick so that important dialogues do not take control; it's just a stand-up. Video and frame metrics recorded with fixed pitch 30 Hz, **it's not a dimension FPS**. In the final take of the slope and stairs down, CV worked in all **165/165** frames; previous full take confirmed **510/510** frames of six walking routes. Upon request, only ON will be reshooted, OFF saved from the previous build; † and IK frame routes also refer to the previous build. Jumping and swimming use the old way. The columns of physics and model are separated: `visual_y_cm` is the actual translation of the model after smoothing, without animated bone movement. For older videos, this indicator was not recorded and marked "—".

| Route | It's OFF/ON | Time, with OFF/ON | Stuck >1 s OFF/ON | Max. ΔY physics, see OFF/ON | Max. ΔY models, see OFF/ON | Falls only on | Video |
|---|---|---:|---:|---:|---:|---:|---|
| Stairs up† | no/yes | 2,500* / 2,033 | 1 / 0 | 1,166 / 8,118 | 1,166 / 6,545 | 0 | [OFF](../../../.bench/character-virtual/review-final-off/stairs_up.mp4) / [ON](../../../.bench/character-virtual/review-final-on/stairs_up.mp4) |
| Stairway down | no/yes | 2,500* / 1,200 | 1 / 0 | 0,198 / 6,236 | 0,198 / 6,236 | 0 | [OFF](../../../.bench/character-virtual/review-final-off/stairs_down.mp4) / [ON](../../../.bench/character-virtual/step-blend-final-on/stairs_down.mp4) |
| Slope downhill | yes | 0,567 / 0,200 | 0 / 0 | 16,047 / 21,137 | 16,047 / 21,137 | 0 | [OFF](../../../.bench/character-virtual/review-slope-off/steep_slope.mp4) / [ON](../../../.bench/character-virtual/step-blend-final-on/steep_slope.mp4) |
| Port edge | yes | 1,800 / 1,800 | 0 / 0 | 0,442 / 0,196 | — / — | 0 | [OFF](../../../.bench/character-virtual/port-off-open/port_edge.mp4) / [ON](../../../.bench/character-virtual/port-on-open/port_edge.mp4) |
| Narrow opening | yes | 1,067 / 1,067 | 0 / 0 | 1,865 / 1,922 | — / — | 0 | [OFF](../../../.bench/character-virtual/routes-off-release/doorway.mp4) / [ON](../../../.bench/character-virtual/routes-on-release/doorway.mp4) |
| Coragona Tavern† | yes | 1,900 / 2,000 | 0 / 0 | 0,0010 / 0,0012 | 0,0010 / 0,0010 | 0 | [OFF](../../../.bench/character-virtual/review-final-off/tavern.mp4) / [ON](../../../.bench/character-virtual/review-final-on/tavern.mp4) |
| Leg jump | yes | 0,933 / 0,933 | 0 / 0 | 9,014 / 9,014 | — / — | 0 | [OFF](../../../.bench/character-virtual/routes-off-release/jump_ledge.mp4) / [ON](../../../.bench/character-virtual/routes-on-release/jump_ledge.mp4) |
| Entrance to the water | yes | 4,733 / 4,733 | 0 / 0 | 5,688 / 5,688 | — / — | 0 | [OFF](../../../.bench/character-virtual/routes-off-release/water_entry.mp4) / [ON](../../../.bench/character-virtual/routes-on-release/water_entry.mp4) |

\* The window is over, the goal is not achieved. Stucking – held stroke within a radius of 5 cm more than 1000 ms. Maximum ΔY includes stopping after the goal is reached. Falls are compared by native state and place; planned jump and entry into the water are excluded. On the slope of **64,453°**, both modes did enter `Slide` (`saw_slide=true`, 50° guild threshold), both entered the water `Swim`. Rapid descent of ON is saved by the user's decision: several frames in a row give about **6 cm** decrease, `Slide` goes without smoothing. The final physical trajectory of the slope and the stairs down coincided with the previous ON records per-close: maximum XYZ divergence **0 cm**. The slope of the support and its speed explain the continuous change in height: `ΔYplane = S.y − (nx·(ΔX−S.x) + nz·(ΔZ−S.z))/ny`, where `S = groundVelocity × dt`. The interval of forecasts of the past and current normal is used, only the remainder is smoothed over **0,1 cm**. Physical point and game matrices are not filtered.

| Model lag Y | Do, sm | After, sm | ON'S SUMMARY |
|---|---:|---:|---|
| Slope | 41,73413 | 0,00354 | got to 0,200 s; 0 stranding |
| Stairway down | 12,22632 | 0,00000 | got to 1,200 s; 0 stranding |

On the steepest descent, the first **12/12** frames have zero lag;  **0,00354 cm** maximum appears after sedation on the surface. None of the **165** frames exceeded the limit **10 cm**. After the `main` merger, the physical XYZ and visual Y of each frame coincided with the pre-merger run: both of the maximum discrepancies **0 cm**. On the slope next to frozen beast, his clashes remain in the scene.

Final data and two ON videos — `.bench/character-virtual/step-blend-final-on/{events.jsonl,character-frames.csv,steep_slope.mp4,stairs_down.mp4}`; scripture `scripts/bench/character-virtual-step-blend.bench`. The data "before" - `review-slope-on/` and `review-final-on/`. Upper staircase and tavern† - `review-final-{off,on}/`, slope OFF — `review-slope-off/`. Port - `port-{off,on}-open/`, opening, jump and water - `routes-{off,on}-release/`: they did not reshoot at the last edit. Leg and water chambers raised and distant, port filmed at open edge `NW_CITY_HABOUR_06_B`. Preparatory and interrupted duplicates are not included in the table.

## Push and props

After the review, light dynamic `Item` and movable vob **<10 kg** are not supported by the; horizontal push to the starting point of contact is maintained. The car step and lifting of the capsule side of the barrel / table are prohibited, heavy support under the already standing hero and real mover are preserved. Native contracts: 5,8 kg utensils shifted to **64,357 / 69,208 cm** (Item / movable), lift stops **0,000 cm**; low 122 kg table stopped the hero at **56,017 cm** at the center of the **100 cm** table, lift stops **0,000 cm**. A light body without a floor does not hold the hero. In the game, the route of the tavern passes through the place of the former circle without raising the physical root. The video shows the hero briefly closing the wall in **0,65–0,80 with**; the mug section in **0,95–1,70 with** is visible.

Dosing effort maintained: total impulse budget for one `move` — `min(mHero × g, 450 Н) × dt`. All contacts, step rechecks and all bodies share this budget. One body additionally has a share `mHero / (mHero + mBody)`; it is a continuous effort pattern for normal non-stop walking, the same for Item and vob. The impulse is applied to the point of contact, taking into account inertia. The vertical weight of `mHero × g` on the support remains the same. One thing only native `mMaxStrength=450` gave the table 184,50 see Jolt limits the individual contact and the floor resistance for such a table is lower 450 NN. Therefore, the result uses the total budget and the share by weight.

The same 0,7 with rest and **3,0 hold-over**; horizontally from the original position of the body. The last table is not through (`passed_through=false`), the real contact of the hero is confirmed in all four objects. After is "an" assembly with a total budget of effort to correct the support and smoothing; this test bench has not been re-started.

| Subject matter | Mass, kg | Do, sm | After, sm | After / 3 s, cm/s | Video after |
|---|---:|---:|---:|---:|---|
| Item, potion | 2,173 | 282,762 | 282,780 | 94,260 | [ON](../../../.bench/character-virtual/props-on-human-budget/push_item.mp4) |
| A circle `ITFO_BEER` | 5,810 | 287,380 | 287,323 | 95,774 | [ON](../../../.bench/character-virtual/props-on-human-budget/push_mug.mp4) |
| Barrel | 27,091 | 80,944 | 78,172 | 26,057 | [ON](../../../.bench/character-virtual/props-on-human-budget/push_barrel.mp4) |
| Tablet | 122,004 | 179,098 | 11,800 | 3,933 | [ON](../../../.bench/character-virtual/props-on-human-budget/push_table.mp4) |

Source numbers and video "up" - `.bench/character-virtual/props-on-final/`, intermediate single limit - `props-on-450n/`, total — `props-on-human-budget/`; each has `events.jsonl` and `character-frames.csv`.  CV is active in the final test bench with **867/867** frames, including **360** with held stroke.

The real `CEMENTARY_COFFIN_01` passed **28,406 cm**, the hero - **28,213 cm**, relative drift **0,332 cm**, the rise of both **23 cm** - sufficient test by the user's decision. [Video mover](../../../.bench/character-virtual/props-on-human-budget/ride_mover.mp4). Artificial kinematic support in the tavern passed **319,961 cm**, the hero - **295,808 cm**, drift **28,013 cm**: **A known problem is that PR is not corrected**. [Video](../../../.bench/character-virtual/props-on-human-budget/ride_kinematic.mp4). Dynamic support passed only **1,979 cm**, hero **5,711 cm**, drift **3,762 cm**; long-distance transfer of this diagnostic case is not confirmed. [Video](../../../.bench/character-virtual/props-on-human-budget/ride_dynamic.mp4).

## Checks

- The final assembly of `Gothic2Notr` (`RelWithDebInfo`, `JIVAT_ENABLE_APP_CADENCE=ON`) and `check-physics` after the merger of `origin/main` (`974dcb20`, including #108 and #106) — **PASS**; `check-aim`  `check-aimwalk` also **PASS**, log `.bench-check-character-virtual-main106.log`. Stand field conflict in `testbench.cpp` is resolved by saving both sets. Protection from the edge with onions #106 is applied after the accepted displacement and in legacyand CV; the height filter did not change during mergers. Native contracts: steps up 74 frame / down 67, slide along the wall 750 cm, 1 kg / 122 kg — **300,26 / 0,00 cm**. New cases of utensils and low table above have passed. Two bodies received **36 + 9 = 45 Nh** over 0,1 s, confirming the overall 450 H limit. Primitive kinematic support transferred the hero to 60 cm on X and 18 cm on the Y; NPC flat-out. Log: `.bench-check-character-virtual-main106.log`.
- Performance before the adjustments of the support and presentation – **PASS**, was not re-measured: separate 30-second windows without video and with a fixed camera, forward / back. Completed app frames of **2381 OFF / 2353 ON**, native physics records **3446 / 3432**. p95 **0,3575 / 0,3723 ms**, Δ **+0,0148 ms**; FPS **79,35 / 78,42**, loss **1,17%**. Sources: `.bench/character-virtual/perf-{off,on}/appcadence.csv`, metadata `.json`, `character-frames.csv`.
- Save and boot with a new process: the root of **[18337,1992; 1097,86035; 1481,9519] cm** is the same in OFF/ON saves and immediately after download; mistake **0 / 0 cm**. First picture taken before the first world tick. **Known difference after download:** for the following 0,533 s ON shifted to **4,215 cm**: ΔXYZ **[+4,014; −0,751; −1,045] cm**, OFF - to 0,00024 cm over Y. So, vertical shrinkage is only **0,751 cm**, the rest is — X/Z. The new filter is designed for the vertical part; horizontal shift is a known difference. Serialization and physical position unchanged, save/load did not re-start after these edits. Sources: `save-{off,on}/events.jsonl`, `reload-{off,on}/events.jsonl` in `.bench/character-virtual/`.
- `m5b` on the final combined assembly, `LLM=fake`, flag ON: **14/14**, **0 failed**, one launch after merger `main` up to #106 inclusively.  `.bench/character-virtual/m5b-final-main106/{server.log,game.log,runner.log}`, the initial flag of `character_virtual=1` in an isolated `Gothic.ini`. Two earlier control runs on pre-merger assemblies also gave **14/14** (`m5b-step-final/`, `m5b-integrated-final/`); when the assembly is updated, the final control is re-executed.
- Total pytest and total e2e regression did not start.  Mac was expected to be other people's games and pytest, other people's processes did not stop. Videos, logs and saves are local, large files in git are not added.

Foot IK on the previous assembly, to the height gap filter: `stairs_up`, frame **25**, **0,833 with**, to the finish line. `ik_valid=1`, `ik_on=1`, `ik_hardoff=0`, `ik_w=1`, `bad=0`; the surfaces under the feet vary in **33,27 cm**. Correction of left/right ankle height **−6,15 / +25,10 cm**, contact error **2,01 / 0 cm**. Source of the frame — `review-final-on/stairs_up.mp4`. Thin white bones – initial animation, colored – result IK.

![Foot IK on the steps, CharacterVirtual ON, frame 25](foot-ik-stairs-on.png)

## How to try

Local macOS assembly: `Jivat/build/jivat/Gothic2Notr`.  `.bench/character-virtual/manual/` contains a copy of the original save and `Gothic.ini` with `character_virtual=0`. Wait for free play (`pgrep -fl Gothic2Notr`) and then from the root worktree:

```sh
cd .bench/character-virtual/manual
../../../Jivat/build/jivat/Gothic2Notr \
  -g "/Volumes/DevSSD/Dev/games/Gothic II" -window -devmode -save 1
```

F2 → `toggle character_virtual`: the message shows ON/OFF, you can switch on the go. Before launch — `[GAME] character_virtual=1`; starting-motion — `0`. Jumping, falling, climbing, swimming and diving go the same way. NPC, the search for the path and routines do not change.

Teleport to the beginning through F2, then go to the goal. Yaw given direction. Stairs - earth steps `NW_CITY_TO_FOREST_STAIRS01`, a section with a total difference of 45,875 cm.

| Route | Team in the beginning | Target XYZ, see | Yaw |
|---|---|---|---:|
| Stairs up | `goto pos 18337.20 1097.86 1481.95` | 18161.69, 1143.74, 1386.05 | -151,35 |
| Stairway down | `goto pos 18161.69 1143.74 1386.05` | 18337.20, 1097.86, 1481.95 | 28,65 |
| Slope downhill | `goto pos 26998.04 -1622.17 1762.53` | 27029.39, -1774.51, 1667.58 | -71,72 |
| Port edge | `goto pos -477.99 -170.01 391.69` | -477.99, -166.35, 691.69 | 90,00 |
| Narrow opening | `goto pos 14609.04 1540.04 -48.77` | 14863.60, 1540.04, 205.79 | 45,00 |
| Coragona Tavern | `goto pos 8526.89 128.06 1264.84` | 8526.89, 128.07, 1564.84 | 90,00 |
| Leg jump | `goto pos 13678.11 976.68 -1670.83` | 14008.11, 1045.98, -1670.83 | 0,00 |
| Entrance to the water | `goto pos -3381.40 -481.83 12703.16` | -4733.70, -701.88, 13065.51 | 165,00 |

Compare the ascent/descent and position of the feet, the speed of slipping on the slope, sticking at the port edge, the passage of doors and furniture, the transition to jump and water. In the tavern pass the place of the mug on the floor (z≈1400): the hero must push it without lifting; check the push of the table and the usual walking among the furniture. On the steps, compare only the smoothing of the height gap per 100 ms; on a continuous slope and in `Slide`, the model must immediately follow physical height. The quick descent ON remains the same; limit of 10 cm lag, if exceeded, the model catches up immediately. After save/load, check separately for vertical shrinkage and horizontal shift ON. The decision to include the default flag remains with the user after this test.

**Hand-testing, 2026-10-16:** the user has gone through the routes, the new movement liked; the flag is on by default (`character_virtual=1`), disabling — `character_virtual=0`.

##  3 step – supports and loading

**Step not closed by the specified limit 0,01 cm for all supports.** Accepted transfer of `carry` saved, editing gravity completely removed on the item 3 review lead: restored the former `velocity += (0, −g·dt, 0)`. Final routes again **8/8**, **0,195816 cm**, `m5b` **14/14**, however, the dynamic support after the removal of gravity gave a maximum of **0,076299 cm** instead of the accepted **0,009258 cm**. This is below the initial tolerance of 2 cm but above the new 0,01 cm; PR remains draft. There are no further attempts to correct this round. Sliding after loading remains a known difference in the original CV physics. `docs/physics.md` unchanged.

The reasons are measured in the original physics of this branch, in new processes with both ON flags. The old kinematic case reproduced **319,960938 cm/ 295,807783 cm/drift 28,012651 cm** precisely: the test bench shifted the support after the character, leaving **2,639938 cm** unused transfer; the last **12 staff** hero rested on `NW_CITY_BEAMS_PUB_01.MRM` with normal **[−0,848048; 0; +0,529920]**. The beam took **21,828184 sm X** and gave a slip **13,639530 sm Z**. Together, it's a mistake **[−24,467773; 0; +13,639526] cm**. This obstacle cannot be passed by attaching a hero to the table. Synthetic support is now being upgraded to both characters and rides on a proven free lane. [Source video](../../../.bench/cv-supports/props-before/ride_kinematic.mp4).

The dynamic case showed another reason: `MoveAlgo` is updated **up to** native physics, so the previous `groundVelocity × dt` predicted the movement of the not yet braked support. In a separate replay, **122,003593 kg** 's body received **219,606461 Nh**, the hero's first step was **5,88867 cm**, the subsequent step of the body — **[2,32032; −0,01329; −0,78393] cm**. For 4, the forecast exceeded the real shift of the base point over X to **4,819427 cm**,  gravity added **0,744197 cm**, recovery subtracted **0,005893 cm**: **5,557731 cm** sum vs. observable **5,557617 cm**. Total local point error — **5,568141 cm**. Historical **1,979 / 5,711 / 3,762 cm** in the current state of the world, they have not exactly reproduced; the fresh full source test bench gave the body of **4,066885 cm**, the **11,377962 cm** hero, a previous displacement difference error **7,325561 cm**. Its small movement also does not confirm the transfer to 50 cm. [Source video](../../../.bench/cv-supports/props-before/ride_dynamic.mp4).

Correction transmits the actual delta of the matrix of the received support through the usual collision solver. After native physics, an additional sweep transfer-only is performed, without the second root motion, weight, momentum, and auto step; NPC clip persistence. The next major tick does not repeat the delta already consumed. The transfer does not assign a point position on the teleport support: the wall contract stopped the character on **64 cm** while the support passed **320 cm**. Native contracts check two points, linear **320 cm**, **120°** rotation, **122 kg** dynamics, both update sequences, stop/remove support and body speed immutability when the vehicle is in the same position carry. In **25/45/16/65 ms** cadence, the old forecast for the last 65-MS frame was **8,474268 cm** vs. actual **4,349426 cm**; error of new transfer for the entire contract - maximum **0,000015 cm**.

The final game test bench measures the maximum error of each of the **120 staff** movements, without pause for catch-up:

| support | Movement | Maximum error, see | Video |
|---|---:|---:|---|
| Cinematic, heroic | 320 cm | 0,000977 | [ON](../../../.bench/cv-supports/lead/props-final/ride_kinematic.mp4) |
| Kinematic, NPC-human | 320 cm | 0,000977 | [ON](../../../.bench/cv-supports/lead/props-final/ride_kinematic_npc.mp4) |
| Turning, hero | 100°; radius 40 cm | 0,003521 locally | [ON](../../../.bench/cv-supports/lead/props-final/ride_rotation.mp4) |
| Turning, NPC-man | 100°; radius 40 cm | 0,003521 locally | [ON](../../../.bench/cv-supports/lead/props-final/ride_rotation_npc.mp4) |
| Dynamic, 122,004 kg | pulse 5 m/s; 194,076 cm | **0,076299**; local 0,077224 | [ON](../../../.bench/cv-supports/lead/props-final/ride_dynamic.mp4) |
| `CEMENTARY_COFFIN_01` | 28,406 cm | 0,007817; finality 0 | [ON](../../../.bench/cv-supports/lead/props-final/ride_mover.mp4) |

Dynamic support with the previous broad amendment gravity passed **194,073 cm**, the maximum error was **0,009258 cm** ([double-take](../../../.bench/cv-supports/props-on/ride_dynamic.mp4)). After it was completely removed — **194,076 cm/ 0,076299 cm**. The remaining supports have retained the previous numbers. Dynamic divergence is left open, there is no separate change in the transfer or fitting of the test bench in this round.

The shift after loading is explained by the `−g·dt` projection along the running slope at zero animation request. The hero for **533 ms** has the actual ΔXYZ **[+4,013700; −0,750970; −1,044800] cm** composed of gravity **[+3,946935; −1,015068; −1,028301]** and QQ recovery **[+0,063884; +0,265263; −0,016644]**; less **0,003 cm**.  NPC gravity explains almost everything **0,538032 cm**.

Check by review on the exact binary **origin/main round-off, `c34530c9`**, CV ON, the same initial save at the stairs, without input: for **0–1 with** ΔXYZ **[+7,478500; −1,642330; −1,946770] cm**, length **7,900324 cm**;  **1–10 with** — **[+66,742200; −17,163580; −17,372200] cm**, length **71,069706 cm**. It's a continuing slide, not a one-off shrinkage. Starting point **[18337,1992; 1097,86035; 1481,9519] cm**; normal **[0,233703; 0,970400; −0,060887]**. All zero-move requests;  984 wolf frozen by preparation, damage not measured. First take with wolf attack ruled out. [Video main, 10 s](../../../.bench/cv-supports/lead/idle-main-clean/idle_10s.mp4), [ 0/1/10 images](../../../.bench/cv-supports/lead/idle-main-clean/events.jsonl).

In the only allowed sample, the amendment was included only when the initial horizontal request was zero, the Mesh/Box static support and the border normal for full `SubShapeID` coincided with the selected contact and reference norms within the limits of the standard **2°**. She held the hero: maximum first second **0,272902 cm**, for **1–10  0 cm**; NPC — **0 / 0 cm**. But the ladder up again didn't reach beyond **2500 ms**, the **[18224,9766; 1142,42078; 1429,72131] cm** endpoint, the routes **7/8**.  [frame-frame dump of stuckness](../../../.bench/cv-supports/lead/routes-pr/stairs-stall.csv) is saved until the amendment is removed: for example, **1700 ms** **[−3,550781; 0; −1,826294] cm** request, **[0,593174; 0,633333; 0,497025]** normal, amendment **[0; 0; 0] sm**. In all the recorded rise, it only worked in the initial frame with zero request. [The failed staircase](../../../.bench/cv-supports/lead/routes-pr/stairs_up.mp4). This trial and her resting contract are not included in PR; gravity fully restored.

Repeated reload test benchs of the **final** binary with a new process, both ON flags, exactly **1000 ms**: hero **7,900324 cm**, NPC **1,009384 cm**. The hero coincided with main on the coordinates 0/1 s the. OFF from Pair Control: Hero **0,000240 cm**, NPC **0,004640 cm**. Load position and save are not changed, the accumulated offset is not zeroed. This is a known difference allowed by 3 review when filming gravity. [Hero ON](../../../.bench/cv-supports/lead/reload-hero-final/events.jsonl), [NPC ON](../../../.bench/cv-supports/lead/reload-npc-final/events.jsonl), [OPH](../../../.bench/cv-supports/reload-hero-final-off/events.jsonl), [NPC OFF](../../../.bench/cv-supports/reload-npc-final-off/events.jsonl).

Final `character-virtual.bench` ON: **8/8**, **0 stranding**. All **840/840** recorded XYZ `character-frames.csv` counts matched the original build, maximum difference **0 cm**; the time of achievement of the goals also coincided. Maximum interframe physical ΔY of **0,195816 cm** port, up/down **8,118050 / 6,235840 cm** staircases, **0,001023 cm** taverns - former numbers. [Port port](../../../.bench/cv-supports/lead/routes-final/port_edge.mp4), [ladder](../../../.bench/cv-supports/lead/routes-final/stairs_up.mp4), [downward](../../../.bench/cv-supports/lead/routes-final/stairs_down.mp4), [tavern](../../../.bench/cv-supports/lead/routes-final/tavern.mp4), [physics](../../../.bench/cv-supports/lead/routes-final/character-frames.csv).

The tremors of the final binary completely coincided with the fresh original test bench: **288,656250 cm** mug, **78,300270 cm** barrel, table **9,603486 cm**. From historical **287,323 / 78,172 cm** mug and barrel differ in **+0,46% / +0,16%**.  **9,603486 cm** table instead of historical 11,800 cm – confirmed basic difference accepted by the lead; the final coordinates before/after are the same. [A circle](../../../.bench/cv-supports/lead/props-final/push_mug.mp4), [barrel](../../../.bench/cv-supports/lead/props-final/push_barrel.mp4), [table](../../../.bench/cv-supports/lead/props-final/push_table.mp4), [table](../../../.bench/cv-supports/props-before/push_table.mp4).

Final assembly of `Gothic2Notr` and `check-physics` — **PASS**, including accepted linear/rotation kinematics and dynamic support contracts: [log](../../../.bench/cv-supports/lead/build-final.log). Repeated `m5b`, `LLM=fake`, both ON flags, original save near Xardas — **14 checks, 0 failed**, exit 0: [server](../../../.bench/cv-supports/lead/m5b-pr/server.log), [ranner](../../../.bench/cv-supports/lead/m5b-pr/runner.log). Preparation was completed, so the conditional repetition of m5b on main was not required. Total pytest and total e2e regression did not start. Ryzen the lock was not released by 120 s; final checks performed on Mac after waiting for other people's games/pytest. Videos, original saves and frame-by-frame data are saved in `.bench/cv-supports/`, large files in git are not added.

## Step 3b - peace on the slope and steps

The original physics is `main` **53c82eed**, after which #127. First, only the test benchs and diagnostics were changed, without changing the movement. Initial checks are performed on **Ryzen**, sequentially under the common `body-simulation.lock`, with waiting for other people's /pytest games before each launch. Checks after the **Mac M1 Pro** lead review are listed separately below. Both the `character_virtual=1` flags and `npc_character_virtual=1`; in the initial test benchs, game frames are fixed on 30 Hz, this is not a measurement FPS. `docs/physics.md` unchanged.

### Fragility of the ladder until corrected

`character-virtual-stairs.bench` checks one true staircase of six approaches in both directions: starting point without accumulated slide, ±10 cm sideways, ±15° in direction and point after slide. For the latter approach, a shift of **5,16 cm across / −5,75 cm along** of the original route corresponding to approximately 7,7 cm horizontally down the initial slope is recorded; for descent the same shift is applied in its local axes. The starting point of **[18337,1973; 1097,86011; 1481,9519] cm** rise, target **[18161,6914; 1143,73547; 1386,04785] cm**. Each pass has a **4500 ms** window, without changing the parameters of physics between approaches.

| Approach | Up: up/down, ms | Up: maximum stop up, ms | After: up/down, ms | After: maximum stop, ms |
|---|---:|---:|---:|---:|
| Point of reference | 1667 / 1200 | 166 | 1267 / 1200 | 67 |
| −10 sideways | 2733 / 1200 | **1400** | 1300 / 1200 | 67 |
| +10 sideways | 2067 / 1200 | 266 | 1300 / 1200 | 67 |
| −15° | 1600 / 1233 | 67 | 1600 / 1233 | 67 |
| +15° | **I didn't get there 4500** / 1267 | **3900** | 1333 / 1267 | 67 |
| After the slide | 1800 / 1233 | 133 | 1333 / 1233 | 67 |

Before the **11/12** targets are corrected, two lifts violate the 1 stop limit with; after **12/12**stop >1 c and fall **0**. The stop is considered with the held course and accumulated horizontal advance less than 5 cm. [Footage up](../../../.bench/cv-slope/stairs-before/character-frames.csv), [after](../../../.bench/cv-slope/final-stairs-slopes/character-frames.csv), [failed +15°](../../../.bench/cv-slope/stairs-before/stairs_up_yaw_plus.mp4), [corrected +15°](../../../.bench/cv-slope/final-stairs-slopes/stairs_up_yaw_plus.mp4).

The cause is measured within native `WalkStairs`, not derived from the average reference normal. In +15°, the feet are in **[18294,2441; 1105,51135; 1434,53918] cm**, the request on the last frame of **[−2,97852; 0; −2,87964] cm**, `ExtendedUpdate` gives zero promotion.  `OnGround`, `CanWalkStairs=true`, `stair_attempted=true`, `stair_succeeded=false`, cause **`testSteep`**. The first and long-range samples fall down to the edge of **[0,51808; 0,58016; 0,62850]**, near **54,5°**, at the running limit **50°**. Sample lift - **60 cm**, long-distance sample — **15 cm**. For −10 displacement see failure the same. Contact normals, positions of all samples and the reason for failure are saved in the [native-route](../../../.bench/cv-slope/baseline-extra/events.jsonl).

The correction saves the original request to the internal `CancelVelocityTowardsSteepSlopes`. The range of the site is limited by the permitted height of the stepping stone, the limit of the running slope and the size of the capsule sock: the hero has about **59,52 cm** instead of fixed 15 cm. The first version checked intermediate positions with step native padding/tolerance; after the review, the search is limited to five samples as described in the price section below. Each sample takes only **first** contact down; no way through the steps. The progress made remains the initial personnel step. In the original +15° track, the running pad is found on **23,001 cm**, normal **[0,03321; 0,99938; −0,01199]**, against the steep first-sample normal; in the initial and lateral approaches **20,000 / 18,000 cm**. A continuous steep slope without a platform is not considered a step.

### The peace of the hero and NPC

The original version of PR filmed only the tangent part of gravity at zero initial horizontal request and running static support. The final **Mesh/Box**, including the daughter forms of `StaticCompound`, was tested **full `SubShapeID`**; the normal face should have coincided with the contact and support within the **2°**. The pressure on the back was maintained.  gravity was not included in the horizontal step-up request. In this original version, the moving supports retained the former gravity; `carry` from #127 hasn't changed yet. Final reduction of the #129 and clarification for moving support are described below.

In the first game test, the new filter mistakenly checked the root type of shape: the stairs had already passed 12/12, but the entire large landscape was `StaticCompound`, so peace remained the original form. After the final form is selected, a separate contract is added compound mesh; rest check-up. Neither the height of the step nor the limit of the running slope under the route has not changed.

`character-virtual-slopes.bench` selects the real static plane, checks the 25 points under the body, deviation from the plane ≤0,25 cm and normals ≤1°. Start analytical, without warming up: **`(radius + padding) / normal.y − radius − padding`** above the plane; the last `−padding` takes into account its own vertical shift of shape in the Jolt. Neither the initial position nor the accumulated offset is zeroed after the measurement has begun. Below is the maximum 3D shift, checked for all personnel; for 1–10, counting from position on 1 s. The hero and NPC numbers are the same.

| Real running slope | Before 0–1 s / 1–10 s, cm | After: 0–1 s / 1–10 s, cm |
|---|---:|---:|
| 13,478° | 7,653 / 68,862 | **0 / 0** |
| 24,458° | 13,524 / 121,702 | **0 / 0** |
| 49,357°, limit 50° | 24,792 / 115,323 | **≤0,001 / 0** |

[Source 0/1/10 c and frames](../../../.bench/cv-slope/slopes-before/events.jsonl), [final](../../../.bench/cv-slope/final-stairs-slopes/events.jsonl). On untrodden **53,374°**, the first **23 frame/ 767 ms** of the hero coincides with the original physics on XYZ, the maximum difference **0 cm**. At 800 ms, the hero is already on the running edge with `normal.y=0,95494` (~17,3°): after correction, there stops, instead of further slipping; so full 1–10 this route is not a measurement of a steep slope. NPC maintains the previous **256,904846 / 100,859032 cm** for 0–1 / 1–10. Native continuous slope 55° is separately checked all 10 with and with the request up: slip is maintained, there is no automatic ascent.

### Routes and supports

The final `character-virtual.bench` and `character-virtual-ride.bench` are executed in the same sequence, with the commands of eight regular routes unchanged. **8/8**, stopover >1 c and fall **0**. Times: Up/down staircase **1267 / 1200 ms**, steep slope **200**,  **1800** port, **1067** aperture, **1900** tavern, **933** ledge, water **4733 ms**. Maximum interframe physical ΔY of the **0,1958 cm** port at the 0,3 cm; ladders **5,63342 / 6,24768 cm**. [Footage](../../../.bench/cv-slope/final-rides-routes/character-frames.csv), [port](../../../.bench/cv-slope/final-rides-routes/port_edge.mp4), [rise](../../../.bench/cv-slope/final-rides-routes/stairs_up.mp4), [downhill](../../../.bench/cv-slope/final-rides-routes/stairs_down.mp4).

| support | Actual movement | Maximum error of support point, see |
|---|---:|---:|
| Cinematic, heroic / NPC | 320 cm | **0,000977 / 0,000977** |
| Turning, hero / NPC | 100°, radius 40 cm | **0,003276 / 0,003276** |
| Dynamic | 195,379 cm | **0,027415** |
| `CEMENTARY_COFFIN_01` | 28,406874 cm | **0,007816**, final 0 |

Rotary supports have a maximum error in local coordinates **0,003127 cm**, dynamic **0,028359 cm**. All established limits are met; mover maintained the previous **0,007817 cm** result with rounding. [All checkpoints](../../../.bench/cv-slope/final-rides-routes/events.jsonl), [dynamic support](../../../.bench/cv-slope/final-rides-routes/ride_dynamic.mp4), [mover](../../../.bench/cv-slope/final-rides-routes/ride_mover.mp4).

`Gothic2Notr` and `check-physics` — **PASS**:  10 rest with Box/Mesh/Nestled compound at 14°, 25°, 40° (maximum **0,000253 cm**); slip 55°; peace at the step without false attempt stairs; seven up/down approaches, including rib contacts 44°/46°; sloping 54,5° sub-steps with wide and 18-cm misdemeanor; steep-slope. Ladder contracts – maximum stop **0 ms**, final sloped stepping — **35 / 41 frame**. Previous contracts of transfer of support and obstacles also passed. [Log of final assembly and contracts](../../../.bench/cv-slope/build-check-physics-release.log).

New `character-virtual-reload.bench` / `npc-character-virtual-reload.bench` processes, both ON flags: the hero from the starting point of **[18337,1992; 1097,86035; 1481,9519] cm** moved to **0,273 cm** already to 100 ms the coordinates do not change to 500 and 1000 ms; NPC — **0 cm** in all three pictures. The initial image is taken before the first native tick, the saved position is not replaced. [Reload hero](../../../.bench/cv-slope/reload-hero/events.jsonl), [NPC](../../../.bench/cv-slope/reload-npc/events.jsonl).

Preparatory 10-second double hero excluded: **8400 ms** attacked another `WOLF`, there was a `T_STUMBLEB` and request **[2,969; 0; 3,112] cm**. Freezing only `id:984` protected against one wolf, but not all creatures after downloading. Commands `character initial` / `npccharacter initial` after the initial photo, before the first native tickThey freeze creatures within a radius **100 m**without changing the state or position of the person being measured. This is test bench preparation; the behavior of the monsters in the game has not changed.

Pure `character-virtual-idle.bench` / `npc-character-virtual-idle.bench` Repeats with New Process: Hero **0,272771 / 0 cm**, NPC **0 / 0 cm** Over **0–1 / 1–10 with**. In all frames of people measured, the motion request is zero, there are no attacks. [Idle hero](../../../.bench/cv-slope/idle-hero-final/events.jsonl), [NPC](../../../.bench/cv-slope/idle-npc-final/events.jsonl).

### After the lead review: price Mac

 PR changes were removed from `server/src/gothic_ai/scenarios.py`, `scripts/bench.sh` and `scripts/e2e.sh`: their contents are the same `origin/main`. Flag rolling in `scripts/ryzen.sh` saved.  `m5b` scenario does not change to pass the test.

Comparisons: **Mac M1 Pro**, Metal, `RelWithDebInfo`, `APP_CADENCE=ON`, `FRAME_PROFILE=OFF`, both CV ON flags. Base — **`origin/main` 535a457c**; sources are unpacked inside this worktree without switching the branch. For comparison in `main` only the same measurement commands are added `testbench.cpp` and diagnostic structure;  `collisionworld.cpp` and Jolt production remain `main`. Binary books are collected in one directory with the same parameters and libraries. Before each game, the required waiting period is met `pgrep`; no changes in expectations in general scripts.

`character-virtual-stair-performance.bench` creates a separate `DynamicWorld` with continuous Mesh-plane **55°** and **11 independent `NpcItem`/CV** on the real skeletons, dimensions and guild-parameters of the hero and ten people. All right 11 they are simultaneously moving upwards on each **600** stepping-step **16/17/17 ms**everything **10 000 ms** simulation. Direct call of the human wrapper standard keeps the request upwards, which a regular `MoveAlgo` would replace by a slip. Time – Production `physicsStats.stepMilliseconds` including CV and independent wall timer of the entire package; body creation, CSV recording and diagnosis excluded from measurement. All of them 600 step-by-step 11 stay uphill; after PR measurement, all attempts are terminated `testSteep`. The ultimate positions of all 11 coincide `main`maximally different **0 cm**. It's an isolated measurement of the price of physics;  FPS is separately measured by a staff test bench with 20 NPC.

The first measurement confirmed the excess of the budget.  **8954a474** fixes check full lookahead first, then fail at no more than four intermediate points. Their distribution takes into account padding/tolerance and half the inner radius of the shape, with a hard limit of **5 lookahead-sample try**, including the far range. Each one still only makes the first contact down; the actual relocation remains the initial personnel step. Patch described in `VENDORED.md`.

| Metric | `main` | PR limiting | PR limit-bound 5 | Change to `main` /limit |
|---|---:|---:|---:|---:|
| 11 controllers, 55°, p95 step, MS | 0,018291 | 1,249914 | **0,176167** | **+0,157876 / ≤+0,2** |
| 20 NPC, p95 step, ms | 0,733336 | 1,080497 | **0,711458** | **−0,021878 / ≤+0,1** |
| 20 NPC, middle-class app FPS | 72,6964 | 64,1883 | **77,3523** | **+6,40% / ≥−1%** |

Worst case ever: [CSV main](../../../.bench/cv-slope/review/performance-main/character-stair-performance.csv), [limiting](../../../.bench/cv-slope/review/performance-pr-initial/character-stair-performance.csv), [limit 5](../../../.bench/cv-slope/review/performance-pr-bounded/character-stair-performance.csv). Independent p95 wall timer package **0,019750 → 0,178084 ms**.

 `npc-character-virtual-performance.bench` staff teams are completed after kernel measurement unchanged, with normal game time and no video capture. In each 30-second window – **20 live-action** before and after overflows CSV **0**. FPS calculated from the full `start_ns`–`final_end_ns` interval, including the last frame: **2181 / 1926 / 2321** frame. p95 — nearest rank over all native physics samples phase `performance`, `normal_clock=1`, `captured=0`: **3052 / 2683 / 3111** steps, respectively. [Footage main](../../../.bench/cv-slope/review/performance-main/npc-character-frames.csv), [PR](../../../.bench/cv-slope/review/performance-pr-bounded/npc-character-frames.csv), [app cadence main](../../../.bench/cv-slope/review/performance-main/appcadence.csv.json), [PR](../../../.bench/cv-slope/review/performance-pr-bounded/appcadence.csv.json).

After `Gothic2Notr` and `check-physics` are restricted to Mac — **PASS**, including broad and **18-cm** misconduct (**35 / 41 frame**), continuous 55° and previous resting/support contracts. The stairs of all six approaches up/down **12/12**fall **0**maximum stops during the requested course **100 ms**stop >1 no. Pass times coincide with the initial successful set: up **1267 / 1300 / 1300 / 1600 / 1333 / 1333 ms**, down **1200 / 1200 / 1200 / 1233 / 1267 / 1233 ms**.  +15° 's first successful long-distance sample now **59,517 cm**, actual personnel pitch not increased. [Assembly and contracts](../../../.bench/cv-slope/review/build-pr-bounded.log), [ladder-frame](../../../.bench/cv-slope/review/stairs-pr-bounded/character-frames.csv), [native-track](../../../.bench/cv-slope/review/stairs-pr-bounded/events.jsonl).

###  m5b control on Mac to be informed of #129

 `48990e11…` / `c7919e2f…` original saves not found in available artifacts. The general save was not suitable: after teleport and 2, Xardas still performed `ZS_READ_BOOKSTAND` with an empty queue. Therefore, a new normal input is prepared on the `main` binary: missed entry (`-nointro`), teleport to Xardas on **170 cm**, waiting for **2 with**, full saving. Routines, HP and manual perceptions didn’t change. Passive track before saving: Xardas **`ZS_STAND_ARMSCROSSED`**, `interactive=false`, `external_control=false`, `ai_busy=false`, queue empty;  `in_air=false`, `falling=false`, `interactive=false` hero, line empty. [Training track](../../../.bench/cv-slope/review/xardas-save-nointro/events.jsonl).

Both of the current `m5b` launches are completed **Mac  `-save 1` from the same SAVE**, SHA-256 **`38354ea24f23e26f869ccfb2e300743fceecb36a3d4380c92999c8deb0196429`**; this is not a script run in a new game. `LLM=fake`, `character_virtual=1`, `npc_character_virtual=1`; the original `scenarios.py` is the same as `origin/main`, git blob **`c74c8e95e22d6b1d659da3336d97cac1fa609d3b`**. No amendments to the general scenario and launch scripts for the sake of the result have been made.

| Binary |  `m5b` score on one of them SAVE | Exit code |
|---|---|---:|
| PR,  5 sample | `m5b arena preparation: done ; state=ZS_OBSERVEPLAYER` | **1** |
| `origin/main` **535a457c** | `m5b arena preparation: done ; state=ZS_OBSERVEPLAYER` | **1** |

In both cases, NPC joins and returns to routine, then the same failure occurs in `scenarios.py:1010`, before the first `player_weapon` and before the appearance of the test wolf. **14/14 unreceived**; full control of free combat is not completed by this launch. The coincidence of the failure on unchanged `origin/main` indicates that this outcome is not a regression of PR, according to the condition of the control comparison from the review. [Log PR](../../../.bench/cv-slope/review/m5b-mac-pr-nointro/server.log), [log main](../../../.bench/cv-slope/review/m5b-mac-main-nointro/server.log), [play PR](../../../.bench/cv-slope/review/m5b-mac-pr-nointro/game.log), [play main](../../../.bench/cv-slope/review/m5b-mac-main-nointro/game.log).

### After the merger #129

`origin/main` **3c28d53f** infused with a conventional merge committ **941037ba**, without rebase. Preserves void protection, `needsInitialUpdate` and all 16 initial contact contracts from the #129; both teams of the test bench are united. Rest after first positive `ExtendedUpdate` now from **#129**: full zero `displacement`, `OnGround`, projection over `GroundNormal`.  Jolt Patch with **5** Sample Limit, `riserRun`, Diagnostics and Stage Contracts Retained. `docs/physics.md` has not been manually changed or has not changed in relation to the accepted base.

First assembled and launched fresh **main after #129**, with production `collisionworld.cpp` and Jolt from this base; only our test bench commands and diagnostic structure have been added. Fragileness remains: **11/12**, +15° target not reached for **4500 ms**, stoppage **3900 ms**;  −10 stop **1400 ms**. Final branch of **8b9a8957** — **12/12**, maximum stop **100 ms**, falls **0**. The criterion of stopping is the same: held move, advance less than 5 cm.

| Approach up | `main` #129, ms | Branch, Ms | Max. stop `main` /branch, MS |
|---|---:|---:|---:|
| Point of reference | 1667 | 1267 | 166 / 100 |
| −10 sideways | 2733 | 1300 | 1400 / 100 |
| +10 sideways | 2067 | 1300 | 266 / 100 |
| −15° | 1600 | 1600 | 100 / 100 |
| +15° | I didn't get there 4500 | 1333 | 3900 / 100 |
| After the slide | 1800 | 1333 | 133 / 100 |

All six descents were held on both binary: **1200 / 1200 / 1200 / 1233 / 1267 / 1233 ms**, maximum stop **67 ms**. [Footage main](../../../.bench/cv-slope/merge-129/main-stairs/character-frames.csv), [final](../../../.bench/cv-slope/merge-129/branch-final/character-frames.csv).

On the test bench of the slopes a clean version of peace #129 exceeded the required 0,5 sm **49,357°**: **0,810512 cm** in the first second and **0** in 1–10 s are the same for the hero and the NPC. This is the first 33-MS step with conventional gravity, not a further slide. Therefore, **775a9012** returned a narrow check of the real static Mesh/Box-face to the fullest `SubShapeID` **only for the first solution already touching the plane of the capsule without initial penetration**. Normals Reconciliation – **2°**, numerical depth tolerance — **0,001 cm** (1% native collision tolerance); in the measured 49° plane, the contact error was **−0,000782 cm**. At the present penetration, on the edge and after the teleport in this position remains the usual initial gravity from the #129; zero refresh does not complete the acquisition. The following frames use projection #129 borderless.

| Slope, Hero and NPC are the same | `main` #129, 0–1 / 1–10 cm | Final branch, 0–1 / 1–10 s, cm |
|---|---:|---:|
| 13,478° | 0,249349 / 0 | **0 / 0** |
| 24,458° | 0,442786 / 0 | **0 / 0** |
| 49,357° | 0,810512 / 0 | **0,000977 / 0** |

The initial picture and all frames are taken into account, there is no warming up. On untrodden 53,374°, the slip coincides with `main`: the **255,075165 cm** hero in the first second, then stops already on the lower running edge; NPC **256,904846 / 100,857246 cm**  0–1 / 1–10 s Continuous 55° separately checked. [Slopes main](../../../.bench/cv-slope/merge-129/main-slopes/events.jsonl), [line-line](../../../.bench/cv-slope/merge-129/branch-final/events.jsonl).

In the same sequence of test benchs, a single ejection of the dynamic support **0,191652 cm** on the **400 ms** — **same on main and branch until corrected**.  main: Before physics, `ExtendedUpdate` raised the hero from **829,387939 up to 829,578674 cm** to the top of the map **0,190735 cm**; the speed of support along the contact normal around **5,78 sm** per 33 ms explains this rise. Then the table really fell, and the transfer over the observed transform has retained an extra gap. Stairs in this frame **never-started**. This is a double counting of the forecast of the movement of the already tracked support before transferring from the #127Therefore, it was necessary to narrowly correct the **8b9a8957**. Only inside idle `ExtendedUpdate` is the speed forecast of this accepted moving support reset; real transform transfer, weight and contact pulse are maintained. New entry, jump, new supports and other bodies use the old path. [Coinciding control main](../../../.bench/cv-slope/merge-129/main-ride-control/events.jsonl), [branch](../../../.bench/cv-slope/merge-129/branch-acceptance/events.jsonl).

After correction and complete repetition of the same sequence `character-virtual.bench` **8/8**stop >1 c and fall **0**, port ΔY **0,195816 cm**. Supports: kinematic hero /NPC **0,000977 / 0,000977 cm**, swivel **0,003275 / 0,003275 cm**, dynamic **0,011016 cm** when moving the table **194,010818 cm**, mover **0,007817 cm** when moving **28,406231 cm**. All tolerances are met; fall-back. [Resulting staff](../../../.bench/cv-slope/merge-129/branch-final/character-frames.csv), [track and checkpoint](../../../.bench/cv-slope/merge-129/branch-final/events.jsonl).

Final `Gothic2Notr` and `check-physics` — **PASS**. Rest Contracts Extended to **49°** with First Step **33 ms** and Full 10 with In cadence 33/33/34; Box/Mesh/compound pass, all 16 comparisons of the initial penetration of #129 preserved. New dynamic support contract with lift and change of direction: **6,964905 cm** rise, maximum error **0,000015 cm**. Steps and protection of the void as well PASS. [Final assembly and contracts](../../../.bench/cv-slope/merge-129/build-idle-carry.log).

Repeat the price of **Mac M1 Pro**, the same build settings and kernel test bench of 11 controllers / 600 steps / 10 with continuous 55°: p95 step **0,019128 ms main → 0,165042 ms branch**, **+0,145914 ms**, limit +0,2 ms met. Independent p95 packet **0,023792 → 0,169667 ms**; everything 11 they are on a steep slope in all 600 footsteps. [CSV main](../../../.bench/cv-slope/merge-129/main-performance/character-stair-performance.csv), [final-line](../../../.bench/cv-slope/merge-129/branch-final-performance/character-stair-performance.csv).

`m5b` on the branch after the merger, **once**: Mac, the same SAVE **38354ea2…**, `LLM=fake`, both ON flags, the original `scenarios.py`. Additional training #129gave 14/14 (Introductory dialogue 1000 HP, placement of the hero on the floor of the)arena, in the general scenario is not familiarized; she wasn't brought here. The same failure as the fresh main **3c28d53f** with this SAVE: **`done; state=ZS_OBSERVEPLAYER`**, `scenarios.py:1010`, exit **1**, before free combat. This is a comparison "of main", **14/14 flat-out**. [Current main](../../../.bench/cv-slope/merge-129/main-m5b/server.log), [line-line](../../../.bench/cv-slope/merge-129/branch-m5b/server.log).

Total `pytest` and total e2e regression were not triggered by the problem conditions.
