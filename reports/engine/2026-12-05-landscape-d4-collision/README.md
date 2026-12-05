# Д4: Коллизия ландшафта из своего меша (сначала того же, затем грубого)

Заметка исследования перед реализацией шага Д4 ([`docs/landscape-plan.md`](../../../docs/landscape-plan.md#дорожка-движок)).

## Цель и ориентир

- Цель шага Д4: отвязать статическую коллизию ландшафта Jolt (`DynamicWorld` / `StaticCollision`) от полного L0-меша отрисовки:
  1. **Сначала того же меша:** поддержать отдельный меш коллизии (`collision.wcol` рядом с `chunks.wci`/`cloth.wcl` и роль `"collision"` в `world.json` / `chunks/*_collision.glb`), убедившись в побитовом совпадении лучей, нормалей, материалов, секторов, `CharacterVirtual`, высот путей и навигации.
  2. **Затем грубого меша:** упрощать статическую коллизию офлайн с допуском геометрической ошибки **≤ 5 см на проходимом**, сохраняя границы материалов/секторов, воду, кромки и без трещин на 64 м стыках.
- Критерий приёмки (`docs/landscape-plan.md#L69`):
  - лучи (сетка по острову + 1 м швы на границах 64 м с шагом −1/0/+1 мм), `CharacterVirtual`, высоты путей и расстановка предметов на стенде совпадают;
  - холодная и тёплая сборка/загрузка `physics_static` и размер `.collision`-кэша на плотности **×16 (`g16`)** сопоставимы с **×1**;
  - базовый формат `BaseFormat.cmake` не меняется (существующие базы валидны без переимпорта);
  - выключатель `OPENGOTHIC_COLLISION_MESH=0` возвращает прежний путь по `draw` L0 без смешивания кэша.

## Как решается в отрасли и ловушки

- **UE5 / Frostbite / Bluepoint (Demon's Souls, Shadow of the Colossus):** визуальный меш (десятки млн треугольников / Nanite) отделён от физического меша коллизии. Упрощение коллизии всегда идёт с жёсткой геометрической ошибкой (порядка 2–5 см на проходимом), привязкой границ материалов/секторов и защитой складок/кромок.
- **Ловушка 1 — T-junction и трещины на границах чанков и материалов:** если упрощать материалы или куски порознь без синхронного сжатия швов, на 64 м границах возникают микрощели, которые ловят лучи −1/0/+1 мм и зацепляют `CharacterVirtual`. В `meshoptimizer` вершины на шве (`Kind_Seam`: одинаковая позиция `(x, y, z)`, разные `physicsKey`) схлопываются синхронно с обеих сторон ребра без T-junction.
- **Ловушка 2 — визуальные материалы vs физические группы:** `PackedMesh::packPhysics` (`OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp:989`) объединяет все материалы без `:` в имени по `MaterialGroup` (6 групп: `EARTH`, `STONE`, `WOOD`, `WATER`, `METAL`, `SNOW`) и сохраняет отдельно только именованные сектора (`S:...`, `P:...`). Упрощение по `physicsKey = (group, hasColon ? name : "")` снимает искусственные барьеры между ~350 визуальными текстурами земли при 100 % сохранении звуков шагов, воды и секторов.
- **Ловушка 3 — кэш `.collision` и `wayheights`:** переключение `OPENGOTHIC_COLLISION_MESH=0/1` или обновление `collision.wcol` должно менять ключ кэша, но не должно менять ключи старых баз ×1 без `collision.wcol`.
- **Ловушка 4 — существующие синтетические фикстуры:** `worldbase_contract.cpp:423` и `wcb_contract.cpp:268` указывают несуществующие `*_collision.glb` в `world.json`, чтобы проверить, что загрузчик не падает. Если `role: "collision"` файла на диске нет, загрузка должна тихо/с одной строкой лога откатываться на `draw`-меш.

## Аудит нашего движка

- `OpenGothic/common/worldchunkmanifest.{h,cpp}` уже парсит и валидирует `{"file": ..., "role": "collision"}` (`ChunkMeshRole::Collision`), но ни один читатель его ещё не открывает.
- `OpenGothic/common/physics/worldcollisionmesh.{h,cpp}` строит вход для `DynamicWorld` из `.wcb` L0-кусков + `cloth.wcl`. На `g16` (7,58 млн треугольников) это приводит к чтению ~450 мс, сборке Jolt > 2–3 с и файлу кэша `.collision` ~236 МиБ (тёплое чтение ~350 мс).
- В `OpenGothic/lib/meshoptimizer` уже подключён `meshopt_simplifyWithAttributes` с `meshopt_SimplifyErrorAbsolute` (абсолютная ошибка в сантиметрах мира), `meshopt_SimplifyPreserveFolds`, `vertex_lock` и `Kind_Seam`.
- `OpenGothic/cmake/BaseRuntime.cmake` и `WorldCloth.cmake` лежат вне `BaseFormat.cmake`, поэтому новые модули коллизии не меняют отпечаток готовой базы.

## Архитектура Д4

1. **Манифест (`worldchunkmanifest.{h,cpp}`, `world_manifest.py`):**
   - `ChunkCell::collisionFile()` возвращает путь `role: "collision"` или `nullptr`.
2. **Бинарный пакет коллизии `collision.wcol` (`common/physics/worldcollisionbundle.{h,cpp}`):**
   - Магия `"GWCO"` v1, little-endian, заголовок 144 Б + каталог секций в стиле `chunks.wci`/`cloth.wcl`.
   - Привязан к `worldSize/worldCrc32`, `indexSha256` (`chunks.wci`), `WorldCloth::rulesSha256()` и `WorldCloth::Algorithm`, хранит `flags` (`Coarse`/`SameAsDraw`/`FromCollisionGlb`), `targetErrorCm`, `maxErrorCm`.
   - Секции: `positions` (12 Б), `triangles` (16 Б: `v[3], material`), `materials` (16 Б: `group, disable_collision, name`), `strings`, `cells` (опциональные метаданные по кускам).
3. **Офлайн-построитель и упрощение (`common/physics/worldcollisionbuild.{h,cpp}`):**
   - `buildWorldCollisionMesh(postClothMesh, opts)`:
     - режим `simplify=false` («сначала того же»): сохраняет точную пост-тканевую геометрию для побитовой сверки;
     - режим `simplify=true` («затем грубого»): фильтрует `disable_collision`, объединяет твёрдый ландшафт и воду в единый домен по `physicsKey = (group, hasColon ? name : "")`, канонизирует позиции, строит `(canonicalPos, physicsMat)` wedge-вершины и выполняет **3-проходное параллельное локальное упрощение** (Pass 0: `1×1` куски 64 м с бюджетом 50 % `targetErrorCm`, Pass 1: `2×2` тайлы 128 м со сдвигом `(0, 0)` и бюджетом 25 %, Pass 2: `2×2` тайлы 128 м со сдвигом `(1, 1)` и бюджетом 25 %, сумма ≤ 100 % `targetErrorCm`). Локальный масштаб `≤ 128 м` устраняет квадратичный шум `float32` внутри `meshoptimizer` (который на 1,4 км мире отбрасывал половину копланарных схлопываний и тормозил сжатие на ×2,3), заморозка внешних границ активного тайла гарантирует отсутствие трещин и T-junction, а фильтр вырожденных/суб-0,1 мм щелей защищает квантование `JPH::MeshShape`.
   - `readRoleCollisionMeshes(...)` и `writeCollisionGlb(...)`: поддержка явных `chunks/*_collision.glb` (в базе или контент-оверрайде) с откатом отсутствующих кусков на `draw`.
4. **Рантайм и кэш (`worldcollisionmesh.{h,cpp}`, `staticcollision.cpp`, `resources_base.cpp`):**
   - Приоритет при `OPENGOTHIC_COLLISION_MESH != 0`: валидный `collision.wcol` → существующие `role: "collision"` GLB → прежний путь `chunks` (`.wcb`) → `landscape`.
   - `OPENGOTHIC_COLLISION_MESH=0` выставляет бит 3 в `CollisionCache::Key::collisionFlags`; наличие `collision.wcol` в базе домешивается в `Resources::wayHeightInputs`. Для старых баз ×1 ключи кэша не меняются.
5. **Инструменты (`scripts/convert/worldcook.cpp`, `stressbase.cpp`):**
   - `content-convert build-collision <world dir> [--content <dir>] [--out <dir>] [--same | --error-cm <cm>]`.
   - `content-convert stress-base --subdivide N` при `N > 0` автоматически строит грубый `collision.wcol` (выключатель `--no-collision-mesh`).
   - `verify-cooked-world` и `time-world` проверяют и измеряют `collision.wcol`, если он есть.

## Результаты замеров и приёмки на Ryzen (`NEWWORLD`, `origin/main` `9bd21918d`)

### Производительность `physics_static` и размер кэша (×1 против `g16` 7,56 млн треугольников)

| Показатель | ×1 (`473k` draw) | `g16` draw (`7,56M`, без Д4) | `g16` Д4 Half A (`--same`) | `g16` Д4 Half B (грубый ≤ 5 см) | Выигрыш к `g16` draw |
|---|---:|---:|---:|---:|---:|
| Треугольники входа коллизии | 473 502 | 7 556 000 | 7 556 000 | **402 300** | **×18,8 меньше** |
| Вершины входа коллизии | 238 084 | 3 505 786 | 3 505 786 | **216 768** | **×16,2 меньше** |
| `collision.wcol` (размер / варка) | — | — | 155,5 МиБ / 1,30 с | **8,67 МиБ / 3,23 с** | — |
| Чтение входа (`input_ms`) | 0–15 мс | 470,8 мс | 168,5 мс | **9,6 мс** | **×49,0 быстрее** |
| Холодная сборка Jolt (`build_ms`) | **722,3 мс** | 4 465,5 мс | 4 255,3 мс | **773,0 мс** | **×5,78 (как ×1)** |
| Холодная стадия `physics_static` | **742,0 мс** | 5 233,4 мс | 4 753,2 мс | **867,5 мс** | **×6,03 (как ×1)** |
| Запись `.collision`-кэша (`write_ms`) | 17,4 мс | 284,5 мс | 303,8 мс | **80,8 мс** | **×3,52 быстрее** |
| Тёплое чтение кэша (`read_ms`) | **40,8 мс** | 249,2 мс | 180,2 мс | **49,0 мс** | **×5,09 (как ×1)** |
| Размер файла `.collision`-кэша | ~32 МиБ | 224,87 МиБ | 224,87 МиБ | **40,31 МиБ** | **×5,58 меньше** |

### Точность и проходимость на `g16` (`gothic-wayheights-contract --d4-parity`, 403 084 луча + 1 080 кадров CV)

| Режим `collision.wcol` | `hitMismatch` | `secMismatch` | `matMismatch` | Ошибка лучей (p50 / p99 / p999) | `CharacterVirtual` (6 маршрутов, 1 080 кадров) |
|---|---:|---:|---:|---|---|
| **Half A (`--same`)** | **0 / 281 659** | **0** | **0** | **0,0000 / 0,0000 / 0,0000 см** (`max 0,0000`) | **max 0,0000 см, `groundDiff=0`** |
| **Half B (грубый ≤ 5 см)** | **0 / 281 659** | **0** | **3** (0,001 %) | **0,0015 / 0,78 / 3,86 см** (`>5 см`: 121 наклонных лучей по кромкам обрывов = 0,043 %) | **max 3,28 см (≤ 5 см), `groundDiff=0`** |

### Контракты, паритет и инварианты

- **Синтетический Д4-контракт (`gothic-worldcollision-chunks-contract --d4`):** Half A (`2050 -> 2050`, `0.00 cm`, побитовые лучи и навигация), Half B (`2050 -> 20` треугольников, `err <= 5.00 cm`, `ray max dy = 2.07 cm` на 301 луче, 0 трещин на 64 м швах), выключатель `OPENGOTHIC_COLLISION_MESH=0`, откат повреждённого `collision.wcol`, частичный `role: "collision"` GLB + `draw`-откат — **PASSED**.
- **Высоты путей (`gothic-wayheights-contract` на `g16` с грубым `collision.wcol`):** 5 249 / 5 249 высот побитно совпадают между промахом и кэшем (`warm 3.98 ms`) — **PASSED**.
- **Контракты и замер `content-convert`:** `gothic-physics-contract`, `content-convert verify-cooked-world` и `time-world` на `g16` (`collision.wcol` чтение: медиана **2,8 мс**, `PackedMesh PK_Physic`: **627,9 → 34,5 мс**, ×18,2 быстрее) — **PASSED**.
- **24-часовой `npc-day-parity` на `dev-ubuntu`:** побитовое совпадение `npc-day.csv` и `npc-day-events.csv` с эталоном `main` — **PASSED**.
- **Гарды репозитория:** `BaseFormat.cmake` не изменён, `scripts/engine_layers.py` (0 новых нарушений), `scripts/debt.py check --base origin/main` (0 роста долга), `scripts/check.py run` (30/30 Python-тестов) — **PASSED**.
