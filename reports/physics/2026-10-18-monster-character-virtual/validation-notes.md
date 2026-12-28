# Step 4 - Monsters on CharacterVirtual

18–19 october 2026. Physics phase 5. Quantitative acceptance of 1 part passed.  2 part has **2/6** pairs, 3 part has a pair of steps with corrected physics; **2026-10-19 user watched the paired videos and turned on the default flag** (`monster_character_virtual=1`, shutdown — `=0`).

## How it works now

`[GAME] monster_character_virtual=1` includes Jolt `CharacterVirtual` for live terrestrial NPC non-humans: input closer to 20 m to the hero, output beyond 22 m. `toggle monster_character_virtual`  Marvin switches flag on the move. OFF immediately resets the monster's smoothing and returns to its former path. Hero and NPC flags and numbers saved.

`isDown`,  `canFlyOverWater` flight, swimming, diving, climbing and jumping with FLY remain on track. The fly, the harpy and the demon have both guild water-depth equal 999999; firefly uses fly guild. Contract tests production eligibility, test bench - four real views over land.

The dimensions are taken from the previous MDH collision bbox: wolf r=14,881/H=82,944 see troll r=67,970/H=271,879 cm. Total H is used in general CV; shortened legacy query capsule with ghost padding has H=41,472/135,940 cm. No new forms added. Step from `Gil_Values`: 60/100 cm; slope-limit — 50°. Total budget push and share by mass former: `min(m*g,450 Н)`.

Modules `common/game/movealgo.cpp`, `common/world/objects/npc.cpp`, ini/Marvin in `gothic.*` and `marvin.*`;  Jolt path is saved by `common/physics/`. The vertical root movement of the monster attack is not zeroed out; a brief loss of support to the height of the standard step retains possession of movement at the attack. Teleport, Transition Interactions and Reference Use Common Path CV.


In ground-based CV monsters, the additional step pass is equal to the remaining horizontal animation request, with no minimum pass Jolt **2 cm**. Single ledges within the guild's step retain full lift **60/100 cm**. If the portion of the blocking steep polygonal face above the physical feet is above the guild step plus the contact stock the rise is limited to **12 cm** for the upgrade minus the height already gained by the regular CV update: it is an extended wall/slope, not a single allowed ledge. The restriction decision is retained for the same body/subform pair as long as the blocking contact lasts: approaching the top does not switch the bank to full step. Disappearance of contact and teleportation reset decision. Non-polygonal and unknown forms retain the full step. Up/forward/down sweeps select a safe footing; root coordinates are not cut after collisions. The hero and the people use the old way. Species smoothing retains lag limit **10 cm**; insurance limits the small visible step of **12 cm**, but the high single ledge allows for a larger jump for the lag limit. Details, numerical acceptance and limitations of video of a given point - in part 3.

In a ground CV monster, contact with an impenetrable steep static or kinematic edge when advancing the **less 60%** requested horizontal stroke is considered to be an emphasis. In `MoveAlgo::onMoveFailed`, the normal of the edge itself is transmitted: native cornering and rebound work after lateral displacement CV. Successful ascent to single ledge, running slope, dynamic bodies and separate cut-off NPC excluded from new feature. When the course along the edge is taken faster than **1 m/s**, the body after the native rebound is aligned in the actual course. The next step of animation goes along the accepted movement, without maintaining pressure sideways to the edge;  `BS_HIT` and attacks remain in their direction. The hero and the people use the old rules of movement. People the same contact and share of promotion are available only in the diagnosis of the test bench. Number and measurement of people - in part 4 below.

Prepared commands and tools of the 2: `scripts/monster-character-virtual-videos.sh`, three `monster-character-virtual-{videos,attacks,performance}.bench` booths and analyzer `scripts/monster_character_virtual_videos.py`. **For viewing ready pack and water from the part 2.** In the 3 part, physics is corrected and a pair of a given point is removed; strict video steps not yet accepted: visible earth edge, individual steps are not distinguishable. The rest of the 2 video scenes are not complete. Camera follows monster with identical settings OFF/ON; the metrics show actual starts after stabilization and require active CV in each ground-based ON actor. The default value of the flag remains 0.

## Test setup OFF/ON

Ryzen, RTX 3080,  `gq quick` turn, one game at a time; the same binary, `NEWWORLD.ZEN`, seed 73024, standard pitch 33/34 ms. No `rec` in the script: no video recorded. Both final processes ended with 0, **7/7** segments and **11/11** tolerance checks in each of the three phases.

```sh
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN MOVABLE_VOBS=1 MONSTER_CHARACTER_VIRTUAL=0 JIVAT_BENCH_TAKE=off scripts/bench.sh monster-character-virtual "$PWD/.bench/monster-character-virtual-verified-off"
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN MOVABLE_VOBS=1 MONSTER_CHARACTER_VIRTUAL=1 JIVAT_BENCH_TAKE=on scripts/bench.sh monster-character-virtual "$PWD/.bench/monster-character-virtual-verified-on"
```

Time - a game timer before the first goal is reached. For the chase, the standard attack distance of the wolf +30 cm (290 cm); the hero's goal is behind the chosen obstacle. For the point, 60 cm horizontally and 80 cm height are allowed. Stucking - less than 5 cm horizontal advance for more than a second with an active target, individual episodes are considered. ΔY is the neighboring frame difference module, separately the physical root and the visible root. Fall - InAir/Falling episode with a decrease of more than 100 cm from the last support, including the touchdown frame; swimming and intentional movement of attack are excluded.

| Route | Flag | Got it | Time, ms | Stuck >1 s | Maximum ΔY of root/view, cm | Falls |  CV /swimming footage |
|---|---|---|---:|---:|---:|---:|---:|
| Wolf, the stairs | OFF | yes | 2133 | 0 | 11.348 / 11.348 | 0 | 0 / 0 |
| Wolf, the stairs | ON | yes | 1100 | 0 | 31.767 / 32.021 | 0 | 300 / 0 |
| Wolf, hillside | OFF | yes | 1900 | 0 | 5.691 / 5.691 | 0 | 0 / 0 |
| Wolf, hillside | ON | yes | 2000 | 0 | 5.318 / 5.318 | 0 | 300 / 0 |
| Troll, barrel yard | OFF | yes | 16600 | 4 | 113.126 / 113.126 | 1 | 0 / 0 |
| Troll, barrel yard | ON | yes | 3000 | 0 | 0.353 / 3.291 | 0 | 540 / 0 |
| Wolf, entrance to the water | OFF | yes | 4067 | 0 | 7.743 / 7.743 | 0 | 0 / 180 |
| Wolf, entrance to the water | ON | yes | 4067 | 0 | 8.788 / 8.430 | 0 | 119 / 182 |
| Wolf, out of the water | OFF | yes | 4333 | 0 | 8.567 / 8.567 | 0 | 0 / 25 |
| Wolf, out of the water | ON | yes | 4900 | 0 | 7.412 / 7.412 | 0 | 274 / 25 |

In the damp CSV by 1920 personnel Falling=0 both-regime; InAir=15 only the OFF trolls are. These 15 frames include a barrel descent to 103,348 cm, so the OFF drop counter is equal to 1.

