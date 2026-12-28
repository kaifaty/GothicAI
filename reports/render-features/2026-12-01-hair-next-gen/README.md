# Specification: Hair of the new generation (GTA 6 level, maximum optimizations)

Date 2026-12-01 (base `origin/main` `f82360cf5`including `#1948` `feat/skin-wrinkle-maps`).
Status: ** H0 is implemented and tested on Mac (Metal) and Ryzen (Linux Vulkan + `island.sh`); further H1**.

Related documents:
- [Architectural plan of the RPG engine (255 bone skeleton standards, `BoneRole`, face 2 approach)](../../engine/2026-11-30-standalone-rpg-engine/README.md#7-decisions-taken-2026-11-30-updated-2026-12-01)
- [Separable Skin SSS and Skin BRDF](../2026-12-01-skin-sss/README.md)
- [Rain Wetness, RT Shelter and POM](../2026-12-01-wet-pom/README.md)
- Dynamic maps of skin wrinkles (`feat/skin-wrinkle-maps`: `reports/render-features/2026-12-01-skin-wrinkles/README.md`)
- [Ribbon in the game](../../content/2026-11-npc-hair/strands.md), [strand-price](../../content/2026-11-npc-hair/cost.md), [level of detail](../../content/2026-11-npc-hair/lod.md), [technology](../../content/2026-11-npc-hair/quality.md)
- [Characters: head, facial expressions and render skeleton](../../../docs/own-content-characters.md)

---

## 1. Objective and target budgets

Raise the already working in the engine hair render with strands ([`groommesh.cpp`](../../../Jivat/common/graphics/mesh/groommesh.cpp), [`hair_brdf.glsl`](../../../Jivat/shader/lighting/hair_brdf.glsl)) to the level of **GTA 6 (RAGE 9) / UE5 Groom / Frostbite Strand Hair** - with live physics, facial binding of the beard, getting wet in the rain and clean smoothing - and at the same time **cut down the memory and price of the render in 4–8×** to make the system work:
- not just the hero but also on **crowd NPC** (Gothic II and Q standalone games via Modkit SDK v2.0, like-minded `ashvale_demo`);
- similarly on **Vulkan (RTX 3080)** and **Metal (Apple M1 Pro)**;
- fully within the new engine standards the net layer of `platform` + `rpg` (0 dependencies on `gothic`/`daedalus`), `SkeletonProfile`/`BoneRole` (0 of hard code `BIP01`), 0 bones from the 255 palette of the bones of the body compatibility with `FaceRig` (ARKit 52 + `correctives` + `wrinkle_zones` + Audio2Face/LAM), `Skin SSS` and `Wetness + RT shelter`.

### Target budgets (reception criteria by numbers)

| Metric | It was (`GRM1`, `lod.md` / `cost.md`) | Purpose (`GRM2` + GPU Physics) |
|---|---|---|
| VRAM  1 unique hairstyle (~60 thousand strands) | **78 MB** (54 VBO + 24 IBO) | **≤ 14 MB** (compression **5,5–6,5×**) |
| VRAM supplemental. NPC same hairstyle from the library | 78 MB (copy in whole) | **≤ 0,3 MB** (state guide buffer + color palette) |
| RTX 3080, 1440p — 1 hero Large (`0,4 м`, render + shadows + physics) | 0,55–0,75 ms (1080pwithout physics) | **≤ 0,65 ms** (1440p, physics-wise motion vectors) |
| RTX 3080, 1440p — 1 NPC dialogue (`1,2–3 м`) | 0,08–0,20 ms (1080pwithout physics) | **≤ 0,15 ms** (physics-wise) |
| RTX 3080, 1440p —  25–30 NPC crowd in the market | not checked (2–4+ MS score) | **≤ 1,8 ms GPU** and **≤ 0,15 ms CPU** total |
| Mac M1 Pro (Metal, 75 % MetalFX) — 1 hero | ~15 ms (whole) / ~3,6 ms (share 0,25) | **≤ 1,5 ms GPU** (60+ FPS is on the market) |
|  1 physics of the near hero (`Tier 0`, GPU compute) | no (static) | **≤ 0,05 ms GPU**, **0,00 ms CPU** soluble |
| Beard/mustache binding to facial expressions `FaceRig` | no (beard lags behind jaw) | **≤ 0,015 ms**, lip-following `correctives` |

---

## 2. Standards with numbers, other people's decisions and their traps

| Reference | Hair Architecture and Physics | Figures | The main traps | How to film in Jivat |
|---|---|---|---|---|
| **GTA 6 (RAGE 9)** | Strand-based hair heroism; dynamic physics of inertia, wind and water (clumping and darkening of wet strands); honest light with RTGI and aggressive light LOD | 30 FPS on consoles due to the sum of strand crowd + physics + RTGI | The price of a render of strands in a crowd and overspending on long-distance NPC | 2D-LOD (strands × segments) + automatic **sack-cap (Cap Mesh)** further 8–12 m + instantiation of hairstyle library |
| **UE5 Groom + MetaHuman** | Single source of curves; 4× MSAA / visibility buffer;  Niagara XPBD/Cosserat physics on the 5–10 % guide strands; LOD: slats of cards of caps; scalp grid binding (`RBF`/triangles) | 50k / 25k strands near 10k / 5k beard;  Mac Epic strands **switch off** (cards only) | Requires MSAA/separate pass, heavy memory and abandonment of strands on Metal | Compact SSBO + vertex pulling + segmental LOD `16→8→4` permit leave the real strands even on M1 Pro (with density profile Metal) |
| **Frostbite (Dragon Age: Veilguard)** | Compute-rasterizer + visibility buffer; GPU XPBD by guide strands; fallback slack-card GPU | 50k strain/Hero, 8 hairstyle for 3 ms at 60 FPS; **128 MB + 300–600 MB** memory | Its compute rasterizer – months of development and hundreds of MB of memory, does not fall on the current G buffer | We store a common G buffer, VSM and `hair_brdf.glsl`; we remove the "shoot" with honesty motion vectors, LOD-filtration `HairRoughness` hash-phase |
| **idTech (Indiana Jones, SIGGRAPH 2025)** | Do 65k strands, mixed list for LOD, **tracing-baked self-shade at the tops**, global budget ≤ 2 million segments in frame | 1,6–2,4 console | Static baked self-shading darkens / lightens with error when the long tail is strongly opened | We save baked `vis` (already works in `groom_export.py`), modulate it by compressing / opening the beam around for mobile zones guide strand |
| **XPBD + FTL (Müller 2020, Macklin 2016)** | Extended Position Based Dynamics + Follow-the-Leader (FTL) root-to-tip passage for hard length + local *shape constraint* | 1 compute- = 1 guide in registers, 2–4 substep | 1) Explosion at teleport/frame lag/camera sharp reversal; 2) "spaghetti" without returning to hairstyle; 3) shoulder-piercing | 1) Simulation in local space `BoneRole::Head` with clamped inertia (`40–70 %`) and auto-reset during the jump `> 150 см` / `> 90°`; 2) diminishing `local shape constraint`; 3) 6  `BoneRole` analytical capsules with armor profile |

### Key Traps from Your Own Measurement (`cost.md`, `lod.md`, `strands.md`)
1. **Duplication of ribbon tops and IBO (`groommesh.cpp`):** now each point is converted into 2 complete `Vertex` + 24 MB indexes (78 MB on 1 head). It's not acceptable to the crowd.
2. **Fixed 16 points/straight at any distance:**  3–7 m is drawn in 4× more triangles than necessary, which hits the hardest on the surface Apple M1 Pro.
3. **Total proportion of LOD for different thicknesses:** the bristles (`0,08 мм`) and beard (`0,10 мм`) thin out before the hair (`0,16 мм`), but the bristles with 1,5 m are no longer needed at (all it is in the skin map).
4. **Overlight wide LOD-rows and ripples "boattail" on 3 m (`lod.md:58,66`):** when the tape becomes wider than the pixel, the fixed `HairRoughness = 0.40` collects a glare in a bright stroke, and the lack of honest motion vectors and the screen hash grid increase the flicker under the pixel TAA.
5. **A torn beard (`strands.md:90`):** without binding to the `GltfHeadMesh` logical triangles, the beard and mustache do not move during `SpeechFace` (Audio2Face) speech, and `correctives`.

---

## 3. Docking with new engine standards (audit `origin/main` + `feat/skin-wrinkle-maps`)

