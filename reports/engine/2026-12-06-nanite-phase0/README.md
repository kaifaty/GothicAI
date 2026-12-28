#  0 phase: "High-Poly World"stress test bench and basic telemetry 1440p

Date: 2026-12-06
Branch: `docs/nanite-geometry-plan` (base `d6638d7d0`)
Render edits: **0** (`git diff origin/main -- Jivat/common/graphics/ Jivat/shader/` empty)
Related documents: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md), [`reports/engine/2026-11-18-cluster-lod/README.md`](../2026-11-18-cluster-lod/README.md), [`reports/engine/2026-12-05-landscape-far-tiles/README.md`](../2026-12-05-landscape-far-tiles/README.md).

## 1. Purpose and target architectural context

According to `AGENTS.md`, the entire game’s architectural goal and subsystem budgets are separated from the current base measurements to the start of the Phase 1–4:

- **Objective of (the game architectural):** **120 FPS (`8,33 мс` full-frame)**  1 000 000 individually NPC, **`0` simplification**, **`100 %` bit-parity** (`Society` / `npc-day-parity`).
- **Target subsystem budgets of the plan (RTX 3080, `2560×1440`, Phase 1–3):** `Cluster BVH + 2-pass Hi-Z ≤ 0,35 мс` (`≤ 32 МиБ`), `VisBuffer + Resolve ≤ 1,75 мс`, `ClusterPagePool 256–512 МиБ`, `VSM ≤ 0,80 мс`, `RT Proxy BLAS ≤ 96 МиБ`; summation budget of static geometry — **`≤ 2,10 мс` GPU / `≤ 640 МиБ` VRAM**.
- **Purpose of the Phase 0:** without a single edit render fix the basic breakdown of GPU-passes and VRAM on `NEWWORLD ×1` and `g16` in native `2560×1440` (0.1 Step) and build reproducible `50–100M` initial triangles with a `orm.a` elevation map (0.2 step) to measure the actual VRAM/OOM ceiling, the price of flat `cluster_lod_cut` and the degradation of `GBuffer` on subpixel triangles.

---

## 2. Stand, method and isolation of runs