Staircase - `NW_CITY_TO_FARM2_09`: 9 measured ascents, maximum 9,699 cm, local slant score 37,166°. Smooth slope - `BIGCROSS_NAVIGATION_01`, 12,297°, unevenness of 0,796 cm. The troll passes the yard at `VLK_420_CORAGON`, on the way a regular mobile barrel 27,091 kg: its maximum displacement **7,299 cm OFF/ 601,074 cm ON**. Water - `FP_ROAM_FISHERCOAST_01`, measured depth 96,396 cm; wolf has regular 40/70 thresholds and swimming animations. ON at the entrance and exit really transfers the movement to the old way of swimming and back.

### Attacks

| Attack | Range OFF/ON, see | Change of change | Time OFF/ON, MS | First callback OFF/ON, ms | Callback OFF / ON |
|---|---:|---:|---:|---:|---:|
| Wolf attack | 347.765625 / 348.097687 | 0.095% | 733 / 733 | — | 0 / 0 |
| The snatch of a field predator | 278.822052 / 279.222137 | 0.143% | 1067 / 1067 | 633 / 633 | 11 / 11 |

The range and time of both ON attacks are in 10% OFF. The real wolf is used for the wolf `T_FISTATTACKMOVE`. In `GIANT_BUG`, this 2 layer does not contain root 0: the motion of the jerk gives the `S_FISTRUNL` layer 1. Preparation involves a real running layer and causes native `doAttack`; during the measurement, the body is not teleported, the movement and collision callback executes a production code. Maximum ΔY root of OFF/ON attack: wolf **0,808/1,034 cm**, predator **0,518/3,044 cm**; fall 0.

### Flag and exclusions

After route windows, both processes separately include ON for validation and preservation. In each process: 19,5 m – CV is enabled; 21 m after the entrance, remains on; 22,5 m off; return to 21 m - still off; 19,5 m-on. Marvin OFF/ON round-tripped. `Bloodfly`, `Harpie`, `Demon`, `Wisp`  CV: **4/4** in each test is not received over the real sex. Total **11/11** in every process, errors 0.

## Contracts and assembly

`Gothic2Notr`  `check-physics` compiled and executed on Ryzen via `gq`: final output code 0. V `Jivat/tests/physics_contract.cpp`:

- 48 combinations of live /down/flying state, independent hero/human flags and OFF→ON→OFF check the runtime policy used; default OFF checked separately.
- The 15/83 cm wolf and the 68/272 cm troll pass three steps of 48/80 cm up and down within the 60/100 pitch see: **4/4**, maximum stop **0 ms**.
- Slopes of 25° and 49° at the limit 50°: **4/4**. Maximum drift in 10 seconds of rest **0,000129 cm**.
-  1 Kg moved to **243,692/325,538 cm** by wolf/troll; body 122 kg - per **−0,000397/10,260 cm**. Passage through both bodies is prohibited at every step.
- Character Masses 40/600 kg. Two contacts divide **39,2/45,0 Nh** by 100 ms, each remaining in a fraction `m/(m+20)`.  transient CV Restoration does not change the saved foot more than 0,5 cm.

The first execution stopped at an erroneous comparison of the full H with the shortened legacy query height; corrected assertion. Next launch and final launch with flying contract. Debugging of the test bench preparation corrected the selection of the stair faces and the necessary running layer of the attack; the final couple included only properly prepared scenes. The short drop of the OFF troll remains InAir: after the review, the counter takes into account both InAir and the landing frame, and the repeated pair confirmed one OFF drop and zero ON.

 e2e `MONSTER_CHARACTER_VIRTUAL=1 SCENARIO=wolf LLM=fake scripts/ryzen.sh e2e` passed: **12/12**, 0 errors 0. Additional replay removed from queue before game launch; it wasn't a mechanical retest. Total pytest and General Regression Not Started by Brief.

## Save and download from ON

Both processes recorded the usual `session-monster.sav`. Native NPC Archive Recovered with **0 cm** Error Immediately and Two Steps Next. The ON-save of the control pair (`.bench/monster-character-virtual-final-on/session-monster.sav`, before editing only the drop counter) is loaded with a separate process from ON **2/2** wolf, maximum error **0.000000 cm** before the first step and **0.000000 cm** on 133 ms after loading, with a tolerance of 0,5 cm. Both CV re-created after the first step.

Cold boot scenario: first line of `monstercharacter initial`, then `wait 100` and `monstercharacter snapshot loaded`; run through `scripts/bench.sh` with `SAVE` and `MONSTER_CHARACTER_VIRTUAL=1`.

Local Acceptance Data (not in the git): `.bench/monster-character-virtual-verified-off/`, `-verified-on/`, `-final-reload/`: `events.jsonl`, `monster-character-frames.csv`, `session-monster.sav`, `game.log`, `ryzen.log`. Contracts: `.bench/monster-character-virtual-validation/physics-final.log`; e2e: `.bench/monster-character-virtual-wolf-e2e/`.

##  4 step, part of 2 - paired videos

19 october 2026.  **partial: 2/6 pairs to view** result, four scenes missed after two preparations. The pairs of this part were removed before the physical correction of the 3 part and did not reshoot after it. There were no attempts beyond the limit. No confirmed defect in CV production was found in this round; full visual reception of monsters these materials do not cover.

### Comparison conditions and files

Each take is a separate fresh Mac process with one binary, `NEWWORLD.ZEN`, seed **73024**, 12:00, the same set starts and goals. After the **75** Ryzen used Mac; before each local launch, the expectation of no /pytest game and verification is performed `pgrep`. Scripts use regular motion / animation with a disabled schedule only for the actors of the test bench. Production code movement, AI and the default flag did not change.

Camera: `watch id:<монстр>`, `cam follow 350 130 90`, `view clean`; the pack has an average wolf. The ID of the observed actor, distance, height, angle and height of view coincide. The camera moves and turns with the actor: divergence of trajectories OFF/ON can change the visible background. This is a replacement for the original fixed camera to refine the lead.

| Scene to watch | Video OFF left / ON right | OFF sheet over ON, once per second | Duration and size |
|---|---|---|---|
| A flock on a rocky shore | [wolf_pack.mp4](../../../.bench/monster-videos/pairs/wolf_pack.mp4) | [wolf_pack-frames.png](../../../.bench/monster-videos/pairs/wolf_pack-frames.png) | 14 s, 30 FPS, 2560×612; 14 countdown 0–13 s |
| Wolf: Entrance and exit | [wolf_water.mp4](../../../.bench/monster-videos/pairs/wolf_water.mp4) | [wolf_water-frames.png](../../../.bench/monster-videos/pairs/wolf_water-frames.png) | 13 s, 30 FPS, 2560×792; 13 countdown 0–12 s |

MP4, PNG and the original logs are stored locally in `.bench/`, outside git; the lead copies the finished files for display to the user.

