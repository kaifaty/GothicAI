#  0 step: the price of the trace RTX 3080 (8.11.2026)

Step 0 [tracing](README.md#steps). Tool - timers GPU pass-through Vulkan (#1011): `gpu_ns` of the frame and `.gpu.csv` by `setDebugMarker`,  `gpu_passes` summary in the report test bench, `rt_scene` zone and log line `render: rt scene`.

## Summary

- **The video card is almost free.** No trace frame in 1440p worth 3080 **2,4–3,1 ms GPU** budget 16,6 ms. The test bench rests on the processor: 7,3–8,0 ms CPU.
- **Tracing as it is (shadow lamps and GI samples), is on the street +0,9…1,6 ms GPU and nothing on the street CPU.** Of these, GI samples are 0,55–1,24 ms, sample in `AmbientLight` is another ≈0,2 ms.
- **In the interior, it stands +12,6 ms CPU and +4,2 ms GPU, and almost all of this reassembling the ray scene every frame.** CPU — zone `rt_scene`, 11,3 ms. GPU — ≈2,9 ms in extra command buffers (5,9 per frame instead of 2), outside all marked passes.  GI itself is there -- ≈0,55 ms.
- **The scene is reassembling on the street, too**, but less frequently: 26–30 times per run. Each reassembly is **6,7–40 ms** CPU, that is, a jerk frame. In the world, the loading will cause her to continually; the still-views of the test bench do not show this.
- ** TLAS is the whole world at once:** 20 937  659 instances of unique BLAS, 5,23 million triangles, TLAS 7,3 MB, BLAS 67 MB. For 3080, that's a bit.
- **Lights are no cheaper than lights VSM.** With `-rt 1 -vsm 0`, the `Point lights` pass in the interior costs 1,87 ms vs. 1,33 ms VSM. But the VSM (≈0,4 ms) and the frame comes out the same. The shadows of the lamps remain on VSM, as suggested by the note.

Conclusion: on 3080 tracing is cheap. Only the ray scene is expensive. The 1 step (a scene without reassembly on CPU) is necessary and sufficient to return everything that is in the budget. After him in 1440p remains ≥10 ms GPU on GI reflection.

## Measurement method

Ryzen, RTX 3080, Vulkan,  `perf.sh` build with profiler, `main` `5f12378d`. Window and frame 2560×1440 (`PERF_WINDOW=2560x1440`, `vid_res 0`), `JIVAT_GPU_PASSES=1`, five seats of the test bench in 4 perspective, one repeat.  GPU time is the sum of time of the timestamp command buffers. Passes - pairs of `BOTTOM_OF_PIPE` around each mark, they are not folded into `gpu_ns`.

| Variant | Flags | What's included |
|---|---|---|
| `off` | — (silence) | VSM for the sun and lamps, no trace |
| `rt` | `-rt 1` | plus the ray scene. On a discrete card, `-rt 1` itself includes GI samples (`common/gothic.cpp`), so `-rt 1 -gi 1` gave the same numbers and did not enter the table |
| `rt-novsm` | `-rt 1 -vsm 0` | shadows of lamps with rays instead of VSM, sun - cascades and beams in the distance, GI tests |

The test bench reports are in the vault: `/mnt/shared/gothic-ai/perf-stand/runs/` — `perf-20261108T174942Z-28760` (`off`), `perf-20261108T175656Z-36053` (`rt`), `perf-20261108T182327Z-63850` (`rt -gi 1`), `perf-20261108T183143Z-81661` (`rt-novsm`).

## Frame

| Place | Variant | Scene, Ms | GPU, ms | GPU p95, ms | `rt_scene` CPU, ms |
|---|---|---:|---:|---:|---:|
| market | off | 7,96 | 2,65 | 3,16 | — |
| | rt | 8,09 | 3,90 | 4,42 | 0,00 |
| | rt-novsm | 7,86 | 3,22 | 4,55 | 0,00 |
| harbor | off | 7,51 | 2,37 | 2,73 | — |
| | rt | 7,76 | 3,24 | 3,45 | 0,00 |
| | rt-novsm | 7,73 | 2,63 | 3,04 | 0,00 |
| forest | off | 7,30 | 2,47 | 2,65 | — |
| | rt | 7,49 | 3,94 | 4,46 | 0,00 |
| | rt-novsm | 7,47 | 3,16 | 3,49 | 0,00 |
| interior | off | 7,42 | 3,14 | 3,97 | — |
| | rt | **20,06** | **7,32** | 7,89 | **11,32** |
| | rt-novsm | 20,14 | 7,48 | 8,41 | 11,41 |
| fight | off | 7,85 | 2,45 | 2,71 | — |
| | rt | 7,98 | 4,04 | 4,52 | 0,00 |
| | rt-novsm | 7,90 | 3,20 | 3,81 | 0,00 |

The frame is equal to CPU: GPU in any variant does not catch up with the processor.

## Passages, MS GPU

| Passage | off-market → rt | harbor | forest | interior | fight |
|---|---|---|---|---|---|
| GI-Alloc | — → 0,354 | 0,308 | 0,326 | 0,315 | 0,407 |
| GI-Trace | — → 0,205 | 0,215 | 0,372 | 0,141 | 0,431 |
| GI-HashMap | — → 0,028 | 0,026 | 0,028 | 0,028 | 0,034 |
| GI-Lighting | — → 0,181 | 0,132 | 0,180 | 0,065 | 0,365 |
| **GI everything** | **0,77** | **0,68** | **0,91** | **0,55** | **1,24** |
| AmbientLight | 0,060 → 0,256 | 0,070 → 0,251 | 0,054 → 0,263 | 0,054 → 0,306 | 0,079 → 0,292 |
| ShadowMap #1 (need GI) | — → 0,113 | 0,108 | 0,171 | 0,015 | 0,104 |
| Point lights, VSM | 0,466 → 0,455 | 0,056 → 0,050 | 0,006 → 0,004 | 1,233 → 1,330 | 0,014 → 0,015 |
| Point lights, rays (`rt-novsm`) | 0,629 | 0,034 | 0,001 | 1,873 | 0,010 |

In the interior, the sum of marked passes with `rt` — 4,38 ms at `gpu` frame 7,32 ms. Without traceability, they are the same: 3,13 and 3,14. The difference ≈2,9 ms is due to extra team buffers: 5,9 per frame vs 2,0. This is the assembly of BLAS landscape, TLAS and loading descriptors at each reassembly. There are as many buffers on the street as there are no traces.

## Reassembly of the scene

| Place | Reassembly for run | Last one `build_ms` |
|---|---:|---:|
| market | 26 | 6,8 |
| harbor | 26 | 39,3 |
| forest | 27 | 6,9 |
| interior | 1765 (≈1,1 framed) | 6,7 |
| fight | 30 | 6,7 |

The last line of the magazine is one everywhere: `instances=20937 blas=659 triangles=5228032 tlas_bytes=7263616 blas_bytes=67227264`. It's the whole world, not the camera's neighborhood.

**That in the interior changes every frame** (8.11 parsing, temporary counter in the profiler assembly, Ryzen, 1920×1080, `-rt 1`). The test bench puts the `goto pos 3924 -73 -6663` hero directly on the `NW_CITY_TABLE_PEASANT_01` countertop (character at a height of −0,276 m, normal support up). Table (51,8 kg) and candle on it `NW_CITY_CANDLE_01` (0,32 kg) - movable vob (`movable_vobs`, by default, it is turned)on, with them in one island Jolt lies a saw `ItMi_Saw`. Jolt each step transfers the weight of the hero’s support (`CharacterVirtual::Update`, `AddImpulse` in `CharacterVirtual.cpp:1481`), to which is added a push from our own thrust `onContact` (`collisionworld_character.cpp`). The island falls asleep through 2 with (`mTimeBeforeSleep`) and immediately wakes up: about 20 cycles per run, the rest of the time it is active. The flag path - matrix: `DynamicWorld::tick` → `syncMovableVob` → `Vob::setPhysicsTransform` → `StaticObj::physicsMoveEvent` → `ObjVisual::setObjMatrix` → `VisualObjects::Item::setObjMatrix` → `updateRtAs` (`DrawCommands::Static`, `RtScene::Static`). Candle per frame shifts to 0,0007 cm (median, p95 0,0044) and beyond 42 with 1,1 cm.  1751 reassembly run 1749 first started the candle, the rest – loading (creation, removal). Saw - object (`DrawCommands::Movable`), does not put a flag. With `PERF_INI='GAME.movable_vobs=0'`, the same run gives 28 a reassembly `rt_scene` 0,0003 ms and 7,43 ms instead of 20,5 ms. It's a real body simulation under the hero, not noise float when assembling the matrix, so it cannot be removed from the source: a step is needed 1b (movable vob in TLAS without reassembly) or a test bench where the hero is not on the table.

## What does it mean for the plan

- Note budget (all tracing ≤3–4 pr 3080 with 1440p) confirmed in reserve. Current shadows and GI fit into 1–1,6 ms, and GPU frames without trace are 2,4–3,1 ms from the 16,6.
- Step 1 - as in the note. The ray scene is built once, TLAS is built on GPU from the instance buffer, and no shift or loading reassembles the landscape. Acceptance is supplemented: in the interior of the team buffers as much as with `-rt 0`, and the sum of passes is equal to `gpu` frame.
- Step 2 (GI) gets the reference number: the current samples are 0,55–1,24 ms plus ≈0,2 ms of the sample.
- Lights are not needed: VSM on 3080 is not more expensive.
- Mac this measurement does not concern: there is no tracing in the frame and will not be until there are blocks RT.

## Measurement limitations

- One repetition per variant, fixed angles of the test bench. There is no movement around the world and no loading, so the jerks from the reassembly on the street are visible only from the magazine.
- Pass timesers are included in all variants. Their price for NVIDIA is low, but the frame with them is not a standard of acceptance GPU.
-  GPU assemblies of structures not sent via `VDevice::submit` are not included in `gpu_ns`. The difference in buffers in the interior shows that the main reassembly through it goes.
