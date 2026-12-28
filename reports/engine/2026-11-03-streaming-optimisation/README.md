# What else to optimize in streaming: a study 2026-11-03

Study after 6 in. The purpose of the 1 step from [`docs/world-streaming.md`](../../../docs/world-streaming.md): loading to Mac ≤4 s footprint is significantly below ~950 MB, with no near-objects and no falls NPC. Both numerical targets have not yet been achieved. Best quiet download on the Mac — 4,50 s (5, 2026-11-01). Footprint  Mac — 905–976 MB at the end of the session and 1032–1120 MB at the warmest point. No net measurement on Mac after 6.

Sources: measurements in `docs/world-streaming.md`, reading the code on `main` after #790 and open materials of other engines. References are given below. Many GDC reports are closed and only annotations are known for them; such items are marked "(annotation.)".

## 1. Where does time, memory and frame go now

| Expenditure | The magnitude | Location |
|---|---|---|
| Animation of all 1053 NPC each frame, without gap in distance and level | `parallel_animation` p99 5,5 ms at Ryzen (about half the frame in 10 ms), about 5 ms on average Mac | `WorldObjects::updateAnimation` (`common/world/worldobjects.cpp`), the pass is only in screenless `JIVAT_ANIM_SKIP_FAR` |
| NPC at launch: models, skeletons, animations, textures of all 1053 | +150–230 MMB footprint, 2,3–3,3 from download; there is no subdivision inside `STARTUP`  | `gamesession.cpp`, tag `scripts_startup` |
| Loading stages on Ryzen (probe 2026-11-01, 7,95 s) | STARTUP 2265, view 1778, physics 1076, waynet_idx 823, chunks 656, vobs 521 ms | `physics` and `waynet_idx` similar to the snags of the caches: with cache on Mac 167 and ~6 ms. The condition of the old cache is not confirmed; new controlled pairs in the [baseline.md](baseline.md#derivative-caches) |
| Landscape materials of the entire island are loaded to vob's |  view 1,78 with Ryzen, `wviewFut.get()` is up to the vob cycle | `common/world/world.cpp` |
| No Piplein cache | first frame of 1,0–1,3 s; cold start Mac to 17 c, of which 7,8 with as landscape (not profiled) | Vulkan: `vkCreate*Pipelines(…, VK_NULL_HANDLE, …)` in `vpipeline.cpp`; Metal: `newLibrary`  MSL text at each run in `mtshader.cpp` |
| Reloading Textures Consistently | one download in flight and one post per frame; after the teleporter, you can see the plugs 1×1. The tail of the mips is read only in BC1/2/3: BC4/5/7 will not receive its tail materials | `resources.cpp`, loader DDS Tempest |
| Splashes on the main stream during the change of residence |  Near and Outside release go in colback without budget; `DrawBuckets::alloc` linearly search among 5133 baskets; basket-number `uint16_t` | `worldview.cpp`, `drawbuckets.cpp` |
| Far covers almost the entire island | 359 from 403 pieces of Far after warming up | Without HLOD or shorter Far, GPU memory is almost never lost |
| Mac leans in GPU | GPU p50 ~18,3 ms at p50 17,1 ms; shadow 5,5 ms, GBuffer 0,6 ms | Reducing triangles will give you little on Mac; CPU-win visible Ryzen |
| Undisassembled malloc | ~575 MB, only known gains | No ownership snapshot: logic, vob's, `PhysicMesh`, waynet, NPC, caches |

Already done and not included in the list: landscape packs by chunks, static meds, decals, objects, mobsi, lazy sounds, asynchronous loading of Metal, texture budget 256 MB with tail of mips, collision cache (physics 536 → 167 ms)  NPC simulation levels and graph motion (−20 % per NPC tick in Simplified).

## 2. How other projects solve this

- **Horizon Zero Dawn, Decima.**
  - The work is divided into personnel and background tasks; the streaming never competes with the frame.
  - Data is in a few large packages. Packages are always open, reading is only `pread`.
  - Files in the package are ordered by dependency graph and compressed in blocks by 256 KIB with index.
  - The preload file (~20 MB) knows the dependency graph of any file in advance.
  - Two shells: loading on large, activation on small. It's cheap hysteresis.
  -  200 000 Logic Files Read Faster Than 3000 Large Files Killzone.
  - [Slides](https://www.guerrilla-games.com/read/Streaming-the-World-of-Horizon-Zero-Dawn).
- **Unreal 5.**
  - World Partition: net; streaming source carries a speed that can raise the priority of cells as the movement progresses.
  - HLOD single-grid. Traps: fusion closes windows and doors, heavy assembly, reassembly when any source changes.
  - Animation Budget Allocator  URO reduces the frequency of distant and invisible skeletons.
  - PSO precaching compiles piplins immediately after loading the component. If the pipeline is not ready, the drawing is skipped or replaced; compilation longer than 20 ms is considered a jerk.
  - [World Partition](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine), [HLOD](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition---hierarchical-level-of-detail-in-unreal-engine), [PSO precaching](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine).
- **Nanite.**
  - Even with cheap rendering, the transform instances are worth the memory: 10 million × float4x3 = 457 MB.
  - The far lands are closed by joint proxies, taken as far as possible.
  - [Karis, SIGGRAPH 2021](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf).
- **Jolt.**
  - Bodies are added in a packet: `AddBodiesPrepare` in the background, atomic `AddBodiesFinalize` and `AddBodiesAbort` if the player has turned back.
  - Adding one at a time worsens broadphase and ends in extreme cases `abort`.
  - [Documentation](https://jrouwe.github.io/JoltPhysics/).
- **Metal.**
  - Piplein binary archives (`MTLBinaryArchive`).
  - `MTLIOCommandQueue` unpacking LZ4 and other formats as you read.
  - Sparse textures starting with M1. Residency sets do not support them, a separate path is needed.
  - [Sparse textures](https://developer.apple.com/documentation/metal/streaming-large-images-with-metal-sparse-textures), [residence-set](https://developer.apple.com/documentation/metal/simplifying-gpu-resource-management-with-residency-sets).
- **Faraway NPC.**
  - Oblivion: four levels of processing; long-range updates are once in 18 or 120 s (annotation.).
  - Kingdom Come 2: near 2400 NPC AI-LOD (annotation.).
  - Assassin's Creed Unity: cheap-swapping NPC completely invisible to the player (annotation.).

## 3. What do we do for the best

| # | Work | Expected benefits | Price and risk | Dependence |
|---|---|---|---|---|
| 0 | [After that, freeze 6in](baseline.md). **Clean base on quiet Mac and subdivision `STARTUP`** (tags on scripts, NPC models, animations, textures); probe-testing Ryzen; possession malloc | Without it, the following points cannot be measured | Small | — |
| 1 | **LOD animation NPC**: distant Simplified renew the posture less often or not at all; visible long-range - with a reduced frequency | Up to ~5 ms CPU frame on Ryzen;  Mac is less because it is a problem GPU | Medium. Pose still reads events animation, beats and mobsi. Full Pass - after item on objects mobsi and dialogue without a body (6e in the)journal, when logic ceases to depend on the posture; reduced frequency for the invisible - previously under audit 6b | 6e. for full admission |
| 2 | **Piplin cache on the disk**: `VkPipelineCache` on Vulkan, binary archive or cache of compiled libraries on Metal | First frame of −1 s; cold start Mac - seconds; less snatching with new materials | Small. Cache key – driver and shader version; if the cache is not matched, it is simply not used | — |
| 3 | **Lazy NPC loading by level**: distant NPC keep logic, and the model, animations and textures are obtained at the entrance to the Far or Near | Part of 2,3–3,3 from boot and 150–230 MiB footprint - the main path to ≤4 c <950 MB | Medium. Save and scripts that read the model; the last PR of the item 6 | release of bodies (paragraph 6), measurement from point 0 |
| 4 | **Landscape materials by ring**: before the first frame - materials Near-pieces, the rest of the background | Part of 1,78 from the stage view | Small | — |
| 5 | **Preparation in the background, publication with a budget**: Near  Outside – through the frame budget, the index of free baskets instead of linear search, the cart number is wider `uint16_t` | No spikes when changing pieces; merging-place | Small-medium | — |
| 6 | **Textures**: several loads in flight, preloading in speed and direction, tail of the mips for BC4/5/7 | Less stubs after teleport and fast running; materials get their tails | Small-medium | — |
| 7 | **Hysteresis and speed priority** for all queues: load wider ahead, release later, cancel prepared at the turn | Less twitching at the boundary of the pieces | Small | — |
| 8 | **HLOD** (8 point of)the plan: proxy tiles of the 4×4 piece for Far |  GPU memory and triangles only if reduced Far;  Ryzen +12 % of triangles are not changed | Big, visual work Claude. Needed for panoramas at the merger of worlds and for destructibility (tile reassembles after the crater) | Separate study of the species |
| 9 | **Disc format**: packet per piece, block compression (LZ4 or zstd), list of dependencies | Reading time when worlds merge and your content | Medium | First, measure the proportion IO |
| 10 | **Package addition of bodies Jolt** | Need to 4b the merging of worlds and destructibility; now one static body - there is no benefit | Small | 4b |

No taking:
- sparse and virtual textures: with GPU target from 16 GB and texture scale Gothic has enough budget with tail of meps;
- cluster LOD as in Nanite;
- video-defragmentation;
- DirectStorage: only Windows.

## 4. How to take it

As before, in the 1 step, each work is a separate PR with a OFF/ON measurement on one binary:
- **loading** — `scripts/loadprobe.sh` on quiet Mac and on Ryzen, in stages;
- **footprint and malloc** — `memprobe`;
- **frame** — p99 run/fly  Ryzen and Mac: ON ≤ OFF + 1 ms if the job does not promise a win; if it promises, the winnings must be visible beyond the noise;
- **look** —  OFF/ON frame pairs and running clip where what is seen changes (points 1, 6, 8).
- **frame** — `streaming-shots`  `deterministic on`: Two runs of the same binary give the same PNG at four points with expectation of streaming; how to take a pair off   on — [deterministic-shots.md](deterministic-shots.md#how-to-take-a-couple-off---on).

For a paragraph 1 day-to-day `npc-day-parity`:invisible NPC you must follow the same logic in the admission 6in.