The pack has one identical static `0:0:1280:540` cropping applied to both 1280×720 source materials: the wolf observed in the first frame near **158 px**, i.e. **29%** image height (22% before cropping; 26% including the general signature band). The head, paws and earth of the observed wolf are preserved. The water has a large initial side frame without pruning: a wolf near **31%** height. The old water record from above has been removed from `pairs/`. V `pairs/` there are only two left MP4, their sheets and metrics; diagnostic troll transferred to `diagnostic-pairs/`.

Reproduction of pack assembly without play:

```sh
uv run scripts/monster_character_virtual_videos.py compose --off .bench/monster-videos/wolf_pack-off/wolf_pack.mp4 --on .bench/monster-videos/wolf_pack-on/wolf_pack.mp4 --out .bench/monster-videos/pairs/wolf_pack.mp4 --crop 0:0:1280:540
```

### Six Scenes: Results and Numbers

The cells are fine **OFF / ON**. Time - the first fulfillment of the route condition; maximum ΔY - the module of change of the root of the visible model in one game frame 33/34 ms. The maximum number of wolves in the pack is "no data" means that the correct mechanical run of this production has not started.

| №, scene | Got it/catch it up | Time, with | Stuck >1 s | Maximum ΔY model, cm | Falls | Noticeable penetrations by visible footage | Outcome of preparation |
|---|---|---:|---:|---:|---:|---|---|
| 1. Wolf: slope and steps | no data | — | — | — | — | not evaluated | Missed: First there are no supported ends of the chase `_03_C`; then the famous `stairs_up` gave no support for the ends of the chase and the fleeing hero. 2/2 preparation, the mechanics did not start. |
| 2. Three wolves on an uneven stone | yes/Yes, all of them passed ≥3 goals | 1,700 / 2,100 | 0 / 0 all | 7,813 / 8,016 | 0 / 0 | 0 / 0 observed, viewed 420/420 frames of each take | For viewing: in the second preparation, the direction of the bypass is deployed, the hero no longer closes the observed wolf. [Figures](../../../.bench/monster-videos/pairs/wolf_pack-metrics.json). |
| 3. Troll, barrel and box | yes | 4,733 / 6,733 | 1 / 1 | 9,519 / 0,002335 | 0 / 0 | 0 / 0 visible; hidden areas not evaluated, 540/540 frames of each take are viewed | Not receiving: the camera crosses the tower and hides the push; OFF about 1,7–2,1 c, ON about 1,9–3,2 c almost completely, partly to 4,4 c. After two preparations missed. [Diagnostic numbers](../../../.bench/monster-videos/diagnostic-pairs/troll_props-metrics.json). |
| 4. Mole rat at the cliff, running / unwalked | no data | — | — | — | — | not evaluated | Missed: Real local angles at the labels "36°/46°" — **1,672°/14,747°**Both legs are running at the limit 50°. In the second training, `_02` has no final support. 2/2 preparation. |
| 5. The wolf enters the water, swims and comes out | yes/Yes, both segments | entrance 4,067 / 4,067; exit 4,333 / 4,900 | 0 / 0 | 8,567 / 8,430 | 0 / 0 | 0 / 0 observed, viewed 390/390 frames of each finished take | Watch: Re-filmed with camera after wolf. [Figures](../../../.bench/monster-videos/pairs/wolf_water-metrics.json). |
| 6. Predator and fly jerk | no data on the new site | — | — | — | — | not evaluated | Missed: After `clear 3000` and the only distance correction to 500 cm, the predator closes the rock, the fly is not visible. 2/2 the mechanics of the new scene did not start. |

Pack: `FP_ROAM_NW_BIGFARM_LAKE_MONSTER_02_01`, in front of the stage `clear 3000`; ring difference **125,310 cm**, **6/12** supports STONE.  14 with the goal passed **24/24/24** times OFF and **24/23/24** ON; the path of each **33,056/33,068/33,056 m** OFF and **32,797/32,598/32,593 m** ON. ON every wolf has a **420/420** frame CV. The preset starts match; real after 600 ms stabilization differs in **0,471/1,088/0,426 cm**. The main wolf and its paws are visible; the other two places are closed by the hero, the trunk and the main wolf, in ON on the frames of 35–42, the extreme wolf partially comes out on the left. Continuous visibility of the legs of all three is not declared. The bottom gray section of the earth with the camera in places remains outside the zone of wolves.

Water: telemetry covers **16 with**, finished roller - first **13 with**before ON's exit on 12,900 s. Entry/reverse passage by 8 s. In the first segment max ΔY **7,743/8,430 cm**, in reverse **8,567/7,412 cm**; ON CV **119/240** and **214/240** personnel. Swimming on the same path: entry **120/122** frames, exit **25/25**. The initial root is different from the **0,001221 cm**; wet points before turning – on **1,088531 cm** as the result of the input, the dry end goal coincides. Stopping after reaching a wet goal from about 4,1 to 8 with intentional. In the water, the lower legs are hidden, swimming is confirmed by telemetry; the bushes partially cover the wolf near 0,6–1,0 and 11,3–12,8 with the. On 8, the camera turns after the turn; reconstruction off the coast occurs around 12,07 with OFF and 12,83 with ON. These limitations cannot be considered as proven foot visibility or zero penetration in hidden places.

Troll: Two processes complete, but camera is not suitable for reception. The barrel is destroyed in both takes, **3/3** wreckage; displacement **24,042/24,023 m**. OFF box destroyed (**10** debris, **7,342 m**), ON remained intact (**11,303 m**). After destruction, there is no false identity position: recorded `broken`, `last_intact_cm`, `fragment_count`, `end_cm=null`. During the push, the counter gave one episode of stopping >1 c in both regimes. These numbers do not replace the missing suitable angle.

### Attacks, performance and inspections

- Build `cmake --build Jivat/build --target Gothic2Notr`: code **0**; final incremental launch — `ninja: no work to do`. The last `testbench.cpp` compilation and linking also ended with the code 0. [Final magazine](../../../.bench/monster-videos/build-follow-delivery.log).
- Flock: `SCENE=wolf_pack RYZEN_LOCK_WAIT=5 scripts/monster-character-virtual-videos.sh "$PWD/.bench/monster-videos"`: Ryzen **75**, followed by two Mac doubles **0/0**,  **pass** metrics, preparation errors **0/0**. Others were expected to play between the two pytest; pair taken with one binary. `metrics` water is also **pass**, errors **0/0**. The analyzer now rejects an ON-ground actor with zero active CV frames and separately shows real starts, not only given given.
- One `MONSTER_CHARACTER_VIRTUAL=1 SCENARIO=m5b LLM=fake scripts/ryzen.sh e2e` has already been completed: Ryzen **75**, Mac fallback **14/14**, 0 errors, code **0**;  [Gothic.ini](../../../.bench/monster-videos/m5b-on/Gothic.ini) flag **1**, [server-log](../../../.bench/monster-videos/m5b-on/server.log). The preparation was completed, no comparison with `origin/main` was required. After editing only the test bench and editing, the script was not repeated.
- A separate numerical pair of **pre-site** attacks: wolf attack **347,765625/348,093781 cm**, **+0,094%**, **733/733 ms**; predatory **292,707855/293,104614 cm**, **+0,136%**, **1067/1067 ms**, native callbacks **10/10**. Both range changes are smaller 10%. Control fly: **90/90** frames for the entire 3 window with, coordinates and animations matched, CV always OFF. It's a mechanical test, **stage-less 6**. [Comparison of attacks](../../../.bench/monster-videos/attacks-comparison.json).
- Pre-Pair Mac M1 Pro: **20** of Moving Monsters (**7** of Wolves + **7** of Mole rats + **6** of scavengers), **30,036/30,017 with**. All 20 is closer to 20 m in all counts, maximum **15,03/15,36 m**. p95 step **1,7325/1,4113 ms**, Δ **−0,3212 ms** (tolerance +0,5);  FPS **47,244/51,870**, **+9,79%** (admission −5%). [Comparison](../../../.bench/monster-videos/performance-comparison.json). **Measured until the last edit of the test bench**: after it stopped collecting after completing AppCadence and added cleaning of foreign monsters. The lead was specified and the measurement was accepted without repetition.
- `bash -n`, `python3 -m py_compile`, `git diff --check` passed. Installation: same normal speed, signatures, resolution above 1280×480; 14 and 13 frames on second sheets. Total pytest and General Regression Not Started by Brief.

