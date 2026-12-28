# Light of lamps through one-sided surfaces (10.11.2026)

Continuation of [slug-out](../2026-11-10-lamp-wall-leak/README.md), its section "Limitations". In the face of the cube, the lamps only got far from the lamp sides of the surfaces. The one-sided surface facing the lamp did not give a shadow, and the light passed through it.

The user took the view on the sheets "up to | after | standard" 2026-11-11.

## Summary

- **The reason is the orientation of the cube faces.** The edges are drawn with the same `CullMode::Front` cutoff as the frame and the sun. Camera view (`Camera::mkView`, `scale(-1,-1,-1)`) and sun view (`mkViewShadowVsm`: x, y = x×z, z) mirror, determinant −1. Scrolling faces (`vsmMapDirToFace`) - rearrangement of axes with determinant +1. Therefore, the cut-off of the frame and the sun leaves the side facing the eye or the sun, and the faces of the lamps - the opposite. It's not a plan.
- **Leak visible to player.** Circumvention 303 the lights of the city at night 6 foresights: with bilateral faces it gets noticeably darker 12 % of angles (y 125 cluster). About half of this blackout is a real leak, the tracer confirms. Examples: table under a candle, floor of the room behind the wall, wall in the niche of the window, floor under the house.
- **Change:**
  - the lamp faces keep both sides **grid**;
  - objects are still the far side;
  - the sun hasn't changed.

  The cut-off is transferred from the pipeline to the mesh shader (`main.vert`, `meshShader`): it cuts off the triangle itself - on the pages of the sun always, on the faces of lamps only at objects.
- **Reading of the bilateral map** (`light.frag`, `omniFace`): the surface and everything around it facing the light are now in the map, and the PCSS core, when the light is sliding, should not consider them as a damper.
- **Items on both sides are closing three times more leaks**, but they give false shadows to fireplaces, candles and nets. This is the next step; experimenter — `vsm sides 3`.
- **The tracer benchmark is blind to this leak:** his shadow rays cut off the backs. The reconciliation was with a standard, which has shadow rays bilateral (editing, not in the branch).
- **Price hasn't changed:** night harbor 2,47 → 2,44 ms GPU, interior 3,21 → 3,11 ms (noise; RTX 3080, 2560×1440). The frame rests on CPU.

## Goal and acceptance

- **Goal:** the light of the lamp does not pass through the surface, which the player sees solid: a floor without a bottom side, a wall in one layer, flooring.
- **Acceptance:**
  - pairs "up to | after" at the angles of lamps (`harbour-night-1/2`, `interior-night-1/2`, `hut-night-1`, `vsm-clips`) and on the places found bypass;
  - comparison;
  - no new "shoots" (self-shading);
  - price - `scripts/perf.sh harbour-night interior` by Ryzen, 2560×1440.

  View is taken by the user by personnel.

## How other projects solve this

- **Unity.** The shadow is drawn by default to the side facing the light: the plane does not cast a shadow if the light behind it.  `ShadowCastingMode.TwoSided` mode turns off cut-off when drawing shadow.
- **Unreal.** Mess flag "Shadow Two Sided" (`bCastShadowAsTwoSided`); the two-way material also casts shadows on both sides. On the forums – constant complaints about leakage through one-sided interfering.
- **Backsides in the map** ("second-depth", Wang & Molnar 1994) — pimple-play ". It requires closed-loop interference. NVIDIA (GDC 2008, soft shadows) notes: with a wide PCF core, such a map lets light through.
- **Bilateral map** keep the nearest surface. Against self-shading in it, you need to shift in slope or compare with the plane of the receiver (Isidoro 2006, receiver plane depth bias).

## What our engine can do (by code)

