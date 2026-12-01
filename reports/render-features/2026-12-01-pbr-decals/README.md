# Проекционные PBR-декали поверх мира (шаг Д5)

Дата: 2026-12-01.
Связанные планы: [проработка мира](../../../docs/world-detail-plan.md) (шаг Д5), [графика современного уровня](../../../docs/graphics-plan.md) (этап 3 «Поверхности»).

## Цель

Дать миру проекционные PBR-декали без правки геометрии и без запекания в текстуры меша:

- **сырость и потёки** под карнизами, водостоками и у фундаментов (затемнение пористого камня + снижение шероховатости + мягкий блик);
- **грязь, копоть и сажа** в углах проулков, у кузниц, очагов и факелов;
- **мох, грязевые пятна и набитые тропы** поверх брусчатки, камня и земли с собственной картой нормалей, AO и шероховатости;
- **лужицы / влажные пятна** вне дождя (пониженная шероховатость, автоматически подхватывающая GI-пробы и RT `SurfaceRefl`);
- **полное участие в современном освещении**: декали модифицируют G-буфер **до** `drawWetSurfaces`, VSM-теней, GI-проб, точечных ламп и `SurfaceRefl`, поэтому принимают все тени, отражения, непрямой свет и дождь;
- **нулевая цена при отсутствии декалей** (`0,000 мс` GPU, `0 Б` временной VRAM), если в мире нет видимых декалей в радиусе или механизм выключен (`OPENGOTHIC_WORLD_DECALS=0` / `[INTERNAL] worldDecals=0`).

---

## Эталон с числами и чужие решения

### 1. UE5 DBuffer Decals (эталон индустрии)

В Unreal Engine 5 (`DBufferDecal`, Epic Games) отложенные PBR-декали разделены на два шага:

1. **DBuffer Accumulation**: ориентированные проекционные боксы (unit cube, `CullMode::Back` — рисуются внутренние грани, чтобы камера внутри бокса не обрезала декаль; `ZTestMode::Always`, `ZWrite = false`) реконструируют позицию пикселя из буфера глубины, переводят её в локальные координаты бокса `l ∈ [-1, 1]^3`, отсекают углом к нормали поверхности и краем бокса, и накапливают в 3–4 буферах `RGBA8` через аппаратное смешивание **premultiplied Porter-Duff OVER (`One`, `OneMinusSrcAlpha`)**.
2. **Composite в G-Buffer**: один полноэкранный проход применяет накопленный DBuffer к G-буферу (albedo, normal, ORM), пропуская защищённые материалы (кожа, волосы, глаза, вода, листва, светящиеся окна, эмиссив).

### 2. Опорные числа

| Параметр | Эталон (UE5 / AAA) | Выбор для OpenGothic |
|---|---|---|
| Угловое затухание (`dot(N_surf, N_proj)`) | `smoothstep(0.15, 0.55, dot)` (~56°–81°), настраиваемо | По умолчанию `smoothstep(0.15, 0.55, dot)` с полем `angle_fade` (`0..1`) |
| Затухание по глубине бокса (`|l.y|`) | `1 - smoothstep(0.55, 1.0, |l.y|)` | Мягкий спад к передней/задней граням бокса |
| Радиус видимости / отсечения | `40–100 м` (плавное затухание на последних 20 % дистанции) | По умолчанию `60 м` (настраиваемо `fade_dist_cm`, отсечение на CPU до GPU) |
| Бюджет GPU на 1440p (RTX 3080) | `< 0,25–0,40 мс` для городского квартала (50–200 видимых декалей) | `0,000 мс` при `drawCount == 0`; целевой `< 0,30 мс` при 64 видимых декалях |
| Шероховатость сырого камня vs лужи | Сырой камень `0,44–0,54` (без пластикового лака), лужа `0,05–0,12` | Согласовано с `wet_surface.frag`: `damp` `0,46`, `puddle` `0,06`, `moss/grime/soot/mud/wear` `0,78–0,92` |

### 3. Ловушки чужих реализаций

1. **Прямая запись в G-Buffer без DBuffer** (как в нашем `BloodDecals`):
   - не умеет смешивать целочисленный `gbufNormal` (`R32U`);
   - не может одновременно читать `gbufDiffuse.a` (флаги кожи/воды/листвы/окон) и писать `gbufDiffuse` без барьера копирования;
   - умеет только один режим смешивания (умножение), не сочетая `blend` (мох/грязь) и `stain` (сырость/копоть) в одном проходе.