Four suitable paired videos remain until default ON decision. After the two-preparation limit, they were not replaced by random other locations or diagnostic records. `docs/physics.md` lead-up.

##  4 step, part of 3 - steps

19 october 2026. The lead is corrected by **elevation**, not just the view.  `NW_CITY_TO_FARM2_09` ON: root **11,999756 cm**, type **12,000000 cm**, lag **2,501953 cm**,  **2200 ms** vs OFF **2133 ms** (**+3,14%**, tolerance +15%), stuck and fall **0**. Number requirements met; video below is taken, but strict acceptance of the visibility of the steps did not pass. Default remains **0**; `docs/physics.md` lead-up. Fresh `origin/main` infuses conventional merge (`d5099f0f`, base `885500a7`); final take and assembly completed after merge.

### Diagnosis and correction

The 1 part point is played from seed **73024**, 12:00: the test bench profile counted 9 ups called substeps, maximum **9,698730 cm**, local angle **37,166°**. It's a sloping road/earth edge; individual horizontal steps and vertical steps are not visually confirmed. The "staircase" tag of the 1 part is retained for matching numbers and is not proof of architectural steps. Neighbouring source personnel:

| Footage of events | Body and animation | dp.y, cm | ΔY ExtendedUpdate, cm |  WalkStairs lift, cm | ΔY root/view, cm |
|---|---|---:|---:|---:|---:|
| 28 | BS_RUN (3), S_FISTRUNL | 0 | +3,170170 | +18,686770 | 21,856934 / 22,103272 |
| 29 | BS_RUN (3), S_FISTRUNL | 0 | −0,908690 | +32,676020 | 31,767334 / 32,020996 |
| 30 | BS_RUN (3), S_FISTRUNL | 0 | −0,855950 | +18,599600 | 17,743652 / 17,743652 |

It is a successful `WalkStairs` with a **60 cm** wolf pitch, without InAir, BS_HIT or vertical attack request. [Background developments](../../../.bench/monster-stairs/before-on/events.jsonl).

 `57850503` included a policy of `MoveAlgo` only for monsters and limited the rise to a total 12 cm. After checking single ledges, this total limit is removed; current policy is described in the review section below. It retains the minimum additional Jolt **2 cm** pass limit: the controller passes only the remainder of the requested horizontal stroke.  collision sweep is limited to the coordinates, not the finished coordinate Y; the support remains the result of up/forward/down checks. API `moveVirtual` by default, it retains the previous behavior; the hero and the people don't include new politics. Guild step, permissible slope and intentional vertical attack request are not rewritten.

In the first test of new physics, the root was already **11,999756 cm**, but releasing a small residue of smoothing gave the appearance of a new type of nucleus **12,861816 cm**. Only the insurance of the final visible step **12 cm**, then the mandatory lag limit, is added **10 cm**. In the second test, the numerical requirements of the given route are fulfilled. Greater visual debt from `0a9b9f9c` is no longer created.

| Option at a given point | Gotcha | Time, ms | Stuck >1 s | Maximum ΔY of root/view, cm | Maximum backlog, see para | Falls |
|---|---|---:|---:|---:|---:|---:|
| OFF | yes | 2133 | 0 | 11,347900 / 11,347900 | 0 | 0 |
| ON, part 1 | yes | 1100 | 0 | 31,767334 / 32,020996 | — | 0 |
| ON, only view (`0a9b9f9c`, rejected version) | yes | 1100 | 0 | 31,767334 / 11,219971 | 38,868164 | 0 |
| **ON, corrected physics and type insurance** | **yes** | **2200** | **0** | **11,999756 / 12,000000** | **2,501953** | **0** |

[Final metrics OFF/ON](../../../.bench/monster-stairs-physical/paired-metrics2.json), [CSV OFF](../../../.bench/monster-stairs-physical/video2-off/monster-character-frames.csv), [CSV ON](../../../.bench/monster-stairs-physical/video2-on/monster-character-frames.csv). ON uses CV in all **360/360** frames. The set starts and goals coincide; after the controller has been stabilized, the actual initial roots differ in the **1,194550 cm**.

### Couple video

| Video | Staff list | Format |
|---|---|---|
| [wolf_stairs.mp4](../../../.bench/monster-stairs-physical/pairs/wolf_stairs.mp4) | [wolf_stairs-frames.png](../../../.bench/monster-stairs-physical/pairs/wolf_stairs-frames.png) | 12 s, 30 FPS, 2560×612; OFF left, ON right; 12 the second countdown of OFF over ON |

One binary, fresh processes, seed **73024**, 12:00. `watch id:<волк>`, `cam follow 350 100 270`, `view clean 300`; same static **0:100:1280:540** cropping saves the model and surface in the frame; continuous visibility of the legs is not claimed. Wolf of the first frame near **170 px**: **31,5%** image, **27,8%** with the total signature band.

Both takes are equally hidden **leaf-only**, standard `JIVAT_TEXTURES` and 12 transparent PNG. Collisions, earth meddling and trunks preserved. Before the measured Dogon, all **66/66** physical positions and animations of ON matched the numerical run without this texture substitution; after Dogon, the script shoots the movement command and leaves the native animation completion and idle physics. The frame and caption clearly indicate that the foliage is hidden; it's not a change in the physical scene.  **2/2** training used: height 160 cm; then 100 cm and finish the chase command after the measured catch-up. The second is saved in the final pair. The hero and the edge of the ground are still partially covered by the paws; no individual steps visible. Therefore, this is a comparison of a given point, not a video of steps. Third preparations and search for other locations were not carried out. MP4/PNG and raw logs local, out git.

Reproduction of texture preparation and installation:

