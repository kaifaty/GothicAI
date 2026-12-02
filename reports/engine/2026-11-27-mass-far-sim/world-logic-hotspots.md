# Оптимизация горячих точек `world_logic_ns` (`tryFarIdle`, `bounds`, `AiState`, `refreshNpcCells`, `tickPlacedItems`, `perception`)

Дата: 2026-12-02  
База: `origin/main` (`0b25e19c9`, после PR #1964)  
Ветка: `perf/world-logic-hotspots`

## 1. Цель и эталон (с числами)

После PR #1964 24-часовой прогон `npc-day-parity` на `dev-ubuntu` ускорился до **232.68 с** (средний кадр `1.30 ms`), при этом физический/анимационный хвост уже сокращён и главным потребителем CPU в `World::tick` стал `world_logic_ns` (`WorldObjects::tick`).

Базовые замеры `origin/main` (`0b25e19c9`, Mac headless lockstep, `FrameProfile`):
- `day30` (3726 кадров): total med `1.65 ms`, `world_logic_ns` `3611.65 ms` (med `816.0 us`: `npc_simplified_tick_ns` `384.5 us`, `npc_full_tick_ns` `267.4 us`, `npc_perception_ns` `140.22 ms`, из них кадр 0 — `138.56 ms`).
- `city` (241 кадр): total med `3.67–4.12 ms`, `world_logic_ns` med `1.74–1.99 ms`, `npc_perception_ns` `152.49 ms` (кадр 0 — `148.03 ms`, периодические пики `461–581 us`).
- `tower` (241 кадр): total med `2.47–2.77 ms`, `world_logic_ns` med `1.32–1.44 ms`, `npc_perception_ns` `159.02 ms` (кадр 0 — `158.68 ms`).
- `city_scale` (241 кадр, 2553 NPC): total med `12.07–12.49 ms`, `world_logic_ns` med `7.64 ms` (`npc_simplified_tick_ns` `5.12 ms`, `npc_full_tick_ns` `1.49 ms`, `npc_perception_ns` `173.09 ms`, кадр 0 — `166.54 ms`, периодические пики `705–829 us`).

База 24h `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261202-000350`):
- `wall_s = 232.68 s`, `full = 42.10 s`, `simp = 39.86 s`, `other = 150.72 s` (`other/(f+s) = 1.8387`).
- Эталонные CSV: `npc-day.csv` (304 317 строк), `npc-day-events.csv` (12 264 события).

## 2. Профилирование `WorldObjects::tick` (`sample` на Mac)

По 4-секундным профилям `sample` (`day30`: 462 сэмпла в `WorldObjects::tick`; `city_scale`: 1029 сэмплов в `WorldObjects::tick`) выделены 6 точных (без изменения семантики) горячих точек:

1. **Повторный расчёт `MeshObjects::Mesh::bounds()` и `MdlVisual::bounds()`** — `day30`: ~38 сэмплов (`tryFarIdle`, `AnimationLod::View::visible`, `updateNpcCell`), `city_scale`: ~37 сэмплов (`tryFarIdle`, `updateNpcCell`, `societyWalkOutsideInterest`).
   - `VisualObjects::Item::bounds()` возвращает статический `staticMesh->bbox` / `animMesh->bbox`, который не меняется за время жизни `Mesh`. Тем не менее `Mesh::bounds()` каждый раз обходит все подмеши и вызывает `Bounds::assign` с `std::sqrt`, а `MdlVisual::bounds()` ещё раз объединяет `view` и `head.view` с `std::sqrt`.
2. **Преждевременная и двойная проверка видимости в `WorldObjects::tryFarIdle()`** — `day30`: 86/462 сэмплов (`18.6%` от `WorldObjects::tick`, из них 42 в `bounds()` + `view->visible()`), `city_scale`: 38 сэмплов.
   - `tryFarIdle` считает `npc.bounds()`, проверяет `visCache` и вызывает `farIdle->view->visible(npc)` до проверки готовности NPC ко сну (~270 вызовов/кадр при ~1.4 засыпаниях/кадр), а затем `tryFarMonsterSleep` / `trySocietyEarlyTick(true)` / `tryFarNativeIdle` вызывают `owner.societyVisibilityBlocker(*this)`, который снова вызывает `farIdle->view->visible(npc)` в самом конце (до любых мутаций состояния).
