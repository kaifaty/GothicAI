# Архитектурный шаг 1A.2: дожим `ObjVisual`, `MdlVisual` и `Npc` (ленивые компоненты)

Дата: 2026-12-02  
Базовый коммит: `18f4a8092` (после PR #1985).

## 1. Базовая картина (после PR #1985, `lldb`, arm64)

| Структура | Текущий `sizeof` (`18f4a8092`) | Главный остаточный балласт |
|---|---:|---|
| **`ObjVisual`** | **`2 648 B`** | `union` (`2 528 B`): `ObjVisual::Mdl::view` (`MdlVisual` `2 464 B`), `PfxEmitter` (`320 B`), `ObjVisual::Mesh::item` (`ItemView` `240 B`) |
| └ `StaticObj` / `Interactive` | `2 952 B` / `3 616 B` | на `NEWWORLD.ZEN` ~45 000+ статических vob'ов и полей (`M_Mesh`), из которых ~99% не имеют `MdlVisual`, `ItemView` и `PfxEmitter` |
| **`MdlVisual`** | **`2 464 B`** | 5 слотов `ItemAttach` (`sword`/`bow`/`shield`/`ammunition`/`stateItm` = `5 × 264 = 1 320 B`, из которых `ItemView` = `240 B`), плюс `groom` (`144 B`) + `hairV2` (`40 B`) + `rigGait`/`rigGaitNow`/`rigPalette` (`72 B`) = `256 B` (только герой / свои glTF-волосы) |
| **`Npc`** | **`6 960 B`** | `visual` (`2 464 B`), `ragdollDormant` (`160 B`) + `ragdollObjectMatrix` (`64 B`) + `ragdollPose`/`arrowPhysicalPose`/`arrowImpacts`/`arrowPhysics`/`meleeReaction` (`168 B`), `meleeShadowPose` (`136 B`) + `meleeShadowDrawPose`/`meleeShadowMarks` (`48 B`), `meleeAiDodgeTiming`/`meleeParadeTiming` (`2 × 56 B`), `visibilityDiagnostic*` (`64 B`) |

## 2. План дожима (3 пакета)

1. **`ObjVisual` (`2 648 B` → `≤ 360 B`, экономия ещё `~100 MiB` RAM на `NEWWORLD.ZEN`):**
   - `ObjVisual::Mdl::view`: `MdlVisual` → `std::unique_ptr<MdlVisual>` (аллоцируется только при `type == M_Mdl`).
   - `ObjVisual::Mesh::item`: `ItemView` → `std::unique_ptr<ItemView>` (аллоцируется только при `mesh.worldItem == true`).
   - `ObjVisual::pfx`: `PfxEmitter` → `std::unique_ptr<PfxEmitter>` (аллоцируется только при `type == M_Pfx`).
2. **`MdlVisual` (`2 464 B` → `≤ 1 150 B`):**
   - `sword`, `bow`, `shield`, `ammunition`, `stateItm`: хранить `bone`/`boneId` inline (`24 B`), а `ItemView` (`240 B`) — через `std::unique_ptr<ItemView>` (в `LazyItemAttach`, `32 B` вместо `264 B`). Сохраняет точное поведение `dropAmmo()` и `bind(slot, bone)` при пустом `ItemView`.
   - `groom` (`144 B`) + `hairV2` (`40 B`) + `rigGait`/`rigGaitNow`/`rigPalette` (`72 B`) → `std::unique_ptr<GroomRigState>` в `mdlvisual_internal.h`.
3. **`Npc` (`6 960 B` → `≤ 5 000 B`):**
   - `ragdollDormant`, `ragdollObjectMatrix`, `ragdollPose`, `arrowPhysicalPose`, `arrowImpacts`, `arrowPhysics`, `meleeReaction` → `std::unique_ptr<RagdollRuntimeState>` (`-384 B`).
   - `meleeShadowPose`, `meleeShadowDrawPose`, `meleeShadowMarks` → `std::unique_ptr<MeleeShadowState>` (`-176 B`).
   - `meleeAiDodgeTiming`, `meleeParadeTiming`: `std::optional` → `std::unique_ptr` (`-96 B`).
   - `visibilityDiagnosticTime`, `visibilityDiagnosticKey` → `std::unique_ptr<VisibilityDiagState>` (`-56 B`).

## 3. Критерии приёмки

- **Размеры структур (`lldb`):** `ObjVisual ≤ 360 B`, `StaticObj ≤ 680 B`, `Interactive ≤ 1 350 B`, `MdlVisual ≤ 1 150 B`, `Npc ≤ 5 000 B`.
- **Память и CPU (Mac A/B против `18f4a8092`):** заметное дальнейшее снижение `peak_footprint` / `max_rss` (ожидаемо `~100 MiB` на `NEWWORLD.ZEN`), 100% побайтный паритет `day30`, `0` не-тайминговых расхождений в `city`/`tower`/`city_scale`.
- **24-часовой `npc-day-parity` (`dev-ubuntu`):** побайтово идентичные `npc-day.csv` (`b33fe7f9dc15f308`), `npc-day-events.csv` (`be8cefbe4093e9b7`), `0` не-тайминговых расхождений в `npc-day.json`, без деградации `wall_s` против `192.19 с`.
- **Контракты и слои:** `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`, `engine_layers.py` (`+0`), `debt.py`, `scripts/check.py run`.

## 4. Результаты замеров

### 4.1 Размеры структур (`lldb`, `gothic-body-runner`, arm64)

| Структура | Исходно (`57b66e8c5`) | После PR #1985 (`18f4a8092`) | После 1A.2 | Снижение (шаг / суммарно) |
|---|---:|---:|---:|---|
| **`ObjVisual`** | `~16 768 B` | `2 648 B` | **`320 B`** | **`-87.9%` (`8.3×`) / `52.4×`** |
| └ `ObjVisual::Mdl` / `Mesh` | — | `2 528 B` / `432 B` | **`72 B` / `200 B`** | **`-97.2%` / `-53.7%`** |
| **`StaticObj`** | `~17 072 B` | `2 952 B` | **`624 B`** | **`-78.9%` / `27.4×`** |
| **`Interactive`** | `~17 736 B` | `3 616 B` | **`1 288 B`** | **`-64.4%` / `13.8×`** |
| **`MdlVisual`** | `16 584 B` | `2 464 B` | **`1 056 B`** | **`-57.1%` / `15.7×`** |
| **`Npc`** | `23 192 B` | `6 960 B` | **`4 768 B`** | **`-31.5%` / `4.86×`** |

Размеры выделенных ленивых компонентов: `MdlVisual::LazyItemAttach` (`32 B` inline + `ItemView` `240 B` при наличии предмета), `MdlVisual::GroomRigState` (`256 B`), `Npc::RagdollRuntimeState` (`392 B`), `Npc::MeleeShadowState` (`184 B`), `Npc::BodyTraceDiagState` (`136 B`).

### 4.2 Память и CPU: Mac A/B (против `18f4a8092`, 2 перемежающихся прохода)

| Сценарий | `max_rss` (MiB) | `peak_footprint` (MiB) | Суммарно `peak_footprint` от `57b66e8c5` | Паритет |
|---|---:|---:|---:|---|
| `day30` (3726 кадров) | `830.6 → 716.1` (**`-114.4 MiB`**) | `864.3 → 788.3` (**`-76.1 MiB`**) | `1 452.4 → 788.3` (**`-664.1 MiB`, `-45.7%`**) | `npc-day.csv` `2ffbfc2987d0ec49`, `events` `05b2ec40e6a58e1d` (100% байт-в-байт) |
| `city` (241 кадр) | `890.9 → 796.9` (**`-94.0 MiB`**) | `822.9 → 779.1` (**`-43.8 MiB`**) | `1 543.3 → 779.1` (**`-764.2 MiB`, `-49.5%`**) | `0` не-тайминговых расхождений |
| `tower` (241 кадр) | `862.8 → 758.3` (**`-104.5 MiB`**) | `825.5 → 780.2` (**`-45.3 MiB`**) | `1 472.7 → 780.2` (**`-692.5 MiB`, `-47.0%`**) | `0` не-тайминговых расхождений |
| `city_scale` (241 кадр, 2553 NPC) | `938.5 → 818.6` (**`-119.8 MiB`**) | `1 015.6 → 895.2` (**`-120.4 MiB`**) | `1 828.2 → 895.2` (**`-933.0 MiB`, `-51.0%`**) | `0` не-тайминговых расхождений |

### 4.3 24-часовой `npc-day-parity` на `dev-ubuntu` (headless lockstep)

- **Побайтный паритет:** `npc-day.csv` `b33fe7f9dc15f308` == `b33fe7f9dc15f308`, `npc-day-events.csv` `be8cefbe4093e9b7` == `be8cefbe4093e9b7`, `0` не-тайминговых расхождений в `npc-day.json` (`.bench/npc-day-parity-20261202-142759` против `.bench/npc-day-parity-20261202-133140`).
- **Время (24 игровых часа):**
  - `wall_s`: **`192.19 с` → `191.52 с`** (**`-0.35%`**; суммарно от `57b66e8c5`: `195.32 → 191.52 с`, **`-1.95%`**);
  - `npc_simplified_tick_ms`: **`28.94 с` → `28.61 с`** (**`-1.15%`**);
  - `npc_full_tick_ms`: `36.65 с → 36.94 с` (`+0.78%`);
  - `other` (`wall_s - full - simp`): **`126.59 с` → `125.97 с`** (**`-0.49%`**).

### 4.4 Контракты и проверки

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (35 233 assertions), сборка `gothic-placed-items-contract`, `engine-platform-link`, `engine-rpg-link`: pass;
- `scripts/engine_layers.py check --base origin/main`: `+0` (0 файлов слоя `platform`);
- `scripts/debt.py check --base origin/main`: pass;
- `scripts/check.py run`: `27 passed in 1.45s`.
