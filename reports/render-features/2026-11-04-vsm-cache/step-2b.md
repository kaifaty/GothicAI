# Step 2b: lamp face cache in VSM (4.11.2026)

Stage 2 [schedule](../../../docs/graphics-plan.md). Research, Reference and Method – in the [README](README.md) of this folder; stepping-stone — [2?](../2026-11-03-lamp-shadows/step-2a.md).  1 and 3 "Method" parts made: lamps and selection only for redrawing. The sun was not touched: its pages are drawn every frame, as before. There is no assessment of the view here: the view is taken by the presenter on the clips.

## Bottom line: cache not frozen

Cash is made and works, the picture matches the picture without cache. But there is no win in the frame on any machine, and on Ryzen the frame became slower. So it didn't enter `main`: [PR #861](https://github.com/kaifaty/GothicAI/pull/861) is closed, the code remains in the branch `codex/vsm-cache`.

- **The premise of the study was not confirmed.** "≈5 + 5 " march 2and they were an artifact of subtraction `JIVAT_GPU_SKIP`: without the shadows of the lamps comes out earlier and PCSSAnd it was a great way to get rid of the pages. At intervals of encoders, the passages of VSM pages in the interior are ≈1,7 ms and without cache section (Price on the price "of the interior Mac"). The main price of VSM on Mac — PCSS lamps: ≈7,6 ms in the interior.
- **On Mac** cache and no frame are the same within the noise of runs.
- **On Ryzen** (RTX 3080, Vulkan, `perf.sh harbour-night interior market`, 2560×1440, `-vsm 1`, one run) cache more expensive per ≈1,6 ms in all places and in all types. Frame time, Ms, mean / p95:

  | Place | Cash 0 | Cash 1 |
  |---|---:|---:|
  | harbour-night | 12,23 / 13,41 | 13,85 / 14,90 |
  | interior | 12,28 / 13,31 | 13,90 / 15,03 |
  | market | 12,65 / 13,80 | 14,29 / 15,44 |

  Species spread within the runway - ±0,3 ms. The market rises in price during the day, as well as a night with lamps: it looks like a constant price per frame, not the price of the faces. All the add-on is a processor: the general mutex of collecting spheres in animation streams and bypassing spheres in the main stream, and the Ryzen test bench rests on the processor ([analysis](why-slower.md)). The assembly under Linux and Vulkan was held.

**When to get back to the branch.** If the remaster makes the static geometry of the lamps so dense that the passages of the pages will become noticeable in the frame. Start with the price of collecting spheres on the processor. The next step in the 2 stage instead of the cache of the sun is a cheap PCSS lamp: fewer samples with a rotation of the pattern under the frames TAA.

Why did this happen and what to fix if you go back to the [parsing](why-slower.md). Below is the report of the performer on the branch as is.  `.bench/…` folders saved to storage: `/mnt/shared/gothic-ai/vsm-cache/bench-2026-11-04/`.

## Work completed

- **Permanent radius of shadow.**
  - `LightSource.shadowRange` (former `padding0`) - Largest radius of lamp, maximum radius animation. He's asking `LightGroup::shadowRange`.
  - It is considered to be the depth of the face (`main.vert`), marking (`vsm_mark_omni_pages.comp`), selection (`vsm_visibility_pass.comp`) and reading depth in the `light.frag`.
  - Lighting is still in the current radius.
  - The flickering torch no longer changes the depth of the face every frame. That's true without the cache.
- **Sustainable place.**
  - The edges of lamps take their lines of atlas, 32.63; sun-lines 0.31. Cells on the 4×4 page, inside the cell is Morton's order: the face of 2×2 and 1×1 is an aligned piece of the cell.
  - The line that has not been dropped remains in its place and is not drawn again.
  - New places are distributed by one `vsm_cache_alloc.comp` stream: first the edges of 4×4, small ones - in already occupied cells.
  - **Hysteresis size.** The line grows straight away. Reduces only if the smaller request is kept 30 frames in a row. A request that jumps 2↔4 at the border, redraws the edge once, not every frame.
  - The edge that the frame does not ask for holds the place of 60 frames, but is not shown: for the camera that turned back.
- **Reset.** Changes to the screens collects `VisualObjects` and gives spheres (`vsmChanges`):
  - the object has moved or turned - spheres in the old and new place (`updateInstance`);
  - the object has appeared, been removed, shown, hidden, or become a ghost;
  - each frame (now and frame back) – animated (`Animated`), morphs (`Morph`), objects in the wind and deformable (tissue).

  The sphere is taken by the frame of the mesh. The sphere around the beginning of the coordinates of the mesh in the tree is one and a half times wider: the beginning stands at the root.

  A lamp shifted more than 0,02 cm, or with a change of `shadowRange`, sheds all its faces.