- **Reading is already compared to the plane of the receiver.** `omniGatherFace` compares each texel to the plane of the receiver along the beam of that texel. Normal plane - geometric, from derived positions. Its texel of the illuminated plane coincides with it to the quantum of depth.
- **The sun and lamps are drawn in the same passage.** One team draws a cluster into all pages; page - to the working group of the mix shader. Cut off the pipeline at the sun and lamps General.
- **Mash shader** (on the default PC, `-ms 1`) can cut off the triangle itself: `gl_CullPrimitiveEXT`. The sign of the homogeneous vertices determinant (x, y, w) is the orientation of the triangle during rasterization, and for the triangle cut by the plane w = 0. The upper path (Metal, `-ms 0`) cannot cut off a triangle.
- **Passage of visibility** (`vsm_visibility_pass.comp`) clusters on the cone of normals do not discard.
- **Tracer** (`rayQueryProceedShadow`, "CullBack due to vegetation") and the beam shadows of `-rt` lamps without VSM (`RayFlagsShadow`) cut off the back sides of triangles. The beam goes from the receiver to the lamp and meets the surface facing it from the back side - and passes through.  `gi-reference` is the same as the far side map.

## Options

| Variant | What's the lamp map | Sunshine | Risk |
|---|---|---|---|
| how | far-side | face-on | light through one-sided face to lamp |
| mirror-scan | near-side | face-on | leakage through one-sided back to the lamp; the wall closer to the near plane (0,03 radius: 12 cm at 400 cm) disappears entirely |
| cut-off off all the way through | both | both | changes the shadows of the sun, the raster of both sides and the sun |
| **slow shader: both at the lamps as the sun was** | both | face-on | the Quest (Mac) as it was |

Take the last one. Both sides of the world are equal, and both sides are (equal).

## How to find places

**Circumvention** — [`tools/census.py`](tools/census.py):
- 303 A cluster of Khorinis lamps lit as the engine does (`voblight.cpp`);
-  6 angles for each: 4 around at the height of the lamp and 2 at 3,3 m below, under the floor;
- each angle is shot twice in one frame: `vsm sides 1` (as it was) and `vsm sides 2`;
-  NPC and fire are hidden, light is frozen (`JIVAT_LIGHT_FREEZE=1`), without TAA and GI, 960×540;
- new `cam at` test bench team puts camera in a point of the world.

**Cut-off sign in the mesh shader** separately checked. In `vsm sides 1`, the mesh-path frames coincide to a pixel with the top-path frames where the pipeline itself cuts off (`JIVAT_MS=0`, a new sample variable `JIVAT_VSM`). Check: market and hut during the day, bags and interior at night - 0,000–0,001 % pixels with a difference greater than 2 from the 255. The sun hasn't changed.

**Outcome of the bypass** — [`tools/rank.py`](tools/rank.py):  8×8"blocks," darker than 6 from 255 and more 25 %. There were two sides to everything and one.

| Darker on both sides | angled 1818 |
|---|---|
| single-block | 1350 (74 %) |
| ≥30 block | 485 (27 %) |
| ≥100 blocks (≥1,2 % of frame) | 216 (12 %), at 125 cluster 303 |
| ≥1000 block | 13 (1 %) |

**Reconciliation with tracer** — [`tools/verify.py`](tools/verify.py), 79  40 darkest, 30 random from the middle, 10 lightest.  16×16 blocks. "Etalon dark" - the tracer has less than half the light of the previous frame (adjusted for its general level): the leak is real. "Etalon light" - more 0,8 from the previous one: the shadow is false.

| Variant | block-shaped | archetype | light-colored |
|---|---|---|---|
| both sides of everything, a standard with the cutting off of the back sides | 12 853 | 4 % | 79 % |
| both sides of the world, the standard of bilateral | 11 406 | 50 % | 26 % |
| **both sides are just on the grid of the world**, bilateral | 3 631 | 45 % | 16 %; single-angle 1 % |

- The first line showed that the cut-off standard is blind to leakage, not that dimming is false. Then the reconciliation went with bilateral shadow rays.
- Items on both sides close 5726 leakage blocks against 1645, but give false shadows on 2995 blocks:
  - fireplace shelves with candles (`NW_CITY_FIREPLACE_LARGE_02`, `FIRESMALL` lamp hangs over candle flame `NW_CITY_CANDLE_01`);
  - network (`NW_HARBOUR_FISHINGNET*`);
  - fire-floor.

  Debugging: The flap is halfway from the flame to the surface, not the surface itself. The mechanism is not fully dismantled.
- The only angle with a "light standard" at the grid of the world is the ground under the lantern on the rock (c002). There, the metric was fooled by moonlight; the image after the edit and the standard are both dark.

## False shadows of a two-way map and reading

