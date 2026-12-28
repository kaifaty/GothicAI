# Spruce: design and model

Date: 2026-11-16, model — 2026-11-17.  2026-11-16 user chooses options A and B; near level spruce A is built and filmed in the game on the sample (["Model"](#model)), the acceptance of the view - behind the host and the user. The first breed of [modern](../../../engine/2026-11-16-modern-trees/README.md) (user decision 2026-11-16).

## Design intent

### Role in play

- **Spruce is the main tree of the island:** 1 144  2 344 trees and 215 tall fir trees. Where there are trees, there is wood.
- **What she's telling the player:** here is a wild, damp and dark land outside the city. A tree is a place where you can’t see far and where you can wait for a wolf.
- **Gambling restrictions:** shaft, collision, needle, no. The lower branches close the view at eye level: the enemy hides behind the spruce and the player hides. 37 the points of the paths pass closer to 2 m to the trunk, so the branches near the ground should not be read by a wall.

### Place

- **Neighbors:** wood-bedding of brown needles and leaves, fern, gray-brown rock, grass meadow by the road.
- **Light:** on the edge - the sun on top and side; in the forest - a deep shadow with rare spots of light.
- **Distance:** from 2 m (player walking through branches) to hundreds of meters (wall of forest on slope).

Colors taken from the original frames ([`onar-road.jpg`](../../2026-11-landscape-pilot/shots/onar-road.jpg), [`forest.jpg`](../../2026-11-landscape-pilot/shots/forest.jpg)); the areas are taken rough, these are limiters:

| What | Average | Light | Dark |
|---|---|---|---|
| Spruce on the edge of the day | `#161d22` | `#3a474e` | `#0c1115` |
| Spruce in the woods in the shade | `#0a0e0d` | `#0e1310` | `#070b0a` |
| Grass in the sun | `#4f472e` | `#675c45` | `#26251a` |
| Rock in the sun | `#5a4c3b` | `#8e7e68` | `#211a14` |
| The bedding in the woods | `#13130f` | `#1b1b17` | `#0b0b08` |

The texture of the original needles averages `(33, 40, 8)`: yellow-olive, no blue. In the frame, spruce is colder and darker than textures: it is painted by the sky.

### What the original reads

Save:

- **silhouette:** wide cone with skirt to the ground, tiers of branches hanging with their paws.
- **Dark spot:** spruce is darker than grass, rocks and sky – the darkest in the landscape after the shadow.
- **gamma:** dark olive-green needles, yellow-olive edges in the sun; cliff-grey.
- **Density:** through the crown, you can hardly see the sky.

Improve:

- **Crohn from 75 triangles:** the legs are flat discs, the legs are drawn on them. We need real branches and volume.
- **Gun** — trihedral prism without roots: you need a round trunk with root paws and dry bundles at the bottom.
- **Proportion:** 12 m in height at 11 m wide. This spruce has such a width height 18–25 m.
- **Same thing:** one model of the 1 144 tree.

### Origins

Ordinary spruce, grown by itself: no one planted it or cared for it. Age 40–80 years. On the edge and by the road branches live to the ground; in the forest, the lower branches died from the shadow and stick out dry branches in the lichen. The bark is scaly, gray-brown, with tar streams; moss-root. Needles 1–2,5 cm, dark on top; lighter-tip.

### Construction

| Part part | Size |
|---|---|
| Height | 18 m (Variant A), 12 m (Variant B), 22 m (Variant B) |
| The width of the crown by the ground | 9–10 m (A, B), 7 m (B) |
| The gun by the ground | 0,5–0,7 m, root legs up to 1,2 m |
| Branch tiers | squirt 0,5–0,8 m; first-order branch from 4,5 m below to 0,5 m at the top |
| Paws | second-order branches hang from the first to 0,5–1,5 m |
| Top of the mountain | one straight 0,6–1 m escape |

The specimens are placed with a scale so that the width of the crown coincides with the width of the original spruce at this place: the area under the crowns and the darkness of the forest are preserved.

### Material and colour

- **needles:** darker than grass and colder than grass; in the sun - olive, without emerald and without blue fir "silver".
- **Cora:** cold gray-brown, darker rocks; moss at the root of the same tone as moss on the pilot's stones.
- **Dry bitches:** gray-colored.

### What to avoid

- christmas tree: flat cone, identical tiers, fluffy and symmetrical;
- bright, emerald or blue needles;
- "fantasy tree": twisted trunk, glowing moss, giant roots;
- a dense, clipped canopy with no gaps between layers;
- pine or cedar instead of spruce: an umbrella at the top and a bare trunk this (is a tall spruce of the original, a separate species);
- snow, cones with garlands, sunlight through the fog as on a postcard.

## Concept options

| Variant | Purpose | Rationale |
|---|---|---|
| And | spruce in natural proportion: 18 × 10 m, skirt to the ground | life-like; the width of the original is preserved, the height is greater |
| B | squat wide spruce 12 × 10 m, heavy lower branches lie on the ground | literality |
| V | forest spruce 22 × 7 m: dry bundles below, live crown with 6 m | deepwood; glimpse |

## Concepts

Filmed by 2026-11-16 via `image_gen`, one "tree in its place" shot per variant. Total PNG - outside git, in `~/.local/share/gothic-ai/content-sources/trees-fir/fir-concept-{a,b,c}-scene.png`. Records of all five concepts (three scenes, paw, comel) - in the register [`data/content/registry.jsonl`](../../../../data/content/registry.jsonl), `trees-fir-concept-*`.

| A: natural proportion | B: Proportion of the original | B: Forest |
|---|---|---|
| ![And](shots/concept-a.jpg) | ![B](shots/concept-b.jpg) | ![V](shots/concept-c.jpg) |

**User Selection, 2026-11-16: "A and B".** A - spruce edges and roads, B - spruce of the depth of the forest. Option B is not doing.

Judgment:

- **Form** in all three - spruce, not a Christmas tree from a postcard: tiers are uneven, paws hang, between tiers a shadow.
- **And** it is read by the "most real"; skirt to the ground and the width of the original preserved.
- **B** the closest to the original silhouette, but such a spruce in life is a rare old single tree; A thousand of them will look strange.
- **V** opens the view near the ground and gives the vertical of the trunks; she looks naked on the edge alone.
- **Colour** the generator has a greener and lighter scene measurement (`#161d22`): we take the model palette from the measurement, not from the concept.

The total part of the (prompt the options differ the first sentence - breed, height, width, lower branches):

> Wild self-seeded tree, 40 to 80 years old, never tended. Whorls of branches every 0.5 to 0.8 m, each bough carrying hanging secondary sprays of short dark needles, visible gaps of shadow between the tiers, irregular: a few boughs longer, one side slightly thinner, a single straight leader shoot at the top. Trunk 0.6 m thick at the ground with low root flares, scaly cold grey-brown bark with resin streaks and a little moss at the foot. Needle colour is dark, cold and muted: the tree is the darkest thing in the landscape, average #161d22, sunlit edges of the sprays olive #3a472e, deep shadow inside the crown #0c1115; no emerald, no blue-silver, no bright green. Setting: edge of a wild forest on a temperate island, late medieval, a rutted dirt road and a meadow of dry yellow-green grass #4f472e, weathered grey-brown rock outcrops #5a4c3b, dark forest behind, clear midday sun from the upper left, deep blue sky #2a4469. A man 1.8 m tall in dark clothes stands at the foot of the tree for scale. Realistic, like a photograph of a real place, slightly grim and plain, muted low saturation, natural contrast. The whole tree is in frame from the ground to the tip, seen from 30 m away at eye height. Not a Christmas tree: no perfect cone, no symmetric even tiers, no fluffy trimmed surface. No fantasy shapes, no twisted trunk, no glowing moss, no giant roots, no snow, no cones in garlands, no god rays, no fog, no text, no logos.

- A "One Norway spruce in its natural proportion, 18 m tall and 10 m wide at the base, a broad cone with a living skirt of branches reaching down to the ground; the lowest boughs are 4.5 m long and droop until their tips touch the grass."
- B: "One old squat Norway spruce, only 12 m tall but 10 m wide at the base, almost as wide as it is tall, very heavy long lower boughs resting on the ground and sweeping outward, a blunt broad pyramid."
- B: "One forest-grown Norway spruce, 22 m tall and 7 m wide, a narrow tall crown; the lowest 6 m of the trunk carry only dead bare grey snags and stubs with pale lichen, the living dark crown starts 6 m above the ground, so one can see under it. It stands just inside the forest edge among other dark spruces."

### Paw and knob

Working concepts for the model, 2026-11-16: paw on top - for an atlas of branches, comels - for bark, root paws and dry buds. The leaf of views in front, side and top of the tree is not: its shape is set by the number of the structure, not the contour. Full PNG — `fir-concept-bough.png` and `fir-concept-foot.png`.

| Paw | komel |
|---|---|
| ![Paw](shots/concept-bough.jpg) | ![komel](shots/concept-foot.jpg) |

- Paw: "One single bough of a wild Norway spruce cut from the tree and laid flat, photographed straight from above, orthographic top-down view, on a plain uniform mid-grey background. The bough is 2.5 m long, the main woody branch runs horizontally from the cut end at the left edge to the tip at the right; from it grow side branches left and right in a flat herringbone fan, each with smaller twigs densely covered in short dark needles 1.5 to 2 cm long; the fan is 1.2 m wide at its widest and narrows to the tip; the outer shoots are slightly lighter. Irregular and natural: uneven side branches, a few gaps, one broken dry twig. Needles dark cold muted green, average #1c2620, lighter shoot tips olive #3a472e; bark of the branch grey-brown #4a4038. Even soft overcast light, no cast shadow on the background, no highlights, sharp focus over the whole bough, the whole bough inside the frame with a margin. Realistic photograph for a botanical reference. No cones, no snow, no text, no logos, no hands, no tools."
- Com: "The foot of an old wild Norway spruce trunk seen from 3 m away at eye height, the lowest 2.5 m of the trunk in frame. Trunk 0.6 m thick, slightly tapering, low root flares spreading 1.2 m into a floor of brown fallen needles and a little moss; bark of thin round scales, cold grey-brown #4a4038 with darker cracks #1f1a16, a few pale resin streaks and patches of grey-green lichen, moss on the root flares on one side. Four dead bare branch stubs and thin dry grey twigs stick out of the trunk at 1.5 to 2.5 m. Dim even forest shade, no direct sun, dark blurred spruce forest behind. Realistic photograph, plain and slightly grim, muted low saturation. No fantasy shapes, no twisted trunk, no glowing moss, no mushrooms, no people, no text, no logos."

## Model

Spruce A, near level, 2026-11-17. It is built with a script without manual steps; A random grain gives another tree of the same breed. On the same day, the paws are remade in two circles of editing: the first is the drawing and shape of the card (["Paw-editing circle"](#paw-editing-circle)), the second and last - the hanging paw and the end of the branch are collected by clusters of small shoots (["Grapes of paws"](#grapes-of-paws)). What is wrong is written in both sections.

![Model sheet](shots/model-a-sheet.jpg)

The sheet was removed to bunches (model after the first round of paw editing), with bunches not reassembled; what do the squirrels look like in the game [pairing](#grapes-of-paws). On the page: Concept A; render Blender from the point of concept (30 m, eye at height, figure 1,8 m at the trunk) and the same view after a quarter of a turn; lower legs with 3 m; two types of side without land, which is considered density.

### What was built

- **Form** — [`fir_tree.py`](../../../../scripts/content/mesh3d/blender/fir_tree.py) by the number of the table "Construction", the number of variants - in [`fir.json`](../../../../scripts/content/mesh3d/blender/fir.json). The trunk and branches of the first order - geometry: a straight trunk with five root legs, 235 branches with wools and between them, 4 dry knot under the crown. Branch sags, end lifts; and the normals look down, so the sun doesn't shine out -- it's the bark in the shadow of the crown, the texture of the cortex is the same.
- **Paws** — 7 175 satin. The card does not lie in the same plane: two wings are lowered from the ridge by a vault, the ridge sags with the end raised, the long card is bent again in the middle.
- **The cluster.** Hanging paw is not one picture, but 3–5 shoots, each - its own card with its cutting on the axis of the branch. The main shoot hangs along the axis of the paw, the rest are standing around it: deflected from the axis on 14–34° each in their direction, turned face to face from it, bent, the ends hang down. In the depth of the crown (the first 30 % of the length of the branch) shoots three, and they are not bent. The end of the branch is the "hand": a narrow leading escape with a third wing across the first two and a 2–3 escape next to it – one to the side and the third under it.  1 300: 1 065 Hanging and 235 Hands. At the top of the crown, where the legs are on the branches, they were left alone.
- **Branch under paws.** Above the axis of each branch from the end to the first 30 % of length lies a "roof" of fans overhead, like shingles: on top of the axis is closed with shoots, naked it is only in the depth of the crown at the trunk. Around the axis in turn are inclined paws and hanging clusters - along the branch and across it; in the top of the crown instead of clusters on the branches stand single paws. On the trunk itself are short legs ("sleeves").
- **Third-party tree generator (Sapling, MTree) is not used.** The shape is set by the numbers of the table, and the wind marking at the top, the cards and the skirt on the ground still writes its code. Generator on NumPy works without BlenderSo the spruce is collected and tested by a test in CI.
- **Atlas paws** — [`fir_boughs.py`](../../../../scripts/content/mesh3d/blender/fir_boughs.py): fifteen pictures of nine species are collected by geometry and taken from above: a fan, two hanging paws, two lateral, a rare crown from the depths, two end shoots short shoots for the top of the axis and six shoots of clusters - two long (0,70 × 0,30 m) two medium (0,50 × 0,25 m) and two short (0,42 × 0,18 m). Escape - brush: the needles 13–19 mm stand around it, except for the lower quarter. The lateral shoots go from the axis down and hang, the ends are raised. The sky is also a shade of (light, and the sky is a) shadow; normal is considered from height.  2048 px, 1000 px per meter, each paw is in the size of its card. The concept of the paw is a standard of habit, the picture is not used.
- **Cora** — [`fir_bark.py`](../../../../scripts/content/mesh3d/blender/fir_bark.py): scales, lichen, tar flows, moss at the komb, also geometry.  2 × 4 m: lower 40 % - comel, once; repeat stem.
- **Textures** — [`fir_set.py textures`](../../../../scripts/content/fir_set.py): three DDS per material (color, normal, ORM), 2048 px.  23,1 % atlas coverage at all 12 levels before (the shoots of clusters — 18,2 %); the average color of needles and the light tenth of the new pictures have not changed: `(31, 38, 24)` and `(36, 44, 28)`. The baked shadow between the shoots and in the cracks of the bark is made in color: the AO card in the engine extinguishes only the light of the sky. Light needles pressed: light tenth of the leaf - 1,3 from the average.
- **File** — [`fir.py`](../../../../scripts/content/mesh3d/blender/fir.py)  GLB (2,18 MB), `metrics.json`, density picture and `.blend`. Two materials: `OWN_TREE_FIR_BARK` and `OWN_TREE_FIR_BOUGHS`. The beginning of coordinates - the center of the trunk on the ground.
- **Parties to the card.** The card triangle is written once, and the recording of paw material carries `"two_sided": "same"`: the engine draws both sides, gives them a shadow and illuminates them with one normal ([double-edge](../../../engine/2026-11-16-modern-trees/two-sided.md), 2026-11-17). Before that, each triangle was written twice with a reverse round on the same vertices; this mode remained under the `--pairs` flag of `fir.py` and `fir_set.py probe`. The type of spruce from the replacement has not changed. Normal cards - from the shell of the crown with a share of its own (35 %), so that the wings of one leg are illuminated differently; the squirrels have their own share — 60 % (`cards.cluster.hull_share: 0.4`), [why](#grapes-of-paws).
- **Wind** — `COLOR_0`, four normalized bytes, layout [wind-water](../../../engine/2026-11-16-modern-trees/tree-wind.md): R - branch weight, G - branch phase, B - leaf tremor, A - crown openness. Both records of material carry `"foliage": {"anchor": "tree", "wind": 1}`; I've got `flutter: 1` on my feet `translucency: 0.35`. These values of the paw circles did not change.

### Figures

Spruce A, grain 7; everything read back from the recorded file ([`tree_check.py`](../../../../scripts/content/mesh3d/blender/tree_check.py), [`tree_density.py`](../../../../scripts/content/mesh3d/blender/tree_density.py)).

| What | Number | Goal |
|---|---|---|
| Drawing triangles | 45 167:  6 422 bark, 38 745 paws under double-sided material (with doubles, `--pairs`, — 83 912) | up to 48 000 |
| Tops | 53 061:  4 871 bark, paws 48 190 | — |
| Height | 18,07 m | 18 ± 0,5 m |
| The width of the crown by the ground | 9,54  9,31 m | 9–10 m on both axes |
| Gun | 0,59 m above the root legs, 0,97 m with paws near the ground; roots diverge by 1,19 m | 0,5–0,7 m, paws up to 1,2 m |
| Folded parts | 0  240 closed | 0 |
| glTF Validator | 0 errors, 0 warnings | faultless |

Budget - 48 000 drawing triangles without twins (setting clusters; before it - 50 000 with twins). In `--pairs` mode, the budget counts the paw triangle once. Before the spruces, the spruce weighed 26 759 triangles and 3 612 cards; clusters added 18 408 triangles and 3 563 cards.

Crown density - two types sideways via 90°, without land, above 3 m:

| What | Along the way Y | Along the way X | Limit |
|---|---|---|---|
| The background inside the contour of the crown | 10,6 % | 9,7 % | 15 % |
| The barrel is open, fraction of the length | 5,4 % | 4,4 % | 10 % |

As it is believed: the view is drawn from the file, 48 pixels per meter, 3 × 3 rays per pixel; the card is where there is a cover of the atlas. The contour of the crown is a picture of a tree closed by a disk 0,1 m, with holes flooded: it repeats the notches between the tiers and takes all the gaps inside. The barrel line is open if more than half of its width is not closed by anything. The measure is calibrated according to the concept A: its picture is 47 pixels per meter, the upper third against the sky gives 5,3–5,9 %. With a 0,4 m disc that covers the notches between tiers, the concept comes out 17–20 %. The first model the same measure on renders Blender without land gave 10,5 and 11,4 % – the account on the file and the picture converged; the following models did not count on renders.

The plane of the paws, clusters and shelter of the axes is considered [`fir_tree.py`](../../../../scripts/content/mesh3d/blender/fir_tree.py) (`card_planes`, `clusters`, `axis_cover`), the limits are in `cards.rules` config; in case of violation, `fir.py` comes with a code 1.

| Role of the card | How many | The smallest reversal of planes | Limit |
|---|---|---|---|
| Leading escape at the end of the branch (`end`) | 235 | 63,2°, wing | at least 45° and three wings |
| Escape brush next to presenter (`tip`) | 589 | 35,5° | less 25° |
| Escape of the hanging cluster (`hang`) | 4 039 | 33,5° | less 30° |
| Roof over the axle | 649 | 33,1° | less 20° |
| Side paw | 1 266 | 39,8° | less 20° |
| Sleeve on the barrel | 389 | 33,7° | less 20° |
| Paws of the top | 8 | 43,6° | less 20° |

- **Flip-up** the legs are the largest angle between the planes of its two triangles, from 0 to 90°. It's flat on a leaf 0°. The worst card of each role.
- **Wings** triangles: A triangle opens a new group if its plane is 30° or more from the first plane of each previous group. The leading escape at the end of the branch has three of them: two wings of the vault and a wing across. Without the third wing, the measure gives two - one turn for this is not enough, the vault itself gives two 56–80°.
- **The bunch rule.** The cluster - cards with the total number of the cluster; the scent of the earth (is nearer to its and) its sleeves, (and its sleeves). The cluster measures the number of shoots, the greatest angle between the planes of its two shoots and the greatest angle between its two ridges. Once in each cluster there are two shoots in different planes and two ridges in different directions, on neither side it does not lie in one leaf. The table below is the worst cluster of each species.
- **Axis shelter.** The axis of each living branch is taken by points through 0,1 m from 30 % of its length to the end; the sleeve is nearer to the sleeve, and the sleeve is nearer to the sleeve. The point is covered if, when viewed strictly from above, the card of the same branch lies not lower than in 1 cm above the top of the cortex in this place and the coverage of the atlas there is continuous. A card that passes through a branch—above the center of the axis, but not above the crust—the axis does not cover the axis. Hidden 93,8 % of 3 568 points at limit 90 %; worst-branched — 60 %. The roof, sunk into the branch, gives 82–84 %.

| The cluster | How many | Shootings | The planes of shoots, the worst | The ridges of the shoots, the worst | Limit |
|---|---|---|---|---|---|
| Hanging paw | 1 065 | 3–5, average 3,79; everything 4 039 | 35,1° | 27,2° | 3–5 ridges, the plane is not less than 25°, the ridges are not less 20° |
| Brush at the end of the branch | 235 | 3–4, average 3,51; everything 824 | 23,0° | 57,7° | 3–4 ridges, plane not less than 10°, ridges not less 45° |

The brush has a limit on the planes below: its leading escape itself carries three wings, and neighboring shoots diverge to the sides - it has a stricter limit on the ridges. The rules are tested on nine grains (five firs of sample and grain 1–4): no violations, the worst planes of hanging clusters are 29,8–35,1°, ridges — 26,5–28,4°; the hand has 17,9–31,6° and 54,4–58,5°.

 `COLOR_0`: the R = G = B = 0 and A = 255 at all 435 tops;  239 branches and knots 239 of their phases, R grows along the branch from zero at the trunk correlation (with a length not lower than the previous one 0,999); all 7 175 cards have a phase of their branch one vertex-cut with B = 0 on the branch axis (not further than 2,9 cm from it) B = 255 on the free edge and top with B in between - the jitter builds up rather than being turned on by a step; each 38 745 card triangle is recorded once (in pair mode all 38 745 pairs are in whole); openness A increases from trunk to crown contour (correlation 0,95).

The [`test_fir_tree.py`](../../../../scripts/content/mesh3d/blender/test_fir_tree.py) test collects spruce without Blender and holds size, budget, density, layout, plane reversal by roles, three wings of lead shoot, cluster rule and axle shelter. Separately checks that the flat card measures as 0° and one wing, the branch away from its card - as naked, and the card inside the branch or on the bark without a gap axis does not cover. Two generator damages drop the rules (debt #1489): roof recessed into a branch (`rise = 0`, cutting on the)axis, gives cover below 86 per cent at the limit 90 %; the third-winged escape gives two wings at the limit of three.

### Paw-editing circle

The first type of the leading did not take: the drawing of the paw is flat, like a fern; card-- flat-leaf; the axes of the branches are light and straight; the sun is brighter and greener than the sun.

![It was](shots/boughs-before-after.jpg)

On the left is the `fir-probe-1` set, on the right is `fir-probe-2`: same seats, grains and cameras, noon, one run of [`fir-probe.bench`](../../../../scripts/bench/fir-probe.bench) per day Ryzen, 2560 × 1440.

**What's done and why**

- **Paw drawing.** Shoots with needles around, hanging lateral branches, shadow between shoots and normal from the present height - in the satin, as described above.
- **The size of the sheet has not changed, the layout is different.** 2048 px left, density raised from 700 to 1000 px per meter, paw nine instead of seven, each smaller and in size of its card. Reason: c 5 screen 1440p grant 215 px metre. The pickle on it is less than a pixel for any sheet, and the escape thickness of 3 cm is 6 pixels.  4096 px sheet would add four times memory and a detail that is not visible with 5 m.
- **The drawing is made of openwork.** The first attempt – a dense paw with a solid coating inside the circuit – gave the render "green paper": the card was read with a solid plate, whatever was drawn on it. The paw is reassembled by annual nodes: thick shoots with a Christmas tree and the gaps between them. Sheet coverage fell from 25,3 to 18,2 %.
- **Burn-- on Mac.** Atlas is considered to be about 25 seconds (Cycles, 48 passages), therefore the queue Ryzen no-do.
- **Cards and branches** — vault, fold, third wing, roof over axis and normal branches, as in "What is built".
- **Color: First reason.**  `translucency: 0` vs. `0.35` on the same set median and light 10 % ate with 5 m – `(26, 34, 37)` and `(94, 108, 86)` vs. `(26, 34, 38)` and `(93, 108, 86)`. It's not about light. In the old atlas, the light tenth part was 1,8–2,1 times lighter than the average: the young growth is twice lighter than needles and light twigs. Now the increase is lighter in 1,3 times, the twigs are darker than the needles, the lights are pressed when packing; the average color of the needles is `(31, 38, 24)` instead of `(33, 40, 23)`.

**What you see in pairs** — I saw it. Footage of this circle remained on the sheet above;  `game-*.jpg` files now carry frames [bunches](#grapes-of-paws).

- **5 m.** There is no fern: the tiers are read spruce, with branches hanging fringe twigs, between tiers of shadow. There are no light sticks over your paws. The needles are darker and greyer. But single large hanging paws, facing the camera (top of the middle of the frame), are read with a flat pointed pen. The illuminated card is a flat bright spot with a jagged edge: the volume of needles around the shoot with 5 m is not visible, only the openwork is visible.
- **2 uh, up.** No sheets to the camera. Large hanging paws in the sun - pale flat feathers: the face plane of the card is read.
- **3 uh, side paw.** The axis is dark and lies under the roof of the shoots, branches hang from it, the vault gives branches thickness. The cards themselves are cutouts with blurred needles; on the wings at a sliding angle, the drawing stretches in stripes.
- **30 m.** The fir is read with fir, as before; the contour is slightly more ragged, the top is less frequent. Same tone.

**Bottom line: part.** Fern, rib-leaf and light axles gone. The volume of needles with 5 m paws did not get: a large hanging paw is still read flat. One round, no further selection. What's the point:

- **Light engine.** The card is illuminated by one normal on both sides and in its entirety: the escape does not cast a shadow on the neighboring one. The baked shadow gives a difference in the picture about 1,3 times, and the sun versus the shadow in the frame - about 3,4 times (light 10 % `(89, 105, 86)` at median `(24, 31, 36)`). Therefore, in the sun, the card is a flat bright spot, in the shade - a flat dark one, and the volume that light draws in life is not readable. Normal from height with 5 m is averaged by texture levels.
- **Number of cards.** Hanging paw 0,9 × 0,44 m - one picture on three wings. To become a cluster, it must be typed from three or four small shoots at different angles: in rough account it is about 13 000 drawn triangles over budget 50 000. Bilateral materials would be released 20 337. Made by the second round — ["Grapes of paws"](#grapes-of-paws).
- **Atlas doesn't stop:** squirrel 5 m the screen does not show any 2048nor 4096 px.

**Color in the footage** (sRGB; areas rough, sky subtracted; "was" and "became" in the same areas, so the numbers was "slightly" different from the first table below):

| What | Median, it was | Light 10 %, was | Median, it's become | Light 10 %, became |
|---|---|---|---|---|
| Spruce A with 30 m | `(21, 28, 39)` | `(74, 89, 85)` | `(22, 30, 39)` | `(70, 86, 86)` |
| Eat the original in the same frame | `(21, 33, 48)` | `(61, 77, 61)` | `(21, 33, 48)` | `(61, 77, 61)` |
| Spruce A with 5 m, all crown with edge | `(26, 34, 38)` | `(93, 108, 86)` | `(24, 31, 36)` | `(89, 105, 86)` |
| Spruce A with 5 m, mid-crown | `(21, 28, 34)` | `(85, 97, 70)` | `(19, 26, 33)` | `(77, 91, 68)` |
| Paw in the sun with 3 m | `(46, 54, 42)` | `(138, 149, 101)` | `(21, 27, 32)` | `(115, 131, 87)` |
| Target with 5 m | `(22–27, 30–35, 34–40)` | lighter `(80, 92, 80)` | | |
| Measurement of the original scene | `(22, 29, 34)` | `(58, 71, 78)` | | |

- **Lights target not reached.** Across the crown, the light 10 % became darker at the 3–4 unit and remained above the target at the end of the year 9–13. In the middle of the crown, without an edge against the background of the sky and neighboring trees, red and green lay on the target, but there is not much blue: the needles in the sun are still olive and greener than the measurement. Median all over crown in target.
- **A frame with 3 m** compares different legs: the geometry is different, and more shadows got into the frame "became"; hence the dark median. The lights there fell on the 14–23 units - near the light tips of the shoots were visible separately.
- ** 30 m** spruce has not darkened: the median on 1–2 units is lighter than the previous one. It is within the original firs from the first table (from `(17, 25, 37)` to `(23, 33, 48)`); they ate on the rock in this area blue and slightly lighter on the median - they are further and in the haze.
- **Why the lights are still there.** The atlas gave a small part: with 5 m the texture is averaged, and the light 10 % of the frame is the average color of needles under direct sun on cards whose normals look upwards. Estimate, not measured: to put the entire crown in the target, the middle color must be darkened by about a quarter, and the median will go to `(21, 27, 32)`, below its goal. Both goals do not meet in the present light. The shade gives an olive medium color and warm sun; measurement of the scene is taken from a distant spruce, which paints the sky.

### Grapes of paws

The second and last round of paw editing, 2026-11-17. After the first round, the large hanging paw was read with a flat pointed pen: one picture of 0,9 × 0,44 m on three wings. Bilateral materials have freed the triangles of the doubles, and the paw is assembled by a bunch of small shoots.

![It was and is: grapes](shots/clusters-before-after.jpg)

On the left is the `fir-probe-3` set, on the right is `fir-probe-4`: same seats, grains, scales and cameras, noon, rays as default, one run of [`fir-probe.bench`](../../../../scripts/bench/fir-probe.bench) on the right Ryzen, 2560 × 1440. Pairs from top to bottom: 5 m, 2 m up, paw side to side with 3 m, 30 m, row of firs.

**What's done and why**

- **Hanging paw is a bunch** from 3–5 shoots, end branch - brush from lead escape and 2–3 shoots near; as they stand - in ["What was built"](#what-was-built). The skeleton ate and everything that was before the clusters, from the grain of the former: the case of shoots of clusters goes its own stream.
- **atlas** complemented by six narrow shoots of three sizes.  2048 px and 1000 px per metre old images untouched; the average color and light tenth of the leaf have not changed.
- **The end fan is also rebuilt.** In the first frames of the bunches, it remained the only large sheet next to them (picture up to 1,0 × 0,7 m) and with 2 m was read by pen. Now it's a brush. The roof above the axis is left as it was: from the side it is read by a number of short shoots and does not argue with clusters.
- **How many shoots.** 3–5,  3,79: This is the budget ceiling. Spruce A - 45 167 triangles from 48 000, the largest spruce sample — 46 318.
- **Share of normal.** The shoots have normal clusters - 40 % of the crown shell and 60 % of its own; the other cards are 65 % and 35 %. Three runs were shot: the proportion of the shell 0,65 (clusters without brushes), 0,4 and 0,15 (one geometry, with brushes). The frames are almost the same: the average pixel difference between 0,4 and 0,15 — 0,5 level from 255 s 5 m 1,2 s 2 m 0,8 side with 3 m and 0,1 s 30 m; the average brightness and its scope in the areas coincide with 0,5. Selected 0,4: with 2 m in clusters visible illuminated and semi-dark shoots, with 30 m crown - the same mass. A smaller share of the shell of visible gain did not give.
- **`same` or `flip`.** Same set removed from `"two_sided": "flip"`. Spruce became darker and squarer: the average brightness of the crown with 5 m 40,6 → 37,1, the swing between light and dark 10 % 58,6 → 49,8; with 30 m 36,4 → 34,4 and 36,1 → 31,6; side-foot 45,9 → 41,8; with 2 m 53,4 → 49,5. Reason: The normal card is mixed with the crown shell and looks outward and upwards. `flip` each card, seen from the inside out or below, turns it inward and downward, from the sun and sky. Left behind `same`.

**What you see in pairs** — I watched the full picture "myself": [5 m](shots/game-near.jpg), [2 m](shots/game-close.jpg), [side-foot](shots/game-bough.jpg), [30 m](shots/game-far.jpg).

- **5 m.** It was: with branches facing the camera hang large pointed feathers. Steel: paw - a bunch of narrow shoots at different angles, crown is smaller and bushyer, contour is more prickly, the middle is slightly darker. One plane with a pointed contour, the hanging paw is not readable. But the end of the branch pointed at the camera still shows the leading escape feather about 0,4 m wide.
- **2 uh, up.** The large flat feather in the center of the frame (the end fan) became a brush of several shoots: part in the sun, part in the penumbra. Each shoot itself remains a flat picture, and its cut outline is read close to the edge.
- **3 um, sideways.** Hanging feathers became narrow shoots at different angles; part stands ribbed and is visible by a thin line. The roof over the axle reads as before.
- **30 row.** The crown is one mass, loose and colorful did not become; the contour is slightly more prickly, the tone is the same.

**Bottom line: part.** The flat pointed feather of the hanging paws is gone, the paw is read bundle. But the volume is a bundle of flat shoots, not the needles around the escape. The last round, no further selection. What's the point:

- **Light engine.** The proportion of its normal frame almost does not change (numbers above); why light so weakly distinguishes shoots by normal, did not understand - shaders in this task did not touch. The contrast inside the paw gives geometry and shadows: what escape is turned to the sun, which is closed to the neighboring ones. The escape itself is illuminated exactly - one bright or one dark spot.
- **atlas.** Each shoot is a flat picture with a cut outline. With 2 m, the contour is read: there are no needles around the shoot in it and with 2048 px it can not be.
- **Number of escapes.** 3–5 on the paw - budget ceiling 48 000; A bunch of people without levels of detail can not be made.
- **Leading brush escape** facing the camera remains a feather: it is wider than the shoots of the cluster and lies above the axis of the roof.

**Numbers of five oils**, `fir-probe-3` → `fir-probe-4`:

| el | Grain, scale | Triangles | The background in the crown | The gun is open |
|---|---|---|---|---|
| 1 | 33, ×1,2 | 27 334 → 46 318 | 10,8 → 11,2 % | 7,5 → 7,6 % |
| 2 | 21, ×1,1 | 26 626 → 45 192 | 11,6 → 12,2 % | 5,1 → 5,8 % |
| 3 | 48, ×0,8 | 25 916 → 43 740 | 10,9 → 11,3 % | 5,3 → 5,1 % |
| 4 — spruce | 7, ×1,0 | 26 759 → 45 167 | 10,0 → 10,6 % | 4,6 → 5,4 % |
| 5 | 59, ×0,9 | 25 471 → 42 869 | 11,0 → 11,3 % | 8,3 → 7,6 % |

 132 106 → 223 286 triangles. The background in the crown grew at the 0,3–0,6 point - probably the wide paw closed the contour tighter than a bundle of narrow shoots; the 15 % limit is held by all five. The height and the barrel didn't change; spruce width A - 9,54 and 9,31 m vs. 9,48 and 9,44 m. GLB ere A - 2,18 MB vs 1,27 MB.

**Frame time, rough** (one run, without repeating:)step between the 10,4–14,2 ms journal labels in `fir-probe-3` and 12,0–17,6 ms y `fir-probe-4`; all run from 3 453 steps - 41,6 and 46,2 s It's a valuation, not a price tag.

**Color in the footage** (sRGB; the same areas as the first circle, the sky subtracted):

| What | Median, it was | Light 10 %, was | Median, it's become | Light 10 %, became |
|---|---|---|---|---|
| Spruce A with 30 m | `(22, 30, 39)` | `(70, 86, 86)` | `(22, 29, 39)` | `(70, 86, 86)` |
| Eat the original in the same frame | `(21, 33, 48)` | `(61, 77, 61)` | `(21, 33, 48)` | `(61, 77, 61)` |
| Spruce A with 5 m, all crown with edge | `(24, 31, 36)` | `(89, 105, 86)` | `(22, 29, 36)` | `(90, 105, 86)` |
| Paw in the sun with 3 m | `(21, 27, 32)` | `(115, 131, 87)` | `(20, 27, 33)` | `(115, 132, 87)` |
| Lower tiers with 2 m | `(35, 45, 54)` | `(116, 131, 85)` | `(34, 45, 54)` | `(116, 132, 86)` |

The clusters of light did not decrease: the bright 10 % converged with the former to one, with 5 m they are still above the target `(80, 92, 80)`. Only the median with 5 m changed: two units darker in red and green. The shade and the middle color of the atlas did not touch, as it was set: the target on lights with a target on the median does not converge ([why](#paw-editing-circle)).

### In game

 `fir-probe-4` (`fir_set.py probe`, outside git): five spruces with a layer of objects without collision on the northern edge of the meadow east of the tavern, 5–8 m south of the original fir. The layer of objects has no scale, so each size is different GLB. The places, grains and scales are the same as the `fir-probe-1`, `fir-probe-2` and `fir-probe-3`. Previous sets: `fir-probe-2` – paws of the first round of editing, cards in pairs, 232 532 triangle for five oils; `fir-probe-3` — the same food under bilateral material, 132 106; `fir-probe-4` — bunches, 223 286.

| el | Grain | Scope | Height | Triangles | The background in the crown | The gun is open | Axes sheltered |
|---|---|---|---|---|---|---|---|
| 1 | 33 | 1,2 | 21,7 m | 46 318 | 11,2 % | 7,6 % | 93,8 % |
| 2 | 21 | 1,1 | 19,8 m | 45 192 | 12,2 % | 5,8 % | 94,0 % |
| 3 | 48 | 0,8 | 14,4 m | 43 740 | 11,3 % | 5,1 % | 92,9 % |
| 4 — spruce | 7 | 1,0 | 18,1 m | 45 167 | 10,6 % | 5,4 % | 93,8 % |
| 5 | 59 | 0,9 | 16,2 m | 42 869 | 11,3 % | 7,6 % | 93,8 % |

The axes are considered sheltered with a gap of 1 cm above the bark. All five rules of clusters and planes are held; the worst numbers in grains are in ["Numbers"](#figures).

Shooting – [`fir-probe.bench`](../../../../scripts/bench/fir-probe.bench) on Ryzen, noon, 2560 × 1440, in the lull after the gust. The midday sun is in the west (−x) at 57°, so the cameras are looking northeast. Footage below — `fir-probe-4`; silk-foil ["it was | "](#grapes-of-paws).

| 30 m | 5 - from the lower legs |
|---|---|
| ![30 m](shots/game-far.jpg) | ![5 m](shots/game-near.jpg) |

| 2 I'm from the skirt, up into the lower tiers | Paw in the sun side, 3 m |
|---|---|
| ![2 m](shots/game-close.jpg) | ![Paw](shots/game-bough.jpg) |

- **30 m:** spruce A - in the center of the frame between the fir trees of the original on the rock and a large tree on the right; left herr 3. The tree is read by the spruce: tiers hang, the top is one shoot, the trunk is visible only near the ground. The bottom is closed by the stems of grass at the camera.
- **5 nearer** — section ["Grapes of paws"](#grapes-of-paws).
- **First model runs.** The first (2026-11-17, 01:43–01:48) shot shot shots from under the canopy of the large trees of the original and against the sun: spruces were not visible or in the counterlight. Spruces and cameras rearranged under the midday sun, second run (01:55–01:56) gave footage of the first model.
- **Runs of paw-editing circle:** `fir-probe-1` with a fourth camera (07:26 UTC), the same with `translucency: 0` to find the cause of color, `fir-probe-2` (08:09 UTC).
- **Grass-runs:** `fir-probe-3` ("and) `fir-probe-4` ("became"), one at a time; before them, four selection runs on draft sets: the proportion of the shell 0,65, 0,4 and 0,15 and `flip`. Black sets removed.

Color of the first model in the frames of the game (sRGB; the areas are taken rough, the sky is subtracted):

| What | median | Light 10 % |
|---|---|---|
| Spruce A with 30 m | `(22, 30, 40)` | `(78, 92, 86)` |
| Eat the original in the same frame | from `(17, 25, 37)` to `(23, 33, 48)` | from `(46, 56, 54)` to `(93, 96, 83)` |
| Spruce A with 5 m | `(27, 35, 38)` | `(101, 114, 85)` |
| Grass meadows in the sun, medium | `(143, 139, 57)` | — |
| Measurement of the original scene (above) | `(22, 29, 34)` | `(58, 71, 78)` |

### Differences from design

- **Colour.** Palette taken from the measurement of the scene, not from the concept: the average color of needles in the texture of `(31, 38, 24)`, bark above the com — `(74, 64, 56)`. With 30 m spruce stands in the tone of the original fir and measurement. Near the sun, the paws are lighter than the "light" measurement and greener than it – the numbers in the circles of paw editing. Spruce is darker than grass, there is no emerald and blue.
- **Crown density.** The background is visible at 10–11 % contour versus 5 % in the concept. Dark mass is given by the legs of the second order and the sleeve on the trunk; notches between tiers left intentionally - this is an "antiarchetype of cut surface".
- **Width.** In the concept picture, spruce at a height of 18 m would be about 14,6 m wide. The model holds the design table: 9–10 m.
- **paws near.** A paw with a 5 m is a bundle of narrow shoots, not a single feather, but there are no needles around the escape: each shoot is a flat picture, with a 2 m its contour is readable; shooter at the end of the branch facing the camera remains a feather. Reasons are in ["Clusters of paws"](#grapes-of-paws).
- **The gun by the ground** root-legged 0,7 m; the trunk above them - 0,59 m.

### Levels of detail

`fir_set.py probe|forest … --levels` four-strong GLB full-smelling `fir.json`.
`--random-levels` price-sampling. Both regimes are coming down below 400, 200, 100 and
50 pixel. Without a flag, the collector writes only a full spruce.

Level excludes cards with maximum A below the threshold and cards with no visible countdowns in
four horizontal projections and one inclined. Small ones are gathered at the near thresholds
clusters, then adjacent groups of one paw and, at 50 pixels, radial groups in sectors
tiers. The largest card in the group transmits all four bytes of `COLOR_0`, UV and normal. From the bark
the rod is still there, and its section is simplified with distance. Size selection uses full coverage
ate, fines the takeaway for its silhouette and takes into account the color of the atlas. When the radius of the circuit is less than a pixel
after rounding, the selection is guided by the final pixel coating, and the enlarged card
it moves to the center of the joint shoots. First, the budget is checked, then the upper budget is checked
limit given by random level. If the exact clearance goes beyond the tolerance, the collector tries
change the size of the cards already selected and measure them again.

The non-game comparison uses an orthographic projection at the height of the threshold, an alpha-covering mask,
3×3 pixel-per-pixel beam and circuit closure with radius 0,1 m. Tone is the difference in brightness Rec. 709 middle-class
sRGB by visible DDS counting of needles. It's a measurement of the atlas. The brightness of the game frame from
[previous sample](../../../engine/2026-11-16-modern-trees/tree-lod.md#3-video-fly-through-three-rapids)
takes into account lighting and other pixels in the frame of the spruce.

In the lumen columns, the angles are in the order of `+Y`, `−Y`, `+X`, `−X`, `+Y` from above under 30°.
Deviations are calculated from GLB from total spruce A (45 167 triangles). Random levels
grained 4. Four current levels of spruce A reassembled to Ryzen on the commite `027fdc000`.
The full spruce A coincided with the accepted GLB.

| Threshold, pix. | The light is full, % | A light of chance, % | The light of the new, % | Max. deviation of the lumen, p. p., random → new | Tone, %, random → new | Triangles, random new |
|---:|---|---|---|---:|---:|---:|
| 400 | 7,34 / 7,49 / 6,77 / 7,01 / 7,18 | 8,44 / 8,21 / 8,18 / 8,29 / 8,03 | 7,06 / 7,09 / 6,24 / 6,09 / 7,66 | 1,41 → 0,92 | +0,03 → −0,12 | 22 570 → 15 052 |
| 200 | 5,39 / 4,92 / 5,03 / 4,95 / 5,11 | 6,23 / 6,00 / 6,29 / 6,36 / 5,58 | 5,15 / 5,20 / 5,28 / 4,96 / 6,16 | 1,41 → **1,05** | +0,01 → **−0,65** | 11 262 → 5 645 |
| 100 | 4,61 / 4,77 / 4,57 / 4,48 / 5,01 | 5,38 / 4,92 / 5,51 / 5,59 / 5,76 | 4,76 / 5,30 / 3,99 / 3,84 / 4,72 | 1,11 → 0,64 | +0,17 → +0,36 | 5 639 → 2 257 |
| 50 | 0,85 / 0,51 / 0,70 / 0,52 / 0,50 | 0,90 / 0,91 / 0,20 / 0,40 / 0,37 | 1,78 / 1,26 / 0,72 / 1,42 / 0,50 | 0,50 → 0,93 | +0,48 → +0,47 | 1 408 → 1 406 |

| Threshold, pix. | Average RGB is complete, from 255 | Accidental | New |
|---:|---|---|---|
| 400 | 30,43 / 37,79 / 22,71 | 30,44 / 37,80 / 22,72 | 30,41 / 37,74 / 22,68 |
| 200 | 30,43 / 37,79 / 22,71 | 30,45 / 37,78 / 22,72 | 30,30 / 37,52 / 22,53 |
| 100 | 30,41 / 37,77 / 22,69 | 30,48 / 37,83 / 22,75 | 30,48 / 37,92 / 22,78 |
| 50 | 30,40 / 37,75 / 22,70 | 30,55 / 37,93 / 22,82 | 30,45 / 37,96 / 22,78 |

Excessiveness of 1 tolerances is distinguished by p 0,5 %. The 2026-11-18 host accepted
level on 200 pixels as an approximation with deviation of the lumen 1,05 pp and tone −0,65 %.
Maximum deviation of the lumen at a random level - 1,41 p. Number of triangles
decreased from 11 262 to 5 645. Selection complete. On 400 pixels, size adjustment
the lights returned to the previous 15 052 triangles. On 50 pixels, the trunk and 199
 1 406 triangles, the area of the contour in the most different angle
less full-on 5,27 %. On 100 pixels, the area of the contour in the inclined angle is larger
full-on 10,34 %.

For repeating numbers:

```sh
python scripts/content/mesh3d/blender/tree_density.py "$full" --mask scripts/content/mesh3d/blender/fir-boughs-mask.npz \
  --level "$level" --atlas "$atlas" --px 400
```

The finished set is in `~/.local/share/gothic-ai/remaster/trees-fir/lod-designed/fir-probe-4/`.
On Ryzen, four levels of the fifth spruce are collected. SHA-256 the other 16 levels are equal to
and after assembly. All five are complete GLB six DDS matched with the received files.
glTF Validator takes 20 levels without error or warning. `tree_check.py` check out
five full firs and all 20 levels according to their initial GLB.

For comparison, the original clip with random levels is used
`~/.local/share/gothic-ai/remaster/trees-fir/lod4/lod-fly.mp4` (1440 staff, 30 personnel/s).
On the trajectory of `fir-lod.bench` and the box full ate the estimated frames of shifts on the thresholds
400, 200, 100 and 50 pixels – 160, 387, 750 and 1182 respectively, numbered from zero.
Shooting a new span, gluing and a sheet of pairs are postponed by the task limit.

### Limitations

- A full spruce weighs 43–46 thousand triangles. For far-flung views, the assembler can add four levels. The Imposter and the General Measurement of Prices remain in [tree-plane](../../../../docs/trees-plan.md).
- Selection of paws completed with the second round. What didn’t fit (flat escape close, lead pen escape, light with 5 m), rests on the engine light, atlas and budget, not the number of the generator: the next step here is the user’s decision, not the third circle.
- Openness of the crown (A) engine reads with 2026-11-17: crown depth is darker, up to a quarter of light ([crownlight](../../../engine/2026-11-16-modern-trees/crown-light.md)). The numbers and frames of this note have been taken before. With 30 m, the middle of the silhouette darkens stronger than the edges: A is considered by the distance from the axis, not by how much needles close the point.
-  `wind`, `flutter` and `translucency` are the first and have not changed. Wind motion is filmed by clips 2026-11-18 ([lap-up](../../../engine/2026-11-16-modern-trees/tree-wind.md#3-circle-of-movement)): the user did not take the previous movement, the rule of branches and needles in the engine is reworked - the gust goes along the crown from the windward side the paw is pressed in the wind on the course along its length (lower 4,6 m - on 22–55 cm, upper 1 m - on 2–5 cm), the needles tremble spots behind the front, in the lull the crown almost stands. The new movement the user took on the clips 2026-11-18; the look of eating with the crown light he took 2026-11-17. What was bad: with 30 m, the paws are almost invisible, after a gust of the paw returns without swinging; as the scattering of one cluster walks relative to each other, not separately measured.
- The sample is without collision and next to the firs of the original; replacing the Trees of the World is a Separate Task.
- Spruce B and age variations not built.

### How to reproduce

```sh
B=/Applications/Blender.app/Contents/MacOS/Blender
D=scripts/content/mesh3d/blender
U="uv run --no-project --with numpy --with pillow --with scipy python"
$B -b --factory-startup --python-exit-code 1 -P $D/fir_boughs.py -- --out $WORK/boughs
$B -b --factory-startup --python-exit-code 1 -P $D/fir_bark.py -- --out $WORK/bark
$U scripts/content/fir_set.py textures --boughs $WORK/boughs --bark $WORK/bark --out $WORK/tex
$B -b --factory-startup --python-exit-code 1 -P $D/fir.py -- --out $WORK/fir-a
$B -b --factory-startup --python-exit-code 1 -P $D/fir_views.py -- --glb $WORK/fir-a/fir-a.glb --out $WORK/views \
  --boughs $WORK/tex/boughs.png --boughs-normal $WORK/tex/boughs-normal.png \
  --bark $WORK/tex/bark.png --bark-normal $WORK/tex/bark-normal.png
$U scripts/content/fir_set.py probe fir-probe-4 --textures $WORK/tex
JIVAT_CONTENT=$HOME/.local/share/gothic-ai/remaster/trees-fir/fir-probe-4 TEMPEST_WINDOW_SIZE=2560x1440 \
  BENCH_HOST=ryzen scripts/bench.sh fir-probe /absolute/out
```

`$WORK` — escapism git. `fir.py` without Blender (`python fir.py --out …`) it is written the same way `.blend`. The mask of the atlas covering for the density and shelter of the axes lies in git: [`fir-boughs-mask.npz`](../../../../scripts/content/mesh3d/blender/fir-boughs-mask.npz); after the atlas is reassembled, it is copied from `$WORK/tex/boughs-mask.npz`. `probe` does not write over the finished set: a new set needs a new name.
