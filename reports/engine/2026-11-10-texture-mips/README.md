# Textures: Mip by size on the screen

Research before work (2026-11-10). The reason - [stress-freeze](../../performance/2026-11-10-content-stress/README.md): texture memory is the first to go over budget, already on textures × 2 on the side.

## Outcome

- Now the texture level is selected by the ring of pieces: in two rings around the hero (up to 128–192 m) - the entire chain of meeps, then - without two senior ones. Memory grows as a square of the texture side: 81 → 234 → 901 MIB on the route ×1, ×2, ×4.
- If you hold the mip that the screen really needs, memory grows with the size of textures much slower. For the textures of the landscape of Khorinis in 1440p as it is made in the engine (material in a piece, stock in one level demand of degree of)two: 19–24 MB instead of 25–28 at ×1, 126–179 instead of 404–451 at ×4, 372–541 instead of 1614–1803 at ×8. Accurate calculation without margin would give 9–13, 76–96 and 232–314 MiB.
- This does not require feedback from GPU and new passes: enough calculation for CPU on the distance and density of the texels. Demand owners remain the same (material in a piece, static object, NPC): calculation of the material in a piece requires 8–27 % more memory than the calculation for each triangle, at ×1 and ×2 and by 20–60 % greater at ×4 and ×8.
- The view should not change at all: the right MIP is the one that the graphics card would take. Acceptance – frames with a choice of MIPs vs. frames with all full textures.
- **Amendment 2026-11-10.** The first version of the census put the viewpoint in the wrong place: the files of the pieces are stored x axis mirror, and the "market", "harbour" and "forest" were counted from mirrored places. Its numbers (7 MiB at ×1, 49–54 at ×4, gain in 8–10 times) were underestimated by about half. The error was found by the performer of the step 1 on the dump from the engine; below - recalculation, it converges with the engine (forest, ×4, 1117 pixels: 96,5 MB census, 95,5 MB dump).

## Goal

Texture memory is determined by screen resolution and budget, not the size of the source textures.  2K–4K textures can be installed without changing the budget; quality in the near future is complete.

## Reference

### What is measured on stress sets (Ryzen, RTX 3080)

| | starting-point | texture ×2 | texture ×4 |
|---|---:|---:|---:|
| Live textures on the route, MiB | 81 | 234–246 | 901–946 |
| Peak, MiB | 81 | 265 | 1024 |
| Textures on loading, MIB | 13 | 30 | 103 |
| Loading, warm caches, with | 4,27 | 4,51 | 5,18 |

Purpose of downgrades - 192 MiB. Texture of the near ring on the tail of the meeps – 0: quality is not suffering, memory suffers.

### What kind of mip do you need

The surface with a density of `D` texels per meter at a distance of `d` meters from the camera takes on the `ppm(d) = H / (2·d·tan(fov/2))` screen pixels per meter, if turned to the camera face (`H` - frame height in pixels, `fov` - vertical angle). Levels required:

```
λ = log2(D / ppm(d)) = log2(D · d · 2·tan(fov/2) / H)
уровень = floor(λ), не меньше 0
```

 `H = 1440` and `fov = 67,5°` (Silence of the game) `ppm(d) ≈ 1077 / d`.

-  **most extended** decides using texture is the lowest density: there are the largest Texels on the screen.
- The density of the triangle is taken as a root from the ratio of areas in UV and in the world. Strictly graphics card with anisotropic filtering chooses the mip on the rarer of the two axes of texture; it's sharper on the stretched sweep. Over the area of the world stretch (average density to the density of a rare axis) 1,07 in the median 1,71 on 95- The percentile 2,14 on 99-m, up to one level. It covers the stock; rare axis (`census.py --density axis`) calculation would cost 25–45 % more memory.
- "Face-to-camera score –" the upper limit of the desired sharpness. The inclined surface with anisotropic filtration (in the engine is enabled by default) takes the mip along the short axis of the track, that is, the same as the face. So the score doesn't underestimate.
- At the edge of the frame, the perspective stretches the surface to `1/cos²θ` times: in the corner of 16:9 - up to 2,85 times, this is 1,5 level. From here, the stock is one level by default; if he is, he will be shown the scoring.

### Census of the world

