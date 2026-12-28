# Motion keys for NPC — 2026-10-16

**✅  3 stage completed for test bench.** The performer is tested with the hero through a real `PlayerControl` and NPC-man in `npc_character_virtual=0/1`: the same movement, jump, climb, look and return of the AI. After the review, a fresh set of checks was performed. The key mechanics were not changed: measurements and sample preparation were added.

Two limitations apply to physics when CV is turned on: passive drift on a zero-input slope and entering a no-floor area with a certain combination of strife and jump. Both are reproduced by the hero through `PlayerControl`. CharacterVirtual and his default settings have not changed; the decision to enable CV for NPC remains with the user.

## Design

[`NpcKeys::applyKeys`](../../../Jivat/common/game/npckeys.cpp) accepts `Npc`, `KeyState`, `dt`, does not access the register of the test bench and does not own the body. Digital input: axle sign forward/back, sideways, turn; step/run, jump, climb, yaw/pitch head.  strafe/turn positive to the right, head yaw to the left, pitch up. Head's limited yaw ±65°, pitch −35…30°.

Order coincides with hero: existing `MoveAlgo::tick`, then movement/animation choice. Used `Move`, `MoveBack`, `MoveL/R`, rotation, `Jump`, `tryJump`, `startClimb`, `setWalkMode`. At the time of the step, the limitation of the native target `go2` is suspended, then the target is restored. Existing NPC reactions to collision remain in place `MoveAlgo`. `PlayerControl` unchanged.

The test bench holds input to the next command or TTL in game milliseconds. The early hook immediately after `archAi.tick` replaces the residue of the native tick with only the switched on NPC. By TTL, fields are zeroed and layers of walking / running are removed; air layers and fall are completed normally. `off` restores walk mode and native AI without clearing its queue and target.  NPC Destructor Deletes Registry Record. Future `BodyController` could trigger `applyKeys` directly.

Relative gaze passes through `Gaze` and the real head bone. The eye didn't change. The commands and measurements are in separate [`NpcKeysBench`](../../../Jivat/common/game/npckeysbench.cpp); inserts in `npc.cpp`/`testbench.cpp` are minimal. Bridge protocol, server, body/arbitrator files, PlayerControl and physics didn't change. Live people checked; down/ragdoll and the spells weren't tested here. When the interception is enabled, such states pass the remainder of the native tick to `off`.

## Conditions and data

Ryzen 3950X, Linux, Jolt, `gothic-body-runner --mode lockstep`, step 33/34 ms, NEWWORLD, `save_slot_1.sav`, seed `73013`. Both `character_virtual` and `npc_character_virtual` flags were exhibited in 0 or 1 in the new process; real CV activity confirmed by track. Absolute exits are just `~/gothic-ai/nav-keys/`. Total `body-simulation.lock` was released between packs with a 55 limit. Full pytest/e2e, models, bridge, graphics and video did not run.

[Results JSON](results/) stored in the repository. Raw JSONL, scripts and bench.log (6,42 MiB) are stored only on the computer Ryzen: `~/gothic-ai/nav-keys/raw.tar.gz`.  `mode-0/…` and `mode-1/…` archive catalogues contain fresh post-review checks. `south-control/…` — the original approach from the other side of geometry. `native-resume/…`, `before-stop-fix/…`  `preparation/unequal-clips` – Historical control records of the previous run. Results with these prefixes are not included in the final matrix.

First, repeat TTL and comparison with the hero, then climb/jump/parity/head/stress. After them, only the preparation of `void` samples was changed, without changing the performer; these samples were performed separately. All saved logs re-disassembled by the final analyzer. Its `limitation` keeps physical impairment separate from keyboard success; `observed` it means a diagnostic test, not a success of the route.

## Checks 1–6

| № | Verification | `npc_character_virtual=0` | `npc_character_virtual=1` |
|---|---|---|---|
| 1 | The same sequence of the hero and NPC | ✅ Error of the vector 0 cm, angle 0° | ✅ 0 cm, 0° |
| 2 | Low interference, jump with TTL 100 ms in the air | ✅ Target through 1533 ms; 6 post-jump shots TTL | ✅ Same thing |
| 2 | Leasing `NW_CITY_DITCH_07` | ✅ Hero and NPC climbed in; target through 1300 ms | ✅ Same thing |
| 3 | TTL let-off | ✅ Physical movement after 0 cm | ✅  CV query and input are zeroed; the drift coincides with the hero, the physical limitation of CV is lower |
| 3 | `off`: continuation highway | ✅ The native move continued | ✅ The native move continued |
| 4 | Head ±60°, stroke, actual rays | ✅ No change, eye ±59,845° | ✅ Same thing |
| 5 |  1–3 checks in two types of walking | ✅ | ✅ With confirmed general drift CV |
| 6 | 10 NPC × 60 s, random keys, TTL 100 ms | ✅ Process without falls/hangs, support is not lost | ✅ The execution/process is sustainable; physical fall6 discovered and reproduced by the hero |

