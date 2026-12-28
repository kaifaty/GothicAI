# Поэтапный план реализации Phase M6 (`full-mod-rails`): SDK v3.0, JSON Schema, диагностика патчей, `mod reload --data`, 65-костный риг и документация

Дата: 2026-12-09  
Срез кодовой базы: `origin/main` (`8d504a915`)  
Статус: **утверждён пользователем; M6a влита (`#2187`), M6b в работе**  
Связанные документы: [План рефакторинга](README.md), [Руководство по моддингу](../../../docs/modding.md), [Справочник SDK (текущий)](../../../sdk/v1/llms.txt), [RPG-движок поверх модкита](../2026-11-30-standalone-rpg-engine/README.md), [Разделяемые glTF-анимации](../2026-12-01-shared-gltf-animations/README.md).

---

## 1. Аудит актуального состояния (`8d504a915`, `m5d-native-v3`, `day30`)

На срезе `origin/main` (`8d504a915`) завершены все этапы перевода ресурсов и логики на общие рельсы модов (`Phase M1–M5d`) и закрыт накопленный технический долг ревью (`#2174`, `#2175`).

### 1.1 Влитые волны и состояние `origin/main` (`8d504a915`)

| Волна / PR | Коммит | Что влито и чем закреплено |
|---|---|---|
| **Phase M1** (PR `#2095`) | `990784a69`, `d160ab0f7` | Единый стек медиа/системных ассетов в `Resources::contentDirs()` / `modDataDirs()` (`sfx.d/`, `music.d/`, `vfx.d/`, `particles.d/`, `cameras.json`, `fight_ai.json`, `fonts/`, `.gvideo`), удаление `libdmusic` и `bink` из игрового рантайма, `gothic-modkit-assets-contract` (`check-modkit-assets`). |
| **Phase M2** (PR `#2100`) | `7c8066b09` | Экспорт корневого пакета `base_gothic`, 17+ доменов `ContentRegistry`, канонические алиасы `gothic:*` ↔ `base_gothic:*`, Data Stage Pass 2 `patches/*.json` с `PatchProvenanceRecord` и бейджем в `ModHub`, совместимость сохранений `v57–v59`, `0` нарушений `engine_layers.py`, `gothic-modkit-patches-contract` (`check-modkit-patches`). |
| **Phase M3** (PR `#2121`) | `3834271e7`, `7549879b5` | Декларативные `ui/*.json` (`ui_screens`, `ui_themes`), `SystemScreens`/`SystemHud`, базовый слой `assets/engine-core/ui/*.json`, исключение `MENU.DAT` из рантайма, `gothic-modkit-ui-contract` (`check-modkit-ui`). |
| **Phase M4** (PR `#2132`) | `c2f68df50`, `d7e9e8fe2` | Расширение `WorldPack` (`server/src/gothic_ai/worldpack.py`) на оверлеи `ai/*.json`, отвязка `ai_bridge` (`bridge → gothic = 0`), `server/tests/test_worldpack.py`. |
| **Phase M5a** (PR `#2150`) | `0932c68ec`, `b3dfc3b3c` | Декларативные эффекты предметов/рун/заклинаний/статусов (`rpg_effects.{h,cpp}`, `modhost_effects.cpp`), мульти-скрипты `base_gothic/scripts/{items,spells}.luau`, пер-ID индексация хуков, `≤ 0,25 мс` read-only `spell.mana`, `gothic-modkit-m5a-contract` (`check-modkit-m5a`). |
| **Phase M5b** (PR `#2160`) | `d52c5d211` | Декларативные `rules` (`combat_formula`, `progression`, `trade`, `crime`, `transfer`) и `factions`/`guilds` (`guild_config`, 66 `guilds`, `attitudes`, `monster_attitudes`), `RpgRules` (`rpg_rules.{h,cpp}`), `FlagTradeQuoteHook` (`≤ 0,25 мс`), `gothic-modkit-m5b-contract` (`check-modkit-m5b`). |
| **Phase M5c** (PR `#2167`) | `8062a518a` | Табличный C++-автомат распорядков и активностей `RpgRoutineRuntime` (`rpg_routines.{h,cpp}`), `scheme_bodystates`, `perception_ranges`, хуки `routine.enter`/`routine.exit`, `gothic-modkit-m5c-contract` (`check-modkit-m5c`). |
| **X-SOMA M0** (PR `#2169`) | `da625500b` | Нативные X-SOMA сайдкары, оверлеи `upper_body`, приоритет X-SOMA в `SkeletonProfile::detect`, `gothic-xsoma-anim-migration-test` (`check-xsoma-anim-migration`). |
| **Phase M5d** (PR `#2171`) | `bd40d0e34` | Декларативные `quests`, `dialogs` (`choices`, `actions`), `chapters`, `triggers`, `RpgStoryRuntime` (`rpg_story.{h,cpp}`, `rpg_story_host.cpp`), хуки `dialog.{can_show,choices,exec}`/`chapter.enter`/`trigger.fire`/`quest.changed`, `query.{chapter,flag,knows_dialog,string}`, `tx:{set_flag,add_flag,set_chapter,mark_dialog_known,fire_trigger,play_dialog_line}`, `gothic-modkit-m5d-contract` (`check-modkit-m5d`). |
| **Долг M2–M5d** (PR `#2174`, `#2175`) | `459b9cf23`, `8d504a915` | Закрытие `#2113, #2124, #2151, #2163, #2168, #2173` (включая общий guard `ModHost::inChapterEnterHook`, очистку граничных случаев M5b/M5c/M5d). |

---

### 1.2 Аудит по блокам Phase M6 (выявленные расхождения и пробелы)

#### Блок 1 — Единый SDK v3.0, биндинги Luau, JSON Schema и валидация
1. **Рассинхрон каталога `sdk/`, `sdkschema.h` и `mod_runner.cpp`:**
   - В репозитории существует только `sdk/v1/` (`sdk/v1/gothic_sdk.d.luau`, `sdk/v1/api-v1.md`, `sdk/v1/llms.txt`); каталогов `sdk/v2/` и `sdk/v3/` нет.
   - В `Jivat/common/modkit/sdkschema.h` задано `SdkSchema::ApiVersion = "2.0.0"`, а `Jivat/tools/mod_runner.cpp:48` при `--export-sdk <dir>` жёстко пишет `api-v1.md`.
   - **Критическое расхождение SSOT:** в M5c/M5d файл `sdk/v1/gothic_sdk.d.luau` редактировался вручную (строки `344–407`, `413`, `457–460`: `RoutineLifecycleCtx`, `DialogCanShowCtx`, `DialogChoicesCtx`, `DialogExecCtx`, `ChapterEnterCtx`, `TriggerFireCtx`, `routine.enter/exit`, `dialog.choices/exec`, `chapter.enter`, `trigger.fire`, `query.{chapter,flag,knows_dialog,string}`, `tx:{set_chapter,mark_dialog_known,fire_trigger,play_dialog_line}` — при этом даже в ручных правках `sdk/v1/gothic_sdk.d.luau` часть новых `tx:*` методов ещё отсутствует). `Jivat/common/modkit/sdkschema.h` при этом не обновлялся: запуск `python3 scripts/gothic_mod.py sdk-export sdk/v1` сейчас **перезапишет и сотрёт** декларации M5c/M5d.
   - **Биндинги рантайма, отсутствующие одновременно и в `sdkschema.h`, и в `sdk/v1/gothic_sdk.d.luau`:**
     - `Jivat/common/modkit/modhost_status.cpp`: глобальная таблица `status` (`register`, `apply`, `remove`, `dispel`, `has`, `has_tag`, `stacks`, `modifiers`), `tx:dispel_status`, таймеры `timers.every(interval_ms, fn)` и `timers.cancel(timer_id)`, события `status.changed`, `sim.damage`, `sim.npc_lifecycle`;
     - `Jivat/common/modkit/modtransaction.cpp:882-903,967`: события `modkit:npc_spawned` и `quest.changed` (в `sdkschema.h:494` есть только `modkit:quest_changed`; события `modkit:setting_changed` и `modkit:hotkey` описаны в секциях `ui.*` `sdkschema.h:530,533`, но пропущены в общем списке `events.on`).
2. **Расхождение версий в документации:**
   - `docs/modding.md` начинается с `# Моддинг GothicAI (SDK v1.4)` и примера `"sdk_api": "^1.4"`, хотя в строке 7 упоминает 21+ домен и `SDK v1.4.0 / v2.0`, а в тексте перечисляет M1–M5d.
   - `sdk/v1/llms.txt` в заголовке указывает `SDK v2.0.0`, в строке 52 — `"sdk_api": "^1.4"`, в строке 169 — `SDK v1.4.0`, в строке 228 — `Mod-UI v1.4`; не документирует M1 медиа-домены (`sfx`, `music`, `vfx`, `cameras`, `fight_ai`), M2 домены (`trades`, `trophies`, `placements`, `routines`, `activities`, `strings`, `ou`, `svm`), M3 (`ui/*`), M4 (`ai/*`) и API M5a–M5d (`status.*`, `bridge.*`, `routine.*`, `dialog.*`, `chapter.*`, `trigger.*`).
   - `.agents/skills/modding/SKILL.md` и `mods/AGENTS.md` по-прежнему ссылаются на `SDK v1.4` и `sdk/v1/`.
