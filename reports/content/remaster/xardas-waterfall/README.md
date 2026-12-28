# Пилот водопада под башней Ксардаса (`NEWWORLD/4,-4,5,-4`): архитектурный редизайн реализма (Phase 0 → 3)

Дата: 2026-12-13  
Ветка: `st_flip_water_simulation`  
Live staging root (`JIVAT_CONTENT`): `~/.local/share/gothic-ai/content-staging/xardas-waterfall` (боевой `~/.local/share/gothic-ai/content` не затрагивался).<br>
База (`JIVAT_BASE`, `catalog_version=8`, `nsb=3`): `/Volumes/shared/gothic-ai/base/fab0e9d2b263c7399a8cac19ab729e091b053a3aa33c2c19ac2cf4b7c258038b`<br>
Связанные документы: [аудит реализма](realism-audit.md) · [архитектурный план](architecture-plan.md) · [визуальное исследование](visual-research.md).

---

## 1. Итоги и сравнение до/после (визуальная приёмка AAA Этапы 1 → 4)

Сравнение **Stock (`JIVAT_WATER_V2=0`, Gothic 2 2002)** → **AAA Volumetric Pipeline (`JIVAT_WATER_V2=1`, Этап 4: реальный органический 3D-силуэт ST-FLIP + 64-кадровый бесшовный `RGBA16` VAT `wfall_vat.png` + 3-слойный параллакс + ST-FLIP 3D-рельеф комьев + 6-Way Lightmaps & Optical-Flow MV PFX + краевые шлейфы брызг)**:

- **Этап 4 (Legacy 2002 | Stage 3 | Stage 4 ST-FLIP 3D VAT):** [общий вид (`compare_s4_wide.jpg`)](media/compare_s4_wide.jpg) · [боковой крупный (`compare_s4_oblique.jpg`)](media/compare_s4_oblique.jpg) · [чаша (`compare_s4_plunge.jpg`)](media/compare_s4_plunge.jpg)
- **3D-объём в боковом ракурсе (`arch9` плоские ленты → AAA):** [compare_oblique_vol.jpg](media/compare_oblique_vol.jpg) · [oblique-close Этап 2 → 3](media/compare_stage3_oblique_close.jpg)
- **Сравнение режимов (объём/высота, Vernal / Cumberland) и кроп края:** [compare_regimes.jpg](media/compare_regimes.jpg) · [кроп края до/после](media/compare_edge_crop.jpg) · [AAA-исследование](aaa-volumetric-research.md)
- **Общий вид днём (`wide-t0.jpg` / `wide-t1.jpg`):** [сравнение до/после](media/compare_s4_wide.jpg) · [кадр t0](media/wide-t0.jpg) · [кадр t1 (движение VAT/WPO)](media/wide-t1.jpg)
- **Крупный план чаши и линии воды (`plunge-t0.jpg`):** [сравнение до/после](media/compare_s4_plunge.jpg) · [Этап 1 → 2 (6-Way)](media/compare_stage2_plunge.jpg) · [финальный кадр](media/plunge-t0.jpg)
- **Боковой ракурс и крупный гребень (`oblique.jpg`, `oblique-close.jpg`, `crest-close.jpg`):** [сравнение до/после](media/compare_s4_oblique.jpg) · [oblique](media/oblique.jpg) · [oblique-close](media/oblique-close.jpg) · [crest-close](media/crest-close.jpg)
- **Ночь (`wide-night.jpg`):** [финальный кадр](media/wide-night.jpg)
- **Динамика чаши (72 кадра, 16-кадровая раскадровка 4×4):** [видеоролик MP4](../../../../.bench-out/xardas_waterfall_aaa_s4b/plunge-motion.mp4) · [раскадровка 4×4](media/plunge-storyboard-16.jpg)

