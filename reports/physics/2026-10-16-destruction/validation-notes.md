# Destruction: step 6, step 1 — 2026-10-16

Offline cutting, cache and breakage of boxes / barrels with inheritance of speed and rotation, noise #93Removing the attached arrows and disabling. This Mac is assembled with **6 visuals / 72 convex closed pieces**, cutting **0,471087 with** total; repeat gives the same bytes for **6/6** files. Game booth: Fireball breaks box and barrel at Coragona Tavern on **24 piece**, all sleeping through **15,000 with**; the box can withstand **1 m**, breaks with **5 m** and **4 strap**; the Walking of the /NPC Hero Leaves **100/100 HP**. NPC he hears a breakdown and turns with an error **1,196°**. The regression has been completed, the final `m5b` merger `main` with #135 — **14/14**one launch. In the final Ryzen binary, five things break down in one step: **60/60 the pieces sleep through 15 with**,  **8,241 ms** breakdown frame, p95 **0,939 ms**, **170,028 FPS** vs **175,071 FPS** without breakdown (**−2,881%**). Game destruction criteria passed.  macOS Access Restored to DevSSD; in the combined Linux-assembly, the final `m5b` passed through the **34 with**.

| Coverage of state worlds | Visible ordinary mesh-vob | Boxes and barrels on the table |
|---|---:|---:|
| `NEWWORLD.ZEN` | 11 378 | 300 |
| `OLDWORLD.ZEN` | 4 261 | 198 |
| `ADDONWORLD.ZEN` | 4 647 | 110 |
| `DRAGONISLAND.ZEN` | 424 | 12 |
| Totally | 20 710 | 620 |

No ordinary mesh-vob pots were found, including when looking at names POT/VASE/AMPH/JAR/CLAY/TOPF/KRUG/KUEBEL/BUCKET. Inventory items and interactive containers were not replaced. Existing limitations of mobility vob for the hanging/clamped items are saved 620 - coverage of visuals, not the number of forcibly unlocked bodies.

| Visually (basename) | cuskov | Cut, with | Size of shell, cm³ | Sum of volumes/shell | Byte repetition |
|---|---:|---:|---:|---:|---|
| `AW_CRATE_01` | 12 | 0,054387 | 1 200 000,000 | 1,000000011 | identical |
| `NW_CITY_WEAPON_BARREL_01` | 12 | 0,151843 | 398 151,453 | 1,000000068 | identical |
| `NW_HARBOUR_BARREL_01` | 12 | 0,073156 | 451 518,619 | 1,000000038 | identical |
| `NW_HARBOUR_CRATE_01` | 12 | 0,062614 | 1 200 000,000 | 1,000000011 | identical |
| `OC_BARREL_V1` | 12 | 0,070032 | 451 518,619 | 1,000000038 | identical |
| `OC_BARREL_V2` | 12 | 0,059055 | 685 765,522 | 1,000000036 | identical |

A convex-shelled crow, seed **601**, numpy **2.3.5**, scipy **1.16.3**. Tested already serialized float32-coordinates: closedness, orientation of the faces, bulge, final UV and volume range 0,9–1,1. Externally, UV of the source material is used, on slices - its texture with a flat 128 scan cm / tile. Time in the table - calculation of cutting, without export, verification and writing. Six `.fracture` occupy **1 035 433 byte** in `~/.local/share/gothic-ai/fracture/`; geometry and cache are not included in git. Successful commands: `scripts/fracture.sh cut` + `verify`, then after connecting the data table — `extract` + `verify`.

| Game check | Observation | Result |
|---|---|---|
| Fireball, real thing spell 23 | box + barrel; 12 + 12 piece; breakdowns of 0,134 / 0,083 ms; flight >20 cm | PASS |
| Sleep in a tavern | all 24 pieces sleep through 15 000 ms after last breakdown | PASS |
| Arrows | the fourth native arrow breaks the fresh box; there are no arrows in the air | PASS |
| Fall 1 m | 100 HP, goal | PASS |
| Fall 5 m | 0 HP, 12 chunks, sleep through 15 s | PASS |
| Coming NPC |  411,54 cm passed, contact with the box confirmed; 100 HP | PASS |
| The Walking Hero |  423,62 cm passed, contact with the box confirmed; 100 HP | PASS |
| The noise of the breakdown | tree, `CS_IHL_WO_WO`, volume 1, radius 1600 cm; hear nearest NPC | PASS |
| Turning to breakdown | hear-out; error to 1,196° noise, to hero 34,421° | PASS |
| `destruction=0` | fireball; both things are intact, no debris | PASS |
| `JIVAT_FRACTURE=""` | both things are intact, no debris; line-by-line `Destruction cache unavailable` | PASS |
| Old save | the original save is loaded in all game runs; the previous movable-save scheme is maintained | PASS |

Full game score higher - `.bench/destruction-functional-final/validation.json`, Ryzen, on the latest spin-correct binary. The fresh contract also tests linear/angular velocity inheritance, whole thing recovery disconnection, old save circuit and wooden barrel sound with mistakenly stone source material. The mass/friction of this material has not changed. At the time of taking the 1 step, fragments were not preserved; after downloading the broken thing could become whole. Save added in step 2 below.

| Screenshot to | Footage after |
|---|---|
| ![Box and barrel to the fireball](before.png) | ![Flying and textured slices](after.png) |

