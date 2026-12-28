# Physical Combat, Stage 1: Blade in the Shadow

Verified by 25 October 2026. **The 1 stage criteria are met:** 2 316 swing `m5b` 14/14, 64/64 pair P30 with the same outcomes and damages, physical contracts and budget Mac passed. The decision to hit, damage, block, slant and combo stays on the old track.

## How it works

`[GAME] melee_blade_shadow=1` default. Disconnection - `=0` or Marvin `toggle melee_blade_shadow`. OFF does not publish body zones, perform shadow castes, and write a journal; after switching, previously entered data is deleted once. When NPC is removed from the world, the swing closes and its shadow state is removed immediately; when the fork episode is released and `close`, the last published blade pose without a simulation step is first processed, then a swing is added.  `close` confirmation is sent only after logs are recorded. In both OFF runs of the runner, there is no log file.

The shadow attacker is just `Npc::isHuman()`. Monsters, including orcs, retain old attacks and engage as targets.  `HitZones` poses are published regardless of the presence of a live Jolt-riga: the hero, wolves and bodies in the headless-runner are also available for request. The blade does not create physical bodies and does not transmit impulses.

- For 1H/2H, the capsule with a radius of 2 cm goes from `ZS_RIGHTHAND` along the local −X to the minimum X frame of the actual interference.  `ITMW_1H_COMMON_01`, length 90,25 cm, and `ITMW_2H_BAU_AXE`, 67,429436 cm; other participants use their own mixes, such as a 51,350983 cm.
- Fist - a capsule from hand to finger with a radius of 6 cm and from the forearm to the hand with a radius of 4 cm. In the segment, a hand with a high peak speed is selected;  12 cm in fist metadata does not replace bone geometry.
- At every step of physics, the previous posture passes to a new one. The rotation around the handle is divided into intervals ≤5°. Translating medium-orientated castes is extended to the envelope of rotations and arcs of the center: a subtle goal between the final poses is not missed. In a world without active simulation, a posture request is executed without adding a non-zero step Jolt.
- Checked exact capsules published by `HitZones` and collision of the world, objects and debris. His NPC is ruled out. Contacts are sorted by time; repeat goal in the same swing is missed even after reading the queue. First contact with the world closes the whole swing, including the subsequent footage.
- The old outcome is only observed in `commitDamage`: the previous range/focus checks, the same predicates of pre-call protection, and the actual difference in HP after it. `takeDamage`, damage calculation, RNG and `Pose::continueCombo` unchanged.

## Active windows

The profile is measured from MAN when the animation/weapon length "pair is first used" and cached at the NPC. Root movement is excluded: the speed of the tip relative to the root of the skeleton is taken. Neighboring `OPTIMAL_FRAME` divide animations in the middle between tags. Threshold — **max(100 cm/s, 25% peak segment speed)**. From optimal, the window expands at adjacent intervals until the speed drops below the threshold; boundary-range. If optimal lies on a slow patch, the closest interval around it is maintained. End exclusive, including the duration of the last frame. Windows don't allow anything in an old fight.

Time from the beginning of MAN at speed 1; all lower - 25 frames/s. For a combo, this is the segment coordinate in the overall animation, not the delay after the previous press: the previous `continueCombo` rearranges the beginning of the layer. The number of personnel is counted after `frameClamp` relative to MAN. Right-wing human attacks have optimal already in frame zero; it's the existing data.