3. **Ограничение проверки `sdk_api`:**
   - `scripts/gothic_mod.py:32`: `SDK_API_RE = re.compile(r"^\^?[12](?:\.\d+){1,2}$")` отклоняет `"3.0"` и `"^3.0"`; `cmd_new` (`gothic_mod.py:198`) генерирует `"sdk_api": "1.0.0"`.
   - `launcher/core/src/gothic_launcher/mods.py:29`: аналогичный `SDK_API_RE = re.compile(r"^\^?[12](?:\.\d+){1,2}$")` отклоняет `3.x`.
   - `Jivat/common/modkit/contentregistry.cpp:678-679`: `parseManifestJson` считывает `sdk_api` без проверки допустимости мажорной версии (`1.x/2.x/3.x` против `>= 4.x` или невалидного формата).
   - Текущие пакеты используют разные версии: `mods/examples/{ember_smithing,guild_renown,faulty_listener}` — `"1.0.0"`, `{ember_combat,forge_trial,empty_game}` — `"^1.0"`, `ashvale_demo`, `assets/engine-core/mod.json` и `m5d-native-v3/mod.json` (`base_gothic`) — `"^2.0"`. Обратная совместимость с `1.x` и `2.x` обязательна.
4. **Неполнота `gothic-mod validate` и CI `mods-catalog.yml`:**
   - `scripts/gothic_mod.py:113-124` (`validate_mod_dir_python`) проверяет только 10 секций (`items`, `recipes`, `quests`, `dialogs`, `factions`, `worlds`, `npcs`, `mobs`, `spells`, `statuses`) на regex `id` + `isinstance(payload["rules"], dict)`.
   - Нет JSON Schema (Draft 2020-12) и структурной валидации для остальных доменов `ContentRegistry` (`chapters`, `triggers`, `guilds`/`guild_config`/`attitudes`/`monster_attitudes`, `trades`, `trophies`, `placements`, `routines`, `activities`/`scheme_bodystates`/`perception_ranges`, `strings`, `ou`, `svm`), `patches/*.json`, `ui/*.json` (`ui_screens`/`screens`, `ui_themes`/`themes`, рекурсивный `UiNode`), M1 таблиц (`sfx`, `music`, `visualfx`, `particles`, `cameras`, `fight_ai`, `meshes`, `materials`, `fonts`), `ai/*.json` (`WorldPack`), а также самого `mod.json`.
   - `.github/workflows/mods-catalog.yml` гоняет только `validate-catalog`, `build_ashvale_world.py --stage-catalog --python-only`, `pack-catalog` и `verify`, не вызывая `gothic-mod validate` на `mods/examples/*` и staged `ashvale_demo` и не проверяя актуальность схем `sdk/v3/`.

#### Блок 2 — Диагностика `patchProvenance` (Mod Hub + Launcher) и ускоренный `mod reload --data`
1. **In-Game Mod Hub (`Jivat/common/modkit/modhub.cpp`):**
   - `ContentRegistry` (`contentregistry.h:274-275,363-364`, `contentregistry.cpp:1974-2004`, `modv2_domains.h:174-182`) уже собирает `patchHistoryLog` и `patchConflicts()` через `recordPatchField()` с детектором перекрытий `fieldsConflict` / `isFieldPrefixConflict` (`contentregistry.cpp:504-514`).
   - В `modhub.cpp:658-706, 844-892, 1024-1072` ветка `if(!conflicts.empty()) { ... } else if(!history.empty()) { ... }` **полностью скрывает** журнал `Patch Provenance`, как только появляется хотя бы 1 конфликт; вывод жёстко обрезан (`8` конфликтов / `6` строк истории) без пагинации, фильтров по домену/моду и детальной карточки (`order`, `op`, `domain`, `previousModId -> modId`). При проектировании отдельной вкладки/подвида необходимо учитывать жёсткие лимиты `UiLimits` (`Jivat/common/modkit/modui.h:16-48`: `MaxPanelNodes = 96`, `MaxListItems = 48`).
2. **Лаунчер (`launcher/core/src/gothic_launcher/mods.py`, `ModsPanel.svelte`):**
   - `inspect_mods()` проверяет только метаданные `mod.json` (`dependencies`, `conflicts`, `sdk_api`, `kind`), не читает `patches/*.json` и не передаёт в `ModInventory` / `ModsPanel.svelte` сведения о затронутых полях (`patch_provenance`) и межмодовых конфликтах патчей (`patch_conflicts`).
   - Поскольку лаунчер работает офлайн (без запуска `Gothic2Notr`), `mods.py` нужен детерминированный статический анализатор Pass 2 поверх включённых модов (и опционального активного профиля игры `base_gothic`/`ashvale_demo`), повторяющий правила C++ `ContentRegistry` (`canonicalAliasId`, разворачивание `merge`/`set`, `remove` → `*`, `disable` → `disabled`, `add_ingredient`/`remove_ingredient`, синглтоны `rules`/`guilds` и `isFieldPrefixConflict`).
3. **Горячая перезагрузка `mod reload --data` vs `--full`:**
   - Сейчас `Jivat/common/marvin.cpp:69,372-387` (`C_ModReload`) вызывает только `mh->reloadScripts(report)` (`Jivat/common/modkit/modhost.cpp:1041-1083`) и `Gothic::inst().onModCatalogChanged()`.
   - `ModHost::reloadScripts` пересоздаёт только `lua_State` и переисполняет `scripts/*.luau`, но **не перечитывает** `data/*.json`, `patches/*.json`, `ui/*.json` (`Gothic::refreshFrontendUi()`), `strings`/`ou`/`svm`, M1 таблицы (`SoundDefinitions`, `MusicDefinitions`, `ParticlesDefinitions`, `VisualFxDefinitions`, `CameraDefinitions`, `FightAi`) и не различает режимы `--data` и `--full`.
   - Живые сущности `World` (`Npc`, `Item`, `Inventory`) хранят числовые `uint32_t runtimeId` (`itemIdByRuntime`, `npcIdByRuntime`, `spellIdByRuntime`), поэтому `mod reload --data` обязан обновлять `ContentRegistry` с **сохранением прежних `runtimeId`** для уже загруженных ID и явно отправлять в `--full` при добавлении новых миров или структурных изменениях геометрии.

#### Блок 3 — Опциональный 65-костный UE/MPFB-риг и расширенный CC0-набор анимаций (`engine-core`)
1. **Текущий базовый риг `assets/engine-core/animations/humanoid_base.json`:**
   - Генерируется детерминированно скриптом `scripts/build_engine_core_assets.py:368-817` (`format: 1`, `"license": "CC0 1.0"`, `28.4 KiB`).
   - Содержит **24 кости** (`root`, `pelvis`, `spine_01..03`, `neck_01`, `head`, `clavicle_{l,r}`, `upperarm_{l,r}`, `lowerarm_{l,r}`, `hand_{l,r}`, `ZS_RIGHTHAND`, `thigh_{l,r}`, `calf_{l,r}`, `foot_{l,r}`, `ball_{l,r}`) и **19 клипов**: `S_RUN`, `S_WALKL`, `S_RUNL`, `S_JUMP`, `S_FALLDN`, `S_1HATTACK`, `T_1HATTACKL`, `T_1HATTACKR`, `T_1HPARADE_0`, `T_1HJUMPB`, `T_1HDASHL`, `T_1HDASHR`, `T_1HDASHF`, `T_STUMBLE`, `T_STUMBLEB`, `T_DEAD`, `S_DEAD`, `T_DIALOGGESTURE_01`, `T_DIALOGGESTURE_02`.
2. **Что отсутствует относительно цели Phase R5 / M6:**
   - В `character-tool/src/character_tool/body/rig_parts.py` уже зафиксирован эталонный MPFB `game_engine` 53-костный скелет + 12 костей скручивания `TWISTS` (`upperarm_twist_01/02_{l,r}`, `lowerarm_twist_01/02_{l,r}`, `thigh_twist_01/02_{l,r}` = **65 костей**), но в `assets/engine-core/animations/` пока нет опционального 65-костного эталонного пакета с 30 фалангами пальцев (`thumb/index/middle/ring/pinky_01..03_{l,r}`), сокетами `ZS_*` и 12 twist-костями.
   - `Jivat/common/graphics/mesh/skeletonprofile.{h,cpp}` распознаёт 46 `BoneRole`, но имеет лишь по одной общей роли кисти пальцев (`LeftFinger`, `RightFinger`) и не выделяет индивидуальные фаланги пальцев и twist-кости; `AnimRetarget::retargetClip` (`Jivat/common/graphics/mesh/animretarget.cpp:1105-1114`) не выполняет аналитический перенос twist-костей по коэффициентам `rig_parts.py` `TWISTS` (`-1.0 / -0.5 / +0.5 / +1.0`).
   - В `humanoid_base.json` не хватает расширенного базового Action-RPG набора CC0 (шаг вперёд/назад `S_WALK`/`S_WALKBL`, отскок назад `T_1HDASHB`, стойки и атаки `2H`/кулаками/луком/магией, крадучись, сидение и дополнительные жесты).
   - Правки `skeletonprofile.*`, `animretarget.*`, `resources_anim.cpp` затрагивают слой `platform`, поэтому требуют полного прогона `engine-platform-link`, `scripts/island.sh`, `check-gltf-skin`, `check-xsoma-anim-migration` и подтверждения нулевого влияния на X-SOMA M0 и G2 `BIP01`.

---