After – the original frame on 1,00 with a video `destruction-fireball.mp4`: whole things disappeared, on the bottom right fly textured parts of the barrel. Late frame on 2 with and video saved in `.bench/`.

| Productivity Ryzen 3950X, RTX 3080 10 GB Linux/Vulkan, 800×600, 30 s | OFF | ON | The ON Threshold |
|---|---:|---:|---:|
| Average FPS in completed application frames | 175,071 | 170,028 | decline ≤5% |
| Declining average FPS | — | 2,881% | ≤5% |
| Five-breakdown frame, maximum, MS | — | 8,241 | ≤50 |
| Any window frame, maximum, ms | 32,141 | 22,079 | — |
| Frame p95, ms | 6,340 | 6,753 | — |
| Physics step p95, MS | 0,384 | 0,939 | ≤2 |
| Physics step, medium, MS | 0,239 | 0,321 | — |
| Measurements | 5 252 | 5 100 | full window of 30 s |
| Fragments/sleep via 15 000 ms | 0 / 0 | 60 / 60 | everything |
| Status | control | PASS | |

The same binary, source save, seed, camera and five visuals (3 box/ 2 barrels); regular gaming hours, completed app frames, not video recording frequency. Five breakdowns came in one game step **17 784 ms**. Creating five sets of bodies: **0,399 / 0,046 / 0,037 / 0,034 / 0,032 ms**, total **0,548 ms**. Site - full-time `NW_PATH_TO_MONASTERY_08`, separate from the tavern; before the start, the support under each item and the native visibility of the trajectory / explosion are checked. Outcome — `.bench/destruction-performance-ryzen/validation.json`. The run and Linux-assembly were under the common `body-simulation.lock`.

First measurement on Mac before rotation correction is not counted: OFF/ON **65,571 / 65,946 FPS**, A frame of **26,091 ms**'s breakdown, p95 **0,367 ms** physics, but **59/60** pieces slept - one passed under the floor. After correction, OFF control of Mac gave **65,688 FPS**, p95 **0,350 ms**; ON did not start due to blocking access to the DevSSD. The OFF/ON final pair and the full functional test bench are executed on Ryzen with a local copy of the same old save saved.

| Error found/preparation | What's been verified and corrected |
|---|---|
| The first real reset of 5 m left 82,39 HP | A separate structural impulse from the contact velocity and the reduced mass; maximum in native-body/step instead of the sum of triangles. After correcting the game reset — 0 HP;  1/5 m contracts for 0° and 0,5° pass. Acoustic pulse #93 preserved. |
| One of the 60 pieces passed under the floor | Testing of the original world-mesh: solid surface at the 21 point along the trajectory.  24 contract of spinning convex wedges over one-way uneven mesh floor reproduced failure **77,70 m**. Four collision substeps only when the wreckage was awake did they keep all the wedges above the floor: at least **7,79 cm**; fixed-step clock and speeds maintained. Complete functional repetition and repetition of five things: **60/60 sleep through 15 with**. |
| Autofocus led the fireball to Coragona | The test bench holds the selected test target to commitSpell; real production spell/projectile non-substitute. |
| The listener first heard the usual kick of the table | Placed outside the radius of normal furniture noise, inside the radius of breakdown;  cooldown NPC and perceptions remained unchanged. |
| Five things didn't fit in the tavern | Performance placed on a real open ground with a support check and LOS; couple stay in the tavern for reception. |

| Checks | Outcome |
|---|---|
| Build macOS and Linux | PASS; macOS `Gothic2Notr` assembled `check-physics`; final Linux build after `main` — 78 s, `m5b` made on it |
| `check-physics` | PASS; including a new rotation contract, two-inclination 1/5 m discharges and 4 arrow |
| Launcher `test_commands.py` | 12 PASS, 0,38 s; Ruff PASS |
| Bash/Python syntax, `git diff --check` pre-lock | PASS |
| `movable-vobs`, `.bench/destruction-regression-movable-v2` | PASS: 19 drift of 0 cm / 60 s; 8 things moved by explosion >20 sleep 15 s;  9 754 427 byte |
| `physics-noise`, `.bench/destruction-regression-noise` | PASS 24/24; turn <30° for 667 ms, better angle 0,129°; 24 native noise / 24 of selected sound |
| Reference `m5b` to #135, `LLM=fake` | 13/14; `start_activity`: `now ZS_ATTACK at NW_XARDAS_TOWER_IN1_28`; saved as a history of rejection |
| Final one `m5b` after #135, `LLM=fake`exactly one launch | PASS **14/14**, 34 s, Ryzen under the common lock; `start_activity` → `ZS_SIT_CAMPFIRE`, `set_routine` → `ZS_READ_BOOKSTAND` |
| Final Repeat After Correcting Rotation | PASS: full functional test bench and matched OFF/ON on Ryzen; 60/60 the pieces sleep through 15 s |