| Weapons/animation | Segment | Starting / optimal / Last | Beginning / optimal /end, MS | Peak/threshold, cm/s | Hero swing |
|---|---:|---|---|---|---:|
| 1H, forward `S_1HATTACK` | 0 | 0 / 3 / 8 | 0 / 120 / 360 | 3002,85 / 750,71 | 23 |
| 1H, combo `S_1HATTACK` | 1 | 32 / 35 / 37 | 1280 / 1400 / 1520 | 5670,56 / 1417,64 | 11 |
| 1H, left `T_1HATTACKL` | 0 | 0 / 2 / 9 | 0 / 80 / 400 | 1681,15 / 420,29 | 17 |
| 1H, right-hand `T_1HATTACKR` | 0 | 0 / 0 / 9 | 0 / 0 / 400 | 2570,64 / 642,66 | 15 |
| 2H, forward `S_2HATTACK` | 0 | 0 / 4 / 5 | 0 / 160 / 240 | 2861,48 / 715,37 | 14 |
| 2H, combo `S_2HATTACK` | 1 | 35 / 44 / 45 | 1400 / 1760 / 1840 | 4148,65 / 1037,16 | 12 |
| 2H, left `T_2HATTACKL` | 0 | 0 / 4 / 11 | 0 / 160 / 480 | 2143,06 / 535,76 | 4 |
| 2H, right-hand `T_2HATTACKR` | 0 | 0 / 0 / 6 | 0 / 0 / 280 | 2372,27 / 593,07 | 14 |
| Kulak `S_FISTATTACK` | 0 | 5 / 8 / 12 | 200 / 320 / 520 | 777,23 / 194,31 | 25 |
| Fist, combo `S_FISTATTACK` | 1 | 19 / 23 / 28 | 760 / 920 / 1160 | 977,76 / 244,44 | 6 |

Total hero — **141 swing: 66 1H, 44 2H, 31 with fist**. Other people also gave `T_1HATTACKMOVE`, such as with a dagger 120 / 600 / 640 ms, peak 2236,95, threshold 559,24 cm/s. Numbers depend on real weapons and animations, not a fixed common table. For reverse animations, the journal distinguishes between the `optimal_ms` shown and the event delivery boundary `event_boundary_ms`; normal attacks in the table are not reversed. Between two published poses, castes are cut by the intersection of their time interval with a half-open window. Even if the final pose is already at the end of the window, the active part of the passageway is retained. The movement of the point of contact is divided by the time of the corresponding section of the postures, not by the length of the step Jolt.

## Journal and discrepancies

Next to the `log.txt` game is `melee-blade-shadow.jsonl`: one line in swipes, the current file ≤8 MiB plus `melee-blade-shadow.previous.jsonl` ≤8 MiB. Recording and rotation are protected by one mutex.  NPC and weapons names – ASCII script instance names; ID distinguishes. Contact saves ID, part and name of bone, world point in cm, share of blade 0.1, point speed in cm/s, angle 0.90° and step. The positions of the attacker and the old target are also recorded.

Angle - between the normal surface and the normal plane of the blade, without a sign; the flat axis of the weapon is selected at least from the transverse thicknesses of the frame of the mesh (+Y or +Z). Zero angle means parallel planes. For the world, a world point is being recorded; identifier and normal are not included in the line. The identity of the target is retained until removed NPC.

`comparison=null` it means two mistakes, there is no difference; the sixth class of divergence is not introduced. `world_before_target` priority if the old path has hit, but after the world stopped the physicist to the old goal did not reach. The world includes earth and objects: you cannot interpret each line as a vertical wall.

| Place/set | Both in old target | Only the old one | Only physics | Another/extra target | The world before the old goal | Both are by | Totally |
|---|---:|---:|---:|---:|---:|---:|---:|
| Real map, hero / two wolves / bandit against the wall | 72 | 114 | 146 | 364 | 96 | 92 | 884 |
| NPC/NPC, three-staff duels on the farm | 2 | 16 | 1 | 0 | 16 | 15 | 50 |
|  m5b Arena, a separate series of blades | 8 | 1 | 1 | 0 | 3 | 7 | 20 |
| Preparation and transitions between map records | 2 | 6 | 7 | 20 | 1 | 1 | 37 |
| Runner: 64 native duels ON | 107 | 280 | 6 | 0 | 210 | 186 | 789 |
| Runner: 64 duels P30 ON | 264 | 53 | 0 | 0 | 188 | 31 | 536 |
| **Totally** | **455** | **470** | **161** | **384** | **514** | **332** | **2316** |

 nearby NPC maps naturally fight wolves.  884 is the human attacker of the scene, not just the hero. The scenes are divided by `rec` intervals in `events.jsonl`; `t_game` in combat events, the shift of the game clock relative to `t` to 34–35 ms. Three NPC duels use existing `bodyduel` with sids 17/29/43. The m5b series begins in the `[23472, 1032, -10816]`; the hero is placed on a real support found. In the e2e m5b, Xardas is spelled, so his **14/14** is compatibility control, and the 20 swings in this arena are assembled in a separate series without changing the server script.

 991 line of map: **1474 contact**, including head 194, body 613, limbs 667; **294 contact**.  ID replays of the target in swing, contacts at a later step after stopping by the world, nonnumerical coordinates/velocities/angulars and fractions beyond 0.1 — **0**. In two ON-journals of the runner also **0** repeats of the target. Monster-no attackers in the shadow log; their usual fight didn't go off.

