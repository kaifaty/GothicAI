# Phase report 7 (stage 7.1): GPU-optimization `DirectSunLight-VSM`, `MotionBlur-gather`, `Grass` VS and the experiment `AlphaTest` Front-to-Back

Related documents: [phase plan 7](../../../docs/render-opt-phase7-plan.md), [phase report 6](../2026-12-08-nanite-phase6/README.md), [feature-book](../../../docs/features/engine-streaming.md).

## Outcome of the phase 7.1

| Stepping | Solution | The effect on RTX 3080 (`2560×1440` Vulkan) | Parity (`TAA=0`) and Metal (`MS=1/0`) |
|---|---|---|---|
| **7.1c — `DirectSunLight-VSM`** (`vsm_sun_shadow.glsl` same-page + 5-tap early-out) | **Adopted (default ON)** | **`−20,8…−32,6 %`** (`−0,067…−0,181 мс`) in all 11 angles + acceleration `Translucent` (`−25 %`) and `WaterfallMist` (`−22 %`) | Metal `MAE = 0/255` (`max = 0`), Vulkan `view-1-closeup` general `MAE = 0,0854/255` |
| **7.1d — `MotionBlur-gather`** (adaptive `tapPairs`  `maxSpeed`) | **Adopted (default ON)** | **`−52,3…−53,3 %`** (`−0,186…−0,208 мс`) on overflights of the city (Native and TAAU `0.5`), **`−43,5 %`** (`−0,135 мс`) on `perf-trees/view-1`, `0,000 мс` on statics | Metal `stillMax = 0`, `fastMax = 0`, `slowMae = 0,098/255` |
| **7.1b — `Grass` VS** (`grass.vert`, `grass_mesh.vert`) | **Adopted (default ON)** | Neutral on RTX 3080 (`0,687 → 0,685 мс`, `−0,3 %` at `1890 MHz`), no regression; removes the re-pass of `motionVectors` at the roots (`k == 0`) / in calm and `2–4×` shortens the `atan/sin/cos` cycle by `k >= 5` |  3-point error of Gauss-Legendra `< 0,01 см` (smooth) / `0,115 см` (max. droop `0.93`), `MAE = 0,0854/255` |
| **7.1a — `VisBuffer-HW-AlphaTest` 4-tier Front-to-Back** | **Discarded (pumped)** | First attempt (`cap/4`) overflowed Tier 3  `perf-trees/view-1..3` (`GBuffer +0,88…+3,24 мс`); after fixing `AT2 cap/2` (`0` overflow) showed **`+3,5…+4,1 %` slowdown** on `view-1/5` (frequency normalization)  wave-drain bubbles between 4 indirect calls and loss of cluster locality | Confirms that forest acceleration requires a change in crown architecture (Nanite Voxels vs Tight-Cutout AAA), not a reshuffle 45k-card |

## Measurements RTX 3080 (`2560×1440`, Vulkan, `RT + GI + VSM`, `base-x1-m5`)

Artifacts of runs are stored outside git in `D:\gothic-ai\nanite-phase0\runs\p71-*` on `ryzen-win` (and locally in the agent cache). All `OFF` vs `ON` runs are performed on a single `Gothic2Notr.exe` binary with explicit environmental variable switching `JIVAT_VSM_SUN_EARLY_OUT`, `JIVAT_MOTION_BLUR_ADAPTIVE`, `JIVAT_GRASS_OPT` (`+0 МиБ` VRAM).

### 1. City `highpoly-nanite.bench` (Nativ `2560×1440`, `DISP=1`, SM clock `1770` vs `1755 MHz`)

| Type | Frame P50 (`OFF → ON`) | GPU P50 (`OFF → ON`) | `DirectSunLight-VSM` | `MotionBlur-gather` | `Grass` |
|---|---:|---:|---:|---:|---:|
| `view-1-closeup` | `9,753 → 9,635 мс` (`−0,118`) | **`9,726 → 9,598 мс` (`−0,127 мс`, `−1,3 %`)** | **`0,578 → 0,425 мс` (`−26,4 %`)** | `0,089 → 0,089 мс` (`0,0 %`) | `0,812 → 0,818 мс` (`+0,8 %`, clock `−0,8 %`) |
| `view-2-flythrough` | `9,232 → 8,878 мс` (`−0,354`) | **`9,222 → 8,903 мс` (`−0,319 мс`, `−3,5 %`)** | **`0,427 → 0,324 мс` (`−24,2 %`)** | **`0,390 → 0,182 мс` (`−53,3 %`)** | — |
| `view-3-dense-city` | `9,811 → 9,638 мс` (`−0,173`) | **`9,778 → 9,620 мс` (`−0,158 мс`, `−1,6 %`)** | **`0,497 → 0,376 мс` (`−24,3 %`)** | `0,094 → 0,094 мс` (`0,0 %`) | — |

### 2.  `highpoly-nanite.bench` city with **TAAU `0.5`** (`2560×1440` output, `DISP=1`, fixed frequency SM `1890` vs `1890 MHz`)

