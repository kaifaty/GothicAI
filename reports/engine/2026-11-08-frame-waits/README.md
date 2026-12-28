# Frame expectations and animation tail - second circle 2026-11-08

Second round of optimization of the frame according to the plan from [research idiosyncratic](research.md): markup (0) step and edits that do not change the picture (steps 1–4). The study looked for techniques of the demoscene, Olympiads and assembly competitions. Conclusion: Expectations between CPU and GPU pay off and extra work, not manual tricks. Five of the researchers' notes are in [`research/`](research/).

**Mainstream.** On PC, the frame became a quarter shorter: a consecutive cycle of melee shadow bodies took 2,8 ms from the 10. On Mac, the interior no longer waits for GPU when recording a frame. SSAO it does not rest on registers and not in memory of the first iteration, but on different turns of samples at neighboring pixels. So the next step is to deinterle.

## Outcome

Mac M1 Pro, 3456×1918, frame in ms, average / p95. Order A B A: `i0` - markup without edits, "all" - the tree of this PR.

| Place | `i0` | Steps 2 and 4 | All right |
|---|---:|---:|---:|
| Market | 15,43 / 17,08 | 15,41 / 17,02 | **15,24** / 16,78 |
| Forest | 19,14 / 20,87 | 19,15 / 20,93 | 19,18 / 22,16 |
| Interior | 19,77 / 20,73 | 16,43 / 17,72 | **16,44** / 17,51 |
| Night harbor | 13,60 / 15,89 | 13,36 / 15,58 | **13,20** / 16,58 |

Ryzen 3950X and RTX 3080, Vulkan, base and branch #986 in a row  9,99 → **7,61**, 9,54 → **7,21**,  9,70 → **7,38** ms.

In the forest and night harbor, p95 on Mac rose by 0,7–1,3 ms at the same average and same median. It came with #986but work on CPU no more. In the slowest 5 % of frames, the animation became shorter on 1,3 ms  `fence_poll` fence waiting has increased from 11,9 to 13,1 ms `present` – from 1,6 to 2,8 ms. CPU before finishing the frame, which rests on GPU, and then longer waiting for free drawable. The run with body reconciliation (CPU is again occupied longer) gives the same p95. The pace of personnel on Mac is a separate step.

## What's in

| Step | Change | Outcome |
|---|---|---|
| 0 | Profiler zones: `animation_npc_pass`, `melee_shadow`, `melee_contacts`, `interactive_animation`, `logical_body_sync` inside `parallel_animation`; `pfx_prepare`; `upload_wait` — waiting for synchronous buffering Metal.  `Fog-occlusion` tag at the mask of fog shadows; `JIVAT_GPU_SKIP` misses the gaps (`ShadowMap#1`) | markup, frame doesn't change |
| 2 | The particle decal buffer is updated without waiting GPU (`updateAsync`, `pfxbucket.cpp`) | Mac, interior: `upload_wait` 11,3 ms → 0,  19,77 → 16,71 ms (−3,0 ms); with step 4 — 16,43 ms |
| 3 | Close-range shadow bodies are posed in a parallel animation aisle, the body is on the owner's slot, not linear `find_if` ([#986](https://github.com/kaifaty/GothicAI/pull/986), Claude performer, review Codex) | Ryzen: `melee_shadow` 2,74 → 0,30 ms frame 9,99 / 9,54 / 9,70 → 7,61 / 7,21 / 7,38 ms. Mac: 1,73–1,90 → 0,27–0,30 the picture does not change - it rests on the GPU.  `JIVAT_MELEE_SHADOW_CHECK=1`: 7,2 million bodies, discrepancies 0 |
| 4 | Mask shadows of fog with an empty map of the sun (the sun below `Camera::minShadowY`) is considered without reading the map: the `fog3d_empty.comp` variant with zero, which cleared the map | Mac:  compute block with 0,93–0,98 → 0,68–0,69 ms at night and in the interior; night Harbor shot 13,63 → 13,40 ms. The map is drawn in the day, the way is the same |
| 1 | Precise early output of SSAO blur when AO of the entire tile with the rim is the same: blurring the normalized weight of the constant input gives the same input |  SSAO 4,45 → 4,29 ms, 15,40 → 15,25 ms; wood and interior without changes - there are few flat tiles |
| — |  Ryzen booth: Sources in general `perf-stand` are copied from the content and over time copy (`rsync --checksum --no-times`) | previously, changing the work tree might not have reassembled the changed files: `rsync -a` kept them old, and ninja considered objects fresh. So first freeze #986 on Ryzen base-up |

The first version of the early exit read first only AO rim, and the depth - the second pass after the barrier. It was slower at 0,2–0,3 ms in the woods and interior: two readings stopped going at the same time. Entered the option with a single pass, in which the scatter check is only before the blur itself.

