# Спецификация: волосы нового поколения (уровень GTA 6, максимум оптимизаций)

Дата: 2026-12-01 (база: `origin/main` `f82360cf5`, включая `#1948` `feat/skin-wrinkle-maps`).
Статус: **Фаза H0 реализована и проверена на Mac (Metal) и Ryzen (Linux Vulkan + `island.sh`); далее Фаза H1**.

Связанные документы:
- [Архитектурный план RPG-движка (стандарты скелета 255 костей, `BoneRole`, подход 2 лица)](../../engine/2026-11-30-standalone-rpg-engine/README.md#7-принятые-решения-2026-11-30-уточнены-2026-12-01)
- [Separable Skin SSS и Skin BRDF](../2026-12-01-skin-sss/README.md)
- [Rain Wetness, RT Shelter и POM](../2026-12-01-wet-pom/README.md)
- Динамические карты морщин кожи (`feat/skin-wrinkle-maps`: `reports/render-features/2026-12-01-skin-wrinkles/README.md`)
- [Пряди в игре лентами](../../content/2026-11-npc-hair/strands.md), [цена прядей](../../content/2026-11-npc-hair/cost.md), [уровни детализации](../../content/2026-11-npc-hair/lod.md), [обзор технологий](../../content/2026-11-npc-hair/quality.md)
- [Свои персонажи: голова, мимика и рендер-скелет](../../../docs/own-content-characters.md)

---

## 1. Цель и целевые бюджеты

Поднять уже работающий в движке рендер волос прядями ([`groommesh.cpp`](../../../OpenGothic/common/graphics/mesh/groommesh.cpp), [`hair_brdf.glsl`](../../../OpenGothic/shader/lighting/hair_brdf.glsl)) до уровня **GTA 6 (RAGE 9) / UE5 Groom / Frostbite Strand Hair** — с живой физикой, мимической привязкой бороды, намоканием под дождём и чистым сглаживанием — и одновременно **срезать память и цену рендера в 4–8×**, чтобы система работала:
- не только на герое, но и на **толпе NPC** (в Gothic II и в standalone-играх через Modkit SDK v2.0, таких как `ashvale_demo`);
- одинаково на **Vulkan (RTX 3080)** и **Metal (Apple M1 Pro)**;
- полностью в рамках новых стандартов движка: чистый слой `platform` + `rpg` (0 зависимостей от `gothic`/`daedalus`), `SkeletonProfile`/`BoneRole` (0 хардкода `BIP01`), 0 костей из палитры 255 костей скелета тела, совместимость с `FaceRig` (ARKit 52 + `correctives` + `wrinkle_zones` + Audio2Face/LAM), `Skin SSS` и `Wetness + RT shelter`.

### Целевые бюджеты (критерии приёмки по цифрам)

| Метрика | Было (`GRM1`, `lod.md` / `cost.md`) | Цель (`GRM2` + GPU-физика) |
|---|---|---|
| VRAM на 1 уникальную причёску (~60 тыс. прядей) | **78 МБ** (54 VBO + 24 IBO) | **≤ 14 МБ** (сжатие **5,5–6,5×**) |
| VRAM на доп. NPC с той же причёской из библиотеки | 78 МБ (копия целиком) | **≤ 0,3 МБ** (только state буфер направляющих + палитра цвета) |
| RTX 3080, 1440p — 1 герой крупно (`0,4 м`, рендер + тени + физика) | 0,55–0,75 мс (1080p, без физики) | **≤ 0,65 мс** (1440p, с физикой и честными motion vectors) |
| RTX 3080, 1440p — 1 NPC в диалоге (`1,2–3 м`) | 0,08–0,20 мс (1080p, без физики) | **≤ 0,15 мс** (с физикой) |
| RTX 3080, 1440p — толпа 25–30 NPC на рынке | не проверялось (оценка 2–4+ мс) | **≤ 1,8 мс GPU** и **≤ 0,15 мс CPU** суммарно |
| Mac M1 Pro (Metal, 75 % MetalFX) — 1 герой крупно | ~15 мс (целиком) / ~3,6 мс (доля 0,25) | **≤ 1,5 мс GPU** (держит 60+ FPS на рынке) |
| Физика 1 ближнего героя (`Tier 0`, GPU compute) | нет (статика) | **≤ 0,05 мс GPU**, **0,00 мс CPU** на солвер |
| Привязка бороды/усов к мимике `FaceRig` | нет (борода отстаёт от челюсти) | **≤ 0,015 мс**, точное следование губам и `correctives` |

---

## 2. Эталоны с числами, чужие решения и их ловушки

| Эталон | Архитектура волос и физики | Числа | Главные ловушки | Как снимаем в OpenGothic |
|---|---|---|---|---|
| **GTA 6 (RAGE 9)** | Strand-based hair у героев и толпы; динамическая физика инерции, ветра и воды (слипание и потемнение мокрых прядей); честный свет с RTGI и агрессивный LOD | 30 FPS на консолях из-за суммы strand-толпы + физики + RTGI | Цена рендера прядей в толпе и перерасход на дальних NPC | 2D-LOD (пряди × сегменты) + автоматическая **шапка-меш (Cap Mesh)** дальше 8–12 м + инстансинг библиотеки причёсок |
| **UE5 Groom + MetaHuman** | Единый источник кривых; 4× MSAA / visibility buffer; физика Niagara XPBD/Cosserat на 5–10 % guide strands; LOD: пряди → карточки → шапка; привязка к сетке скальпа (`RBF`/треугольники) | 50k / 25k прядей вблизи, 10k / 5k борода; на Mac Epic пряди **выключает** (только карточки) | Требует MSAA/отдельный проход, тяжёлая память и отказ от прядей на Metal | Компактный SSBO + vertex pulling + сегментный LOD `16→8→4` позволяют оставить настоящие пряди даже на M1 Pro (с профилем плотности Metal) |
| **Frostbite (Dragon Age: Veilguard)** | Compute-растеризатор + буфер видимости; GPU XPBD по guide strands; fallback на карточки на слабых GPU | 50k прядей/герой, 8 причёсок за 3 мс при 60 FPS; **128 МБ + 300–600 МБ** памяти | Свой compute-растеризатор — месяцы разработки и сотни МБ памяти, не ложится на текущий G-буфер | Сохраняем общий G-буфер, VSM и `hair_brdf.glsl`; убираем «косичку» честными motion vectors, LOD-фильтрацией `HairRoughness` и фазой хеша |
| **idTech (Indiana Jones, SIGGRAPH 2025)** | До 65k прядей, перемешанный список для LOD, **запечённое трассировкой самозатенение в вершинах**, глобальный бюджет ≤ 2 млн сегментов в кадре | 1,6–2,4 мс на консолях | Статическое запечённое самозатенение темнеет/светлеет с ошибкой при сильном раскрытии длинного хвоста | Сохраняем запечённый `vis` (уже работает в `groom_export.py`), для подвижных зон модулируем его сжатием/раскрытием пучка вокруг guide strand |
| **XPBD + FTL (Müller 2020, Macklin 2016)** | Extended Position Based Dynamics + Follow-the-Leader (FTL) проход от корня к кончику для жёсткой длины + локальный *shape constraint* | 1 compute-поток = 1 направляющая в регистрах, 2–4 субстепа | 1) Взрыв при телепорте / лаге кадра / резком развороте камеры; 2) «спагетти» без возврата к форме причёски; 3) пробивание плеч и наплечников | 1) Симуляция в локальном пространстве `BoneRole::Head` с заклампленной инерцией (`40–70 %`) и авто-сбросом при скачке `> 150 см` / `> 90°`; 2) убывающий `local shape constraint`; 3) 6 аналитических капсул по `BoneRole` с профилем доспеха |

### Ключевые ловушки из собственных замеров (`cost.md`, `lod.md`, `strands.md`)
1. **Дублирование вершин лент и IBO (`groommesh.cpp`):** сейчас каждая точка превращается в 2 полные `Vertex` + 24 МБ индексов (78 МБ на 1 голову). Для толпы это неприемлемо.
2. **Фиксированные 16 точек/прядь на любой дистанции:** на 3–7 м рисуется в 4× больше треугольников, чем нужно, что сильнее всего бьёт по Apple M1 Pro.
3. **Общая доля LOD для разных толщин:** щетина (`0,08 мм`) и борода (`0,10 мм`) редеют раньше волос (`0,16 мм`), но щетина с 1,5 м уже вообще не нужна (она есть в карте кожи).
4. **Пересвет широких LOD-прядей и рябь «косичкой» на 3 м (`lod.md:58,66`):** когда лента становится шире пикселя, фиксированный `HairRoughness = 0.40` собирает блик в яркий штрих, а отсутствие честных motion vectors и экранная сетка хеша усиливают мерцание под TAA.
5. **Оторванная борода (`strands.md:90`):** без привязки к логическим треугольникам `GltfHeadMesh` борода и усы не двигаются при речи `SpeechFace` (Audio2Face) и `correctives`.

---

## 3. Стыковка с новыми стандартами движка (аудит `origin/main` + `feat/skin-wrinkle-maps`)

