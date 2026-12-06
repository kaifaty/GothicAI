# Фаза 0: стресс-стенд «High-Poly World» и базовая телеметрия 1440p

Дата: 2026-12-06
Ветка: `docs/nanite-geometry-plan` (база `d6638d7d0`)
Правки рендера: **0** (`git diff origin/main -- OpenGothic/common/graphics/ OpenGothic/shader/` пуст)
Связанные документы: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md), [`reports/engine/2026-11-18-cluster-lod/README.md`](../2026-11-18-cluster-lod/README.md), [`reports/engine/2026-12-05-landscape-far-tiles/README.md`](../2026-12-05-landscape-far-tiles/README.md).

## 1. Цель и целевой архитектурный контекст

В соответствии с `AGENTS.md` архитектурная цель всей игры и бюджеты подсистем разделены от замеров текущей базы до начала Фаз 1–4:

- **Цель игры (архитектурная):** **120 FPS (`8,33 мс` на полный кадр)** при 1 000 000 индивидуальных NPC, **`0` видимых упрощений**, **`100 %` побитовый паритет симуляции** (`Society` / `npc-day-parity`).
- **Целевые подсистемные бюджеты плана (RTX 3080, `2560×1440`, Фазы 1–3):** `Cluster BVH + 2-pass Hi-Z ≤ 0,35 мс` (`≤ 32 МиБ`), `VisBuffer + Resolve ≤ 1,75 мс`, `ClusterPagePool 256–512 МиБ`, `VSM ≤ 0,80 мс`, `RT Proxy BLAS ≤ 96 МиБ`; суммарный бюджет геометрии статики — **`≤ 2,10 мс` GPU / `≤ 640 МиБ` VRAM**.
- **Цель Фазы 0:** без единой правки рендера зафиксировать базовую разбивку GPU-проходов и VRAM на `NEWWORLD ×1` и `g16` в нативном `2560×1440` (Шаг 0.1) и построить воспроизводимый стресс-стенд `50–100M` исходных треугольников с картой высот в `orm.a` (Шаг 0.2), чтобы замерить фактический потолок VRAM/OOM, цену плоского `cluster_lod_cut` и деградацию `GBuffer` на субпиксельных треугольниках.

---

## 2. Стенд, методика и изоляция прогонов

