# Noise and reflection architecture water and (water PBR)

2026-11-30. It was carried out after direct edits of `water_reflection.frag` (removal of `IGN`, 3×3 filter, 4× RGSS with beam cone) rested on the fundamental compromise of "noise / point, soap".

## 1. Why per-pixel RT ’s direct wavelength noise is so noisy (coding and industry inference)

Check our code (`temporal_resolve.glsl`, `rcas.glsl`, `gerstner_wave.glsl`, `water_reflection.frag`) and analysis of the approaches **UE5 Lumen**, **NVIDIA NRD ReBLUR**, **Frostbite / RDR2 / Horizon** showed **four systemic causes**, which can not be completely cured by local selection in one shader:

1. **Conflict of animated Gerstner waves and temporary accumulation (TAA):**
   -  [temporal_resolve.glsl](../../../Jivat/shader/antialiasing/temporal_resolve.glsl#L78-L115) TAA reproduces water over **depth surface** (20 m) not in **virtual depth of the object** (`camToWater + rayT` = 100 m). When the camera moves, the parallax doesn't match, and TAA resets the story.
   - Even with a fixed camera, Gerstner wave (`scene.tickCount32`) each frame shifts the normal water - the point of hitting the beam jumps meters per frame. 3×3  TAA color box considers this a scene change and **cuts the story down to a 1 frame**, so the temporary rotation of `4× RGSS` does not have time to accumulate before the time of the change 16×–32×.
2. **Divergence of rays along curved waves + `mip 0` alpha-test:**
   - In `gerstner_wave.glsl`, small octaves (the 3–4 period of the pixel on the sliding angle) change the normal to ±10–15° between neighboring pixels; at 80–100 m, this gives a scatter of ray points on the **5–12 pixel-square**.
   -  `rt_common.glsl:132` alpha-test leaves are always read `mip 0` (`d.a > 0.5`). Even the 4 subpixel beams on the sharp waves and holes of the foliage give residual dispersion, which TAA does not smooth out.
3. **Increased micro-noise in RCAS (`taaSharpness = 0.75`):**
   -  [rcas.glsl](../../../Jivat/shader/antialiasing/rcas.glsl#L4-L6) is used in the AMD FSR 1 RCAS **noise-free** (`without its noise removal`). Any residual 1-px water-dispersion RCAS reinforce contrast-point.
4. **Why a simple 3×3 filter gave "you soap"and `4× RGSS` left you noise:**
   -  3×3 Gauss (`v2`) gives 75 % of the weight to its neighbors even on clean beams and "taps".
   - `4× RGSS` (`v4`) without working time accumulation remains a 4-selective point estimate, which is not enough for the 10-meter divergence of rays on moving waves and foliage.

## 2. How to solve this at the architectural level in AAA engines

The industry converges to **splitting the architecture of reflections into two pure layers** (Instead of mixing the raw beam directly into the `sceneLinear` up to TAA):

### Architecture A – Untied smooth RT water buffer + virtual TAA + wave distortion (for water)
The idea combines the strengths of **Planar Reflections** (RDR2, Horizon, Frostbite – zero noise, perfect sharpness) and **Hardware Ray Tracing** (works on water of any height: sea, harbor, rivers, waterfalls, caves and boilers):

1. ** 1 (`RT Smooth Reflection` — 1 coherent beam/pixel):**
   - The beam is launched from **smooth-water `N_smooth = (0, 1, 0)`** (without Gerstner's high-frequency ripples!), with a subpixel Halton jetter on the top of the sleeve `taaFrame`.
   - Write `vec4(radiance.rgb, rayT)` into a separate buffer `waterReflRaw`.
   - **Key effect:**
     - The rays are parallel and coherent ** 2–4 times faster** on RT RTX 3080 cores than 4× RGSS;
     - `N_smooth` **shaking**, so history doesn't break in peace or in the waves;
     - `refl.y` above water **never goes below zero** → zero horizontal flattened stripes.
2. **Passage 2 (`Virtual-Motion Temporal Accumulation` — `waterReflHist[2]`):**
   - Reproducing the previous frame via **virtual-point reflection** `virtualPos = start + viewDir * rayT` via `prevViewProj` (exact parallax of reflection when the camera moves as in the image NVIDIA NRD ReBLUR!).
   - For 8–16 frames, the buffer accumulates **pure 16× supersampled reflection without a single point in foliage, no noise and no soap** (perfectly sharp beams of houses, crane, rocks, boats).
3. ** 3 Passage (Mini-Pyramid of 3–4 mip Level, ~0,04 ms):**
   - Caris downsample clean buffer `waterReflHist` in 3–4 (level `bloom_down_karis.frag`).
4. ** 4 (Passage Composite on water with distortion by Gerstner waves):**
   - According to the actual `N_bumpy` wave normal, the offset of UV in the pure reflection buffer is calculated multiplied by the physical contact factor `clamp(rayT / (camToWater + rayT), 0.0, 1.0)` (at the very edge of the berth / boat at `rayT → 0`, the reflection is glued rigidly and does not break off!).
   - If the offset UV hits a non-aqueous pixel (coast/boat, `valid == 0`), the offset rolls back to the `uv` — **zero-leakage**.
   - The mip level in the sample is selected by the curvature of the wave: on calm water, **`mip 0` (100 % sharpness, zero soap)** is read, on steep ridges - `mip 0.5–1.5` (natural softness of ripples without teeth and points).

**Price assessment (RTX 3080, 1440p):** ~`0,4–0,6 мс` in the harbor (twice cheaper than `4× RGSS`!), `0,00 мс` without water in the frame (`water_reflection.mesh`).

### Architecture B – Dedicated Specular Denoiser (NRD ReBLUR / FFX style) for PBR materials (Step 2)
For hard 3D surfaces metal, (armor, wet stone, glass – where normals are static, but the geometry is curved and the surface is not fixed. `roughness = 0.05..0.60`):
- Separate **up to `drawGWater`** pass (after the `stashSceneAux`):
  1. 1 spp GGX VNDF (SSR → RT fallback) → `(radiance.rgb, hitT)`;
  2. Same **virtual-reprogram `hitT`** (in `ReflectionHistory[2]` + `gbufMotion`);
  3. **Dispersion-controlled À-Trous** (2 pass weight, normal weight, depth, roughness and accumulated dispersion – where the variance is low, the radius is compressed to zero, maintaining sharpness!).
  4. Substitution of `reflectedSky` to `probe_ambient.frag` (without double addition).

## 3. Final architectural plan

1. **Step 1 (Water) – Translate to Architecture A** (unleashed smooth RT + virtual temporal history `waterReflHist[2]` + 3-level mip + wave perturbation with shore protection):
   - Dayet **perfectly clean water without noise, no dots and no soap**And he's also creating in `Renderer` basic infrastructure `prevViewProj` Virtual Reproduction for Step 2.
   - On Mac / `-rt 0`, the same composite with 3-level mip and shore protection cleanses SSR.
2. ** 2 (PBR surfaces: metal, armor, glass, wet stone) - Architecture B** over the same virtual re-projection + dispersion-controlled À-Trous + L2 GI samples for rough metals.
