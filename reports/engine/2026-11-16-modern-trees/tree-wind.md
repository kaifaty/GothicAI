# The Wind of the Tree: The Standard and What is Built

Date: 2026-11-16, built 2026-11-17.  1 [engine-work](engine-plan.md): Data at the Top of its GLB and `"anchor": "tree"` Mode `foliage`.

## 1. Standard of movement

The standard is assembled before the code. Rule numbers in 2 are derived from it.

### What is measured on real trees

| What | Number | Source | How tested |
|---|---|---|---|
| Own frequency of the coniferous trunk | `f0 = 0,0948 + 3,4317 · DBH/H²` Hz (DBH - diameter at breast height in cm, H - height in m); 602 tree, 8 species | Moore, Maguire 2004 [1] | linkage; coefficients - for the search, the full text is closed. With DBH in cm and H in m, the formula gives the measured 0,26–0,56 Hz from the rows below, with other units not |
| Conifers swing like a console beam, one own frequency main | 603 tree-line, R² = 0,77 | Jackson etc. 2019 [2] | text |
| The frequency drops with altitude, strongest from 5 to 20 m | — | Jackson etc. 2021 [3] | text |
| Examples of frequencies | verb 0,26 Hz; maple in winter 0,50–0,56 Hz | [2], [4] | text; search |
| Attenuation |  8,6 ± 2,2 % in summer, 3,9 ± 1,3 % in winter | [2] | text |
| Swinging in a rush | no resonance; large swing is dialed over the 2–3 period | wind-work [5] | search; author and year not confirmed |
| Deflection of the barrel in the wind 4–8 m / s | pine trees 9,5 m and 13,5 m: up to 2 cm and up to 5 cm at mid-crown height | Peltola etc. 1993, by [6] | text [6] |
| Swinging from wind speed | `σ ∝ I · U²`: the scale grows as a square of average speed (I - turbulence, 10–12 %) | Cardona, Dabiri 2022 [6] | text |
| Large branches | the frequency is almost the same as that of the (whole tree) | Spatz etc. 2007 [7] | abstract |
| Senior branch | the higher the order of the branch, the higher its frequency | Rodriguez etc. 2012 [8] | abstract |
| The leaf shaking | aspen: 3–5 Hz at 2–4 m/s; peak of the 1–2 Hz crown spectrum, movement is up to 10 Hz; torsion of one sheet 6 ± 1 Hz | [9] | search |
| What moves in what wind | weak wind - leaf trembles; stronger - branches swing gusts, the leaf goes with them | [9] | search |
| Beaufort scale, land | 2 score (1,6–3,3 m / s) - leaves rustling; 3 (3,4–5,4) — leaves and thin branches in constant motion; 4 (5,5–7,9) — rock branch-branch; 5 (8,0–10,7) — rock slender-barrel; 6 (10,8–13,8) — swaying fat bitches; 7 (13,9–17,1) — tree-tree | NOAA [10] | search |

The numbers on the tremors of needles and the frequencies of branches spruce in the sources were not found. They are given the number of aspen and the rule "of branch faster than trunk".

### What this implies for the 12 m and 30 m tree

Proportions are forest, height to diameter about 62: spruce 12 m with a trunk 20 cm and spruce 30 m with a trunk 48 cm.  `DBH/H² = 1,61/H`, and frequency depends only on altitude: `f0 = 0,0948 + 5,535/H`.

| | Spruce 12 m | Spruce 30 m |
|---|---|---|
| stem frequency | 0,56 Hz, period 1,8 s | 0,28 Hz, period 3,6 s |
| How long does it take to swing after a push (attenuation 4–9 %) | 2–4 period: 4–7 s | 2–4 period: 7–14 s |
| Deflection of the top in the wind of the world in the lull (1,55–2,85 m / s) | 0,4–1,3 cm | 1–5 cm |
| Deflection of the top during the gust of the world (5,65 m / s) | about 5 cm, 0,4 % height | 11–18 see, 0,4–0,6 % height |
| Deflection of the top at 7 points (16 m / s) | about 36 cm, 3 % height | 0,9–1,5 m, 3–5 % height |
| First-order branches | 0,6–1,5 Hz | 0,3–0,8 Hz |
| Leaf and escape | 2–5 Hz, edge goes on 0,5–2 cm | the size of the leaf does not depend on the height of the tree |

How deviations are received. Pine 13,5 m gives up to 5 cm in the middle of the crown at 8 m/s. The shape of the beam beam is the square of the height, the middle of the crown at 0,7 height, so the top goes twice as far: 10 cm, 0,74 % height. Then the scale is recalculated by the square of speed. For 30 m measurements, there was no deviation: the lower number is the same proportion of height, the upper one is a margin for the fact that the tall tree is softer (frequency is half lower). It's an estimate, not a measurement.

**The gust against the calm.** Wind of the world - from 1,55 to 5,65 m / s, gust once in 19 s This is a 2 score in the lull and the lower edge of the 4 score in the gust. A real tree with such a wind almost does not swing with the trunk: in the lull the leaf rustles, in a rush thin branches walk. The range between calm and gust varies by 4–13 times (square speed). Movement is not a pendulum: the trunk follows the wind, and its own swing lies on top and goes out for the 2–4 period.

### What we're playing with

1. **The calm is like life.** The trunk deviates by a fraction of a percent of height, the branches almost stand, the leaf trembles.
2. **Gust - like a real tree at 7 points** ("tree trunks swinging"): the top goes to 3 % height. That’s five to seven times more than the true 5,65 m/s wind. The reason is the same as [leafy](../2026-11-14-living-foliage/README.md): the gust in the game - the event, the grass and bundles already read it as a strong wind, and the tree that is standing in a rush looks dead. The `wind` field of recording material multiplies tilt and swing if the content needs to be otherwise.
3. **Frequency - like life:** trunk by the formula from height, branch in 1,6–2,8 times faster than trunk, sheet 2,6 and 3,8 Hz.
4. **The ratio of gust to lull - the square of speed**, as the head `FoliageWind::pressure`: 0,075–0,25 in the lull, 1 in the gust.

### Sources