| Subsystem/standard | Current status in the code | Contracting our hair system |
|---|---|---|
| **Layers `platform` / `rpg`** (`scripts/engine_layers.py`, `engine-platform-link`, `engine-rpg-link`) | `platform`  `rpg` has 0 connections with `gothic`/`daedalus`; run-through `scripts/island.sh` | The entire `GRM2`, SSBO renderer `HairSim` (GPU compute) and `HairSkinAttach` live in the **`platform`** (`common/graphics/hair/*`, `shader/hair/*`).  NPC, helmets, weather and `data/npcs.json` binding **`rpg`** (`MdlVisual`, `ModGameRules`). **0 dependency `gothic`**. |
| **Skeleton `SkeletonProfile` / `BoneRole`** (`common/graphics/mesh/skeletonprofile.h`, limit `255` bone) | `Skeleton::findRole(BoneRole)` abstract `BIP01`, UE/MPFB `game_engine`, Mixamo, VRM/Godot | Hairstyle fastening – through `BoneRole::Head` (instead of hard code `"BIP01 HEAD"` in the scalp `mdlvisual.cpp:425`). 6 contagion capsules – strictly through `BoneRole::{Head, Neck, Chest, UpperChest, LeftClavicle, RightClavicle, LeftUpperArm, RightUpperArm}`. **0 bone**  255 palette of skeleton bones. |
| **Head and face (approach 2)** (`GltfHeadMesh`, `FaceRig`: ARKit 52 + `correctives` + `wrinkle_zones` + Audio2Face/LAM) | `FaceRig` mixes the `GltfHeadMesh::mesh` logic vertices and sends `wrinkleWeights()` to `InstanceDesc::animPtr` (the junior 28 bit, the senior 4 bit always 0) | Beard, mustache, whiskers and hairline are tied to the `GltfHeadMesh::mesh` logical triangles (before packing the meslets) and get mixed positions **after** ARKit 52 + `correctives` + `SpeechFace`. `InstanceDesc`  **64 byte** remains without collision with `BoughJointTag` (31), `CanopyVertexNormal` (30 bit) and 4×7 bit wrinkles. |
| **G-buffer, `Skin SSS`, `Eye`, `Wrinkle Maps`** (`shader/common.glsl`, `scene.glsl`, `main.frag`) | `GBufHairBit = 1 << 4`, `GBufEyeBit = 1 << 5`, `GBufSkinBits = GBufHairBit \| GBufEyeBit`. `BucketGpu` = 144 byte.  `origin/main` is used for `BK_*` bits of `0..28`,  `29` (`0x20000000`) bit goes under `BK_WRINKLE` after rebait `feat/skin-wrinkle-maps` | New G-buffer hint-bits **don't** (`GBufHairBit` already isolated `Skin SSS` and `Eye`). In `outOrm` for hair: `r = hairShade`, `g = strandId`, `b = encodeHairAngle(nq, dir)`.  `outOrm.a ∈ (0.5..1.0]` free range for `isGBufHair` (hair is not `emissive` and `crown`) encodes the **(LOD-delta roughness + local wetting)** pair without `orm.a > 0.5` test failure and without G buffer growth. `BucketGpu` remains 144 byte; use existing `BK_HAIR \| BK_STRAND` (free bit if necessary `30`, `0x40000000`). |
| **Rain Wetness & RT Shelter** (`common/graphics/wetness.h`, `shader/lighting/wet_surface.frag`, `#1946`) | `wet_surface.frag:157` o omitting `isGBufHair` consciously and `isGBufSkin`; `Renderer::wetness`  RT sky checker `raySkyOpen` is already available | Hair gets a `npcHairWetness ∈ [0..1]` scalar per character (smooth growth in the rain when the sky is open overhead - 1 ray Jolt/RT upwards once in 0,25 s - or instant `1.0` when dipping the head in water; smooth-drying). In dry weather, price **0,000 ms**. |
| **TAA and vectors** (`main.frag` `motionResidual()`, `shader/antialiasing/`) | `outMotion` calculated `shInp.prevStatic` + `shInp.prevDelta`; it has a reactive mask and `taa_resolve.frag` | For moving and mimically tied strands, the top shader reads `prevPos` from the buffer guides/triangles of the previous frame (`guidePrev` / `triPrev`) and the matrix `prevHeadMat` → `motionResidual()` receives the exact per-vertex vector of motion. |
| **Content and Modkit SDK v2.0** (`characters.json`, `data/npcs.json`, `character-tool`) | `characters.json` loads `"groom": "hero/head.groom"` on a copy; `data/npcs.json` describes the archetypes of standalone games | Single block `"hair"` supported `characters.json`and `data/npcs.json` (Modkit v2.0); `Resources` caches the shared `GRM2` assets along the file path, and the NPC instance stores only color/rampa, landing and physics buffer. |

---

## 4. Targeted architecture

```text
Офлайн (character-tool / groom_export.py --v2)
  Кривые (волосы, хвост, борода, щетина) + GltfHeadMesh (логическая сетка)
    ├─► 1. Classification of groups + mixing LOD
    ├─► 2. Generation Guide Strands (24–384 guide) + render-binding (g0, g1, w)
    ├─► 3. Generation Skin Attachments (triId, u, v) bearded / mustache / hairline
    ├─► 4. Burning self-shading (5 rays) and normal shells
    ├─► 5. Auto-baking Cap Mesh (LOD3, 500–1200 triang., flow + AO + albedo)
    └─► File `*.groom` format GRM2 (~12 MB on 60k strand, reverse-compatible loader GRM1)

Кадр движка (platform + rpg, Vulkan и Metal):
  [CPU, ~0.01 мс/ближний NPC]
    1. FaceRig (ARKit 52 + correctives + Audio2Face) → буфер активных треугольников лица (triCurr/triPrev, < 12 КБ)
    2. Skeleton::findRole(BoneRole) → матрица Head (curr/prev) + 6 капсул тела/доспеха в пространстве Head
    3. HairManager::prepareFrame → выбор Tier LOD (экранная ширина × группа, сегментный stride 1|2|4, Cap fade, Tier физики 0|1|2, wetness)

  [GPU Compute — 1 проход `hair_sim.comp`, < 0.05 мс на героя]
    • Только для видимых NPC с Tier 0/1 (0 мс для дальних и в шлеме)
    • 1 поток = 1 guide strand (≤ 16 точек в регистрах):
      локальная инерция Head (заклампленная) + гравитация(wetness) + WorldWind
      → 2–4 субстепа XPBD (local shape) + FTL (точная длина) + 6 капсул
    • Пишет `guideCurr` (сохраняя `guidePrev` для motion vectors)

  [GPU G-Buffer / VSM — Vertex Pulling SSBO, 0 дублирования вершин, 0 IBO]
    • `hair_strand.vert`:
      - читает 16-байт точку из общего SSBO по `(strandId, pointIdx * stride)` и `side = (gl_VertexIndex & 1) ? +1 : -1`
      - применяет: Rigid (0 ALU) | SkinAttach (TBN треугольника лица) | Simulated (интерполяция 2 guides + wet clumping)
      - считает `currPos` и `prevPos` → точный `outMotion` для TAA
      - разворачивает ленту к камере / свету (минимум 1 px, cover в hashed alpha)
    • `main.frag` + `hair_brdf.glsl`:
      - кодирует в `outOrm.a` сдвиг `HairRoughness(wider, wetness)` и потемнение пигмента
      - Marschner (R + TT + TRT) + Kajiya-Kay + модуляция самозатенения
    • Для NPC дальше 8–12 м: рисуется только `Hair Cap` (обычный дешёвый меш, тень с шапки)
```

---

### 4.1.  `GRM2` binary format and memory calculation

The [`groommesh.cpp`](../../../Jivat/common/graphics/mesh/groommesh.cpp) bootloader saves the `GRM1` reading (backward compatibility for the migration period) and adds the `GRM2`:

1. **Title (`GRM2`):**
   - `magic[4] = "GRM2"`, `version = 2`, `flags`, `groupCount`, `guideCount`, `skinAttachCount`, `materialName[64]`, `bbox[6]`, optional path/block of built-in cap `capMesh`.
2. **Group Description (`GroupDesc`, up to 8 groups):**
   - `kind`: `HairCrown` (hard/semi-half hat), `HairDynamic` (tail, long curls, bangs), `HairShort` (whiskey/back of the head), `Beard`, `Stubble`, `Brows`;
   - `pointsPerStrand` (`k ∈ {3, 4, 8, 16}` — multiples of the degrees of two for pure `stride = 1|2|4` without "losing the tip": the last top is always taken `k - 1`);
   - `strandCount`, `meanWidthCm`, `lodFadeEndM` (for example: `stubble = 1.6 м`, `beard = 4.5 м`, `hair = 11.0 м`), `attachMode` (`Rigid | SkinAttached | GuideSimulated`).
3. **Compact point strand in GPU SSBO (`HairPointGpu`, exactly 16 byte):**
   ```glsl
   struct HairPointGpu {
     uint posXY;       // packHalf2x16(pos.xy) cm (relative to bbox of the head center; precision ~0.01 mm!)
     uint posZW;       // packHalf2x16(vec2(pos.z, halfWidth))
     uint tanVis;      // oct16(tangent) [0..15] | visibility8 [16..23] | tipWeight8 [24..31]
     uint nrmTint;     // oct16(surfaceNormal) [0..15] | tint8 [16..23] | groupAndFlags8 [24..31]
   };
   ```
   - **Why `fp16` is Safe with respect to the Center of the Head:** head and long hair up to the shoulder blades are placed within a radius `≤ 60 см`. For `fp16` in the `[-64..+64]` range, the quantization step is **`0.031 мм`** (3 times thinner than one hair `0.08–0.10 мм`), within the skull `[-16..+16]` — **`0.008 мм`**.
4. **strand metadata (`HairStrandMetaGpu`, 8 byte/straight):**
   - `uint16 guide0`, `uint16 guide1` (or `triId` for `SkinAttached`);
   - `uint8 guideWeight` (`0..255`,  `baryU` for `SkinAttached`), `uint8 randId` (`0..255`), `uint8 baryV`, `uint8 clumpRadius` (distance to `guide0` for wet adhesion).
