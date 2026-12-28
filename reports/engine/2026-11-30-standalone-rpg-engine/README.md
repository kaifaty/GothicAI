# Architectural plan: RPG engine, where the game is built on top of the modkit

Date: 2026-11-30 (`origin/main` after PR #1909)
Status: **accepted 2026-11-30; Phase R0–R3 completed Phase R4**
Related documents: [The Boundary of the Engine and Gothic](../2026-11-10-engine-layers/README.md), [Empty island](../2026-11-13-empty-island/README.md), [Modkit architecture](../2026-11-28-modkit-architecture/README.md), [A guide to modding](../../../docs/modding.md), [GitHub Mod Store](../2026-11-30-github-mod-store/README.md).

---

## 1. Purpose and framework

**Goal:** turn the `platform` + `rpg` + `modkit` + `server` stack into an open stack **3D Action-RPG resident-engine** (General Guidelines – *Gothic*, *The Witcher*, *Kingdom Come*):
- the engine delivers a common platform (render, streaming of the world, Jolt physics, Detour navigation, character and combat, routines, sandbox Luau, Mod-UI, save, AI bridge);
- **play-by-play** (world, NPC, quests, dialogues, battle formulas, magic/signs, UI/HUD, ENT and laws for AI-NPC) is collected and connected as **mode-pack** (`kind = "game"` + conventional addons `kind = "mod"`), including in general **fileless Gothic II**;
-  *Gothic II: Crow Night* becomes one of the connected game profiles (`base_gothic`) on top of the same framework.

> **Scope update (2026-12-24).** The genre restriction below applied to this milestone. The [current architecture](../../../docs/architecture.md) allows other genres and keeps game rules in packages.

**Original scope:** we make **not** universal engine for any genres shooter, (strategy, platformers, isometry). Third-person controller, close/long-range combat, magic, inventory, crafting, NPC routines and AI dialogues remain native high-performance C++/Python engine systems, and mods customize and extend them through data (`JSON`) and sandbox `Luau`.

---

## 2. Where we are now (code audit)

According to [`scripts/engine_layers.py`](../../../scripts/engine_layers.py) measurements and source verification, the project has already passed approximately **60–65% path** to an independent RPG platform:

| Layer | Files | Stroke | Connection with VM Daedalus | Connection with `gothic` | He already knows |
|---|---:|---:|---:|---:|---|
| `platform` | 448 | 112 068 | **0** | **0** | Vulkan/Metal rendering, streaming of the world by chunks 64 m, Jolt physics, Detour navmesh, sound, open formats (`.glb`, `.dds`, JSON). Proven by `engine-platform-link` build and `engine-island` run under `strace` without Gothic files. |
| `rpg` | 285 | 81 479 | **0** | **30** (+23 `tools`) | `World`, `Npc`, `Item`, `Inventory`, `MoveAlgo`, `Melee`/`Bow`/`Dodge`/`Parry`/`Stamina`/`Posture`, `Society`, `ModHost` (Luau SDK v1.4), `ContentRegistry` (the order is already reserved `base_gothic first`), `RealWorldAdapter`, `ModUi`. The pure abstractions of [`GameRules`](../../../Jivat/common/game/gamerules.h) are already highlighted and [`GameHost`](../../../Jivat/common/game/gamehost.h). |
| `gothic` | 278 | 59 047 | 27 straight / 89 of everything | — | `GameScript` (implementation of `GameRules` for G2), `GameSession`, `Gothic`, `MainWindow`, `ui/` menu, triggers, DirectMusic. |
| `bridge` + `server/` | 60 C++ + Python | — | — | 58 C++ | AI residents are already reading the world almost entirely from modular JSON to `server/src/gothic_ai/gamedata/` (`places.json`, `characters.json`, `lore.json`, `gates.json`, `quest_rewards.json`, `far_fight.json`, `svm_events.json`). Gothic binding is point (`COMMUNITIES`/`_GUARD_GUILDS` in `crimes.py`/`crime_law.py`,  `story.json`/`ou.py` is mandatory for modules). |

### Exact list of remaining leads

1. **V `rpg` (`engine_layers.py`):**
   - **30 inclusions `rpg → gothic`** (concentrated in `vob.cpp` — 13, `worldobjects.cpp` — 7, `world.cpp` — 5, `npc.cpp` — 4, and 1 in `itemdefinitionresolve.h`, `playercontrol.cpp`, `serialize.cpp`): triggers (`abstracttrigger.h`, `movetrigger.h`, `pfxcontroller.h`, `triggerworldstart.h`), cut scene cameras (`cscamera.h`), `globaleffects.h`, `gamemusic.h`, `inventorymenu.h`, `savegameheader.h`, `itemdefinitionruntime.h`.
   - **23 insertion `rpg → tools`**: test/training probes (`navdemos.h`, `bodyarena.h`, `bodytrajectory.h`, `npcdayjournal.h`, `navbench.h`) that need to be inverted via the observer/hook interface.
   - **3 member-definition** in `common/daedalus/classes.cpp` (`NpcInstance::register_`, `ItemInstance::register_`, `DialogInstance::register_`).
   - `GameSession` (`common/game/gamesession.h`) it stores a specific `GameScript` instead of a polymorphic `std::unique_ptr<GameRules>` and lives in a layer `gothic`.
2. **Launch without `GOTHIC_DIR`:** `Gothic` / `MainWindow` waiting for the Gothic base (CP1251, UI-textures, cursor, starting `.zen` / world)  `island` is a separate minimum program over `platform` without `rpg` and `modkit`.
3. **Gaps Modkit SDK v1.4:** mods can now create items, recipes, quests, dialogues, factions, UI panels /HUD/settings/hotkeys and fight/magic/loot hooks, but **cannot** declaratively ask:
   - map/world (`worlds.json` + `.glb` + trigger zones + light/weather);
   -  NPC and Monster Archetypes (`npcs.json`: Appearance /GLB, Stats, Equipment, Guild, Order, Combat Tactics);
   - interactive objects (`mobs.json`: stations, chests, doors, bonfires) and spells/signs (`spells.json`);
   - role rules (`rules.json`: attributes, level curve, stops fighting, layout of the basic HUD);
   - squatting and moving entities from Luau (`tx:spawn_npc`, `tx:spawn_item`, `tx:teleport`, `events.on("modkit:zone_enter")`).
4. **AI server gap (`server/`):** there is no abstraction of the plug-in "world package" (`WorldPack`), so `places.json`, `characters.json`, `lore.json`, `COMMUNITIES` and `story.json` always read as Khorinis from the Gothic II.

---

## 3. How others decide and what traps they have

| Reference | Design | The main trap | Our solution |
|---|---|---|---|
| **Factorio** | The base game itself is a `base` mod lying on top of the engine; Data Stage Pass 1/2 + registry Freeze + Deterministic Loading Order | The complexity of migration, if the engine from scratch was written for one game | We have `ContentRegistry` already two-pass and knows the order `base_gothic first`; translate the rules gradually through the existing `GameRules`. |
| **OpenMW** | Common engine + [Game Template](https://openmw.readthedocs.io/en/stable/reference/modding/openmw-game-template.html) (empty island without Morrowind) + Lua sandbox | "Independence on paper:"when deleting the original files, the demo fell on hidden assets (fonts, icons, default sounds) | Hard gate acceptance (as in `scripts/island.sh`): build `engine-rpg-link` + run standalone demo in a clean environment under `strace` with **zero-point** access to `GOTHIC_DIR` and `JIVAT_BASE`. |
| **Skyrim / Creation Engine** | Total Conversion (`Enderal`) replaces the entire `.esm` master file | Scripts without strict limits break FPS and saves when removing / updating mods | Isolated `lua_State` (`8 МиБ`, watchdog `2.0 мс` / `0.25 мс`),  SDK transaction, v58+ save with `registry_map` and `migrations.luau`. |
| **REDengine (Witcher 3)** | Modular action combat (evasion/reroll, parrying, signs, alchemy, scales) + script graphs | Closed C++ monolith, difficult for modders | Basic physics, animation, parrying, dodging and stamina are already in `rpg` on C++ (120 FPS), and parameters, signs, alchemy, formulas and HUD are customized via `rules.json` + `Luau`. |

---

## 4. Targeted architecture

```text
┌──────────────────────────────────────────────────────────────────────┐
│  Game and mod packages (`.gmod` or folder, single-minded GitHub Mod Store)     │
│  ┌──────────────────────────────┐  ┌──────────────────────────────┐  │
│  │  Profile `base_gothic`       │  │  Own RPG (`kind = "game"`)  │  │
│  │  (base Gothic II + addon)   │  │  squirrell. `ashvale_demo`        │  │
│  │  implement `GothicRules`     │  │  0 gothic, `ModRules` │  │
│  └──────────────────────────────┘  └──────────────────────────────┘  │
├──────────────────────────────────────────────────────────────────────┤
│  Open package `engine-core` (CC0/MIT, engine-operated)      │
│  • UTF-8 font (limitless CP1251) • basic UI-skin and cursor        │
│  • default-sky/material/sound   • neutral (character-tool)│
├──────────────────────────────────────────────────────────────────────┤
│  Frame RPG (`engine-rpg`, 0 dependency `gothic` and `tools`)     │
│  • `World`, `Npc`, `Item`, `MoveAlgo`, `Melee/Bow/Dodge/Parry`       │
│  • `RpgSession` (polymorphic `GameRules` + `ModHost`)        │
│  • `ModGameRules` (pure data+Luau implementation `GameRules`)          │
│  • `Modkit SDK v2.0` (worlds, npcs, mobs, spells, rules, Mod-UI)     │
├──────────────────────────────────────────────────────────────────────┤
│  Platform (`engine-platform`, already 100% gothic)                  │
│  • Vulkan/Metal, chunky 64 m, Jolt, Detour, Audio, GLB/DDS            │
└──────────────────────────────────────────────────────────────────────┘
                     ↕ WebSocket (`ai_bridge`, опционально)
┌──────────────────────────────────────────────────────────────────────┐
│  AI server (`server/`) + loadable `WorldPack` (`ai/*.json`)       │
│  • default: `gamedata/` (Khorinis)                               │
│  • for `--game`: `<game_mod>/ai/{places,characters,lore,laws}.json`  │
└──────────────────────────────────────────────────────────────────────┘
```

### Key architectural principles

1. **Single Runner, Two Rule Modes (`GameRules`):**
   - Gothic mode: `GothicRules` (formerly `GameScript`) reads the Gothic II + base rolls over the regular modes (`kind = "mod"`). Nothing of Gothic's current behavior breaks down.
   - Self-playing mode (`--game <mod_id>`): `ModGameRules` implements `GameRules` directly over the top `ContentRegistry` + `rules.json` + `Luau` without `daedalus/`  `JIVAT_BASE`.
2. **All physics, rendering and hot cycle - in C++; the whole logic of the game is JSON + Luau:**
   - Movement, collisions, shock tracing, parrying, dodging, Detour path search and streaming the world remain in C++ (`platform` + `rpg`), henceforth RPG get out 120 FPS and all the physics/animation.
   - Luau responsible for content, damage/magic/pumping formulas, quests, dialogues, spawns, triggers, world events, UI and HUD.
3. **This UTF-8 font in the `engine-core`:**
   - Self-playing games do not depend on Gothic II (CP1251) bit fonts, eliminating the problem with Unicode glyphs and languages.
4. **Single distribution (GitHub Mod Store):**
   -  `catalog.json` adds an optional `"kind": "mod" | "game"` field (by default `"mod"` is full backwards compatibility). In the launcher, the user will be able to install a whole new RPG in 1 click just like the mod and select the game profile before launching.

---

## 5. Step-by-step roadmap (Phase R0 – R4)

Each phase is self-sufficient, is checked by automatic and does not break the existing one Gothic II.

### Phase R0 —  `engine-rpg` (0 `rpg → gothic` links `rpg → tools`)

**Challenges:**
1. Close 30 inclusions `rpg → gothic`:
   - extract the basic trigger interfaces (`ITrigger`, `WorldTrigger`) and cells in `rpg` (or carry pure triggers without a Daedalus in `rpg`);
   - skip `globaleffects`, `gamemusic`, `inventorymenu` and `savegameheader` via `GameHost` / `GameRules` (similar to that as already done for `CraftingMenu` and `ModPanelMenu`);
   - remove 3 from other definitions of `*_Instance::register_`  `daedalus/classes.cpp`.
2. Close 23 inclusions `rpg → tools`:
   - replace direct `#include` with `navdemos.h`, `bodyarena.h`, `bodytrajectory.h`, `npcdayjournal.h`, `navbench.h` on `IRpgTelemetrySink` lightweight interface in `rpg` (test benchs register their sink at start).
3. Gather `cmake/EngineRpg.cmake` and `engine-rpg-link` verification target (similar to `engine-platform-link`) + transfer `GameSession` to possession `std::unique_ptr<GameRules>`.

**Acceptance R0:**
- `python3 scripts/engine_layers.py`  **0** shows `rpg → gothic`, **0** violations of `rpg → tools`, **0** violations of other people's definitions;
- `engine-rpg-link` is assembled and linked to Mac and Linux without a single `.o`  `gothic`, `import`, `tools`;
- existing contracts and e2e Gothic II are all green.

### Phase R1 —  `engine-core` Package and `--game <mod_id>` Launch Without `GOTHIC_DIR`

**Challenges:**
1. Build a minimum open `assets/engine-core/` (CC0/MIT, < 3 MB weight or release download):
   - open UTF-8 font (e.g. *EB Garamond* / *PT Serif* + rendering glyphs via Tempest/FreeType or pre-assembled SDF/atlas with full Latin+Cyrillic);
   - basic menu frames, cursor, spare texture (instead of `DEFAULT.TGA` from Gothic base), minimal sky and basic UI sounds.
2. Expand `mod.json` with `"kind": "game" | "mod"` field and section `"game": { "entry_world", "start_waypoint", "player_archetype", "rules", "ai_pack" }`.
3. Implement the basic framework `ModGameRules : public GameRules` and entry point `--game <path_or_id>`:
   - initializes `Resources` without Gothic's `loadBase()` (takes the `engine-core` + VFS stack of the game and its mods);
   - raises the start menu (`New Game / Load / Mods / Settings / Quit`) based on `ModPanelMenu` (without the Daedalus `MENU_MAIN`);
   - supports saving v58+ with `game_id` written in the save manifest.

**Acceptance R1:**
- Run `Gothic2Notr --game <пустой_игровой_мод>` in a clean environment under `strace` (without `GOTHIC_DIR` and `JIVAT_BASE`): opens the main menu, loads an empty test world, the player can walk / save / boot and open Mod Hub (`F11`).

### Phase R2 — Modkit SDK v2.0: worlds, NPC, Monsters, Objects, Spells and `rules.json`

**New declarative schemes (`data/`):**
- `data/worlds.json`: reference to the world chanks (`content/worlds/<id>/world.json` + `chunks/*.glb`), navmesh, starting point, sky/light/weather presets, called waypoint/freepoint and volume-triggers (`zones`).
- `data/npcs.json`: human and animal archetypes (`id`, `name`, `model`/`glb` are compatible with `character-tool` MPFB 2, `skeleton`, `attrs`, `protections`, `faction`, `fight_tactic`, `equipment`, `inventory`, `routine`, `loot_table`, `ai_persona`).
- `data/mobs.json`: interactive (`scheme`, `visual`, `locked`, `key_item`, `loot`, `on_use_event`).
- `data/spells.json`: spells/signs (`cost_mana`/`cost_stamina`, `cooldown_ms`, `target_mode`, `projectile_speed`, `damage`, `vfx`, `sfx`, `on_cast_hook`).
- `data/rules.json`: role system parameters (start/maximum attributes, XP/level curve, etc. combat switches - `stamina`, `dodge`, `parry`, `posture`, `backstab`, `charge`, precludes standard HUD or delegates to `ModHudOverlay`).

**New primitives Luau (`SDK v2.0`):**
- Transactions: `tx:spawn_npc`, `tx:despawn_npc`, `tx:spawn_item`, `tx:teleport`, `tx:set_time`, `tx:set_weather`, `tx:set_camera_mode`, `tx:play_sound`.
- Requests: `query.entity_pos`, `query.entities_in_radius`, `query.time_of_day`, `query.world_id`.
- Events: `modkit:world_loaded`, `modkit:zone_enter`, `modkit:zone_exit`, `modkit:npc_death`, `modkit:interact`, `modkit:level_up`.
- Hookie: `combat.formula` (an alternative to the G2 formula with a budget `0.25 мс`), `level.up`.

**The world's assembly tool (`scripts/gothic_mod.py`):**
- Team team `gothic-mod build-world <scene.glb> --out <mod>/content/worlds/<id>`:
  - reads `.glb` from Blender with dummy markers (`WP_*`, `FP_*`, `ZONE_*`, `SPAWN_*`, `MOB_*`, `LIGHT_*`);
  - cuts geometry on 64 m chunky (`writeWorldChunks`), builds a Jolt collision cache and navmesh Detour;
  - generates `world.json` and template `data/worlds.json`.

**Acceptance R2:**
- C++  `gothic-modkit-v2-contract` (headless + live `--world` contracts without Gothic);
-  `gothic-mod build-world` test on synthetic `.glb` + validation in `gothic-mod check`.

### Phase R3 — AI server without reference to Khorinis (`WorldPack`)

**Challenges:**
1. Enter `server/src/gothic_ai/worldpack.py` bootloader `WorldPack` with a single circuit:
   - `places.json` (areas, points, premises, entrances);
   - `characters.json` (NPC cards, character, occupation, relationships, voice);
   - `lore.json` (facts of the world, factions, rumors);
   - `communities.json` (communities, guard guilds, lawyers, deadlines for denunciations and fines - takes the hard code `COMMUNITIES` and `_GUARD_GUILDS` from the `crimes.py`/`crime_law.py`);
   - `story.json` — **optional** (if not, `server/` disables vanilla Daedalus dialogue patches and works purely on the Internet `Chronicle` + `ModFacts` + `ModQuests` + `Director`).
2. Default Profile: Current `server/src/gothic_ai/gamedata/` (100% backwards compatible with the Gothic II).
3. Expand the `hello` protocol greeting (through a [`docs/protocol.md`](../../../docs/protocol.md#reserving-a-number) pre-booking for a separate small PR): the game transmits `game_id` and `ai_pack` (the path to the active game's `ai/` folder and mod overlays), the server automatically downloads this file `WorldPack`.

**Acceptance R3:**
- Python- `server/tests/test_worldpack.py` tests: start a `server/` session on synthetic 3-NPC `WorldPack` without `story.json` without `OU.BIN` (dialogue memory, crime/witness, director's quest, save rollback).

### Phase R4 — Vertical slice My "own mini-RPG gothic" (`ashvale_demo`)

**Rationale:** prove the whole architecture by a live game, not a (diagram OpenMW).

**Composition of the demo game `ashvale_demo` (`kind = "game"`, 100% open assets, 0 files Gothic II):**
- **Location:** small valley/village (100×100 m, assembled via `gothic-mod build-world` from `.glb`): forge, tavern, watchtower, forest edge.
- **Population Population (4 AI-NPC + 2 foe):** blacksmith, innkeeper, guard, hunter with daily routines and live AI dialogues + 2 bandit / wolf in the forest.
- **gameplay:**
  - close-knit battle with endurance, parrying, dodging and loot;
  - 1 anvil craft + 1 witch sign/potion via `spells.json` and `rules.json`;
  - 1 quest with two roundabouts (fight or agreement with the voice with AI-NPC);
  - own minimalist HUD, main menu and integration Mod Hub (`F11`).
- **Distribution:** packaged as a regular `.gmod` and installed via a launcher from GitHub Mod Store (filter **Games/Mods**).

**Acceptance R4:**
- Run `ashvale_demo` on a clean machine / under `strace` without `GOTHIC_DIR` and without `JIVAT_BASE`: 0 file accesses Gothic II;
- autotest with screenshots (main menu, village with a NPCFight, craft, dialogue with AI-NPC, saving/loading v58+);
-  `ashvale_demo.gmod` installation via launcher and launch in 1 click.

---

## 6. Risks and traps

| Risk | Why is it dangerous | How to film |
|---|---|---|
| **Animations and Character Skeletons** | Now skeletons and combat clips are taken from the Gothic base (`HUMANS.MDS`). Without its animation suite, NPC ’s standalone game won’t be able to walk and fight. | Standardize open neutral rigs based on our [`character-tool`](../../../character-tool/README.md) (MPFB 2 + [`own-animations`](../../../.agents/skills/own-animations/SKILL.md)): one basic open animation package (idle/walk/run/1h-attack/parry/dodge/talk/death) in `engine-core` immediately gives animations to all new animations RPG. |
| **Border blurring `rpg` ↔ `gothic`** | New Gothic features could drag `#include` out of `gothic` again `rpg`. | V R0 putting on a hard gate `engine-rpg-link` check-in CI (as already done `engine-platform-link` and `EnginePlatformMap.cmake`). |
| **Too early census of the whole Gothic in fashion** | Trying to rewrite right away 59k line `gothic` in Luau freeze the project for months. | We go the other way: leave `GothicRules` to work as it is, and build `ModGameRules` purely for new games (`ashvale_demo`), then point-to-point transfer the general rules. |
| **The inflating of the frame budget Luau** | If you transfer physics or frame-by-frame AI to Luau, FPS will fall. | In Luau - only event hooks, formulas (`0.25 мс`), spawn, quests and declarative UI. Traffic, collisions, shocks and navigation remain in the C++. |

---

## 7. Decisions taken (2026-11-30, updated 2026-12-01)

1. **Three-layer skeleton architecture and 255 limit of bones (refined by 2026-12-01 after skeleton study):**
   - **Engine (`platform`/`rpg`):** it's not tied tightly to names MPFB 2; engine standard - the **`SkeletonProfile` / `BoneRole`** role layer (based on the VRM 1.0 / Godot `SkeletonProfileHumanoid`: 15 mandatory + optional roles) + native loading **`glTF 2.0 skins + animations`**. This keeps 100% compatible with `BIP01` (Gothic II, P30, Ragdoll), opens the engine for any external `.glb` (Blender, Quaternius, Mixamo, UE, VRM) and covers non-humanoids (beasts, orcs, monsters).
   - **Limit of skeleton palette:** raised from `96` to **`255` bone** (`Resources::MAX_NUM_SKELETAL_NODES = 255`, the natural ceiling of `uint8_t boneId[4]` in `VertexA` unchanged /GPU SSBO vertices and save backward compatibility `ragdollsave`). Ceiling for UE5 Manny (~89 bones + nests/cloaks), SOMA + twist and complex monsters.
   - **Defalt Humanoid `engine-core` and Realistic People:** canonical UE4/MPFB-compatible hierarchy (53 base + 12 twist = 65 bones A-pose, `root` on the ground, straightened spine and even knee). For realistic NPC, clothes and heads remain MPFB 2 + [`character-tool`](../../../character-tool/README.md) (CC0); for the basic set of animations `engine-core` — CC0 Quaternius UAL 2 + Kimodo SOMA → Canonical humanoid.
2. **Facial animation - approach 2: ARKit 52 + Combo Correctives + Wrinkle Maps (adopted 2026-12-01):**
   - The head remains a separate mesh single head (`GltfHeadMesh` + `FaceRig`, **0 bone-limit**Native compatibility with Audio2Face v3.0 and LAM Audio2Expression).
   - On top of the 52 base forms of ARKit, **combinational corrective forms** (`correctives`: `mul`/`min`, `weight`, `threshold`, eliminates linear lip breakage in combinations of `jawOpen + mouthClose/Pucker/Smile`) and **dynamical channels skin-wrinkles** (`wrinkle_zones`: up to 4 channels in `Tempest::Vec4` – forehead, eyebrow, eyes, nasolabies – for mixing wrinkle cards of normals in the shader of the skin).
   - For animals and monsters in standalone games, 2–6 is sufficient for the normal jaw bones/eyes inside their skeleton (within 255 bones).
3. **Single Stor and Launcher:** self-made games (`kind = "game"`) are published in the same GitHub Mod Store with the launch profile switching in the launcher.
4. **Procedure:**  **Phase R0** (R0–R4 and 1–4 R5 steps completed; optionally further - import of reference UE/MPFB-rig and basic animation package in `engine-core`).

---

## 8. Journal of Execution

- **2026-11-30 — Phase R0 ( `engine-rpg` + `engine-rpg-link` + polymorphic library `GameRules`):**
  - A light register of callback test benchs was introduced `Jivat/common/world/simhooks.{h,cpp}` (`SimHooks` for `BodyArena`, `BodyTrajectory`, `BodyReplay`, `NavDemos`, `NpcDayJournal`); all 23 including `rpg → tools` and 1 including `gothic → tools` (`gamescript.cpp`), and 4 dead `#include` in `npc.cpp`.
  - Removed all 30 inclusions `rpg → gothic`: triggers `common/world/triggers/*`, `globaleffects` and `savegameheader` are cleaned and translated into `rpg` (`touchdamage.cpp` translated into `PROT_*`, `triggerlist.cpp`/`triggerscript.cpp` – on `GameRules`, `pfxcontroller.cpp`/`cscamera.cpp`  `GameServices`/`GameHost`); `worldsound.{h,cpp}` translated to `MusicTags` from `rpgvocabulary.h`; `playercontrol.cpp` transferred `GameHost::openInventory`/`ransackInventory`/`closeInventory`.
  - 3 others' `*_Instance::register_` definitions in `common/daedalus/classes.cpp` are deliberately left until the nearest scheduled change in `BaseFormat.cmake` (they are not called from `engine-rpg` and do not interfere with the `engine-rpg-link` link, but their editing changes the base cache and would cause reimport of the base from all players).
  - `GameSession` transferred to polymorphic possession `std::unique_ptr<GameRules> activeRules` (added constructor `GameSession(file, std::unique_ptr<GameRules>)`, `GameRules::tick`, `GameHost::sessionRules`).
  -  [`Jivat/cmake/EngineRpg.cmake`](../../../Jivat/cmake/EngineRpg.cmake) added: `engine-rpg` library (depends only on `engine-platform`, `society-core`, `Luau.VM`, `Luau.Compiler`) and `engine-rpg-link` (`-force_load` / `--whole-archive` + `engine_link_map_check(engine-rpg-link "platform;rpg")`, the mandatory dependence of `Gothic2Notr` and `gothic-body-runner`).
  - Checks `engine_layers.py` — **0** defective `platform`, `rpg` and `gothic`; `engine-rpg-link` — 26 the mixed-romantic objects have been checked  `platform`/`rpg` (assembly and linking checked on macOS Apple ld64 and Linux GCC/GNU ld on Ryzen); `engine-platform-link` — 25 facilities, all `platform`; `Gothic2Notr`, `gothic-body-runner`, `gothic-mod-runner`, all 5 contracts of `gothic-modkit-phase1..5-contract`, 36 Python Layer and e2e `SCENARIO=load_rewind` (4/4 `done`) green.
- **2026-11-30 — Phase R1 executed (standalone-run `--game <path_or_id>` without files Gothic II):**
  - An open system package [`assets/engine-core/`](../../../assets/engine-core/) (224 KiB, `LICENSE.md`: SIL OFL 1.1 for the PT Serif + CC0 1.0 for UI/sky procedural textures;  [`scripts/build_engine_core_assets.py`](../../../scripts/build_engine_core_assets.py)): UTF-8 type atlas `fonts/engine_font.{png,json}` (305 glyphs latin, Cyrillic, symbols) and 16 PNG interface/sky textures.
  -  [`GthFont`](../../../Jivat/common/utils/gthfont.h) and [`Resources`](../../../Jivat/common/resources.cpp) add UTF-8 rendering and downloading JSON Atlas (`engine_font.json`) without changing the `BaseFormat.cmake`, regime `Resources::setStandaloneMode(bool)` (isolating standalone- session `~/.local/share/gothic-ai/content` and `~/.cache/gothic-ai/base`) and register-independent search `content/worlds/<name>` in `Resources::worldContentDir`.
  - Extended `mod.json` (`kind: "game" | "mod"`, `game: { title, entry_world, start_waypoint, player_archetype, rules, ai_pack }` section), loading order (`kind == "game"` is always the first, and the first one is the first one two simultaneous game packages are rejected) `game_id` in `mods/manifest.json` v58, `scripts/gothic_mod.py`, `launcher/core/src/gothic_launcher/mods.py` (`include_games=False` by default) and `.github/workflows/mods-catalog.yml` (`--exclude empty_game`).
  - Implemented pure `rpg` class [`ModGameRules`](../../../Jivat/common/modkit/modgamerules.h) (`: public GameRules`), kinematic motion and the default Jolt capsule for the player without a skeleton standalone branch of loading the world on buckets in [`worldbase.cpp`](../../../Jivat/common/worldbase.cpp),  `--game` / `--engine-core` (`JIVAT_GAME` / `JIVAT_ENGINE_CORE`),  [`StandaloneMenu`](../../../Jivat/common/ui/standalonemenu.h) system menu on `ModPanelMenu` (without `MENU.DAT`) and template [`mods/examples/empty_game/`](../../../mods/examples/empty_game/).
  - Checks:
    - macOS Clang/ld64: `engine-platform-link` (25) `engine-rpg-link` (26 objects) `EngineLayerGuard` (445 `platform` + 303 `rpg`), `ZenKitGuard`, `Gothic2Notr`, `gothic-standalone-game-contract` (UTF-8 font, `mod.json`, `StandaloneMenu`, download `empty_game` + `meadow.zen`, land and walk on the Jolt terrain, save/load v58 s `game_id`), `gothic-modkit-phase1/2/5-contract` — **green-eyed**.
    - Linux GCC 15/GNU ld on Ryzen: `engine-platform-link`, `engine-rpg-link`, `gothic-standalone-game-contract` under `env -i HOME=<empty> strace -f -e trace=file` — **`ALL PASSED`, 402 system-call, `forbidden=0`** (no reference to `Gothic II`, `.vdf`, `MENU.DAT`, `GOTHIC.DAT`, `Gothic.ini`, `SystemPack.ini`, `gothic-ai/base`, or `gothic-ai/content`).
    - Island (`scripts/island.sh` on Ryzen, required for editing `platform`): **`passed: true`, 835  1487 tracks under the `strace`, `forbidden_paths: []`**.
    - Python and regression: `scripts/tests` (44/44 passed), `launcher/core/tests` (15/15 passed), `engine_layers.py` (0 violations in `platform`/`rpg`/`gothic`), `debt.py check --base origin/main` (0 growth), e2e on Mac `SCENARIO=load_rewind` (**4/4 `done`, base cache unchanged**).
- **2026-11-30 — Phase R2 completed (Modkit SDK v2.0 + pipeline of worlds `gothic-mod build-world`):**
  -  5 declarative schemes added  SDK v2.0 data in Data Stage Pass 1 ([`modv2schemas.h`](../../../Jivat/common/modkit/modv2schemas.h), [`modv2data.cpp`](../../../Jivat/common/modkit/modv2data.cpp), [`contentregistry.*`](../../../Jivat/common/modkit/contentregistry.h)): `data/worlds.json` (start points vapoints, trigger zones `box`/`sphere`, starting spawns and objects,) `data/npcs.json` (NPC/monster archetypes with stats, etc. protection, equipment and inventory), `data/mobs.json`, `data/spells.json` and `data/rules.json` (start attributes, level curve, `lp_per_level`, `hp_per_level`, trade and fall ratios) with cross-checking at the stage `freeze()`.
  - Expanded [`ModGameRules`](../../../Jivat/common/modkit/modgamerules.cpp) (resolution `npcs.json`, `spells.json` + `directRuneManaCost`, `rules.json`,  `combat.formula`), [`worldbase.cpp`](../../../Jivat/common/worldbase.cpp) (loading `waypoints` from `world.json` in `WayMatrix`), [`IWorldAdapter`/`TxPlan`](../../../Jivat/common/modkit/modtransaction.h) and [`RealWorldAdapter`/`HeadlessWorldAdapter`](../../../Jivat/common/modkit/worldadapter.cpp).
  -  Luau bindings SDK v2.0 ([`modhost_v2.cpp`](../../../Jivat/common/modkit/modhost_v2.cpp)): `query.{entity_pos,entities_in_radius,time_of_day,world_id,level,rules,spell,npc_archetype}`,  `tx:{spawn_npc,despawn_npc,spawn_item,teleport,set_time,set_weather,set_camera_mode,play_sound}` transactions, `modkit:{world_loaded,zone_enter,zone_exit,npc_death,interact,level_up,tick}`, read-only `<= 0.25 мс` hooks `combat.formula` and `level.up`;  [`sdkschema.h`](../../../Jivat/common/modkit/sdkschema.h) upgraded to `2.0.0`, re-exported [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau) and [`sdk/v1/api-v1.md`](../../../sdk/v1/api-v1.md), `SDK_API_RE` in launcher and `gothic_mod.py` accepts `1.x` and `2.x`.
  - Implemented world collector `gothic-mod build-world` ([`Jivat/tools/mod_worldbuilder.{h,cpp}`](../../../Jivat/tools/mod_worldbuilder.cpp) in `gothic-mod-runner --build-world` + Python portable mode [`scripts/gothic_world_builder.py`](../../../scripts/gothic_world_builder.py) in `scripts/gothic_mod.py build-world`): takes `.glb` from Blender, cuts `gothic-world` v2 (`64 м`), checks for static Jolt collision, bakes `navmesh.bin` via Recast/Detour, extracts markers `START`/`WP_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*` in `world.json` and generates `data/worlds.json`.
  - Checks:
    - macOS Clang/ld64: `engine-platform-link` (25) `engine-rpg-link` (26 objects) `EngineLayerGuard` (445 `platform` + 306 `rpg`), `ZenKitGuard`, `Gothic2Notr`, `gothic-mod-runner`all 7 contracts (`gothic-modkit-phase1..5-contract`, `gothic-standalone-game-contract`, new `gothic-modkit-v2-contract` — 5 circuits, freeze validation headless v2, `buildWorldFromGlb` + Jolt + Recast `navmesh.bin` + live standalone `GameSession`) — **green-eyed**.
    - Linux GCC 15/GNU ld on Ryzen (`scripts/gq quick`): `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, `gothic-mod-runner`, `gothic-modkit-v2-contract` under `env -i HOME=<empty> strace -f -e trace=file` — **`ALL PASSED`, 492 system-call, `forbidden=0`** (0 file accesses Gothic II;  `platform` layer is not affected).
    - Python, tech debt and regression: `launcher/core/tests` (16/16 passed), `scripts/tests` (39/39 passed, including `test_build_world_python_and_v2_data_validation`, `test_engine_layer_guard.py`, `test_engine_link_census.py`), `engine_layers.py` (0 violations in `platform`/`rpg`/`gothic`), `debt.py check --base origin/main` (0 growth), e2e on Mac `SCENARIO=load_rewind` (**4/4 `done`, base cache unchanged**).
- **2026-11-30 (Phase R3 accomplished):**
  - Created `WorldPack` for AI server (`server/src/gothic_ai/worldpack.py`) and made hard the rules of the communities of Khorinis (`city`/`farm`/`monastery`/`oldcamp`/`bl`, guards Guild, Delays of Denunciations, Fines Scale) to declarative [`server/src/gothic_ai/gamedata/communities.json`](../../../server/src/gothic_ai/gamedata/communities.json) with 100% parity Gothic II.
  - Detached from Khorinis and the mandatory `story.json` / `OU.BIN` subsystem `crimes.py`, `crime_law.py`, `crime_react.py`, `npc_crime_law.py`, `console.py`, `persona.py`, `lore.py`, `session.py`, `cli.py` (`--world-pack <dir>`): for self-contained `WorldPack` without `story.json` disables the Daedalus, `freed()` and `Wrath`, and `DialogueManager`, `MemoryStore`, `Chronicle`, `Crimes`, `CrimeLaw`, `CrimeReact`, and `Lore`, `PlaceBook`, `ModDesk` and retracement on save branches are fully operational.
  - The protocol is raised to **v68** (`server/src/gothic_ai/protocol.py`, `Jivat/ai_bridge/aibridge.cpp`, `Jivat/ai_bridge/modbridge.{h,cpp}`, `Jivat/common/modkit/modhost.{h,cpp}`, `docs/protocol.md`): `hello` transmits `game_id`, `ai_pack` and deterministic addon overlays `ai_overlays[]` (`<mod>/ai/`); `GameLink.peek_hello` read-out `hello` pre-assembly `run_session` without loss of `session`/`world_loaded`/`mod_catalog`.
  -  `server/tests/test_worldpack.py` set added: `WorldPack.default()` parity with Khorinis, v68/v67 `Hello`, synthetic 3-NPC `WorldPack` (`ashvale`) without `story.json` and `OU.BIN` + overlays dialogue, memory, `mod_fact`, community law with witness/guardian and fines, rollback on save branches.
  - Acceptance checks: `server/tests/test_worldpack.py` (5/5 passed), affected server tests (`test_crimes`, `test_crime_law`, `test_crime_law_runtime`, `test_crime_react`, `test_npc_crime_law`, `test_lore`, `test_protocol`, `test_modkit`, `test_places`, `test_characters`, `test_persona`, `test_cli`, `test_health`, `test_local_origin`, `test_dialogue`, `test_talk`, `test_tool_schemas` — 1 346 passed, 1 skipped), `scripts/tests/{test_check,test_engine_layers}.py` (61/61 passed), `ruff check` (0 errors), build `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, `gothic-modkit-v2-contract` on macOS Clang and `Gothic2Notr` + `engine-rpg-link` on Linux GCC 15 (Ryzen `gq`), `gothic-modkit-v2-contract` (ALL PASSED), `engine_layers.py` (0 new violations) `debt.py check --base origin/main` (0 growth) live e2e on Mac `SCENARIO=load_rewind` (**4/4 `done`**,  v68 handshake without warning and without regression Gothic II).
- **2026-12-01 — Phase R4 completed (Vertical slice of "Ashevale Valley" `ashvale_demo` + selection of standalone games in the launcher and GitHub catalogue):**
  - Autonomous Action-RPG [`mods/examples/ashvale_demo/`](../../../mods/examples/ashvale_demo/README.md) (`kind: "game"`, `sdk_api: "^2.0"`, 100% open data was created 0 files Gothic II): 10 files SDK v2.0 (`items`, `recipes`, `factions`, `spells`, `rules`, `npcs`, `mobs`, `quests`, `dialogs`, `worlds`),  `scripts/{main,migrations}.luau` (`combat.formula`, `level.up`, `spell.cast` for the sign "Spark of Coal" krafting "the Blade of" Coal on `BSANVIL`, `item.use` for the Elixir, two endings of the "Ashes Track quest" - `combat_victory` via Ward and `peaceful_accord` via Cale with `mod_fact`, minimalistic HUD `ashvale_demo:hud` and Codex `F7` / Mod Hub `F11`) and complete `WorldPack` (`ai/{world,places,characters,lore,communities}.json` on 4 AI-NPC without `story.json` and `OU.BIN`).
  - Written deterministic generator 100×100 m valley [`scripts/build_ashvale_world.py`](../../../scripts/build_ashvale_world.py) (terrane, square and roads, forge Brana, inn "Ash hearth", watchtower, northern forest and camp of scouts, all markers `WP_ASH_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*`;  `.glb` binary does not fall into git  are assembled on the fly in `content/worlds/ASHVALE/` through the `gothic-mod build-world` — 1 416 triangles 4 chank, 4 330 Jolt triangles 16 tiles / 199 polygons `navmesh.bin`).
  - Expanded launcher and GitHub Mod Store:
    - `launcher/core/src/gothic_launcher/{settings,mods,catalog,commands,control,cli}.py`: setting `game.profile` (`JIVAT_GAME`) and the `gothic-launcher up --game <id_or_path>`, `installed_games()` and `resolve_game_profile()`, the `kind: "mod" | "game"` field in `CatalogEntry`, launching offline games without `game.dir` and `JIVAT_BASE` (`--game <dir>`, `JIVAT_ENGINE_CORE`, `--world-pack <ai_dir>`, `--no-original-voices`, pass `preparation()`).
    - `launcher/app/src/components/ModsPanel.svelte` + `core.ts` + `schema.mock.json`:  **All / Games / Fashions** filter and "Game" badge in the GitHub directory, "Autonomous Games" section with switching to 1 click ("Select Game / Return" to "Game section Gothic II").
    - `.github/workflows/mods-catalog.yml`: stage `build_ashvale_world.py --stage-catalog` collects, checks and publishes ready `ashvale_demo-1.0.0.gmod` (`66 КиБ`, `kind: "game"`) in `catalog.json`.
  -  C++ [`Jivat/tests/ashvale_demo_contract.cpp`](../../../Jivat/tests/ashvale_demo_contract.cpp) (`gothic-ashvale-demo-contract`) contract added: checks the real `mods/examples/ashvale_demo/` package, both endings, crafting, sign elixir, Codex, `StandaloneMenu`, live `GameSession` on `ASHVALE.ZEN`, 9 vapoints, 6 NPC,  `navmesh.bin` and v58 save/load with `game_id == "ashvale_demo"`.
  - Acceptance checks:
    - macOS Clang/ld64: `gothic-ashvale-demo-contract` (**ALL PASSED**, including the full procedural 100×100 world `build_ashvale_world.py`), `gothic-standalone-game-contract` (**ALL PASSED**), `gothic-modkit-v2-contract` (**ALL PASSED**), `engine-platform-link`, `engine-rpg-link` (26 objects), `EngineLayerGuard` (445 `platform` + 306 `rpg`), `ZenKitGuard` (554 TU), `Gothic2Notr`.
    - Linux GCC 15 on Ryzen (`scripts/gq quick`): `gothic-ashvale-demo-contract` under `env -i HOME=<empty> strace -f -e trace=file` — **`ALL PASSED`, 759 system-challenge, `forbidden=0`** (0 file accesses Gothic II;  Linux ext4 register sensitivity confirmed for `content/worlds/ASHVALE`).
    - Python, Svelte UI, tech debt and regression: `server/tests/test_worldpack.py` (6/6 passed, including real `mods/examples/ashvale_demo/ai/`), `launcher/core/tests/{test_catalog,test_commands,test_mods,test_settings}.py` (74/74 passed), `scripts/tests/test_gothic_mod.py` (10/10 passed), `svelte-check` (0 errors, 0 warnings) + `vite build`, `ruff check`, `engine_layers.py` (0 of new violations) `debt.py check --base origin/main` (0 growth), `large_files.py check`,  e2e live Mac `SCENARIO=load_rewind` (**4/4 `done`**, 0 errors).
- **2026-12-01 — Phase R5  1 step performed (live window visual run of `ashvale_demo` without Gothic II + Autonomous Running, Metal DoF and Visual Autobench fixes):**
  - Fixed the failures of the offline mode without Daedalus `GameScript`: added a pure `rpg` predicate of `World::hasScript()` and protection in `Jivat/ai_bridge/{aibridge.cpp,aibridge_impl.h,storyruntime.cpp}` (`skipIntro`, `onTick`, `tickDeal`,  standalone NPC resolution via `ModHost` / `aiPersona`) and in `testbench*.cpp` (`symName`/`stateName` via `w.rules().symbolName`, `seed`, `findNpc`/`choose`).
  - Fixed the Metal bug on the dialog DoF from PR #1931 (`Jivat/shader/dof/dof_dilate.frag`): scalar-outlet `out float` in 2-channel buffer `RG16F` drop-head `MTLRenderPipelineState` (`DeviceLostException`) when opening any dialogue on macOS; transferred `out vec2` (`vec2(minNear, 0.0)`).
  - Corrected UTF-8 break in `ModUiRenderer::elideText` (removed byte-continuation to the cycle and left hanging senior byte of Cyrillic `?...`) and expanded the HUD/Code panels in the `mods/examples/ashvale_demo/scripts/main.luau`.
  -  `assets/engine-core/` (10 open UI/fallback PNG: `DEFAULT`, `DLG_CHOICE`, `DLG_AMBIENT`, `INV_BACK`, `INV_SLOT_*`, `CONSOLE`, `FOCUS_HIGHLIGHT`, `LOADING`, `U`;  25 PNG, 241)KIB  `scripts/build_ashvale_world.py` adds 17 procedural medieval textures (pure stdlib `zlib`, without Pillow), 11 low-poly `.glb` character and station models (`content/meshes/meshes.json`), consistent coordinates `_gx(x) = -x` and dynamic point lights (`worldbase.cpp` reads `"lights"` from the `world.json`).
  - Live standalone stations, 3D characters and native dialogues are raised: `spawnStandaloneWorldMobs` in `World::World`,  `ContentRegistry::findMob` priority and synthetic `ZS_POS0` interaction point in `Interactive`, mapping static `.glb` without skeleton (`MdlVisual`, `Npc::bodyVisual`, protection of the null skeleton in `canSeeNpc`/`mapHeadBone`/`displayPosition`), `ModGameRules::{initializeInstanceNpc,openDlgOuput,dialogChoices}`, `GameSession::dialogExec` without VM and `aiPersona` matching in `ModHost::collectDialogChoices`.
  - Added a replicable window visual bench [`scripts/bench/ashvale-visual.bench`](../../../scripts/bench/ashvale-visual.bench) + runner [`scripts/check_ashvale_visual.py`](../../../scripts/check_ashvale_visual.py) (9 unique frames 2560×1440: starting road, valley view, forge Branagh mira inn, Warda Tower, Codex `F7`, Mod Hub `F11`, Ash "Blade craft" on the anvil `BSANVIL`, native dialogue with Ward and DoF-boke) and extended contract `Jivat/tests/ashvale_demo_contract.cpp`.
  - Acceptance checks:
    - macOS Clang + Apple Metal: `python3 scripts/check_ashvale_visual.py` (full cycle with fresh staging: **9/9  `ALL PASSED` personnel, deterministic SHA-256**, visual inspection of all frames,) `gothic-standalone-game-contract` (**ALL PASSED**), `gothic-modkit-v2-contract` (**ALL PASSED**), `gothic-ashvale-demo-contract` (**ALL PASSED**), `engine-platform-link` (25 objects) `engine-rpg-link` (26 objects), `EngineLayerGuard`, `ZenKitGuard`, live e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/gq quick`): complete assembly of `Gothic2Notr` + `engine-platform-link` + `engine-rpg-link` + `gothic-ashvale-demo-contract`, run `gothic-ashvale-demo-contract` under the `env -i HOME=<empty> strace -f -e trace=file` (**`ALL PASSED`, 738 system-challenge, `forbidden=0`**).
    - Python and guards: `launcher/core/tests/{test_catalog,test_mods}.py` (17/17), `scripts/tests/{test_body_live_bench_contract,test_check,test_debt,test_engine_layer_guard,test_engine_layers,test_gothic_mod}.py` (175/175), `engine_layers.py check` (0 of new violations) `debt.py check` (0 growth), `large_files.py check` (0 violations).
- **2026-12-01 — Phase R5  2 step is completed (limit 255 of bones + `FaceRig` `correctives`/`wrinkle_zones` + fixation of 3-layered skeleton architecture and 2 approach in the face):**
  - Raise the `Resources::MAX_NUM_SKELETAL_NODES` skeleton limit from `96` to **`255`** ([`resources.h`](../../../Jivat/common/resources.h), [`materials_common.glsl`](../../../Jivat/shader/materials/materials_common.glsl)): the natural ceiling is involved `uint8_t boneId[4]` in `VertexA` without changing the format of vertices, SSBO `instanceMem` and back compatibility of saves `ragdollsave`.
  -  [`FaceProfile`/`FaceRig`](../../../Jivat/common/graphics/mesh/facerig.h) implements the first part of the 2 approach for facial expressions optional `correctives` (combo forms `mul`/`min` with `weight` and `threshold`, post-base addition/lamp ARKit layers) and optional `wrinkle_zones` partition (up to 4 normalized wrinkle intensity channels in `Tempest::Vec4`, available via `FaceRig::wrinkleWeights()` and `FaceRig::Probe::wrinkles` with zero at rest).
  - Architectural solutions are recorded in the 7, [`reports/engine/2026-11-modern-skeleton/README.md`](../2026-11-modern-skeleton/README.md) and [`docs/own-content-characters.md`](../../../docs/own-content-characters.md).
  - Extended [`facerig_test.cpp`](../../../Jivat/tests/facerig_test.cpp) (`correctiveAndWrinkleCases`) and [`render_rig_test.cpp`](../../../Jivat/tests/render_rig_test.cpp) (Building and `solve` complete 255 bone rig + failure on 256 bones).
  - Acceptance checks:
    - macOS Clang + Apple Metal: `gothic-facerig-test` (**1 762 checks passed**), `gothic-render-rig-test` (**35 233 assertions passed**), `gothic-ragdoll-save-contract` (**passed**), `engine-platform-link`, `engine-rpg-link`, `Gothic2Notr`, `scripts/check_ashvale_visual.py` (**9/9 `ALL PASSED`**), lively e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/gq quick` + `scripts/island.sh`): `scripts/island.sh` (**`passed: true`, 835  1 488 tracks under the `strace`, `forbidden_paths: []`**), `engine-platform-link` (25), `engine-rpg-link` (26), `gothic-facerig-test` (**1 762 passed**), `gothic-render-rig-test` (**35 220 passed**), `gothic-ragdoll-save-contract` (**passed**).
    -  `debt.py check` (0 growth), `large_files.py check` (0 violations) `engine_layers.py check` (0 of new violations).
- **2026-12-01 — Phase R5 step 3 performed (bone roles layer `BoneRole`/`SkeletonProfile` + native bootloader `glTF 2.0 skins + animations` + animated characters `ashvale_demo`):**
  - Introduced bone abstraction layer `BoneRole` / `SkeletonProfile` ([`skeletonprofile.{h,cpp}`](../../../Jivat/common/graphics/mesh/skeletonprofile.h), layer `platform`): autodetect 46 roles (body, limbs, four-legged front paws tail, jaw, eyes, `ZS_*`) sockets with priority `BIP01` → UE/MPFB `game_engine` → Mixamo → VRM 1.0 / Godot → quadrupeds + `applyOverrides`. Connected to [`Skeleton`](../../../Jivat/common/graphics/mesh/skeleton.cpp) (`findRole`, `BIP01_HEAD`), [`FootIk`](../../../Jivat/common/graphics/mesh/footik.cpp), [`Gaze`](../../../Jivat/common/graphics/mesh/gaze.cpp), [`Lean`](../../../Jivat/common/graphics/mesh/lean.cpp), [`HitZones`](../../../Jivat/common/graphics/mesh/hitzones.cpp) and [`MdlVisual`](../../../Jivat/common/graphics/mdlvisual.cpp) with 100% parity Gothic II `BIP01`.
  - Native downloader of skinning and animations `glTF 2.0` ([`gltfskin.{h,cpp}`](../../../Jivat/common/graphics/mesh/gltfskin.h), `platform`, over the built-in `cgltf` without editing `BaseFormat.cmake`): parsing `skins` (up to 255 nodes topological sorting, preservation of nested sockets like `ZS_RIGHTHAND`, `JOINTS_0`/`WEIGHTS_0` with deduplication and normalization, `inverseBindMatrices`),  `D·L·D⁻¹` pairing (mirror X + translation m → cm with `det = +1`),  `animations` (`LINEAR`/`STEP`/`CUBICSPLINE` at 30 fps), in `asset::ModelAnimation` (`asset::Quat(qw, -qx, qy, qz)` under the `mkMatrix`), caralias `AnimationSolver` (`Idle`/`Walk`/`Run`/`Attack` ↔ `S_RUN`/`S_WALKL`/`S_RUNL`/`T_1HATTACK` + `S_FIST*`/`S_1H*`) and in-memory constructor [`Animation`](../../../Jivat/common/graphics/mesh/animation.cpp).
  - Limitations on standalone skeletons in [`Resources`](../../../Jivat/common/resources.cpp) / [`resources_base.cpp`](../../../Jivat/common/resources_base.cpp) (`implLoadMeshMain` for `.GLB`, `isSkinnedGltfVisual`, standalone `MSB`/`MDS` resolution at `isStandaloneMode()`), [`ModGameRules::initializeInstanceNpc`](../../../Jivat/common/modkit/modgamerules.cpp) (for skinning `.glb`  `setVisual` + `setVisualBody` + `setAnim(Idle)`) and [`npc_visual.cpp`](../../../Jivat/common/world/objects/npc_visual.cpp) (`.GLB` in `bodyVisual()` and kinematic foulback for in-place glTF- clipless root motion).
  -  [`scripts/build_ashvale_world.py`](../../../scripts/build_ashvale_world.py) Updated: All 6 humanoids of Ashweil (`ASH_HERO`, `ASH_BRAN`, `ASH_MIRA`, `ASH_VARD`, `ASH_KALE`, `ASH_RAIDER`) are exported with a standard 24 bone UE/MPFB skeleton (`root`.`ball_l/r` + `ZS_RIGHTHAND`) and built-in animations (`S_RUN`, `S_WALKL`, `S_RUNL`, `T_1HATTACK`), and `ASH_WOLF` - with a 20-bone quadruped skeleton and clips (`S_RUN`, `S_RUNL`).
  -  [`Jivat/tests/gltf_skin_test.cpp`](../../../Jivat/tests/gltf_skin_test.cpp) (`gothic-gltf-skin-test` / `check-gltf-skin`) and [`ashvale_demo_contract.cpp`](../../../Jivat/tests/ashvale_demo_contract.cpp) Extended with Checks live skeletons and animations of the hero (24 bone) and wolf (20 bones).
  - Acceptance checks:
    - macOS Clang + Apple Metal: `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-ashvale-demo-contract --staged-dir` (**ALL PASSED**), `gothic-facerig-test` (**1 762 passed**), `gothic-render-rig-test` (**35 233 passed**), `gothic-standalone-game-contract`, `gothic-modkit-v2-contract`, `gothic-ragdoll-save-contract`, `engine-platform-link` (25), `engine-rpg-link` (26), `scripts/check_ashvale_visual.py` (**9/9 2560×1440 `ALL PASSED`**, visually verified skinning characters and wolf, 0 errors in `game.log`), live e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/island.sh` + `scripts/gq quick`): `scripts/island.sh` (**`passed: true`, 835  1 488 tracks under the `strace`, `forbidden_paths: []`**), `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-facerig-test` (**1 762 passed**), `gothic-render-rig-test` (**35 220 passed**), `gothic-ashvale-demo-contract --staged-dir` bottom `env -i HOME=<empty> strace` (**`ALL PASSED`, `strace_paths=507 forbidden=0`**).
    - Python  `scripts/check.py run` (40/40 passed), `engine_layers.py check` (0 new violations) `large_files.py check` (0) Violations, `debt.py check` (0 Growth).
- **2026-12-01 — Phase R5 step 4 performed (dynamic maps of skin wrinkles in skin shader over `FaceRig::wrinkleWeights()` and Separable Skin SSS):**
  - The study, formulas and acceptance contract are recorded in [`reports/render-features/2026-12-01-skin-wrinkles/README.md`](../../render-features/2026-12-01-skin-wrinkles/README.md).
  - A pure `platform` module [`Jivat/common/graphics/skinwrinkle.h`](../../../Jivat/common/graphics/skinwrinkle.h): strict parser of `"wrinkle": {mask, normal, orm?, strength?, cavity?}` section in `materials.json` (`resources_textures.cpp` + streaming of mepes in `implTextureDemand` + `Material::Wrinkle`),  `JIVAT_WRINKLE_MAPS=0` (`SkinWrinkle::setEnabled`) and 4 wrinkle zone packaging over 4×7 bit to the lower 28 bit of the instance (`(bits & 0xF0000000u) == 0u`, without collision with the `BoughJointTag`/`CanopyVertexNormal`).
  -  [`DrawBuckets`](../../../Jivat/common/graphics/drawbuckets.cpp) added the `BK_WRINKLE = 0x20000000` flag (reuses `fringeMaps`/`fringeTex` and fields `fringeScale`/`fringeTop0`/`fringeTop1` on leather buckets without `sizeof(BucketGpu) == 144` growth and new descriptors); exemplary weights are transmitted via [`VisualObjects::Item::setWrinkles`](../../../Jivat/common/graphics/visualobjects.cpp) → [`MeshObjects::Mesh::setWrinkles`](../../../Jivat/common/graphics/meshobjects.cpp) ← [`MdlVisual::updateFace`](../../../Jivat/common/graphics/mdlvisual.cpp) (for `T_OBJ` in `InstanceDesc::animPtr`for `T_SKINING` in `InstanceDesc::deformPtr`).
  - In [`shader/materials/skin_wrinkle.glsl`](../../../Jivat/shader/materials/skin_wrinkle.glsl), [`main.vert`](../../../Jivat/shader/materials/main.vert) (`wrinkleOut`, location 6) and [`main.frag`](../../../Jivat/shader/materials/main.frag) (`wrinkleIn`) implemented mixing of tangents the standard wrinkles by RNM (Barré-Brisebois & Hill 2012) over base pores to `specularAaScreen` and microshading of folds ( `wrinkle.orm` or normal steepness), fully compatible with `skin_brdf.glsl` and 2-pass `sss_blur.frag` (0 extra samples with a neutral face).
  - Added CPU-tests `skinWrinkleShaderMathCases` in [`facerig_test.cpp`](../../../Jivat/tests/facerig_test.cpp) lively GPU-contract [`skin_wrinkle_test.cpp`](../../../Jivat/tests/skin_wrinkle_test.cpp) (`gothic-skin-wrinkle-test` / `check-skin-wrinkle`).
  - Acceptance checks:
    - macOS Clang + Apple M1 Pro Metal (`meshlets=0`): `engine-platform-link` (25), `engine-rpg-link` (26), `gothic-facerig-test` (**1 793 passed**), `gothic-taa-test` (**12 761 passed**), `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-platform-draw-test` (22), `gothic-skin-wrinkle-test` (**50/50 passed**, `Δluma = 115,5–117,0` in the active zone, `≤ 0,11` in the inactive, `≤ 0,04` when switched off, visual gluing checked), `scripts/check_ashvale_visual.py` (**9/9 2560×1440 `ALL PASSED`**), e2e `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 + RTX 3080 Vulkan (`meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`): `scripts/island.sh` (**`passed: true`, 835  1 488 tracks under the `strace`, `forbidden_paths: []`**), `engine-platform-link`, `engine-rpg-link`, `gothic-facerig-test`, `gothic-taa-test`, `gothic-platform-draw-test` (22), `gothic-skin-wrinkle-test` (**50/50 passed**, `Δluma = 111,2–122,3` in the active zone, `≤ 0,10` in the inactive zone, `diff = 0` in the `JIVAT_WRINKLE_MAPS=0`).
    - Python  `scripts/check.py run` (30/30 passed), `engine_layers.py check` (0 new violations) `large_files.py check` (0) Violations, `debt.py check` (0 Growth).
- **2026-12-01 — Phase R5  5 step is completed (cross-skeletal retargeting of shared glTF animations over `BoneRole` + basic CC0 package `assets/engine-core/animations/humanoid_base.json`):**
  - The study, mathematics and acceptance criteria are recorded in [`reports/engine/2026-12-01-shared-gltf-animations/README.md`](../2026-12-01-shared-gltf-animations/README.md).
  - A pure `platform` module [`Jivat/common/graphics/mesh/animretarget.{h,cpp}`](../../../Jivat/common/graphics/mesh/animretarget.h): loaders of the general libraries `.json` (v1 format) and animation-only `.glb` (without a patch/skin) cross-skeletal retargeting `BoneRole` (world delta rotations, alignment TA-pose with inheritance of the hands/stop scaling `Root`/`Pelvis` by pelvic height without stretching the limbs root stroke splitting from rootless Mixamo `Hips` to `root`, lower bone insulation for the 2 layer) and switch `JIVAT_ANIM_RETARGET=0`.
  -  [`SkeletonProfile`](../../../Jivat/common/graphics/mesh/skeletonprofile.h) adds a predicate `isHumanoid()` that separates humanoids from quadrupeds;  [`gltfskin.{h,cpp}`](../../../Jivat/common/graphics/mesh/gltfskin.h) is added to `synthesizedIdleOnly`, `buildGltfSkinnedProtoMesh` and total aliases (`1H`/`2H`/`FIST` strokes parrying, evading staggering, death, jump/fall with) direct permission for the base clip;  [`Resources`](../../../Jivat/common/resources_base.cpp) adds `animLibCache` cache, `"animations"` field to `meshes.json` (path, track array or `false`) and autoload `animations/humanoid_base.{glb,json}`.
  - In [`scripts/build_engine_core_assets.py`](../../../scripts/build_engine_core_assets.py), an open [`assets/engine-core/animations/humanoid_base.json`](../../../assets/engine-core/animations/humanoid_base.json) (27.7 KIB packet is generated CC0 1.0, 24-bone canonical UE/MPFB skeleton 19 Action-RPG clips with `opt_frame`/`hit_end`/`combo_window` combat windows and speech layer gestures 2);  6 humanoids `ashvale_demo` in [`scripts/build_ashvale_world.py`](../../../scripts/build_ashvale_world.py) are all inherited from `engine-core` without duplicate clips in `.glb` ( `ash_wolf.glb` wolf keeps its own clips).
  - Acceptance checks:
    - macOS Clang + Apple Metal: `engine-platform-link` (25), `engine-rpg-link` (26), `EngineLayerGuard` (457 `platform` + 306 `rpg`), `ZenKitGuard` (559 TU), `gothic-gltf-skin-test` (**ALL PASSED**: identity `< 1e-4`, Mixamo 0.8× with its axes rotated and 2 vertebrae T↔A alignment layer 2, animation-only `.glb`, `humanoid_base.json`, `JIVAT_ANIM_RETARGET=0`), `gothic-ashvale-demo-contract --staged-dir` (**ALL PASSED**: 19 clips of the hero, isolation of the wolf), `scripts/check_ashvale_visual.py` (**9/9 2560×1440 `ALL PASSED`**), e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/island.sh` + `scripts/gq quick`): `scripts/island.sh` (**`passed: true`, 835  1 488 tracks under the `strace`, `forbidden_paths: []`**), `engine-platform-link` (25), `engine-rpg-link` (26), `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-ashvale-demo-contract --staged-dir` bottom `env -i HOME=<empty> strace` (**`ALL PASSED`, `strace_paths=615 forbidden=0`**).
    - Python  `scripts/check.py run` (40/40 passed), `engine_layers.py check` (0 new violations) `debt.py check` (0 growth), `large_files.py check` (0 violations).
