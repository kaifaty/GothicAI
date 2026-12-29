# Stem and spike near

Continuation [stem](stalk.md).  2026-11-20 user comments after including fields in work content:

- the stems "all bend in half as if they were all broken," there is a broken line;
- the "squirrel looks good in the distance, but not close"; we need "progressive improvement and degradation" in range.

## How is it

Rye to harvest:
- straw 1,2–1,5 m, hard and almost straight. Under the wind and when lying down, it leans entirely from the root, and does not bend in the middle;
- bending - at the neck under the spike: the mature spike will slit an arc on the last 20–30 cm;
- kolos 8–15 cm, spindle of two rows of spikelets "herringbone", about a centimeter wide; from each spikele up and side goes the value of 2–5 cm, together they give a broom wider than the spikele itself.

Sources with numbers not looking for: this is general information about the plant, taken by the eye.

## What was in the engine

- The stem is a strip of up to four straight links with nodes on 0; 0,45; 0,86; 0,90; 1 height. The slope of the link grows along the stem (`a + b·t`), so in the 0,45 node the stem broke more strongly the stronger the wind or receding (in a sloping spot, according to my calculations, about 20°).
- The sagging spike was dialed from 0,78 height and almost everything was on the node 0,86.
- Coloss - smooth strip 1,5 cm, converging in a point, one tone, at any distance.
- The number of links defines the range of the cell: 4 to 8 m 3 to 12 m, 2 to 24 m, one more. The system does not hold more than (four indices, packaging, border test).

## Approach

Within the same four links and 16 bytes of grass, only shaders.

1. **Straw is a hard rod.** The stalk of the species "colos" slope is one along the entire length - the one that the blade of grass in the middle; the wind and the padding tilt it all over. The middle of the stem no longer needed.
2. **Shea.** The freed knot went up: the knots on 0; 0,78; 0,86; pole-top; 1. The sagging is dialed from 0,70 height to the top and divided into three links - an arc instead of one fracture. On three links of the nodes 0,84 and 0,92.
3. **A kool with a card near.** Closer to 3 m spike - card width up to 3,6 cm, in the pixel of which the grains are drawn with a Christmas tree and sleeves (`grassEarCard` in the pixel `grass_ear.glsl`); card-empty. The ossies go from every second spikele under 12°, the upper ones - almost along the spike and give a broomstick. The thickness of the beam is not less than 0,4 pixel, so that at 2–3 m they do not stick together and do not flicker.
4. **Transition.** From 3 to 6 m, the card smoothly narrows to the previous 1,5 cm strip, the node of the top of the spike moves from 0,985 to 0,93, and the discard comes to naught: the silhouette flows over, not switches. Next steps 6 I'm the same as the one I was.

What the method does not: leaves on the stem, the volume of the spike (it is a flat card across the look), shadows from the stems.

## Acceptance

- The pair "was | became" with one machine with [`crop-onar-ear.bench`](../../../scripts/bench/crop-onar-ear.bench) cameras: a wall of rye with 1,3 m (and a cutout in full size), with 3 m, top with 2 m;  6 m - outside the card; clip of a gust with 3 m: the movement is taken by the clip, not by the frame.
- There's no fracture in the middle of the stem on the footage; near-collar horn-readable;  6 m is no worse than the previous.
- `gothic-grass-test` passes: the cut-off boundary test repeats new nodes and widths.
- Price: `Grass` pass into the meadow and on the Onar field by one common measurement after the merger. In the shader of the pixel of the grass appeared `discard`, it acts on the meadow.

## Outcome (2026-11-20)

Shooting on Mac (Metal), three runs per minute: "was" a game from `main`, two "became". After the first one, an extra wedge was visible under each spike - the card expanded already on the neck; neck left with straw width, pattern of grains softened. Footage off git: `.bench-out/ear-before/`, `.bench-out/ear-after-2/` (`pair-native.jpg`, `pair-close-1|close-3|over-2.jpg`, `gust-close.mp4`).

On the frames of the second run: stems straight, no fracture; near the spike, see the grain and the spines; from above with 2 m the field is read by ears, not by splinters;  6 m view.

Not done: footage on Ryzen with trace; price;  3–6 m transition in camera motion not (removed clip standing still). The user has not yet received the.

## Cost (2026-11-20)

One total measurement after merger #1691 on Ryzen (assembly `main` `834a93356`, `JIVAT_GPU_PASSES=1`): Onar field and grassland. One run per line, no noise is removed.

**Field Onara**, `perf-content.sh crop-field-11 crop-field-15 crops-onar`. Only the first run A (`crop-field-11`, stems of step C has passed1); on the first run of B, the test bench stopped the game ("≤2 FPS two intervals"), the pair is not removed.

|  `Grass` passage, ms | mean | look 1 | look 2 | look 3 | look 4 |
|---|---:|---:|---:|---:|---:|
| `crop-field-11`, before the spike (measuring C3) | 0,218 | 0,073 | 0,096 | 0,194 | 0,548 |
| `crop-field-11`, after | 0,261 | 0,088 | 0,124 | 0,240 | 0,623 |

All passes GPU: 4,34 → 4,38 ms. A kernel with a card and pixel drop is about +0,04 ms on this field (+20 % of grass pass).

**Lug**, `perf.sh meadow`, 2560 × 1440,  `crop-field-15` content: `grass.frag` pixel discarding also affects grassland.

|  `Grass` passage, ms | look 1 | look 2 | look 3 | look 4 | look 5 |
|---|---:|---:|---:|---:|---:|
| grass-plane | 0,557 | 0,556 | 0,491 | 0,419 | 0,384 |
| post-shoulder | 0,668 | 0,605 | 0,383 | 0,421 | 0,365 |

The limit of the meadow 1,38 ms is aged with a reserve of twice.  1 and 2 grew by 0,05–0,11 ms, 3 and 5 species fell: one run is not different from the noise of the test bench.

**Failure of the test bench.** The same failure occurred on the first measurement of C3. Analysis in a separate session (PR #1697): the reason for this is the folded window of the test bench under Xwayland (debt #1686) not the crop layer; I didn't check that conclusion.  A/B pair for `crop-field-15` under the new code is not removed.

Reports: `.bench/perf-content-20261120T201028Z-10970/` and `.bench/perf-20261120T204023Z-40793/`, in storage — `/mnt/shared/gothic-ai/perf-content-worktrees/runs/perf-content-20261120T201028Z-10970/`.