| Подсистема / стандарт | Текущее состояние в коде | Контракт нашей системы волос |
|---|---|---|
| **Слои `platform` / `rpg`** (`scripts/engine_layers.py`, `engine-platform-link`, `engine-rpg-link`) | `platform` и `rpg` имеют 0 связей с `gothic`/`daedalus`; обязателен прогон `scripts/island.sh` | Всё ядро `GRM2`, SSBO-рендер, `HairSim` (GPU compute) и `HairSkinAttach` живут в **`platform`** (`common/graphics/hair/*`, `shader/hair/*`). Привязка к NPC, шлемам, погоде и `data/npcs.json` — в **`rpg`** (`MdlVisual`, `ModGameRules`). **0 зависимостей от `gothic`**. |
| **Скелет `SkeletonProfile` / `BoneRole`** (`common/graphics/mesh/skeletonprofile.h`, лимит `255` костей) | `Skeleton::findRole(BoneRole)` абстрагирует `BIP01`, UE/MPFB `game_engine`, Mixamo, VRM/Godot | Крепление причёски — через `BoneRole::Head` (вместо хардкода `"BIP01 HEAD"` в `mdlvisual.cpp:425`). 6 коллизионных капсул — строго через `BoneRole::{Head, Neck, Chest, UpperChest, LeftClavicle, RightClavicle, LeftUpperArm, RightUpperArm}`. **0 костей** из палитры 255 костей скелета. |
| **Голова и лицо (подход 2)** (`GltfHeadMesh`, `FaceRig`: ARKit 52 + `correctives` + `wrinkle_zones` + Audio2Face/LAM) | `FaceRig` смешивает логические вершины `GltfHeadMesh::mesh` и шлёт `wrinkleWeights()` в `InstanceDesc::animPtr` (младшие 28 бит, старшие 4 бита всегда 0) | Борода, усы, бакенбарды и линия волос привязываются к логическим треугольникам `GltfHeadMesh::mesh` (до упаковки мешлетов) и получают уже смешанные позиции **после** ARKit 52 + `correctives` + `SpeechFace`. `InstanceDesc` остаётся **64 байта**, без коллизии с `BoughJointTag` (бит 31), `CanopyVertexNormal` (бит 30) и 4×7-бит морщинами. |
| **G-буфер, `Skin SSS`, `Eye`, `Wrinkle Maps`** (`shader/common.glsl`, `scene.glsl`, `main.frag`) | `GBufHairBit = 1 << 4`, `GBufEyeBit = 1 << 5`, `GBufSkinBits = GBufHairBit \| GBufEyeBit`. `BucketGpu` = 144 байта. На `origin/main` заняты `BK_*` биты `0..28`, бит `29` (`0x20000000`) уходит под `BK_WRINKLE` после ребейза `feat/skin-wrinkle-maps` | Новые G-buffer hint-биты **не нужны** (`GBufHairBit` уже изолирован от `Skin SSS` и `Eye`). В `outOrm` для волос: `r = hairShade`, `g = strandId`, `b = encodeHairAngle(nq, dir)`. Свободный диапазон `outOrm.a ∈ (0.5..1.0]` для `isGBufHair` (волосы не бывают `emissive` и `crown`) кодирует пару **(LOD-дельта шероховатости + локальное намокание)** без поломки теста `orm.a > 0.5` и без роста G-буфера. `BucketGpu` остаётся 144 байта; используем существующие `BK_HAIR \| BK_STRAND` (при необходимости — свободный бит `30`, `0x40000000`). |
| **Rain Wetness & RT Shelter** (`common/graphics/wetness.h`, `shader/lighting/wet_surface.frag`, `#1946`) | `wet_surface.frag:157` сознательно пропускает `isGBufHair` и `isGBufSkin`; `Renderer::wetness` и RT-проверка неба `raySkyOpen` уже есть | Волосы получают скаляр `npcHairWetness ∈ [0..1]` на персонажа (плавный рост под дождём при открытом небе над головой — 1 луч Jolt/RT вверх раз в 0,25 с — или мгновенно `1.0` при погружении головы в воду; плавное высыхание под крышей/у костра). В сухую погоду цена **0,000 мс**. |
| **TAA и векторы движения** (`main.frag` `motionResidual()`, `shader/antialiasing/`) | `outMotion` вычисляется из `shInp.prevStatic` + `shInp.prevDelta`; есть reactive mask и `taa_resolve.frag` | Для движущихся и мимически привязанных прядей вершинный шейдер читает `prevPos` из буфера направляющих/треугольников прошлого кадра (`guidePrev` / `triPrev`) и матрицу `prevHeadMat` → `motionResidual()` получает точный per-vertex вектор движения. |
| **Контент и Modkit SDK v2.0** (`characters.json`, `data/npcs.json`, `character-tool`) | `characters.json` грузит `"groom": "hero/head.groom"` по экземпляру; `data/npcs.json` описывает архетипы standalone-игр | Единый блок `"hair"` поддерживается и в `characters.json`, и в `data/npcs.json` (Modkit v2.0); `Resources` кэширует разделяемые ассеты `GRM2` по пути файла, а инстанс NPC хранит только цвет/рампу, посадку и буфер физики. |

---

## 4. Целевая архитектура

```text
Офлайн (character-tool / groom_export.py --v2)
  Кривые (волосы, хвост, борода, щетина) + GltfHeadMesh (логическая сетка)
    ├─► 1. Классификация групп + перемешивание для LOD
    ├─► 2. Генерация Guide Strands (24–384 направляющие) + привязка рендер-прядей (g0, g1, w)
    ├─► 3. Генерация Skin Attachments (triId, u, v) для бороды / усов / hairline
    ├─► 4. Запекание самозатенения (5 лучей) и нормали оболочки
    ├─► 5. Авто-запекание Cap Mesh (LOD3, 500–1200 трианг., поток + AO + альбедо)
    └─► Файл `*.groom` формата GRM2 (~12 МБ на 60k прядей, обратно-совместимый загрузчик с GRM1)

Кадр движка (platform + rpg, Vulkan и Metal):
  [CPU, ~0.01 мс/ближний NPC]
    1. FaceRig (ARKit 52 + correctives + Audio2Face) → буфер активных треугольников лица (triCurr/triPrev, < 12 КБ)
    2. Skeleton::findRole(BoneRole) → матрица Head (curr/prev) + 6 капсул тела/доспеха в пространстве Head
    3. HairManager::prepareFrame → выбор Tier LOD (экранная ширина × группа, сегментный stride 1|2|4, Cap fade, Tier физики 0|1|2, wetness)

  [GPU Compute — 1 проход `hair_sim.comp`, < 0.05 мс на героя]
    • Только для видимых NPC с Tier 0/1 (0 мс для дальних и в шлеме)
    • 1 поток = 1 guide strand (≤ 16 точек в регистрах):
      локальная инерция Head (заклампленная) + гравитация(wetness) + WorldWind
      → 2–4 субстепа XPBD (local shape) + FTL (точная длина) + 6 капсул
    • Пишет `guideCurr` (сохраняя `guidePrev` для motion vectors)

  [GPU G-Buffer / VSM — Vertex Pulling SSBO, 0 дублирования вершин, 0 IBO]
    • `hair_strand.vert`:
      - читает 16-байт точку из общего SSBO по `(strandId, pointIdx * stride)` и `side = (gl_VertexIndex & 1) ? +1 : -1`
      - применяет: Rigid (0 ALU) | SkinAttach (TBN треугольника лица) | Simulated (интерполяция 2 guides + wet clumping)
      - считает `currPos` и `prevPos` → точный `outMotion` для TAA
      - разворачивает ленту к камере / свету (минимум 1 px, cover в hashed alpha)
    • `main.frag` + `hair_brdf.glsl`:
      - кодирует в `outOrm.a` сдвиг `HairRoughness(wider, wetness)` и потемнение пигмента
      - Marschner (R + TT + TRT) + Kajiya-Kay + модуляция самозатенения
    • Для NPC дальше 8–12 м: рисуется только `Hair Cap` (обычный дешёвый меш, тень с шапки)
```

---

### 4.1. Бинарный формат `GRM2` и расчёт памяти

Загрузчик [`groommesh.cpp`](../../../OpenGothic/common/graphics/mesh/groommesh.cpp) сохраняет чтение `GRM1` (обратная совместимость на период миграции) и добавляет `GRM2`:

1. **Заголовок (`GRM2`):**
   - `magic[4] = "GRM2"`, `version = 2`, `flags`, `groupCount`, `guideCount`, `skinAttachCount`, `materialName[64]`, `bbox[6]`, опциональный путь/блок встроенной шапки `capMesh`.
2. **Описатель группы (`GroupDesc`, до 8 групп):**
   - `kind`: `HairCrown` (жёсткая/полужёсткая шапка), `HairDynamic` (хвост, длинные локоны, чёлка), `HairShort` (виски/затылок), `Beard`, `Stubble`, `Brows`;
   - `pointsPerStrand` (`k ∈ {3, 4, 8, 16}` — кратно степеням двойки для чистого `stride = 1|2|4` без «потери кончика»: последняя вершина всегда берётся `k - 1`);
   - `strandCount`, `meanWidthCm`, `lodFadeEndM` (например: `stubble = 1.6 м`, `beard = 4.5 м`, `hair = 11.0 м`), `attachMode` (`Rigid | SkinAttached | GuideSimulated`).
3. **Компактная точка пряди в GPU SSBO (`HairPointGpu`, ровно 16 байт):**
   ```glsl
   struct HairPointGpu {
     uint posXY;       // packHalf2x16(pos.xy) в см (относительно bbox центра головы; точность ~0.01 мм!)
     uint posZW;       // packHalf2x16(vec2(pos.z, halfWidth))
     uint tanVis;      // oct16(tangent) [0..15] | visibility8 [16..23] | tipWeight8 [24..31]
     uint nrmTint;     // oct16(surfaceNormal) [0..15] | tint8 [16..23] | groupAndFlags8 [24..31]
   };
   ```
   - **Почему `fp16` относительно центра головы безопасен:** голова и длинные волосы до лопаток помещаются в радиус `≤ 60 см`. Для `fp16` в диапазоне `[-64..+64]` шаг квантования равен **`0.031 мм`** (в 3 раза тоньше одного волоса `0.08–0.10 мм`), в пределах черепа `[-16..+16]` — **`0.008 мм`**.
4. **Метаданные пряди (`HairStrandMetaGpu`, 8 байт/прядь):**
   - `uint16 guide0`, `uint16 guide1` (или `triId` для `SkinAttached`);
   - `uint8 guideWeight` (`0..255`, или `baryU` для `SkinAttached`), `uint8 randId` (`0..255`), `uint8 baryV`, `uint8 clumpRadius` (расстояние до `guide0` для мокрого слипания).
