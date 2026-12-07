# Конвейер флоры: от концепта и фотосканов до игры с 3-слойным критиком

Статус: работает, 2026-12-07. Построен по аналогии с [конвейером голов NPC](npc-pipeline.md) (`build_ict_head.py` + `verify_likeness.py` + `gothic-likeness`).

## Как работает сейчас

Офлайн-сборка флоры живёт в [`scripts/content/flora/`](../scripts/content/flora/) и собирается одной командой `build_flora.py` по рецепту `flora.json`. Поддерживаются **два формата вывода** и **два маршрута генерации**, а установка в контент-каталог закрыта **3-слойным автоматическим критиком** (`verify_flora.py`):

| Что | Где | Состояние |
|---|---|---|
| Единый оркестратор с пропуском шагов и гейтом критика | [`scripts/content/flora/build_flora.py`](../scripts/content/flora/build_flora.py), [`flora_recipe.py`](../scripts/content/flora/flora_recipe.py) | работает для `target: "grass_pack"` и `target: "vob"` |
| Вырезка студийного референса (2D-полином фона + контактная тень) | [`scripts/content/flora/cutout_ref.py`](../scripts/content/flora/cutout_ref.py) | работает (`--strip-shadow`, держит студийные градиенты и светлые клубни без выедания) |
| Маршрут A: TRELLIS.2-4B (`1024_cascade`) + опциональный рефайн `Direct3D-V3` + 2-этапный QEM | `generate_trellis.py` (`dev-ubuntu`) + [`refine_direct3d_v3.py`](../scripts/content/flora/refine_direct3d_v3.py) + [`simplify_qem.py`](../scripts/content/flora/simplify_qem.py) + [`build_flora_mesh_pack.py`](../scripts/content/grass/build_flora_mesh_pack.py) + [`bake_vob_pbr.py`](../scripts/content/flora/bake_vob_pbr.py) | работает (`refiner: "direct3d_v3"` в `flora.json`: 100% MIT latent-free SDF `512→1024`, ~5–8 ГБ пик VRAM, `CuMesh 40k` → Blender QEM + GPU `cuBVH` PBR-запечка для `grass_pack` и одиночных `vob` с переносом реальной `roughness`) |
| Маршрут B: ажурные 3D-растения + реальные макро-фотосканы | [`scripts/content/grass/build_lacy_species.py`](../scripts/content/grass/build_lacy_species.py) | работает (`0 discard`, 4 полосы фотосканов, multi-scale Sobel normal + микро-AO) |
| Экспорт отдельных растений-вобов (GLB + DDS + JSON) | [`scripts/content/flora/export_vob.py`](../scripts/content/flora/export_vob.py) | работает (чистый NumPy glTF 2.0 writer, DXT5nm с инверсией зелёного канала под OpenGothic, строковый `"two_sided": "flip"\|"off"`, точный пивот `min_y_m`, опциональная чистка оторванных осколков `clean_shards`) |
| Безопасная установка со слиянием `meshes.json` и `materials.json` | [`scripts/content/flora/flora_install.py`](../scripts/content/flora/flora_install.py) | работает (`--dry` без записи) |
| 3-слойный критик качества флоры | [`flora_verify_geom.py`](../scripts/content/flora/flora_verify_geom.py), [`flora_render_sheet.py`](../scripts/content/flora/flora_render_sheet.py), [`verify_flora.py`](../scripts/content/flora/verify_flora.py) | работает; калиброван на реальных итерациях `v2..v5` |
| Универсальный DINOv2-критик в `gothic-likeness` (`0 МБ` лишней VRAM) | `POST /compare-dino` в [`likeness-service/`](../likeness-service/README.md) | развёрнут на `dev-ubuntu:47836` |

Проверка без GPU и Blender: `uv run --no-project --with pytest --with numpy --with pillow --with scipy pytest -q scripts/content/flora/test_flora_pipeline.py` (8 тестов) и `cd likeness-service && uv run --locked pytest -q` (4 теста).

Ограничения:
- Шаги генерации 3D (`TRELLIS.2`, `Direct3D-V3`) и GPU-запечки (`build_flora_mesh_pack.py`, `bake_vob_pbr.py`) выполняются на `dev-ubuntu` (RTX 3090); маршрут `lacy_photo` проходит от нуля до установленного `.glb` + `.dds` локально.
- Слой 3 (VLM-критик `--vlm`) опционален и требует внешнего vision-эндпоинта (`GOTHIC_FLORA_VLM_URL` / `OPENAI_API_KEY`); без него корректно пропускается, и решение принимают Слои 1 и 2.

