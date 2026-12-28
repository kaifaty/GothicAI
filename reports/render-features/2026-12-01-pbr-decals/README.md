# Projection PBR decals on top of the world (step D5)

Date: 2026-12-01.
Related plans [peacemaking](../../../docs/world-detail-plan.md) (step D5), [modern-level graphics](../../../docs/graphics-plan.md) (stage 3 "Surfaces").

## Goal

Give the world projection PBR decals without geometry editing and without baking in the texture of the mesh:

- **humidity** under eaves, gutters and at foundations (darkening of porous stone + reduced roughness + soft glare);
- **dirt, soot and soot** in the corners of the alleys, at the forges, hearths and torches;
- **moss, mudspots and stuffed trails** over cobblestone, stone and earth with its own map of normals, AO and roughness;
- **puddles/wet spots** outside the rain (reduced roughness, automatically picking up GI samples and RT `SurfaceRefl`);
- **full participation in modern lighting**: the decals modify the G buffer **up to** `drawWetSurfaces`, VSM shadows, GI samples, spot lamps and `SurfaceRefl`, therefore, they receive all shadows, reflections, indirect light and rain;
- **zero-price in the absence of decals** (`0,000 мс` GPU, `0 Б` temporary VRAM) if there are no visible decals in the radius or the mechanism is turned off (`JIVAT_WORLD_DECALS=0` / `[INTERNAL] worldDecals=0`).

---

## Standard with numbers and other people's decisions

### 1. UE5 DBuffer Decals (standard)

In Unreal Engine 5 (`DBufferDecal`, Epic Games) Delayed PBR decals are divided into two steps:

1. **DBuffer Accumulation**: oriented projection boxes (unit cube, `CullMode::Back` - draw the inner faces so that the camera inside the box does not cut the decal; `ZTestMode::Always`, `ZWrite = false`) reconstruct the position of the pixel from the depth buffer, translate it into the local coordinates of the box `l ∈ [-1, 1]^3`cut off at an angle to the normal surface and edge of the box, and accumulate in 3–4 buffer `RGBA8` hardware-mixing **premultiplied Porter-Duff OVER (`One`, `OneMinusSrcAlpha`)**.
2. **Composite in G-Buffer**: one full-screen pass applies the accumulated DBuffer to the G buffer (albedo, normal, ORM), passing the protected materials skin, (hair, eyes, water, foliage, glowing windows, emitting lights, etc.).

### 2. Reference numbers

| Parameter | Reference (UE5 / AAA) | Choices for Jivat |
|---|---|---|
| Angular attenuation (`dot(N_surf, N_proj)`) | `smoothstep(0.15, 0.55, dot)` (~56°–81°), customizable | By default `smoothstep(0.15, 0.55, dot)` with field `angle_fade` (`0..1`) |
| Attenuation by depth of boxing (`|l.y|`) | `1 - smoothstep(0.55, 1.0, |l.y|)` | Mild decline to the front/back edges of boxing |
| Radius of visibility/cut-off | `40–100 м` (smooth attenuation at the last 20 % of the distance) | Default `60 м` (configurable `fade_dist_cm`,cut off CPU up to GPU) |
| Budget GPU  1440p (RTX 3080) | `< 0,25–0,40 мс` for the city quarter (50–200 of visible decals) | `0,000 мс` with `drawCount == 0`;  `< 0,30 мс` at 64 visible decals |
| Roughness of raw stone vs puddle | Raw stone `0,44–0,54` (without plastic lacquer), puddle `0,05–0,12` | Agreed with `wet_surface.frag`: `damp` `0,46`, `puddle` `0,06`, `moss/grime/soot/mud/wear` `0,78–0,92` |

### 3. The Traps of Others' Realizations

1. **Direct entry in G-Buffer without DBuffer** (as in ours `BloodDecals`):
   - can't mix whole `gbufNormal` (`R32U`);
   - can't read `gbufDiffuse.a` (skin flags/water/leaf/windows) and write `gbufDiffuse` without a copy barrier;
   - only one mixing mode (multiplication) can be used without combining `blend` (moss/mud) and `stain` (raw/soot) in one aisle.
