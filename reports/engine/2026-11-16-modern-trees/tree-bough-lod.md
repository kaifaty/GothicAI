# Simplifying eating on your feet

Step scouting 4b, 2026-11-19. Here, **paw** is the whole needle of one first-order living branch that it collects `dress()`. A separate hanging cluster or hand at the end is part of the paw. [Plan of trees](../../../docs/trees-plan.md#plan), [spruce-and-drive](../../content/2026-11-trees/fir/README.md#what-was-built).

## Summary

Pilot selects cut of crown in the main form by `hierarchy` from the recording of the mesh. The default flag is off. Compact feed and dissolution are only included for loaded hierarchy interstitials. [Device and test bench](#local-slice-in-the-engine), [off-scheme](#the-price-of-the-circuit-off).

Changes of GLB wood and shadow models in such spruce also go into dissolution in the strip around the threshold, as a joint with an imposter. [Smooth change of wood and shade](#smooth-change-of-wood-and-shade).

 [merger-test](#merger-sample) built a 1 673 parent for 7 175 source cards. On the 200 px, the cut holds all 45 167 triangles, the previous model gave about 19 239. On 100 px, the cut passes the tolerances of the whole tree at 44 717 triangles (19,81× L3). On 70 and 50 px, the clearance is already out of tolerance. The top of the strip is checked by all parents according to the initial needles and finished section of children. At the first mipe with the alpha threshold 0,5 at the measured maximum 725 parents go beyond the admission. The sheets and data are transmitted to the leader for solving the problem 3.

The trunk and axes of the branches remain common to the entire 3D crown. The shoots merge into clusters, clusters and remaining shoots into the paw, neighboring paws into part of the tier. Each fusion has its own dissolution band by size on the screen. In one frame, the top and bottom, the near and far sides can be on different steps. When departing, the same groups take turns leaving for the corresponding areas of one imposter.

In calculation, the whole paw was baked on one plane, on the cross and on three crosses along the branch. In the angle from the ribs, the single plane with its baking loses all visible needles. The cross returns the covering, but there is a mistake in the position of the lumens. According to the given numerical criterion, the cross passes to 4 px on its own paw and to 2 px after transferring to the other paw of the same type. In spruce with a height of 50 px, even the smallest paw has a calculated size 2,6 px. Four common cross types are only admitted outside the current imposter's borders.

In the calculated curve for a decrease in height by 1 % changes to 2,06 % of the original needles in 3D and to 3,96 % with regard to the junction. With the previous change of GLB, the view is updated immediately at the entire crown. Smooth curve weighted by version contribution. Both are served in the strip, and the common wood is worth the 6 422 triangle until the last section leaves. On the clip of the old transition at 200 px, the presenter noticed that spruce darkens and loses light layers. Therefore, when merging, we separately compare the normal, openness and bright part of the crown. The curve shows the rate of replacement, and the stealth will check the future flight back and forth.

## 1. How other projects do it

| Primary source | Decision and numbers | How does it relate to the paw |
|---|---|---|
| SpeedTree Modeler and Unity | The tree has a common curve LOD. Generators select branches by size, concealment and weight, the branch can shrink to the axis, the remaining fronds lose segments, some leaves increase. Frond — net pole-axis. Leaf Map Maker bakes the color and normal of the group of leaves. Unity documents the geomorphing of the mesh and the overlap of two representations at the output to billboard. | You can separate a stable axis and changing filling. The phrase "SpeedTree independently selects the baked card of each branch in the frame" remained unconfirmed by the retelling. [LOD](https://docs.unity3d.com/speedtree-modeler/manual/level-of-detail.html), [Frond](https://docs.unity3d.com/speedtree-modeler/manual/frond-generator.html), [Leaf Map Maker](https://www.youtube.com/watch?v=eHlKRU5D6Z8), [Unity SpeedTree fade](https://docs.unity.com/en-us/engine/6000.7/script-reference/unityengine/lodfademode/speedtree) |
| Epic, Fortnite Chapter 4 | `Preserve Area` transfers the area of the removed parts to the remaining ones, expanding the open edges.  300–500 thousand peaks instead of 10–20 thousand.  Epic test bench could have been cheaper than alpha masks. Wind receives branch index from UV and baked position and branch rotation. | The area is needed as a separate goal, and the price depends on the empty pixels of the cards. [Discussion Epic](https://www.unrealengine.com/tech-blog/bringing-nanite-to-fortnite-battle-royale-in-chapter-4?lang=en-US) |
| Epic, Nanite Foliage | Experimental Assemblies they use the scattering of the scattering, up to about 65 thousand-piece. Far level - voxels, up to 128 block 4³ on the cluster mistake. One tree in the Witcher 4 demo has had its disk size reduced from 3,5 GB to ~29 MB streaming memory for one angle from 36 to 2,7 MB. | Reusing templates is good for memory. Hierarchy, voxels and their rasterization – opportunities Nanite. [Documentation Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage) |
| Guerrilla, Horizon Zero Dawn, GDC 2018 | Components are baked in UV, made chains of LOD and assembled in SpeedTree. Example of the ~10 000 → 2 600 → 1 200 → 200+12 → 12 triangle. Movement of the tree, branch and leaf separate. Shadow mesh separate, boundaries 8/80 m, distant mesh solid and static. Coverage of each mip is verified after bilinear reconstruction and threshold 0,5. | Compare projections after alpha test, count shadow separately from color. [Report Guerrilla](https://media.gdcvault.com/gdc2018/presentations/gilbert_sanders_between_tech_and.pdf) |
| Sucker Punch, Ghost of Tsushima | The trunk and branches are controlled by joints with a local wind, the leaf has a separate noise.  GDC report reveals GPU herb. | Primary source confirms separate wind. There are no thresholds and method of LOD branches in these publications. [Sucker Punch](https://blog.playstation.com/?p=345372), [GDC](https://gdcvault.com/play/1027033/) |
| Ubisoft, Assassin’s Creed Shadows, SIGGRAPH 2025 | Separate simplified BVH foliage without top animation. For GI, the area of solid triangles was reduced by an average opacity under the triangle. It cost 60 % of total alpha-test, limiting two any-hit — 82 % on their stage. | Proxy for rays has its own criterion for light transmission. [ Ubisoft report, slides 28, 32, 84–88](https://advances.realtimerendering.com/s2025/content/Advances%202025%20-%20Raytracing%20the%20world%20of%20Assassin%27s%20Creed%20Shadows.pdf) |
| Décoret and co-authors, SIGGRAPH 2003. Behrendt co-authors, 2005 | Billboard clouds project close to the same plane edges in RGBA with normal. Behrendt group the foliage in branching order, use the 1–3 plane in the proportions of the group and 50–200 planes per tree. The variable light atlas occupied 2–5 MB vs. ~1 MB with baked light. | First, select the plane to the geometry, then bake. An extra angle returns the coating from the rib, but increases the redrawing. [Décoret](https://graphics.cs.yale.edu/sites/default/files/bc03_0.pdf), [Behrendt, §§2.1–2.3](https://graphics.uni-konstanz.de/publikationen/Behrendt2005Realisticrealtime/Behrendt2005Realisticrealtime.pdf) |
| Max, Deussen and Keating, 1999 | Hierarchy of repeatable parts, 1–2 templates per step, six projections with color, normal, depth. Selecting about one screen pixel per texel, adjusted for the nearest point. | It's an offline reference for reuse. When the stains are removed, the stains are removed. [Article](https://escholarship.org/uc/item/1sx886nk) |

The fusion of alpha layers changes both the lumen and the set of front colors. The average tone of surviving pixels may match for large holes. For mip, you need to store the coating separately, weigh the color alpha in a linear space and spread attributes at the edges **inside**. The mip level that retains the total coating does not restore the disappeared subpixel geometry. The total alpha-to-coverage for two layers at 50 % can leave only 50 % of the original coating. The threshold of two versions should divide the same countdown into two additional parts. TAA averages noise, and the change in depth can reflect the trace of history. Check noise in place, footprint in motion and shadow separately. [GPU Gems 3, §4.6](https://developer.nvidia.com/gpugems/gpugems3/part-i-geometry/chapter-4-next-generation-speedtree-rendering), [Wyman and McGuire, Hashed Alpha Testing](https://research.nvidia.com/sites/default/files/pubs/2017-02_Hashed-Alpha-Testing/Wyman2017Hashed.pdf), [Decima, slides 39–41](https://advances.realtimerendering.com/s2017/DecimaSiggraph2017.pdf).

### Hierarchy section and smoothness over time

- **Nanite, report Epic 2021.** Clusters on 128 triangles are combined in a group, thinned approximately twice with the preservation of a common external boundary and again divided into clusters. The group divides the same boundary and error, so the neighboring clusters change in concert. The cut selects nodes whose own projected error fits into the tolerance, and the parental one already exceeds it. Different areas of the mesh are at different depths at the same time DAG. Replacement of each binary group. The report relies on an error smaller than a pixel and TAA, and a partial coating of thin disparate foliage is highlighted as a separate problem. For us, a cut from different depths is useful in itself, and the leap of alpha coating and tone requires its stripe. [Karis, Stubbe, Wihlidal, SIGGRAPH 2021](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf).
- **Progressive mixing Hoppe.** Local operations of opening the top and slamming the rib form a hierarchy. Screen error cuts at different depths. With morph, detailed connectivity is already there, the tops smoothly diverge from the parent or converge to him, and the extra edges are removed at the end. This is suitable for cards with appropriate tops and UV. Two independent seals with different depth and alpha need a separately agreed substitution. [Hoppe 1997](https://hhoppe.com/vdrpm.pdf), [Hoppe 1998, §4.2](https://hhoppe.com/svdlod.pdf).
- **The hierarchy of leaves Deng, Zhang and Jaeger.** The authors combine the leaves in pairs from the bottom up inside the subtrees and select the cut according to the distance and visibility of the first-order branch. In their scene with spruce 454 491 polygon was reduced to 28 055 in distance and up to 21 129 in visibility. Too low weight of the side branch spoiled its silhouette. In Remolar and co-authors, the trunk is separated, and pairs of leaves are selected according to proximity and coplanarity. These are the primary examples of local associations. They do not measure the smoothness of the alpha-card tone between neighboring frames. [Deng and co-authors, rice. 6](https://nlpr.ia.ac.cn/2007papers/gjhy/gh109.pdf), [Remolar co-authors, WSCG 2003](https://www3.uji.es/~ribelles/papers/2003-WSCG/wscg03.pdf).
- **Smooth contribution of foliage.** Cook and co-authors maintain a stable order of removal, smoothly reduce the area or opacity of disappearing elements and separately compensate for the change in contrast. In the work on coniferous Deng and co-authors replace the needle with a translucent line when its width falls below 1 px, then drain adjacent lines. The first result is obtained in an offline render, the second relates to the width of a separate needle. They provide a benchmark for smooth contribution and contrast checking. [Cook co-authors, §§3.2–3.5](https://graphics.pixar.com/library/StochasticSimplification/paper.pdf), [Deng  Continuous LOD Model of Coniferous Foliage](https://citeseerx.ist.psu.edu/document?doi=cbf68bd9bf092c9dd0d29449e5234bcc72937f61&repid=rep1&type=pdf).

## 2. Engine and price of choice

- Now CPU once per frame selects the level by the screen height of the entire instance and hysteresis 10 %. `StaticMesh::levelMeshlets` returns one adjacent slice to the material, `VisualObjects::preFrameUpdateLevels` changes the ranges of the picture and shadows. `preFrameUpdateStrands` leaves the beginning of the strand range and changes the length of the prefix and thickness. For several different versions of paws in one material, either several ranges are needed, or a choice when revealing the visibility list. A simple reduction of the prefix does not do this. [Scale](../../../Jivat/common/graphics/meshlevels.h), [slice](../../../Jivat/common/graphics/mesh/submesh/staticmesh.cpp#L299), [update](../../../Jivat/common/graphics/visualobjects.cpp#L983), [strand](../../../Jivat/common/graphics/visualobjects.cpp#L1079).
- CPU can collect a checklist by paws, conveniently check the counters and the result GPU. If you put a cluster on your paw 48 B × 235 gives 11 280 B by tree (~11 MiB on 1 024 trees) per copy and one range, in the band two ranges double this estimate. This is before downloads of dirty ranges, CPU copies and 240 640 visibility checks paw per frame if all trees are visible. Cluster on tier reduces the number of records, but forces at once to change different size branches in one silhouette. Choosing each medle would tear the paw if the medlets of one paw independently decided to change the version.
- The preferred path after form check is to reveal a slice of the hierarchy of mostly `visibility_pass` after the current selection of the entire tree. If the sphere, error, bandwidth and ranges of the daughter nodes and geometry occupy 48 B per event, 1 668 events will give about 78 KIB per asset to sheet bands and maps. Total weight on the merger reads its mellets. Outside the strip is served selected cut, inside the strip the parent and the replacement children. Current task record – 16 B per smelter in each active, normal form. Even 235 records on 1 024 wood – about 3,7 MiB buffer in appearance, up to additional meslets and transitions. Capacity to count at maximum the entire cut with overlaps, without multiplying by shadow. Landscape Hierarchy Shows the Choice by Screen Mistake of Parent and Child Cluster. The loader excludes foliage and objects from `levels`. [Clusters](../../../Jivat/common/graphics/drawclusters.h#L17), [sign-up](../../../Jivat/shader/materials/visibility_pass.comp#L202), [capacity](../../../Jivat/common/graphics/drawcommands.cpp#L330), [landscape-hierarchy](../../../Jivat/shader/materials/cluster_lod.glsl#L46), [loader](../../../Jivat/common/resources.cpp#L864).
- The full-size mesh of its static mesh allocates space under the 64 vertex and the 64 triangle, roughly 3 328 B geometry plus the sphere. In the classical path, the team sends 192 vertex calls to the mesh, even if the cross has a 4 triangle. If you put the middle and far versions of each paw in separate meslets, you add ~1,5 MIB to the asset, and you will have the work of empty slots. For small cards, you need a compact list of instances, combined by material and type, with paw boundaries in metadata. The standard meslet passage remains for complete geometry. Packing different paws in one ordinary meslet requires a separate cutoff of primitives, otherwise hidden paws are also served. [Packaging](../../../Jivat/common/graphics/mesh/submesh/packedmesh.h#L24), [buffer](../../../Jivat/common/graphics/mesh/submesh/staticmesh.cpp#L155), [routine](../../../Jivat/common/graphics/drawcommands.cpp#L349).
- Both versions go in the same GBuffer with a common complementary cut-off. In the strip, the price of geometry is equal to the sum of the two versions, the area of candidates before discarding is up to the sum of their areas. A dense angle can bring the price of pixels closer to double only for changing needles, without re-drawing the trunk. With different orientation, the total area can change outside the band. Real fragments measured with a counter. On the current `main.frag` path, the alpha threshold 0,5, the material with `BK_HASHED_ALPHA` in GBuffer with TAA, the threshold changes over time, in the shadows it remains 0,5. The map variant now makes part of the samples before discarding. Historical landmark of forest A - 0,19–0,22 ms GBuffer per thousand triangles per spruce at 1 007 firs, separately 0,8–1,7 ms pixel component on the appearance. This is the price of the previous layout, not the forecast for large cards. [Shade of material](../../../Jivat/shader/materials/main.frag#L1027), [forest](tree-cost.md#the-curve-triangles-ate--ms), [geometry](research/opt_geometry.md), [distant](research/opt_far.md).
-  `codex/tree-smooth-near` (`c2b843b9c`, `732eb9734`) already has `_CARD_ID` as a separate whole at the top, rankings, and shortening of the range on the beginnings of mellets, length of `K` in `InstanceDesc.animPtr`, stable cut-off by UV, rank and instance.  560 to 400 px remains from 100 to 80 % of cards  80 % before the hard shift is lower 200. Fractional cards excluded from the record HiZ.  200 px list with comparable form error  37 281 triangle to 5 645  L2. This is melting cards, without baking the area of the disappeared groups. [Prefix measurements](tree-smooth-lod.md#3-calculation-without-play).
- The movement of the tree uses the position of the top at rest, the common pivot for the tree, the height and coverage, the parameters of the current and previous time.  `COLOR_0` R sets the weight of the branch, G its phase, B shivering needles, A openness to lighting. The same RG numbers at the control points, the same tree parameters and local positions give the same motion of these points. The plane between them interpolates the wind field and does not reproduce the fine tremors of each initial shoot. And now it's going through the normal length of the GBuffer. For baked A, a separate sample of the proxy material or verification of its approximation at the vertices is required. Normal `levels` they use the same materials, so a separate atlas will need a basket. [Wind](../../../Jivat/shader/materials/foliage_tree.glsl), [elevation](../../../Jivat/shader/materials/vertex_process.glsl), [level](tree-lod.md#2-what-was-built).

## 3. Calculation on spruce A

### What is in the file and how much space the paw takes

Entry: `OWN_TREE_FIR_A_4.glb`, seed 7, scale 1. Designed height of the box of the tree 18,474 m, with a grooved kiln. Total 45 167 triangles. Wood (including 4 dry knots) — 6 422. Sleeve and top of the G=0 — 1 588.  235 has live paws — 37 157. In GLB 7 175 source cards, 15 cells atlas of nine families. The generator stores 1 065 hanging clusters and 235 end hands. The set and shape of the **whole** of the paw depend on the position of the branch and random parameters. For the sample, the paws are grouped by height, number of the roll and length. In the skirt 23 paws, in the main part of 79, short 9, upper 124. [Building code](../../../scripts/content/mesh3d/blender/fir_tree.py), [satin](../../content/2026-11-trees/fir/README.md#what-was-built).

The size of the paw - maximum width and height of the projection of needles. The table contains a minimum, P10, median, P90, maximum on 235 paws × 24 directions. Eight azimuths with 45° increments and three slopes (0° and ±30°) are taken, the scale of the orthographic projection is given by the height of the tree box. The position and index of the triangle are read from GLB. Second column of dimensions - conservative size of the choice diagonally of the paw box in its local axes. It doesn’t change when you turn the camera at the same distance. Prospective check in the engine takes the nearest part of the box from the camera or leaves the full shape if the box crosses the near plane.

| el, px | Paw projection, px | Size to choose from, px |
|---:|---|---|
| 800 | 23,5 / 36,3 / 67,3 / 139,0 / 201,2 | 42,3 / 56,0 / 108,4 / 198,9 / 221,9 |
| 400 | 11,8 / 18,2 / 33,6 / 69,5 / 100,6 | 21,2 / 28,0 / 54,2 / 99,5 / 110,9 |
| 200 | 5,9 / 9,1 / 16,8 / 34,7 / 50,3 | 10,6 / 14,0 / 27,1 / 49,7 / 55,5 |
| 100 | 2,9 / 4,5 / 8,4 / 17,4 / 25,1 | 5,3 / 7,0 / 13,5 / 24,9 / 27,7 |
| 50 | 1,5 / 2,3 / 4,2 / 8,7 / 12,6 | 2,6 / 3,5 / 6,8 / 12,4 / 13,9 |

### Budget of independent paws and atlas

Control with two sills directly on the paw considers the 12 triangles of the middle paw (three crosses), the 4 far (one cross), all the original at full plus unchanged 8 010 triangles. Numbers before cutting off whole paws and meslets. For three pairs of `полная → средняя / средняя → дальняя` thresholds, a score is given in the center of the step and how much is served at the strips ±10 %. Old landmark - GLB, incoming **below** line height on departure, to imposter, without recurrent hysteresis.

| el, px | Current benchmark | 48/16 px | 32/8 px | 16/4 px |
|---:|---:|---:|---:|---:|
| 800 | 45 167 | 45 046 / 45 326 | 45 167 / 45 167 | 45 167 / 45 167 |
| 400 | 15 052 | 39 946 / 42 121 | 43 934 / 44 724 | 45 167 / 45 167 |
| 200 | 5 645 | 19 682 / 21 786 | 33 019 / 36 294 | 43 934 / 44 724 |
| 100 | 2 257 | 9 646 / 9 926 | 10 486 / 10 710 | 33 019 / 36 294 |
| 50 | 1 406 | 8 950 / 8 950 | 9 646 / 9 926 | 10 486 / 10 710 |

For example, at 48/16 and 200 px are full of 28 paws, medium 164, long range paws 43. In the 53 bands paws. For 32/8 at the same height, the band adds 3 275 triangles, +9,9 %. Lower limit with far-crosses — 8 950. Even with the care of all needles, 6 422 remains, that is, 1,14×, 2,85× and 4,57× budgets L2–L4. The optimization of wood can be discussed separately, with the prohibition to change the axes, length and wind, if the goal is to equalize the price. In the current experiment, the wood is fixed.

Two long-range and six medium cards per type give **32 library-box** of four types. The calculation at the upper edge of the band takes at least one texel per screen pixel, stretching the pattern over all the paws of its type and the 4 texel field on each side. A simple square package gives you such dimensions.

| Paw thresholds, px | Area of cells with fields, teksels | Atlas side | Color + Normal + A/ORM with full BC chain, per set of types |
|---|---:|---:|---:|
| 48/16 | 30 193 | 256 | ~256 quib |
| 32/8 | 16 774 | 256 | ~256 quib |
| 16/4 | 7 818 | 128 | ~64 quib |

These are the dimensions with the same layout of three cards on 16 B on the 4×4 block, with rounding. The 4 field of Texel covers the first mips, smaller mips are built inside the tiles, with a sampling restriction at the boundaries of the tiles. The score does not include a denser library or cluster maps from a future task.

### Cut curve from 800 to 30 px

The cut is built on the initial ranges of cards GLB. `cluster` they are then joined by a slew or a slew, and then by a slew or a slew. The cell, 1,5 m high and 120° wide in azimuth, gathers neighboring paws into a part of the tier. Sleeve and top of the G=0 grouped into the same cells in blocks of up to four cards. The size of the node is the diagonal of its box. For the model, the price clusters are taken 2 cards, at the paw 6, at the part of the tier 4, at the 2 triangle on the map. If the replacement does not save both cards and triangles, the composition of children is preserved. It's how it worked **1 632  36 and replacement of parts of the tier to the imposter**. Counters and sizes are read from the model, and seals for this hierarchy have not yet been built.

The band centers are derived from the diagonal and thresholds 18, 30, 22 and 15 px **node** for cluster, paw, cell and transition to imposter, respectively. For this swipe centers are limited to 130–630, 85–420, 55–115 and 38–58 px heights spruce then independently shifted to ±12 % along the ordinal ID of the node. This is a way to get an initial set of local thresholds one at a time GLB. In the frame, the selected threshold is stored in the node pixels. The band ±10 % is completely shifted if its upper limit falls into the band of the child's own. The parent starts the shift only after the children are ready. Two branches of the hierarchy can change the level at the same time. The weights are continuous on both sides `smoothstep`.

![Curve of the number of cards and triangles from 800 to 30 px](shots/tree-bough-hierarchy.jpg)

| The height of the spruce, px | Hierarchy with weight, maps/triangles | Hierarchy, served cards/triangles | Current GLB or imposter, maps/triangles |
|---:|---:|---:|---:|
| 800,00 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 |
| 597,74 | 7 113 / 44 579 | 7 255 / 45 203 | 7 175 / 45 167 |
| 399,87 | 6 830 / 41 519 | 7 412 / 43 698 | 2 685 / 15 052 |
| 298,77 | 5 522 / 29 449 | 7 644 / 38 687 | 2 685 / 15 052 |
| 199,87 | 4 067 / 19 239 | 4 738 / 21 433 | 1 051 / 5 645 |
| 99,90 | 1 245 / 9 100 | 2 022 / 11 428 | 336 / 2 257 |
| 62,29 | 629 / 7 400 | 831 / 8 104 | 336 / 2 257 |
| 49,93 | 106 / 5 093 | 282 / 6 992 | 199 / 1 406 |
| 48,94 | 90 / 4 973 | 238 / 6 904 | 1 / 2 |
| 40,03 | 34 / 2 564 | 61 / 6 544 | 1 / 2 |
| 35,13 | 7 / 453 | 25 / 6 472 | 1 / 2 |
| 30,00 | 1 / 2 | 1 / 2 | 1 / 2 |

The weighted column sums up the number of cards and triangles with their weight in the band. The feed column takes into account both sets before removing the departed and counts the whole wood as long as at least one 3D site remains. The imposter is added once as a shared card with two triangles. At the overlap, its weighted contribution grows according to the share of the original needles represented by the departed areas. In 3D, all 6 422 of the wood triangle is unchanged, and at the junction its model weight decreases by the same proportion. Real visibility and redrawing depend on masks. With 634,89 px, the calculated feed reaches the 45 339 triangles, on 172 it is larger than the full tree, although the weighted curve is already going down. An example of a 200 px is worth 3,8 times the current L2 in the feed of triangles. This is the price of a given set of assumptions, without the assumption of saving frame time.

**Smoothness.** Taken by 328, each next is equal to 99 % of the previous one, the latter brought to 30 px in a step less than the previous one 1 %. At the step, add the changes in the weight of mergers, weighted by the number of source cards in their subtrees, and divide by 7 175. This is the proportion of the original needles on marking, without weighing on the screen covering. If a step crosses two successive mergers of the same chain, both changes are considered. Maximum before the appearance of the imposter - **2,06 %** on 311,03 → 307,92 px. Maximum with the joint – **3,96 %** on 59,24 → 58,65 px, when part of the roots is still completing the merger. The previous L1–L4 and the five-step shift imposter change the supply of the entire crown at a time, that is, **100 %** by this definition.  201,89 → 199,87 px is the previous path  2 685 drops to 1 051 card. According to the presenter, in the clip of the near transition at 200 px, the tree darkens and loses light layers of paws. Neither the smoothness of the budget nor the previous measurement of DDS ’s average brightness closes this defect.

### Four angles and transfer to the other paw

Rasterization takes the forward covered countdown to the original DDS (mip 0, 0,5 threshold), without light. For each type, a paw is selected, whose local dimensions are closest to the median, and another about P90 by the deviation of the dimensions. Printing from the first was done in front (+55° above the transverse direction of the) branch and at right angles to this beam (side from the rib of the first plane, −35°). For other cameras, they took a turn on 45° to the end of the axis and a view from the bottom about the top of the axis −64°. The cross has two planes. In the version of three crosses, each plane is divided into three stripes along the axis with its depths along the median of the countdowns. When moving the plane stretches on the local box of the other paws. The branch and other paws are not included in this picture.

At the calculated foot size **32 px**, the table shows the range of four **own** baking. Δ lumen is the change in the background fraction in a fixed full paw rectangle in percentage points. The change is calculated by the sum of the coating, including the removal beyond the original rectangle. Δ tones is the relative difference in the average linear brightness of Rec. 709 of the visible needles. Plus in the lumen means more background.

| Racource | One plane, Δ lumen / Δ tone | Cross, Δ lumen / Δ tone | Three crosses, Δ lumen / Δ tone |
|---|---|---|---|
| Front | −4,48…−2,79 p. / +0,05…+0,57 % | −4,48…−2,79 / +0,05…+0,57 % | −4,65…−3,00 / −0,09…+0,66 % |
| Ribside | +24,28…+40,21 / no needles in all four species | −5,73…−3,62 / −0,01…+0,33 % | −5,91…−3,71 / −0,17…+0,44 % |
| Under 45° | +1,09…+5,34 / −1,53…+0,95 % | +1,09…+5,34 / −1,53…+0,95 % | +1,72…+5,18 / −1,93…+0,72 % |
| Downstairs | −4,47…+1,24 / −0,51…+0,69 % | −10,72…−1,57 / −0,55…+1,04 % | −7,61…−0,51 / −0,47…+0,77 % |

On the **other** paw of the same type from the rib of the main baking, the lumen at 32 px grows by 22,36…30,53 p. p. at a single card. The cross has a range of −14,31…−0,37 p. p. p., that is, it is able to close the excess. In all angles, the transfer of the cross gives the maximum deviations of 14,31 pp of the lumen and 1,88 % of the tone. This shows why the average tone comparison is not enough. Full data 8 paw × 4 angle × 3 representation × 12 sizes outputs script.

Leafs, left to right full paw, one card, cross, three crosses. Series in order of table, within a row of frames and scale are the same. These are enlarged calculation images, not game footage.

| Type | Own baking | Transfer |
|---|---|---|
| skirt | [G=59](shots/tree-bough-skirt-source.jpg) | [G=164](shots/tree-bough-skirt-holdout.jpg) |
| Basic | [G=149](shots/tree-bough-main-source.jpg) | [G=33](shots/tree-bough-main-holdout.jpg) |
| Short | [G=101](shots/tree-bough-short-source.jpg) | [G=56](shots/tree-bough-short-holdout.jpg) |
| Upstairs | [G=175](shots/tree-bough-top-source.jpg) | [G=61](shots/tree-bough-top-holdout.jpg) |

Repeat from the root. The entrances are already local. GLB checked against `fir.json` parameters and recorded seed/scale by matching positions, indexes, UV and all bytes `COLOR_0`. Initial baking is done with 2×2 countings on texel at 192 px per diagonal of the box. Both renders are considered at 256 px per diagonal and are reduced to screen sizes by averaging the pixel area. This is a coating model, the current engine separately tests alpha after mip and compression.

```sh
S=~/.local/share/gothic-ai/remaster/trees-fir/lod-designed/fir-probe-4
T="$S/meshes/trees_fir/OWN_TREE_FIR_A_4"
O=.bench-out/tree-bough-lod
mkdir -p "$O"
uv run --offline --no-project --with numpy --with pillow \
  python scripts/content/mesh3d/blender/tree_bough_lod.py "$T.glb" \
  --levels "$T"_L1.glb "$T"_L2.glb "$T"_L3.glb "$T"_L4.glb \
  --atlas "$S/materials/trees_fir/boughs-albedo.dds" --sheets "$O" > "$O/result.json"
```

SHA-256 full-fledged GLB `4e2ff42209be7ebc3359d2d841bb717a42fa132337112b0b788e47cf6b9e8eac`, DDS `c2660be4cb430cb32265dba4cdaf1e653773a86d6506d565f2fbfcbfde2bd8e2`. [Script](../../../scripts/content/mesh3d/blender/tree_bough_lod.py), [small-scale GLB](../../../scripts/content/mesh3d/blender/test_fir_tree.py).

## 4. Project

**Hierarchy.** Sheet - reference card. The leaves are then sliding, and the legs are sliding. The cell contains close paws, the sleeve and the top are divided into small groups and included in the same scheme. Neighboring branches of the hierarchy own non-intersecting sets of source cards. Reused seals may have common references. The stem, roots, dry knots, axes, length and original rings of branches common to 3D. The complete needle stores accepted positions, indexes, UV, normals, materials and `COLOR_0`. Nodes have explicit ID, G byte remains wind phase. The thresholds belong to the nodes. At 560 px, the tree no longer has a common switch.

**Cluster and paw.** First take the original `cluster` and cuttings. Keep the leading escape and "roof" along the axis, secondary cards of the oven group on one or two fixed planes. At the next merger, several representatives along the axis form a cheaper paw. Select orientation and boundaries by counting from several sides. The overall texture is suitable for groups with close angular coverage and profile. Start with hanging clusters and end hands, short and long check separately. When the transfer exceeds the tolerance, leave the composition of the children and separately test the next parent's seal.

**Part of the tier.** Joint the nearest paws when the projected error of the whole parent is already small. Keep the cards on several supports and keep the depth difference where it affects the lumen. Each support carries the wind of the original part. A common phase for a group of different branches would move the individual paws in a gust. The cross of the whole paw from the sample goes to 4 px with its seal and to 2 px with the transferred. Therefore, the budgets of 6 and 4 cards in the curve require future group selection and confirmation by type. The acceptable option may be more expensive.

**Baking and light layers.** The library of accepted types has its own atlas with a base color and coating, a map of the normal front hits taking into account the original map and openness from `COLOR_0.A` next to the ORM. Filter color in linear space with coating weight. Normal to store in the local support system and when transferring to turn with it. A write down in the shading exactly once. Extend attributes to the transparent field of the cell and check the fraction of cut-off coverage of each mip after the codec. If there is a large difference in color or normal layers, leave two cards or two supports. Compare the average tone, P90 brightness and the proportion of the light layer on the same coating at a fixed exposure. Take light from above and side, including the view from below. Normals have to compare the angles and distribution of `N·L` according to the same counts, openness has the edge and depth of the crown separately. Pay attention to the light ends on the pair near 200 px, where the presenter saw the darkening. The size of the atlas depends on the number of repeated seals checked. Range 128–256² received four-way arch-paw.

**Cut and dissolution.** Screen size of the node is taken at the nearest point of the conservative box with a margin for the wind, the error is taken on delayed projections. A parent with a small mistake and ready children. On the way from leaf to root, the stripes of ancestor and descendant do not overlap. When a parent's weight is in (0, 1), only he and the replacement set of children are drawn. At 1 weight, children are filmed. For the rest of the branches, the cut changes depth independently. Start with the diagonal of the node and the band ±10 % with a steady shift at each node. The top of the band, together with the shift, should be in the checked size. Distribution of the shift share to control by height and azimuth. When approaching, use the same weights in reverse order. The mask is complementary, with one stable hash from instance, node and countdown without shifting TAA, `h >= t` for children and `h < t` for parent. Alpha atlas is checked separately. The geomorph is first applied to compatible UV and vertices where detailed connectivity can survive until the end of the merger. It helps to keep the number of triangles. Excessive edges go away to match in depth. Independent seals change by dissolution.

**Wind.** When the cluster is baked, save its cutting and stroke along the axis, copy RG at the corresponding reference points of the full branch. If the large card has a change in weight in length, add an intermediate point or leave two linked sections. In the normal and mesh-path, calculate the wind before mixing, with the same wood pivot and parameters of the current and previous frames. In fine B tremors, check the amplitude in px at the threshold. Separate tremors of all original needles from the plane cannot be restored. There's a total mess left for the collision.

**The Feed and the Old Way.** First, compare the choice on CPU with the reference compact list. Measuring suitable proxies, connect GPU-selection from the point 2. Near-to-complete geometry is the usual way, transition cards go in a compact list in their material. Skeleton is drawn once. By default, the crown is out of the screens, with diagnostic inclusion, the fractional crown does not write HiZ.  `tree-smooth-near` is a stable ID and a fractional cut-off rule HiZ. General Rank Melting and Visual L1–L4 serve as a way of rollback. In the hierarchy, weight is controlled by the corresponding node. Proposed `JIVAT_TREE_BOUGH_LOD=1` pilot flag, switched off by default before acceptance. Lack of verified data leaves the way. `JIVAT_MESH_LEVELS=0` older and gives a full smack. Shadow switches and imposter leave the same meaning. When turning off the individual shadow level in the pilot, an explicit reference to the previous whole-wood range of the picture as a shadow equivalent is needed.

**Shadows and rays.** Do not introduce duplication of paws in VSM. Keep the current independent shadow scale and full baseline crown near the near shadow. Sun and lamps receive standard ranges and borders with a margin for the wind. After leaving 3D, keep the non-zero range of the shadow recording. At zero common counter, the visibility passes go out even before the shadow is read. BLAS — same last GLB with available alpha test, no camera rearrangement. In the accepted test bench, the imposter is baked from L4. This source remains fixed so that the comparison of the joint does not mix the two edits. [Shadows](tree-shadow-level.md), [rays](tree-lod.md#5-rays-and-light-under-the-crown), [imposter](tree-impostor.md).

**Joining an imposter.** The first step is to complementaryly dissolve all current cut and wood into an existing imposter. Shadow Range and BLAS remain on the same scale. With a zero balance of 3D, its supply is removed. A possible second step is the delivery of crown plots one by one with a general marking of owners on the types of imposter. The decision about it is made by the leading in terms of the number of coverage, tone and depth of the first step. [imposter](tree-impostor.md).

### Implementation queue

All tasks retain the accepted full view, including wind and materials. Data checks compare it directly to the original GLB. First comes data and comparison without a game, then the feed and passes.

| № | Narrow task | Ready when | Acceptance |
|---|---|---|---|
| 1 | needle hierarchy | The leaf slice contains the source cards exactly once and coincides with the complete GLB in geometry, materials and wind. Every parent has clear children and conservative boundaries. | Automatic |
| 2 | The sleeve of the sleeve of the sleeve | For each floor there is a parent with a checked upper lane boundary. On deferred species, the area, P90 tones, normal at several directions of light, openness, color and coverage after mip. Separately checked the transfer of type and light layers near 200 px. | The leader selects the candidate by numbers and sheets |
| 3 | Local slice and compact feed | CPU-the standard and the main GPU-list coincide, the cut covers all the leaves, on each ancestral chain at the same time a maximum of one band. There is a curve of weights and real feed, the usual and mesh-path, old content and switch are checked. | Automatic |
| 4 | Dissolution, wind and passages | At the same time and gust, the common supports coincide, the spatial mask and speed are checked. No overflows of VSM, radial BLAS is the same, the cut-off sphere accommodates the paw on both steps even in a gust. | The presenter receives data and frames of transitions as part of the final span |
| 5 | Join and receive | Current cut and wood go into accepted imposter under a common mask.  3D is terminated after the band. The coating, tone and junction counters are attached to one continuous round trip. | The flight is watched by the host and the user |

### Local slice in the engine

Here is a binary feed from the task 3. The 4 task selection rule and the current feed in the band are described below. [Dissolution in the lane](#dissolution-in-the-lane).

In `meshes/meshes.json`, the `"hierarchy": "<папка>/<VISUAL>_H.json"` field defines the path relative to the `meshes/`.  `glb` field within JSON sets the path to GLB hierarchy JSON. The downloader reads roots, children, boxes, spheres, `low_px`, `threshold_px`, `high_px` thresholds and primitive ranges.  `max_px` field stores the initial measured maximum. In ×4, the operating thresholds are increased after user selection. The order of nodes when loading becomes a direct bypass from the roots with the index of the end of each subtree. The ranges of the original needles in GLB are checked against `_CARD_ID`, and the materials of all pages are taken from `materials.json` by the names of primitives. The pilot mesh has one initial crown with an alpha test. With an empty field, loading error or switch, the standard path works. [Loader](../../../Jivat/common/graphics/treeboughasset.cpp).

The `box` diagonal is translated into centimeters and projected along the depth of the nearest point `cull_box`. The box and sphere include the supply to the wind. The knot before the near plane opens. Below `threshold_px` is the parent selected, when approaching the disclosure occurs on the `1,1 × threshold_px`. Zero `high_px` leaves an open node. The loader checks the nesting of boxes and non-crossing of ancestral stripes. The weight inside the band goes into the task together with the node index and the sign of the transition side.  3 task draws one side. [Rule of choice GPU](../../../Jivat/shader/materials/tree_bough_cut.glsl).

`visibility_pass` checks the whole crown before going round. Pilot's Crohn skips recording of depth of barriers and early depth on history. With step on 3b it is re-checked on the early pyramid with a whole box with a margin to the wind. `tree_bough_expand.comp` reveals only past crowns. When the cut is fully open and the stripes are not active, the usual meslets of full needles work. In other cases, the ranges of cards are collected by material and size class. The usual way uses commands on 6, 12, 18, 27, 36 or 48 indices mesh path defines outputs by the actual range length, and with [cut-out](#cheap-cut-out-drawing) it collects nodes into entire groups. Wood is drawn once from the standard level of the tree. The near shadow takes the full crown, the far - the regular separate step.  `JIVAT_SHADOW_LEVELS=0` shadow takes the previous GLB images. BLAS continues to use the last GLB. On the threshold of the imposter, the whole tree switches in a regular way. [Compact geometry](../../../Jivat/shader/materials/tree_bough_cards.glsl).

| Recording | Size |
|---|---:|
| Total on the Asset | 64 B per node, 16 B per range, 4 B per root and 80 B header GPU |
| Additional Asset geometry | 36 B to the top, 4 B to the scalar index, 4 B to the range header |
| For instance | 32 B GPU, 4 B Visibility Label and `4 × ceil(число узлов / 32)` B Hysteresis |
| Linkage to current clusters | 4 B on the table slot to the last cluster of the hierarchy |
| Maintenance service | 16 B per range in maximum slice for each material and size class, 20 B per indirect command |

The tree has ×4 8 848 nodes, 36 roots 61 670 vertices and 136 455 scalar indexes. This is 708 064 B of GPU, 2 801 332 B additional geometry and 1 144 B GPU records per instance to the cluster table and feed. The sum of the limiting capacity of the commands gives a copy 138 736 B for compact feed in the normal path and 137 248 B in the mesh-path. CPU stores common nodes, ranges and roots of the asset. In the diagnostic mode CPU, the history and list of selected nodes are added to the instance.

`JIVAT_TREE_BOUGH_LOD=1` the pilot is in charge and priority is given to `[INTERNAL] treeBoughLod`. `JIVAT_MESH_LEVELS=0` turns it off along with the regular steps. `[INTERNAL] treeBoughLodCpu=1` submits a CPU list for reconciliation. Dissolution of cards and the gradual transition of parts of the crown to the imposter are in the tasks of 4 and 5.

`gothic-mesh-gltf-test` compares CPU and GPU cuts on a small tree  655 from 800 to 30 px and back. The test checks leaf coverage, hysteresis, weights and no overlap of active bands on the ancestral chain. `fir-bough-lod.bench` takes one window span over the `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/content` set with the hierarchy on the left and the regular GLB on the right. Clip and `frameprofile.csv` are written in `bough-x4/run/`. Screen height in `tree_bough_height_mpx` is given in thousands of fractions of a pixel. From the same frame take `tree_bough_nodes`, `tree_bough_source_cards`, `tree_bough_parent_cards` and `tree_bough_triangles`. [Stand team](../../../scripts/bench/fir-bough-lod.bench).

Calculation for boxes ×4 and the direction of the camera test bench are taken 277 steps with a decrease in the height of spruce by 1 % from 800 px to the imposter threshold. Per step, the cut-off node changed on average in 0,515 % of the source cards. Peak – 244 of 7 175 cards (3,40 %) 54,66 → 54,12 px. It is considered a change of card owner in a binary slice, regardless of the coverage area.

One Ryzen window application passed 20 in November. The window wait took 335 s  `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/run/` contains `fir-bough-lod.mp4` (4 824 frame 1 920 × 1 080, 30 frames/s) and `fir-bough-lod.csv` (4 824 line counters). For the left spruce, a copy of the set with the exchange of two names `visual` in the layer was taken VOB. The height of the left spruce in the recording passed 519,425 → 37,287 px and back. CSV connects the height and counters of one GPU-counting. Reading lags behind the turn of frame slots, so the string index indicates the order of reading during writing.

| Height on departure, px | Nodes | Reference cards | Parental cards | Needle triangles |
|---:|---:|---:|---:|---:|
| 400,049 | 7 125 | 7 106 | 36 | 38 441 |
| 199,987 | 5 260 | 4 525 | 1 430 | 27 515 |
| 99,957 | 2 981 | 1 600 | 2 690 | 14 286 |
| 50,001 | 1 271 | 572 | 1 425 | 6 102 |

The last 3D countdown at 49,004 px fed the 5 900 needle triangles. S 48,990 px counter 3D-The needles are zeroed on 910 countdown and back in 53,904 px.

### Dissolution in the lane

 `low_px` and below are served by a parent, `high_px` and above are revealed by children. Between the boundaries, the weight of the parent is equal `1 − smoothstep(low_px, high_px, px)`. Together with the parent there is a daughter slice from the nearest allowed cards and leaves. The nesting of the boxes and the order of the thresholds ensure that one band operates simultaneously on the same chain. The ×4 thresholds already contain a shift in the ID. CPU and GPU use the current projection, so the weights are reversible and there is a 4 B visibility mark on top of the 32 B record per instance. The task buffer accommodates the child slice and the parent along with the independent bands of other branches. For ×4, this is 141 376 B per instance in  141 008 B in mesh path.

In the main aisle, the mask hashes one countdown in a plane at the depth of the wood's pivot. The displacement from its projection is translated into centimeters so that the scale of the mask follows the tree when departing. Shift TAA is one at the projection and fragment, the grain depends on the instance and transition node. The mask chooses exactly one version regardless of UV and card depth. The alpha of the material is checked by its standard threshold, including the hashed threshold with TAA for materials with a high level of `BK_HASHED_ALPHA`. At different contours of the two versions, the resulting coating follows their alpha masks. [Mask](../../../Jivat/shader/materials/tree_bough_dissolve.glsl).

Conventional and mesh pipelines calculate wind and motion vectors before being cut off in a pixel shader. Both use the standard instance pivot, `COLOR_0` and wind parameters of the current and previous frames. In the set ×4 tested 8 848 boxes and spheres for 61 670 vertices with a full gust margin. The needle slice goes into the G buffer, skipping the barriers and early depth. The near shadow takes the full crown, the far one uses its scale, BLAS is taken from the last one GLB. At this stage, the boundary of the common imposter was rigid.

In `tree_bough_active_bands` counters, one entry per transition node, in `tree_bough_version_pairs` one per parent and daughter slice node, in `tree_bough_band_triangles` the sum of the triangles of both sides submitted before pixel cut-off. Pilot is switched on via `JIVAT_TREE_BOUGH_LOD=1` and is switched off by default until the general price measurement.

 Metal and Vulkan `gothic-mesh-gltf-test` have been tested 25 227.  CPU and GPU slices matched on 655 from 800 to 30 px and back again including the former binary cut off the stripes. In the G test buffer with TAA and hashed alpha 527 coated pixels split into 264 parent and 263 daughters in both pipelines. Two separate cases confirmed the previous ranges of drawing and rays with the flag switched off and the mesh without hierarchy.

For reception recorded one flight `fir-bough-lod.bench` on Ryzen. The window wait took 2 s, the game 201 s  `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/run-dissolve/` contains `fir-bough-lod.mp4` (4 824 frame 1 920 × 1 080, 30 frames/s), frame-by-frame `fir-bough-lod.csv` and initial `frameprofile.csv`. On the left, the hierarchy, on the right, the state levels. For counters, the frame is determined by the slot from which GPU returned the result. The height of the left spruce passed 519,425 → 37,287 px and back. The maximums per frame were 479 bands, 1 816 version pairs and 11 830 triangles in bands.  5 364 VSM data demand reached 61 452 pairs from 524 288, the lost and lost candidates were 0.

Staff numbers are counted from zero. The camera position for the three largest nodes with the recorded middle band is restored from the span marks, the number of triangles is taken from the ranges of both versions. The reconstruction time frame coincided with all three counters GPU in 4 785 from 4 824 personnel, including the three mentioned personnel. On the remaining 39 frames, the difference reached 2 bands, 16 pairs and 84 triangles. In six larger bands, up to the 152 triangles, the middle was beyond the normal boundary of the imposter.

| ID node | Frame | Parental weight | The height of the spruce, px | Node triangles | Couples of the knot | Triangles of all stripes in the frame |
|---:|---:|---:|---:|---:|---:|---:|
| 8501 | 2 065 | 0,5009 | 49,907 | 140 | 28 | 3 304 |
| 8504 | 2 036 | 0,5006 | 50,300 | 130 | 26 | 3 088 |
| 8526 | 1 956 | 0,4997 | 51,417 | 120 | 24 | 3 146 |

**2026-11-20.** The user watched the `run-dissolve` span and took the form of a progressive ×4 ("scheme already very, very good, I didn't notice transitions"). The joint with the imposter was not evaluated. The flag remains off by default until the general price measurement.

### Imposter joint: dissolution

Only a static spruce with a loaded hierarchy and an imposter has a card weight equal to `1 − smoothstep(46, 56, px)` for the threshold 49 px. Edges scale proportionally to the recording threshold. The camera on departure and return uses a single curve. With 0 weight, the main form is given by 3D, while the 1 weight is left with a card. Wood in 3D chooses a regular GLB with its hysteresis.  `JIVAT_TREE_BOUGH_LOD` flag remains off by default.

The weight is calculated once on CPU for each submixture object and transmitted to the G buffer of both versions. At fractional weight, the version of the whole tree is first selected by the hash of the reference relative to the total pivot. The remaining 3D needles use a complementary node mask, so its band can intersect with the junction band. The Alpha of each version still defines its own contour. Both sides write the depth of the winning countdown only in the G buffer. Fragmented 3D side skips the screens and early depth of history like a needle slice. Motion 3D is calculated by the standard tops of the current and previous frame, the re-projection of the static imposter takes its restored depth. Shadow passes and BLAS use standard ranges.

 Metal and Vulkan builds are complete. On Metal, a cut-off test gave 28 919 claims, and three checks of the switch and the old mesh ended with the code 0. On Vulkan test GLB gave 40 911 assertions.  655 round-trip counts tested 40 fractional junction weights. In both pipelines, the test slice and the standard geometry left the same 263 of 527 pixels at fractional weight.

One window run of `fir-bough-lod.bench` on Ryzen recorded 4 824 frame 1920 × 1080 at 30 frames / s. Waiting for a window - 3 s, the game work - 275 s Clip `fir-bough-lod.mp4`, frame-by-frame table `fir-bough-lod.csv` and the original `frameprofile.csv` lie in `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/run-joint/`. On the left, a spruce with a hierarchy, on the right a spruce with regular steps. Staff numbers are counted from zero.

| Direction | Point of lane | Frame | Height, px | The weight of the imposter | Needle triangles | The Triangles of the Whole Tree |
|---|---|---:|---:|---:|---:|---:|
| Flight | Beginning | 1 649 | 55,956 | 0,00006 | 9 786 | 10 106 |
| Flight | Mid-point | 1 985 | 51,006 | 0,49910 | 8 128 | 8 448 |
| Flight | The End | 2 240 | 46,027 | 0,99998 | 6 626 | 6 854 |
| Returns | Beginning | 2 585 | 46,067 | 0,99987 | 6 626 | 6 854 |
| Returns | Mid-point | 2 840 | 51,007 | 0,49895 | 8 128 | 8 356 |
| Returns | The End | 3 175 | 55,940 | 0,00011 | 9 790 | 10 110 |

In the strip served 6 854–10 110 triangles left spruce. Needle number taken from `tree_bough_triangles` with the counter tied to the frame slot. It is supplemented with triangles of wood selected GLB and two triangles of imposter. On the frames 2 241–2 584 `tree_bough_triangles` is zero and in the main form remain two triangles of the card. The difference in the two centers of the strip is given by L3 wood on departure (318 triangles) and L4 on return (226).

After the clip, the same process filmed a 3D, forced card and background with hidden statics in three identical camera poses for each pair. Depth and ID unloading in `JIVAT_BENCH_REALTIME=1` recording mode is not available, so coverage is assessed by RGB. In the projection of the size of the left spruce were considered pixels, where at least one channel is darker than the background on the 3 code from the 255. In the next band of background the difference reached 2 codes. Average tone: Rec.709 brightness after RGB is converted to linear values along the sRGB curve, separately in each mask.

| Point | Height, px |  3D coating → imposter, px | Δ coating | Crossing/unification | Average brightness of 3D → imposter | Δ tone |
|---|---:|---:|---:|---:|---:|---:|
| In front of the lane | 56,512 | 904 → 801 | −11,39 % | 82,16 % | 0,09194 → 0,09377 | +1,98 % |
| Mid-point | 51,006 | 689 → 592 | −14,08 % | 77,67 % | 0,10339 → 0,10479 | +1,36 % |
| After the strip | 45,471 | 458 → 372 | −18,78 % | 70,43 % | 0,11346 → 0,11371 | +0,22 % |

At the 3–5 threshold, the estimated loss of coverage is 11,39–12,93 %, 14,08–17,58 % and 18,78–29,13 %, respectively. The change in tone is in the ranges +1,57…+1,98 %, +0,94…+1,36 % and −0,02…+0,22 %. The junction mask divides the total counts, and the difference in the contours of the versions themselves is preserved. `joint-contour.csv` the folder runs contains values on all thresholds.

### The price of the circuit off

V `perf-trees` at 1 024 oil `OWN_TREE_FIR_A_4` four-staff GLB-Steps and imposter on 49 px. There's no `hierarchy` record on this bug. Wood and needles are used `main_obj_g_orm_bindless.mesh`. Fragmented variants – `main_obj_g_orm_bindless.frag` for wood and `main_obj_g_at_orm_bindless.frag` for needles.  VSM shadows take `main_obj_v_bindless` and `main_obj_v_at_bindless`, including the shadow of the latest GLB behind the imposter. The imposter itself draws `impostor.vert` and `impostor_orm.frag`. The walls use `visibility_pass_hiz_cr.comp` and family depth `main_obj_d`. The main view when the story is turned off uses `visibility_pass_hiz.comp`.

**What did they find.** #1637 I have already collected some variants of `TREE_BOUGH_CARDS` and `TREE_BOUGH_LOD`. When the flag is off, the hierarchy does not load, so compact commands, additional SSBO and deployment pass are not created. In the usual visibility test still leaves 64 B push constant. In the general code, checks for the presence of a compact page when linking buffers to CPU appeared, the final bindings and indirect calls remained the same. #1644 added dissolution inside a compact feed. In both mergers, 124 validated the same pre- and post-executable bytes. The jump in P2 → P3 on 1,505 ms in `GBuffer` is not explained by this reconciliation. [Reference measurement](tree-optimization.md#how-to-get-more-expensive-after-19-november).

#1649 added price for the usual mixes. The total geometry of objects read `animPtr` for the sake of the transition tag and, if it was present, changed the meaning of `materialRef` from ID material to a reference in the `payload`. Common fragmentary variants checked the tag, conditionally read `payload` and instance and contained additional `discard`. A regular imposter tested the same mask before samples of satin. The state shadows of the transition code did not receive. The dimensions of GPU records remained the same, as the junction occupied free fields in the recording of the static instance and imposter.

In the fix, the usual commands again use shaders without tag, readings and a joint mask.  `TREE_BOUGH_JOINT` variants for 3D and imposter are created as needed for static hierarchical and imposter interferences. Visibility retains a regular aisle until there are no registered crowns in the scene. If available, `TREE_BOUGH_LOD` uses the previous general cluster distribution and deploys the slice only on registered crowns. For standard visibility, the transmission of the original structure without a slice token has been restored. On CPU, regular trees no longer calculate joint weight.

**Bridging SPIR-V.** Compared 124 module from the assembly with the same flags CMake and glslang 16.3.0. The set includes 48 variants `GBuffer` and history, 30 variants depth and shadows 5 imposter modules and 41 visibility test module HiZ and VSM.  bindless and slot, top and mesh stages, options with and without materials maps are tested. `spirv-opt --strip-debug --compact-ids` remove from comparison nested source, line numbers and shifts ID.

Regarding the first parent #1649 changed 48 module `GBuffer` and stories 4 fragmented version of the imposter and 2 vision variant with history. After fixing the 19 modules, the P2 modules match immediately. The remaining differences came from #1639.  `grassGroundParts` at the end of `SceneDesc` retains the offsets of the previous fields and is not readable in these versions. In `mainGBuffer`, the two previous assignments to non-intersecting `outDiffuse` components are in a different order. Neither of the two differences add to the operations performed on the forest path. In the temporary recompilation without these two changes, 124 from 124 modules matched.

Further verified actual Ryzen builds with SDK 1.4.341.0 and glslang 16.2.0. All right 518 module P2 same-named P3 matched after debugging records were deleted.  P2 and corrected assembly after the exclusion of the annotation `grassGroundParts` matched 22 from 24 validated forest modules, and in two fragmentary versions `GBuffer` remained described the order of recording color and alpha. For the track on 52 junction 16 compact variants coincided with the corresponding modules #1649 after debugging.

**First couple.** One `gq quiet` `37b1afabc48e` window application for Ryzen with RTX 3080  5 min 44 with archiving. First, `main` (`0469be771`) was passed, then the correction was completed (`753e125db`). In both runs Vulkan, 2560×1440, regular RT, GI and VSM, turned off `treeBoughLod` and `JIVAT_HIZ_PRECISE=0 JIVAT_HIZ_HISTORY=0 JIVAT_GPU_PASSES=1 JIVAT_VSM_STATS=frames`. All 3 293 measured frame control and 3 249 frame branch have complete data GPU. Raw CSV is in `/mnt/shared/gothic-ai/tree-bough-off-cost/runs/off-20261120T000053Z/` in the `main/trees/repeat-1/` folders and `fixed/trees/repeat-1/`.

Average time in milliseconds per frame, in each `main` cell → branch.

| Type | Frame GPU | `GBuffer` | `VSM-rendering` |
|---|---:|---:|---:|
| Inside the forest | 20,820 → 20,097 | 9,127 → 7,705 | 4,711 → 5,049 |
|  30 m | 10,702 → 11,451 | 4,737 → 5,042 | 1,234 → 1,334 |
| With 100 m | 9,866 → 10,238 | 3,629 → 3,730 | 1,086 → 1,141 |
|  300 m | 7,399 → 7,658 | 2,382 → 2,374 | 1,264 → 1,306 |
| The hero's passage | 20,441 → 20,629 | 8,226 → 8,009 | 3,613 → 3,781 |

 `GBuffer` is cheaper at 1,422 ms at 1,2 ms. Historical reference point P2 for this species is 7,525 ms. On the pass frame more expensive on 0,188 ms. With 30, 100 and 300 m, the frame is more expensive on 0,749, 0,372 and 0,259 ms respectively, above the tolerance of 0,2 ms in the first pair.

**Reverse order.**  `gq quiet` `7357b5a4b0c2` first passed the branch (`753e125db`), then `main` (`0469be771`). The window occupied 5 min 25 with the archiving. Both binary pairs matched the first pair in SHA-256. Startup settings, set and base the same. Full GPU data obtained for 3 395 branch frames and 3 235 control personnel. Raw CSV is in `/mnt/shared/gothic-ai/tree-bough-off-cost/runs/fixed-first-20261120T001828Z/` in the `fixed/trees/repeat-1/` folders and `main/trees/repeat-1/`.

Average time in milliseconds per frame. For comparison with the first pair, the order of numbers in cells is still `main` → branch.

| Type | Frame GPU | `GBuffer` | `VSM-rendering` |
|---|---:|---:|---:|
| Inside the forest | 21,467 → 19,609 | 9,035 → 8,075 | 5,131 → 4,706 |
|  30 m | 11,552 → 10,643 | 5,098 → 4,714 | 1,337 → 1,229 |
| With 100 m | 10,246 → 9,752 | 3,750 → 3,581 | 1,134 → 1,070 |
|  300 m | 7,771 → 7,514 | 2,420 → 2,359 | 1,303 → 1,266 |
| The hero's passage | 20,750 → 20,080 | 8,316 → 8,091 | 3,775 → 3,607 |

**Average of two pairs.** Both orders have equal weight. The difference "between the branch minus `main`"in brackets is calculated from unrounded averages, MS.

| Type | Footprint GPU (Δ) | `GBuffer` (Δ) | `VSM-rendering` (Δ) |
|---|---:|---:|---:|
| Inside the forest | 21,144 → 19,853 (−1,290) | 9,081 → 7,890 (−1,191) | 4,921 → 4,877 (−0,044) |
|  30 m | 11,127 → 11,047 (−0,080) | 4,918 → 4,878 (−0,040) | 1,285 → 1,282 (−0,003) |
| With 100 m | 10,056 → 9,995 (−0,061) | 3,690 → 3,656 (−0,034) | 1,110 → 1,106 (−0,004) |
|  300 m | 7,585 → 7,586 (+0,001) | 2,401 → 2,366 (−0,035) | 1,284 → 1,286 (+0,002) |
| The hero's passage | 20,595 → 20,354 (−0,241) | 8,271 → 8,050 (−0,221) | 3,694 → 3,694 (0,000) |

In reverse order, the GPU frame difference changed the sign on all three appearances. After averaging, no species has risen more than 0,2 ms. The only positive frame residue, +0,001 ms with 300 m, fits into the noise. On this view, the largest positive differences are in `Irradiance` (+0,026 ms) and `GrassContactMask` (+0,023 ms).  Vulkan tags can overlap, so these numbers cannot be added to the rest of the frame. The largest savings from the inside are on `GBuffer` (−1,191 ms). [How tags are measured Vulkan](../../../docs/performance.md).

Four `bough-*` modes ended with 0 code on Metal and Vulkan. `bough-cut` passed 28 919 checks on each backend, including 655 cut counts and 40 fractional junction weights.

### Price of the circuit in the forest

20 in November, Ryzen with RTX 3080 passed two window applications `gq quiet` reversed. All four `perf-trees.bench` launches use Vulkan at 2560×1440,  RT, GI, VSM and both step measures 3. Surrounded `JIVAT_GPU_PASSES=1 JIVAT_VSM_STATS=frames`. Only changes between options `JIVAT_TREE_BOUGH_LOD=0|1`.

 `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/forest-1024/` test benchs 1 024 spruce A grains 7 in common test bench positions. The turns are taken from the test bench, the scale of 0,8–1,2 is from its grid. All instances use a single mesh record with L0–L4, an imposter, and a common hierarchy ×4.  Ryzen has SHA-256 17 files checked before measurement, including received L1–L4, imposter, hierarchy and atlas.

Assembly committee `a15322df6e18f1a63246afba104f873597801f0a`. SHA-256 binary `840a243fd81c6893ce83ffa56e8c7dad88240cc999b46167dbd462a235bba98e`. Binary One for both orders.

| Procedure | Application | Time window | Folder to the vault | Footage with GPU measurement in launch order |
|---|---|---:|---|---:|
| Off | `d8e2c4b1be67` | 323,5 s | `/mnt/shared/gothic-ai/tree-bough-forest-cost/runs/20261120T011657Z-off-on/` | 3 709 / 1 910 |
| Off | `026990ccdb7e` | 318,8 s | `/mnt/shared/gothic-ai/tree-bough-forest-cost/runs/20261120T011657Z-on-off/` | 1 877 / 3 524 |

Total 642,3 from the archive window. Every folder is raw `frameprofile.csv` and `frameprofile.csv.gpu.csv`, `game.log` and `metadata.json` lie down `off/trees/repeat-1/` and `on/trees/repeat-1/`.

First L1–L4 (`1825b55a9760`, 307,5 from window, one completed and one cancelled launch) was excluded from the calculation.

#### Time and geometry

In cells "off → on (Δ)", the average per frame. First, the frames of each launch are averaged, then both orders of equal weight are averaged. All 11 020 frames have valid GPU time and geometry measurements. "Visibility and slice" is the sum of `Visibility`, `HiZ-history-seeds` and `HiZ-history-retest`. The deployment of the crown is included in these tags. Triangles – `triangles` field over all aisles Vulkan. [How tags are measured Vulkan](../../../docs/performance.md).

| Type | Frame GPU, ms | `GBuffer`, ms | `VSM-rendering`, ms | Visibility and cut, MS | Triangles, thousands. | Δ frame GPU in forward/reverse order, ms |
|---|---:|---:|---:|---:|---:|---:|
| Inside the forest | 17,291 → 33,393 (+16,103) | 3,929 → 19,039 (+15,111) | 4,815 → 4,950 (+0,135) | 0,114 → 1,290 (+1,176) | 25 972,7 → 39 563,4 (+13 590,8) | +16,532 / +15,673 |
|  30 m | 9,718 → 24,190 (+14,472) | 2,368 → 15,574 (+13,206) | 1,571 → 1,644 (+0,073) | 0,067 → 1,298 (+1,232) | 9 898,6 → 21 068,7 (+11 170,1) | +14,736 / +14,208 |
| With 100 m | 8,926 → 22,313 (+13,386) | 1,701 → 13,603 (+11,902) | 1,377 → 1,505 (+0,128) | 0,055 → 1,306 (+1,251) | 7 173,6 → 18 526,3 (+11 352,7) | +13,637 / +13,136 |
|  300 m | 7,000 → 11,940 (+4,940) | 1,530 → 4,601 (+3,071) | 1,397 → 1,924 (+0,526) | 0,052 → 0,618 (+0,566) | 6 855,1 → 13 270,2 (+6 415,2) | +5,028 / +4,852 |
| The hero's passage | 17,192 → 29,908 (+12,716) | 3,945 → 15,931 (+11,985) | 3,629 → 3,657 (+0,027) | 0,120 → 1,273 (+1,153) | 17 921,7 → 27 069,5 (+9 147,8) | +12,885 / +12,546 |

 `GBuffer` is equal to 62–94% of frame time increase.  GPU tags can overlap, so this is the ratio of two measurements.  VSM overflows, candidate-loss frames and reset pairs – 0 over 37 646 counts, including warming up. Peak demand - 378 192 pair at limit 524 288. Journal writes samples of total memory of the device. Peak video memory of a separate set of test bench did not record.

#### The counters are circuitry

For the circuit included in the table, the average per frame, except the height for which a maximum of two launches is taken. When the circuit is turned off, all these meters are equal to 0, so the values also give Δ. The first two counts of each type are excluded from the average, while the counters of the slots of the previous type are returned.

| Type | Max, the height of the spruce, px | Nodes | Reference cards | Parental cards | Needle triangles | Active lanes | Pair versions | Triangles in stripes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 2 359,745 | 3 743 243 | 3 182 005 | 1 086 829 | 19 418 090 | 115 915 | 459 290 | 2 891 843 |
|  30 m | 506,963 | 2 988 760 | 2 263 388 | 1 405 345 | 15 110 823 | 129 493 | 526 953 | 3 302 970 |
| With 100 m | 231,034 | 2 781 443 | 1 715 248 | 2 081 761 | 13 589 156 | 87 681 | 485 264 | 2 799 244 |
|  300 m | 78,708 | 1 169 880 | 557 307 | 1 231 679 | 5 638 438 | 21 034 | 370 073 | 1 897 009 |
| The hero's passage | 3 654,333 | 2 473 667 | 2 246 094 | 440 504 | 13 047 969 | 76 346 | 291 249 | 1 868 379 |

#### Decomposition of the addition of geometry

For the four fixed cameras, the height and slice of each tree were restored from its transformation, camera projection and boxes of nodes. The height is proportional to the height of GLB, taking into account the scale divided by the distance to the center of its box. Vertical angle of camera — 67,5°. Frame counters add up crowns after weeding out. The percentage of the personnel in which each crown is served was left variable from the 0 up to 1. Seven frame meters set seven limits on average amounts. All four systems converged without clearance. For each group of heights, the minimum and maximum increase relative to L0–L4 with permissible hysteresis were calculated on the same set of applied crowns. A hard cut picks one side on the other `threshold_px`. The difference between the feeding of both parties and this cut gives a separate estimate of the price of the strips.

In the table, the ranges of increase in millions of triangles per frame. In brackets, their proportion of the measured Δ for all passages. The boundaries for different columns are obtained independently. The profile gives the GPU time of entire passes, so the shares are geometry.

| Type | needles >200 px | needles 50–200 px | needles <50 px | Second side of local bands | Full wood |
|---|---:|---:|---:|---:|---:|
| Inside the forest | 0,776–6,694 (5,7–49,3%) | 5,926–12,268 (43,6–90,3%) | 0 | 1,499–1,547 (11,0–11,4%) | 0 |
|  30 m | −0,00035…2,544 (−0,003…22,8%) | 7,596–11,255 (68,0–100,8%) | 0 | 1,746–1,825 (15,6–16,3%) | 0 |
| With 100 m | 0–0,409 (0–3,6%) | 8,863–9,956 (78,1–87,7%) | 0–0,017 (0–0,2%) | 1,455–1,531 (12,8–13,5%) | 0 |
|  300 m | 0 | 2,797–3,208 (43,6–50,0%) | 0,850–1,040 (13,2–16,2%) | 0,974–1,008 (15,2–15,7%) | 0 |
| The hero's passage | — | — | 0 | 0,153–1,716 (1,7–18,8%) | 0 |

In the run, all 1 024 spruces selected L0–L3 in each 1 648 count therefore, the contribution of needles below 50 px is equal to 0. For the second layer of bands, its range is calculated by the number of stripes, pairs of versions and triangles of both sides from CSV and the composition of the slice from the hierarchy. Each stripe adds one of two known triangle ranges depending on which side the hard threshold would leave. The camera position in motion and the altitude geometry in this mode are not recorded, so the two remaining ranges on the run are not separated. [Accounting for profile breakdown, debt #1655](https://github.com/kaifaty/GothicAI/issues/1655).

Flag replaces needle serving. Wood retains standard GLB with 6 422 triangles on L0 and 640, 456, 318, 226 on L1–L4. Overlay of 3D level and imposter at the junction of 46–56 px and changes in visibility and shadows are included in the total Δ. Local band counters count both versions of needles before cutting off, without the second version at the junction with the imposter. [Selection of GLB and joint in the engine](../../../Jivat/common/graphics/visualobjects.cpp).

#### Where does the price of the included scheme come from

Raw CSV of two orders of magnitude from PR 1653 gives the same 11 020 average frames as in the tables above. For circuit counters, the first two counts of each type are discarded in each launch.

1. The main increase is given by the geometry of tolerance ×4. At 400 / 200 / 100 / 50 px weighted cut with wood level  44 730 / 27 078 / 14 607 / 6 419 triangles. Those below the same L1–L4 thresholds are 15 052 / 5 645 / 2 257 / 1 406. Inside the forest, the scheme fed `GBuffer` 19,418 million needle triangles. If we attribute the difference of all passes 13,591 million to the needles, the estimate for the circuit turned off is 5,827 million, and the ratio — 3,33×. With 30 and 100 m, the same arithmetic gives 15,111 ≈3,941 million (3,83×) and 13,589 versus ≈2,236 million (6,08×). Attitude 39,56 / 25,97 = 1,52× refers to the sum of all passages together with the shadows. With 300 m, the difference of all passes exceeds the counter of the needles of the scheme, so the estimate by subtraction is not applicable there.
2. The additional `GBuffer` work divided by the entire submitted ×4,  0,778 / 0,874 / 0,876 / 0,919 is not on the needle triangle and 4,04 / 4,42 / 4,28 / 4,85 ns on the inside of the node with 30 and 100 m and on the hero's aisle. With 300 m - 0,545 ns and 2,625 ns. The slope of ordinary `GBuffer` over the estimated volume of needles between 30 and 100 m is about 0,39 ns per triangle a between the interior and 100 m - 0,62 ns (between the interior and 30 m - 0,83 ns). The 1,5–2× order penalty remains an estimate. In the mesh-path, the slice node has its own group and an average of about five triangles, and the crown misses the early depth. These contributions to PR 1653 were not separately measured.
3. If you estimate only 13,591 million added from the inside triangles by 0,5 n, you get about +6,8 ms at the price of feeding the usual path. In the old sample, ×8 and ×16 were rigid steps, and prints lost coverage on the mips. The coating compensation printing and dissolution allow comparison of the geometry of these tolerances under the conditions applied to the accepted ×4. [Eye threshold test](#eye-threshold-test), [seal ×4](#printing-and-covering-of-mips).

## 5. How to take it

To receive the final 5 task, one continuous clip is needed, ** Ryzen Quotation for 5 Minutes** with the finished assembly. Start at a full spruce near 800 px, then depart on the route of the existing `fir-lod.bench` with a slight rotation through the side angle, below 30 px and back. If necessary, extend the long distance of the route. On the same route, remove counters, markings of actual transitions and identical camera and time frames before, in the center and after key lanes. Pairs with initial geometry and frames without TAA get short pairs of references from the same run, price control take from the accepted total measurement. User shows normal TAA pass without markings. Criterion: On both halves of the clip, no distinguishable step in the contour, lumen, color, movement or shadow. Size selection scheme and transition positions go separately from the clip.

Before the show compare:

- Fixed projections with the same exposure and game time. Consider the lumen in a fixed contour of full spruce, loss and removal of the mask, average and P90 brightness in linear color, the proportion of light counts, normal angles and depth, including the view of the edge. For the whole tree, start with a permissible deviation of the lumen 1 pp and tone 2 %, the remainder of the mask compare with the current L1–L4 at the same height. For a single paw, use both spatial metrics from a point 6. On a pair near 200 px, separately compare how many light ends and layers are visible on each side of the tree.
- In motion, compare the same masks and tone between adjacent frames after transferring the previous frame by motion. Calculate the maximum and P95 residue at the border of the band relative to the full tree in motion and the time of attenuation of the track TAA. For common supports, check the coincidence of coordinates at rest and in a rush, for the rest of the crown - the screen amplitude. Check the immobility of the shadow between adjacent frames with one camera and time, the position of the lumens under the tree and near it.
- Geometry, visibility tasks, fragments before and after the alpha test, `GBuffer` and `VSM-rendering`, "meshlet-page pairs" and overflow. Calculate the maximum shift proportion per 1 % height, including the joint. For the first sample, the reference point ≤5 % on the cards, then verify the distribution by height, azimuth and coated pixels, especially in the light part. In the band record the number of active pairs of versions and the price of the peak frame. The price of the batch of measures is compared on the general test bench 1 024 oil. The shadow limit is now 524 288 pairs. [Forest budget](../../../docs/trees-plan.md#goal), [price-check](tree-cost.md).

## 6. Numerical boundary

For an isolated paw, we consider the threshold passed if the sum of the modules of the coating difference ≤1 of the equivalent pixel of the area and the sum of the modules of the linear brightness difference on the neutral background 0,18 ≤0,10 of the pixel at a single contrast. The latter is equal to the error of contrast 10 % on one pixel. It's a conservative criterion for pre-game selection, with no promise of a threshold of sight. The numbers below are the maximums for four types, separately for four proper and four transferred cards. The pixels in the first column refer to the diagonal of the box. In each cell, the area of the coating difference / the total brightness difference.

| Paw, px | One plane, one's own | The cross, yours | Cross, transfer | Three crosses, transfer |
|---:|---:|---:|---:|---:|
| 2 | 0,53 / 0,086 | 0,10 / 0,016 | 0,21 / 0,034 | 0,24 / 0,038 |
| 4 | 2,12 / 0,345 | 0,47 / 0,076 | 1,94 / 0,316 | 1,87 / 0,303 |
| 8 | 8,52 / 1,383 | 2,20 / 0,359 | 8,08 / 1,312 | 7,87 / 1,279 |
| 16 | 33,86 / 5,497 | 11,19 / 1,820 | 34,24 / 5,567 | 33,97 / 5,522 |

On the tested grid of sizes 1, 2, 4, 8, 12, 16, 24, 32, 48, 64, 96, 128 px both metrics are on a single **up to 2 px** card, on its own cross and on three **up to 4 px** crosses, on all ported versions **up to 2 px**. For a cross in 4 px, going from own to common pattern increases the worst coverage error from 0,47 to 1,94 px². With 8 px, even your own baking gives you a baking experience 2,20 px². Between the measured points, the boundary is not defined. Closer remain shifted lumens, mismatch of contours, loss of parallax between shoots and shift of depth. A single card degenerates from the edge even when identical printing.

The score refers to one spruce, four chosen paws and four transfers. In the calculation there is no lighting, openness when shading, wind, overlapping with other paws, perspective and temporary movement. Compression and mips of future printing were not measured. The total error of all paws can be seen even below the boundary of the individual paw. The same tone from DDS therefore gives a reference for baking, and the absence of a distinguishable shift checks the continuous clip.

**Last step.** In the old way, one imposter replaces all L4 below 49 px. In the hierarchy, the imposter card is served once, at the beginning of the first local mask near the 70 px. The remaining areas are disclosed independently. On the model step 31,14 → 30,82 px raster the supply drops from 6 432 to 2 triangles mainly due to 6 422 common wood triangles. The last balance at the beginning of the step of the total **0,0234 %** weighted contribution; this is a calculation of needle marking, not the percentage of pixels affected in the trunk. After complete care, even the last medle is removed completely. So the visibility mask remains continuous, and the end of the feed is still discrete.

To hide this edge, check both views pivot, coverage, normals, light layers and depth in the same frame, and link masks of the same reference with the same owner. The pixels of wood should go along with the neighboring areas, otherwise the entire trunk will disappear when the last command is removed. When leaving the outline of the imposter or changing its reference form, separate pairs of references are needed, including a look from the rib and from the bottom. The price may be higher than the model if the intersections require several adjacent roots to be held together. The 49 px threshold remains the benchmark of the previous path, and the end of the feed for the new scheme is determined by the completion of all local bands.

## Merger sample

Challenges 1–2 step 4b, 2026-11-19. Entrance is the full spruce A (`OWN_TREE_FIR_A_4`, grain 7, scale 1) and its current L1–L4 from the set above. Generator builds a forest of roots from cells with a height of 1,5 m and a width 120°. Inside the cell, the paws are grouped into living branches, and shoots are `cluster` in the clusters and end hands. The sleeve and top cards form separate groups of up to four. Single-element groups retain the original node. Wood stands 6 422 triangle in all sections.

### How thresholds were counted

Each parent was given a slew of sleeves. The supports divide the composition along the axis by cuttings, and at the part of the tier first by branches. Each card has its own median depth of front hits and its own seal. The angles are limited to the original box at rest. In each of the two cross-sections, the RG cards are copied at the nearest vertex of the same initial branch. Multi-branched cell was tested at least two different phases. The print stores linearly weighted color, normal foreground countdowns from the original DXT5nm and openness from the `COLOR_0.A`. The diagonal of the box is 48 baking texels with 2 × 2 rays and 80 counts in a delayed form before integration by screen pixels.

On four deferred directions with the component along the axis, the printing with the original leaves was compared according to two tolerances §6. The grid sizes from 0,5 to 64 px measure the diagonal of the box with the margin to the wind. Missed points between counts were not separately certified. On the planned upper edge of the strip, the smallest number of cards passed both tolerances were selected. If the whole search was lost, the largest verified smaller size and the cheapest candidate with equal size were chosen. Ceilings – 4 cards for bunch and hand, 8 for paw and part of tier, 3 for sleeve and top, with an additional restriction on the price of ready-made children.

The top of the band is limited by the verified size of the node. Under the condition of the sample, the thresholds decrease to the root in the pixels of the proper diagonal of each node, so the ancestor's top is also lower than the lower edges of the active strips of descendants in these units. The ancestor box holds boxes of descendants, and this limitation provides a margin for the condition of non-crossing stripes in the pixels of the tree height. The price curve uses thresholds with this stock. The center of the band is shifted to ±12 % over ID with a margin on the upper 10 %. After the shift, the exact top is checked by re-comparing with the original leaves and actually the supplied cut of the children. In a disputed case, the already baked candidate is checked at a lower point of the same grid. The main measurement integrates the fractional coating of the front hit. To test the sensitivity, each tile was separately filtered to the first mip and the alpha threshold was applied 0,5. Comparing the mip to the original DDS tests this sample model, including thin needle coating losses.

| Floor | Node | Map to node, min. / median / max. | We've passed the planned top | Measured maximum, px, min. / median / max. | Top of the finished lane, px, min. / median / max. | Max. coverage/brightness error against children, px² | Middle angle/max. \|Δ openness\|,°/p. | Failed to pass mip 1 at measured maximum |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| The cluster | 1 065 | 1 / 2 / 4 | 5 | 5 / 10 / 24 | 3,96 / 8,01 / 21,77 | 0,607 / 0,099 | 12,62 / 9,42 | 430 |
| Brush | 235 | 1 / 2 / 3 | 33 | 5 / 10 / 32 | 4,21 / 9,89 / 22,10 | 0,598 / 0,097 | 12,72 / 15,45 | 122 |
| Paw | 235 | 1 / 2 / 8 | 0 | 4 / 7 / 20 | 2,61 / 5,52 / 17,11 | 0,561 / 0,092 | 9,93 / 15,69 | 104 |
| Part of the tier | 35 | 2 / 4 / 7 | 0 | 3,5 / 5 / 10 | 1,85 / 3,12 / 9,12 | 0,308 / 0,050 | 7,84 / 26,93 | 8 |
| Sleeve | 100 | 1 / 2 / 3 | 0 | 4 / 8 / 20 | 3,16 / 7,20 / 15,82 | 0,610 / 0,099 | 13,68 / 0,57 | 58 |
| Top of the tree | 3 | 1 / 1 / 2 | 3 | 22,18 / 24 / 24 | 19,79 / 20,48 / 21,17 | 0,497 / 0,080 | 24,70 / 0,00 | 3 |

Of the 1 632 nodes that did not pass the intended top, 1 565 at the first exceedance worked brightness limit, 67 - brightness and coverage at the same time. The amount of brightness takes into account the background 0,18. When dark needles appear or disappear, they grow even with a slight change in the average tone of the remaining counts. All 1 673 nodes received a permissible lower or target top. On the re-check of the sleeve No8737 I had to drop it off 6,64 up to 6,00 px brightly. With two directions of light, the maximum amount of brightness error against children was 0,103 px². In the table, both threshold criteria are given for color without light, as in the §6.

The printing transfer is checked between a typical paw and a paw of the same type near P90 for deviation of dimensions. No transfer has passed on the size of the target paw's own print. In the final atlas, each tile belongs to one node.

| Paw type | Source target, ID | Yours/Transferred, Permissible px | Transfer error on its size, coverage / brightness, px² |
|---|---:|---:|---:|
| skirt | 8477 → 8476 | 6 / 4 | 0,974 / 0,158 |
| Basic | 8549 → 8503 | 6 / 4 | 0,771 / 0,125 |
| Short | 8580 → 8544 | 5 / 4 | 0,693 / 0,112 |
| Upper | 8671 → 8593 | 7 / 5 | 1,239 / 0,201 |

[Children and parent at the top of the lane](shots/tree-hierarchy-nodes.jpg) — two nodes of each floor, increased screen counts of the worst error brightness of the deferred view.

### Comparison of whole fir

Eight azimuths were used via 45° and tilts of 0°, +30° and −30°. For each height, one slice was fixed in the centers of the strips in terms of the height of the full spruce in meters and painted it at the requested projection height for each angle. When tilted, the projection height calibration increases the scale of the counts. Orthographic rasterization uses a common frame and grid of 400, 800 or 1 600 tallness measurements of the tree, then averages them to screen pixels.

Light - change in the amount of coverage within a fixed circuit of a full spruce. Contour closed by 0,1 m disk with internal holes filling. Mask residue – sum of losses and takeaways divided by full coverage area. Tone, P90 and proportion of light are considered to be the front visible counts of needles. Light Threshold – P90 Completely Eat in the Same Light. In addition to color without light, two directions `(1, 0,5, 1)` and `(−1, −0,5, 0,55)` in the upward coordinates Z were used. Coefficient of light `0,55 + 0,17 × открытость + 0,28 × max(0, N·L)`. The reference point for the tree is up to 1 pp in the lumen and up to 2 % in the mean tone in each of the 24 species and in all three modes of light.

| Submission, px | Δ lumen, n. | Δ mean tone, % | Δ P90, % | Δ light, n. | The rest of the mask, % | In security clearance |
|---|---:|---:|---:|---:|---:|---|
| Cut, 800 | 0 | 0 | 0 | 0 | 0 | yes |
| Cut, 400 | 0 | 0 | 0 | 0 | 0 | yes |
| Cut, 300 | 0 | 0 | 0 | 0 | 0 | yes |
| Cut, 200 | 0 | 0 | 0 | 0 | 0 | yes |
| Cut, 150 | −0,001…+0,016 | −0,006…+0,003 | −0,116…+0,002 | −0,022…+0,002 | 0…0,019 | yes |
| Cut, 100 | +0,042…+0,485 | −0,081…+0,028 | −0,283…+0,147 | −0,229…+0,167 | 0,090…0,556 | yes |
| Cut, 70 | +1,185…+3,158 | −0,083…+0,316 | −0,303…+0,403 | −0,534…+0,947 | 1,357…3,464 | lumen |
| Cut, 50 | +13,043…+18,422 | −0,175…+1,705 | −0,156…+2,084 | −0,702…+4,813 | 14,403…20,125 | lumen |
| L1, 400 | −0,631…+2,504 | −0,871…+2,297 | −0,333…+2,106 | −0,490…+2,348 | 9,426…14,753 | lumen |
| L2, 200 | +0,637…+10,338 | −3,835…+2,445 | −1,780…+2,916 | −1,961…+2,982 | 13,650…24,094 | lumen |
| L3, 100 | −2,171…+4,059 | +0,331…+4,401 | +0,617…+4,401 | +1,078…+7,876 | 20,283…26,846 | lumen |
| L4, 50 | +3,738…+9,693 | −2,293…+3,434 | −2,558…+3,462 | −3,658…+16,463 | 17,731…23,640 | lumen |

The ranges cover all angles and, for brightness, all three modes of light. In 200 px, the cut consists of 7 175 of the source cards, so Δ P90 and Δ the fractions of light are zero at both directions of light. In L2, under the same conditions, the proportion of light varies to −1,96 pp, and P90 to −1,78 %. In the previous L1–L4 measurement, there were five types and the tone was calculated from the average sRGB atlas. Expansion of the camera grid and lighting changes the checked values.

"Full | cut" sheets are life-size and magnified for 400, 200, 100 and 50 px. [Azimuth 0°, tilt 0°](shots/tree-hierarchy-tree-a.jpg), [azimuth 135°, tilt +30°](shots/tree-hierarchy-tree-b.jpg).

### The price of built mergers

![Number of cards and triangles of constructed and model curves](shots/tree-hierarchy-cost.jpg)

All columns contain maps/triangles. The weighted price sums up the shares of the children and the parent `smoothstep`. The feed price includes both geometries, as long as both are non-zero weight. The real curve counts the permanently common 6 422 triangle of wood. In the model from the exploration after 70 px begins the delivery of sites imposter. The measured incision ends on the 3D cards of the task 2. The current steps are indicated by the level that is included immediately below the line boundary.

| Height, px | Slice for comparison | Built, weighed | Built, served | Model with weight | Model, served | Current stage |
|---:|---:|---:|---:|---:|---:|---:|
| 800 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 |
| 400 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 | 6 831 / 41 524 | 7 412 / 43 698 | 2 685 / 15 052 |
| 300 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 | 5 548 / 29 686 | 7 673 / 38 887 | 2 685 / 15 052 |
| 200 | 7 175 / 45 167 | 7 175 / 45 167 | 7 175 / 45 167 | 4 069 / 19 250 | 4 738 / 21 433 | 1 051 / 5 645 |
| 150 | 7 174 / 45 155 | 7 174 / 45 153 | 7 178 / 45 163 | 3 116 / 15 483 | 3 581 / 16 960 | 1 051 / 5 645 |
| 100 | 7 125 / 44 717 | 7 127 / 44 730 | 7 200 / 45 039 | 1 249 / 9 112 | 2 022 / 11 428 | 336 / 2 257 |
| 70 | 6 934 / 42 970 | 6 928 / 42 914 | 7 383 / 44 599 | 812 / 8 066 | 959 / 8 360 | 336 / 2 257 |
| 50 | 5 814 / 32 662 | 5 838 / 32 860 | 7 222 / 38 960 | 107 / 5 101 | 282 / 6 992 | 199 / 1 406 |
| 30 | 4 479 / 21 592 | 4 473 / 21 597 | 4 772 / 22 822 | 1 / 2 | 1 / 2 | 1 / 2 |

At the tolerance of the tree in the triangles, the cut is heavier than L1 on 400 px in **3,00×**, L2 on 200 px in **8,00×**, L3 on 100 px in **19,81×** (feed with bands **19,96×**). On 50 px, the incision is already out of clearance and weighs **23,23×** L4 (feedback **27,71×**). The fully opened cut on 50 px coincides with the control spruce and gives the upper limit of the allowable price **32,12×** L4. The permissible price of a partially simplified incision at this height remains unknown.

For 1 % height, the largest share of source cards weight-weighted by change in merger weight, **1,30 %**, in step 54,12 → 53,57 px from 328 counts. In the calculated exploration curve, 2,06 % in 3D and 3,96 % with the dock. At the previous steps GLB — 100 %. Peak of the supply of the constructed curve - 45 189 triangles.

Atlas on Asset -- 3 370 double-pair PNG 1 024², **2 197 521 B** on disk and **16 777 216 B** unpacked RGBA8. The geometry of the parents is 13 480 vertices and 6 740 triangles **525 720 B** in GLB buffer with alignment. All GLB with leaves and wood – **2 904 492 B**, hierarchy file — **5 218 282 B**. Four JPEG share **511 874 B**.

### Data for the next task

`hierarchy.glb`  `hierarchy.json` is in `~/.local/share/gothic-ai/remaster/trees-fir/hierarchy/`, along with the atlas and the original numbers `result.json`. In GLB primitive 0 - the source wood, 1 - the original needles, then the ranges of baked parents on the pages go. At the initial vertices of the needles, `_CARD_ID` is an abnormal `uint16` with a step of 4 B, ID with a unit. The vertices, triangles, UV, normals, and four bytes of `COLOR_0` of these two original primitives are saved. The atlas is in separate files with the correspondence of pages in JSON. RGB color in sRGB, alpha - coating. RGB the second card encodes the normal in the Asset system, Z up, through `n = 2 × rgb − 1`, its alpha is openness. In future connection, openness is read from the card exactly once.

The 3 task slice will need the roots, children of each ID, the number of source cards, materials pages, and ranges of vertices and indexes in each primitive. `first_index`  `index_count` is considered to be scalar indices. `box` — conservative box of the original needles, it measured screen thresholds. `cull_box`  `sphere` also contains the parent planes and all descendants with a margin for the wind. To choose from `low_px`, `threshold_px`, `high_px` and measured `max_px`. Zero top holds the daughter slice. This is the generator sample format.  3 will determine the representation of ranges, spheres and thresholds for the engine.

Output check bypassed 36 roots and found 7 175 unique leaves. In 1 673 parents, ranges lie within the boundaries of primitives, boxes accommodate descendants and each active ancestor is turned on after the completion of the descendant band. A conventional build recorded all five L0–L4 bytes as a former collector and as input dial files.

Repeat with locally available GLB and DDS. The calculation was carried out with one application Ryzen `gq batch` without a window, 10 streams and 9 selection processes. To repeat on Ryzen, these same files are pre-copyed into the task directory.

```sh
S=~/.local/share/gothic-ai/remaster/trees-fir/lod-designed/fir-probe-4
T="$S/meshes/trees_fir/OWN_TREE_FIR_A_4"
A="$S/materials/trees_fir"
O=~/.local/share/gothic-ai/remaster/trees-fir/hierarchy
OPENBLAS_NUM_THREADS=1 uv run --offline --no-project --with numpy --with pillow \
  python scripts/content/mesh3d/blender/tree_hierarchy_probe.py "$T.glb" \
  --levels "$T"_L1.glb "$T"_L2.glb "$T"_L3.glb "$T"_L4.glb \
  --atlas "$A/boughs-albedo.dds" --normal "$A/boughs-normal.dds" --bark "$A/bark-albedo.dds" \
  --out "$O" --sheets "$O/sheets" --jobs 9
```

## Eye threshold test

Step 4b, 2026-11-19. For each k = 4, 8, 16, four hard cuts of spruce A are taken. Incision on the doorstep P selects nodes on the saved thresholds at height P/kThen it is shown as normal GLB with P. Below the upper edge of the step, the cut remains the same. The engine takes a maximum of four GLB in `levels`The thresholds are the same as the control 400, 200, 100 and 50 px. All four fir trees have one full-time imposter below 49 px. When returning, hysteresis is effective 10 %.

The selected parents have retained the top positions, indexes and `COLOR_0.RGB` from the `hierarchy.glb`. The prints are made from the same supports and from the same directions. The size of the tile gives at least 1,5 texel per pixel at the upper threshold of the display, taking into account hysteresis, is taken maximum on the levels in which the node entered. For the perspective of the clip, the perspective along both axes of the card is additionally taken into account. In the upper quarters of the square atlas of the variant lie the original DDS blocks of needles and new prints. For the original needles in the GLB variant, both UV axes are reduced by half. Control takes the previous GLB and materials.

When switching from PR 1620, the openness is averaged by the tile coating and written in `COLOR_0.A`, and DXT5nm leaves only the positive hemisphere of the tangent system for normalization.

### Number of options

Comparison with full spruce made by the rasterizer "Mergers' Tests" on the Threshold P. The ranges cover 8 azimuths and 3 tilts, for tone and fraction of light three more modes of light. For a proxy, the rasterizer takes the coverage and normal from packed DDS, openness from the tops.  L1–L4 control transferred from the tables above. Options in the clip leave the full 6 422 triangle of wood. The second price column takes into account the wood of the current stage at the same threshold, that is, 640, 456, 318 or 226 triangles.

| Step | Threshold, px | Cards | Triangles in the clip | Triangles with wood L | Δ lumen, n. | Δ mean tone, % | Δ light, n. | The rest of the mask, % |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Controlling L1 | 400 | 2 685 | 15 052 | 15 052 | −0,631…+2,504 | −0,871…+2,297 | −0,490…+2,348 | 9,426…14,753 |
| k=4 | 400 | 7 125 | 44 717 | 38 935 | +0,050…+0,366 | −0,048…+0,016 | −0,067…+0,034 | 0,091…0,430 |
| k=8 | 400 | 5 814 | 32 662 | 26 880 | +8,719…+12,840 | +0,238…+1,367 | −0,640…+1,321 | 10,902…15,480 |
| k=16 | 400 | 4 276 | 20 628 | 14 846 | +22,022…+27,183 | +0,317…+1,698 | −2,314…+1,120 | 27,603…33,898 |
| Controlling L2 | 200 | 1 051 | 5 645 | 5 645 | +0,637…+10,338 | −3,835…+2,445 | −1,961…+2,982 | 13,650…24,094 |
| k=4 | 200 | 5 814 | 32 662 | 26 696 | +12,002…+17,456 | +0,067…+1,887 | −0,449…+1,771 | 14,403…20,296 |
| k=8 | 200 | 4 276 | 20 628 | 14 662 | +26,690…+31,740 | +0,019…+1,859 | −2,825…+1,504 | 31,900…38,129 |
| k=16 | 200 | 1 937 | 12 322 | 6 356 | +30,236…+34,150 | −0,798…+1,482 | −5,407…−0,630 | 36,818…42,368 |
| Controlling L3 | 100 | 336 | 2 257 | 2 257 | −2,171…+4,059 | +0,331…+4,401 | +1,078…+7,876 | 20,283…26,846 |
| k=4 | 100 | 4 276 | 20 628 | 14 524 | +32,654…+38,903 | −0,296…+2,355 | −0,682…+7,123 | 38,066…44,267 |
| k=8 | 100 | 1 937 | 12 322 | 6 218 | +34,511…+40,169 | −1,363…+1,375 | −1,765…+4,208 | 40,362…46,519 |
| k=16 | 100 | 426 | 7 286 | 1 182 | +36,393…+41,193 | −2,123…+1,534 | −5,102…+2,385 | 43,505…48,667 |
| Controlling L4 | 50 | 199 | 1 406 | 1 406 | +3,738…+9,693 | −2,293…+3,434 | −3,658…+16,463 | 17,731…23,640 |
| k=4 | 50 | 1 937 | 12 322 | 6 126 | +41,804…+47,328 | −1,726…+1,835 | −2,678…+17,333 | 46,393…52,231 |
| k=8 | 50 | 426 | 7 286 | 1 090 | +42,872…+46,667 | −2,980…+1,385 | −5,595…+21,977 | 48,627…52,704 |
| k=16 | 50 | 129 | 6 680 | 484 | +40,063…+44,924 | −3,204…+1,959 | −4,984…+24,206 | 46,352…52,296 |

Atlases DDS occupy **47 535 776 B** for k=4, **47 535 776 B** for k=8 and **47 535 776 B** for k=16. In each set, color and normal 4 096² occupy 22 369 728 B map ORM 2 048²  2 796 320 B is occupied by. The source blocks of needles are saved byte to the 4 × 4 mipe of the source page.

### clip

One window application Ryzen, 2 with waiting window. Recording at noon lasts 160,8 s, 4 824 frames at 30 frames / s and 1 920 × 1 080. On a hill west of Akila farm stand four A fir grains 7 with a turn 0° and a step 11,5 m. From left to right, control is coming k=4, k=8 and k=16. The camera moves from 23 to 400 m and returns in the same way. Speed is defined by logarithmic segments. The 56–48 px band is slower to run both ways to separate the 50 and 49 px thresholds with hysteresis in mind. The shortest interval between adjacent changes of one spruce was the 74 of the frame (2,47 with a single spruce).

The `fir-eye-threshold.mp4` clip and the `fir-eye-threshold.csv` table are in `~/.local/share/gothic-ai/remaster/trees-fir/eye-threshold/`. For each frame, CSV contains the time, calculated height and step of each spruce. The calculation is tied to the time stamps from the record and repeats the choice of `MeshLevels::pick` by the distance to the center of the source box. The numbering of personnel begins with 0.

| Left to right | Flight, L1 / L2 / L3 / L4 /Imposter footage | Returns, footage L4 / L3 / L2 / L1 / L0 |
|:---|:---|:---|
| Controlling | 271 / 792 / 1261 / 2059 / 2133 | 3043 / 3117 / 3628 / 4104 / 4639 |
| k=4 | 345 / 808 / 1266 / 2066 / 2140 | 3035 / 3109 / 3623 / 4083 / 4546 |
| k=8 | 339 / 805 / 1264 / 2062 / 2136 | 3039 / 3113 / 3624 / 4086 / 4552 |
| k=16 | 273 / 792 / 1262 / 2060 / 2134 | 3042 / 3116 / 3628 / 4103 / 4636 |

### How to reproduce

Use the same full spruce and the same DDS as in "the Mergers' Test". For overcooking and comparison, run her command via `gq batch` to Ryzen without a window, replace `--out "$O" --sheets "$O/sheets"` with `--eye "$O" --out <папка вариантов>` and keep output with 24 ranges of species. Before that, put next to `boughs-albedo.dds` also `boughs-orm.dds` from the same set. After copying the options on Mac, collect a test bench and shoot a clip with one window application.

```sh
BASE=~/.local/share/gothic-ai/remaster/trees-fir
OUT="$BASE/eye-threshold"
UV_OFFLINE=1 uv run --no-project --with numpy --with pillow python scripts/content/fir_set.py \
  eye-threshold eye-threshold/content --control "$BASE/lod-designed/fir-probe-4" \
  --impostor-from "$BASE/tree-impostor" --variants "$OUT/variants"
RUN="$PWD/.bench-out/fir-eye-threshold"
WORLD=NEWWORLD.ZEN JIVAT_CONTENT="$OUT/content" JIVAT_TEXTURES= \
  JIVAT_MESH_LEVELS=1 JIVAT_IMPOSTORS=1 JIVAT_BENCH_REALTIME=1 \
  JIVAT_BENCH_ENCODER='-c:v h264_nvenc -preset p4 -b:v 24M' \
  TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen RYZEN_BENCH_WINDOW=1 RYZEN_LOCK_WAIT=1200 \
  scripts/bench.sh fir-eye-threshold "$RUN"
python3 scripts/content/fir_eye_frames.py "$OUT/content" "$RUN" "$OUT/fir-eye-threshold.csv"
cp "$RUN/fir-eye-threshold.mp4" "$OUT/fir-eye-threshold.mp4"
```

## Set ×4

Step 4b, 2026-11-19. User selects ×4 from sample clip. In the `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/content` set, spel A (`OWN_TREE_FIR_A_BOUGH_X4`, grain 7) standing still k=4, near-field. Both trees refer to the same L0–L4 and imposter. The test reassembled L0–L4 and compared them by byte to the original set.

 `hierarchy` indicates `meshes/trees_fir/bough-x4/OWN_TREE_FIR_A_BOUGH_X4_H.json` relative to the root of the content. Inside are stored 36 roots, 7 175 leaves and 1 673 parent. `low_px`, `threshold_px` and `high_px` multiplied by four, including the previous shift ±12 % over ID. The stripes on the chains are still separated. `max_px` — test-measurement. Planes, positions and bytes of wind of the source cards are saved, and `COLOR_0.A` of parents is the average openness on the covered counts.  `rgba` and `attributes` page keys lead to DDS color and DXT5nm normals in the tangent card system.

### Printing and covering of mips

At the top edge of the band, each card is allocated at least 1,5 texel per screen pixel on both axes. Print countdown integrates 4 × 4 beam on source cards of support with threshold 0,5. Color and normal are averaged with the weight of the original coating. For each mip, the distribution of filtered alpha is shifted to the 0,5 threshold so as to preserve the area measured in children. No separate amendment is made to the colour. The boundaries of the tiles are aligned on 8 texels, on the 3 mipe there is one texel of fields on each side.

The shares in the table are weighted by the area of the contents of the tiles on the mipe 0. After DXT5, re-decoded and bilinearly filtered alpha is measured. Last column - difference in coverage of projections of children.

| Mik | Children, % | Print to the Threshold, % | After 0,5, % | After DXT5 and 0,5 without correction, % | After amendment and 0,5, % | After the amendment, DXT5 and 0,5, % | Δ to children, para. |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 23,800 | 23,800 | 22,277 | 22,472 | 23,811 | 23,927 | +0,127 |
| 1 | 23,800 | 23,462 | 17,488 | 17,556 | 23,810 | 23,879 | +0,078 |
| 2 | 23,800 | 21,237 | 5,283 | 5,334 | 23,802 | 23,962 | +0,161 |
| 3 | 23,800 | 16,776 | 0,037 | 0,036 | 23,813 | 24,133 | +0,332 |

On the 3 meter, the average left 16,776 % of coverage, and the threshold dropped almost all of it. DXT5 over the uncompensated printing changed the result less than 0,20 p. p. on any mipe.  0–3 lines after correction and compression differ from children on 0,08–0,33 p. p. on average in tiles. Checking on a thin needle of two cards of fake spruce requires no more than 2 p.p. on each mipe.

| Atlas of parents | Tiles | Texel contents | With fields and leveling | Mips | Size DDS |
|---|---:|---:|---:|---:|---:|
| One pair 2 048², colour normal | 3 370 | 472 961 | 3 347 264 (79,80 % page) | 0–3 | 11 141 376 B |

### Cut price

 800–30 px range, without switching to imposter. Each cell has a weighted number first, then a given number. Parent weight rises `smoothstep` between the edges of his band. As long as the weight is between 0 and 1, there is both a parent and a replaceable slice in the feed. Full wood is worth a 6 422 triangle.  L1–L4 wood is lower than 400, 200, 100, 50 px on departure without hysteresis and costs 640, 456, 318, 226 triangles. Below 49 px, 3D Calculation Save Wood L4. Choosing wood does not affect needle cards.

| Height, px | Cards | Triangles with full wood | With level wood |
|---:|---:|---:|---:|
| 800 | 7 175,00 / 7 175 | 45 167,00 / 45 167 | 45 167,00 / 45 167 |
| 400 | 7 126,62 / 7 200 | 44 729,83 / 45 039 | 44 729,83 / 45 039 |
| 300 | 7 003,30 / 7 328 | 43 626,98 / 44 806 | 37 844,98 / 39 024 |
| 200 | 5 837,71 / 7 222 | 32 860,23 / 38 960 | 27 078,23 / 33 178 |
| 150 | 4 817,90 / 5 454 | 24 072,75 / 26 967 | 18 106,75 / 21 001 |
| 100 | 4 259,82 / 4 451 | 20 573,06 / 21 236 | 14 607,06 / 15 270 |
| 70 | 3 433,96 / 3 795 | 17 488,43 / 18 684 | 11 384,43 / 12 580 |
| 50 | 1 995,97 / 2 524 | 12 523,46 / 14 254 | 6 419,46 / 8 150 |
| 40 | 1 144,11 / 1 592 | 9 595,12 / 10 982 | 3 399,12 / 4 786 |
| 30 | 499,33 / 559 | 7 498,28 / 7 670 | 1 302,28 / 1 474 |

In one step in 1 % height, the maximum 1,546 % weighted contribution of the initial needles changes with the 39,42 → 39,03 px. Maximum found by enumeration of boundaries and stationary points of the sum of weights. A grid with a step of 1 % gives 1,541 % 39,23 → 38,84 px.

### Comparison with full spruce

The "Merger Samples" Rasterizer uses 8 azimuths and tilts 0°, +30°, −30°. At each height, a hard cut is taken along the centers of local stripes and full wood. In prints, the mips are determined by the UV, DDS is filtered trilinearly with a threshold 0,5. For the original needles, a sample of the 0 mipa from the previous sample is saved. V `main.frag` threshold 0,5 it is used in shadows and in fixed cut-offs. In the main pass at TAA and `BK_HASHED_ALPHA`, the threshold depends on the pixel and frame.

| Height, px | Δ lumen, n. | Δ tones without light, % | Δ tones with light 1, % | Δ tones with light 2, % | Over clearance/tone |
|---:|---:|---:|---:|---:|---:|
| 400 | +0,012…+0,061 | −0,013…+0,012 | −0,012…+0,020 | −0,022…+0,012 | 0 / 24 and 0 / 72 |
| 300 | +0,065…+0,149 | −0,004…+0,055 | −0,014…+0,075 | −0,002…+0,072 | 0 / 24 and 0 / 72 |
| 200 | +0,887…+1,674 | +0,114…+0,495 | −0,046…+0,606 | +0,123…+0,702 | 0 / 24 and 0 / 72 |
| 150 | +2,502…+3,550 | +0,489…+1,033 | −0,007…+1,402 | +0,281…+1,297 | 24 / 24 and 0 / 72 |
| 100 | +3,484…+4,858 | +0,867…+1,655 | +0,315…+2,108 | +0,569…+1,791 | 24 / 24 and 1 / 72 |
| 70 | +3,622…+5,636 | +1,171…+2,076 | +0,832…+2,686 | +0,477…+2,067 | 24 / 24 and 9 / 72 |
| 50 | +4,016…+7,073 | +1,603…+2,607 | +0,613…+3,061 | −0,249…+2,276 | 24 / 24 and 24 / 72 |

Both tolerances are made on 400, 300 and 200 px. For comparison, in the sample of the threshold of the eye maximum lumen k=4 on 200, 100 and 50 px were +17,456, +38,903 and +47,328 p. On 150–50 px there is an exit beyond the clearance, on 100–50 px individual angles and light modes go beyond the tolerance by tone.

In the worst case scenario of each of the four altitudes 150, 100, 70 and 50 px forced mip 0 leaves respectively +3,246, +4,363, +5,420 and +6,563 p.p. of lumen. The merged card saves the area in the direction of printing. When changing the angle, the projections and overlaps of individual shoots change. Solid alpha on the same planes already gives an excess of coverage on 7,472–9,261 p. On 50 px at 225°, the choice of visible references gives +2,279 % of the mean tone without light a lighting with baked normals and openness gives +3,061 % and −0,249 % in two directions. [Duty in clearance and tone](https://github.com/kaifaty/GothicAI/issues/1632).

[Complete spruce and slice ×4 at 400, 200, 100 and 50 px, azimuth 0°, slope 0°](shots/tree-bough-x4-a.jpg), [azimuth 135°, tilt +30°](shots/tree-bough-x4-b.jpg). Two JPEG occupy 421 741 B.

### How to reproduce

One `gq batch` application for Ryzen without window, 10 streams and 9 printing processes. For it, the tasks listed in the GLB folder are copied to the task folder and DDS. Tables, 335 of curve points and measurements of each angle lie in `~/.local/share/gothic-ai/remaster/trees-fir/bough-x4/result.json`. The set is set to GLB and DDS from the same run. Game launches and window applications were 0.

```sh
BASE=~/.local/share/gothic-ai/remaster/trees-fir
S="$BASE/lod-designed/fir-probe-4"
T="$S/meshes/trees_fir/OWN_TREE_FIR_A_4"
A="$S/materials/trees_fir"
OUT="$BASE/bough-x4"
OPENBLAS_NUM_THREADS=1 UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow \
  python scripts/content/mesh3d/blender/tree_hierarchy_probe.py "$T.glb" \
  --levels "$T"_L1.glb "$T"_L2.glb "$T"_L3.glb "$T"_L4.glb \
  --atlas "$A/boughs-albedo.dds" --normal "$A/boughs-normal.dds" --bark "$A/bark-albedo.dds" \
  --bough-x4 "$BASE/hierarchy" --out "$OUT/bake" --sheets "$OUT/sheets" --jobs 9
UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow python scripts/content/fir_set.py \
  bough-x4 bough-x4/content --control "$S" --impostor-from "$BASE/tree-impostor" --hierarchy "$OUT/bake"
```

## Tolerances ×8 and ×16

Step 4b, 2026-11-20.  `tree_hierarchy_probe.py --bough <иерархия> --k 4|8|16` print scales three node thresholds along with previous shift ID. At the top edge of the band lays 1,5 texel on the screen pixel and retains coverage on the mips 0–3. Sets `bough-x8/content` and `bough-x16/content` collected from the same L0–L4 and an imposter that `bough-x4/content`. All the ways in this section are relative `~/.local/share/gothic-ai/remaster/trees-fir/`.

The ×8 stack requires the following size after 2 048². For ×16 the same page is more than one page 4 096² and paired 8 192². Each pair has a DXT5 color and a normal DXT5nm of four mipas.

| Admission | Size of one page | Tiles | Texel contents | With fields and leveling | DDS, byte | Max. Δ coating mipa to children, p. |
|---|---:|---:|---:|---:|---:|---:|
| ×4 | 2 048² | 3 370 | 472 961 | 3 347 264 | 11 141 376 | 0,332 |
| ×8 | 4 096² | 3 370 | 1 813 469 | 6 205 312 | 44 564 736 | 0,127 |
| ×16 | 8 192² | 3 370 | 7 094 092 | 14 560 832 | 178 258 176 | 0,065 |

### Cut price and comparison with full spruce

In cells, first a weighted number, then a given number. Both versions are served in the strip. Wood is taken from a level that would operate on departure without hysteresis. The threshold is strict, so exactly at 400 px, wood is still in operation L0.  L1–L4 strings are taken from the previous sample when entering immediately below the threshold, the needles in them are equal to the sum minus the wood.

| Height, px | Variant | Cards | Needle triangles | Wood-level triangles |
|---:|:---|---:|---:|---:|
| 400 | L1 | 2 685 | 14 412 | 15 052 |
| 400 | ×4 | 7 126,62 / 7 200 | 38 307,83 / 38 617 | 44 729,83 / 45 039 |
| 400 | ×8 | 5 837,71 / 7 222 | 26 438,23 / 32 538 | 32 860,23 / 38 960 |
| 400 | ×16 | 4 259,82 / 4 451 | 14 151,06 / 14 814 | 20 573,06 / 21 236 |
| 300 | ×4 | 7 003,30 / 7 328 | 37 204,98 / 38 384 | 37 844,98 / 39 024 |
| 300 | ×8 | 4 817,90 / 5 454 | 17 650,75 / 20 545 | 18 290,75 / 21 185 |
| 300 | ×16 | 3 623,80 / 4 016 | 11 763,67 / 13 090 | 12 403,67 / 13 730 |
| 200 | L2 | 1 051 | 5 189 | 5 645 |
| 200 | ×4 | 5 837,71 / 7 222 | 26 438,23 / 32 538 | 27 078,23 / 33 178 |
| 200 | ×8 | 4 259,82 / 4 451 | 14 151,06 / 14 814 | 14 791,06 / 15 454 |
| 200 | ×16 | 1 995,97 / 2 524 | 6 101,46 / 7 832 | 6 741,46 / 8 472 |
| 150 | ×4 | 4 817,90 / 5 454 | 17 650,75 / 20 545 | 18 106,75 / 21 001 |
| 150 | ×8 | 3 623,80 / 4 016 | 11 763,67 / 13 090 | 12 219,67 / 13 546 |
| 150 | ×16 | 885,63 / 1 451 | 2 342,57 / 4 062 | 2 798,57 / 4 518 |
| 100 | L3 | 336 | 1 939 | 2 257 |
| 100 | ×4 | 4 259,82 / 4 451 | 14 151,06 / 14 814 | 14 607,06 / 15 270 |
| 100 | ×8 | 1 995,97 / 2 524 | 6 101,46 / 7 832 | 6 557,46 / 8 288 |
| 100 | ×16 | 413,33 / 472 | 838,66 / 956 | 1 294,66 / 1 412 |
| 50 | L4 | 199 | 1 180 | 1 406 |
| 50 | ×4 | 1 995,97 / 2 524 | 6 101,46 / 7 832 | 6 419,46 / 8 150 |
| 50 | ×8 | 413,33 / 472 | 838,66 / 956 | 1 156,66 / 1 274 |
| 50 | ×16 | 145,31 / 182 | 291,62 / 366 | 609,62 / 684 |

Rasterizer compares hard cut in the center of the stripes and full wood with full spruce. At each altitude, the same 24 of the form as ×4 and the same three modes of light are the same. Fingerprints are filtered by mipas with a threshold 0,5.  L1–L4 comparisons are carried over from [merger-sample](#comparison-of-whole-fir).

| Height, px | Variant | Δ lumen, n. | Δ tones without light, % | Δ tones with light 1, % | Δ tones with light 2, % |
|---:|:---|---:|---:|---:|---:|
| 400 | L1 | −0,631…+2,504 | −0,871…+2,297 | −0,333…+2,106 | −0,490…+2,348 |
| 400 | ×4 | +0,012…+0,061 | −0,013…+0,012 | −0,012…+0,020 | −0,022…+0,012 |
| 400 | ×8 | +1,036…+1,623 | +0,255…+0,546 | +0,062…+0,658 | +0,200…+0,817 |
| 400 | ×16 | +4,411…+5,294 | +0,941…+1,295 | +0,186…+1,470 | +0,322…+1,454 |
| 300 | ×4 | +0,065…+0,149 | −0,004…+0,055 | −0,014…+0,075 | −0,002…+0,072 |
| 300 | ×8 | +2,924…+3,731 | +0,703…+1,042 | +0,214…+1,244 | +0,324…+1,182 |
| 300 | ×16 | +4,827…+6,155 | +1,116…+1,550 | +0,270…+1,910 | +0,248…+1,568 |
| 200 | L2 | +0,637…+10,338 | −3,835…+2,445 | −1,780…+2,916 | −1,961…+2,982 |
| 200 | ×4 | +0,887…+1,674 | +0,114…+0,495 | −0,046…+0,606 | +0,123…+0,702 |
| 200 | ×8 | +4,285…+5,382 | +0,825…+1,493 | +0,282…+1,693 | +0,463…+1,549 |
| 200 | ×16 | +5,495…+8,633 | +1,391…+2,019 | −0,244…+2,186 | −0,738…+1,738 |
| 150 | ×4 | +2,502…+3,550 | +0,489…+1,033 | −0,007…+1,402 | +0,281…+1,297 |
| 150 | ×8 | +4,438…+6,115 | +1,132…+1,756 | +0,437…+2,129 | +0,355…+1,689 |
| 150 | ×16 | +8,002…+12,573 | +1,615…+2,403 | −0,544…+2,707 | −1,482…+2,573 |
| 100 | L3 | −2,171…+4,059 | +0,331…+4,401 | +0,617…+4,401 | +1,078…+7,876 |
| 100 | ×4 | +3,484…+4,858 | +0,867…+1,655 | +0,315…+2,108 | +0,569…+1,791 |
| 100 | ×8 | +4,319…+8,101 | +1,262…+1,944 | +0,049…+2,107 | −0,690…+1,797 |
| 100 | ×16 | +8,579…+14,430 | +1,797…+2,927 | −0,563…+3,120 | −1,317…+3,195 |
| 50 | L4 | +3,738…+9,693 | −2,293…+3,434 | −2,558…+3,462 | −3,658…+16,463 |
| 50 | ×4 | +4,016…+7,073 | +1,603…+2,607 | +0,613…+3,061 | −0,249…+2,276 |
| 50 | ×8 | +7,458…+13,939 | +1,452…+3,190 | −0,074…+3,299 | −0,568…+3,585 |
| 50 | ×16 | +10,106…+20,281 | +1,657…+2,895 | −0,731…+4,157 | −1,898…+4,354 |

The maximum change for reducing height by 1 % is the same for three tolerances - **1,546 %** weighted contribution of the initial needles. For ×4, it is 39,42 → 39,03 px, for ×8 on 78,84 → 78,06 px, for ×16 on 157,69 → 156,11 px. Borders and stationary points of the sum of weights on 30–800 px. The joint with the imposter is not included in this calculation of the 3D-slice. On a grid with a step of 1 % peaks are equal 1,541 / 1,542 / 1,542 %.

### Forecast of geometry in the forest

Taken four fixed `perf-trees.bench` cameras at 2 560 × 1 440 and vertical angle 67,5°. For each of 1 024 fir trees, position, rotation, scale, height on the screen and cut with both sides of the strips are restored. Like in PR 1653The unknown proportion of the feeding frames of each tree is from 0 up to 1. Seven ×4 meters set limits on average amounts. For ×8 and ×16, the same proportions give the ranges of possible feeding.  L0–L4 staff counted on the same crowns on the same thresholds with hysteresis 10 %. The relationship is optimized for each camera separately with common shares in the numerator and denominator. Wood and Imposter Triangles are not included in the table.

| Type | Variant | Nodes or staff cards, million/frame | Needle triangles, million/frame | Nodes/staff cards | Triangles/Standing |
|---|---|---:|---:|---:|---:|
| Inside | L0–L4 | 0,655…1,714 | 3,318…9,085 | — | — |
| Inside | ×4 | 3,743 | 19,418 | 2,18…5,71 | 2,14…5,85 |
| Inside | ×8 | 2,555…2,667 | 12,831…13,582 | 1,52…4,00 | 1,45…4,00 |
| Inside | ×16 | 1,239…1,857 | 5,998…9,689 | 0,92…2,45 | 0,88…2,46 |
| 30 m | L0–L4 | 0,404…0,726 | 2,094…3,756 | — | — |
| 30 m | ×4 | 2,989 | 15,111 | 4,12…7,40 | 4,02…7,22 |
| 30 m | ×8 | 1,715…1,789 | 8,254…8,725 | 2,40…4,38 | 2,24…4,10 |
| 30 m | ×16 | 0,665…0,803 | 3,186…3,992 | 0,94…1,89 | 0,87…1,81 |
| 100 m | L0–L4 | 0,401…0,563 | 2,143…2,921 | — | — |
| 100 m | ×4 | 2,781 | 13,589 | 4,94…6,94 | 4,65…6,34 |
| 100 m | ×8 | 1,368…1,395 | 6,574…6,709 | 2,45…3,45 | 2,27…3,10 |
| 100 m | ×16 | 0,347…0,368 | 1,659…1,764 | 0,64…0,91 | 0,59…0,81 |
| 300 m | L0–L4 | 0,089…0,152 | 0,513…0,879 | — | — |
| 300 m | ×4 | 1,170 | 5,638 | 7,69…13,19 | 6,42…10,99 |
| 300 m | ×8 | 0,180…0,186 | 0,840…0,870 | 1,19…2,08 | 0,96…1,69 |
| 300 m | ×16 | 0,049…0,051 | 0,280…0,285 | 0,33…0,56 | 0,32…0,55 |

Filing all 3D kroner within the camera without checking the screens overstates the measurement ×4. Calibration on the average of two orders reproduces seven meters with an invisibility less than one node or triangle. The last two columns show an independent reconciliation between orders of magnitude. They have a forecast for first-order meters minus a measurement in the second.

| Type | Before calibration, Δ knots | Before calibration, Δ triangles | Between orders, nodes/frames | Between orders, triangles/frames |
|---|---:|---:|---:|---:|
| Inside | +12,86 % | +12,80 % | −198 | −955 |
| 30 m | +21,84 % | +23,09 % | +31 | +163 |
| 100 m | +31,17 % | +31,88 % | −52 | −253 |
| 300 m | +14,87 % | +14,87 % | +2 | +8 |

The curve points and angle counts are in `bough-x4/result.json`, `bough-x8/bake/result.json` and `bough-x16/bake/result.json`. Intervals and reconciliations are in `bough-relax/forest-forecast.json`. Printing and calculations took three windowless `gq batch` applications, including a stop on the preparation of the DDS codec and an attempt to pair ×16  4 096². Reprinting ×4 gave byte matching five files, including the results of the angles. Progressive ×4 set with new parameter reproduced 337 files of the received set.

### Three-ore flyby

`fir_set.py bough bough-relax/content --k 4 8 16` puts from left to right ×4, ×8 and ×16. All fir trees have 7 grain and turn 0°. Three meddling records use common L0–L4 and imposter, each hierarchy references its own atlas. Before the window application, the SHA-256 of all the 349 files of the downloaded set matched. The game log confirmed the download of three hierarchy on 8 848 nodes and 7 175 source cards.

 `bough-relax/run/fir-bough-lod.mp4`: One entry of the `fir-bough-lod.bench` route to the first `stop`. Noon, 1 920 × 1 080, 30 frame/s, 4 824 frame per 160,8 s. The circuit is enabled through `JIVAT_TREE_BOUGH_LOD=1`. The only window application Ryzen `9b95974d8e3b` waited for 2 s, the game took 199 s, the test environment ended for 210 with the code 0. The run archive is in `/mnt/shared/gothic-ai/tree-bough-relax/run/`.

In `bough-relax/run/fir-bough-lod.csv`, three heights, transition stages and common diagram counters are recorded for each frame. Heights restored along the route and measured maximum height, GPU meters are tied by reuse of the frame slot. The number of imposters submitted coincided with the stages on all 4 824 frames. Numbering from scratch.

| Spruce from left to right | Starting to leave imposter | Just an imposter | Beginning of return 3D | Only 3D |
|---|---:|---:|---:|---:|
| ×4 | 1 649 | 2 241 | 2 585 | 3 176 |
| ×8 | 1 656 | 2 242 | 2 583 | 3 173 |
| ×16 | 1 652 | 2 241 | 2 584 | 3 175 |

## Spread mergers

Step 4b, 2026-11-20. On a flyby of three firs ×4, ×8 and ×16, the user saw the changes on each: "The transitions are visible everywhere ... they work at different times". Here, the moments of mergers are spaced in height on the screen, so that at any time of departure a small fraction of the beams in random places of the crown changes. The paths in this section are given relative to `~/.local/share/gothic-ai/remaster/trees-fir/`. There is no conclusion about the view here, it will be given by the user on the clip.

### Why was there a wave

×4 has a node threshold set in pixels of its own diagonal. The needle beams are almost the same size, so in pixels of height, their rapids are heaped.  `bough-x4/content/meshes/trees_fir/bough-x4/OWN_TREE_FIR_A_BOUGH_X4_H.json` testing gives this picture.  1 673 parents 1 300  `hang` and `end` (1 065 nodes 235) with medians of the centre of the band 215,7 and 188,7 px height spruce. In the stretch 260–130 px fall in 1 030 and the most powerful of them is the octave 1 112 (85,5 %). For the entire bottom tier of 1 403 card parents, along with `sleeve` and `leader`, it is 84,0 %. Shift over ID is ±12 %, bandwidth of dissolution of the node `high_px / low_px` — 1,222. One wave passes along the spruce: the level with dissolution. The higher tiers give their waves: `bough` median 78,0 px `tier` — 24,0 px.

### Schedule law

 `tree_hierarchy_probe.py --bough <иерархия> --stagger R` print reads a strict hierarchy and replaces the `--k` scale with a schedule in spruce height pixels (function `stagger()`).

- **tierus** — node height. Tier 1 - parents of cards: `hang`, `end`, `sleeve`, `leader`, total 1 403 node. Tier 2 – paws (235), tier 3 – parts of tiers (35).
- **Order inside the tier** it sets the ID hash (splitmix64 finalizer) rather than bypassing. The node gets a share `u = (ранг по хешу + 0,5) / n`. Therefore, the moments of one tier are uniform without random clots, and the neighbors in the crown are independent.
- **tierus 1:** the moment is equal to `800 × (50 / 800)^u` px height of spruce. Moments are uniform in logarithm on the 800–50 px length 4 octave. The geometric mean moment is 200 px, and ×4 has a 210 px.
- **Higher tiers:** the last permissible moment is derived from the loader rule. The top band of a node is not higher than the bottom edge of the nearest bands below it in the node's own pixels. The node merges to `2^(−2u)` from this point, that is, from 0 to 2 octave later on departure.
- **The stripe:** `high_px / low_px = R`, edges - `centre × (1 ± b)` at `b = (R − 1) / (R + 1)`. For B, `R = 11/9` and `b = 0,1`, like the ×4. For B `R = 1,5` and `b = 0,2`.

The file is still written `low_px`, `threshold_px` and `high_px` node in its own units, `max_px` is saved. The format and engine didn't change. The bootloader accepted both sets: three hierarchy on 8 848 nodes and 7 175 source cards. The bootloader rule is set in its own pixels, and the paw is 1,4–2,0 times larger than its clusters (5 % pairs have more than 3,9 times). Therefore, the paw merges below the latest of its bunches. At least six moments uniform on 800–50 px almost always lie in the lower octave, and the 2 tier goes beyond the imposter. Median B – 20,8 px, 5 % has a higher moment 230 px.

| Set | tierus | Node | Medium geometric, px | P5 / P50 / P95, px | The densest octave, % tier |
|---|---:|---:|---:|---:|---:|
| And, ×4 | 1 | 1 403 | 210,1 | 140,0 / 208,9 / 324,7 | 84,0 |
| And, ×4 | 2 | 235 | 77,8 | 39,1 / 78,0 / 151,4 | 54,5 |
| And, ×4 | 3 | 35 | 28,6 | 13,8 / 24,0 / 74,3 | 51,4 |
| B | 1 | 1 403 | 200,0 | 57,5 / 200,0 / 695,8 | 25,0 |
| B | 2 | 235 | 23,8 | 5,6 / 20,8 / 230,2 | 29,8 |
| B | 3 | 35 | 2,4 | 0,8 / 2,6 / 6,8 | 34,3 |
| V | 1 | 1 403 | 200,0 | 57,5 / 200,0 / 695,8 | 25,0 |
| V | 2 | 235 | 19,4 | 4,5 / 16,9 / 187,6 | 29,8 |
| V | 3 | 35 | 1,6 | 0,6 / 1,7 / 4,5 | 34,3 |

The octave is considered a `[x, 2x)` window that starts at any point in the tier.

### Numbers without a game

Shift proportion - weighted contribution of the original needles, which changes as the height decreases by 1 %. The calculation is the same as in "Permissibility ×8 and ×16", on a grid with a step of 1 % of the 800 px.  56–800 px string separates the 3D crown before the imposter joint (56–46 px at the threshold 49 px).

| Set | Maximum 30–800 px, % | P95 30–800 px, % | Maximum 56–800 px, % | P95 56–800 px, % | Where's the maximum, px |
|---|---:|---:|---:|---:|---:|
| And, ×4 | 1,541 | 1,302 | 1,327 | 1,278 | 39,23 → 38,84 |
| B | 0,384 | 0,358 | 0,384 | 0,351 | 59,24 → 58,65 |
| V | 0,310 | 0,302 | 0,310 | 0,302 | 58,65 → 58,06 |

Cut price: in the cell first weighted number, then served. Level wood enters strictly below 400, 200, 100 and 50 px, as in "the Set ×4". Lines A are the same as the table of that section.

| Height, px | Set | Cards | Triangles with full wood | Wood-level |
|---:|:---|---:|---:|---:|
| 400 | And | 7 126,62 / 7 200 | 44 729,83 / 45 039 | 44 729,83 / 45 039 |
| 400 | B | 6 515,63 / 6 834 | 39 277,25 / 40 646 | 39 277,25 / 40 646 |
| 400 | V | 6 530,90 / 7 137 | 39 374,76 / 42 034 | 39 374,76 / 42 034 |
| 300 | And | 7 003,30 / 7 328 | 43 626,98 / 44 806 | 37 844,98 / 39 024 |
| 300 | B | 6 249,97 / 6 546 | 36 945,62 / 38 224 | 31 163,62 / 32 442 |
| 300 | V | 6 256,83 / 6 877 | 36 987,00 / 39 638 | 31 205,00 / 33 856 |
| 200 | And | 5 837,71 / 7 222 | 32 860,23 / 38 960 | 27 078,23 / 33 178 |
| 200 | B | 5 816,75 / 6 123 | 33 361,83 / 34 653 | 27 579,83 / 28 871 |
| 200 | V | 5 845,07 / 6 477 | 33 482,82 / 36 130 | 27 700,82 / 30 348 |
| 150 | And | 4 817,90 / 5 454 | 24 072,75 / 26 967 | 18 106,75 / 21 001 |
| 150 | B | 5 541,15 / 5 833 | 30 918,04 / 32 181 | 24 952,04 / 26 215 |
| 150 | V | 5 551,43 / 6 178 | 30 971,24 / 33 665 | 25 005,24 / 27 699 |
| 100 | And | 4 259,82 / 4 451 | 20 573,06 / 21 236 | 14 607,06 / 15 270 |
| 100 | B | 5 107,87 / 5 420 | 27 225,57 / 28 574 | 21 259,57 / 22 608 |
| 100 | V | 5 138,42 / 5 772 | 27 371,13 / 30 138 | 21 405,13 / 24 172 |
| 50 | And | 1 995,97 / 2 524 | 12 523,46 / 14 254 | 6 419,46 / 8 150 |
| 50 | B | 4 326,40 / 4 566 | 20 964,51 / 22 082 | 14 860,51 / 15 978 |
| 50 | V | 4 437,01 / 4 926 | 21 506,06 / 23 769 | 15 402,06 / 17 665 |

B and C are cheaper than A from 400 to 300 px,  200 px price comparable, below 150 px they are more expensive. On 100 px, the difference with the wood level is +45,5 % of weighted triangles, on 50 px - 2,3 times. The reason is the paws, which now merge behind the imposter (table of tiers). The wider band B feeds both versions on a larger segment, so it has 3–8 % more triangles than B.

Comparison with full spruce: hard cut in the center of the stripes and full wood, the same 24 species and three modes of light as in the Set "of stripes ×4".

| Height, px | Set | Δ lumen, n. | Δ tones without light, % | Δ tones with light 1, % | Δ tones with light 2, % |
|---:|:---|---:|---:|---:|---:|
| 400 | And | +0,012…+0,061 | −0,013…+0,012 | −0,012…+0,020 | −0,022…+0,012 |
| 400 | B | +0,902…+1,166 | +0,192…+0,300 | +0,034…+0,346 | +0,018…+0,262 |
| 400 | V | +0,878…+1,135 | +0,185…+0,290 | +0,046…+0,369 | +0,005…+0,266 |
| 300 | And | +0,065…+0,149 | −0,004…+0,055 | −0,014…+0,075 | −0,002…+0,072 |
| 300 | B | +1,088…+1,443 | +0,269…+0,442 | +0,102…+0,445 | +0,083…+0,425 |
| 300 | V | +1,078…+1,484 | +0,249…+0,414 | +0,086…+0,441 | +0,106…+0,412 |
| 200 | And | +0,887…+1,674 | +0,114…+0,495 | −0,046…+0,606 | +0,123…+0,702 |
| 200 | B | +1,533…+2,373 | +0,385…+0,667 | +0,201…+0,830 | +0,068…+0,658 |
| 200 | V | +1,574…+2,296 | +0,417…+0,692 | +0,181…+0,793 | +0,155…+0,669 |
| 150 | And | +2,502…+3,550 | +0,489…+1,033 | −0,007…+1,402 | +0,281…+1,297 |
| 150 | B | +1,788…+2,546 | +0,454…+0,919 | +0,127…+1,014 | +0,138…+0,834 |
| 150 | V | +1,766…+2,529 | +0,497…+0,970 | +0,188…+1,078 | +0,215…+0,888 |
| 100 | And | +3,484…+4,858 | +0,867…+1,655 | +0,315…+2,108 | +0,569…+1,791 |
| 100 | B | +2,179…+3,269 | +0,727…+1,253 | +0,242…+1,409 | +0,500…+1,198 |
| 100 | V | +2,097…+2,957 | +0,748…+1,269 | +0,294…+1,426 | +0,536…+1,313 |
| 70 | And | +3,622…+5,636 | +1,171…+2,076 | +0,832…+2,686 | +0,477…+2,067 |
| 70 | B | +2,627…+3,796 | +0,953…+1,588 | +0,501…+1,863 | +0,649…+1,686 |
| 70 | V | +2,579…+3,475 | +1,000…+1,684 | +0,459…+1,901 | +0,685…+1,845 |
| 50 | And | +4,016…+7,073 | +1,603…+2,607 | +0,613…+3,061 | −0,249…+2,276 |
| 50 | B | +2,854…+3,991 | +1,311…+2,148 | +0,976…+2,440 | +0,905…+2,210 |
| 50 | V | +2,871…+4,134 | +1,327…+2,144 | +0,646…+2,407 | +0,998…+2,287 |

On 400 and 300 px, B and B have already merged a quarter and a third of the clusters, so the lumen is greater than that of A, on 0,9–1,4 p. Below 150 px is less lumen and tone displacement: paws remain open.

Atlases are printed with the same density – 1,5 texel per screen pixel on the upper edge of the band of the node. The coating on the mips is maintained in the same way as the ×4. Stacking B and B on 1,3 percent 9,2 % more page 2 048², so forth — 4 096².

| Set | Page | Tiles | Texel contents | With fields and leveling | DDS, byte | Δ coverage of 0–3 mips to children after DXT5, p. |
|---|---:|---:|---:|---:|---:|---:|
| And, ×4 | 2 048² | 3 370 | 472 961 | 3 347 264 | 11 141 376 | +0,127 / +0,078 / +0,161 / +0,332 |
| B | 4 096² | 3 370 | 1 085 155 | 4 248 832 | 44 564 736 | +0,082 / +0,048 / +0,057 / +0,228 |
| V | 4 096² | 3 370 | 1 274 675 | 4 578 752 | 44 564 736 | +0,072 / +0,025 / +0,070 / +0,188 |

### Forecast of geometry in the forest

`scripts/content/fir_bough_forest.py`  1 024 ate a `bough-x4/forest-1024` test bench and four cameras `perf-trees.bench` at 2 560 × 1 440 and vertical angle 67,5°. Each spruce whose sphere touches the pyramid of visibility and whose height is greater than the lower edge of the junction (46 px), gives a cut according to the rule `selectNode`. The size of each node is measured at the near corner of its box. Impediments are not counted. The ×4 feed on this model calibrates the remaining sets with one multiplier per camera over triangles measured in the PR 1653 (`bough-relax/forest-forecast.json`). This is easier than the previous forecast: there is no interval of shares.

Model reconciliation: ×4 feed without calibration coincides with the "previous" cold feed with 300 m with accuracy 0,03 %. With 100 m, the difference is 2,1 %, with 30 m and inside the model is lower by 11,8 % and 9,9 %: there are fewer crowns in the pyramid 660 and 709 against 725 and 767. The prediction of ×8 and ×16 by this model lies in the previous intervals or within 5 % of their edges.

| Type | Sizing ×4 | A, ×4, million/frame | B, million/frame | B, million/frame | B/A | V/A | Staff L0–L4, million/frame |
|---|---:|---:|---:|---:|---:|---:|---:|
| Inside | 0,984 | 19,418 | 19,936 | 20,883 | 1,03 | 1,08 | 3,318…9,085 |
| 30 m | 0,921 | 15,111 | 16,180 | 17,086 | 1,07 | 1,13 | 2,094…3,756 |
| 100 m | 0,775 | 13,589 | 17,687 | 18,874 | 1,30 | 1,39 | 2,143…2,921 |
| 300 m | 0,871 | 5,638 | 9,859 | 10,755 | 1,75 | 1,91 | 0,513…0,879 |

S 300 I'm taking up 32–79 pxand the legs B and B merge mostly below 46 pxSo the supply is almost twice as much as the ×4. The camera counts and the nodes are in `bough-stagger/forest-forecast.jsonl`.

### clip

`fir_set.py bough bough-stagger/content --labels X4 S122 S150` left to right three firs. A - received ×4 from `bough-x4/bake`, its four files are byte identical to the files of the set `bough-x4/content`. B - `bough-s122`, B — `bough-s150`. All of them have 7 grain and 0° rotation, a common L0–L4 and an imposter the same places as ×4, ×8 and ×16 in `bough-relax`. In addition to hierarchies and lists, the set is the same as `bough-relax/content`. Before the window application matched SHA-256 everyone 349 file Ryzen locally.

 Ryzen window application awaits 2 window. The game took 502 s, test bench - 514 s, code 0. The window was longer than the previous 199 s: after `stop`, comparison frames waited for loading. A separate application without a window before that 261 with the assembled engine. The archive runs are in `/mnt/shared/gothic-ai/tree-bough-stagger/run-20261120T081646Z/`, printing and calculations - in `/mnt/shared/gothic-ai/tree-bough-stagger/out/`.

- `bough-stagger/run/fir-bough-lod.mp4` — 1 920 × 1 080, 30 frame/s, 4 824 frame, 160,8 s, 491 MB. Noon, `JIVAT_TREE_BOUGH_LOD=1`.
- `bough-stagger/run/fir-bough-lod-25mb.mp4` — same duration and the same number of personnel. H.264 two passes at 1 150 kbit/s, 23 256 111 B.
- `bough-stagger/run/fir-bough-lod.csv` recorded `scripts/content/fir_bough_frames.py`. It has three heights for each frame, junction stages and diagram counters for each frame.  GPU counters arrive at the 2 frame later, the highest height coincided with the path to the average of the frame 0,001 px. The number of imposters submitted coincided with the stages on all 4 824 frames. On the `bough-relax` run, the same tool repeated the previous CSV, except for the last two lines, where the GPU counters do not yet exist.

| Spruce from left to right | Starting to leave imposter | Just an imposter | Beginning of return 3D | Only 3D |
|---|---:|---:|---:|---:|
| And, ×4 | 1 649 | 2 241 | 2 585 | 3 176 |
| B | 1 656 | 2 242 | 2 583 | 3 173 |
| V | 1 652 | 2 241 | 2 584 | 3 175 |

Footage numbered from scratch. The stages are considered at the edges of 56 and 46 px.

### How to reproduce

Printing – one `gq batch` application for Ryzen without window, 12 threads, by 9 printing processes per set. She took 5 mines on both sets. Number A for schedule tables prints `--bands-only --k 4` without printing tiles.

```sh
BASE=~/.local/share/gothic-ai/remaster/trees-fir
S="$BASE/lod-designed/fir-probe-4"
T="$S/meshes/trees_fir/OWN_TREE_FIR_A_4"
A="$S/materials/trees_fir"
for pair in "S122 1.2222222222222223" "S150 1.5"; do
  set -- $pair
  OPENBLAS_NUM_THREADS=1 UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow \
    python scripts/content/mesh3d/blender/tree_hierarchy_probe.py "$T.glb" \
    --levels "$T"_L1.glb "$T"_L2.glb "$T"_L3.glb "$T"_L4.glb \
    --atlas "$A/boughs-albedo.dds" --normal "$A/boughs-normal.dds" --bark "$A/bark-albedo.dds" \
    --bough "$BASE/hierarchy" --stagger "$2" --out "$BASE/bough-stagger/$1/bake" --sheets "$BASE/bough-stagger/$1/sheets" --jobs 9
done
UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow --with scipy python scripts/content/fir_set.py \
  bough bough-stagger/content --control "$S" --impostor-from "$BASE/tree-impostor" --labels X4 S122 S150 \
  --hierarchy "$BASE/bough-x4/bake" "$BASE/bough-stagger/S122/bake" "$BASE/bough-stagger/S150/bake"
python3 scripts/content/fir_bough_frames.py "$BASE/bough-stagger/content" "$BASE/bough-stagger/run" \
  "$BASE/bough-stagger/run/fir-bough-lod.csv" --visuals OWN_TREE_FIR_A_BOUGH_X4 OWN_TREE_FIR_A_BOUGH_S122 OWN_TREE_FIR_A_BOUGH_S150
python3 scripts/content/fir_bough_forest.py "$BASE/bough-x4/forest-1024" "$BASE/bough-relax/forest-forecast.json" \
  "$BASE/bough-x4/content/meshes/trees_fir/bough-x4/OWN_TREE_FIR_A_BOUGH_X4_H.json" \
  "$BASE/bough-stagger/content/meshes/trees_fir/bough-s122/OWN_TREE_FIR_A_BOUGH_S122_H.json" \
  "$BASE/bough-stagger/content/meshes/trees_fir/bough-s150/OWN_TREE_FIR_A_BOUGH_S150_H.json"
```

The flyby is taken by the command from the `scripts/bench/fir-bough-lod.bench` header with `BASE=$BASE/bough-stagger` and `RYZEN_WORKTREE=tree-bough-stagger`.

## Smooth change of wood and shade

Step 4b, 2026-11-20. In the clip `bough-stagger/run/fir-bough-lod.mp4` user saw the jumps in the left spruce at 8–9 second and middle and right on 11–12-th. With a spruce hierarchy, needles are already dissolved in their paws, and the wood and shadow model changed rigidly at the thresholds of levels. Here, both shifts are dissolving in a strip around the threshold. The paths are relative `~/.local/share/gothic-ai/remaster/trees-fir/`. View received by 2026-11-20 user on `bough-stagger/run-smooth/fir-bough-lod-25mb.mp4`"clip: 'transitions are no longer visible'". The clip features three spruces - ×4 and two spaced schedules; there's no way to see any of the transitions. Next is the price.

### Reason

On the counters `mesh_level0`…`mesh_level4` old run of the tree left spruce crossed  L0 on L1 on a 271 (399,5 px), right-hand 339medium-only 345. The 246 frame, where the presenter saw a splash, is the beginning of the segment of the camera’s path: the camera stood one frame, and the next step came out longer. On 400 px with 1080p two hard switches match  L0 → L1 and shadow model L3 → L4 on scale `MeshLevels::pickShadow`. Back to the back 440 px.

One Ryzen window application checked which of the two was visible.  [`fir-level-pop.bench`](../../../scripts/bench/fir-level-pop.bench) Scenario Passes 2–3 Scenario of `fir-bough-lod.bench` (Path Left Spruce 466 → 362 px) returns twice in one game with the usual shadow scale and with `shadow levels full`, where all shadows take full GLB. Waiting for a window - 147 s, game - 74 s, code 0. Measure is the same as the script below: the cutout was eaten on the frame of 1/8 size, the frame-by-frame difference and its ejection over the median 61 of the frame. In the table, the emission on the shift frame, in parentheses - the ratio to the median and the largest ratio of frames on 8–60 frames further.

| Spruce, cross | Ordinary shadows, units of brightness | With full shadows |
|---|---:|---:|
| Left, departure 400 px | +0,229 (×1,47; round ×1,15) | −0,032 (×0,93; ×1,31) |
| Left, return 440 px | +0,374 (×1,82; ×1,27) | −0,040 (×0,92; ×1,23) |
| Mid-range, departure | +0,556 (×2,59; ×1,36) | +0,166 (×1,46; ×1,61) |
| Medium, returns | +0,587 (×2,54; ×1,37) | −0,009 (×0,98; ×1,29) |
| Right, departure | +0,297 (×2,12; ×1,47) | −0,032 (×0,89; ×1,26) |
| Right, return | +0,399 (×2,31; ×1,27) | +0,001 (×1,00; ×1,22) |

With full shadows, the spike goes away in five transitions out of six. The sixth is 30 % of the emission, but below the neighboring noise. The visible leap gives a change in the shadow model: in one frame, the shadow on the ground and self-shading of the crown change.  L0 → L1 is below the noise of the measure as well as changing wood to 200, 100 and 50 px in the old clip. Records - `bough-stagger/level-pop-diag/`, archive — `/mnt/shared/gothic-ai/tree-level-pop/diag-20261120T093706Z/`.

### Study

How to smoothly change the model that casts a shadow:

- Unreal Engine dissolves the levels of the Dithered LOD Transition flag material: the same on-screen dithering goes into the depth of the shadow passage, the noise of the shadow extinguishes the TAA of the main view.  VSM Unreal 5 dissolving levels and shifting tops reset the cache of pages, so there the levels replace the Nanite.
- Unity (LOD Group, Cross Fade)  Godot 4 (fade visibility, Self) draw both models with dithering and in the shadow passage. Famous trap - a grainy shadow during the shift.
- SpeedTree changes levels with morphing tops and dispenses with masks. For this, levels are built for morphing; ours GLB that's not how it works.
- Common traps: The mask changing each frame flickers in the shadows on a still camera; the screen mask in the shadow map floats with the camera; cached pages are reset every frame of the change.

What our VSM (can do by code):

- There is no cache of pages between frames: `vsm_clear.comp` each frame cleans the table, pages are drawn again (`renderer_vsm.cpp`). Nothing to throw away; price of the strip - pairs "meshlet-page" of the second model, while the stripe is. Limit - 524 288 pair, peak forest — 396 622.
- The sun is read by a tent 4×4 (box 3 texel, `vsm_sun_shadow.glsl`). It does not hide the pixel noise, but leaves a fixed grain.
- Shadow Model Selects CPU for Object. Page selects the smacks by their spheres (`vsm_cull_meshlets.comp`).

Options:

1. Complementary mask of two shadow models, fixed in the space of light behind the tree. For the sun, it is accurate: one beam of light sees one model. The mask does not depend on the camera or the frame, so on a still camera the shadow is. We only pay inside the lane.
2. Shade the same cut in the paws. The shadow all the way to the imposter would carry the near needle (45 167 triangles)  L3/L4 (5 639 and 1 408) and wood would still change. Overruled.
3. Shift and Threshold Difference of the Scale by ID of the Tree. In the forest shifts will take time, but each spruce still jumps in one frame. Rejected as the primary method.

First chosen. Mask cell - 1/128 height of the tree: 14,4 cm at spruce A, about three pixels per 400 px. It is larger than the shadow texel, so the change is in spots of several texels, not grain, and does not depend on the change of the mip VSM.

### Design

- **Stripes.** Level threshold (400, 200, 100, 50 px of the main form) and the shadow scale threshold (800 and 400 px at 1080p) became stripes in the proportions of the junction with the imposter: from `px × 56/49` up to `px × 46/49` coarseness `TreeBough::impostorJointWeight(px, высота)`. Thresholds are separated by an octave, so no more than one band acts simultaneously in each scale. Hysteresis in these oils is no longer needed: the strip is reversible. Outside the stripes, the thin side coincides with the previous tough choice in both directions. [`treelevelband.h`](../../../Jivat/common/graphics/treelevelband.h).
- **Two clusters.** The cluster of the object (wood and crown separately) draws the thin side of the main view strip and the shadow strip, the second cluster with its instance is a rough one. The word band lies in the deformation slot of a static instance: tag, side and two shares on 15 bit. The second cluster is the same team; the place in it is reserved once, at the highest level below the full mesh. [`visualobjects_levelband.cpp`](../../../Jivat/common/graphics/visualobjects_levelband.cpp).
- **Main view.** The `main_joint_g*` joint variants take the same pixel mask for wood as the joint: counting down relative to the projection of the pivot in centimeters, without shifting TAA. The rank is taken from another component of the same hash, so the 50 px (46,9–57,1) band can go along with the junction (46–56). The wind, the vectors of motion and the past frame are common to both sides: the instances are the same, except for the word.
- **Shadows.** New `main_joint_d*` and `main_joint_v*` variants only connect for hierarchical and imposter interference. Cell - offset of the reference from the pivot in the plane across the light. The sun has a direction of `sunDir`, the lamp page has a direction of lamp to pivot.
- **Cut-off.** In `visibility_bough*` variants, active band clusters do not fall into the screens and early passage of history as the side of the junction. The rough side, which has a stripe only in the shadows, the main view is missed.
- **Counters.** `tree_level_bands`  `tree_shadow_bands` in `frameprofile.csv` – objects in the main view band and in the shadow band.

Price of object with hierarchy: 64 B of second instance, 48 B of cluster and supply reserve for meshlets L1. Inside the strip, both models are drawn in the main form and in the shadows.

Staff shaders haven't changed. Build `main` and branches one glslang, `spirv-opt --strip-debug --compact-ids`: matched all 518 standard modules.  80 modules differ in 78 (`main_joint_*`, `main_bough_*`, `impostor_joint*`, `visibility_bough*`, `tree_bough_*`), 31 Module New (`main_joint_d*`, `main_joint_v*`, `tree_level_band_test.comp`).

`gothic-mesh-gltf-test` check-in:

- at 678 heights from 900 to 30 px and back the fraction of the stripes is monotonous, and outside the strips the thin side is equal to the formerly rigid choice of the main view and shadow;
- in GPU, both sides of the four words cover each of the 4 096 cells exactly once in their main form and in their shadows, and the share of the rough side differs from the word less than on the 160 cells;
- in the raster of the junction options without a strip, the frame coincides with the standard one, and in the strip the sides divide pixels without overlays and holes - separately and inside the junction.

Metal:  `bough-cut` (37 077) modes `bough-env-off`, `bough-legacy`, `bough-ini` and `shadow-default`  0. Vulkan  Ryzen: the entire test, 49 069 checks, code 0.

### clip

One window application Ryzen: `fir-bough-lod.bench` to `bough-stagger/content` with `JIVAT_TREE_BOUGH_LOD=1`. Waiting for a window - 98 s, game - 271 s, code 0. Archives — `/mnt/shared/gothic-ai/tree-level-pop/run-20261120T102651Z/`.

- `bough-stagger/run-smooth/fir-bough-lod.mp4` — 1 920 × 1 080, 30 frame/s, 4 824 frame, 160,8 s
- `bough-stagger/run-smooth/fir-bough-lod-25mb.mp4` — H.264 two passes at 1 150 kbit/s, 23 256 872 B, the same duration.
- `bough-stagger/run-smooth/fir-bough-lod.csv` — `fir_bough_frames.py`:  GPU counters on 2 frame later, heights matched the path to 0,001 px, junction stage - the same frames as in the `run`.

 `frameprofile.csv` 400 px is on the frames 154–386 (left spruce 457 → 346 px): at the peak of 3 object in the strip of wood and 6 - in the strip of (shadow wood and crown of each spruce).  200 px bands are 696–848, 100 px — 1 171–1 307, 50 px — 1 635–2 228 (together with 1 649-go junction). The reverse path is symmetrical.

### It was |

`scripts/content/fir_bough_pops.py` clip-on. Cell: peak ratio to median within 4 frames from shift, via "/" - the highest ratio per 8–60 frames further. The jump is the peak from × 1,5 and above all the neighboring. Thresholds - frames of the previous hard shifts: departure below the threshold, return from the 1,1 threshold.

| Shift | Left, it was | Left, it's gone | The average | It's average | Right, it was | Right, it's gone |
|---|---|---|---|---|---|---|
|  400 px (wood and shadow) | **1,90 / 1,29, leap** | 1,25 / 1,31 | **2,11 / 1,36, leap** | 1,33 / 1,36 | **2,13 / 1,20, leap** | 1,15 / 1,22 |
| Returns 440 px | **1,65 / 1,19, leap** | 1,14 / 1,20 | **2,48 / 1,18, leap** | 1,15 / 1,22 | **2,26 / 1,23, leap** | 1,16 / 1,26 |
| Flight 200 px | 1,31 / 1,36 | 1,32 / 1,41 | 1,45 / 1,56 | 1,39 / 1,62 | 1,27 / 1,37 | 1,13 / 1,40 |
| Returns 220 px | 1,16 / 1,22 | 1,14 / 1,18 | 1,14 / 1,32 | 1,19 / 1,28 | 1,27 / 1,40 | 1,20 / 1,30 |
| Flight 100 px | 1,50 / 2,23 | 1,43 / 1,87 | 1,67 / 2,95 | 1,72 / 2,36 | 1,56 / 2,22 | 1,56 / 2,14 |
| Returns 110 px | 1,32 / 1,57 | 1,44 / 1,48 | 1,28 / 1,81 | 1,26 / 1,81 | 1,36 / 2,05 | 1,63 / 2,35 |
| Flight 50 px | 2,20 / 2,75 | 2,00 / 3,00 | 2,00 / 3,00 | 2,00 / 3,25 | 1,78 / 3,00 | 2,00 / 2,50 |
| Returns 55 px | 2,43 / 3,40 | 1,43 / 3,20 | 1,33 / 2,75 | 1,60 / 2,60 | 1,50 / 2,75 | 1,75 / 3,50 |

On the old clip, the measure finds six jumps - 400 px there and 440 px back at each spruce. On the new, none. Shadow threshold 400 px with 1080p it's the same as the tree threshold  800 px threshold does not pass (highest altitude - 634 px), it is checked only by tests. Changes of one wood to 200, 100 and 50 px are not visible to measure and on the old clip: their absence in the new clip is not proof, smoothness there gives the same mask as the accepted dissolution of the paws. In the frame difference 270 → 272, the old clip shows spots of the shadow of the left spruce, the new one does not.

### Limitations

- The bands are only in hierarchical and imposter interferences: masked shadow variants are connected together with the junction options. Without an imposter (`JIVAT_IMPOSTORS=0`), the shift remains rigid, with previous hysteresis.
- In a lamp, cells take a direction from the lamp to the pivot. The rays of a nearby lamp diverge along the crown, and at the boundary of the cell, the two models can disperse into a cell's share.
-  800 px band and VSM cascades were not included in the clip, they are checked only by tests.
- The price was not measured: it will remove the general run after the merger. Masked shadow variants in fir trees with a hierarchy carry the position and word of the instance and out of the stripes.

### How to reproduce

```sh
BASE=~/.local/share/gothic-ai/remaster/trees-fir/bough-stagger
# diagnostics - a command from the title scripts/bench/fir-level-pop.bench; clip from fir-bough-lod.bench with BASE=$BASE
python3 scripts/content/fir_bough_frames.py "$BASE/content" "$BASE/run-smooth" "$BASE/run-smooth/fir-bough-lod.csv" \
  --visuals OWN_TREE_FIR_A_BOUGH_X4 OWN_TREE_FIR_A_BOUGH_S122 OWN_TREE_FIR_A_BOUGH_S150
UV_OFFLINE=1 uv run --offline --no-project --with numpy python scripts/content/fir_bough_pops.py \
  "$BASE/content" "$BASE/run-smooth" "$BASE/run-smooth/fir-bough-lod.csv" \
  --visuals OWN_TREE_FIR_A_BOUGH_X4 OWN_TREE_FIR_A_BOUGH_S122 OWN_TREE_FIR_A_BOUGH_S150
```

## Early merger and early imposter

Step 4b, 2026-11-20. The type of transitions is accepted, so here the spruce itself becomes cheaper: the needles merge earlier, the imposter enters earlier. The engine code has not changed, only the content of the set changes. The paths in this section are given relative to `~/.local/share/gothic-ai/remaster/trees-fir/`. There is no conclusion about the view here, it will be given by the user on the clip.

### Law and sections

 `tree_hierarchy_probe.py --bough <иерархия> --stagger R` print has three parameters. Without them, the output is the same: `--bands-only` measures for `--stagger 1.2222222222222223` coincided with `bough-stagger/S122/bake/result.json`, tests check the same moments on a fake spruce.

- `--stagger-px TOP BOTTOM` — tie-piece 1 instead 800–50 px.  ID hash order and logarithm uniformity of height former.
- `--stagger-gap OCTAVES` — how much the older node can lag behind the last allowable point instead of 2 octaves. In 0, the band of a node touches the lowest band below it in its own pixels. Reserve 10⁻⁹ lets round it up.
- `--impostor-px PX` — variant-impostor. It depends on the level wood in the price curve and the end of the 3D crown as the change occurs.

| Variant | File | The stripe `high / low` | Tier 1, px height spruce | Lagging behind senior tiers | imposter, px | Junction, px | Levels L1–L4, px |
|---|---|---:|---|---:|---:|---|---|
| Ah, control | `S122` from `bough-stagger/content` | 1,222 | 800–50 | 2 octave | 49 | 56–46 | 400, 200, 100, 50 |
| B, moderate | `S122B600G0` | 1,222 | 800–600 | 0 | 80 | 91,4–75,1 | 400, 200, 100, 81,6 |
| B, bold | `S122B700G0` | 1,222 | 800–700 | 0 | 100 | 114,3–93,9 | 400, 200, 124,2, 102,0 |

The downloader takes the imposter only below the last level threshold (`meshImpostorFiles`). Therefore, L4 stands on the 50/49 threshold of the imposter, as in spruce A. The level above is shifted only if its band (`px × 46/49…56/49`) is placed on the next level.  GLB L0–L4 and imposter files shared by three firs.

The segments are selected by forecast in the forest (section below) on the grid: the bottom tier of 1 from 400 to 740 px, the backlog of 0–1 octave. The broadest segment in which the objectives in relation to the L0–L4. UB target links camera to 100 m 580 px attitude 1,03at 600 px — 0,99. In it it is connected by the camera with 30 m: at 680 px — 0,999, at 700 px — 0,98. Any gap greater than zero is more expensive 2–8 %.

The downloader rule is set in the node’s own pixels, and the parent is larger than the child. The ratio of diameters by pairs "paw - daughter node" - 1,23 / 1,84 / 3,70 (P5 / P50 / P95), "part of the tier, paw" — 1,23 / 1,66 / 4,97. Therefore, the paw ends the merger no earlier than below its lowest bunch in `(1 + b) / (1 − b) × D_лапы / D_грозди` times. With the band 1,222 is 1,22 × 1,84 ≈ 2,3 times over the median, with a part of the tier - another ~2 times. Even with the entire 1 tier on 800 px, some of the tiers end fusion above the 80 px imposter at only 69 % of nodes. The goals for the cost at the same time were achieved, so the rule of the engine did not touch.

| Set | tierus | Node | Medium geometric, px | P5 / P50 / P95, px | The densest octave, % | The merger ends above the imposter, % | Above the top of the joint, % |
|---|---:|---:|---:|---:|---:|---:|---:|
| And | 1 | 1 403 | 200,0 | 57,5 / 200,0 / 695,8 | 25,0 | 96,9 | 92,1 |
| And | 2 | 235 | 23,8 | 5,6 / 20,8 / 230,2 | 29,8 | 20,4 | 17,4 |
| And | 3 | 35 | 2,4 | 0,8 / 2,6 / 6,8 | 34,3 | 0 | 0 |
| B | 1 | 1 403 | 692,8 | 608,7 / 692,8 / 788,5 | 100 | 100 | 100 |
| B | 2 | 235 | 285,1 | 114,7 / 304,1 / 528,8 | 56,2 | 99,6 | 97,4 |
| B | 3 | 35 | 125,4 | 48,4 / 122,4 / 323,4 | 42,9 | 62,9 | 57,1 |
| V | 1 | 1 403 | 748,3 | 704,7 / 748,3 / 794,6 | 100 | 100 | 100 |
| V | 2 | 235 | 312,2 | 123,2 / 341,0 / 551,9 | 58,3 | 97,9 | 92,3 |
| V | 3 | 35 | 141,3 | 54,6 / 139,6 / 367,2 | 42,9 | 60,0 | 54,3 |

Moments are the centers of the stripes in the pixels of the height of the spruce. "Ends" is the lower edge of the stripe. Check the downloader on printed files: all 1 673 parents B and B have a lower edge of the band not lower than the upper edges of their ancestors, each of the 7 175 source cards lies exactly under the same root.

### Numbers without a game

Cut price. The cell is first weighted number, then submitted. Needles - sum without full wood, 6 422 triangle. Level wood comes in just below the thresholds of its variant. "Joint" and "imposter" are the height inside or below the junction. Below the junction, the 3D slice is not served, and inside the junction is served along with the imposter.  L1–L4 lines are taken from "Admissions ×8 and ×16", lines A are the same "as Distributed mergers".

| Height, px | Variant | Cards | Needle triangles | Wood-level |
|---:|:---|---:|---:|---:|
| 400 | L1 | 2 685 | 14 412 | 15 052 |
| 400 | And | 6 515,63 / 6 834 | 32 855,25 / 34 224 | 39 277,25 / 40 646 |
| 400 | B | 4 184,00 / 4 471 | 13 742,96 / 14 782 | 20 164,96 / 21 204 |
| 400 | V | 4 045,88 / 4 242 | 13 189,93 / 13 838 | 19 611,93 / 20 260 |
| 300 | And | 6 249,97 / 6 546 | 30 523,62 / 31 802 | 31 163,62 / 32 442 |
| 300 | B | 3 682,77 / 4 052 | 11 918,45 / 13 040 | 12 558,45 / 13 680 |
| 300 | V | 3 410,90 / 3 749 | 11 011,02 / 12 060 | 11 651,02 / 12 700 |
| 200 | L2 | 1 051 | 5 189 | 5 645 |
| 200 | And | 5 816,75 / 6 123 | 26 939,83 / 28 231 | 27 579,83 / 28 871 |
| 200 | B | 2 434,46 / 2 860 | 7 797,52 / 9 086 | 8 437,52 / 9 726 |
| 200 | V | 2 136,82 / 2 527 | 6 807,03 / 8 030 | 7 447,03 / 8 670 |
| 150 | And | 5 541,15 / 5 833 | 24 496,04 / 25 759 | 24 952,04 / 26 215 |
| 150 | B | 1 568,39 / 1 943 | 4 851,98 / 6 100 | 5 307,98 / 6 556 |
| 150 | V | 1 389,29 / 1 640 | 4 255,19 / 5 046 | 4 711,19 / 5 502 |
| 100 | L3 | 336 | 1 939 | 2 257 |
| 100 | And | 5 107,87 / 5 420 | 20 803,57 / 22 152 | 21 259,57 / 22 608 |
| 100 | B | 566,51 / 813 | 1 462,93 / 2 242 | 1 918,93 / 2 698 |
| 100 | B, joint | 352,17 / 572 | 758,41 / 1 458 | 984,41 / 1 684 |
| 50 | L4 | 199 | 1 180 | 1 406 |
| 50 | Ah, joint | 4 326,40 / 4 566 | 14 542,51 / 15 660 | 14 860,51 / 15 978 |
| 50 | B, imposter | 179,52 / 221 | 361,29 / 446 | 587,29 / 672 |
| 50 | B, imposter | 131,29 / 205 | 262,61 / 414 | 488,61 / 640 |

On 400 px, the needles B and B are already at L1,  200 px – 1,3–1,5 times more L2,  100 px is less L3.

Comparison with full spruce - a hard cut in the center of the stripes and full wood. The same 24 views and three modes of light as in "the Set ×4". Below the junction, the slice on the screen is not visible, the lines are left for comparison with A.

| Height, px | Variant | Δ lumen, n. | Δ tones without light, % | Δ tones with light 1, % | Δ tones with light 2, % |
|---:|:---|---:|---:|---:|---:|
| 400 | L1 | −0,631…+2,504 | −0,871…+2,297 | −0,333…+2,106 | −0,490…+2,348 |
| 400 | And | +0,902…+1,166 | +0,192…+0,300 | +0,034…+0,346 | +0,018…+0,262 |
| 400 | B | +4,836…+5,738 | +0,967…+1,286 | +0,168…+1,606 | +0,074…+1,397 |
| 400 | V | +5,044…+5,952 | +1,011…+1,342 | +0,256…+1,682 | +0,027…+1,445 |
| 300 | And | +1,088…+1,443 | +0,269…+0,442 | +0,102…+0,445 | +0,083…+0,425 |
| 300 | B | +5,032…+6,027 | +1,106…+1,504 | +0,255…+1,884 | +0,156…+1,494 |
| 300 | V | +4,593…+6,636 | +1,160…+1,571 | +0,220…+1,883 | +0,181…+1,545 |
| 200 | L2 | +0,637…+10,338 | −3,835…+2,445 | −1,780…+2,916 | −1,961…+2,982 |
| 200 | And | +1,533…+2,373 | +0,385…+0,667 | +0,201…+0,830 | +0,068…+0,658 |
| 200 | B | +5,507…+9,608 | +1,203…+1,791 | +0,032…+2,123 | −0,142…+2,038 |
| 200 | V | +5,737…+10,898 | +1,323…+1,865 | +0,147…+2,318 | −0,386…+2,234 |
| 150 | And | +1,788…+2,546 | +0,454…+0,919 | +0,127…+1,014 | +0,138…+0,834 |
| 150 | B | +6,395…+11,938 | +1,201…+2,015 | −0,285…+2,581 | −0,935…+2,347 |
| 150 | V | +6,363…+12,413 | +1,508…+2,231 | +0,082…+3,127 | −0,944…+2,587 |
| 100 | L3 | −2,171…+4,059 | +0,331…+4,401 | +0,617…+4,401 | +1,078…+7,876 |
| 100 | And | +2,179…+3,269 | +0,727…+1,253 | +0,242…+1,409 | +0,500…+1,198 |
| 100 | B | +9,904…+15,979 | +1,394…+2,208 | −0,830…+2,854 | −1,167…+3,140 |
| 100 | B, joint | +10,087…+17,061 | +1,748…+2,757 | −0,963…+3,527 | −1,266…+3,922 |
| 70 | And | +2,627…+3,796 | +0,953…+1,588 | +0,501…+1,863 | +0,649…+1,686 |
| 70 | B, imposter | +9,528…+18,595 | +1,748…+2,890 | −0,922…+3,457 | −0,774…+4,088 |
| 70 | B, imposter | +10,010…+19,564 | +1,843…+2,981 | −0,983…+3,637 | −0,477…+4,694 |
| 50 | L4 | +3,738…+9,693 | −2,293…+3,434 | −2,558…+3,462 | −3,658…+16,463 |
| 50 | Ah, joint | +2,854…+3,991 | +1,311…+2,148 | +0,976…+2,440 | +0,905…+2,210 |
| 50 | B, imposter | +10,230…+20,422 | +2,156…+3,479 | −0,459…+4,644 | −0,614…+4,414 |
| 50 | B, imposter | +10,192…+20,041 | +1,896…+3,019 | −0,924…+4,733 | −1,047…+4,976 |

The lumen B and B on 400–300 px on 4–5 p.p. is greater than that of A and greater than that of L1. On 200–100 px, it is close to ×16 (+5,5…+8,6 n n on 200 px, +8,6…+14,4 p.p. on 100 px) and above L2 and L3. The tone without light is shifted in the same direction as that of A, but 2–5 times stronger.

The shift share per 1 % height is considered on the grid with a step of 1 % of the 800 px. The second pair of columns is a 3D crown to the top of the junction of its variant.

| Set | Maximum 30–800 px, % | P95 30–800 px, % | Maximum to the joint, % | P95 joint, % | Where's the maximum, px |
|---|---:|---:|---:|---:|---:|
| And | 0,384 | 0,358 | 0,384 | 0,351 (56–800) | 59,24 → 58,65 |
| B | 2,585 | 2,296 | 2,585 | 2,523 (91,4–800) | 695,00 → 688,05 |
| V | 4,698 | 1,456 | 4,698 | 3,427 (114,3–800) | 753,18 → 745,65 |

For comparison: ×4 has a maximum 1,546 %, its appearance without jumps the user took on the video `run-smooth`. In B, the entire tier of 1 merges into 0,42 octaves, in B - on 0,19.

Atlases are printed at the same density – 1,5 Texel per screen pixel on the upper edge of the band of the node. The coating on the mips is maintained as well as the ×4. B and B tiles in 4,8 and 5,5 twice as large as A, but the stacking still fits into the page 4 096², as A.

| Set | Page | Tiles | Texel contents | With fields and leveling | DDS, byte | Δ coverage of 0–3 mips to children after DXT5, p. |
|---|---:|---:|---:|---:|---:|---:|
| And | 4 096² | 3 370 | 1 085 155 | 4 248 832 | 44 564 736 | +0,082 / +0,048 / +0,057 / +0,228 |
| B | 4 096² | 3 370 | 5 173 266 | 11 698 368 | 44 564 736 | +0,069 / +0,027 / +0,038 / +0,062 |
| V | 4 096² | 3 370 | 5 995 307 | 12 930 432 | 44 564 736 | +0,067 / +0,024 / +0,032 / +0,065 |

### Imposter density

Tile of the imposter frame - 128 texels, of which 96 is on the diameter of the capture sphere (`impostor_bake.py`, `TILE − 2 × PADDING`). Spheres A in 1,238 times its height (diagonal box 22,88 m at a height of 18,47 m). Therefore, at the height of the spruce `h` px is `77,5 / h` texel per pixel of the screen.

| Variant | Top of the joint, px | Texel per pixel on the top edge | On the doorstep | On the bottom edge |
|---|---:|---:|---:|---:|
| And | 56,0 | 1,38 | 1,58 | 1,69 |
| B | 91,4 | **0,85** | 0,97 | 1,03 |
| V | 114,3 | **0,68** | 0,78 | 0,83 |

B and B at the top edge of the junction Texel is wider than the pixel. To overbathe the imposter is larger without engine code can not. The downloader accepts only 1 536 × 1 536 DXT5 with five mips (`MeshLevels::ImpostorAtlasSize` and `ImpostorMipCount`, check in the `Resources::implLoadMeshImpostor`). Shader `impostor.frag` counts the frame grid from `Tile = 128`. Imposter B and B are the same as the three DDSWhat's A's. For tile ≥ 1 texel per pixel, you need 160 (B) and 192 (B) texel tile. It's an atlas 1 920² (3 × 4 910 528 B) and 2 304² (3 × 7 071 104) B vs  3 × 3 142 784 B. The decision is for the leader, see "Limitations".

### Forecast of geometry in the forest

`fir_bough_forest.py` with an imposter threshold in each hierarchy (`--impostor-px 49 49 80 100`). Calibration by ×4 is the same as "in Distributed mergers". If below the lower edge of the junction of its variant 3D does not serve. The L0–L4 is now considered the same model on the same crown. Their calibration is the same as ×4,  400, 200, 100 and 50 px thresholds, imposter 49 px. Lower border - return with 1,1 hysteresis, upper - change at the threshold. The count of oils by levels in the measurement of the regular run (`stock_all_trees_measured` in `bough-relax/forest-forecast.json`) coincided with the change at the threshold in three of the four species. The main relationship is to the upper border. Previous L0–L4 from PR 1658 (3,318…9,085 millions from inside) were obtained from unknown shares of personnel. The new model inside and with 100 m lies inside it, with 30 and 300 m its upper limit above the previous one at 2 % and the new model is a model with a new model 14 %. Wood and price of imposters are not included in the table.

| Type | Variant | The crowns 3D | Nodes or cards, million/frame | Needle triangles, million/frame | Triangles / L0–L4 | Nodes/cards L0–L4 | Triangles / ×4 |
|---|---|---:|---:|---:|---:|---:|---:|
| Inside | L0–L4 | 709 | 1,258…1,415 | 6,656…7,492 | — | — | 0,34…0,39 |
| Inside | ×4 | 709 | 3,743 | 19,418 | 2,59…2,92 | 2,65…2,98 | 1 |
| Inside | And | 709 | 3,815 | 19,936 | 2,66…3,00 | 2,70…3,03 | 1,03 |
| Inside | B | 702 | 1,545 | 7,733 | **1,03**…1,16 | 1,09…1,23 | 0,40 |
| Inside | V | 646 | 1,391 | 6,966 | **0,93**…1,05 | 0,98…1,11 | 0,36 |
| 30 m | L0–L4 | 660 | 0,636…0,743 | 3,273…3,831 | — | — | 0,22…0,25 |
| 30 m | ×4 | 660 | 2,989 | 15,111 | 3,94…4,62 | 4,02…4,70 | 1 |
| 30 m | And | 660 | 3,156 | 16,180 | 4,22…4,94 | 4,25…4,97 | 1,07 |
| 30 m | B | 619 | 0,929 | 4,473 | **1,17**…1,37 | 1,25…1,46 | 0,30 |
| 30 m | V | 532 | 0,777 | 3,745 | **0,98**…1,14 | 1,05…1,22 | 0,25 |
| 100 m | L0–L4 | 999 | 0,459…0,523 | 2,401…2,709 | — | — | 0,18…0,20 |
| 100 m | ×4 | 999 | 2,781 | 13,589 | 5,02…5,66 | 5,32…6,06 | 1 |
| 100 m | And | 999 | 3,516 | 17,687 | 6,53…7,37 | 6,72…7,65 | 1,30 |
| 100 m | B | 754 | 0,555 | 2,676 | **0,99**…1,11 | 1,06…1,21 | 0,20 |
| 100 m | V | 501 | 0,406 | 1,959 | **0,72**…0,82 | 0,78…0,88 | 0,14 |
| 300 m | L0–L4 | 663 | 0,153…0,173 | 0,890…1,002 | — | — | 0,16…0,18 |
| 300 m | ×4 | 663 | 1,170 | 5,638 | 5,62…6,33 | 6,77…7,67 | 1 |
| 300 m | And | 663 | 2,041 | 9,859 | 9,83…11,08 | 11,81…13,38 | 1,75 |
| 300 m | B | 13 | 0,002 | 0,008 | **0,01** | 0,01 | 0,00 |
| 300 m | V | 0 | 0 | 0 | **0** | 0 | 0 |

The objectives of the brief in relation to L0–L4 (fat) y B is not greater than ≈1,5 from the inside and with 30 m, not greater than 1,0 from 100 and 300 m - performed. B has no more 1,0 for all four - fulfilled. At the lower boundary L0–L4 (return) B goes beyond 1,0 from the inside and from 30 m to the 5–14 %. With 300 m, almost the entire forest B and B are imposters, on 3D-krones there remain 13 and 0 oils. Cell counts — `bough-early/forest-forecast.jsonl`.

### clip

`fir_set.py bough bough-early/content --labels S122 S122B600G0 S122B700G0 --impostor-px 49 80 100` left-right A, B and C. All have 7 grain and 0° rotation, the places are the same as in the `bough-stagger`. The A entry in `meshes.json` and the four files in its hierarchy are bytes consistent with the `bough-stagger/content`. Before the window application, the SHA-256 matched all 349 files set to Ryzen and locally. The game log has three hierarchies on 8 848 nodes and 7 175 source cards and imposters "under 49 / 80 / 100 px".

The engine was assembled in a separate application without a window, 267 s The window application was waiting for the 2 window with, the game took 273 s, the test bench - 283 s, the code 0. The archive of the run is in `/mnt/shared/gothic-ai/tree-bough-early/run-20261120T121305Z/`, the print is in `/mnt/shared/gothic-ai/tree-bough-early/out/print/`.

- `bough-early/run/fir-bough-lod.mp4` — 1 920 × 1 080, 30 frame/s, 4 824 frame, 160,8 s, 491 MB. Noon, `JIVAT_TREE_BOUGH_LOD=1`.
- `bough-early/run/fir-bough-lod-25mb.mp4` — same duration and the same number of personnel. H.264 two passes at 1 150 kbit/s, 23 254 993 B.
- `bough-early/run/fir-bough-lod.csv` — `fir_bough_frames.py`:  GPU counters on 2 frame later, heights matched the path to the average 0,001 px. The number of imposters submitted coincided with the stages on all 4 824 frames.

| Spruce from left to right | Highest altitude, px | Starting to leave imposter | Just an imposter | Beginning of return 3D | Only 3D |
|---|---:|---:|---:|---:|---:|
| And | 519,4 | 1 649 (56,0 px) | 2 241 (46,0 px) | 2 585 (46,1 px) | 3 176 (56,0 px) |
| B | 634,1 | 1 328 (91,3 px) | 1 456 (75,0 px) | 3 370 (75,2 px) | 3 499 (91,4 px) |
| V | 625,3 | 1 176 (114,2 px) | 1 307 (93,8 px) | 3 519 (93,9 px) | 3 650 (114,3 px) |

Footage is counted from scratch, height is given on the frame of the stage change. All three ate closest on the 0 frame, furthest on the frame 2 382 (37,3 px). The 634 px route is not suitable, so the full crown B and B in the clip does not fall. In B, on the 0 frame, all 1 403 of the parent of the cards is already in the band, 44 % is completely merged. All in leaked. So, the merging of the 1 tier in B clip does not show, and in B shows only their end, from 634 to B 540 px. Clip checks view of fused crown and merger of senior tiers.

[Leaf: each spruce departing at 400, 200 and 100 px](shots/tree-bough-early.jpg) (241 098 B). Full footage lies in `bough-early/run/frames/`.

### Measure of leaps

`fir_bough_pops.py` in the new video and for comparison on the accepted `bough-stagger/run-smooth`. The hard-shift thresholds are now taken from the levels of each spruce. "Jumps to 3D" are the frames with a median ratio from ×1,5, the largest in its vicinity.

| clip | Spruce from left to right | Leaps in 3D | Marked on the thresholds of previous shifts |
|---|---|---:|---|
| `run-smooth`, accepted | ×4 / S122 / S150 | 13 / 23 / 18 | — |
| `bough-early/run` | And | 15 | 0 from 8 |
| `bough-early/run` | B | 9 | 1 from 8: 100 px,  1 267, peak ×2,27, around ×2,27 |
| `bough-early/run` | V | 7 | 1 from 8: return of 136,6 px,  3 767, peak ×1,73, around ×1,72 |

Both marks are at the level of neighboring noise: the highest ratio in 8–60 frames around is at least peak or lags behind by a few seconds 0,01. In B on 100 px are the L3 (93,9–114,3 px) wood strip and the merging of parts of the tiers  136,6 px lies inside the band L3 (116,6–142,0 px). Table by all thresholds — `bough-early/run/pops.txt`.

### Acceptance B: Near-Range and Price in the Woods

Users chose B 20 in November. Two materials were filmed to the solution: a clip where B merges the lower tier, and the price B in the forest in milliseconds. Engine code and sets have not changed.

#### Close-arrival clip

The `scripts/bench/fir-bough-near.bench` script is on the set `bough-early/content`. The camera stands on the `fir-bough-lod.bench` (20° down, perpendicular to the row) opposite the middle between the first and second spruce, departs and returns. In the frame from left to right A (control S122), B and B. In clipped right edge while camera is close. Height B changes 905 → 540 → 905 px, height A — 897 → 537 → 897 px. Speed: 3,7–3,9 % height per second on average over a period and up to 4,34 % on a frame. The average spruce in the first segments of `fir-bough-lod.bench` — 4,3–4,5 % on average and up to 4,97 %. The camera looks at 60 cm below the middle of the spruce to keep the lower tiers in the frame. Above 810 px, the top edge of the frame cuts off the tops of A and B. Noon, 1 920 × 1 080, `JIVAT_TREE_BOUGH_LOD=1`, former encoder.

Engine assembly – `48d056a527ac` without window, 273 s.  `8a4d3ea2b949` window application waited for the 114 window and took 73 s, game - 69 s, code 0. The run archive is in `/mnt/shared/gothic-ai/tree-bough-b-accept/run-near-20261120T154641Z/`.

- `bough-early/run-near/fir-bough-near.mp4` — 1 920 × 1 080, 30 frame/s, 924 frame, 30,8 s, 95 755 527 B.
- `bough-early/run-near/fir-bough-near-25mb.mp4` — same duration and the same number of personnel. H.264 two passes at 6 000 kbit/s, 23 115 686 B.
- `bough-early/run-near/fir-bough-near.csv` — `fir_bough_frames.py --name fir-bough-near`:  GPU counters on 2 frame later, heights matched the path to the average 0,001 px. The number of imposters submitted coincided with the stages on all 924 frames.
- `bough-early/run-near/frames/` — full frames on the thresholds and cutouts of the lower tiers A and B (`lower-tiers-*.jpg`).

Staff count from scratch. On departure, the first frame below the threshold is indicated, on the return - the first frame is not below the threshold. In brackets, time from the start of the clip.

| Threshold, px | B, fly off | B, return | Oh, fly off | Ah, return |
|---:|---:|---:|---:|---:|
| 880 | 53 (1,77 s) | 873 (29,10 s) | 45 (1,50 s) | 880 (29,33 s) |
| **800** | **128 (4,27 s)** | **798 (26,60 s)** | 121 (4,03 s) | 804 (26,80 s) |
| **700** | **230 (7,67 s)** | **696 (23,20 s)** | 225 (7,50 s) | 701 (23,37 s) |
| **600** | **349 (11,63 s)** | **577 (19,23 s)** | 344 (11,47 s) | 582 (19,40 s) |

The next camera on the frames 432–492: 540,0 px B and 537,0 px A. Counters scheme in CSV - the amount of firs in the frame:

| Frame | Height B, px | Nodes | Reference cards | Parental cards | Needle triangles | Active lanes | Pair versions |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 905,0 | 21 859 | 21 509 | 682 | 117 511 | 346 | 1 314 |
| 100 | 829,6 | 22 154 | 21 308 | 1 643 | 118 307 | 792 | 2 958 |
| 200 | 728,6 | 21 873 | 20 034 | 3 583 | 115 329 | 1 442 | 5 428 |
| 300 | 640,6 | 19 023 | 16 361 | 5 123 | 99 019 | 1 289 | 4 841 |
| 400 | 561,4 | 15 330 | 12 332 | 5 725 | 78 280 | 557 | 2 038 |
| 460 | 540,0 | 14 556 | 11 524 | 5 791 | 73 867 | 370 | 1 355 |
| 600 | 619,1 | 18 038 | 15 239 | 5 372 | 93 477 | 1 129 | 4 220 |
| 700 | 704,6 | 21 419 | 19 330 | 4 059 | 112 613 | 1 501 | 5 668 |
| 800 | 802,4 | 22 217 | 21 134 | 2 117 | 118 274 | 985 | 3 670 |

 `fir_bough_pops.py --name fir-bough-near` for A and B: jumps in 3D — 0 for both. On the threshold of the previous rigid shadow change (800 px on departure, 880 px on return) there are no marks: the peak is below the largest ratio in the vicinity. The route does not cross the thresholds of levels. Table — `bough-early/run-near/pops.txt`.

| el | Leaps in 3D | Flight, 800 px | Returns, 880 px |
|---|---:|---|---|
| And (S122) | 0 | frame 121, peak ×1,10, around ×1,16 | frame 880, peak ×1,32, around ×1,36 |
| B | 0 | frame 128, peak ×1,03, around ×1,20 | frame 873, peak ×1,12, around ×1,17 |

#### Price in the woods

`fir_set.py forest --hierarchy --label` collected two forests from 1 024 fir trees on the ground, corners and scales of `bough-x4/forest-1024`: `bough-stagger/forest-1024` with S122 (L1–L4 on the QQ 400 / 200 / 100 / 50 px,  49 px) imposter and `bough-early/forest-b-1024` with set B (400 / 200 / 100 / 81,6 px imposter with 80 px). `worlds/NEWWORLD/vobs.json` both of them are in the same forest ×4. Before SHA-256 was assembled, all 363 files on each forest on Ryzen matched local ones.

`cost.sh`  `tree-bough-lod/` launches `perf-trees.bench` in the environment PR 1653: Vulkan, 2560×1440, `JIVAT_GPU_PASSES=1 JIVAT_VSM_STATS=frames`. Three states go one run in one `gq quiet` window application in this order:

1. "Off. " - Forest B with `JIVAT_TREE_BOUGH_LOD=0`. It's L0–L4 with a B-threshold and an imposter with 80 pxNot the staff 50 and 49 px.
2. S122 —  S122 forest with flag.
3. B - Forest B with a flag.

 `f655038002a2` 's application waited for the 234 window and took 579,6 with the archiving code 0. Stand assembly – `c31fe246ccc0` application without window, 143 s. Build Commite `3157adafbdb5a5b9ab56407f95d637ad291fd7ac`, SHA-256 `7b9310788127a329e17479c0412cbe7a41aa0afbbd3c9f383be37646d113b8e6` Binary, One-in-three states. The raw data is in `/mnt/shared/gothic-ai/tree-bough-b-accept/runs/20261120T161501Z-off-s122-b/` and locally in `bough-early/cost/run/`: in `off/`, `s122/` and `b/` — `report.json`, `gpu.csv`, a in `trees/repeat-1/` — `frameprofile.csv`, `frameprofile.csv.gpu.csv`, `game.log` and frames of species.

In cells, the average per frame and Δ to "Off" in brackets. "Visibility and slice" and triangles are counted as in ["Time and geometry"](#time-and-geometry). Lines ×4 - from PR 1653: another build, its own version with standard thresholds, the average of two orders of magnitude. They are given as a guide, not as the fourth state of this measurement.

| Type | State | Staffing | Frame GPU, ms | `GBuffer`, ms | `VSM-rendering`, ms | Visibility and cut, MS | Triangles, thousands. |
|---|---|---:|---:|---:|---:|---:|---:|
| Inside the forest | Off. | 462 | 17,255 | 3,964 | 4,815 | 0,086 | 25 979,8 |
| Inside the forest | S122 | 227 | 35,124 (+17,869) | 20,361 (+16,397) | 5,376 (+0,561) | 1,321 (+1,235) | 42 005,8 (+16 026,0) |
| Inside the forest | **B** | 304 | **26,206 (+8,951)** | **11,207 (+7,244)** | **5,506 (+0,691)** | **1,313 (+1,227)** | **30 623,9 (+4 644,2)** |
| Inside the forest | ×4, PR 1653 | — | 33,393 (+16,103) | 19,039 (+15,111) | 4,950 (+0,135) | 1,290 (+1,176) | 39 563,4 (+13 590,8) |
|  30 m | Off. | 809 | 9,777 | 2,449 | 1,595 | 0,081 | 9 747,2 |
|  30 m | S122 | 318 | 25,096 (+15,319) | 16,474 (+14,025) | 1,653 (+0,058) | 1,298 (+1,217) | 22 547,3 (+12 800,1) |
|  30 m | **B** | 550 | **14,505 (+4,728)** | **6,002 (+3,553)** | **1,680 (+0,085)** | **1,361 (+1,279)** | **10 316,8 (+569,5)** |
|  30 m | ×4, PR 1653 | — | 24,190 (+14,472) | 15,574 (+13,206) | 1,644 (+0,073) | 1,298 (+1,232) | 21 068,7 (+11 170,1) |
| With 100 m | Off. | 866 | 9,027 | 1,850 | 1,395 | 0,066 | 6 771,5 |
| With 100 m | S122 | 306 | 26,071 (+17,044) | 17,096 (+15,246) | 1,485 (+0,090) | 1,231 (+1,165) | 23 292,0 (+16 520,4) |
| With 100 m | **B** | 634 | **12,570 (+3,543)** | **4,259 (+2,408)** | **1,629 (+0,233)** | **0,742 (+0,676)** | **7 834,9 (+1 063,3)** |
| With 100 m | ×4, PR 1653 | — | 22,313 (+13,386) | 13,603 (+11,902) | 1,505 (+0,128) | 1,306 (+1,251) | 18 526,3 (+11 352,7) |
|  300 m | Off. | 903 | 6,735 | 1,354 | 1,434 | 0,044 | 5 940,1 |
|  300 m | S122 | 545 | 14,644 (+7,909) | 7,093 (+5,740) | 1,927 (+0,494) | 0,693 (+0,649) | 17 778,1 (+11 838,0) |
|  300 m | **B** | 895 | **7,406 (+0,671)** | **1,391 (+0,038)** | **1,897 (+0,463)** | **0,107 (+0,063)** | **7 530,5 (+1 590,4)** |
|  300 m | ×4, PR 1653 | — | 11,940 (+4,940) | 4,601 (+3,071) | 1,924 (+0,526) | 0,618 (+0,566) | 13 270,2 (+6 415,2) |
| The hero's passage | Off. | 520 | 17,263 | 3,942 | 3,686 | 0,109 | 18 085,9 |
| The hero's passage | S122 | 296 | 30,262 (+12,999) | 15,532 (+11,590) | 4,376 (+0,689) | 1,260 (+1,151) | 28 947,9 (+10 862,0) |
| The hero's passage | **B** | 359 | **24,967 (+7,704)** | **10,443 (+6,500)** | **4,380 (+0,693)** | **1,175 (+1,066)** | **23 053,4 (+4 967,5)** |
| The hero's passage | ×4, PR 1653 | — | 29,908 (+12,716) | 15,931 (+11,985) | 3,657 (+0,027) | 1,273 (+1,153) | 27 069,5 (+9 147,8) |

All 7 994 frames of three states have a time measurement GPU. The addition of frame to B is 50 / 31 / 21 / 8 / 59 % S122 gain in five species. With 300 m, Forest B is drawn by imposters: 1 024 imposter 12 firs at the junction are also fed to 3D, the circuit feeds 7 092 of the needle triangle. Of the +0,671 ms frame there +0,463 ms falls on `VSM-rendering`, and triangles on all aisles more 1 590,4 thousand.

The counters of the scheme are average per frame without the first two counts of the view, the height is maximum. "Off," they're all equal 0.

| Type | State | Max, the height of the spruce, px | Nodes | Reference cards | Parental cards | Needle triangles | Active lanes | Pair versions | Triangles in stripes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | S122 | 2 359,745 | 3 848 771 | 3 382 408 | 896 155 | 20 085 060 | 62 953 | 242 879 | 1 544 222 |
| Inside the forest | **B** | 2 359,745 | 1 723 263 | 1 203 035 | 1 042 727 | 8 698 628 | 29 642 | 282 620 | 1 524 129 |
| Inside the forest | ×4, PR 1653 | 2 359,745 | 3 743 243 | 3 182 005 | 1 086 829 | 19 418 090 | 115 915 | 459 290 | 2 891 843 |
|  30 m | S122 | 506,963 | 3 202 995 | 2 651 933 | 1 059 541 | 16 481 095 | 65 894 | 254 775 | 1 622 053 |
|  30 m | **B** | 506,963 | 872 570 | 423 758 | 909 296 | 4 222 778 | 13 742 | 242 024 | 1 242 714 |
|  30 m | ×4, PR 1653 | 506,963 | 2 988 760 | 2 263 388 | 1 405 345 | 15 110 823 | 129 493 | 526 953 | 3 302 970 |
| With 100 m | S122 | 231,034 | 3 613 724 | 2 741 994 | 1 677 783 | 18 220 818 | 85 927 | 332 650 | 2 117 381 |
| With 100 m | **B** | 231,034 | 530 220 | 233 059 | 618 609 | 2 565 729 | 9 200 | 196 432 | 1 005 327 |
| With 100 m | ×4, PR 1653 | 231,034 | 2 781 443 | 1 715 248 | 2 081 761 | 13 589 156 | 87 681 | 485 264 | 2 799 244 |
|  300 m | S122 | 78,708 | 2 061 566 | 1 259 855 | 1 547 244 | 9 950 716 | 53 011 | 223 320 | 1 371 538 |
|  300 m | **B** | 78,708 | 1 432 | 70 | 3 378 | 7 092 | 38 | 446 | 2 136 |
|  300 m | ×4, PR 1653 | 78,708 | 1 169 880 | 557 307 | 1 231 679 | 5 638 438 | 21 034 | 370 073 | 1 897 009 |
| The hero's passage | S122 | 3 654,179 | 2 341 822 | 2 130 956 | 404 715 | 12 325 242 | 33 861 | 129 599 | 822 295 |
| The hero's passage | **B** | 3 653,141 | 1 262 447 | 914 405 | 690 936 | 6 393 640 | 24 998 | 184 190 | 1 020 722 |
| The hero's passage | ×4, PR 1653 | 3 654,333 | 2 473 667 | 2 246 094 | 440 504 | 13 047 969 | 76 346 | 291 249 | 1 868 379 |

Needles B measured - 8,699 / 4,223 / 2,566 / 0,007 million triangles from the inside  30, 100 and 300 m. [Forecast](#forecast-of-geometry-in-the-forest-2) gave 7,733 / 4,473 / 2,676 / 0,008: from the inside, measured higher by 12 %, from the other three cameras below on 6, 4 and 11 %. The upper limit of the L0–L4 model is 1,16 / 1,10 / 0,95 / 0,01 in forecast 1,03 / 1,17 / 0,99 / 0,01.  S122 has been above the forecast for 1–3 %.

 VSM overflows, candidate-loss frames, and reset pairs – 0 in each state.  VSM Journal, including warming up 17 195 of the "Off" frames 5 747 and S122 and 9 329. Peak demand - 381 073, 419 889 and 419 244 pairs at the limit 524 288.

**Heating the map.** Before the first state, the 90 test bench with played the same scenario, this is the least warming up of the mode `auto`.  `auto` on this stage goes to the ceiling of 300 with and would not fit into the window of 10 minutes. During the warming up, the map warmed up from 48 to 82 °C, and reached the limit of 87 °C by the end of the first measurement. Therefore, "Off" was at a higher frequency than the following states, and Δ was inflated. Right-hand pair of columns – estimate: frame time multiplied by frequency ratio SM. It is only true if the entire frame time is inversely proportional to the frequency.

| Type |  SM frequency: off. / S122 / B, MHz | Temperature, °C | Δ frame S122, ms: measurement / at the frequency "Off." | Δ frame B, ms: measurement / at the frequency "Off." |
|---|---:|---:|---:|---:|
| Inside the forest | 1 710 / 1 671 / 1 633 | 84,8 / 86,2 / 87,0 | +17,869 / +17,060 | +8,951 / +7,773 |
|  30 m | 1 689 / 1 654 / 1 637 | 86,1 / 87,0 / 87,0 | +15,319 / +14,790 | +4,728 / +4,277 |
| With 100 m | 1 667 / 1 659 / 1 603 | 86,6 / 86,9 / 87,4 | +17,044 / +16,927 | +3,543 / +3,062 |
|  300 m | 1 721 / 1 642 / 1 710 | 84,0 / 87,0 / 85,6 | +7,909 / +7,239 | +0,671 / +0,623 |
| The hero's passage | 1 623 / 1 612 / 1 615 | 87,1 / 87,1 / 87,4 | +12,999 / +12,782 | +7,704 / +7,576 |

### Cheap cut-out drawing

The task is to reduce the price of the included scheme B in the engine without changing the frame, set and thresholds. The goal is to add the GPU frame to the circuit turned off: no more than +4 ms from inside the forest and on the hero's aisle +1,5 ms with 30 ms, +1,2 ms with 100 ms, "visibility and slice" – no more than +0,5 ms.

Result: frame increase fell from 8,951 / 4,728 / 3,543 / 0,671 / 7,704 ms to 2,883 / 1,433 / 1,463 / 0,624 / 4,532 ms (from inside 30, 100, 300 m, hero pass). The target is performed from the inside and on the border with 30 m. With 100 m, on the hero's aisle and on the cut from the inside and with 30 m, it is not executed. [Remaining work](#remaining-work).

#### Reason: one run

Four states of one assembly with circuit enabled in Forest B are filmed with one quiet Ryzen application in two forms, inside and with 30 m. The test bench switches lived in the `3291a879d` commite and were removed from the work path by the next committ.

- `b` — previous feed: its own group of mesh shader on the node and bypassing the roots.
- `pack` — the nodes are assembled in whole groups, bypassing the array slices (both measures below).
- `depth` — `pack` and early depth of the cut cards by a separate passage before `GBuffer`.
- `hard` — `pack` without the second version in the stripes: a hard cut on the threshold.

The first attempt of the application did not give a single countdown: the shortened script requested a measurement before the first frame. It's a script error, a window of about 3 minutes wasted. After editing, the application is repeated once, run `20261120T193726Z-b-pack-depth-hard`, archive in `/mnt/shared/gothic-ai/tree-bough-draw/runs/`. Columns "Off" and "B" – from PR 1680, another application.

| Type | Mark, Ms | Off., PR 1680 | B, PR 1680 | `b` | `pack` | `depth` | `hard` |
|---|---|---:|---:|---:|---:|---:|---:|
| Inside | Frame GPU | 17,255 | 26,206 | 25,176 | 21,631 | 25,028 | 21,522 |
| Inside | `GBuffer` | 3,964 | 11,207 | 10,765 | 7,731 | 7,797 | 7,405 |
| Inside | `Bough-cut` | — | — | 1,106 | 0,703 | 0,831 | 0,561 |
| Inside | Early cut depth | — | — | — | — | 2,651 | — |
| Inside | Triangles, thousands. | 25 979,8 | 30 623,9 | 30 647,4 | 30 640,1 | 36 853,8 | 29 845,3 |
|  30 m | Frame GPU | 9,777 | 14,505 | 13,973 | 11,819 | 12,597 | 11,236 |
|  30 m | `GBuffer` | 2,449 | 6,002 | 5,832 | 4,043 | 3,482 | 3,605 |
|  30 m | `Bough-cut` | — | — | 1,231 | 0,531 | 0,612 | 0,432 |
|  30 m | Early cut depth | — | — | — | — | 1,550 | — |
|  30 m | Triangles, thousands. | 9 747,2 | 10 316,8 | 10 307,1 | 10 307,2 | 14 495,1 | 9 652,2 |

The counters of the circuits of `b`, `pack` and `depth` coincided.  VSM overflows, candidate losses and vapor resets – 0 in all states. Shares of `GBuffer` addition of `b` to "off" (+6,80 ms from inside, +3,38 ms from 30 ms):

| Hypothesis | Inside |  30 m | Solution |
|---|---|---|---|
| Grouping of nodes | `GBuffer` −3,03 ms, 45 % | −1,79 ms, 53 % | confirmed, measure 1 |
| Bypassing the cut | `Bough-cut` 1,11 → 0,70 ms | 1,23 → 0,53 ms | confirmed, measure 2 |
| Early crown depth | `GBuffer` +0,07 ms, depth passage +2,65 ms, frame +3,40 ms | `GBuffer` −0,56 ms, +1,55 ms pass, +0,78 ms | rejected |
| Second version in stripes | `GBuffer` −0,33 ms, cut −0,14 ms, frame −0,11 ms | −0,44 ms, −0,10 ms, −0,58 ms | it's small, and the stripes are a species; unmoved |
| The disclosure itself | remaining: +3,44 ms `GBuffer` per 7,90 million hard-cut triangles | +1,16 ms at 3,57 million | [what's left](#remaining-work) |

The passage of depth is almost like the `GBuffer` card itself: the price is set by geometry, not paint. Therefore, measures that remove only excessive paintwork will not give much.

#### Study

How to Cheaply Serve Many Small Alpha Cards:

- **Whole meslets.**  mesh shader launch price of the group does not depend on how many peaks it issued. Therefore, the geometry is cut in advance into close to the limit: the 64 vertex and the 126 triangles in the NVIDIA, 128 triangles in the cluster Nanite. We have the `PackedMesh` — 64 vertex and the 64 triangle a the node of the slice B is the 4–32 vertex and the 2–16 triangles, on average 7,0 and 5,1. The group at the node filled the smorglet on 10,9 %.
- **Early foliage depth.** A separate passage writes depth with an alpha test, a colored passage goes with an equality test and without `discard`. Wins when expensive paint and a large overlay. Geometry is then served twice. We have a cheap `GBuffer` coloring, and the freeze confirmed it.
- **The order from near to far.** Save only the coloring of closed counts, that is, no more than early depth: −0,56 ms with 30 m and nothing inside. The cut is written 64 threads through the atomic counter, sorting 0,5–1,7 million nodes per frame would cost more.
- **Cash cut between frames.** Species-dependent slice circuits (Hoppp's progressive mixes) rule the past slice instead of a complete bypass. For us, this is a cut list for each instance and its sealing on GPU. The winning ceiling is the `Bough-cut`, 0,5–0,7 ms. Contribution is not measured.

What engine paths do. Vulkan in the test environment and Metal on Mac report mesh shaders, the compact feed goes mesh-path: it changes the measure 1. The usual top path gives instances of classes on 6–48 indices, there are no empty groups in it, it has not changed. Early depth in the history of the crown with a cut misses, because the slice of the frame has not yet been selected.

#### Measures

1. **Whole groups of mesh paths.** Team class – `N` material and size: the greatest degree of two in which the `N` nodes are placed in the 64 node and the 64 triangle, but no more than 8. Eel B is the 8 nodes in the group for 8 500 nodes from 8 848, 4 for 333 and 2 for 15, medium filling of the chute — 84,3 %. The 16 limit of nodes would give 85,3 %, so it was not entered. The group reads `N` slice records in a row and lays out their vertices and triangles one after the other. The number of node vertices lies in the higher 6 bits of the first index record, the index itself remains 26 bit: the loader rejects the hierarchy with a larger range. A separate `tree_bough_expand.comp` stage supplements the last group of the team with empty entries and transfers the node counter to the group counter. The buffer capacity of the team is rounded to the whole group. Both formulas - group size and capacity - lie in the [`treeboughgroups.h`](../../../Jivat/common/graphics/treeboughgroups.h). [Test](../../../Jivat/tests/tree_bough_groups_test.h) he races this stage on seven teams with garbage in the tail: `ceil(узлы / N)` groups, tail zeroed, neighboring records whole. It also goes through all the nodes that the loader accepts (3–32 vertices, 1–16 triangles): the group does not go beyond the 64 vertices and the 64 triangle. The packing test is checked against the feeding of one node, including on groups in the 64 vertices: eight cards with a node on the 32 vertices and two nodes on each node 32. [Mesh-stage](../../../Jivat/shader/materials/tree_bough_mesh.glsl).
2. **Bypassing the array slices.** Previously, the group flow took roots through 64: the 36 roots ate, so 36 streams from 64 worked, and a long tier held the entire group. Now each thread bypasses an equal segment of the array of nodes in the order of direct circumvention. The state at the beginning of the segment - whether it is closed by the ancestor and which band is active - is restored by the chain of ancestors of the first node. The cut and weights are the same: the test compares the length of 1–7 nodes with one bypass of CPU on 655 counts. [Rule](../../../Jivat/shader/materials/tree_bough_cut.glsl).
3. **Mark `Bough-cut`.** The opening of the cut got its mark GPU. It used to be labeled as a history recheck, `HiZ-history-retest`. The "Visibility and Slice" in `cost_tables.py` now includes it.

Rejected early crown depth (frame more expensive on 0,78–3,40)ms, order from near to far and cut cache (causes higher). The second version in the stripes, thresholds and set did not touch.

The standard paths have not changed: from 633 modules SPIR-V, the `main` 627 builds are by byte the same 6 differs – four mesh variants of `main_bough_g*`, `tree_bough_expand.comp` and test cards `tree_bough_cut_test.comp`. No new or missing modules. There are no test bench switches in the working path, there is no separate rollback switch: rollback - off flag.

#### It was |

One quiet Ryzen bid, run `20261120T202439Z-off-b`: "Off" with 90 warming up with, then B, one run each.  PR 1680 conditions: forest `bough-early/forest-b-1024`, Vulkan, 2560×1440. Build Commite `bcdf1ac6b95238f4c0dc8d44c270858caac9c119`, Work Tree Clean, SHA-256 Binary `056a8fea2895350af8c09b2e579696329be8e3d23db711639d7d4515352b188a`. Raw data is in `/mnt/shared/gothic-ai/tree-bough-draw/runs/20261120T202439Z-off-b/`. "Was" is lines B and "Off" from ["Price in the woods"](#price-in-the-woods). In brackets Δ to "Off" of his run.

| Type | State | Frame GPU, ms | `GBuffer`, ms | `VSM-rendering`, ms | Visibility and cut, MS | Triangles, thousands. |
|---|---|---:|---:|---:|---:|---:|
| Inside the forest | Off, it was | 17,255 → 19,460 | 3,964 → 4,165 | 4,815 → 5,210 | 0,086 → 0,108 | 25 979,8 → 25 978,6 |
| Inside the forest | B was | 26,206 (+8,951) | 11,207 (+7,244) | 5,506 (+0,691) | 1,313 (+1,227) | 30 623,9 (+4 644,2) |
| Inside the forest | **B, it's** | **22,343 (+2,883)** | **8,102 (+3,937)** | **5,585 (+0,375)** | **0,732 (+0,624)** | **30 639,1 (+4 660,5)** |
|  30 m | Off, it was | 9,777 → 10,734 | 2,449 → 2,554 | 1,595 → 1,682 | 0,081 → 0,079 | 9 747,2 → 9 746,6 |
|  30 m | B was | 14,505 (+4,728) | 6,002 (+3,553) | 1,680 (+0,085) | 1,361 (+1,279) | 10 316,8 (+569,5) |
|  30 m | **B, it's** | **12,166 (+1,433)** | **4,136 (+1,582)** | **1,732 (+0,050)** | **0,753 (+0,674)** | **10 314,1 (+567,5)** |
| With 100 m | Off, it was | 9,027 → 9,444 | 1,850 → 1,896 | 1,395 → 1,450 | 0,066 → 0,090 | 6 771,5 → 6 770,3 |
| With 100 m | B was | 12,570 (+3,543) | 4,259 (+2,408) | 1,629 (+0,233) | 0,742 (+0,676) | 7 834,9 (+1 063,3) |
| With 100 m | **B, it's** | **10,907 (+1,463)** | **3,029 (+1,133)** | **1,648 (+0,198)** | **0,547 (+0,457)** | **7 846,4 (+1 076,1)** |
|  300 m | Off, it was | 6,735 → 6,745 | 1,354 → 1,358 | 1,434 → 1,440 | 0,044 → 0,044 | 5 940,1 → 5 948,5 |
|  300 m | B was | 7,406 (+0,671) | 1,391 (+0,038) | 1,897 (+0,463) | 0,107 (+0,063) | 7 530,5 (+1 590,4) |
|  300 m | **B, it's** | **7,369 (+0,624)** | **1,382 (+0,024)** | **1,885 (+0,445)** | **0,114 (+0,070)** | **7 525,0 (+1 576,5)** |
| The hero's passage | Off, it was | 17,263 → 17,413 | 3,942 → 3,962 | 3,686 → 3,714 | 0,109 → 0,111 | 18 085,9 → 18 114,2 |
| The hero's passage | B was | 24,967 (+7,704) | 10,443 (+6,500) | 4,380 (+0,693) | 1,175 (+1,066) | 23 053,4 (+4 967,5) |
| The hero's passage | **B, it's** | **21,946 (+4,532)** | **8,219 (+4,258)** | **4,407 (+0,693)** | **0,605 (+0,494)** | **23 006,1 (+4 892,0)** |

Features in the form: "Off" - 410 / 741 / 837 / 916 / 515, B — 357 / 654 / 729 / 903 / 409. The frame B itself fell in price on 3,863 / 2,339 / 1,663 / 0,037 / 3,022 ms `GBuffer` - on 3,106 / 1,866 / 1,230 / 0,009 / 2,223 ms. Tag `Bough-cut` — 0,688 / 0,708 / 0,497 / 0,064 / 0,552 ms. With 30 m she was in the run of the cause was 0,531 ms on the same bypass code: the spread of single runs of this mark - up to 0,18 ms.

The counters of circuit B are the same as in PR 1680: inside, with 30, 100 and 300 m are converging to 8 cards and 36 triangles per frame the hero's path differs by 0,03 % (the hero's path is not determined before the frame).

| Type | Max, the height of the spruce, px | Nodes | Reference cards | Parental cards | Needle triangles | Active lanes | Pair versions | Triangles in stripes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Inside the forest | 2 359,745 | 1 723 270 | 1 203 039 | 1 042 735 | 8 698 664 | 29 642 | 282 621 | 1 524 135 |
|  30 m | 506,963 | 872 567 | 423 757 | 909 292 | 4 222 761 | 13 742 | 242 024 | 1 242 710 |
| With 100 m | 231,034 | 530 219 | 233 059 | 618 608 | 2 565 726 | 9 200 | 196 431 | 1 005 326 |
|  300 m | 78,708 | 1 432 | 70 | 3 378 | 7 092 | 38 | 446 | 2 136 |
| The hero's passage | 3 652,596 | 1 262 835 | 914 600 | 691 331 | 6 395 550 | 24 999 | 184 293 | 1 021 225 |

Overflows VSM, frames with the loss of candidates and dropped pairs - by 0.  VSM: 18 222 of the off "frame" and 10 475 of B peak demand - 375 433 and 421 776 pairs at limit 524 288.

**" Off PR 1680.** In the last two forms, "Off" coincided with PR 1680: +0,010 and +0,150 ms. The first three are more expensive on 2,205 / 0,957 / 0,417 ms. The code of the circuit turned off is the same: the SPIR-V standard modules coincide by byte. The state of the map differs. Warming started with 65 °C, not with 48 °C, "and" Off was a low-frequency version of B:

| Type |  SM frequency, MHz: off. PR 1680 / B PR 1680 /Off/B | Temperature, °C |
|---|---:|---:|
| Inside the forest | 1 710 / 1 633 / 1 613 / 1 605 | 84,8 / 87,0 / 87,2 / 87,0 |
|  30 m | 1 689 / 1 637 / 1 603 / 1 596 | 86,1 / 87,0 / 87,5 / 87,9 |
| With 100 m | 1 667 / 1 603 / 1 609 / 1 594 | 86,6 / 87,4 / 87,1 / 87,6 |
|  300 m | 1 721 / 1 710 / 1 712 / 1 710 | 84,0 / 85,6 / 85,0 / 86,0 |
| The hero's passage | 1 623 / 1 615 / 1 610 / 1 597 | 87,1 / 87,4 / 87,3 / 87,4 |

The frequency ratio explains about 1,0 / 0,5 / 0,3 ms from three discrepancies. The residue from the inside, around 1,2 ms, does not explain: the "off" of this run is more expensive and the marks are not associated with spruces (`Irradiance` +0,18 ms, `Sky`, `Fog-epipolar`). The budget did not allow for a repeat of the state. Therefore, Δ is read from the inside by a fork: +2,883 ms to "off" of its run and +3,96 ms to "off" PR 1680, converted to frequency B. The same plug with 30 m - +1,43…+1,81 ms  100 m - +1,46…+1,47 ms, on the pass of the hero - +4,40…+4,53 ms.

#### clip

`fir-bough-near.bench` on the `bough-early/content` set is filmed by one `38b35e8ba07b` window application: waiting for the 186 window c, 72 request c, game 70 s, code 0. Build - `98668a746c30` without window, 275 s Archives — `/mnt/shared/gothic-ai/tree-bough-draw/run-near-20261120T205157Z/`.

- `bough-early/run-near-draw/fir-bough-near.mp4` — 1 920 × 1 080, 30 frame/s, 924 frame, 30,8 s, 95 475 233 B.
- `bough-early/run-near-draw/fir-bough-near-25mb.mp4` — the same duration and number of personnel H.264 in two passes at 6 000 kbit/s 23 120 298 B.
- `bough-early/run-near-draw/fir-bough-near.csv` —  GPU counters on 2 frame later, heights matched path to 0,001 px.
- `bough-early/run-near-draw/pops.txt` — leap-step.

All eight of the circuit counters matched the `run-near/` clip on each of the 924 frames. The average brightness difference between clips on the same frame is 0,68 from 255 (highest 0,96, frame 90). That's less than between adjacent footage of one clip: 0,91.  230 and 431 footage of two clips next to the eye are the same.

Measure `fir_bough_pops.py --name fir-bough-near`: B jumps in 3D — 0. At control A, she marked the frame 431: ×1,67, +0,189 gray at 537,6 px. This is not a change of circuit. A at this height there are no thresholds, the counters are the same as in the previous clip. The 431 frame is the last before the camera stops, and the difference in the clip pulses with the period 4 frame together with P-frames of the encoder (418, 422, 426, 430 in both videos). Previous peaks of the same series in A - ×1,61 and ×1,63 on 423 frames and 427. In the previous clip, the same series gave ×1,44 in B on the frame 431 and ×1,30 in A, under the threshold of measure 1,5.

| el | Leaps in 3D | Flight, 800 px | Returns, 880 px |
|---|---:|---|---|
| And (S122) | 1:  431 frame, encoder noise (see above) | frame 121, peak ×1,19, around ×1,26 | frame 880, peak ×1,22, around ×1,32 |
| B | 0 | frame 128, peak ×1,01, around ×1,18 | frame 873, peak ×1,15, around ×1,29 |

#### Remaining work

| Goal | Measurement | Outcome |
|---|---|---|
| Inside frame ≤ +4 ms | +2,88 (fork +3,96) | accomplished |
| Frame with 30 m ≤ +1,5 ms | +1,43 (fork +1,81) | at the border, one run is not confirmed |
| Frame with 100 m ≤ +1,2 ms | +1,46 | not executed, +0,26 ms |
| The frame on the pass of the hero ≤ +4 ms | +4,53 (plug +4,40) | not executed, +0,4–0,5 ms |
| Visibility and cut ≤ +0,5 ms | +0,624 / +0,674 / +0,457 / +0,070 / +0,494 | not made from the inside and with 30 m |

The residue is `GBuffer`: +3,94 / +1,58 / +1,13 / +4,26 ms from the inside with 30 and 100 m and on the pass. The triangle of needles is 0,45 / 0,37 / 0,44 / 0,67 NS instead of 0,83 / 0,84 / 0,94 / 1,02 NS before editing. It is made up of two parts that this measurement does not separate.

- **Volume of geometry.** The cut provides 8,70 / 4,22 / 2,57 million needle triangles across all aisles, they are more per 4,66 / 0,57 / 1,08 million than the average L0–L4. This volume is set by thresholds and stripes of set, that is, the type of.
- **The price of a slice triangle is higher than the usual.** The normal path draws instead of a cut of 4,04 / 3,66 / 1,49 million triangles. At its tilt 0,39–0,62 n cut out about 0,7 ns per triangle, 1,1–1,8 times more expensive. Candidates for the cause: the cut does not cut off the nodes separately (the usual path removes closed and out-of-frame obstacles from the inside of the forest is up to half the needles,)the top of the mesh-stage crosses the recordings of the group, with 30 m there is an excess coloring (up to 0,56 ms as of today `depth`).

Bypass of the cut costs 0,5–0,7 ms: each visible crown it passes an array of 8 848 nodes, up to 9,06 million nodes per frame at 0,5–1,7 million selected. The roots are still in the asset record (4 B on the root,)the shader doesn't read them anymore.

There are further measures without changing the type and format, but none has been measured, and the budget for runs has been exhausted. Screening of nodes of the slice on the frame and the depth pyramid and the top of the mesh-stage without combing records is marked in `GBuffer`, the cache of the slice between frames is in the `Bough-cut`. They need their own run of causes with switches. Without it, the remainder with 100 m (+0,26 ms) and on the aisle (+0,5 ms) is closed only by the thresholds of the set.

### The ladder of the shadows of the near fir

On the close span of PR 1699, the two fir trees changed the silhouette of the shadow on the ground while the height passed the strip around 800 px. Within a few seconds, the full crown gave way L3. In the new scale, the total crown goes to L1 for 800 px, then in L2 for 400 px and L4 for Q 240 px. On the 21 measurement from November, the sun and the lamps used the same scale. On departure and return, the weight depends only on the height, the width of the band is from 46/49 to 56/49 threshold. For 800 px, it is 751–914 px,  400 px — 376–457 px, for example 240 px — 225–274 px. The scale works with the hierarchy when switched on `JIVAT_TREE_BOUGH_LOD=1`.

**Shadow difference.**  `scripts/content/fir_shadow_ladder.py` script projects GLB spruce A and a needle mask across the sun's rays. The sun is at an angle of 57°, the tree is turned around the vertical on 0°, 90°, 180° and 270°. After the 3×3 filter, the sum of the absolute differences is divided by the sum of the maximums of the two shadows by pixels. In the table, the average proportion of the changed shadow, in brackets a maximum of four turns.

| Pair of models | 800 px | 400 px |
|---|---:|---:|
| Complete → L1 | 7,6 % (8,4 %) | 6,8 % (7,6 %) |
| L1 → L2 | 14,2 % (15,7 %) | 12,9 % (14,4 %) |
| L2 → L3 | 26,3 % (28,4 %) | 24,8 % (26,9 %) |
|  L3, the former scale | 22,3 % (23,6 %) | 21,2 % (22,5 %) |

 L3 has wide cards. On 400 px, their shadow is 23,7 % larger in area than that of L2,  L3 → L4 is reduced by a 7,1 %. So the scale skips L3. The largest transition L2 → L4 is made to target 300 px. The shadow of the living cut of each paw would require that the cut be fed into the VSM. The ladder uses the existing GLB and shaders.

When loading spruce levels with a hierarchy, the engine arranges the parts connected by triangles according to the position of their centers. In the L1 packaging model, the median diameter of the meshlet decreased from 15,5 to 2,7 m, L2 from 16,3 to 3,8 m. Full GLB is not repackaged. The Vulkan test tested the choice of step and weight at 698 heights, masks on 4 096 cells and the safety of geometry and UV during reordering. Total 51 451 check.  Metal assembly passed. A separate assembly of `287340784` base shaders and staircase versions yielded the same names and bytes for 637 Jivat and 13 modules Tempest.

**Passage.** Camera moves from 9 to 70 m and returns.  Ryzen recorded 3 372 frame at 30 frame / s, 112,4 s All three spruces went from a height above 1 000 px to a height below 214 px and back again. The files are in `~/.local/share/gothic-ai/remaster/trees-fir/bough-early/run-shadow/route-1000/`. Original: `fir-bough-shadow.mp4`, copy of H.264 — `fir-bough-shadow-25mb.mp4` (23 400 099 byte). Both records have the same 1920×1080 resolution, duration and number of frames. Higher HR - `fir-bough-shadow.csv`, result of measure — `pops.txt`. Archive of the initial run — `/mnt/shared/gothic-ai/tree-shadow-near/route-1000-20261121T104835Z/`.

| el | Nearer to farer to nearer to nearer height, px | 800 px, departure/return | 400 px, departure/return | 240 px, departure/return |
|---|---:|---:|---:|---:|
| And, S122 | 1 015 → 210 → 1 015 | 407 / 2967 | 1113 / 2261 | 1545 / 1828 |
| B, S122B600G0 | 1 659 → 213 → 1 659 | 606 / 2769 | 1155 / 2219 | 1561 / 1813 |
| V, S122B700G0 | 1 006 → 209 → 1 006 | 397 / 2977 | 1109 / 2265 | 1543 / 1831 |

Numbering from scratch. The average spruce watch the transition through 800 px to 20,2 and 92,3 s On the sequence of frames spruce A in the 800 px band, the outline of the shadow on the ground holds the shape.  240 px has a small portion of the shadows gradually filled up. `fir_bough_pops.py` I found no one-frame jump on any of the 18 intersections. Throughout the clip, the measure marked nine peaks on three spruces. One fell on the 240 px band in B, for 28 frames to its center (frame 1533, height 248,8 px, ×1,52). Smoothness of transition is assessed by clip.

**Price in the forest B.** One full run of 1 024 fir on Ryzen, RTX 3080, Vulkan, 2560×1440. Taken the average time of five types from one run to the version. Control B is taken from [PR 1699](https://github.com/kaifaty/GothicAI/pull/1699). Δ is calculated to round.

| Type |  GPU frame in PR 1699, MS | With the stairs, Ms | Δ frame, ms | VSM-rendering in PR 1699, ms | With the stairs, Ms | Δ shadows, ms |
|---|---:|---:|---:|---:|---:|---:|
| Inside the forest | 22,343 | 22,068 | −0,274 | 5,585 | 6,691 | +1,106 |
|  30 m | 12,166 | 11,508 | −0,659 | 1,732 | 1,848 | +0,116 |
| With 100 m | 10,907 | 10,527 | −0,379 | 1,648 | 1,663 | +0,015 |
|  300 m | 7,369 | 7,122 | −0,247 | 1,885 | 1,945 | +0,060 |
| The hero's passage | 21,946 | 22,478 | +0,532 | 4,407 | 5,438 | +1,031 |

Inside the forest, the shadows rose in price at 1,106 ms, on the hero’s passage – at 1,031 ms. On three appearances, the increase was 0,015–0,116 ms. The entire frame on the aisle went up in price at 0,532 ms. On four standing views, the entire frame time is lower at 0,247–0,659 ms.  SM frequency in the first three types in this run above the control at 52–69 MHz. One run per version cannot be separated from its contribution to the change in frame time.

| Version | Journal footage VSM | Peak demand, steam | Overflowing footage | Candidate losses | Steam dropped |
|---|---:|---:|---:|---:|---:|
| PR 1699 | 10 475 | 421 776 | 0 | 0 | 0 |
| With the stairs | 16 351 | 515 218 | 0 | 0 | 0 |

Peak rises on pair's 93 442  (+22,2 %). The stock to the limit 524 288 was 9 070 pairs. In five types obtained 362 / 692 / 755 / 908 / 399 frames with a timer GPU. Measurement committee — `3f5cd021e`. After warming up 90, the game window remained on top of other windows Xwayland. Resets and warnings of the report - zero. Local tables and journals are located in `~/.local/share/gothic-ai/remaster/trees-fir/bough-early/cost/run-shadow-complete/`, archive — `/mnt/shared/gothic-ai/tree-shadow-near/runs/20261121T105134Z-b/`.

#### A whole shadow on m7 and m8

From 22 November, each of the two coarse stages of solar VSM can take one L4 spruce with a hierarchy. The condition applies to the entire stage map, including fog pages and spare pages for water and transparent surfaces. When creating an instance, each material receives the same diagonal ratio of the common box of all GLB doorstep L4. Each face of the box is pushed back to the maximum displacement from the wind among the materials of the mix according to their author's parameters. When selecting m7/m8, the shader takes into account the upper estimate of the scale of the instance. The scale diagonal limits the size of the projection in any direction of the sun. If it takes up no more virtual texels than the `px` threshold of the fourth GLB, the entire instance is already in the resolution for which the given one is given L4. With a projection width of 20,48 m and 4096 texels in m0 step equals 64 cm on m7 and 128 cm on m8. For L4 with 50 px threshold, the diagonal limits are 32 and 64 m, respectively.

A suitable range of meslets passes the standard screening by spheres and is drawn by the team of the latest GLB for the shadow of the imposter, with material and wind spruce. In the transition lane, the second party misses the entire recording. For a larger tree, both sides of the normal strip work on this step.  `shadow levels full` mode is in effect L0. Lamps, cascades and other mips use the usual choice of shadows.

For Forest B, five GLB `OWN_TREE_FIR_A_4`, two materials and 1 024 firs from the `forest-b-1024/worlds/NEWWORLD/vobs.json`. At a single scale, the bark reserve is equal to 229,71 cm, needles - 232,52 cm. With a stock of needles, the diagonal is equal to 32,361 m. At the threshold 81,63 px both groups m7 scale 1,61445 and m8 up to 3,22891. The previous boundary of the cortex on m7 was 1,61922. There's a scale in the forest 0,8–1,2. Even the largest spruce has 20,96 of texel up to the threshold of m7 and 51,29 up to the threshold m8.

Both recorded routes use the same geometry at scale 1. In the daytime, S122, B600G0 and B700G0 with 50, 81,63 and 102,04 px, in the evening – the first two spruces. The projection of the sun gives 50,56 texel to m7 and 25,28 to m8 for all three of the. In S122 on m7, even the previous cortex box exceeded the threshold for 0,41 texel, the total exceeds it by one 0,56. On m8 pass all three spruces, on m7 - B and B. In the forest and on both routes, the choice of GLB is the same as the `e97b70aab`. This is the calculation of the inputs of recorded runs.

In `JIVAT_VSM_STATS=frames`, the `vsm geometry ... source=m7` and `source=m8` strings refer the selected L4 to `coarse` (pairs/input triangles). This class also takes into account the rough GLB of the usual stairs. The change is seen in comparison with the `visual`, `coarse` and the sum of the two on each mepe. Windows-free `gothic-material-texture-test` without arguments calls `vsmRecords` and checks the numbers of mellets and commands. In nine variants for six page entries, GPU requested and submitted 162 pairs without overflow.  L4 has both of its mellets on one m7 page, and only the first on the next. In the case of two materials at scale 2,43 the bark and needles both retain a strip on m7 both serve L4 on m8. Demand baskets, material and masks of issued parties are checked.

**The price of the first simplification in five types.** Les B, 1 024 spruce, RTX 3080, Vulkan, 2560×1440. Control - the previous ladder of this branch (`3f5cd021e`), a new choice — `e97b70aab`. One run per version, with 90 warming up with.  SHA-256 matched all 363 files in the forest. The table shows averages for frames with a timer GPU. Differences counted to rounding.

| Type | Frame GPU before → after, MS | Δ frame, ms | VSM-rendering before, after, ms | Δ VSM, ms | Couples on m7 + m8 per frame, before → |
|---|---:|---:|---:|---:|---:|
| Inside the forest | 22,068 → 21,754 | −0,314 | 6,691 → 5,658 | −1,033 | 143 779 → 39 410 |
|  30 m | 11,508 → 11,566 | +0,059 | 1,848 → 1,760 | −0,087 | 31 853 → 25 697 |
| With 100 m | 10,527 → 10,597 | +0,070 | 1,663 → 1,628 | −0,036 | 34 444 → 32 487 |
|  300 m | 7,122 → 7,389 | +0,268 | 1,945 → 1,948 | +0,003 | 62 563 → 62 499 |
| The hero's passage | 22,478 → 22,133 | −0,345 | 5,438 → 4,720 | −0,718 | 79 319 → 18 343 |

Inside the forest drawing VSM cheapened 15,4 %, on the pass of the hero - on 13,2 %.  m7 and m8 were fed an average of 7,21 million input triangles per frame, and 2,02 million was obtained from inside the forest. On the pass of the hero - 3,93 and 0,89 million. With 300 m, the number of pairs at these levels decreased by only 0,1 %, the VSM time changed to +0,003 ms, and the whole frame time increased by 0,268 ms. The average SM frequency in the second run is higher at 9–41 MHz depending on the species. One run per version limits accuracy of comparison of small time differences.

Peak demand for pairs of medlet-page, taking into account warming, fell from 515 218 to 411 986 at the limit 524 288. Stock up from 9 070 to 112 302 pairs.  16 530 frames in new magazine - zero overflows, lost candidates and dropped pairs. Number of frames with GPU timer by type — 367 / 688 / 750 / 868 / 405. Warnings and restarts of the test bench - zero. Five types and frame counts are saved in `~/.local/share/gothic-ai/remaster/trees-fir/bough-early/cost/coarse-sun-20261122T113352Z/`, the initial run-in `/mnt/shared/gothic-ai/tree-shadow-near/runs/20261122T121011Z-b/`.

**The price of the final shader.**  `916656950` assembly uses total wind supply for all spruce. One additional run of five species is performed on the same Ryzen and RTX 3080,  Vulkan at 2560×1440, after 90 with warming up. SHA-256 all 363 files of Forest B matched both previous runs. The table shows the average GPU times and the difference between the `3f5cd021e` ladder and the first simplification `e97b70aab`. Differences counted to rounding.

| Type | Frame GPU, ms | Δ to the staircase, ms | Δ to the first simplification, ms | VSM-rendering, ms | Δ shadows to the stairs, ms | Δ shadows to the first simplification, ms |
|---|---:|---:|---:|---:|---:|---:|
| Inside the forest | 21,594 | −0,474 | −0,161 | 5,684 | −1,007 | +0,026 |
|  30 m | 11,527 | +0,019 | −0,039 | 1,764 | −0,084 | +0,004 |
| With 100 m | 10,544 | +0,016 | −0,054 | 1,623 | −0,041 | −0,005 |
|  300 m | 7,394 | +0,272 | +0,004 | 1,942 | −0,003 | −0,006 |
| The hero's passage | 21,894 | −0,584 | −0,239 | 4,699 | −0,739 | −0,021 |

Relative to the stairs, the drawing of shadows accelerated from the inside of the forest by 15,1 %, on the passage of the hero - by 13,6 %. The entire frame in these views accelerated at 0,474 and 0,584 ms, respectively.  m7 and m8 pairs per frame the forest has decreased from 143 779 to 39 425, on the hero's pass - with 79 319 to 18 398. With 300 m, the shadow time changed to −0,003 ms, and the entire frame took up 0,272 ms more. Between the first simplification and the final, the time difference between the shadows on the five species ranges from −0,021 to +0,026 ms. Each version has one run, SM frequency in the final is above control on 17–47 MHz.

With warming up, demand peak fell from 515 218 to 410 170 pairs at the limit 524 288. The stock was 114 118 pairs.  16 804 magazine frames - zero overflows, lost candidates and dropped pairs. Five types of 369 / 691 / 753 / 882 / 410 frames with GPU timer. The run passed without warning and restarts. Summary, journals and comparisons are in `~/.local/share/gothic-ai/remaster/trees-fir/bough-early/cost/coarse-sun-final-20261122T130222Z/`archive Ryzen - `/mnt/shared/gothic-ai/tree-shadow-near/runs/20261122T130224Z-b/`.

**Clip and still frame.** Both spans are recorded on Ryzen with `e97b70aab` assembly in 1920×1080 at 30 frame/s. The daily route lasts 112,4 s (3 372 frame). Checking the frame difference did not notice jumps on the 18 intersections of 800, 400 and 240 px at three oils. On the rest of the route, she noted six local peaks. Evening route in 19:00 lasts 30,8 s (924 frame). Two firs in the frame checked all four intersections 800 px, no jumps on them. Heights derived from camera events and time-lapse log.  GPU profiler in build for clip was turned off. The same calculation on the previous day clip matched his table on all 3 372 frames.

After the evening flyby, the camera and game tick are recorded. In the near-point shots with a new choice of shadows and with `shadow levels full`. In the frame with optimization, the magazine counted 1 017 pair meslet-page  52 197 input triangles were eaten on m7 and m8 together. Full Shadow: 5 292 pair and 271 002 triangle. Decoded frames differ in seven pixels from 2 073 600, per unit of one channel RGB. This comparison refers to one angle at low sun.

Copies to view - `fir-bough-shadow-view.mp4` and `fir-bough-near-view.mp4`. They lie together with the originals, the script, frame-by-frame tables and both PNG in `~/.local/share/gothic-ai/remaster/trees-fir/bough-early/run-shadow/coarse-sun-20261122T113352Z/`. Original image archive — `/mnt/shared/gothic-ai/tree-shadow-near/coarse-sun-clip-20261122T113352Z/`.

### Limitations

- Imposter B and B printed under 49 px: at the upper edge of the junction of 0,85 and 0,68 Texel per pixel. Atlas larger requires editing the loader and shader of the imposter.
- A flyby of three firs doesn't come any closer 634 px. Mergings of 1 y B tier from 905 to 540 px shows [near-arrival](#close-arrival-clip). It is cut off by the right edge of the frame and not included in the table.
- Forecast in the forest - a model without barriers with calibration by ×4. It doesn't have the price of imposters on the screen and wood.
- Price in the forest - one run per state, without reverse order. The order and heating of the estimation card overstates Δ by 0,05–1,2 ms (frequency table above). "Off" of this measurement is the thresholds B, not the regular ones.
- The price after [cheap-drawing](#cheap-cut-out-drawing) is also one run. "Off" of that measurement in the first three types is more expensive than in PR 1680, at 0,4–2,2 ms, so Δ is given by fork. The reasons for the run were removed only from the inside and with 30 m.
- A measure of the jumps on the `run-near-draw/` clip tagged one frame of control A at the camera stop. Analysis in ["clipe"](#clip-4): it is the pulse of difference on the P frames of the encoder, not a change of circuit.

### How to reproduce

Printing – one `gq batch` application for Ryzen without window, 12 threads, 9 printing processes. Both sets and S122 measures validated 7 min 37 waiting.

```sh
BASE=~/.local/share/gothic-ai/remaster/trees-fir
S="$BASE/lod-designed/fir-probe-4"
T="$S/meshes/trees_fir/OWN_TREE_FIR_A_4"
A="$S/materials/trees_fir"
for spec in "B600 600 80" "B700 700 100"; do
  set -- $spec
  OPENBLAS_NUM_THREADS=1 UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow \
    python scripts/content/mesh3d/blender/tree_hierarchy_probe.py "$T.glb" \
    --levels "$T"_L1.glb "$T"_L2.glb "$T"_L3.glb "$T"_L4.glb \
    --atlas "$A/boughs-albedo.dds" --normal "$A/boughs-normal.dds" --bark "$A/bark-albedo.dds" \
    --bough "$BASE/hierarchy" --stagger 1.2222222222222223 --stagger-px 800 "$2" --stagger-gap 0 \
    --impostor-px "$3" --out "$BASE/bough-early/print/S122$1G0/bake" --sheets "$BASE/bough-early/print/S122$1G0/sheets" --jobs 9
done
UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow --with scipy python scripts/content/fir_set.py \
  bough bough-early/content --control "$S" --impostor-from "$BASE/tree-impostor" --labels S122 S122B600G0 S122B700G0 \
  --hierarchy "$BASE/bough-stagger/S122/bake" "$BASE/bough-early/print/S122B600G0/bake" "$BASE/bough-early/print/S122B700G0/bake" \
  --impostor-px 49 80 100
V="OWN_TREE_FIR_A_BOUGH_S122 OWN_TREE_FIR_A_BOUGH_S122B600G0 OWN_TREE_FIR_A_BOUGH_S122B700G0"
python3 scripts/content/fir_bough_frames.py "$BASE/bough-early/content" "$BASE/bough-early/run" \
  "$BASE/bough-early/run/fir-bough-lod.csv" --visuals $V
UV_OFFLINE=1 uv run --offline --no-project --with numpy python scripts/content/fir_bough_pops.py \
  "$BASE/bough-early/content" "$BASE/bough-early/run" "$BASE/bough-early/run/fir-bough-lod.csv" --visuals $V
C="$BASE/bough-early/content/meshes/trees_fir"
python3 scripts/content/fir_bough_forest.py "$BASE/bough-x4/forest-1024" "$BASE/bough-relax/forest-forecast.json" \
  "$BASE/bough-x4/content/meshes/trees_fir/bough-x4/OWN_TREE_FIR_A_BOUGH_X4_H.json" \
  "$C/bough-s122/OWN_TREE_FIR_A_BOUGH_S122_H.json" "$C/bough-s122b600g0/OWN_TREE_FIR_A_BOUGH_S122B600G0_H.json" \
  "$C/bough-s122b700g0/OWN_TREE_FIR_A_BOUGH_S122B700G0_H.json" --impostor-px 49 49 80 100
```

The flyby is taken by the command from the `scripts/bench/fir-bough-lod.bench` header with `BASE=$BASE/bough-early` and `RYZEN_WORKTREE=tree-bough-early`.

Near-flight shot by team from headline `scripts/bench/fir-bough-near.bench`. Table of personnel, measure of horse racing, forests and price:

```sh
N="$BASE/bough-early/run-near"
V="OWN_TREE_FIR_A_BOUGH_S122 OWN_TREE_FIR_A_BOUGH_S122B600G0"
python3 scripts/content/fir_bough_frames.py "$BASE/bough-early/content" "$N" "$N/fir-bough-near.csv" \
  --name fir-bough-near --visuals $V
UV_OFFLINE=1 uv run --offline --no-project --with numpy python scripts/content/fir_bough_pops.py \
  "$BASE/bough-early/content" "$N" "$N/fir-bough-near.csv" --name fir-bough-near --visuals $V
ffmpeg -y -i "$N/fir-bough-near.mp4" -c:v libx264 -preset slow -b:v 6000k -pass 1 -an -f null /dev/null
ffmpeg -i "$N/fir-bough-near.mp4" -c:v libx264 -preset slow -b:v 6000k -pass 2 -an "$N/fir-bough-near-25mb.mp4"
for spec in "bough-stagger/forest-1024 bough-stagger S122" "bough-early/forest-b-1024 bough-early S122B600G0"; do
  set -- $spec
  UV_OFFLINE=1 uv run --offline --no-project --with numpy --with pillow --with scipy python scripts/content/fir_set.py \
    forest "$1" --from "$BASE/bough-x4/forest-1024" --hierarchy "$BASE/$2/content" --label "$3"
done
reports/engine/2026-11-16-modern-trees/tree-bough-lod/cost.sh "$BASE/bough-early/cost/run"
```

`cost.sh` unloads both forests, compares SHA-256, assembles a test bench and puts one window application. Tables print `cost_tables.py` from the same folder.

The price after a cheap rendering is the same application with two states and its folder for the Ryzen. Condition is "name|forest|flag|second of warming up,"the first serves as the base of the tables:

```sh
COST_TASK=tree-bough-draw COST_MAX=8m COST_STATES='off|b|0|90 b|b|1|0' \
  reports/engine/2026-11-16-modern-trees/tree-bough-lod/cost.sh "$BASE/bough-early/cost/run-draw"
```

 `run-near-draw/` clip shot by command from `scripts/bench/fir-bough-near.bench` header with `run-near-draw` and `RYZEN_TASK` folder in `gothic-ai/tree-bough-draw`. Table of frames, measure and copy - commands above c `N="$BASE/bough-early/run-near-draw"`.