### 1.3 Проверенная инвентаризация `m5d-native-v3` и эталона `day30`

1. **Нативная база G2 M5d (`/Volumes/DevSSD/Dev/cache/gothic-ai/base/m5d-native-v3`):**
   - `mod.json`: `id = "base_gothic"`, `version = "1.0.0"`, `kind = "game"`, `sdk_api = "^2.0"`, `state_schema = 1`, `game = { title: "Gothic II", entry_world: "NEWWORLD.ZEN", start_waypoint: "START", player_archetype: "base_gothic:pc_hero", rules: "data/rules.json", ai_pack: "ai" }`, `scripts = ["scripts/items.luau", "scripts/spells.luau"]`, `patches = []`.
   - `data/*.json` (**21 файл**):
     - `activities.json` (`activities`: 91, `scheme_bodystates`: 22), `chapters.json` (6), `dialogs.json` (4139), `factions.json` (`factions`: 8, `guild_config`: 9, `guilds`: 66, `attitudes`: 223, `monster_attitudes`: 1932), `items.json` (897), `mobs.json` (0), `npcs.json` (1002), `ou.json` (20826), `placements.json` (2517), `quests.json` (227), `recipes.json` (0), `routines.json` (1156), `rules.json` (9 ключей), `spells.json` (89), `statuses.json` (11), `strings.json` (652), `svm.json` (4700), `trades.json` (50), `triggers.json` (64), `trophies.json` (97), `worlds.json` (4).
   - `ui/*.json` (**7 файлов**): `chapter.json`, `dialog.json`, `document.json`, `hud.json`, `inventory.json`, `menus.json` (`ui_screens`), `themes.json` (`ui_themes`).
   - `ai/*.json` (**13 файлов**): `bandit_bounty.json`, `characters.json`, `communities.json`, `far_fight.json`, `gates.json`, `lore.json`, `places.json`, `prompts.json`, `quest_rewards.json`, `stash.json`, `svm_events.json`, `voices.json`, `world.json`.
   - **Служебные/кэш-артефакты базы (не часть мод-схемы):** `base.json`, `base-files.json`, `definitions/`, `outputunits/`, `sources/`, `storygraph/`, `content/{audio,fonts,meshes,models,music,textures,worlds,zen}`. Валидатор M6b обязан явно игнорировать эти служебные каталоги и файлы при проверке распакованной базы `base_gothic`.
2. **Эталон `day30` и паритет симуляции:**
   - Зафиксированный в git сценарий суточного паритета — [`scripts/bench/npc-day-parity.bench`](../../../scripts/bench/npc-day-parity.bench) (`# @headless`, `seed 73106`, `cheat god`, `world-check NEWWORLD.ZEN`, `goto NW_XARDAS_TOWER_VALLEY_091`, `npcday 1440 5`).
   - Упоминаемые в постановке `day30.bench` и `m5d_baseline_day30` (30 игровых минут / `npcday 30 5`, `seed 73106`, `NEWWORLD.ZEN`) являются **внешними эфемерными scratch-артефактами** от приёмки M5d и не закоммичены в `scripts/bench/`. Поэтому в M6c и M6d совместимость с `m5d-native-v3` проверяется через:
     1. штатный 24-часовой прогон `scripts/bench/npc-day-parity.bench` на `dev-ubuntu`;
     2. воспроизводимый локальный/headless прогон `npcday 30 5` (или переданный внешний `day30.bench`) со сверкой отсутствия изменений в симуляции при `0` активных аддон-модов.

---

## 2. Целевые контракты и инварианты Phase M6

### 2.1 Версионирование `sdk_api` и политика консолидации `sdk/v1/` → `sdk/v3/`

1. **Единый SSOT в `Jivat/common/modkit/sdkschema.h`:**
   - `SdkSchema::ApiVersion` повышается с `"2.0.0"` до `"3.0.0"`.
   - `gothic-mod-runner --export-sdk <dir>` генерирует **только** канонический набор `sdk/v3/`: `gothic_sdk.d.luau` и `api.md` (файл больше не называется `api-v1.md`).
   - В `M6a` контракты `Jivat/tests/modkit_phase2_contract.cpp` и `scripts/tests/test_gothic_mod.py` переключаются на сверку `sdk/v3/gothic_sdk.d.luau` и `sdk/v3/api.md` байт-в-байт с выводом `SdkSchema`.
   - **Политика `sdk/v1/`:** двойная поддержка `sdk/v1/gothic_sdk.d.luau` и `sdk/v1/api-v1.md` **запрещается** с момента влития `M6a`. Каталог `sdk/v1/` сохраняется временно только до завершения `M6e`, где все ссылки в документах/скиллах переключаются на `sdk/v3/`, а `sdk/v1/` удаляется (или оставляется минимальный `sdk/v1/README.md`-указатель без дублирования API).
2. **Семантическая совместимость `sdk_api` во всех 3 компонентах:**
   - Допустимый формат: `^\^?[123](?:\.\d+){1,2}$` (принимаются `1.x`, `2.x`, `3.x`, включая `"1.0.0"`, `"^1.0"`, `"^1.4"`, `"^2.0"`, `"^3.0"`, `"3.0.0"`).
   - Мажорная версия `>= 4.x`, `0.x` или синтаксически некорректная строка отклоняются одинаково в:
     - C++ `ContentRegistry::parseManifestJson` (`Jivat/common/modkit/contentregistry.cpp`, с сохранением дефолта `"^1.0"`, если ключ `sdk_api` не указан);
     - CLI `scripts/gothic_mod.py` (`SDK_API_RE`);
     - лаунчере `launcher/core/src/gothic_launcher/mods.py` (`SDK_API_RE`).
   - `gothic-mod new` переходит на `"sdk_api": "^3.0"`, при этом все существующие пакеты (`m5d-native-v3` с `"^2.0"`, `ashvale_demo` с `"^2.0"`, `mods/examples/*` с `"1.0.0"` / `"^1.0"`) продолжают загружаться без предупреждений.

### 2.2 Полная матрица JSON Schema (`sdk/v3/schemas/`, Draft 2020-12)

| Группа / файл в пакете | Файл схемы (`sdk/v3/schemas/` — создаётся в M6b) | Покрываемые секции и источники истины в коде |
|---|---|---|
| Манифест `mod.json` | `mod.manifest.schema.json` | `id`, `version`, `kind` (`mod`\|`game`), `game`, `sdk_api`, `state_schema`, `dependencies`, `load_after`, `conflicts`, `permissions`, `data`, `ui`, `patches`, `scripts` (`ContentRegistry::parseManifestJson`) |
| 21 домен `data/*.json` | `data/*.schema.json` (`items`, `recipes`, `quests`, `dialogs`, `chapters`, `triggers`, `factions`, `rules`, `worlds`, `npcs`, `mobs`, `spells`, `statuses`, `trades`, `trophies`, `placements`, `routines`, `activities`, `strings`, `ou`, `svm`) | Полное соответствие `ContentRegistry`, `modv2schemas.h`, `modv2_domains.h`, `modnarrative.h`, `m5d-native-v3/data/*.json` (включая `guild_config`, `guilds`, `attitudes`, `monster_attitudes` в `factions.json`, `scheme_bodystates` и `perception_ranges` в `activities.json`) |
| Data Stage Pass 2 (`patches/*.json`) | `patches.schema.json` | `patches[]`: `target`, `op` (`merge`, `set`, `remove`, `disable`, `array_add`, `array_remove`, `add_ingredient`, `remove_ingredient`), опциональный `domain`, `set` / `field` + `value` / `item` + `count` |
| Системный UI (`ui/*.json`) | `ui.schema.json` | `ui_screens`/`screens`, `ui_themes`/`themes`, рекурсивный `$defs/UiNode` (все 23 `UiNodeKind` из `modui.h:75-99`, `UiRectSpec`, флаги, `UiSelectActionKind`) |
| M1 медиа/системные JSON | `media/*.schema.json` (`sfx`, `music`, `vfx`, `particles`, `cameras`, `fight_ai`, `meshes`, `materials`, `fonts`) | `data/sfx.json` + `content/sfx.d/*.json`, `data/music.json` + `content/music.d/*.json`, `data/visualfx.json` + `content/vfx.d/*.json`, `content/particles.d/*.json`, `data/cameras.json`, `data/fight_ai.json`, `content/meshes/meshes.json`, `content/materials.json`, `content/fonts/*.json` |
| ИИ-мир `WorldPack` (`ai/*.json`) | `ai/*.schema.json` (`world`, `places`, `characters`, `lore`, `communities`, `gates`, `bandit_bounty`, `stash`, `quest_rewards`, `far_fight`, `svm_events`, `voices`, `prompts`) | Все 13 секций `server/src/gothic_ai/worldpack.py` и `m5d-native-v3/ai/*.json` (опциональные секции не требуют наличия всех файлов) |
| Каталоги стора | `catalog.schema.json` | `mods/community-catalog.json` и публикуемый `catalog.json` (`validate-catalog`) |
| Индекс соответствия | `index.json` | Декларативный маппинг путей/глобов пакета на схемы и правила исключения служебных папок `base_gothic` |

### 2.3 Паритет `patchProvenance` (C++ `ContentRegistry` ↔ Python `launcher/core`)

