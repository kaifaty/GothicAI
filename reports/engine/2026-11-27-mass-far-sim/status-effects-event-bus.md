# Архитектурный шаг 3B: разрежённая система статус-эффектов (`StatusEffectSystem`) и типизированная шина событий (`SimEventBus`)

Дата: 2026-12-02  
Базовый коммит: `17a0d5443` (после PR #1985, #1988, #1993, #1997, #2000).

## 1. Контекст и пробел в архитектуре

После шагов 1A–3A в движке есть лёгкие сущности `Npc`/`ObjVisual`, SoA-таблицы `NpcSpatialTable`, параллельный lock-free pre-pass движения и единый событийный планировщик `WorldScheduler` (`15.4×` быстрее `std::set` на 1M таймеров). Однако при добавлении новых игровых механик (горение, обморожение, намокание, яд, кровотечение, баффы/дебаффы скорости/урона/брони/стамины, реакции стихий, подписки модов и ИИ) в движке до сих пор отсутствуют два базовых слоя:

1. **Единая разрежённая система статус-эффектов и модификаторов:** сейчас эффекты либо зашиваются вручную в Daedalus ZS-состояния, либо добавляют поля прямо в `Npc` и покадровые проверки. При цели **1 000 000 NPC на 120 FPS** любое поле на `Npc` умножается на миллион, а покадровый обход `for (auto& npc : npcArr)` неприемлем.
2. **Типизированная шина событий симуляции (`SimEventBus`):** точки вроде урона (`npc_damage.cpp`), смерти и жизненного цикла NPC разрозненно вызывают `SimHooks`, `ModHost` и восприятия; новым механикам некуда подписываться без правки горячих функций ядра.

## 2. Как это решается и ловушки

### Часть A: `SimEventBus` (`common/world/simeventbus.{h,cpp}`, слой `rpg`)
- Типизированные каналы событий:
  - `DamageAppliedEvent` (`victim`, `attacker`, `amount`, `spellId`, `critical`, `killed`, `unconscious`, `tick`);
  - `StatusChangedEvent` (`target`, `source`, `statusId`, `tagMask`, `stacks`, `kind`, `tick`);
  - `NpcLifecycleEvent` (`npc`, `kind: Spawned | Died | Unconscious | Destroyed`, `tick`).
- **Нулевая цена без подписчиков:** каждый канал проверяет `has*Listeners()` (`!listeners.empty()` — один предсказуемый переход `~0.3 нс`, ноль аллокаций).
- **Ловушка 1 — подписка/отписка во время `emit`:** при активном `dispatchDepth > 0` отписка помечает запись tombstoned (`active = false`), а уплотнение вектора выполняется после выхода из внешнего `emit`; новые подписчики получают индекс после текущей границы итерации.

### Часть B: Разрежённая `StatusEffectSystem` (`common/world/statuseffects.{h,cpp}`, слой `rpg`)
- **0 байт на `Npc` в покое и 0 нс/кадр для незатронутых NPC:**
  - На `Npc` добавляется только 1 `bool hasStatusEffectsFlag = false` (укладывается в существующий padding булевых полей — `+0 B` к `sizeof(Npc)`).
  - Состояние активных статусов хранится разрежённо в `WorldObjects` (`std::unordered_map<Npc*, ActorState>`) только для NPC с ≥ 1 активным эффектом.
  - Агрегированные модификаторы (`StatusModifiers`: `damageOutgoingScale`, `damageIncomingScale`, `moveSpeedScale`, `staminaRegenScale`, `armorFlat`) кэшируются в `ActorState::cached` и пересчитываются только при наложении/стаке/снятии/истечении — чтение в бою/ходьбе/стамине за **O(1)**.
- **100% событийное исполнение на `WorldScheduler`:**
  - Истечение длительности (`durationMs`) и периодические тики (`tickIntervalMs` для DOT/HoT и пользовательских `onTick`) планируются напрямую в `WorldScheduler` (`IndexedDeadlineHeap`) — **ноль покадрового сканирования** даже при 100k–1M NPC.
- **Декларативные теги и взаимодействия стихий (`StatusTag : uint32_t`):**
  - Битовая маска тегов (`Buff`, `Debuff`, `Fire`, `Frost`, `Poison`, `Bleed`, `Wet`, `Electric`, `Stun`, `Slow`, `Haste`, `Shield`, `DoT`, `HoT`, `Magic`, `Alchemy`).
  - `blockedByTags` (иммунитет, например `Wet` блокирует `Fire`) и `dispelsTags` (автоснятие при наложении, например `Wet` тушит `Fire`, `Fire` снимает `Frost`).
  - 4 политики стакания: `Refresh`, `Stack` (до `maxStacks`), `ReplaceStrongest`, `Independent`.
- **Ловушка 2 — висячие таймеры при удалении `Npc`:**
  - `Npc::~Npc()` при `hasStatusEffectsFlag == true` вызывает `owner.statuses().forget(*this)`, отменяя все handle в `WorldScheduler` и очищая запись.
- **Ловушка 3 — строгий побайтный паритет 24 ч:**
  - Все точки интеграции (`evaluateCombatHit` в `npc_damage.cpp`, `MoveAlgo::animMoveSpeed`, `Npc::tickMeleeStamina`) защищены проверкой `if (hasStatusEffects())` (для ванильных NPC без статусов выполняется 0 новых вычислений, save/load ничего не пишет при пустом хранилище).

## 3. План реализации

1. `OpenGothic/common/world/simeventbus.{h,cpp}` — типизированная реентерабельная шина событий.
2. `OpenGothic/common/world/statuseffects.{h,cpp}` — декларативный реестр `StatusDef`, разрежённое хранилище, теговые взаимодействия, планирование на `WorldScheduler`, кэш `StatusModifiers`, `forget(Npc&)`.
3. Интеграция в `WorldObjects` / `World` (`World::events()`, `World::statuses()`), `Npc` (`hasStatusEffects()`, `~Npc()`), `npc_damage.cpp`, `movealgo.cpp`, `meleestamina.{h,cpp}` + `npc_melee_moves.cpp`.
4. Контракт `gothic-mechanics-contract` (`OpenGothic/tests/mechanics_contract.cpp`): полная проверка `SimEventBus`, всех 4 политик стакания, теговых взаимодействий стихий, DOT/HoT, `forget`, модификаторов и масштабный тест `100k` незатронутых NPC + `1k` активных статусов.

## 4. Критерии приёмки

- **100% побайтный паритет:**
  - Mac A/B (`day30`, `city`, `tower`, `city_scale`): `0` нетайминговых расхождений `FrameProfile`, байт-в-байт `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`), без регрессии `world_logic_ns`.
  - 24ч `npc-day-parity` (`dev-ubuntu`): байт-в-байт `npc-day.csv` (`5dcf93ad69210be0`) и `npc-day-events.csv` (`7c700f8a7530de76`).