## Price list of the second round

Mac, 100 %, `JIVAT_GPU_SKIP`, how much ms the frame drops. Base - the average of two runs of `i0` (markup without edits): 15,43 market, 19,21 forest, 19,74 interior, 13,63 ms.

| Mark | Market | Forest | Interior | Night harbor |
|---|---:|---:|---:|---:|
| `Fog-occlusion` (fog-mask) | 1,00 | 1,05 | 0,77 | 0,85 |
| `Fog-LUTs` (LUT species) | 0,39 | 0,29 | 0,28 | 0,34 |
| `ShadowMap #1` (long-cascade) | 0,90 | 1,51 | −0,11 | −0,37 |
| `ShadowMap #0` (near-cascade) | −0,22 | 1,20 | −0,07 | 0,00 |

The fog shadow mask is more expensive than the LUT species, and the previous price list attributed both prices to the same label. With an empty map, the mask still stands around 0,6 ms: 32 step beam and recording remained. Negative numbers of shadow cards at night - noise: the cards are only cleared there. In a market without a near cascade, the frame is no faster: under it was the work of SSAO, which now remained open.

## What's the point SSAO

 `ssao.comp` variants are only for measurement, the view is broken ([patches](probes/)). Mac,  SSAO encoder time along with blur, MS.

| Variant | Market | Forest | Interior | What changes |
|---|---:|---:|---:|---|
| `e0`: sampleless | 1,97 | 2,45 | 1,42 | floor: prologue, normal, netting reset, blurring |
| `e1`: first iteration (4 of the sample) | 2,81 | 3,40 | 2,23 | |
| `i0`: playful | 4,50 | 7,79 | 5,97 | adaptive |
| `eF`: all 8 iterations in all groups | 9,35 | 9,91 | 8,48 | |
| `eF2`: all iterations, samples read the center | 5,70 | 7,27 | 5,31 | snuffed out |
| `eFG`: all iterations, one turn per group | **5,12** | **6,44** | **4,18** | sluggishness |

The first iteration costs 0,8–0,95 ms, not 2,3–2,6 ms, as the study estimated. The main time is spent on the following iterations: 1,7 / 4,4 / 3,7 ms. When a full pass is taken, one turn per group saves 35–51 %, more than reading one depth in the center. So, it is not the amount of memory read, but the fact that neighboring streams with white rotation `wangHash` read different lines of cache and diverge along the branches. This is the argument for the deinterleav (point 11 of the plan): each layer has one rotation. Depth Mips (point 6) - second move.  E0 iteration histogram not removed: `e0`, `e1` and `eF` variants answer the same question.

## Type

All the changes are accurate in construction. A normalized blur of the permanent input gives the same input, and an empty map Depth16 sampled nearest read 0.  `perf-shot` images do not prove this, but they do not refute it either. Two runs of the same build differ in 57–63 % pixels in the day and 19 % in the interior: wind, NPC, clouds. The variations with edits lie within this scatter both on Metal and on the Vulkan. No need for a video for acceptance: the view does not change.

Vulkan, RTX 3080, markup and the result of steps 1, 2, 4 in a row: the 10,05 → 10,12, forest 9,68 → 9,60interior 9,72 → 9,81 ms - no changes, the frame rests on the CPU. Step 3 - higher.

## Measurement method

- Mac M1 Pro, 3456×1918 (100 %), `scripts/perf.sh` with `JIVAT_GPU_PASSES=1`, assemblies RelWithDebInfo with profiler, by running on the option order A B C D D C B A. The run waits for GPU below 30 % and the load below 12 and goes into repetition if the market is longer than 19 ms: on this night Mac shared assemblies of Xcode and Codex other sessions.
- Ryzen 3950X  RTX 3080, Vulkan, base and variant in a row. Comparing the time-spread runs is not possible.
-  Mac simultaneously ran an incomplete first-circle diagnostic series from another working tree. Two games have started together twice, such runs thrown away. Then the series alternated: this circle began to run seconds after the end of someone else’s, and that series needs a minute of silence.

## It didn't go in

-  `JIVAT_PSO_STATS` flag not added: registers and spills take a separate sample on this Mac (`research/apple_gpu_low_level.md`). Private API is not in the game.
- Build with `-fno-semantic-interposition`, ThinLTO and PGO (5) – a separate step.
- Next, on the expected win on Mac: SSAO 2×2 or 4×4 deinterly with acceptance by video; cheaper mask shadows of fog (about 1 ms during the day); depth-mip SSAO. On PC after #986 frame 7,4 ms: Next comes `world_logic` and `tick`.
