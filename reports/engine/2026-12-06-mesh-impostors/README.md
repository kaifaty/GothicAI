# Д6, задача 6: импостеры статичных построек и предметов (standalone GLB и `.clod`)

Дата: 2026-12-06. Закрывает последнюю задачу шага Д6 ([иерархия кластеров](../2026-11-18-cluster-lod/README.md#4-задачи), [план ландшафта](../../../docs/landscape-plan.md)).

## 1. Цель

Распространить уже принятый конвейер октаэдральных импостеров ([`tree-impostor.md`](../2026-11-16-modern-trees/tree-impostor.md): `shader/materials/impostor.*`, `VisualObjects::prepareImpostors/drawImpostors`, `scripts/content/impostor_bake.py`) с деревьев на дискретных `levels` на **любые жёсткие статичные свои меши** — постройки, мебель, бочки, ящики, скалы, как с одиночным GLB, так и с графом кластеров `.clod` (Д6, задача 5).

### Почему прежний путь не работал для построек и предметов

1. `meshes.json` принимал `"impostor"` только как хвостовой элемент массива `"levels"`; наличие `"levels"` отключало `.clod` (`resources.cpp:920`).
2. `Resources::implLoadMeshMain` (`resources.cpp:975`) загружал импостер только при `!mesh.levels.empty()`.
3. `StaticMesh::pickLevel` (`staticmesh.cpp:379`) требовал `glbs > 0`.
4. `VisualObjects::get` (`visualobjects.cpp:610`) регистрировал в `objectsLevels` и создавал `impostorShadowCmd` только при `!obj.clusterLod && !mesh.levels.empty()`.
5. `scripts/convert/clusterlodcensus.cpp:536` пропускал любой меш с полем `"impostor"` при сборке `.clod`.
6. `scripts/content/impostor_bake.py` требовал `record['levels']`, а `scripts/content/building_set.py compose` не переносил DDS-атласы импостеров при композиции наборов.

## 2. Способ и решения

1. **Формат `meshes.json` (обратно совместимый).**
   - Для мешей с `"levels"` формат прежний: импостер — последний элемент `"levels"` с `px < levels[-1].px`.
   - Для одиночных GLB и `.clod`-мешей без `"levels"` добавляется верхнеуровневое поле:
     ```json
     "OWN_PROP": {
       "glb": "own-prop/model.glb",
       "impostor": {
         "albedo": "own-prop/model.impostor-albedo-<hash16>.dds",
         "surface": "own-prop/model.impostor-surface-<hash16>.dds",
         "orm": "own-prop/model.impostor-orm-<hash16>.dds",
         "px": 48
       }
     }
     ```
   - Одновременное наличие `"levels"` и верхнеуровневого `"impostor"` отклоняет верхнеуровневый импостер с одной строкой в логе (дискретные уровни продолжают работать).
   - `implLoadMeshImpostor` проверяет те же ограничения материалов, что и пекарь (дополнительно отклоняет `window`, чтобы ночные светящиеся окна не теряли свечение).
2. **Выбор уровня и переключение `.clod` ↔ импостер.**
   - `StaticMesh::pickLevel` при `levels.empty()` и `impostor.px > 0` использует порог `px[0] = impostor.px` с прежним гистерезисом ×1,1 (`{0, 0}` — 3D / `.clod`, `{1, 0}` — импостер).
   - `VisualObjects::get` регистрирует статичные объекты с `mesh.levels.empty() && mesh.impostor.px > 0` (как обычные, так и `obj.clusterLod`) в `objectsLevels` и резервирует `impostorShadowCmd` (`shadowOnly=true`, на число кластеров `obj.clusterCount` для `.clod`).
   - В `preFrameUpdateLevels()` при входе в импостер для `.clod` переключается `commandId` всех `obj.clusterCount` кластеров на `obj.impostorShadowCmd` (`pMain=nullptr`, `pHiZ=nullptr`, `pShadow`/`pVsm` активны); основной G-буфер получает одну инстансированную карточку (2 треугольника) на весь многоматериальный предмет (`obj.levelSub == 0`), а тени и `RtScene` (BLAS) сохраняют 3D-геометрию.
   - При смене `setAsGhost` сбрасывается `obj.level`, чтобы при возврате из призрака кластеры синхронизировались чисто.
   - Выключатели прежние: `OPENGOTHIC_IMPOSTORS=0`, `[INTERNAL] impostors=0`, команды стенда `impostor force|off|auto`.
3. **Инструменты контента и конвертер.**
   - `scripts/convert/clusterlodcensus.cpp` (`cook-mesh-lod`, `cluster-lod-census`) строит `.clod` для мешей с верхнеуровневым `"impostor"`, пропуская только дискретные `"levels"`.
   - `scripts/content/impostor_bake.py` поддерживает меши без `"levels"` (пишет верхнеуровневый `"impostor"`, принимает необязательный `--source <glb>`, несколько визуалов за один запуск, и проверяет отсутствие симлинков на индексах, lock-файле и атласах перед чтением/записью по `SECURITY.md`).
   - `scripts/content/building_set.py compose` переносит DDS-атласы импостеров (и из верхнеуровневого `"impostor"`, и из `"levels"`) вместе с GLB и `.clod`.

## 3. Критерии приёмки

- **Контракты C++ (CPU + GPU без базы Готики):** `gothic-mesh-impostor-test` (`check-mesh-impostor`) проверяет загрузку верхнеуровневого `"impostor"` для одиночного GLB и `.clod`, гистерезис `pickLevel` без `levels`, сохранение `rtSlice` уровня 0, выключение через `OPENGOTHIC_IMPOSTORS=0`, независимость от `OPENGOTHIC_MESH_LEVELS=0` и `OPENGOTHIC_CLUSTER_LOD=0`, отклонение конфликта с `"levels"`, прозрачного/оконного материала и битых полей/атласов без поломки самого меша; режим `--gpu` подтверждает переключение 3D / `.clod` ↔ карточка импостера в `Off`, `Force` и `Auto` (далеко → импостер, обратно близко → 3D) на реальном `WorldView` + `Renderer` (Apple Metal / Vulkan).
- **Сборка `.clod` + импостер:** `content-convert cook-mesh-lod` и `cluster-lod-census --meshes` строят и учитывают `.clod` для меша с верхнеуровневым `"impostor"`.
- **Тесты Python:** `scripts/content/test_fir_set.py` и `scripts/content/test_building_set.py` проверяют запекание без `levels` (идемпотентность, зачистку старых атласов, отказ на симлинках, многоматериальный предмет) и перенос атласов в `compose`.
- **Живая проверка на Mac Metal:** запечь реальные пропы из `working-43` (одиночный GLB `NW_HARBOUR_CRATEPILE_01` и многоматериальный `.clod` `NW_HARBOUR_CANON_01`), собрать `.clod` через `content-convert cook-mesh-lod`, отрендерить парные кадры «3D / `.clod` | Импостер» на Metal вблизи и на пороговой дистанции (~48 px).

## 4. Результаты проверок

1. **Автоконтракт C++ (`gothic-mesh-impostor-test`, Apple M1 Pro / Metal):**
   - `check-mesh-impostor` (без GPU и базы Готики): `46` проверок базового контракта + `19` проверок `--check-switch impostors-off` (`OPENGOTHIC_IMPOSTORS=0` отключает импостер, сохраняя `.clod`) + `19` проверок `--check-switch levels-off` (`OPENGOTHIC_MESH_LEVELS=0` не мешает верхнеуровневому импостеру и `.clod`) — **84/84 PASS**.
   - `gothic-mesh-impostor-test --gpu` (Apple Metal, `WorldView` + `Renderer`): **57/57 PASS**.
     - Оконный/эмиссивный материал `OWN_WIN_PROP` отклоняет импостер с сохранением `.clod` (`28 clusters`).
     - `.clod`-объект `OWN_PROP`: центр кадра `3d=(64,44,30)` (`green=0`), `force=(81,176,87)` (`green=9216/9216`), `far_auto=(81,175,89)` (`green=1024/1024` на `z=1600`), возврат `back=(64,43,30)` (`green=10`).
     - Одиночный GLB `OWN_STANDALONE`: `3d=0`, `force=9216`, `far_auto=1024`, `back=0`.
2. **Конвертер и Python-тесты:**
   - `scripts/content/test_fir_set.py` + `scripts/content/test_building_set.py`: **38 passed, 1 skipped** (включая `test_baking_standalone_prop_writes_top_level_impostor_and_refuses_symlinks` и `test_compose_carries_top_level_impostor_atlases`).
   - `content-convert --self-test`: **passed**.
3. **Реальные ремастеренные пропы из `working-43` (Mac Metal):**
   - Запекание одной командой (`scripts/content/impostor_bake.py <staging> NW_HARBOUR_CRATEPILE_01 NW_HARBOUR_CANON_01 --px 48`): `71,5 с` на оба предмета (`~35,7 с/проп`, 144 ракурса, `1536×1536` DXT5, 5 мипов, `"mode": "top-level"`).
   - `content-convert cook-mesh-lod` + `cluster-lod-census --meshes` поверх `meshes.json` с верхнеуровневым `"impostor"`: `2 mesh LOD graphs cooked, 0 ineligible, 0 invalid`.
     - `NW_HARBOUR_CRATEPILE_01`: `3 216` треуг., 1 подмеш, `levels=1` (одиночный GLB → 1 карточка импостера ниже `48 px`).
     - `NW_HARBOUR_CANON_01`: `1 672` треуг. (`L1 = 1 018`), 2 подмеша (чугун + дерево), `71` кластер `.clod` → оба подмеша заменяются 1 карточкой импостера ниже `48 px`.
   - Живой рендер Metal (`gothic-mesh-impostor-test --render-pair`, вблизи и на пороге `~48 px`, полный материал в `.bench-out/d6-mesh-impostors/`):

![Сравнение 3D / .clod и октаэдрального импостера на Apple Metal](comparison.jpg)

   - **Наблюдение по выбору порога `px`:** на близком кадре (`~200 px`, колонка 2) у жёстких коробчатых углов заметен лёгкий разрыв 3-кадрового depth-parallax бленда (октаэдр `12×12`), тогда как на целевой дистанции `≤ 48 px` (колонки 3–4, даже при увеличении ×2,7) силуэт, освещение, тон и оба материала пушки совпадают с 3D. Рекомендуемый порог при массовом запекании: `24–36 px` для мелких угловатых пропов и `48–64 px` для средних и крупных построек.
