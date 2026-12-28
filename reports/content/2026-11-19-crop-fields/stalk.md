# Rye with stems: plan

 2026-11-20 user decision: Rye is made geometry through the grass ("system Colos geometry", [top-view](top.md)). Row cards from the rye strips are leaving.

## Goal

From any angle, the rye strip is a pile of individual stems with ears, as on three concepts of the view from above (`onar-top-{near,high,plan}-1`): each spike is visible close to you, then they merge into velvet without rows and grids. A man's height is as good as a step A. The wind is visible in the tilt and light, as in a meadow.

Standard with numbers (rie to harvest): stem 110–150 cm, thickness 3–5 mm; coloss 8–12 cm, width 1–1,5 cm with the bones; ripe spikes on 30–70° from vertical; 300–500 ear-piece². Leaves to harvest dry and rare.

## What's in the engine

Grass system ([note](../../engine/2026-11-14-grass-system/README.md)): grass grass - a band of up to four links from 16 bytes, a ring of 48–64 m, full density up to 10 m, then the share of grass `10/d`, each wider in size `d/10`. Color - from the ground under the root, wind and low tide gusts common with foliage.

What the rye is missing:

| Gap | Current | Need to |
|---|---|---|
| Where it grows | only the land of the landscape with record `grass` | rye stripes: this is part of the `ACKER` field triangles, the rest is stubble and arable land |
| Height | up to 63 (byte quarter-cm) | up to 160 cm |
| Form | tapered strip | thin stem with a drooping ear at the top |
| View from above | the width of the strip is horizontal: the vertical stem on top is a point | cross-eye stem-axis; the spike is tilted and seen from above long |
| Colour | ground under the root × tone of the tip | stem straw, spike gold |
| Away | grassland takes a distant view of grass | the land of the band behind the ring should remain a rye, not a land |

## Approach

1. **Grass patches.** The set puts the `worlds/<МИР>/grass.d/<имя>.json` file: triangles in world coordinates and the name of the `materials.json` record with the field `grass`. The grass field reads files when creating, spreads triangles in bunks and adds a chank to the summary when he comes. The collector of fields writes there the land of stripes of rye - the same grid that his land stripes; where reap, at places of work and in the bald spots there are no triangles.
2. **The species of "grass".** Record field `"kind": "ear"`: up to 160 cm (in by step ¾)cm flat-growth without bundles and screeds in bundles, small inclination. In the shader - its fractions of the length of the links: stem to 0,8 length, colossus 0,8–1 with a forward slope; stem and spike widths are different; the axis of width, across the view around the axis of the link. Away (1–2 link) - wedge, wide from above.
3. **Color and far view - contents.** The land of the rye strip gets its "rie from above" texture: a dark golden pile. The grass takes color from it, like a meadow from a painted grass, so the tone spots set the texture. Close through the stems it is also visible - it is read by the depth of the stem. Behind the blade ring, the stripe remains gold without the shader of the earth.
4. **The assembler.** Mode "stems": rows-cards and bundles of edges from the rye strips are not put; weeds, rollers, sheaves, stubble and arable land remain.

What the first step does not: shadows from stems on stubble, slack spots, traces in rye, ebbing gust on the far ground strips. A colossus is a narrow stripe without bones.

## Steps

| Step | What | Ready when |
|---|---|---|
| S1 |  1–4 points on Onara's experimental lane | pairs "concept \| game" with 3, 10 and 35 m, clip of a gust from above, wall with a person's height next to step A; look received |
| S2 | One round of corrections on comments; spots and tone | received |
| S3 | All fields of rye, price | one common measurement after merger: `Grass` passage on solid field against meadow (≤1,38 ms) |

## Admission C1

- The `crop-onar-top` booth cameras are rearranged to the rye `near` 3 m `high` 10 m, `plan` 35 m; plus a frame of a man's height along the wall.
- Shooting: one run of the test bench on Ryzen (about 6 minutes of the window) and one run of the clip of the gust (about 4 minutes). Control - Step A footage from `onar-top-1`, not re-removed.
- The net and the "tile" are not on any of the three frames;  35 m is a continuous strip.
- Code: `gothic-grass-test` passes, it is cases of patch and type "colossus"; the meadow without patches gives the same blades of grass as before the editing.

## What happened on S1 (2026-11-20)

