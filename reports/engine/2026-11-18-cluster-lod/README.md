# Cluster Hierarchy: Continuous Detailing of the Landscape

Date: 2026-11-18. Plan accepted by the user. Collector, cut on CPU census is ready, simplification rules are specified in the task 1b, the graph is stored in a baked (piece task 2), the video card selects the (slice task 3, PR 1583). Landscape view accepted by the user 2026-11-19.  5 problem applies the same cut to its continuums (PR 1596); it's user-accepted 2026-11-19. This is the draft step D6 [landscape-plan](../../../docs/landscape-plan.md) in its first part - "hierarchy of landscape clusters, level selection".

User, 2026-11-18, after talking about how modern engines work: Make a "plan for implementing this system". The task performer - Codex `gpt-6.2-sol` by user selection; code-review — Claude; view of clips and frame pairs judged by Claude and the user.

## Summary

- **What we're building:** first third of Nanite – a cluster graph with continuous detailing and selecting a slice on a graphics card by mistake in pixels. Drawing remains the same: mellets, mesh shaders or their replacement with Mac, G buffer.
- **What we're not building:** your rasterizer, visibility buffer and streaming cluster pages. They pay off with triangles less than a pixel, and we have the whole world – 473 thousand triangles.
- **Why first:** landscape, solid fixed geometry. Then their solid objects and buildings. The leaves, everything that moves at the tops, and the strands remain at discrete levels.
- **Two systems live next to each other.** A mess without hierarchy is drawn as it is now; the `levels` field does not touch its meds.
- **We're building ahead** (user-generated 2026-11-18). Inventory 1b showed that in the current landscape the first rough level is invisible only further 3,4 km (median) at range 1 km, on a dense terrain x4 - Already 38 m. The leader suggested to postpone the task 3. User: Why "should we assume that it should get heavy first and then we should optimize it? Can't we go from the opposite? The mesh of" the world, the buildings and the objects will become denser, so we're putting the system now. We check the work on substitutions: a weighted base ×4, an inflated threshold in the real world, an automatic count of slits. For the price of a frame in the current world, the 3 task promises nothing.
- **The cheapest step is an imposter:** baked subject sideways. First is spruce, that's a step 2b [plan](../../../docs/trees-plan.md). Then, in the same way, buildings and objects. For a distant landscape, its analogue is tiles of pieces with one baked texture (task 4).

## How it works now

