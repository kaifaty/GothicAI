#  1 step: the result is a scene of rays without a price CPU (9.11.2026)

Step 1 [tracing](README.md#steps). Code - two tasks from [draft 1b](step-1b.md):
- 1b-1 (#1037): TLAS with permanent memory and assembly inside the frame;
- 1b-2 (#1043): permanent object slots, landscape once, hash buckets, patches in frame.

1a - analysis of what reassembled the scene in the interior of each frame, he [step 0](step-0.md#reassembly-of-the-scene). Here is the `main` series after both tasks against [step 0](step-0.md).

## Summary

- **The CPU Tracing Prices Are No Longer.**
  - In the interior `-rt 1` is more expensive than `-rt 0` on 0,13 ms CPU, was +12,6 ms. `rt_scene` — 0,027 ms. was 11,3 ms.
  - Outside, the scene in the frame does not change: `rt_scene` 0,001 ms, no builds TLAS.
- **All the work of the rays goes inside the frame.** There are as many team buffers as there are no tracing. The sum of the marked passes coincides with the GPU of the frame to 0,01 ms.
- **The price of GPU, +0,65…1,4 ms in 1440p.**
  - Almost all of it is GI samples (0,52–1,2 ms) and their sample in `AmbientLight` (+0,2 ms).
  - Build TLAS in the interior goes in 43 % frames and costs 0,27 ms on 20,7 thousand copies.
  -  3080 traced frame - 3,1–4,2 ms GPU from 16,6 ms.
- **Step acceptance completed.** Exception - p99 of the fight "seat". There it is not comparable: in both versions, the frames are ripped by the logic of NPC in a fight, the scene of the rays in these frames is ≤0,01 ms.
- **What gives `-rt 1` a picture right now:** only old GI samples from the upstream (`-gi 1`, code marked `legacy`). The lamp shadows are left on VSM ([step 0](step-0.md)). The type of samples the user did not accept. Your GI is a step 2.

## Measurement method

- Ryzen, RTX 3080, Vulkan,  `perf.sh` build with profiler, `main` `9b983390f`.
-  2560×1440, `JIVAT_GPU_PASSES=1`, five test bench seats in 4 perspective.
- The options went through one: `-rt 0`, `-rt 1`, `-rt 0`, `-rt 1`. So the drift of the machine falls on both. In the table, two numbers through "/" - the first and second circle.

Storage records, `/mnt/shared/gothic-ai/perf-stand/runs/`:
- `perf-20261108T234958Z-72286` — `-rt 0`, circle 1;
- `perf-20261108T235622Z-77151` — `-rt 1`, circle 1;
- `perf-20261109T000123Z-87240` — `-rt 0`, circle 2;
- `perf-20261109T000803Z-95638` — `-rt 1`, circle 2.

## Frame

| Place | Frame `-rt 0`, ms | Frame `-rt 1`, ms | p99 `-rt 0` | p99 `-rt 1` | GPU `-rt 0` | GPU `-rt 1` | GPU `-rt 1` step-by-step 0 | `rt_scene`, MS: step 0 → step 1 |
|---|---|---|---|---|---|---|---:|---|
| market | 7,87 / 7,76 | 7,74 / 7,78 | 10,31 / 9,75 | 10,09 / 9,65 | 2,64 / 2,62 | 3,63 / 3,64 | 3,90 | 0,00 → 0,001 |
| harbor | 7,49 / 7,68 | 7,62 / 7,66 | 9,89 / 9,88 | 9,86 / 9,67 | 2,37 / 2,42 | 3,06 / 3,05 | 3,24 | 0,00 → 0,001 |
| forest | 7,35 / 7,48 | 7,43 / 7,60 | 9,27 / 9,22 | 9,00 / 9,80 | 2,50 / 2,49 | 3,75 / 3,75 | 3,94 | 0,00 → 0,001 |
| interior | 7,39 / 7,50 | **7,52 / 7,63** | 9,35 / 9,41 | 9,59 / 9,45 | 3,15 / 3,16 | **4,15 / 4,15** | 7,32 | **11,32 → 0,027** |
| fight | 7,63 / 7,99 | 8,12 / 7,98 | 9,55 / 11,05 | 17,88 / 12,33 | 2,46 / 2,47 | 3,85 / 3,85 | 4,04 | 0,00 → 0,001 |

In step 0 interior with `-rt 1` went 20,06 ms, now 7,52–7,63 ms. The frame still rests on CPU, GPU nowhere catches up with it.

## Passages, MS GPU (`-rt 1`, second round)

| Passage | market | harbor | forest | interior | fight |
|---|---:|---:|---:|---:|---:|
| GI everything (Alloc, Trace, HashMap, Lighting) | 0,72 | 0,67 | 0,86 | 0,52 | 1,20 |
| `AmbientLight` (`-rt 0` → `-rt 1`) | 0,06 → 0,26 | 0,07 → 0,25 | 0,06 → 0,26 | 0,05 → 0,29 | 0,08 → 0,29 |
| `RT-TLAS` | — | — | — | 0,27 (43 % of staff) | — |
| pass-through rate against GPU frame | 0,01 | 0,01 | 0,01 | 0,01 | 0,01 |
| corps-buffer (`-rt 0` → `-rt 1`) | 1 → 1 | 1 → 1 | 1 → 1 | 2 → 2 | 1 → 1 |

In step 0 the sum of passes in the interior lagged behind the GPU frame at ≈2,9 ms. It was an extra team buffer, 5,9 per frame.

## Acceptance ([step-1b.md](step-1b.md#acceptance))

| Conditions | Outcome |
|---|---|
| Interior: `rt_scene` ≤ 0,1 ms | 0,027 / 0,028 ms |
| Interior: CPU frame is no more expensive than `-rt 0` more than on 0,3 ms | +0,13 / +0,13 (ms 1080p — +0,05 ms) |
| Interior: there are as many team buffers as there are with `-rt 0` | 2,0 and 2,0 |
| Interior: the sum of passes converges with the GPU of the frame within ±0,3 ms | 0,01 ms |
| `RT-TLAS` ≤ 0,3 ms on ~21 thousand copies | 0,27 ms per 20,7 thousand (p95 0,30 in 1080p) |
| Street: p99 s `-rt 1` worse than `-rt 0` no more than 1 ms | the market, the harbor and the forest are no worse. Worst case: Forest in the second circle, +0,58 ms. Interior — +0,24 / +0,04. Fight - see below |
|  `render: rt scene` string is no bigger than reassembly of descriptors due to new buckets | in each location 1 `landscape` and 18–24 `bucket`, all when booted, to the measurement angles |
|  `interior` of `shot` coincides with the reference `main` | 0,036 % pixels, average 0,046, with `ENGINE.zMaxFps=77` ([why](step-1b.md#1b-2-done)) |
| Mac:  `rt_scene` has no expectations CPU | `rt_scene` 142,6 → 0,38 ms, it's not `upload_wait`  |

**Fight.** Long shots (25–80 ms) in this place are ripped by the logic of NPC in a fight: `world_logic` → `npc_full_tick`.
- The number of them does not depend on the option: in the first round `-rt 0` — 0And in the second one 30s `-rt 1` — 39 and 36.
- `rt_scene` in these frames ≤0,01 ms, there are no TLAS assemblies in combat.
- Therefore, the p99 of the place "battle" is the noise of the fight, not the price of the rays. Average frame: +0,49 ms in the first round, −0,01 ms in the second.
- The jerks themselves are a separate problem of NPC logic, tracing does not apply to the tracing.

## What the 1 move didn't do

- **Objects, NPC and fabric are not included in the ray scene**, as before. Moving vob (table, candle) enter: they are drawn as `Static`. Slots make the addition cheap, the change is worth the work on one object. People in the Ray Scene - a step of the 4 plan.
- **With `-rt 1`, the landscape is not loaded in pieces:** `World::streamLandscape` off, the world holds the entire landscape. The landscape is glued in two BLASAnd changing any piece of it reassembles both. To load, you need BLAS per piece. This is a separate step, without it, the inclusion of `-rt 1` by default loses the loading of the landscape.
- **Walking around the world is not a test bench.** The angles are fixed. When you load vob, the new bucket recreates the arrays of descriptors, which is 0,2–2 ms CPU once per bucket. On Mac, it's synchronous loading, but there's no trace in the frame.
- **DX12** the tracing in the frame is not able (`rayQuery=false` with 1b-1).

## Next steps

- **User decision.** Whether to lift the ban on 2026-10-28 for PC preset (Vulkan, 3080 and above) since the price of CPU is no longer available. Mac remains untraceable in the frame.
  - If you turn on now, only old GI samples of the apstrim will come to the frame, their appearance was not accepted.
  - Suggestion: Allow tracing as a direction for PC, and `-rt 1` silence switch when the user takes the GI step clips 2.
- **Step 2 — GI.** Starts with research:
  - ray-budget;
  - choose between `-gi 1`, `-gi 2` and your hash network;
  - leakage;
  - baking code-for Mac.

  Acceptance – clips "without GI | GI", ≤1,5 ms GPU in 1440p. Now the samples are 0,5–1,2 ms plus ≈0,2 ms of the sample.
- **Landscape loading with rays** (BLAS) before `-rt 1` becomes silent.
