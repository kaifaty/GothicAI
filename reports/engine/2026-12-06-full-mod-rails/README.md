# Architectural plan: transfer of all resources and logic of the game to the rails of mods

Date: 2026-12-06<br>
Codebase section: `origin/main` (`90f3775b1`)<br>
Status: **accepted 2026-12-06; further Phase M1**<br>
Related documents: [Modkit architecture](../2026-11-28-modkit-architecture/README.md), [RPG-modquit](../2026-11-30-standalone-rpg-engine/README.md), [A guide to modding](../../../docs/modding.md), [Resource transfer](../../../docs/asset-migration.md), [GitHub Mod Store](../2026-11-30-github-mod-store/README.md), [Declarative statuses and timers](../2026-11-27-mass-far-sim/declarative-statuses-scheduler-api.md).

---

## 1. Purpose and framework

> See the [current architecture](../../../docs/architecture.md) for the responsibilities of the engine, Mod Kit and game packages across genres.

**Goal:** bring the mod platform to a state where **any resource, data table, interface screen, game rule and element of the AI world** lives on common mod rails and can be spot-changed or completely replaced without edits to the C++/Python engine code.  *Gothic II: Crow Night* itself becomes the root **`base_gothic` (`kind: "game"`)** game pack, loaded by the same pipeline as offline games (`ashvale_demo`) and custom mods (`kind: "mod"`).

**What is left in the (engine not a mod):**
-  `platform` — Vulkan/Metal render, streaming the world by bunk, Jolt physics, Recast/Detour navigation, audio/video output open format decoders (`.glb`, `.dds`, `.png`, `.wav`/`.ogg`/`.opus`), `FaceRig`, `SkeletonProfile` and cross-skeletal retargeting.
-  `rpg` layer – simulation of `World`, `Npc`, `Item`, `Inventory`, movement, close/long-range combat, magic `Society` (1M NPC), `WorldScheduler`, `StatusEffectSystem`, `ContentRegistry`, `ModHost` (Luau), `ModGameRules`, `ModUiRenderer`, and save serialization.
- The shared transport of the AI bridge (`bridge`) and the core of the Python server `gothic-ai` (memory, dialogue cycle, scheduler, adapters LLM/ASR/TTS), reading the entire subject world exclusively from the `WorldPack`.

**Severe performance and compatibility limitations:**
- The purpose of the architecture – **1 million NPC with 120 FPS (`8,33 мс` full-frame)** – is not weakened. Hot cycles of simulation, combat, trackfinding and `Society` remain in the native C++ layer of `rpg`, but **fully parameterized by declarative tables** (`JSON` + patches Data Stage). Imperative Luau is only called on domain events and synchronous hooks within the existing budgets (`≤ 0,25 мс` on sync-hook, `≤ 2,0 мс` per frame).
- Original Gothic II Assets (including reconverted) **they never get caught git**: The `base_gothic` packet is assembled locally on the player's machine from his copy of the game by the import tool, as the cache is now collected `BaseStore`.

---

## 2. Current status audit (`90f3775b1`)

