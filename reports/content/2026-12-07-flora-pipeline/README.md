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

## Установленные партии VOB-флоры (2026-12-07 — 2026-12-08)

### 1. Собираемые травы (`pickable-herbs`, 19 визуалов `ITPL_*`)

- Перегенерированы 5 ранее отмеченных трав (`ITPL_DEX_HERB_01`, `ITPL_FORESTBERRY`, `ITPL_MUSHROOM_01`, `ITPL_PLANEBERRY`, `ITPL_SWAMPHERB`) с градиентной вырезкой `cutout_ref.py`, очисткой висящих осколков (`clean_floating_shards`) и точной посадкой пивота `min_y_m` (PR #2127).
- Все 19 трав перепечены через автономный GPU-пекарь `bake_vob_pbr.py` (1024×1024 PBR с реальным каналом `roughness`) и установлены в `~/.local/share/gothic-ai/content/`.
- Проверены живым прогоном `NEWWORLD.ZEN` (`itpl_fix5_ingame`): 0 ошибок в `game.log`, приняты пользователем 2026-12-08 (`accepted`).

### 2. Архитектурная, свисающая и грибная растительность (`flora-vines-and-mushrooms`, 10 визуалов, 1 168 инстансов)

- **Пристенные сорняки и трава (`OWN_FLORA_SIDEPLANT.TGA`, 1024 PBR, `foliage.anchor = auto`):** `NW_NATURE_SIDEPLANT_01` (3 700 tris), `NW_NATURE_SIDEPLANT_BIG_01` (6 600 tris), `NW_NATURE_SIDEPLANT_CORNER_01` (8 692 tris) — объёмные V-травинки и розетки широких листьев по оригинальным базовым линиям и 90°-углу.
- **Свисающий плющ (`OWN_FLORA_HANG_IVY.TGA`, 1024 PBR, `foliage.anchor = auto`):** `NW_NATURE_HANGPLANTS_01` (8 876 tris), `NW_NATURE_HANGPLANTS_02` (10 910 tris) — 3D-сплайны из оригинальных GLB с деревянистыми побегами и объёмными 5-лопастными листьями.
- **Лианы и пещерные корни (`OWN_FLORA_LIANA_BARK.TGA`, 1024 PBR):** `NW_NATURE_LIANA_01_87P` (3 312 tris), `NW_NATURE_LIANA_01_400P` (3 664 tris), `NW_NATURE_SMALL_ROOTS_30P` (2 044 tris) — двухжильные плетёные лианы 1:1 по путям оригинала и трёхуровневые узловатые пещерные корни.
- **Декоративные грибные кластеры (`OWN_FLORA_OW_MUSHROOM_V1.TGA`, `OWN_FLORA_OW_MUSHROOM_V2.TGA`, 1024 PBR):** `OW_MUSHROOM_V1` (16 лесных грибов, 21 664 tris / 26 064 verts — в пределах 16-битного лимита MRM 65 535 вершин) и `OW_MUSHROOM_V2` (14 конических пещерных грибов `TRELLIS.2 1024_cascade → Direct3D-V3 1024³ → bake_vob_pbr.py`, 14 826 tris / 14 098 verts) по точным 3D-позициям, высотам и наклонам оригинала.
- Установлены в `~/.local/share/gothic-ai/content/` (25 файлов: 10 GLB + 15 DDS) и проверены живыми прогонами `NEWWORLD.ZEN` (`vines_mush_ingame_v2`, `vines_mush_ingame_v3`, 0 ошибок в `game.log`). Приняты пользователем 2026-12-08 (`accepted`).

### 3. Папоротники, луговые пучки и широколиственные (`flora-ferns-and-meadow`, 8 визуалов, 2 833 инстанса)

- **Папоротники (`OWN_FLORA_AI_FERN.TGA`, `OWN_FLORA_AI_FERN_CL.TGA`, 2K PBR, `foliage.anchor = auto`):** `NW_NATURE_FARN_102P` (31 616 tris), `NW_NATURE_FARN_SMALL_102P` (26 752 tris), `NW_NATURE_FARN_BIG_01` (34 048 tris), `NW_NATURE_FARNTEPPICH_306P` (25 461 tris), `NW_NATURE_FARNTEPPICH_612P` (28 290 tris) — собраны из одиночной ИИ-3D вайи (`hero_fern_frond`, `TRELLIS.2 1024_cascade → Direct3D-V3 1024³ → bake_vob_pbr.py 2K`) в веерные розетки и ковры.
- **Луговые пучки, широколиственные и висячие сорняки (`OWN_FLORA_AI_MEADOW_GRASS.TGA`, `OWN_FLORA_AI_PLANT02.TGA`, `OWN_FLORA_AI_HANGING_VINE.TGA`, 1K PBR):** `NW_NATURE_GRASSGROUP_01` (30 776 tris, 925 инстансов), `NW_NATURE_PLANT_02` (10 380 tris, 63 инстанса), `NW_NATURE_SMALLWEED_24P` (22 923 tris, 10 инстансов) — ИИ-3D герои `TRELLIS.2 → Direct3D-V3 1024³ → GPU cuBVH PBR`.
- Установлены в `~/.local/share/gothic-ai/content/` (23 файла: 8 GLB + 15 DDS), проверены живыми прогонами `NEWWORLD.ZEN` (`batch345_ai_ingame_v2`, `batch345_ai_ingame_v4`, 0 ошибок в `game.log`). Статус — `installed_under_review`.

### 4. Водная и болотная растительность (`flora-aquatic-and-marsh`, 9 визуалов, 318 инстансов)

- **Тростник с рогозом и водная осока (`OWN_FLORA_AI_CATTAIL.TGA`, `OWN_FLORA_AI_WATER_FLAG.TGA`, `OWN_FLORA_AI_WATER_FLAG_CL.TGA`, 1K PBR, `foliage.anchor = auto`):** `OW_LOB_BUSH_REED_V1` (18 412 tris), `NW_NATURE_WATERGRASS_02_100P` (18 412 tris), `NW_NATURE_WATERGRASS_56P` (19 188 tris), `OW_LOB_BUSH_WATER_V1` (25 730 tris) — ИИ-3D герои `TRELLIS.2 → Direct3D-V3 1024³ → GPU cuBVH PBR` с очисткой висящих осколков (`strip_tiny_shards`).
- **Кувшинки и ряска (`OWN_FLORA_AI_LILY_RED.TGA`, `OWN_FLORA_AI_LILY_WHITE.TGA`, `OWN_FLORA_AI_LILY_WHITE_CL.TGA`, 1K PBR; `OWN_FLORA_AI_DUCKWEED.TGA`, `OWN_FLORA_AI_DUCKWEED_CL.TGA`, 2K PBR):** `NW_NATURE_WATERLILI_RED_32P` (33 321 tris), `NW_NATURE_WATERLILI_WHITE_32P` (28 004 tris), `NW_NATURE_WATERLILI_WHITE_64P` (32 736 tris), `NW_NATURE_DUCKWEED_72P` (29 529 tris), `NW_NATURE_DUCKWEED_144P` (23 770 tris) — ИИ-3D плавающие кувшинки и ковры ряски.
- Установлены в `~/.local/share/gothic-ai/content/` (33 файла: 9 GLB + 24 DDS), проверены живым прогоном `NEWWORLD.ZEN` (`batch345_ai_ingame_v2`, 0 ошибок в `game.log`). Статус — `installed_under_review`.

### 5. Кусты Хориниса и Долины Рудников (`flora-bushes-and-shrubs`, 15 визуалов, 2 718 инстансов)

- **Лиственные кусты и живые изгороди (`OWN_FLORA_AI_BUSH_LIGHT.TGA`, `OWN_FLORA_AI_BUSH_LIGHT_CL.TGA`, `OWN_FLORA_AI_BUSH_DARK.TGA`, 1K PBR, `foliage.anchor = auto`):** `NW_NATURE_BUSH_120P` (18 033 tris), `NW_NATURE_LONG_BUSH_360P` (24 044 tris), `NW_NATURE_BUSH_25P/56P/60P` (15 010 tris), `NW_NATURE_BUSH_300P` (12 022 tris), `NW_NATURE_BUSH_01` (29 720 tris), `OW_LOB_BUSH_V1/V2` (29 720 tris), `OW_LOB_BUSH_V4` (14 860 tris) — крупнолистные ИИ-3D кусты (светлый орешник `TRELLIS.2` raw 15k для сохранения тонких широких листьев; тёмный рододендрон `TRELLIS.2 → Direct3D-V3 1024³`), все строго ниже лимита MRM `65 535` вершин.
- **Сухая и болотная поросль Долины Рудников (`OWN_FLORA_AI_MOOR_TUSSOCK.TGA`, `OWN_FLORA_AI_THORNY_BRIAR.TGA`, `OWN_FLORA_AI_DEAD_BUSH.TGA`, `OWN_FLORA_AI_SWAMP_CYCAD.TGA`, 1K PBR):** `OW_NATURE_BUSH_02` (25 059 tris), `OW_NATURE_BUSH_01` (колючий терновник, 13 796 tris), `OW_LOB_BUSH_V5` (обгорелый голый куст, 13 587 tris), `OW_LOB_BUSH_V7` (болотный саговник, 14 253 tris), `OW_LOB_BUSH_V8` (вересковая кочка, 16 706 tris).
- Установлены в `~/.local/share/gothic-ai/content/` (36 файлов: 15 GLB + 21 DDS), проверены живым прогоном `NEWWORLD.ZEN` (`batch345_ai_ingame_v2`, 0 ошибок в `game.log`). Статус — `installed_under_review`.