1. Moore J. R., Maguire D. A. Natural sway frequencies and damping ratios of trees: concepts, review and synthesis of previous studies. Trees 18 (2004), 195–203. <https://link.springer.com/article/10.1007/s00468-003-0295-6>
2. Jackson T. etc. An architectural understanding of natural sway frequencies in trees. J. R. Soc. Interface 16 (2019). <https://discovery.ucl.ac.uk/id/eprint/10078184/>
3. Jackson T. etc. The motion of trees in the wind: a data synthesis. Biogeosciences 18 (2021), 4059–4072. <https://bg.copernicus.org/articles/18/4059/2021/>
4. Dendrobiology 64 (2010), 37–42. <https://www.idpan.poznan.pl/images/stories/dendrobiology/vol64/64_37_42.pdf>
5. An assessment of the static and dynamic factors involved in windthrow. Forestry. <https://scilit.com/publications/111bce5f8d3a90c4b4ebbec44141c1d3>
6. Cardona J. L., Dabiri J. O. Wind speed inference from environmental flow–structure interactions. Part 2. Flow 2 (2022), E1. <https://doi.org/10.1017/flo.2021.15>
7. Spatz H.-C., Brüchert F., Pfisterer J. Multiple resonance damping or how do trees escape dangerously large oscillations? Am. J. Bot. 94 (2007), 1603–1611. <https://pubmed.ncbi.nlm.nih.gov/17938116/>
8. Rodriguez M. etc. The multimodal dynamics of a walnut tree: experiments and models. J. Appl. Mech. 79 (2012). <https://doi.org/10.1115/1.4005553>
9. Articles on aspen leaf tremors: <https://pmc.ncbi.nlm.nih.gov/articles/PMC5234829/>, <https://pmc.ncbi.nlm.nih.gov/articles/PMC6000177/>
10. NOAA. Land Beaufort Scale. <https://www.ncei.noaa.gov/sites/default/files/2021-09/Land_Beaufort_Scale.pdf>

How to solve the same games (Crysis, Horizon, SpeedTree) — [`research/tree_tech.md`](research/tree_tech.md), section D.

## 2. What was built

The material with the `"foliage": {"anchor": "tree"}` field swings like a tree: the trunk leans at the wind and swings at its frequency, the branch is squeezed by a gust that goes along the crown with a wave from the windward side, the needle trembles with spots behind its front. That the top is a trunk, branch or leaf, says the color of the top of its GLB (`COLOR_0`).  `line` mode for bundles and grass system untouched.

### Data at the top

`COLOR_0`  GLB reaches `Resources::Vertex::color` as recorded, without the range: R in the minor byte, further G, B, A. RGB without alpha gets A = 1. Mesh without `COLOR_0` gets the old units. The size of the summit has not changed.

| Canal | Meaning | Who reads |
|---|---|---|
| R | branch weight: 0 at the trunk, 1 at the end of the branch | wind-breath |
| G | branch-phase, one per branch | wind-breath |
| B | weight of leaf tremors: 0 at the stalk, 1 at the free edge | wind-breath |
| A | crown-openness | nobody; wait 3 |

### Rule of the road

The tree stands in the axes of its mesh: the root at the beginning of coordinates, the trunk along the +Y. The height is taken on the box of the whole mesh, so the bark and leaves of one tree bend like one body. The size of the tree and the size of the tree are;  `wind` field records multiply them, `flutter` field - sheet tremors.

| Part part | What it does | Figures |
|---|---|---|
| Gun, tilt | it's going after the wind, it's growing like a square of height, and the distance of the point from the root is being maintained | top at peak of gust - 3 % height (36 cm at spruce 12 m) |
| Gun, swing | around the slope, at two close frequencies with a beat of once in 15–30 s |  0,1 % height without pressure and up to 0,8 % at peak; across the wind -- 0,35 from this |
| stem frequency | `0,0948 + 5,535 / H(м)` Hz, height from 3 to 60 m; trees of the same height diverge by ±10 % in place | 0,56 Hz at 12 m, 0,28 Hz at 30 m |
| Branch, weight R | the wind pushes it down the wind and holds it while the gust blows; back against the wind, she doesn't go away; it doesn't stretch along itself | the end of the paw length L is inferior to `0,08 · L · √(L / 4,6 м)`: 37 cm at 4,6 m 11 cm at 2 m, 3,7 cm at 1 m; around it goes on ±50 %; in the lull, no more than a third |
| Length of branch | from the top: the distance from the axis of the trunk divided by R | no new channel needed |
| Branch, vertical | a consequence of the same pressure: leeward paw rises, windward paw falls, lateral paw remains at its height | 0,6 windward |
| Branch frequency | four-wave; the paw takes two or three adjacent in its length | 0,28, 0,48, 0,78  1,38 Hz: long paw goes on 0,3–0,5 Hz, short paw goes on 0,8–1,4 Hz |
| Needles, weight B | free edge shaking up and down and across the wind, spots behind the front of the gust, stronger on the outer third of the paw | up to 2 cm at peak gust, up to 0,5 cm at lull; 2,6  3,8 Hz; the height of the tree does not depend on |
| SUCK | the running front of the world: the trunk - in the place of a tree, a branch and needles - in the place of the top | 5 m/s along +Z; a crown with a width of 9 m passes 1,8 s |

All the numbers are in `common/graphics/foliagetree.h` and repeated `shader/materials/foliage_tree.glsl`; you need to change them in both files at once.

The same function works in the main aisle, in shadows and for the past frame TAA. The past frame takes the front of the past frame. The cutoff box grows along the top: `высота × wind × 0,127 + flutter × 2,8 см` — 1,55 m at spruce 12 m. An object with wood material does not receive the old shear of the entire object from the wind (`MeshObjects::Mesh::setWind`).

### Files

| What | Location |
|---|---|
| Numbers, rule on the processor, box stock | `Jivat/common/graphics/foliagetree.h` |
| Same thing in the top shader | `Jivat/shader/materials/foliage_tree.glsl`, challenge — `vertex_process.glsl` |
| Reading `COLOR_0` | `Jivat/common/gltfmeshcolor.*`, call - `Resources::loadVisualMesh`, laying at the top — `PackedMesh` |
| Discussion `anchor` | `Jivat/common/resources_textures.cpp` |
| Tests | `Jivat/tests/foliage_tree_test.h` (target `gothic-material-texture-test`), `Jivat/tests/mesh_gltf_color.h` (target `gothic-mesh-gltf-test`) |
| Testing | `scripts/content/tree_wind_probe.py`, `scripts/bench/tree-wind-probe.bench` |
| Clips of the spruce gust A | `scripts/bench/fir-wind.bench` |

Former switch: `[INTERNAL] foliage=0`, for test benchs — `JIVAT_FOLIAGE=0|wind|light`.

### What happened differently than in the project