```sh
uv run scripts/monster_character_virtual_videos.py foliage --out "$PWD/.bench/monster-stairs-physical/no-foliage"
# For both takes monster-character-virtual-stairs:
# JIVAT_TEXTURES="$PWD/.bench/monster-stairs-physical/no-foliage"
uv run scripts/monster_character_virtual_videos.py compose --off .bench/monster-stairs-physical/video2-off/wolf_stairs.mp4 --on .bench/monster-stairs-physical/video2-on/wolf_stairs.mp4 --out .bench/monster-stairs-physical/pairs/wolf_stairs.mp4 --crop 0:100:1280:540 --title 'Wolf chase: NW_CITY_TO_FARM2_09 (foliage hidden equally)'
```

### ON numerical test bench and contract

`monster-character-virtual.bench` completed with the **0** code, without `monster_character_error`; check-up **11/11**. Required lines:

| Route | Time, ms | Stuck >1 s | ΔY root/view, cm | Falls |
|---|---:|---:|---:|---:|
| Slope | 2000 | 0 | 5,318359 / 5,318359 | 0 |
| troll | 3600 | 0 | 0,112259 / 0,101944 | 0 |
| Entrance to the water | 4067 | 0 | 8,788391 / 8,429810 | 0 |
| Out of the water | 4900 | 0 | 7,411621 / 7,411621 | 0 |

The slope and the water repeat the previous numbers. The troll repeats the previous run of the current test bench: **3600 ms**, 0 stops and falls;  3000 ms is not directly compared to 1 because the 2 part has changed the yard and objects. The final insurance type on these lines does not work: their maximums are less than 12 cm.

**Wolf attack checked after correcting preparations:** ON **348,093781 cm**, OFF **347,765625 cm**, **+0,094%** difference, **733/733 ms** time, stuck and fall times 0. The already tested wolf fallout strip is preserved; no new video scene of the predator was prepared. In the left unchanged setting of the predator on `VALLEY_091` route is not completed (`charge_collision_callbacks=0`); this is not part of the acceptance of this narrow step, it was not separately corrected. [Full test bench events](../../../.bench/monster-stairs-physical/numeric-on-1/events.jsonl).

`Gothic2Notr` and `check-physics`: **code 0, Physics contracts passed**. The new contract includes the production Monster Policy (`limitStairAdvance=true`): the wolf capsule **15×83 cm**, step of the **60 cm** Guild, slope **50°**, **12** sub-steps on **10 cm** with **10  20 cm** missteps, **210 sm** move, frames **34/33/33 ms**. Limited policies: **48/67** of personnel, **10/8** attempts of stairs, maximum root rise of **7,972435/7,856568 cm**, maximum **0,687744/1,203857 cm** reduction, maximum **33/33 ms** stop, loss of support maximum **34/0 ms**, finish **(291,962;120;0)/(404,697;120;0) cm**. [Final build after merge and reinforced contract](../../../.bench/monster-stairs-physical/build-merged.log). Control with the previous solver also passed these synthetic ladders (8,464668/7,856498 cm); the original 32 cm is confirmed by the actual route, not by this contract.

Total Limit of Ascent from `57850503` Turned Out to be Single Legacy Regression; below is a review and correction. A high single ledge within the guild's step again allows for rapid physical and visible ascent as permitted by the updated brief. The value of the flag remains experimental **0** until viewed by the user. Full pytest, total regression and performance replay did not start. Local games were launched with the expectation of no /pytest game and verification `pgrep`.

### Review: Single ledges after `57850503`

The fear was confirmed before correction. The new contract has driven five single ledges with real wolf/troll capsules: the previous CV policy passed **5/5**, the total limit of 12 cm — **0/5**. Each limited controller has a **1** stop >1 s; maximum-continuous **8633/8633/8633/8866/8900 ms**. [Original contract](../../../.bench/monster-ledges/contract-before.log).

 `monster-character-virtual-ledges` ’s short game test bench compares real legacy OFF and production ON. One synthetic static grid in live World, 100 m over a verified wolf drop strip;  **600 cm** runoff, top platform **1500 cm**, one vertical face. Preparation checks **3** supports and face of rays. Common `Npc::goToPosition` includes native `S_FISTRUNL` running and MoveAlgo; there is no manual movement in the measurement.  **800 cm** target beyond, **60 cm** horizontal/ **5 cm** height tolerance and mandatory support. Each case window **8000 ms**, seed **73024**, 12:00. Preparation of **1/2**, **0** preparation errors in both initial duplicates.

| Monster, ledge | OFF: success, time to target, MS | ON with total limit 12 cm | OFF/ON Stucks | Falls OFF/ON |
|---|---|---|---:|---:|
| Wolf, 20 cm | yes, 2933 | yes, 2933 | 0 / 0 | 0 / 0 |
| Wolf, 40 cm | yes, 2933 | no for 8000 ms | 0 / 0 | 0 / 1 |
| Wolf, 55 cm | yes, 2933 | no for 8000 ms | 0 / 0 | 0 / 1 |
| Troll, 40 cm | yes, 4600 | yes, 4933 | 0 / 0 | 0 / 0 |
| Troll, 80 cm | yes, 4600 | no for 8000 ms | 0 / 0 | 0 / 0 |

Totally **5/5 OFF vs. 2/5 ON**. Zero stops of the game ON do not mean cross-country: the native movement bypassed the obstacle sideways, and the wolf then walked off the artificial court. In a straight-forward contract, the same lock gave standing. [OFF](../../../.bench/monster-ledges/before-off/events.jsonl), [ON until corrected](../../../.bench/monster-ledges/before-on/events.jsonl).

The first option - to remove the entire vertical budget and leave the passage limit forward - passed the contract of ledges, but returned on a given ladder **31,767334/31,767334 cm**, the dogon **1100 ms**. The source of the established Jolt `mWalkStairsMinStepForward = 0.02f`that is **2 cm**; the previous description of "20 cm" has been corrected. Removing this small minimum does not change the peak by itself. [Number run of the option 1](../../../.bench/monster-ledges/numeric-after-1/events.jsonl).

The latter option retains a full guild pitch for a single facet within its limits. The blocking steep edge above the step plus the contact margin is considered an extended wall/slope and rises gradually with a budget 12 cm. The height is taken from the `GetSupportingFace` of real contact; unknown and non-polygonal forms retain a full step. Sweep-checks still choose the support. This removes the general ban on high ledges. The mechanics of the hero, humans, AI and navigation didn’t change.

`check-physics` the last version is **PASS**, the code **0**. All **5/5** single ledges pass with **0** stuck. With **15×83/68×272 cm** capsules, **60/100 cm** steps, **50°** slope, **210 sm** course, frames **34/33/33 ms**:

| Contract | Time to target, ms | Stuck >1 s | Maximum root uplift, see |
|---|---:|---:|---:|
| Wolf, 20 cm | 1900 | 0 | 13,428658 |
| Wolf, 40 cm | 1900 | 0 | 33,426285 |
| Wolf, 55 cm | 1900 | 0 | 48,424992 |
| Troll, 40 cm | 2234 | 0 | 11,192489 |
| Troll, 80 cm | 2234 | 0 | 41,572941 |

