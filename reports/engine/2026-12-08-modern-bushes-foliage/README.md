# Modern bushes and plants in games: device and maximum performance

Date: 2026-12-08. Status: study + implemented engine part (`anchor: "bush"`, `BK2_BUSH_OPT`, `FoliageActors`).

Continues research on [grass](../2026-11-13-grass/README.md), [leafy](../2026-11-14-living-foliage/README.md), [grass-system](../2026-11-14-grass-system/README.md), [grass-price](../2026-11-17-grass-cost/README.md) and [modern](../2026-11-16-modern-trees/README.md) ([tree optimisation](../2026-11-16-modern-trees/tree-optimization.md), [woodland 8 ms](../2026-11-16-modern-trees/tree-8ms.md)). The document describes the industry benchmark with numbers, techniques for optimizing bushes / undergrowth, [current-station engined](#how-it-works-now) and [plan of next steps](#plan-and-log).

---

## Summary

1. **Plants and bushes "are not little trees" or "tall grasses.".** They have a different load profile: the player looks at them with 0,3–3 m and **pass through**. The main enemies of bushes in the classic rasterizer are **overdraw near-alpha** (up to 10–15× layers per pixel), **quad overdraw** from small triangles / branches, **shadows in VSM/cascades** and the scaling of the scalp **ray-cycle GI**.
2. **There is no universal silver bullet – there are two architectural camps in the 2024–2026 industry:**
   - **Classic GPU-driven rasterizer (RTX 3080, consoles, ours Jivat):** tightly cropped branch/leaf cards (tight-cutout 6–8 vertices) + opaque branch frame/core in thick bushes + transferred spherical/hemispheric normals + baked depth AO at the top + general atlas on 4–8 species + aggressive LOD with density thinning and early disappearance of trifles (40–90 m instead of imposters) + contact shadows instead of VSM for trifles.
   - **Micropolygonal/Voxel path (UE 5.6–5.7 Nanite Foliage / Assemblies / Voxelize,  *The Witcher 4* 60 FPS demo PS5):** each sheet is opaque geometry without `discard`, collapses in the distance into voluminous voxels. It gives up to 2–3× over GPU on huge forests compared to the old Nanite/HISM, but requires a complete software rasterizer of microtriangles and voxel backend - **our engine doesn't fit**, although the very idea of "opaque geometry without `discard` for large simple leaves (ferns, burdocks, sedge, reed)" can and should be taken away.
3. **Maximum performance is not a single trick, but a stack of 7 levels:**
   - *Art/network:* division into **3 plant-plant** (small undergrowth / herbs / ferns, medium bushes 1–2,5 m, large bushes / hedges 3–11 m), a minimum of transparent void on the cards one general atlas on the biome, rigid triangle budget (200–1 500 for small 1 500–5 000 on medium 4 000–10 000 is a large).
   - *Cut-off and feed-off:* GPU-driven instancing (frustum + Hi-Z + screen-size cut-off + stochastic density thinning with distance + `DrawIndexedIndirect`).
   - *Overdraw:* opaque geometry where the sheet is simple; dense card contour + optional opaque core in dense hedges; **camera-proximity dither fade** (so that the bush in front of the camera does not cover the 15 screen with layers); sorting or early depth at real pixel stress.
   - *Light and shadows:* **switching off VSM shadows in detail beyond 12–25 m** (they are replaced by the on-screen contact beam we already have for)grass, coarse shadow LOD in large bushes, **squashing RT/GI TLAS**.
   - *Wind and interaction:* early wind attenuation in screen size (earlier than in trees), cheap bending from the hero /NPC (capsules or local 2D-card of the 512×512 track) only in a radius of 15–20 m.
4. **Our engine already covers ~65 % of the necessary foundation** (after the grass and tree work in November 2026): there are two-sided materials (`same`/`flip`), `COLOR_0` at the top, sheet lumen, `BK_CROWN` AO, hashed alpha test under TAA/TAAU, mips with preservation of coating, `levels` and `shadowLevels`, imposters, biphase Hi-Z, `drawIndexedIndirect` and on-screen contact shadow beam.
5. **What is closed by the engine part (PR #2158) and what is left in the content/digest phase:**
   - **Implemented in the engine:** `anchor: "bush"` (wind of a multi-barreled bush with early attenuation, interval cache of spheres `COLOR_0.a` AO crowns and `HiZ`), GPU control in `materials.json` (`rt`, `cast_shadow`, `shadow_max_dist`, `cull_px`, `thin`, `camera_fade`, `tint`, early `discard` transparent `BK_FOLIAGE` texels in `main_gbuffer.frag` and conservative `camera_fade` pass in `main_depth.frag`), and interactive deflection from the hero and to 11 nearest NPC precise-vectored TAA (`prevDelta`) in both ways (`visibility_pass` and paged `.clod`).
   - **The next steps are left:** pilot bush/fern assets (A/B/C), GPU A/B measurements on RTX 3080, optional 2D trail buffer with inertia and GPU-driven layer of arrangement with arbitrary scale.

---

## 1. Plant standard and classification (with numbers)

### What's in the original Gothic II (`NEWWORLD`)

According to the [`original_trees.md`](../2026-11-16-modern-trees/research/original_trees.md) census in the world 1 652 vob bush 11 meddling (plus ~2 800 triangles of the `NW_NATURE_LEAVE_03` / `OW_NATURE_BUSH_02`, ivy, water lilies and duckweed sewn into the world's meddling). All bushes are passable (collision is off except 15 instances of `BUSH_120P`), scale is always 1,0, but many are tilted to the surface 3–16°.

| The class in the original | Meshi (kohlwo) | Dimensions (B x x x x), m | Role in world |
|---|---|---:|---|
| **Large arrays/fences** | `NW_NATURE_BUSH_120P` (690), `LONG_BUSH_360P` (156), `BUSH_25P` (168) | 4,2 × 5,6 … 4,2 × 11,4 | Undergrowth walls, trail boundaries, visual barriers. The most massive group (61 % of bushes) |
| **Middle bushes** | `BUSH_56P` (164), `BUSH_300P` (115), `OW_NATURE_BUSH_02` (104), `OW_NATURE_BUSH_01` (92), `BUSH_60P` (63), `OW_LOB_BUSH_V5` (39), `NW_NATURE_BUSH_01` (29) | 1,4–2,6 × 1,3–5,5 | Ordinary shrub near roads, rocks, edges, courtyards |
| **Coastal/reed** | `OW_LOB_BUSH_REED_V1` (32) | 4,4 × 6,4 | Reed, sedge by the water |
| **Small plants (future undergrowth)** | ferns, burdocks, nettles, forest grasses, collected plant objects, ivy | 0,2–1,0 × 0,3–1,2 | Filling the transition between grass and bushes/trees |

Critical conclusion for Khorinis: **`NW_NATURE_BUSH_120P`  `LONG_BUSH_360P` is not a small bush, but a green wall of 4×6 and 4×11 meters.** They need rules closer to the tree crowns (LOD + imposter or long silhouette + rough shadow) whereas to ferns and bushes 1–2 m - the rules of undergrowth (disappearance at medium distance, without imposters and without distant VSM shadows).

### Industry benchmarks for geometry (AAA Open World, classic rasterizer)

On production pipelines SpeedTree / Megascans and AAA-games with open world (without Nanite):

| Type of plant | LOD0 (0–10 m), tris | LOD1 (10–25 m), tris | LOD2 (25–50 m), tris | Further 50–80 m | Shadows |
|---|---:|---:|---:|---|---|
| **Small herbs/flowers/nettles (0,2–0,6 m)** | 40–250 (often pure geometry without alpha) | 20–100 | — (dissolve to 25–45 m) | Cut off | Contact only (screen-space) without shadow maps |
| **Fern / burdock / bud (0,5–1,2 m)** | 200–800 | 80–300 | 30–120 (stochastic thinning 50 %) | Cut off to 50–70 m | Contact + VSM only close (< 15–20 m) |
| **Middle bush (1,2–2,5 m)** | 1 500–4 000 | 600–1 500 | 250–600 | Dissolution on 70–120 m (or 2–3 crossed planes) | Coarse LOD in VSM to 40–60 m |
| **Large bush/array (3–5 m, as in the `BUSH_120P`)** | 4 000–8 000 | 1 500–3 000 | 500–1 200 | Imposter (8×8 semi-octahedron) at 80–250 m | Its coarse shadow LOD (like trees) |

---

## 2. How do modern bushes make them look "live"

Make a bush that doesn’t look like "crossed plywood from 2002 year" with six visual tricks:

### 2.1. Mix architecture: branches + clusters, not single planes
- **Skeleton (branches of 1–2 order)** modeled by real 3D geometry (thin opaque tubes of 3–5 faces around the circle, in LOD1–2 are simplified or disappear). It is the branch frame visible through the foliage and the dark lumens inside that immediately distinguish the modern bush (KCD2, RDR2, Horizon) from "the cloud of flat cards".
- **Leaves are cards of whole twigs (branch/twig cards)**, slightly curved (dome or V profile of 2–4 triangles, not a flat square!,)assembled in bulk "clusters". The curved card catches light at different angles and does not turn into a thin strip when viewed from the edge.
- **Simple large leaves – pure geometry without alpha test.** For sedge, reed, broad burdock leaves, young fern shoots and grass stems, geometry contour modeling (6–16 triangles per leaf) completely removes `discard` and returns hardware Early-Z. For small leaves (hawthorn, hawthorn, rosehip, blackberries) without twig cards in a classic rasterizer can not do.

### 2.2. Transfer of normals (Custom / Spherical / Hemispherical Normals)
- The main reason for the "paper" type of bush is its own flat normals of cards: two neighboring cards look in different directions, one is brightly lit, the second is black, the seam cuts the eye.
- **Standard of industry:** normals of the tops of the cards are transferred from the smoothed shell (sphere / hemisphere / low-poly "cloud" bush) and mixed with a map of normal sheets at 15–35 % (to preserve the microrelief of the veins and glare, but leave a solid light shade of the volume).
- **Lesson from our project:** on long-range LOD (`tree-8ms.md`, B2) reading the normal map can be completely turned off, leaving only the transferred vertex normals - on firs this gave −0,12 ms `GBuffer` without noticeable loss of appearance.

### 2.3. Baked depth shading (Radial / Cavity Vertex AO)
- The inner part of the bush should be much darker than the outer shell. Screen SSAO on bushes of alpha cards makes noise and "breaks" through the slits.
- **Solution:** in alpha-colored top (`COLOR_0.a`) when assembling the bush, openness is baked (distance-from-center / ambient occlusion to the shell of the bush, as is already done for crowns of fir trees in the `crown_light.glsl`). This gives volume in any lighting (sun, sky, torch) almost free of charge.

### 2.4. Broadcasting and two-way lighting (Subsurface / Backlit Translucency)
- A thin sheet transmits up to 15–35 % of sunlight in the yellow-green spectrum. Without a lumen, the bushes against the sun turn into black blots.
- You need a map of thickness / luminance (or constant on the material + mask of veins) and accounting for the normal on the back (`two_sided: "same"` for transferred volume norms - so that the reverse side of the card does not turn the light sphere of the bush inside out!).

### 2.5. Inscription into the ground (Ground Blending) and variation of instances
- Busts standing "above" the texture of the earth with a sharp joint look like plastic. Two standard treatments:
  - **Darkening at the root** (in the same `COLOR_0.a` gradient at the ground itself 0–25 cm) + easy entrenchment of the base on 5–15 cm taking (into account the slope of the ground).
  - **Variation per copy** from the hash of the world position (`mat[3]`): shift of hue/saturation/brightness by ±8–15 % (one bush slightly warmer/dryer, neighboring fresher/greener), plus random rotation and scale 0,75–1,25×. One mesh + one texture gives the illusion of ten different bushes.

### 2.6. Live Wind and Physical Interaction with the Character
- **The wind of a bush is different from the wind of a tree:** the bush does not have a single hard trunk 12 m - it has several flexible branches from the root, its own frequencies are higher (0,9–2,2 Hz instead of 0,2–0,5 Hz at the trunk), and the slope responds more strongly to the gust.  `COLOR_0` perfectly fits the same 4-channel layout: `R` - flexibility of the branch from the root `G` - branch phase, `B` - shaking of the free edge of the sheet, `A` - openness (AO).
- **Reaction to the hero and NPC:** when a character walks through a bush or reed, the branches must move away from his body and come back.
  - *Option (A analytical, cheapest):* transfer to the scene buffer to 8–16 of the nearest capsules / spheres (hero + nearest NPC in a radius of 12 m). In the top shader (only for bushes closer to 15 m), the branch bends radially from the capsule with preservation of length and smooth attenuation. Zero overhead on CPU and 0 additional render passes; restriction – no "stitch" after the character leaves.
  - *Option B (Render Target Trail 512×512 around the hero):* track-buffer time-decay (spring-back). Gives inertia and plume from crowds/monsters/carts; one microscopic compute/render pass and a 1 sample of texture in the top shader of the nearby bushes.
- **Transparency at the camera (Camera-Proximity Dither Fade):** in games from 3-th person, the camera regularly goes inside the bush. If you do not dissolve the pixels / cards within a radius of 0,4–1,2 m from the camera (or on the beam "camera → hero’s head") on the dither mask under TAA, the player will go blind, and GPU gets a peak 15–20× full-screen overdraw.

---

## 3. How to achieve maximum productivity and where (the real bottlenecks are)

### 3.1. The main enemies of bush productivity and why they arise

1. **Pixel Overdraw breakage Early-Z (Alpha Test `discard`).**
   On opaque geometry, GPU casts hidden *up to* pixels of pixel shader launch (Early-Z / Hi-Z).  `discard` / `clip()` instruction prohibits early depth recording: if 10 bush cards are along the line of sight, the pixel shader is executed to 10 once per pixel of the screen.
   *Important amendment to the measurements of our test bench (`tree-8ms.md`, RTX 3080, 1280×720 TAAU):* low internal resolution and dense geometry (4+ million triangles) on discrete NVIDIA, **triangle feeding/rasterization**, not pixel coloring (a separate depth pre-pass on firs added +0,78…+3,40 ms, and early screening of transparent 2×2 quads did not give a stable gain). But with **high resolution (art1440p/4K), heavy materials or when the bush occupies the entire screen close to the**, overdraw is coming to the fore - especially on Apple Silicon (TBDR), where `discard` breaks HSR (Hidden Surface Removal).

2. **Quad Overdraw (squirrel).**
   Hardware rasterizer always runs the pixel shader in blocks **2×2 pixel (quads)**. If the leaf/branch triangle is smaller than 2–4 pixels or stretched with a thin needle, the **75 % quad calculations are wasted**. That is why "model each small leaf as a separate triangle" without a Nanite **kill** FPS level rasterizer at an average distance.

3. **Shadows (VSM / CSM) – often more expensive than the main aisle!**
   In our measurement of the forest from 1 024 fir (`tree-8ms.md`) `VSM-rendering` cost 2,9–5,0 ms — the same or more expensive `GBuffer`. Each bush caught in several mips/pages of sun shadows and nearby lamps, re-runs the top shader (including the wind!) and the alpha test on each page. A small bush 0,8 m with 40 m in the shadows is not read at all!

4. **Radiation Tracement (RT / GI) through the Alpha Test.**
    **RTX 3080 (Ampere)** does not have a **Opacity Micromaps (OMM)** hardware unit (it came with RTX 40 Ada Lovelace and gives up to ~2× acceleration of alpha track). Each GI beam crossing the bush card in BLAS/TLAS is forced to interrupt the BVH hardware bypass and cause shader alpha verification (`Any-Hit` /cycle `rayQuery`). On fir trees, this added up to +5 ms from inside the forest. Small bushes and ferns should not fall into the TLAS!

5. **CPU-the cost of thousands of individual objects (draw calls, LOD/box count).**
   In `tree-8ms.md`, the choice of LOD and the counting of boxes with wind for the 1 024 trees on CPU cost +0,85 ms main stream. If you put it on an island 10 000–30 000 squash and ferns as separate vob-objects CPUThe frame will be in the processor before the GPU.

---

### 3.2. Comparison of architectural approaches (2024–2026)

| Approach | Where applicable | Pluses | Cons/limitations | Is it right for us (Jivat, RTX 3080) |
|---|---|---|---|---|
| **1. Tightly cropped cards (Tight-cutout cards) + opaque skeleton + LOD** | KCD2, RDR2, Witcher 3, Far Cry, SpeedTree, our forest of oil | Low weight tops, flexible art, fits perfectly on VSM and TAA/TAAU, works on Vulkan and Metal | Overdraw near-pruning; you need coverage-mip and neat LOD | **Yes, the main way** for medium and large bushes with small foliage |
| **2. Completely opaque geometry without `discard`** |  *Ghost of Tsushima* grass, our `GrassField`, ferns/sedge/large leaf plants | 100 % Early-Z, zero price alpha test on both Vulkan and Apple GPU, fair volume and highlights |  quad overdraw rises on small leaves further than 10–15 m | **Yes - for ferns, reeds, sedges, burdocks, grassy curtains** near-radius |
| **3. Opaque core + alpha edge (Opaque Core + Alpha Skirt)** | Dense hedges, coniferous/mash-bush | The core is drawn first with Early-Z and cuts off the back 50–70 % of bush cards; great for shadows and GI | Suitable only for dense non-visible bushes (like `BUSH_120P`, `LONG_BUSH_360P`), but not for openwork branches | **Yes, especially for `BUSH_120P` / `LONG_BUSH_360P`** (61 % silkbush!) |
| **4. Nanite Foliage / Assemblies + Voxelization (UE 5.6–5.7)** | Demo *The Witcher 4* (60 FPS PS5 + RT), UE 5.7 | Leaves without cards and without `discard`, in the distance turn into voxels (2–3× faster than HISM/old Nanite), no LOD jumps | Requires a micropolygonal software raster, visibility buffer and voxel piplin;  CPU skinning and VSM junctions | **No** — rewriting render (fixed in `graphics-plan.md` and `tree-optimization.md`) |
| **5. Visibility Buffer / Deferred Texturing** | *Horizon Forbidden West* (PS5) | Unlocks geometry redrawing from BRDF/texture gravity | In our engine, the visibility buffer for needles (`tree-8ms.md`) lost `GBuffer` −0,24 ms., +0,52…0,61 ms | **No** — it has been tested and rejected on our iron |
| **6. Opacity Micromaps (OMM) in RT** | *Indiana Jones* (RTX 40/50), `VK_EXT_opacity_micromap` | Accelerates foliage tracing to ~2× (7,90 → 3,58 ms RTX 5080) | No hardware acceleration on target **RTX 3080 (Ampere)** | **No, as a support** (future-option RTX 40/50);  3080 is solved by eliminating trifles from TLAS and a rough proxy |

---

### 3.3. Specific Stack of Optimizations for Maximum FPS

Below are the techniques ordered by the real contribution to (the frame from the most effective to fine-tuning):

#### 1. Aggressive cut-off and thinning on GPU (main lever)
- **GPU-driven culling + `DrawIndexedIndirect`:** storage of bushes/undergrowth not by separate CPU objects, but by baked spatial cells (like `GrassField`, for example, a 16–32 m grid). One compute pass checks all instances of visible cells:
  1. Pyramid of Survey (frustum).
  2. Screen size (`screenPx < cullPx`): Small fern smaller than 8–12 px, medium bush smaller than 14–18 px just disappear.
  3. **Stochastic density thinning (Density Thinning):** each copy has a deterministic `rank ∈ [0, 1]`. As you move away from the camera, the threshold `rank` narrows 25 I'm missing 30 % of small bushes  45 m - 70 %, 65 m - 100 % (each smoothly exit through dither band 4–8 m or compression to the ground). Visually, the edge remains alive, and the number of instances falls by 3–5 times.
  4. **Hi-Z occlusion culling** on the pyramid of depth (earth, rocks, houses, large trunks instantly cut off all undergrowth behind the ridge and behind the walls).
- **General atlas of biome (Batching):** 4–8 brush and Undergrowth Share **single** Atlas 2048²/4096² (Albedo+Alpha, Normal, ORM+Thickness). Then hundreds and thousands of different bushes are painted for **1–2  1–2 indirect call**, without changing piplins and descriptors.

#### 2. Killing unnecessary work in shadows and GI (critical for the RTX 3080)
- **Hard range of shadows in the class of plants:**
  - Small plants (< 0,8 m): **they are not drawn in VSM at all** - shaded by on-screen contact beam (as `grass_contact.glsl`, 0–9 m).
  - Medium bushes (1–2,5 m): drawn in VSM **only in the near radius (20–35 m)** and immediately rough level (LOD2 / 200–400 tris) with no wind beyond 15–20 m.
  - Large arrays (3–11 m): use the same `shadowLevels` + L4 staircase on distant mips as spruce.
- **Exception to RT/GI TLAS:**
  - Small and medium-sized bushes (< 2,5 m) **not added to the RT scene** (their contribution to the rebound of light on the 25-cm grid GI-sample is minimal, and the price of alpha rays is huge).
  - Large bush walls (`BUSH_120P`, `LONG_BUSH_360P`) if they actually darken the passage, they get into RT only **opaque kernel** (30–80 triangles without alpha test) - zero alpha cycles in `GI-Trace`!

#### 3.  Overdraw control and card geometry
- **Tight trimming of the card contour (Tight Cutout, 6–8 vertices, Humus / Emil Persson):** trimming the rectangle on the convex/concave shell of the branch reduces the painted transparent void from ~50–69 % to ~15–25 % (almost half the pixel value overdraw). It is important to maintain a balance: too detailed slicing (20+ vertices) generates small triangles and vertices quad overdraw; optimum — **6–8 vertices (4–6 triangles) per card**.
- **Opaque core + alpha edge** for dense hedges (`BUSH_120P` / `LONG_BUSH_360P`): By drawing an opaque internal volume (or branches/shadow core) in an opaque *earlier* alpha card passageway, we give the Early-Z hardware a quick cut off of the back half of the bush.
- **Sorting from front to back** for dense clusters: for opaque geometry (ferns, reeds, cores), the order in front of the back gives free Early-Z (as already proved by the measure of 1 in the nucleus `grass-plan.md`).
- **Camera-Proximity Dither Fade:** dissolving cards closer to 0,5–1,2 m from the camera removes the worst shots when the player is standing in the bush and the 10–15 layers of cards redraw 100 % of the screen.
- **Do not block the bushes in `HiZ-occluders`** (1 oil stride lesson: leaky foliage is a bad barrier, only spends 1–4 ms). The exception is only the opaque core of huge hedges, if it really covers the stage.

#### 4. Proper mips, smoothing and LOD without flickering
- **Alpha coating mips (Coverage-Preserving Mipmaps, Ignacio Castaño):** alpha counting at each mip level so that the proportion of pixels above the `alpha >= 0.5` threshold remains constant. Without this bushes in the distance "bald" and shimmer.
- **Hashed Alpha Testing (Wyman & McGuire) + TAA/TAAU:** instead of a rigid step threshold, it's a spatially stable hash that TAA smooths into a soft edge without sorting transparency.
- **LOD card-to-card:** simple automatic simplification (`meshoptimizer`) **card-breaker** (torn UV and leaves holes). On LOD1–LOD2, the number of cards decreases (e.g., 100 % → 45 % → 18 %), a the remaining **scale up** (100 % → 125 % → 160 %), with the external silhouette retained.
- **Disabling the normal map on LOD2+:** saves texture sampling and mathematics of tangential basis where the microrelief of the sheet is less than a pixel as (already done in the paper `tree-8ms.md`, B2).

#### 5. Wind optimization and interoperability
- **Wind attenuation by screen size (WPO Distance Cutoff):** fine shivering of the leaf at the bush is not visible further than 10–15 m, swinging of the branches - further than 30–50 m. Beyond the threshold, the bush follows a static path without calculating the wind and without vectors of deformation motion (in `foliage_tree.glsl` this is already implemented through the use of the wind `foliageTreeFade`).
- **Interactive bending - strictly in the near radius (< 15 m):**  `distance(instancePos, heroPos)` testing before the start of the capsule cycle (or trail RT sample) so that far bushes do not pay for interactivity of any bar.

---

### 3.4. Frequent Traps (on which teams are burned)

1. **Transparent fields on the texture of the card.** If the 60 sheet is % empty alpha and it is stretched on a rectangle of 2 triangles, you pay 2,5× for extra pixel work in `GBuffer`, in shadows and on the surface of the square Apple GPU.
2. **Inverting the transferred normals on the back side (`two_sided: "flip"`).** If the bush has spherical normals, and the material is in `"flip"`, the reverse side of the card looks at the *inside* bush and breaks the volume lighting. For spherical normals, `"same"` is needed, and `"flip"` is only for single flat leaves with their own geometrical norms.
3. **Forgotten vectors of movement from the wind and bends of the hero.** Without calculating *previous*, the top position (with wind and past frame bending) TAA/TAAU leaves soap plumes behind each bush.
4. **Small bushes in shadow maps and in RT TLAS.** 5 000 ferns casting shadows in VSM and sitting in TLAS will easily be eaten by 4–6 ms GPU, almost without changing the picture.
5. **Common Mischief Simplification (`Decimate` / `meshoptimizer`) for Foliage Cards.** Breaks UV islands and silhouette. Autosimplification is suitable only for opaque skeleton of branches and for opaque simple leaves (with fixed boundaries), and for cards you need author / procedural LOD with enlargement.
6. **Absence of early `discard` before reading Normal/ORM cards `GBuffer`.** In the original `main.frag` for `ATEST && GBUFFER && MATERIAL_MAPS`, Normal and ORM were read first, and only after that was the reading done `discard`. For thick bushes near the camera (30–50 % transparent pixels), this is an extra band of textures; in `main_gbuffer.frag` now performed early `discard` for `BK_FOLIAGE` immediately after calculation `alphaTest` (derivatives UV already counted in `diffuseTex(maps)`).

---

## 4. Status of opportunities in Jivat

Verified with the code after the implementation of the engine part (2026-12-08, PR #2158):

| Possibility | The state in Jivat is now | Note for bushes and undergrowth |
|---|---|---|
| Bilateral submissions (`same` / `flip`) | **There is** (`materials.json` `"two_sided"`), it's working in `GBuffer`, shadows, RT | For spherical normals of bushes take `"same"` |
| `COLOR_0` at the top of GLB (4 byte without vertex growth) | **There is** (`R` stem/branch, `G` phase, `B` trembling, `A` openness/AO) | It is used directly in `anchor: "bush"` |
| Shadowing of crown depth (`BK_CROWN` / `crown_light.glsl`) | **There is** (plugged in `AnchorTree`, `AnchorField`, `AnchorBush`) | Gives radial AO and darkening of the root in `COLOR_0.a` |
| The light of the leaf (`BK_FOLIAGE` / `foliage_light.glsl`) | **There is** (6 G buffer + `orm.b` bit, the lumen of the sun taking into account the shadow) | Works for all the anchors of the foliage |
| Preserve coating mips, hashed alpha test and early `discard` | **There is** (`main_gbuffer.frag`: early `discard` for `BK_FOLIAGE` before Normal/ORM) | Reduces texture reading on transparent card fields |
| Levels of detail (`levels`), shadow LOD (`shadowLevels`), imposters | **There is** (up to 4 levels, semi-octahedral imposter 12×12) | Ready for the big bushes (`BUSH_120P`, `LONG_BUSH_360P`) |
| Excluding foliage from `HiZ-occluders` + exact Hi-Z | **There is** (`HiZOccluders::canopy` extended `AnchorBush`; `tree_hiz_bounds.glsl`) | The leaves of the bushes are not blocked, and opaque branches / core remain barriers |
| Screen size cutoff and stochastic thinning (`cull_px`, `thin`) | **There is** (`BK2_BUSH_OPT`, `visibility_pass.comp`, `cluster_page_cull.comp`) | Small plants and bushes are cut off on GPU without pop-in of one threshold |
| Cutoff of VSM/cascading shadows (`cast_shadow`, `shadow_max_dist`) and RT (`rt: false`) | **There is** (`BK2_NO_SHADOW`, `rtscene.cpp`, `visibility_pass.comp`, `vsm_visibility_pass.comp`, `cluster_page_cull.comp`) | Remove the small undergrowth from VSM and RT TLAS |
| Wind mode of the bush (`anchor: "bush"`) with early attenuation | **There is** (`foliagebush.h`, `foliage_bush.glsl`, `foliagefadeinterval.h`) |  0,85–2,0 Hz frequencies, interval cache of spheres `preFrameUpdateTrees` |
| Interactive deflection from the hero and NPC | **There is** (`foliageactors.h`, `World::updateAnimation`, `vertex_process.glsl`, `vis_tree_deform.glsl`) | Hero + up to 11 of the nearest living NPC in 15 m; precise `prevDelta` for TAA |
| Camera-proximity dither fade (`camera_fade`) | **There is** (`main_gbuffer.frag`  `ATEST`, conservative `discard` in `main_depth.frag`  `VF_HIZ`) | Smooth dissolution of the bush near the chamber with the preservation of background visibility |
| Color variations around the world (`tint`) | **There is** (`main_gbuffer.frag`, `foliageOptTintFactor`) | Heat/brightness shift ±`tint` without texture copies |
| Baked GPU-driven layer of arrangement with scale | **Partially** ( `origin/main` has a `ForestField` for forest undergrowth) | Full arbitrary scale of vob bushes - at the content stage |

---

## How it works now

### Purpose
The engine subsystem of modern bushes and undergrowth adds a physically believable bush wind, interactive bending of branches from the hero and the nearest NPC (with precise vectors of motion for TAA/TAAU) and a set of per-material GPU-limiters performance (screen size cut-off, stochastic thinning, shadow cut-off, RT-scene exclusion, camera dissolution and macro color variation) without increasing the size of `BucketGpu` (remains 176 byte).

###  `materials.json` (fields inside `"foliage": { ... }`)
| Field | Range | Default | Action |
|---|---|---:|---|
| `"anchor": "bush"` | `"line" \| "tree" \| "field" \| "auto" \| "bush"` | `"line"` | Includes 3-level bush wind (`FoliageAnchorBush = 4`), early wind attenuation, interval cache of spheres `BK_CROWN` AO over `COLOR_0.a`, pass `HiZ` screens (`BK_CANOPY`) for `AlphaTest` and interactive character deflection |
| `"rt"` | `bool` | `true` | `false` excludes material RT/GI TLAS (`RtScene::isSupported`) |
| `"cast_shadow"` | `bool` | `true` | `false`  `BK2_NO_SHADOW` - the material is skipped in VSM, shadow cascades and paged `.clod` VSM |
| `"shadow_max_dist"` | `0..25500` cm | `0` (limitless) | The distance from the main camera, behind which the cluster stops casting shadows (step 1 m) |
| `"cull_px"` | `0..255` px | `0` (limitless) | The minimum diameter of the sphere of the object on the main view screen, below which it is cut off by GPU |
| `"thin"` | `0..1` | `0` | Stochastic thinning: Spreads the effective `cull_px` instances along the hash position in the `[cull_px, cull_px * (1 + 2 * thin)]` |
| `"camera_fade"` | `0..510` cm | `0` (out) | Smooth TAA-dither dissolution of `ATEST` fragments closer to `camera_fade` (completely transparent closer `0.35 * camera_fade`);  `main_depth.frag` under `VF_HIZ` pixels with `linearDepth < camera_fade` are conservatively discarded |
| `"tint"` | `0..0.30` | `0` (out) | Organic macro variation of heat and brightness in world position (`~3–5 м`) without additional textures |

Incorrect type or output of any field beyond range rejects the recording of the entire material (with a message `materials: invalid entry ...`).

### Modules
- **C++ (`Jivat/common/`):**
  - `graphics/foliagebush.h` — constants, packing 32-bit options into a common `BucketGpu::dispFadePacked` slot (mutually exclusive to `BK2_DISPLACEMENT`), bush wind, early attenuation, conservative `travel` (`2 * reach * ActorMaxPushShare * fade.whole` for bending) and math actor-push.
  - `graphics/foliageactors.h` — capsule packing and selection of up to 12 nearest live characters (`MaxRangeCm = 1500` cm).
  - `graphics/foliagewind.h`, `graphics/foliagetree.h`, `graphics/foliagefadeinterval.h`, `graphics/crownlight.h`, `graphics/hizoccluders.h` — integration of `AnchorBush = 4` into wind dispatching, interval cache of spheres, crown light and screen filter.
  - `graphics/drawbuckets.{h,cpp}`, `graphics/rtscene.cpp`, `graphics/sceneglobals.{h,cpp}`, `graphics/visualobjects.cpp`, `graphics/meshobjects.cpp`, `graphics/worldview.h`, `world/world.cpp`, `resources_textures.cpp` —  JSON parsing, `BK2_NO_SHADOW` / `BK2_BUSH_OPT` packaging, collection of capsules in `World::updateAnimation` via `detectNpc` and transfer of current/previous capsule frame to `SceneDesc`.
- **Shaders (`Jivat/shader/`):**
  - `scene.glsl` — `BK2_NO_SHADOW`, `BK2_BUSH_OPT`, `FOLIAGE_ACTORS_MAX = 12`, `foliageActors[12]` / `foliageActorsPrev[12]`.
  - `materials/foliage_bush.glsl`, `materials/foliage_tree.glsl`, `materials/vertex_process.glsl`, `materials/vis_tree_deform.glsl`, `materials/tree_hiz_bounds.glsl` — wind, `treeFade.x` scale bending, precise `prevDelta` motion vectors, conservative boundaries in legacy and paged `.clod` pathways.
  - `materials/visibility_pass.comp`, `virtual_shadow/vsm_visibility_pass.comp`, `materials/cluster_page_cull.comp` — cut-offs by `BK2_NO_SHADOW`, `shadow_max_dist`, `cull_px` and `thin`.
  - `materials/main_gbuffer.frag`, `materials/main_depth.frag` — early `discard` for `BK_FOLIAGE`, `camera_fade` dither (with conservative exception from `VF_HIZ` prepass) and spatial `tint`.

### Switches
- `JIVAT_FOLIAGE_OPT=0` — disable `cast_shadow: false`, `shadow_max_dist`, `cull_px`, `thin`, `camera_fade`, `tint` (packaged options are zeroed).
- `JIVAT_FOLIAGE_RT=1` — forced returns `"rt": false` materials to the RT scene (for A/B measurements).
- `JIVAT_FOLIAGE_INTERACT=0` — disables the collection of character capsules and interactive bending of bushes.
- State switches `JIVAT_FOLIAGE=0|wind|light`, `JIVAT_TREE_WIND_FADE=0`, `JIVAT_CROWN_LIGHT=0`, `JIVAT_HIZ_SKIP_CROWNS=0` operate `AnchorBush` as well as `AnchorTree`.

### Checks
- `gothic-fade-interval-test` (`Jivat/tests/fade_interval_test.cpp`) — checking the interval cache of the `FoliageFadeInterval` spheres for trees and 1 000 random bushes `AnchorBush`.
- `Jivat/tests/foliage_bush_test.h` ( `foliage_tree_test.h` / `gothic-material-texture-test`) — 179+ `packOpt` packaging/unpacking checks, stochastic thinning, `cameraCoverage`, wind, and early attenuation, conservative `travel` (including zero wind and maximum capsules), `FoliageActors`, `materials.json` parsing, and `RtScene::isSupported`.
- `scripts/check.py run`, `scripts/debt.py check`, `scripts/large_files.py check`, `scripts/commit_identity.py check`.

### Limitations
- Interactive bending is analytical (without an inertial plume after the character leaves) and acts on up to 12 of the nearest live characters within a radius of 15 m from the hero.
- `camera_fade` applies only to `ATEST` materials (Opaque `Solid` shaders of the G buffer do not contain `discard`, retaining the hardware Early-Z).
- `BK2_BUSH_OPT` shares 32-bit `BucketGpu::dispFadePacked` slot with `BK2_DISPLACEMENT` (mutually exclusive flags in `DrawBuckets::commit`, as foliage does not use Nanite display).
- Pilot bush assets and GPU pair measurements of A/B on RTX 3080 have not yet been performed – they belong to the content stage below.

---

## 5. Recommended method for our project

### Strategy for the Three Classes of Plants

1. **Class A - Small undergrowth (0,2–1,0 m: ferns, burdocks, sedge, forest grasses, nettles):**
   - **Geometry:** predominantly **opaque `discard`** (clean polygons of leaves, 80–500 triangles in LOD0, 30–150 in LOD1).
   - **atlas:** 1 biome (2048²).
   - **Shadows / GI:** **without VSM- shadow** (only contact shadows up to 9–12 m), **without RT TLAS**.
   - **Range:** stochastic thinning with 20 m, complete dither disappearance to 45–65 m.
   - **Wind and contact:**  `bush` + deflection from the hero capsules /NPC (< 12 m).

2. ** B - Medium bushes (1,2–2,5 m: hazel, rosehip, forest shrub, reed):**
   - **Geometry:** opaque main branches (150–400 tris) + curved tight-cutout cards  6–8 vertices (1 200–3 000 tris LOD0 → 500–1 000 in LOD1 → 200–400 in LOD2). Spherical/hemispheric normals + `COLOR_0` (wind + radial AO + root dimming). `"two_sided": "same"`.
   - **atlas:** general atlas of biome bushes (2048²/4096²), variation hash-tone `mat[3]`.
   - **Shadows / GI:** VSM-shadows only up to 25–40 m at LOD2 (fixed beyond 15 m); **without RT TLAS** (or only for large > 2 m).
   - **Range:** disappearance through dither to 80–120 m (without imposter).
   - **Interaction:** flexion/NPC + **camera-proximity dither fade**.

3. ** C - Large Arrays/Help Hedges (3–11 m: `NW_NATURE_BUSH_120P`, `LONG_BUSH_360P`, `BUSH_25P`):**
   - **Geometry:** modular bush (or 2–3 bush bundle) with **opaque inner shadow nucleus + skeleton of branches** and an outer shell of tightly cropped cards (4 000–7 000 Triple in LOD0 → 1 500–2 500 in LOD1 → 500–900 in LOD2 → semi-octahedral 8×8 imposter with 80–100 m).
   - **Shadows / GI:** its coarse shadow LOD (like the oils);  RT TLAS — **opaque kernel** (30–80 tris without alpha test) to give the correct undergrowth darkness at zero alpha ray price.

## Plan and log

### Plan
1. **Engine base (completed, 2026-12-08, PR #2158):** `anchor: "bush"`, `BK2_NO_SHADOW` / `BK2_BUSH_OPT` (`rt`, `cast_shadow`, `shadow_max_dist`, `cull_px`, `thin`, `camera_fade`, `tint`), early `discard` in `main_gbuffer.frag`, conservative `camera_fade` in `main_depth.frag`, `FoliageFadeInterval` for bushes support legacy and paged `.clod` interactive deflection from the hero and to 11 nearest NPC with `prevDelta`.
2. **Pilot on 2–3 Assets on the section of the road to Onar:** one medium bush (B class, `NW_NATURE_BUSH_56P` replacement), one large array (C class, `NW_NATURE_BUSH_120P`) replacement and a fern with pure geometry (Class A). Coupled GPU measurement of A/B/B/A on RTX 3080 (including worst case case "of camera close to bush").
3. **Circulation and optional 2D trail buffer:** if necessary, inertia after leaving the character/crowd and scaling the undergrowth throughout the island.

### Log
- **2026-12-08 (PR #2158):** research, the entire engine part (`foliagebush.h`, `foliageactors.h`, `foliage_bush.glsl`, integration into the engine was implemented `drawbuckets`, `rtscene`, `sceneglobals`, `visualobjects`, `world`, `visibility_pass.comp`, `vsm_visibility_pass.comp`, `cluster_page_cull.comp`, `vis_tree_deform.glsl`, `tree_hiz_bounds.glsl`, `vertex_process.glsl`, `main_gbuffer.frag`, `main_depth.frag`).  Codex revising the `travel` (`2 * reach * ActorMaxPushShare * fade.whole`), `treeFade.x` applied to actor-push, extended boundaries of `tree_hiz_bounds.glsl` and `vis_tree_deform.glsl` for bushes with zero wind capsule selection moved to `World::updateAnimation` via `detectNpc` without river limit truncation check-up `BK2_NO_SHADOW`/`BK2_BUSH_OPT` in paged `cluster_page_cull.comp` conservative pass `camera_fade` in `main_depth.frag`. Assembled `Gothic2Notr` all SPIR-V shaders, passed `gothic-fade-interval-test`, `foliage_bush_test.h` on Metal and `scripts/check.py run`.

---

## 6. Acceptance method (when it comes to implementation)

- **View in motion (clips, not just stop frames):**
  1. Passage of the *traverse* hero is a dense bush and along the edge of the bushes (day, low sun at the lumen, night with a torch): there are no sharp faces of cards, no TAA plumes when wind and bend, the camera does not blind and does not show the black void inside the bush.
  2. Departure from 2 m to 150 m: LOD change, stochastic thinning and transition of a large array to an imposter do not give jumps in silhouette and tone.
- **Price (RTX 3080, 2560×1440 / TAAU 720p→1440p, pair-run A/B/B/A):**
  - indicative fencing for tight undergrowth on the pilot (500–1 000 bushes and ferns) **≤ 1,5  GPU beyond control** (similar to the meadow enclosure in `grass-plan.md`), of which shadows ≤ 0,4 ms, GI ≤ 0,1 ms;
  - separate worst case measurement – "the camera is adjacent to the thick bush" (testing the effectiveness of camera-fade and early `discard`).
- **Game:** `world_walk_check.py` non-deviating; the permeability of bushes and the NPC review are preserved.

---

## Sources

- **Internal research and project measurements:**
  - `reports/engine/2026-11-16-modern-trees/README.md`, `tree-optimization.md`, `tree-8ms.md`, `tree-bough-lod.md`, `tree-shadow-cost.md`, `hiz-occluders.md`
  - `reports/engine/2026-11-14-living-foliage/README.md`, `reports/engine/2026-11-14-grass-system/README.md`, `reports/engine/2026-11-17-grass-cost/README.md`
  - `docs/trees-plan.md`, `docs/grass-plan.md`, `docs/landscape-plan.md`, `docs/graphics-plan.md`
- **Industrial reports and publications:**
  - Epic Games / CD Projekt Red — *State of Unreal / UE 5.6–5.7 Nanite Foliage, Nanite Assemblies & Voxelize* (demo *The Witcher 4*, 2025–2026)
  - Guerrilla Games (James McLaren) — *Adventures with Deferred Texturing in Horizon Forbidden West* (GDC); *Horizon Zero Dawn* coverage-preserving mipmaps (GDC)
  - Ubisoft (Nicolas Lopez) — *Rendering Assassin's Creed Shadows* (GDC / SIGGRAPH Advances in Real-Time Rendering — GPU-driven pipeline, opacity-scaled triangles for the RT BVH)
  - Sucker Punch (Eric Wohllaib) — *Procedural Grass in Ghost of Tsushima* (GDC)
  - Emil Persson (Humus) — *Creating Vast Game Worlds* (SIGGRAPH) optimization of tight-cutout card polygons
  - Ignacio Castaño (Ludicon) — *Computing Alpha Mipmaps* (Coverage-Preserving Mipmaps)
  - Chris Wyman & Morgan McGuire (NVIDIA) — *Hashed Alpha Testing* (I3D / JCGT)
  - NVIDIA — *Opacity Micromaps (OMM)* (`VK_EXT_opacity_micromap`, Ada/Blackwell vs Ampere)
  - Matt Pettineo (MJP) — *The Danger Zone* (alpha-test, Early-Z, depth prepass, A2C/TAA)