1. **`COLOR_0` reading a separate file, not a downloader.** `gltfmesh.cpp`  `asset/staticmesh.h` is part of the database's imprint: editing any of them would force everyone to re-import the database for the sake of data that is not in the database. Therefore, `gltfmeshcolor.cpp` passes through the same GLB bytes in the order of the bootloader for the second time and gives one color to the top. Base prints unchanged. Price is a copy of the order of the bypass: if the downloader changes the order, the reader must change with him. The number of vertices are checked with the mix, so when the tree diverges, it is drawn without flowers and an error occurs in the journal, and another color does not fall on the top. Debt is written in [#1482](https://github.com/kaifaty/GothicAI/issues/1482).
2. **There are six different types of fish, not one.** The row shows that the neighboring trees are swaying out of step.
3. **There's a frame in the script `shade`.** The sun in 10:00 stands behind the far camera, shadows go east down the slope, and from a distant view they are not visible. Shadows are filmed by a third camera - from the east, from under the crown of the original tree.

### Sample frames

Ryzen, 2560×1440, 10:00,  `tree-wind-probe-1` set: six firs on a 12 m (1944 triangle each) per pilot's meadow. On the left is peace (`JIVAT_FOLIAGE=0`), on the right is peak gust. Wind blows along +Z: in the far left, in the form of shadows to the right.

![Distant view: peace and peak gust](shots/tree-wind-far.jpg)

`far`, 26 from the first spruce. The tops of the six firs went left on 12–14 pixels (−13, −14, −13, −12, −12, −12), is about 0,3 m at 42 pixels per meter. The peak of this gust is 4,4 m / s from 5,65. In the lull after the gust (`far-lull`), the tops stand in 0–2 pixels from rest. The thighs of the branches are shifted less than the top, the trunk near the ground stands.

![Shadows: peace and peak gust](shots/tree-wind-shade.jpg)

`shade`, eastwards to spruce, peak gust 5,6 m/s. The end of the shadow of the spruce (41550, 380), near the camera, went to the right on the 58 pixels and down on the camera 18; end of the shadow of the first spruce (41300, 0) - to the right on 43 and down on the 3. The shadow is tilted with the spruce.

The frames are taken before the twig movement (section 3); the barrel hasn't changed since. Motion judged by clips `fir-wind.bench`: the type of movement is taken by the user eye.

### Checks

- `gothic-material-texture-test`  Ryzen — 855 093 statements, all passed. `foliageTreeMaths`:
  - barrel root; barrel length; bark and foliage go the same way at one point;  R = 0  B = 0 top only comes with a barrel; the Turned Tree Slopes in the Wind of the World; neighbouring trees out of step;
  - branch: the gust comes to the leeward branch later than to the windward branch (6 m in wind - 0,8–1,6 s); shorter branch is smaller and more frequent; wind-wind-line; the windward end rises, the windward ends fall; c the calm stroke of the branch and the trembling of the needles - no more 0,35 from the turn to the impulse;
  - the needles at the trunk and on the top shake less than at the end of the paw;
  - no top goes beyond the box's supply; in the tree 60 m with branches longer than 7,2 m and a crown wider than 0,3 height, the branch does not go beyond its share of the reserve; equal tics give equal response; the last frame stands where it was held by the front of the last frame; bundle responds as before.

  `foliageTreeRecords` — scribbling.
- `gothic-mesh-gltf-test`  Ryzen — 9 846 statements, all passed: `COLOR_0` reaches the top, the mesh without it gets units, bypassing out of step with the loader color does not put.
- `glslangValidator` — 230 shader options, failures 0.

### Limitations

- The root of the tree should lie at the beginning of the coordinates of the mesh, the trunk should go along +Y. The tree tilted in the model bends from the axis of the mesh, not from its trunk.
- The frequency is taken from the height of the mesh with the proportions of the forest coniferous tree. The thickness of the trunk and the breed the rule does not know.
- The branch has no support: it shifts with the weight of R, rather than rotating around the base. On a long branch, this is seen as a shift, not a curve.
- Rules have no memory: branch position is a function of time and place. Therefore, after a gust, the branch returns for pressure, and does not make the swings around rest.
- The length of the branch is estimated by the distance from the axis of the trunk. A branch that grows steeply upwards has a low grade and walks less than it should.
- Bark and foliage only go together if their records have the same meaning `wind`. Bark for the tree mode needs a record with your maps in `materials.json`.
- The scale of the object in the layer of objects is not specified, so trees of different heights are different mixtures.
- Ray tracing and GI see the tree as fixed as living foliage.
- The primitives of one node and material with the same `POSITION`, `NORMAL` and `TEXCOORD_0` share the vertices, and they do not support different `COLOR_0`: the mesh is drawn without colors, the journal is mistaken.
- The gust in the game on a sweep is the wind in 7 scores, although the wind speed of the world is 4 scores. So decided in the standard: a tree that stands in a rush looks dead.
- The `shade` camera stands under the crown of the original tree, and the tops of the fir trees are closed from it. From above, the slope covers the same crown with a width of 30 m.
- A sample is a rough spruce to check movement. It's not like you can judge a tree.

## 3. Circle of movement

Date: 2026-11-18. The user watched clips of the new spruce (`fir-probe-4`) and did not accept the movement: the directions and scope are unnatural, all branches move at once, as if the wind blows from everywhere. It's the only editing round. First the idea, then the code; what happened - in the "subsections What"happened, Clips" was and"became" "and What remained bad".

### How Spruce Moves in a Gust of 4–6 m/s