---

## Схема конвейера

| Шаг | Что происходит | Чем |
|---|---|---|
| 1. Вырезка | Удаление студийного фона и контактной тени у основания (чтобы тень не превратилась в «блин» под розеткой) | `cutout_ref.py --strip-shadow` |
| 2. Генерация 3D | **Маршрут A** (`trellis2`): цветы, широколистные, кусты, грибы, травы на `dev-ubuntu`. **Маршрут B** (`lacy_photo`): папоротники, злаки, осока с сотнями раздельных перьев/чешуек | `generate_trellis.py` или `build_lacy_species.py` |
| 2b. Рефайн геометрии (опц.) | `"refiner": "direct3d_v3"` — прогоняет сырой меш `TRELLIS.2` через `Direct3D-V3` (MIT, `--coarse-mesh`, `512→1024`, без VecShape/Qwen), возвращает в систему координат `TRELLIS.2` и переносит его нативный PBR (`color`, `roughness`) | `refine_direct3d_v3.py` (`dev-ubuntu`, `.venv-direct3d-v3`) |
| 3. Упрощение (2-stage QEM) | GPU `CuMesh.simplify(40k)` + ремонт топологии → Blender последовательный Garland-Heckbert QEM в `LOD0` (`5.4k`) и `LOD1` (`2.2k`) | `simplify_qem.py` |
| 4. Запечка и упаковка | Для `grass_pack`: 4K атлас + `GFLM` `meshes.bin` + 4K DXT1/DXT5 DDS. Для `vob`: GPU `cuBVH` 1024 PBR-запечка (`bake_vob_pbr.py`) → `meshes/<slug>/model.glb` + DXT1/DXT5nm DDS + `meshes.json`/`materials.json` | `build_flora_mesh_pack.py` / `bake_vob_pbr.py` + `export_vob.py` |
| 5. 3-слойный критик | 1) CPU 3D/LOD/PBR-валидатор + автодиагнозы; 2) 6-панельный `flora_audit_sheet.jpg` в Blender + `POST /compare-dino` (`DINOv2-small`, силуэт, CIELAB); 3) опциональный `--vlm` | `flora_render_sheet.py`, `verify_flora.py` |
| 6. Установка | Слияние в `OPENGOTHIC_CONTENT` (блокируется при `FAIL` критика без `--force`) | `flora_install.py` |

---

## 3-слойный критик (`verify_flora.py`)

Зеркалирует `verify_likeness.py` и `ict_verify_geom.py`: пишет `flora_report.json`, `flora_report.md` и 6-панельный `flora_audit_sheet.jpg` (`Concept/Ref | 3D Front | 3D Side 90° / 3D Top-Down 82° | 2x Macro | Forest Shade`) с плашкой вердикта.

1. **Слой 1 — Локальный CPU 3D/LOD/PBR-валидатор (`flora_verify_geom.py`, ~1–2 с):**
   - `floating_air_island_frac` (`<= 0.08`, FAIL `> 0.16`, spatial weld `2%` диагонали) → диагноз **`SWITCH_TO_LACY_ROUTE`** (ловит оторванные в воздухе чешуйки TRELLIS.2).
   - `thickness_3d_ratio`, `normal_3d_spread` → **`FLAT_GEOMETRY_COLLAPSE`** (ловит плоские карточки и сплющенные листья).
   - `floor_slab_frac` (`<= 0.06`, FAIL `> 0.14`) → **`RECUTOUT_REF_SHADOW`** (ловит бежевый «блин» тени под розеткой).
   - `root_gap_frac` → **`FIX_ROOT_GROUNDING`**.
   - `lod1_height_retention`, `lod1_width_retention` → **`USE_TWO_STAGE_QEM`** (ловит схлопывание стеблей и рогоза).
   - `bake_black_miss_frac`, `neutral_grey_bg_frac`, `albedo_srgb_mean_low`, `neon_green_frac`, `albedo_micro_contrast`, `normal_relief_rms`, `orm_ao_mean_low`, `flower_harmony_leak` → **`REBAKE_ZERO_MISS_BVH`**, **`CLEAN_SCAN_MASK`**, **`CALIBRATE_UNLIT_ALBEDO`**, **`DESATURATE_GOTHIC_PALETTE`**, **`UPGRADE_TO_PHOTO_SCANS`**, **`MASK_PETAL_HARMONY`**.