- **Стенд:** `ryzen-win` (Windows 11 x64, NVIDIA GeForce RTX 3080 10 GiB VRAM, драйвер `621.47`, Vulkan; физический монитор `1920×1080`).
- **Сборка:** коммит `d6638d7d0`, конфигурация `RelWithDebInfo` с `OPENGOTHIC_ENABLE_FRAME_PROFILE=ON`, `OPENGOTHIC_ENABLE_APP_CADENCE=ON`, `TEMPEST_BUILD_SHARED=OFF` (`0` правок в рендере: `OpenGothic/common/graphics/` и `OpenGothic/shader/` не изменены; в оболочке [`OpenGothic/common/mainwindow.cpp`](../../../OpenGothic/common/mainwindow.cpp) слоя `gothic` вызовы `FrameProfile::flush()` / `AppCadence::flush()` вынесены до `Gothic::inst().setGame(...)`).
- **Нативные `2560×1440` без правок движка:** `WindowsApi::implCreateWindow` (`windowsapi.cpp`) игнорирует `TEMPEST_WINDOW_SIZE` и создаёт окно `800×600`. Лаунчер [`scripts/windows/run_perf_1440p.ps1`](../../../scripts/windows/run_perf_1440p.ps1) после появления окна применяет Win32 `WS_VISIBLE | WS_POPUP` (`0x90000000`) и `SetWindowPos(0, 0, 2560, 1440)`, перепроверяет `GetClientRect == 2560×1440` (пересоздание swapchain, G-Buffer и Hi-Z под `2560×1440`), а [`scripts/nanite_phase0_telemetry.py`](../../../scripts/nanite_phase0_telemetry.py) требует `[bench] drawable 2560x1440` как финальное разрешение в `log.txt`.
- **Изоляция и частота:** каждый прогон стартует в отдельном каталоге `<OutDir>\run` с чистым `Gothic.ini` (`zMaxFps=0`, `vidResIndex=0` = 100 % scale, звук выключен, `ALSOFT_DRIVERS=null`), `OPENGOTHIC_GPU_PASSES=1`, `OPENGOTHIC_LOADPROBE=1`, `OPENGOTHIC_FAR_TILES=1`, внешним опросом `nvidia-smi` каждые `250 мс`. Для стоковых прогонов `×1` и `g16` передан явный пустой каталог `OPENGOTHIC_CONTENT=D:\gothic-ai\nanite-phase0\empty-content` (в Windows пустая строка удаляет переменную среды и подгружает пользовательский контент; во всех 10 стоковых прогонах `content_loads = []`).
- **Прозрачные особенности стенда и завершения процесса:**
  1. **Порядок сброса телеметрии в `MainWindow::~MainWindow()`:** 4-строчное упорядочивание `FrameProfile::flush()` / `AppCadence::flush()` перед `Gothic::inst().setGame(...)` включено в [`OpenGothic/common/mainwindow.cpp`](../../../OpenGothic/common/mainwindow.cpp) (слой оболочки `gothic`, `0` правок рендера; исправление по ревью PR #2086), чтобы свежий checkout воспроизводил телеметрию без локальных патчей; в лаунчере также передан `-AllowedPostBenchExitCodes 3` для предсуществующего падения деструктора `Voice::~Voice()` при выходе уже после `[bench] done` — во всех 12 прогонах `bench_done=True`, `overflow=0`, `invalid_gpu_rows=0`.
  2. Для переноса оригинальной установки на свежую базу `26bfb9eb...` при запуске `content-convert base` применён обход `utf8.manifest` (CP-1252 на этапе чтения исходной базы); далее `stress-base --subdivide 0` (`base-x1`) и `--subdivide 2` (`base-g16` с `fartiles.wft`).
  3. Поскольку `VSwapchain::findSwapPresentMode` выбирает `VK_PRESENT_MODE_FIFO_KHR` (VSync 120 Hz), стенное `frame_ms` ограничено сверху ~8,33 мс; реальная GPU-нагрузка измерена через Vulkan-таймстемпы `gpu_ns` и `.gpu.csv`.
- **Разделение `Visibility#0` / `Visibility#1` и конфаунд парной абляции `LOD=1/0`:**
  - В `.gpu.csv` маркер `Visibility` пишется дважды за кадр: **`Visibility#0`** (проход 0: `clusterInit` + `selectClusterLodCut` [`cluster_lod_cut.comp`] + `V_HiZ`) и **`Visibility#1`** (проход 1: `V_Main` + каскады теней `visibility_pass`). Парсер `nanite_phase0_telemetry.py` разделяет их по хронологическому порядку и суммирует повторяющиеся проходы (`GBuffer`, `VSM-*`, `GI-*`) внутри каждой попытки до расчёта `mean`/`p95`/`p99`.
  - При `0` правках рендера парное сравнение `OPENGOTHIC_CLUSTER_LOD=1` vs `0` является **парной абляцией видимости/иерархии**: `OPENGOTHIC_CLUSTER_LOD=0` отключает загрузку иерархии `.wcb`/`.clod` (`CookedChunkSource::readHierarchy=false`), меняя одновременно и `selectClusterLodCut`, и объём работы `V_HiZ` внутри `Visibility#0`.

---

## 3. Шаг 0.1 — Базовая телеметрия `NEWWORLD ×1` и `g16` (`2560×1440`)

Все прогоны ниже выполнены с `OPENGOTHIC_FAR_TILES=1`, `empty-content` и верифицированным `drawable=2560x1440`, `OOM=False`, `invalid_gpu_rows=0`. Время проходов приведено в **мс** (`mean / p95`; для `GPU total` — `mean / p95 / p99`).

### Сводная таблица GPU-проходов и VRAM (`NEWWORLD ×1` и `g16`, `2560×1440`)

| Прогон (мир / сценарий / LOD) | Кадры | FPS | `Vis#0` (`cluster_lod_cut+V_HiZ`) | `Vis#1` (`visibility_pass`) | `HiZ` | `GBuffer` | `VSM` | `RT-TLAS` усл. (акт., mean/p95) / безусл. | `GI` | `Other/Post` | `GPU total` (mean / p95 / p99) | VRAM: `nvidia-smi` peak / `[loadprobe]` / `RtScene` BLAS (`land`) |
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

Дополнительные счётчики и резидентность геометрии (`LOD=1`):
- **`x1` (`streaming-flythrough`):** среднее за кадр `362 211` треуг., `1411.1` кластеров, `2275.9` мешлетов; пик `ClusterLod` геометрии `44.1 / 52.0 MiB` (`13 902` мешлетов), `RtScene` `5 369 536` треуг., `TLAS 7.2 MiB`, `tex_device_usage_peak 1832.2 MiB`, `WorkingSet / Private` `1652.5 / 3210.1 MiB`. Сегмент `fly`: GPU `7.298 / 9.081 / 12.453 мс` (`118.39 FPS`).
- **`g16` (`streaming-flythrough`):** среднее за кадр `1 971 444` треуг., `3574.9` кластеров, `11 432.4` мешлетов; пик `ClusterLod` геометрии `382.2 / 390.0 MiB` (`120 432` мешлетов), `RtScene` `41 500 416` треуг., `TLAS 10.8 MiB`, `tex_device_usage_peak 3248.8 MiB`, `WorkingSet / Private` `3885.1 / 5194.9 MiB`. Сегмент `fly`: GPU `9.191 / 11.039 / 13.959 мс` (`107.09 FPS`).
- **Критичные точки `g16`:** `perf-market/view-3` (`8.925 / 9.162 / 9.367 мс`, `111.83 FPS` — как и на `x1`, где `view-3` даёт `8.676 мс` из-за `Other/Post = 6.503 мс`), `perf-forest/view-3` (`8.546 / 8.935 / 9.672 мс`, `VSM = 1.790 мс`) и `perf-forest/view-4` (`9.108 / 9.411 / 9.635 мс`, `109.62 FPS`, `GBuffer = 1.360 мс`, `VSM = 1.336 мс`).

### Парная абляция видимости/иерархии на `streaming-flythrough` (`OPENGOTHIC_CLUSTER_LOD=1` vs `0`)

| Набор | Сегмент | `Vis#0 LOD=1` (mean/p95) | `Vis#0 LOD=0` (mean/p95) | `ΔVis#0` (mean/p95) | `Vis#1 LOD=1` (mean/p95) | `Vis#1 LOD=0` (mean/p95) | `ΔVis#1` (mean/p95) |
|---|---|---:|---:|---:|---:|---:|---:|
| `NEWWORLD ×1` | `overall` | 0.012 / 0.013 | 0.013 / 0.015 | -0.001 / -0.002 | 0.011 / 0.012 | 0.012 / 0.013 | -0.001 / -0.001 |
| `NEWWORLD ×1` | `streaming-flythrough/run` | 0.012 / 0.013 | 0.013 / 0.015 | -0.001 / -0.002 | 0.011 / 0.012 | 0.012 / 0.013 | -0.001 / -0.001 |
| `NEWWORLD ×1` | `streaming-flythrough/fly` | 0.012 / 0.013 | 0.014 / 0.015 | -0.002 / -0.002 | 0.012 / 0.013 | 0.013 / 0.013 | -0.002 / +0.000 |
| `NEWWORLD g16` | `overall` | 0.024 / 0.027 | 0.025 / 0.028 | -0.001 / -0.001 | 0.023 / 0.024 | 0.023 / 0.024 | -0.000 / +0.000 |
| `NEWWORLD g16` | `streaming-flythrough/run` | 0.024 / 0.026 | 0.024 / 0.028 | -0.001 / -0.002 | 0.023 / 0.024 | 0.023 / 0.024 | -0.000 / +0.000 |
| `NEWWORLD g16` | `streaming-flythrough/fly` | 0.027 / 0.028 | 0.028 / 0.030 | -0.001 / -0.002 | 0.026 / 0.025 | 0.025 / 0.025 | +0.000 / +0.000 |

**Вывод по Шагу 0.1:** На стоковом `NEWWORLD ×1` и даже на `g16` с `FAR_TILES=1` плоский `Visibility#0` остаётся дешёвым (`0,012–0,027 мс`), но уплотнение ландшафта `×1 → g16` уже в текущем пайплайне поднимает GPU-кадр облёта выше `8,33 мс` (`mean = 8,332 мс`, `p99 = 13,283 мс`) и увеличивает `RtScene` BLAS с `70,7` до **`596,4 МиБ`** (`8,4×`), а общую пиковую VRAM с `3445` до **`4855 МиБ`** (`+1410 МиБ`).

---

## 4. Шаг 0.2 — Стресс-стенд `highpoly-nanite.bench` (`84M` исходных треугольников)

### Состав сгенерированных стресс-ассетов (`scripts/content/highpoly_bench_assets.py`)

Параметры генерации (`seed=73013`, `tile_grid=250`, `tex_size=512`, `instances=12`):
- **Скала (`OWN_HP_CLIFF_00..15`):** `16` тайлов (`4×4`, `20×20 м`), `1 008 016` вершин, **`2 000 000`** уникальных треугольников.
- **Стена (`OWN_HP_WALL_00..07`):** `8` тайлов (`4×2`, `20×10 м`), `504 008` вершин, **`1 000 000`** уникальных треугольников.
- **Мощёная площадь (`OWN_HP_PLAZA_00..31`):** `32` тайла (`8×4`, `40×20 м`), `2 016 032` вершин, **`4 000 000`** уникальных треугольников.
- **Итого:** `56` бесшовных GLB-тайлов (`63 001 ≤ 65 535` вершин и `125 000` треуг. на тайл), `3 528 056` уникальных вершин, `7 000 000` уникальных треугольников на сборку. В `worlds/NEWWORLD/vobs.d/highpoly-nanite.json` размещено `12` сборок (`672` vob, `"collision": "none"`, геройский комплекс `[4700, 320, -6150]` см в гавани Хориниса + 11 плотных сборок на прибрежной полке) = **`84 000 000` исходных треугольников**.
- **Текстуры и материалы:** `512×512` `BC1` albedo, `DXT5nm` normal, `BC3` `linear_alpha=True` `orm.a` (8-битная карта высот), `"parallax": {"scale": 0.035, "source": "alpha"}` в `materials.json`.
- **Два варианта контента:** сырой `content-highpoly` (`OPENGOTHIC_CLUSTER_LOD=0`, OFF-база L0) и запечённый `content-highpoly-clod` через `content-convert.exe cook-mesh-lod` (`OPENGOTHIC_CLUSTER_LOD=1`, `.clod` прототип).

### Сравнение `highpoly-84m-lod0` (OFF-база L0) и `highpoly-84m-lod1` (`.clod`) в `2560×1440`

| Прогон / Сегмент | Кадры | FPS | `Vis#0` (mean/p95) | `Vis#1` (mean/p95) | `HiZ` (mean/p95) | `GBuffer` (mean/p95) | `VSM` (mean/p95) | `RT-TLAS` усл. / безусл. | `GI` (mean/p95) | `Other/Post` (mean/p95) | `GPU total` (mean / p95 / p99) | Треуг. / кластеры / мешлеты (mean/frame) |
|---|---:|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|---:|
| **`LOD=0` overall** | 1674 | 64.39 | 0.088 / 0.343 | 0.205 / 0.599 | 1.843 / 4.709 | **4.435 / 8.375** | 3.299 / 4.597 | 10/1677 (0.6%), 0.356/0.586 \| 0.002/0.000 | 1.211 / 1.841 | 4.401 / 4.713 | **15.497 / 23.459 / 24.177** | 46 273 674 / 10390.8 / 396360.2 |
| `LOD=0` `view-1-closeup` | 726 | 90.88 | 0.082 / 0.342 | 0.075 / 0.068 | 0.558 / 0.756 | 2.660 / 2.779 | 2.142 / 2.190 | 0/727 (0.0%), — \| 0.000/0.000 | 1.054 / 1.155 | 4.411 / 4.744 | 10.991 / 11.192 / 11.406 | 15 811 004 / 2552.9 / 106385.8 |
| `LOD=0` `view-2-flythrough` | 604 | 60.39 | 0.118 / 0.380 | 0.253 / 0.589 | 1.858 / 4.464 | 4.368 / 8.948 | 3.984 / 4.578 | 10/605 (1.7%), 0.356/0.586 \| 0.006/0.000 | 1.508 / 1.974 | 4.370 / 4.641 | 16.492 / 23.302 / 24.654 | 52 265 838 / 14626.6 / 459081.9 |
| `LOD=0` `view-3-dense-city` | 344 | **42.96** | 0.051 / 0.046 | 0.397 / 0.605 | **4.523 / 4.767** | **8.291 / 8.407** | 4.538 / 4.657 | 0/345 (0.0%), — \| 0.000/0.000 | 1.019 / 1.248 | 4.433 / 4.658 | **23.262 / 23.674 / 24.134** | **100 042 951** / 19495.1 / 898213.4 |
| **`LOD=1` overall** | 1840 | 70.78 | **0.733 / 0.893** | 0.263 / 0.484 | 0.661 / 0.855 | 2.283 / 3.000 | **4.356 / 5.643** | 10/1843 (0.5%), 0.392/0.590 \| 0.002/0.000 | 1.302 / 1.934 | 4.493 / 4.822 | **14.109 / 15.531 / 15.768** | 7 802 449 / 79274.5 / 97632.5 |
| `LOD=1` `view-1-closeup` | 646 | 80.79 | 0.736 / 0.878 | 0.226 / 0.477 | 0.690 / 0.859 | 2.078 / 2.304 | 2.741 / 2.757 | 0/647 (0.0%), — \| 0.000/0.000 | 1.353 / 1.591 | 4.522 / 4.875 | 12.362 / 12.555 / 12.794 | 1 975 682 / 7192.6 / 12020.4 |
| `LOD=1` `view-2-flythrough` | 673 | 67.35 | 0.742 / 0.891 | 0.279 / 0.516 | 0.623 / 0.819 | 2.053 / 2.998 | 5.139 / 5.736 | 10/674 (1.5%), 0.392/0.590 \| 0.006/0.000 | 1.493 / 1.988 | 4.461 / 4.771 | 14.821 / 15.565 / 15.990 | 9 980 993 / 103073.6 / 125612.8 |
| `LOD=1` `view-3-dense-city` | 521 | 65.06 | **0.717 / 0.894** | 0.287 / 0.483 | 0.675 / 0.881 | 2.834 / 3.019 | **5.345 / 5.422** | 0/522 (0.0%), — \| 0.000/0.000 | 0.990 / 1.257 | 4.499 / 4.713 | 15.355 / 15.558 / 15.856 | 12 213 066 / 137908.2 / 167641.4 |

### VRAM и память процесса на `highpoly-nanite.bench` (`84M` треугольников)

| Метрика | `highpoly-84m-lod0` (OFF) | `highpoly-84m-lod1` (`.clod`) | Разница (`LOD=1 - LOD=0`) |
|---|---:|---:|---:|
| `nvidia-smi memory.used` peak / mean | **4719.0** / 4270.5 MiB | **5847.0** / 4853.0 MiB | **+1128.0 MiB** (+582.5 MiB mean) |
| `nvidia-smi memory.free` min | 5335.0 MiB | 4207.0 MiB | −1128.0 MiB |
| `[loadprobe] gpu_mb` peak | 2799.9 MiB | **3468.7 MiB** | **+668.8 MiB** |
| `RtScene` BLAS / `landscape_blas` / TLAS | 538.0 / 59.1 / 7.8 MiB | 539.9 / 59.1 / 7.8 MiB | +1.9 MiB (89.4M → 89.7M RT tris) |
| `Process WorkingSet / Private` | 1912.3 / 4637.1 MiB | 2875.8 / **6740.3 MiB** | +963.5 / **+2103.2 MiB** |
| OOM | `False` | `False` | Инстансированные 7M уникальных треуг. |

### Парная абляция `highpoly-84m` (`OPENGOTHIC_CLUSTER_LOD=1` vs `0`)

| Сегмент | `Vis#0 LOD=1` (mean/p95) | `Vis#0 LOD=0` (mean/p95) | `ΔVis#0` (mean/p95) | `ΔGBuffer` (mean/p95) | `ΔTotalPassSum` (mean/p95) |
|---|---:|---:|---:|---:|---:|
| `overall` | 0.733 / 0.893 | 0.088 / 0.343 | **+0.644 / +0.550** | -2.152 / -5.375 | -1.392 / -7.931 |
| `perf-highpoly/view-1-closeup` | 0.736 / 0.878 | 0.082 / 0.342 | +0.655 / +0.536 | -0.583 / -0.475 | +1.366 / +1.363 |
| `perf-highpoly/view-2-flythrough` | 0.742 / 0.891 | 0.118 / 0.380 | +0.624 / +0.511 | -2.315 / -5.950 | -1.668 / -7.726 |
| `perf-highpoly/view-3-dense-city` | 0.717 / 0.894 | 0.051 / 0.046 | **+0.666 / +0.848** | **-5.457 / -5.388** | -7.905 / -8.114 |

### Ключевые выводы Шага 0.2

1. **Почему `84M` инстансированных треугольников не дали OOM, но `.clod` сжигает запас VRAM:** `84M` треугольников образованы `12` инстансами одних и тех же `56` мешей (`7M` уникальных треугольников), поэтому и буферы мешей, и `RtScene` BLAS (`538,0–539,9 МиБ` при `89,4–89,7M` треуг. в сцене) разделяются между инстансами. Тем не менее включение `.clod` (`LOD=1`) загружает в VRAM и RAM полные несжатые DAG целиком без постраничного LRU: пик `nvidia-smi` прыгает с `4719` до **`5847 МиБ` (`+1128 МиБ`)**, `[loadprobe] gpu_mb` — до `3468,7 МиБ` (`+668,8 МиБ`), а `PrivateMemorySize64` процесса — до **`6740,3 МиБ` (`+2103,2 МиБ`)**. На `50–100M` **уникальных** треугольников RTX 3080 (10 GiB) гарантированно упрётся в OOM без сжатого `ClusterPagePool` (Фаза 1).
2. **Субпиксельный крах `GBuffer` и `HiZ` на OFF-базе (`LOD=0`):** без кластерного LOD в `view-3-dense-city` движок пропускает через кадр **`100,04M`** треугольников (`898 213,4` мешлетов/кадр; пик по прогону `122,64M`). Из-за субпиксельных треугольников и 2×2 quad overdraw один только **`GBuffer`** занимает **`8,291 мс` mean (`8,407 мс` p95)**, а `HiZ` — **`4,523 мс` (`4,767 мс` p95)**. Итог в `view-3-dense-city` — **`23,262 мс` GPU (`24,134 мс` p99, `42,96 FPS`)**, что почти в **3×** хуже `8,33 мс`.
3. **Потолок плоского `cluster_lod_cut` (`Visibility#0`) и `VSM` на `LOD=1`:** запечённый `.clod` срезает треугольники до `7,80M` overall (`12,21M` в `view-3-dense-city`), сокращая `GBuffer` в `2,9×` (`8,291 → 2,834 мс`) и `HiZ` в `6,7×` (`4,523 → 0,675 мс`). Но плоский проход `Visibility#0` вырастает с `0,012–0,024 мс` (на стоковом мире) до **`0,733 мс` mean / `0,893 мс` p95 / `0,896 мс` p99** (`ΔVis#0 = +0,644 мс` mean / `+0,550 мс` p95 к `LOD=0`) — в **2,5×** дороже целевого бюджета `≤ 0,35 мс` для GPU Cluster BVH. Одновременно `VSM` без кэша статических страниц на `LOD=1` даже вырастает до **`4,356 мс` mean / `5,643 мс` p95** (`5,345 мс` в `view-3-dense-city`), удерживая кадр на **`14,109 мс` mean / `15,768 мс` p99 (`70,78 FPS`)**. Это прямо подтверждает необходимость всех трёх фаз плана: сжатый `ClusterPagePool` + `Cluster BVH` (Фаза 1), `VisBuffer` + SW-растеризатор (Фаза 2) и кэш статических страниц `VSM` + RT Proxy BLAS (Фазы 1/3).

---

## 5. Ограничения

- **Только `ryzen-win` (RTX 3080 Vulkan):** замеры Apple Silicon / Metal в Фазе 0 не проводились; сравнение Metal перенесено в Фазу 2.
- **VSync FIFO:** оконный `frame_ms` ограничен частотой `120 Hz` (`VK_PRESENT_MODE_FIFO_KHR`); вывод о скорости основан на `gpu_ns` и `.gpu.csv`.
- **Конфаунд `LOD=1/0` при `0` правках рендера:** `OPENGOTHIC_CLUSTER_LOD=0` отключает чтение иерархий (`CookedChunkSource::readHierarchy=false`), поэтому `ΔVisibility#0` отражает сумму `selectClusterLodCut` и изменения `V_HiZ`.
- **Инстансирование в стресс-стенде:** `84M` треугольников собраны из `12` инстансов `7M` уникальных треугольников (`672` vob, `"collision": "none"`), поэтому BLAS и вершинные/индексные буферы разделяются между копиями.
- **Выход процесса на Windows:** предсуществующее падение `Voice::~Voice()` при выходе после `[bench] done` обходится переносом `FrameProfile::flush()` / `AppCadence::flush()` перед `Gothic::inst().setGame(...)` в [`OpenGothic/common/mainwindow.cpp`](../../../OpenGothic/common/mainwindow.cpp) (`0` правок в `common/graphics/` и `shader/`) и флагом `-AllowedPostBenchExitCodes 3` в `run_perf_1440p.ps1`.

---

## 6. Инструменты, артефакты и воспроизведение

- **Инструменты и тесты в репозитории:**
  - Генератор стресс-ассетов: [`scripts/content/highpoly_bench_assets.py`](../../../scripts/content/highpoly_bench_assets.py) и тест [`scripts/content/test_highpoly_bench_assets.py`](../../../scripts/content/test_highpoly_bench_assets.py)
  - Сценарий стресс-стенда: [`scripts/bench/highpoly-nanite.bench`](../../../scripts/bench/highpoly-nanite.bench)
  - Windows-лаунчер 1440p: [`scripts/windows/run_perf_1440p.ps1`](../../../scripts/windows/run_perf_1440p.ps1)
  - Агрегатор телеметрии: [`scripts/nanite_phase0_telemetry.py`](../../../scripts/nanite_phase0_telemetry.py) и тест [`scripts/tests/test_nanite_phase0_telemetry.py`](../../../scripts/tests/test_nanite_phase0_telemetry.py)
- **Локальные артефакты (вне git):**
  - Сводки и прогоны: `.bench-out/nanite-phase0/summaries/*.{json,md}`, `.bench-out/nanite-phase0/runs/*/{frameprofile.csv,frameprofile.csv.gpu.csv,nvidia-smi.csv,log.txt,run_meta.json}`, `.bench-out/nanite-phase0/manifests/*.manifest.json`.
  - Рабочее дерево стенда на `ryzen-win`: `D:\gothic-ai\nanite-phase0\` (`build\`, `base-x1`, `base-g16`, `empty-content`, `content-highpoly`, `content-highpoly-clod`, `runs\`).

```bash
# Локальные проверки (Mac / Linux)
git diff origin/main -- OpenGothic/common/graphics/ OpenGothic/shader/
uv run --no-project --with numpy --with pytest pytest -q scripts/content/test_highpoly_bench_assets.py
uv run --no-project --with pytest pytest -q scripts/tests/test_nanite_phase0_telemetry.py
python3 scripts/nanite_phase0_telemetry.py summarize .bench-out/nanite-phase0/runs/highpoly-84m-lod1 \
  --lod-off-dir .bench-out/nanite-phase0/runs/highpoly-84m-lod0 \
  --json .bench-out/nanite-phase0/summaries/highpoly-84m-ablation.json \
  --md .bench-out/nanite-phase0/summaries/highpoly-84m-ablation.md
```

```powershell
# Генерация и замер на ryzen-win (2560x1440)
uv run --no-project --with numpy python scripts\content\highpoly_bench_assets.py `
  --out D:\gothic-ai\nanite-phase0\content-highpoly --seed 73013 --tile-grid 250 --tex-size 512 --instances 12

powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\run_perf_1440p.ps1 `
  -ExePath D:\gothic-ai\nanite-phase0\build\opengothic\Gothic2Notr.exe `
  -GothicDir "D:\Games\Gothic II" `
  -BaseDir D:\gothic-ai\nanite-phase0\base-x1 `
  -ContentDir D:\gothic-ai\nanite-phase0\content-highpoly `
  -BenchPath scripts\bench\highpoly-nanite.bench `
  -OutDir D:\gothic-ai\nanite-phase0\runs\highpoly-84m-lod0 `
  -ClusterLod 0 -FarTiles 1 -AllowedPostBenchExitCodes 3
```