| Local artifacts (not included in the git) | Files |
|---|---|
| `.bench/destruction-functional-final/` | `destruction-fireball.mp4`, `destruction-arrows.mp4`, `destruction-drop1.mp4`, `destruction-drop5.mp4`, `destruction-walk-npc.mp4`, `destruction-walk-hero.mp4`; eponymous WAV; `destruction-before.png`, `destruction-after.png`; `session-destruction-scattered.sav` (10 082 067 byte), `run/save_slot_1.sav`; events `validation.json` |
| `.bench/destruction-regression-movable-v2/` | `movable_tavern.mp4`, `session-scattered.sav`, `run/save_slot_1.sav`, events `validation.json` |
| `.bench/destruction-regression-noise/` | events, `validation.json`, `run/save_slot_1.sav` |
| `.bench/destruction-disabled/`, `.bench/destruction-no-cache/` | events, `validation.json`, `run/save_slot_1.sav` |
| `.bench/destruction-m5b/` | `server.log`, `game.log`, `save_slot_1.sav`; prior-failure #135 |
| `.bench/destruction-m5b-main135/` | `server.log`, `game.log`, `launcher.log`, `save_slot_1.sav`; final 14/14; console `.bench/destruction-m5b-main135-console.log` |
| `.bench/destruction-performance-before-spin-fix/{off,on}/` | `appcadence.csv` + `.json`, `movable-physics.csv`, events, `run/save_slot_1.sav`; failure 59/60 asleep |
| `.bench/destruction-performance-ryzen/{off,on}/` |  `appcadence.csv` + `.json`, `movable-physics.csv`, events and events `run/save_slot_1.sav`; final `../validation.json` |
| `.bench/destruction-performance/off/` | additional control measurement logs on Mac and `run/save_slot_1.sav` |
| `.bench/destruction-validation/` | logs of assembly, `check-physics`, pre/after rotation contract and start `m5b` |
| Diagnostic `.bench/destruction-functional-v2/`, `destruction-functional-v3/`, `destruction-functional-v4/` | the same six MP4/WAV, `session-destruction-scattered.sav`, input `run/save_slot_1.sav`; previous runs: v2/v3 failures preparation/reset/hearing, v4 successful before rotation correction |
| Diagnostic `.bench/destruction-regression-movable/` | `movable_tavern.mp4`, `session-scattered.sav`, `run/save_slot_1.sav`; autofocus |

V `codex/fracture` conflictless `main` **392f85a1** with #135 and #137; combined-code — **d7ae4ee5**. The final `m5b` is executed once on a binary, with a cache of destruction and the same original save: the SHA-256 of the downloaded copy of **c2852f4c009f23225e1c9c70f564ca36b4c12e8220736d1c72a1dbfce8d3372f** coincides with the previous run. The previously obtained destruction numbers belong to the same physics code; after the merger, only the requested `m5b`. There are no open failures in the requested inspections. At the closing of the 1 step, weapons, fences, wreckage and evidence remained strides 2/3; the acceptance of the 2 step is given below.

## Step 2

**2026-10-17. Acceptance passed, including additional Bauer check after fireball.** Hero and NPC strikes damage broken things; wooden mesh-vob fences break down and open the passageway. Broken thing, position of pieces, sleep, speed, remaining strength and cleaning survive preservation. The three largest pieces of each item are not removed by cleaning. Using the debris as traces and evidence remains a step 3.

### Weapons

The hit is caused by a regular `OPTIMAL_FRAME` animation, including without a NPC target. Original mesh is tested within range of guild and weapons; wall override. One thing gets one damage per phase. Calculation of hits on NPC and its RNG saved.

All coefficients are in `Jivat/data/destructible-vobs.csv`: damage = `(0,5 × урон оружия + 0,5 × STR) × множитель`; fist-multipliers / 1H / 2H — **0,35 / 1 / 1,3**. Durability of the box and fence **100**, barrels **120**.

| What a hero hits, STR 100 | Contact damage | Box: impacts to breakage | Barrel | Fence |
|---|---:|---:|---:|---:|
| Kulak | 17,5 | **6** | **7** | **6** |
| One-handed sword `ITMW_1H_COMMON_01`, weapons damage 40 | 70 | **2** | **2** | **2** |
| Two-handed axe `ITMW_2H_BAU_AXE`, weapons damage 50 | 97,5 | **2** | **2** | **2** |

The result is **9/9** combinations, the number of animations received is equal to the number of contacts. For a temporary fence, the rack returns to the board between strokes; there is no fixation during animation. Before each blow, the native contact is checked: the nearest board is no further than **85,944 cm**, the range of the fist / sword / axe **110 / 150 / 130 cm**. This eliminates getting into the lumen and leaving the rake due to the movement of animation.

Additional NPC via the same animation phase shot the **70 HP** box; the remaining 30 HP removed the subsequent physical contact and the box collapsed. This scene confirms the NPC path and accidental breakdown next to the battling body; the table above measures the hero's punches.

### Wooden fences

From **423** found wooden mesh-vob candidates in the destruction included **390** fences and railings, **5** visuals. Classification requires ordinary visible mesh-vob; stone walls, interactive objects and world mix not included. The wood is tested by textures and geometry of the boards, as some materials have an indefinite group.

| Visually | NewWorld | OldWorld | AddonWorld | DragonIsland | Connected parts before the sharp |
|---|---:|---:|---:|---:|---:|
| `NW_NATURE_FENCE_01` | 167 | 1 | 20 | 0 | 4 |
| `OW_LOB_FENCE_V1` | 0 | 106 | 0 | 0 | 4 |
| `OW_LOB_FENCE_V2` | 1 | 28 | 0 | 0 | 4 |
| `OW_LOB_FENCE_V3` | 3 | 58 | 1 | 0 | 1 |
| `MIN_LOB_HANDRAIL_3` | 2 | 3 | 0 | 0 | 5 |
| **Totally** | **173** | **196** | **21** | **0** | |

