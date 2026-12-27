# Tonmapper of the new generation (AgX / PBR Neutral)

2026-11-30.  3 of Group A ("Significantly Immediately") [`docs/graphics-plan.md`](../../../docs/graphics-plan.md). The goal is to remove the characteristic distortions of the current scalar ACES Narkowicz (blinding of fire to flat yellow, twisting blue magic to cyan, etc. rigid cutting off of bright bright walls and clouds) without loss of contrast and recognition of Khorinis, at zero noticeable price on the GPU.

## 1. How it works in practice – a standard with numbers

The current `acesTonemap()` in `Jivat/shader/lighting/tonemapping.glsl` uses a scalar curve Narkowicz 2015 **casually** and **without** standard multiplier `0.6×`:

- **Grey wedge (display-encoded `pow(out, 1/2.2)`):** linearly `0.10` ACES grant `0.390`at `0.18` — `0.549`,  `0.50` — `0.803`, and `1.00` — `0.905` (near the ceiling).
- **Bright saturated colors (the effect of channel clipping):**
  -  `(8.0, 1.8, 0.15)` → ACES `[1.000, 0.954, 0.498]` (flat, sharp yellow instead of white and gold core).
  -  `(2.5, 0.45, 0.04)` → ACES `[0.971, 0.781, 0.207]` (goes yellow instead of fiery orange).
  - Wall at the torch `(0.9, 0.35, 0.08)` → ACES `[0.893, 0.725, 0.336]` (yellow).
  -  `(0.15, 0.6, 4.0)` → ACES `[0.498, 0.835, 0.988]` (Gone to Cyanide).

For comparison, the calculation of the reference **Blender 4.0 / Three.js AgX** (linear sRGB → Rec.2020 → `AgXInsetMatrix` → log2 `[-12.47393, 4.026069]` → 6-degree  `agxDefaultContrastApprox` → look in log space `AgXOutsetMatrix` → EOTF `pow(2.2)` → Rec.2020 → Linear sRGB)  **Khronos PBR Neutral**:

| Linear entrance | ACES (current) | AgX Base (`1.5×`) | AgX Punchy (`1.8×`, `p=1.35`, `s=1.35`) | PBR Neutral (`1.0×`) |
|---|---:|---:|---:|---:|
| Gray `0.02` (shadow) | `0.126` | `0.210` | `0.141` | `0.066` |
| Grey `0.05` | `0.242` | `0.345` | `0.266` | `0.151` |
| Grey `0.10` | `0.390` | `0.464` | `0.389` | `0.278` |
| Grey `0.18` (mid-gray) | `0.549` | `0.570` | `0.504` | `0.409` |
| Grey `0.50` | `0.803` | `0.744` | `0.705` | `0.703` |
| Grey `1.00` | `0.905` | `0.841` | `0.819` | `0.938` |
| Grey `4.00` | `0.988` | `0.958` | `0.955` | `0.992` |
| The core of fire `(8, 1.8, 0.15)` | `1.00, 0.95, 0.50` | `1.00, 0.92, 0.82` | **`1.00, 0.90, 0.75`** | `1.00, 0.80, 0.74` |
| End of fire `(2.5, 0.45, 0.04)` | `0.97, 0.78, 0.21` | `0.98, 0.77, 0.61` | **`1.00, 0.71, 0.46`** | `0.99, 0.59, 0.46` |
| Banner `(0.5, 0.05, 0.04)` | `0.80, 0.24, 0.21` | `0.79, 0.43, 0.38` | **`0.83, 0.29, 0.23`** | `0.71, 0.17, 0.12` |
| Blue magic `(0.15, 0.6, 4)` | `0.50, 0.84, 0.99` | `0.71, 0.84, 1.00` | **`0.62, 0.82, 1.00`** | `0.60, 0.66, 0.99` |
| Sky `(0.25, 0.55, 1.25)` | `0.64, 0.82, 0.93` | `0.67, 0.78, 0.88` | **`0.58, 0.75, 0.92`** | `0.51, 0.74, 0.96` |

