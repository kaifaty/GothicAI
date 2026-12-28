# Step 2b: tests without reference to the view - the plan (9.11.2026)

Step 2b [tracing](README.md#steps)continuation [2?](step-2.md#2a-done). User accepted 2I told him to start 2b (2026-11-09). Here is the goal, the choice of method and acceptance. The results and the journal will be in sections "2b-1: done" and on.

## Goal

- Samples illuminate both the screen and the rebound at the points of hitting rays of other samples. Therefore, each hit point in the radius around the camera should have its own sample with a bounce, even outside the screen.
- Samples survive camera turn: what was lit before the turn, after the return is illuminated the same from the first frame.
- There are no new light leaks through the walls.
- All right GI fitting 1,5 ms GPU in 1440p on 3080.

**Why.**  [parsing 2](step-2.md#75--goal-not-achieved-analysis): Daytime rooms darker than standard:
- hut - 0,81 and 0,76, stable - 0,87 and 0,91, Lobart's house — 0,88;
- they have 88 from 156 cells that have not converged.

Light comes into the house through the door from the street, and the street is out of the screen. The point of hitting there samples has no: samples are only visible pixels and die in the same frame when they are not visible. So the bounce is taken from its illumination of the sample, that is, it is the light of the room, not the street. The chain of rebounds breaks just where the light comes from during the day. The "experience of" the oracle showed that the interpolation of samples of light does not lose.

## How other projects handle this

Supplement to [step-over 2](step-2.md#how-other-projects-handle-this).

- **AMD GI-1.0** ([Boissé and others., 2023](https://ar5iv.labs.arxiv.org/html/2310.19855)) — nearly. Cache of radiation in the hash grid of the world:
  - cells are injected directly at the points of rays;
  - the cell size increases with the distance to the camera;
  - each cell has a "decay": the appeal to the cell it resets, and the cell in which it has reached zero is released;
  - leaks through thin walls cut an extra bit in the key: beam "shorter than a cell";
  - traps: Atomic insertion is the main bottleneck; hash-dog; stitches. Another trap is directly about our analysis: multiple rebound works only if the reflector was visible in the past frame, and this harms the interiors.
- **NVIDIA SHaRC** ([RTXGI 2](https://github.com/NVIDIAGameWorks/Spatial-Hash-Radiance-Cache/blob/main/docs/Integration.md)): the same hash cache, logarithm size levels, data from the past frame merge with a passage resolve.
- **DDGI** — cascade-line. Visibility is checked by Chebyshev, samples are moved from the walls, excess sleep. Cons: the grid ≤ 0,45 m in homes is 100 thousand samples and more, most of them in the air or underground; at step ≥ 1 m light flows through the boards.

## Our engine's capabilities

Read by code `main` `03a769c1a`, `shader/lighting/rt/probe_*`, `Renderer::prepareGi`.

- ** `-gi 1` samples already lie in the sparse hash grid of the world:** nodes 25 cm · 2^lod. It depends on the view which nodes are occupied:
  - samples are run by screen pixels (`probe_allocation.comp`);
  - the sample, which is not visible in this frame, is released (`main_prune` in the image `probe_aux.comp`);
  - lod it is taken by the size of the pixel at depth (`probeGridComputeLod`), that is, by the depth of the view, and not by the slope of the surface.
- **`findProbe`** (`probe_lighting.comp`) looks for a sample of the point of hit through the projection on the screen. No screen test.
- **Places — 65 536.** In the battle of live samples 24 thousand, G hit buffer – 2,5 KB for sample. Re-lighting in turn and accumulation from 2a Work for any sample.
- **The rays cut inside out** (vegetation-for-vegetation). Therefore, the "bad" test (`BAD_BIT`) is determined only by the close hit (< 5 cm).

## Choice

Make a sparse hash mesh of samples independent of the eye, like a cache GI-1.0. Second sample system not available.
1. **lod camera-distance.** One feature for pixels, for hit points and for search. Spherical cascades around the camera are the same on and off the screen.
2. **The test lives as long as it's used.** It's used by pixels and samples of other samples that it bounces. A sample that has not been used for a given time is released; when the first place is finished, the oldest place is released first.
3. **Samples at the points of impact.** Sample, whose point of hit lies within a radius around the camera and has no sample, asks her to do so. The application goes through the same voting table, with a budget per frame. The new sample traces its rays, its rebound closes the chain.
4. **Search for sample at the point of hitting - in the world,** not through the screen.
5. **Lightning:** samples that the screen does not use in the frame are re-lit less often - as much as the budget will allow.

Why not:
- **Cascade grid DDGI** — this is the second system with airborne samples. At a step ≤ 0,45 m in houses there are too many samples, and with a rough step, light flows. The coverage of 2 hits would have to be transferred to her too.
- **Another beam of the way** pointlessly gave the hut +3–10 percentage +0,4 in the battle, over budget (2).

For 2c (baking on Mac) sample positions remain the nodes of the world grid. What lod to bake in pieces, will decide 2. A search that takes a rougher lod with an empty node will work for a PC, and Mac.

## Parts

- **2b-1** —  1–5, counters, turn check. Start with her.
- **2b-2** — visibility ([design](#2b-2-design-10112026), [done](#2b-2-done)).
  - Visibility of the test in the ranges of its own rays: soft, like Chebyshev.
  - Shifting samples from the walls.
  - The side of the wall in the key or the "bit is shorter than the" cell (GI-1.0) if needed.
  - New Leaks: Torch Outside Hut at Night and Thin Wall in the Sun.
- **2b-3** — retracement of the changed: doors, destruction. First, check what doors are in the scene of the rays.

## Acceptance 2b-1

- **The main thing is the user's eye** on the sheets and clips "without GI | GI to | GI after | "standard: hut stable and Lobart's house by day, clips of the turn, "clip turn and return".
- **Fence** — 18 angle `gi-clips`:
  - at least 75 % of cells within ±15 % of the reference, median 0,90–1,10;
  - in `hut-day-1`, `hut-day-2` and `hut-night-1`, no cell is brighter than the standard 15 %. It's the biggest one now — 1,02.
- **Turn and return:** the camera in the hut turns to 180° during the day, costs 3 with and returns. The first frame after the return differs from frame to turn by no more than 5 % in each cell. For comparison, measure and `main`.
- **Cost:** all GI is not greater than 1,5 ms GPU at each of the five booth seats. Now 0,58–1,32 ms, fight 1,32. CPU — no more than +0,1 ms.
- **Response time** worse 2a. all cells `hut-response` within 10 no longer than 0,5 s
- **If 75 % is not reached,** constant-selection. Discuss by frames and cells, what does not converge and why (as in the case of the 2)a and stop.

## 2b-1: done

Branch `codex/gi-2b-view`, 9.11.2026. Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`. Footage and clips of the final audit — `/mnt/shared/gothic-ai/gi-2b/2026-11-09/`:
- `final` — `gi-clips`,  `gi_compare` output and response;
- `turn-2b` and `turn-main` - clip of the `hut-turn` branch and `main`;
- `perf-2b`  `perf-main` - Price report;
- `exp` — disassembly experiments (below debugging assembly, not included in the branch).

"Before" by personnel - the bottom line 2 (`gi-2a/2026-11-09/gi1-r4`). The `-gi 1` code on `main` has not changed since. "Before" by price and turn - `main` `7053db46c` in the same hours.

### How do we now live and sample

Code — `shader/lighting/rt/probe_common.glsl`, `probe_allocation.comp`, `probe_aux.comp`, `probe_lighting.comp`, `Renderer::prepareGi`.
- **lod camera-distance** — `probeGridLod`. One function for voting and pixel placement, for application (`probe_ambient.frag`) and for hit point search.
  - So you get spherical shells lod 0 up to `2/probeLodScale` (iv 1440p — 9,5 m in 1080p — 12,6 m), each twice as far and twice as rough.
  - The scale of the previous (`4 + log2` pixel-plus 1080p, two pixels wide), but in baseline field of view: aiming no longer changes lod.
  -  lod nodes are nested: lod+1 node is also node lod. Hash has previously taken a position in the lod 0 steps, so the on-site sample is one for everyone lod.
  - No lod stitches visible. Footage of panoramas `harbour-night-pan` (lod 0/1 border - on the street in 9,5 m) and `interior-night-pan` at 2and 2b-1 the eye match, the clip of the turn - too.
- **The test lives as long as it's used.** The sample has a last-use mark of `lastUse`, frame number. The place for it is an unused vector of normal, now it is packaged in one word.
  - The pixel takes a sample (voice, `REUSE`) - the sample receives a frame number.
  - Sample of another sample takes it as a rebound - the sample gets the mark of that sample (`atomicMax`). So the samples off-screen, which shine each other, live no longer than the last use from the screen: the chain does not hold itself. The "bad" test found is also noted, otherwise it would be released and re-started.
  - `probe_prune` frees up a sample that has not been used for longer T.
  - When the seats run out, the oldest is the first to be released. `probe_prune` builds a histogram of ages (64 basket), `probe_clear` on it selects a threshold to leave 8 192 vacant seats. Sample taken in the last 2 frame, the threshold does not touch.
  - Sample zero (sky) - as before.
- **Samples at the points of impact.** Sample, which hits its lod sample is not, and the point is closer to R camera, asks for a sample. The application is a knot and the normal hit; node - the angle of the cell on the normal side, the same as the search.
  - Sample grabs the basket of votes (CAS) and writes a list application, up to the ceiling of applications per frame.
  - The vote table is now cleaned after posting, not at the beginning of the frame.  N light applications await a frame vote in it N+1. The pixel voice is smaller than any bid, so the pixels go first.
  - `probe_hit_alloc` starter winning. The sample is traced and illuminated like a new pixel sample.
- **Search for sample at the point of hitting - in the world:** hash on lod node from `probeGridLod`, without projection on the screen. No new, "bad" and free tests are taken. If there is no lod sample or it cannot be taken, the next, coarser lod sample is taken at the same (point made). without a test, its illumination of the sample, as in 2.
- **Lightning.** The sample, which in this frame does not take a single pixel (bit `SEEN` from the vote), is illuminated and integrated once in the 2 of the frame. The weight of history in integration - in two frames. At 30 c / s, all its samples were updated for 0,53 s, at the sample on the screen - for 0,27 s After [revision](#2b-1revision) - twice as fast, and the sample queue goes on the translucent counter of the sample itself.
- **Time-of-day surge** — more than 10 game minutes per frame: sleep, script, `set time`. Places and hits of samples remain, and the light is counted again:
  - each living sample is marked with a new one;
  - all her samples are flashed immediately, with no history;
  - rebound from new samples is not taken, so the multiple rebound is re-typed from the bottom.

  Why is that. Without this through 3,3 with after 12:00 → 23:00 hut at night gave a cage ×5,05 standard, cave at night — ×14,07; a frame of the same cave through 3,3 c - 0,96 (`exp/r1-no-reset`, sheet [`2b-hut-night-1.jpg`](step-2/2b-hut-night-1.jpg)). Daylight is hundreds of times brighter than nightlight, and its remainder is extinguished by seconds along the chains of rebound samples that now live off the screen. V 2and the chain was breaking at the edge of the screen, so the rest of it was fading faster.

### Choosing T, R and ceiling

- **T = 5 s.** A turn to 3 with and back should catch your samples; 5 c give a margin for the turn itself. Almost all samples of the hut live without T: they are taken as a bounce sample on the screen. For the turn on T released about 900 samples, in the first frame after the return they are not, and the cells are still within the limits of the 1,1 %.  T = 5 with  R = 10 I'm a pool in none of the five seats the test bench does not reach the threshold of LRU: live 35,6–44,1 thousand out of 57 thousand.
- **R = 10 m.** Measurement - hut from `gi-clips` (Debugging Assembly, `exp/`) and price test bench:

  | R | day-house 1 / 2 | cabin | live-testing | test bench GI | stand-up | released/introduced from behind-the-scenes |
  |---|---|---|---|---|---|---|
  | 0 | 0,84 / 0,79 | 0,88 | 4,8–12 thousand. | — | — | — |
  | 10 m | 0,84 / 0,81 | 0,90 | 41,6 thousand. | 0,80–0,92 ms | 36–44 thousand. | 3–15 / 3–13 |
  | 20 m | 0,84 / 0,81 | 0,90 | 53,9 thousand. | 0,93–1,31 ms | 47–56 thousand. | up to 377 / 378 (forest) |

  Price in debugging assembly, with two atomics on sample. The frames of the hut at 10 and 20 m are the same. At 20 m, the pool rests on LRU at all places, and in the 377 forest, samples per frame are released and immediately re-started. With 10, it's not.
- **Ceiling - 512 applications per frame.** In the hut, the worst place (dense city), samples in the radius of 10 m are started for ~2 s after teleport: 41,6 thousand live to the 60-m frame at 30 k / s. Next, there are almost no applications: 4–13 per frame on average at the test bench. 512 tracing per frame - less than the previous 870 in the battle on `main` (`GI-Trace` 0,32 ms) and are only in the first seconds in a new place. The chain of "test → hit → new samples" is limited by radius and does not grow: applications end when all hits in the radius have a sample.

### Price, Ms GPU

Test formula: `GI-*`, `LightsTree`, `ShadowMap #1` and `AmbientLight` passes over 0,075 ms. Before - `main` `7053db46c` (`perf-main`), after - final check (`perf-2b`).

| Place | All GI before the after | `GI-Alloc` | `GI-Trace` | `GI-Lighting` | `AmbientLight` | GPU frame |
|---|---|---|---|---|---|---|
| fight | **1,32 → 0,92** | 0,25 → 0,24 | 0,32 → 0,01 | 0,41 → 0,35 | 0,27 → 0,24 | 3,32 → 2,93 |
| forest | **0,98 → 0,87** | 0,19 → 0,21 | 0,24 → 0,01 | 0,27 → 0,37 | 0,22 → 0,21 | 3,08 → 2,94 |
| harbor | **0,74 → 0,87** | 0,19 → 0,21 | 0,09 → 0,01 | 0,17 → 0,38 | 0,21 → 0,19 | 2,61 → 2,67 |
| interior | **0,60 → 0,75** | 0,19 → 0,19 | 0,05 → 0,01 | 0,09 → 0,27 | 0,21 → 0,20 | 3,47 → 3,64 |
| market | **0,74 → 0,83** | 0,18 → 0,21 | 0,09 → 0,01 | 0,20 → 0,34 | 0,21 → 0,20 | 3,03 → 3,12 |

- `LightsTree` 0,10, `GI-HashMap` 0,03–0,04, `GI-Stats` 0,02 ms - unchanged.
- Samples no longer die in the frame when they are not visible, so there is almost nothing to trace: `GI-Trace` 0,01 ms. In `main`, each frame of 870 samples of bodies and leaves were re-constituted.
-  `GI-Lighting` Relights Grow: 1,5–16 Live Samples More Than. It is limited by pool (65 536 seats), off-screen relight period and radius.

**Number of samples** (average per frame in the test environment, after):

| Place | living | new (trassed) | hit-and-run | liberated | `main`: alive/new |
|---|---|---|---|---|---|
| fight | 36 808 | 5 | 5 | 7 | 23 799 / 870 |
| forest | 40 701 | 7 | 6 | 7 | 11 402 / 346 |
| harbor | 44 131 | 12 | 12 | 14 | 7 012 / 88 |
| interior | 35 636 | 4 | 4 | 3 | 2 227 / 10 |
| market | 38 421 | 13 | 13 | 12 | 10 553 / 141 |

### Comparison with the standard

`gi_compare.py`  18 perspectives, reference `gi-ref-f15e163e50a0`.

| Frame | 2a: median (spread) | 2b-1 | cellulose outside15 %: 2a 2b-1 |
|---|---|---|---|
| cave by day, entrance | 0,90 (0,56…4,87) | 0,89 (0,56…4,88) | 8 / 10 from 24 |
| cave by day, fire | 0,91 (0,40…1,55) | 0,93 (0,41…1,58) | 10 / 9 from 24 |
| cave, 1 | 0,93 (0,36…2,55) | 0,90 (0,39…2,53) | 6 / 5 from 10 |
| cave, 2 | 0,96 (0,73…3,48) | 0,96 (0,79…3,51) | 7 / 6 from 14 |
| lobart, 1 | 0,88 (0,69…1,15) | 0,91 (0,71…1,13) | 11 / 9 from 24 |
| lobart, 2 | 0,94 (0,65…1,15) | 0,96 (0,68…1,19) | 5 / 4 from 24 |
| forest, 1 | 0,99 (0,76…1,09) | 1,00 (0,75…1,10) | 3 / 3 from 24 |
| forest, 2 | 1,01 (0,82…1,43) | 1,02 (0,82…1,46) | 7 / 7 from 24 |
| street, 1 | 0,99 (0,31…2,34) | 0,99 (0,31…2,32) | 8 / 8 from 24 |
| street, 2 | 0,95 (0,83…2,48) | 0,96 (0,82…2,49) | 8 / 7 from 24 |
| day-house, 1 | 0,81 (0,71…1,00) | 0,83 (0,74…1,00) | 15 / 15 from 24 |
| day-house, 2 | 0,76 (0,61…1,02) | 0,81 (0,65…1,04) | 20 / 19 from 24 |
| cabin | 0,83 (0,53…1,02) | 0,89 (0,66…1,02) | 15 / 9 from 24 |
| candle-house, 1 | 0,92 (0,67…1,46) | 0,93 (0,66…1,44) | 12 / 11 from 24 |
| candle-house, 2 | 1,02 (0,79…1,11) | 1,03 (0,78…1,11) | 1 / 2 from 24 |
| day-time | 0,98 (0,83…1,05) | 0,99 (0,83…1,06) | 1 / 1 from 24 |
| stable, 1 | 0,87 (0,59…0,95) | 0,90 (0,61…0,95) | 10 / 10 from 24 |
| stable, 2 | 0,91 (0,59…0,98) | 0,93 (0,64…0,98) | 9 / 8 from 24 |
| **all the shots, the median** | **0,92** | **0,94** | |
| **cellulose within ±15 %** | **62 %** | **65 %** | from 408 |

Leafs "2? | 2b-1 | standard": [day-house](step-2/2b-hut-day-2.jpg), [stable](step-2/2b-stable-day-1.jpg), [cabin at night without lighting](step-2/2b-hut-night-1.jpg).

### Turn, respond, leak

- **Turn** (`gi-turn.bench`, `gi_compare.py --turn`): first frame after return against frame before corner. List — [`2b-turn.jpg`](step-2/2b-turn.jpg).
  - `main`: greatest change in 6,2 %, median 3,2 %; all cells within 5 % - from the 6-th frame after the return.
  - 2b-1: 1,1 percent 0,4 %; within 5 % - from the first frame.
- **Response** `hut-response` (22:00 → 12:00 in the same way:)the first shot 83 % new brightness, the slowest cell 267 ms like 2. This is a time-of-day jump, so the sample light is counted again (above). The response measures the bounce set from below during live samples, not the overlight off-screen.
- **Leaks:** the brightest cell of `hut-day-1` — 1,00 standard, `hut-day-2` — 1,04, `hut-night-1` — 1,02. Threshold — 1,15. Samples in hits stand in the corner of the cell on the side of the normal hit - on the side of the wall from where the beam came.

###  75 % goal not achieved: analysis

65 % — this is +12 cells to 2. Almost everything is a hut at night (light reset and street samples) and 1–3 cells in houses during the day. Out ±15 The percentage of the seats are the same as in 2:
- dayrooms: hut (34 cells), cave by day (19), stable (18), Lobart house (13);
- the night sky and the (fire are like the)night sky 2.

The 2 hypothesis was that the hut lacked light from the street outside the door because the hit points had no samples. After 2b-1 there are samples there, and the hut has hardly changed. Experiments (debugging assembly outside the branch, angles of the hut from the `gi-clips`; staffing — `exp/`):
- **radius** (`r0`, `r10`, `base` = 20 m): hut 0,84 / 0,79 day without hitting, 0,84 / 0,81 daytime with them. Street tests give hut 0–2 %. It is clear from the account: the street at the door and in 2the sun is shining, and the sky is shining, and the sun is shining 10–20 % of its brightness and only a fraction of the light in the cabin.
- **The exact path in every hit** instead of bouncing off samples - continuation of the tracer path, 4 rebound:
  - sun and Sky (`ptb`): Hut 0,79 / 0,75;
  - lamp-lamped (`ptl`): 0,87 / 0,84.

  Rebound through samples (0,84 / 0,81) lags behind the exact path on the 3 %. So the light at the sample points is not to blame. During the day, the lamps give 8 % of this light: both the tracer and the samples multiply them by `1/exposure`. *(Both conclusions are wrong: the experiment went through the same sample store that cut the light of the lamps, and the lamps give 49–70 % of the reflected light of the rooms during the day — [revision](#2b-1revision).)*
- **Map of attitude to the standard** hut: all surfaces in the shade (floor, walls, ceiling) are darker at 20–30 % evenly, illuminated by the sun - level (0,9–1,0).
- **"Bad" tests** pixels (debugging picture of their weight, `exp/viz`): on the floor they are not, all corners of the cell are found, and the floor is darker, just like walls.

Conclusion: with accurate light at the points of impact, the hut is not enough 13–16 %. Loss - after hits: between the cube of the sample and the pixel (the base of the cube, the sample site, the weight) or in the direct light of the lamps at the pixel itself - raster against the tracer during the day. This is not a placement of samples, so for 2b-1 don't take.

"Oracle" 2a (collection directly in the pixel by the same light hits coincided with the samples) indicates direct light. The next experiment is a pixel oracle with a precise path from the pixel itself: it will separate collection and direct light. No constants were selected.

They will not be able to do so (afterward 2)a flame-particle cells not found in the standard and a raster night sky darker than the tracer sky.

## 2b-1:revision

The same branch, 9–10.11.2026. The task of the presenter: to test the hypothesis "AO of their materials", if the failure – a pixel oracle; separately - attenuation of light in the sample chains without resetting at the jump. Footage and clips - `/mnt/shared/gothic-ai/gi-2b/2026-11-10/` (`final`, `turn`, `decay`),  `/mnt/shared/gothic-ai/gi-2b/2026-11-09/exp2/` ( `gidebug-all-with-fix.patch` debugging patch, oracle shader, footage of each experience). The debugging code didn't enter the branch.

### The "AO of your materials" hypothesis is not confirmed

 Ryzen does not have its own materials in the comparison frames.
- There is no `~/.local/share/gothic-ai/content` content directory on Ryzen.  `gi-clips` and `gi-reference` test bench do not set `JIVAT_CONTENT`, so the engine takes this path.
- In `game.log`, no GI (`final`, `turn-*`, all `exp` experiments) is a string `materials: N entries`. So `Resources::materialMapsEnabled()` is false, ORM is not created, and `probe_ambient.frag` is not created `MATERIAL_MAPS`.
- The pixels of their materials are 0 in all 18 angles.  `orm.r * (1 - orm.b)` multiplier is not in the shader, `gi_compare` without it coincides with the previous one.

The reference is therefore not changed: the key `gi-ref-3f9e4c28ca68`, its frames coincide with `gi-ref-f15e163e50a0` by by byte. The ORM Traceer doesn't read. When the comparison goes with your materials (personal installation), this discrepancy will appear; record [`step-2.md`](step-2.md#the-benchmark-in-the-engine-itself).

### Where did 13–16 % go: analysis of the experiments

The method is to divide the light into parts and compare each with the same part of the standard. Debugging off-line assembly:
- raster without direct light or without reflected light;
- tracer without direct light of first hit or only with it.

Six angles: two huts, stables, Lobart's house, cave by day, market. Numbers are medians of cells, in linear light: tonmapper is pixel-directed (`exp2/lincmp.py`).

| Experience | cabin 1 / 2 | stable | lobart | cave | market |
|---|---|---|---|---|---|
| direct light only: Raster/reference | 0,99 / 0,99 | 0,99 | 0,97 | 0,94 | 0,98 |
| only reflected: samples / standard | **0,73 / 0,75** | **0,79** | 0,93 | 0,89 | 1,00 |
| oracle: tracer path from G buffer pixel, accumulated/reference | 0,99 / 0,99 | 0,98 | 0,99 | 0,96 | 0,96 |
| same path from the corners of the sample cell with collection weights/standard | 0,98 / 0,99 | 0,99 | 1,00 | 0,96 | 0,98 |
| the exact path from the sample in its 256 directions (E7) / reference | 0,77 / 0,83 | 0,86 | 0,97 | 0,94 | 1,01 |
| same with random turn of directions each frame | 0,77 / 0,83 | 0,85 | 0,99 | 0,94 | 1,01 |
| sample/standard, both **lampless** | **0,97 / 0,97** | **0,99** | 0,98 | 0,96 | 1,01 |
| lampless standard/standard: fraction of lamps in reflected light | 70 % / 65 % | 49 % | 54 % | 16 % | 0 % |
| standard with lamps via RIS samples / reference with tracer tree | 1,00 / 1,00 | 1,00 | 1,00 | 1,00 | 1,00 |
| lamp function of samples in pixel / raster lamps | 1,00 / 1,00 | 1,00 | 1,01 | 1,00 | 1,00 |

What does this mean:
- The light of the Raster is true, the reflected light is lost.
- The positions of samples, the weight of collection and the direction of samples do not lose light: the oracles from the pixel and from the corners of the cell coincide with the standard.
- Without lamps, the samples match the standard. The whole gap is in the reflected light of the lamps.
- The formula of the lamps is correct in both estimates.

In the daytime, the lamps multiply by `max(1, exposure)/exposure`. Exposition at noon `1/(3,125 · яркость освещённого белого)` ≈ 8·10⁻⁶, multiplier ≈ 1,2·10⁵. A wall tens of centimeters from a candle gives radius-brightness of order 10⁶. Samples were stored in RGB9E5 (65 408), cubes in RGBA16F (65 504 ceiling), both before exposure. **The light of the lamps near the lamp itself has been cut off.** Sun ≤ (≤ 3,9·10⁴) night they don't reach the ceiling therefore, only day rooms with lamps darkened.  `ptl` and E7 experiments from the previous round were conducted through the same storage, so "+3 %" and "lamps give 8 %" in the above parsing are incorrect.

**Correction** (`probe_common.glsl`, `probeStoreScale`): samples and cubes are stored at scale 2⁻⁸. The ceiling 1,7·10⁷, dark corner at night (10⁻³) retain near-precision 1,5 %. Reflected light of the hut: 0,73 / 0,75 → 0,91 / 0,87, stables — 0,79 → 0,87. On a scale 2⁻¹² — same number, no more pruning.

Traps of experiments (worth a few false conclusions):
- **TAA darken.** An oracle with one to four paths per pixel after TAA gave a 0,60 reference, without TAA — 0,99 on the display scale. Restricting history on neighbours cuts bright emissions. So, apparently, the Oracle "was mistaken" 2.
- **Noise frames cannot be compared on any scale.** The display overstates the average (ACES has a convex sock), the linear understates (emissions are cut off by the 1,0). The same oracle without accumulation gave 0,99 in display and 0,80 in linear light. Only the frames accumulated in linear light to the tonmapper, as in the standard, are true: so both oracles in the table are made.
- The benchmark saves around 360 frames. Its residual noise overstates the dark cells in the display by 2–3 %: a reference with RIS lamps, less noisy, gives 0,97–0,98 in the display at 1,00 in linear light.

### Stuck edge sample

The clip of attenuation without reset showed the second error. After 12:00 → 22:00, the hut held bright squares of daylight across the sample cage until the end of the clip (14 s a snippet of light). With reset and re-light samples off-screen, each frame of squares is not.

Reason. The number of the translucent sample was taken from the frame number: `frameId + probeId`. The sample at the edge of the screen is only visible during part of the TAA shake phases, and its `SEEN` bit alternated with the parity of the frame. In the frames "visible" she overshadowed samples of one parity, in the frames "not visible" was passed as a sample outside the screen on the screen `(frameId + probeId) % 2`. Half of her samples never got overlit.

Correction: the sample queue goes on the counter of the lights of the sample itself.  `Probe::turn` field, formerly `padd0`, grows in integration as sample re-lights. The error concerned any change of light without a jump: an extinguished fire, a flash.

### Light attenuation in sample chains

`scripts/bench/gi-decay.bench`: cave of Bandits ( `hut-night-1`, `cave-night-1`), 1 from noon, `set time 22 0`, 14 from night; camera. The jump jump is off: `JIVAT_GI_JUMP_RESET=0`. `gi_compare.py --decay` prints how many times brighter the cells are at their end (night) through 0,5, 1, and 2 c, and the time when all cells are within the range of the cells 10 %. Flame cells (flickering at the end is greater than 10 %) are not counted, each cell is the median of 15 frames: fire sparks cross the cell on 3–5 frames. At night, only 5 cells at the campfire are lighter than the threshold.

| Variant | hut: brightest (median) via 0,5 / 1 / 2 s | cabin: all in 10 % | cave: brightest through 0,5 / 1 / 2 s | cave 10 % |
|---|---|---|---|---|
| samples per 0,25 s, off-screen once in the 2 frame (with correction `turn`) | ×452 (×73) / ×19 (×7,1) / ×1,08 | 1,93 s | ×251 / ×18 / ×0,94 | 1,83 s |
| screenshots - every frame | ×191 (×40) / ×1,30 (×1,16) / ×1,04 | 1,30 s | ×112 / ×1,21 / ×0,96 | 1,60 s |
| **samples for 0,125 s (accepted)** | **×22 (×8,3) / ×1,11 (×1,05) / ×1,03** | **1,07 with** | **×19 / ×1,08 / ×0,94** | **0,80 with** (median; one dim cage at the campfire swings to ±10 % with fire to 3,8 s) |

- **Why is it so long.** Daylight in 10³–10⁴ once night-bright. Its remainder goes out in a chain of rebounds: each sample rebounds from the neighboring sample of the past frame, and for one full relight the remainder falls approximately in 1 / albedo once. Time is proportional to the period of re-light, so half of it gives half the time. Overlight samples off the screen each frame helps less: the chain is held and samples on the screen.
- **Cost.** On the test bench (Ryzen, 2560×1440, about 126 f/s) the period of relighting of the 32 frame;  0,125 becomes 16, which means twice as much per frame. Measurement with a forced period in one run all GI 0,74–0,89 → 0,81–0,98 ms (+0,07–0,10), `GI-Lighting` 0,27–0,38 → 0,34–0,47 ms. Adopted: within +0,3 ms. At 30–60 k / s, the work of relight per frame is also twice as much as the previous one.
- With a jump reset (as in the default game), the night light is re-typed for `hut-response` response and no squares are available.
- Clips: `2026-11-10/decay/decay-final` - final code; `decay2-*` — variant; `decay-off*` — before correction of `turn` (with squares); `decay-reset-on` — discharged.

### Results of the audit

Final run - after infusion of `main` ( `71c7756a1`): `MIN_WITHIN=70 MAX_LEAK=1.25 bash ~/.codex/checks/gothic/gi-2b-check.sh .`, `gi-ref-3f9e4c28ca68` (standard not changed). Thresholds weakened by [user-definition](#user-decision-2026-11-10): 70 % of cells instead of 75 % and the brightest cell leakage of 1,25 instead 1,15. The run was complete: tests (`check.py` did not choose anything), Ryzen and Mac builds, frames, response, turn, price. Footage and magazine — `/mnt/shared/gothic-ai/gi-2b/2026-11-10/final-merged/`. The frames coincided with the run before the infusion of `main` (`2026-11-10/final`) to the hundredths in each row of the table.

| Frame | 2? | 2b-1 | 2b-1 post-revision | cellulose outside15 %: 2a 2b-1 revision |
|---|---|---|---|---|
| cave by day, entrance | 0,90 | 0,89 | 0,90 (0,56…4,89) | 8 / 10 / 8 from 24 |
| cave by day, fire | 0,91 | 0,93 | 0,93 (0,42…1,58) | 10 / 9 / 9 from 24 |
| cave, 1 | 0,93 | 0,90 | 0,90 (0,39…2,53) | 6 / 5 / 5 from 10 |
| cave, 2 | 0,96 | 0,96 | 0,96 (0,79…3,51) | 7 / 6 / 6 from 14 |
| lobart, 1 | 0,88 | 0,91 | 0,93 (0,72…1,13) | 11 / 9 / 7 from 24 |
| lobart, 2 | 0,94 | 0,96 | 0,98 (0,71…1,20) | 5 / 4 / 4 from 24 |
| forest, 1 | 0,99 | 1,00 | 1,00 (0,75…1,10) | 3 / 3 / 3 from 24 |
| forest, 2 | 1,01 | 1,02 | 1,02 (0,82…1,46) | 7 / 7 / 7 from 24 |
| street, 1 | 0,99 | 0,99 | 0,99 (0,31…2,32) | 8 / 8 / 8 from 24 |
| street, 2 | 0,95 | 0,96 | 0,96 (0,82…2,50) | 8 / 7 / 7 from 24 |
| day-house, 1 | 0,81 | 0,83 | **0,92** (0,77…1,02) | 15 / 15 / **6** from 24 |
| day-house, 2 | 0,76 | 0,81 | **0,88** (0,69…1,22) | 20 / 19 / **11** from 24 |
| cabin | 0,83 | 0,89 | 0,89 (0,66…1,02) | 15 / 9 / 9 from 24 |
| candle-house, 1 | 0,92 | 0,93 | 0,94 (0,66…1,45) | 12 / 11 / 11 from 24 |
| candle-house, 2 | 1,02 | 1,03 | 1,03 (0,78…1,11) | 1 / 2 / 2 from 24 |
| day-time | 0,98 | 0,99 | 0,99 (0,83…1,06) | 1 / 1 / 1 from 24 |
| stable, 1 | 0,87 | 0,90 | **0,92** (0,63…0,97) | 10 / 10 / **6** from 24 |
| stable, 2 | 0,91 | 0,93 | 0,95 (0,70…1,00) | 9 / 8 / 8 from 24 |
| **all the shots, the median** | **0,92** | **0,94** | **0,95** | |
| **cellulose within ±15 %** | **62 %** | **65 %** | **71 %** | from 408 |

`main` against the standard - column 2a `-gi 1` on `main` bottom-up 2it's not changed, it's the same standard.

- **Turn:** greatest change in 1,2 %, median 0,6 %; within 5 % – from the first frame after the return.
- **Response** `hut-response`: slowest cell - 200 ms, the first frame - 79 % of new brightness (before the infusion of `main` — 133 ms and 97 %; was 267 ms). Threshold - 500 ms.
- **Leaks:** `hut-day-1` 1,02, `hut-night-1` 1,02, **`hut-day-2` 1,22** — above the previous 1,15 threshold, within the weakened 1,25 (discussion below).
- **Cost** — test bench of the final run, Ryzen, 3080, 2560×1440, about 126 k / s; report `/mnt/shared/gothic-ai/perf-stand/runs/perf-20261110T065038Z-50528`.  `report.json` commit `71c7756a1`, without modified files, has `gi_probes_from_hits` and `gi_probes_freed` counters: the branch binary is measured. MS GPU:

  | Place | whole GI | `GI-Lighting` | `GI-Alloc` | `AmbientLight` | `LightsTree` | `GI-HashMap` | `GI-Trace` | `GI-Stats` | GPU frame | live/new/from hits/released off-screen |
  |---|---|---|---|---|---|---|---|---|---|---|
  | fight | **0,99** | 0,42 | 0,24 | 0,24 | 0,10 | 0,03 | 0,02 | 0,02 | 2,97 | 36 987 / 8 / 7 / 8 |
  | forest | **0,96** | 0,47 | 0,21 | 0,20 | 0,10 | 0,04 | 0,01 | 0,02 | 3,01 | 40 963 / 7 / 6 / 7 |
  | harbor | **0,95** | 0,47 | 0,21 | 0,19 | 0,10 | 0,04 | 0,01 | 0,02 | 2,73 | 44 288 / 12 / 12 / 14 |
  | interior | **0,81** | 0,33 | 0,20 | 0,20 | 0,10 | 0,03 | 0,01 | 0,02 | 3,67 | 35 583 / 4 / 4 / 3 |
  | market | **0,91** | 0,42 | 0,21 | 0,20 | 0,10 | 0,03 | 0,01 | 0,02 | 3,19 | 38 473 / 13 / 13 / 12 |

  Against the first version 2b-1 (0,75–0,92) — +0,06–0,09 ms `GI-Lighting` 0,27–0,38 → 0,33–0,47 – double the speed of the lighting. Threshold - 1,5 ms. The test bench fell twice to the infusion of `main`: the assembly tree of the test bench is common and assembled with the new Tempest assembly from `main` (`1e56748ce`: `spirv-cross-hlsl` only on Windows), so the branch on the old base did not link `content-convert`; one attempt measured someone else's binary `main`.

###  1,22 in `hut-day-2`: Not light through the wall

The cage is the right edge of the second row, the wall at the wheel. It was 0,90, so it was 1,22. Next to the steering wheel on the wall hangs a lamp: in the frame "only lamps" spokes cast from her hard shadows. Spot - soft sample light on the same side of the wall, to the left of the spokes. In the standard and before the correction of scale it is not.
- **About 5 % is the basis of the cube.** The wall is tilted to the axes of the world, and its normal is read by a mixture of two faces, for example `0,5·C(+x) + 0,5·C(+z)`. The `+x` edge at the 12 cm sample in front of the wall includes directions "behind the pixel plane", that is, a hot wall near the lamp. The pixel itself on the wall does not receive light from its plane. Experience: The pixel integrates 256 samples of the sample according to its normal past the cube faces (E5) – 1,15 → 1,09, six angles 79 → 81 % of cells. Before the fix, the hot spot had been cut 15 times and this leak was not visible.
- **About 6 % - the spread between runs:** the same cell with the same code gave 1,22 in full `gi-clips` and 1,15 in the short-case scenario. The probable reason is the flickering of this lamp at the time of the photo (the standard stores 12 s a silhouette); it's not tested.

I didn't get past the threshold. Treatment - the basis of irradiation richer than six faces or integral of the normal pixel. It's a separate job with a price, it goes into 2b-2.

### User decision 2026-11-10

User accepted 2b-1 by sheets and clips 71 cellulose. Verification thresholds 2b-1 weakened: no less 70 % of cells within ±15 % and the brightest leakage cell is no higher 1,25. Goal 75 percent and cell `hut-day-2` 1,22 transpose 2b-2.

V 2b-2 cross over:
- ** 75 percent of the cells** within ±15 % (now 71 %, 120 cell 408 outside);
- **irradiation of the sample more precisely in directions.** A cube of six faces overestimates the oblique wall at the hot spot: the edge includes directions beyond the plane of the pixel. The experience "of integral 256 samples of the normal pixel" gave the cell `hut-day-2` 1,09 instead 1,15 and then, in the same run, in six angles 81 % cells instead 79 %. Options: octahedron of irradiation, as in DDGI, or 14–26 directions; price test bench;
- **leakages and threshold 1,15:**  `hut-day-2` cell, visibility of samples over the ranges of their rays, shift of samples from walls (["Parts"](#parts)).

### What's next 75 %

±15 % of the 120 cells remain 408:
- ** 2 day hut and stable** — the remainder of the reflected light of the 0,87 lamps after correction, the same basis and the near field of the lamps;
- **cave-street** — the flame-particles and raster night sky, as in 2;
- **cabin** — 0,89, 9 cellulose; it was not taken apart in this revision.

The following experiences:
1. richer basis of irradiation (octahedron of irradiation, as in DDGI, or 14–26 directions instead of six faces), the price is measured in the test environment;
2. the reflected light of the lamps at the lamp itself — compare E5 and cube by cells at the lamps;
3. night shots - in the same layout into parts as during the day.

## 2b-2: design (10.11.2026)

The user said to start 2b-2 (2026-11-10). Isa 2b-1 here [cross](#user-decision-2026-11-10) goal 75 %, irradiation of the sample is more accurate than six faces and leakage.

### Goal

- 75 % cells within ±15 % of the standard (currently 71 %).
- The irradiation of the sample is correct in directions: the oblique wall at the hot spot is not lighter than the standard. cell `hut-day-2` — 1,22.
- Light does not go through walls: no cell of leaks, old and new, is brighter than a standard 15 %.
- All GI is no more expensive than 1,5 ms GPU in 1440p on 3080 (now 0,81–0,99 ms). Turning, responding and fading is no worse 2b-1.

### What doesn't add up after 2b-1

Staffing of the final audit 2b-1 (`gi-2b/2026-11-10/final-merged`), cells against the standard. Script – `~/.codex/checks/gothic/gi-cellgrid.py`, it draws a grid of relationships over frames. ±15 % — 118 cells from 408.

| Reason | cell | Location |
|---|---|---|
| flame-particles: in raster there is, the standard does not have | 10 | cave fires, harbor lights |
| spot of light at the foot of the lamp next to the camera: there is a raster, there is no standard | 5 | street at night 1 and 2 ([sheet](step-2/2b2-cells-harbour-night-2.jpg)) |
| the sky is not the same as the sky | 10 |  1 (0,31–0,63) night street, 1 and 2 forest, cave opening at night, market |
| hero and grass - they are not in the scene of rays, and in the rasta they cast shadows and catch the sun | 11 | house with a candle 1 - on the frame is the shadow of the hero from the candle on the wall, 6 cells ([sheet](step-2/2b2-cells-interior-night-1.jpg));  2 forest - grass on the rock, 5 ([sheet](step-2/2b2-cells-forest-2.jpg)) |
| light | ≈ 82 | daytime: 17 hut, 14 stable, Lobart's house 11; cave ≈ 20; hut at night 9 (not disassembled); candle-house 5–7; elsewhere |

The reasons for the first four lines are determined by the frame by eye. The shadow of the hero and the lantern spot must be confirmed with a frame without the hero and particles.

The 36 cells are not GI. So to take 75 % at the previous measurement, the light samples must return 16 from their ≈ 82 cells. Most cells in the shade of the rooms: reflected light of the hut and stables after correction of storage - 0,87–0,91 standard ([revision](#where-did-1316--go-analysis-of-the-experiments)).

### Our engine's capabilities

Coded `main` `f12baf5b4`, `shader/lighting/rt/`.
- **Cube of sample - six faces RGBA16F** (`lightBufferCoord`, 3×2 texel). The edge is `2 · среднее(L·|d_ось|)` on the axis hemisphere, i.e. irradiation/π for normal along the axis (`storeSample`). Pixel mixes three facets with weights `n²` (`probeReadAmbient`).
- **Pixel collection** (`probe_ambient.frag`):
  - eight corners of the cell of its lod around a point in 2,5 cm above the surface;
  - pixel angle by pixel is not taken;
  - weight is a cosine divided by the square of the distance;
  - " bad-test — ×10⁻⁵;
  - if there is no weight, then take a sample of zero, the sky without obscuring.
- **rebound at point of hit** (`bounce`, `lookupProbe`) takes one sample, the angle of the cell far from normal. Without it, a rougher lod sample, then a cube sample.
- **No visibility in the assembly.** A sample around the corner of a wall is taken if it is in front of the pixel plane. The ranges of 256 rays of the sample lie in `gbufferRayT`, but are not used in the collection.
- **The rays cut inside out.** So the percentage of inside-outs, like DDGI, is not. The "bad" sample is determined by getting closer to 5 cm.

### How other projects handle this

**The basis of irradiation:**
- **Six-faced cube** — ours Valve (McTaggart, 2004).
  - The edge is a hemisphere around the axis, so the oblique normal mixture of faces takes directions behind the plane of the pixel.
  - Experience E5 2b-1:pixel integrates 256 sampled by its normal.  1,15 → 1,09, six angles – 79 → 81 % of cells. It's the ceiling of any base.
- **Spherical harmonics L2** ([Ramamoorthi, Hanrahan, 2001](https://cseweb.ucsd.edu/~ravir/papers/envmap/envmap.pdf)).
  - 9 channel-rate. Irradiation - accurate convolution with cosine to the third band, the average error - units of percent.
  - Trap – ringing from a bright small source: negative petals on the back. It's being treated with window function (Sloan, "Stupid Spherical Harmonics Tricks", 2008).
  - Storage – 27 half numbers, 7 texels RGBA16F to test against 6 now.
- **Octahedron of irradiation DDGI** ([Majercik etc., 2019](https://jcgt.org/published/0008/02/01/)).
  - For a sample - 6×6 teksels with a frame. Each texel is the average of all rays with a cosine weight to its direction; in the collection - one bilinear countdown for the test.
  - Integration is more expensive: 36 Texels × 256 rays. Memory - 512 B per sample, 33 MB on 65 536 samples.

**Visibility and leakage:**
- **DDGI.** On the sample - octahedron 14×14 with an average ray range and its square. Chebyshev weight - the probability that the point is visible to the sample. Another point is shifted to the normal and to the camera, so as not to obscure it itself.
  - Traps: memory; slender wall at the step of the net is greater than its thickness; self-shade.
- **Shifting samples from the walls** (DDGI, [Majercik etc., 2021](https://jcgt.org/published/0010/02/01/)). A sample in which more than a quarter of the rays fell inside out, is shifted from the wall, useless - put to sleep. We don't have a inside out, we need another sign, like the fraction of short rays.
- **GI-1.0.** Bit "beam shorter than a cell" in the hash key: the points at the wall have its own cell.

### Choice

1. **Comparing the same.**  GI footage is being shot twice:
   - as it is now, for the eye and history;
   - without hero, NPC and particles (`view hide animated morph pfx`): they are not in the scene of the rays, so there is no standard.

   The 75 % goal remains on the same standard in 18 perspectives number 2ah 2b-1 and 2b-2 comparable. Footage without a hero is needed for analysis: which cells are the light of samples, and which are not.
2. **First the debriefing, then the editing.** At six angles of the premises during the day (two huts, two stables, Lobart's house, a cave) and two night (hut, house with a candle) repeat the layout of the revision 2b-1 - after the correction of storage. Light linear, frame accumulated without TAA. Options:
   - sample as is;
   - E5 — pixel integrates 256 samples by its normal: the ceiling of the base;
   - E7 — at the point of hitting the exact path of the tracer instead of bouncing off samples: loss in the chain of rebounds;
   - E5  E7 together - the ceiling of samples at their places and a set of directions.

   From this you can see how much the base loses, how much is the chain of rebounds (one sample in the hit, a rough lod, your cube without a sample) and how much remains on the sample sites.
3. **The base is richer than six faces** we do it anyway: it is needed by the 1,22 cell and the rebound at the points of hitting. Candidates – L2 with window and octahedron 6×6. The choice is in proximity to E5 at six angles and at the price in the test environment.
4. **Rebound chain** — if the analysis shows a loss there. For example, rebound in hits from multiple corners of a cell with a collection scale instead of one corner. price.
5. **Leaks.**
   - New angles: a lamp or torch behind a thin wall at night, a thin wall from the inside in the sun.
   - Visibility (Chebyshev in the range of the sample rays) and sample shift - only if after the base the leakage cell is brighter than the standard 15 %.
   - Separately calculate how many pixels in dark corners goes to sample zero, sky without obscuring. It is also the way of light to where it is not.

### Acceptance 2b-2

- **The main thing is the user's eye** leaflet "2b-1 | 2b-2 | standard" hut day and night stable, Lobart's house, cave by day, leaks. And a clip of the twist.
- **Fence — `gi-clips`:**
  - at least 75 % of cells within ±15 % of the previous 18 angles, median 0,90–1,10;
  - leakage: in `hut-day-1`, `hut-day-2`, `hut-night-1` and new leak angles, no cell is brighter than the standard by more than one 15 %.
- **Table of causes of non-convergent cells** on the frames without a hero: flame, sky, grass, light samples.
- **Turn** —  5 %, **response** - no longer than 0,5 s **Attenuation** `gi-decay` without dumping in the hut - no longer 1,3 s (2b-1 — 1,07 s).
- **Cost:** all GI – no more than 1,5 ms at each of the five booths.
- **If 75 % is not reached,** selection of constants not to achieve: to disassemble the table of reasons and stop.

## 2b-2: done

Branch `codex/gi-2b2-basis`, 10.11.2026. Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`. Footage, clips and experiences — `/mnt/shared/gothic-ai/gi-2b2/2026-11-10/`:
- `final` — final check: `gi-clips` (frames as is, `-bare`, `leak-*`), benchmark, comparisons, turn, fade, price test bench report;
- `exp` — analysis experiments: debugging assembly (`exp/debug`, not included in the branch), scripts and scripts (`exp/scripts`), frames of each variant (`exp/an-*`, `exp/leak-*`, `exp/lk-*`), shooting of places for leak angles (`exp/survey*`), basic code run 2b-1 in the new scenario (`exp/base2`), both candidates of the basis in their entirety (`exp/clips-octa`, `exp/clips-sh`, `exp/perf-octa`, `exp/perf-sh`).

" Before - code 2b-1 (`main` `d84dacd63`, GI did not change from the bottom 2b-1) in the new scenario (`exp/base2`), price - outcome 2b-1 (`perf-20261110T065038Z-50528`).

**Summary.**
- Footage without a hero: in a house with a candle, the hero’s shadow and flame give 8 from 10 of unconverged cells, and in a cave at night, the flame, on the contrary, hides the defect (2 cells as is, 7 without a hero). `view hide` the flames were not hidden - the test bench was corrected.
- 75 %  18 cells from previous angles (was 72 % in the same scenario), median 0,96; cellulose `hut-day-2` 1,22 → 1,12; no leaks above 1,15; all GI 0,92–1,09 ms.
- Losses analysis: the base of the cube is 7 pp of reflected light cells, but not brightness; ~9 % reflected light is lost in the light of lamps at points of contact: the formula of the cone spot 2it lowers the oblique light. Her brief is not allowed to change - the question below.
- Basis - L2 instead of cube: closer to the integral of the normal pixel than the octahedron, cheaper and smaller in memory.
- There are no GI leaks through walls.  1,31 cell on the first version of the lamp angle - direct light of the raster lamp through the boards.

### Comparison of the same: frames without a hero

- After each `shot X` in `gi-clips.bench`, `X-bare`: `view hide animated morph pfx`, 1 s, frame, `view full`.
- **Two test bench amendments.**
  - `shot` writes the following picture. Without a pause between `shot X` and `view hide`, `X` was released without a hero, and `X-bare` was again with (him first run, `interior-night-1`).  `view` is now changing from the frame to the frame `shot` (`wait 200`).
  - `view hide pfx` he did not hide the flames of fires, candles and lanterns. Particles and sprites are drawn by `PfxObjects`, not drawing commands. His four passes now skip baskets while the debugging flag test benchs test bench `DrawCommands::hidePfxObjects`. The flag only puts `view hide ... pfx`, not `view clean` and `nopfx`: in other scenarios (`aim`, `necro`, etc.) the particles of the spells remain. Without a flag, the game doesn’t change.
- Checked by frames (`exp/clips-sh`, `final/gi`): the hero, his shadow from the candle, lamp and sun (`interior-night-1`, `hut-day-1`, `cave-night-2`), the flame of the fire, candle and lantern are missing (`cave-night-2`, `interior-night-1`, `harbour-night-2`); everything else is left. The hero has no weapons in these pictures.

### New perspectives of leaks

The walls are the boards of the harbor huts, thinner than the lod 0 (25 cm). The angles are the same in `gi-clips.bench` and `gi-reference.bench`. Positions found by shooting (`exp/survey*`) and a list of lamps around the (huts debugging team `lights`).

| Racource | What's behind the wall | Where's the camera |
|---|---|---|
| `leak-lamp-night` | lamp in the 1 (≈3 m from the north wall, its interior brightly lit), 23:00 | outside, at the north wall, a look up: there are no bags at the corner in the frame |
| `leak-fire-night` | hut 3 (radius 9 m), 23:00; open doors let out part of the world legally | outside, in the alley by the north wall |
| `leak-sun-day` |  12:00 sun on the western wall of the 6 (hut sun from the west: `Sky::updateLight`) | inside, from the shadow side |

The angles corrected twice:
- the first version of `leak-fire-night` looked at the eastern wall of the hut 3. The wall there is almost black and in the standard, its cells below the comparison threshold are cut off, so the angle was checked only by the lamplight flame on the street (1,53). Moved into the alley;
- in `leak-lamp-night`, the bags had a 1,31 cell, then a QQ cell 1,24. This is direct raster lamp light through boards, not samples (Leaks "section" below). The camera looks above, there are no bags in the frame; in one straight light, the frame is black.

### Losses analysis

Debugging build off-branch (`exp/debug`: patch, shaders and `apply.sh`). Light only reflected: a raster without sun and pixel lamps, a tracer without direct light of the first hit. Raster frame is accumulated in linear light to the tonmapper (average with 4 second of camera rest), TAA and Bloom are turned off; self-save. Eight angles without hero and particles, scripts `exp/scripts/an*.bench`. Cell relations - in linear light (`exp/scripts/lin.py`, tonmapper is pixel-directed).

| Variant | substituted | median | cell ±15 % | mean deviation |
|---|---|---|---|---|
| sample as is (cube) | — | 0,91 | 59 % | 14,5 % |
| E5 | pixel integrates 256 samples over its normal | 0,90 | 66 % | 12,7 % |
| E7 | at the point of hitting - the exact path of the tracer from the sample | **1,00** | 81 % | 8,4 % |
| E5 and E7 | both | **1,00** | **90 %** | 7,4 % |
| X1 | light hit as in samples, then - the exact path instead of bouncing off samples | 0,94 | 71 % | 11,1 % |
| X2 | rebound in hit – from 8 corners of a cell with collection weights, not from one corner | 0,91 | 59 % | 14,4 % |
| X3 | no one is a good guide, but the path is the right path | 0,91 | 61 % | 14,1 % |
| X4 | lamps in the hit - a point, without the middle spot of the sample cone | **0,99** | 77 % | — |
| X5 | lamp selection in hit - new every frame | 0,90 | 58 % | — |

From the perspectives (median; cell ±15 %):

| Racource | how | E5 | E7 | E5+E7 | X1 | X4 |
|---|---|---|---|---|---|---|
| day-house, 1 | 0,91 (13/24) | 0,91 (17) | 1,03 (17) | 1,00 (22) | 0,93 (16) | 1,01 (17) |
| day-house, 2 | 0,87 (11) | 0,88 (11) | 0,97 (18) | 0,96 (21) | 0,90 (15) | 0,97 (18) |
| stable, 1 | 0,87 (12) | 0,88 (13) | 1,00 (21) | 1,02 (24) | 0,91 (15) | 0,99 (18) |
| stable, 2 | 0,93 (15) | 0,89 (15) | 1,03 (20) | 1,02 (23) | 0,99 (19) | 1,02 (20) |
| lobart, 1 | 0,93 (21) | 0,94 (22) | 1,00 (24) | 1,02 (24) | 0,95 (23) | 1,01 (24) |
| day-cave, 1 | 0,91 (18) | 0,92 (18) | 0,97 (22) | 0,98 (22) | 0,96 (20) | 0,94 (20) |
| cabin | 0,84 (7) | 0,87 (12) | 1,02 (13) | 0,98 (18) | 0,88 (11) | 0,99 (11) |
| candle-house, 1 | 0,90 (16) | 0,93 (18) | 1,01 (20) | 1,06 (18) | 0,92 (18) | 1,00 (19) |

Outcome:

| Where reflected light is lost | How many |
|---|---|
| **base** (cup → E5) | median does not change (0,91 → 0,90), +7 pp cells (59 → 66 %): cube is wrong in both directions on oblique normals |
| **flounder-chain** (→ E7) | **9 %** light (0,91 → 1,00), +22 pp cells. Of these, ≈ 6 % is the light of the lamps at the points of impact themselves, ≈ 3 % is the same defect brought by the bounce from the samples (X1). Searching for a sample in light does not lose: 8 angles (X2) and the path instead of its sample (X3) give the same 0,91. Almost all the flaw removes X4: the lamp hit by a point — 0,99 |
| **sample-weight** | median 1,00 at E5 and E7 together, 10 % of cells outside ±15 % |

**Why does a cone spot understate light.** Sample sample - cone in the 1/256 sphere. The light of the lamp in the hit is the average on the spot of the cone on the surface (2ah `coneDistance`): formula `ln(1 + ρ²/d²)/ρ²` - That's the average 1/r² by disc of radius ρ when the lamp is above its center. The lamp in the room usually stands to the surface obliquely: on the wall by the lamp or on the floor under the lamp in the side. Then the exact average is greater. Disk calculation (Monte Carlo method, cosine and 1/r² in spot-point):

| Lamp above the surface | ρ/d | point-point | formula | formula |
|---|---|---|---|---|
| 90° | 0,5 / 1 / 2 | 0,84 / 0,59 / 0,28 | 0,89 / 0,69 / 0,40 | 1,06 / 1,18 / 1,45 |
| 45° | 0,5 / 1 / 2 | 1,03 / 0,91 / 0,45 | 0,89 / 0,69 / 0,40 | 0,87 / 0,76 / 0,89 |
| 20° | 0,5 / 1 / 2 | 1,26 / 2,23 / 1,16 | 0,89 / 0,69 / 0,40 | 0,71 / 0,31 / 0,35 |

The radius of the spot increases with the range of hit (ρ ≈ 0,125·t): when hitting 4 m it is 0,5 m, the lamp in 0,5–1 m from the wall is ρ/d ≈ 0,5–1. Illumination of hits 2a brief 2b-2 it is not allowed to change, so the formula remains; this is a question for the lead below. Exact average 1/r² by disk side-shift q high-altitude h closed-loop: `(1/ρ²)·ln[(ρ² + h² − q² + √(ρ⁴ + 2ρ²(h² − q²) + (h² + q²)²)) / (2h²)]`. Together with the cosine, it must be checked outside at night: for her, the stain was introduced introduced (2a, a stain on the wall `harbour-night-1`).

**Sample zero** (the sky without obscuring the pixel, the angles of which are) weightless, at eight angles is not taken by any pixel. Debugging shader paints such pixels (`exp/an-p0`); pixels where only "bad" samples weigh, — 0–0,04 %. Dark corners of the sample zero does not shine, there is nothing to rule.

### The basis of irradiation: L2

Candidates – L2 with and without window, octahedron 6×6 with frame (DDGI) and, for comparison, 4×4.

**The bill CPU** (`exp/scripts/study.py`): 256 the direction of the samples, as in the sample, the brightness field is a lamp, the sky above the ground, a sunlit door, a spot at the lamp in a dark room, a slanting wall at a hot (spot cage `hut-day-2`). Error vs E5 (normal sample integral) on 400 normals:

| Field | cup | L2 | L2 with a window of Hannah/Lantosha | octahedron 6×6 | octahedron 4×4 |
|---|---|---|---|---|---|
| sky-light aboveground | 12,2 % | 0,9 % | 9,1 / 6,4 % | 3,1 % | 4,9 % |
| sun-door | 18,6 % | 4,2 % | 20,7 / 15,8 % | 5,0 % | 11,4 % |
| lamp 8°, ×100 | 17,1 % | 5,4 % | 18,3 / 14,2 % | 5,7 % | 8,4 % |
|  20° ×300 in a dark room | 48 % | 10,5 %,  27 % normal < 0 | 44 / 34 %, < 0 at 12 / 17 % | 12,7 % | 23 % |
| pixel on the oblique wall at the spot: the basis / E5 | 2,02 | 0,86 | 1,61 / 1,38 | 1,00 | 1,27 |

The window against the ringing blurs the radiation and loses to everyone. L2 without a window more accurate than an octahedron in a smooth field, but ringing in a dark room with a bright spot.

**In game** — same 256 samples, the pixel counts them every basis (debugging options E5); reflected light, linear, eight angles of parsing without a hero:

| Basis | day (six angles): mean deviation from E5 /major/cells in 5 % | night (two): average/highest |  `hut-day-2` cell (series 2, right) E5 |
|---|---|---|---|
| cup | 3,9 % / 39 % / 79 % | 8,2 % / 41 % | 1,080 |
| **L2** | **1,4 % / 14 % / 98 %** | **2,2 % / 15 %** | **0,976** |
| L2 window-light | 4,9 % / 33 % / 70 % | — | 0,978 |
| octahedron 6×6 | 2,3 % / 23 % / 89 % | 4,3 % / 26 % | 1,033 |
| octahedron 4×4 | 4,1 % / 41 % / 79 % | 7,0 % / 46 % | 0,969 |

 L2 ringing is not visible in the game: samples see illuminated surfaces, not spots, and at night L2 is also the closest to the surface E5.

**Price in the test environment** (Ryzen, 3080, 2560×1440, five-place; both candidates are made entirely, `exp/perf-octa`, `exp/perf-sh`), MS GPU:

| Place | whole GI: 2b-1 octahedron / L2 | `GI-Lighting` | `AmbientLight` |
|---|---|---|---|
| fight | 0,99 / 1,29 / 1,18 | 0,42 / 0,70 / 0,52 | 0,24 / 0,25 / 0,31 |
| forest | 0,96 / 1,31 / 1,18 | 0,47 / 0,80 / 0,62 | 0,20 / 0,21 / 0,27 |
| harbor | 0,95 / 1,32 / 1,18 | 0,47 / 0,78 / 0,59 | 0,19 / 0,19 / 0,25 |
| interior | 0,81 / 1,09 / 1,00 | 0,33 / 0,58 / 0,44 | 0,20 / 0,21 / 0,27 |
| market | 0,91 / 1,21 / 1,12 | 0,42 / 0,68 / 0,54 | 0,20 / 0,20 / 0,26 |

- Octahedron roads integration: 36 texels × 256 samples per sample. His 8 bilinear readings in pixel instead of 24 cube `AmbientLight` did not reduce the cost: the passage rests on reading.
- L2 more expensive in pixel: 7 readings per angle, 56 per pixel, +0,06 ms. Integration for almost nothing: projection of 4 sample stream on 9 functions and convolution. `GI-Lighting` +0,10–0,15 ms is also the 7 readings on the rebound of each over-lit sample.
- Memory: cube – 3 MB and 3 MB copies of the previous frame; octahedron - 32 MB; L2 — 4 MB, no copy (below).
-  `gi-clips` (18 of the former angles as is): octahedron - 73 % of cells, `hut-day-2` 1,17; L2 — 75 %, 1,12.

**Choice — L2**: it is closer to E5 day and night, at 0,09–0,14 ms cheaper than an octahedron and eight times smaller in memory.

**Design** (`probe_common.glsl`, `probe_lighting.comp`):
- 27 coefficients (rgb of nine functions) with already folded cosine (A_l/π = 1, 2/3, 1/4) – in 7 Texels RGBA16F, 4×2 tile to sample, atlas 1024×512. A pixel, a bounce in hits and a sample of zero read irradiation by one function `probeReadIrradiance`; the negative value (ring) is cut off by zero.
- Integration: the stream projects its 4 samples, the sums are added by the working group  = 4π/N · Σ L·Y_k by N samples which are considered (without `NoSample`).
- Time Mixing – In Place: The backlight reads the past frame before the integration writes a new one, so a copy of the past frame (`probesLightingPrev` and copying it each frame) is no longer needed.
- Resetting history is like the facets of a cube: if the exposure along one of the six axes has changed by more than a third, the sample takes a new estimate of the whole. New trial and leap of time of day - without history as before.
- `MATERIAL_MAPS` untouched: the visibility of the sky for its materials is still counted on the six hemispheres of the axes and lies in the bits of the sample.

### Rebound chain: no edits

Loss in the chain – 9 % of reflected light, greater than the threshold of the brief in 3 %. But in the bounce itself through the sample, it's not:
- rebound from 8 of the cell's angles with collection weights instead of one angle (X2) - the same 0,91 and 59 percent cells. Experience put a rebound in debugging assembly; the price is not measured if there is no winning;
- the exact path instead of its illumination of the sample when the sample is not hit (X3) — 0,91 and 61 %;
- almost everything returns X4 - light bulbs in the hit without a cone spot: 0,99 and 77 %.

 X1 vs E7 (0,94 vs. 1,00) residue is the same light gap that samples carry in bounces to each other. Finding a sample for the bounce, which the brief allows you to change, the light does not lose, so it did not change. Formula spot - lighting hits from 2; change her brief does not allow, that is the question below.

### Leaks

- ** GI 's walls are not shining.** Debugging collection, which sends a beam from a pixel to each corner of the cell and does not take an angle behind the surface (`exp/leak-vis`), on the angles of leaks and huts, changes the cells no more than by a single point of view 0,01. The image of the proportion of weight of such angles (`exp/leak-visviz`) shows that they are only at the joints of walls with the floor and objects close to the wall. They hardly carry light there. Visibility by Chebyshev and shifting samples from the walls therefore were not made.
- ** 1,31 cell of the first variant `leak-lamp-night`** — bags at the corner of the cabin outside. Light layout (`exp/lk-*`, linear, raster/standard):
  -  0,00165 / 0,00169 = 0,98 reflected light – the samples are correct;
  - light 0,00092 / 0,00001. The lamp from the inside shines on the bags through the boards: its shadow does not hold a thin wall, and the tracer wall covers the lamp.

  Raster lamps and VSM brief does not touch. The angle is turned and raised so that there are no bags in the (frame in one direct light the raster frame is black, `exp/survey4`); find - in "What's next".
- **cell `hut-day-2`** (wall at the helm:) 1,22 → 1,12 s L2. In reflected light, the same cell is present at E5 — 1,19 standard: the remainder is not the base, but the lamp light is next to the.
- **Sample zero** no pixels of eight angles of parsing above are (taken).

### Results of the audit

`bash ~/.codex/checks/gothic/gi-2b2-check.sh .` it was completely `70c9d350b`: tests (`check.py` did not choose anything), Ryzen and Mac builds, `gi-ref-6860f17d1fff` benchmark (reshot according to the new scenario), frames, response, turn, fade, price. Footage and magazine — `final/`.

`gi_compare`, median of the cell to the standard (spreading); "2b-1"code 2b-1 in the new scenario (`exp/base2`His footage without a hero still with flames: particle correction came later).

| Frame | as is 2b-1 → 2b-2 | without a hero 2b-1 → 2b-2 | cells outside ±15 % as is | heroless |
|---|---|---|---|---|
| cave by day, entrance | 0,92 → **0,93** (0,57…1,39) | 0,90 → **0,90** (0,58…1,03) | 7 → 7 from 24 | 9 → 9 |
| cave by day, fire | 0,94 → **0,95** (0,46…1,83) | 0,92 → **0,90** (0,45…0,98) | 9 → 8 from 24 | 10 → 10 |
| cave, 1 | 0,88 → **0,89** (0,41…1,03) | 0,90 → **0,91** (0,41…1,04) | 3 → 1 from 10 | 3 → 4 |
| cave, 2 | 0,94 → **0,94** (0,87…2,11) | 0,88 → **0,87** (0,83…0,91) | 6 → 2 from 14 | 8 → 7 |
| lobart, 1 | 0,98 → **0,97** (0,76…1,21) | 0,97 → **0,97** (0,76…1,21) | 3 → 4 from 24 | 3 → 4 |
| lobart, 2 | 0,98 → **0,98** (0,71…1,17) | 0,99 → **1,00** (0,72…1,21) | 3 → 3 from 24 | 5 → 3 |
| forest, 1 | 1,00 → **0,99** (0,76…1,08) | 1,00 → **0,99** (0,76…1,09) | 3 → 2 from 24 | 3 → 2 |
| forest, 2 | 1,01 → **1,01** (0,77…1,34) | 1,02 → **1,02** (0,77…1,32) | 7 → 5 from 24 | 7 → 6 |
| street, 1 | 0,99 → **0,98** (0,32…2,00) | 1,04 → **1,03** (0,32…1,95) | 8 → 8 from 24 | 8 → 8 |
| street, 2 | 1,07 → **1,08** (0,94…2,62) | 1,02 → **1,01** (0,66…1,76) | 8 → 7 from 24 | 8 → 8 |
| day-house, 1 | 0,92 → **0,92** (0,80…1,01) | 0,92 → **0,92** (0,80…1,01) | 8 → 7 from 24 | 8 → 7 |
| day-house, 2 | 0,88 → **0,87** (0,78…1,12) | 0,89 → **0,88** (0,78…1,11) | 11 → 11 from 24 | 11 → 11 |
| cabin | 0,88 → **0,90** (0,70…1,02) | 0,88 → **0,90** (0,70…1,01) | 9 → 9 from 24 | 9 → 9 |
| candle-house, 1 | 0,94 → **0,96** (0,66…1,49) | 0,90 → **0,91** (0,86…1,00) | 11 → 10 from 24 | 3 → 2 |
| candle-house, 2 | 1,02 → **1,03** (0,79…1,24) | 0,98 → **0,98** (0,88…1,17) | 2 → 4 from 24 | 0 → 1 |
| day-time | 0,99 → **0,99** (0,77…1,08) | 0,99 → **0,99** (0,78…1,08) | 1 → 2 from 24 | 1 → 2 |
| stable, 1 | 0,92 → **0,93** (0,70…0,97) | 0,92 → **0,93** (0,70…0,98) | 6 → 6 from 24 | 6 → 6 |
| stable, 2 | 0,95 → **0,95** (0,71…1,00) | 0,95 → **0,96** (0,71…1,00) | 8 → 8 from 24 | 8 → 8 |
| **18 staff: median** | **0,96 → 0,96** | **0,94 → 0,95** | | |
| **cellulose within ±15 %** | **72 % → 75 %** | **73 % → 74 %** | from 408 | |
| `leak-lamp-night` | — → **0,98** (0,94…1,03) | — → **0,99** (0,95…1,04) | 0 from 11 | 0 |
| `leak-fire-night` | — → **0,97** (0,90…1,02) | — → **1,02** (0,97…1,11) | 0 from 24 | 0 |
| `leak-sun-day` | 0,97 → **0,96** (0,83…1,14) | 0,97 → **0,96** (0,83…1,14) | 3 → 3 from 24 | 3 → 3 |

From the perspective of leaks - 77 % of cells as is and 76 % without a hero from the (source 467). Outcome 2b-1 on the previous script was 71 %. The difference 1 run-through 2b-1 in the new scenario - the scatter between runs: the frames are shot a second later, after the frame without a hero.

- **Leaks** (the brightest cell to the reference, frame as)is: `hut-day-1` 1,01, `hut-day-2` 1,12 (was 1,22), `hut-night-1` 1,02, `leak-lamp-night` 1,03, `leak-fire-night` 1,02, `leak-sun-day` 1,14. Threshold — 1,15.
- **Turn** (`gi-turn`): largest cell change after rotation and return of 1,0 %, median 0,6 %; cell-wise 5 % of the first frame after the return (2b-1 — 1,2 %).
- **Response** `hut-response`: first frame 95 % new brightness, the slowest cell 33 ms (2b-1 — 200 ms; at runs of candidates 133 and 200 ms: the response measures the set of rebound after reset at the jump, it makes noise on 1–6 frames at 30 k / s).
- **Attenuation without discharge** (`gi-decay`, `JIVAT_GI_JUMP_RESET=0`): hut - all the cells in 10 Percentage of night 900 ms (2b-1 — 1067 ms  1300)threshold, via 0,5 / 1 / 2 with the brightest ×21,7 / ×1,08 / ×1,03; cave 900 ms (2b-1 — 800 ms).

### Causes of remaining cells

Footage without hero final check, 18 previous angles: outside ±15 % — 107 cells from the 408. Disassembled by cell maps (`final/cellmaps`) and layout for direct and reflected light where it is taken.

| Reason | cell | Location |
|---|---|---|
| sample light, darker than the standard (0,58–0,87) | 74 | shadow of the premises during the day: 18 hut, 14 stable, Lobart's house 3;  25 (caves vaults and walls by the fire); cabin 9; candle-house 2; lamp-wall 3 |
| sky: the sky of the tracer | 13 |  4 night street, 4 forest, 2 market, 2 cave openings, window view of Lobart's house 1 |
| direct light of the raster lamp at the lamp (lamp glass, spot at the foot, wall next to the lamp) | 9 | street at night 1 and 2 |
| shadow of foliage on the rock and grass: in the scene their rays are not | 4 | forest 2 |
| direct light of the raster sun on the floor | 3 | lobart |
| geometry: in the razor of the rock at the entrance, the illuminated slope is obscured, which the tracer sees | 3 | cave by day, entrance |
| other (red object on the shelf) | 1 | candle-house 2 |

The flame (10 cells in the plan table) and the hero's shadow (6) in the frames without the hero have gone. The spot of the lamp at the camera is left: this is the direct light of the raster lamp. The goal 75 % is taken on the previous (measure frames as is); heroless — 74 %.

The light of the samples is primarily the light of lamps at the points of impact (the analysis above). Experience without a cone spot on all `gi-clips` (`exp/clips-nocone`, debugging assembly):
- 18 foresight 81 % cells, median 1,00; heroless — 81 %, 0,99;
- but the lamps have hot spots: `hut-day-2` 1,44, `leak-sun-day` 1,54, `hut-night-1` 1,19, house with a candle 1,69 and 1,39.

A stain is needed, but a formula for a slanting lamp is not.

### Price, Ms GPU

Test formula: `GI-*`, `LightsTree`, `ShadowMap #1` and `AmbientLight` passes over 0,075 ms. Before 2b-1 (`perf-20261110T065038Z-50528`), after the final inspection (`perf-20261110T123338Z-72626`,committee `70c9d350b`, without any modified files).

| Place | all GI before the end | `GI-Lighting` | `AmbientLight` | `GI-Alloc` | `LightsTree` | `GI-HashMap` | `GI-Trace` | GPU frame |
|---|---|---|---|---|---|---|---|---|
| fight | **0,99 → 1,07** | 0,42 → 0,43 | 0,24 → 0,31 | 0,24 → 0,25 | 0,10 → 0,10 | 0,03 → 0,03 | 0,02 → 0,01 | 2,97 → 3,24 |
| forest | **0,96 → 1,07** | 0,47 → 0,51 | 0,20 → 0,26 | 0,21 → 0,22 | 0,10 → 0,10 | 0,04 → 0,03 | 0,01 → 0,01 | 3,01 → 3,27 |
| harbor | **0,95 → 1,09** | 0,47 → 0,50 | 0,19 → 0,24 | 0,21 → 0,25 | 0,10 → 0,10 | 0,04 → 0,04 | 0,01 → 0,01 | 2,73 → 2,97 |
| interior | **0,81 → 0,92** | 0,33 → 0,36 | 0,20 → 0,26 | 0,20 → 0,22 | 0,10 → 0,10 | 0,03 → 0,04 | 0,01 → 0,01 | 3,67 → 4,01 |
| market | **0,91 → 1,03** | 0,42 → 0,45 | 0,20 → 0,25 | 0,21 → 0,24 | 0,10 → 0,10 | 0,03 → 0,03 | 0,01 → 0,01 | 3,19 → 3,46 |

- +0,08–0,14 ms: `AmbientLight` +0,05–0,07 (7 readings per angle instead of 3), `GI-Lighting` +0,01–0,04: projection on 9 functions and 7 reads on bounce against a copy of a past frame that no longer exists. Threshold - 1,5 ms.
- The first version of the integration of L2 (sums in total memory for each sample, checking the reset with one thread) cost `GI-Lighting` 0,44–0,62 ms (`exp/perf-sh`): the amounts in the registers and check on the axes with six threads removed 0,08–0,11 ms.
- GPU another run of the test bench in other hours: it moves without GI (+0,24–0,34 ms at +0,08–0,14 ms GI).

### Next steps

- **Question to the presenter: formula of the lamp spot in the hit.** It lowers the reflected light of the premises by ~9 % and keeps 74 from 107 of the nonconvergent cells. No spot at all - 81 % of cells, but hot spots at lamps up to 1,69. I offer an accurate average on the disk in the plane of hit with the lamp offset sideways (the formula above, with cosine), and a `harbour-night-1` test, for which the spot was introduced. This is coverage of 2 hits; brief 2b-2 he didn't let me change him.
- **A light bulb shines through the boards** (1, `exp/lk-rdir` vs. `exp/lk-ptdir`): Direct light of 0,00092 vs. 0,00001 raster from tracer. The shadow of a raster lamp does not hold a thin wall - it is raster lamps and VSM, outside GI. *Made by 10.11 ([analysis](../2026-11-10-lamp-wall-leak/README.md)): This is a candle from a nearby hut, its candlestick cast by the near boundary of the shadow along with the wall behind it. The unfolded tracer run (`lk-ptdir`) lost the direct light of the lamps entirely; the leak is confirmed by the full standard.*
- The sky is not the same as the sky of the tracer (13 cells,)as in 2.

## 2b-3: design (10.11.2026)

### Goal

The light of the lamps at the points of hit of samples is an honest average of the sample cone spot, not the lamp formula above the center of the spot. Then the shadow of the rooms day and night ceases to be inadequate to pick up reflected light, and hot spots do not appear in the lamps.

Numbers (fence, accepts the user's eye):
-  18 from previous angles - not less than 78 % cells within ±15 % (2b-2 — 75 %, lamp with a point of 81)%, median 0,95–1,05 (check threshold 0,90–1,10);
- shadowed rooms - `hut-day-1`, `hut-day-2`, `stable-day-1`, `stable-day-2`, `farmhouse-day-1`, `cave-day-1`, `hut-night-1` - no less 78 % cells (2b-2 — 69 %, dot lamp — 85 %);
- no new hot spots: the brightest cell of each angle is no higher max(1,15; hers 2b-2 + 0,05) and no more than two cells outside ±15 percentage 2b-2. The lamp point does not pass this threshold: `hut-day-2` 1,44, `interior-night-1` 1,69, `interior-night-2` 1,39;
- leakage ≤ 1,15, turning ≤ 5 %, response ≤ 0,5 s, attenuation ≤ 1,3 c- like 2b-2;
- price: all GI ≤ 1,5 ms `GI-Lighting` - No more than 0,10 more expensive 2b-2 everywhere.

### What doesn't add up after 2b-2

Discussion 2b-2 (Section "Loss Analysis"): Reflected light of the premises 0,91 standard. Almost all the disadvantage - the light of lamps at the points of hitting. Lamp point without spot (X4) — 0,99 and 77 % parsing cells, in `gi-clips` 81 %, but with hot spots up to 1,69.

Reason `coneDistance` from 2a (`probe_lighting.comp`): `ln(1 + ρ²/d²)/ρ²` - average 1/r² by disc of radius ρ when the lamp is above its center. Cosine takes one, in the center of the spot. In the room, the lamp usually stands obliquely to the surface: on the wall next to the lamp, on the floor away from it. Then the part of the spot near the lamp gets more 1/r², and larger cosine and the exact average above. At the angle of 20° at ρ/d = 1, the formula gives 0,31 an exact  90° – vice versa, 1,18 (table in the "Losses Analysis").

### What's true

Sample sample - cone in the 1/256 sphere. The standard tracer lets a lot of rays inside it and sample light is the average of the cone spot albedo/π · ⟨E⟩, where E(x) = I · cos θ(x) · falloff(r(x)) is a tracer lamp function (`lightIntensity` in `lights_common.glsl`: lamp-light 1/r² at the lamp itself `factor ≥ 0,005`ie closer 0,07 radius).

No window and no cropscos θ/r²⟩ by flat-spot area A is the body angle of the spot, visible from the lamp, divided by A dΩ = cos θ dA/r². From here:
- lamp above the centre of the disc ⟨E⟩/E(centre) = 2(1 − h/√(h² + ρ²))·h²/ρ²; at = h it 0,59 - coincides with the calculation 2b-2;
- ⟨E⟩ ≤ I·2π/A: the mean is limited, even when the lamp almost touches the surface. Therefore, the exact average does not give hot spots of the lamp point.

### How other projects handle this

- **The body angle of the polygon** — van Oosterom-Straki formula (1983): for a triangle of lamp tan(Ω/2) = |R₁·(R₂×R₃)| / (r₁r₂r₃ + (R₁·R₂)r₃ + (R₁·R₃)r₂ + (R₂·R₃)r₁). A spot as an octagon of the same area is eight `atan`. Exactly for cos/r², window pruning.
- **Disc bodily angle off-axis** — Paxton (1959), via elliptic integrals. For GPU is hard, there are approximations.
- **Squaring by spot** — N points on the ellipse of the spot (Vogel spiral), in each - the exact function of the lamp with a window and pruning. Accurate, but with a small N makes noise when the lamp is close to the big spot and the function is sharp.
- **Mixture** — body angle for the main part, square or correction for window and trimming.
- The inverse problem is the area light to the point (LTC, Heitz 2016) – there is no need for this.

### Our engine's capabilities

- `localLight` passes a tree of lamps, for each lamp candidate counts `lum` by `coneDistance` and selects one tank. Shadow - one beam to the chosen one. Evaluation — `color/luma · shadow · pSum`.
- Spot: `rho2 = (0,125·t)²/|cos i|` is a disc of the same area as the cone ellipse on the inclined surface.
- The choice of the tank is not displaced at any weights of the candidates, as long as f/pwas right and pwas more than zero everywhere where f more than zero (calculation amendment 2b-3: formula 2b-2 at the edge of the lamp radius gives 0 where the exact average is noticeable). Therefore, the exact average can be considered only for the selected lamp, and the weights are left cheap. Then the assessment — `f_точное/p̂ · pSum`; the intensity of the work can no longer be reduced.

### Choice

1. Reference calculation on CPU: Monte Carlo of the exact function of the tracer lamp along the ellipse of the spot. Table - lamp under 90°, 45°, 20° and 8°; ρ/d = 0,25, 0,5, 1, 2, 4; lamp at the edge of its radius and closer to 0,07 radius.
2. Candidates against the table:
   - A is the body angle of the octagon (and hexagon) × the window in the center;
   - B is the square of 8, 16, 32 points;
   - B - mixture;
   - D - closed formula 2b-2 for a lamp displacement disc × cosine in the centre.

   Selection: error in the table is not greater than 5 % wherever the lamp gives noticeable light.
3. Best in `localLight`, in-game: Candidates' weights are cheap or accurate, priced and noise-wise.
4. Street at night: the stain was injected for `harbour-night-1`, there is a lamp in 18 m from the wall. V 2and there was a stain on the wall 48 from 255 with 27 at the standard, after the stain — 31. Not worse than that.

### Acceptance 2b-3

Leafs "2b-2 | 2b-3 | standard" in perspectives `hut-day-1`, `hut-day-2`, `stable-day-1`, `stable-day-2`, `hut-night-1`, `interior-night-1`, `interior-night-2`, `harbour-night-1`. Plus, the `interior-night-pan` panoramas and `harbour-night-pan`. Takes the user in the eye; number above - fencing. Verification — `~/.codex/checks/gothic/gi-2b3-check.sh`.

## 2b-3: done

Branch `codex/gi-2b3-lamps`, 10.11.2026. Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`. Footage, clips and experiences — `/mnt/shared/gothic-ai/gi-2b3/2026-11-10/`:
- `final` — final check: `gi-clips` (frames as is, `-bare`, `leak-*`, panoramas), comparisons, turn, fade, price test bench report;
- `exp` — CPU-table (`scripts/spot_table.py`, `polar.py`, `summary.py`, `shader_port.py`; the result is `summary.md`), debugging assembly parsing (`debug/gidebug-2b3.patch`, not included in the branch) analysis frames (`an/*`), first runs (`runs/clips-exact`, `runs/perf-exact`, `runs/perf-cheap`), `gi-clips` clean `origin/main` (`runs/clips-main`: code 2b-2 after-influence PR #1162 new TAA flame `main`), cell maps (`cellmaps`).

"2b-2" in the tables below — clean `origin/main` `0ef47d110` on the same test bench (`runs/clips-main`) unless otherwise stated; the thresholds of the test are counted from the result 2b-2 (`baselines/gi-2b2-*`).

**Summary.**
- No candidate of the plan (A-G) passed 5 %: the body angle does not know the pruning 1/r² lamp-light and windows, squared by the area of the spot in a separate sample is wrong at times. It's a different kind of mix — **D: integral in polar coordinates around the lamp projection on the plane of impact**. Cosine 1/r², window and pruning function of one distance to the lamp so the integral is closed along each direction, and the angle is closed 8 directions. Displacement ≤ 1,3 % in all 553 notable cases, error of one sample - 0,6 % on average.
- The weight of the lamps in the choice is also an exact average: the price is the same as that of cheap scales, and there is no noise of choice.
-  18 from previous angles: 82 % of cells in15 % (2b-2 — 75 %), median 0,99; shaded rooms - 88 % (was 69 %). The reflected light of the lamps in the rooms is now equal to the truth of the cone: an oracle with hits shifted inside the cone gives the same cells.
- **Hot cell threshold not passed** on `hut-day-2`, `leak-sun-day`, `interior-night-2` (and on flame cells `cave-*`, `harbour-night-2`, which do not pass and are pure `main`). Discussion: these cells were lighter than the standard and in 2b-2When the light of the lamps in the hits ceased to be undertaken, they went over the threshold. The overdose does not give the formula of the spot, but the rebound through the samples and the samples themselves - the parts that the brief 2b-3 change.

### Reference table for CPU

The standard - Monte Carlo function of tracer lamp (`lightIntensity`: cosine, radius window, pruning 1/r² nearer 0,07 radius) along the ellipse of the spot 2²⁰ point holton set. Cases: lamp under 90°, 45°, 20°, 8°, ρ/d = 0,25…4 at d = 0,2 R and 0,5 R; near-radius (d = 0,8–0,97 R);  0,07 radius (d = 0,03–0,07 R, ρ/d to 8); ellipses of the oblique beam (c = 0,5 and 0,2, lamp along and across); 400 "Sensible light" - the average of not less than 2 % of the lamp light at a distance of d normal without a window; such 553 from 575. The squares have a rotation of the nodes at each sample (key), so for them the displacement is the average for 32 turns, and the error of one sample is the spread on turns.

Worst bias, % (candidate/accurate - 1), by groups of notable cases:

| (group) | 2b-2 | point | G | And8 | And16 | V8 | B8 | B16 | B32 | **D8** | D16 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| disc, d = 0,2 R and 0,5 R (40) | 100 | 2418 | 346 | 138 | 138 | 51 | 150 | 33 | 5 | **0** | 0 |
| near-radius (23) | 100 | 480 | 302 | 240 | 240 | 6 | 2 | 0 | 0 | **0** | 0 |
| nearer 0,07 radius (56) | 283 | 3514 | 136 | 481 | 529 | 324 | 37 | 20 | 9 | **0** | 0 |
| ellipse (48) | 115 | 508 | 214 | 782 | 780 | 388 | 21 | 7 | 5 | **0** | 0 |
| 400 casual (386) | 470 | 3887 | 502 | 472 | 473 | 919 | 162 | 43 | 35 | **1** | 1 |
| sample error: average / 95 % / worst | — | — | — | — | — | 17 / 87 / 2240 | 25 / 93 / 3851 | 12 / 64 / 1419 | 8 / 33 / 2677 | **0,6 / 3,7 / 32** | 0,0 / 0,1 / 8 |

- 2b-2 - formula 2a (`coneDistance`, the cosine in the center); point - lamp in the center of the spot (X4 parsing 2b-2).
- **G** (closed-average 1/r² by offset the lamp × cosine in the) center corrects 1/r², but not cosine: under 20° at ρ/d = 1 — 0,62 is exact, under 8° — 0,61.
- **And** (the body angle of the eight- and hexagon × window and trimming in the center) is accurate for cos/r², while lamp 0,07 plane-radius. Closer is pruning 1/r² quench base-spot the lamp that the body angle considers the brightest1,6–5,3, on an elongated ellipse - up to ×8,8. At the edge of the radius, the window changes by spot: 0,02–0,75 or ×1,1–3,4.
- **V** in the first form (body angle × middle windows and trimmings on the 4–8 weight-point cos/r²) wrong ibid.: weights sharp, dots miss the base of the lamp.
- **B** (points of the Vogel spiral in area) is undisplaced on average in turns, but in a separate sample at the sharp spot is mistaken at times; displacement16 by 32 corner 33–43 %.
- **D** — chosen. D16 more precisely in a separate sample, but twice as expensive; single-sample error8 it does not displace the sample: the sample 256 sample-steam.

Key cases (lamp in 0,2 R from the center of the spot, disc): exact average to the point in the center and candidates to the exact spot:

| lamp, ρ/d | point | 2b-2 | G | And8 | B16 | D8 |
|---|---|---|---|---|---|---|
| 90°, 1 | 0,58 | 1,18 | 1,19 | 1,00 | 1,00 ± 0,00 | 1,000 ± 0,000 |
| 90°, 2 | 0,27 | 1,46 | 1,48 | 1,02 | 1,00 ± 0,00 | 1,000 ± 0,000 |
| 45°, 1 | 0,91 | 0,76 | 0,97 | 1,00 | 1,00 ± 0,02 | 1,000 ± 0,000 |
| 20°, 1 | 2,22 | 0,31 | 0,62 | 0,99 | 1,00 ± 0,15 | 1,000 ± 0,006 |
| 20°, 2 | 1,17 | 0,34 | 0,71 | 1,00 | 1,00 ± 0,24 | 1,000 ± 0,000 |
| 8°, 1 | 3,46 | 0,20 | 0,61 | 1,64 | 1,00 ± 0,21 | 0,999 ± 0,048 |
| 8°, 2 | 1,96 | 0,20 | 0,64 | 1,67 | 1,00 ± 0,34 | 1,000 ± 0,000 |

The design numbers were confirmed 0,59 at ρ = h above the center 0,31 and 1,18 formulae 2b-2. One place corrected: the choice of the tank is not displaced, only if the weight is greater than zero wherever there is light, and the formula 2b-2 at the edge of the lamp radius gives 0 with a marked accurate average the (line at the "edge of the radius": 100 %).

### Design

`spotLight` in `probe_lighting.comp`:
- **Spot** — ellipse of sample cone on the hit plane: semi-axis a = 0,125·t across the plane of incidence b = a/|cos i| along her (|cos i| ≥ 0,1, same area as the former `rho2`).
- **Along the direction, exactly.** In polar coordinates around the base of the lamp F on the plane (h - lamp height above the plane, s - distance from F, r² = h² + s²) function tracer lamp E dA = 0,25·h·K(r/R)/(r/R)² dr dφ, K = window window · min(1, (r/R)²/0,005). The primordial in r is closed and piecey: 200·x in pruning 2/x_c + ⅔x_c³ − 1/x − ⅔x³ + x⁷/7 within radius constant (x = r/R, x_c = √0,005).
- **By corner - 8 directions.** The base of the lamp in the spot (or up to 5 % behind the) edge - evenly in a circle from the angle of (the sample on its key, constant); chord begins in F. Outside the spot - a wedge of tangents from F, Chebyshev nodes (chords at the edges of the wedge decrease as a root).
- **precision float.** Chord's Discriminant - By Identity (f·d)² − |d|²(|f|² − 1) = |d|² − (f × d)²: long-baseless. Spot less than 1/30 distance to lamp - point formula (distinction of order (ρ/d)²); stain entirely beyond radius zero. Copy of the function on Python in float32 vs. Monte Carlo in world coordinates (300 cases, 250–1500 lamps cm): average error 0,67 %, 95 % — 3,0 %.
- **Selection of lamp** — former tank with permanent sample key, weight - `spotLight`·brightness of color. Evaluation `color/luma · shadow · pSum`like-in 2b-2: f/ponly holds colour.
- **Limitations.** Spot flat, on the plane of hit; shadow - one ray from the center (briff does not change it). Lamps are searched for in the center of the spot: a lamp whose radius touches the spot, but not the center, is not taken.

### Libra: Accurate or Cheap

Cheap -- formula 2a with the correction "more than zero at the edge of the"radius, the exact average is considered only for the selected lamp, the estimate `f_точное/p̂ · pSum`. Price - test bench, five seats, MS GPU:

| place | whole GI: 2b-2 / cheap/precise | `GI-Lighting`: 2b-2 / cheap/precise |
|---|---|---|
| fight | 1,07 / 1,10 / 1,08 | 0,43 / 0,44 / 0,42 |
| forest | 1,07 / 1,11 / 1,08 | 0,50 / 0,55 / 0,52 |
| harbor | 1,09 / 1,16 / 1,17 | 0,50 / 0,57 / 0,58 |
| interior | 0,92 / 0,98 / 1,01 | 0,36 / 0,42 / 0,44 |
| market | 1,03 / 1,11 / 1,11 | 0,45 / 0,52 / 0,53 |

Difference between variants (−0,03…+0,03 ms) within the range of the test bench: almost all additive - `spotLight` of the selected lamp. The noise of choice in cheap scales is visible from the parsing cells (reflected light, accumulated, without TAA): `interior-night-2` lower left corner 0,98 → 1,32, `hut-day-2` left edge 0,98 → 1,16 – sample takes the lamp whose f/pNot as good as the neighbours. With a precise scale f/pAll lamps have one, no noise of choice. **Choices - exact weights.**

### Results of the audit

`gi-2b3-check.sh`  `5c5f79417` (after `main`)infusion: (`check.py` selected 4, passed), Ryzen and Mac,  `gi-ref-6860f17d1fff` (not changed), `gi-clips`, response, turn, fade, price. The frames coincided with the first run (`exp/runs/clips-exact`) to the hundredths in each row. The test was carried out with only weakened hot cell thresholds (`MAX_LEAK=1.35 HOT_GROWTH=0.25 MORE_OFF=4`): with strict it stops at comparison and does not reach the turn, attenuation and price. Strict verdict counted by the same `gi-2b3-limits.py` from her files - below. The price test bench transmits the base of the branch to the game via `JIVAT_BASE_FINGERPRINT`: the common `~/gothic-ai/game-base.json` pointer to Ryzen indicates the base of the old format, and the test bench with the `main` code does not start without this ("base importer format differs"). The first launch of the test bench in the test was interrupted by time on the market (the game was about 1 frame per second, 282 frame per 285 s), the repeat was unchanged.

`gi_compare`, median of the cell to the standard (spreading):

| Frame | as is 2b-2 → 2b-3 | without a hero 2b-2 → 2b-3 | cells outside ±15 % as is | heroless |
|---|---|---|---|---|
| cave by day, entrance | 0,93 → **0,95** (0,59…1,31) | 0,91 → **0,93** (0,59…1,03) | 7 → 6 from 24 | 9 → 8 |
| cave by day, fire | 0,95 → **0,98** (0,49…1,89) | 0,91 → **0,92** (0,47…0,99) | 7 → 5 from 24 | 10 → 5 |
| cave, 1 | 0,89 → **0,90** (0,42…1,05) | 0,91 → **0,93** (0,43…1,07) | 2 → 2 from 10 | 4 → 4 |
| cave, 2 | 0,95 → **0,98** (0,95…2,32) | 0,88 → **0,92** (0,84…1,01) | 4 → 2 from 14 | 5 → 3 |
| lobart, 1 | 0,97 → **1,02** (0,78…1,22) | 0,97 → **1,02** (0,78…1,23) | 4 → 4 from 24 | 4 → 5 |
| lobart, 2 | 0,98 → **1,01** (0,74…1,19) | 1,00 → **1,03** (0,75…1,24) | 3 → 2 from 24 | 3 → 4 |
| forest, 1 | 0,99 → **0,99** (0,76…1,07) | 0,99 → **0,99** (0,76…1,08) | 2 → 2 from 24 | 2 → 2 |
| forest, 2 | 1,01 → **1,01** (0,77…1,35) | 1,02 → **1,02** (0,77…1,33) | 5 → 5 from 24 | 6 → 6 |
| street, 1 | 0,98 → **0,99** (0,32…2,01) | 1,03 → **1,04** (0,32…1,97) | 8 → 7 from 24 | 8 → 7 |
| street, 2 | 1,08 → **1,09** (0,95…2,62) | 1,01 → **1,04** (0,67…1,77) | 7 → 10 from 24 | 8 → 8 |
| day-house, 1 | 0,92 → **0,96** (0,90…1,13) | 0,92 → **0,96** (0,90…1,12) | 7 → **0** from 24 | 7 → 0 |
| day-house, 2 | 0,87 → **0,93** (0,86…1,21) | 0,88 → **0,93** (0,86…1,20) | 11 → **5** from 24 | 11 → 5 |
| cabin | 0,90 → **0,96** (0,83…1,08) | 0,90 → **0,95** (0,83…1,07) | 9 → **3** from 24 | 9 → 3 |
| candle-house, 1 | 0,96 → **1,02** (0,67…1,46) | 0,91 → **0,94** (0,89…1,04) | 10 → 10 from 24 | 2 → 0 |
| candle-house, 2 | 1,03 → **1,05** (0,82…1,42) | 0,98 → **1,00** (0,94…1,34) | 4 → 7 from 24 | 1 → 2 |
| day-time | 0,98 → **0,99** (0,77…1,08) | 0,99 → **0,99** (0,78…1,08) | 2 → 2 from 24 | 2 → 2 |
| stable, 1 | 0,93 → **1,02** (0,86…1,11) | 0,93 → **1,02** (0,86…1,11) | 6 → **1** from 24 | 6 → 1 |
| stable, 2 | 0,95 → **0,99** (0,85…1,01) | 0,96 → **0,99** (0,85…1,01) | 8 → **1** from 24 | 8 → 1 |
| **18 staff: median** | **0,96 → 0,99** | **0,95 → 0,99** | | |
| **cellulose within ±15 %** | **74 % → 82 %** | | from 408 | |
| **shaded** | **69 % → 88 %** | **68 % → 86 %** | from 168 | |
| `leak-lamp-night` | 0,99 → **1,02** (0,97…1,06) | 0,99 → **1,02** (0,98…1,07) | 0 → 0 from 11 | 0 → 0 |
| `leak-fire-night` | 0,97 → **0,99** (0,93…1,05) | 1,02 → **1,04** (1,00…1,12) | 0 → 0 from 24 | 0 → 0 |
| `leak-sun-day` | 0,94 → **1,00** (0,89…1,30) | 0,94 → **1,00** (0,89…1,31) | 3 → 1 from 24 | 3 → 1 |

"2b-2"- clean `origin/main` same-bed (`exp/runs/clips-main`); final 2b-2 on its branch (`baselines/gi-2b2-cmp-all.txt`) was 75 percent 69 %, the difference is in the flame cells (new TAA in the silk `main`). With all 21 angles, 84 % of cells as is and 86 % without a hero from the (QuoQ% 467; 2b-2 — 77 percent 77 %). The purpose of the median (0,95–1,05) plan is taken: 0,99.

**Hot cells and excess cells outside ±15 percentage against the result 2b-2** — threshold max(1,15; 2b-2 + 0,05) and not more than 2 super- 2b-2. Didn't pass:

| angle | the brightest cell 2b-2 / `main` / 2b-3 (threshold) | cells outside ±15 %: 2b-2 / `main` / 2b-3 (threshold) | what |
|---|---|---|---|
| `hut-day-2` | 1,12 / 1,12 / **1,21** (1,17) | 11 / 11 / 5 (13) | wall at the wheel next to the lamp, reflected light (discussion below) |
| `leak-sun-day` | 1,14 / 1,15 / **1,30** (1,19) | 3 / 3 / 1 (5) | board on the left at the sunspot on the floor, reflected light |
| `interior-night-2` | 1,24 / 1,24 / **1,42** (1,29) | 4 / 4 / **7** (6) | shelf-corner; without hero and flame 1,34 and 2 cells |
| `cave-day-2` | 1,83 / 1,84 / **1,89** (1,88) | 8 / 7 / 5 (10) | fire-cage; particleless 0,99 |
| `cave-night-2` | 2,11 / **2,26** / **2,32** (2,16) | 2 / 4 / 2 (4) | flame-cage; the `main` threshold does not pass (new TAA flame); particleless 1,01 |
| `harbour-night-2` | 2,62 / 2,61 / 2,62 (2,67) | 7 / 7 / **10** (9) | cells at the lantern on the verge of 1,15 (direct light of the raster lamp) and the left wall; heroless 8 → 8 |

The remaining 15 angles are the threshold. No hot spots on the lamp dot `hut-day-2` 1,21 vs. 1,44, `interior-night-1` 1,46 vs. 1,69, `interior-night-2` 1,42 against 1,39 the lamp has a dot on the last 2b-3 above, but without hero and flame 1,34.

- **Street at night, stain on the wall `harbour-night-1`** (square-field 2ah 105×94 pixel, and to the right; average brightness from 255): 30,1 standard and 15,3; flashlight (2b-2) 47,6 and 19,3; 2b-2 32,9 and 15,1; **2b-3 33,0 and 16,1** (heroless 33,2). The stain hasn't returned. The benchmark is re-shooted 2b-2 in a new scenario, so 30,1not 26,8 from 2; the lamp gives the same dot "48"from 2.
- **Leaks** (the brightest cell to the standard, as is): `hut-day-1` 1,13, `hut-day-2` **1,21**, `hut-night-1` 1,08, `leak-lamp-night` 1,06, `leak-fire-night` 1,05, `leak-sun-day` **1,30**. Threshold 1,15. They are not the light through the wall, the cells are on the side of the source, with them the same sort as with hot ones (below). Leaks outside the wall are normal (1,05–1,06).
- **Turn** (`gi-turn`): major cell change 1,0 %, median 0,6 % (2b-2 — 1,0 %). The lamp selection key and the rotation of the spot directions are constant on the sample: no flickering.
- **Response** `hut-response`: first frame 95 % new brightness, the slowest cell 67 ms (2b-2 — 33 ms; response noise on 1–2 frame at 30 k / s).
- **Attenuation without discharge** (`gi-decay`): hut - all the cells in 10 Percentage of night 900 ms (2b-2 — 900 ms  1300)threshold, via 0,5 / 1 / 2 with the brightest ×19,0 / ×1,07 / ×1,03; cave 967 ms (2b-2 — 900 ms).
- **Leafs** "2b-2 | 2b-3 | the"standard, the frames as is: [day-house 1](step-2/2b3-hut-day-1.jpg), [day-house 2](step-2/2b3-hut-day-2.jpg), [stable 1](step-2/2b3-stable-day-1.jpg), [stable 2](step-2/2b3-stable-day-2.jpg), [cabin](step-2/2b3-hut-night-1.jpg), [candle-house 1](step-2/2b3-interior-night-1.jpg), [candle-house 2](step-2/2b3-interior-night-2.jpg), [street](step-2/2b3-harbour-night-1.jpg). Panoramas — `final/gi/interior-night-pan.mp4`, `final/gi/harbour-night-pan.mp4`; 2b-2 — `exp/runs/clips-main/`. No noise or spots in the panoramas.

### Discussion: where the hot cells come from

Re-examination 2b-2 for 2b-3: debugging assembly outside the branch (`exp/debug/gidebug-2b3.patch`), only reflected light frame accumulated in linear light to the tonmapper, TAA and Bloom are turned off, without the hero and particles; cell relations in linear light (`lin.py` 2b-2). Ten angles: eight parsings 2b-2 and two hot ones `interior-night-2` and `leak-sun-day` (scripts `exp/scripts/an3*.bench`). Reference `interior-night-1` this was the black one that came (out 2b-2 he was,)the angle doesn't count.

Options other "than as is":
- **J** — lamp in the hit, shifted inside the sample cone: each frame a new beam of sample in the random direction of the cone, tracer lamp at its point of hit (according to its normal, with its own shadow beam), a new choice of lamp. The accumulation of the frame averages this cone-wise on real geometry - that's true for light bulbs in hits. The sun and the sun are like the test.
- **E7 cone-wise** — all the way of the tracer from the sample to the random direction of the cone (oracle 2b-2 E7 he hit one point and he gave the cage at the wheel `hut-day-2` 1,55 - like a dot lamp).

| variant | median | cell ±15 % |
|---|---|---|
| as is (2b-3) | 0,99 | 88 % |
| cheapness | 0,99 | 87 % |
| J: slip-lamp | 1,02 | 88 % |
| E7 cone-wise | 1,01 | 93 % |

Hot cells (linear, reflected light):

| cellulose | how | J | E7 cone-wise |
|---|---|---|---|
| `hut-day-2`, wall at the wheel (2 row, right) | 1,29 | 1,29 | 1,18 |
| `leak-sun-day`, board on the left (3 rows and 4) | 1,31 / 1,27 | 1,30 / 1,27 | 1,09 / 1,06 |
| `interior-night-2`, corner with shelves (2 row, right) | 1,54 | 1,72 | 1,45 |

- **The formula of the spot is correct.** "As is" coincides with J in both median (0,99 and 1,02) and hot cells.  `interior-night-2` J shelves are even lighter (1,72): flat spot here slightly understates.
- **Residue of hot cells - further down the chain.** Difference "as is" - E7 in the cone - rebound through samples in hits (`leak-sun-day` 1,31 vs 1,09); what is lighter than the standard and E7 in the cone - the samples themselves: seats, collection and basis ( `interior-night-2` 1,45 shelves, the wall at the helm 1,18). These cells were above the standard and in 2b-2 (`gi_compare` heroless: 1,11, 1,14, 1,17; the wall at the wheel linearly - 1,16), while the light of the lamps in the hits did not pick up 9 %.
- Search for a sample for rebound, basis L2Integration and History - Parts 2b-2who's briefed 2b-3 change. Selection of constants against the threshold of the brief prohibits.

### Price, Ms GPU

Test formula: `GI-*`, `LightsTree`, `ShadowMap #1` and `AmbientLight` passes over 0,075 ms. Before 2b-2 (`baselines/gi-2b2-perf-report.json`), after the final inspection (`final/perf`report `perf-20261110T161515Z-81744`,committee `5c5f79417`; eight unaccounted files: acceptance sheets, not code).

| Place | all GI before the end | `GI-Lighting` | `AmbientLight` | `GI-Alloc` | `LightsTree` | `GI-HashMap` | `GI-Trace` | GPU frame |
|---|---|---|---|---|---|---|---|---|
| fight | **1,07 → 1,15** | 0,42 → 0,48 | 0,31 → 0,31 | 0,25 → 0,25 | 0,10 → 0,10 | 0,03 → 0,03 | 0,01 → 0,02 | 3,24 → 3,38 |
| forest | **1,07 → 1,08** | 0,50 → 0,53 | 0,26 → 0,27 | 0,22 → 0,21 | 0,10 → 0,10 | 0,03 → 0,03 | 0,01 → 0,01 | 3,27 → 3,35 |
| harbor | **1,09 → 1,16** | 0,50 → 0,58 | 0,24 → 0,24 | 0,25 → 0,24 | 0,10 → 0,10 | 0,04 → 0,04 | 0,01 → 0,01 | 2,97 → 3,07 |
| interior | **0,92 → 1,00** | 0,36 → 0,44 | 0,26 → 0,26 | 0,22 → 0,22 | 0,10 → 0,10 | 0,04 → 0,04 | 0,01 → 0,01 | 4,01 → 4,10 |
| market | **1,03 → 1,10** | 0,45 → 0,53 | 0,25 → 0,25 | 0,24 → 0,23 | 0,10 → 0,10 | 0,03 → 0,04 | 0,01 → 0,01 | 3,46 → 3,55 |

- Only `GI-Lighting`: +0,02–0,08 ms ( +0,10) — `spotLight` for each candidate lamp in illuminated samples. All GI 1,00–1,16 ms., threshold 1,5.
- The near end of the chord is considered only when the base of the lamp is out of the spot: in the first run (`exp/runs/perf-exact`, without it), the `GI-Lighting` was 0,42–0,58 ms - within the range of the test bench from the final run.
- The first test test bench was terminated in time on the market (`perf-20261110T160155Z-69544`: 282 frame-by-frame 285 s); the same binary has gone through all five places.

### Causes of remaining cells

Footage without the hero of the final check, 18 of the previous angles outside ±15 % — 66 cells from 408 (2b-2 — 107), 43 is darker than the standard and 23 is lighter (`exp/scripts/offcells.py`).

| Reason | cell | Location |
|---|---|---|
| sample-light darker than the standard | 29 |  20 (caves vaults and walls by the fire, entrance; 0,43–0,86);  9 huts and stables - all at the border, 0,83–0,86 |
| sky: the sky of the tracer | 11 |  5 night street, 4 forest, market 2 |
| flashlight | 9 | street at night 1 and 2 (1,17–1,97) |
| flooring and openings of Lobart's house | 9 | lighter 1,16–1,24 by the floor (2b-2 there 3 cells of the direct raster sun, darker)- view of the window and the opening (0,75–0,87) |
| shadow of foliage on the rock and grass: in the scene their rays are not | 4 | forest 2 |
| light-light | 4 | wall at the helm of `hut-day-2` 1,20, `interior-night-2` 1,34 and 1,16 shelves, left wall `harbour-night-2` 1,38 |

- Shadow of the premises is no longer missing: huts and stables 41 → 10 cells, of which 9 is darker at the very border (0,83–0,86).
- In the caves, the light of the samples is still darker (medians without a hero 0,92–0,93): there the lamps are a fire, and its reflected light is now true (shaded parsing rooms `cave-day-1` 0,98 linearly,)the remainder is the sky of entrance and vaults away from the fire, as in 2b-2.
- Lighter than the standard were four cells of reflected light - disassembled above: the formula of the spot in them is correct, the search gives a rebound through the samples and the samples themselves.

### Next steps

- **Question: The threshold of hot cells.** The formula of the spot is correct (the oracle J coincides with it in hot cells), the targets for cells and median are not taken with a margin, the price is in the threshold. The three angles of reflected light do not pass (`hut-day-2` 1,21, `leak-sun-day` 1,30, `interior-night-2` 1,42 / 7 cells) and flame cells which does not pass and pure `main` (`cave-night-2`) or pass verge (`cave-day-2` 1,89 for 1,88, `harbour-night-2` 10 cells 9). Three angles hold the rebound through the samples and the samples themselves - their brief 2b-3 change. Options: adopt 2b-3 with these cells and move them to the next step (rebound through samples at the lamps: `leak-sun-day` 1,31 → 1,09 at E7 in the cone; place and collection of samples)from shelves, or first this step.
- A light bulb shines through the boards (foundation 2b-2) and raster sky The sky of the tracer - outside GIas before.
- Threshold of flame cells `gi-2b3-check.sh` summation 2b-2 new TAA flame `main`: `cave-night-2` (2,26 clean `main`) it does not pass without 2b-3. The base of the threshold should be reset to `main`.

## 2b-4: design (11.11.2026)

### Goal

Three cells of reflected light, which after 2b-3 lighter than the standard, come in ±15 % and the rest of the frame does not change. First, analysis: each cell has its own reason by experience. Then, only the truth is revealed and the truth is revealed.

Numbers (fence, accepts the user's eye):
- `hut-day-2` (wall at the helm) and `leak-sun-day` (board on the left at the sunspot): the brightest frame cell as it is - no higher than the 1,15 standard. Now 1,21 and 1,30;
- `interior-night-2` (corner with shelves:)in the frame without a hero and particles - no higher 1,15. Current 1,34;  1,42 is the shadow of the hero and the flame of the candle, they do not touch this step; *Experience correction 2b-4: in the cage is a red bottle - an object that is not in the scene of the rays of the standard; reflected cellless 1,42with him 1,53 ("2b-4: done").*
- the rest is not worse than `main`: from the previous angles, 18 is not less than 82 % of cells in ±15 % (80), median 0,95–1,05 (threshold 0,90–1,10), shaded rooms - not less 88 % (threshold 85);
- at every angle: cells outside ±15 % – no more than two above `main`, the brightest cell – no higher max(1,15; `main` + 0,05). Especially - caves: there 20 cells darker than the standard (0,43–0,86), darker they should not become;
- leakage ≤ 1,15, turning ≤ 5 %, response ≤ 0,5 s, attenuation ≤ 1,3 c- like 2b-3;
- price: all GI ≤ 1,5 ms at each test bench (currently 1,00–1,16).

### What do we know

Discussion 2b-3 (reflected light, linear, without hero and particles; "2b-3: done, "Analysis: Where are the hot cells from"):

| cellulose | how | J: lantern-lamp | E7 in the cone: the entire path of the tracer from the sample |
|---|---|---|---|
| `hut-day-2`, steer-wall | 1,29 | 1,29 | 1,18 |
| `leak-sun-day`, board on the left | 1,31 / 1,27 | 1,30 / 1,27 | 1,09 / 1,06 |
| `interior-night-2`, shelf-corner | 1,54 | 1,72 | 1,45 |

- The light of the lamps in the hits is correct: J coincides "with as is".
- "As is" - E7 in the cone - everything else than the tracer path differs from the light hit in the samples. This is a rebound through the samples, and **sunshine**: in J it remained as in the samples, separately it was not measured. On `leak-sun-day`, the difference is almost all (1,31 → 1,09), and this is a shot of the sun through the slits. *Experience correction 2b-4: no sun (O1), no rebound (O2) cells do not change. The difference is that the whole sample cone—the sky in the crevice, the illuminated earth behind it, the thin spoke—is taken by one point, its central (beam5, "2b-4: done").*
- What is lighter than the standard and E7 in the cone (1,18 and 1,45), gives not the light hits, but the samples themselves: where they stand and how the pixel collects them.

Already excluded in 2b-2 ("Loss analysis,"Rebound Chain,"Leaks, "but")in the median of eight angles, not in these cells:
- rebounding from eight corners of the cell instead of one (X2) and the exact path instead of its illumination sample (X3) do not change the median;
- collecting a pixel without corners behind the surface (`leak-vis`) on the hut and leak angles changes the cells no more than by 0,01. It wasn't filmed on `interior-night-2` shelves;
- wall at the helm when collecting 256 samples by normal pixel (E5) — 1,19: this is not the basis L2.

### Current design

- **Testing** it's in the corner of the world grid with a step 25 sm 2^lod (lod Distance to the camera,)not on the surface. Its 256 rays (the same directions for all samples, the Fibonacci lattice) are traced once; range, normal and color of hits lie in the G-buffer of the sample.
- **Light of hit** (`shadeSample`, `probe_lighting.comp`): sun - one ray of shadow from the center of the cone spot; the lamps are the exact average of the spot (2b-3); rebound - exposure to **single-handed** of the sample of the previous frame according to the normal hit.
- **Rebound sample** (`lookupProbe`): the grid angle closest to the point "getting + normal · (2,5 cm + half step)". Visibility between hit and break is not checked. No sample - a sample of the next lod is taken, no and her - illumination of the most reading sample according to the normal hit (`readSelf`).
- **Pixel collection** (`probe_ambient.frag`): eight corners of a pixel cell from its normal side, weight cos/d². Visibility unchecked; "bad" test (more 16 rays from 256 hit inside out or closer 5 cm) gets weight 10⁻⁵.
- SSAO no one is allowed to enter the test; the test is the same. But the obscurity is smaller than the stride of the grid, they see only from their point, not from the pixel point.

### How other projects handle this

- **DDGI** ([Majercik 2019](https://jcgt.org/published/0008/02/01/)): weight of the sample - trilinear × normal × visibility according to Chebyshev. Visibility is considered from the middle and middle square of the range of the sample rays in the directions. Weights are not zeroed, but compressed so that the pixel without visible samples does not turn black. Continuation ([2021](https://jcgt.org/published/0010/02/01/)): Shifting samples from surfaces and walls, disabling useless samples.
- **Cash radiation** (Ward, Heckbert 1992): the sample value is suitable at a distance of a·R from it, R is the harmonic mean of the ranges to the surfaces, and ≈ 0,1–0,3. Next, you need a radiation gradient by displacement; it is considered to be from the same rays with ranges. Shelves R ≈ 20–30 cm, that is, the sample is suitable in 3–9 cm from itself, and stands in 0–25 cm from the pixel.
- **Lumen** ([description](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine)): world samples interpolated with correction for parallax; anything smaller than the step of the samples, gets a short obscurity in the screen (short-range AO).
- **GI-1.0, SHaRC**: cache in hits is taken only when the path spot is larger than the cache cell, and the reading point inside the cell is shifted randomly - otherwise the boundaries of the cells and the light of the neighboring cell are visible.
- **Sun and sharp shadows in the cache**: one point per cone gives the correct average for only many samples. The usual technique is to shift the point inside the spot in time and save up.

### Candidate reasons and experiences

Experiments in debugging assembly outside the branch, as parsing 2b-2 and 2b-3: only reflected light, linear, without TAAHero and particle. The three verses are the same as the (eight verses).

| | Reason | Experience | What will he tell |
|---|---|---|---|
| P1 | sun in hits - one point on the cone: narrow stripes through the cracks | Oh1The sun is in the swelling of the sun, and the sun is in (the J for lamps,)the rest is as it is | sun fraction 1,31 → 1,09  `leak-sun-day` |
| P2 | rebound: one sample away from the surface, without visibility, spare its illumination | Oh2Rebound - the exact path from the shifted hit, the sun and lamps as is; Oh2A-c: same in parts - eight corners with visible light, without their illumination, lod 0 | the share of the rebound and what part of it gives |
| P3 | the pixel takes corners of the cell that it does not (see between the shelves - samples from an open room) | Oh3: `leak-vis` 2b-2 three-point | the proportion of visibility in 1,45 on shelves |
| P4 | the sample is not on the surface: the irradiation next to the lamp and the illuminated object changes at the length of the stride of the grid | Oh4: pixel irradiation - integral on the hemisphere from the point of the pixel itself, the light of hits as in samples | post-post3 shelves and a steering-wheel wall |

Oh1ROYO4 together, we must close each cell to ±5 %. If they do not close, look for more, not to rule.

### Candidate edits

Only the reason confirmed by her experience at least a (third of the cell excess is correct). The edit is accepted if in the game it gives the gain of its experience in hot cells with an accuracy of 5 %, does not break the fence and the entire GI remains ≤ 1,5 ms.

- **K1 (P1) - sun spot on.** The shadow ray point shifts inside the cone spot by sample key and relight queue, the story accumulates the average. Check for flickering (`gi-turn`, panoramas) and reset history. A spare version - 2–4 shadow ray on the sample; price--on-the-board.
- **K2 (P2) - rebound.** In summary2A: The appearance of the sample from the hit in the range of its own rays (one of the texel G-buffers of the sample in the direction of hitting; sample number in direction – reverse display of Fibonacci grille, Keinert 2015), collection at several angles or refusal of its illumination.
- **K3 (P3) - visibility in pixel collection.** Same test for the range of the sample beams for each of the eight corners. The weight of the closed angle is compressed, not zeroed; all closed - collection as it is now. Compare it to O3 (Pixel to corner beam is true).
- **K4 (P4) - near field.** Two paths, both are a new part of the system:
  - the radiation offset gradient (Ward–Heckbert) in L1 is considered when integrating a sample from the same 256 samples with ranges; pixel and hit correct irradiation on their shift from the sample;
  - short obscuring at a scale smaller than the sample step: SSAO with a radius not greater than the distance to the samples taken.

  K4 the verse does not go without the decision of the leader: if the analysis shows P4The step ends with an assessment — what the experience gives, how much each path costs, what it changes in the rest of the frame.

There is no constant against thresholds. It didn't fit -- analysis and stop.

### Acceptance 2b-4

Leafs "`main` | 2b-4 | standard" with cell frames outside ±15 %: `hut-day-2`, `leak-sun-day`, `interior-night-1`, `interior-night-2`; fence — `hut-day-1`, `stable-day-1`, `cave-day-1`, `cave-night-1`, `harbour-night-2`. Panoramas `interior-night-pan` and `harbour-night-pan` - for flickering and seams. Takes the user in the eye; number above - fencing. Checking – `~/.codex/checks/gothic/gi-2b4-check.sh`, threshold base — `main` `8e59d13aa` (`baselines/gi-main-2b3-*`).

## 2b-4: done

Branch `codex/gi-2b4-probes`, 11.11.2026. Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`. Footage, clips and experiences — `/mnt/shared/gothic-ai/gi-2b4/2026-11-11/`:
- `main` —  `main` `8e59d13aa` lead run, threshold base;
- `final` — final check of the branch: `gi-clips` (frames as is, `-bare`, `leak-*`, panoramas `interior-night-pan.mp4` and `harbour-night-pan.mp4`), comparisons, rotation, fading, report of the price test bench;
- `exp` — debugging parsing assembly (`gidebug-2b4.patch` on `8e59d13aa`, not included in the branch), scripts and scripts (`scripts`), reflecting light standard (`an/pt`), two parsing runs (`an/an`, `an/an5`), the debugging assembly price test bench (`perf-d0` - without experiments, `perf-o5` - with experience O5).

**Summary.**
- Design experiments1ROYO3 hot cells don't change. The sun on the spot of the cone removes 0–3 % of the excess of the cell, the exact rebound is 0–11 %, the visibility of angles in the collection of the pixel — 0 %. Reasons for K1-K3 the experience didn't confirm, and the code GI branch-wise.
- There are two reasons for this:
  - near field: O4The sample at the point of the pixel, removes 44–86 percentage;
  - the whole sample cone is taken by one point5A new experience where each light emits a new beam inside the cone 36–94 %.

  Together, the experiments close all three cells to ±5 %: 0,97–1,01 standard.
- In the cage shelves `interior-night-2` is a red bottle, and objects in the scene of the rays of the standard. Without the vial, the cell is linearly 1,42, not 1,53.
- K4 and editing on O5 (K5) New parts of the system, not in the branch; below. K5 in the forehead - a new beam for each overlit sample. It costs +0,4–0,9 ms: all GI output 1,39–2,00 ms, above the 1,5 threshold in four places out of five.
- The final inspection was carried out with weakened goals of the step and coincided with the `main`. Cells in ±15 % — 83 %, in shaded rooms - 88 %, all GI — 0,96–1,12 ms. Hot cells left: `hut-day-2` 1,21, `leak-sun-day` 1,30, `interior-night-2` without a hero 1,34.

### Debugging and experimentation

Patch `exp/gidebug-2b4.patch` pieced 2b-3 and `leak-vis` 2b-2. Light is only reflected; the frame accumulates in linear light to the tonmapper, without TAA, bloom, hero and particles. Cell relationships are considered in linear light see below (`lin.py` 2b-2, `exp/scripts/cells4.py`).

New - Stand team `gidbg <флаги> <сбор>`. It switches the option in the game, and the accumulation of the frame begins again. Therefore, all options for the angle are removed in one run on the same samples.

Options:
- **Oh1** — sun in a hit shifted inside the sample cone. Each light gives a new ray, hitting its normal and its shadow ray. Lamps and rebound - as is.
- **Oh2** — rebound along the path of the tracer from a shifted hit: one cosine direction, up to five rebounds. Part O2:
  - Oh2a - rebound from eight corners of the hit cell with collection scales, each angle is checked by a beam;
  - Oh2b - if there is no sample in the hit, the tracer path is taken, and not its illumination of the sample;
  - Oh2c. - first sample is sought lod 0.
- **Oh3** — collecting a pixel without angles that the pixel does not see with the beam (`leak-vis`). If all corners are closed, the collection goes as it is now.
- **Oh4** — sample at the point of the pixel itself, in 0,5 cm from the surface. Each frame is illuminated by one of her 256 samples, just like in the samples: sun, stain lamps, bounce from samples. Radiation is an integral of the normal pixel, as in E5, without L2 and without collection. **Oh4′** — the same experience in 2,5 cm from the surface where the pixel cell begins.
- **Oh5** (new) - at each relight sample - a new beam inside its cone. What the cone sees changes: the sky, the surface, its color. It's lighting up the hit like a sample.
- **All together** — Oh1 +2 +4 +5. Oh3 enters4: there's no collection there.
- **The path from the pixel point** — tracer from the raster pixel point, cosine directions, 0,5 cm from the surface. It's a test of the chain of experiments against the standard.

Random options go without resetting the history of samples: the mixing in time they have is a simple average.

**Two test bench amendments** — they were shown by the first run, `exp/an/an`:
-  `interior-night-1` via 90 with `set time 22 0` in the house came hidden NPC, and the table disappeared candle. Repeating "as is" at the end of the angle gave the average brightness of 9,5 instead of the as is 14,3. The second angle of the same house was filmed without a candle: all cells are 0,5 standard;
- the sun moved in the 3 minute of the angle. Hot cage `leak-sun-day` when I repeat "as is" I become 1,21 instead 1,30. This itself indicates the reason: the sun stripes from the crevices move through the stationary directions of the samples.

In the second run (`exp/an/an5`, the tables below) before each option go `set time` and `clear 6000`, and the frame is shot through 25 s, as a frame of the reference. The "as is" repeat at the end of the angle coincided with the first to 0,02 in all hot cells.

Refreshing the standard of reflected light (`exp/an/pt`). Frame `interior-night-1` in 2b-3 it was almost black and noisy: the tracer's buildup to the frame had barely begun. Now, before the 27 frame is at rest, and the frame is intact; the rest of the footage matched with 2b-3. The two `interior-night-2` standards diverge in the top row and corners to 18 %, which is tracer noise at night. The shelves are discrepancy 2 %.

### Cage analysis

Reflected light, linearly, cell to reference. "Share" is how much of the "as is" excess the experience takes away.

**`hut-day-2`, steer-wall** (2 row, column 8):

| | how | Oh1 | Oh2 | Oh2a b/b¹ | Oh3 | Oh4 | Oh4′ (2,5 cm) | Oh5 | together | pixel-point | standard |
|---|---|---|---|---|---|---|---|---|---|---|---|
| cellulose | 1,29 | 1,29 | 1,30 | 1,28 / 1,29 / 1,29 | 1,30 | **1,04** | 1,11 | **1,15** | **1,01** | 1,03 | 1,00 |
| excess | — | 0 % | 0 % | 0–3 % | 0 % | **86 %** | 62 % | **48 %** | 97 % | | |

**`leak-sun-day`, board on the left** (3 and 4 rows, column 1):

| | how | Oh1 | Oh2 | Oh2a b/b¹ | Oh3 | Oh4 | Oh4′ | Oh5 | together | pixel-point | standard |
|---|---|---|---|---|---|---|---|---|---|---|---|
| row 3 | 1,31 | 1,30 | 1,32 | 1,28 / 1,28 / 1,27 | 1,31 | 1,13 | 1,13 | **1,02** | **0,97** | 1,02 | 1,00 |
| row 4 | 1,27 | 1,27 | 1,24 | 1,27 / 1,27 / 1,26 | 1,27 | 1,15 | 1,15 | **1,02** | **0,97** | 1,00 | 1,00 |
| percentage of excess, number 3 / 4 | — | 3 / 0 % | 0 / 11 % | ≤ 10 % | 0 / 0 % | 58 / 44 % | 58 / 44 % | **94 / 93 %** | 110 / 111 % | | |

**`interior-night-2`, shelf-corner** (2 row, column 8). In brackets - a cell without a red vial on the shelf: it occupies 10 % of the cell, and in the scene of the rays of the standard it is not (`exp/scripts/masked.py`):

| | how | Oh1 | Oh2 | Oh2a b/b | Oh3 | Oh4 | Oh4′ | Oh5 | together | pixel-point | standard |
|---|---|---|---|---|---|---|---|---|---|---|---|
| cellulose | 1,53 (1,42) | 1,53 (1,42) | 1,52 (1,42) | 1,53 / 1,53 / 1,53 (1,43 / 1,42 / 1,42) | 1,53 (1,42) | 1,18 (**1,08**) | 1,22 (1,11) | 1,39 (**1,27**) | 1,10 (**0,99**) | 1,13 (1,02) | 1,00 |
| excess bottleless | — | 0 % | 0 % | 0 % | 0 % | **81 %** | 74 % | **36 %** | 102 % | | |

¹ Oh2A-c on the day angles taken from the first run; "it is also" known as 1,29 and 1,30 / 1,27.

E7 cone-wise 2b-3 in the same frames, this run gives 1,18; 1,10 / 1,07; 1,42 (1,31) — less than O5; I didn't make that difference.

**Fence** — the eight previous lights were the lights of the:

| variant | median | cells in ±15 % (from 192) | mean deviation |
|---|---|---|---|
| how | 0,99 | 92 % | 6,3 % |
| Oh1 Oh2 Oh2a/o2b/o2oc3² | 0,99 | 91–92 % | 6,3–6,4 % |
| Oh4 | 1,00 | 94 % | 4,8 % |
| Oh5 | 0,99 | 94 % | 5,0 % |
| together | 1,00 | 97 % | 3,3 % |
| pixel-point | 1,01 | 98 % | 2,9 % |

² daylight angles - first run, `interior-night-1` - second run.

No experience of fences spoils. In `cave-day-1`, the experiments don't make darker cells: the three darkest cells are 0,80, 0,85, 0,74 as is and 0,80, 0,94, 0,80 all together. The path from the pixel point differs from the standard by 2,9 % on average: the chain of experiments is closed, the remainder is a raster pixel against the first hit of the tracer.

### What the analysis showed

| | Reason | Excess ratio in three cells | Outcome |
|---|---|---|---|
| P1 | sun in the hit - one point per cone | 0–3 % | unconfirmed |
| P2 | rebound: one sample, without visibility, its illumination | 0–11 %; Oh2er — 0–10 % | unconfirmed |
| P3 | the pixel takes angles it can't see | 0 % (and on shelves) | unconfirmed |
| P4 | the sample is not at the pixel point: the near field | 44–86 %;  2,5 cm from the surface — 44–74 % | **confirmed** |
| P5 (new) | the whole sample cone is one point: what the cone sees sky in (the crevices, the illuminated earth behind it, the thin spoke of the wheelbarrow) | 36–94 % | **confirmed** |

- **P5not the sun.** The difference is "as is" - E7 cone-wise 2b-3 he was admiring the sun and the sun. Experience has shown another: it gives that each of the 256 samples of the sample is one central beam. In `leak-sun-day`, the central rays of several samples at the door fall into the crevices and into the illuminated ground behind them. The whole cone is then considered a slit, and the cell comes out on 0,3 lighter. Each sample has its own error and is not averaged: there are several samples in the cell, their directions are the same, frame by frame. With the shift of the sun, the error walks - hence 1,30 → 1,21 in 3 minutes. The plan was corrected in two (places "Amendment by experience 2b-4").
- **P4.** Wall behind the wheel and shelves see the obscuring of a smaller step samples: spokes and hub a few centimeters from the wall, shelves boards. The sample in the corner of the cell doesn't see it. Already a point in 2,5 cm from the surface instead of 0,5 cm gives the wall at the helm 1,11 instead of 1,04: the obscurity here is centimeter-high.
- **Oh4 and5 don't add up.** The sample at the pixel point removes part of the p5. Each pixel has its own sample, and the error of fixed directions is averaged by the pixels of the cell, rather than sharing all the pixels around one sample.
- **The bottle on the shelf** — raster object, which is not in the scene of the rays of the standard, as a "red object on the shelf" in parsing 2b-2. This is a test bench error, not a GI error: the goal of 1,15 without a hero in this cell is unattainable until the standard sees objects.

### Editing

K1-K3 they did not enter the field: their experiments (1Oh2 oo2a-v Oh3) not remove a third of the excess in any cell. The branch contains only this analysis. Two proven causes require new parts of the system. It's the master's decision; grade.

**K4 - near field (P4).** What gives4 in cells `hut-day-2` 1,29 → 1,04, `leak-sun-day` 1,31 / 1,27 → 1,13 / 1,15,  1,42 → 1,08 without a bottle. At eight angles of cell fencing in ±15 % was 92 %, became 94 %; mean deviation — 6,3 → 4,8 %. Oh4 it doesn't just darken: it also corrects dark cells. For example, in the first run on `hut-night-1`, it gives the 1 series, the column 1: 0,81 → 1,04. Two paths:
- **Radiation gradient by displacement** (Ward–Heckbert, in L1). Its 36 numbers — 3 axis × 4 functions × rgb — will take up the 9 Texes RGBA16F to sample: 4 → 8 MB. Integration will add projection on 12 functions and double sums in total memory, +0,03–0,06 ms. The pixel reads +9 texels by angle, total +72 to current 56: `AmbientLight` +0,10–0,20 ms. Rebound in hit - +9 readings, +0,03–0,05 ms. Total +0,2–0,3 ms, all GI 1,2–1,45 ms. Changes the whole frame: each pixel is corrected by its shift from the samples, in both directions. But this is the first order: centimeter-long obscurity at the helm he will not catch (2,5 cm → 0,5 cm there give 1,11 → 1,04). In short ranges, the gradient is unreliable, and it will have to be limited - this is a new constant.
- **Short overburden screen-wise** — SSAO with a radius not greater than the distance to the samples taken, only to the light of the samples. Current SSAO (half resolution, shared memory) 3080 in 1920×1080 worth 0,22–0,27 s with the smear and depth (test bench 10.11 without `-rt`); in 1440p near 0,4–0,5 ms GI exit 1,4–1,65 ms., on the threshold. Lightweight variant - radius to 25 cm, fewer samples - estimated 0,15–0,25 ms. It changes only the dark side: corners, joints, place under objects. Cells where the sample is obscured and the pixel is not (0,81 → 1,04 above), it will not correct. Where the shield is larger than the step of samples, the dimming will be double - the samples are already seen.

**K5 - cone sample (P5).** What gives5: `hut-day-2` 1,29 → 1,15, `leak-sun-day` 1,31 / 1,27 → 1,02 / 1,02, shelves 1,42 → 1,27. On the fence 92 → 94 % of cells, deviation 6,3 → 5,0 %. Editing the forehead - at overlight, trace a new beam inside the cone instead of hitting the G buffer sample; sample history accumulates the average. The price of the debugging assembly test bench, MS GPU (`exp/perf-d0`, `exp/perf-o5`):

| place | all GI: `main` / debugging without experiments / with O5 | `GI-Lighting` | `GI-Trace` |
|---|---|---|---|
| fight | 1,08 / 1,11 / **1,70** | 0,45 / 0,48 / 1,05 | 0,014 / 0,013 / 0,036 |
| forest | 1,07 / 1,15 / **2,00** | 0,51 / 0,60 / 1,42 | 0,010 / 0,009 / 0,043 |
| harbor | 1,14 / 1,19 / **1,64** | 0,59 / 0,65 / 1,08 | 0,011 / 0,011 / 0,048 |
| interior | 0,96 / 1,00 / **1,39** | 0,43 / 0,47 / 0,83 | 0,006 / 0,006 / 0,043 |
| market | 1,05 / 1,11 / **1,51** | 0,50 / 0,57 / 0,94 | 0,012 / 0,012 / 0,036 |

The beam on the sample costs +0,35–0,82 ms `GI-Lighting`. The most expensive forest: alpha test foliage on each beam. Shifted hits also start new samples: `GI-Trace` grows in 3–7 times. Only the interior fits into the 1,5 ms threshold. There is a second risk: history (τ 0,1 s, reset by a third) averages the total 1–2 overlight sample. Samples at the cracks will make noise, and the reset on this noise will throw out the story - changing its brief does not allow. Cheaper can be as follows: shift the beam only at samples with a close hit or once in several overlights, and the rest leave a G buffer. But this is a new mechanism and it needs to be checked for flickering (`gi-turn`, panoramas).

### Results of the audit

`bash ~/.codex/checks/gothic/gi-2b4-check.sh .` with `MAX_LEAK=1.35 BARE_HOT=` passed entirely (`final/check.log`). It ran tests (`check.py` chose nothing), Ryzen and Mac builds, `gi-ref-6860f17d1fff` benchmark (not changed), `gi-clips`, response, turn, fade and price. The goals of the step are weakened, as the brief tells for the result without edits: with them, the check stops on hot cells. All the fences against `main` have passed. The GI code in the branch is the same as in `main`, so "after" is the repetition of "before" in the test environment.

`gi_compare`, median of the cell to the standard (scatter), "before" – `main`, "after" – branch:

| Frame | as is, before → after | hero-free: before → after | cells outside ±15 % as is: before → after | heroless |
|---|---|---|---|---|
| cave by day, entrance | 0,95 → 0,95 (0,59…1,31) | 0,93 → 0,93 (0,59…1,03) | 6 → 6 from 24 | 8 → 8 |
| cave by day, fire | 0,98 → 0,98 (0,49…1,89) | 0,92 → 0,92 (0,47…0,99) | 5 → 5 from 24 | 5 → 5 |
| cave, 1 | 0,90 → 0,90 (0,42…1,05) | 0,93 → 0,93 (0,43…1,07) | 2 → 2 from 10 | 4 → 4 |
| cave, 2 | 0,98 → 0,98 (0,95…2,32) | 0,92 → 0,92 (0,84…1,01) | 2 → 2 from 14 | 3 → 3 |
| lobart, 1 | 1,02 → 1,02 (0,78…1,20) | 1,02 → 1,02 (0,78…1,21) | 4 → 4 from 24 | 5 → 5 |
| lobart, 2 | 1,00 → 1,00 (0,70…1,19) | 1,03 → 1,03 (0,71…1,24) | 2 → 2 from 24 | 4 → 4 |
| forest, 1 | 0,99 → 0,99 (0,76…1,07) | 0,99 → 0,99 (0,76…1,08) | 2 → 2 from 24 | 2 → 2 |
| forest, 2 | 1,01 → 1,01 (0,77…1,35) | 1,02 → 1,02 (0,77…1,33) | 5 → 5 from 24 | 6 → 6 |
| street, 1 | 1,00 → 1,00 (0,32…1,85) | 1,05 → 1,05 (0,32…1,50) | 7 → 7 from 24 | 6 → 6 |
| street, 2 | 1,09 → 1,09 (0,92…1,96) | 1,04 → 1,04 (0,55…1,38) | 8 → 8 from 24 | 8 → 8 |
| day-house, 1 | 0,96 → 0,96 (0,90…1,13) | 0,96 → 0,96 (0,90…1,12) | 0 → 0 from 24 | 0 → 0 |
| day-house, 2 | 0,93 → 0,93 (0,86…1,21) | 0,93 → 0,93 (0,86…1,20) | 5 → 5 from 24 | 5 → 5 |
| cabin | 0,96 → 0,96 (0,83…1,08) | 0,95 → 0,95 (0,83…1,07) | 3 → 3 from 24 | 3 → 3 |
| candle-house, 1 | 0,96 → 0,96 (0,59…1,04) | 0,94 → 0,94 (0,89…1,04) | 9 → 9 from 24 | 0 → 0 |
| candle-house, 2 | 1,05 → 1,05 (0,82…1,41) | 1,00 → 1,00 (0,94…1,34) | 7 → 7 from 24 | 1 → 1 |
| day-time | 0,98 → 0,98 (0,77…1,09) | 0,98 → 0,98 (0,78…1,08) | 2 → 2 from 24 | 2 → 2 |
| stable, 1 | 1,02 → 1,02 (0,86…1,12) | 1,02 → 1,02 (0,86…1,12) | 1 → 1 from 24 | 1 → 1 |
| stable, 2 | 0,99 → 0,99 (0,85…1,01) | 0,99 → 0,99 (0,85…1,01) | 1 → 1 from 24 | 1 → 1 |
| **18 staff: median** | **0,99 → 0,99** | **0,99 → 0,99** | | |
| **cellulose within ±15 %** | **83 % → 83 %** | | from 408 | |
| **shaded** | **88 % → 88 %** | **86 % → 86 %** | from 168 | |
| `leak-lamp-night` | 1,02 → 1,02 (0,94…1,06) | 1,02 → 1,03 (0,95…1,07) | 0 → 0 from 11 | 0 → 0 |
| `leak-fire-night` | 0,98 → 0,98 (0,93…1,05) | 1,04 → 1,04 (1,00…1,10) | 0 → 0 from 24 | 0 → 0 |
| `leak-sun-day` | 1,00 → 1,00 (0,89…1,30) | 1,00 → 1,00 (0,89…1,31) | 1 → 1 from 24 | 1 → 1 |

With all of them 21 from a perspective 85 % of the cells as is and 86 % without a (hero 467), like `main`.

- **Hot cages in perspectives** — brightest cell: before → after (check threshold max(1,35; `main` + 0,05)). All angles are like `main`: `hut-day-2` 1,21 → 1,21, `leak-sun-day` 1,30 → 1,30, `interior-night-2` 1,41 → 1,41 (without 1,34 → 1,34), `hut-day-1` 1,13, `farmhouse-day-1` 1,20, `forest-2` 1,35, `cave-day-1` 1,31, `cave-day-2` 1,89, `cave-night-2` 2,32, `harbour-night-1` 1,85, `harbour-night-2` 1,96 (Cells of flame and lamp, as in the 2b-3). Step goals (≤ 1,15) not taken: no edits.
- **Caves**  20 of dark cells is the same (0,43–0,86 without a hero), medians without a hero 0,92–0,93.
- **Leaks** (brightest cell): `hut-day-1` 1,13, `hut-day-2` 1,21, `hut-night-1` 1,08, `leak-lamp-night` 1,06, `leak-fire-night` 1,05, `leak-sun-day` 1,30. Step threshold — 1,15; two cells above it are hot cells of reflected light, not light through the wall (examination above).
- **Turn** (`gi-turn`): greatest change in 1,1 %, median 0,7 % (`main` — 1,1 % 0,6 %).
- **Response** `hut-response`: first frame - 95 % new brightness, the slowest cell - 67 ms (`main` — 67 ms).
- **Attenuation without discharge** (`gi-decay`): hut - 900 ms to 10 % of night (`main` — 900 ms  1300)threshold, via 0,5 / 1 / 2 with the brightest ×19,2 / ×1,07 / ×1,03 (`main` — ×20,2 / ×1,07 / ×1,03); cave - 933 ms (`main` — 933 ms).
- **Leafs** "`main` | 2b-4 | the"standard, frames as is, frames - cells outside ±15 % (red is lighter, blue is darker): [day-house 2](step-2/2b4-hut-day-2.jpg), [`leak-sun-day`](step-2/2b4-leak-sun-day.jpg), [candle-house 1](step-2/2b4-interior-night-1.jpg), [candle-house 2](step-2/2b4-interior-night-2.jpg); fence — [day-house 1](step-2/2b4-hut-day-1.jpg), [stable 1](step-2/2b4-stable-day-1.jpg), [day-cave](step-2/2b4-cave-day-1.jpg), [cave](step-2/2b4-cave-night-1.jpg), [street 2](step-2/2b4-harbour-night-2.jpg). Panoramas — `final/gi/interior-night-pan.mp4`, `final/gi/harbour-night-pan.mp4`.

### Price, Ms GPU

Test formula: `GI-*`, `LightsTree`, `ShadowMap #1` and `AmbientLight` passes over 0,075 ms. Before - `main` (`baselines/gi-main-2b3-perf-report.json`), after - final check (`final/perf`, `perf-20261111T204044Z-59859`).

| Place | all GI before the end | `GI-Lighting` | `AmbientLight` | `GI-Alloc` | `LightsTree` | `GI-HashMap` | `GI-Trace` | GPU frame (after) |
|---|---|---|---|---|---|---|---|---|
| fight | **1,08 → 1,08** | 0,45 → 0,44 | 0,31 → 0,31 | 0,24 → 0,25 | 0,10 → 0,10 | 0,03 → 0,03 | 0,01 → 0,01 | 3,08 |
| forest | **1,07 → 1,05** | 0,51 → 0,50 | 0,27 → 0,26 | 0,21 → 0,21 | 0,10 → 0,10 | 0,04 → 0,03 | 0,01 → 0,01 | 3,12 |
| harbor | **1,14 → 1,12** | 0,59 → 0,58 | 0,25 → 0,24 | 0,22 → 0,21 | 0,10 → 0,10 | 0,04 → 0,04 | 0,01 → 0,01 | 2,89 |
| interior | **0,96 → 0,96** | 0,43 → 0,43 | 0,26 → 0,26 | 0,19 → 0,19 | 0,10 → 0,10 | 0,03 → 0,03 | 0,01 → 0,01 | 3,81 |
| market | **1,05 → 1,06** | 0,50 → 0,52 | 0,25 → 0,25 | 0,22 → 0,21 | 0,10 → 0,09 | 0,03 → 0,03 | 0,01 → 0,01 | 3,33 |

The GI code hasn't changed; difference −0,02…+0,02 ms - the scattering of the test bench.

### Causes of remaining cells

Footage without the hero of the final check, 18 of the previous angles outside ±15 % — 64 cells from 408 (y 2b-3 was 66 same-code). Table of causes 2b-3 ("Causes of remaining cells remains,") except for the line light "samples lighter than the standard":

| cell | Reason for parsing 2b-4 |
|---|---|
| steer-wall `hut-day-2` 1,20 | near field (P4, 86 % of excess) and cone one point (P5, 48 %) |
| shelves `interior-night-2` 1,34 | near field (81 %), cone one point (36 %), red vial not in the scene of the rays of the standard (linear 0,11 from the 0,53) |
|  `leak-sun-day` 1,31 board (not from 18 angles) | cone with one point (94 %), near field (44–58 %) |
| left-wall `harbour-night-2` 1,38 | I didn’t know: there’s no point in the script |

### Next steps

- **Question to the moderator: edits to the P4 s5.** Both are confirmed, and together their experiments close all three cells to the surface ±5 %. Both are new parts of the system.
  - K4 - near field: gradient (+0,2–0,3 ms, first order, centimeter obscurity does not catch) or short screening (+0,15–0,5 it's only dark).
  - K5 - cone sample: forehead +0,4–0,9 ms, above the threshold in four places, and with a history τ 0,1 clutter-cream.

  Separately4 shoot off 44–86 Percentage of excess, K5 — 36–94 %. For the price and share, the first to be asked5 with a limited number of rays, but this is the decision of the.
- **Objects in the scene of the rays of the standard.** The bottle on the `interior-night-2` shelf does not see, and the goal of 1,15 in this cell without it is unattainable. One must either add objects to the scene of the rays, or exclude them from comparison.
- The display test bench at night angles in a candle house should hold `set time` and `clear` in front of each frame.  90 with hidden NPC removes candle from table.