### Reasons and specific examples

Below is the example ID, `PC_HERO`, `swing` and `game_time_ms` from the card log. All dots are world centimeters.

- **Both hit:** `swing=1`, time 2267, `T_1HATTACKL`. Old hit in WOLF ID 978, damage 110; physics hit his head in `[3617.12, -84.2152, -1044.7]`, the share of the blade 0, the speed of 1218,97 cm / s, the angle 23,07°. Geometric passage and previous target selection matched.
- **Only the old one:** `swing=6`, time 10201, `T_1HATTACKR`. Hero `[3808.79, -93.2949, -1234.83]`, WOLF ID 979 `[3597.05, -127.613, -1453.83]`; old damage to 10, no blade/world contacts. The range and focus accepted the goal, but the animated volume did not cross it. This is the expected source of the rule differences on one frame and the real trajectory.
- **Only physics:** `swing=17`,  27767 time, second segment 1H. The old way refused to focus the chosen goal ID 135; blade touched the head of the bandit ID 271 in `[3623.85, 16.8472, -1267.73]`, speed 1910,70 cm / s, angle 69,60°. Throughout the 155 map, these outcomes are: 120 failures over range 27 on focus, 3 slope, 2 block and 3 interrupted swing without optimal. Physical touch does not in itself remove protection or damage.
- **Another/extra target:** `swing=4`, time 6067. Old ID 978 wolf hit, damage 10; physics first hit his head `[3475.8, -90.035, -1124.83]` at step 371, then the collarbone of the additional bandit ID 271 `[3603.19, -6.80435, -1231.27]` at step 375. Isa 384 chart 148 they contain the old purpose and additional 236 - Only other goals. The old path tests one selected target, a physical request - all bodies, including random participants.
- **Peace before purpose:** `swing=128`,  242367, the first 1H in the arena m5b.  `[23472, 999.63, -10816]` hero, old `[23574.6, 994.131, -10918.7]` bandit gets 6; physics does not touch bodies and stops at `[23610.3, 1144.47, -10824.2]`, step 14553. The old calculation doesn't take into account this contact of the weapon with the environment; shady-sweeping. A separate staging against the wall checks true ray contact with vertical geometry, and the contract below strictly checks the order "target → thin wall → target".

The five classes describe the differences of paths, not the proven mistakes of the old battle. Extended rotary envelope is conservative and can give early touch. The capsule also includes the handle: contact with the 0 share is a valid observation. The 2 phase will require these cases and protection to be disassembled before the damage decision is handed over to physics.

## Invariability of battle and contracts

| Verification | Result |
|---|---|
| Mac `Gothic2Notr` | Build the final code, exit 0 |
| `check-physics` | PASS, including nine productions of shadow in the existing contract |
| `check-ragdoll` | PASS, including save-contract |
| Ryzen `Gothic2Notr`, `gothic-body-runner` | Assemblies, exit 0 |
| `scripts/ryzen.sh e2e`, `SCENARIO=m5b LLM=fake` | **14/14**, 0 failed, 93 s, exit 0 |
| Final `melee-blade-shadow` on Ryzen | **991** line, all final series completed, abort/error 0, exit 0 |
| 64 native OFF/ON | **64/64** matched;  **597** damage records |
| 64 P30 OFF/ON | **64/64** matched;  **505** damage records, **18662** tick |
| Completeness of the ON-journal for each episode | Native **597/597**, P30 **505/505** hit;  **64/64** episode, missing/extra **0/0** |
| Delayed recording for `close`, fork-reset ON/OFF | **2/2 PASS**, in each **9/9** journal, the responses are received |

Duels: **100000–100063** seats, identical sides, greedy P30, one worker/one environment, CPU-inferensens only on Ryzen. The order and game times of damage records, HP before/after, net/has_hit/down/dead, final HP/outputs and number of ticks are compared. No tolerances and averages; the list of differences is empty for both sets.  P30 in each **64 winnings, 0 defeats, 0 timeouts, 0 fallback** mode, average HP 293,0625 endgame, average 9753,125 ms. SHA-256 unchanged checkpoint: `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`.