[`census.py`](census.py) reads chunks of the world ready-made base and headers DDS and counts bytes of landscape textures (327 textures in 16 rings from the dot) under different rules.  Mac base, Khorinis, 1440p (`--density area`):

| MiB, ×1 / ×2 / ×4 / ×8 on the side | market | harbor | forest |
|---|---|---|---|
| full | 52 / 209 / 835 / 3340 | same | same |
| rings, as they were | 28 / 112 / 446 / 1782 | 28 / 113 / 451 / 1803 | 25 / 101 / 404 / 1614 |
| in each triangle, without a margin | 12,0 / 27,8 / 67,3 / 195 | 11,0 / 29,2 / 70,7 / 199 | 9,0 / 22,4 / 63,4 / 187 |
| material in a piece of 64 m, without stock | 12,9 / 35,2 / 95,8 / 314 | 12,4 / 36,4 / 90,5 / 265 | 9,5 / 25,1 / 76,1 / 232 |
| level-side (`--bias 1`) | 18,3 / 47,6 / 137 / 379 | 16,8 / 46,7 / 143 / 359 | 13,3 / 33,5 / 96,0 / 300 |
| as in the engine: supply and demand of the degree of two (`--bias 1 --quantise`) | 24,3 / 67,4 / 179 / 502 | 23,8 / 61,5 / 175 / 541 | 18,5 / 47,8 / 126 / 372 |

V 1080p without stock (material in a piece) in the market - on 7–18 less. A 8 m cell instead of a piece at a stock level saves 2–4 % at ×1, 10–18 % at ×4 and 17–26 % at ×8.

What does this mean:

- Winning the rule, as it is done, against the rings  1,2–1,4 times at ×1, in 1,7–2,1 at ×2, in 2,5–3,2 at ×4, in 3,3–4,3 at ×8. Memory still grows with the size of textures, but it's about as a side to the 1,5 degree, not squared.
- A stock in one level costs about 40 % bytes, rounding the demand to the degree of two - about another 30 %. These are two levers in case of memory shortage: the order of actions over budget (3 step) removes the reserve, and rounding can be done twice as small at the cost of more frequent recount of owners.
- Cutting owners smaller pieces makes sense only for textures ×4 and larger.
- At the upper level without margin at ×4 remain 25–35 textures from 327, with ×1 — 51–73.
- Density of the original landscape texels by area: median 19 texels per meter, 95 percentile - 105, 99 — 190. At ×4 median — 76. Modern reference point for third-person play - 512–1024 per meter. That is, the landscape of the original is stretched strongly, and even ×8 near is not redundant.

Census counts only textures of world's meddling. Static objects, NPC, objects, sky and interface are not included in it; on the route they give the rest up to 81 MiB.

## How other projects solve this

| Whoa | How to choose a mip | Budget and behavior beyond it |
|---|---|---|
| Unreal, streaming | For each primitive: borders, "the size of the world's texel," point of view; then-visibility | Pool in MB, may be limited to video memory. Over the pool shoots one mipa: first invisible and long unseen, landscape and characters hold longer. There's a general shift of mips for small pools |
| Unity | Renderer boundaries, "camera and the UV"distribution metric |  512 MB budget default. The reduction limit (2 level) is stronger than the budget, so the budget can be exceeded. Calculation is smeared on the staff: after the change of plan you need to wait |
| Tainted Grail on Unity | Calculation: inverse density UV × multiplier from camera, distance and radius; at least for all owners of texture | 3,4 GB with all full vs 1,2 GB with streaming |
| Titanfall 2 | Pre-calculated screen coverage histograms for materials and mipams for world columns; for dynamics - according to the gradients of UV triangles at loading, the contribution ∝ 1/(tan(fov/2)·d)² | Mips smaller than 64 KIB are constant. It doesn't take off until it loads something more important. 2 in-flight reading request, texture creation — no more than 2 per frame in its stream. Pool 375–1250 MiB on PC plus about 400 MiB constants; about 0,8 ms CPU per frame |
| Sampler Feedback, virtual texture | GPU he writes what Mip asked for | Right, takes into account overlaps, but analysis of feedback costs time for each resource; the three junior mipas are always in place. Titanfall 2  GPU has refused to accept new passes |

