# PBR-grass grass textures and 3D grass grass grasses

Date: 2026-12-06<br>
Branch: `feat/grass-pbr-flora`

## 1. Purpose and diagnosis after PR #2054

After the infusion PR #2054 geometry of grass blades (thin proportions near smooth drooping curve of `cos/sin`, lightweight 3D-`twist`, 3-tiered height) and optimization (`GRASS_PLAIN` with `early_fragment_tests`, per-square LOD 2 m precise 3D) boxes are clean and save 14–49% time `Grass`.

In 4K-macro frames, there are two visual breaks with photorealism (level KCD II / RDR2 / UE5 Megascans):
1. **Grass without PBR texture:** purely procedural mathematics `sin(...)` in `grass.frag` looks sterile close to the surface - lacking a real micro-infection of longitudinal vascular bundles (normal + roughness), organic chlorophyll spotting, worn/dried edges and live anisotropic wax glare.
2. **Flat 2D flowers (`KindFlower`):** now it is one flat billboard (`grassEarAxis`), always deployed in a camera, with a flat normal of the earth and a simple SDF star `cos(a * petals)` without leaves, inflorescences and 3D volume.

## 2. How do modern engines and traps solve it

- **Hybrid for grass (KCD II, RDR2, Horizon, UE5):** procedural 3D geometry of individual grass blades + compact PBR stem atlas (`512×512`: Albedo modulation + Tangent Normal + ORM/SSS). Unlike alpha cards, **no `discard`** is here, so the hardware **Early-Z fully maintained**, and the texture is entirely kept in L2 cache GPU (expected price `+0,02…0,04 мс`).
- **The color trap:** if you bake in Albedo grasses absolute green color, the grass will begin to "break away" from the ground of different biomes (meadow, dark forest, swamp, dry grass) and give a noticeable tiling. The solution is to store Albedo **neutral over average (~0,50 in sRGB / 1,0×) modulation of brightness, fibers and dry spots** by multiplying the local color of the earth `inColor`.
- **The TBN trap in a fragmented shader:** `dFdx/dFdy` on thin blades of grass, the 1–3 px wide gives 2×2 block noise. The solution is to transfer the analytical `outTangent = sideV` tangent from `grass.vert` and build `(T, B = cross(N, T), N)` into `grass.frag` without screen derivatives.
- **3D-grass-flower:** 2–3 crossed curved cards (3D-brush, oriented around the world / sky, without turning the billboard into the camera) with baked  Blender 5.3.0 Cycles PBR atlas `1024×1024` (Albedo + Normal + ORM + Alpha with morphological dilation of RGB against the dark halo on the mipa).

## 3. What is implemented in Jivat

### Stage A – PBR atlas of grass, lighting and micro sockets (`GRASS_PLAIN`)
- **Atlas `1024×1024` (4 vertical bands-type grasses `256×1024`, `common/graphics/grass/grassbladeatlas.{h,cpp}`):**
  0. Fresh meadow cereal (oatmeal): clear central V-keel, 6 smooth longitudinal veins, thin translucent edges, satin cuticle `0,48..0,78` (without whitening the sky at sliding corners), dark vagina at the root.
  1. Wide-leaved forest/coastal sedge: pronounced relief of V-keel and rare natural micro-spots.
  2. Mature solar cereal: olive-golden texture, dried upper quarter.
  3. Dry/dead stem: golden-straw fibers, stem-ring knot, matte roughness `0,72..0,94`.
- **Smooth bend near without steps (`grasspack.h`, `grassdraw.cpp`, `grass.vert`):** for ordinary grass blades closer to `4,5 м`, a `UltraNearLink = 7` (**6 segments**, 13 vertices / 11 triangles) is added, removing polygonal "knees" on high curved blades of grass.
- **Lights and normals:**  `outTangent = sideV` analytical tangent `dFdx/dFdy`; bilateral blade normal with a flip to the hemisphere of the camera + dome displacement upwards `+vec3(0, 0.72, 0)` (excludes "attenuation" of vertical blades of grass at noon) + warm counter pass `backNdotL * 0.45` in the afternoon `direct_light.frag`; sculptor (`Sampler::anisotrophy`, `ClampToEdge`).  `GRASS_PLAIN` retains `layout(early_fragment_tests) in;` and `0` `discard`.
- **Micro-sockets and 5-tiered height (`grass_blade.glsl`, `grass.vert`, `grass_cull.comp`):**  [field-work](meadow-grass-research.md) results added 2×2 Voronoi-grouping of roots in micro-kids `Ø 3–7 см` (4–7 stalks fan outward with the projection of the shift on the ground plane `dy = -dot(dxz, gn.xz)/gn.y`), 5-tiered height difference to ~55–60 cm (mean ~0,94 retained) and height-proportional width near (porcupine "needles removed on" short shoots without) changing the CPU placement (`placementKept` bitwise saved).
- **Disable switch:** `JIVAT_GRASS_BLADE_TEX=0` returns the procedural shader of grass.