- **Test setup:** `ryzen-win` (Windows 11 x64, NVIDIA GeForce RTX 3080 10 GiB VRAM, driver `621.47`, Vulkan; physical monitor `1920×1080`).
- **Build:**  `d6638d7d0` committ, `RelWithDebInfo` configuration with `JIVAT_ENABLE_FRAME_PROFILE=ON`, `JIVAT_ENABLE_APP_CADENCE=ON`, `TEMPEST_BUILD_SHARED=OFF` (`0` edits in render: `Jivat/common/graphics/` and `Jivat/shader/` unchanged;  [`Jivat/common/mainwindow.cpp`](../../../Jivat/common/mainwindow.cpp) layer `gothic` `FrameProfile::flush()` / `AppCadence::flush()` calls are carried out to `Gothic::inst().setGame(...)`).
- **Native `2560×1440` without engine edits:** `WindowsApi::implCreateWindow` (`windowsapi.cpp`) ignore `TEMPEST_WINDOW_SIZE` and create a window `800×600`. The launcher [`scripts/windows/run_perf_1440p.ps1`](../../../scripts/windows/run_perf_1440p.ps1) after the window appears applies Win32 `WS_VISIBLE | WS_POPUP` (`0x90000000`) and `SetWindowPos(0, 0, 2560, 1440)`, reverts `GetClientRect == 2560×1440` (re-creating swapchain, G-Buffer and Hi-Z bottom `2560×1440`) [`scripts/nanite_phase0_telemetry.py`](../../../scripts/nanite_phase0_telemetry.py) demand `[bench] drawable 2560x1440` as the final resolution in `log.txt`.
- **Insulation and frequency:** each run starts in a separate `<OutDir>\run` directory with a pure `Gothic.ini` (`zMaxFps=0`, `vidResIndex=0` = 100 % scale, sound off, `ALSOFT_DRIVERS=null`), `JIVAT_GPU_PASSES=1`, `JIVAT_LOADPROBE=1`, `JIVAT_FAR_TILES=1`, external `nvidia-smi` survey each `250 мс`. For stock runs of `×1` and `g16`, a clear empty `JIVAT_CONTENT=D:\gothic-ai\nanite-phase0\empty-content` directory is transmitted (in Windows, an empty string removes the environment variable and loads user content; in all 10 stock runs `content_loads = []`).
- **Transparent features of the test bench and the completion of the process:**
  1. **Procedure for the discharge of telemetry in `MainWindow::~MainWindow()`:** 4- `FrameProfile::flush()` / `AppCadence::flush()` lowercase ordering before `Gothic::inst().setGame(...)` enabled  [`Jivat/common/mainwindow.cpp`](../../../Jivat/common/mainwindow.cpp) (shell layer `gothic`, `0` render edits; revision PR #2086) to keep fresh checkout reproduced telemetry without local patches;  `-AllowedPostBenchExitCodes 3` is also transmitted in the launcher for pre-existing fall of the `Voice::~Voice()` destructor when exiting after `[bench] done` - in all 12 runs `bench_done=True`, `overflow=0`, `invalid_gpu_rows=0`.
  2. To transfer the original installation to the fresh base `26bfb9eb...` at the start of `content-convert base`, bypass `utf8.manifest` (CP-1252 at the reading stage of the source base was used);  `stress-base --subdivide 0` (`base-x1`) and `--subdivide 2` (`base-g16` with `fartiles.wft`).
  3. Because `VSwapchain::findSwapPresentMode` chooses `VK_PRESENT_MODE_FIFO_KHR` (VSync 120 Hz),  `frame_ms` wall limited to top ~8,33 ms; the real GPU load is measured through Vulkan-timestemp `gpu_ns` and `.gpu.csv`.
- ** `Visibility#0` / `Visibility#1` and Couple Ablation Confoundation `LOD=1/0`:**
  - In `.gpu.csv`, the `Visibility` marker is written twice per frame: **`Visibility#0`** (0: `clusterInit` + `selectClusterLodCut` [`cluster_lod_cut.comp`] + `V_HiZ`) and **`Visibility#1`** (1: `V_Main` + shadow cascades `visibility_pass`). The `nanite_phase0_telemetry.py` parser divides them in chronological order and sums up the repeat passes (`GBuffer`, `VSM-*`, `GI-*`) within each attempt before calculating `mean`/`p95`/`p99`.
  - When `0` edits render paired comparison `JIVAT_CLUSTER_LOD=1` vs `0` is **paired ablation of visibility/hierarchy**: `JIVAT_CLUSTER_LOD=0` disables the download of the `.wcb`/`.clod` (`CookedChunkSource::readHierarchy=false`), it changes both `selectClusterLodCut` and the amount of work `V_HiZ` has inside `Visibility#0`.

---

## 3.  0.1 - Basic telemetry `NEWWORLD ×1` and `g16` (`2560×1440`)

All runs below are performed with `JIVAT_FAR_TILES=1`, `empty-content` and verified `drawable=2560x1440`, `OOM=False`, `invalid_gpu_rows=0`. The passage times are given in **ms** (`mean / p95`; for `GPU total` — `mean / p95 / p99`).

### Summary table of GPU passes and VRAM (`NEWWORLD ×1` and Q `g16`, `2560×1440`)

| The run (world/scenario / LOD) | Footage | FPS | `Vis#0` (`cluster_lod_cut+V_HiZ`) | `Vis#1` (`visibility_pass`) | `HiZ` | `GBuffer` | `VSM` | `RT-TLAS` s. (act., mean/p95)/nothing. | `GI` | `Other/Post` | `GPU total` (mean / p95 / p99) | VRAM: `nvidia-smi` peak / `[loadprobe]` / `RtScene` BLAS (`land`) |
|---|---:|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|---|
| `x1` / `streaming-flythrough` (`LOD=1`) | 18827 | 118.65 | 0.012 / 0.013 | 0.011 / 0.012 | 0.246 / 0.369 | 0.306 / 0.552 | 0.477 / 0.760 | 74/18829 (0.4%), 0.279/0.299 \| 0.001/0.000 | 1.658 / 2.139 | 4.122 / 5.401 | 6.842 / 8.556 / 12.114 | 3445 MiB / 1629.8 MiB / 70.7 MiB (`59.0`) |
| `x1` / `streaming-flythrough` (`LOD=0`) | 18644 | 117.51 | 0.013 / 0.015 | 0.012 / 0.013 | 0.271 / 0.442 | 0.340 / 0.617 | 0.517 / 0.930 | 67/18646 (0.4%), 0.297/0.315 \| 0.001/0.000 | 1.763 / 2.285 | 4.653 / 5.911 | 7.579 / 9.167 / 13.075 | 3479 MiB / 1629.7 MiB / 70.7 MiB (`59.0`) |
| `x1` / `perf-market` (`LOD=1`) | 3799 | 118.80 | 0.013 / 0.016 | 0.010 / 0.012 | 0.176 / 0.208 | 0.183 / 0.211 | 0.655 / 0.775 | 0/3803 (0.0%), — \| 0.000/0.000 | 0.968 / 1.292 | 3.969 / 6.678 | 5.982 / 8.789 / 8.922 | 3445 MiB / 1628.6 MiB / 70.7 MiB (`59.0`) |
| `x1` / `perf-harbour` (`LOD=1`) | 3839 | 120.01 | 0.011 / 0.013 | 0.010 / 0.012 | 0.174 / 0.191 | 0.173 / 0.189 | 0.506 / 0.558 | 0/3843 (0.0%), — \| 0.000/0.000 | 1.011 / 1.239 | 3.269 / 3.421 | 5.161 / 5.504 / 5.859 | 3447 MiB / 1629.6 MiB / 70.8 MiB (`59.1`) |
| `x1` / `perf-forest` (`LOD=1`) | 3839 | 120.05 | 0.011 / 0.012 | 0.010 / 0.011 | 0.270 / 0.330 | 0.392 / 0.542 | 0.690 / 0.898 | 0/3843 (0.0%), — \| 0.000/0.000 | 0.969 / 1.273 | 3.597 / 4.215 | 5.947 / 6.963 / 7.122 | 3447 MiB / 1630.5 MiB / 70.6 MiB (`59.0`) |
| `g16` / `streaming-flythrough` (`LOD=1`) | 17980 | 113.32 | 0.024 / 0.027 | 0.023 / 0.024 | 0.344 / 0.698 | 0.602 / 1.270 | 0.864 / 1.653 | 39/17982 (0.2%), 0.338/0.584 \| 0.001/0.000 | 2.028 / 2.966 | 4.436 / 5.654 | 8.332 / 10.338 / 13.283 | 4855 MiB / 3039.5 MiB / 596.4 MiB (`502.6`) |
| `g16` / `streaming-flythrough` (`LOD=0`) | 18166 | 114.49 | 0.025 / 0.028 | 0.023 / 0.024 | 0.341 / 0.691 | 0.597 / 1.258 | 0.859 / 1.645 | 137/18168 (0.8%), 0.308/0.324 \| 0.002/0.000 | 1.973 / 2.782 | 4.389 / 5.659 | 8.220 / 10.103 / 13.566 | 4846 MiB / 3038.1 MiB / 596.4 MiB (`502.6`) |
| `g16` / `perf-market` (`LOD=1`) | 3775 | 118.04 | 0.022 / 0.025 | 0.021 / 0.023 | 0.232 / 0.285 | 0.277 / 0.391 | 1.117 / 1.570 | 0/3779 (0.0%), — \| 0.000/0.000 | 1.018 / 1.357 | 4.018 / 6.713 | 6.713 / 9.034 / 9.187 | 4716 MiB / 2909.1 MiB / 596.3 MiB (`502.5`) |
| `g16` / `perf-harbour` (`LOD=1`) | 3839 | 120.02 | 0.020 / 0.023 | 0.020 / 0.023 | 0.222 / 0.254 | 0.267 / 0.379 | 0.911 / 1.183 | 0/3843 (0.0%), — \| 0.000/0.000 | 1.055 / 1.299 | 3.336 / 3.466 | 5.840 / 6.490 / 6.789 | 4716 MiB / 2910.5 MiB / 596.7 MiB (`502.9`) |
| `g16` / `perf-forest` (`LOD=1`) | 3730 | 116.62 | 0.025 / 0.024 | 0.022 / 0.025 | 0.365 / 0.689 | 0.839 / 1.410 | 1.235 / 1.925 | 0/3734 (0.0%), — \| 0.000/0.000 | 1.106 / 1.521 | 3.718 / 4.771 | 7.317 / 9.233 / 9.537 | 4718 MiB / 2909.9 MiB / 596.3 MiB (`502.6`) |

Additional meters and geometry residency (`LOD=1`):
- **`x1` (`streaming-flythrough`):** average per frame `362 211` triug., `1411.1` clusters, `2275.9` mellets;  `ClusterLod` peak geometry `44.1 / 52.0 MiB` (`13 902` smacklets), `RtScene` `5 369 536` triug., `TLAS 7.2 MiB`, `tex_device_usage_peak 1832.2 MiB`, `WorkingSet / Private` `1652.5 / 3210.1 MiB`. Segment `fly`: GPU `7.298 / 9.081 / 12.453 мс` (`118.39 FPS`).
- **`g16` (`streaming-flythrough`):** average per frame `1 971 444` triug., `3574.9` clusters, `11 432.4` mellets;  `ClusterLod` peak geometry `382.2 / 390.0 MiB` (`120 432` smacklets), `RtScene` `41 500 416` triug., `TLAS 10.8 MiB`, `tex_device_usage_peak 3248.8 MiB`, `WorkingSet / Private` `3885.1 / 5194.9 MiB`. Segment `fly`: GPU `9.191 / 11.039 / 13.959 мс` (`107.09 FPS`).
- **Critical points `g16`:** `perf-market/view-3` (`8.925 / 9.162 / 9.367 мс`, `111.83 FPS` — as in `x1`, where `view-3` gives `8.676 мс` because of `Other/Post = 6.503 мс`), `perf-forest/view-3` (`8.546 / 8.935 / 9.672 мс`, `VSM = 1.790 мс`) and `perf-forest/view-4` (`9.108 / 9.411 / 9.635 мс`, `109.62 FPS`, `GBuffer = 1.360 мс`, `VSM = 1.336 мс`).

### A paired ablation of visibility/hierarchy on `streaming-flythrough` (`JIVAT_CLUSTER_LOD=1` vs `0`)

| Set | Segment | `Vis#0 LOD=1` (mean/p95) | `Vis#0 LOD=0` (mean/p95) | `ΔVis#0` (mean/p95) | `Vis#1 LOD=1` (mean/p95) | `Vis#1 LOD=0` (mean/p95) | `ΔVis#1` (mean/p95) |
|---|---|---:|---:|---:|---:|---:|---:|
| `NEWWORLD ×1` | `overall` | 0.012 / 0.013 | 0.013 / 0.015 | -0.001 / -0.002 | 0.011 / 0.012 | 0.012 / 0.013 | -0.001 / -0.001 |
| `NEWWORLD ×1` | `streaming-flythrough/run` | 0.012 / 0.013 | 0.013 / 0.015 | -0.001 / -0.002 | 0.011 / 0.012 | 0.012 / 0.013 | -0.001 / -0.001 |
| `NEWWORLD ×1` | `streaming-flythrough/fly` | 0.012 / 0.013 | 0.014 / 0.015 | -0.002 / -0.002 | 0.012 / 0.013 | 0.013 / 0.013 | -0.002 / +0.000 |
| `NEWWORLD g16` | `overall` | 0.024 / 0.027 | 0.025 / 0.028 | -0.001 / -0.001 | 0.023 / 0.024 | 0.023 / 0.024 | -0.000 / +0.000 |
| `NEWWORLD g16` | `streaming-flythrough/run` | 0.024 / 0.026 | 0.024 / 0.028 | -0.001 / -0.002 | 0.023 / 0.024 | 0.023 / 0.024 | -0.000 / +0.000 |
| `NEWWORLD g16` | `streaming-flythrough/fly` | 0.027 / 0.028 | 0.028 / 0.030 | -0.001 / -0.002 | 0.026 / 0.025 | 0.025 / 0.025 | +0.000 / +0.000 |

**Step-by-step 0.1:** On `NEWWORLD ×1` and even `g16` with `FAR_TILES=1`, flat `Visibility#0` remains cheap (`0,012–0,027 мс`), but the `×1 → g16` landscape compaction is already in the current piping line raises the GPU frame above `8,33 мс` (`mean = 8,332 мс`, `p99 = 13,283 мс`) and increases `RtScene` BLAS from `70,7` to **`596,4 МиБ`** (`8,4×`), a Total peak VRAM with `3445` to **`4855 МиБ`** (`+1410 МиБ`).

---

## 4.  0.2 Stress Stand `highpoly-nanite.bench` (`84M` of the original triangles)

### Composition of generated stress assets (`scripts/content/highpoly_bench_assets.py`)

Generation parameters (`seed=73013`, `tile_grid=250`, `tex_size=512`, `instances=12`):
- **Rock (`OWN_HP_CLIFF_00..15`):** `16` (`4×4`, `20×20 м`), `1 008 016` vertices, **`2 000 000`** unique triangles.
- **The wall (`OWN_HP_WALL_00..07`):** `8` (`4×2`, `20×10 м`), `504 008` vertices, **`1 000 000`** unique triangles.
- **A cobbled plaza (`OWN_HP_PLAZA_00..31`):** `32` tile (`8×4`, `40×20 м`), `2 016 032` vertices, **`4 000 000`** unique triangles.
- **Totally:** `56`  GLB-tiles (`63 001 ≤ 65 535` vertices and `125 000` triug. per tile), `3 528 056` unique vertices, `7 000 000` unique triangles for assembly.  `worlds/NEWWORLD/vobs.d/highpoly-nanite.json` contains `12` assemblies (`672` vob, `"collision": "none"`, heroic complex `[4700, 320, -6150]` cm in Khorinis harbor + 11 dense assemblies on the coastal shelf) = **`84 000 000` reference triangles**.
- **Textures and materials:** `512×512` `BC1` albedo, `DXT5nm` normal, `BC3` `linear_alpha=True` `orm.a` (8-bit map of heights,) `"parallax": {"scale": 0.035, "source": "alpha"}` in `materials.json`.
- **Two content options:** raw `content-highpoly` (`JIVAT_CLUSTER_LOD=0`, OFF-base L0) and baked `content-highpoly-clod` via `content-convert.exe cook-mesh-lod` (`JIVAT_CLUSTER_LOD=1`, `.clod` prototype).

### Comparison of `highpoly-84m-lod0` (OFF-base L0) and `highpoly-84m-lod1` (`.clod`) in `2560×1440`

| Run/Segment | Footage | FPS | `Vis#0` (mean/p95) | `Vis#1` (mean/p95) | `HiZ` (mean/p95) | `GBuffer` (mean/p95) | `VSM` (mean/p95) | `RT-TLAS` slug. | `GI` (mean/p95) | `Other/Post` (mean/p95) | `GPU total` (mean / p95 / p99) | Triuge. / clusters/mullets (mean/frame) |
|---|---:|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|---:|
| **`LOD=0` overall** | 1674 | 64.39 | 0.088 / 0.343 | 0.205 / 0.599 | 1.843 / 4.709 | **4.435 / 8.375** | 3.299 / 4.597 | 10/1677 (0.6%), 0.356/0.586 \| 0.002/0.000 | 1.211 / 1.841 | 4.401 / 4.713 | **15.497 / 23.459 / 24.177** | 46 273 674 / 10390.8 / 396360.2 |
| `LOD=0` `view-1-closeup` | 726 | 90.88 | 0.082 / 0.342 | 0.075 / 0.068 | 0.558 / 0.756 | 2.660 / 2.779 | 2.142 / 2.190 | 0/727 (0.0%), — \| 0.000/0.000 | 1.054 / 1.155 | 4.411 / 4.744 | 10.991 / 11.192 / 11.406 | 15 811 004 / 2552.9 / 106385.8 |
| `LOD=0` `view-2-flythrough` | 604 | 60.39 | 0.118 / 0.380 | 0.253 / 0.589 | 1.858 / 4.464 | 4.368 / 8.948 | 3.984 / 4.578 | 10/605 (1.7%), 0.356/0.586 \| 0.006/0.000 | 1.508 / 1.974 | 4.370 / 4.641 | 16.492 / 23.302 / 24.654 | 52 265 838 / 14626.6 / 459081.9 |
| `LOD=0` `view-3-dense-city` | 344 | **42.96** | 0.051 / 0.046 | 0.397 / 0.605 | **4.523 / 4.767** | **8.291 / 8.407** | 4.538 / 4.657 | 0/345 (0.0%), — \| 0.000/0.000 | 1.019 / 1.248 | 4.433 / 4.658 | **23.262 / 23.674 / 24.134** | **100 042 951** / 19495.1 / 898213.4 |
| **`LOD=1` overall** | 1840 | 70.78 | **0.733 / 0.893** | 0.263 / 0.484 | 0.661 / 0.855 | 2.283 / 3.000 | **4.356 / 5.643** | 10/1843 (0.5%), 0.392/0.590 \| 0.002/0.000 | 1.302 / 1.934 | 4.493 / 4.822 | **14.109 / 15.531 / 15.768** | 7 802 449 / 79274.5 / 97632.5 |
| `LOD=1` `view-1-closeup` | 646 | 80.79 | 0.736 / 0.878 | 0.226 / 0.477 | 0.690 / 0.859 | 2.078 / 2.304 | 2.741 / 2.757 | 0/647 (0.0%), — \| 0.000/0.000 | 1.353 / 1.591 | 4.522 / 4.875 | 12.362 / 12.555 / 12.794 | 1 975 682 / 7192.6 / 12020.4 |
| `LOD=1` `view-2-flythrough` | 673 | 67.35 | 0.742 / 0.891 | 0.279 / 0.516 | 0.623 / 0.819 | 2.053 / 2.998 | 5.139 / 5.736 | 10/674 (1.5%), 0.392/0.590 \| 0.006/0.000 | 1.493 / 1.988 | 4.461 / 4.771 | 14.821 / 15.565 / 15.990 | 9 980 993 / 103073.6 / 125612.8 |
| `LOD=1` `view-3-dense-city` | 521 | 65.06 | **0.717 / 0.894** | 0.287 / 0.483 | 0.675 / 0.881 | 2.834 / 3.019 | **5.345 / 5.422** | 0/522 (0.0%), — \| 0.000/0.000 | 0.990 / 1.257 | 4.499 / 4.713 | 15.355 / 15.558 / 15.856 | 12 213 066 / 137908.2 / 167641.4 |

### VRAM process memory on `highpoly-nanite.bench` (`84M` triangles)

| Metric | `highpoly-84m-lod0` (OFF) | `highpoly-84m-lod1` (`.clod`) | Difference (`LOD=1 - LOD=0`) |
|---|---:|---:|---:|
| `nvidia-smi memory.used` peak / mean | **4719.0** / 4270.5 MiB | **5847.0** / 4853.0 MiB | **+1128.0 MiB** (+582.5 MiB mean) |
| `nvidia-smi memory.free` min | 5335.0 MiB | 4207.0 MiB | −1128.0 MiB |
| `[loadprobe] gpu_mb` peak | 2799.9 MiB | **3468.7 MiB** | **+668.8 MiB** |
| `RtScene` BLAS / `landscape_blas` / TLAS | 538.0 / 59.1 / 7.8 MiB | 539.9 / 59.1 / 7.8 MiB | +1.9 MiB (89.4M → 89.7M RT tris) |
| `Process WorkingSet / Private` | 1912.3 / 4637.1 MiB | 2875.8 / **6740.3 MiB** | +963.5 / **+2103.2 MiB** |
| OOM | `False` | `False` | Instant 7M unique triuges. |

### Pair ablation `highpoly-84m` (`JIVAT_CLUSTER_LOD=1` vs `0`)

| Segment | `Vis#0 LOD=1` (mean/p95) | `Vis#0 LOD=0` (mean/p95) | `ΔVis#0` (mean/p95) | `ΔGBuffer` (mean/p95) | `ΔTotalPassSum` (mean/p95) |
|---|---:|---:|---:|---:|---:|
| `overall` | 0.733 / 0.893 | 0.088 / 0.343 | **+0.644 / +0.550** | -2.152 / -5.375 | -1.392 / -7.931 |
| `perf-highpoly/view-1-closeup` | 0.736 / 0.878 | 0.082 / 0.342 | +0.655 / +0.536 | -0.583 / -0.475 | +1.366 / +1.363 |
| `perf-highpoly/view-2-flythrough` | 0.742 / 0.891 | 0.118 / 0.380 | +0.624 / +0.511 | -2.315 / -5.950 | -1.668 / -7.726 |
| `perf-highpoly/view-3-dense-city` | 0.717 / 0.894 | 0.051 / 0.046 | **+0.666 / +0.848** | **-5.457 / -5.388** | -7.905 / -8.114 |

### Key findings of the Step 0.2

1. **Why `84M` Instant Triangles Didn't Give OOM, but `.clod` Burns the Stock VRAM:** `84M` triangles are formed by `12` instances of the same `56` mesh (`7M` unique triangles) therefore, both the buffers of the mesh and `RtScene` BLAS (`538,0–539,9 МиБ` at `89,4–89,7M` triug. in the scene) are divided between the instances. However, enabling `.clod` (`LOD=1`) loads into VRAM and RAM complete uncompressed DAG without page-by-page LRU:  `nvidia-smi` peak jumps from `4719` to **`5847 МиБ` (`+1128 МиБ`)**, `[loadprobe] gpu_mb` before `3468,7 МиБ` (`+668,8 МиБ`) `PrivateMemorySize64` before-process **`6740,3 МиБ` (`+2103,2 МиБ`)**. On `50–100M` **unique** triangles RTX 3080 (10 GiB) guaranteed to rest in OOM without compressed `ClusterPagePool` (Phase 1).
2. **Subpixel collapse of `GBuffer` and `HiZ` on the OFF base (`LOD=0`):** without cluster LOD in `view-3-dense-city`, the engine passes through the frame of the **`100,04M`** triangles (`898 213,4` slugs / frames; run-off `122,64M`). Because of the subpixel triangles and 2×2 quad overdraw, only **`GBuffer`** occupies **`8,291 мс` mean (`8,407 мс` p95)** `HiZ` — **`4,523 мс` (`4,767 мс` p95)**.  `view-3-dense-city` — **`23,262 мс` GPU (`24,134 мс` p99, `42,96 FPS`)**, which is worse in **3×**  `8,33 мс`.
3. **The ceiling of the flat `cluster_lod_cut` (`Visibility#0`) and `VSM` on `LOD=1`:** baked `.clod` cuts triangles to `7,80M` overall (`12,21M` in `view-3-dense-city`), abbreviating `GBuffer` to `2,9×` (`8,291 → 2,834 мс`) and `HiZ` in `6,7×` (`4,523 → 0,675 мс`). But the flat passage of `Visibility#0` grows from `0,012–0,024 мс` (on the runoff world) to **`0,733 мс` mean / `0,893 мс` p95 / `0,896 мс` p99** (`ΔVis#0 = +0,644 мс` mean / `+0,550 мс` p95 to `LOD=0`) **2,5×** is more expensive than the target `≤ 0,35 мс` budget GPU Cluster BVH. At the same time, `VSM` without a cache of static pages on `LOD=1` even grows to **`4,356 мс` mean / `5,643 мс` p95** (`5,345 мс` in `view-3-dense-city`), holding the frame on the screen **`14,109 мс` mean / `15,768 мс` p99 (`70,78 FPS`)**. This directly confirms the need for all three phases of the plan: compressed `ClusterPagePool` + `Cluster BVH` (1), `VisBuffer` + SW rasterizer (2 phase) and cache  `VSM` + RT Proxy BLAS (static pages 1/3).

---

## 5. Limitations

- **Only `ryzen-win` (RTX 3080 Vulkan):**  Apple Silicon / Metal measurements were not performed in 0 phase;  Metal comparison moved to Phase 2.
- **VSync FIFO:** window `frame_ms` is limited by frequency `120 Hz` (`VK_PRESENT_MODE_FIFO_KHR`); speed is based on `gpu_ns` and `.gpu.csv`.
- **Confound `LOD=1/0` with `0` render edits:** `JIVAT_CLUSTER_LOD=0` disables reading of hierarchies (`CookedChunkSource::readHierarchy=false`), so `ΔVisibility#0` reflects the sum of `selectClusterLodCut` and changes `V_HiZ`.
- **Intensification in a stress test bench:** `84M` the triangles are assembled from `12` instances of `7M` unique triangles (`672` vob, `"collision": "none"`), therefore BLAS and top/index buffers are divided between copies.
- **Exiting the process Windows:** pre-existing `Voice::~Voice()` drop after `[bench] done` is carried over `FrameProfile::flush()` / `AppCadence::flush()` before `Gothic::inst().setGame(...)` in [`Jivat/common/mainwindow.cpp`](../../../Jivat/common/mainwindow.cpp) (`0` edits in `common/graphics/` and `shader/`) and the `-AllowedPostBenchExitCodes 3` flag in `run_perf_1440p.ps1`.

---

## 6. Tools, artifacts and reproduction

- **Tools and tests in the repository:**
  - Stress Asset Generator: [`scripts/content/highpoly_bench_assets.py`](../../../scripts/content/highpoly_bench_assets.py) and Test [`scripts/content/test_highpoly_bench_assets.py`](../../../scripts/content/test_highpoly_bench_assets.py)
  - Stress test bench scenario: [`scripts/bench/highpoly-nanite.bench`](../../../scripts/bench/highpoly-nanite.bench)
  - Windows-launcher 1440p: [`scripts/windows/run_perf_1440p.ps1`](../../../scripts/windows/run_perf_1440p.ps1)
  - Telemetry aggregator: [`scripts/nanite_phase0_telemetry.py`](../../../scripts/nanite_phase0_telemetry.py) and test [`scripts/tests/test_nanite_phase0_telemetry.py`](../../../scripts/tests/test_nanite_phase0_telemetry.py)
- **Local artifacts outside (git):**
  - Reports and runs: `.bench-out/nanite-phase0/summaries/*.{json,md}`, `.bench-out/nanite-phase0/runs/*/{frameprofile.csv,frameprofile.csv.gpu.csv,nvidia-smi.csv,log.txt,run_meta.json}`, `.bench-out/nanite-phase0/manifests/*.manifest.json`.
  - Worker tree on test bench `ryzen-win`: `D:\gothic-ai\nanite-phase0\` (`build\`, `base-x1`, `base-g16`, `empty-content`, `content-highpoly`, `content-highpoly-clod`, `runs\`).

```bash
# Local checks (Mac / Linux)
git diff origin/main -- Jivat/common/graphics/ Jivat/shader/
uv run --no-project --with numpy --with pytest pytest -q scripts/content/test_highpoly_bench_assets.py
uv run --no-project --with pytest pytest -q scripts/tests/test_nanite_phase0_telemetry.py
python3 scripts/nanite_phase0_telemetry.py summarize .bench-out/nanite-phase0/runs/highpoly-84m-lod1 \
  --lod-off-dir .bench-out/nanite-phase0/runs/highpoly-84m-lod0 \
  --json .bench-out/nanite-phase0/summaries/highpoly-84m-ablation.json \
  --md .bench-out/nanite-phase0/summaries/highpoly-84m-ablation.md
```

```powershell
# Generation and measurement ryzen-win (2560x1440)
uv run --no-project --with numpy python scripts\content\highpoly_bench_assets.py `
  --out D:\gothic-ai\nanite-phase0\content-highpoly --seed 73013 --tile-grid 250 --tex-size 512 --instances 12

powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\run_perf_1440p.ps1 `
  -ExePath D:\gothic-ai\nanite-phase0\build\jivat\Gothic2Notr.exe `
  -GothicDir "D:\Games\Gothic II" `
  -BaseDir D:\gothic-ai\nanite-phase0\base-x1 `
  -ContentDir D:\gothic-ai\nanite-phase0\content-highpoly `
  -BenchPath scripts\bench\highpoly-nanite.bench `
  -OutDir D:\gothic-ai\nanite-phase0\runs\highpoly-84m-lod0 `
  -ClusterLod 0 -FarTiles 1 -AllowedPostBenchExitCodes 3
```
