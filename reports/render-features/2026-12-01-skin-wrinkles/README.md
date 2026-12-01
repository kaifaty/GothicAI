# Динамические карты морщин кожи (Wrinkle Maps) в скин-шейдере

2026-12-01. Фаза R5, шаг 4 [плана RPG-движка](../../engine/2026-11-30-standalone-rpg-engine/README.md#7-принятые-решения-2026-11-30-уточнены-2026-12-01), завершение подхода 2 лицевой анимации (ARKit 52 + Combo Correctives + Dynamic Wrinkle Maps) поверх [Separable Skin SSS](../2026-12-01-skin-sss/README.md) и `FaceRig::wrinkleWeights()`.

---

## 1. Цель

Оживить микрорельеф кожи лица во время мимики (нахмуривание, удивление, прищур, улыбка) на уровне современных RPG без увеличения числа костей, вершин или проходов рендера:
- до **4 независимых анатомических зон морщин** на одного персонажа (`wrinkle_zones` в `*.face.json`, например лоб, межбровье, «гусиные лапки» у глаз, носогубные складки);
- интенсивность каждой зоны управляется весами `FaceRig::wrinkleWeights()` (`Tempest::Vec4`, `[0..1]⁴`) индивидуально для каждого NPC в кадре;
- при нейтральном лице (`wrinkles == 0`) результат побайтно совпадает с базовым PBR-материалом кожи;
- поры и базовый микрорельеф кожи не «замыливаются» при появлении морщин, а сами морщины проходят через уже работающее сглаживание бликов (`specularAaScreen`) и Separable SSS.

---

## 2. Эталон с числами и чужие решения

### Как делают в индустрии
- **Christopher Oat (SIGGRAPH 2007, «Animated Wrinkle Maps») и UE5 MetaHuman (`MF_WrinkleMap`):**
  - Вместо 4 отдельных карт нормалей (4× VRAM и 4 выборки) используются **2 обязательные текстуры** в развёртке лица:
    1. **RGBA-маска зон (`mask`)** — 4 пространственно непересекающиеся зоны лица в каналах `R` (лоб), `G` (межбровье), `B` (периорбитальная зона), `A` (носогубная зона). Линейный UNORM.
    2. **Карта нормалей морщин (`normal`)** — касательная карта складок в стандартном формате DXT5nm (`ag`).
    3. **Опциональная карта ORM/полостей морщин (`orm`)** — `R = AO` внутри складок, `G = roughness` сжатой кожи; без неё микровпадина оценивается по крутизне самой нормали морщины `|wn.xy| · w`.
  - Эффективный вес пикселя: `w = clamp(dot(mask, weights) * strength, 0.0, 1.0)`.
- **Смешивание нормалей (Barré-Brisebois & Hill 2012, «Blending in Detail»):**
  - **Ловушка 1 — линейный `mix(N0, Nw, w)`:** при `w → 1` стирает поры базовой карты нормалей, а на дельта-картах сплющивает склон.
  - **Ловушка 2 — наивное сложение XY (UDN):** на глубоких складках (`45–65°`, межбровье, лоб) теряет кривизну.
  - **Решение — Reoriented Normal Mapping (RNM):**
    - `detailN = normalize(vec3(wn.xy * w, mix(1.0, wn.z, w)))`
    - `t = baseN + vec3(0, 0, 1)`, `u = detailN * vec3(-1, -1, 1)`, `res = normalize(t * dot(t, u) - u * t.z)`.
    - Точное тождество `RNM(baseN, (0,0,1)) == baseN` при `w = 0` и `RNM((0,0,1), detailN) == detailN` при отсутствии базовой карты нормалей; поворачивает базовые поры вдоль склона динамической складки за 5 FMA.
- **Микрозатенение складок (cavity):**
  - В глубине динамической складки свет рассеивается слабее (эффект полости): при отсутствии `wrinkle.orm` крутизна `crease = clamp(length(wn.xy) * w, 0, 1)` деликатно понижает `outOrm.r *= 1 - cavity * crease` (по умолчанию `cavity = 0.15`, диапазон `[0..0.5]`) и `outDiffuse.rgb *= 1 - 0.5 * cavity * crease` (до `~7.5 %` строго внутри складки, `0 %` на гладкой коже). С `wrinkle.orm` используется реальный `wOrm.r` (AO) и `wOrm.g` (roughness).
- **Ловушка 3 — мерцание бликов на складках под TAA:**
  - Смешивание морщин должно выполняться **до** `specularAaScreen` в `main.frag`, чтобы Kaplanyan–Tokuyoshi автоматически гасил субпиксельный блеск складок при разговоре и движении головы.

---

## 3. Возможности и ограничения нашего движка

Аудит `OpenGothic/common/graphics/` и `OpenGothic/shader/materials/`:
1. **Слоты текстур (`DrawBuckets::fringeMaps` и `BucketGpu`, 144 байта):**
   - `DrawBuckets` уже хранит тройки `(tex, normal, orm)` в `fringeMaps` с единым bindless-индексом `BucketGpu::fringeTex` и не-bindless биндингами `L_FringeMain` / `L_FringeNormal` / `L_FringeOrm` (`fringeTexture(0|1|2, ...)`).
   - На материале кожи (`BK_SSS`) поля `fringeTex`, `fringeScale`, `fringeTop0`, `fringeTop1` свободны (кожа никогда не использует `BK_FRINGE` / `BK_GROUND` / `BK_VERGE` / `BK_TRACK`).
   - Выделяется один новый бит флагов ведра **`BK_WRINKLE = 0x20000000`** (бит 29; `sizeof(BucketGpu) == 144` и дескрипторные привязки не меняются).
   - Укладка: `fringeTex → {mask, normal, orm ? orm : fallback}`, `fringeScale = strength`, `fringeTop0 = cavity`, `fringeTop1 = orm ? 1.0 : 0.0`.
   - Текстуры `wrinkle.{mask,normal,orm}` включаются в `Resources::implTextureDemand`, чтобы стриминг мипов подгружал их вместе с картами лица.
2. **Поэкземплярные веса морщин (`FaceRig::wrinkleWeights()` → `main.frag`):**
   - `InstanceDesc` занимает ровно 64 байта (`pos[4][3]`, `fatness`, `animPtr`, `deformPtr`, `deformCount`).
   - **Ловушка в `visibility_pass.comp:307` и `main.vert:459,465`:** на `T_OBJ` старшие биты `animPtr` — `BoughJointTag` (бит 31, `0x80000000`) и `CanopyVertexNormal` (бит 30, `0x40000000`) — читаются без проверки типа материала.
   - **Решение — упаковка 4 × 7 бит в младшие 28 бит (`0..27`)**:
     - квантование `0..127` (шаг `1/127 ≈ 0.0079`, макс. ошибка `< 0.4 %`), старшие 4 бита (`28..31`) **всегда 0** — коллизия с `BoughJointTag` и `CanopyVertexNormal` исключена математически, `visibility_pass.comp` не затрагивается;
     - для `T_OBJ` (`GltfHeadMesh` + `FaceRig`) слово хранится в `InstanceDesc::animPtr`; для `T_SKINING` (будущие цельные скиннинговые персонажи) — в неиспользуемом `InstanceDesc::deformPtr` (при `deformCount == 0`);
     - обновление стоит **4 байта** в `instanceMem` только в те кадры, когда упакованные веса реально изменились;
     - в `main.vert` (и `meshShader`) при `defined(GBUFFER_MOTION) && defined(MATERIAL_MAPS) && !defined(TREE_BOUGH_CARDS)` (`MAT_WRINKLE`) передаётся один `layout(location = 6) flat uint wrinkleOut → wrinkleIn` в `main.frag` (локация 6 свободна во всех G-buffer вариантах объектов, до `boughFadeIn` на локации 7).
3. **Выключатель:** `OPENGOTHIC_WRINKLE_MAPS=0` (по умолчанию включено; программный сеттер `SkinWrinkle::setEnabled` для тестов). При `0` флаг `BK_WRINKLE` не ставится и `setWrinkles` не пишет в инстанс.

---

## 4. Формат в `materials.json`

```json
"HERO_HEAD_SKIN": {
  "albedo": "hero/skin_albedo.dds",
  "normal": "hero/skin_normal.dds",
  "orm": "hero/skin_orm.dds",
  "skin": true,
  "wrinkle": {
    "mask": "hero/skin_wrinkle_mask.dds",
    "normal": "hero/skin_wrinkle_normal.dds",
    "orm": "hero/skin_wrinkle_orm.dds",
    "strength": 1.0,
    "cavity": 0.15
  }
}
```

Строгий разбор (как у `fringe` / `eye` / `skin`):
- `mask` и `normal` — обязательные относительные пути `.dds` без `..`;
- `orm` — опциональный путь `.dds`;
- `strength` ∈ `(0, 2]` (по умолчанию `1.0`), `cavity` ∈ `[0, 0.5]` (по умолчанию `0.15`);
- запрещены конфликты с `hair`, `strand`, `eye`, `projection`, `grass`, `verge`, `track` и явным `"skin": false`; при отсутствии поля `"skin"` материал с `"wrinkle"` автоматически помечается как кожа (`skin = true`).

---

## 5. Критерии приёмки

1. **CPU-тесты (`gothic-facerig-test`):** упаковка/распаковка 4×7 бит (`(bits & 0xF0000000u) == 0`, точные `0` и `1`, clamp, точность `< 0.005`), математика `blendNormalRnm` (тождество при `w=0`, чистая дельта при отсутствии базовой нормали, единичная длина, монотонность, cavity), строгий парсер `"wrinkle"` в `materials.json` (валидные записи и отказы).
2. **Живой GPU-контракт без файлов Готики (`gothic-skin-wrinkle-test`, Metal на Mac + Vulkan на Ryzen):** рендер освещённого квадрата кожи с синтетическими DDS `mask` + `normal` + `orm` через настоящий `WorldView` + `Renderer`:
   - `wrinkles = (0,0,0,0)` совпадает с `OPENGOTHIC_WRINKLE_MAPS=0` (нулевой сдвиг в покое);
   - `wrinkles = (1,0,0,0)` меняет освещение **только** в зоне `R` маски, зоны `G/B/A` неизменны;
   - `wrinkles = (0,1,0,0)` меняет освещение **только** в зоне `G` маски, зона `R` неизменна;
   - визуальная проверка сравнительной склейки кадров (neutral vs zone0 vs zone1 vs off).
3. **Регрессия и слои:** `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` на Ryzen (слой `platform` затронут!), `check_ashvale_visual.py` (9/9), e2e `SCENARIO=load_rewind`, `engine_layers.py`, `debt.py`, `large_files.py`, зелёный CI.

---

## 6. Итоги реализации и проверок (2026-12-01)

- **macOS (Clang + Apple M1 Pro Metal, vertex shader path `meshlets = 0`):**
  - `engine-platform-link` (25/25), `engine-rpg-link` (26/26), `Gothic2Notr` — 0 предупреждений/ошибок.
  - `gothic-facerig-test`: **1 793** проверки пройдены (включая 4×7-бит упаковку, инвариант `(bits & 0xF0000000u) == 0`, RNM, cavity и строгий разбор `materials.json`).
  - `gothic-taa-test`: **12 761** проверка пройдена (совместимость с `SkinSss` подтверждена).
  - `gothic-gltf-skin-test` и `gothic-platform-draw-test` (22 проверки) — пройдены.
  - `gothic-skin-wrinkle-test`: **50/50** проверок пройдены (`zone0(R) Δluma = 115,5`, `zone1(G) Δluma = 117,0`, `zone3(A) Δluma = 116,7`; все неактивные зоны `≤ 0,11`; `OPENGOTHIC_WRINKLE_MAPS=0` — `≤ 0,04`; визуально проверена склейка 5 кадров `.bench-out/skin-wrinkle-mac/skin_wrinkle_strip.png`).
  - `scripts/check_ashvale_visual.py`: **9/9** кадров 2560×1440 `ALL PASSED`.
  - Живой e2e Gothic II `SCENARIO=load_rewind scripts/e2e.sh`: **4/4 `done`**, кэш базы не изменился.
- **Ryzen (Linux GCC 15 + NVIDIA GeForce RTX 3080 Vulkan, mesh shader path `meshlets = 1`, `ray query = 1`, `gi = 1`, `vsm = 1`, `skin sss = on`):**
  - `scripts/island.sh`: **`passed: true`, 835 проверок, 1 488 путей под `strace`, `forbidden_paths: []`**.
  - `engine-platform-link`, `engine-rpg-link`, `gothic-facerig-test`, `gothic-taa-test`, `gothic-platform-draw-test` (22) — все пройдены.
  - `gothic-skin-wrinkle-test`: **50/50** проверок пройдены (`zone0(R) Δluma = 122,3`, `zone1(G) Δluma = 118,8`, `zone3(A) Δluma = 111,2`; неактивные зоны `≤ 0,10`; `OPENGOTHIC_WRINKLE_MAPS=0` — **точный `diff = 0`** по всем 4 квадрантам).
- **Python и гарды:** `scripts/check.py run` (30/30 passed), `engine_layers.py check` (0 новых нарушений), `large_files.py check` (0 нарушений), `debt.py check` (0 роста).