2. **Loss of flag materials in `gbufDiffuse.a`**: grinding the G buffer alpha breaks `SkinSSS`, `GrassContact`, water reflections and window glow.
3. **Overlaying decals on characters and vegetation**: without `GBufSkinBits`, `GBufHairBit`, `GBufEyeBit`, `GBufWaterBit`, `GBufFoliageBit`, `GBufCrownBit`, `GBufWindowBit` and Emission (`0.5 < gbufOrm.a < 0.995`) Damp/Dirt "Sticks" to NPC, Bugs and Water. **Important finding of verification in `ashvale_demo`**: the total 2 (`ATEST`) bit cannot be ruled out, as `Material::loadAlphaFunc` classifies all opaque non--DXT1 PNG/RGBA8/DXT5 landscape and building textures as `AlphaTest`; to protect vegetation and characters with rather specialized G buffer bits.
4. **Wrong transformation of the normal on inclined walls**: if the normal decal is interpreted in the axes of the box without projecting the tangent `T_box` on the plane of the real normal surface `N_surf`, dark seams appear on rounded and stepped surfaces.

---

##  Jivat engine audit and identified limitations

1. ** G buffer formats** (`Jivat/common/graphics/renderer.cpp`, `Jivat/shader/common.glsl`):
   - `gbufDiffuse`: `RGBA8` (`.rgb` — sRGB albedo, `.a` — 8-bit flags of the material);
   - `gbufNormal`: `R32U` (integer octahedron, hardware blending is impossible);
   - `gbufOrm`: `RGBA8` (`.r` = AO, `.g` = roughness, `.b` = metallic, `.a` =  `> 0,995` your PBR, `0,5..0,995` issuing, `< 0,5` original Lambert). It is only created under `Shaders::options().doMaterialMaps`, but `Renderer` already has `activeGbufDiffuse/Normal/Orm()` + `hasActiveOrm()` + `*Wet` routing options for light shaders introduced (for the first time `drawWetSurfaces`).
2. **Limitation `Tempest::RenderState`** (`Jivat/lib/Tempest/Engine/graphics/renderstate.h:63-95`):
   - `RenderState`  **pair `(blendS, blendD)`** is stored on all color attachments pipiline (there is no separate per-attachment `BlendMode`, there is only one per-attachment `setColorWriteMask`).
   - **Solution**: the entire DBuffer system is built on **single** mixing mode `BlendMode::One` + `BlendMode::OneMinusSrcAlpha` (premultiplied Porter-Duff OVER) for all 4 investments `RGBA8`.
3. **Hot file `renderer.cpp`** (`scripts/debt.toml`: `open_lines = 2500`, now `2333` lines):
   - all the logic of the passages and resources is transferred to the new modules of the `platform` (`worlddecaldata.{h,cpp}` and `worlddecals.{h,cpp}`),  `renderer.cpp` / `renderer_post.cpp` adds a minimum hook (~15–20 lines).
4. **Cleanliness of the layer `platform`** (`scripts/engine_layers.py`):
   - both new modules live in `Jivat/common/graphics/` and depend on `platform` (Tempest, RapidJSON, `Resources`, `SceneGlobals`, `Shaders`, `WorldView`), without a single dependency `rpg`/`gothic`. Therefore, decals automatically work in both Gothic II and autonomous worlds (`ashvale_demo`, `island`).

---

## Architecture

### 1. algebra DBuffer (4 × `RGBA8`single `One / OneMinusSrcAlpha`)

All 4 buffers are cleaned in `vec4(0, 0, 0, 0)` and filled with decal boxes in order of `sort_order` (increased):

1. `dbufColor` (`RGBA8`) — covering albedo (`blend`-decals: `vec4(albedo * a, a)`; `stain`-decal: `vec4(0)`).
2. `dbufStain` (`RGBA8`) — multiplicative shade/darkness (`stain` decals: `vec4(tint * a, a)`; `blend`- `vec4(vec3(1) * a, a)`, so that the opaque moss on top of the damp does not darken it).
   - **Identity without division 0** composing:
     $$\text{stainFactor} = (1 - \text{dbufStain}.a) + \text{dbufStain}.\text{rgb}$$
     For one `stain`-decal $(M \cdot a a)$ gives an accurate interpolation $\text{mix}(1, M, a)$; for an empty pixel, $(0,0,0,0)$ gives $1$; for `blend` over `stain` weakens the lower stain proportionally to the overlap; for `stain` over `blend` darkens both the covering decal and the base.