### Что реализовано в AAA-пайплайне (Этапы 1 → 4)
1. **Этап 4 — Реальная 3D-геометрия ST-FLIP + 64-кадровый `RGBA16` VAT (`stflip_bake.py`, `watermaterial.h`, `resources_textures.cpp`, `drawbuckets/drawcommands`, `vertex_process.glsl`, `main.frag`):** гладкие аналитические конусы заменены на реальный усреднённый по времени 3D-контур ST-FLIP из `xardas_twin_v2/cache` (45 кадров, 7.7M частиц жидкости + 6.7M WW, `11 780` тр. на ядро + `11 780` тр. на синхронизированную вуаль, `mesh_v=96`, 31 сегмент) и 64-кадровый бесшовный `512×512` 16-битный `RGBA16` PNG VAT (`wfall_vat.png`, $C^1$ variance-preserving кросс-фейд, привязка `L_WaterVat = 29`, динамические конечные разности нормалей и связь пены/плотности с `vatSurge`). Убран двойной контур «труба в трубе» на `plunge-t0.jpg`.
2. **Замкнутые 360° 3D-стволы + ST-FLIP 3D-рельеф комьев (`stflip_bake.py`, `vertex_process.glsl`, `main_lnd_wf_orm`):** микрорельеф комьев ST-FLIP (в alpha-блоке `wfall_albedo.dds`, `Cycles OptiX`, `ΔVRAM = 2.43 GiB`) и 2π-периодический WPO/curl поверх VAT-деформации без швов с любого азимута.
2. **3-слойный внутренний параллакс и живая эволюция фазы (`main.frag`):** луч взгляда в касательном базисе сэмплирует 3 глубинных слоя (глубокий прохладный подслой → основное тело → быстрые поверхностные пряди), верхние ~25% сохраняют полупрозрачную жидкую фазу, а 360°-затухание `viewSoft` мягко растворяет края.
3. **6-Way Volumetric Lightmaps + Optical-Flow Motion Vectors для PFX (`material.cpp`, `shaders.cpp`, `pfxbucket.cpp`, `pfx.vert`, `main_pfx_f_orm.frag`):** 6-стороннее освещение солнцем и небом + плотный Horn-Schunck optical flow для тумана (`wfall_mist_fb`), всплесков (`wfall_splash_fb`) и краевых вытянутых по скорости (`VELO`) шлейфов брызг (`OWN_WFALL_EDGE_WISP` / `wfall_wisp_fb`), срывающихся вдоль нижней 60% зоны падения.
4. **Живая 3D-чаша без «юбки» и физическая радуга:** 3-лепестковый геометрический воротник убран в пользу 68-см 3D-купола кипения (`water_boil.glsl`), 6-Way всплесков и деликатной физически ограниченной солнечной радуги (`mistRainbow`, только днём в прямом солнечном свете под ~41.5°).
3. **Аморфные неклонированные всплески и сбалансированный туман:** в `PfxBucket`/`pfx.vert` добавлены почастичные `flipX`, случайный поворот (`±22°/±37°`) и разброс масштаба (`0.76..1.26×`); `wfall_splash_fb` перерендерен в 3-слойный пенный взрыв; `OWN_WFALL_LEDGE_SPLASH` даёт мягкий пар на уступах; `OWN_WFALL_MIST` формирует мягкий туман строго у подножия без заливки ближней камеры `plunge-t0`.
4. **Стык со скалой, потёки и 9 зон намокания:** утопленные скальные выступы (`OWN_WFALL_WETROCK_01`), тонкие потёки вдоль внешних скальных краёв и 9 локальных зон намокания (`wet-zones.d/xardas_waterfall.json`).
5. **Физический ночной свет:** водопад и туман ночью естественно уходят в сдержанный лунный тон без самосвечения и фиолетовой засветки.

---

## 2. Что сделано по фазам (Phase 0 → 3)

### Phase 0 — Изменения движка Jivat (C++ / UBO / GLSL)
- **`Jivat/common/graphics/watermaterial.h` & `Jivat/shader/scene.glsl`:** расширен `std430` `WaterMaterial::GpuParams` / `WaterParams` с `64` до `80` байт полями `curl_warp`, `boil_height_cm`, `foam_scatter`.
- **`Jivat/shader/CMakeLists.txt`, `Jivat/common/graphics/shaders.cpp`, `Jivat/shader/materials/materials_common.glsl`:** добавлены пермутации `main_lnd_wf_*` / `main_obj_wf_*` (живой `WATERFALL` WPO) и `main_lnd_w_orm_*` / `main_lnd_f_orm_*.{tesc,tese}` (3D-кипение чаши с `textureOrm`).
- **`Jivat/shader/water/water_boil.glsl`:** общий 3D-генератор купола кипения и радиальных волн чаши с конечными разностями нормалей.
- **`Jivat/shader/materials/vertex_process.glsl` & `main.frag`:** декодирование `strandId` + `localU`, длинноволновый 2-октавный `curl_warp` с неискажёнными `dFdx/dFdy`, реориентация `wx.normal` на 3D `macroN`, многократное рассеяние света пеной (`foamScatter`).