Статический сканер `scan_patch_provenance()` в `launcher/core/src/gothic_launcher/mods.py` обязан воспроизводить семантику C++ `ContentRegistry` (`contentregistry.cpp:504-535, 1983-2004`, `contentregistry_patch.cpp:2374-2560`, `contentregistry_ui.cpp:1501-1557`):
1. **Каноническая нормализация ID:** алиас `gothic:<name>` ↔ `base_gothic:<name>` нормализуется для сопоставления цели (`canonicalAliasId`), а синглтоны приводятся к каноническим target ID (`base_gothic:rules`, `guild_config`, `attitudes`, `monster_attitudes`).
2. **Разворачивание путей полей (`field`):**
   - `op == "remove"` → `field = "*"`;
   - `op == "disable"` → `field = "disabled"`;
   - `op == "merge"` с объектом `set` → рекурсивное уплощение листовых полей (`a.b.c`);
   - `op == "set"` / `"array_add"` / `"array_remove"` → явный `field`;
   - `op == "add_ingredient"` / `"remove_ingredient"` → синтетический ключ `ingredients[<item>]` (или `ingredients` при отсутствии идентификатора);
   - `strings` без `locale` → `text.default` (`contentregistry_ui.cpp:1535`).
3. **Детектор конфликта (`fieldsConflict(a, b)`):** конфликт фиксируется, если для одного `(domain, targetId)` два **разных** мода правят одно поле (`a == b`), один удаляет запись (`a == "*" || b == "*"`), либо один путь является префиксом другого (`isFieldPrefixConflict`: следующий символ `.` или `[`, например `damage` и `damage.edge`).
4. **Инвариант UI Mod Hub:** при переработке `modhub.cpp` удаляется скрытие `patchHistory` веткой `else if (!conflicts.empty())`, а дерево узлов вкладки укладывается в `UiLimits::MaxPanelNodes = 96` и `UiLimits::MaxListItems = 48`.

### 2.4 Контракт `mod reload --data` vs `--full`

| Режим | Что перезагружается на лету | Инварианты и ограничения |
|---|---|---|
| `mod reload` (без флагов) / `mod reload --data` | 1) Пересборка staged `ContentRegistry` (активная база/игра + моды: `data/*.json`, `patches/*.json`, `ui/*.json`, при отсутствии `base_gothic/mod.json` — повторный `registerStockItems/Spells/Statuses`); 2) Перенос в живой `registry` **с сохранением существующих `runtimeId`** (`itemIdByRuntime`, `npcIdByRuntime`, `spellIdByRuntime`) и `ModStateStore`; 3) `vm->refreshPatchedContent(modRegistry)`, обновление `ModGameRules`/`RpgEffects`/`RpgRules`/`RpgRoutineRuntime`/`RpgStoryRuntime`; 4) `Gothic::refreshFrontendUi()` (`ui_screens`, `ui_themes`, `strings`); 5) Перечитывание JSON-определений M1 (`SoundDefinitions`, `MusicDefinitions`, `ParticlesDefinitions`, `VisualFxDefinitions`, `CameraDefinitions`, `FightAi`) и `Resources::modDataDirs()`; 6) Перезапуск Luau `ModHost::reloadScripts` + `onModCatalogChanged()`. | **Не пересоздаёт** открытый `World`, чанки геометрии, navmesh и не добавляет новые `worlds` / удалённые активные архетипы. При обнаружении добавления нового мира, изменения геометрии `.glb`/`.zen` или удаления используемого `runtimeId` команда возвращает понятную диагностику с рекомендацией `mod reload --full`. Изменения `ai/*.json` в `WorldPack` ИИ-сервера явно отмечают необходимость переподключения сессии или `--full`. |
| `mod reload --full` | Полная перезагрузка стека пакетов (`Resources::setExtraContentDirs`, `setupGlobalScripts()`, `ModHost`, `ContentRegistry`, `refreshFrontendUi()`), а при наличии активной игровой сессии — безопасный полный перезапуск/перезагрузка активной карты (или явное уведомление/триггер `changeWorld`/перезагрузки, если требуется пересборка `World`). | Допускает новые миры, смену порядка/состава пакетов с новыми мешами и очистку кэшей `Resources`. Сохраняет обратную совместимость с `ModHost` watchdog-лимитом и сохраняет/перезагружает состояние через стандартный путь. |

### 2.5 Контракт опционального 65-костного UE/MPFB-рига (`engine-core`)

1. **Обратная совместимость по умолчанию:** `assets/engine-core/animations/humanoid_base.json` сохраняет 24-костный скелет (`format: 1`, `CC0 1.0`) и получает расширенный набор базовых Action-RPG клипов; существующие модели `ashvale_demo` и 24-костные `.glb` работают без изменений.
2. **Опциональный 65-костный эталон:** новый файл `assets/engine-core/animations/humanoid_ue65.json` (`< 150 KiB`, `format: 1`, `CC0 1.0`, **0 `.glb` в git**) описывает 53 кости MPFB `game_engine` (включая 30 фаланг пальцев `thumb/index/middle/ring/pinky_01..03_{l,r}` и сокеты `ZS_*`) + 12 костей скручивания из `character-tool/src/character_tool/body/rig_parts.py` `TWISTS`.
3. **Изоляция от Gothic II и X-SOMA:** `SkeletonProfile` и `AnimRetarget` активируют маппинг фаланг и аналитический расчёт twist-костей только для glTF-скелетов/библиотек; нативные G2 `BIP01` (`.MDS`/`.MDH`) и путь `X-SOMA M0` (`#2169`) не затрагиваются (`JIVAT_ANIM_RETARGET=0` полностью отключает ретаргетинг).

---

## 3. Граф зависимостей и порядок подволн (`M6a → M6b / M6c / M6d → M6e`)

Phase M6 разбивается на **5 последовательных/параллелизуемых PR (подволн)** с непересекающимся владением файлами на параллельном уровне:

```text
M6a (Единый SDK v3.0: sdkschema.h SSOT, sdk/v3/ + mod_runner, валидация sdk_api 1.x/2.x/3.x в C++/Python/Launcher)
  │
  ├──▶ M6b (JSON Schema Draft 2020-12 для всех 21+ доменов data/patches/ui/media/ai/mod.json + gothic-mod validate + mods-catalog.yml)
  ├──▶ M6c (Диагностика patchProvenance в Mod Hub и Launcher ModsPanel.svelte + live mod reload --data / --full)
  └──▶ M6d (Опциональный 65-костный UE/MPFB-риг humanoid_ue65.json + расширенные CC0-клипы + SkeletonProfile/AnimRetarget twist/fingers)
         │
         ▼
       M6e (Синхронизация документации и скиллов: llms.txt, docs/modding.md, SKILL.md, mods/AGENTS.md, docs/map/, docs/features/, журнал README.md + сквозной прогон «чистый агент по llms.txt» + check-modkit-m6e)
```

**Правило параллельности:** после влития `M6a` подволны `M6b`, `M6c` и `M6d` не имеют общих изменяемых файлов (единственная точка соприкосновения в CMake — подключение `include(cmake/ModkitM6*.cmake)` в `Jivat/CMakeLists.txt` тривиальной 1-строчной добавкой в `M6a`, `M6c`, `M6e` без конфликта логики). `M6e` стартует только после слияния `M6a–M6d`, чтобы документация и финальный E2E-тест опирались на замороженные API, схемы, CLI-флаги, Mod Hub и 65-костный риг.

---

## 4. Детальная спецификация подволн (`M6a` – `M6e`)

### 4.1 Подволна M6a — Единый SDK v3.0 (`sdkschema.h` SSOT, `sdk/v3/`, совместимость `sdk_api`)

- **Цель и границы:** сделать `Jivat/common/modkit/sdkschema.h` единственным достоверным источником (SSOT) для всех биндингов M1–M5d, выгрузить `sdk/v3/{gothic_sdk.d.luau,api.md}`, унифицировать проверку `sdk_api` (`1.x / 2.x / 3.x`) в движке, CLI и лаунчере. Без изменений в JSON-схемах валидации доменов (`M6b`), без UI Mod Hub/лаунчера (`M6c`) и без переписывания `docs/modding.md`/`llms.txt` (`M6e`).
- **Зависимости и порядок влития:** стартует от `origin/main` (`8d504a915`), вливается **первой** (блокирует `M6b`, `M6c`, `M6d`, `M6e`).
- **Затрагиваемые и создаваемые файлы:**

