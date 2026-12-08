# Исследование: Blender Mantaflow FLIP → 6-Way Lighting + Optical Flow Flipbooks для водопадов OpenGothic

Дата: 2026-12-02  
Ветка: `feat/waterfall-flip-6way`  
База: [отчёт Этапа 1 (v1–v3.1)](README.md), [конвейер огня (`scripts/content/fire/`)](../../../scripts/content/fire/fire_flipbook.py)

---

## 1. Цель и эталон с числами

После влития PR #1987 (водопады v3.1) физика траекторий, `rayQuery`-коллизии со скалами и базовый объём работают чисто, но форма отдельных падающих комьев, всплесков и буруна всё ещё рисуется по процедурным картам шума (6 144 частиц, `WaterfallMist = 2,451 мс` на RTX 3080 в 1440p).

**Цель:** заменить процедурную форму частиц на **настоящую офлайн-симуляцию воды Blender Mantaflow FLIP**, запечённую в **6-Way Lighting + Optical Flow (Motion Vector) флипбуки** по стандарту AAA (*God of War*, *Uncharted*, *UE5 Niagara*):
- **Реалистичная пластика воды:** живые рваные комья, тяжёлые падающие языки, корона всплесков и кипящий бурун из настоящего 3D FLIP-решателя с вторичными частицами `Spray / Foam / Bubbles`.
- **Настоящий 3D-объём и самозатенение под любым углом солнца и ночью:** 6 ортогональных карт направленного освещения (`+X, +Y, +Z` и `-X, -Y, -Z`) из Cycles path-tracing сквозь объём воды, включая реальный контровой просвет (`-Z` / back-scattering) и верхне-нижний контраст неба и отражения озера (`+Y` vs `-Y`).
- **Шелковистая анимация без стробоскопа:** 2D Optical Flow (`cv2.DISOpticalFlow`) между соседними кадрами флипбука (`8×8 = 64` кадра `256×256` в `2048×2048`).
- **Быстрее на GPU:** богатые объёмные 6-way FLIP-кластеры позволяют сократить число частиц с `6 144` до `~2 560–3 072` (цель: `WaterfallMist` в 1440p `< 1,4 мс` вместо `2,45 мс` при ощутимо более киношной картинке).

---

## 2. Как это решают в индустрии и какие есть ловушки

| Ловушка | Как решаем в OpenGothic |
|---|---|
| Рендерить 6 отдельных источников света на каждый кадр = 6× времени рендера в Cycles | **2-проходный RGB-мультиплекс Cycles:** в Проходе A три чистых монохромных источника `R = +X`, `G = +Y`, `B = +Z` на чисто белом рассеивающем материале воды/пены дают сразу 3 направления + Alpha за 1 рендер; в Проходе B `R = -X`, `G = -Y`, `B = -Z` дают остальные 3 направления + Normal/Spec маску за 1 рендер (ускорение ×3 на Apple Silicon Metal Cycles). |
| Жёсткий «прыжок» на стыке петли или стробоскоп при медленном воспроизведении | Автоматический поиск наилучшего окна зацикливания с кросс-фейдом (`fade = 12` кадров, как `--search` в `fire_atlas.py`) + расчёт циклического **DIS Optical Flow** (`frame[k] → frame[(k+1)%N]`) в каналах `RG` третьей текстуры. |
| Обрезка краёв ячейки и артефакты билинейного фильтра на границе тайла `8×8` | В каждой ячейке оставляем безопасное поле `6–8 %` с мягким краевым затуханием к `alpha = 0` и зажимаем UV строго внутри ячейки `[0.5/256 .. 255.5/256]` + генерируем mip-цепочку по ячейкам (в DXT5/RGBA8). |
| Тяжёлые `.dds` и `.blend` запрещены в git (`scripts/large_files.py`) | Скрипты генерации и упаковки живут в git (`scripts/content/water/`), а готовые DXT5-атласы (6 файлов `2048×2048` по `~2,7 МБ` для `surge` и `boil`) ставятся в `OPENGOTHIC_CONTENT/materials/own-waterfall/` по точному образцу огня (`torch_fire_content.py`). |
| Запуск игры без `OPENGOTHIC_CONTENT` (CI, `island.sh`, чистая установка) | Движок лениво ищет 6 атласов в `OPENGOTHIC_CONTENT/materials/own-waterfall/`; если их нет или задан `OPENGOTHIC_WATERFALL_FLIPBOOK=0` / `waterfall flipbook off`, мгновенно и без ошибок работает прежний процедурный путь v3.1. |