All four Blender 4.0 / Three.js (`LINEAR_SRGB_TO_REC2020`, `AgXInsetMatrix`, `AgXOutsetMatrix`, `LINEAR_REC2020_TO_SRGB`) retains the white point `[1, 1, 1] → [1, 1, 1]` exactly to 6 characters after the decimal point (unlike the simplified matrix from the Minimal AgX blog, where the sum of lines is deviated from the `0,014 %`).

## 2. How others decide and what traps are there

- **Blender 4.0+, Three.js, Godot 4.3+** switched to AgX (Troy Sobotka / EaryChow) with separate inset/outset matrices in space Rec.2020 and polynomial approximation of sigmoids instead of heavy 3D LUT.
- **The 1 Trap is a double gamma:** `agxDefaultContrastApprox` giveaway display-encoded meaning (~gamma 2.2). Since our `gameTonemap()` is `pow(color, vec3(s.gamma))` at the end (saving the custom `[VIDEO] zVidGamma`),  `AgXOutsetMatrix` **mandatory** step linearization `pow(max(val, 0.0), vec3(2.2))` before translation `LINEAR_REC2020_TO_SRGB`. Otherwise, the picture becomes white.
- **The 2 Trap "is flat grey" AgX Base:** pure AgX Base without look- Profile noticeably raises shadows (`0.02 → 0.210` against `0.126` at ACES) and blurs red shades (the banner goes pink). Look **Punchy** (`power = 1.35`, `saturation = 1.35`, ASC-CDL **inside** AgX log-the space strictly between the sigmoid and `AgXOutsetMatrix`, rather than over the sRGB) !, returns deep shadows (`0.141`) and saturated mid-tone while maintaining the soft shoulder of lights.
- ** 3 Trap – Shifting Exposure to the Jivat ACES:** since `acesTonemap` in Jivat does not multiply input to `0.6`, raw AgX (`1.0×`) looks darker in medium tones. Exposure alignment (`~1.8×` for Punchy, `~1.5×` for Base) combines `0.10` linear gray (`0.389` vs. `0.390`) and gives a net supply of lights `0.5–8.0`.
- **The 4 Trap: Do not touch `acesTonemapInv`  `textureAlbedo` / `textureEmmisive`:** original Gothic textures are decoded into the physical albedo range via `acesTonemapInv(linear*0.78+0.001)*5.0`, and our PBR materials and `eye_meter.comp` are calibrated to the same range. You only need to change the final display tonmapper `gameTonemap`, without touching the decoding of the albedo in the G buffer and rays.

## 3. What our engine can do is code

- **The only point of tonmapping:** `gameTonemap(vec3 color, const VideoSettings s)` in [`Jivat/shader/lighting/tonemapping.glsl`](../../../Jivat/shader/lighting/tonemapping.glsl). Only two shaders call her:
  - [`Jivat/shader/lighting/tonemapping.frag`](../../../Jivat/shader/lighting/tonemapping.frag) (4 variant: `tonemapping`, `tonemapping_up`, `tonemapping_bloom`, `tonemapping_taa`);
  - [`Jivat/shader/antialiasing/cmaa2/deferred_color_apply_2x2.frag`](../../../Jivat/shader/antialiasing/cmaa2/deferred_color_apply_2x2.frag).
- **Push constants:** `VideoSettings` now 16 byte (`brightness`, `contrast`, `gamma`, `mulExposure`). Extension to 32 bytes (`uint tonemapMode; float agxExposure; float agxPower; float agxSaturation;`) fits into the 44 byte even in the largest `tonemapping_taa.frag`, does not produce new SPIR-V variants and gives one coherent uniform-brunch (price on GPU ~0 ms).
- **Switches and test bench:**
  - `[INTERNAL] tonemap` (`agx` default-on-acceptance 2026-11-30; significance `agx`, `aces`, `agx-base`, `neutral`);
  - `JIVAT_TONEMAP=agx|aces|agx-base|neutral` overlap INI;
  - `JIVAT_AGX_LOOK=<exposure>,<power>,<saturation>` for selection of parameters without reassembly (silence `1.75,1.22,1.25`);
  -  `tonemap <mode>` test bench command (modeled after `vsm study` / `ssao study` in `testbench_camera.cpp`) to capture pixel matching frame pairs in one run.