| Файл | Действие | Роль в M6a |
|---|---|---|
| `Jivat/common/modkit/sdkschema.h` | Изменить | Повысить `ApiVersion = "3.0.0"`; перенести из `sdk/v1/gothic_sdk.d.luau` все типы и API M5c/M5d (`RoutineLifecycleCtx`, `DialogCanShowCtx`, `DialogChoicesCtx`, `DialogSubChoiceItem`, `DialogExecCtx`, `DialogExecResult`, `ChapterEnterCtx`, `TriggerFireCtx`, `routine.enter/exit`, `dialog.choices/exec`, `chapter.enter`, `trigger.fire`, `query.{chapter,flag,knows_dialog,string}`, `tx:{set_chapter,mark_dialog_known,fire_trigger,play_dialog_line}`); добавить пропущенные рантайм-биндинги (`status.{register,apply,remove,dispel,has,has_tag,stacks,modifiers}`, `tx:dispel_status`, `timers.{every,cancel}`, события `status.changed`, `sim.damage`, `sim.npc_lifecycle`, `modkit:npc_spawned`, `quest.changed`, `modkit:setting_changed`, `modkit:hotkey`) и обновить `generateMarkdownReference()`. |
| `Jivat/tools/mod_runner.cpp` | Изменить | В `exportSdk()` (`mod_runner.cpp:48`) заменить имя выходного документа `api-v1.md` на `api.md`. |
| `Jivat/common/modkit/contentregistry.h` и `contentregistry.cpp` | Изменить | Добавить `static bool isCompatibleSdkApi(std::string_view sdkApi)` (`1.x`, `2.x`, `3.x` допустимы; `>= 4.x`, `0.x`, мусор — ошибка) и вызывать её в `parseManifestJson` (сохраняя дефолт `"^1.0"`, если `sdk_api` отсутствует). |
| `Jivat/tests/modkit_phase2_contract.cpp` | Изменить | Обновить `testSdkParity()` (`lines 86-97`) на проверку `sdk/v3/gothic_sdk.d.luau` и `sdk/v3/api.md` против `SdkSchema::generateLuauDefinitions()` и `SdkSchema::generateMarkdownReference()`. |
| `Jivat/tests/modkit_m6_sdk_contract.cpp` | **Создаётся в M6a** | Контрактный тест C++: проверяет приём `"1.0.0"`, `"^1.4"`, `"^2.0"`, `"^3.0"`, `"3.0.0"`, отказ `"^4.0"` / `"0.9"` / `"abc"`, а также присутствие в `SdkSchema` всех хуков/событий/запросов/методов `tx` и `status.*` из M5a–M5d и `modhost_status.cpp`. |
| `Jivat/cmake/ModkitM6aTests.cmake` | **Создаётся в M6a** | Регистрирует исполняемый таргет `gothic-modkit-m6a-contract` и run-таргет `check-modkit-m6a` (по паттерну `ModkitM5dTests.cmake`). |
| `Jivat/CMakeLists.txt` | Изменить | Подключить `include(cmake/ModkitM6aTests.cmake)`. |
| `sdk/v3/gothic_sdk.d.luau` и `sdk/v3/api.md` | **Создаются в M6a** | Автоматический экспорт командой `gothic-mod-runner --export-sdk sdk/v3` (канонический SDK v3.0.0 SSOT). |
| `scripts/gothic_mod.py` | Изменить | Расширить `SDK_API_RE` (`^\^?[123](?:\.\d+){1,2}$`), в `cmd_new` писать `"sdk_api": "^3.0"`, в `cmd_check` использовать `sdk/v3/gothic_sdk.d.luau` (с fallback на `sdk/v1/` до `M6e`), в `cmd_sdk_export` указывать SDK v3. |
| `launcher/core/src/gothic_launcher/mods.py` | Изменить | Расширить `SDK_API_RE` до `1.x / 2.x / 3.x` и обновить сообщение валидации. |
| `scripts/tests/test_gothic_mod.py` и `launcher/core/tests/test_mods.py` | Изменить | Тесты на `sdk_api` (`^1.x`, `^2.x`, `^3.0`, отказ `^4.0`), паритет `sdk/v3/{gothic_sdk.d.luau,api.md}`, проверку `cmd_new` → `"^3.0"`. |

- **Тесты и команды проверки M6a:**
  - `cmake --build Jivat/build --target gothic-mod-runner gothic-modkit-m6a-contract gothic-modkit-phase2-contract`
  - `cmake --build Jivat/build --target check-modkit-m6a check-modkit-phase2`
  - `tmp=$(mktemp -d) && Jivat/build/jivat/gothic-mod-runner --export-sdk "$tmp" && diff -u sdk/v3/gothic_sdk.d.luau "$tmp/gothic_sdk.d.luau" && diff -u sdk/v3/api.md "$tmp/api.md"`
  - `luau-analyze --defs=sdk/v3/gothic_sdk.d.luau mods/examples/*/scripts/*.luau` (и при наличии базы — `/Volumes/DevSSD/Dev/cache/gothic-ai/base/m5d-native-v3/scripts/*.luau`)
  - `python3 scripts/check.py run`, `cd launcher/core && uv run --locked pytest tests/test_mods.py -q`, `python3 scripts/engine_layers.py check`, `python3 scripts/debt.py check`
- **Критерии приёмки M6a:**
  1. Экспорт `gothic-mod-runner --export-sdk` совпадает с `sdk/v3/{gothic_sdk.d.luau,api.md}` байт-в-байт (`diff` пуст).
  2. `luau-analyze --defs=sdk/v3/gothic_sdk.d.luau` проходит без ошибок на всех скриптах `mods/examples/*` и `m5d-native-v3/scripts/*.luau`.
  3. Все существующие пакеты (`m5d-native-v3`, `ashvale_demo`, `assets/engine-core`, `mods/examples/*`) загружаются с обратной совместимостью `1.x/2.x`, а `"^4.0"` отклоняется одинаково в C++, `gothic_mod.py` и `launcher/core`.
  4. Таргеты `check-modkit-m6a`, `check-modkit-phase2`, `scripts/check.py run`, `engine_layers.py check`, `debt.py check` зелёные.

---

### 4.2 Подволна M6b — JSON Schema для всех доменов, `gothic-mod validate` и CI `mods-catalog.yml`

- **Цель и границы:** опубликовать канонические JSON Schema (Draft 2020-12) для 100% доменов движка и ИИ-сервера (`mod.json`, 21 файл `data/*.json`, `patches/*.json`, `ui/*.json`, M1 медиа/системные таблицы, 13 секций `ai/*.json`, каталоги стора), подключить полную проверку в `gothic-mod validate` и автоматизировать проверку в `.github/workflows/mods-catalog.yml`.
- **Зависимости и порядок влития:** зависит от `M6a` (использует `sdk/v3/` и новый `SDK_API_RE`). Независима от `M6c` и `M6d`.
- **Затрагиваемые и создаваемые файлы:**

| Файл | Действие | Роль в M6b |
|---|---|---|
| `sdk/v3/schemas/index.json`, `mod.manifest.schema.json`, `patches.schema.json`, `ui.schema.json`, `catalog.schema.json`, `data/*.schema.json` (21 схема), `media/*.schema.json` (9 схем), `ai/*.schema.json` (13 схем) | **Создаются в M6b** | Полный набор JSON Schema Draft 2020-12 (см. таблицу раздела 2.2) с описанием типов, обязательных полей, перечислений (`op`, `category`, `effect_kind`, `control_flag`, `UiNodeKind`, `scope`), правил `id` и допустимых псевдонимов (`ui_themes`/`themes`, `ui_screens`/`screens`). |
| `scripts/gothic_mod_schemas.py` | **Создаётся в M6b** | Автономный валидатор JSON Schema для `gothic_mod.py` (подмножество Draft 2020-12 без обязательных внешних пакетов + опциональное ускорение `jsonschema`), выдающий точные сообщения `<file>: <json.path>: <error>`, плюс явный пропуск служебных каталогов `m5d-native-v3` (`definitions/`, `sources/`, `storygraph/`, `outputunits/`, `base.json`, `base-files.json`). |
| `scripts/gothic_mod.py` | Изменить | Расширить `validate_mod_dir_python` на валидацию `mod.json`, всех `data/*`, `patches/*`, `ui/*`, `content/**/*.json` (`sfx.d`, `music.d`, `vfx.d`, `particles.d`, `meshes.json`, `materials.json`, `fonts/*.json`), `ai/*.json` и перекрёстную проверку (отсутствующие локальные файлы, `mod_id:` префикс в Pass 1 для `kind: "mod"` и разрешённых секций `game`, проверка `validate-catalog` по `catalog.schema.json`). Добавить опцию `--schemas-dir` (по умолчанию `sdk/v3/schemas/`). |
| `Jivat/common/modkit/sdkschema.h` и `Jivat/tools/mod_runner.cpp` | Изменить *(опционально)* | Добавить `gothic-mod-runner --check-schemas <dir>` (или проверку перечисления версий/списка доменов), чтобы перечень доменов в C++ `ContentRegistry` не расходился с `sdk/v3/schemas/index.json`. |
| `scripts/tests/test_mod_schemas.py` | **Создаётся в M6b** | Позитивные и негативные тесты для каждой группы схем (`mod.json`, все 21 `data/*`, `patches`, `ui`, M1 `media/*`, `ai/*`, `catalog`), проверка обхода `m5d-native-v3`-образной раскладки со служебными папками, проверка `ashvale_demo` и `mods/examples/*`. |
| `scripts/tests/test_gothic_mod.py` | Изменить | Интеграционные тесты `gothic-mod validate` на положительных и сломанных фикстурах (неверный тип, пропущенное обязательное поле, неверный enum `op`, нарушение namespace). |
| `.github/workflows/mods-catalog.yml` | Изменить | Добавить триггеры по `sdk/v3/**` и `scripts/gothic_mod_schemas.py`; в job `validate` добавить прогон `python3 scripts/gothic_mod.py validate mods/examples` (с корректной проверкой ожидаемого провала только на сломанных негативных тестах, если добавятся, либо разделением каталога — на `8d504a915` все `mods/examples/*` включая `faulty_listener` статически валидны!) и staged `dist/stage` (`ashvale_demo`), а также `pytest scripts/tests/test_mod_schemas.py`. |

