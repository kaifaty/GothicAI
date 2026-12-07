# Пайплайн флоры и калибровка 3-слойного критика (2026-12-07)

Ветка: `feat/flora-pipeline`  
Документ системы: [`docs/flora-pipeline.md`](../../../docs/flora-pipeline.md)

## Задача

Собрать единый воспроизводимый пайплайн создания 3D-флоры по аналогии с [конвейером голов NPC](../../../docs/npc-pipeline.md) (`build_ict_head.py` + `ict_verify_geom.py` + `verify_likeness.py` + `gothic-likeness`):
- поддержка **обоих форматов**: 10-видового `GrassField` GFLM-пака и отдельных растений-вобов Готики (`content/meshes/<slug>/model.glb` + `content/materials/<slug>/*.dds` + слияние `meshes.json`/`materials.json`);
- внедрение **3-слойного критика** (локальный CPU 3D/LOD/PBR-валидатор → `DINOv2-small` в уже работающем `gothic-likeness` без доп. VRAM → опциональный VLM-критик по 6-панельному `flora_audit_sheet.jpg`).

## Что реализовано

1. **`likeness-service/` (`POST /compare-dino`):** добавлен универсальный эндпоинт сравнения не-лицевых объектов (`extract_subject_mask`, `frame_subject_square`, `compute_object_dino_metrics`) поверх уже загруженной `facebook/dinov2-small` (`0 МБ` дополнительной VRAM). Развёрнут на `dev-ubuntu:47836`, 4/4 юнит-теста зелёные.
2. **`scripts/content/flora/`:**
   - `flora_verify_geom.py` — Layer-1 CPU критик геометрии (`floating_air_island_frac`, `thickness_3d_ratio`, `normal_3d_spread`, `root_gap_frac`, `floor_slab_frac`, `lod1_{height,width}_retention`) и PBR-текстур (`bake_black_miss_frac`, `neutral_grey_bg_frac`, `albedo_srgb_mean`, `neon_green_frac`, `albedo_micro_contrast`, `normal_relief_rms`, `orm_ao_mean`, `flower_harmony_leak`) + автоматические диагнозы (`SWITCH_TO_LACY_ROUTE`, `RECUTOUT_REF_SHADOW`, `USE_TWO_STAGE_QEM`, `CALIBRATE_UNLIT_ALBEDO`, `UPGRADE_TO_PHOTO_SCANS`, ...).
   - `flora_render_sheet.py` — рендер 5 канонических видов (`front`, `side 90°`, `top 82°`, `2x macro`, `forest shade`) в headless Blender 5.3 (~5 с на растение, только `bpy` + `numpy`).
   - `verify_flora.py` — единый 3-слойный CLI-критик (композиция 6-панельного `flora_audit_sheet.jpg`, вызов `POST /compare-dino`, опциональный `--vlm`, отчёты `flora_report.{json,md}`).
   - `flora_recipe.py`, `cutout_ref.py`, `simplify_qem.py`, `export_vob.py`, `flora_install.py`, `build_flora.py` — оркестратор с пропуском шагов и блокировкой установки при `FAIL` критика.
   - `test_flora_pipeline.py` — 6 офлайн юнит-тестов (все дефекты геометрии/PBR, вырезка с тенью, round-trip GLB и безопасное слияние `meshes.json`/`materials.json`).

## Калибровка на реальных данных `v2..v5` и сквозной прогон VOB

| Образец | Ожидаемый вердикт | Фактический вердикт | Ключевые метрики и автодиагноз |
|---|---|---|---|
| `v2_panicle_bad` (TRELLIS.2 осколки) | **FAIL** | **FAIL** (`7 PASS / 1 FAIL`) | `floating_air_island_frac = 0.2646` → `SWITCH_TO_LACY_ROUTE` |
| `v3_fern_bad` (процедурный пластик) | **FAIL** | **FAIL** (`14 PASS / 1 FAIL`) | `albedo_micro_contrast = 0.0046` → `UPGRADE_TO_PHOTO_SCANS` |
| `v4_fern_dark` (тёмный фотоскан) | **WARN** | **WARN** (`14 PASS / 1 WARN`) | `albedo_srgb_mean_low = 0.2409` → `CALIBRATE_UNLIT_ALBEDO` |
| `v5_poppy` + live `dev-ubuntu` DINOv2 | **PASS** | **PASS** (`26 PASS / 0 WARN / 0 FAIL`) | `dinov2_global_cls = 0.7155`, `patch_fg = 0.5083`, `iou = 0.3476`, `ΔE = 25.45` |
| `v5_panicle` + live `dev-ubuntu` DINOv2 | **PASS** | **PASS** (`25 PASS / 0 WARN / 0 FAIL`) | `dinov2_global_cls = 0.6601`, `patch_fg = 0.4637`, `iou = 0.3186`, `ΔE = 19.23` |
| `v5_fern` (отдельный VOB `NW_NATURE_FERN_01`) | **PASS** | **PASS** (`15 PASS / 0 WARN / 0 FAIL`) | `model.glb` (288 КБ, `5 401` tris) + DXT1/DXT5nm DDS + 6-панельный лист за `5.3 с` + `flora_install.py` |
| `v5_fern` против одиночной вайи (`fern_scan.jpg`) | **FAIL** (несоответствие силуэта) | **FAIL** | `dinov2_global_cls = 0.3883`, `aspect_dev = 1.735` — подтверждает чувствительность Layer 2 к несоответствию концепта |