---

## 3. Проверка инструментов и архитектуры движка

- **Blender:** `Blender 5.2.0 LTS` (`/opt/homebrew/bin/blender`, Metal Cycles + Mantaflow FLIP).
- **Python / OpenCV:** `uv run --offline --with numpy --with pillow --with opencv-python-headless` — `OpenCV 5.1.0` с `DISOpticalFlow_create` работает офлайн.
- **Упаковка DXT5:** готовый быстрый BC3-кодировщик в `scripts/content/test-material.py` (уже используется в `scripts/content/fire/fire_atlas.py`).
- **Движок (`OpenGothic`):**
  - `Resources::loadContentImage(relPath)` (по образцу `loadDecalTexture` в `resources_textures.cpp`) загружает `.dds`/`.png` из `OPENGOTHIC_CONTENT/materials/own-waterfall/` в `Tempest::Texture2d` с мип-мапами.
  - Два набора атласов (по 3 текстуры на набор, `RGBA8` / `DXT5`, `2048×2048`, `8×8 = 64` ячейки):
    1. **`wf_surge_{pos,neg,mv}.dds`** — падающие тяжёлые комья и рваные струи (`Kind 0` и `Kind 1`).
    2. **`wf_boil_{pos,neg,mv}.dds`** — кипящий 3D-бурун чаши удара и объёмная дымка (`Kind 2` и `Kind 3`).
  - В `Renderer::drawWaterfallMist` (`renderer_post.cpp`) подключаем 6 текстур на `binding = 11..16` (при отсутствии — `Resources::fallbackBlack()`), и передаём 16-байтовый push (`uint useFlipbook`, `float mvScale`, `uint gridCols`, `uint gridRows`).
  - В `waterfall_particles.frag`: при `useFlipbook != 0` выполняем **2-фазный Optical Flow lookup** + **точную 6-Way формулу освещения** от солнца (с VSM-тенью), направленного неба (`+Y`), отражения озера (`-Y`) и контрового SSS (`-Z`), плюс GGX-искры по нормали из `mv.ba`!
  - Управление: `[INTERNAL] waterfallFlipbook=1|0`, `OPENGOTHIC_WATERFALL_FLIPBOOK=1|0`, команда стенда `waterfall flipbook on|off|default`.

---

## 4. Способ приёмки

1. **Офлайн-приёмка атласов до интеграции:** визуальная проверка контакт-листов (`pos`, `neg`, `alpha`, `optical flow`) и превью-видео зацикленных 64-кадровых клипов `surge` и `boil` (проверка живой физики воды, чёткого 6-way рельефа и отсутствия шва петли).
2. **Игровая 1080p A/B приёмка на RTX 3080 (`v3.1 procedural` vs `v4 FLIP 6-Way`):**
   - Водопад Ксардаса (широкий план, крупный план, чаша удара, ночь `23:00`) + второй водопад `NEWWORLD`.
   - **Два живых 1080p MP4-клипа** (`xardas_live.mp4`, `second_live.mp4`) для оценки плавности Optical Flow и массы в движении.
3. **Замер GPU в 2560×1440 (`quiet` exclusive, `OPENGOTHIC_GPU_PASSES=1`):** проверка, что `WaterfallMist` стал **быстрее** v3.1 (`< 1,5 мс`) при заметно более киношном качестве, а вдали (`> 140 м`) остаётся `0,000 мс`.
4. **Тесты и платформа:** `gothic-taa-test` (CPU-зеркало 6-way весов и Optical Flow UV-зажима, Mac + Linux), `scripts/island.sh` (работа без атласов на fallback), `check.py`, `debt.py`, `engine_layers.py`, `large_files.py`.