### Phase 1 — Реальные ST-FLIP + Cycles OptiX ассеты (`dev-ubuntu`, RTX 3090, `ΔVRAM <= 1.79 GiB`)
На Blender 5.2.5 LTS (`bl_ext.user_default.st_flip`, Cycles `OPTIX`) отрендерены и упакованы в 4 `1024×1024` `DXT5`/`DXT5nm` файла (устаревший `wfall_cascade_fb.dds` удалён):
- **Бесшовная карта падающей воды (`wfall_albedo.dds` + `wfall_normal.dds`):** [контакт-лист `wfall_sheet_contact.jpg`](media/wfall_sheet_contact.jpg) (пакеты-«кометы», `std(nx)=0.184`, `std(ny)=0.105`, нечёрная Панель 4 нормалей).
- **64-кадровый флипбук приземного тумана (`wfall_mist_fb.dds`, `Principled Volume`, сплющен `0.45× Z`):** [контакт-лист `wfall_mist_fb_contact.jpg`](media/wfall_mist_fb_contact.jpg).
- **64-кадровый флипбук хаотичных брызг (`wfall_splash_fb.dds`, `splash_sim_v11`, двухслойные капли и пенные хлопья):** [контакт-лист `wfall_splash_fb_contact.jpg`](media/wfall_splash_fb_contact.jpg).

### Phase 2 — Многопрядевая 3D-геометрия, разбиение чаши и запекание мира
- **`scripts/content/water/stflip_bake.py`:** 4 непересекающихся замкнутых 360° 3D-ствола (2 скульптурных ядра `7 504` тр. + 2 охватывающих вуали `7 504` тр., 28 сегментов по окружности), перелив гребня (`396`), утопленные скальные выступы (`270`), боковые потёки (`540`), 3D-воротник кипения (`608`), 5 PFX-эффектов (`OWN_WFALL_CREST`, `OWN_WFALL_LEDGE_SPLASH`, `OWN_WFALL_SPLASH`, `OWN_WFALL_SPRAY`, `OWN_WFALL_MIST`), 19 эмиттеров и 9 зон намокания.
- **`scripts/content/world/xardas_waterfall.py`:** загрузка всех 6 мешей + предразбиение чаши `OWN_WFALL_XARDAS_BOWL` до ~48 см (`6 916` тр. в `4_-4`, `1 494` тр. в `5_-4`) с точным сохранением граничных вершин и освещения базовых углов (`0 changed`).

---

## 3. Техническая валидация (Phase 3)

| Проверка | Команда / цель | Итог |
|---|---|---|
| Тест материалов воды и UBO (80 Б, включая `WF_HAS_VAT`) | `./Jivat/build/jivat/gothic-water-material-test` | **155/155 assertions passed** |
| Самопроверка конвертера | `./Jivat/build/jivat/content-convert --self-test` | **Passed** |
| Юнит-тесты Cycles & DDS | `pytest -v scripts/content/water/test_stflip_cycles.py` | **8/8 passed** |
| Юнит-тесты ST-FLIP bake/pack + `RGBA16` VAT | `pytest -v scripts/content/water/test_stflip_bake.py` | **1/1 passed** |
| Сборка и запекание мира (`NEWWORLD/4,-4,5,-4`) | `world_edit.py build-region xardas-waterfall-block-a --base "$BASE"` | `open_edges new=0`, `vertex light 0 changed`, **`verify-cooked-world passed`** |
| Валидация `particles.d` | `content-convert check-particles "$BASE" "$STAGE"` | **`valid (6 particle effects)`** |
| Валидация `vobs.d` | `content-convert check-vob-layer "$BASE/worlds/NEWWORLD" "$STAGE/worlds/NEWWORLD/vobs.d/xardas_waterfall.json" "$STAGE"` | **`valid (25 added, 14 removed, 0 moved)`** |
| Живой бенч Этапа 4 (`JIVAT_WATER_V2=1`) | `scripts/bench.sh waterfall-xardas-look .bench-out/xardas_waterfall_aaa_s4b` | Exit `0` (66 с), органический ST-FLIP 3D-контур + 64-кадровый `RGBA16` VAT (`wfall_vat.png`) + `vatSurge` пена + 6-Way/MV PFX, все 8 видов проверены |
| Регрессия Stock (`JIVAT_WATER_V2=0`) | `scripts/bench.sh waterfall-xardas-look .bench-out/xardas_waterfall_legacy_aaa` | Exit `0` (39 с), штатный рендер 2002 года не затронут |
| План тестов `scripts/check.py run` | `python3 scripts/check.py run` | **158/159 passed** (единственное падение — предсуществующий diff булевой триангуляции Mac Blender 5.3 в `test_rebuild_roof_holes_is_the_same_geometry`) |
| Изоляция live content & git | Проверка `~/.local/share/gothic-ai/content` и `git status` | Live content не изменялся; коммиты/пуши не делались |