5. **Guide strand (`HairGuideRestGpu`, 16 byte/point × `k`):**
   - `vec3 restPosCm`, `float stiffness` (decreases from the root `1.0` to the tip `0.05..0.25`) + `restSegLen`.
   - Living state on **moment NPC** (`HairGuideStateGpu`): 2 buffer `currPos` / `prevPos` (`vec4`: `xyz` + inverse mass `invMass`, 32 byte/point).

#### Memory calculation for the reference head of the hero (58 898 strands, 747 000 points, 64 guide strands)

| buffer | `GRM1` (Current) | `GRM2` (joint-stock VRAM) | On the second instance NPC |
|---|---:|---:|---:|
| Points/tops | 54,0 MB (2 vertices/points) | **11,95 MB** (16 B × 747k) | 0 MB |
| Indices (IBO + indices8) | 24,0 MB | **0,00 MB** (vertex pulling) | 0 MB |
| strand metadata | — | **0,47 MB** (8 B × 58,9k) | 0 MB |
| Guide strands (rest + state) | — | **0,02 MB** (64 × 16 × 16 B) | **0,03 MB** (to **0,20 MB** on 384 guides) |
| Skin-attach face-triangle | — | 0 MB | **0,02 MB** (to 600 triug. × 32 B × 2 frame) |
| Cap Mesh (LOD3, ~1000 trio.) | no | **~0,35 MB** (slug 512² map) | 0 MB |
| **Totally** | **78,0 MB** | **~12,8 MB (in 6,1×less)** | **0,05–0,22 MB** |

---

### 4.2. Optimized render: Vertex Pulling, 2D-LOD, Cap Mesh and anti-aliasing

1. **Vertex Pulling without IBO (Vulkan and Metal):**
   - Draws `draw(vertexCount = activeStrands * (effectiveK * 2), instanceCount = 1)` (or `drawIndirect` from `hair_cull.comp`, 1 indirect command to visible hairstyle group!).
   - Inside `hair_strand.vert`:
     - `strandIdx = gl_VertexIndex / (effectiveK * 2)` (or through strip/quad `6 * (effectiveK - 1)` indexes per strand);
     - `segIdx` is displayed in `stride ∈ {1, 2, 4}` increments, with the last index always clamped to `k - 1` (the tip of the strand never being cut off!);
     - `side = ((localVert & 1u) != 0u) ? 1.0 : -1.0`.
   - It works on **Vulkan (RTX)** and **Metal (M1 Pro)** without mesh shaders and without 64 tops slug-pruning ( `GRM1` 23 466 slugs overloaded `Visibility` and `VSM-visibility`).
2. **Group by group 2D-LOD (`HairManager::prepareFrame`):**
   - For each group of `g`, the screen size of the hair is considered separately `pxWidth = (g.meanWidthCm * scale) / pixelAtHeadCm`:
     - **Proportion of strands** `share_g = clamp(pxWidth / (targetPx * platformScale), minShare_g, 1.0)` (on Metal `platformScale` by default `1.6`–`2.0`, on RTX — `1.0`; tune in `JIVAT_GROOM_LOD`).
     - **Step of segments** by the projection length of the strand on the screen `strandPxLen`:
       - `> 48 px` → `stride = 1` (16 point);
       - `18..48 px` → `stride = 2` (8 points – half the number of triangles);
       - `< 18 px` → `stride = 4` (4 point-point 4× fewer triangles).
     - **Early quenching of thin groups:**
       - `Stubble`: smooth fade `1,2 → 1,6 м`, further `0` strands;
       - `Beard`: smooth fade `3,2 → 4,5 м`, then `0` strands (left a light shadow/texture on the skin);
       - `Hair*`: `0..8 м` strands, `8..11 м` dithered cross-fade with `Cap Mesh`, `> 11 м` **only `Cap Mesh`** (`0` strands).
3. **Shadows (VSM / ShadowMap):**
   - Closer to `8 м`: `1/8` of drawn strands with `stride = max(stride, 2)` (maximum 8 points per strand in the shade!) and widening of width `×8`.
   -  `8 м` (and Metal default for non-heroes): **casts only shadow `Cap Mesh`** is ten times faster and without the shimmering shadows in the crowd.
