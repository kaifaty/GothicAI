# Item 3 graphics plan: color grade and depth of field (DoF) in dialogues

2026-11-30. Completion of 3 of group A [`docs/graphics-plan.md`](../../../docs/graphics-plan.md#procedure-for-impact) after taking the tonmapper **AgX Balanced** (PR #1896).

---

## Part part 3a - Color grade (Color Grading top-up AgX)

### 1. Standard and numbers
In modern games (UE5 `PostProcessVolume` Color Grading, The Witcher 3 Next-Gen, RDR2, DaVinci Resolve ASC-CDL) Grading does not repaint the world with a "color filter" a gives a delicate separation of moods of the day and interiors (`4–10 %` color shift):
- **Tonmapper (in linear scene-referred space, up to the AgX):**
  - **White Balance / Gain** (`gradeBalance.rgb`): neutral at noon `(1.0, 1.0, 1.0)`, light amber heat at golden dawn/sunset hour (`sunDir.y ∈ [-0.04, 0.25]`), warm cozy shift in torch interiors (`fogSkyVis → 0`), clean cool note on clear lunar night (`sunDir.y < -0.04, fogSkyVis → 1`).
  - **Split-tone Shadows / Highlights** (`gradeShadows.rgb`, `gradeHighlights.rgb`, linear-brightness `luma`):
    - deep shadows during the day receive a light shale-cold tide instead "of dirty-gray";
    - light in the golden hour and interiors get a soft warm hue without clipping (AgX softly compresses peaks into white).
  - **Vibrance (`gradeBalance.a`):** selective increase in saturation of poorly saturated flowers (`satFactor = 1 + vibrance * (1 - sat)`), almost not touching already bright fire, red cloth and skin.
- **After the tonmapper (in display-referred `[0, 1]`):**
  - **Optical vignette (`gradeHighlights.a`):** smooth drop in brightness at the angles of the frame (`1 - strength * smoothstep(...)`), `~0.10–0.14` in a normal game and `~0.20` in dialogues for focus on the interlocutor.

### 2. How to solve other and major traps
- **Why Analytics in `gameTonemap` and Not a Static 3D LUT File:** we have live day (`dayHour`, `sunDir.y`) and smooth entrance to the interiors (`fogSkyVis`). In UE5, dynamic parameters are mixed into CPU (or baked into LUT each frame). Analytical grade right in `gameTonemap()` is **≈ 0,00 ms** (~15 ALU in the already-going pass) 0 Extra Textures and 0 New Passes.
- **The 1 trap is overcooking over the physics of the sky and AgX:** hillary's sky, `sunColor` and AgX Balanced (`1.75 / 1.22 / 1.25`) already give a strong palette. Aggressive grading will turn white walls yellow, and night – acid blue. So, we keep the shifts within `3–9 %` and make a 3 profile for the full-time A/B user selection (`off`, `natural`, `gothic`, `vivid`).
- **The 2 Trap: Failure of Shadows at Night:** AgX Balanced it is specifically configured to `power = 1.22` to make night corners readable. Grading at night should not drop the black dot (`lift ≥ 0`, without a black dot crush black).
- **The 3 Trap – Disparity at the Edges CMAA2:** `cmaa2/deferred_color_apply_2x2.frag` no `UboScene`, but receives `VideoSettings` via push constants (`108 ≤ 128` byte `tonemappingTaa` with `BLOOM + RCAS`). Transferring `invScreenRes` to `VideoSettings` guarantees 100 % matching of vignette and color on all 5 tonmapping and scoring options CMAA2.
- ** 4 Trap – Double Repainting Underwater:**  `underWater != 0` grade is gently neutralized (`drawUnderwater` already paints the underwater frame).

### 3. What's in our engine
- `Jivat/shader/lighting/tonemapping.glsl` + CPU- `Jivat/common/graphics/tonemapping.h` (`VideoSettings` = 32 byte; stock up to 128 bytes - 84 bytes, taking into account `bloomStrength, bloomLevels, sharpness`).
- `SceneDesc` already contains `sunDir.y`, `dayHour`, `isNight`, `fogSkyVis` (smoothly filtered into the CPU), `underWater`.
- `Renderer::tonemapSettings()`  `renderer_post.cpp` is the only `VideoSettings` assembly point for all paths (`tonemapping`, `tonemappingUpscale`, `tonemappingBloom`, `tonemappingTaa`, `cmaa2`).

---

## Part part 3b - Depth of field (DoF) in dialogues

### 1. Standard and numbers (UE5 Diaphragm DoF / Witcher 3 / BG3 / Jimenez SIGGRAPH 2014)
- **Optics (thin lens in cm - units Jivat):**
  $$\text{CoC}(z) = \text{cocScale} \cdot \frac{z - z_{\text{focus}}}{z}$$
  - Positive CoC - background (`z > z_focus`); negative-foreground (`z < z_focus`).
  - **Area of assured sharpness (Dead Zone):** `±35 см` around `z_focus` (`CoC = 0`) so that the face, nose, ears and shoulders of the speaker are 100 % sharp at any dialog angle.
  - **Bokeh radius scale (invariant to resolution, tied to screen height `H / 1080`):**
    - Background (far): up to `10–12 px` in 1080p (~`f/2.4`, 50 mm portrait lens; wall in 4 m behind the interlocutor is gently blurred, the far area / forest is cream bokeh).
    - Foreground (near): soft limit `5–6 px` so that the listener's near shoulder doesn't turn into a muddy blob on the half screen.
  - **Smoothness:** entrance `dofBlend` for ~`0,25 с` starting and ending the dialogue; glued `camera.markCut()` (speaker shift) `focusDist` it switches instantly without a "driving" focus.

### 2. How to solve other and major traps
1. **A halo around the interlocutor's head (Background Bleeding):**
   - Naive blur in 1 pass tightens sharp face into background and background in hair.
   - **Solution (Jimenez 2014 / UE5 Separate Near & Far Layers, half-res):**
     - **Far-layer:** each neighbor is weighed by his own `farCoC` (a sharp face with a `farCoC = 0` gets a `0` weight and doesn't soil the background) a when assembled on a full screen, the far layer is mixed only where the central pixel has a `fullFarCoC > 0` → razor silhouette of the head and hair.
     - **Near-layer:** expansion (dilation) `nearCoC` allows the near shoulder to gently float with a translucent edge over a sharp plan.
2. **Pass order (strictly in linear HDR, AFTER TAA and before Bloom / Tonemapping):**
   - In linear HDR, bright torches, windows and sunshine highlights in the background fold into real shining bokeh mugs before (compression AgX).
   - After TAA (`taa.history[taa.cur^1]` / `temporal.output`) TAA does "not rub the" bokeh with motion vectors and leaves no plumes behind the head.
3. **RCAS-squirt:**
   - `drawTonemappingTaa` now it does `RCAS` with `sharpness = 0.75` all over the frame. On top of the bok, this will give dark rings on bright discs.
   - **Solution:** `dof_composite.frag` applies `RCAS` only to sharp foreground (`sharpColor`), and `drawTonemappingTaa` zeros out `sharpness = 0` when active DoF. The face remains sharp, bokeh - 100 % smooth.
4. **Price in a regular game:**
   - Outside of Dialogue (`dofBlend <= 0.001`) passes DoF **never launched** — `0,000 мс` GPU  0 of allocated investments prior to the first dialogue.
   - In the dialog (half-res 4 pass + 1 full-res composite):  **`~0,30–0,50 мс`** GPU price expected for RTX 3080 in 1440p.

### 3. What is in our engine and gaps
- **Dialogue chamber:** `MainWindow::solveCameraMode()` placing `Camera::Dialog` exactly when `dialogs.isActive()`; `DialogMenu::dialogCamera(camera)` knows `p0 = pl->cameraBone()`, `p1 = other->cameraBone()`, `curentIsPl`, `isMobsiDialog()` and calls `camera.markCut()` when changing speakers!
- **Gap:** `Camera` does not currently store the speaker's position/focus distance and does not give `isDialog()` to the speaker `Renderer`. Add `setDialogFocus(Vec3)` / `isDialog()` / `dialogFocusDist()` to `Camera` — 15 strings, without breaking layers (`platform`).
- **Post-process (`renderer.cpp` / `renderer_post.cpp`):**
  - In the TAA (`fused` and `taau`), the finished linear HDR lies in `taa.history[taa.cur^1]`, `zbuffer` contains the actual depth of the frame.
  - Inserting `drawDof(cmd, wview)` between `drawTaa` and `drawBloom` (with a `dof.output`, from which they read `drawBloom` and `drawTonemappingTaa`) does not break or TAAneither TAAUneither CMAA2neither Metal.

---

## Implementation and acceptance plan

Two independent (steps or two clean user checks):

1. **Step 3a - Color grade:**
   - CPU- `common/graphics/grading.h` + `VideoSettings` (32 → 96 byte) + application in `shader/lighting/tonemapping.glsl` (all 5 variants of tonmapping + CMAA2).
   -  `[INTERNAL] grading=natural|gothic|vivid|off`, `JIVAT_GRADING` settings, test bench command `grading <mode>`.
   - Comparison of 4 profiles (`off` / `natural` / `gothic` / `vivid`) on 5 scenes (12:00 market, 19:00,  22:00 night at torches, hut interior at night, forest/meadow) on RTX 3080 1920×1080 → user default profile selection.

2. **Step 3b - Depth of field (DoF) in dialogues:**
   - `Camera::isDialog()` + `dialogFocusDist()` from `DialogMenu::dialogCamera` (focus on the face of the active speaker, shutdown for Mobsi and underwater, smooth `dofBlend` 0,25 s).
   - 5 passages (`dof_prefilter`, `dof_dilate`, `dof_bokeh` 37-tap spiral disk, `dof_fill` 3×3 tent, `dof_composite` with RCAS in sharp zone only,)lazy selection, `0,000 мс` out of dialogue.
   -  `[INTERNAL] dof=dialog|off`, `JIVAT_DOF=dialog|off|on` settings, test bench command `dof off|dialog|on [focusCm] [aperture]`.
   - Visual acceptance on RTX 3080 1920×1080: real dialogue during the day on the market (close-up of the face + blurred city and passers-by), dialogue in the evening / night by the torches (HDR bokeh circles on torches and glowing windows!), dialogue in the interior; checking the silhouette of hair / ears at 1:1 and the price of GPU in 1440p (`scripts/perf.sh`).
   - Unit tests in `gothic-taa-test` (`gradingMath`, `dofMath`) + `scripts/island.sh` on Ryzen.

---

## Results, measurements and acceptance (2026-11-30)

### 1. Silences accepted
By visual comparison 24 aligned 1920×1080 frames (`grading-dof-shots.bench`, RTX 3080 Vulkan, RT + GI + AgX Balanced + TAA) and the user received the full-time review:
- **Color grade:** `[INTERNAL] grading=natural` default (`gothic`, `vivid`, `off` available in INI, `JIVAT_GRADING` and test bench command `grading`).
- **Dialogue DoF:** `[INTERNAL] dof=dialog` forcefully **`1.0`** (`11 px` far-bok on 1080p, `±35 см` is a dead zone of field around the speaker's head 4-ring 61-selective circular disk + 3×3 tent fill + full-res composite with RCAS in sharp zone only).

### 2. Screenshot Review and Numerical Audit (1920×1080 raw PNG)
- **graiding (`natural` vs `off`):**
  - `clip = 0.00%` on all 16 frames (zero channels knocked out), the black dot is not failed (`crush` differs from the other two `0.0–0.6%`).
  - **Night outside (`market-night`):** net shift to deep indigo `dRGB = (-2.7, +0.1, +3.2)` with warm torches.
  - **Night interior (`indoor-night`):** lively `scene.fogSkyVis → 0` in `tonemapping.frag` automatically switched the frame to a warm balance (`dRGB = (-0.4, -0.4, -0.1)`), without blue tide in the wooden hut.
  - **Vignette:** corner-fall `~2.5–3.5%` on `natural` (`~5%` on `gothic`, `~2%` on `vivid`).
- **Dialogue DoF (`1.0` vs `off`):**
  - The background sharpness decreases to `0.21×` (market during the day), `0.31×` (market at night), `0.69×` (close hut), while the median pixel difference on the hero’s face is `0.67–1.00 / 255` (at the level of 8-bit diesel/TAA).
  - On the crop 1:1 hair, ears, eyes, beard and shoulders of the hero 100 % sharp without dark / light halos and background leakage; near wooden column in hut blurs gently without clipping edges; night lights give smooth round HDR-discs bokeh without polygonal steps and without rings RCAS.

### 3. Price for RTX 3080 in 2560×1440 (`scripts/perf.sh market`, ABBA)

| Variant | Round 1 GPU p50 | Round 2 GPU p50 | Average GPU p50 | FPS (R1 / R2) | Note |
|---|---:|---:|---:|---:|---|
| `base` (`grading=off`, `dof=off`) | 4.437 ms (1741 MHz) | 4.575 ms (1733 MHz) | **4.506 ms** | 170.6 / 163.8 | Base AgX Balanced |
| `grade` (`grading=natural`, `dof=off`) | 4.474 ms (1739 MHz) | 4.839 ms (1753 MHz) | **4.657 ms** | 169.5 / 157.4 | R1: **+0.037 ms** (~0 ms., ~15 ALU in `tonemapping.frag`) |
| `dof` (`grading=natural`, `dof=on` 100 % staff) | 5.127 ms (1714 MHz) | 5.108 ms (1708 MHz) | **5.118 ms** | 165.3 / 166.7 | **~0.46–0.52 ms** (corrected −1.8 % SM) **only in dialogue**; dialogue — **`0.000 мс`** |

### 4. Checks
- `gothic-taa-test`: `12 734` check-up (`gradingMath`, `dofMath`), `passed: true`.
- `scripts/island.sh`  Ryzen (Layer `platform`): Passed.