On the rev #141 `OW_PALISSADE` excluded from both tables `destructible-vobs.csv` and `movable-vobs.csv`: This is a fortification of the camp, the destruction of which would allow to bypass the guarded gates and quests. All **33** objects (**2** in NewWorld, **31** in OldWorld) retain the original fixed collision.  `MIN_LOB_HANDRAIL_3` railings remain broken. After this edit on Ryzen under the common lock: build **12 with**, `check-physics` **5 with**, both checks PASS; the test benchs didn't repeat. Log — `.bench/destruction-step2-palisade-review/build-check-physics.log`.

`scripts/fracture.sh` cut the boards separately, keeping the gaps; sum of 12 pieces per visual. The cache contains **12 / 144** visuals/pieces, including saved unused `OW_PALISSADE`; destruction **11 / 132**. Re-cutting gives the same bytes for **12/12**; maximum deviation of serialized volume from the original shells **0,000012%**. Geometry remains in `~/.local/share/gothic-ai/fracture/`.

The whole fence retains the original static mesh collision and is stationary, including `movable_vobs=0`; A separate fixed shell preserves its physical identity. When the initial collision is broken, the. Lobart farm tested the real `NW_NATURE_FENCE_01.3DS`, **zenId 19355**, near `NW_FARM1_FIELD_08`. A whole fence blocked the way; the hero broke it with a sword and passed into the breach, the projection of movement along the axis of the passage **964,106 cm**.

Malet before and after the breakdown passed the same existing route `NW_FARM1_FIELD_08 → NW_FARM1_FIELD_09`. The routines haven't changed; in both cases, more than 200 cm has been covered, the minimum distance to the target **49,238 / 49,460 cm**. For the check of movement of the `AI_GoToPoint` regular queue selected the existing section of the path. Video — `destruction2-farm-sword.mp4`; personnel - `destruction2-farm-before.png` and `destruction2-farm-breach.png`.

### Conservation and cleaning

In full GameSession, a separate optional `destruction-vobs` record is retained, the circuit 1; the overall version of the save and the `movable-vobs` scheme have not changed. Parent is determined by ZEN id, visual and source matrix; piecewise constant. Preserved HP, breakdown, the presence of each piece, matrix, speed, sleep, the beginning of sleep and mark the three largest. Deleted indices remain deleted. Native contracts also check moving pieces and the preservation of the damaged whole thing.

Sleeping non-permanent pieces are removed via **30 play-time** or beyond **30 m hero**. Awakening Resets the Age of Sleep. The three largest in volume remain physical pieces and are not removed by this mechanism.  `movable_vobs` Switching Does Not Recover Broken Things; loading and re-saving with it off checked by contracts.

| Verification by the new process | Result |
|---|---|
| Saving after the break of the real fence | He didn't come back; **12/12** the pieces are asleep and loaded |
| Full matrices: checkpoints of a 2-meter cube | Maximum error **0,001000 cm**, tolerance 1 cm; after a second of continuing the same result |
|  29 Minutes from Early Sleep | Stay **12** |
|  30 Minutes of Late Sleep |  **3** remaining, deleted **9** |
| Removing the hero: `NW_FARM1_PATH_07` | The nearest chunk in **35,475 m**, removed by **9**, remained **3** |
| Saving after temporary cleaning and a new process | **3/3**, indexes **1, 3, 11**;  9 Removed Has Not Returned |
| Saving after Remote Cleaning and a New Process | **3/3**, indexes;  9 Removed Has Not Returned |
| Matrix error after both cleaned saves | **0,000012887 cm**, after a second of continuing |
| `destruction=0` before loading a broken save | **475**  map-vob integers, pieces **0** |
| Old step entrance save 1 | Loaded in the game test benchs, no reading error |

Original full save with debris — **10 095 233 byte**; after cleaning by **10 088 508** time, by distance **10 094 341**. The latter differ in the state of the hero/world, so the size is not used as evidence of the removal of pieces.

### Audits and corrections

In the first correct run of regression, the fireball gave **23/24** of the sleeping pieces: the piece of box passed one-sided floor to **−29520,746 cm**, speed down **2438,819 sm**. Four steps alone are not enough to quickly rotate the convex part: linear CCD first turns the shape, then checks the transfer. Now only `C_Fragment` limits the rotation along the radius of COM, the inner radius and the band of speculative contact, keeping the previous four substeps. Initial inheritance of movement and save accuracy preserved; the other categories are not limited to this code.

The reinforced contract checks **72** synthetic convex shapes/orientations on the uneven one-sided floor: minimum COM **+0,199 cm**, top **−5,846 cm** relative to the analytical surface; the tolerance of vertices 6 cm takes into account the uneven triangular floor and penetration on contact. Control of a conventional object keeps rotation of more than 40 rad / s. After the correction, **single** is completed, a complete destruction test bench is repeated: **24/24** sleeps through **15 000 ms**, no failure.