- **Тесты и команды проверки M6b:**
  - `python3 scripts/gothic_mod.py validate /Volumes/DevSSD/Dev/cache/gothic-ai/base/m5d-native-v3`
  - `python3 scripts/gothic_mod.py validate mods/examples/`
  - `python3 scripts/build_ashvale_world.py --stage-catalog /tmp/m6b-stage --python-only && python3 scripts/gothic_mod.py validate /tmp/m6b-stage`
  - `python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json`
  - `python3 scripts/check.py run` (запустит `scripts/tests/test_mod_schemas.py` и `scripts/tests/test_gothic_mod.py`)
  - Dry-run шагов `.github/workflows/mods-catalog.yml`: `pack-catalog` → `validate-catalog` → `verify`
  - `python3 scripts/debt.py check`
- **Критерии приёмки M6b:**
  1. `gothic-mod validate` на `m5d-native-v3` завершается с кодом `0`, проверяя все 21 `data/*.json`, 7 `ui/*.json`, 13 `ai/*.json` и `mod.json`, без ложных срабатываний на `definitions/`, `sources/`, `storygraph/`, `outputunits/`, `base.json`, `base-files.json`.
  2. `gothic-mod validate` проходит с кодом `0` на всех пакетах `mods/examples/*` и staged `ashvale_demo`, а негативные фикстуры падают с указанием файла, JSON-пути и ожидаемого типа/значения.
  3. Все шаги `.github/workflows/mods-catalog.yml` (`validate-catalog`, `validate`, `pack-catalog`, `verify`) и `scripts/check.py run` зелёные.

---

### 4.3 Подволна M6c — Диагностика `patchProvenance` (Mod Hub + Launcher `ModsPanel.svelte`) и `mod reload --data` / `--full`

- **Цель и границы:** дать авторам и игрокам полную инспекцию `patchProvenance` и межмодовых конфликтов патчей как в игре (Mod Hub), так и до запуска (лаунчер `ModsPanel.svelte`), а также ускорить итерацию правкой данных/UI/аудио-текстов/скриптов без перезапуска процесса через `mod reload --data` (с `--full` для тяжёлых структурных изменений).
- **Зависимости и порядок влития:** зависит от `M6a` (единый `ContentRegistry` / `sdk_api`). Независима от `M6b` и `M6d`.
- **Затрагиваемые и создаваемые файлы:**

| Файл | Действие | Роль в M6c |
|---|---|---|
| `Jivat/common/modkit/modhost.h` и `modhub.cpp` | Изменить | 1) В `ModHubState` добавить поля состояния инспектора патчей (`patchDomainFilter`, `patchModFilter`, `patchOnlyConflicts`, `selectedPatchIndex`). 2) В `ModHost::buildModHubPanel()` убрать скрытие `history` веткой `else if`, добавить 4-ю вкладку `"provenance"` (`"Patches & Conflicts"`) с фильтром домена (`All`, `items`, `recipes`, `rules`, `guilds`, `quests`, `dialogs`, `ui_screens`, ...), переключателем `Conflicts Only`, прокручиваемым `UiNodeKind::List` (≤ `48` видимых/листаемых элементов), деталью выбранного патча (`domain`, `targetId`, `field`, `op`, `previousModId -> modId`, `order`) в жёстком бюджете `UiLimits::MaxPanelNodes` (`96`), а также кнопку `"Reload Data & Scripts"` (`action_id = "reload_data"`) рядом с `"Reload Scripts"`. |
| `Jivat/common/modkit/contentregistry.h` и `contentregistry.cpp` | Изменить | Добавить `reloadDataPreservingRuntimeIds(...)`: собирает новый staged `ContentRegistry` из базовых/игровых/модовых `data/*.json`, `ui/*.json`, `patches/*.json`; сохраняет выданные `runtimeId` (`itemIdByRuntime`, `npcIdByRuntime`, `spellIdByRuntime`) для всех существующих ID; при добавлении нового `WorldDef` или удалении уже использованного `runtimeId` возвращает структурное предупреждение/ошибку с рекомендацией `mod reload --full`. |
| `Jivat/common/modkit/modhost.cpp` | Изменить | Добавить `ModHost::reloadData(ContentRegistry& registry, const std::filesystem::path& gameDir, const std::filesystem::path& modsRoot, bool registerGothicStockBaseFallback, std::vector<std::string>& warnings, std::string& report)`: перечитывает манифесты/данные/патчи, при `reloadDataPreservingRuntimeIds` обновляет `registry`, затем вызывает `reloadScripts(report)` с сохранением `ModState` и состояния открытого Mod Hub. |
| `Jivat/common/gothic.h`, `gothic.cpp`, `Jivat/common/game/gamesession.h`, `gamesession.cpp` | Изменить | Добавить `GameSession::reloadModData(std::string& report)` / `reloadModFull(std::string& report)` и проброс через `Gothic`: 1) обновление `Resources::modDataDirs()`; 2) перечитывание `ContentRegistry` (для legacy G2 без `base_gothic/mod.json` — повторный `vm->registerStockItems/Spells/Statuses(modRegistry)` + `vm->refreshPatchedContent(modRegistry)`, `gamesession.cpp:203,343,541-545`) с обновлением `ModGameRules`/`RpgEffects`/`RpgRules`/`RpgRoutineRuntime`/`RpgStoryRuntime`; 3) `Gothic::refreshFrontendUi()` (`ui_screens`, `ui_themes`, `strings`); 4) перезагрузка reloadable M1 JSON-таблиц (`SoundDefinitions`, `MusicDefinitions`, `ParticlesDefinitions`, `VisualFxDefinitions`, `CameraDefinitions`, `FightAi`); 5) `ModHost::reloadScripts` + `onModCatalogChanged()` (для `ModBridge::buildCatalogJson`); явная пометка в отчёте, что изменения `ai/*.json` для `WorldPack` сервера требуют переподключения сессии или `--full`. Режим `--full` пересобирает полный стек и инициирует перезапуск текущей карты/сессии. |
| `Jivat/common/marvin.h` и `marvin.cpp` | Изменить | Заменить одиночную команду `"mod reload"` на `"mod reload"` (алиас `--data` по умолчанию) и `"mod reload %s"` (поддержка `--data` и `--full`; на неизвестный флаг возвращать явную ошибку синтаксиса `Usage: mod reload [--data|--full]`). |
| `launcher/core/src/gothic_launcher/mods.py` и `control.py` | Изменить | Добавить структуры `PatchProvenanceEntry`, `PatchConflictEntry`, статический сканер `scan_patch_provenance(ordered_mod_dirs, active_game_dir=None)` (100% паритет с C++ `ContentRegistry`: `canonicalAliasId`, уплощение `merge`/`set`, `*` для `remove`, `disabled` для `disable`, `add_ingredient`/`remove_ingredient`, синглтоны `rules`/`guilds`, `isFieldPrefixConflict`), включить `patches` (`provenance`, `conflicts`, `total_edits`, `conflict_count`) в `ModInventory.plain()` и счётчики патчей/конфликтов в `ModInfo.plain()`; отдавать через `mods.list` (и при необходимости `mods.diagnose`). |
| `launcher/app/src/lib/core.ts`, `mock.ts`, `launcher/app/src/components/ModsPanel.svelte` | Изменить | Обновить TS-типы `ModInfo`, `ModsInventory`, `PatchProvenanceEntry`, `PatchConflictEntry`, мок-данные и UI `ModsPanel.svelte`: баннер с количеством межмодовых конфликтов патчей, чипы `Патчей: N` / `Конфликтов: M` на карточках модов, раскрываемая таблица конфликтов и provenance (`target.field`, `previous_mod -> mod`, `op`, `domain`, подсказка по `load_after` / порядку загрузки). |
| `launcher/core/tests/test_mods.py` | Изменить | Модульные тесты на паритет алгоритма `scan_patch_provenance`: `gothic:*` ↔ `base_gothic:*`, вложенный `merge`, конфликт префиксов `damage` vs `damage.edge`, `remove` (`*`), `disable`, `add_ingredient`, `rules`/`guilds` синглтоны. |
| `Jivat/tests/modkit_m6c_reload_provenance_contract.cpp` и `Jivat/cmake/ModkitM6cTests.cmake` | **Создаются в M6c** | C++-контракт `gothic-modkit-m6c-contract` (`check-modkit-m6c`): проверяет вкладку `"provenance"` в `ModHub` при конфликтах `damage` vs `damage.edge` и предельном числе патчей (`<= 96` узлов, без скрытия истории), а также `reloadData` + `mod reload --data` на изменении `items.json`, `patches/*.json`, `rules.json`, `ui/*.json`, `strings.json`, `sfx.json` и `scripts/main.luau` с сохранением `runtimeId` и `ModState`, отказом на добавление нового мира с рекомендацией `--full` и ошибкой на `mod reload --invalid`. |
| `Jivat/CMakeLists.txt` | Изменить | Подключить `include(cmake/ModkitM6cTests.cmake)`. |

- **Тесты и команды проверки M6c:**
  - `cmake --build Jivat/build --target gothic-modkit-m6c-contract`
  - `cmake --build Jivat/build --target check-modkit-m6c check-modkit-patches check-modkit-ui check-modkit-m5d`
  - `cd launcher/core && uv run --locked pytest tests/test_mods.py tests/test_control.py -q`
  - `cd launcher/app && bun run check && bun run build`
  - `python3 scripts/check_modkit_ui.py --host local --no-build` (визуальная проверка скриншота `modkit-mod-hub` с новой вкладкой `Patches & Conflicts`)
  - `python3 scripts/check.py run`, `python3 scripts/engine_layers.py check`, `python3 scripts/debt.py check`
  - Проверка совместимости с `m5d-native-v3` / `day30`: `scripts/bench/npc-day-parity.bench` (24ч на `dev-ubuntu`) и воспроизводимый headless прогон `npcday 30 5` при `0` модов.