Contract of repeated 10 steps also PASS: pass **10/20 cm**, maximum **8,464668/7,856498 cm** rise, maximum **0/33 ms** standing, without losing support. Large ascent on one high ledge allowed by an updated brief; the view retains the lag ≤10 cm. [Final assembly and contracts](../../../.bench/monster-ledges/build-after-2.log).

Last `monster-character-virtual.bench` ON: **0**, **0** preparation errors, tolerance **11/11**. Predefined **2200 ms** staircase, root/view **11,999756/12,000000 cm**, lag **2,501953 cm**, stuck/falls **0/0**. All **300/300** frames matched the existing video in physical coordinates, visual height and animation;  **0 cm** maximum change, video not reshooted.  **2000 ms** slope, **3600 ms** troll, **4067/4900 ms** water, **348,093781 cm** drop - former numbers, no stuck/fall. The old unprepared production of the predator was left out of this task. [Final common test bench](../../../.bench/monster-ledges/numeric-after-2/events.jsonl).

The final game ON also passed **5/5** as OFF, with **0** new stuck and **0** drops. The set starts, goals, geometry and parameters of all **5/5** productions coincided with the original OFF;  **0** preparation errors, each ON actor used CV **240/240** frames. Maximum lag of the type of each of the five actors — **10,000 cm**.

| Leasing | It's OFF/ON | Time OFF/ON, MS | OFF/ON Stucks | Falls OFF/ON | Maximum ΔY of root/view ON, cm |
|---|---|---:|---:|---:|---:|
| Wolf, 20 cm | yes | 2933 / 2933 | 0 / 0 | 0 / 0 | 16,962891 / 6,962891 |
| Wolf, 40 cm | yes | 2933 / 2933 | 0 / 0 | 0 / 0 | 36,962891 / 26,962891 |
| Wolf, 55 cm | yes | 2933 / 2933 | 0 / 0 | 0 / 0 | 51,962891 / 41,962891 |
| Troll, 40 cm | yes | 4600 / 4933 | 0 / 0 | 0 / 0 | 6,072266 / 6,072266 |
| Troll, 80 cm | yes | 4600 / 5133 | 0 / 0 | 0 / 0 | 28,916992 / 18,916992 |

Troll time grew on **7,24%/11,59%** without getting stuck; for ledges, the brief requires passability and the absence of new stops. Large jumps of the model on single 40/55/80 cm are permissible by clarifying the lead and no longer prohibit the rise. [ON after correction](../../../.bench/monster-ledges/after-on/events.jsonl), [frame-frame CSV](../../../.bench/monster-ledges/after-on/monster-character-frames.csv).

Ryzen put the assembly in line with the assessment of waiting **7200 with**;  `0219131dba69` application cancelled via `gq`, launcher completed **143**. Final checks performed on Mac with no /pytest game pending each launch; the last ON waited for pytest of another session. Fresh main is infused with the usual merge `1dc787b0`. Full pytest, total regression and performance not restarted.

Classification depends on the size of the contact faces: a finely broken steep surface can maintain the previous rapid rise; contact with a high adjacent wall can conservatively limit the rise. Checked listed single ledges, repeated low steps and a given real route; universal guarantee for any triangulation is not declared. Default remains **0**.

###  F1 Review: The Deep Part of the Contact Face

The find is reproduced by this controller. In `testMonsterCharacterVirtualIsolatedLedges` added a sixth case: wolf, ledge **40 cm**, approach **y=0**, the **y=40** platform, the only change vertical surface - the lower edge **−100 cm**. Full height of the boundary **140 cm** misstepped the wolf's foot **60 cm**although the part of the protruding part is equal **40 cm**.

| Politics on the same deep edge | Got it | Time, ms | Stuck >1 s | Maximum standing, ms | Maximum root uplift, see |
|---|---|---:|---:|---:|---:|
| The old one CV, `limitStairAdvance=false` | yes | 1900 | 0 | 0 | 33,426285 |
| Before correction F1, `true` | no | 10000 | 1 | 8633 | 0,000010 |
| After correction F1, `true` | yes | 1900 | 0 | 0 | 33,426285 |

[Reproduction of materials](../../../.bench/monster-buried-ledge/contract-before.log), [final assembly and check-physics](../../../.bench/monster-buried-ledge/build-after-2.log). The contract retains the original five ledges; everything **6/6** pass, all **12** comparative tests are used by real controllers.

Height is now measured over physical feet in the coordinates of the boundary relative to the `oldPosition`: `max(0, high - max(low, 0))`. The underground part does not participate in the selection of the restriction. For an already recognized extended edge, the solution is maintained by **BodyID + SubShapeID** as long as the same blocking contact continues; then removed. Teleportation clears cache, zero refresh contacts saves it. Vector capacity reused.

The first option only with the cut-off of the underground part passed the contract, but at the top of the slope switched the edge to a full step: the root **19,782715 cm**, the type **16,874023 cm**, Dogon **1633 ms**. Keeping the same contact classification removed this regression in the second test; no global limit on single-leg lifting added.

Final `monster-character-virtual.bench` ON – **0** code, **0** preparation errors, security clearance checks **11/11**. Staircase: root/view **11,999756/12,000000 cm**, lag **2,501953 cm**, dogon **2200 ms**, stuck/fall **0/0**.  **300/300** frames of the existing video matched for physical coordinates, visual height and animation, no reshoots.  **2000 ms** slope, **3600 ms** troll, **4067/4900 ms** water, **348,093781 cm** wolf attack - previous results. [Final test bench after F1](../../../.bench/monster-buried-ledge/numeric-after-2/events.jsonl).

Checks performed on Mac after waiting for no game/pytest; the last game waited for another session. Ryzen it is a quiet run with a full window. The default flag is **0**, hero, NPC people, AI and navigation have not changed. Full pytest, total regression and performance were not repeated.

##  4 step, part of 4 - focus and rebound

19.10.2026. **Bottom line: Mechanics accepted by lead, remaining checks completed.** The game code, test benchs and analyzer are saved on **`3050e69b`**. Only this report has been changed. Monster on CV unfolds bypassing native rebound; the behavior of the people and the hero has not changed.

### How the emphasis works and why the threshold is chosen 60%

The old CV criterion required almost no promotion (≤10%). Now only the monster additionally reports the emphasis when promoting **<60%**, if after stair-pass there is contact with an impassable steep static / kinematic edge, the normal of which is against the requested move, and the character is on the support of the main character.  `onMoveFailed` is transmitted by **surface normal borderline**, not the normal residual bias. Cutting off others NPC it maintains its own branch, including callback `BS_HIT`; dynamic bodies are excluded from native motion type. Successful regular step eliminates a new sign. With the remaining rapid sliding, the monster’s body is aligned along the accepted horizontal stroke so that the next step of animation does not continue to press into the edge. Attacks keep their direction.

The 0,60 threshold separates the wall with the measured progress of **0,500000** in the contract from the permitted movement the wall under 45° gives **19/19** blocked with the policy on and **0/19** without it, separately for static and kinematic. On the real slope, the first contact gives **0,157128**: higher than the previous 0,10, but lower than the selected ones 0,60. Normal — **(0,606653; 0,444726; 0,658931)**. Next contact with **0,735072** promotion doesn't become a focus. In the final video, the cool contact lasts **2 frame/ 67 ms**, blocked — **1 frame**; in the first version of the correction of the view was **22 frame/ 734 ms**.

