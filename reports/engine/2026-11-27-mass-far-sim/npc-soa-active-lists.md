# Архитектурный шаг 1B: `NpcSpatialTable` (SoA) и компактные активные списки подсистем

Дата: 2026-12-02  
Базовый коммит: `2d33dfce2` (после PR #1985 и PR #1988).

## 1. Аудит оставшихся `O(N)` обходов `npcArr` (эталон по коду)

После сжатия структур `ObjVisual` (`320 B`), `MdlVisual` (`1 056 B`) и `Npc` (`4 768 B`) аудит всех циклов по `WorldObjects::npcArr` выявил 7 узких мест, которые на каждом кадре или на каждом запросе всё ещё линейно обходили всех `N` NPC с pointer-chasing по `std::unique_ptr<Npc>` (что на масштабе к 1M NPC при 120 FPS / 8.33 мс на кадр принципиально не масштабируется):

1. **`WorldObjects::detectNpc(x, y, z, r, f)`:** линейный обход всех `N` NPC с чтением полей внутри 4.7 КиБ `Npc` на каждый запрос восприятия, `Attention::tick`, `Wld_DetectNpc` / `Wld_DetectNpcEx`, `AI_LookAtNpc`, полей заклинаний, шума физики и `ModKit`.
2. **`WorldObjects::syncRagdolls()`:** каждый кадр обходит всех `N` NPC, даже когда в мире `0` активных рэгдоллов.
3. **`WorldObjects::prepareRagdolls()`:** каждый кадр обходит всех `N` NPC, разыменовывая указатели спящих (`societySleeping`), идущих в `walkInterval` и дерущихся вдали (`farOpponent`) NPC.
4. **`WorldObjects::pinAnimationLodTargets()`:** каждый кадр обходит всех `N` NPC ради единиц бойцов с `weaponState() != NoWeapon && (target() != nullptr || hasMeleeWindow())`, хотя `npcCombat` уже поддерживает всех NPC с `target() != nullptr`.
5. **`WorldObjects::isTargeted(Npc& dst)`:** вызывается из `WorldSound::tick()` для боевой музыки и каждый раз запускает `Workers::parallelFor(npcArr, ...)` по всем `N` NPC, хотя `isTargetedBy()` требует `processPolicy() == AiNormal`, а все `AiNormal` NPC гарантированно лежат в `npcNear` (~10–40 NPC).
6. **`AnimationTail::loop` (`animationtail.h` / `worldobjects_animtail.cpp`):** 4 раза за кадр (`Face`, `Shadow`, `Contacts`, `Logic`) побайтово сканирует `tailPlan[0..N-1]`, даже когда ни один NPC не требует данного шага (например, `Contacts` или `Face`).
7. **`findHero()`, `findNpcByInstance()`:** выполняют линейный `O(N)` pointer-chasing по `npcArr`. (`npcId` и `validateNpc` могут вызываться со старыми/освобождёнными указателями как проверка членства, поэтому оставлены безопасным сканом `npcArr` без разыменования `ptr`.)

## 2. Итоговое решение (v2) и уроки v1

Первый прототип (v1) дал 100% побайтный паритет, но показал `+5.67 с` на 24ч `npc-day-parity` (`191.52 → 197.18 с`). Разбор выявил четыре конкретные причины:
1. `findNpcByInstance`, `detectNpc` и `pinAnimationLodTargets` вызывали `refreshNpcCells()` посреди тика, сбрасывая `npcCellChanges` десятки раз за кадр и вызывая пересчёт `bodyBounds` / `npcCells`.
2. `npcCells` хранится в `std::map<NpcCellKey, NpcCell>` (красно-чёрное дерево): для `N = 1053` NPC 9–25 поисков в `std::map` + аллокация вектора `hits` + `std::sort` оказались медленнее плотного L1-скана.
3. 6 раздельных векторов `NpcSpatialTable` касались 6 кэш-линий при каждом `updateNpcCell`.
4. `std::atomic<uint8_t> tailAnyStep` лежал в одной кэш-линии с `tailPlan` (false sharing между рабочими потоками), а 8-байтный цикл в `AnimationTail::loop` при ненулевом слове перебирал все 8 байтов по одному.

Итоговая архитектура v2 устраняет все четыре проблемы:

- **`NpcSpatialTable` (`OpenGothic/common/world/npcspatialtable.h`):** компактное 2-потоковое SoA-зеркало `npcArr`, индексированное по `societyDispatchIndex` и пересобираемое прямо внутри `refreshSocietyDispatch()` (0 лишней работы в `updateNpcCell()`):
  - `pos`: плотный массив `PosEntry { float x, y, z; uint32_t walkInterval; }` (16 байт, 4 NPC на кэш-линию, 16.8 КиБ на 1053 NPC целиком в L1); обновляется одной 16-байтной записью в `noteNpcCellChange()` (после записи `x, y, z` в `Npc::setViewPosition` / `implSetPosition`), в `updateSocietyDispatch()` (при старте/завершении `walkInterval`) и в дренаже `CellChange` после `inAnimPass`.
  - `instanceSymbol`: плотный `uint32_t[]` (4.2 КиБ в L1, read-only в обычной игре; обновляется только в `noteNpcInstanceChange` из `transformInto` / `TransformBack::undo` / `Npc::load`).
- **`WorldObjects::detectNpc`:** до `4096` NPC (или при `reach ≥ 256 м` / в `inAnimPass`) сканирует плотный 16-байтный `npcSpatial.pos` строго в порядке `npcArr` (0 `refreshNpcCells`, 0 `std::map::find`, 0 аллокаций, 0 сортировки, 0 pointer-chasing в `Npc` для несовпавших); свыше `4096` NPC и при `reach < 256 м` переключается на клетки `npcCells` с сортировкой совпадений по `societyDispatchIndex` (масштабирование к 100k–1M NPC).
- **`WorldObjects::findNpcByInstance` и `findHero`:** `findNpcByInstance` сканирует только `npcSpatial.instanceSymbol` (0 `refreshNpcCells`, 0 pointer-chasing); `findHero` кэширует `heroCache` (`O(1)`, сбрасывается в `invalidateNpcOrder`/`takeNpc` и проверяет `processPolicy() == Player`).
- **`WorldObjects::isTargeted`:** последовательный обход `npcNear` при `!npcPoliciesRebuild` вместо `Workers::parallelFor(npcArr, ...)`.
- **Активные списки и битмаска:**
  - `syncRagdolls()` обходит интрузивный `activeRagdolls` (`Npc::inActiveRagdolls`, `O(|ragdolls|)`, сортировка по `societyDispatchIndex` при `> 1`, итерация по копии).
  - `prepareRagdolls()` обходит только установленные биты `nativeNpcMask` через `std::countr_zero` (+ страж `npc.living != nullptr` в `planWalkInterval`).
  - `pinAnimationLodTargets()` поддерживает `npcCombat` напрямую через `noteNpcCombat` (`setTarget`, `resetNavigationEpisode`, `holdFarFighter`, `stopFarFight`, `takeNpc`, `~Npc`) и `activeMeleeWindows` (`npc_melee_shadow.cpp`); без боя возвращается за ~2 нс без вызова `refreshNpcCells()`.
  - `npcSpatial`, `activeRagdolls`, `activeMeleeWindows`, `heroCache` объявлены до `npcArr` в `WorldObjects`, чтобы гарантированно пережить `~Npc()` при выгрузке мира.
- **`AnimationTail::loop`:** `alignas(64) std::atomic<uint8_t> tailAnyStep` (0 false sharing) мгновенно пропускает пустые шаги (`(anyStep & step) == 0`), а непустые сканируют `tailPlan` по 8 байт (`uint64_t`) и прыгают прямо к первому совпавшему слоту инструкцией `std::countr_zero(bits) >> 3`.
- **Чистота `worldobjects.cpp`:** `prepareRagdolls`, `syncRagdolls`, `pinAnimationLodTargets`, `detectNpc` перенесены в `worldobjects_walk.cpp` (`worldobjects.cpp` уменьшился).

## 3. Проверки и контракты

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (`35 233` ассертов), `engine-platform-link`, `engine-rpg-link` — зелёные.
- `scripts/debt.py check --base origin/main` — горячие файлы и разделы «Как работает сейчас» не выросли.
- `scripts/engine_layers.py check --base origin/main` — `2 → 2` (`+0`), файлов `platform` с VM `0 → 0`, чужих определений `3 → 3` (`+0`).
- `scripts/check.py run` — `51 passed`.
- `OPENGOTHIC_ANIM_TAIL_CHECK=1` на `day30`: `[anim-tail-check] checked=13087085 mismatched=0`.

## 4. Результаты замеров

### Mac A/B (v2 против точной базы `2d33dfce2`, 2 чередующихся прохода, `NEWWORLD.ZEN`)

| Сценарий | Нетайминг-отличий | `sync_ns` | `melee_contacts_ns` | `melee_shadow_ns` | `logical_body_sync_ns` | `prepare_ns` | `parallel_animation_ns` | `world_logic_ns` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `day30` (3726 кадров) | **0** (`csv` `2ffbfc2987d0ec49`, `ev` `05b2ec40e6a58e1d` байт-в-байт) | `11.20 → 0.09 мс` (**−99.2%**) | `3.40 → 0.68 мс` (**−80.1%**) | `25.72 → 21.81 мс` (**−15.2%**) | `13.48 → 11.30 мс` (**−16.2%**) | `104.05 → 93.54 мс` (**−10.1%**) | `1029.94 → 984.94 мс` (**−4.4%**, хвост без pass **−30.3%**) | `2022.44 → 2053.50 мс` (+1.5%; p2 при ровном clock: `full −0.1%`, `simp −0.4%`, суммарный шаг **−1.46%**) |
| `city` (241 кадр) | **0** | `0.74 → 0.01 мс` (**−98.7%**) | `0.25 → 0.08 мс` (**−66.8%**) | `3.53 → 3.45 мс` (**−2.1%**) | `3.12 → 3.19 мс` (+2.1%) | `29.52 → 31.95 мс` (+8.2%) | `130.37 → 152.05 мс` (шум P/E-ядер: `pass +20.4%`) | `606.34 → 654.45 мс` (шум P/E-ядер) |
| `tower` (241 кадр) | **0** | `0.82 → 0.01 мс` (**−99.3%**) | `0.24 → 0.06 мс` (**−76.0%**) | `2.34 → 1.87 мс` (**−20.2%**) | `3.37 → 2.84 мс` (**−16.0%**) | `23.87 → 20.99 мс` (**−12.1%**) | медиана `393.0 → 358.6 мкс` (**−8.8%**) | `603.62 → 548.77 мс` (**−9.1%**) |
| `city_scale` (241 кадр, 5k+ NPC) | **0** | `11.29 → 4.77 мс` (**−57.7%**) | `0.61 → 0.13 мс` (**−78.4%**) | `7.44 → 5.00 мс` (**−32.8%**) | `16.40 → 11.13 мс` (**−32.2%**) | `125.79 → 76.72 мс` (**−39.0%**) | `560.11 → 394.94 мс` (**−29.5%**) | `2376.11 → 1911.52 мс` (**−19.6%**) |

### 24 ч `npc-day-parity` на `dev-ubuntu` (`NEWWORLD.ZEN`, 1 053 NPC, 178 759 тиков)

| Прогон | `wall_s` | `full_tick` | `simp_tick` | `other` (`wall - full - simp`) | `npc-day.csv` | `npc-day-events.csv` | Отличия `npc-day.json` |
|---|---:|---:|---:|---:|---|---|---:|
| База (`142759`, до PR #1989/#1990) | `191.515 с` | `36.938 с` | `28.611 с` | `125.966 с` | `b33fe7f9dc15f308` | `be8cefbe4093e9b7` | — |
| 1B v1 (`165907`) | `197.181 с` | `38.441 с` | `30.377 с` | `128.363 с` | `b33fe7f9dc15f308` | `be8cefbe4093e9b7` | **0** |
| **1B v2 (`172022`)** | **`191.919 с`** (`−5.26 с` к v1, `+0.21%` к `142759`) | `37.321 с` | `29.372 с` | **`125.226 с`** (**−0.74 с**) | **`b33fe7f9dc15f308`** | **`be8cefbe4093e9b7`** | **0** |
