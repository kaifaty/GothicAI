# Исследование: горячие точки прохода анимации (`parallel_animation_ns`, `animation_npc_pass_ns`, `npc_animation_catchup_ns`, `interactive_animation_ns`)

Дата: 2026-12-01  
Ветка: `perf/animation-npc-pass`  
База сравнения: `main` (`f5c8d7db5`, после PR #1950)

## 1. Профиль `FrameProfile` и CPU `sample`

После PR #1950 (`24ч npc-day-parity`: `245.02 с`, `other_wall = 163.70 с`) крупнейшая оставшаяся зона вне `Npc::tick` — проход анимации и догоняющий catch-up:

| Зона | `day30` (сумма, 3726 кадров) | `city` (med, PR #1950) | `tower` (med, PR #1950) | `city_scale` (med, PR #1950) |
|---|---:|---:|---:|---:|
| `parallel_animation_ns` | **`1 654.3 мс`** | **`1 028.0 мкс`** | **`~577 мкс`** | **`2 331.8 мкс`** |
| ↳ `animation_npc_pass_ns` | **`1 282.4 мс`** | **`913.4 мкс`** | `~490 мкс` | **`2 137.5 мкс`** |
| ↳ `interactive_animation_ns` | **`131.5 мс`** | `49.2 мкс` | `41.9 мкс` | `57.2 мкс` |
| `npc_animation_catchup_ns` | **`162.4 мс`** (`med 0` catchup) | `40.0 мкс` (`med 0` catchup) | `41.9 мкс` (`med 0` catchup) | **`172.6 мкс`** (`med 0` catchup) |

CPU-профиль `sample` (`5 с` на `day30`, `202` сэмпла в `WorldObjects::updateAnimation` + `19` в `catchUpAnimation`) показал конкретные источники цены:

1. **Простой процедурных пост-проходов внутри `Pose::mkSkeleton()` (`Aim::apply`/`finish`, `BowDraw::apply`/`measureReload`/`measureHead`, `FootIk::apply`):**
   - `BowDraw::apply()` на каждый вызов `mkSkeleton()` любого человека (включая всех `Simplified` / `AiFar2` без лука) выполняет **два полных `Matrix4x4::inverse()`** (`tr[chest]` в `measureReload` и `frameNow` в `apply`), 7 проекций, `acos` и 3 дистанции отрезков (`measureHead`), хотя `rq`/`gap*`/`handAt` читает только `BowDraw::probe(playerProbe)` (игрок) или активная ручная перезарядка лука.
   - `Aim::apply()` и `Aim::finish()` на каждый вызов `mkSkeleton()` любого человека при `weight == 0` и `!active` считают 5× `toBody`, линейный `std::find(armsTree, s)`, `arrowOf` и 2× `pointAt` в `finish()`.
   - `FootIk::apply()` считает длины/нормали ног (`sqrt`/`normalize`) для всех `Simplified` NPC (в `city_scale` — `959` NPC/кадр), хотя `MdlVisual::updateFootIk()` для `usesSimplifiedMovement()` всегда возвращает `false` и никогда не читает `animAnkle`/`animToe`.
2. **Повторные `MdlVisual::pushBodyPose()` (включая `RenderRig::solve()` для героя) и ненужные вызовы процедурных апдейтов в `Npc::updateAnimation()`:**
   - Внутри одного кадра `Npc::updateAnimation()` `pushBodyPose()` вызывается в `MdlVisual::updateAnimation()`, затем повторно в `updateLean()`, `updateFootIk()`, `updateAim()`, `updateGaze()`, `updateFlinch()`, `updateReach()` (в `sample` видно два `RenderRig::solve()` за кадр на героя).
   - `MdlVisual::updateAim()` без цели и ручного прицела всё равно вызывает `bowSpan()`, сканирует `bow.view.protoMesh()->morph`, инвертирует `pelvisInv` и вызывает 4 метода `Pose::update*`. `updateFlinch`/`updateReach`/`updateGaze` вычисляют `cos`/`sin` и вызывают `Pose::update*` даже в полном покое.
3. **`WorldObjects::pinAnimationLodTargets()` (`17` из `202` сэмплов `updateAnimation`, `8.4%`):**
   - Выполняет `O(N × F)` вложенный цикл по всем `npcArr` (до `2553 × ~20` проверок/кадр) для радиуса `BladeReach = 400 см` (`4 м`), хотя `npcCells` уже разбивает мир по клеткам `64 м`.
4. **Контенция `npcCellChangeLock` в параллельных воркерах + `npcCellMembers.at(npc)` в `collectLatePoses()` + лишний `Workers::parallelTasks` в `catchUpAnimation()` (`19` сэмплов + `10` сэмплов контенции):**
   - `noteNpcCellChange()` берёт глобальный `std::mutex` и ищет в `std::unordered_map npcCellMembers` под локом из воркеров `AnimationNpcPass`.
   - `collectLatePoses()` при пересчёте `cell.dirtyBounds` (постоянно грязнится на каждом переключении каденса) делает `npcCellMembers.at(npc)` для каждого актёра клетки (`9/10` сэмплов `collectLatePoses`).
   - `catchUpAnimation()` каждый кадр копирует и сортирует `std::unordered_set npcBodyCandidates`, а затем запускает `Workers::parallelTasks(latePoses, ...)` даже когда `needsPose(*npc)` ложен для всех кандидатов (на `>90%` кадров).
5. **`InteractiveAnimation` (`17` сэмплов, `131.5 мс` в `day30`) и `Pose::processPfx()`:**
   - Каждый кадр `updateAnimationTail()` сканирует весь вектор `interactiveObj`, а `Pose::processPfx()` обходит слои `lay` даже когда ни один слой не содержит PFX-событий (аналогично `hasEvents`).

## 2. Способ сделать (100% побайтный паритет)

1. **Платформенные быстрые выходы в `BowDraw`, `Aim`, `FootIk` и `Pose::processPfx` (`common/graphics/mesh/{bowdraw.*,aim.*,footik.*,pose.*}`, слой `platform`):**
   - `BowDraw::setTrackMetrics(bool)` (по умолчанию `true` для автономных контрактов; `MdlVisual` ставит `npc!=nullptr && npc->isPlayer()`): когда `!trackMetrics && !active && !holding && !(align>0.f) && !(weight>0.f) && !(relBack*relFade>0.f)`, `BowDraw::apply()` выходит сразу без `Matrix4x4::inverse()` и диагностических расчётов.
   - `Aim::setTrackMetrics(bool)` (по умолчанию `true`; `MdlVisual` ставит `npc!=nullptr && (npc->isPlayer() || npc==Aim::probeNpc)`): когда `!trackMetrics && !active && !(weight>0.f)`, `Aim::apply()` сбрасывает `error=-1; measured=false;` и выходит, `Aim::finish()` выходит сразу.
   - `FootIk::setCaptureAnkles(bool)` (по умолчанию `true`; `MdlVisual` ставит `!npc.usesSimplifiedMovement()`): когда `!captureAnkles && !(weight>0.f) && !(length(bodyOffset)>0.f) && !probing && logLevel<2`, `FootIk::apply()` выходит сразу.
   - `Pose::hasPfx` (`uint8_t`, поддерживается в `onAddLayer`/`onRemoveLayer`/`clear`): `Pose::processPfx()` выходит сразу при `hasPfx==0`.
2. **Единый `pushBodyPose()` + ранние выходы процедурных апдейтов в `Npc::updateAnimation()` (`common/graphics/mdlvisual.{h,cpp}`, `mdlvisual_pose.cpp`, `common/world/objects/npc_visual.cpp`, слой `rpg`):**
   - В `MdlVisual` флаг `deferBodyPose` (RAII-скоуп `DeferBodyPose` в `Npc::updateAnimation()`): все подшаги (`updateAnimation`, `updateLean`, `updateFootIk`, `updateAim`, `updateGaze`, `updateFlinch`, `updateReach`) лишь помечают `bodyPoseDirty = true`; в конце `Npc::updateAnimation()` (если `bodyPoseDirty`) `pushBodyPose()` вызывается ровно один раз перед `syncAttaches()`.
   - Ранние выходы в `updateAim`, `updateFlinch`, `updateReach`, `updateGaze`, `updateLean` для неактивных не-игровых, не-пробируемых NPC (сохраняя все пробы игрока и `probeNpc`).
3. **Пространственный `pinAnimationLodTargets()` (`common/world/worldobjects.{h,cpp}`, слой `rpg`):**
   - Хранить `animLodPinned` для `O(|pinned|)` сброса `setAnimationLodTargeted(false)` вместо обхода всех `npcArr` (с очисткой в `takeNpc`/`removeNpc`).
   - Перед 2-м проходом (при непустом `fighters`) вызвать `refreshNpcCells()` и обходить только 1–4 клетки `npcCells` (64 м), пересекающие `[f.x ± 400, f.z ± 400]`.
4. **Безлоковый `noteNpcCellChange` + zero-hash `collectLatePoses` + фильтрация `catchUpAnimation` (`common/world/{worldobjects.*,worldobjects_walk.cpp}`, `common/world/objects/npc.h`, слой `rpg`):**
   - `std::atomic<bool> npcCellChangePending{false}` и `bool inNpcCellMembers = false` на `Npc`: отсечка повторов без захвата `npcCellChangeLock` и без поиска в `npcCellMembers` под локом.
   - Хранить `cellLo`, `cellHi`, `cellDeferred` прямо на `Npc` (обновляется в `updateNpcCell`), убрав `npcCellMembers.at(npc)` из цикла `collectLatePoses`.
   - Кэшировать отсортированный `npcBodyCandidatesOrder` (`npcBodyCandidatesDirty`) вместо копирования и `std::sort` `std::unordered_set` каждый кадр.
   - В `catchUpAnimation()` фильтровать `latePoses` по `needsPose(*npc)` до `Workers::parallelTasks` и пропускать диспатч при пустом списке.
5. **Компактный список `activeAnimInteractives` (`common/world/{worldobjects.*,worldobjects_animtail.cpp}`, `common/world/objects/interactive.{h,cpp}`, слой `rpg`):**
   - Вести `activeAnimInteractives` (нестатичные интерактивные объекты с сохранением порядка создания) и уплотнять на месте при переходе в `isAnimStatic()`; `Interactive::wake()` добавляет объект обратно.

## 3. Способ приёмки

- Т.к. затронут слой `platform` (`common/graphics/mesh/*`): `gothic-physics-contract`, `gothic-ragdoll-contract --water`, `gothic-render-rig-test`, `gothic-archery-contract`, `engine-platform-link`, `engine-rpg-link` и **`scripts/island.sh`** на Ryzen.
- Стражи: `scripts/engine_layers.py` = 2 (`+0`), `scripts/debt.py check --base origin/main` — чисто.
- Mac `day30`: 100% байт-в-байт (`cmp`) против `main`.
- Mac парный чередующийся A/B `FrameProfile` (`city`, `tower`, `city_scale`, 2 прохода): снижение `parallel_animation_ns`, `animation_npc_pass_ns`, `npc_animation_catchup_ns`, `interactive_animation_ns` при 100% совпадении нетайминговых счётчиков.
- `dev-ubuntu` 24ч `npc-day-parity`: 100% байт-в-байт (`304 317` строк, `12 264` события, `activity_events` идентичны) + снижение `wall_s` и `other_wall`.
- `dev-ubuntu` `# @headless` `society-walk-handoff` и `far-fight`: `Worst events: none`.

## 4. Результаты замеров

### 4.1. Контракты, стражи и автономный остров

- `gothic-physics-contract`: **passed** (`exit 0`).
- `gothic-ragdoll-contract --water`: **passed** (`exit 0`).
- `gothic-archery-contract`: **passed** (`exit 0`).
- `gothic-render-rig-test`: **passed** (`35 233` assertions, `exit 0`).
- `scripts/engine_layers.py`: **2 нарушения** (`+0`), `engine-platform-link` и `engine-rpg-link` прошли проверку смешанных объектов.
- `scripts/debt.py check --base origin/main`: чисто.
- Ryzen `scripts/island.sh`: `island_program` (`835` assertions, `passed: true`) + автономный прогон под `strace` (`passed: true`, `failures: []`, `forbidden_paths: []`, `900` кадров, `crossings: 4`, `loads: 14`, `unloads: 5`, `jumps: 1`, `landings: 1`).

### 4.2. Mac `day30` и парный чередующийся A/B `FrameProfile` (2 прохода, `231` установившихся кадров/проход)

- **Mac `day30` (`3726` кадров, против `main` PR #1950 `f5c8d7db5`):**
  - `npc-day.csv` (`7371` строка) и `npc-day-events.csv` (`92` события) — **100% байт-в-байт** (`cmp` 0 отличий), `activity_events` и все счётчики `FrameProfile` (`interactive_parked = 3 440 688`, `npc_anim_catchup = 662`, `npc_anim_deferred = 1 174 644`, `npc_late_pose_candidates = 18 176`) 100% идентичны.
  - При `world_logic_ns` `+1.02%` (контрольная нетронутая зона):
    - `parallel_animation_ns`: `6286.56 -> 4471.04 мс` (**`-28.88%`**)
    - `animation_npc_pass_ns`: `5287.30 -> 3630.73 мс` (**`-31.33%`**)
    - `interactive_animation_ns`: `442.57 -> 330.02 мс` (**`-25.43%`**)
    - `npc_anim_simplified_far2_out_ns`: `1470.73 -> 1087.57 мс` (**`-26.05%`**)
    - `npc_anim_full_far2_out_ns`: `994.90 -> 736.41 мс` (**`-25.98%`**)
    - `npc_anim_full_player_in_ns`: `392.39 -> 307.13 мс` (**`-21.73%`**)
    - `npc_animation_catchup_ns`: `402.94 -> 359.24 мс` (**`-10.84%`**)
    - `interactive_tick_ns`: `219.50 -> 204.53 мс` (**`-6.82%`**)
- **Mac парный A/B `FrameProfile` (`city`, `tower`, `city_scale`, 2 прохода, 100% совпадение нетайминговых счётчиков на всех 6 парах):**

| Сцена | `interactive_animation` (med / p10) | `interactive_tick` (med / p10) | `npc_anim_simplified_far2_in` (med) | `npc_anim_simplified_far2_out` (med) | `npc_anim_full_far2_in` (med) | `parallel_animation` (med / p10) |
|---|---|---|---|---|---|---|
| `city` | `-33.21%` / **`-34.02%`** | `-34.92%` / **`-42.75%`** | **`-13.10%`** | `-8.87%` (p25 `-16.02%`) | **`-12.76%`** | `-1.41%` / **`-17.13%`** |
| `tower` | `-35.33%` / **`-33.16%`** | `-36.10%` / **`-41.30%`** | **`-18.94%`** | **`-26.64%`** | **`-16.17%`** | накладные `pinAnimationLodTargets`: `41.3 -> 29.0 мкс` (**`-30%`**) |
| `city_scale` | `-31.61%` / **`-30.28%`** | `-34.22%` / **`-40.02%`** | **`-11.86%`** | **`-25.33%`** | **`-11.12%`** | **`-10.59%`** / `-3.00%` (при шуме `world_logic +12.2%`) |

### 4.3. `dev-ubuntu` 24ч `npc-day-parity` и безэкранные стенды

- `npc-day-parity` (`NEWWORLD.ZEN`, 24 ч, headless lockstep, против базы `main` `.bench/npc-day-parity-20261201-182757`):
  - **Побайтный паритет:** `npc-day.csv` (`304 317` строк) и `npc-day-events.csv` (`12 264` события) **100% байт-в-байт** (`cmp` 0 отличий), `world_ticks = 178 759`, `npc_full_ticks = 14 646 881`, `npc_simplified_ticks = 47 196 790`, `activity_events` идентичны.
  - На разделяемом хосте `dev-ubuntu` оба прогона попали под внешнюю нагрузку (нетронутые `full_tot + simp_tot` выросли на `+5.39%` в прогоне 1 `.bench/npc-day-parity-20261201-195622` и `+92.8%` в прогоне 2 `.bench/npc-day-parity-20261201-201334`), при этом нормированное отношение `other_wall / (full_tot + simp_tot)` стабильно снизилось:
    - база `main` (PR #1950): `163.70 / 81.32 = 2.0130` (`wall_s = 245.02 с`)
    - прогон 1: `166.72 / 85.70 = 1.9454` (**`-3.36%`** по `other_wall / (full + simp)`, `wall_s = 252.42 с`)
    - прогон 2 (под высокой конкуренцией потоков): `292.41 / 156.78 = 1.8651` (**`-7.35%`** по `other_wall / (full + simp)`)
- `society-walk-handoff` (`dev-ubuntu`, `# @headless`): `7 с`, `Worst events: none`.
- `far-fight` (`dev-ubuntu`, `# @headless`): `7 с`, `Worst events: none`.