- **Selection.** The list of pages includes only the edges that are drawn in this frame.  `VSM-visibility` selects clusters only for them. For facets collected on top of the copy, only mobile clusters.
- **Disable switch.** `[INTERNAL] vsmCache` (by default 1); and `JIVAT_VSM_CACHE=0|1`; paramount ini. In the magazine, a line `render: vsm = 1, vsmCache = 1, rtsm = 0`. With 0 cache, the faces are laid out and drawn in the old way, the atlas is cleaned entirely.
- **Counters** `JIVAT_VSM_STATS=1`, time 5 s Line: `vsm cache: faces cached = …, composed = …, drawn = …; pages cached = …, composed = …, drawn = …; static from cache = …%, whole from cache = …%; no place = …; lamps cached = …, moved = …; caster spheres = … (static …, moved …)`.
  - `cached` — cache-on;
  - `composed` — static cache, moving drawn over top;
  - `drawn` — facet drawn whole.

## Why "Statistics + Moving on top" and not the whole facet

The first version redraws the entire facet, as the brief asked. Measuring on a still camera `perf-interior` gave 13 faces drawn anew and 0 % from the cache (`.bench/smoke-on/game.log` first runs).

Reasons for areas that fell into the boundary:
- **Hero** it's in 0,9 m from the candle. Its `Animated` — 2,3 m and it "breathes" every frame.
- **His subjects** — frame.
- **Trees in the wind**  11–17 m, which the candle sees through the openings. Crown Sphere - 11–36 m.

The wind and the people at the lamps ate all the winnings. Therefore, each facet is stored twice:
- **Warehouse** `Renderer::vsm.lampStore` (R16, 8192×4096 — the atlas line, **+64 MiB**), holds only static flaps: `Landscape` commands and `Static`.
- **Atlas** the storage is the same as the light: storage plus movable valves (`Movable`, `Animated`, `Morph`, objects in the wind, fabric).

What the edge does in the frame:
- **The boundary flaps haven't changed** — cache-line.
- **Only the moving one has changed, now or the frame back** — statics are copied from storage (`vsm_clear_pages.frag`), mobile are drawn on top of (`VSM-rendering-movable`).
- **Statics have changed** — facet paint. First static commands, then statics go to the storage (`vsm_cache_store.comp`), then mobile commands are drawn on top of them.

To separate the passages, the drawing commands were given the sign `vsmMovable` (`DrawCommands::commandId`): static and movable objects no longer share the same command. In an object in the wind or with deformation, the command changes to a mobile one (`VisualObjects::setVsmMovable`). The type of command and pipeline are the same, so the HiZ and shaders do not change.

Two more clarifications, without which the line was still thrown off:
- **The depths behind the wall.** For each page of the face is stored the most distant static shield (`lampMinZ`). The sphere, which is entirely further away from it on the axis of the verge, does not affect this page: the tree behind the wall of the house does not touch the face of the candle.
- **Trembling.** Physical objects are shaking at rest 0,002–2 cm per frame, the lights on the suspension - on 10⁻⁴ cm. The shift accumulates from where the edge saw them, and is counted from 0,05 cm (objects) and 0,02 cm (lamps).

  With 0,25 cm, the interior frame differed from the cacheless frame by dots on the edges of the shadows: the average difference 0,05, 0,07 % of pixels is greater 16.  0,02 and 0,05 are the difference 0,002–0,006 (`.bench/still-c1c`, `.bench/clips-c1`).

## Memory

| Resource | No cache | Cache |
|---|---:|---:|
| satin 8192² D16 | 128 MiB | 128 MiB |
| static-box R16 8192×4096 | — | 64 MiB |
| lamp condition (48 B on the lamp, step 1024 lamps), cleaning lists and storage, `lampMinZ` | — | ≈0,3 MMB at 3 446 lamps |
| the scope of changes (per frame in flight, upload) | — | ≈0,3 MMB at ~16 thousand spheres |

All in the cache **+64 MiB** step-by-step 2.

## Counters

Clips with cache 1, Mac 1920×1080, `-vsm 1`, `.bench/clips-c1/game.log` (magazine last code). Lamp pages in still pictures:

| Place | From the cache entirely | Collected over a copy | Painted in its entirety | Statics from cache |
|---|---:|---:|---:|---:|
| `interior-still`, `interior-3` (candle-player) | 0 | 196–208 | 0 | 100 % |
| `perf-interior`, 4 species | 0–80 | 128–321 | 0 | 100 % |
| `perf-harbour-night`, 4 species | 1–172 | 7–131 | 0 | 100 % |
| night-harbour by the brazier, the fire is large | 20–77 | 32–65 | 0 | 100 % |
| harbour | 16–103 | 0–183 | 0 | 100 % |