2. **Потеря флагов материалов в `gbufDiffuse.a`**: затирание альфы G-буфера ломает `SkinSSS`, `GrassContact`, отражения воды и свечение окон.
3. **Накладывание декалей на персонажей и растительность**: без проверки `GBufSkinBits`, `GBufHairBit`, `GBufEyeBit`, `GBufWaterBit`, `GBufFoliageBit`, `GBufCrownBit`, `GBufWindowBit` и эмиссива (`0.5 < gbufOrm.a < 0.995`) сырость/грязь «прилипает» к NPC, кустам и воде. **Важная находка проверки в `ashvale_demo`**: нельзя исключать общий бит 2 (`ATEST`), так как `Material::loadAlphaFunc` классифицирует все непрозрачные не-DXT1 PNG/RGBA8/DXT5 текстуры ландшафта и построек как `AlphaTest`; для защиты растительности и персонажей достаточно специализированных битов G-буфера.
4. **Неверное преобразование нормали на наклонных стенах**: если нормаль декали интерпретировать в осях бокса без проецирования касательной `T_box` на плоскость реальной нормали поверхности `N_surf`, на скруглённых и ступенчатых поверхностях появляются тёмные швы.

---

## Аудит движка OpenGothic и выявленные ограничения

1. **Форматы G-буфера** (`OpenGothic/common/graphics/renderer.cpp`, `OpenGothic/shader/common.glsl`):
   - `gbufDiffuse`: `RGBA8` (`.rgb` — sRGB альбедо, `.a` — 8-битные флаги материала);
   - `gbufNormal`: `R32U` (целочисленный октаэдр, аппаратный blending невозможен);
   - `gbufOrm`: `RGBA8` (`.r` = AO, `.g` = roughness, `.b` = metallic, `.a` = код своего материала: `> 0,995` свой PBR, `0,5..0,995` эмиссив, `< 0,5` оригинал Lambert). Создаётся только при `Shaders::options().doMaterialMaps`, но `Renderer` уже имеет маршрутизацию `activeGbufDiffuse/Normal/Orm()` + `hasActiveOrm()` + `*Wet` варианты шейдеров освещения (введены для `drawWetSurfaces`).
2. **Ограничение `Tempest::RenderState`** (`OpenGothic/lib/Tempest/Engine/graphics/renderstate.h:63-95`):
   - `RenderState` хранит **одну общую пару `(blendS, blendD)`** на все color attachments пайплайна (раздельного per-attachment `BlendMode` нет, есть только per-attachment `setColorWriteMask`).
   - **Решение**: вся система DBuffer строится на **едином** режиме смешивания `BlendMode::One` + `BlendMode::OneMinusSrcAlpha` (premultiplied Porter-Duff OVER) для всех 4 вложений `RGBA8`.
3. **Горячий файл `renderer.cpp`** (`scripts/debt.toml`: `open_lines = 2500`, сейчас `2333` строки):
   - вся логика проходов и ресурсов выносится в новые модули слоя `platform` (`worlddecaldata.{h,cpp}` и `worlddecals.{h,cpp}`), а в `renderer.cpp` / `renderer_post.cpp` добавляется минимальный хук (~15–20 строк).
4. **Чистота слоя `platform`** (`scripts/engine_layers.py`):
   - оба новых модуля живут в `OpenGothic/common/graphics/` и зависят только от `platform` (Tempest, RapidJSON, `Resources`, `SceneGlobals`, `Shaders`, `WorldView`), без единой зависимости от `rpg`/`gothic`. Поэтому декали автоматически работают и в Gothic II, и в автономных мирах (`ashvale_demo`, `island`).

---

## Архитектура

### 1. Алгебра единого DBuffer (4 × `RGBA8`, единый `One / OneMinusSrcAlpha`)

Все 4 буфера очищаются в `vec4(0, 0, 0, 0)` и заполняются боксами декалей в порядке `sort_order` (по возрастанию):

1. `dbufColor` (`RGBA8`) — покрывающий альбедо (`blend`-декали: `vec4(albedo * a, a)`; `stain`-декали: `vec4(0)`).
2. `dbufStain` (`RGBA8`) — мультипликативный оттенок/затемнение (`stain`-декали: `vec4(tint * a, a)`; `blend`-декали: `vec4(vec3(1) * a, a)`, чтобы непрозрачный мох поверх сырости не темнился ею).
   - **Тождество без деления на 0** в проходе композиции:
     $$\text{stainFactor} = (1 - \text{dbufStain}.a) + \text{dbufStain}.\text{rgb}$$
     Для одного `stain`-декаля $(M \cdot a, a)$ даёт точную интерполяцию $\text{mix}(1, M, a)$; для пустого пикселя $(0,0,0,0)$ даёт $1$; для `blend` поверх `stain` ослабляет нижний stain пропорционально перекрытию; для `stain` поверх `blend` затемняет и покрывающий декаль, и основу.