With the second side in the map is the illuminated surface itself, and everything around it, facing the light. Reading was designed for a map of the far sides:

- The PCSS core at the surface under sliding light captures the texels beyond the horizon of its plane. They did not cross the plane, and they were compared to the depth of the receiver twice. The walls of the niche and frame closer to this became a damper: the window sill under the candle darkened, although there is nothing between the flame and it.
- The lower boundary of the depth of the receiver (half its depth) made the plane itself a flap where the Texel beam meets it closer.

For two-way card (`vsmLampSides` 2 and 3) – three edits:
- the depth of the receiver on the Texel beam is no greater than its own: the flap should be closer to the lamp than the receiver;
- no lower bound;
- the plane of the receiver is shifted to the lamp on 0,5 cm and the texel of the face - displacement by normal.

## Change

- **`shader/materials/main.vert`, `meshShader`.** Memory apexes (`vsmClip`: x, y, w), barrier, then each triangle has a homogeneous determinant sign. The positive is cut off (so `CullMode::Front` was cut off at the clockwise front at the Tempest):
  - on the pages of the sun, always;
  - on the edges of lamps - at objects and at `vsmLampSides` 1.
- **`common/graphics/shaders.cpp`, `materialPipeline`.** The `T_Vsm` pipeline on the path of the mesh shaders does not cut off. On the vertex path (Metal, `-ms 0`, particles) - `CullMode::Front`, as it was.
- **`shader/lighting/light.frag`, `omniFace`.** Reading the two-way map - above.
- **`scene.vsmLampSides`** in general, UBO puts `Renderer::draw`:
  - `1` — far side, as it was;
  - `2` — both sides of the grid of the (world by default);
  - `3` — both sides and objects for (experiments).

  Setting up — `[INTERNAL] vsmLampSides`; for test benchs above `JIVAT_VSM_LAMP_SIDES=1|2|3`, the test bench team — `vsm sides 1|2|3|0`. No mesh shaders, always `1`.

## Verification

Ryzen, RTX 3080, 2560×1440. Footage and scenarios — `/mnt/shared/gothic-ai/lamp-one-sided/2026-11-10/`.

### Against the standard

No Hero, No `-rt 1 -gi 1`, No Hero TAA; reference - tracer with bilateral shadow rays, 12 with accumulation.  `gi_compare` metric: 8×4 cells, middle columns excluded, brightness after tonmapper.

| Racource | median before | the brightest cage before the | cells outside ±15 % before |
|---|---|---|---|
| `harbour-night-1` | 1,00 → 1,01 | 1,46 → 1,47 | 6 → 6 |
| `harbour-night-2` | 1,04 → 1,05 | 1,35 → 1,36 | 7 → 7 |
| `hut-night-1` | 0,97 → 0,96 | 1,12 → 1,12 | 1 → 1 |
| `interior-night-2` | 0,99 → 1,00 | 1,37 → 1,38 | 3 → 3 |
| `leak-lamp-night` (bags) | 1,01 → 1,01 | 1,08 → 1,12 | 0 → 0 |
| candle-board (c046) | 1,01 → 1,00 | **9,01 → 1,84** | 8 → 4 |
| carpet-room (c221) | 0,98 → 0,96 | **14,15 → 1,48** | 8 → 5 |
| niche-window (c181) | 1,08 → 1,08 | 4,11 → 3,73 | 10 → 8 |
| floor (c070) | 1,08 → 1,08 | 3,51 → 2,09 | 4 → 4 |
| shop-floor (c074) | 1,01 → 1,00 | 1,71 → 1,36 | 4 → 3 |
| gatewall (c180) | 0,97 → 0,96 | 13,63 → 13,62 | 6 → 4 |

- Traceer on `interior-night-1` gave a black frame (the first in the run did not accumulate). The angle is compared in frames below.
- The five standard lamp angles have barely changed. Their lamps are standing at closed walls, there was no leak there.

### Footage "up to | after"

As the player sees (`-rt 0`, TAA), the right is the benchmark or difference:

- spot:
  - [candle-board](1-c046-h0.jpg);
  - [carpet-room](2-c221-l225.jpg);
  - [niche-window](3-c181-h270.jpg);
  - [floor](4-c070-h270.jpg);
  - [shop-floor](5-c074-h90.jpg);
  - [gatewall](6-c180-h90.jpg);