- After the first frame of the place (67–81 edge, 820–1 248 pages) of the faces drawn whole, on a still camera **0**. No room — 0.
- When walking past a candle (`walk-candle`) the faces in the frames are drawn entirely: 13 faces, 208 pages. The hero touches the lights on the pendant, they swing — `lamps moved = 2`. The shifted lamp draws its facets anew, as it should.
- "Cache ≥ 90 % of lamp" pages made for statics: 100 %. Whole, without moving overhead, in the interior 0 %: the hero stands by the candle, and the tree is visible through the window. In the night harbor — 2–76 %.

## Price for Mac

M1 Pro, `perf.sh harbour-night interior market`, 2560×1440, `-vsm 1`, GPU mean / p50 / p95 timestamped, MS:

| Place | Cash 0 | Cash 1 |
|---|---:|---:|
| harbour-night | 38,6 / 39,5 / 45,0 | 44,6 / 45,3 / 55,2 |
| interior | 55,9 / 51,7 / 73,4 | 53,6 / 48,7 / 64,6 |
| market | 53,9 / 48,9 / 84,7 | 53,8 / 49,3 / 90,0 |

Folders: `.bench/perf-20261104T073025Z-35631` (0 cache) and `.bench/perf-20261104T084602Z-29248` (1 cache, latest code).

Noise is great: repeated runs of the interior with 0 cache gave 53,4, 55,5 and 58,2 ms (`.bench/skip-results.txt`).

** VSM passes in the interior** — encoder interval Metal (`JIVAT_GPU_PASSES=1`). `VSM-visibility` glued into one compute encoder with page markup and fog, so its price is the difference between this encoder with and without `JIVAT_GPU_SKIP=VSM-visibility`. Ms. on frame:

| Passage | Cash 0 | Cash 1 |
|---|---:|---:|
| `VSM-visibility` | 0,25 | 0,32 |
| `VSM-rendering` (1 cache: cleaning, copy, statics) | 1,47 | 0,70 |
| `VSM-rendering-movable` | — | 0,73 |
| `VSM-cache` (three-pass) | — | ≈0,03 |
| `VSM-cache-store` | — | 0,005 |
| **sum** | **1,72** | **1,79** |

Purpose "Amount below 3 "Ms" is done, but without cache5 + 5 " march 2a - subtraction artifact `JIVAT_GPU_SKIP`. Without painted faces PCSS lamps in `light.frag` comes out on first check, and lighting pass is cheaper. Subtraction attributed this cheapening to the passages VSM.

You can see it now:
- with 0 cache, the `VSM-visibility,VSM-rendering` subtraction gave 15,3 ms, and the encoders themselves gave 1,7 ms;
- lighting encoder (`DirectSunLight-VSM | … | Point lights`) with a pass `VSM-visibility` fall off 21,4 up to 13,8 ms.

The main price of VSM in the interior is PCSS lamps, not pages.

Where does the time go for the passages themselves: about half of `VSM-rendering` is the constant price of passage throughout the 128 MB atlas, even empty ones:
- 0,72 cacheless;
- 0,41 + 0,48 cache with two passages.

On TBDR Apple, the boot pass (`Preserve`) reads and writes the entire atlas.

**Night Harbor: The difference within noise.** The first pair of runs (38,6 ms without cache vs. 43,7 and 44,6 with cache) looked like a regression to ~6 ms. Check on the review — `perf.sh harbour-night`, two repeats, without collecting changes in the 0 cache — it was not confirmed. GPU mean / p95, ms:

| Run | Cash 0 | Cash 1 |
|---|---:|---:|
| `PERF_REPEAT=2` | 43,4 / 56,0 | 46,8 / 61,7 |
| `PERF_REPEAT=2`, `JIVAT_GPU_PASSES=1` | 45,8 / 68,1 | 37,4 / 44,6 |

- All runs without cache: 38,6, 43,4 and 45,8 ms; cache: 37,4, 43,7, 44,6 and 46,8 ms. The spread of one option - up to 8 ms.
-  VSM encoders in the harbor with cache are cheaper `VSM-rendering` 1,26–1,28 + `VSM-rendering-movable` 0,67–0,68 ms vs 2,33–2,92 ms without cache.
- Long `Sky LUT` intervals are also non-cache (18–27 ms) – this is a property of encoder intervals, not cache. Encoder starts early and waits; also 22 ms in the interior.

Folders: `.bench/perf-20261104T090655Z-57016`, `…T091155Z-64591`, `…T091435Z-67135`, `…T091717Z-69487`.

## Clips

Mac, 1920×1080, `-vsm 1`, test bench [`vsm-clips`](../../../scripts/bench/vsm-clips.bench). He's got new pictures:
- `brazier-flicker` — fire is large, the camera is stationary;
- `interior-still` — stationary `interior-3`;
- `walk-candle` — the hero walks away from the candle and comes back by it.

