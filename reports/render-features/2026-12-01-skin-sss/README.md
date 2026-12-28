# Item 4 of the graphic plan: subsurface skin scattering (Separable Screen-Space SSS)

2026-12-01. The first step of 4 Group A [`docs/graphics-plan.md`](../../../docs/graphics-plan.md#procedure-for-impact) and 7 [plan](../../content/2026-11-hero-head/engine-plan.md#7-shaders-of-skin-eyes-and-hair): Live rendering of all characters in dialogue and play in (conjunction with the accepted dialog DoF, PR #1931).

---

## 1. Standard and numbers (d'Eon & Irving 2007 / Jimenez SIGGRAPH 2015 / UE5 Subsurface Profile)

Human skin in reality and in modern games (UE5 MetaHuman, Witcher 3 Next-Gen, RDR2, BG3) differs from stone and plastic in three physical properties:
1. **Chromatic subsurface scattering (Subsurface Scattering):**
   - Photons penetrate the epidermis and dermis (hemoglobin) and exit at a distance `0,2–3,5 мм`:
     - **Red (~650 nm):** the largest radius of scattering (`σ ≈ 1,8–3,0 мм`) - gives a characteristic warm alo-amber transition at the boundary of light and shadow (carrier, cheekbones, jaw, eyebrows, neck).
     - **Green (~550 nm):** mid-radius (`σ ≈ 0,5–1,0 мм`).
     - **Blue (~450 nm):** barely dissipated (`σ ≈ 0,2–0,4 мм`).
   - In the screen space, a 2-passable Jimenez 2015 (11 samples per pass center + 5 symmetric pairs) with a width of the `widthCm ≈ 1,2 см` ( `projY / linearDepthCm` scaled) gives the radius of `3–18 px` at the dialogue distance (`0,6–3 м`) and automatically collapses to `< 0,35 px` beyond `12 м` (zero noise in the crowd).
2. **Soft inflection of the terminator and the lumen of thin edges (Wrap + Backscatter Translucency):**
   - The red channel slightly flows around the `N·L = 0` (`wrap ≈ (0.28, 0.10, 0.04)` strictly at `shadow > 0`, without glowing through the walls/head shadow).
   - In the backlight (sun or torch behind / side, `dot(-L, V) > 0` on the sliding edges of the ears and nose) a delicate hemoglobin lumen is added `vec3(1.0, 0.28, 0.10)`.
3. **Double-petaled speculator of the skin (`F0 = 0,028`, IOR ≈ 1,4 – lipid film / sebum):**
   - Instead of the standard plastic `F0 = 0,04` (and instead of the flat dry Lambert on the original heads), the skin gets two satin petals GGX:
     - primary (fat film): `roughness = r1` (`0,35–0,50`, weight `0,70`);
     - wide microrelief: `roughness = clamp(r1 * 1.65, 0.45, 0.85)`, weight `0,30`.
   - On the original heads, Gothic (`gbufOrm.a <= 0.5`) is a restrained satin (`r1 = 0,48`, scale `0,55`, fading on dark painted pupils/eybrows/beard `smoothstep(0.03, 0.12, luma)`) to make the face look alive rather than oily plastic. On their PBR heads (`gbufOrm.a > 0.5`) uses a real roughness map `orm.g`.

---

## 2. How to solve other and major traps

1. ** 1 Trap "– Wax soap and" blurred eyebrows/eyes/bristles (especially on the original ones `HUM_HEAD_*`):**
   - If you blur the finished `sceneLinear = albedo * light`, blur pores, freckles, scars, and on the original heads of Gothic - painted eyes, eyebrows and beard!
   - **The solution is complete demodulation of albedo (`Pre-scatter / Post-scatter`):**
     -  1 (horizontal, `sceneLinear → sss.temp`): on the pixels of the skin divides light into `max(albedo, 0.06)`, builds 11 sample convolution **lighting (irradiance)** with Jimenez 2015 and writes in `sss.temp` (non-skin is simply copied for 1 reading).
     -  2 (vertical, `sss.temp → sceneLinear`): collects a vertical convolution of already demodulated illumination and multiplies back by a clear `albedo` central pixel!
     - **Outcome:** texture details (eyes, eyebrows, beard, pores, scars) remain 100 % razor sharp, and evenly lit skin gives accurate `1.000` energy save (without shifting brightness or tone). Eroding and "reddening" strictly the difference of light and shadow!
2. ** 2 Trap – Leakage of background/eyes/clothing into the skin and halos on the nose/pump:**
   - **Strict skin mask:**  `!isGBufSkin(sample.a)` samples (eyes, hair, collar, background) roll back to the illumination of the central pixel - a zero halo around the eyes, beard and silhouette.
   - **Bilateral Barrier of Depth and Normal:** A jump in depth `|z_s - z_c|` (`exp(-|dz| / depthFalloffCm)`) and a sharp fracture of normal (`smoothstep(0.25, 0.85, dot(n_c, n_s))`) prevent light from flowing over the edge of the nose onto the cheek or through the chin to the neck.
   - **Restricting neighbour's emissions:** the contribution of the bright sample is limited relative to the center (`min(irrad, max(centerIrrad * 2.5, vec3(0.05)))` - softened clamp at superbly bright speculator points), excluding pink halos around the highlights.
3. ** 3 Trap – Excess MRT or frame drawdown on 95 % non-skin pixels:**
   - `sceneLinear`  Jivat — `R11G11B10UF` (32 bit/px). Adding a second MRT to all 12+ lighting pipelines would double the full screen bandwidth.
   - Instead, 2 passes `sss_blur` run on existing `sceneLinear` + one lazy `sss.temp` (`R11G11B10UF`) at once after `drawLights`/`drawSky` and before `stashSceneAux`/`drawGWater`/fog/TAA. Non-skin pixels go beyond 1 `texelFetch` (`~0,08–0,12 мс` in 1440p on RTX 3080).

---

## 3. What's in our engine

- ** G buffer hints (`gbufDiffuse.a`, 8 bits, `shader/common.glsl`):**
  - All 8 bits are named, but `GBufHairBit (1<<4)` and `GBufEyeBit (1<<5)` are mutually exclusive: one pixel cannot be both an eye and a hair.
  - Combination **`GBufSkinBits = GBufHairBit | GBufEyeBit` (`0x30`)** skin without a new channel G-buffers and unchanged `gbufOrm` (Verified for all shaders: no one reads these bits bypassing `isGBufHair()` / `isGBufEye()`).
- **Marking of materials (`Material::skin` → `BK_SSS = 0x4000000`):**
  1. Clear key `"skin": true` in `materials.json` (similarly `"eye"` and `"hair"`).
  2. Automarking of original skin textures Gothic 2 (`HUM_HEAD_*`, `HUM_BODY_NAKED*` without registering) in `Material::Material` - immediately brings all NPC in Khorinis and the hero to life!
  3. Automarking the `"face"` node of your glTF head (`gltfmesh.cpp` / `material.cpp`) without affecting `eye_L`/`eye_R`/`hair`/`brows`/`lashes`/`beard`/`teeth`/`tongue`.
- **Insertion point `Renderer::recordFrame` (`renderer.cpp`):**
  - Strictly after `drawShadowResolve` + `drawAmbient` + `drawLights` + `drawSky` and up to `stashSceneAux` / `drawSurfaceReflections` / `drawGWater` /fog / TAA.
  - The camera already gives `SceneGlobals::verticalProjection()` (`project[1][1]`) to accurately count centimeters in the UV.

---

## 4. Implementation and acceptance plan

1. **Core and marking:**
   - `common/graphics/skinsss.h` (settings, 11 sample profile Jimenez 2015 on CPU + normalization `isGothicSkinTexture`, `Push` 32 byte).
   - `Material::skin`, `"skin"`  `materials.json`, `HUM_HEAD_*` / `HUM_BODY_NAKED*` autodetector and `"face"` glTF head nodes  `BK_SSS = 0x4000000`, `VF_SKIN_SSS = 0x10000`, `GBufSkinBits` bucket flag in `common.glsl` and `main.frag`.
2. **Shaders of lighting and Separable SSS:**
   - `shader/lighting/skin_brdf.glsl` (wrap-terminator, counterlight, double-petal `F0 = 0.028` speculator) → connection to `direct_light.frag`, `light.frag`, `probe_ambient.frag`, `ambient_light.frag`.
   - `shader/sss/sss_blur.frag` (single 2 pass shader with `dir = (1,0)` / `(0,1)` in push constants, full albedo demodulation, bilateral depth/normal/skin mask barrier).
   - Connection to `shaders.{h,cpp}`, `renderer.{h,cpp}`, `renderer_post.cpp` (`drawSkinSss`), `[INTERNAL] skinSss=1`, `JIVAT_SKIN_SSS=0|1`, test bench team `sss off|on [widthCm] [strength]`.
3. **Acceptance:**
   - Unit tests in `gothic-taa-test` (`skinSssMath`: sum of `= 1.0` core weights, order of `σ_R > σ_G > σ_B`, identity in uniform light, parser skin textures, `GBufSkinBits` does not overlap with `hair`/`eye`).
   - Visual acceptance on RTX 3080 (1920×1080): close-ups of the hero’s face and NPC (`OFF | ON` + `1:1` crop) in 4 conditions – **midday**, **sidelight**, **night-torch**, **candle-to-fire**, including checking for eye/brow/beard sharpness and absence "of" wax and halos.
   -  GPU price in 2560×1440 (`scripts/perf.sh market`, ABBA) + mandatory `scripts/island.sh` on Ryzen.

---

## 5. Results of implementation, debugging, 2× audit and measurements (2026-12-01)

### Found and corrected technical traps
1. **Collision of a `viewFlags` bit with `Grass::PartViewMask`:** bits `16..31` field `SceneDesc::viewFlags` mask-record `Grass::PartViewMask` frame-in-frame `SceneGlobals::commitUbo()`. Moved to a free 32-bit alignment slot before `vsmPageOrigin` — `UboGlobal::viewFlags2` (`VF2_SKIN_SSS = 0x1u`), without changing the size of `UboGlobal` (fixed `static_assert`).
2. **Work without work `materials.json` (`doMaterialMaps == false`):** in vanilla Gothic 2 and on `hd-textures` without `materials.json` passes go without `-DMATERIAL_MAPS`.  `GBufSkinBits`, Skin BRDF (`direct_light.frag`, `light.frag`, `probe_ambient.frag`) and `Renderer::drawSkinSss()` are derived from `MATERIAL_MAPS`, they only use `gbufDiffuse.a`, `gbufNormal`, `zbuffer` and `sceneLinear`.
3. **2× quality audit (v4 → v5):**
   - removed plastic glare on the painted hair and a white stripe on the lips of the old 156-top head (`r1 = 0,56`, `scale = 0,24`, `envScale = 0,16` with the `ownMaterial == false`);
   - removed parasitic glow on leather tunic `HUM_BODY_NAKED_V9` (mask `skinFeatureMask` calibrated in space `textureAlbedo` ×5: `bright × warm × peach`, tunic shift dropped from `ΔR = +5,38` to `−0,04`);
   - removed double red shift on midday terminator (`wrap = 0,20/0,10/0,04 × 0,60 + hemo = 0,038/0,014/0,004`, `backscatter = 0,18`).

### Numerical audit v5 (1920×1080, RTX 3080, `skin-sss-shots.bench`)

| Scene/zone | OFF RGB | ON v5 RGB | ΔRGB | Sharpness ON/OFF |
|---|---:|---:|---:|---:|
|  12:00 (Day Face) | (97.6, 71.2, 50.8) | (101.6, 72.6, 50.7) | (+4.07, +1.41, −0.06) | 0.967 |
| Side sunset 16:45 (face) | (87.0, 55.8, 30.2) | (88.5, 56.3, 30.2) | (+1.47, +0.55, +0.06) | 1.037 |
| Night Market 22:00 (Face) | (30.3, 13.9, 22.2) | (32.5, 15.9, 22.4) | (+2.21, +2.04, +0.17) | 0.824 |
| Hut 22:00 (face) | (54.9, 28.6, 15.1) | (56.8, 29.2, 15.0) | (+1.94, +0.57, −0.11) | 1.050 |
| Dialogue DoF + SSS (face) | (94.2, 72.4, 51.5) | (96.6, 73.2, 51.3) | (+2.42, +0.79, −0.17) | 0.884 |
| Naked hand (day) | (63.3, 44.3, 26.1) | (66.2, 45.2, 26.0) | (+2.91, +0.93, −0.12) | — |
| Leather tunic (day) | (48.5, 36.9, 27.1) | (48.5, 36.8, 26.7) | (−0.04, −0.14, −0.45) | — |

### Productivity (RTX 3080, 2560×1440, ABBA `scripts/perf.sh market`)
- **GPU p50:** `4,962 → 5,164 мс` (**+0,202 ms**, +4,07 %, repetition-spread `0,036 мс`, SM `1725 → 1721 МГц`).
- **Frame p50:** `5,165 → 5,276 мс` (+0,111 ms); **p95:** `7,588 → 7,652 мс` (+0,064 ms); **FPS:** `180,02 → 177,31` (−1,5 %).
- **Checks:** `gothic-taa-test` (`12 761` check-up), `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh`, `engine_layers.py`, `debt.py`, `large_files.py`.  v5 is accepted by the user 2026-12-01.

---

## 6. Calibration for 4K normals, wrinkles and pores of your own ICT heads (2026-12-06)

When examining the portrait of Diego v14c (4K `skin_normal.dds` with forehead wrinkles "Crow's Feet and" Micropores + 2K `skin_orm.dds`) found that the previous default `widthCm = 2,6 см` (`5,2 см` diameter) at `strength = 1,0` and soft threshold `wNorm = smoothstep(-0.35, 0.15, dot(cNorm, sNorm))` blurred lighting and glare over normals, "rejuvenating" the 45-year-old character for ~10 years ("waxy skin").

- A single source of defaults in `SkinSss` (`DefaultWidthCm = 1.0f`, `DefaultStrength = 0.55f`) connected to `renderer.h`, `renderer.cpp`, `renderer_settings.cpp` and `testbench_camera.cpp` (`sss default`).
-  `shader/sss/sss_blur.frag` tightens the two-way barrier of `smoothstep(0.15, 0.70, dot(cNorm, sNorm))` normals so that light and glare do not flow through the sharp walls of wrinkles and folds.
- Tested on Diego v14c in `15:30` side sun and `12:00` midday light: forehead wrinkles, "crow's feet," pores and nasolabial folds are kept razor-crisp with live warm subsurface scattering. Further separation of diffuse and speculative contributions to `sss_blur.frag` (Jimenez 2015) is made into a separate technical debt.

---

## 7. Calibration under the angular sun and IBL environment (2026-12-07)

When checking dark skin with pronounced wrinkles under the low angular sun (`15:30`, `17:00`) and the zenith sky, two sources of parasitic glare and "copper" color shift in the shadow were revealed:
-  `shader/lighting/ambient_light.frag` `skinEnvSpecular()` did not multiply by `skinAo` (unlike `probe_ambient.frag`), which caused the deepened wrinkles and pores to reflect an unoccluded bright sky; effacement `skinAo = (orm.a > 0.5 ? orm.r : 1.0)`;
-  `shader/lighting/skin_brdf.glsl` has a balanced warm inflection of the terminator (`wrap = (0.16, 0.10, 0.06)`, `hemo = (0.022, 0.010, 0.004)`, `mix 0.50`), counter-light (`0.11`) and double-petal speculator of own PBR heads (`scale = 0.72`, `55/45`, `envScale = 0.46`). Checked in 1080p diego v16 in 09:30, 12:00, 15:30 and 17:00.

---

## 8. Chromatic dermal AO, Biology Mask in `gbufOrm.b` and Micro-Full (2026-12-08)

To approximate the realism of the SOMA-X body skin and the ICT-FaceKit head with the UE5 MetaHuman / KCD2 (standards without adding channels G buffer and without changing the CPU part of the engine) is extended to `shader/lighting/skin_brdf.glsl` and connected to all lighting aisles (`direct_light.frag`, `light.frag`, `ambient_light.frag`, `rt/probe_ambient.frag`):

1. **Chromatic dermal AO (`skinMultiScatterAo`, Jimenez 2016):** in the folds of the skin (keys, folds of the neck, pores, between the fingers), red waves disperse deeper than blue (`vec3(pow(a, 0.78), pow(a, 1.08), pow(a, 1.42))`), removing gray dirt in the skin shadows in all paths of the environment (`ambient_light.frag`, `SURFEL_GI`, `rt/probe_ambient.frag`).
2. **Pixel mask of biology/skin thickness in free `gbufOrm.b` (`skinSssMask`, `skinBackscatterScale`):**
   - full backwards compatibility: with `orm.b < 0.02` (all existing head and body maps), the behavior remains neutral (`sssMask = 1.0`, `backscatter = 1.0`);
   -  `orm.b >= 0.02`: `0.04` (bristles/body hair/mud) suppresses red bending and greasy glare, `0.50` is normal dense body skin, `0.85..1.00` is thin translucent areas (fingers, membranes, ear edges);
   - when the `JIVAT_SKIN_SSS=0` / `sss off` pixels are turned off, `isGBufSkin` is forced to substitute `metallic = 0.0` in the overall PBR fallback so that skin with non-zero `orm.b` never becomes metallic.
3. **Attenuation of direct speculator in pores/folds and vellus gun:** direct double-petaled glare `skinSpecular()` fades in the cavities by `orm.r` (`mix(0.35, 1.0, ormAo)`),  `probe_ambient.frag` corrects the `skinEnvSpecular` multiplication by `skinAo * ao` (as in `ambient_light.frag`), and on the sliding corners, a delicate warm microgun rim was added (`pow(1 - N·V, 4.0)`).