| What | Number or rule | Source | How tested |
|---|---|---|---|
| The branch follows the wind, not ringing | dynamic coefficient of 0,98–1,19 in seaside pine: the deviation is almost equal to static from the same head, resonance adds to the 19 % | Sellier, Fourcaud 2009, review [11] | text |
| What's the swinging quenching | internal friction of the tree is less than 5 % of the critical; the main thing is the resistance of needles to the air and the blows of branches against each other | Moore, Maguire 2004 [1]; [11] | abstract; text |
| Attenuation of tree with branches | maple sharp-leaved: 13–17 % of critical, without branches - many times less | [4] | search results, PDF not read |
| A gust is one event for the crown | tree swinging follows coherent gusts over the canopy, not for fine turbulence | report AMS [12] | abstract |
| The gust goes with the wind speed | vortex is carried by the middle stream (Taylor's hypothesis); it is a visible wave in the field and along the line, the stain of inclination runs along with the vortex | generality of meteorology of the boundary layer;  Finnigan 2000 review not re-read | — |
| Big branch | nearly-frequency | Spatz etc. 2007 [7] | abstract |
| Senior branch | the shorter and thinner, the faster | Rodriguez etc. 2012 [8] | abstract |

Measured frequencies and attenuation of the paw ate along its length in the sources were not found. Below is a beam assessment, not a measurement.

**Frequency of paws by length.** Cantilever beam: `f ∝ d / L²`. The branches grow thick with a length of about `d ∝ L^1,5`, then `f ∝ L^−0,5`. Bound - lower paw spruce A (4,6 m) at the frequency of the tree trunk 18 m, 0,40 Hz [7]:

| Paw | Length | Frequency (estimation) |
|---|---|---|
| lower | 4,6 m | 0,4 Hz |
| middle-class | 2 m | 0,6 Hz |
| upper | 1 m | 0,85 Hz |
| top-up | 0,45 m | 1,3 Hz |

**What the eye sees from this.**

1. The gust 5 m/s passes the crown width 9,5 m for 1,9 s The wind pressure of the world increases 2,2 s So, the windward edge of the crown is already squeezed out when the leeward just begins to move: the front is visible.
2. The paw is pressed in the wind, and it is held out while the gust blows (the wind of the world - about 3 s a gust). The turbulence of the gust swings it around this position, but it does not go back against the wind. It is this one-sided movement that says where it is blowing from.
3. After a gust, the paw returns and makes one or two fading swings: attenuation 13–17 % extinguishes the swing three times over the period.
4. The long paw does not keep up with fast vortices and walks wide and slow. Short walks little and often.
5. Vertical is a consequence of the same pressure. The lower legs of the spruce hanging end down. The wind along the leeward paw blows under her and pulls her out: the end rises. He puts his head down, and the end is down. He pulls his side paw down the wind sideways, almost without a vertical.
6. The needles tremble where the air is fast and torn: on the free ends of the paws and in the vortices behind the front. In the lull (2 points) the needles are almost worth it: the needle is short and hard, it is not a leaf of aspen.

### What's wrong with the old rule

Numbers - for spruce A (18,07 m, 239 branches, paws from 4,6 m below to 0,45 m at the top), `wind: 1`, `flutter: 1`.

| What | The old rule | Why is it bad |
|---|---|---|
| When the branch responds | one pressure on the whole tree, at the place of its root; swaying phase - random on the branch | all 239 branches respond in one tick, each in its phase: "wind from all sides". Must be 1,9 from edge to edge of crown |
| Spanning | share of tree height: the end of any branch is inferior to 18 cm and swings by ±11 cm |  0,45 m paw walks on 29 cm - 64 % of its length; paw 4,6 m - by 6 % |
| vertical | its sinus, ±14,5 cm at the end of any branch, the direction of the wind does not depend on the wind | the branches wave up and down on their own |
| The law of time | even sinus 0,64–1,12 Hz (1,6–2,8 trunk frequency), the length of the branch does not depend on the length of the branch; the lull remains 21–36 % of the scale | crown does not freeze and does not respond to the impulse: in the lull, the ends nod at ±3–5 cm without stopping |
| Tremble of needles | 0,75–1,0 cm in lull and 1,5 cm at the peak of the gust, on each card crown | the whole crown ripples at once and almost equally in calm and in a rush |

The analysis of the brief was confirmed by code in all five points.

### New rule

The trunk does not change: the slope of 3 % height at the peak of the gust and the swing at its frequency, the pressure is taken at the place of the tree. The twig and needles change.

1. **Pressure - at the top.** The running front of the world (`foliageFrontAt`, 5 m/s along +Z) is counted for each vertex according to its coordinate in the world, not once per tree. The gust passes spruce A for 1,9 s
2. **The length of the paw is from what is already at the top.** `r` — the distance of the vertex from the axis of the trunk, R - its fraction of the length of the branch, means the length of the paw `L ≈ r / R`. No need for a new channel. At the base of the branch (R < 0,05) the estimate is rough, but the scope there is zero.
3. **The size is from the length of the paw, not the height of the tree.** The end of the paw length L is inferior to `0,08 · L · √(L / 4,6 м)`: 37 cm at the paw 4,6 m 11 cm at 2 m 3,7 cm at 1 m, 1,1 cm at 0,45 m. Along the branch, the deviation grows as a square of R - the shape of the beam bend. The proportion of length does not grow further than the paw 7,2 m, and `r` is taken no more than the height of the tree 0,3: so the stock of the cut-off box remains a fraction of the height.
4. **One move, one signal.** The branch deviation is `размах × s`, where `s = q + 0,5 · e · T`:
   - `q` — top-head, 0–1;
   - `T` — turbulence, from −1 to 1 (point 5);
   - `e` — the largest of the two pressures: now and 1,2 from the back. Turbulence comes along with the front and holds still 1,2 with after the gust - it's a fading swing when returning.

   At the peak of the gust `s` lies between 0,5 and 1,5: the paw is squeezed and swings, but against the wind does not go away.  `q` = 0,075–0,27, and paw stroke is no more than a third of peak.
5. **Turbulence is a traveling wave, not your sinus branch.** Four waves travel the world along +Z at front speed: 0,28, 0,48, 0,78 and 1,38 Hz, lengths 17,6, 10,3, 6,4 and 3,6 m, each slightly side-turned. The paw takes two or three adjacent in its length: 4,6 m - the first two, 1,4 m - the second and third, 0,45 m - the last two. The wave runs along the crown from the windward side to the leeward, so the neighboring paws do not go in step, but one after another. The G phase shifts the wavelengths of the branch no more than ±0,06 of the turn – so that the neighbors do not walk in formation.
6. **Direction.** The wind is on the wind, but not along itself (as before). Vertical - `0,6 × размах × s × (ветер · направление ветки)`: leeward paw rises, windward paw falls, lateral paw remains at its height. The vertical has no sinus.
7. **The shaking of needles - spots behind the front.** Spanning — `2 см × flutter × B × e × пятно × конец`:
   - `пятно` — crest of two fast waves from 5, goes down the crown in the wind;
   - `конец` — 0,3 the trunk and 1 on the outer third of the paw.

   In the lull it is no more than 0,5 cm and only in spots; at the peak - up to 2 cm at the ends of the paws. Frequencies of the same, 2,6 and 3,8 Hz.

### Outcome

The rule is designed, all seven points. The numbers on gluing did not change: the measurements on the clips coincided with the calculation, and what to strengthen should be decided by the (user's "eye see What was left bad").

There's one thing different from design. There is no fading swing after a gust: the rule has no memory. Instead, the turbulence is kept 1,2 after the pressure drops, but at the calm pressure its scope is small, and the branch just returns.

**Calculation by rule** — spruce A (18,07 m), `wind: 1`, `flutter: 1`, full-pressure gust. The course of the end of the paw relative to its base:

| Paw | In a rush | In the lull | Speed of stroke |
|---|---|---|---|
| lower 4,6 m, across the wind | 22–55 cm in wind, vertically to 3 cm | 1–12 cm | 0,3–0,5 Hz |
| lower 4,6 m, windward | end drops to 30 cm, wind to 5 cm | up to 3 cm | 0,3–0,5 Hz |
| lower 4,6 m, leeward | end rises at 6–29 cm, wind to 4 cm | up to 3 cm | 0,3–0,5 Hz |
| middle-class 2 m | 5–16 cm | 0,5–3 cm | 0,8 Hz |
| top- 1 m | 2–5 cm | 0,2–1 cm | 0,8–0,9 Hz |
| at the top of the 0,45 m | 0,6–1,6 cm | up to 0,4 cm | 1,4 Hz |

Needles: up to 2,0 cm at the ends of the paws in gust, up to 0,5 cm in lull. The gust runs from the windward edge of the crown to the leeward (9,2 m) per 1,8 s

The cut-off box stock has grown with 0,106 up to 0,127 tree heights 2,3 I ate A.

### Clips "was" and "became"

 [`fir-wind.bench`](../../../scripts/bench/fir-wind.bench) script, `fir-probe-4`, Ryzen, 1920×1080, noon. Three clips on 20 c, each starting for 3 c to peak gust:

| clip | Wherefore | Peak of gust | Scale on spruce |
|---|---|---|---|
| `wind-far` | 30 m from spruce A | 4,4 m/s | 3,3 pixel |
| `wind-near` | 5 - from the lower legs | 4,8 m/s | 0,55 pixel |
| `wind-bough` | 3 I'm from the paw in the sun, sideways | 5,6 m/s | 0,33 pixel |

The impulses in "was" and "became" the same: the same grain, the same tics. The clips and gluings of "was | became" (1920×540) lie outside git: `~/.local/share/gothic-ai/remaster/trees-fir/wind-clips/{before,after}/` and `side-{far,near,bough}.mp4`.

**Cameras left behind**, because they've taken it "down". They look almost along the wind: the wind goes away from the camera and to the left, and on the screen you can only see 0,57 of the wind. The windward side of the tree was on the right. A camera across the wind would have shown the wave better, but there was no was "for it".

I evaluated the slugs by the frames and measurements on them: the difference in neighboring frames, tracking the paw section, delaying movement between the strips of the crown. The user takes the eye movement: by gluing "it was | became" he accepted it 2026-11-18.

| Measurement | It was | Stallo |
|---|---|---|
| Delayed traffic on the crown, `wind-near`, five lanes from right to left | −0,2…+0,2 c without order: all crown at once | 0 → 0,20 → 0,43 → 0,73 → 0,90 c, in order of the windward edge |
| Same on the paw, `wind-bough`, three lanes | 0 / 0 / 0 s | 0,07 / 0,13 / 0,20 s |
| Middle paw, `wind-bough`, horizontally | once per second goes between rest and 11 cm and back | pressed on 5–13 cm and held 8 s, slowly walking at ±2–2,5 cm (0,3–0,5 Hz); payback 0,7 s |
| Same paw, vertically | ±3–6 cm, not in the stroke of the horizontal | it goes with the horizontal, half of its turn |
| Same paw in the lull | ±3–5 non-stop | up to 1 cm |
| End of lower left paw, `wind-near` | −2  −10 cm alternately, once per second; vertically ±3–5 cm | leave 10 sm 0,9 s, holding on 4–13 sm back to 6,5 s; vertically to 1 cm |
| Moving the frame in a rush and in a lull, `wind-near` | 1,7–3,2 and 1,1 | 0,8–1,2 and 0,4 |
| Same thing, `wind-bough` | 6,6–8,3 and 3,7–4,3 | 1,2–2,6 and 0,5 |
| Same thing, `wind-far` | 0,4 and 0,2 | 0,2 and 0,2 |
| Top of the tree, `wind-far` | 14–20 wind-wise | same thing: the barrel didn't change |

"Motion of the frame" - the average difference in the brightness of neighboring frames (640×360, scale 0–255); it's a measure of how much you move, not centimeters.

**Is the wind direction being read.** With 5 and 3 m – yes: the paws go one way and stand there while the gust blows, back is not waved; the movement starts on the right, on the windward edge, and reaches the left via 0,9 s With 30 m - weak: the gust is read by the inclination of the trunk, as before, and the paws there - 2–3 pixel and slow.

**Are the paws wavering.** Measuring -- yes, the delay increases in order from edge to edge, the movement goes along the crown with spots that change place. But the cameras look along the wind, the wave on the screen is compressed almost twice, and it's a soft transition, not a clearly running lane.

**Did the spruce become dead.** There's a risk. In the lull of the crown is almost worth it: the movement of the frame fell in 2,5–8 times, the middle of the paw walks within a centimeter. So it was planned, but with 30 m lull and gust on the legs are now almost not different - only the trunk distinguishes them.

**Does the needles poke.** No. The whole crown always shimmered before; now the needles tremble in spots in a gust (up to 2 cm) and almost stands at a lull (up to 0,5 cm).

### What's left is bad

1. **With 30 m, the paws are almost invisible in motion.** The course of the 2–3 pixel at the frequency 0,3–0,5 Hz; the only difference between the swelling and the swelling is the. You can increase the proportion of turbulence (`BranchGust`, now 0,5) or the swing (`BranchGive`, 0,08), but this changes the near appearance - to decide by eye.
2. **Return after the rush - without swinging.** The paw comes to rest for 0,7 and stops. The real one makes one or two fade away. To do this, the rule needs a memory or a second, delayed head signal.
3. **In a strong gust, the paw stands long squeezed.** The wind pressure of the world in the gust 5,6 m / s rests on one and is held by 8 s; my paw is pulled out and walking on it all the time ±25 %. It is a property of the pressure curve of the world, common to the grass, not the rules of the tree.
4. **`wind-bough` it starts inside the gust.** The strongest impulse is gaining momentum earlier than for 3 from the peak, and there is no front on this clip - only retention and return.
5. **The top third of the crown comes with a barrel.** Short paws go on 1–5 cm - so on the beam, but on the screen it is not visible, and the top looks whole.
6. **The branch is shifting, not turning** around the base - the previous restriction; during 40–55 cm in the lower paws it is more noticeable than before.
7. **The wave from these cameras is halfway visible** — they look down the wind.

### Storyboards

Footage through 2,5 s, "was" over "became". No movement on the stop frames is visible - they show what was filmed and where from; you gotta judge by clips.

![Far view, spruce A in the center](shots/fir-wind-far.jpg)

![Near view, lower legs with 5 m](shots/fir-wind-near.jpg)

![Paw in the sun with 3 m](shots/fir-wind-bough.jpg)

### Sources for section

11. James K. R. etc. Tree biomechanics literature review: dynamics. Arboriculture & Urban Forestry 40(1), 2014. <https://auf.isa-arbor.com/content/40/1/1>
12. Report of the AMS Conference on Tree Swinging and Coherent Gusts over the Canopy. <https://ams.confex.com/ams/pdfpapers/110669.pdf>

## 4. Distance attenuation

Date: 2026-11-18.  3 [measure](tree-optimization.md#3-procedures) step: In the distance, the tree wind goes out in the levels - first the needles shiver, then the paws move, the last trunk; the tree is painted without wind. The near-movement of 3 does not change.

### Design intent

**How much is it going out.** By the size of the stroke level on the main view screen, in pixels, not by the distance in meters:

```
пикселей = ход уровня, см · K / расстояние до корня дерева, см
K = половина высоты кадра в пикселях / tg(половины вертикального угла зрения)
```

Causes:
- Motion ceases to be visible when it is smaller than a pixel or two, rather than a number of meters. Primary 1080p during 1440p, with ordinary coal and when aiming from a bow (angle already) the threshold in meters is different, in pixels - one.
- The course of the level depends on the height of the tree. Spruce 18 m and Christmas tree 6 m at the same distance swing to different number of pixels; the threshold in meters would have to be set for each breed.
- Price fair: frame 4K pays for the wind further than 1080pBecause he sees him further.

`K` it is taken from the projection and resolution of the main G buffer. For vertical coal 67,5° it 808 pixels per unit tangent for 1080p and 1078 for 1440p. If the frame is drawn in lower resolution and stretched, the thresholds are counted in the drawn pixels.

**Weight is counted on a tree, not on top**: distance from the camera to the root (shift of the object matrix). So the whole tree goes out as one body, and the top just needs one comparison to come out without counting the wind.

**Progress of the level** — the highest rule gives a tree of this height at full pressure and single `wind` and `flutter`. The material values do not include: bark (`flutter` 0) and needles (`flutter` 1) are two materials of the same tree, and at different weights the paw from the bark would diverge from the needles on it.

| Level | Hod | Spruce A, 18,07 m | Spruce 12 m |
|---|---|---|---|
| needles | `LeafMax` | 2 cm | 2 cm |
| Paws | end of the longest paw, as the rule allows: `BranchReach · высота · BranchGive · min(√(длина / BranchLong), BranchTopK)` | 47 cm (real lower leg - 37 cm, average - 11 cm) | 25,5 cm |
| Gun | tip-down: `TreeLean · высота` | 54 cm | 36 cm |

**Thresholds and lanes.** The weight of the level is equal to `smoothstep(нет, полный, пикселей)`: above the "complete" - exactly one (the rule near the same to the bit), below the "no" - exactly zero, between them smoothly, without a break at the edges.

| Level | Full of | No lower | Spruce A at 1440p | Spruce A at 1080p | Spruce 12 m at 1440p |
|---|---|---|---|---|---|
| needles | 0,8 pixel | 0,5 | 27 → 43 m | 20 → 32 m | 27 → 43 m |
| Paws | 5 | 3 | 101 → 169 m | 76 → 127 m | 55 → 92 m |
| Gun | 4 | 2,5 | 146 → 234 m | 110 → 175 m | 97 → 155 m |

Where are the numbers:
- **needles.** Trembling - up to 2 cm in gust. Less than a pixel is flickering, not movement, and time-aliasing eats it up. Evaluation of the study - 30–40 m.
- **Paws.** The threshold is higher than the pixel, because the stroke is considered to be the longest paw, and the average is four times smaller: at the threshold of no the "middle" paw of spruce A goes on the edge of the no 0,7 pixel, bottom pixel on 2,4. S 30 plough 1080p paws 2–3 pixels and are "already almost invisible" (section 3); the band starts at 2,5 times further. Nanite Foliage turns off animation below 0,1 the height of the screen is for spruce A at 1440p it 135 m.
- **Gun.** Slope - the slowest movement (gust gaining pressure for 2–3 s) and the largest. At the threshold of "no" the top of the spruce height 83 pixel goes to the 2,5 pixel in a few seconds. Swing around the tilt there is 0,6 pixel.

The attenuation band is from "complete" to "no", in 1,6–1,7 times in distance: 16 m for needles, 68 m for paws, 88 m for trunk (spruce A, 1440p). Study suggests 10–20 m; A wide band is not cheaper, and the pose changes more slowly.

**Order is guaranteed by rule, not numbers.** The weight of the legs is not less than the weight of the needles, the weight of the trunk is not less than the (weight of the legs the largest is taken). In a low tree, the paws in pixels are less than the stroke of the needles, and at one rapids the paws would freeze before the needles; the pine is always the first, the trunk is always the last. If the weight of the barrel is zero, all three are zero.

**He's in a resting position.** Weight multiplies the course: behind the threshold, the tree stands as if without wind, and not in the last gust posture. The position depends only on the distance and wind, so there is no jump either when approaching or when leaving.

**Shadow.** Weight is considered by distance to the main camera in all aisles: mainly in cascades, in VSM pages, in screens `HiZ`. There is no separate work for this: the block of the scene of each kind is a copy of the main one, in shadow views only the matrix of the view and flags are replaced, and `camPos`, projection and resolution remain the main ones. The shadow therefore goes out with the tree, not in the distance to the shadow chamber. The shadow of a long tree lies closer to the camera than its root, and the shadow on the screen is slightly larger than the tree itself; at the pixel threshold, it's a fraction of a pixel.

**Last shot.** The position of the previous frame is considered to be the same weight as the current one: the weight is taken once to the top. The vector of motion then describes only the wind. Error - change in weight per frame: the running hero passes the paw strip (68 m) for 7 s, the weight changes to 0,3 % per frame, it is a thousandth of pixels.

**Early exit.** In the shader of the tops, weight is counted to everything else. If the weight of the barrel is zero, the top does not go to the front of the impulse, nor usually - neither for the current nor for the past frame. If the zeros are only in the paws and needles, the rule comes out after the trunk: without two readings of the front and four waves.

**Cut-off boxes.** The tree has two boundaries:
- (`Cluster::r`) - it is used to check the pyramid in all forms and select pages VSM;
- bag box (`Bucket::bbox`) - one for all copies of the mixture, it is only checked by the main form of shields.

The sphere is compressed: the processor once per frame considers the same weight with a margin (the distance is 2 % closer, the weight is rounded up to eighth) and puts the radius along the way with this weight. The camera and resolution of the processor and shader are the same, the same frame, so the sphere is always no less than the current move and there is no cut-off jump. The box of the mesh remains with a full reserve: it is common, and it can be made your own for an instance only in the shader of the selection of clusters, which this task does not affect.

**Switcher.** `[INTERNAL] treeWindFade=0|1`, `JIVAT_TREE_WIND_FADE=0|1` stronger. Turned off - wind at any distance as it was. The beams and `line` mode fade do not read at all.

### What was built

| What | Location |
|---|---|
| Thresholds, CPU weight (`fade`), Sphere weight (`fadeBound`), Move with weight (`travel`) | `Jivat/common/graphics/foliagetree.h` |
| Same thresholds and weight in top shader (`foliageTreeFade`), early output | `Jivat/shader/materials/foliage_tree.glsl`, challenge — `vertex_process.glsl` |
| `K` main-view (`foliageFade.x`; zero - no attenuation) | `Jivat/common/graphics/sceneglobals.*`, `shader/scene.glsl` |
| Total weight for the parts of the tree and the radius of each part | `VisualObjects::preFrameUpdateTrees` in `common/graphics/visualobjects.cpp` |
| Switch and log line `render: tree wind fade = …` | `Jivat/common/graphics/treewindfade.h`, silence — `common/settings.cpp` |
| Test | `foliageTreeFadeMaths` in `Jivat/tests/foliage_tree_test.h` |
| Clips | `scripts/bench/fir-wind-fade.bench` |

Thresholds lie next to the rule in `foliagetree.h` and are repeated in `foliage_tree.glsl`; you need to change them in both files at once, as well as the rule numbers.

Within one frame, the bark and needles reuse the weight and attenuation code when the mesh, position and vertical axis coincide. When changing the stage, the radius of each part takes into account the bending, trembling and amplitude of its material. A tree that stands in a strip changes spheres no more often than a camera passes a step.

### Clips "off" "and on"

 [`fir-wind-fade.bench`](../../../scripts/bench/fir-wind-fade.bench) script, `fir-probe-4`, Ryzen, 1920×1080, noon. Two runs, one each: with and without `JIVAT_TREE_WIND_FADE=0`. Six standing clips on 20 with one line of sight, each starting behind 3 from peak gust. The gusts in both runs are the same, ticking into tick. The name of the clip is the distance from the camera to the root of the spruce A in meters.

| clip | Spruce on screen | needles | Paws | Gun |
|---|---|---|---|---|
| `fade-15` | 866 pixel | 1 | 1 | 1 |
| `fade-26` | 577 | 0,39 | 1 | 1 |
| `fade-45` | 341 | 0 | 1 | 1 |
| `fade-100` | 146 | 0 | 0,36 | 1 |
| `fade-140` | 103 | 0 | 0 | 0,38 |
| `fade-190` | 76 | 0 | 0 | 0 |

Weights - Calculation of thresholds for 1080p. Clips and glues "off | on" (1920×540) lie outside git: `~/.local/share/gothic-ai/remaster/trees-fir/wind-fade/{off,on}/fade-<N>.mp4` and `fade-<N>-off-on.mp4`. In the gluing 15 m - the entire frame, reduced by half; the rest are in the middle of the frame one to one. For 100, 140 and 190 m, there is also `fade-<N>-off-on-x3.mp4`: the middle of 320×180, tripled without smoothing.

I evaluated the clips by the frames and measurements on them: the cut of the crown by time (the string of pixels a quarter of the height below the top, the time down) tracking the top 45 % of the crown with accuracy to fractions of the pixel, a slow motion (map scattering of second averages). How the video looks like the eye, decides the user.

| clip | Top move for 20 s, off | Included | Time-coincidence |
|---|---|---|---|
| `fade-26` | 5,13 pixel | 5,07 | 1,00; they are no more than a 0,1 pixel |
| `fade-45` | 0,48 | 0,48 | 1,00; on 0,01 |
| `fade-100` | 0,49 | 0,41 | 0,997 |
| `fade-140` | 0,27 | 0,10 | 0,84 |
| `fade-190` | 0,43 | 0,11 | −0,42: in the switched on, only the noise of the measurement, about 0,1 pixel, remained |

Tracking understates the course when the spruce is colorful background: on 45 m it gives a 0,48 pixel, and on the time slice the top goes about the same 3. Therefore, columns are suitable for comparing "off" with "on", and not as a stroke size. Size in the 3 section: in the rush of these clips, the top goes to 14–20 cm this is 0,8–1,2 pixel at 140 m and 0,6–0,85 at 190 m, per 2–3 pixel.

### Outcome

1. **Up to the first threshold, the same movement.** At 15, 26 and 45 m, the time travel coincides with the time off to the hundredth and tenth pixels. The clips do not match and cannot coincide: clouds, grass and the phase of the frame in the two runs are different (the average difference is "off – on" on 15 m – 1,55 brightness level, between frames of one clip in a third of a second — 1,96). That the rule answer is close to the same up to the bit is tested by the test, not the clip.
2. **Where the spruce freezes, you can't see.** At 100 m, the paws go in 0,36 course, at 140 m stand; on 190 m stands all spruce. Neither on frames in peak gust, nor on time slices, nor on maps of movement of the difference that can be shown with a finger, there is: attenuation removes the slow tilt of the top less than a pixel in a few seconds. Measurement of it finds (0,27 → 0,10 and 0,43 → 0,11 pixel), the eyes on the frame – no.
3. **Needles at 26–45 m.** There's less pixel shaking and before fading; there is no difference in frames and cuts.
4. **Shadow.** Shadow passages take the same weights, and on the maps of movement the difference "off - on" is only in the upper part of the crown: on the ground under the spruce it is not at any distance. Separately, the shadow on 140 and 190 m is not visible - this is a spot of 10–20 pixels on the grass, which itself moves. There is no difference between the shadow and the tree, but these clips could not show the discrepancy in the fraction of the pixel.
5. **Thresholds left to be calculated.** The round of selection by clips was not needed: fading is not visible. Thresholds with margin: the course of the level is considered for full head and single `wind` and `flutter`, and in the rush of clips the real move in 2,5–4 is less than. They can be moved, but without new runs it is not checked, and runs no more.

### What's left is bad

1. **Price unmeasured.** According to the user's solution 2026-11-18 problem with the code price itself does not remove: the forest of 1 024 fir with this measure and without it one run will remove the leading after the merger, the measure switches `JIVAT_TREE_WIND_FADE`. How many of the 4–7 ms winds returned is still unknown.
2. **The box of the poke is not compressed.** The sphere of the tree behind the threshold loses its supply to the wind, and the box of a mesh (`Bucket::bbox`) - no: it is one for all specimens, and it can be compressed for a distant tree only in the shader of the selection of clusters (`visibility_pass.comp`), which this task does not affect. Price: check the main type of shields in distant firs goes through a box that is wider than the real one by about a meter on each side (spruce A), and slightly less often they throw away. Pyramid check and shadow pages selection go by sphere.
3. **The far spruce flicker once a second - and without attenuation.** On all four new fir trees, which are visible in the frame at 140 and 190 m, individual pixels on the illuminated edge of the crown and at the base walk with a saw with a period of 1,07 s (32 frame). This is in both runs: the 0,9–1,0 Hz frequency swing for 1 % of the most mobile pixels — 1,25 of the brightness level without attenuation and 1,77 with it at 140 m 0,85 and 1,16 at 190 m; the worst pixel is 9,5 and 15,7. It's not the wind: there's no such frequency. When the spruce is standing, the flicker does not hide behind the movement and therefore stronger. On enlarged frames in opposite phases of the eye it does not differ. I didn't understand the reason; it is similar to the famous shadow flickering on VSM pages ( `tree-shadow-flicker` task), the code of which cannot be touched here.
4. **Weight is considered by the main camera and the resolution of the pictured frame.** The shadow of a long tree lies closer to the chamber than the root, and fades out a little before its course is no longer visible; in reduced resolution render with stretching, the thresholds are considered in drawn pixels.
5. **The course of the paws is the same for all breeds.** It is considered to be the longest paw, which allows the rule for a tree of this height, and not the real crown: in a narrow spruce, the legs freeze later than they could.
6. **Tracking on a colorful background understates the course** — see above; the actual size of the removed motion is taken from the 3 section, not from these clips.

### Attenuation checks

- `gothic-material-texture-test`  Ryzen — 2 546 327 statements, all passed; `gothic-mesh-gltf-test` — 9 852, pass. `foliageTreeFadeMaths`, fir 18 and 6 plough 1440p and 1080p:
  - weight and posture are continuous in distance: step 5 cm nowhere gives a jump;
  - order: the needles freeze first, the trunk last, at the low tree too; each level has a strip, not a line;
  - the bark and needles of a tree are extinguished equally;
  - at the last threshold, the shift of the vertex is exactly zero, the reserve of the sphere is zero;
  - before the first threshold, the answer is the same before the bit, for the current and past frames; half-weight, half-paw stroke;
  - sphere with a margin not less than the stroke of the top with a real weight, steps on the eighth;
  - without `K` and for a beam, weight is one at any distance; lantern; stock of a box of wood with full wind;
  - switch: on by default, environment variable stronger.

  Previous `foliageTreeMaths` checks have not corrected.
- `glslangValidator` — 403 variants of affected shaders, failures 0.
- Two runs `fir-wind-fade` on Ryzen:codes 0, in magazines `render: tree wind fade = 1 by [INTERNAL] treeWindFade` and `= 0 by JIVAT_TREE_WIND_FADE`.

### Reuse of the calculation for CPU, 2026-11-24

Quiet series A/B/B/A on Ryzen 3950X and RTX 3080. In both versions, the same
1 024 ere, internal resolution 1280×720, TAAU to 2560×1440, wind, GI,
 HiZ and L4 solar pages `m7–m8`. Stand assembled on `7c681a111`
with L4.  B replaces one C++ object with regular editing. Timers match with
measurements in the separation of wind and LOD. The route is the same. Scattering
hero position between 4,25 cm launches at the beginning and 4,57 cm at the end.

| Type | Footage A / B | Wind boundaries P50, A → B, ms | Wind boundaries P95, A → B, ms | `encode_main` P50, A → B, ms |
|---|---:|---:|---:|---:|
| Back to the woods | 811 / 817 | 0,283 → 0,195 | 0,327 → 0,233 | 2,506 → 2,432 |
| Inside the forest | 585 / 592 | 0,291 → 0,195 | 0,323 → 0,222 | 2,746 → 2,565 |
| The hero's passage | 732 / 731 | 0,292 → 0,200 | 0,333 → 0,239 | 2,990 → 2,916 |

The median gain of the boundary calculation in two separate pairs is
0,094  0,083 ms back to the forest, 0,104 and 0,088 ms inside and 0,100 and
0,082 prank-way. P95 the full frame on the aisle grew to 0,065 and
0,060 double-paired. Inside, the P95 difference changes the sign. Needle counters
back to Forest zero in both versions.

In a separate diagnostic assembly, bits were compared on each round
three scales, step code and final radius for each material. Do
the second control pair passed 1 983 912 checks without discrepancies,
including 2 210 stage shifts. Ready weight used in 943 610 checks.

In five pairs of A/B, each shot matched the game tick and direction
sun-light. The depth of the 4 608 000 pixels is the same. Both 8-bits
the solar shadow coefficients matched in all five pairs, including the frames
under the tree and in the passage with low sun. Two shots of the passageway 174
 1 719 pixels changed only the flags of the diagnostic regions of the earth
and the hero in the top bits of the mask. In the frame, the back to the forest separated three
the values of color and normal, the depth there coincided.  A/A 's replay has taken two
motionless. Both matched all five buffers.

Totally occupied 4 min 49,09 s Ryzen with archiving. After launch
cold cache Vulkan series repeated with the cache of the previous forest
measurement. In A/B with pictures, the process hung after passing all five pairs and
end-of-scene.  A/A repeat is limited to two ready-made
in pairs, the rest of the frames in the comparison A/A are not included. Raw profiles,
the images, script and matching of the source are in
`/mnt/shared/gothic-ai/fir-wind-bounds-20261124/{result-warm,result-control}/`.
The calculation and calculation are stored in the neighboring `analysis/`.

### Storage of attenuation

Lines - 15, 26, 45, 100, 140 and 190 m. Columns: frame in peak gust without attenuation and with it; the time of the crown cut for 20 s (down time) without attenuation and with it; A map of slow motion without fading and with it (strengthen its own in each line). The long lines are cut one to one. Fading is not visible on it - it shows what and where it was shot and that the cuts on 100–190 m are almost straight in both runs. Small cell on 140 and 190 m slices - flickering once per second "from What's Left Bad".

![Wind attenuation: six distances, switched off and on](shots/fir-wind-fade.jpg)