- lamp-point ×6:
  - [harbor 1](7-harbour-night-1.jpg), [harbor 2](8-harbour-night-2.jpg);
  - [interior 1](9-interior-night-1.jpg), [interior 2](10-interior-night-2.jpg);
  - [cabin](11-hut-night-1.jpg), [bags](12-leak-lamp-night.jpg).

The angles of the bypass are taken from the points near the lamp and are not always successful as a view: the camera is inside the wall or under the floor. Their goal is to show the leak.

Without TAA, less 0,4 % of pixels change in standard angles than 8 from 255, in interiors – about 1 %. In the interiors, these are light edges near objects next to a candle: the edge of the table, the foot of the candles, the contours of the stuffed person. Shifting the receiver plane slightly weakened the contact shadows of objects (section "Limitations").

### vsm-clips

1280×720, `JIVAT_VSM_LAMP_SIDES=1` silently, [sheet](13-vsm-clips.jpg).

- Harbour roast, hero's pass by the brazier, night and day harbor - unchanged (up to 0,006 % pixels more than on 8 from the 255).
-  2–4 — 0,5–0,9 % pixels, mostly lighter: edges near the fireplace and figures near the candle. It's the same weakening of contact shadows.
- Market during the day - 0,05 %: slightly darker near the walls, lights during the day.

### The price of the frame

`BENCH_HOST=ryzen PERF_WINDOW=2560x1440 PERF_REPEAT=2 scripts/perf.sh harbour-night interior`, `-rt 0`, VSM soft-shaded. Comparison - `main` `2f95a0c42` vs. branch, and branch with `JIVAT_VSM_LAMP_SIDES=1`: cut-off in a mesh shader without a second side.

| Place | GPU mean, MS: main → branch (→ one side) | GPU p95, ms | FPS | p95 frame, ms |
|---|---|---|---|---|
| night-harbour | 2,466 → 2,442 (2,527) | 2,84 → 2,81 (2,85) | 124,5 → 125,6 (122,7) | 9,46 → 9,41 (9,60) |
| interior | 3,212 → 3,109 (3,240) | 4,02 → 3,85 (4,04) | 127,3 → 123,9 (122,6) | 9,09 → 9,53 (9,49) |

- The difference is within the noise of the run. Interior angles between runs diverge on 0,1–0,2 ms GPU in both directions.
- The second side of the facets and cut-off in the mesh shader (total memory and barrier to the VSM medlet) prices did not add.
- The frame rests on CPU: GPU spends 2,4–3,2 ms from 8.

The `docs/performance.md` line is not. Runs – `perf-stand/runs/perf-20261110T204307Z-59956` (`main`), `…205300Z-73311` (branch), `…212133Z-44459` (one side) to storage `gq`.

## Limitations

- **Objects store the far side.** Leakage through a one-way mess of the object facing the lamp remained: in reconciliation it is three times more area than the grid of the world. Both sides of objects (`vsm sides 3`) give false shadows to fireplaces, candles and nets; the mechanism is not disassembled - the next step. **2026-11-11:** the shadows were real, the standard was wrong; objects on both sides are by default ([analysis](../2026-11-11-lamp-objects-two-sided/README.md)).
- **Mac.** Without the Mush Shaders (Metal) of the Lamp Faces – As it was, `vsmLampSides` is always there 1. VSM on Mac by default turned off.
- **Contact shadows.** Shifting the plane of the receiver to the lamp (0,5 cm and texel) slightly weakens the contact shadows of objects at the lamp itself: a bright edge at the foot of the candle, at the edge of the table.
- **Reference.** The `gi-reference` tracer and `-rt` radial shadows pass the light of the lamps through a one-sided surface facing the lamp. For such places, it is impossible to compare with it without bilateral shadow rays. Making them silent is a separate question: in the code, cutting off is justified by vegetation.

## Looking at it

- Debugging coloring "that shades the pixel": the proportion of overlapped teksels; flap-to-plane middle-light. Patch off-branch - to the storage, along with editing the tracer for bilateral shadow rays.
- Nearest objects to the lamp - by `vobs.json` base (`worlds/NEWWORLD`).