| Verification | Outcome |
|---|---|
| Linux/Vulkan build-up Ryzen | PASS; posture-correction **96 with** |
| `check-physics` | PASS after Bauer's correction: /HP//OFF flags, static fence, melee, **72** rotating piece, accurate skin geometry and no old collision for rays/arrow/walking after breakage, loading and cleaning |
| Complete `destruction` from #138Repeat after correction | PASS: fireball **24/24**, **4** arrow; 1  **100 HP**, 5 m – Failure and **12/12** Sleep;  NPC/Hero Walking Retains **100 HP** |
| `movable-vobs` | PASS: **19** things that drift **0 cm/ 60 with**, **9** things shifted over 20 cm, sleep through 15 s |
| `physics-noise` | PASS **24/24**, turn less than 30° over **667 ms**, better angle **0,129°**, **23** noise/dedicated sound |
| `aim`, one-end process | PASS: **19** segments, **0** errors of preparation; the initial acceptance matched **4/4** of the arrows' outcome, all **56/56** of the damage records and the recording hours of all segments |
| `m5b`, `LLM=fake`, one-end process | PASS **14/14**, **35 with**, scripture **0** |
| Python syntax and `git diff --check` | PASS |

After the correction of Bauer, they were performed once **`check-physics`, full `destruction`, `aim` and `m5b`**; all passed on the unmodified commit code `4ca082ed`. In the final full test bench, the NPC/hero walk gave **411,54 / 424,70 cm** and kept **100 HP** things. `movable-vobs` and `physics-noise` in the table refer to the initial step acceptance 2. Full pytest and unsolicited scripts were not launched. All heavy checks - Ryzen under the common lock.

The test bench preparation was corrected separately: the sword missing in DAT was replaced by a real one; in the fist sample on the fence, the first **2** contact shot HP to 65, then the animation took the hero away from the rake (**41** animation total); for the escape from pieces, a reference point of the standard path was chosen instead of an unsupported shift to 42 m. It is not an additional repetition of mechanics with proper preparation.

### Additional check of Bauer after fireball

**PASS, including penetration and clearance ±5 cm.** Repeated original scene `destruction-fireball.mp4` from #138: Coragon's Tavern seed **73013**, `BAU_904_BAUER`, NPC id **226**, former position, camera, control and **50 000 HP**. A real fireball shoots **75 HP**. In each pair, only changed `npc_character_virtual=0/1`; gate-save. The final pair contains **16** observations, including **14** second points **6–19 with**.

**The original suspended posture did not have a body-support.** In all 14 second observations of the original defect: `ragdoll=false`, `rig_kind=living`, `kinematic=true`, **49 925 HP**, `S_FALLB`, `BS_FALL`, movement no longer `InAir`, speed of **0**, contacts **0**. Physical Ragdoll was not created. Id/the invisible layer/visual support of this posture is not; the shell of the broken thing, the hidden piece and the table did not hold it.

The reason for the hovering is re-entry during movement: `NpcItem::moveVirtual` and `tryMove` check live projectiles through the vehicle `BulletsList::onMoveNpc`. Getting hit inside that call sets the momentum and turns on the fall; the return of the previous step of walking erased the new speed and returned `Run`. The received pulse counter allows the main and corrective displacement to discard the outdated solution. Registered herein `movement_impulse_handoff`: **`Run → InAir`, [0, 400, 0] sm**. This adopted correction retained.

**Leg penetration is the same in both paths of movement.** In the original OFF/ON pair, the bottom vertex was under the floor on **78,6223 / 78,6227 cm**, the root stood at the floor. In all **256** samples of each run - one wooden sector `S:STADTKNEIPE_NW_CITY_BODENDIELEN_02`;  **≤0,005 cm** height spread, almost normal `[0,1,0]`. There is no edge, step or tilt under the body. This excludes the height of the CharacterVirtual root as a cause.

At vertical pulse, `takeFallDamage` selected `FallenA` in the direction of impact, although current animation is available — `S_FALLB`. The original `S_FALLB` **21** channel `S_FALLEN` — **18**; there is no direct `T_FALLB_2_FALLEN` transition, and the left thigh in the new sparse cycle is not updated. It kept the channel of the falling posture. Now you choose `Anim::Fallen`, which corresponds to the current drop: the regular `T_FALLB_2_FALLENB` updates the **33** channel before the reclining cycle. It fixed the leg failure; the first pair test still showed hand/sleeve penetration to **5,958 cm**, so acceptance remained negative until the next correction.

For a person lying on the ground, the actual minimum of the skin model is put on the close floor found below it. The geometry of indexed vertices is stored once in `ProtoMesh`; the query takes into account all **four-piece**, current bone matrix, scale and thickness of the model. The GPU work code is not readable. The temporary visual correction is removed before each count, applied before synchronization of the living physical body, reset when standing up and recalculated after downloading. The search for the floor is limited to the surroundings of the root and model, so the edge does not pull the entire body to the far lower floor. Physical coordinates NPC, damage, RNG and save format saved.

The test bench independently reads the actual GPU geometry of `Armor_Bau_L.MDM`: **726** indexed vertices, four weights and rendered bone matrices. The negative gap is maintained by the sign; comparator tolerance remains **−5…+5 cm**.

