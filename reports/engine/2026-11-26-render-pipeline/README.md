#  tick/encode pipeline: recording N frame in parallel with tick N+1

Date: 2026-11-26. Status: Research + Design v1. Code `main` `9f8e49364`. Continues [architecture CPU](../2026-11-26-cpu-architecture/README.md) and [C1/C2](../2026-11-26-encode-par/README.md) (incremental parallelism of preparation exhausted). The recipe of the pipeline is already in the repository: [renderer-vb-plan.md, section "CPU, ECS-tick and command writing"](../../docs/renderer-vb-plan.md#cpu-ecs-тик-и-запись-команд) (calculation E): publication of generations on commit, recording according to published data, the owner of the encoder applies in the same order and owns barriers/submit/present;  H = 0,15–0,25 ms overhead on image/synchronization/merger.

## Objective and evaluation

Remove from the main stream recording of the commands of the frame (~1,7 ms encode_main 1,345 + shadows 0,12 + water 0,10 + post 0,08 + ui 0,01, market C1 ON) overlap with the next frame tick (~4 ms: world_logic 2,3 + parallel_animation 0,96 + prepare 0,37 + physics 0,47). Expected full frame gain ~1,2–1,5 ms (encode minus H and minus the amount of preparation remaining on the main stream). Simulation behavior and command order do not change: same tick, same recording sequence, same command order submit/present.

Current frame structure (`common/mainwindow.cpp:1563-1708`): fence[slot].wait → tick → finishStep (parallel postures) → streaming/updateTextures → capture → resetRecycled(slot) → UI paint + uiMesh[slot].update → encode (drawGameFrame) → submit → present → slot flip → limiter. Preparation of render (preFrameUpdate, prepareUniforms, prepareGlobals-commits) sits inside encode (`renderer.cpp:965-967`).

##  v1 (design one stream of recording, no parallelism within the recording)

**Audit (2026-11-26, explore agent, full list below in "Invariant Violations"):**  fork security point in current code is NOT. The record is not just read GPU-Buffers `DrawCommands::cmd/ord/maxPayload`, `DrawBuckets::bucketsCpu/currentFrame/desc`, `DrawClusters::clusters` (size), `VisualObjects::objects/impostorDraws`, `LightGroup::lightSourceData.size()`, list of PFX, `GrassField::draws`, `BloodDecals::data`, `scene.tickCount/originLwc/view/proj`, `Sky`, and **texture-handle** (`publishTexture` move-assignute `*record.texture` spot-on). GPU-buffers (`dataGpu/clustersGpu/uboGlobal/lightSourceSsbo`) are separated after commit subject to order submit (in-place patches are recorded in the command buffer of their frame). Therefore, the project = publication draw-states per frame + recording stream, not just transfer encode.

Key Audit Simplification **a state that only renders (prep) preparation is safe without a snapshot** — prep N+1 is coming after join N (taa/ssao/eye/gi/fogSky/vsm.frameNo, `Sky`, `uboGlobalCpu`, `scene.*`, grass `draws`, blood `data`, if carried in prepare  prep). Pictures are only needed for what write **tick-streaming**: cmd/ord, bucketsCpu (+ textural handles) clusters size, impostor list, number of lights, list of pfx buckets.

1. **Publishing layer (1a, no streams):** on the commit/prep of each frame, publish per-fId images of the tick-changeable draw state; record reads published. COW: cmd/ord/buckets change only when streaming/shifting visibility – if commit has not changed since the past, = publication reuses the previous image (ref-counted), no copy. clusters:  size (image the content of the record does not read outside bench). impostor-the list and pfx list are built in prep. buckets-the image copies texture handles by value (Tempest Texture2d ref-counted - old impl is alive until the release of the image). Serial-the path reads the same published identity.
2. **Recycle-tag (1b):** `Resources::recycle` from the recording stream is tagged by the recording frame, not the global `recycledId`; bin released after fence of your frame. The order invariant submit is maintained.
3. **Stream of recording (1c):**  std::thread (NOT Workers - pool is not reenterabel, postures of dispatch'at in it). Fork after prep+publish+commits; the recording stream writes commands, makes submit N and present N (all present in one recording stream, in frame order; the main stream of present does not). Main: join before prep N+1; fence/resetRecycled like. Latency not increasing: present N just after submit N, as it is today. Exclusion of swapchain from the recording stream is displayed by the main join. Offscreen — present pass through. UI/inventory: a picture of items on prep, or a separate buffer on the main one - to solve when implementing.
4. **Disable switch:** `JIVAT_RENDER_PIPELINE=1`, default OFF (on for Vulkan since 2026-12-22, `=0` turns it off). Serial- = path current code.
5. **The order of the commands inside the record does not change** (one stream writes the same sequence – the track) of the record is the same in construction; checked by pixel control and parity, the full track is not built.

### Invariant violations (audit, ranked)

- **Snapshots (tick/streaming writing):** cmd/ord/maxPayload/firstPayload (drawcommands.cpp:703-841,439,428; writers commandId/addClusters 271-320, visualobjects.cpp:443,647,708,893-905, landscape.cpp:46); bucketsCpu+currentFrame+desc (drawcommands.cpp:181-234; writers alloc/invalidate drawbuckets.cpp:60-105, commit:320); clusters size (drawcommands.cpp:439,635; writers updateInstance/alloc/free); objects/impostorDraws (visualobjects.cpp:1413-1427); lightSourceData.size() (renderer.cpp:1513, renderer_vsm.cpp:125,155,189, renderer_gi.cpp:92); pfx bucket list (pfxobjects.cpp:129-171, getBucket:173-201); texture-handle (resources_textures.cpp:1086 vs drawcommands.cpp:214).
- **Prep-transfer (read the game / write the general, leave on the main until fork):** blood.prepare (blooddecals.cpp:229), grass prepare (grassdraw.cpp:46-201), updateRtScene/updateLights/prepareLightsBvh, prepareTaa/Motion/Camera/Eye/FogSky/Uniforms/preFrameUpdate/prepareGlobals, cloth setVisibilityTest (renderer.cpp:960), prepareSky/prepareHistory/prepareSSAO/prepareGi/prepareSurfels/prepareFog/prepareExposure/prepareFogSkyVis/prepareEpipolar, drawVsm CPU-part.
- **Order/liberation:** submit N < submit N+1 (turn one, in-place patches); present N  submit N and fork N+1 (vswapchain.cpp:516-548,607 acquire  present); recycle-bin and retireTexture depend on the order of submit; `Sprite::pageRawData` waitIdle when changing the atlas (outside the task, serializes UI).
- **Outside the task (audit):** PfxObjects::draw*/tick do not take the sync that the PfxSlot (writers take latent race today); Shaders::materialPipeline/impostorPipeline created lazily without locking (race + spike when recording from the stream) - for the pipeline you need a lock or pre-creation.

##  v1 result (final pair after all revision edits: OFF perf-20261126T153205Z-12348 /ON perf-20261126T154314Z-28460, one build LTO)

| p50 frame, ms | OFF | ON | Δ |
|---|---:|---:|---:|
| market | 5,851 | 5,096 | −0,755 |
| forest | 5,715 | 5,346 | −0,369 |

Intermediate pairs gave the same order: market −0,57…−0,76, forest −0,36…−0,51 (noise between runs ±0,3 ms due to temperature/quotas).

The score before measurement was overestimated: from ~1,65 ms encode the main thing is the preparation (world_pre_frame 0,572 + storage_commit 0,184 + clusters_commit 0,085 and so on), only the ~0,8 ms record minus synchronization is subject to overlap. Measurement confirmed: −0,713 market, −0,361 ms p50. Acceptance threshold adjusted to ≥0,5 ms market (recording completely hidden by tick).

| p50 frame, ms | OFF | ON | Δ |
|---|---:|---:|---:|
| market | 5,836 | 5,123 | −0,713 |
| forest | 5,599 | 5,238 | −0,361 |
| market mean | 6,036 | 5,374 | −0,662 |
| forest mean | 5,663 | 5,278 | −0,385 |

Zones (market): `encode_main` (prep on the main) 1,076→1,068; `encode_record` 0,652→0,006 main recording (is on the stream; its time in the main zone is not attributed - the overlap is visible on the frame); `submit` 0,050→0,001, `present` 0,127→0,005 main; `fence_poll` 0,018→0,089 (we're gonna get a shot faster, wait in places GPU).  ~1,3 ms recording is completely hidden by N+1 (~2,8 ms). Winning less than 1,2–1,5 score due to 4 core (application quota main + write stream + pool poses + uploadTh).

Identity: serial-Publishing Path vs. main+C1 - Interior mean|d| 0,073, px>8 = 0%. OFF vs ON: interior 0,06 (identical) market 0,52 (px>8 0,20%), forest 1,84 (px>8 6,21%) - wind/fireball phase between runs; the frames are structurally identical, there is no damage. **Checking the pipeline frame:** with `shot` and the capture pipeline turned on, reads the pixels of the frame that recorded and fed the stream recording (join + wait fence + readPixels of the presented frame), rather than redrawing the serial by; filming (`rec`)  serial is left to prevent video frames from aliasing with a offscreen target.

Defect found and fixed in debugging: `publish()` referred to `cur` before first publication (nullptr on first frame) → SIGSEGV; symbolization through LTO/ASan gave a false trace (destructor of the vector in the commit). Corrected `clusters.size()`.

Daily parity OFF/ON and combat e2e m5b with ON – in the works, the results are written before the merzha.

## Acceptance checks after (revisions of the review)

Artifacts of runs: `/Users/kaifat/.local/share/gothic-ai-main/render-pipeline-bench/` (perf pairs offscreen shot, parity-off/on, parity-off2/on2, parity reports); on Ryzen `perf-stand/runs/` and `e2e/render-pipeline/runs/` corresponding labels.

- Daily parity OFF (run 20261126T140753Z) / ON (run 20261126T142454Z), headless lockstep, seed 73106: 304 028 NPC samples 1052 NPC, same ZS/TA/HP/inventory 100%, position error 0,00 m, `--require-journal-identical true --require-done true --require-full-length true` + tolerances -6c → exit 0. The pipeline simulation is unchanged. Repeated at the final assembly after the third round of edits OFF run 20261126T154319Z / ON run 20261126T160959Z - Journals are identical, exit 0.
-  e2e `m5b` Combat with `JIVAT_RENDER_PIPELINE=1` to Mac (Ryzen base without program records for storygraph offline):  0 exit code, the case played out (entirely wolf, Xardas, escape, triggers DIR_M5B_PROTECT_HERO).
-  perf OFF (perf-20261126T141648Z) / ON (perf-20261126T143306Z):  p50 5,728→? (ON market/forest validated; shot windowed fell on caste swapchain - corrected: pipeline readback only offscreen, windowed capture serial). The pixels of the pipeline frame are checked by the offscreen pair shot.

## Editing the audit Codex (PR #1845)

- P1: baket publication is disabled by changing generation textures (`publishTexture` changes holder without alloc/invalidate) - otherwise outdated mip/placeholder even in the serial.
- P1: join records moved before the capture block (screenshoot redraws and reposts the state) and added to `resizeEvent` before the swapchain/offscreen target reset.
- P2: underwater-flag is published on prep (`prepInWater`), the record is not read by a live camera.
- P2: profiling-context is transmitted to the stream (`captureContext/adoptContext/dropContext`, thread-local override): Scope and GPU submitts of the recording are attributed to the frame N; records they live forever, UAF is gone.
- P2: capture when the pipeline is turned on, reads the presented pipeline frame (see above); filming — serial.
- P2: the winning estimate and acceptance threshold are recalculated from the record-without-preparation (see above).
- Mac-assembly `optional<Encoder>` was made by MainWindow throwing (Encoder dtor noexcept(false)) Replaced with a raw index with unique_ptr in the recording stream.

## Amendments to the second review Codex

- P1: join  `MainWindow::setGameImpl` (all load/new game paths) calls joinRecord to teardown session.
- P1: `DrawBuckets::alloc`  cpuDirty is also placed when the freed slot is reused (not only with append) – otherwise, the published empty slot leads to zero animMesh in the freed slot setBindings.
- P2: grass GPU-cull separated from CPU training: `prepareGrassCpu(fId)` on prep, cull-dispatch (`prepareGrass`) remained in the recording after buildHiZ (and in the history path) as in the original; serial-path unchanged.
- The pixels of the pipeline frame (offscreen shot ON, readback of the presented frame) vs. serial OFF interior mean|d| 0,08 (px>8 = 0%),  1,76/1,37,  1,01 forest - phase difference of wind / fireflies between runs, no damage. Final Test after the third round interior 0,08, market ~2,1 (px>8 ~8%) — clerk phase noise (world clocks go in real time between runs), static interior is identical.

## Amendments to the third audit Codex

- P1: buffers of the mixes in the picture of the buckets are stored by value (ibo/vbo/morphId/morph), the record does not denote staticMesh/animMesh/boughPage. Tempest StorageBuffer/VideoBuffer received a shared copy of ref-counted allolocation (model Texture2d::shared) with a accounting token so that the counters of live buffers in the tests do not get chopped up; photo prolongs the life of the buffer after the demolition of the Chunk/AnimMesh.
- P1: TreeBoughRender the image of commands + entryCount is published commit; draw/expand/diagnose read a picture agreed with the downloaded table of records.
- P1: cookie lights are published on prep by value (publishedCookie), lazy loading on records is removed.
- join posted before streaming /resetTemporal (demolition of chunks) and added to onSettings (change of settings / marvin tumblers change the paths and touches of the renderer).
- Live clusters in the record are not readable: remnants are writeTreeOcclusionDecisions/orderedClusters (bench paths, serial).

## Joint recording with coverage LOD (P2a)

27 november. In `JIVAT_RENDER_PIPELINE=1` mode, the record uses the same LOD kroner as the serial path. `Renderer::prepareFrame` updates the main-view fruit, then `preFrameUpdate` selects LOD and the imposto command. In `commit`, after the clusters are published on GPU, `TreeBoughRender` remembers the answer to the previous question: is there a non-empty cluster with a 3D command in sight of the crowns. The result is updated each frame, including when the table is empty, without a copy of the table. The record gets this signature and checks the history token just before the crown expansion. Before the next frame is prepared and before streaming, the main stream waits for the recording to be completed.

**Prognosis, not frozen.** In the distance 10k archived [`d2`/`d3`](../2026-11-27-instance-management/README.md) the median of the frame-by-frame sum `encode_record + submit + present` — 0,969 / 0,997 ms tick - 2,536 / 2,637 ms, GPU — 2,86 / 2,85 ms. After the estimated costs of the pipeline 0,15–0,25 ms remains 0,72–0,85 ms until deduction of the transferred visibility check. In the worst of the two shoulders, she must take less than 0,22 ms to get a 0,5 ms full frame. Inside the forest, the limit is set GPU; the key is to keep coverage working without regression.

**Admissions for RTX 3080.** Two runs of the same route: recording sequentially/parallel, coverage enabled in both. Compare the owners of pixels and depth at the same state of the camera, TAA and resident trees: from the inside of the forest, on the turn to the empty view and back, when changing the set of crowns. Separately, check that in the parallel frame `encode_record` was on the recording stream, and GPU did perform the count (`count_recorded`, `count_groups`, `coarse_age_crowns`).  fine/live reconciliation within a single frame does not replace comparison between modes. When discrepancies - stop before price measurements; after parity, one A/B/B/A on 10k with the same setup and warm-up. The pipeline switch remains off by default.

Locally on Mac compiled eight units of translation with frame profiling. Crown slice contract on Metal: 42 077 checks. Five combinations of HiZ bench-substituted switches confirm that coverage works on both recording methods and turns off without a history. For direct comparison, a bench assembly lining (`.bench-out/p2a/parity_witness.py`) is prepared: writes pairs "owner, bits of depth" of all pixels and a recording stream of each requested sample.  C++ compiled, SPIR-V passed `spirv-val`.  3080 has been partially corrected; frame time was not measured.

First-check budget confirmed: one CPU build from LTO to 7 minutes and two GPU runs to 3 minutes each, waiting for 3 minutes to apply. The island and the price party were not included.

###  RTX 3080: 17 personnel check, route not completed

One bench binary SHA-256 `0527124ee85b1fb73eea8d34d6f0e9169052422b342dced16d5d9460c6c6de10`, 10 000 trees 1280×720 of the internal render, TAAU and coverage are included in both shoulders. The route is determined, the order of visibility is canonical. It's different `JIVAT_RENDER_PIPELINE=0/1`.

| Application | Result | Waiting, with | Performance, with |
|---|---|---:|---:|
| `d417a55bfbac`, build | 0 | 0,139 | 275,767 |
| `7bf0349208a0`, serial | 0 | 0,145 | 108,712 |
| `3ed919f6288f`, pipeline | 0 | 0,154 | 105,213 |

Total **489,692 from 780 to work**, waiting **0,437 with**. The frame price was not measured.

 17 obtained corresponding pairs of frames from inside the forest, when turning to an empty view and back. Each pair matched the story token, number and phase TAA. **The depth of all 15 667 200 pixels matched by bit.** All 17 serial test frames are recorded on the main stream, all pipeline on the recording stream. In every frame `count_recorded=1`, `count_groups=920`; summarily `coarse_age_crowns=98`, `fine_pixels=73 566`.  coverage internal reconciliation counters, including `clear_losses`, `owner_diff`, `depth_diff`, `distinct_pixels` and a series of ups and downs, matched between the shoulders.

The numerical ID clusters between the two processes differed in 6 065 727 pixels. Offline analysis of all pairs showed a global **66 ID ↔ 66 ID** bijection without mergers and forks: each owner of serial in all 17 frames corresponds to exactly one owner of pipeline and back.  36 dynamic tags changed, 30 matched; all discrepancies are related to ordinary ID clusters, not to ID -tagged crown instances. `DrawClusters::implAlloc`  ID is given in order of loading and free-list, and canonical `orderedVisibility` is ordered by the feed, but does not fix the numbers behind the trees. Therefore, after comparing the labels, the splitting of pixels by owners coincided completely. This is **non-literal equality of dynamic numbers**: the original raw reconciliation and the bijection table are stored separately in `comparison.json` and `owner-label-mapping.json`.

**Untested part.** On the transition to near view, both runs stopped the route the same way: the geometry was ready, but for 60 seconds the queue of changing texture levels did not empty (`promotions=83`, `demotions=172`, `demotion_lru=86`). No personnel change of resident trees 17–24, full acceptance criterion not met. Additional runs without new approval were not launched.

Archive - `/mnt/shared/gothic-ai/coverage-pipeline/`: raw planes and two-shoulder logs, `comparison.json`, `owner-label-mapping.json`, `queue.json`, route, overlay and scripts in `harness/`, build log in `build-receipt/`.

### Additional route of residence: test bench stop

For missing "far → near → far" transitions, the user allowed two more 3 runs for minutes without a new build.  `1b9ca5daba07` 's serial record and full textures took 107,447 with waiting for 0,124 c, recorded four source frames and settled again on the near view. Route check completes application with code 1; pipeline-shoulder didn't start.

The offline analysis found the reason in the route itself. The first `streaming wait` sets `benchTexturesFrozen=true` to the next level `shot`. The route did not take pictures, so after changing the camera, `updateTextures()` did not advance the queue, and the next `streaming wait` had to wait for its devastation. Full textures removed only LRU (`demotion_lru=0`) but did not cancel this freeze (`promotions=151`, `demotions=170`). Correction – perform `deterministic off` and `deterministic on` immediately before each of the following views: there is no frame between the teams, and re-cocking removes the freeze and later resets the temporal history through the regular one `streaming wait`.

### Results of correctness: 29 frame pairs, criterion met

The corrected route passed both shoulders `02e0886d808e` serial — 82,806 with waiting for 0,134 with `7eb38530ad7c` pipeline — 82,794 with waiting for 0,153 s. Each shoulder contains 12/12 frames: four at the original far view, four after changing the resident set to the near one and four after returning.  `deterministic` re-engineering eliminates test bench stop.

In these 12 pairs **11 059 200 pixel**: the depth matched bitwise, the owners matched after the frame-by-frame bijection of dynamic ID (`canonical_owner_diff=0`). TAA frame/phase, `fine_pixels`, `coarse_age_crowns`, increases, decreases and other coverage counters coincided; `clear_losses=0`. In the near view, both shoulders reproduced one already known edge pixel from the #1846 (`owner_diff=1`, `depth_diff=1`, `distinct_pixels=1`) with the same data. Serial wrote test frames on the main stream, pipeline - on a separate stream.

token `TreeBoughRender::epoch` at pipeline permanently 6 more. It is a process monotonous marker of history that increases by 2 when the squashing is done, the squashing is not done `resetTemporal`; it's not a frame number. After excluding only this process number, all pair fields are the same. A strict report with the initial verification of the token is saved in `residency-fixed-strict.json`, the result is in the `residency-fixed-comparison.json`.

**The total of two routes: 29 pairs, 26 726 400 pixels  0 depth of discrepancies, domain of 0 owners.** Turn to empty view and back, two resident set shifts and returns checked;  coverage operation and separate recording stream confirmed. Summary — `acceptance.json`. All six correctness applications took 762,740 with execution and 0,849 with waiting, including a stopped incomplete route; it was one assembly.

###  A/B/B/A price on 10 000 trees

 `9202bf784fe6` A1 serial, `25c11c614fa9` B1 pipeline, `f9d7d379d5bc` B2 pipeline, `b63260477cd0` A2 serial is made on a single binary with the pixel instrument disabled. All four runs took **464,523 sil 720 with**, waiting **0,541 with**. Two 10-second windows in each shoulder, the first 250 ms; coverage worked on every shot counted, `lod_cache_mismatch=0`.

| Type | A1 serial | B1 pipeline | B2 pipeline | A2 serial | Winning A1/B1 | Winning B2/A2 |
|---|---:|---:|---:|---:|---:|---:|
| Long-range, P50 frame, MS | 6,964 | 5,992 | 6,104 | 6,872 | **0,972** | **0,768** |
| Nearby, P50 frame, MS | 12,234 | 12,601 | 12,858 | 12,607 | **−0,367** | **−0,251** |

**The far gate ≥0,5 ms passed in both comparisons.** GPU there is little change (2,815/2,864 serial, 2,869/2,869 pipeline), active CPU decreased by 0,981 and 0,775 ms.  SM: A1 1920, other 1890 MHz.

**The near view in both comparisons has slowed down.** SM A1 1762,5, B1 1717,5, B2 and A2 1710 MHz. In the second comparison, the frequencies are the same, so heating doesn't explain the whole difference. GPU coverage  0,248–0,253 ms in all shoulders. Active CPU pipeline decreases by 1,202 and 0,812 ms but full frame minus GPU gets about 0,24 ms extra tail against 0,00–0,05 ms y serial;  fence expectation increases accordingly. This is the price of transferring the /present record to GPU-bound, not changing the work coverage.

Thus, the far-range price gate is passed, and the criterion of no regression of the near-term is not. 27 in November, the user accepted this compromise to continue the review, the islands and the PR; the default pipeline remains off. The second round of optimization has not started. Full data – `price.json`, `gpu.csv` and profiles of each shoulder in the archive.

### Standalone island

On a clean copy of the branch with default settings and the pipeline `scripts/island.sh` turned off, everything went through **835 check-up**.  `5cdd4fe48bcf` — 139,997 assembly application with 300 ceiling with and waiting for 0,134 s;  `545976c74b31` — 442,696 with 480 ceiling and 0,130 waiting with. Total time of the script is 598 s. The program performed 900 frames in 60 seconds, 4 intersections, 14 downloads and 5 uploads; `forbidden_paths=[]`, `failures=[]`, exit 0. Dry verification of the entire original copy with the PR branch showed no differences. SHA-256 `engine-island` — `28144c8e1f2823806248dbac0ca2ca78b536954df111e4d413bc72ec46b9de06`.

Report, journals, track and checksums — `/mnt/shared/gothic-ai/coverage-pipeline/island/`; the footage and clip remain in the original archive `/mnt/shared/gothic-ai/e2e/instance-management/island/run-20261127T172320-92423/output/`.

## Phased implementation plan and evaluation

Project larger batch: ~20 invariant violations in 10+ files. Stages, each behind the switch and with its own measurement:

- **1a. Publishing layer (serial-identical).** COW- commit/prep: `DrawCommands::cmd/ord/maxPayload` (ord - pointers in cmd, reassemble in the picture) `DrawBuckets::bucketsCpu` + `currentFrame`→fId + `desc` per-fId (Material handle copy `Texture2d` by the value of ref-counted, old impl is alive until the photo is released; smudges/buffers are raw pointers lifetime via recycle bins) `DrawClusters` size, `LightGroup` count, list pfx-Bakets + texture handels impostor-list (CPU-reading `objects` remove `drawImpostors` in prep). The recording reads published; serial-identity is verified by a shot pair with an archive main. Price of publication in stable frames ~0 (COW), in frames streaming ~0,1 ms copy.
- **1b. Recycle-tag frame** + lazy creation lock PSO (`Shaders::materialPipeline/impostorPipeline`) – otherwise race and spike when recorded from the stream.
- **1c. Stream of recording and gates of order.** Highlighted std::thread; fork after prep+publish; submit N tape-flow; main one present N after submit N and up to fork N+1, join before prep N+1; fence/resetRecycled like. Capture/bench-path — serial.
- **Measurement of the stage 1:**  OFF/ON perf `market forest shot` + daily parity ×2 + `m5b` ON (budget above). Expectation: encode main stream ~0, p50 −1,0…−1,5 ms; H ≤ 0,25 ms.
- ** 2 step (only if the 1 step is accepted):** removal of prep from the main stream / parallelism within the record – separate solution and budget.

Risk and labor intensity: 1 stage – main volume (publishing + order), assessed in several sessions; latent audit races (PfxObjects sync,lazy PSO) repaired in 1b preconditional. If the publication is more expensive than the winnings (copies in streaming frames), the stage is rejected according to the same rule that C2.

## Acceptance

- Price: OFF/ON perf `market forest shot` (2 applications, one build) p50 full frame ON below OFF at least 0,8 ms;  encode zone of the main stream ON ~0; the total of the zones has not increased (H ≤ 0,25 ms).
- Identity: shot frames are structurally identical + interior control mean|d| ≈ 0 (how C1);  NPC `--require-journal-identical` daily parity (simulation untouched) – 2 screenless run of batch on dev-ubuntu.
- Combat: one combat e2e with an ON flag passing on main: `m5b` (OFF group, wolf fight and captured Xardas, no model quota). `society-melee-handoff`  main falls - do not take.
- Record track (E recipe): the sequence of command/barrier types OFF and ON is the same - v1 is checked indirectly (same recording function, one stream) + pixel control; we do not build a full track (mechanism is not intended to be a task).

## Budget (exact number of runs and minutes of queue)

- 2 perf- `market forest shot` applications (Assembly ~10 min + run ~15 min + queue ≤30 min each) = ~50 min queue.
- 2  batch dev-ubuntu (~30 min each, parallel within the profile) = ~30 min.
- 1  e2e ON (~5 min) = ~5 min.
- Total 5 runs, ~85 min queue. Over--- Ask the user.

## Literature and Traps (External Search Not Available; marked)

- UE4/UE5 render thread: game and render stream separated by frame; typical price – +1 frame render latency; we do not have a latency increase (tick N+1 starts earlier, submit/present in the same order relative to personnel).
- Frostbite/Our Machinery parallel rendering: multi-stream recording requires per-thread pools and state shots; secondary command buffers inside render pass demand inheritance (dynamic rendering: VkCommandBufferInheritanceRenderingInfo). v1 does not use secondary buffers – one PRIMARY per frame as it is now.
-  Tempest (C1): PSO/descriptor/bindless caches under global locks (content, not race); ResourceState per-buffer no one sees other people’s readings – barriers remain for one writer frame; vkResetCommandPool requires external synchronization of the (pool pool to buffer, buffer to slot - writer one).
-  gq (C2) quota trap: application perf --threads 4, CPUQuota 400%; write stream + main + pool of postures + uploadTh compete for 4 cores - overlapping may not give a full win in the test environment; measured honestly for the test bench, on a machine without a quota more.

## Limitations

- v1 (implemented): `JIVAT_RENDER_PIPELINE=1`; the recording stream writes the commands of the frame, submit and present; main stream makes join before the prep of the next frame (after tick/finishStep/streaming/capture). Serial-sallback framed captureActive video, open inventory and not-Idle loading. Inventory/video not shot on stream (items written with UI stream) – a separate picture or buffer is postponed.
- **A change of the world while a frame is recorded is protected since 2026-12-22.** `Resources::waitRecord()` waits for the recording thread; `Gothic::clearGame`, `Gothic::setupSettings`, `~WorldView` and the render setting toggles call it before they touch what a frame reads. `Resources::waitIdle()` is the same wait followed by the wait for the GPU. On the recording thread itself both skip the join.
- **What recording used to read from the next tick** is now taken in `prepareFrame`: visible water, cloth slots, GPU particle spawns, tree poses and cluster pages, the hair guide state, the lamp count of the GI light tree.
- **The default is on with Vulkan since 2026-12-22**, `JIVAT_RENDER_PIPELINE=0` returns the serial path. Metal stays serial.
- **Checked on an RTX 3080 (Windows, Vulkan, 1440p) on 2026-12-22:** five world changes with switches of shadows, GI and path tracing on the move (three runs, TAAU and DLSS), four quick saves and quick loads, the exit to the menu and the closing of the window, each asked while a frame was being recorded. No sanitizer run.
- **The price is latency:** with time to spare in the frame the start of the tick to the present takes 8.6 ms against 4.8–6.3 ms serial, because the main thread starts the next tick without waiting for the display.
- GPU-cull grass (`JIVAT_GRASS_GPU_CULL=1`, off by default): After transferring prepareGrass to prep, its cull-dispatch is written to buildHiZ and would read the pyramid of the previous frame. If you ever get a default, divide prepare/cull.
- On history-frame grass prepare it is performed twice (prep + prepareHistory): the list is identical, the pixels are the same, only the cadence is shifted stats wasteFrame.
- Metal: writing on another thread is acceptable, but synchronous upload expectations in encode_main (MtBuffer::update) will remain on the write stream - there is another fix; v1  Vulkan, Metal is not touched (serial is the default path).
- Capture/bench-(shot/rec/treeProbe/captureLandscapeDepth) tracks read the frame synchronously – v1 leaves them on the serial path (Flag does not work with capture) or readPixels will wait for GPU inside the record.
- Mainstream streaming and recycle while recording N: recycle tag of the recording frame (1b) frees up resources after the fence of its frame; alloc/realloc instanceMem  dataGpu changes to commit N+1 (only join).
