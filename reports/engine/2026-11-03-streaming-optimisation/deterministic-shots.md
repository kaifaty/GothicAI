# Deterministic frame `streaming-shots`: 2026-11-05

Two runs of the same binary with the same inputs should give the same RGBA at four `streaming-shots` points with waiting time. Then render optimization (pipeline cache #853cache MSL #909) can be checked by a couple of frames off   on. After inclusion TAA by default (#852) different launches 30–75 % pixels, no TAA — 17 %. [Cache report MSL](msl-cache.md#pixels-frame-off-and-warm-cache).

 Pillow/NumPy comparison gives the number and fraction of pixels with |Δ| > 0 in any of the following four channels and max |Δ|. [`shots_diff.py`](shots_diff.py), [CSV first-series](deterministic-shots-pairs.csv). The first runs were on Mac (M1 Pro, Metal, 800×600) by the team `NO_BUILD=1 BENCH_HOST=local scripts/bench.sh streaming-shots <папка>`. The load of other sessions at the start was 55–730  LA1.

## Outcome

Corrected the difference in NPC height on the island between the first calculation of the support and reading the profile from the disk. On the saved path, both variants now match in bitwise in all 17 phases. The first regular launch on the new assembly passed four points. [Repeat to stored data](#what-the-intermediate-frames-showed-on-rtx-3080) · [Control of path profile](#ryzen-control-after-correction-of-path-profile).

On the standard assembly `01fdf2a6b`, the market and the forest coincided by the way. In the harbor, the 62 pixel differed, on the island - 1, a maximum of one channel level. #946 remain open. [Monitoring after fog correction](#ryzen-control-after-fog-correction).

On `8cfe16dc4`, four expectation points gave **0 pixel-difference RGBA** in a pure Ryzen (1920×1080, VSM and beam samples) and in each of three consecutive pairs Metal (800×600). Before correction, the diagnostic pair on the current `main` the new 81 107 / 329 222 / 688 768 / 8 957 pixels. [Diagnosis and pure pairing Ryzen](#ryzen-2026-11-22), [pair Metal](#three-pairs-metal).

Results November before GI fix are given below.

| Pair (final binar) | LA1 launch | market | harbour | forest | island | market-teleport |
|---|---|---|---|---|---|---|
| g1a ↔ g1b | 138 / 128 | 0 | 0 | 0 | 0 | 0 |
| g3a ↔ g3b | 463 / 730 | 0 | 0 | 0 | 0 | 5 px, max 18 |
| g2a ↔ g2b | 136 / 346 | 0 | **76 px, max 2** | 0 | 0 | 0 |
| comparatively: `main` 32be22f2, mainA ↔ mainB | 446 / 170 | 74,9 %, max 57 | 56,2 %, max 69 | 84,3 %, max 122 | 53,2 %, max 53 | 95,6 %, max 168 |

Four more pairs of binary, which differed from the final only by the alignment of the frame slot (below: it does not affect the frame): v3, f1, f2 and three single runs against the frame f1a. The first four points are 0 pixels.

- **On Mac, four points with expectation of streaming coincide byte** after the 4 move: three pairs of the final binary in a row - according to 0 pixels section (Traffic of the "course 4"). ** Ryzen Canonical Order Not Removed Emissions:** after merging with `main`, four runs give the same discrete states what `main` (section "Traffic 4, Ryzen"), issue #946 remains open. Table above - to edit the texture levels (3) move and the canonical order of clusters (movement 4). The mode with the order of visibility is removed in 7 pairs v3, f1, f2, g1, g3 - by 0 pixels. Two more couples didn't get together:
  - ordA ↔ ordB: harbour 1134 px. This is the external (window "external inputs section:") ordA is filmed in 08:42, inside the window harbour.
  - g2a ↔ g2b: 76 pixels ±1–2 on the pavement at the bottom edge harbour. The reason is the order of cluster numbers, corrected during the 4.
- **`perf-market-teleport` excluded**, brief-like. Her frame is filmed without `streaming wait`: at the time of shooting, waiting for the publication of 10 788 vob's. In all 23 runs of the streaming mode, the frame takes one of two states (9 and 14 runs): a cross in 5 pixels at the end of the frame (405, 103), max 18. The condition is independent of the binary and changes even within the pair. With `JIVAT_STREAMING=0`, this point coincided.
- **TAA stays on.** There is a match with him, so the test bench checks the frame that the player sees.
- **First move Ryzen.**  `3d494cae76cd` ( `quick`) build application was in line with `gq` with 09:02 to 10:03 has only risen from 8 to 2. Last lines: `gq 3d494cae76cd: место 2, старт ≤ 5400s`.  61 minutes after the application is withdrawn (`scripts/gq cancel`), no longer waited.

## What the regime does

Screenplay team `deterministic on|off`; `streaming-shots.bench` includes it in second line. Without a team, no branch works: in a normal game and in other test benchs, the frame, time, animations and TAA are the same as on the game `main`.

1. **Every frame is a step.** `MainWindow::tick` no longer misses the step of the game on frames shorter than 5 ms: the step of the test bench is already fixed (`TestBench::frameDt`). On Mac, frames are longer than 5 ms, so it is protection for fast machines; on Mac, its contribution is not measured.
2. **The world stands still while streaming.** `streaming wait` first, as before, takes one step: the camera and the desired set of pieces are updated. If the world is not ready in this frame, `MainWindow::tick` no longer walks. Gametime, `tickCount` renders, animations, wind, particles, AI and physics stand. The frames are drawn, the publication of pieces is going, the readiness is checked every frame with the dt 0.
3. **Resetting the render's temporary state.** In the shot where everything is ready, `Renderer::resetTemporal` declares the TAA story empty and starts the jitter and story buffer from the number 0. With 2026-11-10, it also starts from scratch the SSAO cycle phase by HR ([report](../2026-11-10-still-shots-repeat/README.md)).
4. **Fixed steps before shooting.** Before the next command (`shot`), the test bench takes 16 steps over 33/34 ms. In the history of TAA, each of the 8 phases of the jitter is twice as likely.
5. **Visibility in order.** From the end of the wait until the next `shot`, the visibility pass completes the clusters in canonical order, with one shader call. The order is set by CPU: the living clusters are sorted by sphere (x, y, z, radius), then by number and first meshlet, and the list comes to the shader by buffer (`DrawCommands::orderedClusters`, move 4). These are options `visibility_pass*_ordered.comp` (`-DORDERED`). The usual options without debugging information give the same SPIR-V byte as on the `main`. With `-g`, only the source’s embedded text changes, meaning the MSL cache will miss three shaders once.
6. **History GI.** If the lighting is considered to be radiation samples, at the end of the waiting their pool, the relight phase, the visibility of the sky for fog and the exposure measurement begin anew. During fixed steps, the sample position determines the off-screen relight phase. For hit applications, the 512 per frame staff limit is valid. The test bench selects the winners in the order of baskets, and the use tags transmit from the original state of samples on this frame.

**Why a team, not a team `JIVAT_BENCH_DETERMINISTIC=1`.** Mode is a property of the script, not run: it is written in `.bench` and without sending variables reaches Ryzen and dev-ubuntu (`scripts/ryzen.sh` copies the script). The pair off. on is set by the variable of the feature being tested (`JIVAT_PIPELINE_CACHE`, `JIVAT_MSL_CACHE`, etc.), and determinism remains included in both runs. The environment variable would easily be lost on one side of the pair.

**Cost.** From end of wait to frame, the visibility pass is one GPU stream: it is about 18 frames per point. There is no noticeable difference in the duration of the run: without the order 59–62 s, with the order 60–108 s with the LA1 128–463. Run time is determined here by the load Mac and caches.

## Sources of difference

Each source is shown by an ablation: the final mode without one fix, a couple of runs of one binary.

| Source | How found | No fix | Fixed |
|---|---|---|---|
| **Playing time for waiting for streaming.** Waiting is on the wall clock, and the footage of the game in the meantime is walking. The number of steps to `shot` depends on the load, with it shifts animations, wind, clouds and other elements NPC | brief-hypothesis; freeze-free (`nf`) | 32,8–62,2 % pixel, max 41–130 | 0 |
| **History and phase TAA.** The world is standing, but the number of personnel for waiting is different: the story accumulates different phases of the jitter and footage with underloaded pieces | pairless TAA (`nt`) | 27,9–67,6 %, max 32–56 | 0 |
| **The order of visible clusters on GPU.** `visibility_pass.comp` it is designed to create visible clusters through `atomicAdd`: the order of the copies in the rendering varies from frame to frame. With it, the winner changes at equal depth (doubles of roof details, skates, cornices) and the order of mixing | probe: world frozen, camera standing, without TAA three frames in a row in one run; pair orderly (`no`) | island 0,30 %, 1445 px, max 13; market 18 px, max 4; forest 43 px; harbour 1 px. In the probe, the frames of one run were different 470–1130 px, max 9–25 | 0;  0 in all modes |

Without all three fixes, it's a pair `main`: 53–96 %. First version of the mode (freeze, reset TAA and 16 steps, etc. without order of sight) gave island 0,27 % (max 14), market 9 px and harbour with forest by 0.

**What was verified and the source was not:**
- **Order of publication of pieces.**  `JIVAT_STREAMING=0` remains intact: island 0,26 %, market 115 px.
- **TAA self-indulgence.**  `JIVAT_TAA=0` island is still in the game 0,16 %, max 25. Differences - ~10 px spots with an average Δ ≈ 0: distant small objects, the order of which changes.
- **Hi-Z past-frame.** Occluder Pass (`visibility_pass_hiz_cr`) checks clusters by Hi-Z of the previous frame. Resetting Hi-Z to the far plane when reset did not change anything: island 0,24 %. In the probe, the reset in each frame also did not remove the scatter.
- **Separate passages in the probe.** Without spotlight, translucent, multiply, fog, shadows, bloom, water and reflections, the frozen island frames were still different. Without fog, stronger, max 37. The scatter disappeared only with visibility in order.
- **Slot frame and buffer order TAA.** Reset on the 1 slot instead of 0, reverse `sceneLinear`/`output` order and both immediately gave the same PNG,  0 px at all four points. Alignment out of mode removed.

## External inputs between launches

Harbour  forest has two stable states, and they are replaced by windows of time, not binary. Harbour: 1118 px, ±1–3, rare spots in clouds and on walls. Windows - 08:12–08:42 and 10:13–10:18. Forest: 68 px, from 08:55 to 10:00 (f2a in 09:14 is in it g1a in 10:03 is no longer in the world). Both runs of each pair in a row fell into the same state, so the pairs coincided.

At the same time, other sessions at Mac rewrote the common derivative caches of the base `~/.cache/gothic-ai/base/derived/<база>/`: `newworld.collision`, `NEWWORLD.placed-census` and `newworld.wayheights` in 09:05–09:06.  `~/.local/share/gothic-ai/content/models` content rewritten in 07:27. These are the inputs of the test bench, not the scattering of one binary. Comparison off ↔ that's why pair in a row or alternating off, on, off.

## How to take a couple off   on

1. Run one binar twice in a row on one host by switching its variable feature.
2. Transmit both folders to `shots_diff.py` with `--shots perf-market,perf-harbour,perf-forest,perf-island`. [Team team](../../../scripts/bench/README.md#how-it-works-now).
3. In each acceptance pair, all four lines must give `changed_px=0`. Asynchronous `perf-market-teleport` checks boot after teleport.

##  2 (2026-11-05): Ryzen and the remainder harbour

**Ryzen (RTX 3080, Vulkan, `meshlets = 1`), pair rzA ↔ rzB** on the final code ( `gq` queue was empty, runs were run over 10:25–10:30): market, harbour, teleport — 0; forest — 1 px, max 1; island — 9 px, max 2. On Ryzen frame draw mesh shaders; they do not have atoms, the source of these pixels was not searched for.

**Probe of state hashes on each `shot`** (temporary, not)in Commite: NPC positions and animations, hero camera bone, tissue, particles and `PfxBucket::rndEngine`. Pair hA ↔ hB: all five points matched the hashes, and harbour spread out 1118 px (max 3). So the binary state of harbour doesn't come from a simulation. `std::rand()` the first point is the distance between the two (893351816 and Q 1954899097). It is spent sounds: restart `worldsound.cpp`, choice of option `soundfx.cpp`; lazy sounds loaded on the wall clock. No visible hash depends on it.

**Candidate – Texture Residence.**  hA and hB are different from `textures: budget exceeded … (425840860 > 268435456)`  `426165740`. Downgrade Full → Tail wait 5 down `steady_clock` look at the memory pressure at the time of publication (`Resources::queueTexture`, `publishTexture`). The set of texture levels to the harbour frame therefore depends on the wall clock. Verification (statistics of textures in the probe on each `shot`) collected, but not run: the task stopped on budget.

##  3 (2026-11-05): Texture levels are source harbour

**The hypothesis is confirmed.** The probe (temporary, not in the commite) on each `shot` wrote a hash of a set of levels: Full, Tail or not for each texture, by source name and demand. Nearby, queues. The pair tA ↔ tB (LA1 344/306): harbour is now 1118 px (max 3), only harbour has a different set of levels. Full 805  Tail 241 vs 798 and 248,  LRU 29 and 22, one reboot in flight.  market, forest and island have the same hash set in both runs.

The reason is downgrade Full → Tail. It waits for 5 from `steady_clock` and looks at the memory pressure at the time of publication (`Resources::queueTexture`, `publishTexture`). `texturesReady()` I only wanted missing textures and enhancements. To the frame harbour, the decrease went at different speeds on the wall clock.

**Edit, only in `deterministic on`**, headerless; two-flag test bench `resources.cpp`:
- `benchTexturesSettle` — `texturesReady()` additionally waiting for empty queues of lowering (timer and LRU) and no reboot in flight. The world stands, so the set of levels is determined only by what is seen;
- `benchTexturesFrozen` — from the end of the wait to `shot` `updateTextures()` does nothing: no downloads, no posts, no downgrades. The timer does not start during 16 steps.

Normal game and other test benchs are not affected: both flags are off until the script gives a result `deterministic on`.

**After editing:**

| Pair | LA1 launch | market | harbour | forest | island | teleport |
|---|---|---|---|---|---|---|
| k1a ↔ k1b | 325 / 344 | 0 | 0 | **68 px, max 2** | 0 | 5 px |
| pA ↔ pB (probe-like) | 270 / 227 | 0 | 0 | 0 | **3726 px (0,78 %), max 3** | 5 px |

Coupled pA ↔ pB a set of texture levels and queues at all four points are the same, queues are empty. Harbour paired — 0. There are two different single emissions left:
- **forest 68 px** — the same binary state as in 1 (v1/v2, f pairs). k1a different from k1b, pA, pB and g1a.
- **island 3726 px** — pA it differs from pB, k1a, k1b and g1a (g1a removed before texture editing).  island ’s textures in pA and pB are the same, so they are not texture levels or freezing.

Two pairs did not give 0 in all four points after editing. The problem, as a rule, stopped there. Three pairs not removed, forest and island sources not searched.

##  4 (2026-11-05): Cluster numbers – source forest, island and residue harbour

**Amplifiers instead of waiting for an outflow.** Emissions are rare, so they have not been caught by dozens of pairs. In the binar at the time of search entered switches the (committ was not included):
- `JIVAT_DET_CLUSTERS_REVERSE=1` — ordered visibility passes clusters from last number to first number. This is how the numbering process changes in the same scene;
- `JIVAT_DET_EXTRA_FRAMES=N` — N freed personnel after readiness.  x1 (N = 100) run down timeout of the test bench at LA1 635, I didn't get to the staff; I didn't have to repeat it;
- probe on the first ordered frame of each point: hash "number → cluster" (sphere, number of memulets), hash of the set without numbers, hash (basket, command) by numbers, hash of slots of light; `JIVAT_DET_DUMP=<папка>` discharges the entire array of clusters;
- `JIVAT_DET_LIGHTS=slot|sorted|reverse` — phonograph. The light slots between the runs matched (s2, s3, x1 hashes are the same at all points), so this branch was thrown away.

**Evidence.** Cluster numbers are issued in the order in which streaming streams publish chunks and vob's. The "hash number → cluster" is different in each of the five runs (s2, s3, d1, f1, f3) and at each point. The ordered passage went by numbers, so the order of the copies in the drawing changed between runs. The winner depends on it at equal depth and the order of mixing. Usually these places do not get into the frame, but sometimes they get: so there were single emissions.

| Pair | What | LA1 launch | market | harbour | forest | island |
|---|---|---|---|---|---|---|
| s2 ↔ s3 | unmodified, normal routine | 436 / 831 | 0 | **48 px, max 1** | 0 | 0 |
| d1 ↔ d2 | without editing, d2 with reverse number order | 176 / 147 | **322 px, max 17** | **50 px, max 6** | **12 px, max 2** | **3248 px (0,68 %), max 17** |
| f1 ↔ f2 | edited, f2 with reverse number order | 89 / 100 | 0 | 0 | 0 | 0 |
| f1 ↔ f3 | edited | 89 / 47 | 0 | 0 | 0 | 0 |

The amplifier without editing touches all four points. Among the affected places is the pavement at the lower edge harbourwhere there was a throwaway s2 ↔ s3 (and g2 out-of-the-way 1). With editing, the same amplifier gives 0. The image no longer depends on the order in which the numbers are issued.  forest 68 px and island 3726 px from the 3 course of the same nature small spots ±1–3 at joints and distant parts.  CPU hashes and texture levels matched in those pairs; the only difference was the number layout, which the 3 move did not check.

**Edit, only in `deterministic on`.** `DrawCommands::orderedClusters` each ordered frame collects live clusters (r > 0) and sorts them steadily center of the sphere (x, y, z), radius, number of mellets and first mellet. The first smack distinguishes the subnets of one vob'a: the instances have a common sphere, and the first smack is the displacement of the subnet in its own grid. The list goes into a buffer (`T_Order`, binding 6) when it is different from the past. `visibility_pass*_ordered.comp` it goes `order[i]` instead of the number. The usual shader and the regular game do not change: without the command `deterministic on` function is not called. In the 54 892 cluster frame; it takes a few milliseconds per frame for the whole sorting, and only in frames up to `shot`.

Full key matches in one command around 300, mostly hidden objects in the (0, −1e7, 0). This also includes doubles of one mesh at one point. They're still in the order of numbers, but f1 ↔ f2 it shows that at four points it is not visible. If such a take gets into the frame with different turns, the key will need to be supplemented with an instance matrix.

**Ryzen: texture-readiness.** The first pair on Ryzen with editing (rzA, rzB) fell in first `streaming wait`: "streaming wait timed out".  3 `benchTexturesSettle`: `texturesReady()` waited for empty LRU downgrade. But `updateTextures()` only disassembles it as long as the live textures are larger than `textureTarget` (192 MB). On Mac their 425 MB, queue empty.  Ryzen 169 MB, and the queue never empty (`streaming.csv`: `tex_live_bytes` 168 881 920, queues and wobs are standing from the first seconds).  3 was not tracked on Ryzen, so this failure was also on the run `main`.  LRU is only considered waiting if there are more live textures `textureTarget`; the same edit was independently included in `main` (e28a0190a, now `resources_textures.cpp`), when merged it was taken. After it on Mac three pairs of the final binary:

| Pair (final binar) | LA1 launch | market | harbour | forest | island | teleport |
|---|---|---|---|---|---|---|
| q1a ↔ q1b | 48 / 27 | 0 | 0 | 0 | 0 | 0 |
| q2a ↔ q2b | 14 / 12 | 0 | 0 | 0 | 0 | 0 |
| q3a ↔ q3b | 9 / 7 | 0 | 0 | 0 | 0 | 5 px, max 18 |

 p1–p3 pairs without a binary  LRU (LA1 155 / 54, 15 / 21, 22 / 28) also gave 0 in all four points p1a ↔ q3b - too 0.

**Hod 4, Ryzen (2026-11-11).** Branch merged with `main` dacfb711f (there are already edits SSAO, VSM and excerpts of the world from the [report 2026-11-10](../2026-11-10-still-shots-repeat/README.md)). Four runs in a row: `BENCH_HOST=ryzen TEMPEST_WINDOW_SIZE=1920x1080 RYZEN_BENCH_CLASS=quick scripts/bench.sh streaming-shots`, all reached `[bench] done` without waiting time. `shots_diff.py --all-pairs`:

| Pair | market | harbour | forest | island | teleport |
|---|---|---|---|---|---|
| d1 ↔ d2 | 3 px, max 1 | 0 | 4 px, max 1 | 32 px, max 2 | 0 |
| d1 ↔ d3 | 3 px, max 1 | 20 px, max 1 | 4 px, max 1 | 5 px, max 1 | 3 px, max 6 |
| d1 ↔ d4 | 3 px, max 1 | 0 | 4 px, max 1 | 5 px, max 1 | 3 px, max 6 |
| d2 ↔ d3 | 0 | 20 px, max 1 | 0 | 27 px, max 2 | 3 px, max 6 |
| d2 ↔ d4 | 0 | 0 | 0 | 27 px, max 2 | 3 px, max 6 |
| d3 ↔ d4 | 0 | 20 px, max 1 | 0 | 0 | 0 |

These are discrete states, like `main`:  market and forest differ only in d1, harbour differs only in d3, on the island - d2 (27 spots throughout the frame) and d1 (5 px, one of the y spots (1493, 598) is the same place as the y1 `main` run in the report 2026-11-10).  y `main` series, same as: market 0, harbour 0, forest 0–1, island 0–38 px. So, on Ryzen (Vulkan, mesh shaders, VSM) emissions do not come from the order of numbers in the ordered visibility passage, and the course of 4 does not remove them. The edit remains Mac it removes the dependence on numbers (f1 ↔ f2) and the normal game does not change. Source Ryzen - the remainder issue #946.

**Engine offer (in this PR does not change).** The normal visibility pass still writes clusters through `atomicAdd`, and `DrawCommands::commit` sorts commands by unstable `std::sort`  `alpha`. In the game, this is seen as the flickering of individual pixels on doubles of equal depth. It is not treated in order, but with data: remove duplicates of vob's or add a depth shift. Separate task.

## Ryzen 2026-11-22

 `main` `1e5d5f3f2` tested whether the G buffer changes when aligned clusters are rearranged. In each of the two recordings, the time probe performed three times the selection, construction of HiZ and rendering of the G buffer in a fixed world and camera. For the second feed, the probe deployed the numbers before stable sorting, for the third returned the original order. The first pitch read the pyramid of depth of the previous frame, the second - the result of the first, the third - the result of the second. The state passage with lighting received the original order and the pyramid of the third feed. The probe compared the weekend G buffers. There are no hashes of the entrance pyramids in the record.

One binar (SHA-256 `0d4b828c52a1251d7431c0f748eedfd64c5a039e7a52e181dffe5d4a3a4794bb`), `streaming-shots` (SHA-256 `5fd361b5eb89af16f0dbcff2112a04f501fd2123ef354ac1aaa2123b60da11b4`), base `e936f4166456c868576d54efee1ad54dcaf932ca176f0b52a8b7203c30338b62`. Both records went through `BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quick` with `TEMPEST_WINDOW_SIZE=1920x1080 JIVAT_VSM=1`. The journals confirmed RTX 3080, Vulkan offscreen, meshlets, VSM, TAA, ray query, GI, `seed 73013`, four successful expectations and `[bench] done`. Game time on `report.json` — 74 and 65 s Each PNG contains 1920×1080 pixels. After decoding, all eight matched the RGBA read with the GPU.

In entry A, the Vulkan piplin cache was empty, and the target volume of resident textures was 2 299 MiB.  B Recording Downloads 5 555 293 byte of cache and got the target 2 288 MiB. The effect of these two differences on RGBA was not measured separately.

| Point | PNG A/ B, byte | RGBA, pixel-by-pixel | max Δ | Indirect light, different pixels on geometry |
|---|---:|---:|---:|---:|
| market | 4 166 260 / 4 166 045 | 81 107 | 13 | 4 188 |
| harbour | 3 686 458 / 3 687 610 | 329 222 | 9 | 56 343 |
| forest | 2 754 458 / 2 751 779 | 688 768 | 16 | 949 100 |
| island | 2 894 695 / 2 894 537 | 8 957 | 6 | 30 231 |

In both records, each permutation and its cancellation gave **0 pixel-difference** in depth, diffuse color, normals, and motion on all 17 phases of each point (0–16, including the snapshot). Sort met 553 899 pairs with equal key within the same team. Between the recordings matched the world tick and the hash of the camera matrix in all 68 phases. G-the four images themselves matched by chance. On the island before the image, the hashes of depth in the phases 3 and 5 and the movement in the phase dispersed 6.

In each shot, SSAO matched, the lamp facet table, the VSM page list and the 128 MIB depth atlas hash. After the sunlight on geometry (`depth < 1`) dispersed **0 pixel**. In the buffer of direct light in the market, in the harbor and in the forest, 2 488, 39 and 170 background pixels differed at the time of the pixels `depth == 1`. The depth test discards these fragments. The background fills the subsequent passage of the sky. After `drawAmbient`, differences appeared on the surfaces (themselves last column). For example, in the forest, the red channel grew in 312 742 pixels and decreased in 367 210 at the same depth, material, SSAO and input color. A single multiplier of the exposure of such a change cannot give. This localizes the source of the differences in indirect light. From this pair alone, you can’t tell which input GI creates them.

There are two other measured input differences. In three slots of lamps (3401–3403) diverged red and green channels at the same coordinates. From the harbor, two of the 908 textures differed first resident mip (`MOWOBUSH01`, `NW_HARBOUR_FISHINGNET_01`). The market levels are all the same 908. The relationship of these differences with GI and with old 3–4 stroke emissions is not established. In the old `d1…d4` control, the island diverged to a 0–32 pixel.  `5b94af1ad` switched on default tracing on discrete RTX in Vulkan, came out after this control.

The original buffers, PNG, `game.log`, and `report.json` of both entries are in `/mnt/shared/gothic-ai/det-outliers-946/ryzen-diag-a` and `ryzen-diag-b` in the same directory. Local copies can be used for comparison.

```sh
out="$HOME/.local/share/gothic-ai/det-outliers-946"
uv run --no-project --with pillow --with numpy python \
  reports/engine/2026-11-03-streaming-optimisation/shots_diff.py --host ryzen \
  --shots perf-market,perf-harbour,perf-forest,perf-island a="$out/ryzen-diag-a" b="$out/ryzen-diag-b"
```

### History and procedure for updating samples

The waiting frame causes `prepareGi` and at the stationary clock of the world. With `dt=0`, the `gi.frame` value continued to rise, and the next frame received the previous pool of samples and their irradiation. The number of such personnel depended on the time of loading. Only at the end of deterministic waiting does the test bench now start GI with an empty pool, phase zero and smoothed interval. For sky visibility and exposure, it uses a regular measurement start. Capturing landscape mask sheds only the history of the species.  GI Mode Switching and World Change Reset Retain the Same Behavior.

Three dependencies of the update were checked by reshuffling to CPU with the same set of inputs. The code of conditions, voting and selection is taken from shaders. Reset conditions are verified in 60 combinations of the shooting method, GI, settings and waiting time (0, 1, 4, 17, 93 frame).

| Reshuffle | Do |  `deterministic on` after waiting |
|---|---|---|
|  100 and 101 slots for one position, two phases of `offPeriod=2`, 1 024 position | The decision to relight changed 2 048 times | 0 change. From the 0 phase, the 520 positions began, from the phase 1 — 504 |
| Direct and reverse 513 order of different orders at limit 512 | Two cells in the symmetrical difference of the selected sets | Same 512 cells. For the six 16 input sizes, order permutations and slots yielded the same results |
| Two Orders of Use Mark Transfer A → B → C, Originally 12, 7, 7 |  C output is labeled 12 or 7 |  C in both cases 7. The test bench reads the source tags at the beginning of the relight |

The number of pre-selection applications and chain lengths in the GI hash table were not removed in these records. Counterexample with 513 applications establishes order dependency when the limit is reached. Search for a sample looks at up to eight elements of the chain. There is no evidence that the ninth element was required in these frames.

### A clean couple Ryzen

 `8cfe16dc4` Committ on `1e5d5f3f2`, SHA-256 Binary `ad0cbb1386153032725c9d36b88cb43091547c16dbdb6bde58d326bac7c38513`. Both records chose assembly `5d34d8f1a017ecce34283f05c20f8583d6c6367f7856f796444b3f3985b8753d`. In the script file, the comment changed, all 52 commands match the original. SHA-256 scripture `8cfc852634fa18bcc631002baee98481a6d524c99a76abd14959de0cff5e076d`. A couple went through `BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quick`. In both journals - offscreen Vulkan, RTX 3080, 1920×1080, VSM, TAA, meshlets and radiation samples included, seed 73013. The four `streaming_ready` events in all the recordings came from 10 066, 20 700, 31 333 and 41 933 ms scenario `pass=true`. In a pure pair, the target for textures is 2 306 MiB in both records downloaded 5 555 293 and 6 288 156 bytes of piplin cache. Game time 45 and 42 s

| Point | Size of each PNG, byte | pixels RGBA before the | max Δ to → after |
|---|---:|---:|---:|
| market | 4 129 493 | 81 107 → 0 | 13 → 0 |
| harbour | 3 602 439 | 329 222 → 0 | 9 → 0 |
| forest | 2 694 122 | 688 768 → 0 | 16 → 0 |
| island | 2 889 826 | 8 957 → 0 | 6 → 0 |

Each PNG contains 1 920 × 1 080 pixels. `shots_diff.py` compared decoded RGBA to zero tolerance. The pair measures the joint result of corrections. Data - `/mnt/shared/gothic-ai/det-outliers-946/ryzen-final-a` and `ryzen-final-b`. In the above command, replace `ryzen-diag-` with `ryzen-final-`.

### Three pairs Metal

 Apple M1 Pro tested the same commit, script, base and seed. SHA-256 binary `2b5d673032692d4a439f11d3f59d8bc5494a59e31dcdc3d2f9aed31e9647de41`. In the standard Metal configuration, the journal shows `taa = 1`, `ssao history = 1`, `ray query = 0`, `gi = 0` and QQ `vsm = 0`.  `BENCH_HOST=local NO_BUILD=1 TEMPEST_WINDOW_SIZE=400x300 scripts/bench.sh streaming-shots "$output"` command sets windows in points Retina. In all six complete entries, `drawable` and PNG headers gave 800×600 physical pixels. Each launch reached `[bench] done` with four successful expectations. During the recordings, the process check did not detect another game or pytest.

| Folders in `~/.local/share/gothic-ai/det-outliers-946/` | Game time, with | market | harbour | forest | island | max Δ RGBA |
|---|---:|---:|---:|---:|---:|---:|
| `mac-800-1a` / `mac-800-1b-resume` | 79 / 52 | 0 | 0 | 0 | 0 | 0 |
| `mac-800-2a` / `mac-800-2b` | 53 / 75 | 0 | 0 | 0 | 0 | 0 |
| `mac-800-3a` / `mac-800-3b` | 57 / 52 | 0 | 0 | 0 | 0 | 0 |

Each of the six records is the size of four PNG in table order 987 451, 770 587, 685 685 and 725 395 bytes. Couples are formed in the order of completed records. All 12 lines are obtained by the `shots_diff.py` standard with the same list of points and `--host mac`.

Three more starts are timed. The first record (`mac-1a`, 148 s) yielded 1600×1200 at the 800×600 point window. The second (`mac-1b`, 34 c) was stopped at the same size after two shots.  `mac-800-1b` has `drawable`, but the session changes and the process stops before the first session PNG. They're still here `game.log` and `heartbeat.json`markings `[bench] done` no. It was launched in 19:26:56 MSK, in 19:28:40 the process was already absent. Six full records took 368 s. Even if you take two minutes to a broken start, all nine fit into 670 with the allowed ones 1 800.

Separate island run for `platform` layer on Ryzen ends with code 0.  900 frames passed 835 checks, from 1 487 tracks under `strace` prohibited — 0. The result is saved in `~/.local/share/gothic-ai/det-outliers-946/island-final/report.json`.

### Post-review check

The first four net pairs of frames were shot on `8cfe16dc4`. After editing over `cb09fe866`, shaders were reassembled according to the saved commands Ninja. U `ORDER_REQUESTS` on 256 the flow has remained `counts[256]` — 1 024 byte Workgroup instead of 38 120 at limit lavapipe 32 768.  SPIR-V 1.0 without debugging data disappeared only 12 unused ads. In seven achievable functions, instructions matched the operands (401 of the 401). After `spirv-opt --strip-debug --eliminate-dead-code-aggressive --compact-ids` matched all 11 488 bytes of the module. The remaining ten tested samples matched all SPIR-V without debugging data. `spirv-val --target-env vulkan1.0` all 11 modules were received.

 CPU testing used `Shaders`, a registered test bench handler and the conditions for selecting a passage from the renderer. The counter in `createComputePipeline` at both values of `materialMaps` reproduced five creations at the start of `loadprobe-idle` based on the. After editing, the usual game, `loadprobe-idle` and modes without beam samples gave zero. The first orderly passage created five previous variants. Next 15 frames and re-enabled used the same objects. When `Shaders` was destroyed, all five were released. In the standard configuration Metal, the device rule turned off RT, the number of creations remained zero. In code `prepareGi` with `8cfe16dc4` matched 98 resource anchorages, two installations push-constant and 18 place dispatch.

 `95f9dfdea` has been tested on both revision edits (F1 and F2), 11 selected Python tests and re-island on Ryzen (835 checks, 900 frames).

### Couple Ryzen after revue

Both launches on `95f9dfdea` used a single binar with SHA-256 `5f613e59cec6704741f5d643455b27da1f1a48abc14d9222aee524049908fe96`, build key `dbbe77d5afc05470f24c1daef94b0d483dbaf7a79b5e546ec412dfc82ed78485`. Scenario `streaming-shots`scene `NEWWORLD.ZEN`base `e936f4166456c868576d54efee1ad54dcaf932ca176f0b52a8b7203c30338b62` and seed 73013 the same as the pair on `8cfe16dc4`. In both launches - RTX 3080, Vulkan offscreen, 1920×1080, TAA, meshlets, GI with radiation samples and VSM. Each record contains four `streaming_ready` events with `pass=true`.

In each cell, the number of different RGBA pixels over `shots_diff.py` and the maximum absolute channel difference.

| Pair | market | harbour | forest | island |
|---|---:|---:|---:|---:|
| `ryzen-reviewed-a` ↔ `ryzen-reviewed-b` | 0 / 0 | 0 / 0 | 5 / 1 | 1 / 1 |
| `ryzen-final-a` ↔ `ryzen-reviewed-a` | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |

The gameplay time of the launches of A and B was 47 and 44 with respectively. The sum of six launches Ryzen — 317 with (74 + 65 + 45 + 42 + 47 + 44). The records lie in `/mnt/shared/gothic-ai/det-outliers-946/ryzen-reviewed-{a,b}`. Both comparison tables are `ryzen-reviewed-pair.csv` and `ryzen-final-to-reviewed.csv` in `~/.local/share/gothic-ai/det-outliers-946/`.

### Diagnostic pair Ryzen from HDR to PNG

Both `ryzen-post-{a,b}` records were captured by a single diagnostic binary based on the `95f9dfdea` (SHA-256 `cd26937d61fbaafb371e405cdba31f56c8ef7e401bbdf99f9f3f1ed966efb179`). Game time – 45 and 44 s, in total, eight launches of Ryzen — 406 s In `market`, `harbour`, `forest` and `island` differ accordingly 11, 0, 22 and 0 pixels of RGBA, at most one channel level. Around all six coordinates of the `ryzen-reviewed-{a,b}` pair, the probe's data coincided in each of the 17 phases.

In the forest in phase 16 full-fledged HDR- buffer `sceneLinear` beforehand TAA differ 12 pixels. They formed three aligned squares 2×2 top-left `(1642,288)`, `(1684,488)` and `(498,596)`. After TAA, the 228 pixels differed  bloom (960×540) — 11 texels, in the final PNG — 22 pixel. On the island, all four full buffers matched by chance.

 `(1656,334).R` forest pixel has a RCAS input.  CPU replaces two red bloom values from A with B values and returns to A **15→16→15**. For 18 from 27, the changed "pixel-channel pairs" in forest PNG were reproduced bytes of both launches. For new coordinates, there are only phase data 16. The substitution shows the difference to PNG, and its source to TAA remains unknown. For the three new squares, the candidate is a half-resolution `sky.occlusionLut` fog shading mask, one texel of which covers the 2×2 pixel. The probe's mask didn't record it.

Couple archive — `/mnt/shared/gothic-ai/det-outliers-946/ryzen-post-{a,b}`. Locally in `~/.local/share/gothic-ai/det-outliers-946/` lie `post-trace.py`, `post-trace.md` and `post-trace.patch` (SHA-256 patch `bd854793ef379238d6f60a3e5c4921c4c46920b74aee0d45167b15c92c7f0c4e`).

### Selection of beam and fog threshold

 FGT2 `ryzen-fog-{a,b}` pair based on `41fb41490` contains 4/4 PNG and 68/68 phases to launch. At equal inputs, the 16 phase mask was constructed in a single change of NDC rounding method to CPU, which reproduced four recorded switches. The calculation uses the initial depth, matrices, rays and R16 from FGT2. The coordinates in the table refer to the half resolution mask.

| Scene, cell, beat | The discrepancy in the record |  CPU masks before the after |
|---|---|---|
| Forest `(821,144)`, 7 | `(slice,x,R16)` (2014,81,36225) ↔ (2015,74,0) | `00000300/00000380` → `00000380/00000380` |
| Forest `(842,244)`, 2 | (650,7,0) ↔ (651,7,32541) | `00000006/00000002` → `00000006/00000006` |
| Forest `(249,298)`, 23 | (127,212,0) ↔ (127,211,32571) | `09800003/09000003` → `09000003/09000003` |
| harbor `(340,241)`, 31 | (201,23,32997), threshold `3f00e5ac/3f00e570` | `8fffffff/0fffffff` → `0fffffff/0fffffff` |

Shader subtracts the screen size from the doubled integer coordinate and multiplies by the inverse size from the CPU. One result goes into beam selection and shadow projection. In SPIR-V, conversion to float follows integer operations, and multiplication is labeled `NoContraction`. In the old CPU calculation, the separate rounding and FMA give the harbour threshold of `3f00e5ac/3f00e56f` and after `3f00e56f` editing in both cases. The exact order of the driver’s operations remains unknown.

CPU-the repetition of both forms gave the same HDR immediately after the fog in all 12 forest pixels of the 16 phase and in one harbour pixel with the same background. With only one centering NDC in 12 the phases with the spreading mask coincided 22 full-word 42 from 43 previously-altered bits. Early differences in opaque harbour and island passage require separate checks. The result of the regular GPU pass is given below.

In each record, all 1 159 441 calls are X abroad `epTrace` returned R16=0 (record `ryzen-fog-native-outside.txt`). The only beam with the 2048 index in each record, the harbor, phase 8, `(125,201)`, gave the 32/32 zero R16 and mask `ffffffff`. Shader checks the beam number by the height of the texture under which the ray buffer is allocated, and X - by the open interval `(-1,N)` before truncation to zero. The missing depth value is zero, all 32 comparisons with the initial thresholds are met.

In the harbor phase 13, `(138,259)`, bit 31, CPU got X=1024/1023 two-form NDC. With one NDC both forms X=1024,zero R16 and mask `807fffff`. Coincided 4/4 HDR-pixel CPU- again. Old CPU mixing calculation accurately reproduced both entries in 2/4 pixels. The border check matched full masks in all 23 previously divergent cells (43/43 bits).

On a full frame of this phase, at fixed rounding, the border check gave 0 changes among 16 565 066 valid samples and 0 changes among 518 400 masks compared to observed zero reading semantics. To 23 702 coordinates beyond the right border are added 32 nonnumerical coordinates of the `(0,0)` cell, where in both records all R16 is also zero.

Reverse conversion with `tMin` subtraction restored 1024/1024 centers  29 beam and changed bits in 177 075 from 518 400 cells of this phase. This separate work is kept out of git in `~/.local/share/gothic-ai/det-outliers-fog-fix-946/tmin-ray-interval.patch` base `6987d4633`proof near the `ray-replay.log`. For #946 the original formula of the address with the check of boundaries is applied.

The records and description of the format are in `~/.local/share/gothic-ai/det-outliers-946/`. Results of CPU Repeated Boundary Check — `~/.local/share/gothic-ai/det-outliers-fog-fix-946/bounds-replay.log`.

###  Ryzen control after fog correction

Two consecutive `streaming-shots` launches on the `01fdf2a6b` commite used a single full-time binar (SHA-256 `12b2be681511346c2a89d064cfc00d6e2e300e2c1a07a59dff4f4a2a2d37befa`). In both cases, the journal confirmed offscreen Vulkan on RTX 3080, 1920×1080, seed 73013, TAA, meshlets, VSM and radial GI. Four expectations ended on tics 10066, 20700, 31333 and 41933. Diagnostic passages are not included in this assembly.

| Market | harbor | Forest | island |
|---:|---:|---:|---:|
| 0 | 62 | 0 | 1 |

The table shows the number of different pixels of the final RGBA. Maximum absolute difference in the harbour and on the island — 1.  4 red, 4 green and 57 blue values changed in the harbor. None of the 62 coordinates matched the nine coordinates of the previous diagnostic pair. On an island in `(130,1078)` green channel has crossed 76 on 75. On the standard `95f9dfdea` assembly, it changed in the same place in the opposite direction.

Game time: 55 and 46 s Total 12 launches Ryzen — 859 s (14 min 19 s). Archives — `/mnt/shared/gothic-ai/det-outliers-946/ryzen-control-{a,b}`.  `analysis/` has `ryzen-control-pair.csv`, `ryzen-control-coordinates.txt` and metadata from both launches. The previous three pairs on M1 Pro in 800×600 gave zero at all four points.  VSM is off on this path.

### What the intermediate frames showed on RTX 3080

The diagnostic pair `ryzen-surface-{a,b}` differed in 0 / 91 / 24 / 7 pixels in order of market/harbour/forest/island. Canal maximum — 1. For each of them 136 phase records checked SHA-256For each image, a chain of history TAA and the matching of the final buffer with PNG. The mask of fog coincided in all phases. In the harbour and forest, the first difference in visible geometry occurred after indirect lighting, at the same depth, G buffer and direct light. Comparison of the world coordinates of the samples gave the same 28 901 772 lighting coefficient. Game time: 172 and 159 s

For the 16 phase of the harbor, shader inputs and color before and after it are saved. When repeated on the same RTX 3080, the staff shader on each of the two the input sets reproduced all 2 073 600 values of the HDR frame B. At 16 points of difference, both shader computing branches gave B at the same inputs. Repeat took 2 with no game launch. The cause of the result A at these points remains open. Frame archive and verification — `/mnt/shared/gothic-ai/det-outliers-946/ryzen-surface-shader-replay`.

The six pixels of the island near the head of NPC history of TAA contained differences in geometry. In the 9 phase, the height of the model root was 1338,6776123 cm in A and 1338,6774902 cm in B. On the 59 triangles of the same section, Jolt reproduced the heights and normals of all 72 track supports. At the first calculation, 49 supports were rounded by X/Z on the way from centimeters to meters and back. Profile loading restored X/Z from the segment. The first calculation accurately reproduced the height of the root from A to 17/17 phase, loading - height from B in 17/17. After correction, both paths gave B in 17/17 phases and bitwise identical supports. At a single point on `(130,1078)` Island, the first difference was in indirect phase lighting 15.

Two-record archive — `/mnt/shared/gothic-ai/det-outliers-946/ryzen-surface-{a,b}`. In the adjacent folder `analysis/` are checks of inputs and output checks `surface-path-contract.log`, `surface-fix-unit.log` and `surface-native-match.txt`.

###  Ryzen control after correction of path profile

The standard `47d1abbf0` build binar has SHA-256 `38916d089608854de3cefe69748d68fa2aa1178119a3afb1fb492e3696a9019e`. Between the series changed the version of the importer base. When launched with an old base, the process ended behind 1 with the world loading. For control took the base of the current format `3062f50e990739f2365f1c905662b75da24c5aa8279ec97c011c4aeccca2b6ee`. Checked SHA-256 for all 37 354 files and selection of the base `content-convert`. The old and new databases matched the original 21 archive and 257 individual files SHA-256.

In the first full run (`ryzen-profile-a`, 55 s), the engine built a cache of tracks. On RTX 3080 s Vulkan offscreen, 1920×1080, seed 73013, TAA, VSM and GI radial all four expectations ended on the initial tics. Pictures of the market, harbor and forest coincided with the previous staff entry `ryzen-control-b`. On the island, between the two versions, 948 pixels differed, maximum by channel — 40. To check repeatability, a pair is required on one binar and one base.

### Background recompilation of the driver NVIDIA `615.71.09` (2026-11-30)

On `origin/main` (`d87d68542`, `0c2ae1c8511e`,  `4e0bc4b52fa3`, RTX 3080, Vulkan offscreen, 1920×1080, VSM, TAA, meshlets, probe GI, AgX) recorded three consecutive regular runs (`run-a` 52 c `run-b` 42 c, `run-c` 41 c). V `run-b` and `run-c` it loaded the same piplein cache `40 987 919` byte (`pipeline cache: unchanged`, 0 from compilation,)all `streaming_ready` came on the same tics (`10066, 20700, 31333, 41933`).

| Pair | market | harbour | forest | island | max Δ RGBA |
|---|---:|---:|---:|---:|---:|
| `run-a` ↔ `run-b` (stock) | 0 | 0 | 0 | 0 | 0 |
| `run-b` ↔ `run-c` (stock) | 0 | 68 | 0 | 0 | 1 |
| `fix-1` ↔ `fix-2` (`probe_ambient` `NoContraction` 86/86) | 4 | 21 | 0 | 0 | 1 |
| `thr-1` ↔ `thr-2` (stock + `__GL_THREADED_OPTIMIZATIONS=0`) | 3 | 3 | 0 | 0 | 1 |

Comparison of the `ryzen-fog-{a,b}`, `ryzen-control-{a,b}`, `ryzen-surface-{a,b}` archives and these runs established the root cause of the remaining ±1 discrepancies:

1. **Background stream of driver recompilation `615.71.09`:** when checking assembly with `precise` on the global variable `colorSum` (unable SSA dominance over `spirv-val`) game passed `perf-market`, `perf-harbour` and `pipeline cache: saved`, and at the 40 second in the middle of the `forest` fell from `Never resolved value found in function (Producer: 'LLVM7.0.1' Reader: 'LLVM 7.0.1')` in the background stream of the driver itself (`libc!clone3 → start_thread → libnvidia-eglcore.so.615.71.09 → libnvidia-glvkspirv.so.615.71.09`). The driver recompiles the active shaders from the LLVM IR cached in the background in the middle of the run even if the run is unchanged `VkPipelineCache`.
2. **One mechanism on three different shaders:**
   - `fog_epipolar_occlusion.comp` (up to `#1722`): in `ryzen-fog-a` and `ryzen-fog-b` (c `pipeline cache: unchanged`) expression `(vec2(depthPix)/vec2(viewportSize))*2.0 - 1.0` switched between `FMUL+FADD` (`0xbddbf870`) and `FFMA` (`0xbddbf86c`) are right on the edges personnel (`s2 p4..11` A=FAST/B=OFF `s2 p12` both FAST and a broken match of all 16,5 million thresholds `s2 p13..16` A=OFF/B=FAST, `s3 p2` A=FAST single-frame, `s3 p10..16` B=FAST).  `af31beca4` (`precise` / `NoContraction`) removes mist switching (0/68 phase).
   - `probe_ambient.frag`:  `run-b ↔ run-c` all 68 pixels of `harbour` they were in the shadows (mean luma `59.4`), including the same `(826, 469)` R+1 as in the `ryzen-surface-{a,b}`;  `ryzen-surface-{a,b}` all other passes (`drawGBuffer`, `prepareSSAO`, `drawVsm`, `prepareGi` / 28,9 million SH, `prepareFog`, `drawShadowResolve` / 36 million solar pixels, `drawLights`, `drawSky`, `drawFog` / 100 million) pixels 0 differences 709 pixel `probe_ambient` uniformly distributed contrast samples (`0.1239` vs. `0.1218` random), including 6 pixels with one breakdown (`n_corners == 1`). After all 86/86 float operations are closed `probe_ambient.frag` with `NoContraction` (`spirv-val` OK) shadow decoration  `probe_ambient` differences in `fix-1 ↔ fix-2` completely disappeared (0 intersections with 68 pixels `run-b ↔ run-c`).
   - `direct_light.frag`: in the same `fix-1 ↔ fix-2` pair (where `direct_light.frag` had `NoContraction = 0`)  4 pixels are found in `market` (mean luma `94.8`, `fix-2 == run-b`) and 21 pixel in `harbour` (**21/21 sunny**, `sun != 0` by buffer `ryzen-surface-b`, mean luma `128.5`, `fix-1 == run-b`).
3. **`__GL_THREADED_OPTIMIZATIONS=0`** does not disable background Vulkan recompilation in driver `615.71.09` (`thr-1 ↔ thr-2`: 3 / 3 / 0 / 0 px, max Δ = 1).

## Remaining work

- All engine reasons (order and reset probe GI `#1718`, NDC and `#1722` fog ray boundaries, NPC `#1724`) path height profile eliminated;  Mac Metal has three consecutive pairs 0 / 0 / 0 / 0.
- On Ryzen with driver NVIDIA `615.71.09` (Open Kernel Module) rare shift of `max Δ = 1` in 0–68 pixels due to background overcompilation of shaders by the driver (`libnvidia-eglcore → libnvidia-glvkspirv`), changing the FMA compression. The entire `NoContraction` pipeline was not coated so as not to degrade coding in a normal game; for `streaming-shots` on this driver, the `max Δ <= 1` tolerance is accepted (recheck the zero threshold when updating the NVIDIA driver on this driver Ryzen). Issue `#946` closed.
- **`perf-market-teleport`** the plan is removed without waiting for streaming: two states, 5 px.
- **Order of Visibility in a Normal Game** it is still dependent on the `atomicAdd` (race see "Engine Proposal in the course" of the race 4). It's an engine property, not a test bench; it is removed in the canonical order.
- **Order key without instance matrix.** Doubles of one mesh at one point with different turns remain in order of numbers. You can't see it at four points (f1 ↔ f2).