New contracts in the existing `physics_contract.cpp`:

1. One rotation of the blade on **90°** around a fixed handle through a HitZone radius of **0,05 cm**, which is not present in the final poses. The duplicate zone and the attacker’s own zone do not give additional hits. After reading the queue of re-hitting no, new swing hits again. Native-simulation steps and bodies added **0**.
2. Passage "near target → wall thickness **0,2 cm** → long target" inside the standard step with an active foreign body. Only the near target and the wall, the point of the wall, return `x=-0,1±0,02 см`; the next round of slack doesn't add anything.  native body number remains **2**, without blade sensor.

3. Publications in **230 and 250 ms** cross the `[0,240)` window closing, `[240,260)` opening, or the entire window `[235,245)`. In all three cases, only a subtle target within the active part is accepted; target outside is not accepted. Post-pruning speed — **1000±0,1 sm**.
4.  **0 → 0,8 → 1,7 cm** trajectory, **8+9 ms** steps, **1,25 cm** target: contact **100±0,01 sm** with both no native bodies and one remote dynamic body. The following 50 ms with a limit of two native steps also yield **100±0,01 sm** in both productions.

5. The last pose is published **after** `tick(33)`: blade passes **0 → 20 cm**, target on **10 cm**, window `[0,100)`. Before flush contacts **0**, after **1**, when repeated — **0**; speed **606,06±0,01 sm**. Tested without native bodies and with a distant falling body: flush adds **0** simulation steps, body displacement **0**.

Repeat after revision corrections (first attempt of corrected mechanics, all checks PASS):

- **F1/F7, F2:** window cuts off the time interval of passage; speed metric uses the time of published poses. Table of discrepancies and speed of examples recalculated for new journals.
- **F3/F6:** `suspendRagdoll` completes the shadow swing and removes the zones before removal from the massif of the world. Transfer to `deadPoint` does not register them again; resumption is possible only with the next live `Npc::tick`. In the repeat, the same `PAL_255_RITTER`, `swing=8`, the beginning of **181167 ms**, is completed when deleted in **181334 ms**, instead of **260034 ms** when unloading the world in the former journal.
- **F5:** before `_exit`, the runner completes the swings of the living NPC. Checking the old set detects **534/597** native hits and **441/505** hits P30; after correction - **597/597** and **505/505**, without missing or unnecessary hits in all 64 episodes of each set. The reconciliation is included in the existing `body_sim_bench.py` and completes the benchmark with a non-zero code when discrepancies occur. Primary sample from 2189 the lines are replaced by a complete sample of **2316**.

### Episode ending re-review, 25 October

- **F1 corrected:** `CollisionWorld::flushShadowBlades` only performs accumulated requests for the latest published postures. Runner calls him before reading the contacts and removing any blade;  Jolt staff pitch, animation and game clocks not advancing. The contract above checks the physical contact of the last interval, regardless of the completeness of the old hits.
- **F2 corrected:** swap string and other logs are recorded before `close` response in fork- and normal mode. A state picture for the response is taken before the world is cleansed, so the composition of the response is saved. In the normal mode, the previous order of events of the stop and close of their logs is preserved.
- Recording Delayed Verification: Two native Episodes **seed=100000**, fork-reset ON/OFF.  `runner-summary.json` is replaced by FIFO without a reader; the process is actually blocked in **`wait_for_partner`** and there is no confirmation. After permission of the recording, reply `ok=true`; directly upon receipt in each **9/9** journal, missing/extra **0/0**. Order and completeness checks **2/2 PASS**.
-  **64 native + 64 P30 OFF/ON** repeat to `663e283cc` passed: by **64/64** exact matches completeness of **597/597** and **505/505**, duplicates of **0** goals, OFF logs **0**. The latest physical passage added **4 contact** in native (three classes `legacy_only → world_before_target`) and **1 contact** in P30. Example P30 **seed=100010**, string 93, `BDT_1003_BANDIT_M`, `swing=8`, **25961–26127 ms**: now there is `BIP01 HEAD` of the old target in **[65210,1; 2446,98; −12234,7] cm**, the share of the blade **0,831817**, the speed **2827,14 sm**, the angle **26,90°**; `legacy_only → same_target`. The table above is recalculated, the number of strokes remains **2316**.
- Waiting for a natural exit fork-template discovered **SIGSEGV (−11)**: First launch and one repeat unchanged, and final check — **3/3**. On pure `origin/main` **`3d4ba699e`**, assembled from temporary worktree, same native seed and `close(ok=true)` give **−11, 1/1**. Regular regime ends **0**. The drop is reproduced on main, is not considered a problem failure and is not fixed; temporary worktree removed.