### 1. Like a player

`NW_FARM1_PATH_01`: start `[13881.523, 1672.283, −15549.843]` cm, direction +Z.  92 points of support of two lanes of the route; height of the terrain 1626,335…1702,518 cm. Slow plot of farm, no contacts on the route. The hero and `BDT_1003_BANDIT_M` pass it sequentially from the same positions and orientations.

| Team team | Time |  = NPC Hero, Mode 0 |  = NPC Hero, Mode 1 | Same clips |
|---|---:|---:|---:|---|
| Step forward | 3 s | 428,434 cm | 421,653 cm | `S_WALKL` |
| Sideways right | 2 s | 128,089 cm | 133,793 cm | `T_WALKWSTRAFER` |
| Turn right | 1 s | −90,000° | −90,000° | `S_WALK` + `T_WALKTURNR` |
| Back up | 2 s | 334,375 cm | 325,698 cm | `T_JUMPB` |
| Let's go | 3 s | 853,211 cm | 850,545 cm | `S_RUNL` |

Error of each vector, full vector after release and final angle - **0** exactly journal. The test bench only shoots from its created thug `Humans_Relaxed.mds`, if the hero does not have it, and requires equality of walk/run/strafe clips. Otherwise, the author’s relaxed-walk of the bandit is slower: the first preparation gave the difference 42,35%. The artist does not change the styles of the real NPC.

### 2. Jumping and climbing

Jump: `NW_CITY_BALTRAM`, start `[9021.601, 270.011, 4333.573]`, direction `[−0.5, 0, 0.8660254]`, target `[8783.018, 270.022, 4746.812]` cm. Interference about 56 cm, before it supported run 200 cm. Running 700 ms → forward + jump 300 ms with **TTL 100 ms** → 2500 ms. In both modes, the hero and NPC cross-goal **1533 ms**rise **76,444 cm**, observed `T_RUNL_2_JUMP` and `S_JUMP`.  NPC has **6 staff** on the ongoing jump with the TTL keys already released.

Climbing: `NW_CITY_DITCH_07`, initial start `[11807.371, 140.320, 5236.131]`, direction `[0.9659258, 0, 0.2588190]`, edge `[11841.179, 183.240, 5245.190]`, target `[11976.931, 255.759, 5281.564]` cm. `tryJump` prepare `JumpUpLow`, `noClimb=false`. In both modes, the hero and NPC on 5 frames `T_STAND_2_JUMPUPLOW`, 8 `S_JUMPUPLOW`, 11 `T_JUMPUPLOW_2_STAND`; target crossed **1300 ms**. The actual starting and finishing positions are the same as the hero and NPC.

CV adjusts both models to `[11810.214, 137.083, 5225.263]` before launch: total shift around 11 cm. The analyzer compares the measured XYZ start ( **0 cm** error) and limits the correction relative to the starting point 30 cm. The remaining requirements for the real animations, height and cross-target are retained. Found supported parking solved the previous cliff of preparation.

### 3. TTL: physical body, pattern and general drift CV

Each frame is recorded separately:

- `physical_root_cm` — independent `NpcItem::position()` through read-only `NpcKeys::physicalPosition`;
- `npc_root_cm` — `Npc::position()`;
- `visual_root_cm` — `Npc::characterVisualPosition()`;
- native/accepted  CV position, its requested offset, normal, support speed and contacts.