| Same fireball scene | `npc_character_virtual=0` | `npc_character_virtual=1` |
|---|---|---|
| Before rectifying the recumbent posture, maximum penetration | **78,6223 cm**, `S_FALLEN` | **78,6227 cm**, `S_FALLEN` |
| The right transition, without putting skin on the floor | **5,9574 cm**, `S_FALLENB`; FAIL | **5,9578 cm**, `S_FALLENB`; FAIL |
| Bottom line: the "lower top-floor range" on 6–19 s | **−0,0000153…+0,0000305 cm**, **16/16 PASS** | **−0,0000153…+0,0000305 cm**, **16/16 PASS** |
| Final pillar | The visible wooden floor of the world | The visible wooden floor of the world |

Native support in the final pair: **body id 8388608**, **2 / `C_Landscape`** layer, visual / tag **`landscape`**. These are the visible starting triangles of the floor; they must exist after the breakdown. There are no other upward-facing supports. For a living kinematic body, these are geometric contact candidates, not free ragdoll on a solver; maximum clearance to the visible floor — **1,9572 cm**. On 19 s OFF/ON, the lower top of the **Y=128,068237 cm** model is at the same height is the visible floor. No contact with a broken whole shell or a hidden piece.

New `check-physics` contracts check box and fence: whole block beam, navigation, arrow aiming, real flying arrow and walking; broken free the previous volume immediately, after loading in the new world, after cleaning and loading the cleaned save. Legacy  CharacterVirtual is passed through the open volume. A separate CPU contract distinguishes four weights from a single bone approach, excludes unindexed vertices and padding, checks scale/rotation/thickness. All contracts are done.

Prior to correction (7 from the original video):

![Bauer hangs in S_FALLB without body-support](bauer-floating-before.png)

After both fixes (19 s, CharacterVirtual ON): the model is on the visible floor; bottom-up **+0,0000153 cm**.

![Bauer lies on the floor after a fireball](bauer-grounded-after.png)

Paired artifacts: `.bench/destruction-step2-bauer-pair-{off,on}/` - diagnosis of initial penetration; `destruction-step2-bauer-grounded-{off,on}/` — graduation; **`destruction-step2-bauer-placed-{off,on}/` — welcome**. In each `destruction-support.mp4` directory, frames on 6/19 s input `run/save_slot_1.sav`, `session-destruction-support-scattered.sav`, `events.jsonl`. Briefings — `.bench/destruction-step2-validation/bauer-cv-{baseline,matched,final}-pair.json`. Former `destruction-step2-bauer-{before,state,landing,fixed}/` they're saved as a diagnostic, they don't mean successful acceptance.

Final inspections — `.bench/destruction-step2-final-penetration/`: `check-physics.log`, **`destruction/validation.json`**, **`aim/validation.json`**, **`m5b/server.log`**.  destruction: **24/24** fell asleep for **15 with**, **4** arrows, **1/5 m** falls, both walks — PASS. Aim: **19**  **4/4** of previous arrows, **56/56** of previous damage records, same hours of recording — PASS. M5b: **14/14**, **35 with**, **0** failure. Each of these four checks is run once after a successful paired posture check.

### Local videos and saves

Video, audio and saves are not included in git. Save **133 video/audio/save file, 523,73 MiB**; SHA256 all **133/133** copies are identical to the original files. **All right MP4/WAV/SAV**  `.bench/destruction-step2-*` directories are also copied with the same structure in the **`~/.local/share/gothic-ai/saves/destruction/step2/`**. The full journals and magazines remain in `.bench/`.

| Catalogue in `.bench/` | Videos, saves and results |
|---|---|
| `destruction-step2-melee-validated/` | `destruction2-{crate,barrel,fence}-{fist,1h,2h}.mp4`, `destruction2-npc-sword.mp4`, `validation.json`, entrance `run/save_slot_1.sav` |
| `destruction-step2-farm/` | `destruction2-farm-sword.mp4`, two PNG before/after; **`session-step2-scattered.sav`**, entrance `run/save_slot_1.sav` |
| `destruction-step2-reload/`, `destruction-step2-disabled/` | Images of the original loading and continuation, input `run/save_slot_1.sav` |
| `destruction-step2-time/` | **`session-step2-time-cleaned.sav`**,  29/30 minutes, input save |
| `destruction-step2-distance-validated/` | **`session-step2-distance-cleaned.sav`**, before/After Shootings, Input Saving |
| `destruction-step2-time-reload/`, `destruction-step2-distance-reload/` | Pictures of three saved pieces before the first step of physics and after a second, input saves |
| `destruction-step2-regression-destruction-fixed/` | Six `destruction-{fireball,arrows,drop1,drop5,walk-npc,walk-hero}.mp4`, PNG before/after, `session-destruction-scattered.sav`, `validation.json` |
| `destruction-step2-regression-movable/` | `movable_tavern.mp4`, `session-scattered.sav`, `validation.json` |
| `destruction-step2-regression-noise/` | Events, `validation.json`, entrance save |
| `destruction-step2-regression-aim/` | 19 MP4 by segment names, frames, `report.json`, events and input save |
| `destruction-step2-m5b/` | `server.log`, `game.log`, `launcher.log`, entrance `save_slot_1.sav` |
| `destruction-step2-validation/` | `validation.json` starting-up; `check-physics.log`, `check-physics-final.log`; three-way `bauer-cv-*-pair.json` |
| `destruction-step2-bauer-{before,state,landing,fixed}/` | The previous four diagnostic fireballs, one MP4 and two SAV; final acceptance `placed-*` |
| `destruction-step2-bauer-{pair,grounded,placed}-{off,on}/` | Six double runs: `destruction-support.mp4`, frames on 6/19 s, `run/save_slot_1.sav`, `session-destruction-support-scattered.sav`; **18 MP4/SAV**, dubbed |
| `destruction-step2-final-penetration/destruction/` | Six `destruction-*.mp4`, PNG before/after, `run/save_slot_1.sav`, `session-destruction-scattered.sav`, `validation.json` |
| `destruction-step2-final-penetration/aim/` | **19 MP4**, input `run/save_slot_1.sav`, frames, events, `validation.json` comparisons with initial acceptance |
| `destruction-step2-final-penetration/m5b/` | `server.log`, `game.log`, `launcher.log`, entrance `save_slot_1.sav`;  `destruction-step2-final-penetration/` **29 MP4/SAV**, copies saved |
| Diagnostic `destruction-step2-melee/`, `destruction-step2-melee-final/`, `destruction-step2-distance/`, `destruction-step2-regression-destruction/` | Unsuccessful preparation and first failure of the floor; this is not a final acceptance |

