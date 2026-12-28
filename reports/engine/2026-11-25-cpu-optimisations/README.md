# CPU-optimization: Candidates and Order

Date: 2026-11-25. Status: Study completed; the first batch (R2 + N3) is implemented in the `claude/cpu-batch1` branch, checks are underway - numbers and the log below. Study run budget – 0: numbers taken from [measurement of the city and deserted place 25 November](../../performance/2026-11-25-cpu-city-wild/README.md), saved profiles and code. The note continues [ CPU budget NPC from 24 November](../2026-11-24-npc-cpu-research.md) and expands it to the entire frame: render side, world rounds and assembly.

Why: the frame of the native world is already ~7 ms p50 and fits into 8 ms but (a) [forest 8 ms](../2026-11-16-modern-trees/tree-8ms.md) requires the ~1,3 ms CPU to be removed from a dense forest (D), (b) the stock is needed for future content - remastered city and growth of NPC, (c) tail P95 and peak return NPC from waiting.

## Current map CPU

Average MS/frame, Ryzen, market/forest road ([november 25 measurement](../../performance/2026-11-25-cpu-city-wild/README.md)):

| Article | Market | Forest | Commentary |
|---|---:|---:|---|
| encode_main | 1,69 | 1,66 | command; densely forested 2,70 |
| npc_full_tick | 1,12 | 0,85 | 325 / 295 Full NPC, frame |
| parallel_animation (wall) | 1,13 | 1,24 | posture; long-rangers 4,6 / 5,7 |
| npc_simplified_tick | 0,80 | 0,88 | 266 / 271 ticked 728 / 758 |
| physics | 0,50 | 0,41 | step Jolt |
| storage_commit+pack | 0,49 | 0,53 | patch-packing ~1 MB/frame |
| prepare | 0,43 | 0,45 | bypassing all NPC, Ragdolls and livingBody |
| interactive_tick | 0,36 | 0,37 | circumvention of all interactive objects |
| npc_policy | 0,16 | 0,18 | policy npcNear |
| zone | ~0,5 | ~0,5 | pre_tick, triggers, perceptions, melee_shadow, catchup |

GPU 4,3–4,4 ms, the frame rests on the main stream. Largest individual articles – command recording, NPC tics and passing poses.

## What has already (been done not to offer again)

- Rare 33 ms tic grid for NPC graphs and distant monsters in Fist, waiting calendar ( ~330 NPC), spatial level and policy updates, late posture index for 64 m cells ([world-streaming-npc.md](../../../docs/world-streaming-npc.md)).
- LOD posture outside the frame (each 4 frame, `JIVAT_ANIM_LOD_RATE`), LOD poses on furniture, sleep and anticipation without collision body, animation tail according to plan (grain 64, 17 streams).
- Society- NPC — opt-in pilot; in the standard test bench, `society_*` meters are zero.
- Render: Cluster cut-off and visibility on GPU, retained-table of commands with early output on a clean frame, constant ray scene, batch updates of bakets, selective descriptors in the history passage, two-phase HiZ-history.
- Skipping identical unloading palette is already there: `identical_calls` 168 / frame (~322 KB) is a counter of the already missed memcmp repetitions ([instancestorage.cpp:106](../../../Jivat/common/graphics/instancestorage.cpp)).
- Ragdoll skip plan removed before sarjah #1421: gave ≤0,05 ms and required resets in scripting paths.

## Render party candidates

### R1. Depreciation of LOD and wind statics is a priority 1

**What now.** `preFrameUpdateLevels` ([visualobjects.cpp:1045](../../../Jivat/common/graphics/visualobjects.cpp)) each frame counts the box projection, distance/screen height, `pickLevel` and shadow level for the **each** of the registered object – without a frustum prefilter. `preFrameUpdateTrees` ([visualobjects.cpp:936](../../../Jivat/common/graphics/visualobjects.cpp)) each frame counts the wind attenuation sphere for each tree;  64 direct addressing recordings with 1024 firs miss almost always. `updateLevelBand` ([visualobjects_levelband.cpp:96](../../../Jivat/common/graphics/visualobjects_levelband.cpp)) it collects the full cluster record and compares memcmp — the record is only when changed, but the maths of each frame.  22 measurements November: LOD selection and wind box from 1024 firs give **+0,85 ms** vs. 10 firs – this is the D point of the 8 ms.

