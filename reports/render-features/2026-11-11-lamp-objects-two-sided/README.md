# Objects on both sides in the face of lamps (11.11.2026)

Continuation of [light bulbs through one-sided surfaces](../2026-11-10-lamp-one-sided/README.md), its section "Limitations". There, the faces of the lamp cube began to store both sides of the grid of the world, and objects were left with the far side: with both sides they gave shadows to fireplaces, candles and networks, which were not the standard tracer. Here's a look at where these shadows come from.

The user took the view on the sheets "up to | after | standard" 2026-11-11.

## Summary

- **There are almost no false shadows - the standard was wrong.** Shadows of objects with two sides are real.  10.11 's circumvention saw them as false for two reasons:
  - the standard considered the full path of light, and reflected light flooded places where the direct light of the lamp does not reach;
  - in triangles with alpha test (network), the standard missed the back sides even with training bilateral shadow rays.

  The standard "direct light only" with bilateral beams, and the alpha test too, confirms 91 % of darkened blocks in objects. Light it leaves 1,5 %, without two angles from under the floor (there is a standard black, and the ratio is noise) — 0,6 %. The grid of the world — 0,3 %.
- **"The valve on 50–90 % of" the way from debugging paint is a real geometry.** The bypass cameras were placed at a fixed offset from the lamp, and in two places out of three were where the player does not happen:
  - fireplace shelves (c049, c051): The camera stands behind the fireplace. The fireplace mix has no back wall and the camera sees the shelf under the hood. The lamp above the candle sees there the side face of the hood facing it. There was no such boundary in the far side map, and the light passed inside the hood;
  - fireplace floor (c218): a camera in 2 cm above the carpet, the near plane cuts the carpet, and the frame shows the floor below it. Carpet - a one-way bag without a bottom; he only covered the fire with two sides. Already from the camera in 10 cm above the carpet on it nothing changes;
  - networks (c232, c183): single-layer sheets with alpha test. With two sides, wall after network gets the pattern of its shadow, as a reference; before the light of the hearth passed through the net.
- **Edit: Items on both sides are by default** (`[INTERNAL] vsmLampSides` = `3`). The cut-off and reading code did not change: everything was done #1186.
- **You can see the player:** shadow of a fireplace on a carpet at the hearth, shadow of a pillar on a illuminated wall, floor by a candle, pattern of net on the wall behind it. Standard lamp angles are almost unchanged: up to 0,6 % pixels.
- **Cost:** night harbor - no matter, the interior - about +0,07 ms GPU (RTX 3080, 2560×1440); frame CPU.

## Goal and acceptance

- **Goal:** the light of the lamp does not pass through the object that the player sees solid: carpet, fireplace hood, cloth, net. No false shadows added.
- **Acceptance:**
  - the mechanism of shadows that 10.11 thought were false is explained in each location;
  - the share of "standard light" among the blocks that darken from objects, at the level of the grid of the world;
  - pairs "up to | after" with the reference: standard lamp angles and bypass locations;
  - price - `scripts/perf.sh harbour-night interior` by Ryzen, 2560×1440.

  View is taken by the user by personnel.

## How other projects solve this