Engine code - [#1660](https://github.com/kaifaty/GothicAI/pull/1660): patches of the earth `grass.d` and the type of blade of "grass colosse"; how it works now — [grass-plant](../../engine/2026-11-14-grass-system/README.md). Set - `crop-field-11` (two Onar fields, rye stems on 679 and 935 m²). Outside git: `.bench-out/crop-onar-top-3/` (`pair-near|high|plan.jpg` "- | Concept Game", `eye.png`, `gust-high.mp4`).

Probe runs: three instead of one, each about a minute of play.
1. No stems: the record of the earth carried `antitile` along with `grass`, and such a record is discarded by the engine. The collector no longer writes `antitile` in the record "rie from above".
2. There are stems. With human growth, a wall of rye. On top of the ears hung in all directions ("hedgehog"), were a fifth of the stem long and too yellow and flat against the concept.
3. After my editing of the view: the side of the slope is common at the place (noise of spots 15 m) with a spread at the stem; spike - upper 14 % stem; the tone is darker and grows from the root as t^1,6So the stem is read in depth. This run is shown.

What is seen in the footage of the 3 run against the concept:
- from above with 3 and 10 m rye is read combed in one direction, there are no grids and "tile";  35 m strip is solid;
- the rye is lighter and yellower than the concept, the concept has bronze with a dark depth between the ears;
- stem less than the concept: near under the ears visible land strip;
- A spike is a smooth strip without grains and bones; there's no stem shadows on the stubble; stripe-line.

View: user, 2026-11-20 - "stems look much better". Circle of edits C2 - below.

## Cost (2026-11-20)

`PERF_ENV='JIVAT_GPU_PASSES=1' scripts/perf-content.sh crop-field-10 crop-field-11 crops-onar`:  [`perf-crops-onar.bench`](../../../scripts/bench/perf-crops-onar.bench) script, four types of Onar field, noon, 8 with appearance, order A B B A with one application on assembly `main` `2ee2a9352`. A - `crop-field-10`, rye with cards (step A); B — `crop-field-11`, same arrangement, rye stalks. Ryzen, Vulkan, 1728×1117. Report: `.bench/perf-content-20261120T113006Z-63588/`, in storage `/mnt/shared/gothic-ai/perf-content-worktrees/runs/perf-content-20261120T113006Z-63588/`.

Time of video card in aisles, average of two repetitions, MS:

| Type | `Grass`: card | `Grass`: stem | `GBuffer`: card | `GBuffer`: stem | All aisles: cards | All aisles: stems |
|---|---:|---:|---:|---:|---:|---:|
| 1: south end, with the height of a man along the stripes | 0,02 | 0,07 | 0,71 | 0,58 | 4,07 | 3,91 |
| 2: with 15 m above the western edge | 0,02 | 0,09 | 1,13 | 0,68 | 4,67 | 3,96 |
| 3: rye | 0,06 | 0,19 | 0,88 | 0,61 | 4,88 | 4,39 |
| 4: from the top east edge, the whole field in the frame | 0,01 | 0,50 | 0,89 | 0,52 | 4,91 | 4,59 |
| four | 0,03 | 0,20 | 0,91 | 0,60 | 4,64 | 4,21 |

The entire frame (frame interval, p50): 7,78 → 7,84 ms (+0,8 %), p95 9,08 → 9,22 ms (+1,5 %);  p50 spread between 0,06 ms repeats on both sides, test bench verdict - "in noise". By types p50: +0,01, +0,11, +0,06, +0,14 ms. Triangles on frame 1,56 → 1,62 million, drawing calls 125,8 → 161,2.

What does it mean:
-  `Grass` pass on the rye field - from 0,07 to 0,50 ms, on average 0,20 ms  2,7 times below the limit of the 1,38 ms meadow on the most expensive form;
- stems are cheaper than cards for a graphics card: the cards went through `GBuffer` and shadows, and without them the amount of passes per 0,16–0,71 ms is less on each type, on average, on 0,42 ms;
- the frame interval did not decrease, but within the noise grew: on these types, the frame is not limited to the sum of the video card passes (4,2 ms vs. 7,8 ms of the frame). Why, I didn't know; +35 calls to the frame - a possible reason, it is not checked.

Not slim and unpacked:
- the most expensive view is the far (0,50 ms from the edge of the field), and not the view from the inside of rye; reason not cleared;
- script cameras were placed under the cards; the view from above is close (3–10 m above the face) does not enter the measurement;
- rye stands on two fields of Onar (679 and 935 m²); onara, Sekob and Akil are not set - this is step C3;
- world-loading and memory.


## Circle of edits C2 (2026-11-20)

According to the user ("Circle of edits C2"). During the circle, the user added: the view from above is already good enough, and the concept from above "is somewhat strange". So the concept from above is no longer the standard; the circle was compared to the frames of step C1.

Set — `crop-field-13`. The `near`, `high`, `plan`, `eye` cameras and `crop-onar-top` booth clip are rearranged the former stood above the boulder in the middle of the strip, the new - above the place where the strip is intact at 6 m around (59060 2150 −9300). Footage off git: `.bench-out/crop-onar-top-6/`.

There are three runs, each about a minute of play:
1. Tone to bronze concept the ground (under the horn is darker, the spike is darker, the depth is darker t^2, colossus 2 cm), density 2, gently spots, band of edge 50 cm. Ryzen was busy, the run went to Mac (Metal): the stems are drawn there.
2. Same for Ryzen comparison on one machine. Conclusion on both: bronze is read from a height with brown earth and red fur, a wide spike in the distance is crumbling with flakes, and the edge, twice below standing, removed the wall of rye from the height of a person. Worse than step C1.
3. The tone, depth and width of the spike are returned to step C1; lesser. This run is shown.

What's left of the circle:
- density 640 stem m² instead 480Near the top, the ground under the ears is almost invisible;
- stains: stops to 46° in the direction of the place, with 10 m reads a darker curl;
- edge of the strip: stems are less frequent, lean outward, some stand behind the edge - there is no smooth cut; the wall of human growth remains.

Not made: a spike is a smooth strip without grains and bones; there's no stem shadows on the stubble. The price after the circle was not removed: the density increased by a third, the passage of `Grass` should grow about the same estimate, (did not freeze).

## Step C3:all fields (2026-11-20)

View after circle C2 user accepted ("Accepted, put all fields").

 `crop-field-15`, outside git (`~/.local/share/gothic-ai/content-staging/`), assembled by one team:

`crop_field_set.py crop-field-15 --field '578.1,-75.3;639.3,-76.4;106,-139;115.5,-116;607,-155;641,-149;509,-227;327,69;289,85' --stand stalks`

| Plot | Field, m² | Rye with stems, m² | Stripes |
|---|---:|---:|---|
| Onar, north, west | 2 954 | 679 | 9 |
| Onar, north, east | 3 130 | 935 | 8 |
| Lobart, the precinct is important 1 | 712 | 151 | 3 |
| Lobart, the precinct is important 2 | 497 | 47 | 4 |
| Onar, south, west | 2 893 | 768 | 8 |
| Onar, south, east | 2 393 | 756 | 8 |
| Sekob | 732 | 86 | 5 |
| Akil, top | 335 | 46 | 3 |
| Akil, lower | 518 | 50 | 3 |
| everything | 14 162 | 3 518 | |

The North Field of Onara is the first in the set: its arrangement is the same as in the accepted `crop-field-13`. The South Onara field was two areas, like the North. Repa Lobart (424 m²) untouched it's not rye. In the set 12,7 thousand added items wounds, (sheaves, mustards, weeds, land stripes).

Footage – one run of [`crop-fields-stalks.bench`](../../../scripts/bench/crop-fields-stalks.bench) test bench on Ryzen: each new site with 9 m above the band of rye and with human height; outside git, `.bench-out/crop-fields-stalks-1/` (`sheet-high.jpg`, `sheet-eye.jpg`). In all seven areas, rye test benchs stems in its stripes, the edge is uneven. The camera with the growth of a person near the eastern section of the southern field of Onar stood in the bush: the frame is worthless, this is a mistake of the camera script.

### Price after lap C2

`PERF_ENV='JIVAT_GPU_PASSES=1' scripts/perf-content.sh crop-field-11 crop-field-15 crops-onar`: the same four views of the north field of Onar, order A B B A one application on the assembly `main` `b41075773` (plus the new shooting script, the code does not change). A — `crop-field-11` (Stems of step C1, 480 on m² stripless), B — `crop-field-15`. Report: `.bench/perf-content-20261120T180313Z-10171/`, in storage `/mnt/shared/gothic-ai/perf-content-worktrees/runs/perf-content-20261120T180313Z-10171/`.

| Type | `Grass` S1Ms | `Grass` S3Ms | All passes C1Ms | All passes C3Ms |
|---|---:|---:|---:|---:|
| 1: south end, with the height of man | 0,07 | 0,08 | 4,00 | 4,02 |
| 2: with 15 m above the western edge | 0,10 | 0,11 | 4,07 | 4,15 |
| 3: rye | 0,19 | 0,22 | 4,56 | 4,59 |
| 4: field-far | 0,55 | 0,65 | 4,73 | 4,92 |
| four | 0,22 | 0,26 | 4,34 | 4,42 |

Full frame: p50 7,99 → 7,94 ms (−0,6 %), p95 9,53 → 9,20 ms;  p50 spread between 0,06 and 0,09 ms repeats - in noise. The `Grass` pass grew by 17 % at a density of a third higher and remains below the 1,38 ms meadow limit by 2,1 times on the most expensive view. The same number of drawing calls (161,2), triangles 1,62 → 1,72 million.

The first attempt at this measurement was stopped by the test bench: the B side gave the 21 frame per 21 immediately after the start ("no higher than 2 frames per second two intervals in a row"). The same command repeated the entire B replay without delay; the same set of photos was also taken. Reason for first stop not cleared; world loading with 12,7 thousand additives was not separately measured.

Not done: the set is not included in the game’s work content – it is a separate user decision; the southern field of Onara, Lobart, Sekob and Akil did not measure at price (fields less than or equal to the northern field of Onara); the new field view was not accepted by the user.

## Incorporation into working content (2026-11-20)

According to the user ("Yes, turn on"). Work Content – `working-35`: `working-34` and Parts `crop-fields-1`.

- `crop-field-N` — copy of working content with crops on top, and `compose` folds parts without shared files. Therefore `crop-field-15` cut-out `crop-fields-1`:records `materials.json` and `meshes.json`, which are not in `working-34`, folders `materials/crop_*` and `meshes/crop_field`, layer `vobs.d/crop-field.json` and patches `grass.d/crop-field.json`. Cut out a one-time script, in git it is not.
- Two tool edits for this: `building_set.py compose` transfers `grass.d` (test to the test `test_building_set.py`); `crop_field_life.py` puts the relief of the arable land with its `crop_ground/earth_normal.dds` file - the record used to refer to the meadow file, and `compose` refused.
- `working-35` it is also associated with `crop-field-15` (except `composition.json` and licenses).
- The game in the main copy was collected by 18 November, before the stem code: with it, the rye record would be discarded. Reassembled from `main`, the previous file is next to `Gothic2Notr.before-rye-stalks`.
- Check: run `crop-onar-top` on Mac with the main copy without `JIVAT_CONTENT`: the layer applied (added=12710, removed=73), rye is stems. Footage off git: `.bench-out/working-35-check/`.

User comments after inclusion, in the work the following step: stems "bending in half, as if broken" - broken line; the ear looks good in the distance, not close to similar - you need levels of detail of the ear over the distance.

Work on these observations — [stem pin-hole](ear.md).

## The original sleeves instead of their own (2026-11-20)

> Replaced on the same day: the user asked for his sheaves in modern performance — [sheaf.md](sheaf.md). Below is an intermediate step.

User in the game (`working-35`): on the field are both old and new sheaves, new look worse, you need to remove duplicates. Old - sheaves of the original `NW_MISC_STRAW_02` (in the world of 26,  26 of `_01` and 43 bale piles of `_GROUP_01`)bale: the layer of crops did not touch them. New - our mustards and lying sheaves of step A with a red fan of ears.

- **Work completed.** The collector of his shoulders and sheaves no longer builds. The stubble bar - a sheaf of the original `NW_MISC_STRAW_02`, a lying sheaf and a sheaf in the cart - it is also on the side. None is closer to the 4,5 m straw that the original set himself (`STRAW_CLEAR`). The slacks on the front of the harvest became smaller one on (the other 6 m² stripe 2,6): the original is three times larger than ours.
- **Figures.** `crop-field-16`: 116 standing and 72 reclining sheaves of the original instead of 119 cushions and 123 sheaves;  209 instead of 214, layer items 12 667.
- **Side effects.** The arrangement comes from a single random number counter, so the places of mustards, weeds and sheaves have moved in all fields, including the northern field of Onar; stripes and rye.
- **Verification.** One run on Mac, three cameras of Onar's north field, footage in `.bench-out/sheaves-2/`. The first run (`sheaves-1`) showed that `_01` and `_GROUP_01` are bales, not sheaves: removed from the arrangement.
- **Not done.** The sheaf cell remained in the card atlas (redrawing - Blender), no one reads it. A sheaf in a cart goes through the side. Part for working content is collected (`crop-fields-2`, `working-36` = `working-34` set + part, byte equal to the removed `crop-field-16`), inclusion - by word of the user.

![Sheaves of the original on the stub and at the cart](shots/sheaves-original.jpg)
