# Автоматический верификатор похожести голов NPC (issue #2071)

## Проблема и уроки сборки Диего (v1–v10)

На сборку головы Диего (`PC_THIEFOW` / `PC_THIEF_NW` / `PC_THIEF_DI`, PR #2079) ушло 10 ручных итераций, потому что одна усреднённая геометрическая метрика (`Chamfer mm`) не ловит визуальные и анатомические регрессии:

| Итерация Диего | Реальный дефект | Чем должен ловиться автоматически |
|---|---|---|
| v1–v5 | Сдвиг типа лица / обесцвечивание кожи | `ArcFace` identity cosine + `CIELAB ΔE` по зоне `skin` |
| v7 | «Взорванные» Cycles-нормали на сомкнутых губах (`14,9% > 0,5`), сдвиг `skin_orm.png` (`y=251` vs `289`), замыливание носогубных складок, точки усов в складке | Санитайзер `skin_normal.png` / `skin_orm.png` + проверка грума в запрещённой зоне щёк + `DINOv2` `nasolabial` / `lips` |
| v8 | Сдвиг зрачков к переносице, асимметрия глазной щели, рыжая «корка» ресниц | `eye_lines.fit_iris` + 3D/2D `IrisX/Y`, симметрия щелей, `DINOv2` `eyes` |
| v9 | Одиночная торчащая вершина правого верхнего века (`glb_vi=1544`), узкий череп (`parietal 14,78 см`), провал нижней челюсти (`−16,4 мм`), узел хвоста в середине затылка (`z=+3,11 см`) | 3D-лапласиан края века + 3D `parietal`/`jaw` пропорции + `tie_z` относительно `ear_bot_z` |

## Эталоны и выбранные модели

В соответствии с `AGENTS.md` и `docs/compute.md` все нейросетевые модели работают на `dev-ubuntu` (RTX 3090, 24 ГБ; свободно ~7–21 ГБ VRAM) в отдельном HTTP-микросервисе **`likeness-service`** (юнит `gothic-likeness`, порт `47836`, `CPUAffinity=2-11`, установка через `scripts/deploy-gpu.sh likeness`). На MacBook работает только тонкий CLI-клиент `verify_likeness.py`, 3D-геометрия и текстурный/грум-санитайзер на CPU.

| Слой | Модель / модуль | Где считается | VRAM | Что измеряет |
|---|---|---|---|---|
| 1. Face Identity + 106-pt Landmarks | `InsightFace buffalo_l` (`det_10g` + `w600k_r50` ArcFace + `2d106det`, ONNX Runtime CUDA) | `dev-ubuntu` | ~300 МБ | Косинусная близость идентичности (`512d`, WebFace600K), 106-точечные контуры глаз/губ/носа/челюсти, IPD-выравнивание |
| 2. Semantic Face Parsing + Цвет | `jonathandinu/face-parsing` (SegFormer CelebAMask-HQ, 19 классов, `fp16`) | `dev-ubuntu` | ~350 МБ | Per-part IoU (`hair`, `eyes`, `brows`, `lips`, `nose`, `skin`), просвечивание лба, паразитные волосы на щеках, CIELAB ΔE по зонам |
| 3. Локальный рельеф и детали | `facebook/dinov2-small` (`fp16`, `448×448` → сетка патч-токенов `32×32`) | `dev-ubuntu` | ~150 МБ | Локальный патч-косинус по зонам (`eyes`, `nasolabial`, `lips_mustache`, `forehead_hairline`, `global`) |
| 4. 3D-геометрия, текстуры, грум | `ict_verify_geom.py` + переиспользование `eye_lines.fit_iris` и пропорций `skull_check` / `head_measures` | Mac / CPU | 0 | `parietal`/`bizygomatic`/`jaw` 3D, всплеск вершин век, 0-penetration глаз, `IrisX/Y`, `skin_normal`/`skin_orm` санитайзер, `tie_z`, паразитные пряди |
| 5. Grounded VLM-отчёт | `verify_likeness.py` (`likeness_report.json`, `likeness_report.md`, `likeness_audit_sheet.jpg`) | Mac / CPU | 0 | Таблица `PASS / WARN / FAIL` + визуальный лист наложений (концепт / 50-50 / рендер / face-parsing / 3 увеличенные зоны) |

Суммарный измеренный бюджет видеопамяти сервиса на `dev-ubuntu`: **`1 234 МиБ` (`1,20 ГиБ` VRAM)**, время инференса пары изображений — **`162–360 мс`**.

## Два гейта проверки

1. **`--stage pre-game`** (сразу после `build_ict_head.py`, без запуска игры, ~2–3 с):
   - 3D-геометрия по `ict_fitted.npz` / `head_rest_skin.npz`;
   - санитайзер `bake/skin_normal.png`, `bake/skin_orm.png`, `bake/eye.png`;
   - санитайзер `groom/master_guides.npz`, `groom/hair_groom.npz` и `groom/beard_groom.npz` (узел хвоста `tie_z`, коллизии с ушами, паразитные пряди в носогубной зоне);
   - опционально: 2D-сравнение через `GOTHIC_LIKENESS_URL`, только если явно передан `--render <портрет готовой головы>` (диагностический коллаж `fit_verify.jpg` автоматически не отправляется).
2. **`--stage in-game`** (после `scripts/bench.sh`, ~3–5 с):
   - нейросетевая оценка `concept_front.png` против игрового кадра (`front`, опционально `3/4`, `profile`, `back`, `dusk`, `angry`);
   - 2D-геометрия глаз через `eye_lines.fit_iris` поверх 106 точек (раскрытие, `IrisX/Y`, симметрия L/R, цвет радужки);
   - итоговые `likeness_report.json`, `likeness_report.md` и `likeness_audit_sheet.jpg`.

## Критерии приёмки

- [x] `likeness-service/` оформлен по образцу `laughter-service/` (контрактные тесты без GPU, `deploy/`, `scripts/deploy-gpu.sh likeness`, `scripts/check.py`).
- [x] Сервис `gothic-likeness` развёрнут на `dev-ubuntu`, `/health` отвечает, замер `nvidia-smi` и латентности записан в отчёт и `docs/compute.md`.
- [x] CLI `verify_likeness.py` работает в режимах `--stage pre-game`, `--stage in-game` и `--stage both`, переиспользует `eye_lines.fit_iris` и пропорции `skull_check` из `character-tool/src/character_tool/head/`.
- [x] Проведена калибровка на **Герое**, **Ксардасе** и **Диего v10**; исторические регрессии Диего (**v6/v7/v8/v9**) и кросс-персонажные негативы уверенно получают `FAIL`.
- [x] Выполнен целевой разбор и дотюнинг Диего по показаниям верификатора (v10 → v11 → v11b).

## Результаты замеров и калибровки

### 1. Развёртывание `gothic-likeness` на `dev-ubuntu`

- Юнит `gothic-likeness.service` (systemd user, `CPUAffinity=2-11`, порт `47836`, деплой через `scripts/deploy-gpu.sh likeness`) поднят и отвечает `200 OK` на `GET /health`.
- Пайплайн ONNX Runtime (`CUDAExecutionProvider`) использует веса `InsightFace buffalo_l` (`det_10g.onnx`, `w600k_r50.onnx`, `2d106det.onnx`) напрямую без компиляции Cython-обёртки; парсинг (`jonathandinu/face-parsing`, явный `SegformerImageProcessor`) и патч-признаки (`facebook/dinov2-small`, сетка `32×32` после маскирования фона `mask_head_foreground()` в студийный серый `(96, 96, 96)`) работают в `fp16` на CUDA.
- **Фактический расход VRAM (`nvidia-smi` на RTX 3090):** **`1 234 МиБ` (`1,20 ГиБ`)** суммарно на все 5 моделей.
- **Латентность `POST /compare` с MacBook по Tailscale (включая рендер наложений):** **`162–203 мс`** на стандартных кадрах (`1600×1200`), **`~360 мс`** на Retina-кадрах (`2560×1920`).

### 2. Калибровка на Герое, Ксардасе, Диего (v6–v10) и негативах

| Кейс | Режим | Вердикт | `ArcFace` | `DINOv2 CLS` | `DINO eyes/nl/lips/hair` | `Parsing hair/eyes/lips` | `Skin chroma ΔE` | `Iris X / L-R` | Что поймал верификатор |
|---|---|---|---:|---:|---|---|---:|---|---|
| **Диего v10** (`PC_THIEFOW`) | `both` | **WARN** (`0 FAIL`) | `0.448` | `0.755` | `0.928 / 0.899 / 0.878 / 0.859` | `0.603 / 0.757 / 0.440` | `5.33` | `0.007 / 0.001` | `13/13` pre-game `PASS`; только 2 мягких `WARN` (`identity_cosine`, `parsing_lips_iou` под густыми усами) |
| **Ксардас v4** (`NONE_100_XARDAS`, `--eye-style pale`) | `both` | **FAIL** (pre-game) | **`0.679`** | `0.758` | `0.895 / 0.867 / 0.884 / 0.608` | `0.143* / 0.541 / 0.672` | **`0.92`** | `0.006 / 0.059` | Нейрометрики идентичности/цвета/глаз отличные; pre-game поймал реальный техдолг сборки до v8: сдвиг `skin_orm_lip_y_err_px=39.2` и узкий череп `13.94 см` |
| **Герой v29** (`PC_HERO`, теневой кадр `01-sun-front`) | `both` | **FAIL** (pre-game + свет) | `0.228†` | **`0.815`** | `0.872 / 0.888 / 0.915 / 0.716` | `0.219 / 0.421 / 0.856` | `19.5†` | `0.025 / 0.038` | `DINOv2` и 106-pt геометрия (`NME=0.069`) зелёные; pre-game поймал тот же до-v8 баг `skin_orm_lip_y_err_px=39.2`; сильная тень (`dL=-37`) уронила `ArcFace` и цвет |
| Диего **v9** (исторический) | `in-game` | **WARN** (pre-game `FAIL`) | `0.469` | `0.750` | `0.933 / 0.893 / 0.867 / 0.851` | `0.510 / 0.804 / 0.376` | `5.51` | `0.014 / 0.014` | Просадка `parsing_hair_iou` (`−0.093` к v10); в pre-game гарантированный `FAIL` по `parietal=14.78 см`, `jaw_err=16.4 мм`, `tie_z=+3.5 см` |
| Диего **v8** (исторический) | `in-game` | **FAIL** | `0.495` | `0.705` | `0.924 / 0.904 / 0.890 / 0.841` | `0.519 / 0.758 / 0.423` | `5.32` | **`0.070 / 0.074`** | `FAIL` по сдвигу и асимметрии зрачков (`eye_iris_x_shift`, `eye_iris_lr_asym`) |
| Диего **v7** (исторический) | `in-game` | **FAIL** | `0.484` | `0.719` | `0.919 / 0.885 / 0.861 / 0.848` | `0.519 / 0.768 / 0.418` | `5.07` | **`0.054 / 0.005`** | `FAIL` по зрачкам (`0.054`); в pre-game также `FAIL` по `lip_normal_exploded_pct=14.9%` и `skin_orm_lip_y_err_px=38` |
| Диего **v6** (исторический) | `in-game` | **FAIL** | `0.453` | `0.800` | `0.911 / 0.860 / 0.856 / 0.862` | `0.570 / 0.782 / 0.571` | `4.60` | **`0.070 / 0.035`** | `FAIL` по зрачкам (`0.070`) |
| Негатив: **Диего vs Герой** | `in-game` | **FAIL** | **`0.062`** | **`0.682`** | `0.844 / 0.837 / 0.860 / 0.713` | **`0.267`** `/ 0.426 / 0.693` | **`19.80`** | `0.026 / 0.038` | 5 независимых `FAIL`: `ArcFace`, `DINOv2 CLS`, `DINO eyes`, `hair IoU`, `skin chroma ΔE` |
| Негатив: **Диего vs Ксардас** | `in-game` | **FAIL** | **`0.187`** | **`0.675`** | `0.862 / 0.794 / 0.802 / 0.578` | **`0.121`** `/ 0.593 / 0.749` | `8.79` | `0.046 / 0.059` | 8 независимых `FAIL`: `ArcFace`, `DINOv2 CLS/nl/lips`, `hair IoU`, `hair ΔE=56.0`, `iris sRGB=138.6` |

*\* Замечания калибровки:*
- `SegFormer` (CelebAMask-HQ) занижает `parsing_hair_iou` на седых прядях поверх тёмного фона (Ксардас) и занижает `parsing_lips_iou` при перекрытии верхней губы густыми усами — для `--beard-style mustache|full|beard` порог `parsing_lips_iou` автоматически адаптирован (`>= 0.35`, `FAIL < 0.22`), а контроль области усов и губ опирается на `dinov2_lips_mustache`.
- `†` В тестовых кадрах для `in-game` проверки важно отключать отладочный оверлей движка (`overlay off` в сценарии `.bench`) и снимать при прямом солнечном свете (`set time 12 0`): жёлтый луч `gaze` поверх нижней губы или сильная тень на лице заметно искажают `SegFormer` и `ArcFace`.
- Для бледных глаз некромантов (`--eye-style pale`) проверка тёмного зрачка `eye_pupil_center_lum` пропускается.

### 3. Целевой дотюнинг Диего по показаниям верификатора (v10 → v11 → v11b)

По карте `PARSING DIFF` и метрикам Диего v10 были внесены точечные правки в `groom_shell.py` (кромка лба `front_forehead 0.0068 → 0.0052`, усиление висков `front_temple 0.0072 → 0.0076`) и `hair_curves_groom.py` (более объёмные виски/макушка `side_loft 0.0074 → 0.0090`, более компактный и чистый наклонный хвост).

Первая проба (**v11**) также подняла нижнюю границу усов `pad_z` в `facial_hair.py` (`0.0005 → 0.0012`): верификатор **мгновенно поймал регрессию** (`dinov2_lips_mustache` упал с `0.8785` до `0.8435 WARN`, `parsing_lips_iou` с `0.440` до `0.378`), а на увеличении `LIPS / MUSTACHE` листа аудита была видна светлая полоса кожи под усами. После отката `facial_hair.py` (**v11b**) правки `groom_shell.py` + `hair_curves_groom.py` дали чистый прирост без регрессий:

| Метрика | Диего v10 | Диего v11 (отклонён верификатором) | Диего v11b (чистый выигрыш, `overlay off`) |
|---|---:|---:|---:|
| Pre-game (13 проверок) | `13/13 PASS` | `13/13 PASS` | **`13/13 PASS`** |
| `identity_cosine` (`ArcFace`) | `0.4482` | `0.4477` | **`0.4514`** |
| `dinov2_global_cls` | `0.7547` | `0.7367 (WARN)` | **`0.8445 (+0.090)`** |
| `dinov2_forehead_hairline` | `0.8591` | `0.8761` | **`0.8870 (+0.028)`** |
| `dinov2_lips_mustache` | `0.8785` | `0.8435 (WARN — регрессия!)` | **`0.8782 (PASS)`** |
| `parsing_hair_iou` | `0.6025` | `0.6188` | **`0.6701 (+0.068)`** |
| `parsing_eyes_iou` | `0.7566` | `0.7639` | **`0.7843 (+0.028)`** |
| `color_skin_chroma_de` | `5.33` | `5.45` | **`2.95`** |
| `color_hair_delta_e` | `10.47` | `10.09` | **`1.40`** |
| Итоговый вердикт | `WARN (0 FAIL)` | `WARN (регрессия усов)` | **`WARN (0 FAIL, 32/35 PASS)`** |

![Аудит-лист калибровки: Диего v10 против концепта A](img/diego-v10-audit-sheet.jpg)

![Аудит-лист после целевого дотюнинга: Диего v11b против концепта A](img/diego-v11b-audit-sheet.jpg)

![Аудит-лист калибровки: Ксардас v4 против концепта A](img/xardas-v4-audit-sheet.jpg)

### 4. Закрытие ложных `PASS` и доводка Диего до v14c (2026-12-06)

- **Точное выравнивание по глазам (`2d106det`):** `likeness-service/src/gothic_likeness/engine.py` переведён с грубого SCRFD `kps5` (дававшего `+6,7 %` ошибку IPD на игровых кадрах) на средние центры глаз `lm106[33:43]` и `lm106[87:97]`.
- **Новые метрики пропорций и чистоты усов:** в `metrics.py` добавлены `head_area_ratio`, `head_width_ratio`, `eye_to_chin_ratio`, `eye_to_lip_ratio`; в `verify_likeness.py` добавлены гейты `parsing_head_area_ratio_dev`, `parsing_head_width_ratio_dev`, `lm_jaw_nme_ipd`, `lm_chin_height_ratio_dev`; в `ict_verify_geom.py` добавлена проверка `mustache_stray_island_pct` (`cKDTree` + связные компоненты `1,8 мм`).
- **Исправление 3D-пайплайна и движка под Диего v14c:**
  - `OpenGothic` (`MdlVisualInternal::uniformHeadFrame`): убрано боковое растяжение/сжатие кастомных glTF-голов от `B_SetNpcVisual` `Mdl_SetModelScale(1.1/0.9, 1.0, 1.0)` (дававшее `−10 %` сплющивание подбородка на сильных NPC вроде `PC_THIEFOW`).
  - `ict_fit.py`: исправлен баг `lm[8]` (силуэтный Z подбородка `7,72 → 10,18 см`), ослаблена жёсткость NRICP на челюсти (медиана `0,05 мм`), добавлена строгая проверка существования `--concept` (`FileNotFoundError`) и точечный скульпт скул/челюсти/подбородка по концепту (`99,0–100,2 %` совпадение силуэта на 50%-наложении при `180 см`).
  - `ict_bake.py`: 2-полосный RNM-микрорельеф морщин/пор с концепта в `4096×2048` `skin_normal.png` + перевод `skin_orm.png` на `2048×1024` с микро-AO и модуляцией шероховатости.
  - `facial_hair.py`: 3D-морфологическая очистка и фильтр связных компонент `1,4 мм` для `is_mustache_only` (`0,0 %` островков, `0,151 %` cheek stray).
- **Итог на Диего v14c (`cam face 180 0 -1`):** `13/13` pre-game `PASS`, `lm_nme_all = 0.0246`, `lm_jaw_nme = 0.0203`, `head_area = 1.002`, `head_width = 0.989`, `jaw_width = 1.010`, `eye_to_chin = 1.000`, `hair_iou = 0.851`, `identity_cosine = 0.577`.

### Артефакты вне git

- Изолированная staging-сборка Диего v14c и активный игровой набор `working-44`: `~/.local/share/gothic-ai/content-staging/diego-head-v14c/`.
- Кэш весов `InsightFace buffalo_l` и HuggingFace-моделей `gothic-likeness` на `dev-ubuntu`: `~/.cache/gothic-ai/likeness/` и `~/.cache/huggingface/`.