- **Контракты и слои:** `gothic-mechanics-contract`, `gothic-scheduler-contract`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`, `debt.py`, `engine_layers.py` (`+0`), `commit_identity.py`, `scripts/check.py run --all`.

## 5. Результаты замеров

### Контракт и масштабный тест (`gothic-mechanics-contract`)

- **Шина событий `SimEventBus`:** нулевой быстрый путь без подписчиков, реентерабельная отписка (`tombstone`) и подписка внутри коллбека без двойного/лишнего срабатывания.
- **Статусы и взаимодействия стихий (`StatusEffectSystem` на `WorldScheduler`):**
  - Все 4 политики стакания (`Refresh`, `Stack` до `maxStacks`, `ReplaceStrongest`, `Independent`);
  - Автоснятие (`dispelsTags`: `Fire` снимает `Frost`, `Wet` тушит `Fire`) и иммунитет (`blockedByTags`: `Wet` блокирует повторное `Fire`);
  - Периодические DOT-тики по `WorldScheduler`, кэширование `StatusModifiers` (`damageOutgoingScale`, `damageIncomingScale`, `moveSpeedScale`, `staminaRegenScale`, `armorFlat`), сброс флага `hasStatusEffects()` при истечении последнего эффекта и безопасная отмена всех таймеров при `forget(Npc*)`.
- **Масштабный замер (мир на 100 000 NPC, 1 000 активных `poison` DOT × 620 кадров @ 120 FPS, `9 000` тиков):**
  - Наложение 1 000 статусов: **`0.21 мс`**;
  - Все 620 кадров (5 с симуляции @ 120 FPS): **`1.04 мс` суммарно = `1.68 мкс/кадр`** (`0.02%` от бюджета 8.33 мс);
  - 99 000 незатронутых NPC: **`0` байт в хранилище, `0 нс/кадр`**.

### Паритет Mac `day30` и 24 ч `npc-day-parity` (`dev-ubuntu`)

- **Mac `day30` (3726 кадров, `--game-parity`, `lockstep`):** `0` нетайминговых расхождений `FrameProfile`, **100% байт-в-байт** (`npc-day.csv = 2ffbfc2987d0ec49`, `npc-day-events.csv = 05b2ec40e6a58e1d`).
- **24 ч `npc-day-parity` (`dev-ubuntu`, 6 vCPU):**
  - `wall_s`: `191.36 s` (`main` `17a0d5443`) → **`191.24 s`** (`230002`, `npc_full_tick_ms 37 625 → 37 356 ms`, `npc_simplified_tick_ms 29 022 → 28 659 ms`);
  - **100% байт-в-байт:** `npc-day.csv = 5dcf93ad69210be0`, `npc-day-events.csv = 7c700f8a7530de76`.

### Контракты и стражи

- `gothic-mechanics-contract`, `gothic-scheduler-contract`, `gothic-workers-test` (`9`), `gothic-archery-contract`, `gothic-render-rig-test` (`38 233`), `gothic-physics-contract`, `engine-platform-link`, `engine-rpg-link` — все зелёные.
- `debt.py`, `engine_layers.py` (`2 → 2 (+0)`, `0` файлов платформы у VM), `commit_identity.py`, `scripts/check.py run --all` (`57 passed`).
