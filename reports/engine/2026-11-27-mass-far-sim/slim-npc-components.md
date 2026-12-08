# Архитектурный шаг 1A: разгрузка `Npc`, `MdlVisual`, `MoveAlgo` и `ItemView` (ленивые компоненты)

Дата: 2026-12-02  
Базовый коммит: `57b66e8c5` (после PR #1982).

## 1. Базовая картина (эталон с числами)

Замер размеров структур через DWARF (`lldb`) на `gothic-body-runner` (`57b66e8c5`, arm64):

| Структура | Текущий `sizeof` | На 1 053 NPC (`NEWWORLD`) | На 10 000 NPC |
|---|---:|---:|---:|
| **`Npc`** | **`23 192 B` (22.6 КиБ)** | **23.3 МиБ** | **221.2 МиБ** |
| └ `MdlVisual` | `16 584 B` (71.5% `Npc`) | 16.7 МиБ | 158.2 МиБ |
| └ `MoveAlgo` | `1 960 B` (8.5% `Npc`) | 2.0 МиБ | 18.7 МиБ |
| └ остальные поля `Npc` | `4 648 B` (20.0% `Npc`) | 4.7 МиБ | 44.3 МиБ |
| **`ItemView`** (в каждом `Item` и ×5 в `MdlVisual`) | **`1 040 B`** | ~5.0 МиБ (~5 000 `Item`) | — |

Более **70% `sizeof(Npc)`** занимают 6 холодных inline-подсистем, которые пусты у 95–99.9% NPC и предметов в мире:
1. **`ItemView::effect` (`Effect`, `792 B`)**: встроен в каждый `ItemView` (5 слотов `sword`/`bow`/`shield`/`ammunition`/`stateItm` в `MdlVisual` = `3 960 B` на NPC + в каждом лежащем `Item` мира), хотя визуальный эффект есть меньше чем у 0.1% предметов.
2. **`MdlVisual::pfx` + `MdlVisual::hnpcVisual` (`2 × 816 B = 1 632 B`)**: два встроенных `PfxSlot`/`Effect` на каждого NPC, хотя используются только у магов в касте и NPC со спецэффектом `hnpc->effect`.
3. **`MdlVisual` лицо и речь (`~7 300 B`)**:
   - `FaceState` (`FaceRig` `5 376 B`, `Eyes` `296 B`, `SpeechFace` `224 B`, `SpeechBrows` ×2 `336 B`, `SpeechCues` `136 B`, `cueStarts` `112 B`, `heardRule` `120 B`, `ListenFace` `32 B`, поля речи/настроения `~120 B` ≈ **`6 750 B`**) — нужен только NPC со своей glTF-головой (`FaceProfile`) или в активном озвученном диалоге.
   - `TalkState` (`TalkGestures` `272 B`, `LipSync` `168 B`, `EyeBlink` `80 B`, поля жестов/моргания ≈ **`560 B`**) — нужен только ближним (`AiNormal`) или говорящим NPC, никогда не нужен монстрам и дальним `AiFar2`.
4. **`MdlVisual` колчан (`Quiver` `1 208 B` + `QuiverGround` + телеметрия ≈ `1 300 B`)**: встроен в каждого монстра, овцу, горожанина и мечника, хотя колчан есть только у лучников с луком.
5. **`MoveAlgo::bumpSignal` (`BumpSignal::State` = `1 568 B`, 80% `MoveAlgo`)**: кольцевой буфер на 64 шага, используется только у NPC на `CharacterVirtual` (ближние ~1–5% NPC).
6. **`Npc::walkInterval` (`std::optional<NpcWalkCursor>` = `216 B`) + `Npc` лучник/ручной прицел (`Archer` `112 B` + `ArcherAi` `152 B` + поля ручного прицела ≈ `380 B`)**.

## 2. Как это решается и ловушки

- **Подход:** выделяем каждую из 6 холодных подсистем в отдельный ленивый компонент (`std::unique_ptr<...>`), который аллоцируется ровно в момент первого реального использования и освобождается при очистке (например, `clearQuiver()`, `stopEffect()`).
- **Почему `FaceState` и `TalkState` разделены:** `Npc::tick` вызывает `updateMouth`/`updateGestures`/`updateBlink` для всех ближних `AiNormal` NPC. Отдельный `TalkState` (`~560 B`) позволяет не аллоцировать тяжёлый `FaceState` (`~6 750 B` с `FaceRig`) у обычных `AiNormal` NPC без своей glTF-головы и без активной речи.
- **Ловушки и инварианты:**
  - `MdlVisual` должен оставаться move-only (`MdlVisual(MdlVisual&&) = default` требует полных типов для `std::unique_ptr` либо деструктора/move-операторов в `.cpp` — определяем move-конструктор, move-присваивание и `~MdlVisual()` в `mdlvisual.cpp`, а `~MoveAlgo()` / `~Npc()` уже в `.cpp`).
  - `MdlVisual::quiver()` возвращает `const Quiver&`: при `quiverState == nullptr` возвращаем `static const Quiver empty;` — полная совместимость API без аллокации.
  - `Npc::resetNavigationEpisode()` пересоздаёт `mvAlgo` через `std::destroy_at` / `std::construct_at` — `std::unique_ptr<BumpSignal::State>` корректно освобождается и обнуляется.
  - `ItemView::moveFrom` переносит `std::unique_ptr<Effect>` и обновляет `effect->setMesh(&mesh)` при `effect != nullptr`.
  - Формат сохранений, слои движка (`scripts/engine_layers.py`), поведение `FaceRig`/`Eyes`/`EyeBlink`/`TalkGestures`/`Quiver`/`ItemView`/`BumpSignal`/`Archer` и 24ч детерминизм не меняются ни на байт.
  - Проверить `scripts/debt.py` — вынос структур в отдельные заголовки/внутренние типы не должен увеличивать размер горячих файлов (`npc.h`, `mdlvisual.h`, `mdlvisual.cpp`, `movealgo.cpp`).

## 3. План реализации

1. **`ItemView::effect` → `std::unique_ptr<Effect>`** (`itemview.h`, `itemview.cpp`).
2. **`MdlVisual::pfx` / `hnpcVisual` → `std::unique_ptr<Effect>`** (`mdlvisual.h`, `mdlvisual.cpp`).
3. **`MdlVisual::QuiverState` → `std::unique_ptr<QuiverState>`** (`mdlvisual.h`, `mdlvisual_internal.h`, `mdlvisual.cpp`, `mdlvisual_pose.cpp`, `mdlvisual_quiver.cpp`).
4. **`MdlVisual::FaceState` и `MdlVisual::TalkState` → `std::unique_ptr<...>`** (`mdlvisual.h`, `mdlvisual_internal.h`, `mdlvisual.cpp`, `mdlvisual_listen.cpp`, `mdlvisual_pose.cpp`).
5. **`MoveAlgo::bumpSignal` → `std::unique_ptr<BumpSignal::State>`** (`movealgo.h`, `movealgo.cpp`, `movealgo_bump.cpp`).
6. **`Npc::walkInterval` → `std::unique_ptr<NpcWalkCursor>` и `Npc::RangedState` → `std::unique_ptr<RangedState>`** (`npc.h`, `npc.cpp`, `npc_attack.cpp`, `npc_ranged.cpp`, `npc_societywalk.cpp`, `worldobjects_societywalk.cpp`, `worldobjects_walk.cpp`).

## 4. Критерии приёмки

- **Размеры структур (`lldb`):**
  - `sizeof(Npc)`: `23 192 B` → `≤ 7 500 B` (снижение в `≥ 3×`);
  - `sizeof(MdlVisual)`: `16 584 B` → `≤ 2 800 B`;
  - `sizeof(MoveAlgo)`: `1 960 B` → `≤ 450 B`;
  - `sizeof(ItemView)`: `1 040 B` → `≤ 300 B`.
- **100% побайтный паритет:**
  - `day30` (Mac A/B): побайтово идентичные `npc-day.csv` и `npc-day-events.csv`, `0` не-тайминговых расхождений `FrameProfile` в `day30`, `city`, `tower`, `city_scale`.
  - 24ч `npc-day-parity` (`dev-ubuntu`): побайтово идентичные `npc-day.csv` (`b33fe7f9dc15f308`), `npc-day-events.csv` (`be8cefbe4093e9b7`), `0` не-тайминговых расхождений `npc-day.json`, без деградации `wall_s`.
- **Контракты и слои:**
  - `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-mesh-gltf-test`, `engine-platform-link`, `engine-rpg-link`;
  - `scripts/engine_layers.py check --base origin/main` (`+0`), `scripts/debt.py check --base origin/main`, `scripts/check.py run`.

## 5. Результаты замеров

### 5.1 Размеры структур (`lldb`, `gothic-body-runner`, arm64)

| Структура | До (`57b66e8c5`) | После (`arch/slim-npc-components`) | Изменение |
|---|---:|---:|---:|
| **`Npc`** | `23 192 B` | **`6 960 B`** | **`-70.0%` (`3.33×` меньше)** |
| **`MdlVisual`** | `16 584 B` | **`2 464 B`** | **`-85.1%` (`6.73×` меньше)** |
| **`MoveAlgo`** | `1 960 B` | **`400 B`** | **`-79.6%` (`4.90×` меньше)** |
| **`ItemView`** | `1 040 B` | **`240 B`** | **`-76.9%` (`4.33×` меньше)** |
| `ObjVisual` (побочный эффект: держит `MdlVisual` в `union`) | `~16 768 B` | **`2 648 B`** | **`-84.2%` (`6.33×` меньше)** |
| `StaticObj` / `Interactive` | `~17 072 B` / `~17 736 B` | **`2 952 B` / `3 616 B`** | **`-82.7%` / `-79.6%`** |

Выделенные ленивые компоненты (аллоцируются только при реальном использовании): `MdlVisual::FaceState` (`6 720 B`), `MdlVisual::TalkState` (`552 B`), `MdlVisual::QuiverState` (`1 296 B`), `Npc::RangedState` (`360 B`), `ItemView::effect` / `MdlVisual::pfx` / `hnpcVisual` (`Effect`), `MoveAlgo::bumpSignal` (`BumpSignal::State`), `Npc::walkInterval` (`NpcWalkCursor`).

> Побочный фикс скрытого UB: в `WorldObjects::finishWalkInterval` старый код делал `npc.walkInterval.reset()` до `npc.implSetPosition(...)` и `npc.physic.setWalkCursor(nullptr)` — со старым `std::optional` память оставалась внутри `Npc`, а с `std::unique_ptr` блок освобождался раньше снятия указателя. Исправлено через `auto cursor = std::move(npc.walkInterval);` (курсор живёт до возврата функции, после `setWalkCursor(nullptr)`) и обнуление курсора в `Npc::~Npc()`.

### 5.2 Память и CPU: Mac A/B (против `57b66e8c5`, 2 перемежающихся прохода)

За счёт того, что `ObjVisual` включает `MdlVisual` в свой `union`, разгрузка `MdlVisual` на `-14 120 B` автоматически уменьшила память всех ~45 000+ статических vob'ов, полей и интерактивов `NEWWORLD.ZEN`:

| Сценарий | `peak_footprint` (MiB) | `max_rss` (MiB) | `world_logic` med (чистый p1 / среднее) | `npc_simplified_tick` med (p1 / среднее) | Паритет |
|---|---:|---:|---:|---:|---|
| `day30` (3726 кадров) | `1 452.4 → 858.3` (**`-594.1 MiB`, `-40.9%`**) | `1 347.3 → 799.0` (`-548.2 MiB`) | `-3.1%` / **`-4.3%`** (`471.5 → 451.2 мкс`) | `-6.1%` / **`-7.6%`** (`210.7 → 194.8 мкс`) | `npc-day.csv` `2ffbfc2987d0ec49`, `events` `05b2ec40e6a58e1d` (100% байт-в-байт) |
| `city` (241 кадр) | `1 543.3 → 819.9` (**`-723.5 MiB`, `-46.9%`**) | `1 298.7 → 783.4` (`-515.3 MiB`) | **`-6.8%`** (`1 254.0 → 1 168.2 мкс`) | **`-13.9%`** (`611.2 → 526.2 мкс`) | `0` не-тайминговых расхождений |
| `tower` (241 кадр) | `1 472.7 → 849.4` (**`-623.3 MiB`, `-42.3%`**) | `1 161.1 → 824.4` (`-336.7 MiB`) | **`-19.0%`** (`973.2 → 788.5 мкс`) | **`-19.3%`** (`527.4 → 425.4 мкс`) | `0` не-тайминговых расхождений |
| `city_scale` (241 кадр, 2553 NPC) | `1 828.2 → 1 062.6` (**`-765.6 MiB`, `-41.9%`**) | `1 592.8 → 827.1` (`-765.7 MiB`) | **`-2.2%`** (`5 982.6 → 5 851.3 мкс`) | **`-2.9%`** (`4 315.4 → 4 191.2 мкс`) | `0` не-тайминговых расхождений |

### 5.3 24-часовой `npc-day-parity` на `dev-ubuntu` (headless lockstep)

- **Побайтный паритет:** `npc-day.csv` `b33fe7f9dc15f308` == `b33fe7f9dc15f308`, `npc-day-events.csv` `be8cefbe4093e9b7` == `be8cefbe4093e9b7`, `0` не-тайминговых расхождений в `npc-day.json` (`.bench/npc-day-parity-20261202-133140` против `.bench/npc-day-parity-20261202-121323`).
- **Время (24 игровых часа):**
  - `wall_s`: **`195.32 с` → `192.19 с`** (`-3.13 с`, **`-1.60%`**);
  - `npc_full_tick_ms`: **`37.43 с` → `36.65 с`** (**`-2.07%`**);
  - `npc_simplified_tick_ms`: **`29.19 с` → `28.94 с`** (**`-0.85%`**);
  - `other` (`wall_s - full - simp`): **`128.70 с` → `126.59 с`** (**`-1.64%`**).

### 5.4 Контракты и проверки

- `gothic-physics-contract`: pass;
- `gothic-archery-contract`: pass;
- `gothic-render-rig-test`: 35 233 assertions passed;
- `engine-platform-link`, `engine-rpg-link`: pass (26 mixed runtime objects checked);
- `scripts/engine_layers.py check --base origin/main`: `+0` (0 файлов слоя `platform` изменено);
- `scripts/debt.py check --base origin/main`: pass (горячие файлы не выросли);
- `scripts/check.py run`: `27 passed in 3.60s`.

> Идея для последующего шага: в `ObjVisual::Mdl` (`objvisual.h`) поле `MdlVisual view` всё ещё лежит внутри `union` (`2 464 B` на каждый статичный камень/колосья); вынос `ObjVisual::Mdl::view` в `std::unique_ptr<MdlVisual>` уберёт оставшиеся `~2.3 КиБ × 45 000 ≈ 100 MiB` у не-скелетных vob'ов.