## 4. Acceptance procedure

- **Mathematical contract (CPU):**  `common/graphics/tonemapping.h` ( `tonemapping.glsl` mirror) module in `gothic-taa-test`:
  - neutrality of the gray wedge (channel deviation ≤ `1e-5`), monotony, correctness of `[0, 1]` boundaries without NaN/Inf at inputs `[0 .. 1000]`;
  - smooth desaturation of bright orange and blue to white in AgX vs. yellow/cyan clipping ACES;
  - parsing of regime names and `JIVAT_AGX_LOOK`.
- **Visual acceptance by the user (RTX 3080, 1920×1080, VSM + GI + TAA + bloom):** one run of the `tonemap-shots.bench` booth shoots the same shots (`aces`, `agx`, `agx-base`, `neutral`) on five stages of Khorinis:
  1. `xardas-fire` (23:00 — fireplace in the tower of Xardas, the core of the flame and warm light);
  2. `market-noon` (12:00 — horinis market, stone, wood, bright sky, red tents);
  3. `market-sunset` (19:30 — sunset, sliding warm light, sky);
  4. `market-night` (23:00 — night-market);
  5. `gate-night` (23:30 — dark gates without close lamps, checking deep shadows).

## 5. Results on RTX 3080 and acceptance (2026-11-30)

Two facts emerged in the first run (`AgX Punchy 1.80 / 1.35 / 1.35`):
- `Khronos PBR Neutral` it gives a noticeable purple hue in the very dark blue shadows of the night (due to `offset = 0.04` subtracting from the minimum channel at linear brightness below `0.04`), so it is not suitable for silence.
- `AgX Punchy` (`power = 1.35`)  ACES is significantly better in fire (`xardas-fire`) and awnings, but in an unlit night (`gate-night`) the average brightness of shadows falls on the ground −35 % (`0.040 → 0.026`).

The second **AgX Balanced (`1.75 / 1.22 / 1.25`)** run retained the white-gold core of the flame and rich color, while returning the readability of night (shadows values `mean luma / p99 / sat`, 1920×1080):

| Scene | ACES (former) | AgX Punchy (`1.80 / 1.35 / 1.35`) | AgX Balanced (`1.75 / 1.22 / 1.25`) |
|---|---:|---:|---:|
| `xardas-fire` | `0.142 / 0.555 / 0.133` | `0.131 / 0.509 / 0.185` | **`0.152 / 0.539 / 0.188`** |
| `market-noon` | `0.195 / 0.626 / 0.074` | `0.190 / 0.555 / 0.091` | **`0.214 / 0.583 / 0.086`** |
| `market-sunset` | `0.204 / 0.678 / 0.074` | `0.202 / 0.599 / 0.089` | **`0.227 / 0.625 / 0.084`** |
| `market-night` | `0.097 / 0.496 / 0.069` | `0.090 / 0.467 / 0.086` | **`0.106 / 0.499 / 0.085`** |
| `gate-night` | `0.040 / 0.102 / 0.022` | `0.026 / 0.111 / 0.033` | **`0.036 / 0.135 / 0.036`** |

In three comparison bands (`ACES | AgX Punchy 1.35 | AgX Balanced 1.22`), the user adopted **AgX Balanced (`1.75 / 1.22 / 1.25`)** as the new default tonmapper (`[INTERNAL] tonemap=agx`), instantly rollback to `aces` (or `agx-base` / `neutral`) via config, `JIVAT_TONEMAP` or test bench command `tonemap`.
