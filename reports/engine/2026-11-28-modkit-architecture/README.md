# Architectural research and modkit project GothicAI

> **Codebase section:** `main` (`518fef195`, 2026-11-28, after PR #1786 `native-v3-cutover`, PR #1789 `native-v3-contracts`, PR #1853–#1866).<br>
> **User decisions (2026-11-28):**
> - To prepare a research and plan in a repository before implementation.
> - Start with **Phase 0**: connect Luau to CMake and measure the cost of the boundary `interrupt` and `lua_State` memory via `gothic-mod-bench` on Mac and Ryzen.
> - For UI crafting in v0.1, immediately do **single-minimum native `CraftingMenu`** with a list of recipes and ingredients (without overloading `DialogMenu::isMobsiDialog()`).

---

## 0. Main conclusion

For GothicAI, optimal **biphase fashion architecture Factorio / Alan Wake 2 (Northlight)**:

1. **Data Stage (declarative):**  JSON Manifestoes and Content Definitions (`items`, `recipes`, `stations`, `loot`, `trades`, `dialogs`, `quests`, visuals over `JIVAT_CONTENT`) with `mod_id:name` namespaces, dependency graph and explicit patches.
2. **Runtime Stage (imperative):** **upstream Luau** (built-in C++17, interpreter mode at start) with ** `lua_State` isolated for each mode** (model Factorio, not the total VM as in Roblox), • hard budgets CPU (`lua_Callbacks::interrupt`) and memory (`lua_Alloc`), **transactional Command API** (`world.transaction` + idempotency keys) and **a clearly versioned state without serialization of corutine**.
3. **The border with the AI server:** all deterministic game logic of mods is executed by **inside the C++ engine (`ModHost` in layer `rpg`)** and works on 100% at `GOTHIC_AI=0`; in Pythonserver `gothic-ai` only declarative metadata descriptions of objects/quests for (the purpose of projecting are projected LLM) and structured facts (`mod_catalog` / `mod_fact`).

### 4 the critical facts of `main` that define architecture

| Fact in code (`518fef195`) | Modquit consequence |
|---|---|
| **1. Daedalus VM already cut out** (PR #1786, PR #1789; [`Jivat/CMakeLists.txt`](../../../Jivat/CMakeLists.txt)) | `GOTHIC_NATIVE_V3=1` included in `Gothic2Notr` and `gothic-body-runner`, `common/daedalus` — `EXCLUDE_FROM_ALL`, `BaseStore` rejects older `.DAT` modes. The modkit is built purely on top of the v3 catalog and `GameRules`. |
| **2. Strict separation of layers `platform` → `rpg` → `gothic` → `bridge`** ([`scripts/engine_layers.py`](../../../scripts/engine_layers.py), [`Jivat/common/game/gamerules.h`](../../../Jivat/common/game/gamerules.h)) | `ModHost` it must live in a `rpg` layer (or sublayer dependent only on `platform` + `rpg`) to work for Khorinis, a standalone "Island" (`island/`) and a windowless system `gothic-mod-runner`. |
| **3. Two state circuits: the C++ engine and Python `gothic-ai`** ([`Jivat/ai_bridge/aibridge.cpp`](../../../Jivat/ai_bridge/aibridge.cpp), [`server/src/gothic_ai/story.py`](../../../server/src/gothic_ai/story.py)) | The AI server maintains branching SQLite memory (`memory.sqlite3`: chronicles, beliefs, crimes, director) associated with the save via the ZIP section `ai/memory`. You need a hard matrix of the sole owner of each domain. |
| **4. 10k- `society-core` simulation isolated in pure C++** ([`Jivat/common/society/README.md`](../../../Jivat/common/society/README.md)) | You can't call Luau on every 10 000 tick NPC. Mods influence long-distance simulations through declarative rules and rare domain events. |

---

## 1. Map of current subsystems (existing opportunities and gaps)

> This section only describes **current-state** on the slice `518fef195`.

| Subsystem | Files in code | What's already being expanded by data | Modquit gaps |
|---|---|---|---|
| **Visual assets** | `JIVAT_CONTENT`, [`docs/own-content.md`](../../../docs/own-content.md), [`docs/content-delivery.md`](../../../docs/content-delivery.md) | Replacement of textures, GLB meshes, heads, VOB layers on top of the base (`materials.json`, `meshes.json`, `characters.json`, `vobs.d/*.json`) | Flat catalogue; no stack of mods, priorities, namespace and registration of new archetypes |
| **Definitions of subjects and basic effects** | [`itemdefinitions.h`](../../../Jivat/common/itemdefinitions.h), [`itemdefinitionruntime.h`](../../../Jivat/common/game/itemdefinitionruntime.h), [`gamescript_items.cpp`](../../../Jivat/common/game/gamescript_items.cpp), [`gamescript_itemroutines.cpp`](../../../Jivat/common/game/gamescript_itemroutines.cpp) | `items.json` + table `restoreEffects`, `fullRestoreEffects`, `permanentAttributeEffects`, `armorSetEffects`, `fightSkillEffects`, `equipmentStatEffects`, `documents` | It is linked to a single v3 database and SHA `stockProgram`; specialty `applyQuestEquipmentEffect`; unknown `callback` throws `std::runtime_error` ([`gamescript.cpp`](../../../Jivat/common/game/gamescript.cpp)) |
| **Copy of the item and inventory** | [`itemrecord.h`](../../../Jivat/common/world/records/itemrecord.h), [`item.h`](../../../Jivat/common/world/objects/item.h), [`item.cpp`](../../../Jivat/common/world/objects/item.cpp), [`inventory.cpp`](../../../Jivat/common/game/inventory.cpp) | — | **No copy properties** (quality, wear, temperature). `Inventory::addItem` always pile up `findByClass(cls)`. All operations (`delItem`, `transfer`, `use`, `equip`, `buyItem`, `sellItem`) and `InventoryMenu` address items by `size_t cls`, not by instance |
| **Kraft and MOBSI** | [`interactive.h`](../../../Jivat/common/world/objects/interactive.h), [`interactive.cpp`](../../../Jivat/common/world/objects/interactive.cpp), [`dialogmenu.cpp`](../../../Jivat/common/ui/dialogmenu.cpp) | `Interactive::invokeStateFunc` → `useInteractive` → `StoryGraph` + `DialogMenu::isMobsiDialog()` | There is no registry of recipes, craft transactions and specialized UI stations (`CraftingMenu`) |
| **Trade and trophies** | [`npc_inventory.cpp`](../../../Jivat/common/world/objects/npc_inventory.cpp), [`inventorymenu.cpp`](../../../Jivat/common/ui/inventorymenu.cpp), [`tradeinventorydata.h`](../../../Jivat/common/game/definitions/tradeinventorydata.h) | Dumping tables (`tradeinventorydata`, `deathtrophydefinitions`) | `buyItem`/`sellItem` use fixed `tradeValMult` without price/ban hooks and without atomic rollback |
| **Scene and dialogue** | [`nativeexec.h`](../../../Jivat/ai_bridge/storygraph/nativeexec.h), [`gamescript_storyhost.cpp`](../../../Jivat/common/game/gamescript_storyhost.cpp), [`storyruntime.cpp`](../../../Jivat/ai_bridge/storyruntime.cpp), [`storyeffects.cpp`](../../../Jivat/ai_bridge/storyeffects.cpp) | `NativeInterpreter` performs 11 047 stock programs and AI director patches |  `StoryEffect` (17 species), `directorCapacity = 1024` limit, flat `NativeValue` without structures/tables/modules |
| **Conservation (v57)** | [`savearchive.h`](../../../Jivat/common/savearchive.h), [`gamesession.cpp`](../../../Jivat/common/game/gamesession.cpp), [`scriptvars.h`](../../../Jivat/common/game/definitions/scriptvars.h) | ZIP (miniz) named-section + `saveExtFn` | `WorldObjects::npcId/itmId/mobsiId` ([`worldobjects.cpp`](../../../Jivat/common/world/worldobjects.cpp)) — linear vector-indicator; no `mods/` sections and `registry_map` |
| ** NPC reactions, crimes, combat** | [`gamescript_rules.cpp`](../../../Jivat/common/game/gamescript_rules.cpp) (172 KB), [`damagecalculator.cpp`](../../../Jivat/common/game/damagecalculator.cpp), server `crimes*.py` | — | Secured in C++ and Python server |

---

## 2. Choice of environment

| Criterion | **Upstream Luau** *(chosen)* | **Rust → Wasm → Wasmtime** | **AssemblyScript → Wasmtime** | **SLua (Second Life)** |
|---|---|---|---|---|
| **Build CMake (macOS/Linux/Win)** | Pure C++17 (`Luau.VM`, `Luau.Compiler`, `Luau.Ast`), ~1–2.5 MB release, 0 new toulchain | Pulls Rust/Cargo in CMake, `libwasmtime.a` ~15–30 MB release (100–250 MB debug), OS-specific system libs | How to Wasmtime + Node/npm in a modder | A third-party fork with its own diff (`Ares`/Eris) |
| **The Human and Coding Agent Cycle** |  `.luau` text in Git, without build step `--!strict` + `luau-analyze` + `luau-lsp` by `.d.luau`, reload <50 ms | `cargo build` edited, binary `.wasm`, borrow checker | "False TS": no full /npm circuits/dynamics, constant agent errors | Like Luau, but fork binding |
| **Border API** | Direct C stack, native `vector` and `buffer`, no linear-memory string marshalling | ~30–50 no basic transition + line/structure marshalling via linear memory (C++ WIT is still raw) | Manual ABI + GC inside linear memory Wasm | How Luau |
| **Isolation and budgets** | `luaL_sandbox`, banning raw bytecode, `lua_Callbacks::interrupt` on back-edges, limit RAM through `lua_Alloc` | Linear memory + deterministic memory `Fuel` | Like Wasmtime, but pauses in the interior GC | How to Luau + bypass a heap |
| **Conservation and updates** | Explicit Versioned State + Migration (Model Factorio) | Same thing | Same thing | Corutin serialization fragile when updating fashion code |
| **Hot computing** | Interpreter (~5–15× slower C++); optional Luau CodeGen (x64/ARM64) | Close to C++ (Cranelift JIT) | Quick on scalars, slower on allocations | How Luau + JIT |

### Fixed Renttime Solutions
- **One rentime for v1:** upstream **Luau** (interpreter-mode v0.1; without `W^X` executable code generation, with the optional `Luau.CodeGen` benchmark in Phase 0 as a reference point for the Phase 4).
- **Insulation: 1 `lua_State` = 1 mod** (Factorio)model: separate `lua_Alloc` (hard RAM ceiling on mod), separate GC, clean single mod upload/reboot, intermode communication only through typed events and interfaces `ModHost`.
- **Without serialization, corutine (SLua is not taken):** mods only store explicit serializable data (`state`) and declarative C++ timers; version updates go through explicit functions `migrations`.

---

## 3.  ModHost and Mod SDK (architecture proposal)

### 3.1. Layers and possession of the fortune

- **Location layer:** `ModHost`, `ContentRegistry`, `EntityId/ItemUid`, `Transactional Command Bus` and `Gameplay Event Bus` layered **`rpg`** (not dependent on `gothic` and `bridge`).
- **The sole owners of the fortune:**
  - `ContentRegistry` (C++ Data Stage) — archetypes of items, recipes, stations, loot, traders (read-only in the Runtime Stage).
  - Engine + `ModHost` - world, `EntityId`, `ItemUid`, `ItemInstanceProps`, `ModState`, timers idempotency keys (save in ZIP saves v58).
  - `GameScript` / `StoryRuntime` — stock state Gothic II (`C_INFO`, `ScriptVars`, `QuestLog`) before gradual transfer to the `base_gothic`.
  - Python `gothic-ai` (`memory.sqlite3`) — LLM-dialogues, beliefs, rumors, trust, chronicle, AI-director; receives from `mod_catalog` and `mod_fact` modes via `AiBridge`.
  - `common/society/` — long-range 10k- simulation (only declarative data in the Data Stage and rare events).

### 3.2. Life cycle, booting order and reboot

1. **Discovery & Topo-Sort:** `base_gothic` → `dependencies` → `load_after` → lexicographical order `mod_id`.  `sdk_api` and `conflicts` validation before loading the world.
2. **Data Stage (2 passageway):**
   -  1 (`definitions`) Pass: Each mode adds objects only to its own namespace (`<mod_id>:<name>`).
   -  2 (`patches`) Pass: declarative JSON patches of foreign/base objects (`merge`, `replace`, `add_ingredient`, `remove_loot`). Conflicts of one field are clearly logged; beats the last in order of loading.
   - Freezing `ContentRegistry` and appointment of compact session `uint32_t` ID.
   - Visual substitutions (`materials.json`, `meshes.json`, `vobs.d/*.json`) are mounted on top of `JIVAT_CONTENT` with [content](../../../docs/content-delivery.md) (rules no original files).
3. **Runtime Stage:** per-mod `lua_State`, compilation only from `.luau` source, call `on_init` / `migrate` + `on_load` / `on_mod_config_changed` / `on_ready`.
4. **Safe reboot:**
   - `mod reload` (Runtime-only,  `<50 мс`)goal: pause outside active transaction → close of modal UI rebootable Mode (`CraftingMenu`/`DialogMenu`) without breaking C++ animations and `AiQueue` → remove Subscriptions → Save `state` in C++ → Re-create `lua_State` → `on_load(state)` →  persistent timers recovery (stored in C++ by the handler name + JSON payload). In case of compilation error – rollback to the previous `lua_State` or isolation of the mode in the `faulted`.
   - `mod reload --full` (Data + Runtime): quick snapshot saves in memory → reassembly `ContentRegistry` → session recovery.

### 3.3. Data contracts, atomicity and UI

- **Copies of objects (`ItemInstanceProps`):** optional `std::unique_ptr<ItemInstanceProps>` on `Item` (`quality`, `durability`, `max_durability`, `temperature` + namespaced `custom`). Vanilla items have `nullptr` (0 overhead). `Inventory` they only combine the stacks when they match `(archetype_id, unique == false, stack_key)`. All inventory and `InventoryMenu` operations are transferred to `ItemUid`.
- **Atomism and idempotence:**
  - Declarative recipes are executed in C++ indivisibly: station, tool, ingredients and read-only `can_craft` → atomic decommissioning/creation with `compute_props` → only after commit event `crafting.completed`.
  - The mandatory mutations go through `world.transaction(fn)`: collecting typed `TxPlan` → atomic commit in C++ only after successfully completing `fn` without errors and exceeding the CPU budget.
  - Reissue protection: `tx:once(key)` checks and records the key atomically in the same transaction; keys are stored in `mods/idempotency.json`.
  - Trading: read-only chain `trade.quote` ( `≤0.25 мс` budget, no mutations) → atomic exchange of `ItemUid` and gold in C++ → event `trade.completed`.
- **Failure isolation:** every call `lua_pcall`; if the CPU/RAM budget is exceeded or missed, the `TxPlan`, structured error (`mod_id`, `event`, `file:line`, `stack`, `budget_us`) is written, the rest of the modes continue to work; circuit breaker pauses the systematically falling handler.
- **Native UI in v0.1:**
  - **Separate minimum native `CraftingMenu`** (2026-11-28)user decision: opens at crafting (stations e.g. `BSANVIL`, `BSFIRE`, alchemistry table), shows a list of available recipes from `ContentRegistry`, the required/available ingredients, result preview and `can_craft` status, cause the atomic crafting transaction.
  - Dynamic strings of the toultip in `InventoryMenu::drawInfo` from `ItemInstanceProps` + read-only `on_item_tooltip`.
  - Native toasts/notifications (`ui.notify`, `ui.toast`), diary entries (`journal.*`), dialog options (`DialogGraph`).

### 3.4. Conservation v58

 ZIP Archive (`SaveArchive::Current = 58`) is added to the:
- `mods/manifest.json` — active modes (`id`, `version`, `state_schema`) + `registry_map` (`string_id ↔ save_numeric_id`, save protection from changing the order of loading).
- `mods/<mod_id>/state.json` — explicit serialized fashion state (no function/corutine/userdata).
- `mods/timers.json` and `mods/idempotency.json`.
- **Mode update:** chain of `migrations[v -> v+1]` migraines to `on_load`; when the migraine is dropped, the save is not overwritten.
- **Removal of fashion:** warning and Confirmation → Transfer of Old `state` to `mods/_orphaned/`, Timer Reset, Mild Cleanup of Missing Archetypes without Download Drop.

---

## 4. Toolkit for human and coding agent

- **Single scheme SDK (`sdk/schema/v1/`):**  `scripts/modsdk/gen_sdk.py` generator builds from one C++ binding circuit `.d.luau` types for `luau-analyze` / `luau-lsp`, JSON Schemas Data and Markdown Data Directory API.
- **CLI `gothic-mod`:**
  - `init` — mode template (`--!strict`, `.luaurc`, `mod.json`, test script).
  - `check` — validation of schemes, references namespaceright and `luau-analyze --defs gothic_sdk.d.luau` (<0.5 s).
  - `test` — windowless `gothic-mod-runner` on a synthetic mini-world (without GPU and without Gothic II installation) or on the v3 base of Khorinis; writes `mod_trace.jsonl` (events, transactions, errors, time in μx, peak RAM).
  - `inspect-save` — dump `mods/` from `.sav`.
  - `pack` — deterministic `.gmod` (ZIP + SHA-256) with original database files rejected.

---

## 5. Phased implementation plan and criteria for acceptance of the prototype

| Phase | Contents | Completion criterion |
|---|---|---|
| **Phase 0: Spike and measurements** |  upstream Luau (`Jivat/lib/luau/`) + CMake + `gothic-mod-bench`  Mac and Ryzen (cost of calls `interrupt`, `lua_State`, hot reload, interpreter vs CodeGen) | Confirmed numbers and budgets in the 6 section below; clean-run `engine_layers.py` |
| **Phase 1: The core foundation** | `EntityId` + `O(1)` lookup; `ItemUid` + `ItemInstanceProps` + `stack_key` in `Inventory`/`InventoryMenu`; `ContentRegistry` (Data Stage + patches + `registry_map`); save v58 | C++ contracts: two blades with different properties do not merge, survive v58 save/load and change of order of modes |
| **Phase 2: ModHost + SDK v1 + `CraftingMenu` + end-to-end prototype** | `ModHost` (per-mod `lua_State`, sandbox, budgets, `world.transaction`, `tx:once`, timers, hot reload),  SDK, `gothic-mod` CLI, `gothic-mod-runner`, native `CraftingMenu`, hooks `use`/`trade.quote`/`loot` | **End-to-end prototype** (`ember_smithing` + `guild_renown` + `faulty_listener`) implemented and verified by the agent **0 editing C++** |
| **Phase 3: Story, quests, reputation, AI bridge** |  SDK Quest/dialog over `DialogGraph`/`QuestLog`, reputation/routines projection of `mod_catalog`/`mod_fact` in Python `gothic-ai`, start of drain transfer to `base_gothic` | Agent is putting together a quest campaign; AI-NPC knows about the forged object and quest fashion; works `GOTHIC_AI=0` |
| **Phase 4: Fight, damage, spells, extended UI** | Synchronous hook contracts (`damage.calculate`, `spell.cast`) with a `≤0.25 мс` budget, `Luau.CodeGen` inclusion evaluation by measurements, declarative panels UI | No regression of P95 frame time on the battle test bench |

### Criteria for acceptance of end-to-end prototype (Phase 2)
1. Public SDK (`api-v1.md`, `gothic_sdk.d.luau`, `gothic-mod`) creates and validates `ember_smithing` Mod without changes C++.
2. Full cycle in `gothic-mod-runner` and `Gothic2Notr`: new subject (`ember_blade` with `quality/temperature`) → recipe on the forge (`BSANVIL` via `CraftingMenu`) → atomic write-off ingredients `tx:once` XP Application / sale with `trade.quote` →  v58 saving and download → `state_schema` v1→v2 via `migrations.luau`.
3. Interaction of two modes: `guild_renown` listens to `ember_smithing:blade_forged` and adds a discount to the game `trade.quote`.
4. Failure tolerance: the third mod falls by exception and gets stuck in the same event - `ModHost` breaks it on the CPU budget, rolls back its transaction and does not interfere with the work of the first two mods and crafting.
5. `mod reload` updates the formula in `scripts/main.luau` without restarting the world and losing it `ModState`.

### Limitations of the first issue (v0.1)
- No designer of arbitrary GUI-window (only `CraftingMenu`, toast, toast, diary, dialogues).
- No synchronized battle/uron/spell hooks and frame-by-frame colbacks 10k NPC.
- Hot reset of new archetypes/meshes requires `mod reload --full`.
- No I/O, FFI, multiplayer, and serialization of corutine.

---

## 6.  Phase 0 (confirmation of Mac budgets Ryzen)

Stand [`Jivat/tests/mod_bench.cpp`](../../../Jivat/tests/mod_bench.cpp) (target CMake `gothic-mod-bench`assembling `RelWithDebInfo`,  upstream **Luau 0.748** `3d91c9d5c280c95bfc4be63aac46012cf861d394` in [`Jivat/lib/luau/`](../../../Jivat/lib/luau/) – `Common`, `Ast`, `Bytecode`, `Compiler`, `VM`, total `2,6 МБ` source).

- **Mac:** Apple M1 Pro, macOS, AppleClang 21.0 (`QOS_CLASS_USER_INTERACTIVE`), binary `1,3 МБ` (`918 КБ` stripped).
- **Ryzen:** AMD Ryzen 9 3950X, Ubuntu Linux 7.0, GCC 15.2 (via `scripts/gq run --class quiet`), binary `12 МБ` (`1,1 МБ` stripped).

| Metric | Purpose (hypothesis) | Apple M1 Pro (Mac) | Ryzen 9 3950X (Linux) | Conclusion |
|---|---:|---:|---:|---|
| **Binary size (stripped, VM+Compiler+Ast)** | <3 MB | **918 KB** | **1,1 MB** | V 15–25lighter Wasmtime; 0 new-tulchain |
| ** 1 memory isolated `lua_State` (`lua_Alloc`)** | <500 quib | **443,0 quib** live / **458,9 quib** peak | **443,0 quib** live / **458,9 quib** peak | It's a coincidence;  **1 `lua_State` = 1 fashion** model confirmed |
| **RSS- 50 / 100 delta isolated mods** | <25 MB on 50 mods | **22,42 MB** / **44,36 MB** | **9,81 MB** / **19,89 MB** | Multiple stock on both OSs |
| **Tight limit RAM (`512 КиБ` vs `memory_bomb`)** | `LUA_ERRMEM`, neighbor | **caught=yes, sibling=yes** | **caught=yes, sibling=yes** | /OOM leak of one mod is completely isolated |
| **Border C++↔Luausimple query (`ping + host_get_attr`)** | <100 snuff | **45,9–49,7 snuff** | **60,9–64,6 snuff** | V 1,5–2× faster than the target threshold |
| **Border C++↔Luau: `trade.quote` (table in/out)** | <500 snuff | **299,6–323,1 snuff** | **344,8–352,3 snuff** | Stowed with stock |
| **Border C++↔Luau:craft `TxPlan` (4 host-ops + commit)** | <1000 snuff | **192,2–205,9 snuff** | **257,4–258,2 snuff** | ~0,25 MT on a full 4 step-by-step transaction |
| **Overhead `interrupt` on a dense cycle (5M iterations):** | <5% | | | |
| — *inline polling (`cb.interrupt` always, stride=64)* | — | **+36,9…+48,0%** | **+28,5…+29,2%** | **Trap:**  `LUAU_UNLIKELY` slow-path is used in all back-edge |
| — * watchdog (`cb.interrupt == nullptr` on the hot track)* | <5% | **+0,22%** *(warm-up +9,2%)* | **+0,19…+0,53%** | **Working pattern:** near-zero overhead |
| **Cut-off `while true do end` (250 μs/ 2000 µs):** | +100 µs | | | |
| — *inline polling (stride=64)* | — | med **278 µs** / **2037 µs** | med **253 µs** / **2003 µs** | precision <35 MC on both OSes |
| — *watchdog (`cv.wait_until`)* | — | med **1170–1200 µs** / **7,1–9,0 ms** | med **308–320 µs** / **2061–2075 µs** | On Linux accuracy `+60…+75 мкс`; on macOS background flow timer coalescing (needed `QOS_CLASS_USER_INTERACTIVE` / `dispatch_source` in `ModHost`) |
| **Hot reload (1 mod/ 10 mods × ~500 LOC Luau)** | <50 ms on 10 mods | **0,97–1,01 ms** / **9,83–9,94 ms** | **0,95–0,97 ms** / **9,22–9,23 ms** (P95 9,7–9,9 ms) | V 5× faster than the target 50 ms |
| **Combat Formula `swordDamage + meleeMultiplier` (interpreter)** | <50 µs/hit | **437 snuff** (**0,437 µs/hit**) | **428–439 snuff** (**0,43 µs/hit**) | **V 100× faster than the threshold**, identical checksum `10140000`; **`Luau.CodeGen` (JIT) not even necessary Phase 4** |

### Architectural findings of Phase 0 (confirmed by measurements)

1. ** `1 lua_State = 1 мод` isolation finally accepted:** `443 КиБ` mod and clean OOM interception without affecting neighboring mods.
2. **Controlling CPU external watchdognot permanent `cb.interrupt`:** fixture `cb.interrupt` grant `+26…48%` slowing down cycles (hitting in the `LUAU_UNLIKELY(!!interrupt)` in `VM_INTERRUPT()`). External watchdog keeps `cb.interrupt == nullptr` in full-time (`~0,2–0,5%` overhead) and only puts `watchdogAbortHandler` out after the deadline.  `ModHost` on macOS, the watchdog stream should get `QOS_CLASS_USER_INTERACTIVE` (or `mach_wait_until` / `DISPATCH_TIMER_STRICT`), avoiding timer coalescing core macOS.
3. ** Luau is sufficient for the entire road plan (including the Phase 4):** the complete melee formula with speed/angular multipliers and object properties is considered to be `0,44 мкс` (`50` strikes per frame = `0,022 мс`). `Luau.CodeGen` no vendor, save money `1,7 МБ` source and avoid `W^X`/JIT-complications.
4. **Engine layers intact:** `scripts/engine_layers.py check --base origin/main` — `0` new Incorporation Violations and `0` New Alien Definitions.

---

## 7.  Phase 1 (kernel foundation and save format v58)

All five core support blocks in the `rpg` (`common/modkit/*` in are implemented [`scripts/engine_layers.py`](../../../scripts/engine_layers.py)):

1. ** 64-bit stable identifiers and O(1) indexes:**
   - [`Jivat/common/modkit/entityid.h`](../../../Jivat/common/modkit/entityid.h) / [`entityid.cpp`](../../../Jivat/common/modkit/entityid.cpp): `EntityId`, `ItemUid`, `IdGenerator` (the monotone session generator, `SaveMagic="MID1"`, is stored in the `game/modkit-ids`).
   - `Npc`, `Interactive`  `Item` carries `EntityId`; `WorldObjects` and `World` support `O(1)`-search `findNpcByEntityId` / `findInteractiveByEntityId` / `findItemByEntityId` in all ways of addition, withdrawal, transfer and loading, with persistence in `worlds/<w>/entity-ids` (`"EID1"`).
   - Access from `World` ( `rpg` layer) to `GameSession` ( `gothic` layer) is conducted via `GameHost` (`sessionModIds`, `sessionContentRegistry`) without interfering with layer boundaries.
2. **Properties of instances of objects and stack separation:**
   - [`Jivat/common/modkit/itemprops.h`](../../../Jivat/common/modkit/itemprops.h) / [`itemprops.cpp`](../../../Jivat/common/modkit/itemprops.cpp): optional `ItemInstanceProps` (`quality`, `durability`, `maxDurability`, `temperature`, `unique`, sorted `custom` scalar dictionary) canonical FNV-1a `stackKey` with normalization of `-0.0`, `canStack`, `tooltipRows()` and binary serialization in `SaveArchive`. Vanilla items have `unique_ptr<ItemInstanceProps>` remaining `nullptr` (zero overhead in the RAM).
   - `Inventory`, `Npc`  `InventoryMenu` is translated into `*ByUid` operations (`findByUid`, `transferByUid`, `useByUid`, `unequipByUid`, `delItemByUid`, `dropItemByUid`, `sellItemByUid`, `buyItemByUid`, `moveItemByUid`, `addItemByUid`) with preservation and cloning of properties in full/partial transfer and release into the world; fixed return of the live pointer to `Inventory::addItem`, deletion by pointer to `Inventory::delItem` and summation of `Inventory::itemCount` across all archetype stacks; `InventoryMenu::drawInfo` show line `tooltipRows()`.
3. **Two-pass `ContentRegistry`:**
   - [`Jivat/common/modkit/contentregistry.h`](../../../Jivat/common/modkit/contentregistry.h) / [`contentregistry.cpp`](../../../Jivat/common/modkit/contentregistry.cpp):  namespace validation, deterministic topological sorting of `resolveLoadOrder` (`base_gothic` → `dependencies` → `loadAfter` lexicographic tie-break, check for conflicts and cycles,) Pass 1 (`data/*.json` with `ModItemIdBase = 0x10000000`), Pass 2 (`patches/*.json` with provenance conflict warnings), `freeze()` with cross-check recipes `recipesForStation` (case-insensitive), `mods/manifest.json` and `buildSaveRemap` for saves resistance to changing the order of modes and removing mods.
4. ** v58 Saving with Backward Reading Compatibility v57:**
   - `SaveArchive::Current = 58`, `SaveArchive::MinVersion = 57`; `SaveGameHeader::isCompatible()` and launcher (`launcher/core/src/gothic_launcher/commands.py`) accept `57..58` and reject `≤56` / `≥59`.
   - `GameSession::save` writes `game/modkit-ids` and `mods/manifest.json`; `Item` writes `itemUid` and Optional `ItemInstanceProps`;  v57 saves are used to skip new records, and `EntityId`/`ItemUid` is issued monotonously.
5. **Audits and contracts:**
   - `gothic-modkit-phase1-contract` (Mac AppleClang 21 + Ryzen Linux GCC 15.2): all 5 autonomous groups (`IdGenerator`, `ItemInstanceProps`, `ContentRegistry load order & validation`, `Data Stage & Save Remap`, `SaveGameHeader v57/v58`) — **PASS**.
   - `gothic-modkit-phase1-contract --world`  Ryzen (`NEWWORLD.ZEN`, v3 `fab0e9d2b263` base): two blades with different properties do not merge, identical ones merge partial `transferByUid` clones properties with new `ItemUid`, `O(1)`-indexes `EntityId` all `ItemUid`/`ItemInstanceProps` full-time v58 save/reload — **PASS**.
   - `gothic-native-story-contract` (bennett branch + v56 + v58 reload failure) and `--npc-inventory` on Ryzen — **PASS**.
   - `engine_layers.py check --base origin/main` (0 new violations), `engine_link_census.py --check-native-v3` (purely), `launcher/core` pytest (131 passed, 7 Windows-only skipped).

### Log Phase 1

- #1871: when lighting a torch after the effect, we check the original owner in the world and look for the torch in his inventory UID. Normal use still consumes one copy. Savings and other ways of using items do not change.

---

## 8. Results of Phase 2 (Luau `ModHost`, `CraftingMenu`, SDK v1 and vertical 3 mod slice)

All five criteria for v0.1 acceptance have been implemented without a single edit of C++ by mod authors:

1. **Isolated Luau (`common/modkit/` in the `rpg`, linkage `Luau.VM` + `Luau.Compiler` only `Jivat`not in `engine-platform`):**
   - [`modhost.h`](../../../Jivat/common/modkit/modhost.h) / [`modhost.cpp`](../../../Jivat/common/modkit/modhost.cpp): one isolated `lua_State` per mode (`luaL_sandbox` + `luaL_sandboxthread`, removed `require`/`loadstring`/I/O/OS), `boundedAlloc` (limit 8 MIB on fashion)  `Watchdog` (`QOS_CLASS_USER_INTERACTIVE` on macOS, `cb.interrupt == nullptr` on hot track cut off endless cycles on the CPU budget 2)ms  `timers.after` timers, event bus with depth limitation and failure isolation, `trade.quote`, `item.use`, `recipe.can_craft`, `recipe.compute_props`, hot `reloadScripts()` reboot with `ModState` and `once` keys saved.
   - [`modtransaction.h`](../../../Jivat/common/modkit/modtransaction.h) / [`modtransaction.cpp`](../../../Jivat/common/modkit/modtransaction.cpp): two-phase atomic `TxPlan` (`world.transaction(fn)`): `consume_item`, `give_item`, `set_item_props`, `modify_gold`, `add_xp`, `modify_attr`, `set_state`, `once`, `emit_event`, `toast`. When a timeout or error is made, the plan is completely discarded.
   - [`modstate.h`](../../../Jivat/common/modkit/modstate.h) / [`modstate.cpp`](../../../Jivat/common/modkit/modstate.cpp): persistent `mods/state/<mod>.json` + `mods/once.json` mode state in v58 saves and automatic `scripts/migrations.luau` (`migrate(from, to, state)`) start with increased `state_schema`.
   - [`worldadapter.h`](../../../Jivat/common/modkit/worldadapter.h) / [`worldadapter.cpp`](../../../Jivat/common/modkit/worldadapter.cpp): `RealWorldAdapter`  `World` and `HeadlessWorldAdapter` live runs and tests.
2. **Integration into the engine, native `CraftingMenu` and console Marvin:**
   - Mod download via `--mods <dir>` / `JIVAT_MODS` to `GameSession::initMods()` (registration of `gothic:<symbol>` basic items in `ContentRegistry`, download and `load()` from `savedItemRemap` before loading the world).
   - Support for Mod Items (`runtimeId >= 0x10000000`) in `GameScript` (`createItem`, `loadItem`, `findSymbolIndex`, `storyItemName`, `createItemForQuery`),  `trade.quote` (`Npc::sellItemByUid`/`buyItemByUid` and `InventoryMenu::drawInfo`), `item.use` (`Inventory::useItem`) and opening of crafting on MOBSI stations (`Interactive::invokeStateFunc` → `GameHost::openCraftingMenu`).
   - Separate native [`Jivat/common/ui/craftingmenu.*`](../../../Jivat/common/ui/craftingmenu.h) widget in `MainWindow` (user choice): station recipe list, `have/need` ingredients with quality/temperature thresholds, `canCraftRecipe` status and feedback.
   - Commands Marvin: `mod list`, `mod reload`, `mod disable <id>`, `mod enable <id>`, `mod craft <recipe_id>`.
3. **Public SDK v1 and tools:**
   -  [`sdkschema.h`](../../../Jivat/common/modkit/sdkschema.h) Unified Source of Truth → Export via `gothic-mod-runner --export-sdk sdk/v1` to [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau) and [`sdk/v1/api-v1.md`](../../../sdk/v1/api-v1.md) (parity checked in contract).
   - Headless-utility [`Jivat/tools/mod_runner.cpp`](../../../Jivat/tools/mod_runner.cpp) (`--export-sdk`, `--validate`, `--run-vertical-slice`) and CLI [`scripts/gothic_mod.py`](../../../scripts/gothic_mod.py) (`new`, `validate`, `test`, `sdk-export`, `pack`) with tests [`scripts/tests/test_gothic_mod.py`](../../../scripts/tests/test_gothic_mod.py).
4. **Vertical slice of 3 mods ([`mods/examples/`](../../../mods/examples/)):**
   - `ember_smithing` (`state_schema: 2`, items + prescription for `BSANVIL` + Pass 2 patch price `420→500`, `recipe.compute_props`, `tx:once` +250 XP, `ember_smithing:blade_forged`, `item.use` cooling, migration `v1→v2`).
   - `guild_renown` (listens to `ember_smithing:blade_forged`, accumulates reputation in `ModState`, applies discounts in `trade.quote`).
   - `faulty_listener` (in the same event, changes gold in a transaction and goes to `while true do end` → watchdog cuts it off on a CPU budget, rolls back the transaction, isolates the failure).
5. ** Mac (AppleClang 21) tests and Ryzen (Linux GCC 15.2 + LTO):**
   - `gothic-mod-runner --validate mods/examples` (3 fashion `379–524 КиБ` RAM on isolated `lua_State`) and `--run-vertical-slice mods/examples` — **PASS** on Mac and Ryzen.
   - `gothic-modkit-phase2-contract` (SDK v1 parity, vertical 3 mod cut, `v1→v2`, hot reload with the formula being replaced while retaining `ModState`/`once`,  OOM + timers isolation) – **PASS** on Mac and Ryzen.
   - `gothic-modkit-phase2-contract --world` in live `NEWWORLD.ZEN` (v3 `fab0e9d2b263` base on Ryzen): 3 fashion from `--mods`, crafting on real anvil `BSANVIL`, properties of `quality=0.75`/`temperature=720`, `item.use` `720→670`, `guild_renown` discount in `Npc::buyItemByUid` (`500→400` gold)  `faulty_listener` rollback full v58 save/reload — **PASS** (`gothic-modkit-phase1-contract --world` also **PASS**).
   - `engine_layers.py` (0 new violations,) `engine_link_census.py --check-native-v3` (purely Mac and Linux), `scripts/debt.py check --base origin/main` (purely Q), `python3 scripts/check.py run` (40 passed).

---

## 9.  Phase 3 results (quests, native mod dialogues in `GOTHIC_AI=0`, reputation, routines and projection of v66 in the AI server)

Modkit story layer and two-way projection on AI server (protocol **v66**):

1. **Declarative quests, dialogues, `base_gothic` factions and persistence in v58 (`common/modkit/` in layer `rpg`):**
   - [`modnarrative.h`](../../../Jivat/common/modkit/modnarrative.h) — type `QuestDef`, `QuestRuntimeState`, `DialogDef`, `DialogLineDef`, `FactionDef`, `ModFact`, `ModDialogChoice`.
   - [`contentregistry.h`](../../../Jivat/common/modkit/contentregistry.h) / [`contentregistry.cpp`](../../../Jivat/common/modkit/contentregistry.cpp): start of flow transfer to `base_gothic` (`registerStockBase()` — 8 of base `gothic:*`),  `quests`, `dialogs`, `factions` in Data Stage Pass 1 and `requires_quest` validation in `freeze()`.
   - [`modstate.h`](../../../Jivat/common/modkit/modstate.h) / [`modstate.cpp`](../../../Jivat/common/modkit/modstate.cpp): persistent storage of `mods/quests.json`, `mods/reputation.json`, `mods/facts.json` in v58 (saves backward compatibility in the absence of records is saved).
   - [`modtransaction.h`](../../../Jivat/common/modkit/modtransaction.h) / [`modtransaction.cpp`](../../../Jivat/common/modkit/modtransaction.cpp), [`modhost.h`](../../../Jivat/common/modkit/modhost.h) / [`modhost.cpp`](../../../Jivat/common/modkit/modhost.cpp), [`sdkschema.h`](../../../Jivat/common/modkit/sdkschema.h): transactional `tx:quest_start`, `tx:quest_entry`, `tx:quest_status`, `tx:modify_reputation`, `tx:set_routine`, `tx:emit_fact`; request `query.quest_status`, `query.reputation`, `query.has_fact`, `query.npc_by_symbol`, `query.npc_symbol`;  `dialog.can_show` hook and event `modkit:dialog_chosen`. SDK v1 re-exported to [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau) and [`sdk/v1/api-v1.md`](../../../sdk/v1/api-v1.md).
2. **Native work without an AI server (`GOTHIC_AI=0`):**
   - [`gamescript.cpp`](../../../Jivat/common/game/gamescript.cpp): `GameScript::dialogChoices`  `GameScript::exec` connects Mod Dialogues (`external="modkit:<id>"`) directly through the `ModHost`; `GameScript::syncModQuest` synchronizes quests of mods with native `QuestLog` (`MENU_LOG`). `GameHost`/`GothicHost` stain `syncModQuest`, `setModNpcRoutine`, `emitModFact`, `emitModCatalogChanged` without breaking the boundaries of the layers.
3. **Projection in the AI bridge and Python server (protocol v66):**
   - [`Jivat/ai_bridge/modbridge.*`](../../../Jivat/ai_bridge/modbridge.h) and [`aibridge.cpp`](../../../Jivat/ai_bridge/aibridge.cpp):-messages `mod_catalog` (at `world_loaded`- The connection `mod reload`, change of quest/reputation) and `mod_fact` (at `tx:emit_fact`); [`npccontroller.cpp`](../../../Jivat/ai_bridge/npccontroller.cpp) adds `player.mod_items` and `canonical_id`/`uid`/`props`/`ai_tags` fields to the `snapshot`.
   - [`server/src/gothic_ai/modkit.py`](../../../server/src/gothic_ai/modkit.py): `ModDesk` (`TurnExtension`,  `--no-mods` switch in `cli.py`, connection in `session.py`) with branching of facts/quests/reputation by saves (`Session`/`Saved`), fact filtering by `scope` (`global`/`faction`/`npc`), `situation(npc)` block and responses `recall(npc, query)`.
4. ** `forge_trial` (0 Quest Campaign C++):**
   - [`mods/examples/forge_trial/`](../../../mods/examples/forge_trial/mod.json):  `forge_trial:trial_of_embers` quest at Garad (`VLK_412_HARAD`), two native dialogues with a `dialog.can_show` hook, reaction to `ember_smithing:blade_forged`,  XP/Gold/Reputation `gothic:blacksmiths` + `gothic:citizens` Awards and Structured Facts for AI-NPC.
5. **Checks:**
   - Mac (`AppleClang 21`, `-Wall -Wconversion -Werror`)  Ryzen (`Linux GCC 15.2 + LTO`, `Ryzen: protocol 66 (engine = server)`): build `Gothic2Notr`, `AiBridge`, `gothic-mod-runner`, `gothic-modkit-phase1/2/3-contract`, `engine-layer-guard`, `engine-platform-link`, `engine_layers.py` (0 new violations), `engine_link_census.py` (pure), `debt.py check` (pure).
   - `gothic-mod-runner --validate mods/examples` (4 fashion, `379–588 КиБ` RAM/mode) and `--run-vertical-slice` — **PASS**.
   - Live `NEWWORLD.ZEN` (`gothic-modkit-phase2-contract --world` and `GOTHIC_AI=0 gothic-modkit-phase3-contract --world`): Native mod dialogues on Garada synchronization `QuestLog`craft `BSANVIL`valid `ModBridge` v66 JSONfull v58 save/reload — **PASS**.
   - Python-server: `ruff check` (All checks passed), `test_modkit.py` + `test_protocol.py` (106 passed on Mac  Ryzen), `test_cli.py` + `test_dialogue.py` (404 passed, 1 skipped), `scripts/tests` (40 passed).
   - E2E (`SCENARIO=m0 JIVAT_MODS=mods/examples scripts/e2e.sh` on Mac): `7 steps, 0 failed`alive `AiBridge` v66 delivered `mod_catalog: 4 mod(s), 2 item(s), 1 recipe(s), 1 quest(s), 0 fact(s)` in `ModDesk`.

---

## 10. Results of Phase 4 (synchronous battle hooks / spells `≤0,25 мс`, loot, toults, declarative UI panels and battle test bench)

Combat, magical, loot and extended UI modkit layer without regression of the frame on the battle test bench was implemented:

1. **Synchronous read-only hooks (`≤0,25 мс`) and fast path zero overhead (`common/modkit/` in layer `rpg`):**
   - [`modcombat.h`](../../../Jivat/common/modkit/modcombat.h), [`modhost_internal.h`](../../../Jivat/common/modkit/modhost_internal.h), [`modhost_phase4.cpp`](../../../Jivat/common/modkit/modhost_phase4.cpp): cached bit flags `fastFlags` (`hasDamageHook`, `hasSpellCastHook`, `hasLootRollHook`, `hasTooltipHook`, `hasCombatHitListener`, `hasSpellCastListener`) provide 1 bit verification cost in absence of subscribers.
   - Hard `ReadOnlyGuard` forbidding `world.transaction` and `state.set` inside synchronous hooks (`damage.calculate`, `spell.cast`, `loot.roll`, `item.tooltip`), and `WatchdogGuard` use a strict budget `syncHookBudgetUs = 250` (`0,25 мс`).
   -  [`npc_damage.cpp`](../../../Jivat/common/world/objects/npc_damage.cpp) is connected to `damage.calculate` and post-event `modkit:combat_hit`;  [`npc_ranged.cpp`](../../../Jivat/common/world/objects/npc_ranged.cpp) — `spell.cast` (Damage Scaling and Cancelation) and `modkit:spell_cast`;  [`npc.cpp`](../../../Jivat/common/world/objects/npc.cpp) (`Npc::onNoHealth`) — `loot.roll` with spawned objects `ItemInstanceProps`;  [`inventorymenu.cpp`](../../../Jivat/common/ui/inventorymenu.cpp) - dynamic strings `item.tooltip`.
   -  `query.item_id(entity, uid)`, `query.active_weapon(entity)`, `tx:show_panel(spec)` and `tx:close_panel()`; re-exported SDK v1 ([`gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau), [`api-v1.md`](../../../sdk/v1/api-v1.md)).
2. **Declarative Native UI Panels (`Jivat/common/ui/modpanelmenu.*` in layer `gothic`):**
   - [`modpanelmenu.h`](../../../Jivat/common/ui/modpanelmenu.h) / [`modpanelmenu.cpp`](../../../Jivat/common/ui/modpanelmenu.cpp), connected to `MainWindow` and `GameHost`/`Gothic` (`onShowModPanel`/`onCloseModPanel`, `DLG_CHOICE.TGA`, strings with tones `normal`/`accent`/`muted`/`good`/`warn`, interactive `modkit:panel_action` buttons, closing at `mod reload`, console command Marvin `mod panel <id>`).
3. **Fifth example is the `ember_combat` (0 edit C++):**
   - [`mods/examples/ember_combat/`](../../../mods/examples/ember_combat/mod.json): `damage.calculate` adds fire damage to the hot `Ember Blade`, `modkit:combat_hit` cools the blade (`-20°`) and wears out the strength (`-1`), `spell.cast` enhances blacksmith reputation spells/with `Ember Blade` (and cancels test `spell_id=999`), `loot.roll` adds trophy steel (`quality=0.85`), `item.tooltip` shows live damage bonus, and `ember_combat:smith_codex` panel displays telemetry and allows you to hot the blade with a button.
4. **Tests and measurements on the battle test bench (Mac and Ryzen):**
   - `gothic-mod-runner --validate mods/examples` (5 modes, `381–588 КиБ` RAM/mode,) and `--run-vertical-slice` — **PASS**.
   - `gothic-modkit-phase4-contract` (Mac, autonomously and `--world` in live `NEWWORLD.ZEN` at `GOTHIC_AI=0`): `damage.calculate`, `modkit:combat_hit`, `spell.cast` (Scale + Cancellation), `loot.roll`, `item.tooltip`, `ModPanelMenu` signals banishment mutation read-only huke, cut-off perpetual `330–358 мкс` and **synchronous hook `0,93–1,03 мкс/вызов`** (iv **~250× budget `250 мкс`**which finally confirms the rejection of `Luau.CodeGen`) — **PASS**. Regression `phase1`, `phase2 --world`, `phase3 --world` — **ALL PASS**.
   - **Battle test bench Ryzen (`melee-physics.bench`, `JIVAT_MELEE_BENCH=fixture`, `WORLD=NEWWORLD.ZEN`, 10 pairs of fighters, offscreen RTX 3080, `appcadence.csv`):**

| Variant | Staffing (`complete`) | FPS | P50, ms | P95, ms | P99, ms | Mean, ms |
|---|---:|---:|---:|---:|---:|---:|
| Control (0 modes) | 4908 (`true`) | 163,60 | 5,677 | **10,985** | 12,905 | 6,112 |
| 5 modular (`mods/examples` + `ember_combat`) | 4876 (`true`) | 162,56 | 5,771 | **10,520** | 12,241 | 6,152 |

   No P95 regression (`-0,465 мс`, mean `+0,040 мс` within run noise).
   - `engine_layers.py` (0 new violations,) `engine_link_census.py --check-native-v3` (clean), `scripts/debt.py check --base origin/main` (clean), `python3 scripts/check.py run` (34 passed).
5. **Corrections based on live visual run-in (Mac):**
   - Fixed non-existent `ember_smithing:ember_blade` (`ItMw_030_1h_Sword_01.3DS` → `ItMw_045_1h_Sword_Smith_02.3DS` mesh, which made the blade invisible in the inventory and hand); the default standard values for the mod weapon/armor in `ContentRegistry` (`range=90/110`, `material=MAT_METAL`) and `Damage`/`Value` strings in `freeze()` (after Pass 2 patches `base_value`).
   - `ember_smithing` `item.use`: clicking on the hot `Ember Blade` in `InventoryMenu` now flashes (`720→670°`) and returns `false` to put the sword on immediately; `ember_coal` returns `true`, using coal to heat the active blade to `720°`.
   - `GameScript::findItemInstance` now it is looking for and mod items (`mod:item`), including Marvin `insert`/`give` and test benchs.
   - `ModPanelMenu`: auto-select the first available button when opening/updating, support for hovering and clicking with the mouse (`mouseMoveEvent`/`mouseDownEvent`), darkened substrate `DLG_CHOICE.TGA`.

---

## 11.  Phase 5A (visual assets stack `mods/<id>/content/`, `JIVAT_MODS_DISABLED` and QQ CLI `gothic-mod`)

1. **Visual Asset Stack over `JIVAT_CONTENT` ( `platform` layer without depending on the size of the `rpg`):**
   - [`Jivat/common/modkit/modcontent.*`](../../../Jivat/common/modkit/modcontent.h):  `JIVAT_MODS_DISABLED` parsing, single `activeModsRoot`, `discoverMods` and `resolveModContentDirs` (topological order `<mod>/content/`, late modes overlap early and early modes `JIVAT_CONTENT`).
   - [`Jivat/common/resources.h`](../../../Jivat/common/resources.h), [`resources_base.cpp`](../../../Jivat/common/resources_base.cpp), [`resources_textures.cpp`](../../../Jivat/common/resources_textures.cpp): `Resources::setExtraContentDirs` / `contentDirs` / `worldOverrideDirs` mount from `Gothic` to `Resources::loadBase` and combine `meshes/meshes.json`, `materials/materials.json`, `textures/`, `characters/characters.json`, `models/models.json`, `models/render-rigs.json` and hash `wayHeightInputs`.
   - [`Jivat/common/game/definitions/particlecontent.*`](../../../Jivat/common/game/definitions/particlecontent.h)  [`worldbase.cpp`](../../../Jivat/common/worldbase.cpp): Multi-level `particles.d/*.json` loading with cross-mode inheritance and overlap, `worlds/<WORLD>/vobs.d/*.json` sequential overlay and reverse search `vobtrees.d/*.json`.
2. **CLI-toolkit (`scripts/gothic_mod.py`):**
   - `inspect-save <save.sav> [--json]` — discuss the header version and all sections of the `mods/*` save v58;
   - `check <mods_dir> [--strict-luau]` — check manifestos, namespaces `items`/`recipes`/`quests`/`dialogs`/`factions`, validation of JSON and Prohibited Formats in `content/`, `gothic-mod-runner --validate` and Optional `luau-analyze`;
   - deterministic `.gmod`/`.zip` assembly in `pack` with SHA-256 and rejection of original Gothic assets `.blend`.
3. **Checks:** `gothic-modkit-phase5-contract`, `gothic-vob-layer-test`, `gothic-mod-runner`, `scripts/tests/test_gothic_mod.py`, `engine_layers.py`, `engine_link_census.py`, `debt.py`  `scripts/island.sh` on Ryzen (required for layer editing `platform`).

---

## 12. Results of Phase 5B (mod manager in launcher)

1. **Launcher core (`launcher/core`):**
   - [`launcher/core/src/gothic_launcher/mods.py`](../../../launcher/core/src/gothic_launcher/mods.py):  `*/mod.json` scanning in the mode catalog (by default `~/.local/share/gothic-ai/mods`), topological sorting by `dependencies`/`load_after` with conflict, cycle and disabling dependencies (C++ `ContentRegistry::resolveLoadOrder`), nuclear installation `.gmod`/`.zip` with path traversal verification, simlinks JSON and Prohibited Formats (`FORBIDDEN_PACK_EXTS`), Safe Mod Removal.
   - [`settings.py`](../../../launcher/core/src/gothic_launcher/settings.py), [`commands.py`](../../../launcher/core/src/gothic_launcher/commands.py), [`control.py`](../../../launcher/core/src/gothic_launcher/control.py), [`cli.py`](../../../launcher/core/src/gothic_launcher/cli.py):  `[mods]` (`enabled`, `dir`, `disabled`),  `JIVAT_MODS` / `JIVAT_MODS_DISABLED` to the game and `--no-mods` server JSON-RPC methods `mods.list` / `mods.toggle` / `mods.install` / `mods.remove`, CLI subcommand `gothic-launcher mods list|enable|disable|install|remove`.
2. **Launcher window (`launcher/app`, Tauri / Svelte 5):**
   - [`launcher/app/src/components/ModsPanel.svelte`](../../../launcher/app/src/components/ModsPanel.svelte), [`Settings.svelte`](../../../launcher/app/src/screens/Settings.svelte), [`core.ts`](../../../launcher/app/src/lib/core.ts), [`launcher.svelte.ts`](../../../launcher/app/src/lib/launcher.svelte.ts), [`mock.ts`](../../../launcher/app/src/lib/mock.ts), [`schema.mock.json`](../../../launcher/app/src/lib/schema.mock.json): mod tab "in" settings with a common switch, selecting a mod folder, installing `.gmod`/`.zip` through the system dialog, list of mods in order of download with `#N` / `content` badges / dependency errors and confirming the removal.
3. **Checks:** `launcher/core/tests/test_mods.py` + package `launcher/core/tests` (`173 passed`), `svelte-check` (0 errors, 0 warnings), `vite build`, `ruff`, `scripts/check.py run`, `scripts/debt.py check`.
4. **Corrections based on the results of live run-through Phase 5A + 5B (Mac, `.gmod` → `gothic-launcher` – live `Gothic2Notr` + `gothic-ai`):**
   - `ModHostConfig::initBudgetUs = 50 ms`  [`modhost.h`](../../../Jivat/common/modkit/modhost.h) / [`modhost.cpp`](../../../Jivat/common/modkit/modhost.cpp): One-time initialization of `scripts/main.luau`, `reloadScripts` and `scripts/migrations.luau` migrations no longer fails `CPU budget exceeded` with short-term displacement of the flow at the start of the game (frame-by-frame hooks remain on the game `2,0 мс` / `≤0,25 мс`).
   - [`particlecontent.cpp`](../../../Jivat/common/game/definitions/particlecontent.cpp): redefinition of PFX from a later root (`JIVAT_CONTENT` → mod) the outdated metadata `flipbooks`/`motions`/`with`/`land`/`nodes` of the previous layer is cleaned.
   - [`mods.py`](../../../launcher/core/src/gothic_launcher/mods.py): are brought to full parity with C++ `ContentRegistry` parsing `sdk_api` (`^1.0` / `1.0.0`), `dependencies` as a dictionary and priority `base_gothic`.
   - [`mods/examples/ember_smithing/content/particles.d/01-ember-smithing.json`](../../../mods/examples/ember_smithing/content/particles.d/01-ember-smithing.json)  `mods/examples/*/mod.json`: added a live visual layer of anvil sparks (`ANVIL_SPARKS` + `EMBER_ANVIL_CINDERS`) over `~/.local/share/gothic-ai/content/particles.d/zz-smithy.json` and `title`/`description` metadata for launcher window. Live run: 5 `.gmod` installed via RPC launcher, `faulty_listener` disabled `Gothic2Notr` mounted the `1 mod content layer`, loaded `4 mod(s)` with 0 mistake `particles: skipped`eh `gothic-ai` got `mod_catalog: 4 mod(s), 2 item(s), 1 recipe(s), 1 quest(s), 0 fact(s)`.