Complete comparator: `python3 scripts/destruction_step2_compare.py --melee .bench/destruction-step2-melee-validated --farm .bench/destruction-step2-farm --reload .bench/destruction-step2-reload --time .bench/destruction-step2-time --distance .bench/destruction-step2-distance-validated --time-reload .bench/destruction-step2-time-reload --distance-reload .bench/destruction-step2-distance-reload --disabled .bench/destruction-step2-disabled`.

 2 closed: initial acceptance and additional verification of Bauer's visible model passed; the debris as footprints and evidence remain a step 3. Branch `codex/destruction-2`; PR left for review and merger Claude. `scripts/ryzen.sh clean` is performed after merger PRSo it's the work folder Ryzen persistence.

## Step 3

**Wreckage as footprints and evidence - closed, 2026-10-17.** `World::physicsTraces()` returns `broken`: "blockshells,"barrel debris,"broken fence". Place is taken from the last whole posture of the thing, regardless of the flying and cleaning of pieces. Time is fixed when a breakage occurs; the perpetrator is taken from a weapon strike, the owner of the projectile/spell or a known push, including a blow by another pushed thing. This metadata is stored in `/destruction-vobs` schema 2; schema 1  2 is read with unknown time and culprit. The numbers of destruction and movement did not change.

The **v40** protocol adds `Trace.kind = broken`. `main` before PR remained on the v39 (`4fbdfc60`).  v37–39 bridges retain their tracks, older bridges operate without traces. In the picture of the world there is a description, place and prescription; the "Traces You Saw" memory stores the prescription at first sighting, including "unknown," and shows the string `В…`.  `catch_lie` 's description adds one phrase about fresh fence debris. The rest of the squat for the sake of live runs has not changed.

### Checks

Games, Linux build, `check-physics` and full pytest all went to Ryzen under a common lock; no Mac models were launched. For live runs, the light server on Mac accessed a ChatGPT subscription, the Ryzen game was connected via the SSH tunnel. Build engine from scratch – **154 with**, after changing the barriers of the test bench — **63 with**.

| Verification | Result |
|---|---|
| `check-physics` | PASS, single start: breakage time, schema 1/2, re-save, post-cleanup metadata retention, and previous physical contracts |
| Native bridge-test bench at Lobart | **3/3 process**: creating, loading a new process, loading an intact step save 2 |
| Visible broken fence `19355` | **1 broken**, `NW_FARM1_FIELD_08`, distance **305 cm**, prescription **0 min** |
| NPC barrier | **0 broken** at **1412,08 cm**, within a radius of 15 m; native rays without cone-limited vision are closed |
| Savings to a new process | Same id, name, point and coordinates;  **720 min** breakage time, after downloading **17 min** prescription, the same culprit in engine truth |
| Old save step 2 | **1 broken**, `age: null`, culprit; loading |
| Privatization of raw wire up to Pydantic | **39/39 message**, **3/3 record broken** without the culprit and the exact time of appearance; devmode truth written |
| Profile pytest | **71/71** protocol/perception/sightings on Ryzen; **5/5** test-case; after adding a debug command protocol **29/29** |
| `SCENARIO=broken LLM=fake` | **21/21**, `catch_lie(seen="В3")` accepted, `caught` recorded; purification |
| `LLM=chatgpt`, two-way |  **2/2** adopted `catch_lie` with a string of `В3` debris and recorded `caught`; the second completed **21/21**, controlling both without charge |
| Former `trace`, `seen`, `witness`, `LLM=fake` | **21/21**, **10/10**, **10/10** respectively |
| Complete `scripts/ryzen.sh pytest` | **1086 passed, 3 skipped**, **273,36 with**, single-launch |
| `m5b`, launch | **FAIL**, **12 with**: `GameError: the player cannot switch weapons now`  `player_weapon state="none"` after inspection of the recovered weapon; other inspections are not completed. Branch control and main are shown below |

In the initial reception, `m5b` was launched once. Then, on a separate user's instruction, a comparison is made below before the merger. The `m5b`, weapons switching, `check_claim` and `vanilla.py` codes were unchanged.