Sources: [Unreal: survey](https://dev.epicgames.com/documentation/en-us/unreal-engine/texture-streaming-overview-for-unreal-engine) and [setup](https://dev.epicgames.com/documentation/en-us/unreal-engine/texture-streaming-configuration-in-unreal-engine); [Unity: streaming](https://docs.unity3d.com/2022.3/Documentation/Manual/TextureStreaming.html) and [API](http://docs.unity3d.com/2022.3/Documentation/Manual/TextureStreaming-API.html); [Tainted Grail](https://dev.to/kamilvdono/deep-dive-tainted-grail-4-mipmaps-streaming-1aj3); [Titanfall 2, GDC 2017](https://media.gdcvault.com/gdc2017/Presentations/Barb_Chad_EfficientTextureStreaming.pdf); [Sampler Feedback Streaming](https://github.com/GameTechDev/SamplerFeedbackStreaming); [BeamNG](https://documentation.beamng.com/modding/materials/texture_streaming/).

The traps they describe:

- **A budget that cannot be kept.**  Unity cuts are higher than budget. The same goes for the near ring, which does not go down for the goal. The rule over budget should be carried to the end.
- **Zero and too little budget.**  Titanfall 2 has zero pool to break the game; small-sized.
- **Owners without density UV.** Procedural intersections, decals, particles, shaders not on UV0 in Unity require manual level. We have such owners should remain at the full level, not get zero.
- **Change of plan and teleport.** The calculation, smeared on the staff, lags behind; Unity  Unreal is advised to wait or load in advance. Titanfall 2 they've got data tied to the place.
- **Twitching on the doorstep.** No one has a documented "dead zone"; Titanfall 2 it just doesn’t take off the meep until the memory is needed for more important things. We are already downgraded only under memory pressure and after 5 seconds.
- **Creating textures in the main stream and "asynchronous" reading that blocks.** We have reading and downloading already in the background, the publication is one per frame.
- **Prediction by camera speed** unspecified.

## Engine capabilities

Code on `98b818fc1` ([how it works now](../../../docs/world-streaming-textures.md)):

- **Two levels.** `Full`  `Tail` (`firstMip = 2`, sides not less than 64) – Boolean field of texture writing.  `Pixmap::loadDdsMipTail(input, firstMip, minSize)` readers already accept any first level.
- **Demand - in the rings of pieces.** The owner reports the distance of Chebyshev to the piece of the hero or camera (0–4) or "always full". Texture takes a minimum by owner; `≤ 2` — full-fledged. Owners: Landscape packages (material in a piece), static objects, NPC, items in the world; hero, Particles, Sky and Interface – Always Complete.
- **Recalculation - by event** changing a piece of hero or camera, without bypassing the owners in the frame.
- **One load in flight** one-off; increase immediately, decrease - after 5 seconds, only if the goal of 192 MB is exceeded LRU.
- **Re-build replacement:** identity  bindless textures and slots are saved, changing payload. Texture when changing the level is created all over again.
- **Anisotropic filtration** included by default in samplers Tempest.

Gaps:

-  UV density is not considered or stored anywhere: neither in pieces of the world nor in mesh.
- Distance in meters to owner's boundaries for textures not used.
- Tempest does not indicate the amount of video memory: the budget is set only by setting.
- The tail is only readable by the DXT1/3/5.  BC4/5/7 materials would always be complete.
- The shortfall metric is only for "near texture on the tail".

## Approach

1. **Demand in permit units.** The owner does not tell the ring, but the desired resolution: how many pixels of the screen is per unit UV, `R = ppm(d) / u`,  `u` is the lowest density of UV of the owner (UV units per meter), `d` is the distance from the camera or hero to its boundaries. The size is independent of the size of the texture, so the albedo, normal and ORM of a single material get each level: `floor(log2(√(W·H) / R)) − запас`. Demand is rounded to the degree of two: the owner changes registration only when the distance changes about twice.
2. **Owner's UV density** is considered once: the landscape package - when assembling a piece package, the mesh - when it is loaded (for the object multiplied by the scale). Degenerate triangles are not included. No density – the owner stays at full level.
3. **There are as many levels as there are mips.** The record stores the number of the first resident level. Lower limit former: sides not less 64.
4. **Download immediately to the desired level**, not one mip: texture is still being recreated. Several loads in flight (start with two), the first is the texture with the greatest shortage.
5. **Downgrade like this:** after delay and only under memory pressure. As long as memory is in the target, no excess is thrown away.
6. **Video budget** (separate step:) Tempest reports volume (`VK_EXT_memory_budget`, `recommendedMaxWorkingSetSize`), the goal is its share with the lower and upper bounds; player-setting. Over the Goal in Order: Textures Without Demand; downgradation; stockpile 1 → 0; general shift to a level, starting from the far. Mandatory full level (hero, interface) is not touched.
7. **Disable switch:** the old rule of rings remains with the flag during the transition.

Steps (each one's own PR):

| Step | What | Why not separately |
|---|---|---|
| 1 | Levels instead of two states;  UV density and demand in resolution units for landscape and static objects; two-loads in flight; metrics | The main memory gain |
| 2 | NPC, world objects and interactive objects (mobsi) by distance; level-loading; post-teleport | On ×4, these owners hold about half of their memory; ×4 loading returns to the original |
| 3 | The amount of video memory from Tempest, the purpose from it, the order of actions beyond the goal | Measurement on Mac with shared memory |
| 4 | According to the results of measurements: more loads in flight, speed warning | Only if the metric of the shortfall is not zero |
| 5 | Tail and reading BC4/5/7 | When will your content be transferred to these formats |

BC7  BC5 memory is not reduced (8 bits per pixel, as in the case of DXT5); it’s about quality, not budget.

## Outcome of the step 1 (2026-11-11)

 1 infused ([#1172](https://github.com/kaifaty/GothicAI/pull/1172)): levels instead of two states, screen size demand for landscape and static objects, two in-flight loads, metrics, switch `texture_screen_mips`. How it works — [streaming texture](../../../docs/world-streaming-textures.md). Acceptance – on Ryzen (RTX 3080),  `base`, `t2`, `t4`, version `beb32bb2e`.

| Live textures on the route, MiB | ring-rule | step 1 |
|---|---:|---:|
| `base` | 81 | 72–75 |
| `t2` | 234–246 | 191–192 |
| `t4` | 901–946 | 457–486 (800×600: 439–465) |
| `t4`, peak | 1024 | 680 |

- **`t2` — exactly on target 192 MiB:** downgrading leads to the goal and does not go on.
- **`t4` it is not a target, and 1 cannot be reached in one step.** From 457 MiB at the end of the aisle: NPC and objects - 205, landscape - 193, statics - 46, etc — 14. Landscape analysis by engine dump (`JIVAT_TEXTURE_DUMP`): rule requires 95,5 MiB;  38 also holds interactive objects (mobsi) according to the rule of rings, 21 - statics on common textures 16 – owners without suitable density, 8 – always complete, 6 – not yet lowered, 4 – lagging degrees.
- **The view of peace hasn't changed.**  `streaming-shots` frames in 1728×1117 vs. the Ring Rule: on `base` with a 0 MIB target (each one texture at the calculated level) – 0, 0, 1 and 27 pixels from 1,9 million;  `t4` — 11–40 pixels with a difference of 1 (island - up to the 9). Stand noise - up to 14 pixels. From frames with all full textures, both rules differ equally (harbour 0,36 %, island 0,88 % pixels): this property of streaming to the step 1, not selecting the level of the game.
- **First frame after teleport under memory pressure blurred** (`perf-market-teleport`  `t4` and `base` for 0): Half the frame is different. The ring rule doesn't have that. Moved one step further 2.
- **Frame.** p99 flight with levels: 11,1–11,9 ms, flight 11,8–12,3 ms; the rule of rings in the same series is 11,8 and 12,3. Demand area averages +0,03–0,04 ms on the run and +0,10–0,13 ms on the flight. The first version gave the tail of +0,3 ms on the run and +0,6–0,9 ms on the flight: the change of the piece re-registered all owners, including those whose level did not change.
- **Sub-draft in motion** (texture-seconds per pass, run / flight) `base` 3,4 / 0 (7,4 / 0), `t2` 5,2 / 3,4, `t4` 16,5 / 12,5 (rings 28,3 / 8,6). Zero on the run is not reached: textures increase as you approach, peak – 8–12 textures at once.
- **Tests.** `gothic-material-texture-test` — 768 assertions; `check_walk` passed.

What the reception didn't cover: Mac, real high-resolution textures (enlarged ones don't have new parts), time to sharpness after teleport number. Five flyby runs in an evening went 14 times slower than real time and were killed by timeout - both with levels and by the rule of rings; repeats passed, the reason in the test environment was not found.

## Outcome of the step 2 (2026-11-11)

 2 Influences ([#1198](https://github.com/kaifaty/GothicAI/pull/1198)): NPC, objects in the world and interactive objects are leveled by distance; the world is loaded from the roughest level and before the first frame is loaded to the desired level; after jumping the view more than 50 m textures with a gap from two levels are loaded to the frame. Measurements - Ryzen, RTX 3080, 1728×1117 window, final branch PR.

| Live textures on the route, MiB | step 1 | step 2 |
|---|---:|---:|
| `base` (800×600) | 72–75 | 69–70 |
| `t2` | 191–192 | 192 |
| `t4` | 457–486 | 266–288 |
| `t4`, peak | 680 | 524–533 |

- **`t4` by category at the end of the aisles:** NPC and objects - 70–73 MiB (was 205–217), landscape - 158–175 (was 193–209: interactive objects and NPC no longer hold the textures in common with it)whole, statics – 25–27 (formerly 46), etc — 14. The 192 MiB `t4` is still not fitting; step 3.
- **`t2` target:** as long as the memory is within it, nothing decreases, so the winnings are not visible.
- **The view of peace hasn't changed.** The new [`texture-owners-shots`](../../../scripts/bench/texture-owners-shots.bench) scenario is the face and figure of NPC, NPC with 10 and 15 m, chest, sword on the grass, bench - against the rule of rings on `base` for 0 MiB and on `t4` no more than 42 pixels from 1,9 million with a difference of up to 3. Four `streaming-shots` points are no more than 38 pixels.
- **First post-teleport shot.** `perf-market-teleport`:  `t4` differs from 0,05 % pixels  `base` for 0 — 1,6 % (at step 1 – about half the frame). Frame after jumping to NPC (`owner-npc-teleport`): on `base` 5 pixels  `t4` — 9 %, the ground at the camera is coarser, the NPC itself is clear. Synchronous overload in overflights takes 16–89 ms, to zero deficiency passes 1,2–2,7 s
- **Downloading.** `t4` with warm caches - 4,73 s `base` — 4,92 s (in step 1: 4,86 and 4,49 s; spread between runs - tenths of a second). Texture to end loading the world on `t4` — 13 MIB instead 103; five seconds after the first frame, 225 MIB instead 358.
- **Picture on `base`.** p99:  11,7 ms, flight 12,5 ms; the rule of rings in the same series is 12,0 and 12,6. Average demand area 0,047 sm on the run and 0,138 ms in flight (step 1: 0,034 and 0,100).
- **Sub-draft in motion** (texture-seconds per pass, run/flight:) `base` 5,3–5,5 / 0, `t2` 9,6 / 3,4, `t4` 27,4–29,6 / 34,1–41,3 in two runs (step 1: 16,5 / 12,5). It grew on `t4`: there are fewer live textures, but the memory is still higher than the target, so each texture above its level is lowered in five seconds and rereaded as it approaches – about 4000 downloads per flyby against the target 3100. It is a matter of 3 step (target of video memory) and, if left, step 4.
- **Found a review and corrected to merj:** one margin of distance was spent on the movement of the species, and on the movement of the NPC itself - the level could lag one or two behind and remain so. Now the tolerance for the movement of the owner (not more than 4 m) is fixed at his own count, and each count measures to a sphere increased by this tolerance: the error is only in the direction of sharpness.
- **Tests.** `gothic-material-texture-test` — 752 confirmation; `check_walk` passed.

What the reception didn't cover: Mac, real high-resolution textures, view in motion (needs a roller of a city pass on `t4`), a NPC crowd along the boundary of the piece. The head and weapons of the NPC are considered the sphere around its position, not the bone: on the close-up face of the stock in one level was enough. Flyover on `t4` overflowed the texture profiler buffer (20 000 events), numbers taken from `streaming.csv`; buffer 100 000. Two out of ten runs of the flyby again went in the test environment tens of times slower and were killed by timeout, with and without levels.

## Outcome of the step 3 (2026-11-12)

 3 Infused ([#1220](https://github.com/kaifaty/GothicAI/pull/1220)): The texture memory target is taken from the device’s video memory budget (Vulkan `VK_EXT_memory_budget`, Metal `recommendedMaxWorkingSetSize`) and above the target is the order of first leave unclaimed textures, then the demanded are lowered to the desired level, then the stage makes the desired level coarser - far ahead of the neighbors. 192 The MBA remained the lower bound of the target and the default target when the budget is not read. How it works — [`docs/world-streaming-textures.md`](../../../docs/world-streaming-textures.md).

| `t4`, fly-by 1728×1117, Ryzen | step 2 | step 3 |
|---|---:|---:|
| Target, MiB | 192 | 2312–2313 (rule) |
| Live textures at the end of aisles, MiB | 266–288 | 791 |
| Slogging, running/flying, texture-seconds | 27–30 / 34–41 | 13,1 / 0 |
| Downloads per session | ~4000 | 715 |

- ** 192 MIQ target forced** (`JIVAT_TEXTURE_TARGET_MB=192`, as on a weak card:)at the end of the 190,6 and 208,9 MiB passes, the 3 stage, the deepest 4; lack 19,0 / 17,8. Flight ends above target on textures waiting for a five-second delay of descent (42–47 MiB).
- **The 2048 MiB:** target 512 MB, live 510 MB, stage 0. At 1350 MB, the target rests on the free seat and is held on the 296 MB all pass.
- **Mac M1 Pro (Metal):**  25 559 MMB budget, shared memory, 3194 MMB target (1/8 budget), step 0.
- **Frame on `base`, 2 + 2 run vs. run `main`:** p99  11,53 / 11,51 vs. 11,49 / 11,37 ms  11,89 / 12,26 flight vs 12,22 / 12,18 ms; once per second step count – 0,19 ms on 910 records `t4`.
- **Found a review and corrected to merj:**
  -  2 steps looked deeper at the owner's ring recorded at the last level change, rather than the current one. Now the range is the distance class (closer to 64 m, up to 128 m, further) from the calculation of the owner himself; it is kept fresh only on the steps from 2, otherwise the recount of owners in flight rested on its frame budget in a third of frames;
  - the freed but retained allocator memory of the pages was considered the memory of the "rest of the game": with a guild budget 1800 MB, the goal slipped from 450 to 192 MB after its own downgrades. Now Tempest reports free bytes of its pages, and they are subtracted.
- **Roller.** City run on `t4` (`city-run-clip.bench`, 1920×1080, real-time recording after [#1215](https://github.com/kaifaty/GothicAI/pull/1215), 99 % tempo), three runs in a row: `main`, default 3 pitch, 3 pitch with 192 MiB. Average frame definition (Laplasian energy) in the windows on 10 vs. `main`: by default +0…4 %, purposely 192 from −7 first-rate 10 down +11 %, on average, at the level `main`. View in motion is no worse than `main` in any window except starting at the target 192.
- **Tests.** `gothic-material-texture-test` — 838 assertions; `check_walk` passed.

What is not covered: the view of 3–4 steps on real high-resolution textures; built-in Vulkan (graphics cards one pile is taken from which the last texture is highlighted; we don't have them on our machines); DX12 the budget does not read and stays at 192 MiB. The `t4` flaw is not zero (13 texture-seconds), so the 4 pitch — more loads in flight and speed preemption — remains in the plan.

## Outcome of the step 4 (2026-11-12)

Step 4 pours ([#1245](https://github.com/kaifaty/GothicAI/pull/1245)): the gap is disassembled by texture states, the finished load is published in the same frame, downloads in flight four under the ceiling 64 MiB, the desired level takes into account the path of the view a couple of frames forward. Details and decisions - in [streaming-book](../../../docs/world-streaming.md).

- **The reason for the lack of waiting, not reading.** Reading and upload are fractions of a millisecond (p50 0,06 and 0,12 ms). The main stream noticed the finished load later and published through the queue another frame later, and the slot was occupied before publication: two downloads in flight gave no more than one texture per frame. The queue of owners on the odometer is not the reason.
- **When the goal defaults the gap and previously hid in stock in one level:** the visible shortfall (against the level without stock) was zero. There is no stock on the steps from 1, and there is a shortage of all visible.

| Blurring, texture-seconds, Ryzen | `main` (step 3) | step 4 |  4 step without pre-emption |
|---|---:|---:|---:|
| `t4`, run/fly | 12,0–12,4 / 0 | 0,01–0,03 / 0 | 5,5–5,8 / — |
| `t4`,  192 MiB target, running/flying | 18,7–19,5 / 18,1–19,0 | 2,3–2,4 / 4,7–5,4 | 7,9–8,1 / 7,0–7,2 |
| `base`, run | 5,3–5,4 | 0,01–0,04 | — |
| Mac, baseline, run | 5,3 | 0,17 | — |

- **Load delay** p50 / p90 — 9,5 / 11–12 ms (was 19 / 29), the preemption horizon of 21–35 ms. The residue at the 192 MiB goal is a pack of 32–34 texture when the step returns from 4 to 3: it is the steps of 3 step, not the movement of the step.
- **The frame and memory are like `main`:** p99  `base` run 11,65–11,70 vs 11,67–11,74 ms; demand zone +0,01 ms on the run and +0,04 ms on the flight; live textures `t4` 791 MiB, with the goal 192 MiB – 191–207, as on `main`.
- **Leap of view:** to zero 0,7–0,8 c shortfall instead of 2,1 c, but synchronous loading is longer - 54–91 ms vs 34–36 ms; no reason, no debt [#1250](https://github.com/kaifaty/GothicAI/issues/1250).
- **Roller.** City run on `t4` with the goal 192 MiB (1920×1080, real time, 99 % pace) against the same roller of the 3: the average definition of the frame is within 0,3 % in all windows on 10 s. 17 texture-seconds of difference for 127 from route – on average one texture per level coarser at every eighth moment; you can't see it on the frame.  4 removes the gap as a metric, the view in motion was good already on the step 3.
- **Tests.** `gothic-material-texture-test` — 876 statements, order of downloads and time accounting checked by intentional breakdown; `check_walk` passed.

What is not covered: real high-resolution textures (in enlarged `t4` reading fast; with real 4K can rest the ceiling of 64 MiB in flight,)built-in graphics cards, DX12. Next on the plan is the step of 5 (tail and reading BC4/5/7), when their materials will move to these formats.

## Acceptance

Stand - sets of stress measurement `base`, `t2`, `t4` on Ryzen, the same passes.

1. **Memory.** Live textures on the route in the 1728×1117: `t2` - in the target 192 MB (was 234–246), `base` - no more than the previous 81 MiB. `t4` (was 901–946): landscape and statics - not above the census rule (landscape at ×4 — 126–179 MIB in 1440p) plus textures shared with other owners; all `t4` memory in the target in one step 1 does not fit and is checked after the 2 steps and 3.
2. **Type.** `streaming-shots` (five fixed points, deterministic frame: frames)with a choice of MIPs against frames of the same base with all full textures (`JIVAT_TEXTURE_MIPS=0`) - within the noise of the test bench, on `base` and `t4`. At the end – a video of the passage through the city on `t4` for the user’s eye.
3. **Sub-draft in motion.** New metric: texture-seconds when the resident level is rougher than the desired. On the run 5 m / s after warming up - zero. On the flight 20 m / s and after the teleport - measure; time to zero after teleportation is no worse than today.
4. **Frame.** p99 flying - in today's spread 11,3–12,1 ms;  `texture_update` and `texture_demand_elapsed_sum` are growing at least as much as 0,1 ms per frame.
5. **Downloading.** `t4` with warm cache, no more `base` + 0,3 post-step 2 (now 5,18 against 4,27 s).
6. **Tests.** Modular tests of level selection, order of loading and downgrading; passageway `check_walk`.

## Limitations

- The increased textures of stress sets do not carry new details: memory and the choice of meeps behave like real ones, but the appearance does not. The mistake of choosing them is seen as a loss of sharpness of the initial level, not new details.
- The flooring is not taken into account: the texture behind the wall two meters will receive a full level. A feedback from GPU would decide that; we postpone the calculation for CPU in the budget.
- Census is based on Mac and only for the sake of world.
- First frame after teleport: synchronously, within 300 ms, load only textures with a shortage of two levels. The sub-level remains for several personnel;  `t4` is a slightly soft ground by the camera. Owners of pieces that have not yet been published after the jump do not fall into the load.
- 1440p not measured in the test environment, as well as in stress measurement; Mac measured only by flyby at the baseline (step 3).