## Замечания по калибровке

- **Spatial weld radius (`2.0%` диагонали):** при `3.2%` оторванные чешуйки `v2_panicle_bad` склеивались цепочкой к стеблю; при `2.0%` физически прилегающие пёрышки `v5_fern` и чешуйки `v5_panicle` дают `0.000` висящих осколков, а `v2_panicle_bad` стабильно ловится на `0.2646` (`FAIL`).
- **Разделение Layer 1 и Layer 2:** `v2_fern_bad` (слипшаяся чаша из 5 «банановых» листьев) проходит геометрический 3D-объём Layer 1, но расходится с концептом по `silhouette_fill_diff` и `DINOv2` в Layer 2 и сразу виден на 6-панельном листе Layer 3.

## A/B-пилот этапа улучшения `Direct3D-V3` (`TRELLIS.2 → Direct3D-V3 1024`)

На `dev-ubuntu` развёрнуто изолированное окружение `~/gothic-ai/mesh3d/.venv-direct3d-v3` (PyTorch `2.6.0+cu124`, `flash-attn 2.7.4.post1`, `transformers 4.57.6`, `cudavoxelize`, `fillhole_cpp`) и кэш весов `~/gothic-ai/mesh3d/models/Direct3D-V3/` (`DINOv3-vith16plus` + `shape_transformers_{512,1024}`, 100% MIT — `VecShape` и `Qwen` не используются). Рефайнер [`refine_direct3d_v3.py`](../../../scripts/content/flora/refine_direct3d_v3.py) стримит энкодер и стадии `512`/`1024` на GPU строго последовательно (пик VRAM `5,6–6,1 ГБ`), затем возвращает меш в координаты `TRELLIS.2` и переносит его нативный PBR (`color`, `roughness`) по 3-NN IDW.

| Вид (5.4k LOD0 + 1K PBR) | Вариант | Время / Пик VRAM | Вершины / UV cov | `floating` | `normal_relief_rms` | `DINOv2 cls` / `fg` | `Silhouette IoU` | `CIELAB ΔE` |
|---|---|---|---|---|---|---|---|---|
| `plantain` | A: `TRELLIS.2` | — | `10 328` / `24.3%` | `0.000` | `0.6139` | `0.671` / `0.499` | `0.602` | `8.25` |
| `plantain` | B: `TRELLIS.2 → Direct3D-V3` | `68.8 с` / `5.59 ГБ` | **`5 899` / `39.0%`** | `0.000` | **`0.6955`** | `0.631` / `0.485` | **`0.607`** | **`5.63`** |
| `poppy` | A: `TRELLIS.2` | — | `10 847` / `18.9%` | `0.0026` | `0.6481` | `0.716` / `0.508` | `0.348` | `25.45` |
| `poppy` | B: `TRELLIS.2 → Direct3D-V3` | `81.2 с` / `6.08 ГБ` | **`6 775` / `29.3%`** | **`0.000`** | **`0.6973`** | **`0.730` / `0.523`** | **`0.444`** | `27.38` |

**Итог пилота:**
- Опасения по SDF на бумажно-тонких лепестках **не подтвердились**: даже на `poppy` все 3 цветка, тонкие стебли и резная листва остались целыми, без утолщения и с нулём висящих осколков (`0.000`), а `Silhouette IoU` вырос на `+27.6%` (`0.348 → 0.444`).
- На `plantain` исчезли рваные края листьев `TRELLIS.2`, появились чёткие скульптурные продольные прожилки и цельные колоски.
- Чистая многообразная топология `Direct3D-V3` сократила число шовных вершин почти вдвое и подняла плотность текселей в UV-атласе на **`+55–60%`** при том же бюджете `5 400` треугольников.
- Встроен в `flora.json` и `build_flora.py` как опциональный этап `"refiner": "direct3d_v3"` (с очисткой вырожденных треугольников в `simplify_qem.py`).