3. `dbufOrm` (`RGBA8`) — `vec4(vec3(ao, roughness, metallic) * a_orm, a_orm)`. В композиции: при `a_orm > 0.001` целевой `decalOrm = dbufOrm.rgb / a_orm`, `outOrm.rgb = mix(baseOrm, decalOrm, a_orm)`, и **`outOrm.a = 1.0`** (оригинальная стена Готики под влажной или мшистой декалью получает полноценный GGX-блик и отражения!).
4. `dbufNormal` (`RGBA8`) — мировая возмущённая нормаль: в `world_decal.frag` читается read-only `gbufNormal`, касательная ось бокса `T_box` ортогонализуется к `N_surf` (грамотный TBN на любой наклонной/криволинейной поверхности), касательная нормаль декали `nt` переводится в мировую `N_dec`, и записывается `vec4((N_dec * 0.5 + 0.5) * a_norm, a_norm)`. В композиции: `N_avg = normalize((dbufNormal.rgb / a_norm) * 2 - 1)`, `outNormal = encodeNormal(normalize(mix(N_surf, N_avg, a_norm)))`.

### 2. Место в конвейере кадра

```
drawGBuffer
  → BloodDecals (кровь)
  → WorldDecals (DBuffer + Composite -> dec.diffuse/normal/orm)   [НОВЫЙ, 0 мс если drawCount == 0]
  → drawWetSurfaces (читает dec.* если декали активны, иначе gbuf*)
  → SSAO / Shadows / VSM / GI Probes / DirectLight / Ambient / PointLights / SkinSSS / SurfaceRefl
```

`Renderer::activeGbufDiffuse/Normal/Orm()` возвращает:
`wet.activeThisFrame ? wet.* : (worldDecals.activeThisFrame() ? worldDecals.out*() : gbuf*)`.
`hasActiveOrm()` = `doMaterialMaps || wet.activeThisFrame || worldDecals.activeThisFrame()`.

### 3. Встроенный процедурный PBR-атлас + пользовательские PBR-карты

- **Без бинарных ассетов в git**: `WorldDecals` на CPU один раз генерирует детерминированный процедурный PBR-атлас 512×512 (3 текстуры `RGBA8`: albedo+alpha, tangent normal, ORM — 6 плиток 2×3 + маска лужи) для встроенных пресетов:
  - `damp` — вертикальные потёки сырости (stain, `roughness ≈ 0.46`, мягкий край);
  - `grime` — пятна городской грязи и копоти у оснований стен (stain, `roughness ≈ 0.86`);
  - `soot` — тёмная сажа вокруг очагов, факелов и кузниц (stain, `roughness ≈ 0.92`, `ao ≈ 0.55`);
  - `moss` — пятна мха на камне и фундаменте (blend, `roughness ≈ 0.84`, выраженная нормаль кочек);
  - `mud` — сырая грязь/глина (blend, `roughness ≈ 0.58`, рельеф комков и следов);
  - `wear` — набитая светло-бурая тропа/пыль на брусчатке и земле (blend, `roughness ≈ 0.88`);
  - `puddle` — постоянная лужица/сырое зеркало у колодцев и причалов (stain, `roughness ≈ 0.06`, сглаживание нормали к плоскости бокса).
- **Пользовательские PBR-карты**: любая запись в `decals.d/*.json` может указать собственные `"albedo"`, `"normal"`, `"orm"` (`.dds` DXT5/DXT1 или `.png` относительно `content/materials/` или `content/decals/`), загружаемые через кэш `Resources` и отрисовываемые отдельными батчами того же DBuffer-прохода с сохранением `sort_order`.

### 4. Схема данных `content/worlds/<МИР>/decals.d/*.json`

Загрузка аналогична `vobs.d/*.json` и `houses.d/*.json`:
- сканируются все `*.json` в отсортированном порядке из `Resources::worldOverrideDirs(world) / "decals.d"`;
- строгий атомарный парсер на файл: ошибка в одном файле логируется и отклоняет **только этот файл**, оставляя предыдущие файлы нетронутыми;
- формат файла:

```json
{
  "version": 1,
  "decals": [
    {
      "id": "forge_hearth_soot",
      "preset": "soot",
      "pos": [1200.0, 20.0, -450.0],
      "normal": [0.0, 1.0, 0.0],
      "dir": [1.0, 0.0, 0.0],
      "size": [140.0, 40.0, 140.0],
      "mode": "stain",
      "opacity": 0.85,
      "tint": [0.22, 0.20, 0.19],
      "roughness": 0.92,
      "ao": 0.60,
      "metallic": 0.0,
      "normal_strength": 0.35,
      "angle_fade": 0.35,
      "fade_dist_cm": 6000.0,
      "sort_order": 0
    }
  ]
}
```