5. **Направляющая прядь (`HairGuideRestGpu`, 16 байт/точку × `k`):**
   - `vec3 restPosCm`, `float stiffness` (убывает от корня `1.0` к кончику `0.05..0.25`) + `restSegLen`.
   - Живое состояние на **инстанс NPC** (`HairGuideStateGpu`): 2 буфера `currPos` / `prevPos` (`vec4`: `xyz` + инверсная масса `invMass`, 32 байта/точку).

#### Расчёт памяти для эталонной головы героя (58 898 прядей, 747 000 точек, 64 guide strands)

| Буфер | `GRM1` (сейчас) | `GRM2` (общий ассет в VRAM) | На доп. инстанс NPC |
|---|---:|---:|---:|
| Точки / вершины | 54,0 МБ (2 вершины/точку) | **11,95 МБ** (16 Б × 747k) | 0 МБ |
| Индексы (IBO + indices8) | 24,0 МБ | **0,00 МБ** (vertex pulling) | 0 МБ |
| Метаданные прядей | — | **0,47 МБ** (8 Б × 58,9k) | 0 МБ |
| Guide strands (rest + state) | — | **0,02 МБ** (64 × 16 × 16 Б) | **0,03 МБ** (до **0,20 МБ** на 384 guides) |
| Skin-attach треугольники лица | — | 0 МБ | **0,02 МБ** (до 600 треуг. × 32 Б × 2 кадра) |
| Cap Mesh (LOD3, ~1000 треуг.) | нет | **~0,35 МБ** (меш + 512² карта) | 0 МБ |
| **Итого** | **78,0 МБ** | **~12,8 МБ (в 6,1× меньше)** | **0,05–0,22 МБ** |

---

### 4.2. Оптимизированный рендер: Vertex Pulling, 2D-LOD, Cap Mesh и антиалиасинг

1. **Vertex Pulling без IBO (Vulkan и Metal):**
   - Рисуется `draw(vertexCount = activeStrands * (effectiveK * 2), instanceCount = 1)` (или `drawIndirect` из `hair_cull.comp`, 1 indirect-команда на видимую группу причёски!).
   - Внутри `hair_strand.vert`:
     - `strandIdx = gl_VertexIndex / (effectiveK * 2)` (или через strip/quad индексы `6 * (effectiveK - 1)` на прядь);
     - `segIdx` отображается с шагом `stride ∈ {1, 2, 4}`, причём последний индекс всегда зажат на `k - 1` (кончик пряди никогда не обрезается!);
     - `side = ((localVert & 1u) != 0u) ? 1.0 : -1.0`.
   - Работает и на **Vulkan (RTX)**, и на **Metal (M1 Pro)** без mesh shaders и без 64-вершинных мешлет-обрезков (в `GRM1` 23 466 мешлетов перегружали `Visibility` и `VSM-visibility`).
2. **Погрупповой 2D-LOD (`HairManager::prepareFrame`):**
   - Для каждой группы `g` отдельно считается экранный размер волоса `pxWidth = (g.meanWidthCm * scale) / pixelAtHeadCm`:
     - **Доля прядей** `share_g = clamp(pxWidth / (targetPx * platformScale), minShare_g, 1.0)` (на Metal `platformScale` по умолчанию `1.6`–`2.0`, на RTX — `1.0`; настраивается через `OPENGOTHIC_GROOM_LOD`).
     - **Шаг сегментов** по проекционной длине пряди на экране `strandPxLen`:
       - `> 48 px` → `stride = 1` (16 точек);
       - `18..48 px` → `stride = 2` (8 точек — вдвое меньше треугольников);
       - `< 18 px` → `stride = 4` (4 точки — в 4× меньше треугольников).
     - **Раннее гашение тонких групп:**
       - `Stubble`: плавный fade `1,2 → 1,6 м`, дальше `0` прядей;
       - `Beard`: плавный fade `3,2 → 4,5 м`, дальше `0` прядей (остаётся лёгкая тень/текстура на коже);
       - `Hair*`: `0..8 м` пряди, `8..11 м` dithered cross-fade с `Cap Mesh`, `> 11 м` **только `Cap Mesh`** (`0` прядей).
3. **Тени (VSM / ShadowMap):**
   - Ближе `8 м`: `1/8` рисуемых прядей со `stride = max(stride, 2)` (максимум 8 точек на прядь в тени!) и расширением ширины `×8`.
   - Дальше `8 м` (и на Metal по умолчанию для не-героев): **тень бросает только `Cap Mesh`** — в десятки раз быстрее и без мерцания теней в толпе.