3. **Строковые сканы `aiState.hint` (`strlen` + `std::toupper`), `Sequence::isAttackAnim()` и порядок проверок в `Npc::simplifiedBodyState()`** — `day30`: ~25 сэмплов, `city_scale`: ~73 сэмпла.
   - `aiState.hint` меняется только в 2 местах (`npc_routine.cpp:84`, `npc_save.cpp:375`), но `spellWhirling()` (`"ZS_WHIRLWIND"`, длина 12 == `"ZS_SMALLTALK"`) и `spellFrozen()` (`"ZS_MAGICFREEZE"`, длина 14 == `"ZS_MM_RTN_ROAM"`) гоняют `strlen` + цикл `std::toupper` на каждом тике для сотен NPC! Аналогично `hasNativeCombatActivity()` сканирует `aiState.hint` и вызывает `Sequence::isAttackAnim()`, который каждый раз бежит по вектору `data->events`.
   - `Npc::simplifiedBodyState()` проверяет `!usesSimplifiedMovement()` раньше `!simpleMovement.body`, хотя в `updateSimpleMovement()` -> `implGoTo()` поле `simpleMovement.body` всегда пусто (`29` сэмплов в `city_scale`).
4. **Хеш-таблицы в `WorldObjects::refreshNpcCells()` / `updateNpcCell()`** — `day30`: 19 сэмплов, `city_scale`: 46 сэмплов.
   - На каждый сдвиг NPC выполняются до 3 поисков в `std::unordered_map`/`unordered_set` (`npcCellMembers.find`, `npcCells.at`, `societyPoseDebts.erase`) плюс `AnimationLod::View::bodyBounds(npc)` (вызывавший `npc.bounds()`).
5. **Линейный обход всех `placedItems` в `WorldObjects::tickPlacedItems()` + лишние `invalidateVobIndex()`** — `day30`: 24/462 сэмпла (`5.2%` от `WorldObjects::tick`).
   - `tickPlacedItems()` каждый кадр обходит все ~3000 160-байтовых записей `PlacedItem` и разыменовывает указатели `Item*`, включая отключённые и далёкие статические предметы. Кроме того, `Item::setPhysicsDisable()` инвалидирует KD-дерево `SpaceIndex` даже когда предмет уже не динамический.
6. **Порядок проверок и `std::function` в `Npc::updateNearestEnemy()` / `updateNearestBody()`** — кадр 0 `npc_perception_ns` `138–166 ms`, периодические 1-секундные пики `0.5–0.8 ms`.
   - `updateNearestEnemy()` вызывает `isEnemy(n)` (скриптовое/гильдейское отношение) и `n.isDown()` раньше проверки горизонтального квадрата расстояния `dx*dx + dz*dz <= senses_range^2` (точная нижняя граница 3D-расстояния до `n.centerPosition()`, поскольку `centerPosition()` сдвигает только `y`) и раньше `qDistTo(n) < dist`, плюс делает косвенный вызов `std::function` на каждой паре.

## 3. План реализации (100% точная эквивалентность)

