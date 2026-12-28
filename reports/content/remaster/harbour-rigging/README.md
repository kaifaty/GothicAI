# Port rigs

Step M3 [world-plan](../../../../docs/world-detail-plan.md#implementation-plan),line 10 [remaster-line](../../../../docs/remaster-pipeline.md#rework-queue), 2026-10-30. Design Sheet – [intent.md](intent.md), execution — [concept.md](concept.md). Not included: waiting for the user gate on the block. The lead session hosted seven visuals; the (NETBIG, NETSMALL) network is not accepted and remains the original ([final](#acceptance-result)).

## Work completed

Seven port visuals that wear 10 string textures are their own Blender models, one per visual. Two more, heaps of networks, built, but not included in the set (`EXCLUDED` in the network [`rigging_set.py`](../../../../scripts/content/mesh3d/rigging_set.py)). Substitution - by the name of the visual (`meshes/meshes.json`). Final set `rigging-26`;  `harbour-rigging-26`: `lightfix-1` and `rigging-26` parts, all other files bypassed as in `lightfix-1`.

| Visually | Subject matter | The original version of (our budget) | atlas |
|---|---|---|---|
| `NW_HARBOUR_CRATE_01` | box (design 2026-10-21) | 12 → 486 (1 500) | 2048 |
| `NW_HARBOUR_CRATEPILE_01` | pile of boxes (design 2026-10-21) | 135 → 3 216 (6 000) | 2048 |
| `NW_HARBOUR_CRATEBROKEN_01` | smashed-box | 152 → 745 (2 500) | 2048 |
| `NW_HARBOUR_ROPE_01` | rope-cove | 177 → 4 102 (4 200) | 2048 |
| `NW_HARBOUR_CANON_01` | gun carriage | 382 → 1 672 (3 500) | 2048 |
| `NW_HARBOUR_IRONROPEHOLDER_WROPE_01` | rope-boat | 162 → 1 804 (2 000) | 1024 |
| `NW_HARBOUR_IRONROPEHOLDER_01` | squirt | 98 → 488 (1 200) | 1024 |
| `NW_HARBOUR_FISHINGNETBIG` | net-heap — **not in the set, original** | 62 (ours 3 090) | — |
| `NW_HARBOUR_FISHINGNETSMALL` | net-heap, small — **not in the set, original** | 62 (ours 1 880) | — |
| `NW_HARBOUR_FISHINGNET_01` | net-stand | 1 030 → 6 914 + 3 360 network (9 000) | 2048 + net-tile |

![ image_gen Concepts: Selected in the Framework](concepts.jpg)

Concepts – `image_gen` in fresh Codex threads by briefs with measurement numbers and scene colors; the original pixels did not go to the generator. Choice: `remaster.py select` in [asset.json](asset.json). Box and a bunch of boxes - boxes [port](../../2026-10-crates-redesign/README.md) by design 2026-10-21. Models built to the pipeline are not accepted (lead session, 2026-10-30): the pile has a new layout on the substrate, all three boxes with a new satin.

The Bay of Warfare Rebuilt. The model of the market was two coves one on top of the other, and the original has one cove with two ends, and the number of parts is the main detail.

## Deviations from the concept

- Gun: The gun on the concept is longer and thinner; length 1,55 m and thickness 0,51 m - by measurement of the original.
- Broken box: a long wall is broken on the concept; fracture - original: U-break in the end, broken top of the wall, a gap in the bottom.

## Not coming in

The Paladin ship's bag has the same textures:
- rigging `ROPE_01` — 1 230 m²;
- `ROPEWALL_01`;
- gun `CANON_01`;
- port `CANONHOLE`;
- hold-box.

In this step, he remains the original ([plan-sheet](intent.md#ambiguities-resolved-by-our-own-design)).  `CANONBALLS_*` cores are not in line.

## In game

![Working set lightfix-1 | our, 14 perspectives](vs-working.jpg)

In each pair on the left `lightfix-1`, on the right `harbour-rigging-26` (final set, vorokha - original). Half-day footage, regular FOV, NPC hidden. Screenplay: [`harbour-rigging.bench`](../../../../scripts/content/harbour-rigging.bench) from [cameras.json](cameras.json), shooting via `gq`  Ryzen.

Four rounds fit by frame measurements, linear RGB faces:
1. **The heaps of the net are almost invisible.** Rare net (38 %) lighter than sand beneath it. Network is made denser: 6 cm cell, 2 cm rope, 57 %, three layers. Color of opaque teksels — 0,036 / 0,029 / 0,019. In the frame `fishers-mid`, the heap was 47 % lighter than the original, became on the 19 %.
2. **The boxes are cleaner than the original.** The tone in the shadows matched (0,020), but the p90/p10 spread was 2,6 versus 5,9 in the original and yellower (B/R 0,46 vs 0,52). Added:
   - contrast 1,85;
   - burnt-out;
   - plank spread-out 0,24;
   - junction;
   - wet-down.
   
   The scattering has become 3,9–4,1. After skewing in blue (B/R 0,56) the color returned to warm: 0,51 in the shade.
3. **Stand.** The canvases of the small net were four times lighter than the original (0,049 vs. 0,012): through a rare network the earth shone. The small network has become denser (53 %) and darker (0,032). Rolls are thicker (radius 0,22–0,26 m) and almost cylinder, from a shallow net on a dark core. Brus added moss in joints and leaks.
4. **Box of boxes** in the crevices and under the shifted lid came out in purple: the neutral target gave blue a gain twice as much as red. Target returned dark brown.

## Second round: after the first reception

First reception (`r3-*`, `r1-*`): 26 from 28 r3 — REJECT, all r1 — REJECT. The gun and the knuckle went through the form. What's changed:
- **Plan sheet.** The bay and the pile are described by hills from the frames of the original, "not by flat". The pile and the rack are described by substrate. Box handles recorded with retreat. New default 14: the list of saves is checked with the staff.
- **Substrate.** [`underlay_check.py`](../../../../scripts/content/mesh3d/blender/underlay_check.py) he draws the original and our model in three orthogids and measures the dimensions. All ten visuals are within ±5 % on each axis.
- **Lots of boxes.** Ten boxes of three sizes in the places and heights of the original boxes, reflected by x: the high part on the right, as in the concept 2026-10-21. There's no empty lane in the middle anymore. Pens - two boxes out of ten.
- **Box.** Without handles and without a break on the box: purple rectangles gave the box in the break of the board.
- **Broken box.** One V-break at the end: wider upwards, up to a quarter of the height. Wall and bottom intact, no handles, racks in height of walls. The ends of the broken pieces take the color of their board.
- **bay.** The hill with a flat top half across, shifted to one end of the size and slightly oval, like the original.
- **The worm of the net.** Dome fuller. Cell original: 8,3 cm, rope 2,4 cm.
- **Stand.** Rebuilt from the original design:
  - four-stack;
  - paired upper beams with clamps, second tier, connection with takeaway, rake, slashes;
  - cloth with folds and sagging, one almost to the ground;
  - sling-pillar;
  - moss.
- **kenecht.** Plate - pyramid with a slope 10 cm and slices of corners according to the original, the column is thicker, wear, a little moss and streams.
- **Moss.** New `moss` key in [`bake_atlas.py`](../../../../scripts/content/mesh3d/blender/bake_atlas.py): spots on tops, bottom and shaded corners, the zone share is given.  `crevice` single-pixel line removed. Coverage:
  - boards — 7 %;
  - carriage - 7 %, barrel — 3 %;
  - squirt — 3 %;
  - pole-bar — 20 %.
- **Tone of boxes.** Olive brown: 0,054 / 0,043 / 0,019 target, 1,6 contrast, no burnout. Saturation of illuminated faces in the 0,30–0,37 frame at 0,29–0,38 in the original. Green on `pile-close` — 4,6 % vs 0,2 % in `lightfix-1` in the same area.

## Acceptance result

The 2026-10-30 lead session took the box, heap, broken box, cove, cannon, knecht and rack: all 14 angles passed in both orders or refused only by the original.  `r9` has been in both orders `crates-path`, `quay-far`, `cannon-close`, `fishers-mid`; bay tone and damp boxes accepted.

The last attempt (`r10`) failed:
- `hut-yard`, `broken-close` — double-deal;
- `net-close`/o2 and `fishers-mid`/o1 refusal.

The material has become much better in some places `hut-yard`/o1 only the difference in size remained. But the size in the frame and the cell differ from the original in different places:
- `broken-close`: half-small;
- `fishers-mid`: the small chunk has a cell twice as large;
- `net-close`: dump 17 % already.

It is a confused or incorrect scale between NETBIG and NETSMALL.

By user decision ("One more circle, then without a heap", [journal](decisions.md)) both visuals are removed from the set and remain the original. The code, configs and tiles of the heap remain in git. Work is a separate line of the plan "The heap of the network: redo later" ([plan](../../../../docs/world-detail-plan.md#implementation-plan)).

Before the final poured `main`, the engine reassembled under the base `ea8c…`. Final set `rigging-26`.

- **Screenshots** `harbour-rigging-26`: 14 personnel on the new engine, without manual selection of the base. The worms are loaded with base woes (`census.json`: `basemesh`). In the frame, they coincide with `lightfix-1`: the average difference in the area of the heap 0,0 in `net-close`, 0,2 in `fishers-mid`, 2,1 in `hut-yard` (there is an edge of our bay in the area).
- **Final C1**, `lightfix-1 → harbour-rigging-26`, quiet machine: Δ p95 +0,92 %, Δ p50 −0,15 %, "in noise". Triangles +299 thousand per frame (+23,6 %), drawing calls the same number (83,1). [Report](../../../performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-26/report.md).

## Sixth round: after the fifth round

Fifth Acceptance (`r8-*`): Stand, Boeht and Pile accepted. User decisions 2026-10-30 ([journal](decisions.md)):
- lots of boxes in the original boxes;
- the squirrel gets a last try through the material. If it doesn’t pass, NETBIG and NETSMALL will leave the set and remain the original.

What's changed:

- **The vorotok is the material, the last attempt.** Original Network (`NW_HARBOUR_FISHINGNET_01`) — 24 cells per tile, thin twisted cord, around it opaque dark border. Lightness of opaque teksels from 0,00 (border) to 0,57 (combs). Our tile had 12 cells, thick blurred cord without torsional, light-colored 0,24–0,37. New tile `own_prop_net_heap` ([`net_tiles.py`](../../../../scripts/content/mesh3d/net_tiles.py), `draw_twisted`):
  - 24 cell;
  - round cord in two strands: light middle, dark edges, strands of oblique stripes;
  - cornice;
  - one cord on top of the other;
  - the cords are slightly wavy and unevenly spaced.

  Lightness of opaque texels: p10 0,04, p50 0,20, p90 0,52 (from the original 0,00 / 0,13 / 0,57), coating 0,64 (0,62).

  Cell density - as in the original construction: the same 24 cells on the same 1,04 m in a large heap and 0,63 m in a small (4,3 and 2,6 cm). The net matte (0,87–0,97 roughness): the glare caught the gray sky and washed away the gold cord. The average color is slightly richer than the original (0,105 / 0,076 / 0,034 at the same brightness): in the engine, the cord with the same texture came out greyer. The net under cover is almost black, the clearances are dark. The layers are almost parallel (turn to the 7°); turn-around cord-wrapped. Alpha mips hold the cover (`cutout_mip_chain`).
  
  Verified by crops `net-close`, `hut-yard`, `fishers-mid` with the original. Closer than `r8`: Warm cord on the dark lumen, the grid is read by a grid. It remains: the cord of the original is brighter in the light, we do not have hanging ends.


- **Boxes - dampness on the sidewalls.** The `seam` pass darkened the seams before each zone was brought to its measured average. The coefficient of the zone grew, and all the wood was lighter, along with the streams and moss on the sidewalls. Now `seam` is placed after the breeding like moss. Moss is less drawn to the edges (`edges` 1,2 → 0,3) and again lies in stripes on the sidewalls. Its tone goes along the coordinates stretched along the boards, like a fiber.
- **Boxes atlas.** Edges that no one sees get less space in the atlas (`island_scale`: core ×0,25). The cores took as many texels as the boards.
- **Black spot in `hut-yard`.** In the texture of the pile it is not: checked the rendering of the atlas from all sides. The lid shift at the second tier is reduced (0,06 / −0,08 → 0,03 / −0,04), but the stain remains. It's probably a shadow in the engine; decided.
- **Points on the lid in `crates-path`.**
  - The single box on the lid no longer has nails: the hats with the grid were read by dots. On the sidewalls, the nails are shifted from the marking, a quarter is missed.
  - Bitches of tiles of boards softened (`despeckle` in `bake_atlas.py`: Texel much darker than neighbors pulls up to their average).
  - The points in the frame remained in the same places in `r8` and `r9`. So it's not nails or texture. Looks like a shadow from above in the engine; decided.
- **bay.** The lower half of each round turned looked down and stood in the shade, so there were dark stripes between all turns. When packing, the rope normals are tilted upwards (`lift_normals` 0,65 in `rigging_set.py`, like foliage). Weaker than AO (0,45 per 0,08 m), and the average is measured by open turns (`measure_ao`). Measurements of the bay in frame (median L, R − B), original → `r8` → `r9`:

  | Racource | original | `r8` | `r9` |
  |---|---|---|---|
  | `quay-far` | 57, 30 | 42, 19 | 59, 31 |
  | `fishers-mid` | 70, 29 | 66, 24 | 70, 28 |
  | `rope-close` | 57, 13 | 57, 11 | 59, 14 |

  In the sun in `hut-yard` Bay lighter: 80 vs 69.
- **Stand - rope on top beam.** The original has four rope windings (`ROPEWALL`) on the upper beams, with ropes hanging from them to the skates. Now we have four windings in the same places (`wraps`): 7 turns of the 4 rope cm around the beam, over a frame of substrate. Rings hang below, on the rope from the beam, top on 3,75 m. The meshball under the beam was my `lashings`, two rings below the beam; they're cleaned. Stand 7 506 → 6 914 triangles, C1 no reshoots: the geometry of the set has decreased.

## Fifth round: after the fourth reception

Fourth Acceptance (`r7-*`): Boxes, heap, cannon, bay and covet are essentially accepted. Holding a pile and a rack.

**First check, or is it taken off.** What's collected is taken:
- SHA-256 GLB the heap, racks and bays are the same in the assembly output, in `harbour-rigging-13` on Mac and in the copy on the Ryzen;
- `census.json` the film opens our `meshes/rigging-*/model.glb`;
-  GLB render in Blender shows a heap core and paired beams with clamps.

The core in the frame was: this is the "smooth shell" in the middle `hut-yard`. He was light to the tone of the pavement, and the network above him in one layer did not give depth. The paired beams and clamps are at a height of 4,1–4,4 m, in `rack-close` they are almost entirely above the frame. So the reason is not the assembly, but the plan of the heap and the atlas of the rack.

- **The voar, again** ([`net_heap.py`](../../../../scripts/content/mesh3d/blender/net_heap.py)):
  - Five layers of the network, each smaller than the bottom; no core.
  - Profile taken from the tops of the original: edge on the ground, steep ascent to the plateau at 0,62–0,86 radius, in the middle of the top.
  - Layer - polar grid with an uneven soft contour. The square grid left a "ladder" and a correct polygon along the edge.
  - The sweep of each layer is turned so that the layer cells do not fold into moire.
  - Where the network is covered by a layer above it is darker (`OWN_PROP_NET_UNDER`): the cells on top are visible at a dark depth. In the first sample, the inside of each layer was dark, and dark sickles lay between the terraces; it's only dark under cover now.
  - Rope of the network thicker: 1,6 cm, node 2,6 cm, tile coverage 64 %.
  - Cell - by the period of pattern in the frames, not by the sweep. The original period is smaller than that of `r7`: in 1,7 time-in `net-close`in 1,5 - `fishers-mid`in 1,3 - `hut-yard`. Hence 5,3 cm for a large heap and 4 cm for a small one.  4,3 and 2,7 were read in felt.
- **Stand - oblique stripes.**  `bake_atlas.py`: Moss tone was taken from a single flat wave. She laid flat oblique stripes with a pitch of 6–7 pixels on each bar. Now the tone is a fine noise in many ways.
- **Stand-moss.**
  - Moss leaves the wood with its light and shadow (`keep_grain`) and is not placed entirely (`opacity` 0,75).
  - The fiber of the timber tiles is larger (0,8 scale instead of 1,67), contrast 2,2: fine fiber at 4 m was eaten by mips.
  - Lightning scatter on second tier bar: 6,0 in `r7`, now 8,5. The original timber in the same frame — 11–18.
- **Stand is right-handed** — spindle-like. All the skating rods have a net swollen between the dressings and tightened under each.
- **bay.** The outer end comes off the turns on the −y side and goes straight like the original (`outer_leave`). It's a little wiggley like a hand-laid rope. In `fishers-mid`, it is visible to the left of the bay as the tail of the original.
- **Boxes.**
  - New `seam` pass to `bake_atlas.py`: dirt along each edge of the part over wide Bevel, band around 1,2 cm. A gap of several millimeters between the boards of the cover does not darken the flat top in AO and at a sliding angle burst into the dotted line; lane remains line in mipa.
  - Moss reaches for the edges and slits (`edges`, on the same mask) and leaves the fiber board.
- **C.C1.** The triangulars in the set became more by 13 %:  1 836 → 3 090 and 1 016 → 1 880, pillar 6 354 → 7 506. Therefore, 1 will be reshooted, `lightfix-1 → harbour-rigging-16`, geometry like 17: Δ p95 −0,49 %, Δ p50 −0,50 %, "in noise", repeat spread 0,004–0,045 ms ([report](../../../performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-16/report.md)).
  
  The first run, on `harbour-rigging-15`, gave +6,85 %, "over the threshold." ([report](../../../performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-15/report.md)). But it's got one B: p95 11,46 ms vs. 10,45 in second B and 10,40–10,44 in A. At that time, my filming was coming through the line. Repeat without her - in the noise.
- **Tie-up.**
  - `perf_content.py` it transmits `JIVAT_BASE_FINGERPRINT` to the caller in both remote steps, as does `perf.sh` and shooting. Without it, C1 base `game-base.json` on RyzenIt's a different format than the engine on this line, and it fell.
  -  Ryzen has run out of space twice (less than 20 GB, `gq` halts new applications). I've put my kits and runs away 1–14; I didn't touch anyone's files.

## Fourth round: after the third reception

(`r6-*`): `crane-yard` and `quay-far` were both in both orders of magnitude. The heap in the original place left — this decision went to the user. The gun, the cove and the bay in shape pass. What's changed:
- **The boxes are turned like the original.** I used to shoot the original axial dimensions of the boxes, and the boxes in his pile are turned. The turned box 0,6 m gives the same dimensions as the straight 0,8 m, so small boxes came out wider "and deployed on the surface 90°". Now the sides and rotation of each box are taken from the rectangle of the smallest area along its tops. The substrate is closing our boxes entirely. The single box is oriented correctly: the original `WOODCRATE_02` on the ends ±X, we have ends with racks there.
- **No pens have any drawer.** The dark loop of the pen from afar was read by a sign "27". The pen retreat is off.
- **Broken box** — the heights of the walls of the original, removed by rasterization of the faces of each wall of his mesh:
  - no wall −Y, except for 0,3 m at the angle −X;
  - +Y wall broken to 0,33 at −X angle and to 0,68 at angle +X;
  - end −X broken to 0,36 at half +Y;
  - at the end of +X there is no part of −Y, in the middle of the gap to 0,38;
  - bottomless (+X, −Y).
  
  The corner stand in height below the two walls of its corner. Key `cuts` in `crate_broken.py`.
- **Lafet cannons** — by the profile of the cheek of the (original raterization of its faces):
  -  x 0,23–0,35 cheeks from y −0,9 tail to +0,42 transmission, steps 0,21 → 0,26 → 0,41 → 0,52–0,60 → 0,69;
  - three-board flooring on 0,2 m;
  - wheels outside cheeks, axles on ±0,375.
  
  The cheek is collected by convex parts on the profile: the concave circuit was triangulated through the steps. The trunk is raised at 6°, axis at 0,68 m.
- **The worm of the net.** Cell on the original: a large heap of 1,04 m per tile - 8,6 cm, small 0,63 m - 5,2 cm. The middle is an opaque core of a rolled net under three layers, so the earth shines only to the edges. The net is darker, there's no rope on the edge.
- **bay** darker: 0,075 / 0,045 / 0,014 rope target, median lightness in 56 frame vs. 61 in original.  6 of the plan sheet rewritten: the bay is slightly darker than the pavement.
- **Moss** with a small uneven layer of noise over the bands (`detail` in `moss`): some bands were read by hatching. On the bar stand 55 % zone, contrast 1,7, mud flows.
- **Stand.**
  - Rings are not put on the ground: bottom on 0,44–0,8 m, like the original.
  - The bottom of the roll is dull and rounded.
  - The roller roller is on a constant axis, without twisting the "driller".
  - Bandages - closed rings without ends.
  - On paired beams, the 10 × 2 cm cm clamps and the overhead bars across.
- **Frame measurements** (green, median L, σ L), `lightfix-1` → our:

  | Plot | `lightfix-1` | ours |
  |---|---|---|
  | second-tier | 12,4 %, 33, 16,3 | 24,5 %, 38, 12,8 |
  | top-beam | 20,0 %, 28, 15,8 | 23,1 %, 29, 15,7 |
  | carriage | 2,4 %, 65, 20,0 | 2,6 %, 63, 23,9 |
  | pile | 0,2 %, 36, 24,6 | 6,6 %, 26, 25,5 |
  | harbour | L 61 | L 56 |
  | pluck | L 27 | L 29 |

## Third round: after the second reception

Second Acceptance (`r5-*`, 27 from 28 verdicts): PASS  `pile-close/o1`, `crates-path/o2`, `quay-wide/o1`. Knecht passed everywhere, the bay near - in both orders. What's changed:
- **Lots of boxes** — in the places and sizes of the original boxes, without reflection: the reflected layout took the boxes away from the places where the player sees them. It's two heaps of `CRATEPILE`, by the hut and by the gun. There's no boxes in front of the pile. The high part of the pile is now the same as the original, and not on the right, as in the concept 2026-10-21.
- **Broken box.** The 26082 box in the world lies sloping, and both cameras of the fishing corner see its end −X. V-the breach is moved there: wider upwards, up to 22 % height. The walls and bottom are intact. Tone a quarter darker.
- **Moss** — stripes along the fiber of each part (key `grain`: noise extended 4–5 times along the axis of the part along its texels), with a craving for slits and shadows. The color is darker and olive. Dark wet streams (`streaks`) and dirt in the gaps between the boards (`crevice`, dark, 3,5 cm). Share in the atlas: boxes 16 %, carriage 14 %, barrel 4 %, bar racks 50 %. Measurement of green in the frame, 0,17–0,45 shade, saturation above 0,25 (reviewers have different sites and thresholds, so their percentages do not coincide with these):

  | Plot | `lightfix-1` | ours |
  |---|---:|---:|
  | near-heap | 0,2 % | 5,9 % |
  | far-off | 0,9 % | 2,3 % |
  | carriage | 2,4 % | 2,6 % |
  | front-beam | 12,4 % | 12,0 % |
  | pillar-beam | 20,0 % | 23,6 % |
- **The worm of the net** —  4 cm cell from the original, four layers, in the middle denser.
- **bay.** There is a core in the rope under the turns, so there are no gaps in the ledges. Tails lie on the ground. The first step of the turns: near the bay passed.
- **Gun** — substrate: the axis of the 6,5° barrel in the original, we have 9° on the side view. The treasury is a cone from the cone to the body. The trunk is thinner: 0,21 vs 0,255. Stan with one large ledge, behind a long wedge tail. Moss in stripes and streams.
- **Stand.** The slats were replaced by pads on the racks. Bruss without light edges and with less contrast. Paintings with sagging in the middle. Smaller net is uneven (shift of nodes 0,22 cell, rope with sagging). Rings on 16 edges, with rounded bottom.
- **Not done: the top drawer inclination `crate-close`.**  vob 20956 in `vobs.json` has a clean rotation around the vertical, no tilt, the mesh of the original is a flat cube. The tilt of the model would tilt all 105 boxes.
- **Shooting.** After the merger of `main`, the shooting engine was reassembled. The base on Ryzen is clearly selected (`JIVAT_BASE_FINGERPRINT=3436f2…`, it gives `content-convert resolve-base` of this branch) `game-base.json` indicates the `ea8c…` base from `main` after d77df9b81, and the branch engine assembled before it. All the circles are shot on the same base; `main` the engine is reassembled after acceptance, before the final measurement.  `lightfix-1` frames on the new engine coincided with the old ones.

## Acceptance

Blind pairs `lightfix-1 | наше`, orders `order-1` and `order-2`; reviewers are invited to a leading session. Packages are outside git, in `~/.local/share/gothic-ai/remaster/harbour-rigging/reviews/`. Sixth round – `r10-*` on `harbour-rigging-25`: the last attempt to heap and edit boxes, bay and rack, seven angles `crates-path`, `cannon-close`, `quay-far`, `hut-yard`, `net-close`, `fishers-mid`, `broken-close`.  `r9-*` packets on `harbour-rigging-22` - the same edits without a heap, six angles: `crates-path`, `cannon-close`, `quay-far`, `hut-yard`, `net-close`, `fishers-mid`; fifth - `r8-*` on `harbour-rigging-17`; fourth, `r7-*` on `harbour-rigging-13`; third, `r6-*` on `harbour-rigging-12`; second, `r5-*` on `harbour-rigging-7`; first, `r3-*` on `harbour-rigging-5`. Same angles:

| Pair | What's in the shot |
|---|---|
| `quay-far`, `quay-wide` | embankment from afar: gun, bay, piles of boxes |
| `cannon-close` | near-gun |
| `rope-close` | harbour |
| `pile-close` | pile-up |
| `hut-yard` | crates, cove, small heap by the hut |
| `crates-path`, `crate-close` | lone-boxes |
| `fishers-mid`, `broken-close` | fishing-corner, broken box |
| `net-close` | net-heap |
| `crane-yard`, `rack-close` | net-stand near and far |
| `bollard-close` | squat |

Packages R1 and the concepts that we've chosen `r1-cannon`, `r1-crate-broken`, `r1-net-heap`, `r1-net-rack`, `r1-bollard`, mode with a reference: two frames of the original in its place and the concept. The bay has no concept, its R1 — `r1-rope`: the cove by the gun on the frame of the concept `rig-cannon` 3. Box and pile are on the concept of 2026-10-21, they have no new concept. Models built to the pipeline are not accepted (lead session, 2026-10-30): they are judged by `r3-*` pairs, as are newer ones.

## Known remains

- **Atlas of the rack** covers about 22 % of the square of 2048 at a span of 9 m: near the bar softer than the boards of drawers.
- **The larvae's net** darker and smoother than the original: the original rope is lighter and contrasted in the light. Our network is five layers denser, but from afar (`hut-yard`) cells are read weaker.
- **Stacks of braces** under the moss evener than the original: the spread of lightness 8,5 against 11–18.
- **A two-way double-faceted network:** the engine does not read `doubleSided` in its GLB. This is +100 % of the triangles of the network, at the rack 3 360 from 8 858.
- **Triangles.** C.C1 at the port `lightfix-1 → harbour-rigging-7`: Δ p95 +1,00 %, Δ p50 +0,03 %, verdict "in noise"; the same number of drawing calls (83,1). Triangles per frame +304 thousand (+24 %): the place of measurement is the cargo track of the port, where there are piles of boxes, coves and boxes ([report](../../../performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-7/report.md)). First round (`harbour-rigging-5`): Δ p95 +2,75 %, "in the threshold", +328 thousand. ([report](../../../performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-5/report.md)). The third circle of geometry almost does not change (cove +394 triangle, pillar +500 copy,)C1 never-removed. Fifth circle added 13 % of set triangles; C.C1 on `harbour-rigging-16`: Δ p95 −0,49 %, "in the noise," +336 thousands of triangles per frame (+26,5 %) ([report](../../../performance/2026-10-30-content-cost/lightfix-1-vs-harbour-rigging-16/report.md)).