### Chasing the slope and the decision of the lead on speed

Initial regression from the brief: OFF after the stop unfolds approximately from −117° to −45° and passes 90–105 cm for 0,2 s; the former ON travels along the edge in the direction of about −55° over 30–40 cm behind 0,2 s, continuing to look into the escarpment. These initial numbers are provided by the user; A separate run of the original version was not performed here.

Two previously filmed OFF/ON pairs left without reshooting. The final pair corresponds to `3050e69b`: `NEWWORLD.ZEN`, seed **73024**, 12:00, `NW_CITY_TO_FARM2_09`, the same authored start/goal, camera `follow 350 100 270`, `view clean`. The leaves are equally hidden by render-only by 12 texture substitution. Each take – **360 personnel / 12 s / 30 FPS**, preparation errors **0**, `bench.log: done`. Lead reviewed the footage and confirmed that ON is running around on the same trajectory as OFF.

| Indicator | OFF | ON `3050e69b` |
|---|---:|---:|
| Completed bypass corner | 0,668 s, yaw −44,928° | **0,501 s, yaw −45,813°** |
| Turning time difference | — | ** 0,167 before** |
| Dogon | 2133 ms | **2067 ms, −3,09%** |
| Maximum body angle to move when >1 m/s | 0,007° | **7,427°** |
| Corner violations >30° | 0 | **0** |
| Falls/stops >1 s | 0 / 0 | **0 / 0** |
| Maximum ΔY of root/view | 11,347900 / 11,347900 cm | **8,515625 / 8,542969 cm** |

**The criterion "speed of the first 0,2 s after turning ≥80% OFF" is removed by the lead.** He compared different phases of root animation acceleration and did not reflect the result of the chase. Measurement saved for history: OFF **500,717 sm** in 0,668–0,868 c, ON **362,030 sm** in 0,501–0,701 c, ratio **72,30%**. It's no longer a failure of acceptance or a reason to change the accepted mechanics. Average speed of moving frames (>1 m/s) from turn to catch-up — **491,84 / 398,99 sm** (**81,12%**); final turn, dogon, body direction and trajectory viewing accepted by the lead.

The angle of the graph is considered between yaw at the end of the frame and the actual horizontal displacement of adjacent frames at speed >100 sm. The speed of a short window was calculated from linearly interpolated horizontal coordinates at its boundaries; the method is saved as a description of the measurement, without an acceptance threshold.

Prepared local materials outside (git):

- [OFF/ON side by side, 2560×792, 12 s](../../../.bench/monster-bounce/final-videos/pairs/wolf_stairs.mp4).
- [The frame sheet OFF over ON, 0–11 s](../../../.bench/monster-bounce/final-videos/pairs/wolf_stairs-frames.png).
- [OFF CSV](../../../.bench/monster-bounce/final-videos/wolf_stairs-off/monster-character-frames.csv), [ON CSV](../../../.bench/monster-bounce/final-videos/wolf_stairs-on/monster-character-frames.csv), [pair-metrics](../../../.bench/monster-bounce/final-videos/pairs/wolf_stairs-metrics.json).
- First couple: `.bench/monster-bounce/videos/`; final — `.bench/monster-bounce/final-videos/`. Both are created `scripts/monster-character-virtual-videos.sh`, `SCENE=wolf_stairs`. The third production was not performed.

### Checks on current mechanics

`Gothic2Notr`  `check-physics` has previously passed **2/2**, both codes **0**, `Physics contracts passed`; second launch after last mechanical change. [Last contract](../../../.bench/monster-bounce/physics-check-2.log). Static/kinematic  45° walls get the correct normal and blocked only when the policy is turned on; running-side **49°** stride;  **1,000000 kg** dynamic box pushed on **253,750946 cm**, without new emphasis; the neighboring NPC keeps its branch. Contract of ledges – **6/6**, false steep bounces **0**; short 10-cm steps - without new stops. Before the final runs, the assembly confirmed **`ninja: no work to do`**, the code `3050e69b` did not change.

All the following game test benchs are executed in Mac after the **75** queue code Ryzen. To try `wolf` used same SSH-launcher common worktree lock and `gq`; in its temporary copy, the wait for the build queue is limited to the same **120 with** (without changing the repository files). On Mac, the /pytest game was not expected to be played and checked before each process `pgrep`. All models e2e — **fake**; live models and full pytest did not start.

#### Numerical `monster-character-virtual.bench` ON

Final launch: **0**, **7/7** route code, **11/11** security clearance checks, preparation errors **0**. In all the drop and stop routes >1 s **0**.

| Route | Success, time | ΔY root/view, cm | Additional output |
|---|---|---:|---|
| Wolf, escarpment | yes, **2067 ms** | **8,515625 / 8,542969** | both maxima ≤12 cm |
| Wolf, running slope | yeah, 2000 ms | 5,318359 / 5,318359 | — |
| Troll, barrel | yeah, 3600 ms | 0,112259 / 0,101944 | barrel **+2002,602 cm** |
| Entrance to the water | yeah, 4067 ms | 8,788391 / 8,429810 | regularage |
| Out of the water | yeah, 4900 ms | 7,411621 / 7,411621 | exit confirmed |
| Wolf attack | yeah, 733 ms | 1,033691 / 0,908203 | 348,093781 cm |
| Predator's jerk | yeah, 1067 ms | 3,043945 / 3,043945 | 279,226044 cm, **11 callback** |

[Final events](../../../.bench/monster-bounce/final-validation/numeric-on/events.jsonl), [time-lapse](../../../.bench/monster-bounce/final-validation/numeric-on/monster-character-frames.csv). Predator uses proven open drop strip: the former short `VALLEY_091` pad could stop him from being a hero. Entering the attack - the former `S_FISTRUNL` + native `doAttack`, without manual movement.

#### Playing ledges OFF/ON

Both processes ended with code **0**, **6/6** causes of each error, errors of preparation **0**, falls and stops >1 s **0**. He takes all the edges that OFF takes. High single ledges retain the permitted full step of the guild; the 12 limit refers to the slope, not to them.

| Leasing | OFF: Success, time | ON: Success, time |
|---|---:|---:|
| Wolf, 20 cm | yeah, 2933 ms | yeah, 2933 ms |
| Wolf, 40 cm | yeah, 2933 ms | yeah, 2933 ms |
| Wolf, 55 cm | yeah, 2933 ms | yeah, 2933 ms |
| Troll, 40 cm | yeah, 4600 ms | yeah, 4933 ms |
| Troll, 80 cm | yeah, 4600 ms | yeah, 5133 ms |
| Wolf, 40 cm, lower face −100 cm | yeah, 2933 ms | yeah, 2933 ms |

[OFF](../../../.bench/monster-bounce/final-validation/ledges-off/events.jsonl), [ON](../../../.bench/monster-bounce/final-validation/ledges-on/events.jsonl).