| Type | Frame P50 (120 cap) | GPU P50 (`OFF → ON`) | `DirectSunLight-VSM` | `MotionBlur-gather` | `Grass` |
|---|---:|---:|---:|---:|---:|
| `view-1-closeup` | `8,329 → 8,347 мс` | **`5,014 → 4,964 мс` (`−0,050 мс`, `−1,0 %`)** | **`0,148 → 0,114 мс` (`−23,4 %`)** | `0,084 → 0,084 мс` (`0,0 %`) | `0,687 → 0,685 мс` (`−0,3 %`) |
| `view-2-flythrough` | `8,307 → 8,320 мс` | **`4,998 → 4,813 мс` (`−0,186 мс`, `−3,7 %`)** | **`0,111 → 0,087 мс` (`−21,3 %`)** | **`0,356 → 0,170 мс` (`−52,3 %`)** | — |
| `view-3-dense-city` | `8,350 → 8,317 мс` | **`4,878 → 4,846 мс` (`−0,032 мс`, `−0,6 %`)** | **`0,123 → 0,097 мс` (`−20,8 %`)** | `0,087 → 0,088 мс` (`+1,2 %`) | — |

### 3. Forest `perf-trees.bench` (`1 024` ate `AlphaTest`, `2560×1440` native `p71-trees-off` `1830 MHz` vs `p71-ftb-off` `1800 MHz` - clean 7.1b+7.1c+7.1d without 7.1a)

| Type | GPU P50 (`OFF → ON`) | `DirectSunLight-VSM` | `MotionBlur-gather` |
|---|---:|---:|---:|
| `view-1` | **`17,668 → 17,100 мс` (`−0,568 мс`, `−3,2 %` raw / `−4,8 %` clock-norm)** | **`0,710 → 0,556 мс` (`−21,7 %`)** | **`0,309 → 0,175 мс` (`−43,5 %`)** |
| `view-2` | **`12,323 → 12,152 мс` (`−0,171 мс`, `−1,4 %` raw / `−3,0 %` clock-norm)** | **`0,555 → 0,439 мс` (`−20,9 %`)** | `0,102 → 0,097 мс` (`−5,0 %`) |
| `view-3` | `14,358 → 14,386 мс` (`+0,028 мс` with `−1,6 %` clock) | **`0,447 → 0,376 мс` (`−15,9 %`)** | `0,090 → 0,091 мс` |
| `view-4` (`300 м`) | `6,821 → 6,875 мс` (`+0,054 мс` with `−1,6 %` clock) | **`0,364 → 0,286 мс` (`−21,4 %`)** | `0,090 → 0,093 мс` |
| `view-5` (passageway) | **`16,426 → 16,013 мс` (`−0,413 мс`, `−2,5 %` raw / `−4,1 %` clock-norm)** | **`0,623 → 0,442 мс` (`−29,1 %`)** | **`0,549 → 0,481 мс` (`−12,3 %`)** |

### 4. The negative experiment 7.1a (`VisBuffer-HW-AlphaTest` 4-tier Front-to-Back)

After fixing the Tier 3 (`AT2` over `524 288` slots per bucket with a cascade; `GBuffer` overflow completely eliminated) carried out  A/B `p71-ftb-off` (`1800 MHz`) vs `p71-ftb-on` (`1710 MHz`,  `+5,26 %` frequency drift over intact passes `DirectSunLight-VSM`/`VSM-rendering`/`GBuffer`):
- `view-1`: `VisBuffer-HW-AlphaTest` `4,963 → 5,419 мс` (`+9,2 %` raw → **`+3,5 %` slower** frequency-rating).
- `view-2`: `2,480 → 2,565 мс` (`+3,4 %` raw → `−1,7 %` post-ratio).
- `view-3`: `3,357 → 3,502 мс` (`+4,3 %` raw → `+0,5 %` neutrally).
- `view-5`: `3,381 → 3,617 мс` (`+7,0 %` raw → **`+4,1 %` slower** post-ratio).

Reason: splitting one `dispatchMeshIndirect` into 4 consecutive indirect call creates a 3 bubble of wavelengths between tiers and tears the spatial locality of clusters of one crown at the distance boundary. Changes in changes 7.1a completely downloaded (zero growth of code and `+0 МиБ` VRAM).

## Deterministic parity (`TAA=0`) and verification Apple Silicon Metal

- **RTX 3080 Vulkan `2560×1440` `highpoly-shots-det.bench` (`TAA=0`):** `p71-det-off` vs `p71-det-on` — **`MAE = 0,0854/255`** (at `≤ 0,5/255`)tolerance, there are no visual artifacts on the VSM penumbra, grass, water and microtesselation.

![Comparison TAA=0 OFF (left) and ON (right), MAE 0,0854/255](p71-parity.jpg)

- **Apple M1 Pro Metal (`JIVAT_MS=1` and `JIVAT_MS=0`):**
  - `gothic-mesh-impostor-test --gpu`: **PASS** (`JIVAT_MS=1` and `=0`), including new GPU contracts `Stage 7.1c` (`DirectSunLight-VSM` `mae = 0/255, max = 0`) and `Stage 7.1d` (`MotionBlur-gather` `stillMax = 0, slowMae = 0,098/255, fastMax = 0`) and CPU-contract 7.1b gauss-Legendra quadrature.
  - `gothic-vsm-grid-test`, `gothic-grass-test`, `gothic-island-content-test` (`42 588` ) `gothic-island-program-test` (`835` prov.), `scripts/engine_layers.py check --strict` (`0` violations), `scripts/debt.py check` — **PASS**.