3. `dbufOrm` (`RGBA8`) — `vec4(vec3(ao, roughness, metallic) * a_orm, a_orm)`. In composition: with `a_orm > 0.001` target `decalOrm = dbufOrm.rgb / a_orm`, `outOrm.rgb = mix(baseOrm, decalOrm, a_orm)`, and **`outOrm.a = 1.0`** (the original Gothic wall under the wet or mossy decal gets a full GGX-glare and reflections!).
4. `dbufNormal` (`RGBA8`) — the world's outraged normal: `world_decal.frag` reads read-only `gbufNormal`, the tangent axis of the `T_box` box is orthogonalized to `N_surf` (literate TBN on the any tilted/curvilinear surface), the tangent normal of the decal `nt` is translated into world `N_dec`, and is recorded `vec4((N_dec * 0.5 + 0.5) * a_norm, a_norm)`. In composition: `N_avg = normalize((dbufNormal.rgb / a_norm) * 2 - 1)`, `outNormal = encodeNormal(normalize(mix(N_surf, N_avg, a_norm)))`.

### 2. Place in the pipeline of the frame

```
drawGBuffer
  → BloodDecals (кровь)
  → WorldDecals (DBuffer + Composite -> dec.diffuse/normal/orm)   [НОВЫЙ, 0 мс если drawCount == 0]
  → drawWetSurfaces (читает dec.* если декали активны, иначе gbuf*)
  → SSAO / Shadows / VSM / GI Probes / DirectLight / Ambient / PointLights / SkinSSS / SurfaceRefl
```

`Renderer::activeGbufDiffuse/Normal/Orm()` return:
`wet.activeThisFrame ? wet.* : (worldDecals.activeThisFrame() ? worldDecals.out*() : gbuf*)`.
`hasActiveOrm()` = `doMaterialMaps || wet.activeThisFrame || worldDecals.activeThisFrame()`.

### 3. Built-in procedural PBR atlas + custom PBR cards

- **No binary assets in git**: `WorldDecals`  CPU once generates a deterministic procedural PBR atlas 512×512 (3 texture `RGBA8`: albedo+alpha, tangent normal, ORM — 6 2×3 tiles + puddle) mask for built-in presets:
  - `damp` — vertical dampness flows (stain, `roughness ≈ 0.46`, soft edge);
  - `grime` — stains of urban mud and soot at the base of the walls (stain, `roughness ≈ 0.86`);
  - `soot` — dark soot around hearths, torches and forges (stain, `roughness ≈ 0.92`, `ao ≈ 0.55`);
  - `moss` — moss spots on stone and foundation (blend, `roughness ≈ 0.84`, pronounced normal of the bumps);
  - `mud` — raw mud/clay (blend, `roughness ≈ 0.58`, relief of lumps and tracks);
  - `wear` — light-brown trail/dust on pavers and ground (blend, `roughness ≈ 0.88`);
  - `puddle` — permanent puddle/raw mirror at wells and berths (stain, `roughness ≈ 0.06`, smoothing the normal to the box plane).
- **Custom PBR cards**: any entry in `decals.d/*.json` can specify its own `"albedo"`, `"normal"`, `"orm"` (`.dds` DXT5/DXT1 or `.png` relative to `content/materials/` or `content/decals/`), downloaded through the `Resources` cache and rendered by separate batches of the same DBuffer pass with saving `sort_order`.

### 4. Data schema `content/worlds/<МИР>/decals.d/*.json`

The download is similar to `vobs.d/*.json` and `houses.d/*.json`:
- scanning `*.json` sorted orderly `Resources::worldOverrideDirs(world) / "decals.d"`;
- strict atomic parser per file: an error in one file logs and rejects **just this file**, leaving previous files intact;
- fileformat:

```json
{
  "version": 1,
  "decals": [
    {
      "id": "forge_hearth_soot",
      "preset": "soot",
      "pos": [1200.0, 20.0, -450.0],
      "normal": [0.0, 1.0, 0.0],
      "dir": [1.0, 0.0, 0.0],
      "size": [140.0, 40.0, 140.0],
      "mode": "stain",
      "opacity": 0.85,
      "tint": [0.22, 0.20, 0.19],
      "roughness": 0.92,
      "ao": 0.60,
      "metallic": 0.0,
      "normal_strength": 0.35,
      "angle_fade": 0.35,
      "fade_dist_cm": 6000.0,
      "sort_order": 0
    }
  ]
}
```