#### Couple attacks OFF/ON

`monster-character-virtual-attacks`  **0** ended in both processes, **2/2** attacks were successful, and preparation errors were successful **0**. Compare the same individual performances OFF/ON; their preparation phase differs from attacks in the long numerical test bench above.

| Attack | Range OFF/ON, see | Change of change | Duration of OFF/ON | Callback OFF / ON |
|---|---:|---:|---:|---:|
| Wolf attack | 347,761719 / 348,093781 | **+0,0955%** | **733 / 733 ms, 0%** | — |
| Predator's jerk | 292,707855 / 293,112427 | **+0,1382%** | **1067 / 1067 ms, 0%** | **10 / 10** |

Both ranges and durations fit into **±10% OFF**, callback jerk works. [OFF](../../../.bench/monster-bounce/final-validation/attacks-off/events.jsonl), [ON](../../../.bench/monster-bounce/final-validation/attacks-on/events.jsonl).

#### E2E `wolf`

Final `MONSTER_CHARACTER_VIRTUAL=1 SCENARIO=wolf LLM=fake scripts/e2e.sh` — **12/12**, **0 failed**, code **0**. [Screenplay Log](../../../.bench/monster-bounce/final-validation/wolf-mac-final/server.log), [launcher](../../../.bench/monster-bounce/final-validation/wolf-mac-final-run.log).

Before him, one early local process is stopped by its launcher on **4/12** checks, the **143** code, when a simultaneous start of another session game is detected. This is a stop because of competition for Mac, without mechanical failure. In the final launch, temporary `GAME_BIN`-wrapper re-executing `pgrep` directly `exec` same-binary; play-off didn't stop. The final script went without a second game Mac. Final SIGTERM of gameplay in the log - full-time cleanup after successful script completion.

### People are just freezing

`npc-character-virtual.bench` ON: **4/4** routes successful, `npc_character_error` **0** errors, **0** stops, code **0**. The launch from the new `NEWWORLD.ZEN` used the same binary and an additional `-nointro` to keep the introductory video from hitting the routes. The code of movement of the people, the hero, their flags and the rules of collisions did not change.

Slip is only considered in the observed active CV frame of a ground moving person outside the interaction  opposing steep contact with a static/kinematic edge after stair-pass, advance **<0,60**, actual horizontal stroke **>0,1 cm**. A successful step, running slope, dynamic body or NPC alone do not give such a steep contact. A completely stationary stop is not considered a slip. Episode - Consecutive suitable footage; duration – the sum of dt of unique physical moves. Repeated idle data does not increase time.

| Route | Footage of the test bench | CV-staff | Unique footage of the requested movement | Slipshots <60% | Episodes | Sum/max episode, MS | No diagnostics |
|---|---:|---:|---:|---:|---:|---:|---:|
| stairs | 180 | 180 | 22 | **0** | **0** | **0 / 0** | 0 |
| doorway | 180 | 180 | 35 | **0** | **0** | **0 / 0** | 0 |
| tavern | 180 | 180 | 32 | **0** | **0** | **0 / 0** | 0 |
| seat | 330 | 130 | 12 | **0** | **0** | **0 / 0** | 0 |
| **Totally** | **870** | **670** | **101** | **0** | **0** | **0 / 0** | **0** |

Observed time with active CV — **22,333 with**, unique frames of requested motion — **3,368 with**. All right **670** observed CV-frames have valid diagnostics. When sitting **200** frames are not used CV; one internal motion number on the transition to interaction is not represented by a separate active CV frame. The table refers to the frames of the test bench, not to every internal call of the movement.

In `tavern`, the only steep contact on the move had a **0,82139** advance above the threshold. Two shots of **0,48256 / 0,51975** promotion didn't have a cool contact. Therefore, the coincidence of all conditions **0**. `npc_character_virtual_compare.py --steep-sliding` finished with code **0**, `pass=true`;  CSV independent analysis confirmed counters. [CSV](../../../.bench/monster-bounce/final-validation/humans-on/npc-character-frames.csv), [events](../../../.bench/monster-bounce/final-validation/humans-on/events.jsonl), [analyzer](../../../.bench/monster-bounce/final-validation/humans-sliding.json).

**Conclusion:** there are no grounds for people to include a new sign on these four routes: no suitable episodes were found. Motion sample is short (**3,368 with**) and does not prove no problem in other scenes. In this PR, people are left with only a diagnosis, their behavior is preserved.

All five remaining items were completed without changing the accepted mechanics. Total pytest and General Regression Not Started by Brief.

## Plan and log

- 18.10.2026 — part of 1 completed: opt-in flag, total CV for land monsters, contracts, number pair and cold save. Project map and feature registry updated.
- The next task of the user is paired videos and viewing; default remains 0. `docs/physics.md` lead-up.

- 19.10.2026 — after clarifying the lead, the camera is transferred to a monster, the search for places is replaced by known points. A pack and retaken water were left for viewing (2/6); troll excluded from reception on frames, the other three scenes missed after two preparations. Preliminary measurement of Mac accepted without repeat, default remains 0.

- 19.10.2026 — part of 3: source of jump 32 cm localized in WalkStairs; species restriction gives 11,220 cm at constant coordinates and chase time. Final assembly and check-physics passed. The work is partially saved by the time limit: the video is closed with foliage, the BS_HIT check and the rest of the numerical test bench are not completed. Default remains 0.

- 19.10.2026 — according to the new review, the physical lift of monsters is limited to the stroke / slope / one step and 12 cm, the excess minimum pass Jolt (2 cm). Dogon 2200 ms, root/view ≤12 cm, lag 2,502 cm;  +0,094% drop, 10 cm PASS. A new pair without overlapping foliage was removed, but after 2/2 preparations, individual steps and all paws are not readable; video reception remains incomplete. Default 0.

- 19.10.2026 —  57850503 review: total 12 cm limit confirmed ledge regression (OFF 5/5, ON 2/5). Corrected policy on the height of the contact face: final ON 5/5, stuck/fall 0, ladder 12 cm and 2200 ms. check-physics PASS; no video was re-shooted, 300 frames matched. Default 0.

- 19.10.2026 — F1: the deep edge of −100…+40 cm no longer blocks the wolf in 60 cm.  6/6 PASS, WOLF40 contract for 1900 ms; maintaining contact classification holds the ladder at 12 cm and 2200 ms. Default 0.

- 19.10.2026 — the user watched the pairs "flock", "water" and "chasing ledges" and enabled `monster_character_virtual` by default.

- 19.10.2026 — part of 4: new CV monster stop and normal facets return native rebound; body-direction. Contract PASS 2/2. Lead took the mechanics of `3050e69b` and removed the speed criterion of the first 0,2 s: he compared the phases of overclocking animations. Final checks: numerical ON 7/7 and 11/11 tolerance  OFF/ON 6/6 game benches, +0,0955%/+0,1382% range and 0% time attacks, callback 10/10, e2e wolf 12/12.  0 people have 670 CV episodes, there is no reason to change their behavior in this sample. The mechanics and behavior of people have not changed; supplement.