Based on Modkit Phase 0–5B, Standalone RPG Engine Phase R0–R5 and improvements status/timer (#2004, #2009) the foundation is already separated from Gothic, but in the code base live in parallel **two-line**:
1. **Mod-contour** (`Resources::contentDirs()` + `ContentRegistry` + `ModHost` + `ModGameRules` + `WorldPack`) — multilayer, Modified, Works Without Files Gothic II.
2. **Contour Gothic II** (`BaseStore` +  `gothic` + part `server/src/gothic_ai/gamedata/`) layer – loads past the mod stack and holds game logic into the game C++.

### Census of layers ([`scripts/engine_layers.py`](../../../scripts/engine_layers.py))

| Layer | Files | Stroke | Turn on VM straight | Links in `gothic` | Status relative to purpose |
|---|---:|---:|---:|---:|---|
| `platform` | 544 | 150 375 | 0 | **0** | Clean engine |
| `rpg` | 331 | 96 260 | 0 | **0** | Clean frame RPG (`engine-rpg-link` green) |
| `gothic` | 249 | 57 625 | 26 | — | Main balance: `gamescript*.cpp` (**36 file / 17 133 string**), `GameMenu`, `Gothic`, definitions `BaseStore` |
| `import` | 42 | 14 490 | 20 | 81 | Disposable offline converter copy G2; **2** forbidden insertion `import → rpg` (`common/import/activitydefinitions.cpp`) |
| `bridge` | 60 | 14 269 | 0 | **44** | Requires a `gothic` unbundle in favor of interfaces `rpg` + `ModHost` |

Additionally, `common/daedalus/classes.cpp` remains **3 foreigner** (`NpcInstance::register_`, `ItemInstance::register_`, `DialogInstance::register_`), delayed until the scheduled shift `BaseFormat.cmake`.

### Resource coverage matrix and subsystems

| Category | Where he lives now | Through `contentDirs()` /stack? | Patchit `patches/*.json`? | Space for 100% Mod-Rail |
|---|---|---|---|---|
| **Textures and materials** | `BaseStore` + `content/materials.json` | Yes | Layer substitution | Bring `BaseStore` to the bottom layer of the stack |
| **Meshes, models, heads, VOB overlays** | `BaseStore` + `content/{meshes,models,characters,worlds}` | Yes | Substitution/overlace | Allowing patches for individual VOB/placement records |
| **Skeletons and glTF animations** | `SkeletonProfile` + `gltfskin` + `animretarget` + `animations/humanoid_base.*` | Yes (glTF) | Layer substitution | Unified redefinition of clips over the basic models G2 |
| **Particles (PFX)** | `BaseStore` + `particles.d/*.json` ([`particlecontent.cpp`](../../../Jivat/common/game/definitions/particlecontent.cpp)) | Yes | Overdefinition of the file | Reference sample for VFX/SFX |
| **Sounds and SFX** | Only `baseAudio` + [`SoundDefinitions`](../../../Jivat/common/game/definitions/sounddefinitions.cpp) | **No** | **No** | No `content/sounds/` and `data/sfx.json` on the stack |
| **Music** | Only `baseMusic` + DirectMusic ([`MusicDefinitions`](../../../Jivat/common/game/definitions/musicdefinitions.cpp)) | **No** | **No** | There are no open tracks `.ogg`/`.opus` and `data/music.json` |
| **VisualFX (VFX)** | Only [`VisualFxDefinitions`](../../../Jivat/common/game/definitions/visualfxdefinitions.cpp) from the `BaseStore` | **No** | **No** | No `content/vfx.d/*.json` (standalone is empty) |
| **Cameras and battle tactics** | [`CameraDefinitions`](../../../Jivat/common/game/definitions/cameradefinitions.cpp), [`FightAi`](../../../Jivat/common/game/definitions/fightaidefinitions.cpp) from `BaseStore` | **No** | **No** | No `data/cameras.json` and `data/fight_ai.json` |
| **Fonts and video/savers** | `BaseStore` + 1 satin `engine-core`; [`VideoWidget`](../../../Jivat/common/ui/videowidget.cpp) (Bink) | Partially | **No** | No `content/fonts/` stack and open video overlay |
| **Objects, recipes, quests, dialogues, factions** | Two parallel systems: `BaseStore` (G2) and [`ContentRegistry`](../../../Jivat/common/modkit/contentregistry.h) | Yes (for mods) | Partially | Reduce to uniform schemes; run-down G2 |
| **Worlds, NPC, MOB, spells, statuses, rules** | `BaseStore` (G2) and SDK v2 (`data/{worlds,npcs,mobs,spells,statuses,rules}.json`) | Yes (standalone) | Partially | Make `base_gothic` a source for G2 + patches |
| **Trade, trophies, accommodation, routines, activities** | Only `BaseStore` (`tradeinventorydata`, `deathtrophydefinitions`, `nativeworldplacement`, `activitydefinitionruntime`) | **No** | **No** | Take it out `ContentRegistry` + `patches/*.json` |
| **Localization, `OU` lines and `SVM`** | `BaseStore` (`basescripts`, `svmdefinitions`) + `server/gamedata/ou.py` | **No** | **No** | Single table of rows/voices in a stack with overlays |
| **Native UI (menu, HUD, inventory, diary, dialogues)** | `MENU.DAT` + hard-headed C++ ([`GameMenu`](../../../Jivat/common/ui/gamemenu.cpp) 1533, [`InventoryMenu`](../../../Jivat/common/ui/inventorymenu.cpp) 799, [`DialogMenu`](../../../Jivat/common/ui/dialogmenu.cpp) 640) | **No** | **No** | Translation to declarative `ui/*.json` over [`ModUiRenderer`](../../../Jivat/common/ui/moduirenderer.cpp) |
| **Game logic Gothic II** | C++ [`GameScript`](../../../Jivat/common/game/gamescript.cpp) (**36 file / 17 133 string**) | **No** | Just hooks | Transfer to Tables + Luau inside `base_gothic` over [`ModGameRules`](../../../Jivat/common/modkit/modgamerules.cpp) |
| **AI server (`WorldPack`)** | [`worldpack.py`](../../../server/src/gothic_ai/worldpack.py) (`places`, `characters`, `lore`, `communities`) + remains `gamedata/` | Partially | overlay `ai/` | Expand `gates`, `bandit_bounty`, `stash`, `quest_rewards`, `far_fight`, `svm_events`, `storygraph`, `ou`, prompts and profiles TTS |

---

## 3. Reference solutions and traps

| Reference | What we take | The main trap | Our solution |
|---|---|---|---|
| **Factorio (`base` fashionable)** | Basic game - the first mod in the stack; Data Stage Pass 1 () Pass 2 (patches) → `freeze` + tracking the source of each edit (`patchProvenance`) | Balance breakdown or hidden conflicts with a patch of one field with two modes | Deterministic loading order (`base_gothic` always `0`), explicit log `patchProvenance` conflicts in logs and Mod Hub, strict validation on `freeze()` |
| **OpenMW / TES** | A single multilayer VFS for all types of resources, without the difference "between a" base "and a mod" | Bloated memory when copying records and duplication of structures between "the old base" and "the new SDK" | One canonical type of domain entry in `ContentRegistry`; `BaseStore` mounted as the bottom layer of the stack, without a second parallel registry |
| **RimWorld / Clausewitz (Paradox)** | Declarative definitions of behavior, statutes, loot, and rules that fast-paced C++ | Removal of mass frame-by-frame cycles into scripting language kills FPS | `Society` (1M NPC), `MoveAlgo`, `StatusEffectSystem`, `WorldScheduler` basic combat remains native C++, controlled by JSON tables; Luau — only for rare events and plot/special logic |

### Critical traps are precisely for GothicAI
1. **Loss of byte parity of simulation:** in `GameScript` decomposition, any unnoticed discrepancy in the order of initialization or numbers will break `day30` and 24 h `npc-day-parity`. Each step of Phase M5 must accept a byte match of control hashes or an explicit (documented update when a conscious change in the formula is made).
2. **One-time re-import of the base is permissible (accepted 2026-12-06):** since there are no external players yet, we are not pulling the temporary adapter `BaseStore`eh M1–M2 translate immediately `gothic-base-import` on recording the standard layout of the `base_gothic/{mod.json,data/,content/}` package and open media formats (while closing `common/daedalus/classes.cpp` and 2 violations `import → rpg`).
3. **Outdated proprietary media formats (DirectMusic `.sgt`/`.sty`, Bink `.bik`):** external mod writers cannot create DirectMusic segments or Bink videos. With local import G2 `gothic-base-import` renders DirectMusic in open audio tracks (`.ogg`/`.opus`) and converts Bink to an open video container  `libdmusic` and `bink` are removed from the game’s random play (only in the offline layer `import`).
4. **The gap in compatibility of save `v59`:** transfer of stock entities to canonical ID `base_gothic:<name>` must maintain a transparent remaps of old ID numerical entities in `mods/manifest.json` and save loader.

---

## 4. Target architecture of a single stack

```text
┌────────────────────────────────────────────────────────────────────────────┐
│  Customized fashions (kind: "mod", sorted by dependency graph) │
│    mods/<mod_2>/{mod.json, data/, patches/, ui/, content/, scripts/, ai/}  │
│    mods/<mod_1>/{mod.json, data/, patches/, ui/, content/, scripts/, ai/}  │
├────────────────────────────────────────────────────────────────────────────┤
│  Root play package (kind: "game", exactly one active profile)        │
│    base_gothic (locally assembled G2)  or  ashvale_demo  or  ... │
├────────────────────────────────────────────────────────────────────────────┤
│  Engine system package (CC0 / OFL, in git)                                 │
│    assets/engine-core/{fonts/, textures/, animations/humanoid_base.*}      │
└────────────────────────────────────┬───────────────────────────────────────┘
                                     ▼
  ┌─────────────────────────┐  ┌──────────────────────────┐  ┌──────────────┐
  │ Resources::contentDirs  │  │ ContentRegistry (Pass 1  │  │  WorldPack   │
  │ (single-minded VFS-stack   │  │ + Pass 2 patches +       │  │  (single-minded AI- │
  │  asset: tex/mesh/anim │  │   freeze + provenance)   │  │   stack   │
  │  /sfx/music/vfx/font)   │  │                          │  │  server/)    │
  └────────────┬────────────┘  └────────────┬─────────────┘  └──────┬───────┘
               └──────────────┬─────────────┘                       │
                              ▼                                     ▼
        ┌──────────────────────────────────────┐          ┌──────────────────┐
        │ Clean engine: platform + rpg        │◀── v68 ─▶│ server/gothic-ai │
        │ (ModGameRules + ModHost + Society +  │          │ (hardcoded    │
        │  StatusEffectSystem + ModUiRenderer) │          │  Khorinis)       │
        └──────────────────────────────────────┘          └──────────────────┘
```

### Principle of Logic Separation (Three-layered Boundary)
- **The 1 layer is the engine (`platform` + `rpg`, C++):** render, physics, navigation, `Society`, `IndexedDeadlineHeap`, `StatusEffectSystem`, basic combat/animation, `ModUiRenderer`, sandbox Luau. **No knowledge of Khorinis, Innos, G2 guilds or specific quests.**
- ** 2 Layer – Declarative Data + Patches (`data/*.json`, `patches/*.json`, `ui/*.json`, `content/*`, `ai/*.json`):** 90% modification. Completely validated on `freeze()`They're not spending the budget Luau and work 1M NPC.
- ** 3 layer - Game and mod scripts (`scripts/*.luau`):** story forks, dialog conditions, non-standard mechanics of objects / spells, custom formulas and panels UI. Performed in isolated `lua_State` transactional `world.transaction`.

---

## 5. Step-by-step roadmap (Phase M1 – M6)

### Phase M1 — All media and system assets in `Resources::contentDirs()`
**Goal:** any visual, sound, musical, font and behavioral resource (VFX/camera/tactics) can be overridden or added to a modem.

**Volume of work:**
1. **Sounds and SFX:**
   - V [`Resources::implLoadSoundBuffer`](../../../Jivat/common/resources.cpp#L1308) search `.wav`/`.ogg` stacked `contentDirs()` (`content/sounds/`) in reverse order (last mod wins) before recourse to `baseAudio`.
   - In [`SoundDefinitions`](../../../Jivat/common/game/definitions/sounddefinitions.cpp) download basic presets + multilayer overlays `content/sfx.d/*.json` (or `data/sfx.json`) with support for standalone mode.
2. **Music ( `libdmusic` denial in the runtime):**
   - Add an open streaming player `.ogg`/`.opus` in [`GameMusic`](../../../Jivat/common/gamemusic.cpp) (crossfeid, loop, binding to `MusicTags` tags and zones of the world).
   - Transfer [`MusicDefinitions`](../../../Jivat/common/game/definitions/musicdefinitions.cpp) to the stack `data/music.json` / `content/music/`.
   - In the offline importer `gothic-base-import` render DirectMusic segments (`.sgt`/`.sty`) of the G2 base in the open audio tracks (`.ogg`/`.opus`) and remove/remove `libdmusic` from the game's runtime.
3. **VisualFX, camera-and-battle tactics:**
   - [`VisualFxDefinitions`](../../../Jivat/common/game/definitions/visualfxdefinitions.cpp) → multilayer loading of `content/vfx.d/*.json` according to the [`ParticleContent`](../../../Jivat/common/game/definitions/particlecontent.cpp) pattern (with cleaning of fields of the previous layer and working in the standalone).
   - [`CameraDefinitions`](../../../Jivat/common/game/definitions/cameradefinitions.cpp) →  `data/cameras.json` stack (camera modes, displacement, FoV, distance).
   - [`FightAi`](../../../Jivat/common/game/definitions/fightaidefinitions.cpp) →  `data/fight_ai.json` (stack tactics and probabilities of AI fighters’ receptions).
4. **Fonts, video (abandoning Bink in the Rentime) and redefining animations:**
   -  `Resources::implLoadFont` supports a multilayer `content/fonts/` (JSON UTF-8 atlases and TTF/PNG substitutions by font name).
   - V `gothic-base-import` transcode `.bik`-rollers G2 in an open video container transfer [`VideoWidget`](../../../Jivat/common/ui/videowidget.cpp) to the `content/video/` stack and open decoder, removing `common/bink` from the gaming slot.
   - Make sure that `meshes.json` / `animations/` in mods can redefine individual animation clips not only in standalone glTF rigs, but also on top of models G2.

**Acceptance criteria M1:**
- The new C++ contract `gothic-modkit-assets-contract`: mod without edits C++ replaces the sound of the impact (`.wav`/`.ogg`), the music theme (`.ogg`), VFX spells, stop cameras, tactics `FightAi`, font and screensaver - and in mode Gothic IIand standalone (`ashvale_demo`).
-  `Gothic2Notr` game runtime no longer has `libdmusic` and `bink` (dependencies checked by the link graph CMake).
- `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` (`forbidden_paths: []`), `gothic-ashvale-demo-contract` under `strace` (`forbidden=0`), live e2e `SCENARIO=load_rewind`, `engine_layers.py` (`+0`), `debt.py` (`+0`).

---

### Phase M2 — `BaseStore` as a root package `base_gothic` + universal patches
**Goal:** eliminate the split between "the Gothic II"base "and the modes"; make any database record available for `patches/*.json`.

**Volume of work:**
1. **Direct output of `gothic-base-import` to package format `base_gothic` (`kind: "game"`):**
   - Transfer `gothic-base-import` to direct generation of the standard layout of the `base_gothic/{mod.json, data/, content/}` package with a one-time reimport of the local (base without a temporary virtual adapter `BaseStore`). The packet is mounted to the position `0` immediately after `assets/engine-core` by the same bootloader as the one that is used `ashvale_demo`.
   - Remove the remaining **2 breach** `import → rpg` in `Jivat/common/import/activitydefinitions.cpp` and **3 foreigner** `*_Instance::register_` in `Jivat/common/daedalus/classes.cpp`.
2. **Harmonization of data schemas in `ContentRegistry`:**
   - Reduce stock definitions of `BaseStore` and SDK v2 circuits to uniform canonical structures:
     - `items`, `npcs`, `spells`, `dialogs`, `quests`, `factions`, `recipes`, `statuses`, `rules`, `worlds`, `mobs`;
     - new domains in `ContentRegistry`: `trades` (assortment of merchants by chapter), `trophies` (loot / trophies from monsters and NPC), `placements` (placement of NPC//VOB items in ID), `routines` and `activities` (activity orders and parameters), `strings` / `ou` / `svm` (localization, lines and metadata voiceovers).
3. **Universal Data Stage Pass 2 (`patches/*.json`):**
   - Expand [`ContentRegistry::applyPatchesJson`](../../../Jivat/common/modkit/contentregistry.h#L130) on **everything** listed domains: operations `merge`, `set`, `remove`, `array_add`, `array_remove`, `disable` according to canonical ID (`base_gothic:itmw_1h_sld_sword`, `base_gothic:vlk_413_bosper`, etc.).
   - Write `patchProvenance` for each changed field, issue clear warnings in conflicts between two modes and give a summary in the Mod Hub.
4. **Conservation compatibility `v59`:**
   - Provide transparent comparison of old ID numerical /NPC stock items/spells with `base_gothic:*` when loading existing saves `v57`–`v59`.

**Acceptance criteria M2:**
- `engine_layers.py report`: **0 stratification** and **0 rogue** throughout the repository.
- C++- `gothic-modkit-patches-contract` contract: Mod via `patches/*.json` changes the damage of the stock sword G2, the price of the goods from the merchant, the trophy from the wolf, the starting placement of the chest and the localization string; the second mod patches the same field - triggers deterministic `patchProvenance`; old `v59` save loads without loss.
-  `day30` and 24 h `npc-day-parity` parity at zero active (modes only `base_gothic`).

---

### Phase M3 — Modified UI and avoiding rigid `MENU.DAT`
**Goal:** all system screens (main menu, pause, settings, saves, inventory, trading/trench window, diary, character screen, dialogues, documents, chapter screensaver, game HUD) are described declaratively and can be patched or replaced by mods.

**Volume of work:**
1. **Single declarative layer `ui/*.json`:**
   - Expand [`ModUiRenderer`](../../../Jivat/common/ui/moduirenderer.cpp) with the missing primitives of system screens: drag-and-drop slots grid with /3D preview (`ItemGrid`), HP/MP bands/endurance/experience data-referenced (`DataBind`), thumbnail save list, scrollable document with print/background, wheel/list of dialog lines.
   - Introduce in `ContentRegistry` register `ui_screens` and `ui_themes` (`ui/*.json` + patches `patches/*.json`), allowing you to change the skin / font / location of the widgets, and completely replace the screen on the ID (`gothic:hud`, `gothic:inventory`, `gothic:journal`, `gothic:dialog`, `gothic:pause_menu`, `gothic:main_menu`, `gothic:document`, `gothic:chapter`).
2. **Convert and replace old screens:**
   - `gothic-base-import` either translates `MenuDefinitions` (`MENU.DAT`) layouts into declarative `base_gothic/ui/*.json`, or `base_gothic` delivers a canonical set of layouts with visual parity Gothic II.
   - Gradually translate `GameMenu`, `InventoryMenu`, `DialogMenu`, `DocumentMenu`, `ChapterScreen` and HUD to read active circuitry from `ContentRegistry` (with a temporary rollback switch for the time of acceptance).

**Acceptance criteria M3:**
- Screenshot regression `scripts/check_modkit_ui.py` + `scripts/check_ashvale_visual.py` + visual check of G2 (screens inventory, trading, diary, dialogue, pause, HUD).
- Mod example changes the layout of HUD and the inventory theme only through `ui/*.json` + `content/textures/` without a single line C++.
- Zero dependence of the random on the binary `MENU.DAT`.

---

### Phase M4 — Complete `WorldPack` for AI server and uncoupling `ai_bridge` from layer `gothic`
**Goal:** all the subject content of AI residents (world data, laws, transaction economics, voices, system bumps, plot graph) lives in `base_gothic/ai/` and overlay mods; `ai_bridge` no matter the layer `gothic`.

**Volume of work:**
1. **Completion `WorldPack` ([`worldpack.py`](../../../server/src/gothic_ai/worldpack.py)):**
   - Translate the remaining [`server/src/gothic_ai/gamedata/`](../../../server/src/gothic_ai/gamedata) files to standard (optional) `WorldPack` sections with support for `<mod>/ai/` overlays and patches ID:
     - `gates.json`, `bandit_bounty.json`, `stash.json`, `quest_rewards.json`, `far_fight.json`, `svm_events.json`;
     - `story.json` / `storygraph` (declarative plot nodes and chapter transitions);
     - `ou.json` (line/voice base and extension of its mods);
     - `voices.json` (binding of TTS voice, timbre and reference profiles to characters and archetypes);
     - `prompts.json` (world tone, era, forbidden topics, pattern of system instructions for LLM).
   - Transfer Khorinis data from hard Python code defaults to the `base_gothic/ai/` package (with 100% parity at launch with a profile `base_gothic`).
2. **The `ai_bridge` decoupling from the layer `gothic`:**
   - Remove all **44 insertion `bridge → gothic`**: Translate the entire NPC, inventory, trades, story, quests, voice and world in `Jivat/ai_bridge/` to pure layer interfaces `rpg` (`GameRules`, `GameHost`, `ContentRegistry`, `ModHost`, `World`).
   - Consolidate the `bridge → gothic = 0` rule in [`scripts/engine_layers.py`](../../../scripts/engine_layers.py).

**Acceptance criteria M4:**
- `engine_layers.py`: `bridge → gothic = 0` (rule-barred CI).
- Full run of `server/tests/` (including extended `test_worldpack.py`): Mod overlay changes NPC voice, adds community rule, rules prompt world and adds nod `storygraph` without edits Python.
- Alive e2e-A dialogue scenario with AI-NPC in Gothic II ot standalone `ashvale_demo`.

---

### Phase M5 — Decomposition of `GameScript` (17 133 string) in `base_gothic` over `ModGameRules`
**Goal:** translate Gothic II itself from the monolithic C++ class `GameScript` on the overall pipeline `ModGameRules` + `ContentRegistry` + `ModHost`,  G2 logic is as modifiable as in standalone games.

The transfer is broken down into **4 subwave**, each with its own PR and mandatory byte parity:

1. **M5a — Objects, runes and spells** (`gamescript_itemroutines.cpp`, `gamescript_items.cpp`, `gamescript_spells.cpp`, `gamescript_combatspells.cpp` — ~2 480 line):
   - Translate typical effects of items (potions, food, books, armor sets, temporary buffs) and spells (damage, call, transformation, light, teleport, status effects) to declarative schemes `data/items.json`, `data/spells.json`, `data/statuses.json`.
   - Special quest items and unique spells to transfer to `base_gothic/scripts/items.luau` and `spells.luau`.
2. **M5b — Combat Formulas, Rules, Guilds, Training, Trade and Trophies** (`gamescript_rules.cpp`, `gothicguildtraits.h`, `gamescript_herocontrols.cpp`, `gamescript_inventorytransfer.cpp` — ~1 930 line):
   - Delete the guild relationship matrix, damage/protection/critic/fall/experience formulas, LP learning thresholds and theft/crime rules in `base_gothic/data/rules.json` and `data/factions.json` + configurable hooks `combat.formula` / `level.up` / `trade.quote`.
3. **M5c — Regularities, states of people/monsters and activities** (`gamescript_humanstates.cpp`, `gamescript_monsterroutines.cpp`, `gamescript_socialroutines.cpp`, `gamescript_activities.cpp`, `gamescript_movementroutines.cpp`, `gamescript_pointroutines.cpp`, `gamescript_monsterroam.cpp` — ~4 660 line):
   - **It is critically important to 1M NPC / 120 FPS:** not to carry the tics of the routines into Luau. Put it in a layer instead `rpg` pure **table-controlled state/activity automaton** (C++), and all specific arrangements `ZS_*`, timetables, thresholds of perception and sets of animations / objects describe declaratively in `base_gothic/data/routines.json` and `data/activities.json` (with the ability to patch and add new states with mods, plus rare Luau colbacks for entry/exit events).
4. **M5d — Story, chapters, triggers, quests, dialog conditions and external challenges** (`gamescript_storyhost.cpp`, `stockstoryprograms.cpp`, `gamescript_externals.cpp`, `gamescript.cpp`, `gamescript_npc.cpp`, `gamescript_npcs.cpp`, `gamescript_placement.cpp`, `gamescript_programs.cpp` — ~6 300 line):
   - Translate stock dialogue programs, branch conditions, chapter transitions, quest flags and script triggers to `base_gothic/data/{quests,dialogs}.json` + `base_gothic/scripts/story/*.luau` ( `gothic-base-import` translator generates declarative tables and/or Luau modules when locally importing the base G2).
   - Switch to Gothic II to `GameSession` to `ModGameRules`, reduce the `gothic` layer to a thin compatibility layer (or completely eliminate), update `engine_layers.py`.

**Acceptance criteria for M5 (for each subwave M5a–M5d):**
- **100% simulation parity:** `day30`  Mac and 24 hours `npc-day-parity`  `dev-ubuntu`.
- **Lack of performance regression:**  1M window test bench `ResidentDistrict` (120 FPS / `p99 ≤ 8,33 мс`) the P95 battle test bench is not degraded.
- Full e2e run Gothic II (`load_rewind`, dialogue, trade, combat, magic, crafting, save/download `v59`).
- Live test modification: test mod changes stock formula, NPC schedule and G2 quest branch **0 editing C++**.

---

### Phase M6 — Authors' Toolkit, SDK v3.0, Documentation and hot-reload Delta
**Goal:** make the platform convenient for people and coding agents, close the accumulated discrepancies of documentation and speed up the cycle of mod development.

**Volume of work:**
1. ** SDK v3.0 and validation:**
   - To bring to a uniform form `sdk/` (closing the gap between the `sdk/v1/`,  `2.0.0` version and `SDK v1.4` header in [`docs/modding.md`](../../../docs/modding.md)), update `gothic_sdk.d.luau`, `api.md`, `llms.txt` and `.agents/skills/modding/SKILL.md`.
   - Create JSON Schema for all domains (`sfx`, `music`, `vfx`, `cameras`, `fight_ai`, `trades`, `trophies`, `placements`, `routines`, `activities`, `ui`, `ai/*`) and check them with `gothic-mod validate` and in CI `mods-catalog.yml`.
2. **Conflict Diagnostics and Quick Editing Cycle:**
   - Add the patch conflict indicator (`patchProvenance`) tab to In-Game Mod Hub and launcher (`ModsPanel.svelte`).
   - Speed up `mod reload --data`: Rereading changed JSON data, UI layouts and text assets without restarting the process completely (for heavy worlds/meshes, it remains `--full`).
3. **Advanced reference rig and animation in `engine-core` (tail Phase R5):**
   - Add an optional full 65 bone UE/MPFB rig and an enhanced CC0 animation set on top of the current 24 bone `humanoid_base.json`.

**Acceptance criteria M6:**
- `gothic-mod validate`  100% checks `base_gothic`, `ashvale_demo` and all modes in the `mods/examples/`.
- Full through check "Clean Agent on `llms.txt` Collects Total Conversion/Platch Mode, Changing Assets, Sounds, UI, Rules, Schedule and AI Lore, Without a Single Edit C++/Python".
- `scripts/check.py run --all`, `debt.py check`, `engine_layers.py check`, launcher assembly and `mods-catalog.yml` green.

---

## 6. Summary of order and dependencies

```text
M1 (Ассеты в contentDirs: звук, открытая музыка, VFX, камеры, FightAi, шрифты, открытое видео; отказ от libdmusic/bink в рантайме)
  │
  ▼
M2 (gothic-base-import → пакет base_gothic + единые схемы ContentRegistry + универсальные патчи)
  │
  ├──▶ M3 (Declarative UI escaping MENU.DAT)               ──┐  Priority 1
  └──▶ M4 (Complete WorldPack for server/ + bridge → gothic = 0) ──┤  (parallel)
                                                                 ▼
                                               M5 (Декомпозиция GameScript → base_gothic поверх ModGameRules: M5a → M5b → M5c → M5d)
                                                                 │
                                                                 ▼
                                               M6 (SDK v3.0, JSON Schema, диагностика конфликтов, hot-reload данных, документация)
```

---

## 7. Decisions taken (2026-12-06)

1. ** `base_gothic` packaging at step M2 – Option B (direct package format with one-time re-import):** there are no external players yet, so do not enter a temporary adapter over the old `BaseStore`, and immediately transfer `gothic-base-import` to write the standard `base_gothic/{mod.json, data/, content/}` layout and close the debt `common/daedalus/classes.cpp`.
2. **DirectMusic (`.sgt`/`.sty`)  Bink (`.bik`) in step M1 – Option B (transcoding upon import):** local import of G2 `gothic-base-import` base renders DirectMusic in open tracks (`.ogg`/`.opus`) and transcodes `.bik` into an open video container; the game is completely free of `libdmusic` and `bink`.
3. **Priority after M1 and M2 – first M3 + M4:** after closing the assets (M1) and the unified `base_gothic` packet with patches (M2), we immediately do **M3 (declarative UI without `MENU.DAT`)** and **M4 (full `WorldPack` and `bridge → gothic = 0`)**, then we move on to the decomposition of `GameScript` (**M5a–M5d**) and finalization SDK v3.0 (**M6**).

---

## 8. Journal of Execution

- **2026-12-06 — Plan finalized and approved:** audit of layers (`90f3775b1`), resource coverage matrix, M1–M6 and 3 roadmap of architectural solutions (section 7). Next step — **Phase M1**.
- **2026-12-06 — Phase M1 implemented (`feat/mod-rails-m1`):** all media and system assets are transferred to a single `Resources::contentDirs()` / `modDataDirs()` stack (/SFX sounds, music `.ogg`/`.wav`, `VisualFX`, `Particles`, `Cameras`, `FightAi`, typeface `.ttf`/UTF-8video `GVIDEO2`, overriding animations over glTF and `.MDS`/`.MDH`); `libdmusic`  `TinySoundFont` is completely removed from the game’s runtime and moved to the offline `import` (`MusicImport` → `MusicData` v2 `.wav` via `Dx8::Mixer`), `bink` confirmed missing in the Rentime; contract added and passed `gothic-modkit-assets-contract` (standalone + `ashvale_demo` + G2 overlay). Next step — **Phase M2**.
- **2026-12-06 — Phase M2 assembly-check (`feat/mod-rails-m2`):** `content-convert` unloads `base_gothic` (`mod.json` `kind: "game"`, 19 `data/*.json`, a single `content/*` without simlinks) `ContentRegistry` extended to 17 domains, canonical `gothic:*` ↔ `base_gothic:*`,  `patches/*.json` patches with provenance/conflicts and `ModHub`, hop-hook `Item`/`Npc`/`TradeDef`/`LootDef`/`Interactive`/`OU`/`SVM` and migration of root modes in save v57–v59; contract `gothic-modkit-patches-contract` (`check-modkit-patches`). Synthetic parts of `gothic-modkit-phase5-contract` and `gothic-modkit-patches-contract` passed; in G2 mode and `gothic-vob-layer-test`, two point regressions were detected (`interactive.cpp:101` `>` instead of `==`  `<world>_mob_<id>` and `voblayer.cpp:702/722/724` `parent_path().parent_path()` on `content/worlds/*`), aimed at fixing to the final gate.
- **2026-12-07 — Phase M3 assembly-check (`feat/mod-rails-m3`):** implemented `ui_screens`/`ui_themes` in `ContentRegistry` (`modui_screens.h`, `contentregistry_ui.cpp`, `ModManifest::uiFiles`), `base_gothic/ui/*.json` (`basegothic_ui.{h,cpp}`) and 0 `assets/engine-core/ui/*.json`, primitives `ModUiRenderer` (`moduirenderer_system.cpp`), `SystemScreens`/`SystemHud` with `menudefinitions.cpp` removed from `gothic-base-runtime` and contract `gothic-modkit-ui-contract`. Identified during a screenshot check of G2 parity defect `MenuRoot::setMenu`/`GameMenu` ( `0x0` size and `needToUpdate` to `pushMenu`) corrected (`resize` in `GameMenu`, `onTick()`/`update()` in `MenuRoot::setMenu`, `MenuRoot::resizeEvent`) and fixed by a regression test in `modkit_ui_contract.cpp`. Passed `gothic-modkit-ui-contract` (standalone + `--g2`), `scripts/check_modkit_ui.py` (11 images), `scripts/check_ashvale_visual.py` (9 images) live screenshots of parity G2, `engine_layers.py` (`0`/`0`), `debt.py check` and `scripts/check.py run`.
- **2026-12-08 — Phase M5a (decomposition `GameScript` → `rpg` + `base_gothic/scripts/{items,spells}.luau`, `feat/mod-rails-m5a`):**  `ItemArchetype`/`ItemEffectsDef`, `SpellDef` (`SpellRecord`, `payment_mode`, `pre_cast_mode`, `effect_kind`, `summon`, `transform_npc`, `teleport_waypoint`, `collision` → `CollideMask`), `StatusSpec` (`vfx`, `sfx`, `ai_state_hint`, `control_flag`, `immune_guilds`) and `patches/*.json` patches moved to `rpg` (`contentregistry_patch_effects.cpp`, `rpg_effects.{h,cpp}`: `ItemEffectRuntime`, `SpellRuntime`, `IScriptSymbolBridge`); `gothic-base-import` (`basegothic_effects.{h,cpp}`) uploads full `base_gothic/data/{items,spells,statuses}.json` declarative tables and generated `base_gothic/scripts/{items,spells}.luau`; `ModHost` (`modhost_effects.cpp`) I got a multi-file download `"scripts"`ple-ID hooking `item.{use_effect,equip,unequip}` / `spell.{mana,execute}` (0 wake-up watchdog on the non-foolish recordings)read-onlylimit `≤ 0,25 мс` on `spell.mana` and new primitives `query.*` / `tx:*` / `bridge.*`; `ModGameRules`, `Inventory`, `Npc`  `GameScript` delegates effects to the total `rpg`-runtime while maintaining the byte parity of `day30`, `ZS_*`-state and save machines `v59`. A permanent contract has been added `gothic-modkit-m5a-contract` (`cmake/ModkitM5aTests.cmake`, `tests/modkit_m5a_effects_contract.cpp`).
- **2026-12-08 — Phase M5b (declarative Formulas of Combat, Progression, Trade, Crimes and Guilds `GameScript` → `rpg`, PR #2160 pour `main`):** expanded `RulesDef` (`combat_formula`, `progression`, `trade`, `crime`, `transfer`) and `GuildRulesConfig` (`guild_config`, 66 `guilds` with `GuildValuesDef` and features sparse `attitudes`, `monster_attitudes`, `GIL_PUBLIC` inheritance from `GIL_HUMAN`  `freeze()`);  `"guilds"` patch domain and `rulesPatched()`/`rulesProgressionPatched()`/`modAttitudeOverrides` tracking added to `ContentRegistry`. `gothic-base-import` (`basegothic_rules.{h,cpp}`) discharge `base_gothic/data/{rules,factions}.json`.  `ModHost` added `FlagTradeQuoteHook`, `trade.quote` translated into read-only context (`inReadOnlyHook`) and budget `syncHookBudgetUs` (`≤ 0,25 мс`). Implemented a common `RpgRules` (`common/modkit/rpg_rules.{h,cpp}`) computer, added a `gothic-modkit-m5b-contract` (4 residual non-blocking P2 issued in the `#2163`).
- **2026-12-09 — Phase M5c (table C++-automatic of orders, states and activities in `rpg`, `feat/mod-rails-m5c`):** extended `ActivityDef` / `RoutineDef` (all `MobActivity`/`PointActivity`, `min_state_time`, `wake_kind`, `monster_window_*`, `scheme_bodystates`, `perception_ranges`),  `basegothic_routines.{h,cpp}` export was made without loss (including the catalog of `ZS_*` and `scheme_bodystates`), A `rpg`-free `RpgRoutineRuntime` (`common/modkit/rpg_routines.{h,cpp}`) with zero Luau   1M NPC and support `eventActivity`/`runActivityGesture`/`routineTimerDue`/`monsterRoutineWindowEnd`/`schemeToBodystate` in `ModGameRules` and `GameScript`;  `ModHost` adds `routine.enter`/`routine.exit` discrete hooks for `FastFlag` with support `reloadScripts()`; contract `gothic-modkit-m5c-contract` (`cmake/ModkitM5cTests.cmake`, `tests/modkit_m5c_routines_contract.cpp`).
- **2026-12-09 — Phase M5d (declarative quests, dialogs, chapters & triggers in `rpg`, merged to `main`):** `base_gothic/data/{quests,dialogs,chapters,triggers}.json` exported via `basegothic_story.{h,cpp}`, `RpgStoryRuntime` (`rpg_story.*`, `rpg_story_host.cpp`) persisted in `ModStateStore`, Luau hooks `dialog.{can_show,choices,exec}`/`chapter.enter`/`trigger.fire` + `quest.changed`, `gothic-modkit-m5d-contract` (`check-modkit-m5d`) and byte-exact `day30` parity.
- **2026-12-13 — Phase M6 (`M6a–M6e`, SDK v3.0.0, JSON Schemas, `patchProvenance` + `mod reload --data/--full`, 65-bone UE/MPFB rig, docs consolidation & `llms.txt` E2E — COMPLETED):**
  - **M6a (PR #2187):** Unified SDK v3.0.0 SSOT (`sdk/v3/{gothic_sdk.d.luau,api.md}`), `sdk_api` `1.x/2.x/3.x`, bidirectional live-runtime contract `gothic-modkit-m6a-contract` (`check-modkit-m6a`).
  - **M6b (PR #2188):** 47 Draft 2020-12 JSON Schemas in `sdk/v3/schemas/`, zero-dep validator `scripts/gothic_mod_schemas.py`, `gothic-mod validate` wired into `.github/workflows/mods-catalog.yml`, `scripts/tests/test_mod_schemas.py` (residual P2s in `#2189`).
  - **M6c (PR #2190):** Mod Hub 4th tab `"Patches & Conflicts"` (`<= 96` nodes / `<= 48` list items), transactional state-preserving `mod reload --data` + destructive fresh-session `mod reload --full`, launcher `scan_patch_provenance` (`mods.py`) & `ModsPanel.svelte` conflict inspector, `gothic-modkit-m6c-contract` (`check-modkit-m6c`, residual P2s in `#2191`).
  - **M6d (PR #2192):** Optional 65-bone UE/MPFB rig `assets/engine-core/animations/humanoid_ue65.json` (`53 game_engine` + `12 TWISTS`, `144.7 KiB`, `CC0 1.0`) + extended 37-clip `humanoid_base.json`, 30 finger phalanges + 12 analytical twist bones in `SkeletonProfile` / `AnimRetarget`, opt-in selection in `Resources::defaultHumanoidAnimLibrary`, `check-gltf-skin`, `check-xsoma-anim-migration` (3856 checks), `check_ashvale_visual.py` (9/9), `scripts/island.sh` (`passed: true`, `forbidden_paths: []`), `day30` byte-exact (residual P2s in `#2193`).
  - **M6e (`feat/mod-rails-m6e`):** Self-contained `sdk/v3/llms.txt` authored, obsolete `sdk/v1/` removed, all docs/skills/maps synchronized to SDK v3.0, clean-agent `llms.txt` E2E verified with `0` C++/Python edits, permanent contract `gothic-modkit-m6e-contract` (`check-modkit-m6e`), and full Phase M6 Section 5 final gate matrix green.
- **2026-12-14 — Phase M7 (`M7a–M7f`, Retirement of `GameScript` & Full Cutover to `ModGameRules` — COMPLETED):**
  - **M7a–M7e (PRs `#2200`, `#2201`, `#2202`, `#2204`, `#2206`, `#2207`, `#2209`):** Moved `NpcInstance`/`ItemInstance`/`DialogInstance` and `StartupFloor`/`RpgWorldStartup` to `rpg`; unified effects/spells/trophies/hero controls (`RpgHeroControls`, `RpgTrophyRuntime`), table-driven routines/behaviors (`RpgRoutineRuntime`, 0 Luau/tick for 1M NPC), crime (`RpgCrimeRuntime`), perceptions (`RpgPerceptionRuntime`), and combat/spell-victim FSM (`RpgCombatFsmRuntime`) under `ModGameRules` + `base_gothic/scripts/story_hooks.luau`.
  - **M7f-1 (`#2211`) & M7f-2a (`#2213`):** Added `RpgStoryProgramRunner` (`rpg_story_programs.*`, `rpg_story_externals.cpp`), unified `ModStoryHost`, `base_gothic/data/ambient_dialogs.json`, `syncStockRoutineIds`, `stockCombatStates`, `ambient_inv`, `NpcWorldData::loadGlobals`, `runWorldStartup`/`runWorldEntry`; verified 100.00% `day30` and bidirectional `v59` save/load parity against `GameScript`.
  - **M7f-2b (`feat/mod-rails-m7f2b`, `Closes #2214`):** Switched `GameSession` unconditionally to `ModGameRules`, migrated all callers and active contracts from `World::script()`/`GameScript` to `GameRules`/`ModGameRules`, moved `DamageCalculator` to `rpg`, deleted all 25 legacy `gamescript*.{h,cpp}` files, `activitydefinitionruntime.{h,cpp}`, and 10 superseded `GameScript`-friend test files. Zero `GameScript` remains in the codebase.