**Proposal.** Steps, from cheap to complex:
1. Fix Spheres Cache: More entries or key (mesh, Quantized Distance) instead of 64 Direct Address Slots. Local editing, only dense forest.
2. Recalculation skip with unchanged camera above tolerance: key adjusted for TAA-shaking (projection changes each frame, `prepareTaa`), remote baskets instead of accurate projection for distant objects.
3. Temporary slicing: N per frame, full circle per k frames – for far-flung levels where the LOD stage rarely changes.
4. Cycle parallelization on `Workers`: object-by-object work is independent, atomic dirty bitsets are already stream-safe ([instancestorage.cpp:28](../../../Jivat/common/graphics/instancestorage.cpp), [drawclusters.cpp:289](../../../Jivat/common/graphics/drawclusters.cpp)).  `impostorDraws.push_back`, `objectsMorph.erase`, `instanceMem.alloc` – Mainstream only.

**Waiting.** Up to −0,85 ms in dense forest (measured article ceiling); in the native world the share is unknown - you need a counter of the number of objects and the time of (cycles diagnostics).

**Pitfalls.** The wind sphere should not be less than the real movement (the 0,98 and 8 `fadeBound` stages are reserved for this purpose); the level of shadow is considered to be fixed 1080p regardless; stage hysteresis should remain consistent. UE solves this with a retained cache of teams with obvious disabilities: "Cache disability of the whole scene is a difficult operation, causes a jerk in large scenes." ([Mesh Drawing Pipeline](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)). Our analogue is a pass only where the result has not changed provably, with memcmp-concording of records.

**Acceptance.** Bitwise matching of records of clusters / levels on a stationary camera (change counters), a clip of departure / return and turn without steps and clicks, a wind sphere is not less than a standard. For dense forest - a pair of A/B/B/A in the test environment `perf-trees`.

### R2. Legacy-wind: matrix each frame for all the vegetation of the original

**What now.** Objects with `anim_mode` WIND/WIND_ALT (original vegetation, not modern trees) are registered in the `objectsWind` ([objvisual.cpp:366](../../../Jivat/common/graphics/objvisual.cpp)); `preFrameUpdateWind` ([visualobjects.cpp:1206](../../../Jivat/common/graphics/visualobjects.cpp)) each frame recalculates `WorldWind::shaderMatrix` and updates instance desc **visible**, staining the 64 byte onto the object in patches. Modern foliage counts the wind on GPU; original — CPU.

**Proposal.** The first step is to cut off frustum + shadow reserve + distance, as in LOD animation: far-off objects do not receive a matrix of every frame. The second step (large) is the transfer of the legacy wind to the top shader on the model `foliage_wind.glsl`.

**Waiting.** Unknown: `objectsWind` object and cycle time meter in the market/forest is needed. In the home world of 2 344, eight species of tree plus bushes - the article may be noticeable, but it's an estimate, not a measurement.

**Pitfalls.** The shadow passage reads the same instance desc; the wind sphere should cover the movement and for the shadow; history TAA. Acceptance - a pair of frames of wind and shadows, a clip of a gust.

### R3. Deduplication of bindings and descriptors in the recording of the frame

**What now.** `setBinding` it certainly marks the binding dirty ([vcommandbuffer.cpp:825](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp)), so each ~80 draw per frame  `handleSync` reruns 32 bindings and `allocBindless` — **linear scan of the entire cache of descriptor sets under mutex** with full 32 slot comparison ([vpoolcache.cpp:329](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vpoolcache.cpp)).