The catch-up hypothesis **not confirmed**. The old `root_cm` was already a game position, and the common code smoothes out only Y for 100 ms with the 10 cm ([physics](../../../docs/physics.md#stage-5-movement)). After TTL with CV=1 all three measured positions are the same, the maximum distance of the model from the physical root — **0 cm**. The physical body itself moves.

| Measurement | CV=0 | CV=1 |
|---|---:|---:|
| The release of fields relative TTL | 0 ms | 0 ms |
| Maximum physical displacement of XZ after the first frame expires | 0 cm | 9,334 cm |
| Requested CV offset after expiration | CV not used | `[0,0,0]` full-shot |
| Drift NPC in the 1,2–2,2 window with | 0 cm | 4,514063075467 cm |
| Hero, same window after the usual release through `PlayerControl` | 0 cm | 4,514063075468 cm |
| A separate peace from one point, 3 s: hero / NPC | 0 / 0 cm | 13,829523064 / 13,829523064 cm |
| Error of 3D vector of individual rest | 0 cm | 0 cm |

In the additional rest sample before the measurement there was no movement. All four XYZ pairs matched 0/1/2/3 points with; both CV are active in all frames, root motion and all CV query variants are zero, the support does not move. On the flat surface, the normal level is measured `[0.120387, 0.990205, −0.070713]`; body moves downwards. Total CV each step adds gravity and allows contacts even at zero input. It is a passive controller contact drift, no remaining key, and no visual smoothing.

In the early part of natural let go, the hero still completes the uninterrupted transition of the beginning of the run; deadman-TTL NPC removes the walking layers immediately. Therefore, the full early paths were not equated. Later, the 1,2–2,2 c window was predefined, and independent experience without previous running eliminates this difference in animated transitions.

The physical criterion "is within the limits 1 " sm CV=1 remains **false** in JSON, `status=limitation`. Keyboard check has `keys_check_passed=true` only after proven pair comparison. CV and the perpetrator was not corrected after that. The 4,5 cm drift between late countdowns is thus explained by the same measured behavior of the hero.

After `off` fixture continues to save native `AI_GoToPoint`: progress **496,235/503,481 cm** in modes 0/1. Separate control with real `NONE_100_XARDAS`, without `keys setup`, is retained from the previous run: its original `[29467.344, 5198.254, −15396.023]` objective has not changed; after `off` for 3,1, he approached her on the **312,526/313,274 cm**, `S_WALKL`. The queue and routine were not replaced.

### 4. Head and eye

| Measurement | Mode 0 | Mode 1 |
|---|---:|---:|
| The progress of 3 with each yaw 0/−60/+60 | 401,993 cm | 394,905 cm |
| Changing body direction | 0° | 0° |
| Error of the course vector relative to yaw 0 | 0% | 0% |
| Turning the eye and the actual beam | −59,845° / +59,845° | −59,845° / +59,845° |
| Beams in fresh image | 500 | 500 |

`animated_head=true`. A single beam index is compared, not just the orientation in metadata. Pitch +20° also served in Xardas's control scenario, there is no separate threshold comparison of pitch here.

### 6. A few NPC, order and price tick

Market around `[7366.622, 270.110, −5655.811]` cm. Ten people get random axes, gait, head and rare jump/climb. The 50 ms requested at the 33/34 ms step are converted to 66/67 ms – **15 command/s NPC**, TTL 100 ms.

| Metric of fresh 60-second run | Mode 0 | Mode 1 |
|---|---:|---:|
| Executor's commands/tics | 9000 / 18000 | 9000 / 18000 |
| Average price of tick | 8,360 µs | 28,359 µs |
| Maximum | 2,183 ms | 13,466 ms |
| Fall/Hang process, nonnumerical coordinates | 0 | 0 |
| NPC physically-failed | 0 | 1, №6 |
| Ticks already seeing a revamped neighbor | 16200/18000 (90%) | 16200/18000 (90%) |
| Almost motionless footage when requesting movement | 1952/16026 (12,18%) | 1218/16026 (7,60%) |
| Close neighbor observations | 3080 | 3220 |
| Minimum distance of roots | 20,337 cm | 19,662 cm |

The timer includes `applyKeys` along with `MoveAlgo` and physics. Bypassing neighbors, JSON and support beams are outside the timer; detailed CV diagnostics on the market disabled. All ten moved. The order is really consistent: apart from the first, participants can see the neighbor’s action already begun. There was no general stop walking from this. Downtime footage includes contacts, reversals and animation transitions; causal proportion of the order without a synchronous control mode, this run does not determine.

The analyzer now stores foothold hits/mistakes, gender absence episodes, and physical care below the last ground support. A normal jump through the lumen is not considered a failure just because of a miss of the beam. Negative `root−surface` is also retained as a diagnostic: root can drop at jump start, and a beam from `root+50` can hit the top of the subject. Deep failure requires loss of support and going down more than 100 cm. This is a underworld test, not proof of the absence of every brief penetration.

In 0 mode, all ten **0 foot-slip**. Primary CV=1 no6 — **254 floorless**, one continuing failure, the ultimate Y=**−26335 cm**. First loss of support `[6738.959, 275.877, −6073.331]`; the body then passes by the recorded `[6754.364, 262.485, −6115.714]`. Already at the first loss of the floor, `T_RUNL_2_JUMP`, CV is not active: airborne movement is common, so one stress alone did not prove a defect CV.

## Find for a physics session: an empty foothold beyond the collision boundary

A grid of 81 vertical beam through 50 cm squared ±200 cm around `[6754,262,−6115]` gives **47 slamming and 34 miss** in both modes. There's no floor at the target point. This is a real break of the available support in collision geometry; the intention of the level device was not established.

Direct approaches from the south and north, then a simple running jump failed the bodies: the collision boundary did not let them into the desired area. From the north, WALK fits 47–57 cm, a simple jump on 52–62 cm. These are negative controls, not proof of security CV.

For the working sample, a supported idle start No. 6 was taken immediately before the initial jump: **`[6718.370605,270.145355,−6029.716797]`, yaw −89,73°**. Isa seed 73013 team-building NPC №6 numbered **767–820**: same strifes, turns, gait, jump and head with TTL 100 ms. After training, the hero through real `PlayerControl` and NPC receive one sequence on 15 Hz. There's no teleportation to the void. Initial XYZ Measured Match Between Hero and NPC, Error **0 cm**.

| Same start and team sample | Hero, CV=0 | NPC, CV=0 | Hero, CV=1 | NPC, CV=1 |
|---|---:|---:|---:|---:|
| Loss of sex/physical failure | No | No | **Yes** | **Yes** |
| Unsupported footage | 0 | 0 | 133 | 120 |
| Minimum XZ distance to `[6754,−6115]` | 92,427 cm | 87,278 cm | 25,546 cm | 44,886 cm |
| The ultimate physical Y | 269,981 cm | 298,462 cm | **−5106,703 cm** | **−4053,256 cm** |

Hero and NPC go through different trajectories at contacts; we do not declare full parity of this complex trajectory. NPC does not enter the randomly selected 40-cm circle around the reference point, which is honestly reflected `reached_recorded_gap_within_40cm=false`; he is in the same area without a sex. The result of the pair test is the same type of outcome for the hero and NPC: the previous movement does not fall, with CV turned on, both can fall over the collision boundary and fail. Before the jump, CV really worked; the subsequent fall leads to a common air code.

This is a reproducible finding for physics: compare the availability of this region at legacy/CV, the contacts before the breakaway and the lack of support inside. The possible role of the former cliff guard WALK is explained by code, but is not considered the only proven reason: simple WALK samples here held in both modes. CharacterVirtual, geometry of the world and default settings in this task were not corrected.

## Assemblies, repetitions and remaining

The final `Gothic2Notr` and `gothic-body-runner` are assembled on Ryzen, RelWithDebInfo/Ninja, under a common lock. The source after the last scene is also compiled into Mac with `--parallel 2`. Mac it was used only for compilation.  pytest and e2e did not start on the mission.

Commands: [`scripts/bench/README.md`](../../../scripts/bench/README.md#npc-movement-keys-cpu-runner). Example of a short case:

```bash
python3 reports/navigation/2026-10-16-keys/run.py \
  --runner "$HOME/gothic-ai/nav-keys/build/jivat/gothic-body-runner" \
  --assets "$HOME/gothic-ai/game" \
  --save "$HOME/gothic-ai/nav-keys/save_slot_1.sav" \
  --output "$HOME/gothic-ai/nav-keys/runs/repeat" \
  --mode all --case void-replay --timeout 55
```

Cases: `parity`, `jump`, `climb`, `ttl`, `ttl-compare`, `head`, `stress`, `void`, `void-jump`, `void-replay`. The script takes a common lock separately for each process.  **3** means a physical limitation, **0** means no such limitations, not the absolute success of any diagnostic route. To test TTL against a paired proof, first perform `ttl-compare`, then reanalyze `ttl` in the same output directory. Raw scripts in the archive allow you to repeat a fixed sequence regardless of the generator.

There are no open defects of the contractor on these inspections. Remains passive drift CV and reproduced access to the empty support; the decision to fix the physics and enable CV for NPC by default is a separate task. Before that, NPC defaults to using the previous walk.