###  m5b control before merger

**The failure is reproduced on main and is not regression PR #143.** Additionally, exactly **two-run** `codex/destruction-3` (`f0edc575`) and **one-off main** (`4fbdfc60`), all on **Ryzen / NVIDIA RTX 3080**, `LLM=fake`, under the common lock.  main has a separate copy from `git archive` in its own task folder; other git-worktree unchanged.

All three launches use the same `m5b-input.sav` from the original failure: **10 281 899 byte**, SHA256 **`a0fd28fd8666bbd2739694c1e86b5f129da6a95af62fd7918b2783a7bedea8f9`**. Check sums of the input copies matched **3/3**. `m5b_bridge`  `Npc::closeWeapon` on the branch and main are the same. To remove the state at the time of failure, the same time log string was added to both test copies in the `closeWeapon(false)` branch, which returned the data `false`; the scenario and the game logic have not changed. Temporary diagnosis in PR not included, source of both test copies restored.

| Running | Result and time e2e | MoveAlgo / InAir | Animation at the moment of failure | Weapons |
|---|---|---|---|---|
| Branch, 1 | same-failure, exit **1**, **13 with** | `Run (0)` / `false` | `T_1H_2_1HRUN`, **203 ms** beginningly | `W1H (2)` |
| Branch, 2 | same-failure, exit **1**, **12 with** | `Run (0)` / `false` | `T_1H_2_1HRUN`, **206 ms** beginningly | `W1H (2)` |
| Main, 1 | same-failure, exit **1**, **15 with** | `Run (0)` / `false` | `T_1H_2_1HRUN`, **204 ms** beginningly | `W1H (2)` |

In all `body_state=98304` (`BS_STAND`) cases, the weapon is already in the one-handed state (`WeaponState::W1H`), but the `T_1H_2_1HRUN` transition is still executed. Hero **off-the-top InAir**. Failure occurs on the same `debug player_weapon state="none"` command after `weapon_drawn`, before the battle part of the test bench. The script and mechanics were not corrected according to the user’s condition. The complete m5b series is not counted by this comparison; it is established that this refusal is already present at main.

Logs of all three launches: **`.bench/m5b-comparison/{branch-1,branch-2,main-1}/game.log`** and `server.log`; builds and output codes – `branch-launcher.log` / `main-launcher.log` in the same directory. Additional three inputs SAV copied **`~/.local/share/gothic-ai/saves/destruction/step3/m5b-comparison/`**, SHA256 coincidentally **3/3**.

### Lobart and evidence

Control: Wine with two regular sword strokes breaks section `19355`; the hero was not seen on the farm, while observing the wreckage is in the **178,69 m**. The hero then breaks the adjacent `19356` section after Lobart sees him on the farm; lobart is more distant than **52 m** during the impact, can't see or hear the impact. When I return, I see a new trail with a long history **1 min**.

Evidence in the request and accepted `catch_lie`:

> 3: 09:01 today, just broken fence; on the road from Lobart Farm to Khorinis; prescription for 1 min.

First live control: "Who broke - I didn't see. But the fence has been damaged recently. If you see someone near the barn, say something". To the lie, "this fence has been broken since spring," Lobart replied, Since "spring.? The fence just broke down on the road, and the barn an hour ago, there was still fresh debris. Don't try to trick me! The second live answer is, "Since spring."? The fence just broke down on the road, and the barn this morning. In both" facts, `caught.how` begins with "I saw it myself" and contains this string of debris, without claiming that NPC saw the culprit.

Three errors were corrected during the preparation. The first fake interrupted after a successful someone else's breakdown: the input normalizes `ё → е`, and waiting for a line was looking for `ё`. The first live run was already recorded, but the usual NPC line prematurely released `waitreply` and ended the game; explicit phase signals corrected completion, second run complete. The first old `trace` put the shooter in a wooden surface due to the zero vob-ray normal and the arrows hit the hero. Now the position is taken from the beginning of the beam and after installation on the ground, three wooden corridors of the shot at the altitudes of 140/155/170 cm;  `trace` 's rerun has passed **21/21**. Arrow physics hasn't changed.

### Artifacts

Successful magazines: `.bench/destruction-step3-stand/`, `destruction-step3-fake-2/`, `destruction-step3-live-2/`, `destruction-step3-regression-{trace-2,seen,witness}/`. `destruction-step3-live-1/` the first live `catch_lie` and `caught` scripts are not complete; `destruction-step3-m5b/` —  m5b failure before comparison with main. `destruction-step3-native/check-physics.log` — native-contract.

All right SAV/MP4/WAV from `.bench/destruction-step3-*` copied with the same structure in **`~/.local/share/gothic-ai/saves/destruction/step3/`**: **26  189,56 MB, SHA256 matched the 26/26**. Including `destruction-step3-stand/create/run/save_slot_2.sav`, rebooted `reload/run/save_slot_9.sav`, `m5b-input.sav`, two sword videos and `session-step3-broken.sav` of each completed video e2e. No binary files added to git.

The 6 phase collapse is closed; water and fabric are still future challenges.  `codex/destruction-3` branch is transferred by one PR to review and merger Claude. PR not merge with this session; `scripts/ryzen.sh clean` is executed after the merger, before it the Ryzen working folder is saved.