All fields except `pos` and (`preset` or `albedo`) are optional and have physically meaningful default values from the selected field `preset`.  `size` fields are either `[u, w]` (semi-sizes in cm; projection `v` default `min(max(u, w) * 0.4, 80)`) or `[u, v, w]`.

### 5. Switches

- Environment variable: `JIVAT_WORLD_DECALS=0|1` (priority above INI).
- INI: `[INTERNAL] worldDecals=1` (default `1`).
- The software switch for the tests: `WorldDecals::setEnabled(bool)` (as in the `SkinWrinkle::setEnabled`).

---

## Acceptance criteria

1. **Parser and validation (CPU)**:
   - correct loading `decals.d/*.json` preset and custom texture;
   - atomic failure at JSON bit, unknown preset, `path traversal` (`..`), non-positive `size`, NaN/Inf, parameter output beyond permissible limits (`opacity`, `roughness`, `ao`, `metallic`, `normal_strength`, `angle_fade`);
   - stable-sorting `sort_order`.
2. ** GPU Contract (`gothic-world-decals-test`, Metal on Mac + Vulkan on the QQ Ryzen RTX 3080)**:
   - without decals and at `JIVAT_WORLD_DECALS=0` the frame coincides with the reference (`diff ≤ 1,0` of the brightness level);
   - **`stain`-decal (`damp`/`soot`)**: it clearly darkens the stone slab inside the projection box, changes the glare (roughness), leaves the pixels outside the box unchanged;
   - **`blend`-decal (`moss`/user PBR with normal map)**: shifts color and significantly changes light due to the outraged normal (`normal_strength > 0` vs `0`);
   - ** G buffer exclusion**: A decal projected onto a surface with a skin flag (`skin: true`) or a window (`window`) does not change its pixels (`diff ≤ 1,0`);
   - **angular**: the decal with the projection along `X` on the horizontal surface with normal `+Y` is completely cut off (`diff ≤ 1,0`).
3. **Visual check**: several atmospheric decals (soot at the forge, dampness at the foundations, rubbing of the trail) in `ashvale_demo` checked with eyes through the `scripts/check_ashvale_visual.py`.
4. **Regression and guards**:
   - `scripts/island.sh`  Ryzen (mandatory for `platform`) — 0 of prohibited calls;
   - `SCENARIO=load_rewind`  Gothic II is green;
   - `scripts/check.py run`, `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/large_files.py check`, `scripts/commit_identity.py check` — purely.

---

## Results of the audits (2026-12-01)

| Verification | Test setup | Outcome |
|---|---|---|
| `gothic-world-decals-test` | Apple M1 Pro (Metal) | **PASS** (56/56): `stain` `Δluma = −58,8`, `outerDiff = 0,034`, `disabled = 0,013`, `customBump vs flat = 28,7`, `skinExclusion = 0,018`, `steepAngle = 0,014` |
| `gothic-world-decals-test` | Ryzen RTX 3080 (Vulkan, RT+VSM+GI) | **PASS** (56/56): `stain` `Δluma = −58,6`, `outerDiff = 0,019`, `disabled = 0,0`, `customBump vs flat = 13,6`, `skinExclusion = 0,0`, `steepAngle = 0,0` |
| `scripts/check_ashvale_visual.py` | Apple M1 Pro (Metal, 2560×1440) | **PASS** (9/9): 7 decals `decals.d/ashvale.json` (`soot`, `wear`, `puddle`, `damp`, `moss`, `grime`) visible in the square, forge, tavern and tower; NPC and the coals are unaffected |
| `scripts/island.sh` | Ryzen GCC 15 + Vulkan + `strace` | **PASS** (`island_program` 835/835, `traced_paths = 1489`, `forbidden_paths = []`) |
| `SCENARIO=load_rewind` | macOS (Gothic II e2e) | **PASS** (4/4 checks, 0 failed) |
| `engine-platform-link` / `engine-rpg-link` | macOS Clang + Linux GCC 15 | **PASS** (all modules in the `platform` layer, without leaks in `rpg`/`gothic`) |
