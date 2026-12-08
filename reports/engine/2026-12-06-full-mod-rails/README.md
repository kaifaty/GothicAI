# Архитектурный план: перевод всех ресурсов и логики игры на рельсы модов

Дата: 2026-12-06  
Срез кодовой базы: `origin/main` (`90f3775b1`)  
Статус: **принят 2026-12-06; далее Phase M1**  
Связанные документы: [Архитектура модкита](../2026-11-28-modkit-architecture/README.md), [RPG-движок поверх модкита](../2026-11-30-standalone-rpg-engine/README.md), [Руководство по моддингу](../../../docs/modding.md), [Перенос ресурсов](../../../docs/asset-migration.md), [GitHub Mod Store](../2026-11-30-github-mod-store/README.md), [Декларативные статусы и таймеры](../2026-11-27-mass-far-sim/declarative-statuses-scheduler-api.md).

---

## 1. Цель и рамки

**Цель:** довести платформу модов до состояния, при котором **любой ресурс, таблица данных, экран интерфейса, правило игры и элемент ИИ-мира** живёт на общих рельсах модов и может быть точечно изменён или полностью заменён без правок C++/Python кода движка. Сама *Gothic II: Ночь Ворона* становится корневым игровым пакетом **`base_gothic` (`kind: "game"`)**, загружаемым тем же конвейером, что и автономные игры (`ashvale_demo`) и пользовательские моды (`kind: "mod"`).

**Что остаётся в движке (не является модом):**
- Слой `platform` — Vulkan/Metal рендер, стриминг мира по чанкам, физика Jolt, навигация Recast/Detour, аудио/видео-вывод, декодеры открытых форматов (`.glb`, `.dds`, `.png`, `.wav`/`.ogg`/`.opus`), `FaceRig`, `SkeletonProfile` и кросс-скелетный ретаргетинг.
- Слой `rpg` — симуляция `World`, `Npc`, `Item`, `Inventory`, движение, ближний/дальний бой, магия, `Society` (1M NPC), `WorldScheduler`, `StatusEffectSystem`, `ContentRegistry`, `ModHost` (песочница Luau), `ModGameRules`, `ModUiRenderer`, сериализация сохранений.
- Общий транспорт ИИ-моста (`bridge`) и ядро Python-сервера `gothic-ai` (память, диалоговый цикл, планировщик, адаптеры LLM/ASR/TTS), читающее весь предметный мир исключительно из `WorldPack`.

**Жёсткое ограничение по производительности и совместимости:**
- Цель архитектуры — **1 млн индивидуальных NPC при 120 FPS (`8,33 мс` на полный кадр)** — не ослабляется. Горячие циклы симуляции, боя, поиска путей и `Society` остаются в нативном C++ слоя `rpg`, но **полностью параметризуются декларативными таблицами** (`JSON` + патчи Data Stage). Императивный Luau вызывается только на доменных событиях и синхронных хуках в рамках действующих бюджетов (`≤ 0,25 мс` на sync-хук, `≤ 2,0 мс` на кадр).
- Оригинальные ассеты Gothic II (включая переконвертированные) **никогда не попадают в git**: пакет `base_gothic` собирается локально на машине игрока из его копии игры инструментом импорта, как сейчас собирается кэш `BaseStore`.

---

## 2. Аудит текущего состояния (`90f3775b1`)