The same as [parsing 10.11](../2026-11-10-lamp-one-sided/README.md#how-other-projects-solve-this): Unity and Unreal have shadows on both sides, the flag of the mesh (`ShadowCastingMode.TwoSided`, `bCastShadowAsTwoSided`); bilateral map requires comparison with the plane of the receiver against self-shading. The new one here is about the standard:

- **Tracer as a standard of shadow compared by direct light.** The full path of light (reflections, sky) illuminates the shadow: comparing the shadow with the frame, where there is reflected light, confuses "the lamp does not" reach "with the light came reflected". Offline renders for this and display direct light in a separate passage.
- **Alpha test in the rays - a separate path.** Triangles with alpha test are not marked opaque, their candidates are disassembled by their cycle (`rayQueryProceedEXT` with manual confirmation). Such a cycle can cut off the side itself, past the beam flags, and with bilateral experience it is easy to forget.

## What the engine and the standard can (do by code)

- **Lamp edges.** Cutting off triangles VSM makes a mesh shader (`main.vert`, `meshShader`s #1186): in objects (`LVL_OBJECT`), the side was defined by the same sign of the determinant as in the grid of the world, only when `vsmLampSides` ≥ 3. Reading a two-way card (`light.frag`, `omniFace`) General.
- **Rebar.** Parts of objects closer to 30 cm to the lamp along the axis of the face are cut off (`vsmLampNearCm`, [analysis](../2026-11-10-lamp-wall-leak/README.md)). It's not changing on both sides.
- **Reference** — `pathtrace.frag`:
  - five bounces, direct light bulbs on each (`sampleLocalLight`): the frame has reflected light;
  - the shadow beam cuts off the back sides (`rayQueryProceedShadow`, "CullBack due to vegetation");  10.11 's training patch removed this flag;
  - triangles with alpha test go through `rayQueryProceedAlphaTest` (`rt_common.glsl`), and it passes their back sides (`rayQueryGetIntersectionFrontFaceEXT`) at any beam flags;
  - the shadow beam is cut off beyond 3,75 % of the radius of the lamp to it and deflects within ≈2° (`randomizeRay`, 0,0375) - an analogue of the valve and the size of the flame;
  - the first frame of the tracer in the run goes black: in front of him you need warming up.
- **The benchmark scene** — grid of the world and static objects (`RtScene::Landscape`, `Static`); motile objects, NPC and particles are not included in it.

## How did you find

Debugging assembly on Ryzen (patch on storage, not included in the branch), one bypass site at a time:

1. **One lamp.** Light only lamps from the list by its position: which lamp gives shadow.
2. **Single sample** instead of PCSS: shadow on the beam to the point itself or from the neighbors of the nucleus.
3. **Coloring of the teksels** search and central sampling: the flap inside the cone from point to flame (real), outside (neighbor of the core), above the horizon of the plane of the receiver.
4. **View of "the lamp with the eyes":** the camera at the lamp point looks at the dark dot. If there is another surface in the center of the frame, the lamp does not see the point.
5. **Height of receiver** above the carpet plane and a series of camera heights.
6. **A reference without reflected light:** one bounce, bilateral shadow rays, alpha test, too.

What each step showed:

| Place | lamp | Single sample | View of the lamp | Outcome |
|---|---|---|---|---|
| c049, c051 — fire-shelf | above the candle (`FIRESMALL`, daughter light of the candle) | the shadow remains, the flap inside the cone | center-wall hood | fireplace; the shelf under the hood is closed from the lamp by its side face |
| c218 — "fire-floor" | fire of the hearth in 47 cm above the floor | shadow | lamp sees carpet | in the frame floor under the carpet (dot below the top of the carpet); from the camera in 10 cm above the carpet and above the shadow |
| c232, c183 — network | fire, oil lamp | squirt-like | lamp sees net | wall by network and far layers of network in the shadow of the network; the standard for bilateral alpha testing agrees |

The 10.11 debugging color ("flip on 50–90 % of the way") showed the same surfaces: the hood face, the carpet above the floor, the near layer of the network.

## Reconciliation to the standard

The same 79 circumvention angles as 10.11: 40 darkest, 30 random, 10 lightest. 960×540, without TAA and GI, light is frozen. Standard – a tracer with one bounce (direct light), bilateral shadow rays and a bilateral alpha test. Metrica-- [`tools/verify.py`](tools/verify.py)how 10.11with the choice of the basic option: blocks 16×16, "darker" - on 6 from 255 on 25 %; "dark standard" - less than half of the former light adjusted for the general "level, light standard" - more 0,8.

| Option against | block-shaped | archetype | light-colored |
|---|---|---|---|
| `2` (world grid) versus `1` (far sides) | 3592 | 94 % | 0,3 % (10) |
| `3` (and objects) against `1` | 11 567 | 92 % | 1,2 % (135) |
| **`3`  `2` - only objects** | 8258 | 91 % | 1,5 % (125) |
|  `3` vs. `1`, 10.11 (full path of light, alpha one-way test) | 11 406 | 50 % | 26 % |

- 73 from 125 "light" blocks – two angles from under the floor (c034-h90, c295-h90): the standard is almost black, adjusted for k = 0,01, and the ratio is noise. Without them, the 52 block, 0,6 %.
- The rest are scattered in angles, no more than 17 per angle: the far layers of the c183 network, the edges of the penumbra.
- Lighter with objects on both sides - 69 blocks, of which 20 standard is dark: the edge of the c035 table and the network c232. These are blocks on the boundary of light and shadow: at the edge of the table, the standard without reflected light gives a black front face, and the middle block is lower than the one below it.
- Fireplace shelves (c049, c051) and floor under the carpet (c218), which gave 10.11 the most "false" blocks, now "standard dark" entirely.

## Footage

Ryzen, RTX 3080, 1280×720, light is frozen (`JIVAT_LIGHT_FREEZE=1`: the lamps flicker and without freezing the two pictures diverge by ±5 % throughout the frame).  [`tools/pairs.py`](tools/pairs.py): `player` - as the player sees (TAA, hero and flame); `ref` — without hero and flame, `-rt 1 -gi 1`, without TAA, and tracer with bilateral shadow rays, alpha test too, 12 with accumulation (full path of light: in the frame of the variant there is also a tracer of the GI).

- [Discussion of bypassing sites](1-why.jpg): shelf by fireplace, floor under carpet, net - "before", "after", standard in direct light and view from the lamp or height of the receiver.
- [Lamp angles](2-lamp-views.jpg) `gi-reference`: "before, "after,"difference ×6, standard.
- [Roundabouts](3-spots.jpg), as the player sees: carpet at the hearth and the shadow of a shoal, a pole on a illuminated wall, a floor by a candle, a board by a fireplace, a net on the wall, a canopy of the bed.

**The lights' angles hardly change.** Pixels that changed more than 8 from 255, without TAA and hero:

| Racource | pixelation | darkened | lighter |
|---|---|---|---|
| `harbour-night-1` | 0,01 % | 0,01 % | 0 |
| `harbour-night-2` | 0,24 % | 0,21 % | 0,02 % |
| `hut-night-1` | 0,09 % | 0,09 % | 0 |
| `interior-night-1` | 0,61 % | 0,43 % | 0,19 % |
| `interior-night-2` | 0,58 % | 0,43 % | 0,15 % |
| `leak-lamp-night` | 0 | 0 | 0 |

In the interiors, these are the shadows of stuffed objects on the table by the candle. With TAA, the proportion is higher (1,1–1,5 %): this is the noise of TAA shaking at the edges.

**Against the reflecting light standard** ( `gi_compare` metric: 8×4 cells, middle columns excluded):

| Racource | median before | the brightest cage before the | cells outside ±15 % before |
|---|---|---|---|
| `harbour-night-1` | 1,00 → 1,00 | 1,46 → 1,46 | 6 → 6 |
| `harbour-night-2` | 1,05 → 1,05 | 1,35 → 1,35 | 7 → 7 |
| `hut-night-1` | 0,95 → 0,95 | 1,08 → 1,08 | 2 → 2 |
| `interior-night-1` | 0,99 → 1,00 | 1,05 → 1,05 | 0 → 0 |
| `interior-night-2` | 1,00 → 1,00 | 1,37 → 1,36 | 3 → 2 |
| `leak-lamp-night` (bags) | 1,01 → 1,01 | 1,12 → 1,12 | 0 → 0 |
| c049 — fire-shelf | 1,11 → 1,07 | **7,67 → 2,57** | 10 → 8 |
| c058 — table-cloth | 0,96 → 0,94 | 2,32 → 1,13 | 7 → 2 |
| c163 — pillar | 1,01 → 1,01 | 3,22 → 1,93 | 5 → 3 |
| c166 — bed-canopy | 1,16 → 1,01 | 2,84 → 2,03 | 12 → 7 |
| c183 — network | 1,09 → 0,98 | 1,68 → 1,12 | 8 → 0 |
| c207 — candle-floor | 0,95 → 0,95 | 3,26 → 1,09 | 4 → 1 |
| c232 — wall-net | 1,20 → 1,01 | 1,74 → 1,55 | 14 → 2 |
| c233 — hearth-carpet | 1,12 → 1,06 | 1,95 → 1,52 | 8 → 4 |
| c269 — fireboard | 1,03 → 0,99 | **8,82 → 1,10** | 11 → 3 |

Total within ±15 % — 72 % of cells before and 86 % after (341 cell). The places of the round are taken from the points at the lamp: the camera is behind the fireplace or above the floor, and the hero is on the table (`goto` puts him in the point of the lamp). Their goal is to show the leak, not the view.

## The price of the frame

`BENCH_HOST=ryzen PERF_WINDOW=2560x1440 PERF_REPEAT=2 scripts/perf.sh harbour-night interior`, RTX 3080, `-rt 0`, VSM soft-shaded. One branch assembly (`aac565658`, prior to infusion of `main` with #1186; engine code the same), run in a row: default (`3`), with `PERF_ENV='JIVAT_VSM_LAMP_SIDES=2'` (far side items like 10.11), again default.

| Place | GPU mean, ms: 3 → 2 → 3 | GPU p95, ms | FPS | p95 frame, ms |
|---|---|---|---|---|
| night-harbour | 2,467 → 2,512 → 2,497 | 2,81 → 2,90 → 2,83 | 124,9 → 123,0 → 123,6 | 9,43 → 9,69 → 9,49 |
| interior | 3,188 → 3,127 → 3,200 | 3,99 → 3,87 → 3,97 | 125,9 → 124,0 → 124,4 | 9,18 → 9,36 → 9,28 |

- The harbor, no matter.
- Interior - around +0,07 ms GPU with items on both sides, both times. This is less than the spread between runs 10.11 (0,1–0,2 ms), but it looks like the real price: in the verge of lamps at candles fall and the near sides of furniture.
- The frame rests on CPU: GPU spends 2,5–3,2 ms from 8. The `docs/performance.md` line is not.

Runs – `perf-stand/runs/perf-20261111T083301Z-11197`, `…084656Z-38783`, `…090103Z-11196` on storage `gq`.

## Limitations

- **Mac.** Without mesh shaders (Metal), the lamp faces only store the far sides as before 2026-11-10; VSM on Mac by default turned off.
- **Rebar.** Parts of objects closer to 30 cm to the lamp on the axis of the face are still cut off (`vsmLampNearCm`); the two sides of it don't change.
- **Contact shadows.** Shift of the receiver plane to the lamp (0,5 cm and texel #1186) loosens the contact shadows of the lamp itself; with objects on both sides, that hasn't changed.
- **Default reference** (`gi-reference.bench`) it still cuts off the back sides in shadow rays, and in the alpha test it always does. For lamp shadows, compare to direct light and double-sided beams (pattern to storage). Making it by omission is a separate question: cutting off the code is justified by vegetation.

## Data and how to repeat

- Storage: `/mnt/shared/gothic-ai/lamp-objects-two-sided/2026-11-11/` - debugging patches (`study-full.patch`: lamp, single sample, coloring, height; `pt-twosided-direct.patch` and `pt-twosided-full.patch`: reference), scenarios and frames of runs.
- Reconciliation: Scenario from bypass angles (`census.py` 10.11), `vsm sides 1 2 3` variants, then tracer; `JIVAT_RT=1 JIVAT_TAA=0 JIVAT_GI=0 JIVAT_LIGHT_FREEZE=1 TEMPEST_WINDOW_SIZE=960x540`,  `pt-twosided-direct.patch` patch only for run time. Then `uv run tools/verify.py RUN OUT 2 3`.
- Couples — [`tools/pairs.py`](tools/pairs.py) `player|ref`;  `ref` – `pt-twosided-full.patch` patch for run time, `JIVAT_RT=1 JIVAT_GI=1 JIVAT_TAA=0 JIVAT_LIGHT_FREEZE=1 TEMPEST_WINDOW_SIZE=1280x720`.