The graphics card selects a slice of the landscape from `.wcb` and a slice of each instance of its static mix from `.clod` by screen error in the main form. Outside the near detailed zone (`192 / 256 м`) in the presence of `fartiles.wft` (`GWFT` v1,  4 problem) squander `Far` is replaced by pre-assembled long-range tiles 4×4 piece (256 m) with a broken-fixed external perimeter and atomic exchange without holes ([task-fix 4](../2026-12-05-landscape-far-tiles/README.md)). Singles GLB and `.clod`-mixture-free `"levels"` they may carry an upper-level octahedral imposter `"impostor": {"albedo", "surface", "orm", "px"}` (objection 6, [report](../2026-12-06-mesh-impostors/README.md)): Below `px` pixels, all the mixes and clusters move to `impostorShadowCmd`, and one card is drawn in the G buffer. In their mixes, thin, opaque details, such as net ropes, can disappear from the cut when their thickness on the screen and the transition error is below the threshold LOD. [Acceptance of coverage](#accepting-coverage-of-your-impediments).

## 1. How it works for others

Reference — [report of Karis, Stubbe and Wichlidal on SIGGRAPH 2021](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf).

1. **Assembly in advance.** Mesh is divided into clusters up to 128 triangles. Clusters are grouped via METIS by the number of shared edges with additional bonds for close islets. The report shows a group of four in an example, the overall range of group sizes does not specify the size of the group. The group is simplified in half with the frozen outer circuit and again cut into clusters until there is only one cluster left. All clusters of the group are associated with all its replacements, so you get DAG (slides 44–54).
2. **Mistake.** The scalar QEM score in the space of an object is obtained from geometry and weighted attributes. When assembly increases the error and the scope of transition to monotony with children. Nanite considers distance and angular distortion at the worst point of the sphere (slides 55–59, 63, 66).
3. **Slice selection.** The cluster is drawn if the transition error that generated it is no larger than the threshold on the screen, and the error of the next transition is greater than the transition error. The verification is local for each cluster. Nanite it is accelerated by by bypassing a separate hierarchy of boundaries. For a piece in our task, a flat passage is enough (63–67 slides and the section of the report on the BVH).
4. **Why there are no cracks.** The group is the same before and after replacement. Both sides of the transition take one error and one sphere from the transition record. At the next level, groups can be re-formed so that the former outer edges become internal (slides 33–39, 63).

Ready-made implementations worth learning before your code:
- **meshoptimizer** (zeux, MIT): [example `demo/clusterlod.h` in v1.3](https://github.com/zeux/meshoptimizer/blob/v1.3/demo/clusterlod.h) collects groups and assessments of transitions.
- **Bevy** (Rust) engine – open implementation "of virtual geometry using" the same scheme with error analysis in the author’s blog.

### Pitfalls

- **The simplification stuck.** The higher the level, the more frozen borders; group stops giving in half. A threshold is needed: if a group stiffens less than ~15 %, its clusters become on the top.
- **Attribute stitches.** Different UV, normals or materials in one position – seam. It can neither be torn nor rolled across: holes or blurred texture will appear.
- **Position only error** hides the distortion of normals and UV: in the distance the surface of the same silhouette can darken with spots.
- **Shadows and rays with a different level than the picture,** give self-shading "spots" and leakage of light.
- **The boundary of the piece.** If the pieces are built separately, their common boundary is frozen at all levels, and the top of the piece cannot become coarser than its boundary.

## 2. Current implementation

- ** 64 vertices / 64 triangles** one material (`common/graphics/mesh/submesh/packedmesh.*`), drawing with mesh shaders, on Mac - each meslet as an instance on the 192 top.
- **Cut-off on the video card** (`shader/materials/visibility_pass.comp`): sphere on the pyramid of view, box on the pyramid of depth, separately for the main view, screens and types of shadows. The landscape is "cluster to meslet" (`common/graphics/drawclusters.*`), that is, it is already cut off in parts.
- **Pieces of 64 m and rings:** the near ring is published synchronously, the far - in the background before `zFar` ([streaming](../../../docs/world-streaming.md)). The piece is read from baked `.wcb` next to GLB (`common/worldchunkbinary.*`, `worldchunkcookedsource.*`); `.wcb` — function GLBThey're written `content-convert cook-world` and `world_edit.py build`.
- **Rays:** a piece has its BLAS from its page on the graphics card (step D7).
- **Discrete levels of custom meshes** (`levels`  `meshes.json`, [tree-line](../2026-11-16-modern-trees/tree-lod.md)) – the choice on the processor by height on the screen.
- **What's not:** meshoptimizer  `Jivat/lib/`, errors and parents in clusters, slice selection.

## 3. Decisions

1. **First the landscape of the piece.** The hierarchy is built on a piece of 64 m, the boundary of the piece is frozen at all levels. There are no gaps between pieces of different levels in construction, and `.wcb` remains a function of its own GLB. If the top of the piece from behind the frozen border is too heavy for the far ring – the task is to 4.
2. **The = hierarchy cluster is interfering 64/64,** like. A cluster in which, after simplification, several materials are divided into mellets according to the material with a common level record.
3. **Materials, UV, Normals and Top Color** — summons and Attributes of Simplification with Weights. The boundary of materials is simplified along itself, but does not disappear.
4. **Mistake in centimeters of the world,** threshold - in pixels of the main form, by default 1. The error is monotonous up the graph; it's testing.
5. **Storage is a new part `.wcb`** (version 3). Reader accepts 2 version: a piece without hierarchy is drawn as it is now. The format of the base and its imprint do not change; hierarchy is where there is a baked set.
6. **Choice in `visibility_pass.comp`,** one flat passage through clusters of the piece, for the main view and screens. Types of shadows take a cut of the main type: the same surface, without self-shading spots. The shadows of the shadows are then measured.
7. **Rays, collision, navigation, fabric** they remain at 0 as they are now. The divergence of rays and pictures in the distance is a known risk, it is watched by the frames of the GI task 3.
8. **Disable switch** `JIVAT_CLUSTER_LOD=0|1` and `[INTERNAL] clusterLod`, enabled by default; threshold `JIVAT_CLUSTER_LOD_PX`;  `=levels` debugging image paints clusters by level.
9. **Mac:** the choice lives in a computing passage that works without mesh shaders. Measured once in the task 3.

## 4. Challenges

 1–3 and 5 are in order, each after the merger of the previous; the spruce imposter (6) runs parallel to the 3 task and does not touch its files. Artist: Codex `gpt-6.2-sol`, Review — Claude.

| № | What | Ready when | Runs on the window Ryzen |
|---|---|---|---|
| 1 | **Hierarchy collector** engine-free: meshoptimizer in `lib/`, graph construction for a piece, processor tests, census `NEWWORLD` | tests keep properties below; level-sheet; construction | 0 |
| 2 | **Storage:** part of the hierarchy in `.wcb` version 3, `cook-world` and `world_edit.py` record, reading `ChunkMeshSource` |  GLB → `.wcb` → The hierarchy is the same;  2 version reads; time and size of ×1 and ×16 | 1 — downloading the world with a set that nothing is broken |
| 3 | **Choices on a graphics card:** clusters of all levels of the piece on the video card, recording the level with a separate buffer, the rule in `visibility_pass.comp`, shadows on the cut of the main view, the switch and debugging view. The path of choice is immediately suitable for your (obstacles task 5) | on the weighted base ×4 automatic slot count does not grow, the flyby clip "off \| on" and debugging view; A real world with a 8 px threshold without slits; the price of choice in the real world versus general control; Mac | 4  Ryzen (about 20 min) + 1 on Mac |
| 4 | **Distant landscape tiles (4×4 piece = 256 m):** offline `fartiles.wft` (`GWFT` v1) packet glues a 4×4 piece together unlocks 24 of 64 m internal seams with PBR tiles (`LandscapeSeamField`), it pins the outer perimeter of 256 m and replaces the ruminant `Far` for 192 / 256 m with atomic exchange | **made by 2026-12-05, view accepted by the user 2026-12-06** ([report](../2026-12-05-landscape-far-tiles/README.md)): `NEWWORLD g16` Vulkan −884 / −754 MiB GPU, Metal (M1 Pro) `LandscapePages` −40…47%, `MAE ≤ 0,008/255`, `cook-world`/`world_cook.py` connected 24h `npc-day-parity` PASS | passed (Ryzen + Mac Metal + `dev-ubuntu`) |
| 5 | **Their own solid objects and buildings** by the same collector, the census at the beginning of the; the hierarchical system stops reading `levels` | flyby ×16 "L0 \| cut", coloring levels and [cover-up](#accepting-coverage-of-your-impediments). An increment is allowed if CPU confirms each new background pixel within the projection of the error of the selected transition | 2 |
| 6 | **Imposters** — the top of his meds: spruce (step 2b [plan](../../../docs/trees-plan.md)), then buildings and objects (standalone GLB and `.clod`) | **done 2026-12-06** ([report](../2026-12-06-mesh-impostors/README.md)):  `"impostor"` upper-level for standalone GLB and `.clod`, `cook-mesh-lod` / `impostor_bake.py` / `building_set.py compose`, `gothic-mesh-impostor-test` (`84` CPU + `57` Metal GPU) and live pairs `NW_HARBOUR_CRATEPILE_01` / `NW_HARBOUR_CANON_01` | passed (Mac Metal) |

### Properties that hold test tasks 1

- **No slits:** in any cut selected by the rule from a random point of the camera, the edges of the cut-off border coincide with the open edges of the piece at the level of 0, and there are no internal open ribs and T-junctions.
- **The boundary of the piece** at all levels is the same as at the level of 0.
- **The monotonous error:** the group’s scope and error are no less than the mistakes and spheres of its children; the projection of the error on the screen from any point grows up the graph.
- **Materials.** The material of the center of the cut triangle coincides with the material of the nearest point of the level 0 outside the bandwidth into the transition error from the original seam. On a flat test piece, the change in the area of each material is limited by the area of that strip.
- **Slices at extreme thresholds:**  0 gives you exactly the 0 level, the infinite threshold is exactly the top.
- **determinism:** one GLB and one assembler version are the same bytes.

### Species acceptance

The view of the landscape with a hierarchy is taken by the user by the flyby clip and pairs of panoramas "now | with a hierarchy" from the task 3. Clip more important than stop frames: the change of the cut is visible only in motion. In the current world at the threshold of 1 px, the cut is almost unchanged, so the clip is shot on a weighted base ×4, where the levels switch within visibility. The slots count the machine: the background of one color, which is not in the world, and the number of its pixels inside the landscape.

**2026-11-19:** user took the view ("I accept both") on the clip of the flyby ×4 "full level | slice" and debugging appearance of the levels. The remainder of the slits on ×4 - debt [#1588](https://github.com/kaifaty/GothicAI/issues/1588), three trifles of the review — [#1589](https://github.com/kaifaty/GothicAI/issues/1589).

##  1 task: parsing

- [The latest release meshoptimizer v1.3](https://github.com/zeux/meshoptimizer/releases/tag/v1.3),  `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`, which contains the entire base. Transfer from `clusterlod.h` the cycle "break → freeze → simplify → break", partitioning into positional copies through `meshopt_partitionClusters` for the purpose of 16 clusters and merging spheres and errors. The landscape version adds 64/64 mellets on materials, permanent chunk marks, open borders, preserving boundaries with already completed branches and explicit records DAG. Transition and dense cut-off areas are stored separately. Dilation, spare permissive/sloppy simplifications and additional BVH from the example are not used herein.
- The same angle of a triangle is reduced by position, normal, UV, color and material. In simplification, matching positions with their attributes remain separate vertices. Strict `meshopt_simplifyWithAttributes` is able to fold compatible seams along their ribs. Weight on the normal axes 0,5, on UV 1, on the color channels 0,25. Material tag discrete. For a group with several materials, we fix the ends and turns of their contours, save the contours themselves and allow a convolution along straight sections. The test checks the location of materials with the bend of the seam, the area and breaks of UV and normals, as well as the open and internal ribs of the mixed cut.
- The GLB pieces are distributed along the triangle’s centroid, so the 64 m grid line is not their boundary. The census takes the vertices that are common to other chunks of the world and transmits them as permanent marks. The open geometry circuit is also preserved. The assembler transfers the lock to all copies of the position and checks the contour before and after the transition.
- Simplification is aimed at the 50% of the original group triangles. If less than 15% is removed, if the replacement is empty or violates the boundary or materials, the branch stops with a parental error `+∞`. Her neighbors in the next rounds keep a common outline with her. The error of the accepted transition is taken by maximizing the simplification and errors of his children.
- For CPU and future shader, we take the approximation from meshoptimizer. The pixel error is equal `errorCm / max(length(center - camera) - radius, 1 cm) * (0.5 * verticalProjection * viewportHeight)`. The enveloping sphere reduces or retains the denominator from any point. At the threshold of 0, the initial meslets are selected, at `+∞` - all the vertices of the branches.
- Accepting the 1 problem takes one windowless pass of the `NEWWORLD` ×1 census and a processor test. The size of the top is measured along with the proportion of triangles that use vertices with a constant mark of the boundary of the piece.

##  1 task: what is built

- [Collector and cut on CPU](../../../Jivat/common/graphics/mesh/clusterlod.h) enter into the static library `gothic-cluster-lod`. Transition table stores one error and a replacement area. Meshlets refer to the origin of them and the next transition, and also store a dense cut-off sphere, material and ranges of local indices. Initial mellets have a 0 error, the parent top — `+∞`. Simplification indices use initial tops. The error is stored in centimeters and includes weighted attributes. This is a QEM score, not a geometric distance measurement.
- [CPU-test](../../../Jivat/tests/cluster_lod_test.cpp) check four pieces with 3 200 triangles each. Options - flat grid, hill, three materials with a curved border and breaks attributes, rock with the back side. The grid found a case where the alignment of coordinates in meshoptimizer concealed a degenerate triangle. On the rock, the normalization also changed the sign of the area of the thin facet. The `meshoptimizer/src/simplifier.cpp` convolution check uses the initial coordinates and `double`. The test compares bytes when reassembled, checks the 85% threshold for each accepted replacement, and limits the top of the piece to the 25% seams of the original triangles.
- After the review, the blocking of the completed branches will take effect from the next round. Both the circuit check and simplification see the same set of blockages from previous rounds. For the collector and meshoptimizer, multiplication fusion with addition through `-ffp-contract=off`. Four identical sets of AppleClang input bytes on Mac ARM64  GCC and Ryzen x86-64 built four bitwise identical graphs.
- [Census team](../../../docs/asset-migration-converter.md) reads GLB level 0 and prints the sum and string for each piece. A triangle is marked as boundary if it uses at least one vertex shared with another piece. Local open edges are also saved by simplification. Time in the table measures only the call of the collector. The graph size takes into account useful bytes of arrays, including the original vertices.

### NEWWORLD ×1

After the review, two Release launches were made on MacBook with Apple M1 Pro, both on the same 403 chunks (CRC32 of the original world `3323416913`). In one run, the usual markings of common positions at the joints, in another, the collector transferred zero marks. Blocking open ribs, materials seams and neighboring groups acted in both versions. The counters for the reasons for the stop were in temporary assembly. Time numbers include their work. The launches were performed without a game and without a window.

| Level | Labeled triangles | Labeled clusters | No-tag triangles | Unlabeled clusters |
|---|---:|---:|---:|---:|
| 0 | 473 502 | 15 175 | 473 502 | 15 175 |
| 1 | 97 845 | 3 579 | 223 869 | 8 574 |
| 2 | 5 632 | 214 | 12 742 | 522 |
| 3 | 412 | 13 | 652 | 24 |
| 4 | 0 | 0 | 136 | 7 |

With tags, 265 pieces have one level, 117 has two, 19 has three, 2 has four. The top includes the finished branches from any level. In it **410 392 triangle (86,67% level 0)**. Of these, 69 622 (16,96% top) relate to joints. Graphs took 32 557 365 bytes, build with counters - 0,990 with total and 0,198 ms per median piece. Without labels, the top contains **329 981 triangle (69,69% level 0)**, the graphs occupy 34 195 975 bytes. The assembly with the counters took 1,197 s

| Reason for stopping | Labeled groups | Top triangles with tags | Unlabeled groups | Top triangles without marks |
|---|---:|---:|---:|---:|
| Reduced to less than 15% or an empty replacement | 512 | 160 836 | 824 | 276 690 |
| With sufficient reduction, the contour or material changes | 129 | 38 970 | 212 | 53 291 |
| With sufficient reduction and preserved materials, the boundary changes | 469 | 210 586 | 0 | 0 |

The reasons are mutually exclusive and are in the order of checks of the collector.  512 groups of first line 417 mix materials. After removing the marks, the refusals to check the border disappeared. Most of the remaining failures were reduced too little. Additional testing in the tagged variant showed that the previous mid-round lock update would have rejected the 30 of the accepted substitutions (17 013 of the original triangles → 11 355).

**The added weight of the junction marks is 80 411 triangles**,  16,98 percentage point of the current 0 and 19,59% levels. The open edge and internal constraints were maintained in both variants, so the difference measures the contribution of the labels in the current collector. Without the labels, the top still contains the 69,69% of the original triangles. If the measurement of the far ring in the 3 problem shows a high top price, the 4 problem is justified as a separate tiles test 4×4.

## Task 1B: What's changed

- **The boundary from the piece.** With each replacement, the assembler reduces the corners in position, finds the directional open ribs of the group and fixes their ends. Before taking it, he compares the chain of ribs and the presence of fixed positions. The same positions may have different sets of wedges. The common positions of the different groups of the round and the positions of branches that ended in the previous rounds are also fixed. Baking and census build a graph with zero flags, for an open chain enough input triangles.
- **The material seam moves by mistake.** Wedges retain a discrete label of the material, and the UV, normal and color seams within the material retain separate wedges. The circuit's branching nodes are fixed. Each new edge of the seam should be a chord of the corresponding chain of the old seam. Local error of the material is equal to the maximum distance from the old tops of the chain to the chord. Two counter ribs can contract into a line when the error covers the contour deviation from it. For a closed circuit completely disappeared in the transition, the error is at least half of its perimeter, the upper estimate of the diameter. We make the mistake of stitching with the largest in children. Total Transition Error – maximum of this amount, QEM attribute errors and total child error.
- **Checking the area.** In a flat piece for a material with the total length of the initial seams between the `L` materials and the number of their `k` coupling components, `|Aсрез − A0| ≤ 2 ε L + π k ε²` plus a rounding tolerance is allowed, where `ε` is the maximum error of the selected transitions. This is the upper estimate of the area of the association of the bands of radius `ε` along the initial seams. A fixed open chain is not included in this tolerance. Location check separately uses the transition error of each triangle and the distance of the nearest point to the level seam 0.
- **Hill area.** When the spatial deviation of the surface from the level of 0 is not greater than `ε`, the difference  XZ is limited to `δ = ε M`, where `M = √(1 + S²)` and `S` are the maximum inclination of the level 0.  `ε` is taken from errors of selected transitions. If both surfaces are graphs of height, we count each triangle for a surface with a larger area `q = ∇h / √(1 + |∇h|²)`. The bulge of the area function and integration by parts give `|Aсрез − A0| ≤ δ Σₑ lₑ |(q₊ − q₋) · νₑ|`. Here are summed up the inner edges with length `lₑ` and unit transverse normal `νₑ` in XZ. The heights coincide on an open chain, so its contribution is zero.
  Vertical or backward-facing cuts are checked by evaluation `|Aсрез − A0| ≤ δ (P + 2 (1 + 2 B) L₀) + 2 M A₋`. Here `P` is the sum of the perimeters of the projections of the triangles of the slice, `L₀` is the length of the projections of the inner edges of the level 0, `B` and `A₋` is the number and total area of the projections of the faces facing backwards. When the vertical projection of the slice on the level of 0, the change in the vector of the area of each flat fragment is limited by the product `δ` on its perimeter in the XZ. The inner edges of the 0 level add no more than `2 (1 + 2 B) L₀` to these perimeters, since the inverse edge adds a pair of intersections in the projection. The additional area from the re-covered projection is no more `2 M A₋`. To both estimates, the rounding tolerance is added.
- **Centimeters.** In the former meshoptimizer, normalized positions and weighted attributes were included in the overall score, and `meshopt_SimplifyErrorAbsolute` multiplied its root by the group size. In the example with the deviation of the 0,05 normal, the previous weight 0,5 and the 64 m group, 160 cm was obtained until correction for the total normalized weight of the area. Now the weights are divided by the size of the group before calculating the quadric, and the remainder of the attribute quadric is averaged by its area. Weights in centimeters per unit of the component are equal to 50 for normal, 25 for UV and 20 for normalized color channel `[0, 1]`. This is 2,5 cm for deviation of the normal component 0,05, 2,5 cm for shift to 0,1 tile UV and 2 cm for deviation of 0,1 color channel before combining with other components. Positional scores are measured on the same convolutions. In synthetics with the same local mix and a separate fixed triangle at marks 1 024 and 8 192 cm both full scores are equal to 64,5498 cm both positional - 0,071554 cm.
- **Camera.** `Camera::setViewport`  `Camera::updateProj` uses a vertical angle `Settings::options().cameraFov` adjusted for aiming. The usual default angle of 67,5°, matrix element `projection[1][1] = cot(67,5°/2) = 1,496606`. With 2560×1440 and 1 px, each centimeter of error gives a 10,776 m from the near point of the sphere. For the distance from the camera to the center of the sphere, the radius is added.
- **Slice checks.** On a three-material synthetic, the top contains 170 from 3 200 triangles, the material interface shifts. The piece with the early finished branch contains 4 768 → 1 728 triangles and four levels. Mutation that removes only early branch blockages breaks contact at level 3. Five inputs (17 568 triangles) were obtained by the the same output on Mac ARM64 and Ryzen x86-64, `cmp` Returns 0 to 580 998 bytes with array lengths.

### Common Positions Outside Open Chains

In x1 found 3 390 positions in which at least one part considers the position of the. This is 6 950 entry into pieces. All right 6 950 use the common source index of the top. Of these, 171 entry coincides with the open position of the other piece, and 40 have a common edge open in the other piece. The first five examples of GLB are `NW_WATER_LAKE01__OCEAN_CLOSE_01`. The piece is selected along the centroid of the whole triangle, so the fans of large triangles of water diverge along several grid coordinates.

| The reference vertex | Position in the world, see para | The pieces in which it is internal |
|---:|---|---|
| 441 | 27810,7227 / −701,884766 / 66039,5 | 2_11, 3_9, 3_12, 4_9 |
| 442 | 5484,74902 / −701,884766 / 81507,8906 | −1_11, 2_11, 3_12 |
| 444 | 10868,3877 / −701,884766 / 64481,75 | −2_10, −1_11, 0_9, 1_9, 2_9, 2_11, 3_9 |
| 689 | 28375,1094 / −701,884766 / 56953,8984 | 3_8, 4_8, 4_9 |
| 690 | 20817,627 / −701,884766 / 56482,7266 | 2_8, 2_9, 3_8, 3_9, 4_9 |

A normal two-way joint is open in both pieces, so its chain matches at any level. When the edge is open on one side and already has mutually compensating faces on the other, there are at least three incident faces in the source. At different levels, such contact or touch at one point may diverge if simplification moves the inner surface. The visibility of these cases in the game is to be checked. [Duty #1572](https://github.com/kaifaty/GothicAI/issues/1572).

In ×4 — 8 422 position and 17 301 internal entry with common source index. Of these, 81 coincides with the open position of the adjacent piece, 23 lie on the same edge. The first five coordinates coincide with the examples ×1, the composition of the pieces changes after the re-partitioning.

### Census NEWWORLD ×1 and ×4

One `cluster-lod-census` run on Mac M1 Pro in Release. CRC32 primordial 3323416913. ×4 copy made via `content-convert stress-base <база> <папка задачи> --subdivide 1 --meshes 0` and deleted after run. Centroid re-division adds 36 chunks. The game runs were 0.

At ×1, the top lost weight on the 95 990 triangles relative to the task 1 tagged and 15 579 relative to the unlabeled variant. The number of pieces with one level in the 1 problem was 265.

| Set | cuskov | One-level pieces | Upstairs | Share L0 | It's about the open chain |
|---|---:|---:|---:|---:|---:|
| ×1 | 403 | 130 | 314 402 | 66,40% | 111 604 (35,50%) |
| ×4 | 439 | 114 | 686 796 | 36,26% | 210 731 (30,68%) |

Errors in centimeters and distances in meters to the center of the sphere are given as median / p90 / maximum. One transition is counted once, even if it has generated several meslets. Positional scores are calculated on the same convolutions as the full. The top consists of the finished branches at different levels.

| Recruitment and level | Triangles | Clusters | Transitions | Position, cm | Full, cm | Position, m | Full, m |
|---|---:|---:|---:|---|---|---|---|
| ×1 · 0 | 473 502 | 15 175 | 0 | 0,0 / 0,0 / 0,0 | 0,0 / 0,0 / 0,0 | 0 / 0 / 0 | 0 / 0 / 0 |
| ×1 · 1 | 229 575 | 9 088 | 811 | 303,1 / 756,4 / 2 547,8 | 313,4 / 781,2 / 2 547,8 | 3 309 / 8 245 / 27 525 | 3 410 / 8 474 / 27 525 |
| ×1 · 2 | 20 799 | 789 | 83 | 529,0 / 847,5 / 1 360,8 | 532,5 / 848,4 / 1 363,0 | 5 739 / 9 201 / 14 749 | 5 793 / 9 211 / 14 773 |
| ×1 · 3 | 458 | 17 | 3 | 392,1 / 942,1 / 942,1 | 612,5 / 942,2 / 942,2 | 4 277 / 10 204 / 10 204 | 6 652 / 10 204 / 10 204 |
| ×1 · 4 | 96 | 6 | 1 | 336,8 / 336,8 / 336,8 | 344,3 / 344,3 / 344,3 | 3 693 / 3 693 / 3 693 | 3 773 / 3 773 / 3 773 |
| ×4 · 0 | 1 894 008 | 37 084 | 0 | 0,0 / 0,0 / 0,0 | 0,0 / 0,0 / 0,0 | 0 / 0 / 0 | 0 / 0 / 0 |
| ×4 · 1 | 969 292 | 24 456 | 2 287 | 0,8 / 393,7 / 5 018,2 | 0,9 / 395,1 / 5 018,2 | 37 / 4 277 / 54 155 | 38 / 4 291 / 54 155 |
| ×4 · 2 | 419 230 | 13 667 | 1 202 | 90,6 / 511,8 / 4 414,0 | 114,2 / 544,4 / 4 414,0 | 1 014 / 5 554 / 47 720 | 1 262 / 5 891 / 47 720 |
| ×4 · 3 | 102 878 | 3 623 | 279 | 175,9 / 551,2 / 1 591,6 | 215,2 / 684,1 / 1 591,6 | 1 944 / 6 004 / 17 210 | 2 368 / 7 436 / 17 210 |
| ×4 · 4 | 5 742 | 183 | 13 | 174,2 / 610,2 / 692,0 | 209,9 / 661,2 / 692,0 | 1 921 / 6 633 / 7 510 | 2 315 / 7 198 / 7 510 |
| ×4 · 5 | 191 | 10 | 1 | 190,2 / 190,2 / 190,2 | 252,5 / 252,5 / 252,5 | 2 109 / 2 109 / 2 109 | 2 780 / 2 780 / 2 780 |

### What keeps the top up

| Reason for stopping | Groups ×1 | Top triangles ×1 | Groups ×4 | Top triangles ×4 |
|---|---:|---:|---:|---:|
| Empty replacement or reduction less 15% | 785 | 253 332 | 1 291 | 604 197 |
| Replacement violated the material contour rule | 221 | 56 768 | 184 | 71 942 |
| The replacement changed the open chain or lost the fixed position | 9 | 4 302 | 12 | 10 657 |

At the top above 30%, the same census inside the run builds variants on the same input triangles. Each of them has one restriction removed. The win shows the difference between the normal and the changed top, so a negative value means the top rises in a different order of bundles and the same other checks.

| Relaxation | Upstairs ×1 | Winning ×1 | Upstairs ×4 | Winning ×4 |
|---|---:|---:|---:|---:|
| Normal assembly | 314 402 (66,40%) | 0 | 686 796 (36,26%) | 0 |
| One piece of material for the whole piece | 300 017 (63,36%) | 14 385 | 692 712 (36,57%) | -5 916 |
| Free open chain | 329 064 (69,50%) | -14 662 | 675 097 (35,64%) | 11 699 |
| Free chain and no blockages from other groups | 326 842 (69,03%) | -12 440 | 820 396 (43,32%) | -133 600 |
| Free seams UV, normal and color | 211 892 (44,75%) | 102 510 | 333 843 (17,63%) | 352 953 |
| Any reductions will be accepted | 299 388 (63,23%) | 15 014 | 656 094 (34,64%) | 30 702 |
| Zero weight of attributes in QEM | 314 622 (66,45%) | -220 | 685 640 (36,20%) | 1 156 |

** 30% threshold on ×1 not reached.** Most triangles remain in groups where the convolutions do not give a reduction in the 15%. The biggest gain is the release of UV seams, normals and color, even in this variant, the top ×1 is 44,75%. On the denser ×4, the same geometry folds deeper, to 36,26% with the original constraints.

Weights left on 50 / 25 / 20 cm. At ×1, the median positional and total error L1 diverge by 10,3 cm, and zeroing the scales changes the top to just 220 triangles. Median full inclusion L1 on ×1 — 3,41 km at `Camera::zFar = 1` km. After removing the scale of the group from the weights, this limit mainly sets the geometrical estimate QEM. At ×4, the first transition is switched on the median 38 m, the second is already on 1,26 km.

**The 4 task is not needed.** The free open chain in this census increased the top of ×1, and on ×4 gave 11 699 triangles, or 0,62 pp level 0.  4×4 tiles are worth discussing if the 3 task, measuring the working section, will show the price of open chains.

##  2 task: what is built

Measurements and runs of this section were performed before the merger of the task 1b, on the task-assembler 1.

- `.wcb` v3 saves the 144 byte cap and five partitions v2. At the end of the file are clusters (48 bytes), transitions (20), local meshlet indexes (1), vertices numbers (4) and pairs of position and feature numbers (8). The last pair takes a 8 byte instead of a 36 at the input top of the assembler. The partition table and layout check are in [`worldchunkbinary.h`](../../../Jivat/common/worldchunkbinary.h) and `worldchunkbinary.cpp`. Reader accepts v2 without graph.
- The entrance of the assembler is built at the angles of the triangles in order GLB. Unique pair numbers are issued at the first use, the material is taken from the recording of the triangle, the color is translated from the original ARGB in RGBA. Border flags zero, open edge holds by collector. `verify-cooked-world` re-examines the original GLB and compares five sections byte byte. After changing the rules of the assembler, the set for such reconciliation must be baked again. `world_edit.py build`, `build-region`  `cook` uses the same converter. Burn removes the index before changing files are written and publishes it last.
- The reader of the piece holds on CPU the common bytes of `.wcb` with the graph before exiting from the graph Near/Far. Positions and features are available through links, there is no separate array of copies. On GPU, the graph will go in task 3. The graph describes all GLB, including the triangles that the existing pathway extracts into the tissue. In `JIVAT_CLUSTER_LOD=0` or `[INTERNAL] clusterLod=0`, the reader skips the contents of five graph sections. The environment variable takes `0` and `1` and takes precedence. The damaged links or ranges in the graph read give a message with the name of the file and partition, and the piece is taken from the graph GLB.
- `base-files.json` stores length and SHA-256 `.wcb` if the manifest is recorded after baking, for example in `stress-base`. Conventional imports write GLB. The transfer of the database compares files with the sender's manifest, and the delivery of the edit set transfers the baked files as is. `chunks.wci` the piece is related to length and SHA-256  GLB. Importer's print is old. For the assembler, meshoptimizer and the GLB coordinate conversion, AppleClang and GCC are disabled `-ffp-contract`.  Windows is fixed `/fp:precise`. In MSVC from Visual Studio 2022+, this default mode does not merge operations. `/fp:contract` includes a merger. Comparison with MSVC, including edits with node transformations, remains in the [#1571](https://github.com/kaifaty/GothicAI/issues/1571). [Documentation MSVC](https://learn.microsoft.com/en-us/cpp/build/reference/fp-specify-floating-point-behavior?view=msvc-170)

`verify-cooked-world`  Ryzen x86-64 with GCC over 3,8 with reassembled the same five sections all 403 pieces of `NEWWORLD` ×1 baked on Mac ARM64 with AppleClang. Coincided bytes of graphs, length and SHA-256 GLB, glued bag, table of pieces and a set of fabric.

On Ryzen, one `m0` run via `gq` ended with a  0 and passed 7 from 7 steps to 30 s The game opened a catalog of 403 pieces and recorded `[cluster-lod] read …/chunks/-8_-4.wcb (v3): 1 clusters, 1 groups`. There are no `.wcb` refusals in the journal with the transition to GLB.

### NEWWORLD ×1 and ×16

Apple M1 Pro, AppleClang 21.0.0, `Release`, play-off. `cook-world` baked the same GLB on each scale into clean folders. The initial measurements of v2 (`4c6c6bfa9`) and ×16 v3 were carried out in background assemblies. In a review, one repetition x1 v3 assemblies without other 2,6 c instead of the original 27,8 s. The difference in total v2 and v3 times includes the difference in background load. A copy of ×16 created `stress-base --subdivide 2 --meshes 0`. Preparation of the copy took 280,3 s, including copying the 35 851 file between volumes.

| Set | cuskov | Triangles | `cook-world` v2, with | `cook-world` v3, with | `.wcb` v2 → v3, byte | Sections of graph, byte (% of v3) |
|---|---:|---:|---:|---:|---:|---:|
| ×1 | 403 | 473 502 | 5,1 | 2,6 | 44 516 364 → 58 414 720 | 13 822 167 (23,66%) |
| ×16 | 463 | 7 576 032 | 65,9 | 75,0 | 512 807 471 → 659 637 800 | 146 743 553 (22,25%) |

`time-world` called once for each set v3. In the table of the median of five measurements with a warm file cache. The start of `START_GOTHIC2` is in the cell `(4, −3)`.  Near by 25 pieces 63 337 triangles per ×1 and 1 013 458 on ×16.

| Set | Read all `.wcb` and index, MS | Checking all the records, MS | Reading and checking Near with index, MS | Game reader for Near, MS | Sections of the graph in Near, byte | The entire file held and its representation in Near, byte |
|---|---:|---:|---:|---:|---:|---:|
| ×1 | 86,9 | 16,5 | 4,1 | 11,3 | 1 930 724 | 7 975 824 |
| ×16 | 1 004,9 | 42,9 | 34,7 | 376,3 | 19 498 805 | 88 059 912 |

The last column includes the base sections referenced by the graph and the size of the object `CookedChunk`. The allocator's service costs are not included here. The index and tissue set on both sizes matched bytely between v2 and the v3. ×16 copies deleted after measurement.

##  3 task: what is built

-  `.wcb` v4 reader passes graph and binding materials to landscape packer. The meshlets of all suitable levels of each material live in the same pages of vertices and indexes as the base ones. The material first comes in range L0. BLAS it takes only this range, including the individual BLAS of water. If the fabric set has excluded triangles from L0, the packer removes them from the raster copy and stops the affected branches before the first general transition.
- `DrawClusters` maintains separate tables of indexes of records and the records of transitions. The 0 index is a normal mellitus.  48 bytes record two spheres, two centimeter errors, level and flags. Updates to existing buffers are recorded in the command buffer GPU. Released records are reused, and when replaced, the buffer remains alive until the release date fence.
- The main view, HiZ, cascades and VSM receive the position of the main camera, its vertical projection, frame height and threshold. The cut passes the previous cutoff of each species.  VSM check is performed before the candidate page is issued. The limit of pairs #1557 it's still in operation [#1556](https://github.com/kaifaty/GothicAI/issues/1556) flood-flow beyond. On Mac, the same visibility pass gives out the instances of the slugs over the 192 vertex.
- `JIVAT_CLUSTER_LOD=0` or `[INTERNAL] clusterLod=0` leaves the original path. `JIVAT_CLUSTER_LOD=1`  `=levels` includes a graph regardless of the INI. The default `JIVAT_CLUSTER_LOD_PX` threshold 1. With 0 px, only L0 is selected, and `=levels` transmits the selected level number to the coloring material.
-  5 task needs to prepare a graph and pack the mellets of your asset, register the transition record together with each cluster and set the instance index and the cut-off scope in the world. Shader is already translating spheres and errors from the instance space into the world. There is no need for a separate choice for your own mess.

 CPU contract matched 7 267 cuts on 403 baked pieces of NEWWORLD and 16 slices on fixture. On Metal without a window, `gothic-wcb-contract --gpu` compared a 171 slice of three baked pieces in three regular aisles. On NEWWORLD ×1, the packaging matched all 1 280 excluded fabric triangles in seven pieces. They stop the 24 transition and eliminate the 92 coarse meshlets.

### Slit count

`cluster-lod` one route to ×4 s `JIVAT_BENCH_TAKE=off` and `JIVAT_CLUSTER_LOD=0`, then with `JIVAT_BENCH_TAKE=on` and `JIVAT_CLUSTER_LOD=1`. `cluster-lod-px8` it shoots two passes on the real world in one launch `JIVAT_CLUSTER_LOD_PX=8`.  `cluster-lod base` first pass command sets 0 px threshold before mask load. `cluster-lod normal` restores the predetermined threshold, `cluster-lod levels` includes coloring.

The `cluster-lod mask on` test bench team removes the coating mask from the depths of the landscape without jitter, grass and objects, with a purple color behind any surface. Opaque surfaces, alpha test and water produce white pixels. Semi-transparent materials without depth recording remain outside the mask. The materials of both records use the same wave and texture frame phase. The script compares the camera matrices, Near/Far states, completion of the load and number of frames, fills the internal holes of the reference silhouette and counts the background in the same internal region of the pair. The bandwidth of 1 px on ×4 and 8 px at the threshold 8 px allows for displacement of the outer silhouette. With the growth of the score CSV indicates the frame and pixels, next to the marked mask of the worst frame.

```bash
uv run scripts/cluster_lod_cracks.py /abs/dense-off/mask /abs/dense-on/mask /abs/dense-cracks.csv
uv run scripts/cluster_lod_cracks.py /abs/native/mask-base /abs/native/mask-cut /abs/native-cracks.csv --edge-px 8
```

### Status of verification

Verified code — `1d7d3ef1c`.  Mac M1 Pro with `JIVAT_MS=0` passed one run of NEWWORLD at 1920×1080 and 8 px. The game reached the end of the script and recorded 240 masks with the same camera matrices, two frames with color levels and 188 frames GPU measurement. I got the wrapper back 1because the auxiliary 30-second window cadence finished early. The scripts are now waiting for it after the measurement.

Metal combined `Visibility` with neighboring compute passes. The average intervals were 0,226 ms for `Update globals | Visibility` and 0,473 ms for `HiZ-mip | Visibility | Visibility-stats`. Their sum of 0,699 ms gives the upper estimate of the time of two passes of visibility. The exact allocation of these passages remains to be verified.

 Near after flying useful bytes of buffers landscapes grew 7 224 320 to 13 264 288,  244 128 is the 5 086 of transition records. All resident pieces occupied 64 905 296 bytes on the same score. The old value for the entire ring was cut by a string of the magazine length 255 characters. Free spaces in pages and index table require separate accounting.

 Mac masks showed an increase in 236 score from 240 frames.  +6 061 px maximum on 0, almost all of the increase is due to the outer contour of the ocean. Checking the common interior area of the two filled silhouettes left 209 frames with growth, +186 px maximum on frame 90. On the frame 239 score increased from 224 to 268. Isa 47 pixel-lost 43 snatched `NW_NATURE_TREE_NEEDLE_03`, 4 - `NW_NATURE_STEIN_03`. In 38 from 47, the selected cut on CPU did not cross the beam in the camera range. On `(932, 385)`, the initial hit on the card of a piece of `7_3` is within 864,79 m of the camera. On `(959, 392)`, the same case was found in a piece `8_3`. These transitions coincided directional open ribs before and after, and the convolution removed pairs of triangles with the opposite direction. This is the loss of the projection of the original geometry when simplified.

Six verified rays in the ocean strip of 0 frame hit the same L0 triangles in both slices. The three pieces were in 1 014–1 029 m from the camera between the two sides  Far, 1 000 and 1 064 m entry and retention thresholds. The first flyby left the containment zone, and the starting point of the second did not lift the unloaded pieces. At the start of the two masks, the magazine counted 24 922 and 24 887 resident mellets, respectively. The next check should bring the camera to both starts on the same route to coincide the residency.

On Ryzen, baking ×4 gave 439  1 894 008 triangles NEWWORLD. Game queue is stopped when [PR #1581](https://github.com/kaifaty/GothicAI/pull/1581) appears, which changes four shared render files.  Ryzen budget kept intact. For comparison of price, the total `77e7bfd1e40264c5aa5d82d44183514aa6fd933f` control from 2026-11-16,  `perf-market`, Vulkan 2560×1440, 4 060 frames, `Visibility` 0,0166 ms.

### Protection of the coating after the first run Mac

The leaves and other materials with the alpha test remain on the L0. Baking marks triangles through `ClusterLod::Triangle::locked`. The collector places them in separate terminal meslets and fixes the common positions of neighboring surfaces before partitioning into groups. So both the landscape and future import of their mixes use one warranty, and the shader treats the terminal with the usual cut-off rule.

Baking and census use material records and DDS headers from the base texture index. Geometry with opaque material and DXT1 or solid color is involved in simplification. Unknown format, alpha test, water, waves and author `dont_collapse` are saved on the L0. Texture swapping or `two_sided` tweaking when booting can make a basic opaque material a card. Before publishing a piece, the engine then stops the transitions that affect it.

For sharp folds, the assembler compares oriented triangles before and after the convolution. For a connected vanished area, it takes the maximum diagonal of its boundaries and half the length of the open circuit. The diagonal also covers pairs of counter faces, whose ribs are reduced in the contour. The error is made with the accumulated error of children. Synthetic check saves both sides of the card and compares the size of the thin fold’s lost cover to a cut error for three cameras.

`.wcb` v4 keeps the graph under the new rules with the previous layout.  2 and 3 versions read as basic geometry L0. Repeated `cook-world` replaces the old graph. Format and imprint of the base former.

Paired masks use the same route of the supply with exit behind the streaming rings before the start. Recording checks the camera matrix, the state of the Near/Far pieces and the completion of the download on each frame pair. Metal separately records `Visibility` intervals when the GPU profile is enabled.

 Mac 's second launch on `5d19ede8c` ends with code 0. Primary 1920×1080 and 8 px composition Near/Far coincidentally 240 pair. On the frame 239, the amendment reduced the gain from +44 to +1 px. Total 14 frames still increased the score, maximum +24 px on the frame 207. There, the original and coarse `10_5` rocks have the same chain circuit, but the 20 rays from 24 have a rough surface beyond the far plane of the camera. The two remaining hits are rounded to the depth of 1,0 purification, and two more lie next to it. CPU-checking all 96 new pixels in 14 frames found corresponding transitions in the far plane accuracy band. On average, two `Visibility` calls per frame took together 0,509 ms per 179 measured frames (p95 0,648 ms).

The transition sphere crossing the far plane with a margin of depth accuracy receives an infinite screen error. The reserve is calculated from the projection parameters and is equal to 4,77 m for the far plane 1 km and the near 10 cm. The spheres of ancestors cover the spheres of children, so when crossing the strip, the clarification retains the correct cut. Outside the band, the same projection formula applies. The rule is general for camera, screens and shadows and also applies to recording the transitions of custom meshes. The time frame count includes pixels in this band. Offline with this protection, all 96 rays again select the first opaque triangle L0.

After adding the band, `gothic-wcb-contract --gpu` checked 7 882 cut-off CPU and 198 slice Metal without a window  22 cut of three pieces for three passes. On Mac and Ryzen, the bytes of all 403 baked NEWWORLD ×1 files matched.

### Census NEWWORLD ×1 after coverage protection

One pass on 403 final `.wcb` v4. The top contains a 356 174 triangle from the 473 502 (75,22% against 66,40% task-wise 1b).  164 pieces have one level. Fixed materials give 121 561 triangle top. Distances to the center of the sphere are given for 1440 px vertically, 67,5° angle and threshold 1 px.

| Level | Triangles | Transitions | Distance of inclusion, m (median / p90 / maximum) |
|---|---:|---:|---:|
| 1 | 190 931 | 636 | 8 284 / 26 382 / 79 062 |
| 2 | 10 456 | 34 | 19 007 / 51 253 / 152 265 |
| 3 | 799 | 4 | 41 330 / 79 736 / 95 813 |
| 4 | 96 | 1 | 53 066 / 53 066 / 53 066 |

### Test setup Ryzen

Game launches on the code `92cfd935d`, RTX 3080, Vulkan with mesh shaders. For masks and rollers permission 1920×1080. ×4 pairs removed with threshold 1 px. The camera’s residence and matrix matched all 240 pairs of masks ×4. The upper section is actually included in the visibility zone: up to HiZ in two measurement forms CPU counted 823 and 1 521 interfering with L1, 6 and 40 mellets L2.

Useful GPU bytes with ready-made rings, in the first mask pose. The sum includes pages of vertices and indexes with raster and RT-indexes, 48 bytes of transition recording and 4 bytes of its index per medlet with a graph. Free and retired places in the pages are not included in the amount.

| Base | Near, L0 → count, byte | All Resident Pieces, L0 → Graph, Byte |
|---|---:|---:|
| NEWWORLD ×1 | 8 373 248 → 13 411 840 | 46 126 080 → 77 848 160 |
| NEWWORLD ×4 | 21 438 976 → 42 500 120 | 112 935 680 → 248 092 000 |

 GPU `triangles` includes triangles of the frame along all aisles. Time in the table - average for ordinary frames after recording rollers and masks, in MS.

| Type ×4 | Triangles, L0 → Graph | GPU whole | Visibility | GBuffer | VSM-visibility | VSM-rendering |
|---|---:|---:|---:|---:|---:|---:|
| Nearby | 1 249 453 → 1 060 266 | 3,075 → 3,404 | 0,0238 → 0,0310 | 0,195 → 0,203 | 0,166 → 0,229 | 0,183 → 0,197 |
| far | 6 862 180 → 6 045 335 | 4,417 → 4,452 | 0,0553 → 0,0668 | 0,418 → 0,414 | 0,316 → 0,417 | 0,682 → 0,645 |

The ×4 score is not yet valid. The increase is in 129 from 240 personnel. Worst, 124 frame, gave +453 605 px. The L0 benchmark filled the area above the ridge with stripes where the slice shows the sky.  453 599 px is above the line 400. Eight rays in this area are tested on all 439 source pieces ×4. Among them, `(8,0)`, `(350,200)` and `(1800,150)` were in the white pixels of the reference, although there are no triangles in the frame for these rays, including water. Six more pixels below the 400 line fall into the same L0 needle cards in both slices. In the 127 frame, the false coverage appears with the graph turned on. The cause of the failure in the route of rasterization or capture of depth Vulkan is not yet isolated.  VSM pass is skipped during mask shooting. The comparison was not excluded.

NEWWORLD ×1  8 px has been tested for Ryzen. For all 240 pairs, residency and matrices matched, score growth in 0 frames.  762 px maximum in both passes.  207 shot 102 → 102 px, 239 shot 222 → 222 px.  6 428 231 triangle per frame, GPU 4,161 ms `Visibility` 0,0626 ms, `GBuffer` 0,599 ms `VSM-visibility` 0,492 ms, `VSM-rendering` 0,999 ms.

 1 px `perf.sh` removed `market` from 2560×1440  `595f3475737161cdd2d426bc6f311901a481363b`.  `77e7bfd1e40264c5aa5d82d44183514aa6fd933f`, `perf-20261116T121503Z-26807/market/repeat-1` from 16 November.  `Visibility` 0,01658 → 0,01633 ms per 4 060 and 3 880 frames p95 in both cases 0,01946 ms. On one measurement, the difference is on average 0,00025 ms. Controls have not been re-started.

Artifacts ×4 outside git, in `artifacts/` folders results of the task. `dense-off-on.mp4` puts the original span on the left, the cut on the right. `dense-levels.mp4` record the same span with color. Both videos on 240 frames. `dense-near-off-on.png`  `dense-far-off-on.png` shows pairs of panoramas, `dense-frame124-mask.png` retains two masks of the controversial frame. Four applications `quiet` occupied 103, 105, 107 and 57 with (6 min 12 from the window) and came out with the code 0. ×4 database on Ryzen removed after run.

### Control of striped triangles

The strips from the first run ×4 are visible in a normal color frame and in masks. In the left half of the L0 clip and in the right half with a cut, they overlap the sky and the earth. Search for large areas of abnormal color highlighted 166 and 120 from 240 frames, respectively. He served for the search of frames and did not exclude pixels from the counting of slits.

Launch A on clean `origin/main` `ee20d3a5a7a8d4cd577a0ffd123481e65cb1212a` I used the same route 1920×1080, Vulkan with mesh-shaders and `JIVAT_CLUSTER_LOD=0`. For the `main` reader, the converter baked v3 in a separate folder from the same 439 GLB.  2 195 sections of L0 and tissue set with v4.  `main` assembly tested the length and SHA-256 of each GLB and the composition of all 439 pieces. On the 0 control flyby of 240 frames with stripes, the panorama is clean. The run took 29 from the game.

Branch expanded the interface of the material even at zero coloring. The mash shader recorded the material attribute and for flows beyond the actual boundary `SetMeshOutputsEXT`. Water tessellation reads unwritten attributes of complementary triangles. Now the record is limited to `vertCount`, the tessellator discards the supplementary patches with zero external coefficients before reading the attributes, and the debugging level number occupies the senior 16 bits of the former flat material attribute. The younger 16 bits still contain the material number. The path of samples of objects retains a separate index payload. [ mesh shader outputs](https://docs.vulkan.org/glslext/latest/glslext/ext/GLSL_EXT_mesh_shader.html) · [Dropping the patch](https://docs.vulkan.org/spec/latest/chapters/tessellation.html#tessellation-patch-discard)

`cluster-lod-verify` remove both ×4 packages in one run. He starts with `[INTERNAL] clusterLod=0` and removed `JIVAT_CLUSTER_LOD`, record L0then asks `cluster-lod source on` and he goes into the same world through OLDWORLD. The streamer at the new entrance loads the graph. Threshold set `JIVAT_CLUSTER_LOD_PX=1`. Both `mask-base` and `mask-cut` complete entries are compared by the same command as the other routes.

 B launch on `eef6a4d6e14d067bba50b84951f0e5a76e9e9789` confirms both Vulkan packs with mesh shaders. In the starting position, L0 loaded 0 records transitions, when re-entered — 73 400. In both conventional 240 rollers of frames and 0 frames with striped defect. On the 124 frame, the masks were given 246 → 246 px. Both shader edits checked in one launch. A and B finished with code 0 and totally 2 min 41 window-line.

Strict score still up on 9 from 240 staff. On the frame 102 (3,4 s) on the right of the horizon line, in the `x=1521–1728, y=362–376` bands, the gain +1 340 px. On the frame of 177 in the `x=249–345, y=418–425` band gain +408 px. There are no such spikes in the neighboring footage. On 22 -verified beams from these areas, there is no opaque surface or water in front of the far plane in both slices. 16 the rays were met by the same fixed L0 needle cards, while 6 passed the triangles of both sections. Working hypothesis – difference in bitmap coverage of cards in another grouping of L0, including HiZ and the choice of a mip. Diagnostic intersection of two filled silhouettes leaves 14 new internal pixels on 5 frames. Strict acceptance uses the reference silhouette and all 240 frames without exception.

After the merger of the imposters from #1581 regular rendering gives them `fId`And the landscape mask checks the concealment of static objects at the very drawing. The contract of the meddlings passed 11 728 checks on Vulkan without a window. The raw files of the two additional runs are saved outside git in `cluster-lod-3/control-main-dense-off` and `cluster-lod-3/verify-dense-fixed`. In the second folder, `artifacts/` contains corrected flyby and pairs of panoramas, `fly-levels.mp4` - color, `cracks.png` - marked frame 102.

### Last inspection of the cover ×4

The user received corrected flight and coloring of levels. The last `cluster-lod-verify` agreed launch on `0be04b3a3` ended with the 0 code and took 1 min 58 from the window Ryzen. The same ×4 base and 1 px threshold gave 240 pairs of masks with the same matrices and residency. In 100–104 and 175–179 frames, the temporary capture kept R32F deep after HiZ, GBuffer and water shields.  GBuffer Alpha Channel distinguishes between no recording, opaque material and alpha test. All 20 depth captures after water matched PNG masks in the captured area.

Strict score increased in 8 from 240 staff. Maximum gain +3 674 px on the frame 176, `x=1376–1871, y=367–389` at 1920×1080. Of these pixels, 3 553 hit the pass capture. All recorded depth HiZ on L0, 333–354 m from the camera on its axis. GBuffer,  GBuffer alpha test and water didn't record any of these pixels. The far plane was at 1 000 m. Ten rays did not confirm depth with the original triangles. Nine did not hit the landscape to 1,2 km, the tenth met the tree cards at 377 m, at 24,8 m beyond the depth HiZ. On the frames of 102 and 177, the spike did not repeat. All 1 340 and 408 of the former disputed pixels are respectively empty in both fresh masks.

The working hypothesis is the excess single-frame depth of L0 walls in the Vulkan. Checking leaves all pixels in strict count. The hypothesis, boundaries and frames are recorded in [debt #1588](https://github.com/kaifaty/GothicAI/issues/1588). The archive outside git is in `/mnt/shared/gothic-ai/cluster-lod-3/dense-depth-probe/`. It has `stages-frame-176.png`, `cracks.png`, previous and recent recording of the frame 102, `cracks.csv`, `stage-counts.json`, raw buffers and temporary capture edits. The user received the balance on ×4, taking into account the net overflight and the result NEWWORLD ×1 at 8 px.

##  5 task: what is built

### Census of your own snags

Three Release launches on Mac M1 Pro without playing. `content-convert cluster-lod-census --meshes` reads each `meshes/meshes.json` record through the game bootloader, builds a graph and outputs TSV across the asset, by set and throughout the sample. Size covers the arrays of the graph, time - the call of the collector. Transition is considered once in a sphere with a complete error. Distance measured to its center at 1 instance scale, vertical FOV 67,5° and 1 px threshold at 2560×1440.

| Set | Mesh | L0 | Top, triangles and lobe L0 | Fixed | L1, median/ p90, m | L2, median/ p90, m | Assembly, Ms | Counts, byte |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Working `content` | 27 | 138 395 | 33 239 · 24,02% | 3 360 | 188,607 / 660,101 | 869,319 / 1 907,675 | 573,141 | 6 654 117 |
| Remaster, four sets | 60 | 194 053 | 80 324 · 41,39% | 3 424 | 207,677 / 922,993 | 963,693 / 2 425,730 | 740,203 | 11 036 969 |
| Working, `stress-base --meshes 2` | 27 | 1 275 365 | 38 393 · 3,01% | 3 360 | 2,737 / 120,380 | 96,179 / 633,783 | 10 242,695 | 46 471 878 |

| Level | Working | Remastered | Weighted |
|---|---:|---:|---:|
| 0 | 138 395 | 194 053 | 1 275 365 |
| 1 | 65 941 | 80 139 | 635 389 |
| 2 | 30 357 | 31 795 | 315 715 |
| 3 | 13 236 | 13 530 | 158 145 |
| 4 | 7 494 | 7 494 | 80 756 |
| 5 | 1 350 | 1 350 | 39 736 |
| 6 | 170 | 170 | 17 246 |
| 7 | 0 | 0 | 6 658 |
| 8 | 0 | 0 | 2 288 |
| 9 | 0 | 0 | 208 |

The working set 138 transition L1 and 72 transition L2, the remaster 175 and 76And the weighted ones 1 249 and 667. The alpha test materials fixed 3 360, 3 368 and 3 360 triangles respectively. In all three sets of 0 triangles with `materials.json two_sided`.  56 of the fixed triangles of the remaster – water. Bilaterality is read by the rules of the engine from `materials.json`.

Remastered from `content-staging/market-set/content` (21 mesh including canopies), `furniture-omni-set-2-city` (14), `harbour-life-8` (12) and `hearth-36-city` (13). Total 60 records with repeats between sets. Homes from `remaster/market-house` and `remaster/harbour-hut` geometry lies in the editing of pieces of the world. Their triangles outside the census `meshes.json`.

In the working set, the simplification is primarily for furniture. The top of the workshop bed contains 1 657 from 18 867 triangles  1 896 from 15 130, rich cabinet from 548  10 604. The top fraction describes the limit cut. At the real 1 px threshold, half of the transitions of the worker are L1 requires a distance of about 189 m and L2 — 869 m. A normal bed part of L1 is available from a median of 4,5 m. The market overhang contains a 402 of 2 040 triangles its L1 in this original version has a median of 3 993 m. In a set of dense furniture top - 10,09%, in the market set — 79,45%.

Weighting broke each triangle into 16 in 22 out of 27 meddles. The throne, two tall beds, a rich wardrobe and a fishing net remained in their original density due to writing and reading limitations GLB.  L0 has grown by 9,22 times. The top has increased from 33 239 to 38 393 triangles half of L1 switches from 2,74 m. The sample shows how much the added partition of the same surface costs and where it is removed. The new relief, folds and seams will have a threshold determined by their own error. Copy after census deleted.  TSV linear outside git in `~/gothic-ai/cluster-lod-5/census-{working,remaster,dense}.tsv`.

### Storage and painting

- `content-convert cook-mesh-lod` writes GLB file version `.clod`  2. The header from 48 bytes contains the signature, format versions, GLB bootloader and collector, size and CRC32 GLB, CRC32 useful data and five array lengths. Behind it are the tops, the numbers of the vertices of the meshlet, local indices, clusters and transitions. The file is published atomically. After replacing GLB or changing the version, the graph is baked again. Converter only specifies substitutions for MOB from the finished database directories. An unsatisfactory index entry or reading error of an individual GLB is entered in the journal. The rest of the stains are still baked. `building_set.py compose` transfers the graph along with GLB, and `enable` rejects the set with the outdated graph before replacing the workset. [Delivery of graphs to player](../../../docs/content-delivery.md#plan).
- The game reads the appropriate graph when loading a static substitution from `meshes.json`.  GLB key, layout, links and anchored materials are checked while reading. Outdated, missing and unusable graph leaves the usual packaging. If the graph file was and the reading failed, the journal receives one line with the name of the mesh.  `levels` and Imposter Records Keep Discrete Path. Wind and strand materials remain in the normal path, alpha test and bilaterality are fixed to the L0.
- In raster buffers, each material stores L0 first, then the remaining levels. `DrawClusters` connects the smorgasbord to the specimen, its world-wide cut-off sphere and a pair of transitions. Main view, HiZ, cascades and VSM use the error on the main camera and the same selection passage as the landscape. BLAS and the inventory takes a range L0. The collision form, shell and hit points are constructed by the former packaging of the original GLB.
- `JIVAT_CLUSTER_LOD=0` switch off the landscape and the meddling. `JIVAT_CLUSTER_LOD_MESHES=0`  `[INTERNAL] clusterLodMeshes=0` only manages the graphs of the mesh. `JIVAT_CLUSTER_LOD_PX` and `=levels` coloring common. Format and imprint of the base former.

### Metal island

`gothic-wcb-contract --gpu` compared with CPU for 7 slices in the main form, HiZ and cascading shadows for two instances of a single graph. The specimens have different transfers, turns and uneven scales. In the same position and at the same threshold, they chose different levels. The check also passed 7 882 comparisons over 403 chunks of the landscape, including 198 launches of its passes on the Metal.

One window run on Mac M1 Pro with `JIVAT_MS=0` completed for 203 c and downloaded 20 graphs including market overhang with 1 116 clusters.  180 masks L0 and cut at 1 px  3840×1918. Strict score grew in 52 staff, maximum increase +12 px framed 39, 40 and 42. Maximum initial and final slits on the record - by 8 637 px. In 39 and 40 frames, all 12 new pixels lie near the external circuit of the reference. In the 42 frame, the `(813, 341)` pixel next to the original hole hits the opaque `NW_HARBOUR_FISHINGNET_01` iron on L0 and passes the selected slice. The Transition Mistake for this Area — 0,737 px. Masks and CSV in `~/gothic-ai/cluster-lod-5/mac-dense/`. On Metal, the frame triangle counter is not available.

The frames with a change in the 168 score have new passes. Of these, 147 lies within two pixels of the outer circuit, 19 is adjacent to the original holes. Two more lie three pixels away from the outer circuit of the network rack `NW_HARBOUR_FISHINGNET_01`, vob 25912.  `(851, 307)` in 128 CPU Confirms the Disappearance of the Iron Roll. In the 163 frame, the `(811, 308)` beam still crosses the rope of the selected slice, and the coated Metal pixel is one pixel away from it. These observations are left in strict count.

Island on Ryzen completed the route from 900 personnel and 835 contract checks 0. Tracing found no appeals to prohibited ways.

### Test setup Ryzen

`cluster-lod-meshes` passes by market sheds, boxes and barrels in NEWWORLD. The test bench uses RTX 3080, Vulkan with mesh shaders and VSM, resolution 1920×1080.  `cluster-lod base` sets 0 px threshold, so L0 and slice are shot in one run. `cluster-lod normal` returns the run threshold, and `cluster-lod levels` includes coloring. The mask is removed from the depths of its static GLB substitutions, including entries without a graph. `cluster_lod_cracks.py --geometry meshes` compares frames with matching matrices and residency on the inner region of the reference mask.

In the heavy set, the working content is supplemented by `NW_CITY_MARKETSTALL_ROOF_01` from `market-set/content`. `stress-base --meshes 2` weighted 23 from 28 interference canopy increased from 2 040 to 32 640 triangles L0. At the canopy 33 junction L1, with 1080 px vertically and thresholdly 1 px distances to the centre of their spheres start at 0,81 m. The barrel has a median L1 — 24,48 m. The camera runs in 12–34 m from nearby canopies and objects. The game loaded 20 graphs and ended in 114 s, code 0.

| Long-distance posture ×16 | Footage with a GPU counter | Midpoint of the frame triangles |
|---|---:|---:|
| L0, 0 px | 224 | 11 202 225 |
| Slice, 1 px | 233 | 8 451 562 |

The counter sums up triangles along the frame passages. The difference was the 2 750 663 triangle, or 24,6%. Both video recordings and coloring contain 180 frames at 30 frames / s. Comparison on left L0, right slice — `fly-off-on.mp4`. Colouring — `fly-levels.mp4`. Clips, masks, `cracks.csv` and marked worst frame `cracks.png` lie outside git in `~/gothic-ai/cluster-lod-5/ryzen-dense/` and `/mnt/shared/gothic-ai/cluster-lod-5/ryzen-dense/`.

Strict score at edge band 1 px grew in 132 from 180 frames. Maximum throughout the record — 2 784 → 2 785 px. In the worst frame 140 — 1 256 → 1 261 px with total internal area 121 223 px. All five new passes fall into `NW_HARBOUR_FISHINGNET_01`: `(832, 154)` is vob 26074 iron at 241 m `(187, 166)`, `(197, 167)`, `(199, 168)` is the vob 25911 rope at 312–319 m `(345, 166)` - vob 25912 rope on 287 m. The rays on CPU cross both sides of the original parts and no triangle of the cut. Screen errors of transitions — 0,534–0,917 px. Five pixels extend the four original rack and network holes. In all eight frames with a gain from four pixels 33, the verified beams confirmed the loss of coverage on the iron and rope of these three vob, with errors in the removed transitions 0,404–0,992 px. The fixed material with the alpha test remains on L0. Strict verification ended with code 1.

Throughout the record appeared 266 new passes and closed 16 original. From new 60 they get into a band that's two pixels wide at the outer circuit, and they're also in a band 181 adjacent starting-hole. Of the 25 remaining 23 rays on CPU confirm the disappearance of coverage of the same network racks, two more pixels have ambiguous cause. Strict score includes them all.

**Working set, 8 px.** In the same resolution, the game loaded 16 graphs and ended in 104 s, code 0. The edge band 8 px. The score increased by 49 from 180 staff. The maximum recording is 449 → 450 px, worst frame 77 — 280 → 286 px at the inner area 104 635 px. The first new pixel in this frame `(1906, 271)`. In the far-off position, the average number of triangles in the frame was 3 397 188 per L0 and 3 258 199 with a slice measured by 115 and 104 frames respectively. Masks, CSV, marked frame and counter in `~/gothic-ai/cluster-lod-5/ryzen-native/` and `/mnt/shared/gothic-ai/cluster-lod-5/ryzen-native/`.

Both Ryzen game runs took 221 from the window by log queue. Weighted copies deleted after recording and disassembling masks.

### Accepting coverage of your impediments

For the landscape remains a strict score without growth in each frame. For its mixes, the script still counts all the gaps in the inner region of the mask L0. An increment is allowed if CPU confirms that each new pixel of the background is within the projection of the error of the selected transition.

| Saved comparison | Growth-based personnel | The highest growth, px | New/closed passes, px | Loss of coverage confirmed on CPU, share of new |
|---|---:|---:|---:|---:|
| Ryzen, Vulkan ×16, 1 px | 132 / 180 | +5 (frame 140) | 266 / 16 | 55 / 266 (20,68%) |
| Ryzen, Vulkan, work-piece, 8 px | 49 / 180 | +6 (frame 77) | 66 / 6 | 0 / 66 (0%, rays untested) |
| Mac, Metal ×16, 1 px | 52 / 180 | +12 (staff 39, 40, 42) | 171 / 22 | 2 / 171 (1,17%) |

Confirmed pixels are those where the CPU beam crosses the original part and passes by the selected slice.  Vulkan tested 57 of different beams, on the Metal — 38. For verified transitions, their projected error is given. The fall of each new pixel into the area of this error CPU did not confirm in any of the three comparisons. The distance from the pixel to the cut-off circuit was not measured separately.

**2026-11-19.** The host watched the flyby ×16, confirmed that the halves matched, and accepted the remainder of the change in coverage on the saved runs. Thin opaque details can disappear from the cut when their thickness on the screen and transition error below the threshold LOD. In the worst ×16 frame, rope and iron transitions yielded 0,53–0,92 px at the threshold 1 px. This is accepted as a property of the method.

## 5. Measurement budget

 [draft-rule](../../../AGENTS.md): 1 does not occupy the Ryzen window, 2 uses one game run  3: no more than four launches on Ryzen (about 20 window minutes) and two on Mac by the user 19 november challenge 5 - up to three launches on Ryzen (around 15 window minutes) and one on Mac. The price control is taken from the last general measurement of the `main`. More runs require user consent.

## 6. What we're not doing

- Small Triangle Rasterizer and Visibility Buffer.
- Streaming cluster pages from the disk: the entire graph of the piece is loaded with the piece.
- Hierarchy for foliage, fabric, characters and strands.
- Change the format of the base and its fingerprint.