## Productivity Mac

Couple measurement of 24 October, binary of both halves: SHA-256 `8cf89a053729a0ef65cddd7ca282e1f4eb1623613ef9068c7665ba3f1611111a`. Ten armed men next to the hero, the same existing cycle of movement / turn / attack, `base:kinematic:2`, without motors and without stage-0 blades. Measurement of ordinary frames with 30 without video; switching `melee_blade_shadow`.

| Metric | OFF | ON |
|---|---:|---:|
| Footage/seconds | 1632 / 30,004731 | 1669 / 30,016052 |
| FPS | **54,3914** | **55,6036** |
| p95 full-time physics challenge, MS | 0,365541 | **0,345878** |
| p95 regular physical step, ms | 0,298000 | **0,290917** |

Loss of FPS **−2,2286% ≤5%** (on this pair faster), p95 **0,3459 ms ≤2 ms**: both budgets passed. Physical timer includes blade requests; the preparation of bone pictures is in animation and is reflected in the FPS. One pair does not prove sustained acceleration: initial acceptance before revision corrections yielded 55,68 → 53,26 FPS and p95 0,362 ms a previous control pair – 53,93 → 58,66 FPS and 0,336 ms. Table uses binary after first review. October 25 fixes add requests only when runner episode ends; the game frame path does not change, the FPS measurement was not restarted.

## Monsters: stage data 2

Read stock `Anims.vdf` with `Anims_Addon.vdf`: `WOLF/SCAVENGER/ORC.MSB`, `.MDH` and attack MAN. All of the above MAN — 25 frames / s. Time is lower - existing `frameClamp(OPTIMAL_FRAME) / fps`; application occurs when crossing the border with an update.

| Creature/attack | `HIT_LIMB` | Original optimal | Old time from the beginning, MS |
|---|---|---|---|
| Wolf `S_FISTATTACK`, footage 1–20 | model `BIP01 PONYTAIL1` | 9 | 320 |
| Wolf `T_FISTATTACKMOVE`, 7–24 | `BIP01 HEAD` | 10 | 120 |
| Slaveman `S_FISTATTACK`, 1–19 | `BIP01 PONYTAIL1` | 12 | 440 |
| Slaveman `T_FISTATTACKMOVE`, 1–23 | `BIP01 PONYTAIL1` | 15 | 560 |
| orc `S_2HATTACK`, 0–70 | `ZS_RIGHTHAND` | 6, 45 | 240, 1800 |
| orc `T_2HATTACKMOVE`, 1–19 | `ZS_RIGHTHAND` | 13 | 480 |
| orc `T_2HATTACKL`, 0–24 | `ZS_RIGHTHAND` | 3 | 120 |
| orc `T_2HATTACKR`, 24–48 | `ZS_RIGHTHAND` | 3 | **0**, legacy clamp |
| orc `S_FISTATTACK`, 0–40 | frame 0: `BIP01 R HEAD`; frame 20: `BIP01 L HAND` | 8, 28 | 320, 1120 |
| orc `T_FISTATTACKMOVE`, 1–25 | `BIP01 R HAND` | 15 | 560 |

The wolf and scavenger `PONYTAIL1` are the descendant of **HEAD**, meaning the metadata of the head contact, not the tail; the geometry of the mouth/beak still needs to be determined. Orc has a chain of arms `BIP01 R FOREARM → BIP01 R HAND → ZS_RIGHTHAND`.  `BIP01 R HEAD` is not available in `ORC.MDH`: you can’t silently replace it with a brush. Right-handed Orc attack optimal 3 below first frame 24 and cut to zero. This data has not been corrected. `HIT_DIRECTION`/`DEF_HIT_DIR` three-way MSB no;  limb/direction/model tags is not currently used in the game.

## Data and reproduction

