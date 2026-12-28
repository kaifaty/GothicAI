# Dynamic maps of skin wrinkles (Wrinkle Maps) in the skin shader

2026-12-01.  R5 phase, 4 [ RPG engine](../../engine/2026-11-30-standalone-rpg-engine/README.md#7-decisions-taken-2026-11-30-updated-2026-12-01) step, 2 approach completion animation (ARKit 52 + Combo Correctives + Dynamic Wrinkle Maps) over [Separable Skin SSS](../2026-12-01-skin-sss/README.md) and `FaceRig::wrinkleWeights()`.

---

## 1. Goal

Revive the facial skin microrelief during facial expressions (frowling, surprise, squint, smile) at the level of modern RPG without increasing the number of bones, peaks or render passes:
- up to **4 independent anatomical zones of wrinkles** per character (`wrinkle_zones` in `*.face.json`, e.g. forehead, eyebrow, "crow's feet at" the eyes, nasolabial folds);
- the intensity of each zone is controlled by `FaceRig::wrinkleWeights()` (`Tempest::Vec4`, `[0..1]⁴`) weights individually for each NPC in the frame;
- with neutral face (`wrinkles == 0`), the result coincides with the basic PBR skin material;
- pores and basic skin microrelief are not "washed" when wrinkles appear, and the wrinkles themselves pass through the already working glare smoothing (`specularAaScreen`) and Separable SSS.

---

## 2. Standard with numbers and other people's decisions

### How they do in the industry
- **Christopher Oat (SIGGRAPH 2007, "Animated Wrinkle Maps") and UE5 MetaHuman (`MF_WrinkleMap`):**
  - Instead of 4 of individual normal maps (4× VRAM and 4 samples), **2 textures** is used in the face scan:
    1. **RGBA-zone-mask (`mask`)** — 4 spatially non-intersecting areas of the face in the channels `R` (forehead), `G` (interbrow), `B` (periorbital zone), `A` (nonono-abial zone). Linear UNORM.
    2. **Map of wrinkles normal (`normal`)** — tangential map of folds in standard format DXT5nm (`ag`).
    3. **Optional ORM/Wrinkle Cavities Card (`orm`)** — `R = AO` inside the folds, `G = roughness` compressed skin; without it, the microtrench is estimated by the steepness of the normal wrinkle itself `|wn.xy| · w`.
  - Effective pixel weight: `w = clamp(dot(mask, weights) * strength, 0.0, 1.0)`.
- **Mixing of normals (Barré-Brisebois & Hill 2012, "Blending in Detail"):**
  - **The 1 Trap is linear `mix(N0, Nw, w)`:**  `w → 1` erases the pores of the base normal map, and on delta cards flattens the slope.
  - **The 2 Trap is a Naive Addition XY (UDN):** deep folds (`45–65°`, eyebrow, forehead) lose curvature.
  - **Solution — Reoriented Normal Mapping (RNM):**
    - `detailN = normalize(vec3(wn.xy * w, mix(1.0, wn.z, w)))`
    - `t = baseN + vec3(0, 0, 1)`, `u = detailN * vec3(-1, -1, 1)`, `res = normalize(t * dot(t, u) - u * t.z)`.
    -  `RNM(baseN, (0,0,1)) == baseN` Identity in `w = 0` and `RNM((0,0,1), detailN) == detailN` without a Basic Normal Map; rotates the base pores along the slope of the dynamic fold 5 FMA.
- **Microsatting of folds (cavity):**
  - In the depth of the dynamic fold, light is scattered weaker (cavity effect): in the absence of `wrinkle.orm`, the steepness of `crease = clamp(length(wn.xy) * w, 0, 1)` delicately lowers `outOrm.r *= 1 - cavity * crease` (by default `cavity = 0.15`,  `[0..0.5]` range) and `outDiffuse.rgb *= 1 - 0.5 * cavity * crease` (up to `~7.5 %` strictly inside the fold, `0 %` on smooth skin).  `wrinkle.orm` uses real `wOrm.r` (AO) and `wOrm.g` (roughness).
- **The 3 trap - flickering of glare in the folds under TAA:**
  - Wrinkle mixing must be performed by **up to** `specularAaScreen` in `main.frag` so that Kaplanyan–Tokuyoshi automatically extinguishes the subpixel luster of the folds when talking and moving the head.

---

## 3. The capabilities and limitations of our engine

 `Jivat/common/graphics/` audit and `Jivat/shader/materials/`:
1. **Texture Slots (`DrawBuckets::fringeMaps` and `BucketGpu`, 144 bytes):**
   - `DrawBuckets` already keeps threes `(tex, normal, orm)` in `fringeMaps` single-handed bindless-indexed `BucketGpu::fringeTex` neither-bindless brining `L_FringeMain` / `L_FringeNormal` / `L_FringeOrm` (`fringeTexture(0|1|2, ...)`).
   - On the skin material (`BK_SSS`), the fields `fringeTex`, `fringeScale`, `fringeTop0`, `fringeTop1` are free skin (never uses any of the other fields `BK_FRINGE` / `BK_GROUND` / `BK_VERGE` / `BK_TRACK`).
   - One new bit of the **`BK_WRINKLE = 0x20000000`** (bucket flags bit is highlighted 29; `sizeof(BucketGpu) == 144` and the descriptor bindings don't change).
   - Laying: `fringeTex → {mask, normal, orm ? orm : fallback}`, `fringeScale = strength`, `fringeTop0 = cavity`, `fringeTop1 = orm ? 1.0 : 0.0`.
   -  `wrinkle.{mask,normal,orm}` textures are incorporated into `Resources::implTextureDemand` to be loaded with face maps by streaming meeps.
2. **Exemplary weights of wrinkles (`FaceRig::wrinkleWeights()` → `main.frag`):**
   - `InstanceDesc` it takes up exactly 64 byte (`pos[4][3]`, `fatness`, `animPtr`, `deformPtr`, `deformCount`).
   - **The trap in `visibility_pass.comp:307` and `main.vert:459,465`:**  `T_OBJ` is the highest bit `animPtr` — `BoughJointTag` (31, `0x80000000`) and `CanopyVertexNormal` (30, `0x40000000`) – read without checking material type.
   - **Solution: Packing 4 × 7 bits into lower 28 bits (`0..27`)**:
     - quantization of `0..127` ( `1/127 ≈ 0.0079` step, max. error `< 0.4 %`),  4 bit (`28..31`) **always 0** - collision with `BoughJointTag` and `CanopyVertexNormal` excluded mathematically, `visibility_pass.comp` not affected;
     - for `T_OBJ` (`GltfHeadMesh` + `FaceRig`) the word is stored in `InstanceDesc::animPtr`;  `T_SKINING` (future whole skinning characters) – in unused `InstanceDesc::deformPtr` (when `deformCount == 0`);
     - refreshment **4 byte** in `instanceMem` only in those shots when the packaged weights really changed;
     -  `main.vert` (and `meshShader`) at `defined(GBUFFER_MOTION) && defined(MATERIAL_MAPS) && !defined(TREE_BOUGH_CARDS)` (`MAT_WRINKLE`) one `layout(location = 6) flat uint wrinkleOut → wrinkleIn` is transmitted to `main.frag` (location 6 is free in all G-buffer variants of objects, up to `boughFadeIn` at the location 7).
3. **Disable switch:** `JIVAT_WRINKLE_MAPS=0` (default-on;  `SkinWrinkle::setEnabled` software setter for tests).  `0` does not include a `BK_WRINKLE` flag and `setWrinkles` does not send an instance.

---

## 4. Format in `materials.json`

```json
"HERO_HEAD_SKIN": {
  "albedo": "hero/skin_albedo.dds",
  "normal": "hero/skin_normal.dds",
  "orm": "hero/skin_orm.dds",
  "skin": true,
  "wrinkle": {
    "mask": "hero/skin_wrinkle_mask.dds",
    "normal": "hero/skin_wrinkle_normal.dds",
    "orm": "hero/skin_wrinkle_orm.dds",
    "strength": 1.0,
    "cavity": 0.15
  }
}
```

Strictly parsing (as in the case of `fringe` / `eye` / `skin`):
- `mask`  `normal` is the mandatory relative path of `.dds` without `..`;
- `orm` — optional `.dds`;
- `strength` ∈ `(0, 2]` ( `1.0`), `cavity` ∈ `[0, 0.5]` (default `0.15`);
- conflicts with `hair`, `strand`, `eye`, `projection`, `grass`, `verge`, `track` and explicit `"skin": false`; if there is no `"skin"` field, the `"wrinkle"` material is automatically labeled as skin (`skin = true`).

---

## 5. Acceptance criteria

1. **CPU-test (`gothic-facerig-test`):**  4×7 bit packaging/unpacking (`(bits & 0xF0000000u) == 0`, exact `0` and `1`, clampprecision `< 0.005`), mathematics `blendNormalRnm` (identity in `w=0`, net delta in the absence of a baseline normal, unit length, monotony, cavity), strict `"wrinkle"` parser in `materials.json` (valid records and failures).
2. **Live GPU contract without Gothic files (`gothic-skin-wrinkle-test`, Metal on Mac + Vulkan on the Internet Ryzen):** render of illuminated squared skin with synthetic DDS `mask` + `normal` + `orm` through the real `WorldView` + `Renderer`:
   - `wrinkles = (0,0,0,0)` it is the same as `JIVAT_WRINKLE_MAPS=0` (zero shift at rest);
   - `wrinkles = (1,0,0,0)` changes the **only** lighting in the `R` mask area, the `G/B/A` zones are unchanged;
   - `wrinkles = (0,1,0,0)` changes the **only** lighting in the `G` mask area, the `R` zone is unchanged;
   - visualization staff (neutral vs zone0 vs zone1 vs off).
3. **Regression and layers:** `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh`  Ryzen ( `platform` layer affected!), `check_ashvale_visual.py` (9/9), e2e `SCENARIO=load_rewind`, `engine_layers.py`, `debt.py`, `large_files.py`, green CI.

---

## 6. Results of implementation and audits (2026-12-01)

- **macOS (Clang + Apple M1 Pro Metal, vertex shader path `meshlets = 0`):**
  - `engine-platform-link` (25/25), `engine-rpg-link` (26/26), `Gothic2Notr` — 0 warnings/errors.
  - `gothic-facerig-test`: **1 793** checks passed (including 4×7-bit packaging, `(bits & 0xF0000000u) == 0`, RNM, cavity and strict parsing `materials.json`).
  - `gothic-taa-test`: **12 761** check passed (compatibility with `SkinSss` confirmed).
  - `gothic-gltf-skin-test`  `gothic-platform-draw-test` (22) tests are completed.
  - `gothic-skin-wrinkle-test`: **50/50** check-ups passed (`zone0(R) Δluma = 115,5`, `zone1(G) Δluma = 117,0`, `zone3(A) Δluma = 116,7`; quiescent `≤ 0,11`; `JIVAT_WRINKLE_MAPS=0` — `≤ 0,04`; visually checked the gluing of 5 frames `.bench-out/skin-wrinkle-mac/skin_wrinkle_strip.png`).
  - `scripts/check_ashvale_visual.py`: **9/9** staff 2560×1440 `ALL PASSED`.
  - Alive e2e Gothic II `SCENARIO=load_rewind scripts/e2e.sh`: **4/4 `done`**The base cache hasn't changed.
- **Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, mesh shader path `meshlets = 1`, `ray query = 1`, `gi = 1`, `vsm = 1`, `skin sss = on`):**
  - `scripts/island.sh`: **`passed: true`, 835  1 488 tracks under the `strace`, `forbidden_paths: []`**.
  - `engine-platform-link`, `engine-rpg-link`, `gothic-facerig-test`, `gothic-taa-test`, `gothic-platform-draw-test` (22) — pass.
  - `gothic-skin-wrinkle-test`: **50/50** check-ups passed (`zone0(R) Δluma = 122,3`, `zone1(G) Δluma = 118,8`, `zone3(A) Δluma = 111,2`; idle-zone `≤ 0,10`; `JIVAT_WRINKLE_MAPS=0` — **precise `diff = 0`** all 4 quadrants).
- **Python and guards:** `scripts/check.py run` (30/30 passed), `engine_layers.py check` (0 new violations) `large_files.py check` (0 violations) `debt.py check` (0 growth).
