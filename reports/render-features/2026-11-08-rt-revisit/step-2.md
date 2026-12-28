#  2: GI – Research and Plan (9.11.2026)

Step 2 [tracing](README.md#steps).  2026-11-09 user decision: Tracing in frame - direction for PC preset (Vulkan, 3080 and higher).  `-rt 1` silence is enabled when the user receives GI via clips. This GI project has not yet done, so before the code is the study ([rule](../../../AGENTS.md)): a standard with numbers, as others do, which our engine knows how to do. At the end, the proposal and the method of acceptance.

## Summary

- **The benchmark is already in the engine.** Trace Tracker (`toggle pathtrace`) counts 5 bounces, sun, sky and lamps. The new `gi-clips` and `gi-reference` scripts capture the same 18 angles in four variants without GI, `-gi 1`, `-gi 2` and standard. `scripts/gi_compare.py` compares them by frame cells.
- **Without GI, the sky floods everything that is closed from it:** caves, stables, huts, shadow under the canopy. On average, the frame is 25 % brighter than the standard, in a cave - twice. Within ±15 % of the standard - 30 % of cells.
- **Old `-gi 1` samples cover the sky, but almost do not bounce back.**
  - In the daytime, they are close to the standard: the market is 1,00, 2 cells from 24 outside ±15 %.
  - In the rooms during the day, 12–31 % darker than the standard: the light from the window and the door do not diverge throughout the room.
  - They add nothing at night; the candles do not reflect from the walls. The frame in the house with a candle coincides with "no GI" to a percentage, the ceiling above the candle is 33 % darker than the standard.
  - Within ±15 % — 40 % of cells.
- **The reason is the sample code, and it's being repaired.** The point where the sample ray hit, they illuminate only with the sun from the far cascade and the constant addition of the sky. There's no lamp there, there's no fair second bounce.
- ** `-gi 2` apsthreme surfs closer to the benchmark, 64 % of cells,** because at the point of hitting, they have lamps and the sun beam. With a cascade of shadows for GI they're standing 0,94–1,79 ms GPU in 1440p, old samples - 0,78–1,23 ms in (combat 1,51). They do not have multiple rebounds, and baked them for Mac so that the day goes, it is impossible to.
- **Proposal - illuminated samples**, like the Division (Ubisoft, 2016).
  - The sample stores where its rays hit: albedo, normal, distance. Each frame these points are re-lit by the sun, sky, lamps and the previous frame of the samples themselves.
  - On 3080, the samples rays are traced by the frame, for Mac, the same points are pre-baked by Ryzen, and Mac itself illuminates them. Therefore, Mac goes day, and torches and braziers give a rebound.
  - This is our device `-gi 1`. Fix the point, then where the sample is.
- **Reception – the user’s eye on the clips "without GI | GI | standard".** Numbers serve as a fence: 75 % of cells within ±15 % of the standard, no more than 1,5 ms GPU in 1440p.

## Goal

What GI should give Gothic in importance:

1. **Fire at night.** Candle, torch, brazier and fire illuminate the walls and ceiling around them with warm reflected light, and the corners closed from the fire remain dark. This is the biggest gap: `-gi 1` does not have it at all, `-gi 2` does not have it at all.
2. **The sky doesn't go where you can't see it:** caves, houses, stables, shadow under canopies and in the forest.
3. **Daylight through the doorway.** A sunspot at a door or window lights up a room with a bounce.
4. **No leaks through thin walls.** The walls of the huts are boards thick 10–20 cm.
5. **Living world:** days go smoothly, doors open, walls break ([destruction](../../../docs/physics.md)), NPC wear torches.
6. **Mac sees the same light** from the baked data, no rays in the frame.

Budget all GI is no more than 1,5 ms GPU on 3080 in 1440p, including tracing, re-lighting, application and cascade of shadows for GI. CPU — no more than +0,1 ms. The price of Mac will set the baking step.

## Reference

### The benchmark in the engine itself

Trace Tracker (`shader/lighting/pt/pathtrace.frag`, console `toggle pathtrace`):
- considers 5 bounces, the sun as a ray of shadow, the sky, lamps through a tree of lamps according to the same formula as raster lamps;
- scoops up footage while the camera is standing;
- he does not see the hero, NPC, grass, fire particles and the brilliance of his materials.

For our world, it is "as in life": the same walls, materials and lamps, light counted honestly. His staff is the standard for any GI.

What the standard does not see and where the comparison (can lie 2b-1, [`step-2b.md`](step-2b.md#2b-1revision)):
- **ORM material** tracer does not read: neither AO nor metallicity. The raster (`probe_ambient.frag`) multiplies the sample light. There are no Ryzen test benchs (there is no content directory, there is no `game.log` without `materials:` string), so the comparison is fair. With their materials (personal installation) it will diverge, and it will need to be taken into account in the standard.
- **Lamps by day** give 49–70 % of reflected light in the premises: tracer and samples multiply them by `1/exposure` (around 1,2·10⁵ noon).
- **Noise.** The benchmark saves around 360 frames. To compare with it can only be frames accumulated in linear light to the tonmapper. Noise frame in the display scale is overstated (convex sock ACES), in linear understated (pruning emissions), and TAA also darkens it.

Scripts:
- `scripts/bench/gi-clips.bench` — 18 from the perspectives and two clips: a house in the harbor at night, a hut of a poor quarter day and night, Onara stable, Lobart's house, night harbor, forest, a gangster cave day and night, market. The new `JIVAT_RT` switches are used and `JIVAT_GI`.
- `scripts/bench/gi-reference.bench` — same frames under the track tracer.

Forest, Night Harbor, `interior-night-1` and `farmhouse-day-1` are unsuccessful: camera in foliage or wall, harbour lamps in the frame are not. We'll re-take them 2a, they're not in the table.

### Figures

Ryzen, RTX 3080, 2560×1440, `main` `f23dceb29` switched. Number - median by cell: brightness of the variant divided by the brightness of the standard. In brackets - scattering.  8×4 grid, two middle columns with hero not counted. Brightness is taken after the tonmapper: the exposure of all options is the same (it sets the sky), so the comparison is honest, but the relationship is less than that of the brightness in the scene. Fire fire - particles, they draw only raster: cells with flame in raster variants brighter.

| Frame | without GI | `-gi 1` | `-gi 2` | Cells outside ±15 %: without GI / `-gi 1` / `-gi 2` |
|---|---|---|---|---|
| cave by day, entrance | 2,08 (0,82…3,29) | 1,17 (0,74…1,46) | 0,99 (0,62…1,45) | 24 / 17 / 6 from 24 |
| cave by day, fire | 2,10 (0,93…3,39) | 1,10 (0,48…1,46) | 0,97 (0,45…1,38) | 23 / 12 / 9 from 24 |
| cave at night, fire | 1,44 (1,02…3,40) | 1,40 (1,00…3,36) | 0,86 (0,56…3,01) | 12 / 12 / 10 from 14 |
| lobart | 1,27 (0,94…2,29) | 0,83 (0,59…1,03) | 0,91 (0,67…1,14) | 17 / 16 / 8 from 24 |
| day-house, 1 | 1,15 (0,81…2,20) | 0,75 (0,61…0,98) | 0,95 (0,85…1,45) | 15 / 19 / 5 from 24 |
| day-house, 2 | 1,10 (0,94…2,01) | 0,69 (0,56…1,07) | 0,95 (0,52…1,32) | 9 / 20 / 12 from 24 |
| cabin | 0,91 (0,68…1,54) | 0,88 (0,66…1,45) | 0,93 (0,62…1,46) | 16 / 16 / 13 from 24 |
| harbour house at night, candle | 0,92 (0,68…1,42) | 0,92 (0,68…1,36) | 0,94 (0,71…1,11) | 15 / 14 / 5 from 24 |
| day-time | 1,07 (0,76…2,08) | 1,00 (0,86…1,19) | 0,91 (0,64…1,25) | 11 / 2 / 10 from 24 |
| stable, 1 | 1,48 (0,86…2,34) | 0,83 (0,59…0,96) | 0,88 (0,69…1,02) | 19 / 15 / 11 from 24 |
| stable by day, door | 1,35 (0,98…2,16) | 0,88 (0,59…0,96) | 0,96 (0,77…1,16) | 18 / 9 / 3 from 24 |
| **all the shots, the median** | **1,25** | **0,90** | **0,94** | |
| **cellulose within ±15 %** | **30 %** | **40 %** | **64 %** | from 254 |

In the cave at night, the cells at the campfire are brighter than the standard 3 times in all variants: there are flame particles that the tracer does not have.

House with Candle (`interior-night-2`), the area around the fire:

| The Domain | without GI | `-gi 1` | `-gi 2` |
|---|---:|---:|---:|
| candle-ceiling | 0,67 | 0,67 | 0,71 |
| ceiling | 0,88 | 0,88 | 1,07 |
| left-wall | 0,87 | 0,87 | 0,94 |
| shelves | 1,33 | 1,28 | 0,89 |
| right-hand | 1,28 | 1,25 | 1,09 |

Without bounce, the night is flat: the fire is darker, and in the far corner lighter than it should be. The corner illuminates a constant night light. The ceiling above the candle is brighter than the far angle by 23 times at the reference, 12 times without GI and `-gi 1`, 18 times at the reference level `-gi 2`.

The standard itself is repeated: the house with a candle in two runs diverges to 3 % in the areas, the rest of the frames – on average 1–2 from 255 by pixel.

Sheets "without GI | `-gi 1` | `-gi 2` | standard":
- [day-house](step-2/hut-day-1.jpg) — without GI, the right wall is gray-blue from the sky, `-gi 1` it falls into blackness, `-gi 2` and the standard warm;
- [door-stable](step-2/stable-day-2.jpg);
- [day-cave](step-2/cave-day-1.jpg) — without GI, the walls of the cave are as bright as the outside;
- [candle-house](step-2/interior-night-2.jpg) — candle rebound on walls and ceiling is only at the standard.

### Numbers from life

For eye checks. Reflected light - according to the formula [EnergyPlus](https://bigladdersoftware.com/epx/docs/9-1/engineering-reference/daylight-factor-calculation.html), albedo - [physicallybased.info](https://physicallybased.info/) and tables of renderers (part - secondary sources), illumination — [suite](https://en.wikipedia.org/wiki/Lux). The hut and the spot - our estimate for these numbers.
- **Reflected light in the room** — ρ/(1−ρ) from straight (ρ - albedo walls). The dark tree (ρ ≈ 0,15) gives 0,18 straight, whitewashing (ρ ≈ 0,6) — 1,5. Therefore, in a log hut, the bounce is weak and warm, and in a white room it is almost equal to direct light.
- **albedo:** fresh 0,35–0,42 tree, old 0,12–0,16, 0,40–0,45 plaster, stone and brick ≈ 0,13–0,5,  0,17 dry earth, wet 0,05–0,08, grass for visible light ≈ 0,1.
- **Hut 4×5×2,5 m with fire in the center, ρ = 0,2** (estimation:)the wall of the fire is brighter than the far upper angle by about 4 times with rebound and 7,5 times without it. The corner closed from the fire, glows only by the bounce: 8 times darker walls near the fire. In a white room, the difference is 1,5–2 times.
- **Sunspot on the floor** the brighter the room he illuminated is about 300 times: the room receives ≈ 200 lux at 60 lux on the spot.

From here the landmark: the rebound in the houses of Gothic, where the walls are of dark wood and stone, warm and weak. It is visible because the angle is not black and the ceiling above the fire is glowing, not in general brightness. That's what the standard shows.

## How other projects handle this

Search for reports and documentation, the main thing:

| Whoa | How | Cost | What's useful to us |
|---|---|---|---|
| **idTech 8** (Indiana Jones, Doom: The Dark Ages; [Sousa, SIGGRAPH 2025](https://www.advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf)) | sample-cascade 16³ style DDGI visible; cache of radiation in the hash network 25 cm; pixel-light in a quarter-to-a-half permissions the point of light from the screen, cache or samples; filter, upscale, accumulation | 1,4–2,1 ms on consoles 1440p, 1,7 pr RTX 4080 in 4K; on 3080 in 1440p score 1,2–1,6 ms | closest to our budget; the pixel rays do not flow through thin walls |
| **The Division** ([Stefanov, GDC 2016](http://mrakobes.com/Nikolay.Stefanov.GDC.2016.pdf)) | samples with a baked list of points they see (albedo, normal, position), and visibility of the sky; each frame these points are illuminated by the sun on the map of shadows and local lamps | 600–800  0,95 ms on Xbox One, 0,47 ms on GTX 760; Manhattan – 1,16 million samples, 1,07 GB | without rays in the frame, but the day and the lamps are alive - this is our way to the future Mac |
| **DDGI / RTXGI** ([McGuire 2019](https://morgan3d.github.io/articles/2019-04-01-ddgi/overview.html), [Majercik 2021](https://jcgt.org/published/0010/02/01/)) | grid of samples, octahedron of illumination and depth, checking visibility by Chebyshev, shifting samples from the walls, sleeping extra | ≈1–2 ms on 2080 Ti in 1080p | leakage; but the offset increases with the grid increments, and at the 2 m step, it skips the board; NVIDIA it says that the single wall is flowing |
| **GIBS** (surfleet EA, [2024](https://advances.realtimerendering.com/s2024/content/EA-GIBS2/Apers_Advances-s2024_Shipping-Dynamic-GI.pdf)) | surface-cache | 2,5–3,2 ms on Series X in 1440p; College Football freeze it for 60 Hz | surfs are expensive and complex (more 50 dispatch) |
| **AMD GI-1.0**, ReSTIR GI, Lumen | screen rays, cache in hash grid, noise filter | 1,9–3,4 ms at 3080 in 1080p; ReSTIR GI +8–18 ms;  NRD — 2,55 ms per 4080 in 1440p |  GI radiant filter per pixel in 1,5 ms does not fit |

What we take:
- **Against leaks:**
  - rays from the real surface, not interpolation of samples (idTech 8, Lumen);
  - side of the wall - in different cache cells: normal in the hash key (GI-1.0, idTech 8);
  - the samples - visibility and shift from the walls (DDGI);
  - step of samples in the premises - no more than ≈0,45 m, otherwise the displacement skips the board.
- **Lamps at the point of impact:**
  - world lamp grid (idTech 8: 2 m cell, ≈0,1 ms);
  - or choose one lamp of importance and one ray of shadow (GI-1.0, GIBS). GIBS it takes a shadow from the lamp shadow map, if any, which has reduced the tracing of the samples to a different level 34 %.
  -  VSM pages behind the scenes are not: you need a spare path, a beam on a PC and baked visibility on the screen Mac.
- **A day in baked GI:**
  - mix several baking ([AC4](https://bartwronski.com/wp-content/uploads/2014/03/ac4_gdc.pdf): 8 hours of day, 2 mesh m);
  - or appearance sky apart ([Unity APV](https://docs.unity.com/en-us/engine/current/manual/lighting-overview/lighting/probevolumes/probe-volumes-change-lighting-at-runtime/skyocclusion));
  - the (Division) is the only way where the lamps and the sun are alive, and the data are the same.
- **Lag time:**
  - DDGI with hysteresis 0,97 reaches 90 % change per ≈75 frames 1,25 with with 60 FPS (0,97ⁿ = 0,1);
  - sudden changes will cause hysteresis to drop;
  - the torch leaves a trail in everyone's hand.
- **Format:** RGB9E5 instead R11G11B10. The second shifts color and there is no pure white (idTech 8). Our sample is now in R11G11B10.

## Engine capabilities

Read by code `main` `f23dceb29`.

### `-gi 1`: sample (upstream, `legacy`)

`shader/lighting/rt/probe_*.comp`, `Renderer::prepareGi`.

- **Accommodation.** Samples are put on the visible pixels in the hash grid of the world: step 25 cm close and twice as much at each stage of (range by pixel size). Total 65 536 samples moved from the surface on 2,5 cm normal. The sample, which is not visible in the frame, dies in the same frame (`probePrune`). Therefore, the placement depends on the look and it cannot be baked.
- **Rays.** The sample is traced once, 256 rays. Rays write G hit buffer: albedo, normal, range. As long as the sample is alive, it will not be retraceded: the open door and its destruction do not change it.
- **Light at the point of impact** each frame is counted for all samples, without accumulation:
  - sun - from the far cascade of the shadow map (`shadowMap[1]`). For his sake, GI draws this cascade and at VSM: 0,10–0,17 ms, in the interior of 0,015 ms; without GI, no;
  - "second rebound" is a constant `scene.ambient` plus 0,8 of the sky without shading;
  - **there's no lamps.**
- **Storage.** Cube from 6 directions (ambient cube) to R11G11B10, without visibility. G-hit buffer – 160 MB atlases on 65 536 samples.
- **Application** (`probe_ambient.frag`): 8 the weight of the adjacent samples, the cosine and 1/d². The sample is discarded behind the surface. The "bad" sample weighs almost nothing: it has more 16 from 256 rays hit the inside out or closer 5 cm. No visibility check: a sample on the other side of the wall thinner than the stride of the grid shines into the room.
- **Cost** ([step 1](step-1.md#passages-ms-gpu--rt-1-second-round)): passageways GI 0,52–1,2 ms GPU in 1440p, more expensive to use at 0,2 ms, shadow cascade 0,015–0,17 ms. Total 0,78–1,23 ms, in combat 1,51.

### `-gi 2`: surfleet (upstream, prototype)

`shader/lighting/surfels/*`, `Renderer::prepareSurfels`. Upstream leads it to [Try/OpenGothic#945](https://github.com/Try/OpenGothic/issues/945) as a replacement for `-gi 1`, latest edited in August 2026.

- Cache of illumination on surfaces, surfles are born by the pixels of the screen.
- Light at the point of hit: the sun by the ray of shadow, lamps through the tree lamps. So it's closer to the benchmark.
- There's no rebound, so in the upstream problem, it's an idea. Surfles live while they are visible, bake them for Mac with a change of day can not be.
- In the corner of the frame draws debugging meters, at night - debugging coloring.
- **Cost** (this measurement, Ryzen, 3080, 2560×1440, `-rt 1 -gi 2`, market, harbor, forest,)interior: 0,71–1,41 surfs ms lamp tree 0,19 ms, use more expensive at 0,01–0,02 ms, shadow cascade 0,015–0,17 ms. Just 0,94–1,79 ms, the most expensive in the forest. Report `/mnt/shared/gothic-ai/perf-stand/runs/perf-20261109T055104Z-18242`.

### What's already there for anyone GI

- **The lamp tree** (`shader/lighting/lightstree/*`): BVH the lamps are collected by GPU every frame. They are used by surfs and track tracers.
- **Traceman** — reference, see above.
- **The ray scene**  1 step: landscape and statics without price CPU. Objects, NPC and fabrics are not in it. The landscape with rays is not loaded in pieces.
- **VSM** sun-light. Pages are only for the visible: at the point of hitting behind the scenes they may not be.
- **TAA vectored**: possible screening.

## Options

| | What | Za | Against |
|---|---|---|---|
| And. Turn on `-gi 2` | surf-strim as is | closest to the benchmark today | 0,94–1,79 ms without rebound; debugging;  Mac can not be changed by day; upstream didn't finish it |
| **B. Re-lighting samples (suggested)** |  `-gi 1`: G hit buffer and relight each frame. Fix the light at the point of hit, then placement and visibility, then baking for Mac | one code and one data on the PC and Mac; day, lamps and doors alive; rays - only for new and modified samples, so cheap | leaks through boards should be closed with visibility and a dense grid in houses; baked G buffer is large, you need compression |
| V. Hybrid as idTech 8 | B plus the pixel beam in one-quarter of the permit filter and upscale | leak-free, small details of the rebound | on 3080 in 1440p ≈1,2–1,6 ms - the entire budget; only PC |
| G. ReSTIR GI / pixel-light | all-screen | light | one filter is more expensive than budget |

B and C do not argue: B is B plus pixel rays. They should be added if the samples do not pass the check of leaks in the hut or the user wants more details.

## Proposal: Steps

Each step ends with clips for the user and a table `gi_compare.py`.

**2?. Light at the point of impact of the samples `-gi 1`.** The biggest picture win for a small job.
- Lamps through the lamp tree. On a PC, with a beam of shadow, otherwise the light will pass through the wall.
- The sun is a ray of shadow instead of a distant cascade. Then GI doesn't need an extra cascade, it's −0,10…0,17 ms on the street.
- The second bounce is from the illumination of samples from the past frame at the point of hit, instead of a permanent sky.
- Accumulation of personnel with hysteresis and reset with a sharp change. Re-light part of the samples per frame of importance if we do not get into the budget.
- Format RGB9E5.
- Reception: fire at night and day in the premises. At least 75 % of cells within ±15 % of the standard (now 40 %, y `-gi 2` 64 %). Not more expensive 1,5 ms GPU in 1440p together.  `gi-clips` angles – reshoot unsuccessful ones, add a night street with lights.

**2b. Placement of samples independent of sight** ([design and acceptance](step-2b.md)).
- Grid of the world in pieces, denser in houses (≤0,45 m) and less often outside, cascades around the camera.
- Samples hitting the wall are shifting. Each has visibility (depth in directions, check according to Chebyshev).
- The tests survive the camera's turn. Changed (door, destruction) are retraced in turn.
- Acceptance: clip of turn without surface of samples, check of leaks - hut with torch outside at night and with sun in the day.

**2in. Baking for Mac.**
- Ryzen traces the G buffer of hits of samples of each piece in a file near the world, with compression.
- Mac illuminates the points himself: the sun on the map of shadows with reserve visibility, the sky, lamps.
- First, a short study of format and volume: The Division 1,07 GB 6 km², at the world is smaller.
- Acceptance: clips on Mac, price for M1 Pro.

**2d if necessary.** Rays of pixel permissions over samples, as in idTech 8. Only on PC.

Separately, until `-rt 1` is silent: loading the landscape with rays - BLAS per piece ([step 1](step-1.md#what-the-1-move-didnt-do)).

## Step-taking 2

- **The main thing is the user’s eye on the clips** "without GI | GI | standard:"interior with candle, hut by day, stable, cave by day and night, night street, market. Plus camera twist clip: nothing flickers or pops up.
- **Numbers are fencing:**
  - `gi_compare.py` — at least 75 % of cells within ±15 % of the reference, median 0,9–1,1;
  - in a hut in the sun outside, no cell is brighter than the standard by 15 % (leakages).
- **Time:** after the fire is lit or the door is opened, the rebound reaches 90 % per 0,5 with or faster.
- **Cost:** all GI is no greater than 1,5 ms GPU in 1440p on 3080 five-in booths (`scripts/perf.sh` with `JIVAT_GPU_PASSES=1`), CPU - no more than +0,1 ms.

## 2a: done

Branch `codex/gi-probe-hits`, 9.11.2026. Ryzen, RTX 3080, 2560×1440, `-rt 1 -gi 1`. Race frames (PNG and clips) - `/mnt/shared/gothic-ai/gi-2a/2026-11-09/`: `ref` - reference `main` — `-gi 1` before, `gi1-r4` - after (final check of the last circle; `gi1-r3` — before the tank is edited, `gi1-final` before the squares are corrected,) `indirect-pt` and `indirect-gi1` are the "reflected light only experience," `oracle` is the pixel bounce experience, `with-ssao` is the intermediate version with the SSAO.

### How hits are now being lit

Code - `shader/lighting/rt/probe_lighting.comp` (three passes, below), `Renderer::prepareGi`. Formulas - Trace Trace Tracker (`pathtrace.frag`), without their multipliers.
- **Lamps:** all lamps, in the radius of which the point falls, from the tree of the lamp frames (`lights_bvh`, it is also bypassed by surfles), each according to the formula of the tracer point lamp: attenuation, indentation of the shadow beam `range·0,0375`, multiplier `max(1, exposure)/exposure`, `Fd_Lambert`. One of them, chosen in proportion to its light without shadow, receives a ray of shadow. Estimate - its light with shadow divided by its light without shadow and multiplied by the sum of the light of all lamps without shadow (RIS according to exact set): undisplaced, only the shadow is random. Each candidate receives a different number - hash of the permanent sample key and candidate number. One number with a shift to the golden ratio for all candidates (before the review) chose three equal the lamps with 0,285 / 0,382 / 0,333 fractions, and the weakest of 1: 2: 5 has never been chosen. Now the shares converge to the fractions of light with the error ≤ 0,0007 (calculation on the cycle itself on a million keys of the real formula, `/mnt/shared/gothic-ai/gi-2a/2026-11-09/inspect/reservoir.py`). The lamp light is averaged over the sample cone spot (below, "Squares on the wall"). The frame tree (`LightsTree`) is constructed and `-gi 1`.
- **Sunshine:** ray of shadow (mask of shadows, check alpha, facial faces), horizon - like a raster sun. `ShadowMap #1` for `-gi 1` no longer drawn (`forceSm1`).
- **The sky misses:** LUT sky and night sky tracer `(0,3; 0,26; 1)·0,15`.  `NightAmbient` is no longer added to `probe_ambient.frag`, it shines in corners where sky samples cannot see.
- **Rebound:** illumination of samples of the past frame at the point of hitting. The point is projected onto the screen, the grid step is taken as at the placement, the sample is the angle of its cell farthest from normal. No new "or bad" tests are taken.
- **Backup** (point off the screen, closed or no sample:)its illumination sample of the past frame in the direction of the normal hit; the new sample doesn't have it. Why not:
  - the sky loses its lamps at night;
  - another beam of path from such a point (like a tracer) brightened the hut during the day by 3–10 %, but cost +0,4 ms in combat (1,81 ms total) - over budget.
- **Choice permanent:** the lamp selection key for the shadow beam - low-distance sequence on samples of the sample from its place, and not from the frame. New choice at each respite flickered: the change of the cell from frame to frame in the 95 percentile was 20 %. Now it's like a shimmer `main`.
- **SSAO no light samples are superimposed and `-gi 1` is not considered.** The samples themselves trace, which covers the sky and walls; SSAO (radius 1 m) shaded for the second time. Without SSAO cells +1 %, median 0,92 → 0,94; frame is cheaper on SSAO (0,29–0,43 ms).

### Squares on the wall and spots in the cave

On the front shots 2a on the plaster of the left house in `harbour-night-1` a square with sharp edges (brightness 87 from 255 against 27 the second)one, near the second one, is weaker. On the rock above the fire in `cave-night-2` lay warm spots the size of a sample cage. These are samples with an ejection in the cube: edges are the boundary of the cell in the cube `probe_ambient.frag`. There is no flame in this street cage, and the previous explanation of the fire particles × 3,05 was wrong.

**How did you find.** The debugging passage outside the branch found the brightest sample at the pixel of the spot and unloaded all 256 of its decomposition samples: the sun, the selected lamp its probability, distance, shadow, rebound, the exact sum for all lamps in radius with the (tracer indentation and with a shadow beam to the lamp itself). Magazines — `/mnt/shared/gothic-ai/gi-2a/2026-11-09/inspect/`.

**Hypotheses:**
- **Lamp with low probability in the tree - confirmed.** A sample of a square gave 69 % of its brightness. The beam went to 18 m and hit the wall in 63 cm from another lamp (radius 9 m). The tree selected it with a 0,136 probability: 31 / 0,136 = 228 score at an accurate rate  34: 6,7 times the number of lamps, and the permanent key kept it forever.
  - Eight candidates from the same weighted tree (RIS) removed the ejection. But the tree gave the lamps near the point a probability of 0,014 (it weighs `поток/d²` to the centers of the clusters, not to the lamps themselves), and the soft spot in 9 times brighter remained.
  - Therefore, lamps are now taken from a point, from a tree frame, with RIS on exact set (above, "Lamps"). The tree's probabilities are gone, the lamps count for sure.
- **The retreat of the shadow ray is there, but not the cause.** In three samples, the lamp behind the wall within the indentation shines through it (for example, 7,46 with indentation against 0,57 with a beam all the way to the lamp). It's a fraction of a percent brightness of the sample, and it's the logic of the tracer: the same indentation he illuminates the same points. Left as is.
- **The bounce on the other side of the wall - No.** Rebound at ejection - 0,045 from 41.

**The second reason is that the sample is not a beam, but a cone.** After accurate lamps, the spot became softer, but remained: in the area of the spot 48 vs. 27 at the reference.
- Two samples of the sample looked at points half a meter from the lamps in 18 and 6,6 m and gave 43 % of its brightness. Sample cone - 1/256 sphere, semi-angular 0,125. At 18 m, it covers a spot with a width of 4,6 m, and glowed with the value of one point near the lamp.
- Tracker picks directions randomly and saves thousands of paths; squaring. The hot spot at the lamp is overestimated at the sample whose beam hit it, and disappears from neighboring.
- Correction: lamp light in sample - average of the cone spot on the impact surface. For 1/d² by radius ρ under the lamp is ln(1 + ρ²/d²)/ρ². The tracer lamp formula takes the distance that gives it 1/d². ρ — hit-range 0,125wider on the bevel.
- There are no trimmings and multipliers: the average in the directions coincides with the point estimate of the tracer, and the sample and at close points of the formula is the same.

**Outcome.** No square: in the region of the 31,5 versus 26,8 spot at the standard (×1,18), to the right of 19,8 versus 18,3, the edges of the cell are not visible. Spot cell, ×3,07 in `gi_compare`, now ×1,06. Spots over the fire in the cave have gone after accurate lamps, the decline is smooth, as a standard. Leafs "first 2? | 2? | standard": [street](step-2/2a-harbour-square.jpg), [cave](step-2/2a-cave-patches.jpg). Debugging footage — `/mnt/shared/gothic-ai/gi-2a/2026-11-09/inspect/`.

### Accumulation and format

- **Cash samples:** each of the 256 samples has its own brightness in `probesRadiance` (R32UI, RGB9E5, 64 MB, atlas as in G hit buffer).
- **Overlights in turn:**
  - `probe_relight` — sample-flow. Out of the frame - each N sample, so that all are updated approximately 0,25 clocks around the world at 30 k/s N = 8, at 60 — 16, with 120 — 32.
  - `probe_relight_new` — stream to sample the new sample, all 256.
  - `probe_lighting` —  256 integral of samples into cube, without rays.
- **New sample** (new id or newly occupied slot, `NEW_BIT`), starts without history.
- **The tests start again,** when the game clock goes backwards (downloading an earlier save, a new game) or the world changes (`Renderer::onWorldChanged`). All samples in this frame become new, as in the first frame: their hits and light - from another place or time. Without this, at the time of the clock, `dt` would have been zero and the cube would not have mixed until the clock catches up with the old tick. The time (of the hour) is not to be missed.
  - Bench doesn't test it. Download save in the middle of the script he can not (`load game` in the console is not implemented). Changing the world knows (`world <ZEN>`), but the frame "before and after" was not filmed: checked by code. A line is written in the journal `render: gi probes start over (…)`.
- **Cube** mixed with the previous frame: α = 1 − exp(−dt / 0,1 s) on the clock world. If the brightness of the cube side has changed by more than a third, the story is reset as if it were a cube DDGI.
- **Sample illumination format:** RGBA16F, atlas 768×512 (was R11G11B10).

### Cheaper where it was

Same placement, sample positions unchanged.
- **Voting** chain hashbasket. Previously, the second sample in the basket was considered missing: it was voted, created and traced again each frame. The `REUSE` flag is placed with one atomic to test.
- **Second screen pass of accommodation** omits 16×8 tiles where no one voted.
- **Tracing** takes only samples from the list of new frames, stream to the beam. Interior `GI-Trace` 0,13 → 0,05 ms.
- **Sorting lamp tree** it is in common memory where the working group has more of it 32 (KB Metal). The comparison network is the same, the tree is the same. Lamp in the world ≈3 400, `LightsTree` 0,18 → 0,09–0,10 ms.

### Limitations

- **Subgroups.** `probe_ambient.frag` divides the cell sample search between the subgroup streams in the fragmented shader (`subgroupAllEqual`, `subgroupBallot`, `subgroupShuffle`, SPIR-V 1.3). Tempest it does not tell you at what stages and with what operations the subgroups are supported, so `isGi1Supported` does not check this. Tested for RTX 3080 (Vulkan) and M1 Pro (Metal);  ray query video card, but without these operations, is not covered.

### Counters

`gi_probes_live`  `gi_probes_traced` in `FrameProfile`: live samples and traced samples. Read from the header `probes` via frame buffer (`probe_stats`) frame-two later, without waiting GPU. Getting into the `report.json` test bench; described `scripts/bench/README.md`.

### Foresights

Re-filmed in `gi-clips.bench` and `gi-reference.bench`; every new frame is checked with eyes.
- `interior-night-1`: candle-view.
- `farmhouse-day-1`: room with window, door and hearth, closer.
- `forest-1`, `forest-2`: `NW_FOREST_PATH_66` — under the crowns and by the rock.
- `harbour-night-1`, `harbour-night-2`: street of poor quarter `NW_CITY_HABOUR_POOR_AREA_PATH_06` at midnight, lights with fire in the frame.
-  `hut-response` clip in the hut: 22:00 → 12:00 in the same angle.
- The angle trap: `shot` is removed after the next command `cam`. Between `shot` and `cam world` need `wait`Otherwise, the file will show the following angle.

### Price, Ms GPU

Test formula: `GI-*`, `LightsTree`, `ShadowMap #1` and `AmbientLight` passes over 0,075 ms. Before - report of the step 1 `perf-20261109T000803Z-95638`, after - `perf-20261109T133836Z-47312` (final check of the last circle).

| Place | All GI before the after | `GI-Alloc` | `GI-Trace` | `GI-Lighting` | `LightsTree` | `ShadowMap #1` | `AmbientLight` | GPU frame | live samples / new ones |
|---|---|---|---|---|---|---|---|---|---|
| fight | **1,52 → 1,32** | 0,41 → 0,25 | 0,39 → 0,32 | 0,37 → 0,41 | 0 → 0,10 | 0,10 → 0 | 0,29 → 0,27 | 3,85 → 3,34 | 23 967 / 868 |
| forest | **1,22 → 1,00** | 0,31 → 0,18 | 0,35 → 0,26 | 0,18 → 0,27 | 0 → 0,10 | 0,17 → 0 | 0,26 → 0,22 | 3,75 → 3,11 | 11 935 / 377 |
| harbor | **0,96 → 0,72** | 0,31 → 0,19 | 0,21 → 0,09 | 0,12 → 0,17 | 0 → 0,10 | 0,11 → 0 | 0,25 → 0,20 | 3,05 → 2,54 | 7 006 / 89 |
| interior | **0,75 → 0,58** | 0,32 → 0,17 | 0,13 → 0,05 | 0,06 → 0,09 | 0 → 0,10 | 0,02 → 0 | 0,29 → 0,21 | 4,15 → 3,49 | 2 229 / 10 |
| market | **1,01 → 0,75** | 0,33 → 0,19 | 0,19 → 0,08 | 0,17 → 0,20 | 0 → 0,10 | 0,11 → 0 | 0,26 → 0,21 | 3,64 → 3,08 | 10 536 / 140 |

- `GI-HashMap` — 0,03 ms, `GI-Stats` — 0,02 ms (only in the build of the profiler).
- SSAO  `-gi 1` is no longer considered: −0,28…0,43 ms of the frame, the GI formula is not included.
- Searching all lamps in radius with a filter on the cone is no more expensive than the previous choice of one lamp: `GI-Lighting` 0,09–0,41 vs 0,09–0,46.
- The first version, where the light was in the working group of the sample (8 from 64 streams with rays), cost 1,08–4,83 ms.
- New samples in combat and in the forest – 3 % per frame: bodies NPC and foliage.

### Comparison with the standard

`gi_compare.py`  18 foreshortening, `-gi 1` before (`main` `63aec5bc5`) and after (final last round check), reference `gi-ref-f15e163e50a0`.

| Frame | up: median (scattering) | after | cells outside ±15 %: before/after |
|---|---|---|---|
| cave by day, entrance | 1,12 (0,74…5,16) | 0,90 (0,56…4,87) | 14 / 8 from 24 |
| cave by day, fire | 1,16 (0,49…1,65) | 0,91 (0,40…1,55) | 14 / 10 from 24 |
| cave, 1 | 1,77 (0,69…2,68) | 0,93 (0,36…2,55) | 8 / 6 from 10 |
| cave, 2 | 1,45 (1,17…3,76) | 0,96 (0,73…3,48) | 14 / 7 from 14 |
| lobart, 1 | 0,77 (0,53…1,11) | 0,88 (0,69…1,15) | 16 / 11 from 24 |
| lobart, 2 | 0,93 (0,60…1,13) | 0,94 (0,65…1,15) | 8 / 5 from 24 |
| forest, 1 | 1,15 (0,76…1,27) | 0,99 (0,76…1,09) | 13 / 3 from 24 |
| forest, 2 | 1,17 (0,83…1,69) | 1,01 (0,82…1,43) | 16 / 7 from 24 |
| street, 1 | 1,02 (0,31…2,29) | 0,99 (0,31…2,34) | 10 / 8 from 24 |
| street, 2 | 1,01 (0,82…2,52) | 0,95 (0,83…2,48) | 10 / 8 from 24 |
| day-house, 1 | 0,75 (0,61…0,98) | 0,81 (0,71…1,00) | 19 / 15 from 24 |
| day-house, 2 | 0,69 (0,56…1,07) | 0,76 (0,61…1,02) | 20 / 20 from 24 |
| cabin | 0,88 (0,66…1,45) | 0,83 (0,53…1,02) | 16 / 15 from 24 |
| candle-house, 1 | 0,92 (0,58…1,23) | 0,92 (0,67…1,46) | 13 / 12 from 24 |
| candle-house, 2 | 0,92 (0,68…1,36) | 1,02 (0,79…1,11) | 14 / 1 from 24 |
| day-time | 1,00 (0,86…1,18) | 0,98 (0,83…1,05) | 2 / 1 from 24 |
| stable, 1 | 0,84 (0,59…0,96) | 0,87 (0,59…0,95) | 15 / 10 from 24 |
| stable, 2 | 0,88 (0,59…0,95) | 0,91 (0,59…0,98) | 11 / 9 from 24 |
| **all the shots, the median** | **0,95** | **0,92** | |
| **cellulose within ±15 %** | **43 %** | **62 %** | from 408 |

Before the squares were corrected, there was 55 %: lamp emissions spoiled both night and (day day lamps shine with a multiplier `1/exposure`).

What is left outside ±15 % at night, except reflected light:
- ×2,34 lamp cell - flame-particles, which the standard does not have at the same (time `main` ×2,29);
-  0,31–0,62 - the raster night sky is darker than the tracer sky ( `main` has the same sky).

Leafs "`main` | 2? | " standard:
- [candle-house](step-2/2a-interior-night-2.jpg) — the fire and candle bounce on the walls and shelves coincide, the far corner is no longer illuminated by constant night light;
- [street](step-2/2a-harbour-night-1.jpg), [cave](step-2/2a-cave-night-2.jpg);
- [day-house](step-2/2a-hut-day-2.jpg), [stable](step-2/2a-stable-day-1.jpg) — smack-dog.

### Response time and flickering

- **Response:** `uv run scripts/gi_compare.py --response <hut-response.mp4>`. After 22:00 → 12:00, the first frame is 85 % of new brightness (cell median), the worst cell — 74 %. All cells within 10 % via **267 ms** (8 frames recording at 30 k/s; in the last round - 200 ms, the spread of runs).  `main` has no accumulation - 1 frame.
- **Twinkle:** still-second at the beginning of the turn clips. Changing the illuminated cell from frame to frame - as in `main`:
  - candle-house: median 0,24 %, 95- percentile 1,80 % (ooh `main` 0,28 percent 2,14 %);
  - night street 0,35 percent 1,64 % (ooh `main` 0,33 percent 1,60 %).
- **Squares and spots:** all 18 frames and both clips of the turn are viewed with eyes. For each frame, a map of the ratio of brightness to the standard is built: on it, the square in the sample cell is visible in a rectangle with sharp edges, as on the first run. There are no places like this.

###  75 % goal not achieved: analysis

**Daytime spaces don't converge:** hut (15 and 20 cells from 24 are darker than the reference, medians 0,81 and 0,76), stable (10 and 9), cave by day (8 and 10)Lobart's house by day (11 and 5). Together, these are 88 cells from 156 that have not converged. Night, street and forest almost converge; the cabin is dark at night (0,83) for the same reason.

**Why.** Reflected light in the room during the day is not enough already at the points where the rays of samples fall. (Experiments before square correction, with tracer wood lamps):
- **"Only reflected light"** (direct light at the raster and tracer turned off, debugging assembly outside)the branch: 0,60 hut, 0,70 stable, Lobart's house 0,78–0,83;  1,0 forest, 0,98 market, street at night 1,0–1,05. List — [cabin](step-2/2a-indirect-hut-day-2.jpg).
- **"oracle":** instead of samples, the rebound is collected directly in the pixel by the same hit light. Cabin 0,72/0,68 vs 0,74/0,69 in samples. So the placement, interpolation and cube of samples do not lose light.
- **Another beam of the way** from the point without a sample: hut 0,74 → 0,77…0,84. The street light outside the door is mostly reflected light: the sky above the street, the ground illuminated by the sky. The room's not seeing him.
- **SSAO** — not for the reason: without it, +1 percent of cells.

The point of hitting outside the screen or closed has no sample: samples are only where the camera sees them. Its rebound is taken from its illumination of the sample - it is the light of the room, not the street. The chain of rebounds breaks just where the light comes from during the day.

**What do you need:** step 2b - samples that do not depend on the look the (grid of the world in pieces). Then every hit point has a sample with its bounce. A backup path by ray - only if 2B. not in time: it is over budget.

**They won't come together after 2b:**
- cages with flame particles of the fire, which the standard does not have (cave at night);
- dark corners of the cave during the day: light comes only by bouncing from the entrance.

**User decision 2026-11-09:** 2a Accepted by personnel and clips "without GI | GI to | GI after | standard" at 62 % of cells; goal 75 Percentage shifted to acceptance 2b.

## Pitfalls

- **The standard does not see the hero, NPC, grass and fire particles.** We remove cells from comparison with them. Tracing frame is written on a few slow frames later than the `shot` command: after the frame, you need a pause until the next one `goto`. First run of `gi-reference` took a house with a candle already in the hut.
- **The sample beams are now cutting inside out** (`gl_RayFlagsCullBackFacingTrianglesEXT`, vegetation-for-vegetation). To count "hitting the wall" and shifting the inside out samples is necessary.
- **Torch flickering** getting into GI: you need to smooth the frames.
- **People are not in the ray scene:** they do not hide the rebound and do not give it themselves. It's a step frame, not a duty.
- **Doors and destruction** change the G sample buffer. On PC, retrace, on Mac baked will become obsolete before overbaking next to.
- **Burn volume.** Now G hit buffer - 2,5 KB for sample. A world with a million samples will not fit like this: fewer rays when baking, compression, lists of points like The The Theatre Division.