4. **Fighting "pigtails" at 3 m and strokes at 1,2 m:**
   - **LOD-filtration `hair_brdf.glsl`:**
     ```glsl
     float hairRoughnessLod(float baseR, float wider, float wetness) {
       float r = mix(baseR, 0.22, wetness);
       return clamp(r + 0.09 * log2(max(wider, 1.0)), 0.20, 0.72);
     }
     ```
     When the strand is inflated by a 4–8 -fold (`wider = 4..8`), the glare expands gently, removing the "straw strokes" at 1,2–3 m.
   - ** `(lodRoughness, wetness)` encoding in `outOrm.a` without G buffer extension:**
     - Now for hair `outOrm.a = 1.0`. Since `isGBufHair` is mutually exclusive from `emissive` and `crown` (check `if(isGBufHair(hint))` in `emissiveMeshGlow`), `outOrm.a ∈ [0.55..1.0]` carries the packed `effectiveRoughness` (6 bit) + flag/step of sputum, and `albedo` darkens from `wetness` already on the record in the `outDiffuse` (`wetHairAlbedo`). All `orm.a > 0.5` readers remain fully compatible.
   - **Elimination "of the" pigtail TAA:**
     - In [`main.frag`](../../../Jivat/shader/materials/main.frag#L1121), link the phase shift of the hashed alpha to a stable `strandId` + coordinate along the strand (not just to a screen pixel grid that interferes with the regular pitch of thin parallel tapes at 3 m);
     - Provide accurate `outMotion` (by `prevPos`) and check the contribution of `specularAa` / `taa_resolve.frag` in a separate test `hair-lod.bench`.

---

### 4.3. Linking a beard, mustache and hair line to facial expressions (`Skin Attachment`)

Compatible with `GltfHeadMesh` (`common/gltfmesh.h`) and the new face standard (`FaceRig` with QQ ARKit 52 + `correctives` + `wrinkle_zones` + `SpeechFace`):

1. **offline (`groom_export.py --v2`):**
   - For each strand of groups `Beard`, `Stubble`, `Brows` (and the roots of the anterior hairline `Hairline`) the nearest logical grid triangle is searched `GltfHeadMesh::mesh` (part `face`).
   -  `HairStrandMetaGpu` retains `(triId, baryU, baryV)` and local offset from the plane of the triangle in its orthonormated resting base `TBN_rest` (allowing you not to lose skin thickness and perfectly restore the bristles / whiskers rotation when stretching the lip).
   - A compact list of unique `activeFaceTris` triangles involved is assembled (usually **300–600 triangle** from the entire head).
2. **In the frame (CPU → GPU, < 0,015 ms):**
   - Immediately after `FaceRig::update` (when the logical positions and normal heads are already mixed with ARKit 52, `correctives`, `SpeechFace` and `Eyes`) for each triangle `activeFaceTris` is the `(centroidCurr, quatCurr)` pair—shift and rotation relative to `TBN_rest` —and it is only poured into a small SSBO (`600 × 32 Б = 19 КБ` when `FaceRig` has actually shifted!).
   - Previous buffer stored as `triPrev` → top shader gets exact `prevPos` mustache and beard for TAA.
3. **Achievement of the GPU morph Phase (9 Goal Plan Step):**
   - When molding `FaceRig` many NPC pass over compute- Shade on GPU,  `activeFaceTris` is considered to be the same on GPU without changing the `GRM2` format and hair shader.

---

### 4.4. GPU-physics Guide Strands (`shader/hair/hair_sim.comp`)

#### Why GPU Compute XPBD/FTL and not Jolt SoftBody /bones
- **0 load CPU**  **0 bone** from the 255 palette of bones of the skeleton.
- Scaled equally on 1 hero tail (32 guides) and on long loose hair crowd NPC (128–384 guides).
- Simpler and more deterministic Jolt-chains: no reverse synchronization Jolt ↔ `MdlVisual` ↔ GPU,  `guideCurr`/`guidePrev` is immediately on GPU for rendering and motion vectors.

#### Solver mathematics (`hair_sim.comp`)

- **Simulation space:** local bone space `BoneRole::Head` (in centimeters Jivat).
  - **Why Local Space:** when running, jumping and sharp turns of the camera / character, the roots do not shake at all relative to the skull, and the force of inertia we control clearly two coefficients of `inertiaLinear ∈ [0.4..0.7]` and `inertiaAngular ∈ [0.35..0.65]` with a strict restriction of `maxAccelCmS2 = 1500` and `maxAngVelRadS = 10`.
  - When teleporting (`|Δpos| > 150 см`), a sharp change of posture (`Δangle > 90°`), when changing a helmet or leaving `Tier 2` in `Tier 0/1`, the `RESET` → `curr = prev = rest` (flag is displayed zero chance of explosion).
- **1 flow = 1 guide strand** (`layout(local_size_x = 64)`), all `k ≤ 16` points in the local register array (0 barriers, equally fast on Vulkan and Apple Metal):
  ```text
  dt = min(frameDt, 1/30 s) / substeps    // substeps: 4 (Tier 0), 2 (Tier 1)
  prevFramePos[j] = currPos[j]            // для TAA motion vectors

  for step in 0..substeps-1:
    for j in 1..k-1:
      1. Интегрирование (Verlet + демпфирование):
         vel = (p[j] - pPrev[j]) * (1.0 - damping(wetness))
         acc = gravityLocal(wetness) + windLocal(j, t) + inertiaLocal(j)
         pPrev[j] = p[j]
         p[j] += vel + acc * (dt * dt)

      2. Local Shape Constraint (XPBD — держит силуэт причёски):
         // цель строится в локальном базисе родительского сегмента (или от rest-позы у корня)
         wShape = stiffness(j) * mix(1.0, 0.75, wetness)
         p[j] = mix(p[j], targetRestPos[j], wShape)

      3. Distance Constraint (FTL — Follow-the-Leader, жёсткая длина):
         dir = p[j] - p[j-1]
         d = max(length(dir), 1e-4)
         corr = dir * (1.0 - restLen[j] / d)
         p[j] -= corr
         pPrev[j] -= corr * ftlVelocityDamp    // 0.35 — гасит лишнюю энергию FTL

      4. Коллизии с 6 аналитическими капсулами (в пространстве Head):
         for cap in 0..capsuleCount-1:
           projectPointOutsideCapsule(p[j], cap.a, cap.b, cap.radius)
  ```
- **6 analytical capsules `SkeletonProfile` / `BoneRole`:**
  1. `Head` (the skull sphere, always at the beginning of the local system - does not allow hair to fall into the face / back of the head).
  2. `Neck` (from `Neck` to `Head`).
  3. `Chest` / `UpperChest` (chest and upper back - keeps long hair and tail from penetrating the back).
  4. `LeftClavicle → LeftUpperArm` (left-hander).
  5. `RightClavicle → RightUpperArm` (right-hander).
  6. `Collar / Back` (armour-collar; the radii of the 3–5 capsules automatically increase by `armor.collar_pad_cm` / `armor.shoulder_pad_cm`).
- **Interpolation of render rows (in `hair_strand.vert`):**
  - For the movable strand `j` point:
    - `d0 = guideCurr[g0][j] - guideRest[g0][j]`, `d1 = guideCurr[g1][j] - guideRest[g1][j]`;
    - `delta = mix(d0, d1, w)`;
    - **Wet sticking (*wet clumping*):** with `wetness > 0` point is further shifted to `0..35 %` main-axis `g0` (`clumpPull = wetness * 0.35 * tipWeight`), visually collecting hair in heavy wet strands - just like in the GTA 6;
    -  `prevDelta` is also considered to be `guidePrev` by `prevPos`  `motionResidual()`.
- **Physics levels (Tiered Simulation):**

| Tier | Conditions | Substeps | Capsules | Frequency | Expected price for 1 NPC (RTX 3080) |
|---|---|---:|---:|---|---:|
| **Tier 0** | Hero or NPC `< 5 м` in the frame | 4 | 6 | frame | `~0,03–0,05 мс` |
| **Tier 1** | Visible NPC `5–12 м` | 2 | 4 | each frame (or 30 Hz with interpolation) | `~0,01–0,02 мс` |
| **Tier 2** | `> 12 м`, fustum-free `hide_hair: all` | 0 | 0 | switched off | **`0,000 мс`** |

---

### 4.5. Configuration format, helmets and Modkit SDK v2.0

Single declarative block `hair` (supported and in `characters/characters.json` Gothic IIand `data/npcs.json` Modkit SDK v2.0):

```json
"hair": {
  "groom": "hair/hero_ponytail.groom",
  "ramp": "hair/ramps/dark_brown.png",
  "cap": "hair/hero_ponytail_cap.glb",
  "physics": {
    "preset": "ponytail",
    "stiffness": 0.65,
    "damping": 0.08,
    "wind_scale": 1.0,
    "wet_clumping": 0.35
  }
}
```

Armor/headgear in the (armor manifest / `data/items.json`):
```json
"hair_rules": {
  "hide_hair": "all",
  "collar_pad_cm": 1.5,
  "shoulder_pad_cm": 2.5
}
```
- `hide_hair`: `"none"` (open head), `"crown"` (cap/hood – hides the `HairCrown`/`HairShort`, leaves `Beard`/`Stubble` and, if desired, lower `HairDynamic`), `"all"` (closed helmet – disables both render and hairstyle physics, leaving behind a closed helmet `0 мс`).

### Switches and debugging
- `JIVAT_HAIR_V2=0` — temporary rollback to the previous `GRM1` (path during the migration period, prior to removal `GRM1`).
- `JIVAT_HAIR_PHYSICS=0` — switching off GPU physics (for paired measurements and clips "statics | physics").
- `JIVAT_GROOM_LOD=<px>` — target width of strands fusion on the screen (by default `0.5` on Vulkan, `0.65` on the screen Metal; `0` — disconnect LOD).
- `JIVAT_HAIR_DEBUG=1|2|3|4`:
  - `1` — stained color (as now);
  - `2` — zone (`Rigid` blue, `SkinAttached` green, `Simulated` orange + rendering of the zone guide strands);
  - `3` —  2D-LOD card (color = `stride` segments and strand proportion / transition boundary `Cap Mesh`);
  - `4` — 6 collision capsules over the skeleton.

---

## 5. Step-by-step implementation plan (Phase H0–H4)

Each phase is given to a separate PR, has rigid autotests (including Metal and Vulkan without Gothic files) and paired visual acceptance on clips.

### Phase H0 - Format `GRM2`, Vertex-Pulling SSBO, 2D-LOD and `Cap Mesh`
**Action:**
-  `GRM2` (`groom_export.py --v2` + `Cap Mesh` auto generation from strands) and loader in `platform` (`common/graphics/hair/*`) with saving reading `GRM1`.
- Vertex-pulling SSBO (16 B/point, 0 IBO), group-by-group LOD (`stubble / beard / hair`), segment LOD (`stride 1 → 2 → 4`), dithered cross-fade in `Cap Mesh` on `8–11 м`, shadows with `Cap Mesh` further than `8 м`, `hairRoughnessLod(wider)` in `hair_brdf.glsl`.
- Translation of the mounting to `MdlVisual` to `BoneRole::Head`.

**Acceptance and budget of measurements:**
- CPU- `gothic-groom-test` contract ( `GRM1`/`GRM2`,  `fp16` packaging with `< 0,05 мм` accuracy, calculation of 2D-LOD and group thresholds).
- Alive GPU-contract `gothic-hair-render-test` (Metal + Vulkan without Gothic files  `GRM2` render on `0,4 / 1,5 / 4 / 12 м`, check the transition to `Cap Mesh`).
- Measurement `scripts/perf.sh face face-far` (Ryzen RTX 3080 + Mac M1 Pro; **budget:** 3  1 is the `GRM1`, `GRM2` without `Cap`, `GRM2` complete, ≤ 10 min queue `gq`).
- Clip of the `hair-lod.bench` (`0,4 → 12 м` and back) no sharp jumps in LOD, VRAM `≤ 14 МБ`, Mac `≤ 1,5 мс` in the face.

###  H1 phase – Mimic binding of beard and mustache (`Skin Attachment` to `FaceRig`)
**Action:**
- Export of `(triId, u, v)` and `TBN_rest` barycentrics relative to `GltfHeadMesh` logic grid `groom_export.py --v2`.
-  `FaceRig` (`common/graphics/mesh/facerig.*`): Update to the `activeFaceTris` (curr + prev) immediately after ARKit 52 + `correctives` + `SpeechFace`.
- Application of `SkinAttached` in `hair_strand.vert` + Fair `prevPos`  `motionResidual()`.

**Acceptance and budget of measurements:**
- Unit- `gothic-facerig-test` tests (point movement when opening the jaw `jawOpen` + `correctives`, rest invariant `diff == 0`).
- Close-up video of `speech-face-clip.bench` (1 run, ≤ 5 min): mustache, beard and bristles synchronously go behind lips and chin without tears and artifacts TAA.

### Phase H2 — GPU-physics Guide Strands (`hair_sim.comp`) + 6 capsules `BoneRole` + `WorldWind`
**Action:**
- Generation of guide strands and `(g0, g1, w)` weights in `groom_export.py --v2` (32–64 for hero tail 128–384 for long hair).
- Construction 6 collision capsules in space `BoneRole::Head` from `Skeleton::findRole` (works on and on `BIP01`and UE/MPFB/Mixamo/VRM).
- Compute- `shader/hair/hair_sim.comp` (XPBD + FTL + local stamped inertia + `WorldWind` + Tier 0/1/2 + teleport reset + double buffering `guideCurr/guidePrev`).
- Interpolation of mobile render rows and accurate `outMotion` in `hair_strand.vert`.

**Acceptance and budget of measurements:**
-  `gothic-hair-physics-test` (Metal + Vulkan): Maintaining segment lengths (`< 0,1 %`), absence of departure at teleport 10 m and `dt = 0,2 с`, lack of penetration into 6 capsules, `0 мс` on the Tier 2.
- Motion clips (2 run, ≤ 10 min): running / sharp turns / jumps / wind from the back and side on the hero (tail) + on the test long hairstyle NPC (including in the case of the scalp standalone `ashvale_demo`).
- Measuring the price of physics: `≤ 0,05 мс` GPU per hero (`Tier 0`), `0 мс` CPU.

###  H3 phase – Wetting (`Wetness` + RT shelter) and fine-tuning of antialiasing ("pigtail" on 3 m)
**Action:**
-  `npcHairWetness` bundle with `Renderer::wetness`, RT/Jolt cover overhead and submersion (`wet_surface` remains 0 ms in dry weather).
- Wet shading/gloss in `hair_brdf.glsl` (via `outOrm.a` and `wetHairAlbedo`) + *wet clumping* and weighting in `hair_sim.comp`.
- Disassembly and elimination of ripples "with a" pigtail on 3 m under TAA (hash phase by local strand coordinate, `hairRoughnessLod` setting, verification of the hash phase reactive mask / `motionResidual()`).

**Acceptance and budget of measurements:**
- Couple clips (2 run, ≤ 8 min): "Dry | rain shower in the open air | under canopy (dry hair) | out of the water" + `0,4–5 м` pass without "tailtailtail".

###  H4 phase – General library of hairstyles (crowd instantiation), helmets and Modkit SDK v2.0
**Action:**
- The division of the Asset `GRM2` (total read-only SSBO in `Resources`) and NPC (`HairInstance`: buffer `guideState`yours `ramp`/tint, its own matrix and `wetness`).
- Support for `hide_hair: none|crown|all` and `collar_pad_cm`/`shoulder_pad_cm` capsule indentations on armor and helmets (`ARMOR_PAL_H`, `ARMOR_DJG_H`, etc.).
- Section `"hair"` in `data/npcs.json` (Modkit SDK v2.0) and integration into `character-tool`.

**Acceptance and budget of measurements:**
- Crowd stress test (25–30 NPC with hairstyles on the market 2 run - RTX 3080 and Mac M1 Pro, ≤ 10)min total `≤ 1,8 мс` GPU and `≤ 0,15 мс` CPU on RTX 3080, `60+ FPS` on Mac.
- Mandatory gates of layers and regression: `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` on Ryzen (pure `strace`, `forbidden_paths: []`), `gothic-ashvale-demo-contract`, `scripts/check_ashvale_visual.py`, `SCENARIO=load_rewind`, `engine_layers.py`, `debt.py`, `large_files.py`.

---

## 6. Risks and decisions taken (2026-12-01)

1. ** Metal profile by default (Mac M1 Pro) – accepted 2026-12-01:** to keep 60+ FPS in the market with a crowd on Metal, a more aggressive approach is used `GROOM_LOD` (`0.8` vs. `0.5` on RTX) and shadows `Cap Mesh` for all NPC, except for the hero/interlocutor.
2. **Total G buffer vs. separate compute rasterizer – adopted 2026-12-01 (total G buffer + optional Ultra backend later):**
   - In the H0–H4 stages, we remain in general G buffers (vertex-pulling SSBO + hashed alpha  per-vertex motion vectors + `hairRoughnessLod(wider)` + Stable local hash phase).
   - **Why:** A common G buffer saves integration with all Jivat (VSM, hundreds of omni lamps, GI samples, RT reflections, fog, DoF), work equally Vulkan and Metal (without 64- bit atoms and no bit atoms 300–600 MB screen OIT buffers) and saves ~1–2 month of development.
   - **A backup path without alteration:**  `GRM2`, `Skin Attachment` and `hair_sim.comp` are completely orthogonal to the rasterization method. If after H3 on the 0,4–5 m ride clips on RTX there is still noticeable noise / ripples of thin edges A separate compute rasterizer (Frostbite/idTech level) can be added later as PC/Vulkan Ultra mode over the same buffers `GRM2`.
3. **Reference long hairstyle for testing physics (Phase H2) – accepted 2026-12-01:** add one reference long loose NPC hairstyle to `character-tool` / `ashvale_demo` to take the H2 phase on two hairstyle classes at once - the short tail of the Nameless and long curls with shoulder and back collisions.
4. **Collisions of bits with `feat/skin-wrinkle-maps`:** `#1948` frozen `origin/main` (`f82360cf5`); implementation `GRM2` no longer takes up new bits `BK_*` and GBuffers, working on top of existing `GBufHairBit` and isolated from `emissiveMeshGlow`/`Skin SSS`/`Wrinkle Maps`.

---

## 7. Implementation journal

###  H0 phase – implemented by 2026-12-01 (macOS / Apple M1 Pro Metal checked)

**Implemented features:**
- **Format and CPU core (`platform`):** `Jivat/common/graphics/hair/{hairformat.h,hairformat.cpp,hairlod.h}` —  `GRM2` (`16 Б/точку` in `fp16` relative to the center of the head + `8 Б/прядь`, without VBO and IBO), transparent upgrade of `GRM1`, separate groups (`HairCrown`, `HairDynamic`, `HairShort`, `Beard`, `Stubble`, `Brows`), group-by-group quenching thresholds, segmental LOD (`stride 1|2|4` with the `k-1`), switching to `Cap Mesh` (`8–11 м`), `HairLod::roughnessLod` and encoding to `outOrm.a ∈ [0.55..0.99]`.
- **GPU-pipeline vertex-pulling (`platform`):** `Jivat/shader/hair/{hair_common.glsl,hair_strand.vert,hair_strand.frag,hair_shadow.vert,hair_shadow.frag}`, `Jivat/common/graphics/hair/{hairasset.*,hairrenderer.*}` — shared `HairAsset` in `Resources::hairAssetCache`, `HairRenderer` in `WorldView` (with automatic `Cap Mesh` control, early z-test after `visuals.drawGBuffer`, rare `drawShadow` shadows, honest per-vertex motion vectors `outMotion` and wet darkening).
- **Light and integration (`platform` + `rpg`):** `hairDecodeRoughness(orm.a)`  `common.glsl`, `hair_brdf.glsl`, `direct_light.frag`, `light.frag` (inversely compatible with `orm.a == 1.0 → 0.40`, isolated from the `emissiveMeshGlow`); connecting to `MdlVisual` via `BoneRole::Head` with a switch `JIVAT_HAIR_V2=0`.
- **Offline tool:** `character-tool/src/character_tool/head/hair/groom_export.py` received the `--v2` (Native Export `GRM2`) flag and `--cap <cap.glb>`.

**Checks on macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **385/385** checks passed (accuracy `fp16`/`oct16`, round-trip `GRM2`, upgrade `GRM1`, budget `≤ 13 МБ` on 747k points, full matrix 2D-LOD and `orm.a`).
- `gothic-hair-render-test`: **21/21** checks passed without the Gothic base on the real `WorldView` + `Renderer` (Metal, `skin sss = on`, `rain wetness = on`, `parallax = on`, `taau`):
  - `0.55 м`: `groups=3, strands=730, tris=18 962, cap=0, diff_vs_bg=38.63`;
  - `2.0 м`: `groups=2` (`Stubble` paid-off), `strands=194, tris=1 452` (**−13× triangle**);
  - `5.0 м`: `groups=1` (`Beard` paid-off), `strands=71, tris=568` (**−33× triangle**);
  - `12.0 м`: `groups=0, strands=0, tris=0, cap=1` (`Cap Mesh` active);
  - `wetness=1.0` on `0.55 м`: `diff_vs_dry=14.09`;
  -  5 frames glued visually outside (git: `.bench-out/hair-h0-mac/hair_render_strip.png`).
- Layers and assembly: `engine-platform-link` (**25/25** `platform`), `engine-rpg-link` (**26/26** `platform`/`rpg`), `EngineLayerGuard` (**462 `platform` + 306 `rpg`**), `ZenKitGuard` (**561 TU**), `Gothic2Notr` — **0 errors/precautions**; `scripts/check.py run` (**36/36**), `engine_layers.py check` (0 new violations,) `debt.py check` (0 growth of hot files), `py_compile groom_export.py` - purely.
- Alive e2e on Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**The base cache hasn't changed.

**Checks on Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`, `tree HiZ history=1`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835** ) **1 488** of tracks under inspections `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **385/385** check-ups passed.
- `gothic-hair-render-test`: **21/21** check-ups passed (`0.55 м`: `groups=3, strands=1 121, tris=29 756, cap=0, diff=38.42`; `2.0 м`: `groups=2, strands=296, tris=4 304` — **−6,9×**; `5.0 м`: `groups=1, strands=100, tris=800` — **−37,2×**; `12.0 м`: `0` triang. + `Cap Mesh`; `wetness=1.0`: `diff_vs_dry=13.47`).
- `engine-platform-link`, `engine-rpg-link`: passed.

###  H1 — Skin Attachment (beard/bristles/eyebrows tied to `FaceRig`) – implemented 2026-12-01

**Implemented features:**
- ** `GRM2` format and module `HairSkin` (`platform`):** `Jivat/common/graphics/hair/{hairformat.*,hairskin.h,hairskin.cpp,hairlod.h}`:
  - section of active triangles `skinTris` (`HairSkinTri`: `v0, v1, v2` in the `GltfHeadMesh::mesh.positions`, back-to-compatible `GRM2` booting at `skinAttachCount == 0` and saving at `share < 1.0`);
  - binding to the nearest skin triangle (`HairSkin::bindToHeadMesh` with 3D-network 1 cm, Erickson's exact `closestPointOnTriangle` algorithm, excluding parts of the eyes / teeth / tongue / eyelashes and compacting unique triangles);
  - quantum `HairSkin::computeTriTransform` / `HairSkin::evaluate` score in `HairSkinTriGpu` (`48 Б/треуг.`, `dA/dB/dC` + canonical quaternion of rotation orthonormalized `F1 · F0ᵀ` base with `qw >= 0`, bit-precise identity at rest).
- **GPU-pipeline and shadows (`platform`):** `Jivat/shader/hair/{hair_common.glsl,hair_strand.vert,hair_shadow.vert}`, `Jivat/common/graphics/hair/{hairasset.*,hairrenderer.*}`:
  - dynamic SSBO `skinSsbo[fId]` (binding 5) with 4 state logic `skinCurr`/`skinPrev` (0 B loading alone 1× loading while holding facial expressions, accurate transition of `prev -> curr` for TAA motion vectors and return to rest);
  -  `hairApplySkinAttach` in `hair_strand.vert` (tangent, normal and `localPosPrev` position for `outMotion`) and `hair_shadow.vert` (synchronous beard/whistle shadows);
  -  `JIVAT_HAIR_SKIN_ATTACH=0` switch for A/B check.
- **Integration with `FaceRig` and exporter:** `FaceRig::{logicalPositions,restPositions}` (`common/graphics/mesh/facerig.h`), auto-binding old `GRM1` when loaded into `Resources::loadCharacterHairAsset` / `HairAsset::load`, synchronization to `MdlVisual::updateFace`, offline `--head <head.glb>` baking to `character-tool/src/character_tool/head/hair/groom_export.py`.

**Checks on macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **423/423** checks passed (including `packBaryUV`, `closestPointOnTriangle`, 90° turn + transfer + degenerate triangle, etc. exception `left_eye`, `GRM2` round-trip with `skinTris` with `share=1.0` and `0.5`, `HairSkin::evaluate`).
- `gothic-hair-render-test`: **31/31** checks passed on real `WorldView` + `Renderer` (Metal): when lowering the jaw on `−10 см` by `Y` (with a fixed head bone) `skinActive=1, skinTris=2`, the beard centroid shifted downwards to **+27,0 px** (`rowRest=119.97 -> rowJaw=147.00`, `diff=6.19`), following `clearSkinDeformation()` `skinActive=0` and a return to rest (`rowClear=119.71`, `diff_vs_rest=2.10`);  7 frames glued visually outside (git: `.bench-out/hair-h1-mac/hair_render_strip.png`).
- `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard`, `ZenKitGuard`, `Gothic2Notr`, `engine_layers.py check` (0 violations,) `debt.py check` (0 growth hot files), Python self-test `groom_export.py` assistants – passed.
- Alive e2e on Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**The base cache hasn't changed.

**Checks on Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`, `tree HiZ history=1`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 488** path `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **423/423** check-ups passed.
- `gothic-hair-render-test`: **31/31** check-ups passed (`skin_jaw`: `skinActive=1, skinTris=2, rowRest=117.71 -> rowJaw=146.76` (**+29,05 px**), `diff=4.97`; `skin_clear`: `skinActive=0, rowClear=118.14, diff_vs_rest=1.23`).
- `engine-platform-link`, `engine-rpg-link`: passed.

###  H2 — GPU Guide Strands (`hair_sim.comp`) + 6 capsules `BoneRole` + `WorldWind` - implemented 2026-12-02

**Implemented features:**
- ** `GRM2` format and module `HairPhysics` (`platform`):** `Jivat/common/graphics/hair/{hairformat.*,hairphysics.h,hairphysics.cpp,hairlod.h}`:
  - the backward-compatible section of the guides `HairGuideDesc` (`16 Б`) + `HairGuideRestPoint` (`16 Б`, `k <= 16`) in `GRM2` (`guideCount` + flag `bit 1`);
  - `HairPhysics::generateGuides`: selection of farthest-point guides by roots, smooth attenuation of `(1 - t)^2.5` stiffness, binding of all render rows to 2 by the nearest guides `(guide0, guide1, guideWeight, clumpRadius)`;
  - `HairPhysics::buildCapsules`: 6 analytical capsules (`Head`, `Neck`, `Chest`, `L/R Shoulder`, `Collar`) in local space `BoneRole::Head` via `SkeletonProfile::find` (operates on `BIP01`, UE/MPFB, Mixamo, VRM) with account `collarPadCm`/`shoulderPadCm`;
  - `HairPhysics::buildFrameParams`: local gravity (`+35 %` on wet hair), wind speed `WorldWind` (`SceneGlobals::worldWindVelocity()`), linear and angular inertia (`1500 см/с²`, `10 рад/с`), `RESET` at start, teleport (`> 150 см` / `> 90°`), rewind and wake from Tier 2; thirting Tier 0 (`< 6 м`, 4 step) / Tier 1 (`6..15 м`, 2 step) / Tier 2 (`> 15 м`, 0 dispatch/ 0 ms GPU); switcher `JIVAT_HAIR_PHYSICS=0`.
- **GPU Compute-renderer (`platform`):** `Jivat/shader/hair/{hair_sim.comp,hair_common.glsl,hair_strand.vert,hair_shadow.vert}`, `Jivat/common/graphics/hair/{hairasset.*,hairrenderer.*}`, `worldview.*`, `renderer.cpp`, `mdlvisual.cpp`:
  - `hair_sim.comp`: 1  = 1 stream guide in registers (`k <= 16`, 0 shared memory, 0 barriers) Verlet + relative aerodynamic drag of `k_drag · (v_air − v_hair)` with the indirect phase gust + XPBD local shape restriction + FTL with precise length restoration along the tangential plane of the capsule and second pass at the junctions of the capsules;
  -  3 slice SSBO `guideStateSsbo` (`currPos`, `prevSubstepPos`, `prevFramePos`) on NPC + General per-frame `simParamsSsbo[fId]`;
  -  `wview.simulateHair(cmd, fId)` call in `Renderer::recordFrame` before G buffer and shadows; interpolation of deltas 2 guides, *wet clumping*, tangent recalculation and exact `outMotion` in `hair_strand.vert` + synchronous shadows in `hair_shadow.vert`;
  - offline baking of `--guides <N> [--tip-stiffness <v>]` guides in `character-tool/src/character_tool/head/hair/groom_export.py`.

**Checks on macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **684/684** passed (including `generateGuides`, round-trip `GRM2` with guides, 6 capsules `BIP01`, teleport 10 m, `dt=0,2 с` valve and Tier 0/1/2).
- `gothic-hair-physics-test`: **20/20** checks passed on real `WorldView` + `Renderer` (Metal, reference long hairstyle 128×16 / 30 cm + 6 capsules `BoneRole`):
  - frame 0 `RESET`: `maxErrCm = 0.000`;
  -  `8 м/с +Z`: `tipShiftZ = +6.36 см`, **`maxLenErrPct = 0.000048 %`** (`< 0.1 %`), `minCapClearCm = 0.000`, shifting centroid on the screen **−9.5 px** (`159.44 -> 149.93`);
  -  `8 м/с +X` wind directly into the torso/shoulders: `minCapClearCm = −0.00098 см` (`< 0.01 мм`, 0 visible penetrations);
  -  `dt = 0.2 с` jump and teleport `10 м`: stable, `teleport maxErrCm = 0.000`;
  - tearing: `T0_inst=1`, `T1_inst=1`, `T2_inst=0, T2_guides=0` (0 dispatch);
  - 4-the frame line is checked visually (outside git: `.bench-out/hair-h2-mac/hair_physics_strip.png`).
- `gothic-hair-render-test`: **31/31** passed without regression H0–H1; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard` (469 `platform` + 306 `rpg`), `ZenKitGuard` (564 TU), `Gothic2Notr`, Python self-test `groom_export.py --guides` — purely.
- Alive e2e on Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**The base cache hasn't changed.

**Checks on Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`, `tree HiZ history=1`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 488** path `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **684/684** check-ups passed.
- `gothic-hair-physics-test`: **20/20** check-ups passed (`reset=0`, `crosswind`: `tipShiftZ=+6.28 см`, `maxLenErrPct=0.000048 %`, `minCapClearCm=0.000`, `colCalm=159.24 -> colWind=150.24`; `torso_wind`: `minCapClearCm=−0.00141 см`; `teleport(10m)=0`; `T2_inst=0, T2_guides=0`).
- `gothic-hair-render-test`: **31/31** checks passed without regression; `engine-platform-link`, `engine-rpg-link` — ok.


###  H3 phase – Wetting (`Wetness` + shelter + water), wet shine and antialiasing at 3 m – implemented 2026-12-02

**Implemented features:**
- **Time-lapse hair wetting NPC (`platform`):** `Jivat/common/graphics/hair/hairwetness.h`, `hairrenderer.{h,cpp}`, `worldview.{h,cpp}`, `renderer.cpp`, `mdlvisual.cpp`:
  -  `Renderer::wet` (`Wetness::State`, including `[INTERNAL] rainWetness`, `JIVAT_RAIN_WETNESS`,  `rain`/`wet` and `worldRainIntensity()`) benches with each instance `HairRenderer`;
  - check of shelter over the head `HairRenderer::setShelter` (3 static beam `DynamicWorld::rayStatic` up and with displacement 35 cm for a smooth transition under the eaves, cache `0,25 с` / `25 см`; in dry-weather — **strictly 0 rays and 0,000 ms**);
  - immersion in water from `MdlVisual::updateAnimation` (`isDive() -> 1.0` per `0,25 с`, `isSwim() -> 0.9` per `1,5 с`), drying faster in the open sun (`45 с`) than in the shade/under the roof (`75 с`); switcher `JIVAT_HAIR_WETNESS=0`.
- **Wet Marschner/Karis and shine under cloudy skies/samples:** `Jivat/shader/{common.glsl,lighting/hair_brdf.glsl,lighting/ambient_light.frag,lighting/rt/probe_ambient.frag}`:
  - `hairWetHint(roughness)` ( `0` for all dry hair and `orm.a == 1.0`, `1` cards `roughness = 0.22`);
  -  `hair_brdf.glsl`: smoothing the cuticle tilt (`×0,55`), increased glossy `R` (`×1,35`) glare and fading of internal `TRT` (`×0,60`) on wet hair;
  -  `ambient_light.frag` and `probe_ambient.frag`: Sliding wet glare of water film (`F0 = 0,032`) from the sky outside and from warm GI samples indoors in (the rain and when out of the water, hair shines even when the sun is hidden by clouds; on dry hair 0 additional calculations).
- **Elimination of ripples by "tailtailtail" at 3 m under TAA:** `Jivat/common/graphics/hair/hairlod.h`, `Jivat/shader/hair/{hair_common.glsl,hair_strand.vert,hair_strand.frag}`:
  - 2D-lattice-shift `interleavedGradientNoise(gl_FragCoord.xy + ignShift)` each strand (breaks the diagonal beat IGN parallel 1-px with ribbons) + golden step `taaFrame % 64` only `VF_TAA != 0`;
  - a roughness filter for the full aliasing coefficient `aliasRatio = max(wider, drawnW / hairW)` (works with `GROOM_LOD=0`, retains a clear glare in the face `aliasRatio <= 1.5` and smoothly filters `1,2–4 м`);
  - remote compression of the `strandId` (`hairStrandIdFilter` → `0.5` on `3 м`), removing the interpixel "zebra" from the `HairShiftVary`;
  - debugging modes `JIVAT_HAIR_DEBUG=2` (Rigid/Skin/Sim zones) and `4` (wet map).

**Checks on macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **721/721** inspections passed (including `HairWetness` dry/rain/roof/water/sun and `HairLod::{roughnessLod,strandIdFilter,wetHintFromRoughness}`).
- `gothic-hair-render-test`: **41/41** checks passed on the real `WorldView` + `Renderer` (Metal):
  - dryly: `shelterQ=0`, `wetInstances=0`, `w=0`;
  - rainfall: `w=1`, `shelterQ=1`, `diff_vs_dry=12.77`;
  - rainfall: `w=0`, `diff_vs_dry=1.30`;
  - scuba diving and exit: `submerged=1.0 -> afterExit=0.945`, `diff_vs_dry=12.70`;
  - stability TAA on `3.0 м`: **`frameDiff=0.242`** (iz 255);
  - 9-the scaling is visually verified outside (git: `.bench-out/hair-h3-mac/hair_render_strip.png`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `ZenKitGuard` (566 TU), `Gothic2Notr`, `engine_layers.py check` (0) `debt.py check` (0 of debt growth) – purely.
- Live e2e on Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**.

**Checks on Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `reflections=rt`, `skin sss=on`, `rain wetness=on`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 489** path `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **721/721** check-ups passed.
- `gothic-hair-render-test`: **41/41** check-ups passed (`wet_rain_open`: `w=1, shelterQ=1, diff=12.63`; `wet_rain_roof`: `w=0, diff=1.15`; `wet_water`: `submerged=1 -> 0.945, diff=12.67`; `aa_3m`: **`frameDiff=0.148`**; `skin_jaw`: `+32.8 px`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link`, `engine-rpg-link` — ok.

###  H3.5 phase – Visual quality pass (face density, cylindrical profile, root/tip cone, Dual Scattering) – implemented 2026-12-02

After watching the first living 1080p-Shoots in Khorinis on Metal TAAU revealed 3 the causes of the "rare and hard" hair at the portrait distance (`0,4–1,2 м`):
1. Inland altitude TAAU on Mac (`959 px` instead `1918 px`) together with the merger threshold `targetMergePx = 0.8` throw away `76–87 %` strands even in `0,4–0,7 м` and inflated the remaining in `4–7×` ("pasta and" bristles points).
2.  `hairShade(reach) = 0.22 + 0.78 * reach` linear self-shading painted the gaps between strands in a cold gray-black color instead of warm pigmented multiple scattering as in the case of the (scattering Cycles).
3. The flat rectangular coating of the tape (`cover = 1.0` to the very edge) and the uncut root gave a rigid "brush" line of growth.

**Implemented features:**
- **Portrait Density Threshold 2D-LOD (`platform`):** `Jivat/common/graphics/hair/hairlod.h`:
  - basic `targetMergePx` on Metal downgraded `0.8` up to `0.65` (on Vulkan preserved `0.5`);
  - near the face (`distM < 1,8 м`) there is a smooth tightening of the fusion threshold (`nearBlend = clamp((distM - 0.5) / 1.3, 0, 1)`, `effMergePx = targetMergePx * (0.30 + 0.70 * nearBlend)`) and additional `×0,55` multiplier for facial hair (`Beard`/`Stubble`/`Brows`): in the portrait (`0,4–0,6 м`) even on Metal TAAU paint `85–100 %` strands (`wider ≈ 1.0`),  `2,0 м` is completely preserved the previous crowd compression.
- **Cylindrical profile, narrowing of the root/tip and soft entry into the skin:** `Jivat/shader/hair/{hair_strand.vert,hair_strand.frag}`:
  - `outAa`/`inAa` extended `vec4(effRandId, attachMode, side, tipWeight)`;
  - geometric narrowing at the root (`0.68..1.0` on the first `9 %` length, `0.85..1.0` for the bristles) and the tip (`1.0..0.42` on the last `28 %`), plus soft dissolution of the coating at the outlet of the skin (`rootAlpha: 0.38..1.0`, for bristles `0.78..1.0`) and the tip (`tipAlpha: 1.0..0.48`);
  - cylindrical section profile with preservation of mass (`hairW * 1.18` in the top shader + `cylProf = sqrt(max(1.0 - 0.80 * c2, 0.0))` in the fragment), light microcylindrical slope of normal along the width of the tape (`cylTilt = 0.26`, fades to `3 м`) and smooth darkening at the scalp itself (`mix(0.78, 1.0, smoothstep(0.0, 0.22, tipWeight))`).
- **chromatic Dual Scattering:** `Jivat/shader/common.glsl`, `shader/lighting/{hair_brdf.glsl,direct_light.frag,light.frag,ambient_light.frag,rt/probe_ambient.frag}`:
  - `hairMultiScatterTint(linearAlbedo, reach)` replaces the gray linear shading with warm pigment-saturated multiple scattering in the back of the (hairstyle energy safe from black to gray hair);
  - 8- `hairBrdf(..., roughness, reach)` shares the occlusion of the outer glare of the `R` (`mix(0.10, 1.0, reach²)`, removes "white dandruff" in the) slits and warm internal `TT`/`TRT`/repeated filling; the same for the sky and GI samples in `ambient_light.frag` and `probe_ambient.frag`.
- **Determinism of tests `volumetricClouds`:** `Jivat/tests/hair_render_test.cpp` captures `JIVAT_VOLUMETRIC_CLOUDS=0` in `Fixture` and checks `wet_rain_roof` over `centerMeanDiff` so that floating storm clouds do not shift the background of the test patch.

**Checks on macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **724/724** checks passed (including 3 new Metal portrait density threshold checks against compression by the `2,5 м`).
- `gothic-hair-render-test`: **42/42** checks passed (`close 0.55m`: `2142/2200` strands / `50 168` tris; `mid 2.0m`: `212` / `1 524` (−33×); `far 5.0m`: `71` / `568` (−88×); `cap 12.0m`: `0` tris + `cap=1`; `wet_rain_open diff=14.96`; `wet_rain_roof meanDiff_vs_open=12.69, meanDiff_vs_forced_dry=0.13`; `aa_3m frameDiff=0.200`; `skin_jaw`: `+27.9 px`, `skin_clear diff=1.68`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard` (480 `platform` + 306 `rpg`), `ZenKitGuard` (568 TU), `Gothic2Notr` — purely.
- Live reshoot in Khorinis 1080p (`hero-head-3a-mark3`, `58 650` strands / `11,8 МБ` VRAM, 10 frames + clip 144 frame outside git: `.bench-out/hair-h35-khorinis/`, gluings "Was | Became": `compare-front-before-after.png`, `compare-back-before-after.png`): soft line growth and whiskey dense bristles and mustache without "dots", disappeared black contours between strands on the back of the head, warm multiple scattering, clear wet shine in the rain, 0 ripples at 3 m.

**Checks on Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `reflections=rt`, `volumetricClouds=on`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 489** path `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **724/724** check-ups passed.
- `gothic-hair-render-test`: **42/42** checks passed (`close 0.55m`: `2200/2200` / `52 000` Tris; `mid 2.0m`: `325` / `4 420`; `far 5.0m`: `100` / `800`; `cap 12.0m`: `0` + `cap=1`; `wet_rain_open diff=13.38`; `wet_rain_roof meanDiff_vs_open=12.86, meanDiff_vs_forced_dry=0.256`; `wet_water diff=13.32`; `aa_3m frameDiff=0.169`; `skin_jaw`: `+32.3 px`, `skin_clear diff=1.17`).
- `gothic-hair-physics-test`: **20/20** (`crosswind tipShiftZ=+6.28 см`, `maxLenErrPct=0.000048 %`, `minCapClearCm=0`, `torso_wind=-0.00141 см`, `teleport=0`, `T2=0`); `engine-platform-link`, `engine-rpg-link` — ok.

###  H3.6 — Forward Log-Transmittance WBOIT, scalp fixation in physics and groams Option A – implemented 2026-12-02

After a detailed zoom of the living 1080p- frames with a new (groom approved by the user **Option A** Raised classic hair combed back with a natural low tail identified) and eliminated 3 root defect:
1. **Pixel placer ("points") on the tail and silhouette:** G-hashed buffer alpha (`discard`) at `0,078 мм` (`cover = 0,02..0,14` vs `0,65 мм` pixel TAAU) discarded `86–98 %` fragments A jump in the `0,45 м ↔ 5 м` depth on the circuit reset the TAAU history every frame.
2. **Piercing the crown inside the skull in the rain:** the scalp points had a hardness of `0,86..0,96` (gravity pulled them ~1,5 cm inside the skull), and straight-chord `wetClump` pulled wet roots down the chord through the convex arch of the skull; plus the center of the sphere of collision of the head went down due to the hanging tail.
3. **Shining strip of forehead in full face:** roots sat on `−1,2 мм` under the skull, the chord of segments dived under the curvature of the forehead, and at a sliding angle, the optical thickness of the first millimeters of roots passed the light skin of the skull.

**Implemented features:**
- **Forward Log-Transmittance WBOIT (`platform`):** `Jivat/shader/hair/{hair_oit.frag,hair_oit_resolve.frag,hair_strand.vert,hair_common.glsl}`, `Jivat/shader/CMakeLists.txt`, `Jivat/common/graphics/{shaders.h,renderer.*,renderer_post.cpp,worldview.*,hair/hairrenderer.*}`:
  - two-pass forward pass after fog and up to `drawEyeMeter` / `drawTranslucent` / `drawTaau`: accumulation in `hairOit.accum` (`RGBA16F`) and optical thickness `hairOit.tau` (`RG16F`, `tau = -log(1 - alpha)`) with a single additive `BlendMode::One, One` (works identically  Metal and Vulkan without Tempest edits and without `discard`), then a full-screen composite of `hair_oit_resolve.frag` over `sceneLinear` with an exact product `reveal = exp(-tau)`;
  - direct physical lighting of hairs in `hair_oit.frag`: Marschner/Karis `hairBrdf` + chromatic Dual Scattering (`hairMultiScatterTint` with depth  `0.22`) shadows + Sun shadows (`hair_oit_vsm.frag` with `-DVIRTUAL_SHADOW` on Vulkan and Cascading `calcShadow` with `Resources::shadowSampler()` to Metal) + Sky + dry keratin (`F0 = 0,044`) and wet (`F0 = 0,032`) shine + up to 4 of the nearest point lamps (`HairInstanceGpu::lightPosR/lightCol`) + Optical sealing of the root zone `tauScale` (`2.25 → 1.28`) and weight priority of the front strands `exp(-relZ * 18)`;
  -  `JIVAT_HAIR_OIT=0` switch for A/B comparison with G buffer rollback (`hair_strand.frag`), where a thin dry keratin sky shine is also added/GI (`ambient_light.frag`, `probe_ambient.frag`).
- **Fixing the scalp and head capsules in physics (`platform`):**
  - `hair_sim.comp`: strong fixation of scalp points (`stiff >= 0.99`) to `rest` in all phases of Verlet /capsules / FTL;
  - `hair_strand.vert`: `wetClump` it is scaled by `mobile = clamp((1 - guideRest.w) * 2.5, 0, 1)` mobility, so wet roots on the skull dome never pull inward;
  - `hairphysics.cpp`: the center of the skull capsule is held on the vault (`std::max(headBboxCenter.y, pHead.y + 2.f)`) even with a long tail.
- **Offline Preset Option A (`character-tool`):** `character-tool/src/character_tool/head/hair/{groom.py,groom_export.py}`:
  - `--style natural-classic` (elevated silhouette of Option A, forehead gap `rad3[:, 0] = ri + 0.6 мм` + `RISE = 0.0055`, cone 135-mm tail with collected tips and thin dark bandage, the pint stiffness of `stiff = 1.0` on the scalp and `0.80 → 0.08` in the tail);
  - `--palette ash-brown`, `--max-wide` exporting `stiff` pinpoint stiffness from `groom.npz` to guides `GRM2`.

**Checks on macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **724/724** check-ups passed.
- `gothic-hair-render-test` (WBOIT)ON: **42/42** checks (`close 0.55m`: `2142/2200` / `50 168` tris; `wet_rain_open diff=9.06`; `wet_rain_roof meanDiff_vs_open=9.01, meanDiff_vs_forced_dry=0.209`; `wet_water diff=8.94`; `aa_3m frameDiff=0.181`; `skin_jaw +29.0 px, skin_clear diff=1.07`).
- `gothic-hair-render-test` (`JIVAT_HAIR_OIT=0`): **42/42** check-up (`aa_3m frameDiff=0.195`, `wet_rain_open diff=14.64`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard` (480 `platform` + 306 `rpg`), `ZenKitGuard` (568 TU), `Gothic2Notr`, `scripts/check.py run` (12/12), `engine_layers.py check` (0) `debt.py check` (0 of debt growth) – purely.
- Live reshoot in Khorinis 1080p (`hero-head-variant-a`, `75 530` strands / `16,4 МБ` `GRM2`, outside git: `.bench-out/hair-wboit-v3/`, `zoom-ponytail-before-after.jpg`, `zoom-forehead-before-after.jpg`, `compare-concept-vs-ingame.jpg`, video by `08-dry-orbit.mp4`): 0 pixel points on the tail, fully closed line of forehead to face, 0 dips into the skull in the rain.

**Checks on Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `reflections=rt`, `skin sss=on`, `rain wetness=on`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 488** path `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **724/724** check-ups passed.
- `gothic-hair-render-test` (WBOIT ON + VSM `hair_oit_vsm.frag`): **42/42** checks (`close 0.55m`: `2200/2200` / `52 000` tris, `diff=28.87`; `wet_rain_open diff=8.95`; `wet_rain_roof meanDiff_vs_open=8.24, meanDiff_vs_forced_dry=0.316`; `wet_water diff=8.98`; `aa_3m frameDiff=0.150`; `skin_jaw +32.8 px, skin_clear diff=0.585`).
- `gothic-hair-render-test` (`JIVAT_HAIR_OIT=0`): **42/42** check-up (`aa_3m frameDiff=0.173`, `wet_rain_open diff=13.29`, `skin_jaw +32.4 px`).
- `gothic-hair-physics-test`: **20/20** (`crosswind tipShiftZ=+6.28 см`, `maxLenErrPct=0.000048 %`, `minCapClearCm=0`, `torso_wind=-0.00141 см`, `teleport=0`, `T2=0`); `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**) — ok.

### 2026-12-05 — Grey/blond hair and spot torches in `hair_oit.frag`

When Xardas was transferred (`NONE_100_XARDAS`, elephant-silver hair and beard) to GRM2, two physical inaccuracies in the shaders were found, invisible on the dark hair of the hero:
- **`Jivat/shader/common.glsl` (`hairMultiScatterTint`):** the depth of `deep` volume shading was fixed in `0.22` regardless of the brightness of the hair. For light/gray hair without melanin, internal scattering is significantly higher;  `deepBase = mix(0.22, 0.58, smoothstep(0.18, 0.72, luma))` (for dark hair of `luma <= 0.18` character, the value does not change in bitwise).
- **`Jivat/shader/hair/hair_oit.frag`:**
  - Local dot torches are translated from simplified `(1 - d/R)^2` to the exact formula `lighting/light.frag` (`(hairShell(noL) / max(factor, 0.005)) * (1 - factor^2)^2` with knee `scene.lampNearKnee`), so that the hair and beard in the rooms with torches (tower Xardas) catch the same warm light as the skin of the face.
  - The direct sun attenuation for facial vegetation (`isFacial`) is scaled by hair brightness (`mix(0.50, 0.96, smoothstep(0.14, 0.55, fLuma))`): the hero's dark bristles retain `0.50`, and Xardas's gray beard in the sun coincides in brightness and tone with gray hair on his head.
- Checks on macOS (Metal): `gothic-hair-render-test` **48/48**, `gothic-hair-physics-test` **20/20**, `gothic-groom-test` **733/733**; live `xardas-verify-v4` shooting in the tower and in the noon sun of Khorinis - accepted (`reports/content/2026-12-xardas-head/README.md`).