Raw data outside git: **`/mnt/shared/gothic-ai/melee-1-stage1/`** on NAS:

- `review-map/` — complete repetition after correction, `events.jsonl`, `run/melee-blade-shadow.jsonl` (991 string / 1 257 266 byte).
- `m5b/` — staff 14 inspections; there is no shadow file because there are spells.
- `close-p30/bench.json` — october 25 replay: accurate OFF/ON comparison and completeness of hits of each episode; native ON-magazine 789 lines / 700 186 byte P30 ON 536 strings / 530 897 byte. Damage logs saved by episode. `review-p30/` stores the previous result without the last physical pass.
- `close-review/` — FIFO-sample of both modes, `close-probe.json`, source script and logs; `close-main/` — reproducing SIGSEGV on a pure main. The first two launches are saved in `close-review-first/` and `close-review-repeat/`.
- `review-mac/` — finals/physics, `summary.csv`, `comparison.json`. Primary `map/`, `p30/`, `mac-final/` and `mac/` saved for comparison; the tables above use the corrected code.

Local copies — `.bench/melee-review-map`, `.bench/melee-stage1-m5b`, `.bench/melee-review-mac`, `.bench/melee-close-p30-bench.json`. Source checkpoint  `663e283cc`: Repeated builds, `check-physics`, FIFO sample and all 64 pairs native/P30. Map and Mac ON/OFF taken from `a6856228c`, `check-ragdoll` from the previous test, `m5b` 14/14 from the primary acceptance.

```sh
cmake --build Jivat/build --target Gothic2Notr check-physics check-ragdoll --parallel 4
WORLD=NEWWORLD.ZEN MELEE_BLADE_SHADOW=1 JIVAT_BODY_TRACE=1 BENCH_HOST=ryzen \
  scripts/bench.sh melee-blade-shadow "$PWD/.bench/melee-stage1-map-new"
SCENARIO=m5b LLM=fake MELEE_BLADE_SHADOW=1 scripts/ryzen.sh e2e
python3 scripts/melee_physics_bench.py "$PWD/.bench/melee-stage1-mac-new" --shadow-pair
```

Headless-duels were performed via `gq` batch, **2 threads / 4G**, exclusive window resource, one runner. Assemblies – separate quick applications. Inside the approved application with the remote `task_root=~/gothic-ai/e2e/claude-melee-1`:

```sh
reference="$HOME/gothic-ai/body-baseline/runs/melee-reference-stage1-v4"
PYTHONPATH="$task_root/source/body-service/src:$task_root/source/scripts" \
DISPLAY= WAYLAND_DISPLAY= GOTHIC_AI=0 JIVAT_TEXTURES= JIVAT_CONTENT= \
VK_DRIVER_FILES=/nonexistent/no-vulkan.json VK_ICD_FILENAMES=/nonexistent/no-vulkan.json \
JIVAT_PHYSICS_THREADS=0 "$HOME/gothic-ai/body/.venv/bin/python" \
  "$task_root/source/scripts/body_sim_bench.py" \
  --runner "$task_root/build/jivat/gothic-body-runner" \
  --assets "$HOME/gothic-ai/body-baseline/assets" \
  --save "$reference/run/save_slot_1.sav" --reference "$reference" \
  --scenario "$task_root/source/scripts/bench/body-arena.bench" \
  --checkpoint "$HOME/gothic-ai/body/models/p30/best.pt" \
  --output /mnt/shared/gothic-ai/melee-1-stage1/p30-new \
  --variants shadow-off,shadow-on --episodes 64 --seed 100000 --timeout-ms 30000
```

Preparation: The first map launch collected 695 lines and stopped at an arbitrary target transfer point without land; fixed only production, final launch completed all series with 991 line. First Mac run completes 30 second window, but shell returns **exit 2** after running change `bench.sh`; the repeat went without change, then the final pair on the final binary also passed. Preparation FIFO-Samples required the addition of the missing section `GAME` privately INI and transfer FIFO from NAS (errno **95**, not supported) to local drive Ryzen; completed data are copied to NAS. Failures of corrected mechanics during correct preparation — **0**; individual SIGSEGV output is reproduced on pure main as above. Full pytest and full e2e regression did not start according to the brief.

PR it didn't open or merge. **After the merger, Claude performs `scripts/ryzen.sh clean`**; NAS-data is retained.
