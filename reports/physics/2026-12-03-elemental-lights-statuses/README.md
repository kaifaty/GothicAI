# Этап 4.5: Динамический свет очагов `ElementalField` и статусы NPC (`StatusEffectSystem`)

Развитие Этапов 3–4 из [`docs/physics-fx-architecture.md`](../../../docs/physics-fx-architecture.md).

## 1. Цель

1. **Динамическое освещение от горящих очагов (`ElementalField::collectFireLights` + `WorldView` + `LightGroup`):**
   - Активные горящие ячейки (`temp >= 0.35`) кластеризуются на CPU в пул до **8** точечных источников огня (минимальный шаг между кластерами `4,5 м`, высота `+68 см` над землёй, дальность `380–860 см`, многочастотное мерцание пламени в тёплом оранжево-янтарном спектре).
   - Источники регистрируются в штатном `LightGroup` с `volScale = 1.35`, поэтому ночной пожар автоматически освещает стены, землю, NPC, плащи `ClothGpu`, дым/пар (`PfxBucket::nearLights`) и объёмный туман (`VolumetricLights`).
   - При пустом поле (`field.empty()`) все источники освобождаются — **0 ламп и 0,000 мс CPU/GPU**.
2. **Встроенные стихийные статусы NPC и героя (`StatusEffectSystem` в `world_elemental.cpp`):**
   - Регистрируются 3 встроенных статуса:
     - `elemental.burn` (`Fire | DoT | Debuff`, снимает `Frost | Wet`, `3 с`, тик `1 с`, `-6 HP/с`);
     - `elemental.chill` (`Frost | Slow | Debuff`, снимает `Fire`, `3,5 с`, скорость `0,68×`, реген выносливости `0,70×`);
     - `elemental.wet` (`Wet`, снимает `Fire`, `4 с`, скорость `0,94×`).
   - При активном поле (`!field.empty()`) `World::tickElemental` проверяет только `player()` и `wobj.npcNearList()` в радиусе 48 м; на пустом поле (вся ваниль и `npc-day-parity`) обход не запускается (`0 мкс`).
   - Статусы автоматически сохраняются/загружаются через штатный `worlds/<WORLD>/status-effects` и видны модам через `SimEventBus`.

## 2. Способ приёмки

1. **Контракты (`gothic-elemental-test`):**
   - Кластеризация огней `ElementalField::collectFireLights` (0 в покое, 1 очаг → 1 свет у центроида, 2 очага через 10 м → 2 света, потолок 8 огней, сброс при тушении/очистке).
   - Полный цикл `StatusEffectSystem` для `elemental.burn` / `elemental.chill` / `elemental.wet` (тик DoT, замедление `0,68×`, взаимное снятие огонь ↔ лёд/вода, истечение таймера).
2. **Живой визуально-геймплейный бенч на Mac Metal (`NEWWORLD.ZEN`, полночь `23:00` на площади рынка Хориниса):**
   - Кадр «до огня» в темноте (`fire_lights: 0`, `burning_npcs: 0`, `chilled_npcs: 0`).
   - Огонь рядом с героем ночью (`elemental fire`): тёплое мерцающее освещение стен, брусчатки и плаща героя (`fire_lights >= 1`, `burning_npcs >= 1`).
   - Переход в зону мороза (`elemental frost`): снятие ожога и наложение `elemental.chill` (`chilled_npcs >= 1`).
   - Очистка поля (`elemental clear`): `fire_lights == 0`.
3. **Интеграция:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, `debt.py check`, `engine_layers.py check`, `scripts/island.sh` на Ryzen, `SCENARIO=load_rewind` на Mac, зелёный CI `tests`.

## 3. Результаты проверок (2026-12-03)

- `gothic-elemental-test`: **96 passed, 0 failed** (включая кластеризацию до 8 огней `ElementalField::collectFireLights`, сброс при очистке и полный цикл статусов `elemental.burn` / `elemental.chill` / `elemental.wet` в `StatusEffectSystem` с DoT, замедлением `0,68×`, взаимным снятием и save/load round-trip).
- `engine-platform-link` (`25` объектов), `engine-rpg-link` (`26` объектов), Engine layer guard (`504 platform / 319 RPG`): чисто.
- Живой ночной бенч в `NEWWORLD.ZEN` (`23:00`, рынок Хориниса, Mac Metal `1280×720`, `.bench-out/elemental-lights-run1/`):
  - До огня: `active_cells = 0`, `fire_lights = 0`, `burning_npcs = 0`, `chilled_npcs = 0`, `tick_us = 0`, `phys_tick_us = 0`.
  - Пожар (`elemental fire`): `active_cells = 93`, **`fire_lights = 3`** (тёплое мерцающее освещение прилавка, стен, брусчатки, доспехов и плаща паладина), **`burning_npcs = 1`**, `chilled_npcs = 0`, `tick_us = 18`.
  - Заморозка (`elemental frost`): `active_cells = 45`, **`fire_lights = 0`**, `burning_npcs = 0`, **`chilled_npcs = 1`** (снятие `elemental.burn`, обледенение плаща и брусчатки), `tick_us = 4`.
  - Очистка (`elemental clear`): `active_cells = 0`, `fire_lights = 0`, `tick_us = 0`, `phys_tick_us = 0`.

![Ночной рынок Хориниса до огня — 0 ламп очага, тёмный прилавок и холодная броня паладина](01_night_before_fire.jpg)

![Пожар ночью — 3 динамических мерцающих источника огня освещают прилавок, стены, доспехи и плащ, наложен elemental.burn](02_night_fire_lights.jpg)

![Заморозка ночью — свет огня снят, elemental.chill снял ожог, брусчатка и плащ покрыты инеем](03_night_frost_chill.jpg)