Все поля кроме `pos` и (`preset` или `albedo`) необязательны и имеют физически осмысленные значения по умолчанию из выбранного `preset`. Поля `size` принимают либо `[u, w]` (полуразмеры в см; глубина проекции `v` по умолчанию `min(max(u, w) * 0.4, 80)`), либо `[u, v, w]`.

### 5. Переключатели

- Переменная окружения: `OPENGOTHIC_WORLD_DECALS=0|1` (приоритет выше INI).
- INI: `[INTERNAL] worldDecals=1` (по умолчанию `1`).
- Программный переключатель для тестов: `WorldDecals::setEnabled(bool)` (как `SkinWrinkle::setEnabled`).

---

## Критерии приёмки

1. **Парсер и валидация (CPU)**:
   - корректная загрузка нескольких `decals.d/*.json` с пресетами и пользовательскими текстурами;
   - атомарный отказ при битом JSON, неизвестном пресете, `path traversal` (`..`), неположительном `size`, NaN/Inf, выходе параметров за допустимые границы (`opacity`, `roughness`, `ao`, `metallic`, `normal_strength`, `angle_fade`);
   - стабильная сортировка по `sort_order`.
2. **Живой GPU-контракт (`gothic-world-decals-test`, Metal на Mac + Vulkan на Ryzen RTX 3080)**:
   - без декалей и при `OPENGOTHIC_WORLD_DECALS=0` кадр совпадает с эталоном (`diff ≤ 1,0` уровня яркости);
   - **`stain`-декаль (`damp`/`soot`)**: отчётливо затемняет каменную плиту внутри проекционного бокса, меняет блик (roughness), оставляет пиксели вне бокса без изменений;
   - **`blend`-декаль (`moss`/пользовательский PBR с картой нормалей)**: сдвигает цвет и ощутимо меняет освещённость за счёт возмущённой нормали (`normal_strength > 0` vs `0`);
   - **исключения G-буфера**: декаль, спроецированная на поверхность с флагом кожи (`skin: true`) или окна (`window`), не меняет её пиксели (`diff ≤ 1,0`);
   - **угловое отсечение**: декаль с проекцией вдоль `X` на горизонтальную поверхность с нормалью `+Y` полностью отсекается (`diff ≤ 1,0`).
3. **Визуальная проверка**: несколько атмосферных декалей (копоть у кузницы, сырость у фундаментов, потёртость тропы) в `ashvale_demo` проверены глазами через `scripts/check_ashvale_visual.py`.
4. **Регрессия и гарды**:
   - `scripts/island.sh` на Ryzen (обязательно для слоя `platform`) — 0 запрещённых обращений;
   - `SCENARIO=load_rewind` в Gothic II — зелёный;
   - `scripts/check.py run`, `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/large_files.py check`, `scripts/commit_identity.py check` — чисто.

---

## Результаты проверок (2026-12-01)

| Проверка | Стенд | Итог |
|---|---|---|
| `gothic-world-decals-test` | Apple M1 Pro (Metal) | **PASS** (56/56): `stain` `Δluma = −58,8`, `outerDiff = 0,034`, `disabled = 0,013`, `customBump vs flat = 28,7`, `skinExclusion = 0,018`, `steepAngle = 0,014` |
| `gothic-world-decals-test` | Ryzen RTX 3080 (Vulkan, RT+VSM+GI) | **PASS** (56/56): `stain` `Δluma = −58,6`, `outerDiff = 0,019`, `disabled = 0,0`, `customBump vs flat = 13,6`, `skinExclusion = 0,0`, `steepAngle = 0,0` |
| `scripts/check_ashvale_visual.py` | Apple M1 Pro (Metal, 2560×1440) | **PASS** (9/9): 7 декалей `decals.d/ashvale.json` (`soot`, `wear`, `puddle`, `damp`, `moss`, `grime`) видны на площади, кузнице, таверне и башне; NPC и угли не затронуты |
| `scripts/island.sh` | Ryzen GCC 15 + Vulkan + `strace` | **PASS** (`island_program` 835/835, `traced_paths = 1489`, `forbidden_paths = []`) |
| `SCENARIO=load_rewind` | macOS (Gothic II e2e) | **PASS** (4/4 checks, 0 failed) |
| `engine-platform-link` / `engine-rpg-link` | macOS Clang + Linux GCC 15 | **PASS** (все модули в слое `platform`, без утечек в `rpg`/`gothic`) |