- **Критерии приёмки M6c:**
  1. При наличии конфликтов патчей `ModHub` больше не скрывает `patchHistory`, вкладка `"provenance"` позволяет фильтровать и просматривать детали конфликтов без превышения `UiLimits::MaxPanelNodes` (`96`).
  2. `ModsPanel.svelte` и `launcher/core` показывают точные конфликты и provenance патчей (в том числе префиксные перекрытия `a` vs `a.b` и алиасы `gothic:*` ↔ `base_gothic:*`), `bun run check` (`svelte-check` 0 ошибок/предупреждений) и `bun run build` зелёные.
  3. `mod reload --data` и кнопка в Mod Hub обновляют изменённые `data/*.json`, `patches/*.json`, `ui/*.json`, `strings.json`, M1 JSON и Luau-скрипты без перезапуска процесса и с сохранением `runtimeId` и `ModState`, а структурные изменения чисто отсылают к `mod reload --full`.
  4. `check-modkit-m6c` и все смежные контракты зелёные; `0` регрессий на `m5d-native-v3` / `npc-day-parity.bench`.

---

### 4.4 Подволна M6d — Опциональный 65-костный UE/MPFB-риг и расширенный CC0-набор анимаций (`engine-core`)

- **Цель и границы:** закрыть хвост Phase R5, добавив в `assets/engine-core/animations/` опциональный 65-костный эталонный UE/MPFB-риг (53 кости `game_engine` + 12 костей скручивания `TWISTS`) и расширенный CC0-набор базовых Action-RPG анимаций поверх 24-костного `humanoid_base.json`, при 100% сохранении совместимости с `ashvale_demo`, `X-SOMA M0` (`#2169`) и Gothic II `BIP01`.
- **Зависимости и порядок влития:** может идти сразу после `M6a` (или параллельно с `M6b` и `M6c`). Включает правки слоя `platform`, поэтому обязательна проверка `scripts/island.sh` на Ryzen.
- **Затрагиваемые и создаваемые файлы:**

| Файл | Действие | Роль в M6d |
|---|---|---|
| `scripts/build_engine_core_assets.py` | Изменить | 1) В `build_humanoid_animations()` сохранить 24-костный скелет `humanoid_base.json` без изменений ради обратной совместимости и добавить расширенные CC0-клипы базового Action-RPG набора: `S_WALK`, `S_WALKBL`, `T_1HDASHB`, двуручный бой (`S_2HATTACK`, `T_2HATTACKL`, `T_2HATTACKR`, `T_2HPARADE_0`), рукопашный (`S_FISTATTACK`), лук (`T_BOW_AIM`, `T_BOW_SHOOT`), магия (`T_CAST`, `T_HEA_CAST`), скрытность (`S_SNEAK`, `S_SNEAKL`), бытовые/диалоговые (`S_SIT`, `T_STANDUP`, `T_DIALOGGESTURE_03`, `T_DIALOGGESTURE_04`). 2) Добавить генератор `build_humanoid_ue65_animations()`, создающий `humanoid_ue65.json` (`format: 1`, `CC0 1.0`, `< 150 KiB`) со всей 65-костной иерархией (24 базовые + 30 фаланг пальцев `thumb/index/middle/ring/pinky_01..03_{l,r}` + 12 костей скручивания `upperarm_twist_01/02_{l,r}`, `lowerarm_twist_01/02_{l,r}`, `thigh_twist_01/02_{l,r}` из `character-tool/src/character_tool/body/rig_parts.py` + сокеты `ZS_*`) и дорожками пальцев/twist-костей без дублирования лишних данных. |
| `assets/engine-core/animations/humanoid_base.json` | Изменить | Перегенерированный файл с расширенным CC0-набором клипов на 24-костном риге. |
| `assets/engine-core/animations/humanoid_ue65.json` | **Создаётся в M6d** | Опциональный эталонный 65-костный UE/MPFB-пакет (`CC0 1.0`, JSON format v1, без бинарных `.glb` в git). |
| `Jivat/common/graphics/mesh/skeletonprofile.h` и `skeletonprofile.cpp` | Изменить | Расширить `BoneRole` / вспомогательное распознавание для 30 фаланг пальцев UE/MPFB (`thumb/index/middle/ring/pinky_01..03_{l,r}`) и 12 twist-костей (`*_twist_01/02_{l,r}`), сохранив `isHumanoid()`, приоритет `X-SOMA` и `BIP01` без изменений. |
| `Jivat/common/graphics/mesh/animretarget.h` и `animretarget.cpp` | Изменить | 1) Добавить перенос фаланг пальцев (с сохранением fallback на `LeftFinger`/`RightFinger`, если в источнике/цели нет индивидуальных фаланг). 2) Добавить аналитический проход по twist-костям при ретаргетинге (коэффициенты из `rig_parts.py` `TWISTS`: `upperarm_twist_01/02` = `-1.0 / -0.5` относительно `clavicle`, `lowerarm_twist_02/01` = `+0.5 / +1.0` `hand` против `lowerarm`, `thigh_twist_01/02` = `-1.0 / -0.5` `thigh` против `pelvis`), отключаемый при `JIVAT_ANIM_RETARGET=0`. |
| `Jivat/common/resources_anim.cpp` | Изменить | В `defaultHumanoidAnimLibrary()` / загрузчике библиотек поддерживать opt-in выбор `animations/humanoid_ue65.json` (если у целевой модели присутствуют twist/finger-кости или явно указано в `meshes.json`), сохраняя `humanoid_base.json` как дефолтный fallback. |
| `Jivat/tests/gltf_skin_test.cpp` | Изменить | Добавить тесты: детекция 65-костного UE/MPFB-скелета, кросс-ретаргетинг `24 → 65` и `65 → 24`, проверка фаланг пальцев (сжатие/раскрытие без схлопывания), аналитический расчёт 12 twist-костей (сравнение с формулами `rig_parts.py`), валидация расширенных клипов и флагов событий в `humanoid_base.json` / `humanoid_ue65.json`, проверка `JIVAT_ANIM_RETARGET=0`. |

- **Тесты и команды проверки M6d (включая обязательные для слоя `platform`):**
  - `python3 scripts/build_engine_core_assets.py` (проверка детерминированной генерации `humanoid_base.json` и `humanoid_ue65.json`, отсутствие раздувания размера)
  - `cmake --build Jivat/build --target engine-platform-link engine-rpg-link gothic-gltf-skin-test gothic-xsoma-anim-migration-test gothic-ashvale-demo-contract`
  - `cmake --build Jivat/build --target check-gltf-skin check-xsoma-anim-migration check-ashvale-demo`
  - `python3 scripts/check_ashvale_visual.py` (9/9 кадров без визуальных артефактов)
  - **Обязательный прогон острова (правка `platform`):** `scripts/island.sh <empty_dir>` на Ryzen (`passed: true`, `forbidden_paths: []`)
  - `python3 scripts/large_files.py check`, `python3 scripts/engine_layers.py check`, `python3 scripts/debt.py check`, `python3 scripts/check.py run`
  - Паритет G2 `BIP01`: `scripts/bench/npc-day-parity.bench` на `dev-ubuntu` + воспроизводимый headless прогон `npcday 30 5` на `m5d-native-v3`
- **Критерии приёмки M6d:**
  1. `humanoid_ue65.json` содержит ровно 65 костей UE/MPFB (`53` `game_engine` + `12` `TWISTS`), весит `< 150 KiB`, имеет лицензию `CC0 1.0`; `large_files.py check` подтверждает `0` `.glb` в git.
  2. `check-gltf-skin` подтверждает корректный ретаргетинг `24 ↔ 65` с сохранением поз пальцев и twist-костей и точностью `< 1e-4` на идентичном риге.
  3. `check-xsoma-anim-migration`, `check-ashvale-demo`, `check_ashvale_visual.py` (9/9), `engine-platform-link`, `engine-rpg-link` и `scripts/island.sh` (`forbidden_paths: []`) зелёные; `npc-day-parity.bench` не имеет ни единого расхождения по `BIP01`.

---

### 4.5 Подволна M6e — Консолидация документации, сквозная проверка по `llms.txt` и финальный гейт Phase M6

- **Цель и границы:** привести всю авторскую и агентскую документацию к единому стандарту SDK v3.0, закрыть устаревший `sdk/v1/`, обновить карту проекта и реестр фич (`AGENTS.md`), доказать пригодность документации для внешнего ИИ-агента через «чистый прогон по `llms.txt`» и зафиксировать постоянный регрессионный E2E-контракт `check-modkit-m6e`.
- **Зависимости и порядок влития:** зависит от **всех** предыдущих подволн (`M6a`, `M6b`, `M6c`, `M6d`). Вливается последней, закрывая Phase M6.
- **Затрагиваемые и создаваемые файлы:**