I didn't look for the door scene by the lamp.

Folders:
-  0 — `.bench/clips-c0b/` and repeat `.bench/clips-c0c/`.  `clips-c0a` run is shot with a frame on the line above (960 lines vs. 959) and does not pair;
-  1 — `.bench/clips-c1/` (last code).

In each folder clips `harbour-brazier.mp4`, `walk-brazier.mp4`, `brazier-flicker.mp4`, `interior-still.mp4`, `walk-candle.mp4`, `interior-pan.mp4` and 2 step frames.

Average absolute difference of still pictures, 0.255:

| Photo | Cash 0 \| cache 0 | Cash 0 \| cache 1 |
|---|---:|---:|
| `interior-still-a` / `-b` | 0,000 / 0,000 | 0,006 / 0,005 |
| `interior-1..4` | 0,000 | 0,000–0,005 |
| `harbour-night-1..4` | 0,000 | 0,000 |
| `harbour-brazier`, `brazier-flicker` | 0,001, 0,000 | 0,002, 0,000 |
| `walk-candle-end`, `walk-brazier-end` | 0,000 | 0,004, 0,000 |
| harbour | 0,000 | 0,000–0,002 |

- Two runs without cache coincide almost bitwise: render is deterministic. The "no more than noise" criterion is very strict.
- With the cache, the difference to 0,006 remains: fractions of a percent pixel along the edges of shadows in the interior, no pixel is larger than 16 in the interior `interior-still`. This shift is less than the tolerances of tremors (0,02 and 0,05 cm).
- **No ghosts.** Clips compared frame-by-frame (all frames, 16×16 px blocks on the 480×240). Worst block of 0 | cache pair 1 — 1,2–1,6 from 255. The 0 | cache pair has 0 — 1,0–1,6, which is coding noise. A shadow in the same place would have given dozens.
-  `walk-candle` frame sheets with and without cache — `.bench/sheet-walk-candle-c0b.png`, `.bench/sheet-walk-candle-c1.png`.

## Test

`gothic-vsm-cache-test` (`Jivat/tests/vsm_cache_test.cpp`) without GPU and without game data. It includes `shader/virtual_shadow/vsm_cache.glsl` as C++ – the same logic that goes into shaders is tested:
- **Decision on the boundary:** it's cached, it's drawn whole, it's assembled over the copy, it's waiting, it's deleted. The label is "obsolete" – at the waiting edge through which the mobile.
- **Hysteresis size**, including rattles 2↔4.
- **Places:** all 2 048 places are different and lie in the lines of lamps, block is the square of pages. 4×4 they fill the cells, the small cells divide the cells.
- **Spheres and facets**, sphere imprint on pages, depth back in distance.
- **Permission of tremors** `VisualObjects::vsmDisplacement`.
- **Constant radius** flashing-light (`LightGroup::shadowRange`).

5 311 check-ups. The final Mac `mac-contract.sh … gothic-vob-layer-test gothic-taa-test gothic-vsm-cache-test` check is green 1 609, 10 550 and 5 311 inspections.

## Limitations

- **Spheres are rough.** The sphere is taken along the frame of the whole mesh: the tree is the whole crown, in man - the sphere `Animated` (≈2,3 m). The edge is collected on top of the copy, even if a small part of it has changed. Only the depth behind the most distant static blocker of the page is cut off.
- **Wind - movement every frame.** A tree in the wind in the zone of the lamp, each frame collects its face on top of the copy and is drawn into it. The man at the lamp, too.
- **Shift within tolerance not visible in shadow.** An object shifted less than 0,05 cm and a lamp less than 0,02 cm do not change the shadow until the shift accumulates. The difference with the frame without cache – up to 0,006 on average.
- **Texture animation** alpha test and wave of material vertices (`waveMaxAmplitude`) are not considered a change. In VSM, such materials are almost not drawn (water is not drawn).
- **Single-threaded distribution of seats.** New places are being distributed by one stream (`vsm_cache_alloc.comp`). In a stable frame, there are no seats, and the entire decision passage costs ≈0,03 ms. After downloading or jumping, the camera is dealt dozens of seats - one frame.
- **Without measurable benefit in the frame.** The frame on Mac with cache did not become faster than the noise: the passages of VSM pages and without cache cost ≈1,7–2,9 ms from the 40–60. Cash takes a part of them, and the main time is PCSS lamps and the rest of the frame.
- **Sunshine** each frame is drawn (the next step). The constant price of the 128 MB atlas on Mac has not gone: ≈0,9 ms for two passes.
- **Linux and Vulkan untested.** Check the lead.