1. Кэшировать `Bounds` в `MeshObjects::Mesh` (при конструировании / move) и в `MdlVisual` (обновлять при смене `view` / `head.view`).
2. Убрать избыточную предварительную проверку `bounds()` / `visCache` / `visible()` в `WorldObjects::tryFarIdle()` — проверка видимости остаётся в `societyVisibilityBlocker(*this)` после прохождения всех дешёвых условий готовности (с явным fallback `!farIdle->view->visible(npc)` только при `persistentSocietyEnabled()`, хотя при `tryFarIdle` этот путь неактивен).
3. Добавить `AiState::setHint(const char*)` с предвычисленными битами `hintCombat`, `hintFrozen`, `hintWhirling`; предвычислить `Animation::Sequence::attackAnim` в `Animation::setupIndex()`; переставить `!simpleMovement.body` первым условием в `Npc::simplifiedBodyState()`.
4. Перенести поля `NpcCellMember`, указатель `NpcCell*` и флаги принадлежности (`inSocietyPoseDebts`, `inNpcCombat`, `inNpcBodyCandidates`) интрузивно в `Npc`, удалив `npcCellMembers` — перемещение внутри того же чанка становится 0 хеш-поисков.
5. В `Item::setPhysicsDisable()` выходить сразу при `!isDynamic()`; для `WorldObjects::tickPlacedItems()` поддерживать список активных динамических размещённых предметов `placedDynamicItems` и 2D-сетку чанков (2200 см) разрешённых `placedItems` с сохранением точного исходного порядка `placedItems` для `creationBudget = 4`.
6. Добавить `World::npcNear()` (без `std::function`) и в `Npc::updateNearestEnemy()` / `Npc::updateNearestBody()` отсекать по `&n==this`, `dx*dx+dz*dz > senseRangeSq` и `qDistTo(n) >= dist` раньше `isDown()`/`isDead()`/`isEnemy()`/`canSenseNpc()`.

## 4. Критерии приёмки

- **Точный паритет:** 100% побайтовое совпадение `npc-day.csv` и `npc-day-events.csv` (локальный `day30` и 24h `npc-day-parity` на `dev-ubuntu`), совпадение счётчиков `npc-scale-end.json` и всех невременных счётчиков `FrameProfile`.
- **Контракты и слои:** все 4 контракта (`gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-archery-contract`, `gothic-render-rig-test`), `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py` (`+0` нарушений), `scripts/debt.py check --base origin/main`, `python3 scripts/check.py run`, и **обязательный прогон острова на Ryzen** (`scripts/island.sh`, т.к. затронут слой `platform`: `animation.{h,cpp}`, `meshobjects.{h,cpp}`).
- **Измеримое ускорение:** снижение `world_logic_ns` (`npc_simplified_tick_ns`, `npc_full_tick_ns`, `npc_policy_ns`, `npc_perception_ns`) на Mac (`day30`, `city`, `tower`, `city_scale`) и снижение `wall_s` на 24h `dev-ubuntu` `npc-day-parity`.

## 5. Результаты замеров

### 5.1. 24-часовой `npc-day-parity` на `dev-ubuntu` (headless lockstep, 178 759 кадров)

Сравнение с базой PR #1964 (`.bench/npc-day-parity-20261202-000350` vs `.bench/npc-day-parity-20261202-082120`):

| Метрика | PR #1964 (`0b25e19c9`) | Эта ветка | Изменение |
|---|---:|---:|---:|
| `wall_s` (24 игровых часа) | 232.68 с | **201.72 с** | **-30.96 с (-13.3%)** |
| Средний кадр (`wall_s / 178759`) | 1.302 мс | **1.128 мс** | **-0.174 мс (-13.3%)** |
| `Game wall time` (с загрузкой) | 239 с | **208 с** | **-31 с (-13.0%)** |
| `npc_full_tick_ms_total` | 42.10 с | **37.58 с** | **-4.52 с (-10.7%)** |
| `npc_simplified_tick_ms_total` | 39.86 с | **31.07 с** | **-8.79 с (-22.1%)** |
| `other_wall` (`wall - full - simp`) | 150.72 с | **133.07 с** | **-17.65 с (-11.7%)** |
| Накопленный эффект от PR #1939 (`557.53 с`) | ×2.40 | **×2.76** | — |

**Паритет:**
- `npc-day.csv` (304 317 строк): **100% побайтовое совпадение** (`sha256: b33fe7f9dc15f308…`).
- `npc-day-events.csv` (12 264 события): **100% побайтовое совпадение** (`sha256: be8cefbe4093e9b7…`).
- `npc-day.json` (все невременные счётчики, переходы тиров, `activity_events`): **0 расхождений**.