4. **Борьба с «косичкой» на 3 м и штрихами на 1,2 м:**
   - **LOD-фильтрация шероховатости в `hair_brdf.glsl`:**
     ```glsl
     float hairRoughnessLod(float baseR, float wider, float wetness) {
       float r = mix(baseR, 0.22, wetness);
       return clamp(r + 0.09 * log2(max(wider, 1.0)), 0.20, 0.72);
     }
     ```
     Когда прядь раздувается в 4–8 раз (`wider = 4..8`), блик мягко расширяется, убирая «соломенные штрихи» на 1,2–3 м.
   - **Кодирование `(lodRoughness, wetness)` в `outOrm.a` без расширения G-буфера:**
     - Сейчас для волос `outOrm.a = 1.0`. Так как `isGBufHair` взаимоисключён с `emissive` и `crown` (проверяем `if(isGBufHair(hint))` в `emissiveMeshGlow`), `outOrm.a ∈ [0.55..1.0]` несёт упакованный параметр `effectiveRoughness` (6 бит) + флаг/ступень мокроты, а `albedo` темнится от `wetness` уже на записи в `outDiffuse` (`wetHairAlbedo`). Все читатели `orm.a > 0.5` остаются полностью совместимыми.
   - **Устранение «косички» под TAA:**
     - В [`main.frag`](../../../OpenGothic/shader/materials/main.frag#L1121) привязать сдвиг фазы хешированной альфы к стабильному `strandId` + координате вдоль пряди (а не только к экранной решётке пикселей, которая интерферирует с регулярным шагом тонких параллельных лент на 3 м);
     - Обеспечить точный `outMotion` (по `prevPos`) и проверить вклад `specularAa` / `taa_resolve.frag` в отдельном тесте `hair-lod.bench`.

---

### 4.3. Привязка бороды, усов и линии волос к мимике (`Skin Attachment`)

Совместимо с `GltfHeadMesh` (`common/gltfmesh.h`) и новым стандартом лица (`FaceRig` с ARKit 52 + `correctives` + `wrinkle_zones` + `SpeechFace`):

1. **Офлайн (`groom_export.py --v2`):**
   - Для каждой пряди групп `Beard`, `Stubble`, `Brows` (и корней передней линии волос `Hairline`) ищется ближайший треугольник логической сетки `GltfHeadMesh::mesh` (часть `face`).
   - В `HairStrandMetaGpu` сохраняются `(triId, baryU, baryV)` и локальный оффсет от плоскости треугольника в его ортонормированном базисе покоя `TBN_rest` (позволяет не терять толщину кожи и идеально восстанавливать поворот щетинки/усов при растяжении губы).
   - Собирается компактный список уникальных задействованных треугольников `activeFaceTris` (обычно **300–600 треугольников** из всей головы).
2. **В кадре (CPU → GPU, < 0,015 мс):**
   - Сразу после `FaceRig::update` (когда логические позиции и нормали головы уже смешаны с учётом ARKit 52, `correctives`, `SpeechFace` и `Eyes`) для каждого треугольника из `activeFaceTris` вычисляется пара `(centroidCurr, quatCurr)` — сдвиг и поворот относительно `TBN_rest` — и заливается в маленький SSBO (`600 × 32 Б = 19 КБ`, только когда `FaceRig` реально сдвинулся!).
   - Предыдущий буфер хранится как `triPrev` → вершинный шейдер получает точный `prevPos` усов и бороды для TAA.
3. **Задел на Фазу GPU-морфов (шаг 9 плана голов):**
   - Когда смешивание форм `FaceRig` для многих NPC перейдёт в compute-шейдер на GPU, таблица `activeFaceTris` считается там же на GPU без единого изменения формата `GRM2` и шейдера волос.

---

### 4.4. GPU-физика Guide Strands (`shader/hair/hair_sim.comp`)

#### Почему GPU Compute XPBD/FTL, а не Jolt SoftBody / кости
- **0 нагрузки на CPU** и **0 костей** из палитры 255 костей скелета.
- Масштабируется одинаково на 1 хвост героя (32 направляющие) и на длинные распущенные волосы толпы NPC (128–384 направляющие).
- Проще и детерминированнее Jolt-цепочек: нет обратной синхронизации Jolt ↔ `MdlVisual` ↔ GPU, а `guideCurr`/`guidePrev` сразу лежат на GPU для рендера и motion vectors.

#### Математика солвера (`hair_sim.comp`)

- **Пространство симуляции:** локальное пространство кости `BoneRole::Head` (в сантиметрах OpenGothic).
  - **Почему локальное пространство:** при беге, прыжках и резких поворотах камеры/персонажа корни абсолютно не дрожат относительно черепа, а силу инерции мы контролируем явно двумя коэффициентами `inertiaLinear ∈ [0.4..0.7]` и `inertiaAngular ∈ [0.35..0.65]` с жёстким ограничением `maxAccelCmS2 = 1500` и `maxAngVelRadS = 10`.
  - При телепорте (`|Δpos| > 150 см`), резкой смене позы (`Δangle > 90°`), смене шлема или выходе из `Tier 2` в `Tier 0/1` выставляется флаг `RESET` → `curr = prev = rest` (нулевой шанс взрыва).
- **1 поток = 1 guide strand** (`layout(local_size_x = 64)`), все `k ≤ 16` точек в локальном массиве регистров (0 барьеров, одинаково быстро на Vulkan и Apple Metal):
  ```text
  dt = min(frameDt, 1/30 s) / substeps    // substeps: 4 (Tier 0), 2 (Tier 1)
  prevFramePos[j] = currPos[j]            // для TAA motion vectors

  for step in 0..substeps-1:
    for j in 1..k-1:
      1. Интегрирование (Verlet + демпфирование):
         vel = (p[j] - pPrev[j]) * (1.0 - damping(wetness))
         acc = gravityLocal(wetness) + windLocal(j, t) + inertiaLocal(j)
         pPrev[j] = p[j]
         p[j] += vel + acc * (dt * dt)

      2. Local Shape Constraint (XPBD — держит силуэт причёски):
         // цель строится в локальном базисе родительского сегмента (или от rest-позы у корня)
         wShape = stiffness(j) * mix(1.0, 0.75, wetness)
         p[j] = mix(p[j], targetRestPos[j], wShape)

      3. Distance Constraint (FTL — Follow-the-Leader, жёсткая длина):
         dir = p[j] - p[j-1]
         d = max(length(dir), 1e-4)
         corr = dir * (1.0 - restLen[j] / d)
         p[j] -= corr
         pPrev[j] -= corr * ftlVelocityDamp    // 0.35 — гасит лишнюю энергию FTL

      4. Коллизии с 6 аналитическими капсулами (в пространстве Head):
         for cap in 0..capsuleCount-1:
           projectPointOutsideCapsule(p[j], cap.a, cap.b, cap.radius)
  ```
- **6 аналитических капсул из `SkeletonProfile` / `BoneRole`:**
  1. `Head` (сфера черепа, всегда в начале локальной системы — не даёт волосам проваливаться в лицо/затылок).
  2. `Neck` (от `Neck` до `Head`).
  3. `Chest` / `UpperChest` (грудь и верх спины — держит длинные волосы и хвост от проникновения в спину).
  4. `LeftClavicle → LeftUpperArm` (левое плечо/ключица).
  5. `RightClavicle → RightUpperArm` (правое плечо/ключица).
  6. `Collar / Back` (опциональная капсула воротника/наплечников доспеха; радиусы капсул 3–5 автоматически увеличиваются на `armor.collar_pad_cm` / `armor.shoulder_pad_cm`).
- **Интерполяция рендер-прядей (в `hair_strand.vert`):**
  - Для точки `j` подвижной пряди:
    - `d0 = guideCurr[g0][j] - guideRest[g0][j]`, `d1 = guideCurr[g1][j] - guideRest[g1][j]`;
    - `delta = mix(d0, d1, w)`;
    - **Мокрое слипание (*wet clumping*):** при `wetness > 0` точка дополнительно сдвигается на `0..35 %` к оси основной направляющей `g0` (`clumpPull = wetness * 0.35 * tipWeight`), визуально собирая волосы в тяжёлые мокрые пряди — точно как в GTA 6;
    - Аналогично считается `prevDelta` по `guidePrev` → точный `prevPos` для `motionResidual()`.
- **Уровни физики (Tiered Simulation):**

| Tier | Условие | Субстепы | Капсулы | Частота | Ожидаемая цена на 1 NPC (RTX 3080) |
|---|---|---:|---:|---|---:|
| **Tier 0** | Герой или NPC `< 5 м` в кадре | 4 | 6 | каждый кадр | `~0,03–0,05 мс` |
| **Tier 1** | Видимый NPC `5–12 м` | 2 | 4 | каждый кадр (или 30 Гц с интерполяцией) | `~0,01–0,02 мс` |
| **Tier 2** | `> 12 м`, вне фрустума или в шлеме `hide_hair: all` | 0 | 0 | выключена | **`0,000 мс`** |

---

### 4.5. Формат конфигурации, шлемы и Modkit SDK v2.0

Единый декларативный блок `hair` (поддерживается и в `characters/characters.json` Gothic II, и в `data/npcs.json` Modkit SDK v2.0):

```json
"hair": {
  "groom": "hair/hero_ponytail.groom",
  "ramp": "hair/ramps/dark_brown.png",
  "cap": "hair/hero_ponytail_cap.glb",
  "physics": {
    "preset": "ponytail",
    "stiffness": 0.65,
    "damping": 0.08,
    "wind_scale": 1.0,
    "wet_clumping": 0.35
  }
}
```

Доспехи / головные уборы (в манифесте доспеха / `data/items.json`):
```json
"hair_rules": {
  "hide_hair": "all",
  "collar_pad_cm": 1.5,
  "shoulder_pad_cm": 2.5
}
```
- `hide_hair`: `"none"` (открытая голова), `"crown"` (шапка/капюшон — прячет группы `HairCrown`/`HairShort`, оставляет `Beard`/`Stubble` и при желании низ `HairDynamic`), `"all"` (закрытый шлем — отключает и рендер, и физику причёски, оставляя `0 мс`).

### Выключатели и отладка
- `OPENGOTHIC_HAIR_V2=0` — временный откат на прежний путь `GRM1` (на период миграции, до удаления `GRM1`).
- `OPENGOTHIC_HAIR_PHYSICS=0` — выключение GPU-физики (для парных замеров и клипов «статика | физика»).
- `OPENGOTHIC_GROOM_LOD=<px>` — целевая ширина слияния прядей на экране (по умолчанию `0.5` на Vulkan, `0.65` на Metal; `0` — отключить LOD).
- `OPENGOTHIC_HAIR_DEBUG=1|2|3|4`:
  - `1` — направление прядей цветом (как сейчас);
  - `2` — зоны (`Rigid` синий, `SkinAttached` зелёный, `Simulated` оранжевый + отрисовка самих guide strands);
  - `3` — карта 2D-LOD (цвет = `stride` сегментов и доля прядей / граница перехода в `Cap Mesh`);
  - `4` — 6 коллизионных капсул поверх скелета.

---

## 5. Поэтапный план внедрения (Фазы H0–H4)

Каждая фаза сдаётся отдельным PR, имеет жёсткие автотесты (включая Metal и Vulkan без файлов Готики) и парную визуальную приёмку по клипам.

### Фаза H0 — Формат `GRM2`, Vertex-Pulling SSBO, 2D-LOD и `Cap Mesh`
**Что делаем:**
- Формат `GRM2` (`groom_export.py --v2` + автогенерация `Cap Mesh` из прядей) и загрузчик в `platform` (`common/graphics/hair/*`) с сохранением чтения `GRM1`.
- Vertex-pulling SSBO (16 Б/точку, 0 IBO), погрупповой LOD (`stubble / beard / hair`), сегментный LOD (`stride 1 → 2 → 4`), dithered cross-fade в `Cap Mesh` на `8–11 м`, тени с `Cap Mesh` дальше `8 м`, `hairRoughnessLod(wider)` в `hair_brdf.glsl`.
- Перевод крепления в `MdlVisual` на `BoneRole::Head`.

**Приёмка и бюджет замеров:**
- CPU-контракт `gothic-groom-test` (разбор `GRM1`/`GRM2`, упаковка `fp16` с точностью `< 0,05 мм`, расчёт 2D-LOD и порогов групп).
- Живой GPU-контракт `gothic-hair-render-test` (Metal + Vulkan без файлов Готики: рендер `GRM2` на `0,4 / 1,5 / 4 / 12 м`, проверка перехода в `Cap Mesh`).
- Замер `scripts/perf.sh face face-far` (Ryzen RTX 3080 + Mac M1 Pro; **бюджет:** 3 варианта × 1 прогон — контроль `GRM1`, `GRM2` без `Cap`, `GRM2` полный, ≤ 10 мин очереди `gq`).
- Клип проезда `hair-lod.bench` (`0,4 → 12 м` и обратно): отсутствие резких скачков LOD, VRAM `≤ 14 МБ`, Mac `≤ 1,5 мс` у лица.

### Фаза H1 — Мимическая привязка бороды и усов (`Skin Attachment` к `FaceRig`)
**Что делаем:**
- Экспорт барицентриков `(triId, u, v)` и `TBN_rest` относительно логической сетки `GltfHeadMesh` в `groom_export.py --v2`.
- В `FaceRig` (`common/graphics/mesh/facerig.*`): обновление буфера `activeFaceTris` (curr + prev) сразу после ARKit 52 + `correctives` + `SpeechFace`.
- Применение `SkinAttached` в `hair_strand.vert` + честный `prevPos` для `motionResidual()`.

**Приёмка и бюджет замеров:**
- Unit-тесты в `gothic-facerig-test` (движение точки при раскрытии челюсти `jawOpen` + `correctives`, инвариант покоя `diff == 0`).
- Клип крупного плана речи `speech-face-clip.bench` (1 прогон, ≤ 5 мин): усы, борода и щетина синхронно идут за губами и подбородком без разрывов и артефактов TAA.

### Фаза H2 — GPU-физика Guide Strands (`hair_sim.comp`) + 6 капсул `BoneRole` + `WorldWind`
**Что делаем:**
- Генерация guide strands и весов `(g0, g1, w)` в `groom_export.py --v2` (32–64 для хвоста героя, 128–384 для длинных волос).
- Построение 6 коллизионных капсул в пространстве `BoneRole::Head` из `Skeleton::findRole` (работает и на `BIP01`, и на UE/MPFB/Mixamo/VRM).
- Compute-шейдер `shader/hair/hair_sim.comp` (XPBD + FTL + локальная заклампленная инерция + `WorldWind` + Tier 0/1/2 + сброс при телепорте + двойная буферизация `guideCurr/guidePrev`).
- Интерполяция подвижных рендер-прядей и точные `outMotion` в `hair_strand.vert`.

**Приёмка и бюджет замеров:**
- Автотест `gothic-hair-physics-test` (Metal + Vulkan): сохранение длин сегментов (`< 0,1 %`), отсутствие вылета при телепорте 10 м и `dt = 0,2 с`, отсутствие проникновения внутрь 6 капсул, `0 мс` на Tier 2.
- Клипы движения (2 прогона, ≤ 10 мин): бег/резкие развороты/прыжки/ветер со спины и сбоку на герое (хвост) + на тестовой длинной причёске NPC (в т.ч. в standalone `ashvale_demo`).
- Замер цены физики: `≤ 0,05 мс` GPU на героя (`Tier 0`), `0 мс` CPU.

### Фаза H3 — Намокание (`Wetness` + RT shelter) и доводка антиалиасинга («косичка» на 3 м)
**Что делаем:**
- Связка `npcHairWetness` с `Renderer::wetness`, RT/Jolt-укрытием над головой и погружением в воду (`wet_surface` остаётся 0 мс в сухой погоде).
- Мокрое затенение/блеск в `hair_brdf.glsl` (через `outOrm.a` и `wetHairAlbedo`) + *wet clumping* и утяжеление в `hair_sim.comp`.
- Разбор и устранение ряби «косичкой» на 3 м под TAA (фаза хеша по локальной координате пряди, настройка `hairRoughnessLod`, проверка reactive mask / `motionResidual()`).

**Приёмка и бюджет замеров:**
- Парные клипы (2 прогона, ≤ 8 мин): «сухо | ливень под открытым небом | под навесом (сухие волосы) | выход из воды» + проезд `0,4–5 м` без «косички».

### Фаза H4 — Общая библиотека причёсок (инстансинг толпы), шлемы и Modkit SDK v2.0
**Что делаем:**
- Разделение ассета `GRM2` (общий read-only SSBO в `Resources`) и инстанса NPC (`HairInstance`: свой буфер `guideState`, свой `ramp`/tint, своя матрица и `wetness`).
- Поддержка `hide_hair: none|crown|all` и отступов капсул `collar_pad_cm`/`shoulder_pad_cm` на доспехах и шлемах (`ARMOR_PAL_H`, `ARMOR_DJG_H` и др.).
- Секция `"hair"` в `data/npcs.json` (Modkit SDK v2.0) и интеграция в `character-tool`.

**Приёмка и бюджет замеров:**
- Стресс-тест толпы (25–30 NPC с причёсками на рынке, 2 прогона — RTX 3080 и Mac M1 Pro, ≤ 10 мин): суммарно `≤ 1,8 мс` GPU и `≤ 0,15 мс` CPU на RTX 3080, `60+ FPS` на Mac.
- Обязательные гейты слоёв и регрессии: `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` на Ryzen (чистый `strace`, `forbidden_paths: []`), `gothic-ashvale-demo-contract`, `scripts/check_ashvale_visual.py`, `SCENARIO=load_rewind`, `engine_layers.py`, `debt.py`, `large_files.py`.

---

## 6. Риски и принятые решения (2026-12-01)

1. **Профиль Metal по умолчанию (Mac M1 Pro) — принято 2026-12-01:** для удержания 60+ FPS на рынке с толпой на Metal используется более агрессивный `GROOM_LOD` (`0.8` против `0.5` на RTX) и тени от `Cap Mesh` для всех NPC, кроме героя/собеседника.
2. **Общий G-буфер против отдельного compute-растеризатора — принято 2026-12-01 (общий G-буфер + опциональный Ultra-бэкенд позже):**
   - На этапах H0–H4 остаёмся в общем G-буфере (vertex-pulling SSBO + hashed alpha + честные per-vertex motion vectors + `hairRoughnessLod(wider)` + стабильная локальная фаза хеша).
   - **Почему:** общий G-буфер бесплатно сохраняет интеграцию со всеми проходами OpenGothic (VSM, сотни омни-ламп, GI-пробы, RT-отражения, туман, диалоговый DoF), работает одинаково на Vulkan и Metal (без 64-битных атомиков и без 300–600 МБ экранных OIT-буферов) и экономит ~1–2 месяца разработки.
   - **Запасной путь без переделки:** формат `GRM2`, `Skin Attachment` и `hair_sim.comp` полностью ортогональны способу растеризации. Если после H3 на клипах проезда 0,4–5 м на RTX всё ещё останется заметный шум/рябь тонких краёв, отдельный compute-растеризатор (уровня Frostbite/idTech) можно добавить позже как PC/Vulkan Ultra-режим поверх тех же буферов `GRM2`.
3. **Эталонная длинная причёска для проверки физики (Фаза H2) — принято 2026-12-01:** добавляем одну эталонную длинную распущенную причёску NPC в `character-tool` / `ashvale_demo`, чтобы принимать Фазу H2 сразу на двух классах причёсок — коротком хвосте Безымянного и длинных локонах с коллизиями по плечам и спине.
4. **Коллизии битов с `feat/skin-wrinkle-maps`:** `#1948` вмержен в `origin/main` (`f82360cf5`); наша реализация `GRM2` не занимает новых битов `BK_*` и G-буфера, работает поверх существующего `GBufHairBit` и изолирована от `emissiveMeshGlow`/`Skin SSS`/`Wrinkle Maps`.

---

## 7. Журнал реализации

### Фаза H0 — реализована 2026-12-01 (macOS / Apple M1 Pro Metal проверена)

**Что реализовано:**
- **Формат и CPU-ядро (`platform`):** `OpenGothic/common/graphics/hair/{hairformat.h,hairformat.cpp,hairlod.h}` — бинарный формат `GRM2` (`16 Б/точку` в `fp16` относительно центра головы + `8 Б/прядь`, без VBO и IBO), прозрачный апгрейд `GRM1`, раздельные группы (`HairCrown`, `HairDynamic`, `HairShort`, `Beard`, `Stubble`, `Brows`), погрупповые пороги гашения, сегментный LOD (`stride 1|2|4` с сохранением кончика `k-1`), переключение на `Cap Mesh` (`8–11 м`), `HairLod::roughnessLod` и кодирование в `outOrm.a ∈ [0.55..0.99]`.
- **GPU-пайплайн vertex-pulling (`platform`):** `OpenGothic/shader/hair/{hair_common.glsl,hair_strand.vert,hair_strand.frag,hair_shadow.vert,hair_shadow.frag}`, `OpenGothic/common/graphics/hair/{hairasset.*,hairrenderer.*}` — разделяемый `HairAsset` в `Resources::hairAssetCache`, `HairRenderer` в `WorldView` (с автоматическим управлением `Cap Mesh`, ранним z-test после `visuals.drawGBuffer`, разреженными тенями `drawShadow`, честными per-vertex motion vectors `outMotion` и мокрым потемнением).
- **Свет и интеграция (`platform` + `rpg`):** `hairDecodeRoughness(orm.a)` в `common.glsl`, `hair_brdf.glsl`, `direct_light.frag`, `light.frag` (обратно-совместимо с `orm.a == 1.0 → 0.40`, изолировано от `emissiveMeshGlow`); подключение в `MdlVisual` через `BoneRole::Head` с выключателем `OPENGOTHIC_HAIR_V2=0`.
- **Офлайн-инструмент:** `character-tool/src/character_tool/head/hair/groom_export.py` получил флаги `--v2` (нативный экспорт `GRM2`) и `--cap <cap.glb>`.

**Проверки на macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **385/385** проверок пройдены (точность `fp16`/`oct16`, round-trip `GRM2`, апгрейд `GRM1`, бюджет `≤ 13 МБ` на 747k точек, полная матрица 2D-LOD и `orm.a`).
- `gothic-hair-render-test`: **21/21** проверок пройдены без базы Готики на реальном `WorldView` + `Renderer` (Metal, `skin sss = on`, `rain wetness = on`, `parallax = on`, `taau`):
  - `0.55 м`: `groups=3, strands=730, tris=18 962, cap=0, diff_vs_bg=38.63`;
  - `2.0 м`: `groups=2` (`Stubble` погашена), `strands=194, tris=1 452` (**−13× треугольников**);
  - `5.0 м`: `groups=1` (`Beard` погашена), `strands=71, tris=568` (**−33× треугольников**);
  - `12.0 м`: `groups=0, strands=0, tris=0, cap=1` (`Cap Mesh` активен);
  - `wetness=1.0` на `0.55 м`: `diff_vs_dry=14.09`;
  - склейка 5 кадров проверена визуально (вне git: `.bench-out/hair-h0-mac/hair_render_strip.png`).
- Слои и сборка: `engine-platform-link` (**25/25** `platform`), `engine-rpg-link` (**26/26** `platform`/`rpg`), `EngineLayerGuard` (**462 `platform` + 306 `rpg`**), `ZenKitGuard` (**561 TU**), `Gothic2Notr` — **0 ошибок/предупреждений**; `scripts/check.py run` (**36/36**), `engine_layers.py check` (0 новых нарушений), `debt.py check` (0 роста горячих файлов), `py_compile groom_export.py` — чисто.
- Живой e2e на Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**, кэш базы не изменился.

**Проверки на Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`, `tree HiZ history=1`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835** проверок), **1 488** путей под `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **385/385** проверок пройдены.
- `gothic-hair-render-test`: **21/21** проверок пройдены (`0.55 м`: `groups=3, strands=1 121, tris=29 756, cap=0, diff=38.42`; `2.0 м`: `groups=2, strands=296, tris=4 304` — **−6,9×**; `5.0 м`: `groups=1, strands=100, tris=800` — **−37,2×**; `12.0 м`: `0` трианг. + `Cap Mesh`; `wetness=1.0`: `diff_vs_dry=13.47`).
- `engine-platform-link`, `engine-rpg-link`: пройдены.

### Фаза H1 — Skin Attachment (борода/щетина/брови привязаны к `FaceRig`) — реализована 2026-12-01

**Что реализовано:**
- **Формат `GRM2` и модуль `HairSkin` (`platform`):** `OpenGothic/common/graphics/hair/{hairformat.*,hairskin.h,hairskin.cpp,hairlod.h}`:
  - секция активных треугольников `skinTris` (`HairSkinTri`: `v0, v1, v2` в логических вершинах `GltfHeadMesh::mesh.positions`, обратно-совместимая загрузка `GRM2` при `skinAttachCount == 0` и сохранение при `share < 1.0`);
  - привязка к ближайшему треугольнику кожи (`HairSkin::bindToHeadMesh` с 3D-сеткой 1 см, точным алгоритмом Эриксона `closestPointOnTriangle`, исключением частей глаз/зубов/языка/ресниц и компактификацией уникальных треугольников);
  - покадровая оценка `HairSkin::computeTriTransform` / `HairSkin::evaluate` в `HairSkinTriGpu` (`48 Б/треуг.`, `dA/dB/dC` + канонический кватернион поворота ортонормированного базиса `F1 · F0ᵀ` с `qw >= 0`, битово-точная идентичность в покое).
- **GPU-пайплайн и тени (`platform`):** `OpenGothic/shader/hair/{hair_common.glsl,hair_strand.vert,hair_shadow.vert}`, `OpenGothic/common/graphics/hair/{hairasset.*,hairrenderer.*}`:
  - динамический SSBO `skinSsbo[fId]` (binding 5) с 4-состоячной логикой `skinCurr`/`skinPrev` (0 Б загрузки в покое, 1× загрузка при удержании мимики, точный переход `prev -> curr` для TAA motion vectors и возврат к покою);
  - применение `hairApplySkinAttach` в `hair_strand.vert` (позиция, касательная, нормаль и `localPosPrev` для `outMotion`) и в `hair_shadow.vert` (синхронные тени бороды/усов);
  - выключатель `OPENGOTHIC_HAIR_SKIN_ATTACH=0` для A/B-проверки.
- **Интеграция с `FaceRig` и экспортёр:** `FaceRig::{logicalPositions,restPositions}` (`common/graphics/mesh/facerig.h`), автопривязка старых `GRM1` при загрузке в `Resources::loadCharacterHairAsset` / `HairAsset::load`, синхронизация в `MdlVisual::updateFace`, офлайн-запекание `--head <head.glb>` в `character-tool/src/character_tool/head/hair/groom_export.py`.

**Проверки на macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **423/423** проверок пройдены (включая `packBaryUV`, `closestPointOnTriangle`, 90°-поворот + перенос + вырожденный треугольник, исключение `left_eye`, `GRM2` round-trip с `skinTris` при `share=1.0` и `0.5`, `HairSkin::evaluate`).
- `gothic-hair-render-test`: **31/31** проверок пройдены на реальном `WorldView` + `Renderer` (Metal): при опускании челюсти на `−10 см` по `Y` (при неподвижной кости головы) `skinActive=1, skinTris=2`, центроид бороды сместился вниз на **+27,0 px** (`rowRest=119.97 -> rowJaw=147.00`, `diff=6.19`), после `clearSkinDeformation()` `skinActive=0` и возврат к покою (`rowClear=119.71`, `diff_vs_rest=2.10`); склейка 7 кадров проверена визуально (вне git: `.bench-out/hair-h1-mac/hair_render_strip.png`).
- `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard`, `ZenKitGuard`, `Gothic2Notr`, `engine_layers.py check` (0 нарушений), `debt.py check` (0 роста горячих файлов), Python self-test помощников `groom_export.py` — пройдены.
- Живой e2e на Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**, кэш базы не изменился.

**Проверки на Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`, `tree HiZ history=1`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 488** путей под `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **423/423** проверок пройдены.
- `gothic-hair-render-test`: **31/31** проверок пройдены (`skin_jaw`: `skinActive=1, skinTris=2, rowRest=117.71 -> rowJaw=146.76` (**+29,05 px**), `diff=4.97`; `skin_clear`: `skinActive=0, rowClear=118.14, diff_vs_rest=1.23`).
- `engine-platform-link`, `engine-rpg-link`: пройдены.

### Фаза H2 — GPU-физика Guide Strands (`hair_sim.comp`) + 6 капсул `BoneRole` + `WorldWind` — реализована 2026-12-02

**Что реализовано:**
- **Формат `GRM2` и модуль `HairPhysics` (`platform`):** `OpenGothic/common/graphics/hair/{hairformat.*,hairphysics.h,hairphysics.cpp,hairlod.h}`:
  - обратно-совместимая секция направляющих `HairGuideDesc` (`16 Б`) + `HairGuideRestPoint` (`16 Б`, `k <= 16`) в `GRM2` (`guideCount` + флаг `bit 1`);
  - `HairPhysics::generateGuides`: выбор направляющих методом farthest-point по корням, гладкое затухание жёсткости `(1 - t)^2.5`, привязка всех рендер-прядей к 2 ближайшим направляющим `(guide0, guide1, guideWeight, clumpRadius)`;
  - `HairPhysics::buildCapsules`: 6 аналитических капсул (`Head`, `Neck`, `Chest`, `L/R Shoulder`, `Collar`) в локальном пространстве `BoneRole::Head` через `SkeletonProfile::find` (работает на `BIP01`, UE/MPFB, Mixamo, VRM) с учётом `collarPadCm`/`shoulderPadCm`;
  - `HairPhysics::buildFrameParams`: локальная гравитация (`+35 %` на мокрых волосах), скорость ветра `WorldWind` (`SceneGlobals::worldWindVelocity()`), кламп линейной и угловой инерции (`1500 см/с²`, `10 рад/с`), `RESET` при старте, телепорте (`> 150 см` / `> 90°`), перемотке и пробуждении из Tier 2; тиринг Tier 0 (`< 6 м`, 4 шага) / Tier 1 (`6..15 м`, 2 шага) / Tier 2 (`> 15 м`, 0 диспатчей / 0 мс GPU); выключатель `OPENGOTHIC_HAIR_PHYSICS=0`.
- **GPU Compute-солвер и рендер (`platform`):** `OpenGothic/shader/hair/{hair_sim.comp,hair_common.glsl,hair_strand.vert,hair_shadow.vert}`, `OpenGothic/common/graphics/hair/{hairasset.*,hairrenderer.*}`, `worldview.*`, `renderer.cpp`, `mdlvisual.cpp`:
  - `hair_sim.comp`: 1 поток = 1 направляющая в регистрах (`k <= 16`, 0 shared memory, 0 барьеров), Verlet + относительное аэродинамическое сопротивление `k_drag · (v_air − v_hair)` с попрядной фазой порыва + XPBD локальное ограничение формы + FTL с точным восстановлением длины по касательной плоскости капсулы и вторым проходом на стыках капсул;
  - персистентный 3-слайсовый SSBO `guideStateSsbo` (`currPos`, `prevSubstepPos`, `prevFramePos`) на инстанс NPC + общий per-frame `simParamsSsbo[fId]`;
  - вызов `wview.simulateHair(cmd, fId)` в `Renderer::recordFrame` перед G-буфером и тенями; интерполяция дельт 2 направляющих, *wet clumping*, пересчёт касательной и точные `outMotion` в `hair_strand.vert` + синхронные тени в `hair_shadow.vert`;
  - офлайн-запекание направляющих `--guides <N> [--tip-stiffness <v>]` в `character-tool/src/character_tool/head/hair/groom_export.py`.

**Проверки на macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **684/684** проверок пройдены (включая `generateGuides`, round-trip `GRM2` с guides, 6 капсул `BIP01`, телепорт 10 м, `dt=0,2 с` кламп и Tier 0/1/2).
- `gothic-hair-physics-test`: **20/20** проверок пройдены на реальном `WorldView` + `Renderer` (Metal, эталонная длинная причёска 128×16 / 30 см + 6 капсул `BoneRole`):
  - кадр 0 `RESET`: `maxErrCm = 0.000`;
  - боковой ветер `8 м/с +Z`: `tipShiftZ = +6.36 см`, **`maxLenErrPct = 0.000048 %`** (`< 0.1 %`), `minCapClearCm = 0.000`, сдвиг центроида на экране **−9.5 px** (`159.44 -> 149.93`);
  - ветер `8 м/с +X` прямо в торс/плечи: `minCapClearCm = −0.00098 см` (`< 0.01 мм`, 0 видимых проникновений);
  - скачок `dt = 0.2 с` и телепорт `10 м`: стабильно, `teleport maxErrCm = 0.000`;
  - тиринг: `T0_inst=1`, `T1_inst=1`, `T2_inst=0, T2_guides=0` (0 диспатчей);
  - 4-кадровая полоса проверена визуально (вне git: `.bench-out/hair-h2-mac/hair_physics_strip.png`).
- `gothic-hair-render-test`: **31/31** пройдены без регрессий H0–H1; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard` (469 `platform` + 306 `rpg`), `ZenKitGuard` (564 TU), `Gothic2Notr`, Python self-test `groom_export.py --guides` — чисто.
- Живой e2e на Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**, кэш базы не изменился.

**Проверки на Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`, `tree HiZ history=1`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 488** путей под `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **684/684** проверок пройдены.
- `gothic-hair-physics-test`: **20/20** проверок пройдены (`reset=0`, `crosswind`: `tipShiftZ=+6.28 см`, `maxLenErrPct=0.000048 %`, `minCapClearCm=0.000`, `colCalm=159.24 -> colWind=150.24`; `torso_wind`: `minCapClearCm=−0.00141 см`; `teleport(10m)=0`; `T2_inst=0, T2_guides=0`).
- `gothic-hair-render-test`: **31/31** проверок пройдены без регрессий; `engine-platform-link`, `engine-rpg-link` — ок.


### Фаза H3 — Намокание (`Wetness` + укрытие + вода), мокрый блеск и антиалиасинг на 3 м — реализована 2026-12-02

**Что реализовано:**
- **Покадровое намокание волос NPC (`platform`):** `OpenGothic/common/graphics/hair/hairwetness.h`, `hairrenderer.{h,cpp}`, `worldview.{h,cpp}`, `renderer.cpp`, `mdlvisual.cpp`:
  - связка `Renderer::wet` (`Wetness::State`, включая `[INTERNAL] rainWetness`, `OPENGOTHIC_RAIN_WETNESS`, стендовые `rain`/`wet` и `worldRainIntensity()`) с каждым инстансом `HairRenderer`;
  - проверка укрытия над головой `HairRenderer::setShelter` (3 статических луча `DynamicWorld::rayStatic` вверх и со смещением 35 см для плавного перехода под карнизом, кэш `0,25 с` / `25 см`; в сухую погоду — **строго 0 лучей и 0,000 мс**);
  - погружение в воду из `MdlVisual::updateAnimation` (`isDive() -> 1.0` за `0,25 с`, `isSwim() -> 0.9` за `1,5 с`), высыхание быстрее на открытом солнце (`45 с`) чем в тени/под крышей (`75 с`); выключатель `OPENGOTHIC_HAIR_WETNESS=0`.
- **Мокрый Marschner/Karis и блеск под пасмурным небом/пробами:** `OpenGothic/shader/{common.glsl,lighting/hair_brdf.glsl,lighting/ambient_light.frag,lighting/rt/probe_ambient.frag}`:
  - `hairWetHint(roughness)` (строго `0` для всех сухих волос и карточек `orm.a == 1.0`, `1` при `roughness = 0.22`);
  - в `hair_brdf.glsl`: сглаживание наклона кутикулы (`×0,55`), усиление глянцевого блика `R` (`×1,35`) и затухание внутреннего `TRT` (`×0,60`) на мокрых волосах;
  - в `ambient_light.frag` и `probe_ambient.frag`: скользящий мокрый блик водяной плёнки (`F0 = 0,032`) от неба на улице и от тёплых GI-проб в помещении (под дождём и при выходе из воды волосы блестят даже при скрытом облаками солнце; на сухих волосах 0 доп. расчётов).
- **Устранение ряби «косичкой» на 3 м под TAA:** `OpenGothic/common/graphics/hair/hairlod.h`, `OpenGothic/shader/hair/{hair_common.glsl,hair_strand.vert,hair_strand.frag}`:
  - 2D-сдвиг решётки `interleavedGradientNoise(gl_FragCoord.xy + ignShift)` на каждую прядь (разрывает диагональное биение IGN с параллельными 1-px лентами) + золотой шаг `taaFrame % 64` только при `VF_TAA != 0`;
  - фильтр шероховатости по полному коэффициенту алиасинга `aliasRatio = max(wider, drawnW / hairW)` (работает и при `GROOM_LOD=0`, сохраняет чёткий блик у лица `aliasRatio <= 1.5` и плавно фильтрует `1,2–4 м`);
  - дистанционное сжатие разброса `strandId` (`hairStrandIdFilter` → `0.5` на `3 м`), убирающее межпиксельную «зебру» от `HairShiftVary`;
  - отладочные режимы `OPENGOTHIC_HAIR_DEBUG=2` (зоны Rigid/Skin/Sim) и `4` (карта намокания).

**Проверки на macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **721/721** проверок пройдены (включая `HairWetness` сухо/ливень/крыша/вода/солнце и `HairLod::{roughnessLod,strandIdFilter,wetHintFromRoughness}`).
- `gothic-hair-render-test`: **41/41** проверок пройдены на реальном `WorldView` + `Renderer` (Metal):
  - сухо: `shelterQ=0`, `wetInstances=0`, `w=0`;
  - ливень под небом: `w=1`, `shelterQ=1`, `diff_vs_dry=12.77`;
  - ливень под крышей: `w=0`, `diff_vs_dry=1.30`;
  - ныряние под крышей и выход: `submerged=1.0 -> afterExit=0.945`, `diff_vs_dry=12.70`;
  - стабильность TAA на `3.0 м`: **`frameDiff=0.242`** (из 255);
  - 9-кадровая склейка проверена визуально (вне git: `.bench-out/hair-h3-mac/hair_render_strip.png`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `ZenKitGuard` (566 TU), `Gothic2Notr`, `engine_layers.py check` (0 нарушений), `debt.py check` (0 роста долга) — чисто.
- Живой e2e на Mac (`SCENARIO=load_rewind scripts/e2e.sh`): **4/4 `done`**.

**Проверки на Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `reflections=rt`, `skin sss=on`, `rain wetness=on`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 489** путей под `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **721/721** проверок пройдены.
- `gothic-hair-render-test`: **41/41** проверок пройдены (`wet_rain_open`: `w=1, shelterQ=1, diff=12.63`; `wet_rain_roof`: `w=0, diff=1.15`; `wet_water`: `submerged=1 -> 0.945, diff=12.67`; `aa_3m`: **`frameDiff=0.148`**; `skin_jaw`: `+32.8 px`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link`, `engine-rpg-link` — ок.

### Фаза H3.5 — Проход визуального качества (плотность у лица, цилиндрический профиль, конус корня/кончика, Dual Scattering) — реализована 2026-12-02

После просмотра первых живых 1080p-кадров в Хоринисе на Metal TAAU выявлены 3 причины «редкого и жёсткого» вида волос на портретной дистанции (`0,4–1,2 м`):
1. Внутренняя высота TAAU на Mac (`959 px` вместо `1918 px`) вместе с порогом слияния `targetMergePx = 0.8` выбрасывала `76–87 %` прядей даже в `0,4–0,7 м` и раздувала оставшиеся в `4–7×` («макароны» и точки щетины).
2. Линейное самозатенение `hairShade(reach) = 0.22 + 0.78 * reach` красило промежутки между прядями в холодный серо-чёрный цвет вместо тёплого пигментного многократного рассеяния (как в Cycles).
3. Плоское прямоугольное покрытие ленты (`cover = 1.0` до самого края) и необрезанный корень давали жёсткую «щёточную» линию роста.

**Что реализовано:**
- **Портретный порог плотности 2D-LOD (`platform`):** `OpenGothic/common/graphics/hair/hairlod.h`:
  - базовый `targetMergePx` на Metal снижен с `0.8` до `0.65` (на Vulkan сохранён `0.5`);
  - вблизи лица (`distM < 1,8 м`) действует плавное ужесточение порога слияния (`nearBlend = clamp((distM - 0.5) / 1.3, 0, 1)`, `effMergePx = targetMergePx * (0.30 + 0.70 * nearBlend)`) и дополнительный множитель `×0,55` для лицевых волос (`Beard`/`Stubble`/`Brows`): на портрете (`0,4–0,6 м`) даже на Metal TAAU рисуются `85–100 %` прядей (`wider ≈ 1.0`), а дальше `2,0 м` полностью сохраняется прежнее сжатие толпы.
- **Цилиндрический профиль, сужение корня/кончика и мягкое вхождение в кожу:** `OpenGothic/shader/hair/{hair_strand.vert,hair_strand.frag}`:
  - `outAa`/`inAa` расширен до `vec4(effRandId, attachMode, side, tipWeight)`;
  - геометрическое сужение у корня (`0.68..1.0` на первых `9 %` длины, `0.85..1.0` для щетины) и кончика (`1.0..0.42` на последних `28 %`), плюс мягкое растворение покрытия на выходе из кожи (`rootAlpha: 0.38..1.0`, для щетины `0.78..1.0`) и кончике (`tipAlpha: 1.0..0.48`);
  - цилиндрический профиль сечения с сохранением массы (`hairW * 1.18` в вершинном шейдере + `cylProf = sqrt(max(1.0 - 0.80 * c2, 0.0))` во фрагментном), лёгкий микроцилиндрический наклон нормали по ширине ленты (`cylTilt = 0.26`, затухает к `3 м`) и плавное притемнение у самого скальпа (`mix(0.78, 1.0, smoothstep(0.0, 0.22, tipWeight))`).
- **Хроматический Dual Scattering:** `OpenGothic/shader/common.glsl`, `shader/lighting/{hair_brdf.glsl,direct_light.frag,light.frag,ambient_light.frag,rt/probe_ambient.frag}`:
  - `hairMultiScatterTint(linearAlbedo, reach)` заменяет серое линейное затенение тёплым пигментно-насыщенным многократным рассеянием в глубине причёски (энергетически безопасно от чёрных до седых волос);
  - 8-аргументный `hairBrdf(..., roughness, reach)` разделяет окклюзию внешнего блика кутикулы `R` (`mix(0.10, 1.0, reach²)`, убирает «белую перхоть» в щелях) и тёплое внутреннее `TT`/`TRT`/многократное заполнение; то же для неба и GI-проб в `ambient_light.frag` и `probe_ambient.frag`.
- **Детерминизм тестов при `volumetricClouds`:** `OpenGothic/tests/hair_render_test.cpp` фиксирует `OPENGOTHIC_VOLUMETRIC_CLOUDS=0` в `Fixture` и проверяет `wet_rain_roof` по `centerMeanDiff`, чтобы плывущие штормовые облака не смещали фон тестового патча.

**Проверки на macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **724/724** проверок пройдены (включая 3 новые проверки портретного порога плотности Metal против сжатия на `2,5 м`).
- `gothic-hair-render-test`: **42/42** проверок пройдены (`close 0.55m`: `2142/2200` прядей / `50 168` трис; `mid 2.0m`: `212` / `1 524` (−33×); `far 5.0m`: `71` / `568` (−88×); `cap 12.0m`: `0` трис + `cap=1`; `wet_rain_open diff=14.96`; `wet_rain_roof meanDiff_vs_open=12.69, meanDiff_vs_forced_dry=0.13`; `aa_3m frameDiff=0.200`; `skin_jaw`: `+27.9 px`, `skin_clear diff=1.68`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard` (480 `platform` + 306 `rpg`), `ZenKitGuard` (568 TU), `Gothic2Notr` — чисто.
- Живая пересъёмка в Хоринисе 1080p (`hero-head-3a-mark3`, `58 650` прядей / `11,8 МБ` VRAM, 10 кадров + клип 144 кадра, вне git: `.bench-out/hair-h35-khorinis/`, склейки «Было | Стало»: `compare-front-before-after.png`, `compare-back-before-after.png`): мягкая линия роста и виски, плотная щетина и усы без «точек», исчезли чёрные контуры между прядями на затылке, тёплое многократное рассеяние, чёткий мокрый блеск под дождём, 0 ряби на 3 м.

**Проверки на Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `reflections=rt`, `volumetricClouds=on`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 489** путей под `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **724/724** проверок пройдены.
- `gothic-hair-render-test`: **42/42** проверок пройдены (`close 0.55m`: `2200/2200` / `52 000` трис; `mid 2.0m`: `325` / `4 420`; `far 5.0m`: `100` / `800`; `cap 12.0m`: `0` + `cap=1`; `wet_rain_open diff=13.38`; `wet_rain_roof meanDiff_vs_open=12.86, meanDiff_vs_forced_dry=0.256`; `wet_water diff=13.32`; `aa_3m frameDiff=0.169`; `skin_jaw`: `+32.3 px`, `skin_clear diff=1.17`).
- `gothic-hair-physics-test`: **20/20** (`crosswind tipShiftZ=+6.28 см`, `maxLenErrPct=0.000048 %`, `minCapClearCm=0`, `torso_wind=-0.00141 см`, `teleport=0`, `T2=0`); `engine-platform-link`, `engine-rpg-link` — ок.

### Фаза H3.6 — Forward Log-Transmittance WBOIT, фиксация скальпа в физике и грум Варианта A — реализована 2026-12-02

После детального зума живых 1080p-кадров с новым грумом (утверждённый пользователем **Вариант A** — приподнятая классическая зачёсанная назад шевелюра с естественным низким хвостом) выявлены и устранены 3 коренных дефекта:
1. **Пиксельная россыпь («точки») на хвосте и силуэте:** G-буферная хешированная альфа (`discard`) при толщине волоска `0,078 мм` (`cover = 0,02..0,14` против `0,65 мм` пикселя TAAU) отбрасывала `86–98 %` фрагментов, а скачок глубины `0,45 м ↔ 5 м` на контуре сбрасывал историю TAAU каждый кадр.
2. **Проваливание макушки внутрь черепа под дождём:** точки скальпа имели жёсткость `0,86..0,96` (гравитация втягивала их на ~1,5 см внутрь черепа), а straight-chord `wetClump` стягивал мокрые корни по хорде сквозь выпуклый свод черепа; плюс центр сферы коллизии головы уезжал вниз из-за свисающего хвоста.
3. **Просвечивающаяся полоса лба в анфас:** корни сидели на `−1,2 мм` под черепом, хорда сегментов ныряла под кривизну лба, а при скользящем угле оптическая толщина первых миллиметров корней пропускала светлую кожу черепа.

**Что реализовано:**
- **Forward Log-Transmittance WBOIT (`platform`):** `OpenGothic/shader/hair/{hair_oit.frag,hair_oit_resolve.frag,hair_strand.vert,hair_common.glsl}`, `OpenGothic/shader/CMakeLists.txt`, `OpenGothic/common/graphics/{shaders.h,renderer.*,renderer_post.cpp,worldview.*,hair/hairrenderer.*}`:
  - двухпроходный forward-проход после тумана и до `drawEyeMeter` / `drawTranslucent` / `drawTaau`: накопление в `hairOit.accum` (`RGBA16F`) и оптическую толщину `hairOit.tau` (`RG16F`, `tau = -log(1 - alpha)`) с единым аддитивным `BlendMode::One, One` (работает идентично на Metal и Vulkan без правок Tempest и без `discard`), затем полноэкранный композит `hair_oit_resolve.frag` поверх `sceneLinear` с точным произведением `reveal = exp(-tau)`;
  - прямое физическое освещение волосков в `hair_oit.frag`: Marschner/Karis `hairBrdf` + хроматический Dual Scattering (`hairMultiScatterTint` с глубиной теней `0.22`) + солнечные тени (`hair_oit_vsm.frag` с `-DVIRTUAL_SHADOW` на Vulkan и каскадные `calcShadow` с `Resources::shadowSampler()` на Metal) + небо + сухой кератиновый (`F0 = 0,044`) и мокрый (`F0 = 0,032`) блеск + до 4 ближайших точечных ламп (`HairInstanceGpu::lightPosR/lightCol`) + оптическое уплотнение прикорневой зоны `tauScale` (`2.25 → 1.28`) и весовой приоритет передних прядей `exp(-relZ * 18)`;
  - выключатель `OPENGOTHIC_HAIR_OIT=0` для A/B-сравнения с G-буферным откатом (`hair_strand.frag`), где также добавлен тонкий сухой кератиновый блеск неба/GI (`ambient_light.frag`, `probe_ambient.frag`).
- **Фиксация скальпа и капсулы головы в физике (`platform`):**
  - `hair_sim.comp`: жёсткое закрепление точек скальпа (`stiff >= 0.99`) к `rest` во всех фазах Verlet / капсул / FTL;
  - `hair_strand.vert`: `wetClump` масштабируется подвижностью `mobile = clamp((1 - guideRest.w) * 2.5, 0, 1)`, поэтому мокрые корни на куполе черепа никогда не стягиваются внутрь;
  - `hairphysics.cpp`: центр капсулы черепа удерживается на своде (`std::max(headBboxCenter.y, pHead.y + 2.f)`) даже при длинном хвосте.
- **Офлайн-пресет Варианта A (`character-tool`):** `character-tool/src/character_tool/head/hair/{groom.py,groom_export.py}`:
  - `--style natural-classic` (приподнятый силуэт Варианта A, зазор лба `rad3[:, 0] = ri + 0.6 мм` + `RISE = 0.0055`, конусный 135-мм хвост с собранными кончиками и тонкой тёмной обвязкой, поинтовая жёсткость `stiff = 1.0` на скальпе и `0.80 → 0.08` в хвосте);
  - `--palette ash-brown`, `--max-wide` и экспорт поинтовой жёсткости `stiff` из `groom.npz` в направляющие `GRM2`.

**Проверки на macOS (Clang + Apple M1 Pro Metal):**
- `gothic-groom-test`: **724/724** проверок пройдены.
- `gothic-hair-render-test` (WBOIT ON): **42/42** проверок (`close 0.55m`: `2142/2200` / `50 168` трис; `wet_rain_open diff=9.06`; `wet_rain_roof meanDiff_vs_open=9.01, meanDiff_vs_forced_dry=0.209`; `wet_water diff=8.94`; `aa_3m frameDiff=0.181`; `skin_jaw +29.0 px, skin_clear diff=1.07`).
- `gothic-hair-render-test` (`OPENGOTHIC_HAIR_OIT=0`): **42/42** проверок (`aa_3m frameDiff=0.195`, `wet_rain_open diff=14.64`).
- `gothic-hair-physics-test`: **20/20**; `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**), `EngineLayerGuard` (480 `platform` + 306 `rpg`), `ZenKitGuard` (568 TU), `Gothic2Notr`, `scripts/check.py run` (12/12), `engine_layers.py check` (0 нарушений), `debt.py check` (0 роста долга) — чисто.
- Живая пересъёмка в Хоринисе 1080p (`hero-head-variant-a`, `75 530` прядей / `16,4 МБ` `GRM2`, вне git: `.bench-out/hair-wboit-v3/`, склейки `zoom-ponytail-before-after.jpg`, `zoom-forehead-before-after.jpg`, `compare-concept-vs-ingame.jpg`, клип `08-dry-orbit.mp4`): 0 пиксельных точек на хвосте, полностью закрытая линия лба в анфас, 0 проваливаний в череп под дождём.

**Проверки на Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, `meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `reflections=rt`, `skin sss=on`, `rain wetness=on`):**
- `scripts/island.sh`: **`passed: true`**, `island_program` (**835/835**), **1 488** путей под `strace`, `forbidden_paths: []`, `failures: []`.
- `gothic-groom-test`: **724/724** проверок пройдены.
- `gothic-hair-render-test` (WBOIT ON + VSM `hair_oit_vsm.frag`): **42/42** проверок (`close 0.55m`: `2200/2200` / `52 000` трис, `diff=28.87`; `wet_rain_open diff=8.95`; `wet_rain_roof meanDiff_vs_open=8.24, meanDiff_vs_forced_dry=0.316`; `wet_water diff=8.98`; `aa_3m frameDiff=0.150`; `skin_jaw +32.8 px, skin_clear diff=0.585`).
- `gothic-hair-render-test` (`OPENGOTHIC_HAIR_OIT=0`): **42/42** проверок (`aa_3m frameDiff=0.173`, `wet_rain_open diff=13.29`, `skin_jaw +32.4 px`).
- `gothic-hair-physics-test`: **20/20** (`crosswind tipShiftZ=+6.28 см`, `maxLenErrPct=0.000048 %`, `minCapClearCm=0`, `torso_wind=-0.00141 см`, `teleport=0`, `T2=0`); `engine-platform-link` (**25/25**), `engine-rpg-link` (**26/26**) — ок.

### 2026-12-05 — Седые/светлые волосы и точечные факелы в `hair_oit.frag`

При переносе Ксардаса (`NONE_100_XARDAS`, слоново-серебристые волосы и борода) на GRM2 обнаружились две физические неточности в шейдерах, невидимые на тёмных волосах героя:
- **`OpenGothic/shader/common.glsl` (`hairMultiScatterTint`):** глубина объёмного затенения `deep` была фиксирована в `0.22` независимо от яркости волос. Для светлых/седых волос без меланина внутреннее рассеяние значительно выше; теперь `deepBase = mix(0.22, 0.58, smoothstep(0.18, 0.72, luma))` (для тёмных волос героя `luma <= 0.18` значение побитово не меняется).
- **`OpenGothic/shader/hair/hair_oit.frag`:**
  - Локальные точечные факелы переведены с упрощённого `(1 - d/R)^2` на точную формулу `lighting/light.frag` (`(hairShell(noL) / max(factor, 0.005)) * (1 - factor^2)^2` с коленом `scene.lampNearKnee`), благодаря чему волосы и борода в помещениях с факелами (башня Ксардаса) ловят тот же тёплый свет, что и кожа лица.
  - Ослабление прямого солнца для лицевой растительности (`isFacial`) масштабируется по яркости волоса (`mix(0.50, 0.96, smoothstep(0.14, 0.55, fLuma))`): тёмная щетина героя сохраняет `0.50`, а седая борода Ксардаса на солнце совпадает по яркости и тону с сединой на голове.
- Проверки на macOS (Metal): `gothic-hair-render-test` **48/48**, `gothic-hair-physics-test` **20/20**, `gothic-groom-test` **733/733**; живая съёмка `xardas-verify-v4` в башне и на полуденном солнце Хориниса — принята (`reports/content/2026-12-xardas-head/README.md`).