| Файл | Действие | Роль в M6e |
|---|---|---|
| `sdk/v3/llms.txt` | **Создаётся в M6e** | Полный самодостаточный справочник на английском для ИИ-агентов (SDK v3.0): жёсткие инварианты песочницы, манифест `mod.json`, все 21+ домены `data/*.json`, `patches/*.json`, `ui/*.json`, M1 медиа-таблицы (`sfx`, `music`, `vfx`, `cameras`, `fight_ai`), `ai/*.json` (`WorldPack`), весь Luau API (`tx:*`, `query.*`, `status.*`, `timers.*`, `hooks.*`, `events.*`, `ui.*`, `bridge.*`), CLI `gothic-mod validate|check|pack|verify`, диагностика `patchProvenance`, `mod reload --data`/`--full`, и описание 24/65-костных ригов. |
| `sdk/v1/*` | Удалить / заменить | Убрать устаревшие `sdk/v1/{gothic_sdk.d.luau,api-v1.md,llms.txt}` (либо оставить минимальный `sdk/v1/README.md`-редирект на `sdk/v3/` если нужен мягкий переход; в репозитории все ссылки переводятся на `sdk/v3/`). |
| `docs/modding.md` | Изменить | Обновить заголовок и раздел «Как работает сейчас» на `SDK v3.0`, заменить все примеры `"^1.4"` и ссылки `sdk/v1/` на `sdk/v3/`, задокументировать JSON Schema в `sdk/v3/schemas/`, вкладку `Patches & Conflicts` в Mod Hub + `ModsPanel.svelte`, команды `mod reload --data` / `--full` и 65-костный риг `humanoid_ue65.json`. |
| `.agents/skills/modding/SKILL.md` и `mods/AGENTS.md` | Изменить | Перевести инструкции для агентов на `SDK v3.0`, `sdk/v3/{llms.txt,gothic_sdk.d.luau,schemas/}`, `gothic-mod validate` и `mod reload --data`. |
| `docs/README.md`, `docs/map/engine.md`, `docs/map/tests.md`, `docs/map/documents.md`, `docs/features/engine-rules.md`, `docs/features/engine-animation.md` | Изменить | По правилам `AGENTS.md` обновить карту документов (`sdk/v3/`, `phase-m6-plan.md`), карту модулей/тестов (`gothic-modkit-m6{a,c,e}-contract`, `check-modkit-m6{a,c,e}`, `gothic_mod_schemas.py`, `humanoid_ue65.json`) и строки реестра фич (`patchProvenance`, `mod reload --data`, 65-костный UE/MPFB-риг). |
| `reports/engine/2026-12-06-full-mod-rails/README.md` | Изменить | Дописать итоговую запись в «Журнал исполнения» о завершении Phase M6 (`M6a–M6e`). |
| `Jivat/tests/modkit_m6_e2e_contract.cpp` и `Jivat/cmake/ModkitM6eTests.cmake` | **Создаются в M6e** | Постоянный CI-контракт `gothic-modkit-m6e-contract` (`check-modkit-m6e`): программно проверяет комплексный пакет тотальной конверсии / патч-мода, одновременно меняющий ассет/звук (`.wav`/`.ogg` + `sfx.json`), UI-раскладку/тему (`ui/*.json`), боевые/торговые правила (`patches/*.json` + `rules`), распорядок NPC (`routines`/`activities`), Luau-логику (`scripts/main.luau`) и ИИ-лор (`ai/*.json`) при `0` правках C++/Python — прогоняет в `ContentRegistry`, `ModHost`, `GameSession` и проверяет совместимость с `WorldPack` (`server/tests/test_worldpack.py`). |
| `Jivat/CMakeLists.txt` | Изменить | Подключить `include(cmake/ModkitM6eTests.cmake)`. |

- **Двухступенчатая E2E-проверка `llms.txt` в M6e:**
  1. **Живой прогон «чистым агентом по `llms.txt`» (ручная/агентная приёмка M6e):** изолированный кодинг-агент, имеющий доступ **только** к `sdk/v3/llms.txt`, `sdk/v3/gothic_sdk.d.luau` и `sdk/v3/schemas/` (без чтения C++/Python исходников движка), создаёт временный пакет тотальной конверсии / патч-мода, меняющий ассеты/звуки, UI, правила, распорядки и ИИ-лор (`ai/*.json`) при **0 правках C++/Python**. Результат прогоняется через `gothic-mod validate`, `gothic-mod check`, `gothic-mod pack` / `verify`, загружается в `GameSession` и проверяется через `WorldPack` (`server/tests/test_worldpack.py`), после чего временная папка удаляется (не замусоривая git).
  2. **Повторяемый автоматический CI-контракт:** `cmake --build Jivat/build --target check-modkit-m6e` + `cd server && uv run --locked pytest tests/test_worldpack.py -q`.
- **Критерии приёмки M6e:**
  1. Во всём репозитории (кроме исторических отчётов) не остаётся активных ссылок на `SDK v1.4` / `sdk/v1/api-v1.md`.
  2. Оба этапа `llms.txt` E2E (живой чистый агент + `check-modkit-m6e` + `test_worldpack.py`) пройдены с `0` правок C++/Python.
  3. Пройдена вся сводная матрица финального гейта Phase M6 (Раздел 5).

---

## 5. Сводная матрица финального гейта Phase M6

Перед закрытием Phase M6 (после влития `M6a–M6e`) выполняются и протоколируются все пункты матрицы ниже:

| Категория гейта | Команда / процедура проверки | Ожидаемый результат |
|---|---|---|
| **1. Валидация 100% схем `base_gothic` (`m5d-native-v3`)** | `python3 scripts/gothic_mod.py validate /Volumes/DevSSD/Dev/cache/gothic-ai/base/m5d-native-v3` | Exit `0`; проверены `mod.json`, 21 `data/*.json`, 7 `ui/*.json`, 13 `ai/*.json`; служебные папки базы пропущены чисто. |
| **2. Валидация и check примеров + `ashvale_demo`** | `python3 scripts/gothic_mod.py validate mods/examples/`<br>`python3 scripts/build_ashvale_world.py --stage-catalog /tmp/m6-stage --python-only && python3 scripts/gothic_mod.py validate /tmp/m6-stage`<br>`python3 scripts/gothic_mod.py check mods/examples/` | Exit `0` на всех пакетах (включая `gothic-mod-runner` и `luau-analyze --defs=sdk/v3/gothic_sdk.d.luau`). |
| **3. Синхронизация SDK SSOT** | `tmp=$(mktemp -d) && Jivat/build/jivat/gothic-mod-runner --export-sdk "$tmp" && diff -u sdk/v3/gothic_sdk.d.luau "$tmp/gothic_sdk.d.luau" && diff -u sdk/v3/api.md "$tmp/api.md"` | Нулевое расхождение (exit `0`). |
| **4. Сквозная проверка по `llms.txt`** | а) Живой «чистый агент» по `sdk/v3/{llms.txt,gothic_sdk.d.luau,schemas/}` собирает мод (ассеты + звук + UI + правила + распорядок + `ai/` лор) → `gothic-mod validate\|check\|pack\|verify` + `GameSession` + `WorldPack`;<br>б) `cmake --build Jivat/build --target check-modkit-m6e` + `cd server && uv run --locked pytest tests/test_worldpack.py -q` | Мод собирается и работает при `0` правках C++/Python; `check-modkit-m6e` и `test_worldpack.py` зелёные. |
| **5. C++ контракты модкита, анимаций и границ слоёв** | `cmake --build Jivat/build --target check-modkit-m6a check-modkit-m6c check-modkit-m6e check-modkit-phase2 check-modkit-assets check-modkit-patches check-modkit-ui check-modkit-m5a check-modkit-m5b check-modkit-m5c check-modkit-m5d check-ashvale-demo check-gltf-skin check-xsoma-anim-migration engine-platform-link engine-rpg-link` | Все run-таргеты (`check-*`) и link-таргеты зелёные. |
| **6. Репозиторные гарды и Python-тесты** | `python3 scripts/check.py run --all`<br>`python3 scripts/debt.py check`<br>`python3 scripts/engine_layers.py check`<br>`python3 scripts/large_files.py check` | Все проверки exit `0` (`bridge → gothic = 0`, `0` `.glb`/`.blend` в git, `0` нарушений слоёв и роста техдолга). |
| **7. Лаунчер (frontend + backend)** | `cd launcher/core && uv run --locked pytest`<br>`cd launcher/app && bun run check && bun run build` | Все pytest-тесты, `svelte-check` (`0` ошибок/предупреждений) и `vite build` успешны. |
| **8. Каталог модов и CI workflow** | Локальный прогон шагов `.github/workflows/mods-catalog.yml`: `validate-catalog mods/community-catalog.json`, `build_ashvale_world.py --stage-catalog --python-only`, `gothic-mod validate`, `pack-catalog`, `validate-catalog`, `verify` | Exit `0`; все `.gmod` детерминированны и валидны. |
| **9. Визуальная регрессия, остров и паритет `m5d-native-v3` / `day30`** | `python3 scripts/check_modkit_ui.py --host local --no-build`<br>`python3 scripts/check_ashvale_visual.py`<br>`scripts/island.sh <empty_dir>` (на Ryzen для правок `platform` в M6d)<br>`scripts/bench/npc-day-parity.bench` (24ч на `dev-ubuntu`) + воспроизводимый headless `npcday 30 5` / `day30.bench` на `m5d-native-v3` | Визуальные наборы без дефектов (`9/9` `ashvale` + `Mod Hub`), `island.sh` `forbidden_paths: []`, 100% паритет симуляции на `m5d-native-v3` и отсутствие изменений `BIP01`. |