###  B — 3D grass, flowers and cereal broomsticks Blender 5.3.0 Cycles (`KindFlower`)
- **Blender 5.3.0 (`scripts/content/grass/bake_flora_atlas.py`, installer `grass_flora_content.py`):** 8 real 3D sculptures of Central European herbs (43 008 vertices 31 727 faces) baked in Cycles in `2048×2048` ( `4×2` grid, by `512×1024` appearance linear `albedo.dds` DXT5 smooth-mip and morphological dilation RGB, `normal.dds` DXT1, `orm.dds` DXT1 with traced Cycles AO, roughness and SSS;  `.dds` binary outside git in `materials/grass_flora/`):
  0. Chamomile/silver (*Leucanthemum*), 1. Buttercup caustic (*Ranunculus*, wax petals `rough 0,24`), 2. Red clover (*Trifolium pratense*, triple leaves with a light V chevron), 3. Vasilek (*Centaurea cyanus*), 4. Field poppy (*Papaver rhoeas*, dark center and drooping bud), 5. Broad-leaved clover + plantain lancet (lower tier of grasses), 6. Millennium (*Achillea*, umbrellas-inflorescences), 7. Air broom of wild meadow cereal (upper tier 32–46 cm).
- **3D-geometry (`grasspack.h`, `grassdraw.cpp`, `grass.vert`, `grass.frag`):** two advanced modes in the same packaged IBO `packIndices(pack)` (compatible with `pack=1/4/16/64`, `drawIndexedIndirect` and `JIVAT_GRASS_GPU_CULL=1`): near-regime `5` — **3 crossed 2-segment curved 3D cards** bottom 0°/120°/240cup-shaped external opening (18 vertices, 12 triangles; the volume is maintained even when viewed from above under 50°),  `6` (`>= 14 м`) — **2 cross-card** (8 vertices 4 triangle,)the exact `stemPrev` for TAA.
- **Fix streaming mipe for global atlases (`common/resources_textures.cpp`):** `Resources::loadOptionalLinearTexture` now decodes linear `.dds` with `skipMips = 0` and `pinned = true` to global shader atlases without a mesh owner (`grass_flora`, `grass_blade`, `own-waterfall`) did not get stuck on the tail meep `64×64`.
- **Switch and quiet rollback:** `JIVAT_GRASS_FLORA_3D=0`  `materials/grass_flora/*.dds` Quietly Reverses `KindFlower` to Procedural SDF Cards.

## 4. Results of the audit (`v6`, 4K Retina + TAA)
- `gothic-grass-test`: **23 048 942** checks (`placementKept`, `packIndices` with 5/6/7, `bladeAtlas`, `pickFlora` modes, all switches by default) – passed; `engine-platform-link`, `engine-rpg-link`, `Engine layer guard`, `ZenKit game include guard`, `debt.py check` — passed without warning.
- 7- 4K staffing test bench `NEWWORLD.ZEN` (`east_forest_low`, `meadow_dense`, `meadow_macro_close`, `meadow_topdown`, `meadow_eve_backlit`, `meadow_far`, `lobart_road`):
  - `meadow_dense`: `362 047` grass/flora, `953 721` triangles, `192` draw calls;
  - `east_forest_low`: `249 702`, `538 957` triangle, `301` draw calls;
  - `lobart_road`: `269 918`, `825 514` triangle, `187` draw calls.
  - Clear 3D-bucket of flowers, clover / plantain, air broomsticks at sunset, natural fan micro-sockets without "porcupine needles", preservation of the far tone of the meadow.