По итогам Modkit Phase 0–5B, Standalone RPG Engine Phase R0–R5 и доработок статусов/таймеров (#2004, #2009) фундамент уже отделён от Готики, но в кодовой базе параллельно живут **два контура**:
1. **Мод-контур** (`Resources::contentDirs()` + `ContentRegistry` + `ModHost` + `ModGameRules` + `WorldPack`) — многослойный, модифицируемый, работает без файлов Gothic II.
2. **Контур Gothic II** (`BaseStore` + слой `gothic` + часть `server/src/gothic_ai/gamedata/`) — грузится мимо стека модов и держит игровую логику в C++.

### Перепись слоёв ([`scripts/engine_layers.py`](../../../scripts/engine_layers.py))

| Слой | Файлов | Строк | Включают VM прямо | Связи в `gothic` | Статус относительно цели |
|---|---:|---:|---:|---:|---|
| `platform` | 544 | 150 375 | 0 | **0** | Чистый движок |
| `rpg` | 331 | 96 260 | 0 | **0** | Чистый каркас RPG (`engine-rpg-link` зелёный) |
| `gothic` | 249 | 57 625 | 26 | — | Главный остаток: `gamescript*.cpp` (**36 файлов / 17 133 строки**), `GameMenu`, `Gothic`, определения `BaseStore` |
| `import` | 42 | 14 490 | 20 | 81 | Одноразовый офлайн-конвертер копии G2; **2** запрещённых включения `import → rpg` (`common/import/activitydefinitions.cpp`) |
| `bridge` | 60 | 14 269 | 0 | **44** | Требуется отвязка от `gothic` в пользу интерфейсов `rpg` + `ModHost` |

Дополнительно в `common/daedalus/classes.cpp` остаются **3 чужих определения** (`NpcInstance::register_`, `ItemInstance::register_`, `DialogInstance::register_`), отложенные до плановой смены `BaseFormat.cmake`.

### Матрица покрытия ресурсов и подсистем

| Категория | Где живёт сейчас | Через `contentDirs()` / стек? | Патчится `patches/*.json`? | Пробел для 100% мод-рельс |
|---|---|---|---|---|
| **Текстуры и материалы** | `BaseStore` + `content/materials.json` | Да | Подмена слоя | Довести `BaseStore` до нижнего слоя стека |
| **Меши, модели, головы, VOB-оверлеи** | `BaseStore` + `content/{meshes,models,characters,worlds}` | Да | Подмена / оверлей | Разрешение патчей на отдельные VOB/placement-записи |
| **Скелеты и glTF-анимации** | `SkeletonProfile` + `gltfskin` + `animretarget` + `animations/humanoid_base.*` | Да (glTF) | Подмена слоя | Единое переопределение клипов поверх базовых моделей G2 |
| **Частицы (PFX)** | `BaseStore` + `particles.d/*.json` ([`particlecontent.cpp`](../../../OpenGothic/common/game/definitions/particlecontent.cpp)) | Да | Переопределение файла | Эталонный образец для VFX/SFX |
| **Звуки и SFX** | Только `baseAudio` + [`SoundDefinitions`](../../../OpenGothic/common/game/definitions/sounddefinitions.cpp) | **Нет** | **Нет** | Нет `content/sounds/` и `data/sfx.json` в стеке |
| **Музыка** | Только `baseMusic` + DirectMusic ([`MusicDefinitions`](../../../OpenGothic/common/game/definitions/musicdefinitions.cpp)) | **Нет** | **Нет** | Нет открытых треков `.ogg`/`.opus` и `data/music.json` |
| **VisualFX (VFX)** | Только [`VisualFxDefinitions`](../../../OpenGothic/common/game/definitions/visualfxdefinitions.cpp) из `BaseStore` | **Нет** | **Нет** | Нет `content/vfx.d/*.json` (в standalone вообще пуст) |
| **Камеры и тактики боя** | [`CameraDefinitions`](../../../OpenGothic/common/game/definitions/cameradefinitions.cpp), [`FightAi`](../../../OpenGothic/common/game/definitions/fightaidefinitions.cpp) из `BaseStore` | **Нет** | **Нет** | Нет `data/cameras.json` и `data/fight_ai.json` |
| **Шрифты и видео/заставки** | `BaseStore` + 1 атлас `engine-core`; [`VideoWidget`](../../../OpenGothic/common/ui/videowidget.cpp) (Bink) | Частично | **Нет** | Нет стека `content/fonts/` и открытого видео-оверлея |
| **Предметы, рецепты, квесты, диалоги, фракции** | Две параллельные системы: `BaseStore` (G2) и [`ContentRegistry`](../../../OpenGothic/common/modkit/contentregistry.h) | Да (для модов) | Частично | Свести к единым схемам; включить патчи на сток G2 |
| **Миры, NPC, MOB, заклинания, статусы, правила** | `BaseStore` (G2) и SDK v2 (`data/{worlds,npcs,mobs,spells,statuses,rules}.json`) | Да (standalone) | Частично | Сделать `base_gothic` источником для G2 + патчи |
| **Торговля, трофеи, размещения, распорядки, активности** | Только `BaseStore` (`tradeinventorydata`, `deathtrophydefinitions`, `nativeworldplacement`, `activitydefinitionruntime`) | **Нет** | **Нет** | Вынести в `ContentRegistry` + `patches/*.json` |
| **Локализация, реплики `OU` и `SVM`** | `BaseStore` (`basescripts`, `svmdefinitions`) + `server/gamedata/ou.py` | **Нет** | **Нет** | Единая таблица строк/озвучки в стеке с оверлеями |
| **Нативный UI (меню, HUD, инвентарь, дневник, диалоги)** | `MENU.DAT` + жёсткий C++ ([`GameMenu`](../../../OpenGothic/common/ui/gamemenu.cpp) 1533, [`InventoryMenu`](../../../OpenGothic/common/ui/inventorymenu.cpp) 799, [`DialogMenu`](../../../OpenGothic/common/ui/dialogmenu.cpp) 640) | **Нет** | **Нет** | Перевод на декларативные `ui/*.json` поверх [`ModUiRenderer`](../../../OpenGothic/common/ui/moduirenderer.cpp) |
| **Игровая логика Gothic II** | C++ [`GameScript`](../../../OpenGothic/common/game/gamescript.cpp) (**36 файлов / 17 133 строки**) | **Нет** | Только хуки | Перенос в таблицы + Luau внутри `base_gothic` поверх [`ModGameRules`](../../../OpenGothic/common/modkit/modgamerules.cpp) |
| **ИИ-сервер (`WorldPack`)** | [`worldpack.py`](../../../server/src/gothic_ai/worldpack.py) (`places`, `characters`, `lore`, `communities`) + остатки `gamedata/` | Частично | Оверлеи `ai/` | Довынести `gates`, `bandit_bounty`, `stash`, `quest_rewards`, `far_fight`, `svm_events`, `storygraph`, `ou`, промпты и профили TTS |

---

## 3. Эталонные решения и ловушки

| Эталон | Что берём | Главная ловушка | Наше решение |
|---|---|---|---|
| **Factorio (`base` как мод)** | Базовая игра — первый мод в стеке; Data Stage Pass 1 (регистрация) → Pass 2 (патчи) → `freeze` + отслеживание источника каждой правки (`patchProvenance`) | Поломка баланса или скрытые конфликты при патче одного поля двумя модами | Детерминированный порядок загрузки (`base_gothic` всегда `0`), явный журнал конфликтов `patchProvenance` в логах и Mod Hub, строгая валидация на `freeze()` |
| **OpenMW / TES** | Единый многослойный VFS для всех типов ресурсов без разницы между «базой» и «модом» | Раздувание памяти при копировании записей и дублирование структур между «старой базой» и «новым SDK» | Один канонический тип записи на домен в `ContentRegistry`; `BaseStore` монтируется как нижний слой стека, без второго параллельного реестра |
| **RimWorld / Clausewitz (Paradox)** | Декларативные определения поведения, статов, лута и правил, которые исполняет быстрый C++ | Вынос массовых покадровых циклов в скриптовый язык убивает FPS | `Society` (1M NPC), `MoveAlgo`, `StatusEffectSystem`, `WorldScheduler` и базовый бой остаются нативным C++, управляемым JSON-таблицами; Luau — только для редких событий и сюжетной/особой логики |

### Критические ловушки именно для GothicAI
1. **Потеря побайтного паритета симуляции:** при декомпозиции `GameScript` любое незамеченное расхождение порядка инициализации или чисел сломает `day30` и 24 ч `npc-day-parity`. Каждый шаг Phase M5 обязан принимать побайтное совпадение контрольных хэшей (или явное документированное обновление при осознанном изменении формулы).
2. **Разовый переимпорт базы допустим (принято 2026-12-06):** поскольку внешних игроков ещё нет, мы не тащим временный адаптер `BaseStore`, а в M1–M2 сразу переводим `gothic-base-import` на запись стандартной раскладки пакета `base_gothic/{mod.json,data/,content/}` и открытых медиаформатов (заодно закрывая `common/daedalus/classes.cpp` и 2 нарушения `import → rpg`).
3. **Устаревшие проприетарные медиаформаты (DirectMusic `.sgt`/`.sty`, Bink `.bik`):** внешние авторы модов не могут создавать DirectMusic-сегменты или Bink-ролики. При локальном импорте G2 `gothic-base-import` рендерит DirectMusic в открытые аудио-треки (`.ogg`/`.opus`) и перекодирует Bink в открытый видеоконтейнер, после чего `libdmusic` и `bink` полностью убираются из игрового рантайма (остаются только в офлайн-слое `import`).
4. **Разрыв совместимости сохранений `v59`:** перенос стоковых сущностей в канонические ID `base_gothic:<name>` должен сохранять прозрачный ремап старых числовых ID в `mods/manifest.json` и загрузчике сейвов.

---

## 4. Целевая архитектура единого стека

```text
┌────────────────────────────────────────────────────────────────────────────┐
│  Пользовательские моды (kind: "mod", отсортированы по графу зависимостей) │
│    mods/<mod_2>/{mod.json, data/, patches/, ui/, content/, scripts/, ai/}  │
│    mods/<mod_1>/{mod.json, data/, patches/, ui/, content/, scripts/, ai/}  │
├────────────────────────────────────────────────────────────────────────────┤
│  Корневой игровой пакет (kind: "game", ровно один активный профиль)        │
│    base_gothic (локально собран из копии G2)  ИЛИ  ashvale_demo  ИЛИ  ... │
├────────────────────────────────────────────────────────────────────────────┤
│  Системный пакет движка (CC0 / OFL, в git)                                 │
│    assets/engine-core/{fonts/, textures/, animations/humanoid_base.*}      │
└────────────────────────────────────┬───────────────────────────────────────┘
                                     ▼
  ┌─────────────────────────┐  ┌──────────────────────────┐  ┌──────────────┐
  │ Resources::contentDirs  │  │ ContentRegistry (Pass 1  │  │  WorldPack   │
  │ (единый VFS-стек всех   │  │ + Pass 2 patches +       │  │  (единый ИИ- │
  │  ассетов: tex/mesh/anim │  │   freeze + provenance)   │  │   стек для   │
  │  /sfx/music/vfx/font)   │  │                          │  │  server/)    │
  └────────────┬────────────┘  └────────────┬─────────────┘  └──────┬───────┘
               └──────────────┬─────────────┘                       │
                              ▼                                     ▼
        ┌──────────────────────────────────────┐          ┌──────────────────┐
        │ Чистый движок: platform + rpg        │◀── v68 ─▶│ server/gothic-ai │
        │ (ModGameRules + ModHost + Society +  │          │ (без хардкода    │
        │  StatusEffectSystem + ModUiRenderer) │          │  Хориниса)       │
        └──────────────────────────────────────┘          └──────────────────┘
```

### Принцип разделения логики (трёхслойная граница)
- **Слой 1 — Движок (`platform` + `rpg`, C++):** рендер, физика, навигация, `Society`, планировщик `IndexedDeadlineHeap`, `StatusEffectSystem`, базовый бой/анимации, `ModUiRenderer`, песочница Luau. **Никаких знаний о Хоринисе, Инносе, гильдиях G2 или конкретных квестах.**
- **Слой 2 — Декларативные данные + патчи (`data/*.json`, `patches/*.json`, `ui/*.json`, `content/*`, `ai/*.json`):** 90% модификаций. Полностью валидируются на `freeze()`, не тратят бюджет Luau и работают на 1M NPC.
- **Слой 3 — Скрипты игры и модов (`scripts/*.luau`):** сюжетные развилки, условия диалогов, нестандартные механики предметов/заклинаний, пользовательские формулы и панели UI. Исполняются в изолированных `lua_State` через транзакции `world.transaction`.

---

## 5. Поэтапная дорожная карта (Phase M1 – M6)

### Phase M1 — Все медиа- и системные ассеты в `Resources::contentDirs()`
**Цель:** любой визуальный, звуковой, музыкальный, шрифтовой и поведенческий ресурс (VFX/камеры/тактики) можно переопределить или добавить модом.

**Объём работ:**
1. **Звуки и SFX:**
   - В [`Resources::implLoadSoundBuffer`](../../../OpenGothic/common/resources.cpp#L1308) добавить поиск `.wav`/`.ogg` по стеку `contentDirs()` (`content/sounds/`) в обратном порядке (последний мод побеждает) до обращения к `baseAudio`.
   - В [`SoundDefinitions`](../../../OpenGothic/common/game/definitions/sounddefinitions.cpp) загружать базовые пресеты + многослойные оверлеи `content/sfx.d/*.json` (или `data/sfx.json`) с поддержкой standalone-режима.
2. **Музыка (отказ от `libdmusic` в рантайме):**
   - Добавить открытый потоковый плеер `.ogg`/`.opus` в [`GameMusic`](../../../OpenGothic/common/gamemusic.cpp) (кроссфейд, петля, привязка к тегам `MusicTags` и зонам мира).
   - Перевести [`MusicDefinitions`](../../../OpenGothic/common/game/definitions/musicdefinitions.cpp) на стек `data/music.json` / `content/music/`.
   - В офлайн-импортёре `gothic-base-import` отрендерить DirectMusic-сегменты (`.sgt`/`.sty`) базы G2 в открытые аудио-треки (`.ogg`/`.opus`) и вынести/удалить `libdmusic` из игрового рантайма.
3. **VisualFX, камеры и тактики боя:**
   - [`VisualFxDefinitions`](../../../OpenGothic/common/game/definitions/visualfxdefinitions.cpp) → многослойная загрузка `content/vfx.d/*.json` по паттерну [`ParticleContent`](../../../OpenGothic/common/game/definitions/particlecontent.cpp) (с очисткой полей предыдущего слоя и работой в standalone).
   - [`CameraDefinitions`](../../../OpenGothic/common/game/definitions/cameradefinitions.cpp) → стек `data/cameras.json` (режимы камеры, смещения, FoV, дистанция).
   - [`FightAi`](../../../OpenGothic/common/game/definitions/fightaidefinitions.cpp) → стек `data/fight_ai.json` (тактики и вероятности приёмов ИИ-бойцов).
4. **Шрифты, видео (отказ от Bink в рантайме) и переопределение анимаций:**
   - В `Resources::implLoadFont` поддержать многослойный каталог `content/fonts/` (JSON UTF-8 атласы и TTF/PNG-замены по имени шрифта).
   - В `gothic-base-import` перекодировать `.bik`-ролики G2 в открытый видеоконтейнер, перевести [`VideoWidget`](../../../OpenGothic/common/ui/videowidget.cpp) на стек `content/video/` и открытый декодер, убрав `common/bink` из игрового рантайма.
   - Убедиться, что `meshes.json` / `animations/` в модах может переопределять отдельные анимационные клипы не только у standalone glTF-ригов, но и поверх моделей G2.

**Критерии приёмки M1:**
- Новый C++-контракт `gothic-modkit-assets-contract`: мод без правок C++ подменяет звук удара (`.wav`/`.ogg`), музыкальную тему (`.ogg`), VFX заклинания, пресет камеры, тактику `FightAi`, шрифт и заставку — и в режиме Gothic II, и в standalone (`ashvale_demo`).
- В игровом рантайме `Gothic2Notr` больше нет зависимостей на `libdmusic` и `bink` (проверяется графом линковки CMake).
- `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` (`forbidden_paths: []`), `gothic-ashvale-demo-contract` под `strace` (`forbidden=0`), живой e2e `SCENARIO=load_rewind`, `engine_layers.py` (`+0`), `debt.py` (`+0`).

---

### Phase M2 — `BaseStore` как корневой пакет `base_gothic` + универсальные патчи
**Цель:** устранить раздвоение между «базой Gothic II» и «модами»; сделать любую запись базы доступной для `patches/*.json`.

**Объём работ:**
1. **Прямой выход `gothic-base-import` в формат пакета `base_gothic` (`kind: "game"`):**
   - Перевести `gothic-base-import` на непосредственную генерацию стандартной раскладки пакета `base_gothic/{mod.json, data/, content/}` с разовым переимпортом локальной базы (без временного виртуального адаптера `BaseStore`). Пакет монтируется в позицию `0` сразу после `assets/engine-core` тем же загрузчиком, что и `ashvale_demo`.
   - Убрать оставшиеся **2 нарушения** `import → rpg` в `OpenGothic/common/import/activitydefinitions.cpp` и **3 чужих определения** `*_Instance::register_` в `OpenGothic/common/daedalus/classes.cpp`.
2. **Унификация схем данных в `ContentRegistry`:**
   - Свести стоковые определения `BaseStore` и схемы SDK v2 к единым каноническим структурам:
     - `items`, `npcs`, `spells`, `dialogs`, `quests`, `factions`, `recipes`, `statuses`, `rules`, `worlds`, `mobs`;
     - новые домены в `ContentRegistry`: `trades` (ассортимент торговцев по главам), `trophies` (лут/трофеи с монстров и NPC), `placements` (размещение NPC/предметов/VOB в мирах с патчами по ID), `routines` и `activities` (распорядки и параметры активностей), `strings` / `ou` / `svm` (локализация, реплики и метаданные озвучки).
3. **Универсальный Data Stage Pass 2 (`patches/*.json`):**
   - Расширить [`ContentRegistry::applyPatchesJson`](../../../OpenGothic/common/modkit/contentregistry.h#L130) на **все** перечисленные домены: операции `merge`, `set`, `remove`, `array_add`, `array_remove`, `disable` по каноническому ID (`base_gothic:itmw_1h_sld_sword`, `base_gothic:vlk_413_bosper` и т.д.).
   - Записывать `patchProvenance` для каждого изменённого поля, выдавать понятные предупреждения при конфликтах двух модов и отдавать сводку в Mod Hub.
4. **Совместимость сохранений `v59`:**
   - Обеспечить прозрачное сопоставление старых числовых ID стоковых предметов/NPC/заклинаний с `base_gothic:*` при загрузке существующих сейвов `v57`–`v59`.

**Критерии приёмки M2:**
- `engine_layers.py report`: **0 нарушений слоёв** и **0 чужих определений** во всём репозитории.
- C++-контракт `gothic-modkit-patches-contract`: мод через `patches/*.json` меняет урон стокового меча G2, цену товара у торговца, трофей с волка, стартовое размещение сундука и строку локализации; второй мод патчит то же поле — срабатывает детерминированный `patchProvenance`; старый сейв `v59` загружается без потерь.
- Побайтный паритет `day30` и 24 ч `npc-day-parity` при нуле активных модов (только `base_gothic`).

---

### Phase M3 — Модифицируемый UI и уход от жёсткого `MENU.DAT`
**Цель:** все системные экраны (главное меню, пауза, настройки, сейвы, инвентарь, окно торговли/сундука, дневник, экран персонажа, диалоги, документы, заставка главы, игровой HUD) описаны декларативно и могут патчиться или заменяться модами.

**Объём работ:**
1. **Единый декларативный слой `ui/*.json`:**
   - Расширить [`ModUiRenderer`](../../../OpenGothic/common/ui/moduirenderer.cpp) недостающими примитивами системных экранов: сетка слотов с перетаскиванием/3D-превью (`ItemGrid`), полосы HP/MP/выносливости/опыта с привязкой к данным (`DataBind`), список сохранений с миниатюрами, прокручиваемый документ с печатью/фоном, колесо/список диалоговых реплик.
   - Ввести в `ContentRegistry` реестр `ui_screens` и `ui_themes` (`ui/*.json` + патчи `patches/*.json`), позволяющий как менять скин/шрифт/расположение виджетов, так и полностью подменять экран по ID (`gothic:hud`, `gothic:inventory`, `gothic:journal`, `gothic:dialog`, `gothic:pause_menu`, `gothic:main_menu`, `gothic:document`, `gothic:chapter`).
2. **Конвертация и замена старых экранов:**
   - `gothic-base-import` транслирует раскладки `MenuDefinitions` (`MENU.DAT`) в декларативные `base_gothic/ui/*.json`, либо `base_gothic` поставляет канонический набор раскладок с визуальным паритетом Gothic II.
   - Поэтапно перевести `GameMenu`, `InventoryMenu`, `DialogMenu`, `DocumentMenu`, `ChapterScreen` и HUD на чтение активной схемы из `ContentRegistry` (с временным выключателем отката на время приёмки).

**Критерии приёмки M3:**
- Скриншот-регрессия `scripts/check_modkit_ui.py` + `scripts/check_ashvale_visual.py` + визуальная проверка экранов G2 (инвентарь, торговля, дневник, диалог, пауза, HUD).
- Мод-пример меняет раскладку HUD и тему инвентаря только через `ui/*.json` + `content/textures/` без единой строчки C++.
- Нулевая зависимость рантайма от бинарного `MENU.DAT`.

---

### Phase M4 — Полный `WorldPack` для ИИ-сервера и отвязка `ai_bridge` от слоя `gothic`
**Цель:** всё предметное наполнение ИИ-жителей (данные мира, законы, экономика сделок, голоса, системные промпты, граф сюжета) живёт в `base_gothic/ai/` и модах-оверлеях; `ai_bridge` не зависит от слоя `gothic`.

**Объём работ:**
1. **Завершение `WorldPack` ([`worldpack.py`](../../../server/src/gothic_ai/worldpack.py)):**
   - Перевести оставшиеся файлы [`server/src/gothic_ai/gamedata/`](../../../server/src/gothic_ai/gamedata) в стандартные (опциональные) секции `WorldPack` с поддержкой оверлеев `<mod>/ai/` и патчей по ID:
     - `gates.json`, `bandit_bounty.json`, `stash.json`, `quest_rewards.json`, `far_fight.json`, `svm_events.json`;
     - `story.json` / `storygraph` (декларативные узлы сюжета и переходы глав);
     - `ou.json` (база реплик/озвучки и расширение её модами);
     - `voices.json` (привязка профилей TTS-голосов, тембров и референсов к персонажам и архетипам);
     - `prompts.json` (тон мира, эпоха, запретные темы, шаблоны системных инструкций для LLM).
   - Вынести данные Хориниса из жёстких дефолтов Python-кода в пакет `base_gothic/ai/` (с сохранением 100% паритета при запуске с профилем `base_gothic`).
2. **Отвязка `ai_bridge` от слоя `gothic`:**
   - Убрать все **44 включения `bridge → gothic`**: перевести чтение NPC, инвентаря, сделок, сюжета, квестов, голоса и мира в `OpenGothic/ai_bridge/` целиком на чистые интерфейсы слоя `rpg` (`GameRules`, `GameHost`, `ContentRegistry`, `ModHost`, `World`).
   - Закрепить правило `bridge → gothic = 0` в [`scripts/engine_layers.py`](../../../scripts/engine_layers.py).

**Критерии приёмки M4:**
- `engine_layers.py`: `bridge → gothic = 0` (запрещено правилом CI).
- Полный прогон `server/tests/` (включая расширенный `test_worldpack.py`): мод-оверлей меняет голос NPC, добавляет правило общины, правит промпт мира и добавляет узел `storygraph` без правок Python.
- Живой e2e-сценарий диалога с ИИ-NPC в Gothic II и в standalone `ashvale_demo`.

---

### Phase M5 — Декомпозиция `GameScript` (17 133 строки) в `base_gothic` поверх `ModGameRules`
**Цель:** перевести саму Gothic II с монолитного C++-класса `GameScript` на общий конвейер `ModGameRules` + `ContentRegistry` + `ModHost`, чтобы игровая логика G2 стала такой же модифицируемой, как в standalone-играх.

Перенос разбивается на **4 независимые подволны**, каждая со своим PR и обязательным побайтным паритетом:

1. **M5a — Предметы, руны и заклинания** (`gamescript_itemroutines.cpp`, `gamescript_items.cpp`, `gamescript_spells.cpp`, `gamescript_combatspells.cpp` — ~2 480 строк):
   - Перевести типовые эффекты предметов (зелья, еда, книги, комплекты брони, временные баффы) и заклинаний (урон, призыв, трансформация, свет, телепорт, статус-эффекты) на декларативные схемы `data/items.json`, `data/spells.json`, `data/statuses.json`.
   - Особые квестовые предметы и уникальные заклинания перенести в `base_gothic/scripts/items.luau` и `spells.luau`.
2. **M5b — Боевые формулы, правила, гильдии, обучение, торговля и трофеи** (`gamescript_rules.cpp`, `gothicguildtraits.h`, `gamescript_herocontrols.cpp`, `gamescript_inventorytransfer.cpp` — ~1 930 строк):
   - Вынести матрицу отношений гильдий, формулы урона/защиты/критов/падения/опыта, пороги обучения LP и правила краж/преступлений в `base_gothic/data/rules.json` и `data/factions.json` + конфигурируемые хуки `combat.formula` / `level.up` / `trade.quote`.
3. **M5c — Распорядки, состояния людей/монстров и активности** (`gamescript_humanstates.cpp`, `gamescript_monsterroutines.cpp`, `gamescript_socialroutines.cpp`, `gamescript_activities.cpp`, `gamescript_movementroutines.cpp`, `gamescript_pointroutines.cpp`, `gamescript_monsterroam.cpp` — ~4 660 строк):
   - **Критически важно для 1M NPC / 120 FPS:** не переносить тики распорядков в Luau. Вместо этого вынести в слой `rpg` чистый **таблично-управляемый автомат состояний/активностей** (C++), а все конкретные распорядки `ZS_*`, расписания, пороги восприятия и наборы анимаций/объектов описать декларативно в `base_gothic/data/routines.json` и `data/activities.json` (с возможностью патчить и добавлять новые состояния модами, плюс редкие Luau-колбэки на события входа/выхода из состояния).
4. **M5d — Сюжет, главы, триггеры, квесты, диалоговые условия и внешние вызовы** (`gamescript_storyhost.cpp`, `stockstoryprograms.cpp`, `gamescript_externals.cpp`, `gamescript.cpp`, `gamescript_npc.cpp`, `gamescript_npcs.cpp`, `gamescript_placement.cpp`, `gamescript_programs.cpp` — ~6 300 строк):
   - Перевести стоковые программы диалогов, условия веток, переходы глав, квестовые флаги и сценарные триггеры в `base_gothic/data/{quests,dialogs}.json` + `base_gothic/scripts/story/*.luau` (транслятор `gothic-base-import` генерирует декларативные таблицы и/или Luau-модули при локальном импорте базы G2).
   - Переключить запуск Gothic II в `GameSession` на `ModGameRules`, свести слой `gothic` к тонкой прослойке совместимости (или полностью упразднить), обновить `engine_layers.py`.

**Критерии приёмки M5 (на каждую подволну M5a–M5d):**
- **100% побайтный паритет симуляции:** `day30` на Mac и 24 ч `npc-day-parity` на `dev-ubuntu`.
- **Отсутствие регрессии производительности:** оконный 1M-стенд `ResidentDistrict` (120 FPS / `p99 ≤ 8,33 мс`) и боевой стенд P95 не деградируют.
- Полный e2e-прогон Gothic II (`load_rewind`, диалоги, торговля, бой, магия, крафт, сохранение/загрузка `v59`).
- Живой тест модификации: тестовый мод меняет стоковую формулу, распорядок NPC и ветку квеста G2 при **0 правках C++**.

---

### Phase M6 — Инструментарий авторов, SDK v3.0, документация и hot-reload дельт
**Цель:** сделать платформу удобной для людей и кодинг-агентов, закрыть накопившиеся расхождения документации и ускорить цикл разработки модов.

**Объём работ:**
1. **Единый SDK v3.0 и валидация:**
   - Привести к единому виду `sdk/` (закрыть разрыв между путём `sdk/v1/`, версией `2.0.0` и заголовком `SDK v1.4` в [`docs/modding.md`](../../../docs/modding.md)), обновить `gothic_sdk.d.luau`, `api.md`, `llms.txt` и `.agents/skills/modding/SKILL.md`.
   - Сгенерировать JSON Schema для всех доменов (`sfx`, `music`, `vfx`, `cameras`, `fight_ai`, `trades`, `trophies`, `placements`, `routines`, `activities`, `ui`, `ai/*`) и проверять их командой `gothic-mod validate` и в CI `mods-catalog.yml`.
2. **Диагностика конфликтов и быстрый цикл правки:**
   - Добавить вкладку/индикатор конфликтов патчей (`patchProvenance`) в In-Game Mod Hub и в лаунчер (`ModsPanel.svelte`).
   - Ускорить `mod reload --data`: перечитывание изменившихся JSON-данных, UI-раскладок и текстовых ассетов без полного перезапуска процесса (для тяжёлых миров/мешей остаётся `--full`).
3. **Расширенный эталонный риг и анимации в `engine-core` (хвост Phase R5):**
   - Добавить опциональный полный 65-костный UE/MPFB-риг и расширенный CC0-набор анимаций поверх текущего 24-костного `humanoid_base.json`.

**Критерии приёмки M6:**
- `gothic-mod validate` проверяет 100% схем `base_gothic`, `ashvale_demo` и всех модов в `mods/examples/`.
- Полная сквозная проверка «чистый агент по `llms.txt` собирает тотальную конверсию / патч-мод, меняющий ассеты, звуки, UI, правила, распорядок и ИИ-лор, без единой правки C++/Python».
- `scripts/check.py run --all`, `debt.py check`, `engine_layers.py check`, сборка лаунчера и `mods-catalog.yml` зелёные.

---

## 6. Сводка порядка и зависимостей

```text
M1 (Ассеты в contentDirs: звук, открытая музыка, VFX, камеры, FightAi, шрифты, открытое видео; отказ от libdmusic/bink в рантайме)
  │
  ▼
M2 (gothic-base-import → пакет base_gothic + единые схемы ContentRegistry + универсальные патчи)
  │
  ├──▶ M3 (Декларативный UI и уход от MENU.DAT)               ──┐  Приоритет 1
  └──▶ M4 (Полный WorldPack для server/ + bridge → gothic = 0) ──┤  (можно параллельно)
                                                                 ▼
                                               M5 (Декомпозиция GameScript → base_gothic поверх ModGameRules: M5a → M5b → M5c → M5d)
                                                                 │
                                                                 ▼
                                               M6 (SDK v3.0, JSON Schema, диагностика конфликтов, hot-reload данных, документация)
```

---

## 7. Принятые решения (2026-12-06)

1. **Упаковка `base_gothic` на шаге M2 — Вариант Б (прямой формат пакета с разовым переимпортом):** внешних игроков ещё нет, поэтому не вводим временный адаптер поверх старого `BaseStore`, а сразу переводим `gothic-base-import` на запись стандартной раскладки `base_gothic/{mod.json, data/, content/}` и закрываем долг `common/daedalus/classes.cpp`.
2. **DirectMusic (`.sgt`/`.sty`) и Bink (`.bik`) на шаге M1 — Вариант Б (перекодирование при импорте):** при локальном импорте базы G2 `gothic-base-import` рендерит DirectMusic в открытые треки (`.ogg`/`.opus`) и перекодирует `.bik` в открытый видеоконтейнер; игровой рантайм полностью освобождается от `libdmusic` и `bink`.
3. **Приоритет после M1 и M2 — сначала M3 + M4:** после закрытия ассетов (M1) и единого пакета `base_gothic` с патчами (M2) сразу делаем **M3 (декларативный UI без `MENU.DAT`)** и **M4 (полный `WorldPack` и `bridge → gothic = 0`)**, и только затем переходим к декомпозиции `GameScript` (**M5a–M5d**) и финализации SDK v3.0 (**M6**).

---

## 8. Журнал исполнения

- **2026-12-06 — План оформлен и утверждён:** зафиксированы аудит слоёв (`90f3775b1`), матрица покрытия ресурсов, дорожная карта M1–M6 и 3 архитектурных решения (раздел 7). Следующий шаг — **Phase M1**.
- **2026-12-06 — Phase M1 реализована (`feat/mod-rails-m1`):** все медиа- и системные ассеты переведены в единый стек `Resources::contentDirs()` / `modDataDirs()` (звуки/SFX, музыка `.ogg`/`.wav`, `VisualFX`, `Particles`, `Cameras`, `FightAi`, шрифты `.ttf`/UTF-8, видео `GVIDEO2`, переопределения анимаций поверх glTF и `.MDS`/`.MDH`); `libdmusic` и `TinySoundFont` полностью удалены из игрового рантайма и перенесены в офлайн-слой `import` (`MusicImport` → `MusicData` v2 `.wav` через `Dx8::Mixer`), `bink` подтверждён отсутствующим в рантайме; добавлен и пройден контракт `gothic-modkit-assets-contract` (standalone + `ashvale_demo` + G2 overlay). Следующий шаг — **Phase M2**.
- **2026-12-06 — Phase M2 в сборке и проверке (`feat/mod-rails-m2`):** `content-convert` выгружает `base_gothic` (`mod.json` `kind: "game"`, 19 `data/*.json`, единый `content/*` без симлинков), `ContentRegistry` расширен на 17 доменов, канонические алиасы `gothic:*` ↔ `base_gothic:*`, патчи `patches/*.json` с provenance/конфликтами и значком `ModHub`, рантайм-хуки на `Item`/`Npc`/`TradeDef`/`LootDef`/`Interactive`/`OU`/`SVM` и миграцию корневых модов в сохранениях v57–v59; добавлен контракт `gothic-modkit-patches-contract` (`check-modkit-patches`). Синтетические части `gothic-modkit-phase5-contract` и `gothic-modkit-patches-contract` пройдены; в G2-режиме и `gothic-vob-layer-test` выявлены две точечные регрессии (`interactive.cpp:101` `>` вместо `==` для `<world>_mob_<id>` и `voblayer.cpp:702/722/724` `parent_path().parent_path()` на `content/worlds/*`), направленные на исправление до финального гейта.
- **2026-12-07 — Phase M3 в сборке и проверке (`feat/mod-rails-m3`):** реализованы `ui_screens`/`ui_themes` в `ContentRegistry` (`modui_screens.h`, `contentregistry_ui.cpp`, `ModManifest::uiFiles`), экспорт `base_gothic/ui/*.json` (`basegothic_ui.{h,cpp}`) и слой 0 `assets/engine-core/ui/*.json`, примитивы `ModUiRenderer` (`moduirenderer_system.cpp`), `SystemScreens`/`SystemHud` с удалением `menudefinitions.cpp` из `gothic-base-runtime` и контракт `gothic-modkit-ui-contract`. Выявленный при скриншотной проверке паритета G2 дефект `MenuRoot::setMenu`/`GameMenu` (размер `0x0` и залипание `needToUpdate` до `pushMenu`) исправлен (`resize` в `GameMenu`, `onTick()`/`update()` в `MenuRoot::setMenu`, `MenuRoot::resizeEvent`) и закреплён регрессионным тестом в `modkit_ui_contract.cpp`. Пройдены `gothic-modkit-ui-contract` (standalone + `--g2`), `scripts/check_modkit_ui.py` (11 снимков), `scripts/check_ashvale_visual.py` (9 снимков), живые скриншоты паритета G2, `engine_layers.py` (`0`/`0`), `debt.py check` и `scripts/check.py run`.
- **2026-12-08 — Phase M5a (декомпозиция предметов, рун и заклинаний `GameScript` → `rpg` + `base_gothic/scripts/{items,spells}.luau`, `feat/mod-rails-m5a`):** схемы `ItemArchetype`/`ItemEffectsDef`, `SpellDef` (`SpellRecord`, `payment_mode`, `pre_cast_mode`, `effect_kind`, `summon`, `transform_npc`, `teleport_waypoint`, `collision` → `CollideMask`), `StatusSpec` (`vfx`, `sfx`, `ai_state_hint`, `control_flag`, `immune_guilds`) и патчи `patches/*.json` перенесены в `rpg` (`contentregistry_patch_effects.cpp`, `rpg_effects.{h,cpp}`: `ItemEffectRuntime`, `SpellRuntime`, `IScriptSymbolBridge`); `gothic-base-import` (`basegothic_effects.{h,cpp}`) выгружает полные декларативные таблицы `base_gothic/data/{items,spells,statuses}.json` и генерируемые `base_gothic/scripts/{items,spells}.luau`; `ModHost` (`modhost_effects.cpp`) получил многофайловую загрузку `"scripts"`, пер-ID индексацию хуков `item.{use_effect,equip,unequip}` / `spell.{mana,execute}` (0 пробуждений watchdog на нехукнутых записях),read-only-лимит `≤ 0,25 мс` на `spell.mana` и новые примитивы `query.*` / `tx:*` / `bridge.*`; `ModGameRules`, `Inventory`, `Npc` и `GameScript` делегируют эффекты в общий `rpg`-рантайм при сохранении побайтного паритета `day30`, `ZS_*`-машин состояний и сохранений `v59`. Добавлен постоянный контракт `gothic-modkit-m5a-contract` (`cmake/ModkitM5aTests.cmake`, `tests/modkit_m5a_effects_contract.cpp`).
- **2026-12-08 — Phase M5b (декларативные формулы боя, прогрессия, торговля, преступления и гильдии `GameScript` → `rpg`, PR #2160 влит в `main`):** расширены схемы `RulesDef` (`combat_formula`, `progression`, `trade`, `crime`, `transfer`) и `GuildRulesConfig` (`guild_config`, 66 `guilds` с `GuildValuesDef` и признаками, разрежённая таблица `attitudes`, `monster_attitudes`, наследование `GIL_PUBLIC` от `GIL_HUMAN` на `freeze()`); добавлен домен патчей `"guilds"` и отслеживание `rulesPatched()`/`rulesProgressionPatched()`/`modAttitudeOverrides` в `ContentRegistry`. `gothic-base-import` (`basegothic_rules.{h,cpp}`) выгружает полные `base_gothic/data/{rules,factions}.json`. В `ModHost` добавлен `FlagTradeQuoteHook`, `trade.quote` переведён в read-only контекст (`inReadOnlyHook`) и бюджет `syncHookBudgetUs` (`≤ 0,25 мс`). Реализован общий вычислитель `RpgRules` (`common/modkit/rpg_rules.{h,cpp}`), добавлен контракт `gothic-modkit-m5b-contract` (4 остаточных неблокирующих P2 оформлены в `#2163`).
- **2026-12-09 — Phase M5c (табличный C++-автомат распорядков, состояний и активностей в `rpg`, `feat/mod-rails-m5c`):** расширены схемы `ActivityDef` / `RoutineDef` (все поля `MobActivity`/`PointActivity`, `min_state_time`, `wake_kind`, `monster_window_*`, `scheme_bodystates`, `perception_ranges`), вынесен без потерь экспорт `basegothic_routines.{h,cpp}` (вкл. каталог штатных `ZS_*` и `scheme_bodystates`), реализован чистый `rpg`-рантайм `RpgRoutineRuntime` (`common/modkit/rpg_routines.{h,cpp}`) с нулём Luau на тиках 1M NPC и поддержкой `eventActivity`/`runActivityGesture`/`routineTimerDue`/`monsterRoutineWindowEnd`/`schemeToBodystate` в `ModGameRules` и `GameScript`; в `ModHost` добавлены дискретные хуки `routine.enter`/`routine.exit` за `FastFlag` с поддержкой `reloadScripts()`; добавлен контракт `gothic-modkit-m5c-contract` (`cmake/ModkitM5cTests.cmake`, `tests/modkit_m5c_routines_contract.cpp`).
