# Light of lamp through the boards of the harbor huts (10.11.2026)

Finding a step 2b-2 revision of tracing (["Next steps"](../2026-11-08-rt-revisit/step-2b.md#next-steps)): bags outside the cabin at night 1 lighted by a lamp that stands behind a boardwalk wall. Light raster lamps and their shadows (VSM: soft PCSS on PC, hard shadows on Mac with `-vsm 1`), GI samples have nothing to do with it.

## Summary

- **The reason is the near boundary of the lamp shadow used when reading a map.** The valve closer to `[INTERNAL] vsmLampNearCm` (30 cm) to the light `light.frag` did not consider a shadow - so its valve lamp does not obscure its light. But the cube face stores one depth per texel: the nearest flap. The thrown candle valve (the candlestick and what it stands on is closer to 30 cm) carried away from the map and everything behind it – here the wall of the hut in 31 cm from the flames. Light passed through the boards on the bags stained on the silhouette of this valve.
- **Change:** the valve is removed from the faces of the lamp when drawing them, not when reading. Parts of objects closer to 30 cm to light along the axis of the verge are cut off by the fifth cut-off plane in the VSM (`main.vert`) passageway, and the wall behind them remains in the map. The grid of the world is no one's fittings: it only has a near plane of projection (3 % radius), as before.  `light.frag` check is off.
- **Bags:** cell to the **1,27–1,28 → 1,04–1,05** (tracer standard two runs;  `gi_compare` metric, threshold 1,15), in linear light 1,46 → 1,06. Raster loses in this cage 0,00091 The exact leak that the performer found 2b-2 (0,00092).
- **Other lamp angles:** without a hero, the interiors and the cabin at night did not change (in the interiors - up to 9 from 255 in pixel units). In the harbor, all the changed cells became closer to the standard: the brightest - 1,97 → 1,59 and the brightest 2,43 → 1,85. There are no new "pimples" and "Peter-Pen". `vsm-clips` (16 frames: braziers, interiors, night harbor) coincide with `main`, except for a spot of light under the wall in the market during the day - it is missing.
- **You can see the player:** at the feet of the hero appeared his shadow on the wall and ceiling; at the foot of the harbour lights is the shadow of the lantern bottom. Both shadows are physically true. The shadow of the lantern at the standard is blurred more, the option without it is lower.
- **Acceptance:** the user took the view by frame pairs (2026-11-10) and left the threshold 30 cm together with the shadow of the bottom of the lamp.

## Reference and data

 `leak-lamp-night` perspective before its rise (`cam world 200 150 90`, version of `121c8510f^` in `gi-clips.bench`), 23:00, Ryzen, 2560×1440.

- **lamp.** The debugging of the lamps showed that the bags were not illuminated by the 1,  id 3132 candle in the next hut: (1930, 32, −4898), radius 400 cm, flame 6 cm. The corner of the pole next to the lamp illuminates 2667. It is legal: the tracer edge of the pole is also light - 0,00448 vs 0,00417 at raster.
- **Geometry** rays of physics from flame:
  - candlestick - in 2,7–8,5 cm under flame;
  - hut wall - plane with normal (0,89; 0; −0,46)  31 cm from flame;
  - rays to the bags rest on it through 64–146 cm.
- **Lights by bags** (linearly, bag-field):
  - raster: direct 0,00072, reflected 0,00145;
  - tracer: total 0,00148 with 0,00147 reflected, that is, direct light bulb there ≈0.
- **Amendment of numbers 2b-2.** In the spread out runs (`exp/lk-ptdir`), the tracer lost the direct light of the lamps entirely. The room on the right in the frame, which the lamp illuminates directly, there is 0,000005 vs. 0,18 at the raster, and in the full reference is 0,20. "0,00001 at the tracer" is zero decomposition, not measurement. The conclusion about the leak is kept on the full standard: its direct light in the bags is equal to ≈0.

## How other projects solve this

- **The near shadow boundary of the spotlight usually cuts the geometry when drawing a map.** This is how the near plane of the shadow of light in Unity works: it is not drawn closer to it in a map, and what remains behind it remains. The trap is the same as ours: the plane beyond the wall, which hangs a lamp, punches a hole in the wall.
- **Lamp rebar is most often turned off as a casting shadow** — flag-on-the-mix. The original does not have such a flag: the light Gothic (`zCVobLight`) does not know its meddling.
- **Throw away the flap when reading** it can only be done with a multi-layer map (deepness of the second layer). A single-layer card loses everything behind a discarded flap when reading. That's our leak.

## What our engine can do (by code)

- **Cube edges** draws a conventional pipeline of materials (`Shaders::materialPipeline`, `T_Vsm`, `main_*_v`):  `vsmApplyProjective` projection with near plane 0,03·R, cut-off `CullMode::Front`.
  - The map includes **lamp-line** surfaces. So it is seen in debugging color: the illuminated surface in the map is absent, its reverse side is stored. The illuminated surface is not compared to itself, but with its reverse side, so the "acne" has nowhere to take off.
  - The reverse side: the one-sided surface facing the lamp does not give a shadow at all. Example: floor of a hut without a lower side (section "Limitations").
- **Reading** (`omniGatherFace`) compares the texel to the plane of the receiver along its beam, with a `0.3 + 0.6/sz·d + шаг глубины` (1–2 cm at 1–2 m).
- **Excluded by numbers:**
  - displacement - wall in 31 cm from the flame, bags behind it are further than a meter from the flame, stock - 1–2 cm;
  - resolution of the face - the wall takes dozens of teksels;
  - pages: No page without page;
  - radius cutoff - bags inside 400 cm.

  The reason is one: the discarded near flap. In debugging, all pixels of bags with candlelight are "a damper closer to 30 cm" (yellow); there's no such thing after editing.

## Change

- `shader/materials/main.vert`, `processVertexVsm`. On the faces of lamps at the mesh of objects (`LVL_OBJECT`: objects, bodies, morphs) appeared the fifth cut-off plane `pos.z − scene.vsmLampNear/R`: part closer to the threshold to light on the axis of the face is not drawn. The World Grid (`main_lnd_v`) remains with four page planes and a near projection plane. The sun is not touched, and the plane is equal to the pages 1.
- `shader/scene.glsl`, `SceneGlobals`. Threshold - `scene.vsmLampNear` in general UBO. He puts `Renderer::draw` out of `[INTERNAL] vsmLampNearCm`; number and its meaning former: 30 cm on the axis of the boundary.
- `shader/lighting/light.frag`. Isa `omniGatherFace` check-out `occ ≥ vsmLampNear`from the lamps' push constant - field `vsmLampNear`. The hard Mac (`light_vsm_hard`) and the measurement option (`light_vsm_probe`) go through the same function.

Price - one plane of cut-off to the top of objects in the passage of the faces of lamps and one comparison less per sample.

## Verification

Runs — Ryzen, RTX 3080, 2560×1440. The slate is an edit against its base `b6b363372`; price `main` `93c6b0efb` (already with 2b-2) against the branch after it has been injected. Footage and scenarios — `/mnt/shared/gothic-ai/lamp-wall-leak/2026-11-10/`.

### Cells to tracer reference

Standard - personnel `gi-reference` performer 2b-2 camera-wise. Raster - `-rt 1 -gi 1`, footage without a hero (`view hide animated morph pfx`). Metric – `gi_compare`: 8×4 cells, middle columns excluded, brightness after tonmapper.

| Racource | the brightest cell: before → after | median | cell ±15 % |
|---|---|---|---|
| `leak-lamp-night` (bags) | **1,27 → 1,05** | 0,96 → 0,96 | 85 → 92 % |
| `harbour-night-1` | 1,97 → 1,59 | 0,99 → 0,99 | 67 → 67 % |
| `harbour-night-2` | 2,43 → 1,85 | 0,98 → 0,98 | 79 → 79 % |
| `interior-night-1` | 1,11 → 1,11 | 1,02 → 1,02 | 96 → 96 % |
| `interior-night-2` | 1,11 → 1,11 | 1,03 → 1,03 | 100 → 100 % |
| `hut-night-1` | 1,05 → 1,05 | 0,91 → 0,91 | 62 → 62 % |

- Only the harbour light cells changed: head (1,74 → 1,59, 1,97 → 1,55) and foot (1,65 → 1,36; 1,40 → 1,18).
- In `leak-lamp-night`, only the cells of the bags changed, the rest - less than the cells of the bags 2 %.

### Footage "up to | after"

How the player sees (`-rt 0`, TAA), Ryzen:

- [bags](1-sacks.jpg), larger and brighter ×4, next to the standard: [sheet](1-sacks-x4.jpg);
- [harbor, lantern](2-harbour-1.jpg); the base is large - before, after, the standard and the threshold of 50 cm: [sheet](2-lantern-foot.jpg); [harbor, second angle](6-harbour-2.jpg);
- [candle-light](3-interior-1.jpg), [second-point](4-interior-2.jpg);
- [cabin](5-hut-night-1.jpg);
- [day-time](7-market.jpg), from `vsm-clips`.

### What's changed in plain sight

- **The shadow of the hero from the candle at his feet** (`interior-night-1/2`). Before the feet in 30 cm from the flame washed from the map and himself, and the wall behind him. Now a body above 30 cm casts a shadow over the wings of the stuffed man, the wall and the ceiling. Without a hero, these shots match with `main`.
- **The shadow of the lantern's bottom at its foot** (harbor). The bottom and collar of the lantern stand in 30–50 cm under the flame. They used to be hidden by cage bars closer to 30 cm, now they are in the map.
  - The base of the standard is also darker than in the raster (1,65 → 1,36 cell), but without a clear hexagon. The tracer source is the cone 0,0375 rad, with 3 m it is a spot ≈22 cm, against the flame 6 cm at the raster. At the bottom in ~35 cm under the flame penumbral shadow at the ground ≈1,7 m against ≈0,45 m.
  - Physically, the bottom of the lamp does not let the light down.
  - Without this shadow, the 50 (threshold cm foot list, right panel). Then no shadows are cast and a person or table is closer to the 50 cm lamp; step-by-step 2? 30 selected for the man at the torch.
  - User decision (2026-11-10): shadow to leave, threshold 30 cm.
- **Market day** (`vsm-clips`, `market-day-a/b`, 0,19 % the)yellow spot of light under the stone wall at the counter is missing - the same leak.
- `vsm-clips`: harbour braziers, 1–4 interiors, night and day harbor coincide with `main` - pixel units differ (no more than 0,002 % of the frame); market.

### Mac

M1 Pro, Metal, post-injection `main`. `-vsm 1` (`JIVAT_VSM=1`)  Metal - hard shadows of lamps in one sample (`vsm: lamp shadows = hard`);  1280×720 window, footage 2560×1440. Same angles: [sheet](8-mac.jpg).
- Shaders of the faces with the fifth cut-off plane work on Metal, there are no errors in the journal.
- Bags are dark, the shadow of the hero from the candle in place, there are no "acne" on the walls and floor.
- At the foot of the lamp, the shadow of its bottom is sharp: hard shadows do not blur it.
- Pairs "up to | after" with hard shadows are filmed on Ryzen (`JIVAT_VSM_LAMP_SOFT=0`, same filter `omniGatherFace`): [bags](9-hard-sacks.jpg), [lamp](9-hard-harbour.jpg). Bags after editing are dark, as with soft shadows. The hexagonal shadow at the foot of the lantern with hard shadows was before editing, now it is wider.

### The price of the frame

`BENCH_HOST=ryzen PERF_WINDOW=2560x1440 PERF_REPEAT=2 scripts/perf.sh harbour-night interior`, `main` `93c6b0efb` against the `31f14efc7`, `-rt 0`, VSM branch with soft lamp shadows.

| Place | GPU mean, ms | GPU p95, ms | FPS | p95 frame, ms |
|---|---|---|---|---|
| night-harbour | 2,439 → 2,434 (repetition-spread 0,016) | 2,92 → 2,95 | 125,1 → 124,5 (noise) | 9,38 → 9,53 (CPU: `world_logic`, NPC) |
| interior | 3,373 → 3,331 | 4,34 → 4,27 | 125,7 → 125,6 (noise) | 9,31 → 9,24 (noise) |

The price has not increased: the frame rests on CPU, GPU the same, in the interior on 0,04 ms less. The `docs/performance.md` line is not.

Before the test, I had to update `~/gothic-ai/game-base.json` to Ryzen (`scripts/ryzen.sh setup`). Fresh `main` changed the format of importing the base, and `perf.sh` takes the base from this file without selection by format (`ryzen_game.py` without `--converter`), and the game booth did not start: "base importer format differs".

## Limitations

- **The threshold is considered on the axis of the boundary and only for objects.**
  - The wall object closer to the 30 cm lamp still lets its light through, as before. The grid wall of the world is not.
  - A person or table closer to the 30 cm flame does not cast shadows from it, as before.
- **The one-sided surface facing the lamp does not give shadows:** only the edges far from the lamp fall into the map. A floor without a lower side does not hold the lamp light above it. Leakage "under the" floor - a separate task: bilateral drawing of the faces of the lamps will require displacement "against acne".
- **Decomposed standard.** Debugging runs 2b-2 "only straight / only reflected" (`GI_SPLIT`) lose direct light of the tracer lamps. For lamps, compare by full standard.
- ** Mac VSM is turned off by default** (`-vsm 0`): the lamps are only with `-vsm 1`, without them the light of the lamps passes through any walls, as before the editing.

## Looking at it

Debugging build off-branch ( `lampdbg.patch` patch on storage):
- `JIVAT_VSM_LAMP_EXP=why` paints the lamp pixel because the "light has"passed: the central texel of its face against the receiver;
- `lampid` lamp-paint;
-  `lights` and `lampprobe <id>` test bench teams give a list of lamps and physics beams from flames.