### 5.2. Mac A/B (2 чередующихся прохода, headless lockstep, `FrameProfile`)

| Сценарий | Зона | Pass 1 (медиана) | Pass 2 (медиана) | Суммарно (Pass 1 / Pass 2) |
|---|---|---:|---:|---:|
| `day30` (3726 кадров) | `world_logic_ns` | 904.2 → 647.0 us (**-28.4%**) | 667.7 → 520.5 us (**-22.0%**) | **-24.6% / -20.8%** |
| `day30` | `npc_simplified_tick_ns` | 419.1 → 295.8 us (**-29.4%**) | 312.7 → 242.0 us (**-22.6%**) | **-21.5% / -21.2%** |
| `day30` | `npc_full_tick_ns` | 299.3 → 248.7 us (**-16.9%**) | 223.8 → 199.7 us (**-10.8%**) | **-22.6% / -11.6%** |
| `day30` | `npc_policy_ns` (`refreshNpcCells`) | 35.0 → 20.9 us (**-40.3%**) | 27.2 → 18.3 us (**-32.7%**) | **-25.7% / -34.5%** |
| `day30` | `npc_pre_tick_ns` (`updateSimTiers`) | 16.5 → 10.4 us (**-37.1%**) | 12.0 → 7.8 us (**-34.8%**) | **-30.5% / -35.9%** |
| `city_scale` (2553 NPC, 241 кадр) | `world_logic_ns` | 7706.5 → 7026.8 us (**-8.8%**) | 12702.0 → 11077.8 us (**-12.8%**) | **-15.2% / -12.9%** |
| `city_scale` | `npc_simplified_tick_ns` | 5158.1 → 4813.5 us (**-6.7%**) | 8063.5 → 7156.1 us (**-11.3%**) | **-13.5% / -11.3%** |
| `city_scale` | `npc_policy_ns` | 347.1 → 215.8 us (**-37.8%**) | 419.9 → 260.9 us (**-37.9%**) | **-37.7% / -40.9%** |
| `city_scale` | `npc_pre_tick_ns` | 23.7 → 16.7 us (**-29.4%**) | 27.1 → 19.1 us (**-29.5%**) | **-38.3% / +4.9%** |
| `city` (241 кадр) | `npc_policy_ns` / `npc_pre_tick_ns` | **-25.7%** / **-17.7%** | **-29.6%** / **-26.3%** | — |
| `tower` (241 кадр) | `npc_policy_ns` / `npc_pre_tick_ns` | **-52.6%** / **-55.1%** | **-33.8%** / **-32.4%** | — |

На всех 4 сценариях Mac A/B: `npc-day.csv` / `npc-day-events.csv` (в `day30`), `npc-scale-end.json` / `npc-scale-steady.json` и все невременные счётчики `FrameProfile` совпали с **0 расхождений**.

### 5.3. Контракты, слои и самостоятельный остров

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (35 233 проверки): **PASSED** (в `Animation::Sequence::isAttackAnim()` использован три-стейт `int8_t attackAnim = -1`, чтобы синтетические `Sequence` в юнит-тестах без `setupIndex()` автоматически проверяли `data->events`).
- `engine-platform-link`, `engine-rpg-link`, `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений** (включений против слоёв `2 → 2`, файлов платформы с VM `0 → 0`, чужих определений `3 → 3`).
- `scripts/debt.py check --base origin/main`: **OK**, `python3 scripts/check.py run`: **51/51 passed**.
- **Ryzen `scripts/island.sh`** (обязательно из-за правок слоя `platform`: `animation.{h,cpp}`, `meshobjects.{h,cpp}`): **`passed: true`**, `835` проверок `island_program`, `program_exit: 0`, `crossings: 4`, `loads: 14`, `unloads: 5`, `traced_paths: 1489`, `forbidden_paths: []`, `failures: []`.