**Proposal.** Slot equality check (do not label the unchanged dirty) and hash search instead of line scan. Unity SRP Batcher solves the same problem with constant material data and reduction of per-draw installation ([SRP Batcher](https://docs.unity3d.com/Manual/SRPBatcher.html)); UE directly calls loose parameters and different bindings on draw interference to the merger and cache ([Mesh Drawing Pipeline](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)).

**Waiting.** Share in `encode_main` 1,69 ms unknown - diagnostics (calling counter and `handleSync`/`allocBindless` time sample). Potentially a few hundred mx on all scenes.

**Pitfalls.** Disability: cache stores copies of arrays and patches through `notifyUpdate`; restructuring the texture bank, `Resources::recycle`, `notifyDestroy` should still be dumped. Acceptance – Tempest contract tests, pairs of frames without distinction, cache miss counter.

### R4–R6. Small

- **R4.**  `preFrameUpdate*` parallelization to `Workers` is part of R1, has no separate value.
- **R5.** `drawImpostors` sorts and cuts the imposter buffer each frame ([visualobjects.cpp:1352](../../../Jivat/common/graphics/visualobjects.cpp)) – cache by the change key. Small.
- **R6.** `planCommit` scans dirty bitset and builds history lists of each frame ([instancestorage.cpp:221](../../../Jivat/common/graphics/instancestorage.cpp));  save/fresh lists are only required for motion vectors. Scan skip on a clean frame - tens of mx. Unloading already on a separate stream.

**Not candidates:** per-cluster CPU rendered ~zero (indirect, payload build-up GPU); `DrawCommands/Buckets/Clusters::commit` they're already out early on a clean shot; parallel writing of commands in one buffer is prohibited by Tempest, and several buffers rest on the common mutexes of caches and submit of one buffer - a separate large project, not the first circle.

## Candidates for NPC-sides

### N1.  MoveAlgo shortcut for static support is a priority 1

 [ 24 study in November](../2026-11-24-npc-cpu-research.md) (1 step) is already planned: break down calls by branches by counters, then a short path without repeated requests for the floor with the previous support and zero movement. `MoveAlgo::tick` — largest tick operation (0,81 ms market with timers, [breakdown 24 november](../2026-11-03-streaming-optimisation/anim-lod.md#operations-inside-the-tick-and-passage-of-postures)); graphic NPC they already have an early exit ([movealgo.cpp:236](../../../Jivat/common/game/movealgo.cpp)), native standing go through `implTick` body-checking and CharacterVirtual. Return of the full step: shift, loss of support, moving platform, jump, water, push, spell, change of occupation. Acceptance - time of arrival, position on the edge, occupied points, steps, moving support; day-night `npc-day-parity`.

### N2. livingBody → capsule for Needs of Peaceful Urban NPC

 2 Step of the 24 Study November. Now the sidereal body is held to approximately 20 m (exit 22 m);  13 near NPC outside the 9 frame updated the pose because of the livingBody ([breakdown](../2026-11-03-streaming-optimisation/anim-lod.md#operations-inside-the-tick-and-passage-of-postures)). Removal of rigs from proven calm opens and cut off postures, and part of physics. The most capacious urban candidate and the most risky: accurate hits, attachment of arrows, entry into battle, readers of bones. Need a contract of rays and shocks before the price is measured. Waiting - unknown, diagnosis of the number of active rigs and recovery.

### N3. Parking of idle interactive objects is a priority 1

**What now.** `interactive_tick` each frame bypasses **everything** `interactiveObj` ([worldobjects.cpp:595](../../../Jivat/common/world/worldobjects.cpp)): `Interactive::tick` ([interactive.cpp:260](../../../Jivat/common/world/objects/interactive.cpp)) causes `visual.processLayers`, checking for stopped effects  `attPos` scan and status checks – most objects (doors, chests, beds without a user) do not work. Article 0,36 ms/frame, 5 % frame.

**Proposal.** The same pattern that has already been proven by the NPC waiting wheel: the idle object (no user, state≤0, animation completed, no effects) parks in the idle set and does not get by; awakening – use, attach, `setState`, key, `resetPositionToTA`. Fires are still active in the fire (state>0), animated doors, occupied mobsi.

**Waiting.** −0,2…0,3 ms (estimation by article; the proportion of idle - the counter in the diagnosis).

**Pitfalls.** Cyclical effects of fires and water should not stop;  rewind logic and `waitAnim`; order of events upon awakening. Acceptance – Door/Trench/Bed/bonfire contracts, `npc-day-parity`, wake counter coincides with events.

### N4. Temporary LOD poses for visible far-flung positions NPC

**What now.** LOD the animation puts off the **just off-screen** ("Visible NPCs are not touched", [animationlod.h:16](../../../Jivat/common/world/animationlod.h)); the visible long-range NPC receives a full `updateAnimation` each frame simplified 173–207 per frame, full of 74–88, worker sums of 4,6 / 5,7 ms. Inside: `Pose::update` ~50 % of employee time, 15–16 % gear binding, foot 3–5 % ([breakdown 24 november](../2026-11-03-streaming-optimisation/anim-lod.md#operations-inside-the-tick-and-passage-of-postures)).

**Proposal.** For NPC with low screen height (threshold is selected, the landmark 40–50 px, further ~40–60 m) – pose once in the 2–4 frame with the existing stable phase of `AnimationLod::phase`, the catch-up on bone reading, interaction and appearance in the frame is already there (`catchUpAnimation`, `syncDeferredAnimation`). First of all, remove the binding of equipment from distant (15–16 %), not the pose itself. UE it does a Update Rate Optimization and Animation Budget Allocator ([animation budget](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-budget-allocator-in-unreal-engine), Genshin with 5 Hz groups – see the November 24 study table).

**Waiting.** −0,2…0,4 ms wall passage (assessment; worker-sum fall harder). Requires user acceptance of the view by the clip.

**Pitfalls.** The shadow is renewed by the same posture - at 60 m the pitch of 33 ms gives 1–2 px the shadow trembling; TAA-history; the first visible frame must be accurate (359 pairs contract is already available for furniture). Graph movement has already been adopted with this step for Simplified - there is a precedent for admission.

### N5. Society-pilot, N6. General posture

Society-transmission (opt-in) – the strategic way of 24 November research: expand retention schedules and awakening contracts, then turn on by default. A separate mechanism of rare tics Full-tier not to build: the experience of W1H/W2H showed the growth of P95 on the route with the expansion of tolerance ([journal](../../../docs/world-streaming-npc.md)). General posture for compatible skeletons/animations/phases (UE Animation Sharing, Unity) – after N4, when frequencies have already been reduced; individual Events, IK and Binds Limit Reuse.

## Build

**B1.** ThinLTO, PGO, `-fno-semantic-interposition` — appear in [next steps performance.md](../../../docs/performance.md#next-steps). Winning unknown, behavior unchanged; one pair of A/B in the test environment, cheap. Check `-O3` vs `-O2` in the RelWithDebInfo.

## External practice: briefly

| Reception | Source | They have traps | Our candidate |
|---|---|---|---|
| Retained-cache draw-static commands, disability by dependency | [UE Mesh Drawing Pipeline](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine) | disability of the whole scene gives a jerk; resource lifetime in cache; loose-parameter breaks the fusion | R1, R3 |
| Parallel preparation and recording of passes by tasks | there | dependences between passageways, barriers | R4 (partially,)parallel recording is not the first round |
| Persistent material data, less than the per-draw installation | [Unity SRP Batcher](https://docs.unity3d.com/Manual/SRPBatcher.html) | incompatible shaders/materials fall out of batch | R3 |
| Frequency of animation by importance, budget per frame | UE Animation Budget Allocator, Genshin 5 Hz, Snowdrop, Unity CullUpdateTransforms - Table [ 24 in November](../2026-11-24-npc-cpu-research.md) | events and bone readers demand dogon; execution | N4, N5 |
| Event awakening instead of bypassing | UE Mass, ActivityEvents (ours) | missed = event frozen object | N3, N5 |

## The first cycle's budget and procedure

Rule: exact number of runs and minutes; party-control; the price of the party - the general run after the merger.

1. **Diagnosis – one `quiet` application for Ryzen, up to 2 min window.** Cheap counters without timers per object: number of objects `objectsLevels`/`objectsTree`/`objectsWind` and time of five `preFrameUpdate*` (cycles zone);  `handleSync`/`allocBindless` calls and times by sampling 1/8; number of interactive objects and percentage of idle;  MoveAlgo branch under the 24 plan in November; active livingBody. Market and forest, one fixed angle at a time. Diagnostic code – separate branch, not included in the product.
2. **By numbers - the first batch of edits.** Expected composition: R1a (spherical cache) + N3 (interactive parking) + N1 (MoveAlgo short path if branches confirm). Each edit is its own switch and contract.
3. **The price of the party - one common run after the merger**, measures are switched by environment variables; control - the number of measurements 25 November. For dense forest, a separate pair on `perf-trees` (D 8 ms).

Stop: if the diagnosis shows that the article is less than 0,1 ms, do not start editing. If the second pair of edits of one element is not accepted - the third round of selection does not start, to disassemble the reason.

## Limitations

- Evaluations "−0,2…0,3 ms" and similar - the order according to the article, did not freeze; real numbers will give a diagnosis and pairs.
-  25 November was taken without an AI server and P30; the price of the conversations and the server is not included in the card.
- Mac unmeasured: the frame is GPU, and the priorities of CPU articles may differ; you cannot transfer Ryzen numbers to Mac.
- The numbers of dense forest (1024 spruce, pilot switched on) live in the 8 ms problem and do not mix with the native world.
- The outer Genshin/Snowdrop/ACU numbers refer to their scenes; sources verified by 24 November study.
## Journal: Diagnostics and first batch (25 November)

### Diagnostics

One `quiet` Ryzen application, a ~2 min window offscreen (`TEMPEST_OFFSCREEN=1` - Ryzen window system did not receive frames that day. #1686;  CPU zone is)cleaner, GPU warming is turned off.  `claude/cpu-diag` timeline: five `preFrameUpdate*` cycle zones, a sample of each 8 `handleSync`/`allocBindless`, object counters, interactive, MoveAlgo branches and livingBody.  `perf-20261125T171108Z-87760` run, archive to storage.

| Article | Market | Forest | Conclusion |
|---|---:|---:|---|
| `pre_frame_wind` | 0,662 ms | 0,676 ms | 37 % `encode_main`; R2 first-hand |
|  legacy-wind objects | 2 787 | 2 787 | all the original vegetation is registered in `objectsWind` |
| `pre_frame_levels` / `trees` / `strands` | ~0 | ~0 | `objects_levels_n` = `objects_tree_n` = 0: R1 in the home world is not needed, remains the task 8 ms |
| `interactive_tick` | 0,494 ms | 0,504 ms | 996 objects, 924 stand idle (93 %); N3 first-hand |
| descriptor (`handleSync` + `allocBindless`) | ~0,07 ms | ~0,07 ms | 151 call/frame, cache hits 99,8 %; R3 below the 0,1 ms threshold, delayed |
| livingBody active | 12 | 1,6 | N2 less than expected, postponed |
| MoveAlgo: legacy zero-shift | 171/frame | 132/frame | population of N1 is; the price of branches - the next diagnostics-circle |

The first run of the diagnosis fell on the bench detector (≤2 FPS two intervals) GPU according to `gpu.csv` magazine idle the entire run (210 MHz, P8) - the window system did not take the frames, not the engine. Repeat with `TEMPEST_OFFSCREEN=1` went clean.

### First party: R2 + N3

Branch `claude/cpu-batch1` from `main` `75752eb00`:

- **R2.** `preFrameUpdateWind` considers the wind matrix only for objects whose sphere (mess radius × scale + wave amplitude + 1 m) falls into the main frustum, one of the two shadow cascades or in 30 m from the camera. Fruits are already being built every frame to cut off; purified cascade frustum cuts everything off. Outside the species, the object holds the last matrix: the wind is a function of the clock of world and position, the Dogon is not needed.  `JIVAT_WIND_LOD=0` switch, counters `wind_computed`/`wind_skipped`.
- **N3.** `Interactive::tick` parks the object without a user, in the state of −1, with the animation and only idle-animation of the visual (`ObjVisual::isAnimIdle`);  `WorldObjects` bypasses parked before call. The visual passage still paints them; change of posture synchronizes physics and parking. All mutators are awakened: attach/detach, key, `setMobState`, `resetPositionToTA`, `setState`/`setAnim`, `moveEvent`,sound event; atomic-flag.  `JIVAT_INTERACTIVE_LOD=0` switch, counter `interactive_parked`.

 `perf-20261125T172203Z-9010` (run same conditions as diagnosis; one run, no noise assessed):

| Metric | Market: Diagnostics → Party | Forest: Diagnostics → Party |
|---|---:|---:|
| frame p50 | 7,470 → 6,991 ms | 7,373 → 6,901 ms |
| frame mean | 7,736 → 7,317 ms | 7,467 → 6,759 ms |
| `encode_main` | 1,801 → 1,615 ms | 1,751 → 1,543 ms |
| `interactive_tick` | 0,494 → 0,304 ms | 0,504 → 0,298 ms |
| wind: counted/missed | 799 / 1 988 | 916 / 1 871 |
| interactively parked | 632 from 996 | 632 from 996 |

Winning p50 ~0,5 ms in both places; articles confirm the mechanism. Parking takes 63 % rather than 93 %: condition is stricter than diagnostic ( −1 state, not ≤0,  idle flag of animations) – objects in the state of 0 and MDL with non--idle tagged animations remain bypassed, it is conservative.

Acceptance of the wind: frame-by-frame pairs LOD 0/1 are not applicable - the wind phase depends on the clock of the world, and two runs will always show a different phase even without gated. Gate is conservative in construction (same pattern as adopted LOD animation): visible object is never missed. Clip of the passage / turn for the user - if desired.

Behavioral tests: e2e `chests` (GIVEN, no model) and daily `npc-day-parity` ( `main` `75752eb00` vs. branch, dev-ubuntu, batch) – results in the journal PR.

### Party checks (25 November)

- **e2e `chests`** (GIVEN, without model, Ryzen): 5 checks, 0 failures, exit 0. NPC I went to the chest, opened, took the onion and returned - parking wakes up attach/detach and setState correctly.
- **npc-day-parity** (dev-ubuntu, batch, without)window: `main` `75752eb00` control against branch  `auto`, seed 73106, full day 1440 min. 304 028 sample, 1 052 NPC: journal byte identical (`require_journal_identical` pass), ZS/TA/HP/Inventory 100 %, position error 0,00 m, all tolerances pass. Parking doesn't change behavior.
- **Run perf** `perf-20261125T172203Z-9010`: assembly is clean, the counters confirm the mechanism (numbers above).

 `main` price after merger – one common run with `JIVAT_WIND_LOD`/`JIVAT_INTERACTIVE_LOD` switching through environment; the result will be written here.

### The price of the batch is main (25 November, after the merger #1812)

One overall run, one `main` `f74a40a3c`, Ryzen, offscreen, 2560×1440, Market and Forest from 4 perspective; measures are switched by the environment: OFF - `JIVAT_WIND_LOD=0 JIVAT_INTERACTIVE_LOD=0`, ON - silence.  `perf-20261125T185510Z-54336` (OFF) and `perf-20261125T185932Z-65597` (ON) runs, archives on storage.

| Zone, MS/frame | The OFF Market → ON | The forest OFF → ON |
|---|---:|---:|
| encode_main | 1,779 → 1,607 (−0,17) | 1,657 → 1,526 (−0,13) |
| interactive_tick | 0,350 → 0,298 (−0,05) | 0,344 → 0,298 (−0,05) |
| storage_commit + storage_pack | 0,488 → 0,400 (−0,09) | 0,510 → 0,439 (−0,07) |
| frame p50 | 7,137 → 6,862 (−0,27) | 6,752 → 6,751 (noiselessly) |
| frame mean | 7,442 → 7,172 (−0,27) | 6,761 → 6,677 (−0,08) |
| wind: counted/missed | 2 787 → 784 / 2 003 | 2 787 → 917 / 1 870 |
| interactively parked | 0 → 632 | 0 → 632 |

The result of the game: **−0,25…−0,3 ms CPU-framework** by zones (steady between seats), p50 market −0,27 ms; the forest in the noise of one run, the same zones. Previous −0,5 ms p50 scores on the diagnostic/branch pair were overstated by noise between runs and overhead of diagnostic counters in the OFF run;  main price - numbers higher. Behavior has not changed (parity byte, e2e chests 5/5).

Artifacts of inspections (outside git): `~/.local/share/gothic-ai/cpu-optimisations-20261125/` - `parity-main`/`parity-branch` parity journals, `parity-compare.md` report, batch run `perf-20261125T172203Z-9010`. Sources of diagnosis - branch `claude/cpu-diag` (temporary, not merged).

### N1 verified and rejected (25 November)

The short MoveAlgo path for static support is measured by one quiet application ( `move_stand_diag`,  1/8 sample, run `perf-20261125T191329Z-93494`): standing legacy path — **0,033 ms/Personnel Market / 0,023 Forest** (~0,2 μs per tick 170/130 tics). Below the 0,1 ms threshold, editing does not begin.

The premise of the November 24 study ("repeated floor requests in standing") is already closed in the code `rayMain`/`waterRay` cache rays by position (request only at > eps), `isNpcMoveSkipped` slipper <2 non-cm collision- Request, early exit `dp==0 && pos.y==ground` stand-in `implTick`. Residue `resumeBody`/`resetVirtual` in `tryMove(0)` and water arithmetic before early release. Shortcut would save ~0,03 ms by touching the core of the motion with risk to moving supports - not justified. Diagnostic code is temporary, does not include.

### N4 rejected and removed (26 November)

The temporary LOD of visible long-range postures was implemented behind the `JIVAT_ANIM_LOD_VISIBLE` (by default 0) and measured `parallel_animation` wall −0,36/−0,39 ms p95 frame −1,1/−1,2 ms; parity ON is identical, e2e combat 6/6. But the principle of the user (26 November): optimization under the gaze of the player should not be noticeable - the apparent decrease in the frequency of the poses of long NPC does not correspond to this. Code removed (revert #1819); we are looking for a big gain in invisible architecture ([note 26 November](../2026-11-26-cpu-architecture/README.md)).  OFF/ON clips and artifacts — `~/.local/share/gothic-ai/npc-pose-lod-20261125/`.