2. **Слой 2 — Нейро-критик похожести (`POST /compare-dino` на `dev-ubuntu:47836`, `0 МБ` лишней VRAM):**
   - Использует уже загруженную `facebook/dinov2-small` из `gothic-likeness` (без детектора лица): `dinov2_global_cls` (`>= 0.62`, FAIL `< 0.48`), `dinov2_patch_fg`, `dinov2_top_canopy`, `silhouette_iou`, `silhouette_aspect_dev`, `silhouette_fill_diff`, `palette_delta_e`, `palette_chroma_de`.
3. **Слой 3 — Опциональный VLM-критик (`--vlm`):**
   - Отправляет 6-панельный `flora_audit_sheet.jpg` и числовую сводку Слоёв 1–2 на OpenAI-совместимый vision-эндпоинт с ботанической рубрикой (объём 3D, осколки, пластик vs органика, палитра Готики) → JSON `verdict`, `scores`, `defects[]`, `fix_plan[]`.

---

## Пример рецепта `flora.json` и команды

```json
{
  "target": "vob",
  "name": "nw_nature_fern_01",
  "scans_dir": "./scans",
  "species": [
    {
      "name": "fern",
      "route": "lacy_photo",
      "visual": "NW_NATURE_FERN_01",
      "slug": "flora-woodland-fern",
      "height_m": 0.92,
      "bury_frac": 0.08,
      "two_sided": true
    }
  ]
}
```

```bash
# Сборка, 6-панельный лист критика и установка (при PASS/WARN)
uv run --no-project --with numpy --with pillow --with scipy \
  python scripts/content/flora/build_flora.py flora.json /tmp/flora-work ~/.local/share/gothic-ai/content \
    --render-sheet --install

# Проверка одного вида из GFLM-пака с DINOv2-критиком на dev-ubuntu
uv run --no-project --with numpy --with pillow --with scipy \
  python scripts/content/flora/verify_flora.py \
    --gflm meshes.bin --species poppy --albedo albedo.png --normal normal.png --orm orm.png \
    --concept poppy.jpg --render-sheet --out /tmp/audit-poppy
```

## Журнал

- 2026-12-07 — боевая обкатка полного пака `GrassField` (`pack_v6`: 8 видов через `Direct3D-V3 1024³`, `−24%` вершин, `−20%` `meshes.bin`, `+32..63%` UV-плотности) и всех **19 собираемых трав Готики 2 (`ITPL_*`, 3 202 объекта)** выявила и закрыла 5 практических пробелов конвейера `target: "vob"`: добавлен штатный GPU `cuBVH` бейкер [`bake_vob_pbr.py`](../scripts/content/flora/bake_vob_pbr.py) с переносом реального канала `roughness` (вместо заглушки `0.62`), в `export_vob.py` исправлен тип `"two_sided"` на строку `"flip"|"off"` (как требует `OpenGothic/common/resources_textures.cpp`), добавлены точный пивот `min_y_m` и чистка оторванных осколков `clean_shards`, в `cutout_ref.py` вырезка переведена на 2D-полином студийного градиента, а в `build_flora.py` исправлены флаги вызова `generate_trellis.py` и ключи `vertices`/`faces` в `simplify_qem.py`.
- 2026-12-07 — проведён A/B-пилот и встроен опциональный этап `"refiner": "direct3d_v3"` ([`refine_direct3d_v3.py`](../scripts/content/flora/refine_direct3d_v3.py), `dev-ubuntu` `.venv-direct3d-v3`, веса в `~/gothic-ai/mesh3d/models/Direct3D-V3/`): пошаговый стриминг `DINOv3 → 512 → 1024` держит пик VRAM в `5,6–6,1 ГБ` (`69–81 с`/растение); на `plantain` и `poppy` выросли плотность текселей UV (`+55–60%`), `normal_relief_rms` (`+8–13%`) и силуэт `IoU` (`poppy`: `0.348 → 0.444`, `DINOv2 cls`: `0.716 → 0.730`).
- 2026-12-07 — собран единый пайплайн флоры (`scripts/content/flora/`) для `GrassField`-паков и отдельных растений-вобов Готики, добавлен `POST /compare-dino` в `likeness-service/` (`0 МБ` лишней VRAM) и 3-слойный критик (`flora_verify_geom.py` + `flora_render_sheet.py` + `verify_flora.py`), откалиброван на реальных итерациях `v2..v5` ([отчёт калибровки](../reports/content/2026-12-07-flora-pipeline/README.md)).
