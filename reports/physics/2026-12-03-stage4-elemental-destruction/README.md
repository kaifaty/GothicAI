#  4 Stage: Elemental Destruction, Ice Bridge Over Water, Spells, Conservations and AI Perception-NPC

Note on the task from the [`docs/physics-fx-architecture.md`](../../../docs/physics-fx-architecture.md) plan (Phase 4: "Gample bundle and destructibility").

## 1. Goal

Close the hybrid architecture of physics and effects (`GpuParticles` + `ClothGpu` + `ElementalField`/`EnvField`) to the game world and physics Jolt:

1. **Elemental destructibility of `FractureMesh` v3 (fire and frost):**
   - **Fire (`temp > 0.30`):** combustible destructible props (`crate`, `barrel`, `fence`, `table`,  `WOOD`) material gradually loses the strength of the wooden bonds (`Nail`, `Groove`, `Dowel`, `Along`, `Across`, the wooden side of `Hoop`) and, if burned out enough, they themselves break up into Jolt debris and GPU sparks/splits (`GpuParticles`), without requiring a weapon strike.
   - **frost (`frost > 0.35`):** frozen props become brittle - the threshold of destruction and the strength of bonds fall (damage multiplier to `2.2×`, the radius of the break of bonds to `1.8×`), and when split in addition to Jolt debris, ice micro-fragments explode (`GpuPfx::Kind::DebrisIce`).
2. **Temporary ice crust (ice bridge) above water in the Jolt:**
   - When water cells are frozen (`frost >= 0.55` above `C_Water` and below the open sky/no solid floor above water) `DynamicWorld` puts lungs on the surface static Jolt plates (`BoxShape 110×16×110 см`, top on `waterY + 2 см`, friction `0.08`,  `C_Object` layer, pool up to 256 plates within a radius of 48 m from the observer).
   - Hero and NPC automatically walk on ice as if on a solid surface (`MoveAlgo`: `ground >= water` → `Run`, not on the ice `Swim`/`InWater`). When the plates are melted (`frost < 0.35` or `clear()`), the plates are removed, the `geometryEpoch()` grows and the character falls into the sea.
   - With an empty field (`field.empty()`) — **0 body 0.000 ms CPU**.
3. **The spell-link Gothic:**
   - Fire spells (`FIREBOLT`, `INSTANTFIREBALL`, `CHARGEFIREBALL`, `FIREBALL`, `FIRESTORM`, `FIRERAIN`, `PYROKINESIS`) ignite `ElementalField::addFire(...)`.
   - Ice (`ICEBOLT`, `ICECUBE`, `ICEBLOCK`, `ICELANCE`, `ICEWAVE`) – frozen `ElementalField::addFrost(...)`.
   - Water (`WATERFIST`, `GEYSER`) – poured and stewed `ElementalField::addWater(...)`.
4. **Preservation and loading of the field:**
   - Separate optional entry in the `worlds/<WORLD>/elemental-field` save archive ( `0x31464C45` `"ELF1"` magic, scheme version `1`). With an empty field, no recording is created; old saves without this record are loaded unchanged (100% backward compatibility without changing `SaveArchive::Current`).
5. **Perceptions of AI-NPC (`ai_bridge`) without breaking the protocol:**
   - Existing developments `PhysicsNoise` (`npc_event noise`, v36) and traces of destruction (`npc_view.traces`, v37/v40) is reused without upgrading the protocol version (`v68`): large flashes of fire/ice from spells and combustion/splitting of props immediately reach `NpcObserver` (`noiseSource` recognizes `"fire"` / `"ice"` / `"burn break"`).

## 2. Standards and engineering guidelines

- **Burning of a wooden box/barrel (20–30 mm board in the fireplace):** loss of load-bearing capacity in dynamic ARPG must be matched to **3–6 seconds** Intense Fire (`temp ~ 0.85..1.0`) to allow the player to see the effect in combat (as opposed to real 5–10 minutes of smoldering). Take the fire damage rate `burnDps = 22.0 * (temp - 0.30) / 0.70` units / s (for the box `health ~ 60..80` → ~3.5–4.5 s).
- **Fragility of ice/frozen wood and clay:** at `frost = 1.0` the damage coefficient by prop `1 + 1.2 * frost` (`2.2×`), the radius of the `fractureCut` — `1 + 0.8 * frost` (`1.8×`), so one blow or arrow splits the icy barrel into more pieces.
- **Ice crust on the water:**
  - Cell size `ElementalField`: `100 см × 100 см`.
  -  Jolt: `110 × 16 × 110 см` plate (5 cm overlap on edges excludes microslits for hero capsule and rays `dropRay`).
  - Upper edge: `waterY + 2.0 см` (top above water level → `MoveAlgo` is performed by `ground >= water`, the hero goes dry step and can rise from the edge of the berth within the limits of the `stepHeight ~ 50 см`).
  - Threshold of formation: `frost >= 0.55`, Threshold of melting (hysteresis): `frost < 0.35` (excludes rattles of creation/removal of bodies at the border).
  - Friction plate: `0.08` (slippery ice for dynamic items and fragments).
  - The ceiling of active plates `256` (covers the square ~`16 × 16 м` frozen waters at the same time < 0.05 ms synchronize).
- **Budget on an empty stage:**  `field.empty()` and no active plates/burning props `DynamicWorld::tickElemental` is beyond 1 verification (`0.000 мс`).

## 3. Traps and solutions for engine code

1. **Dependences of layers (`scripts/engine_layers.py`):**
   - `DynamicWorld`  `ElementalField` is in the `platform` layer, so `DynamicWorld` cannot include `graphics/watershore.h` or `world/world.h`.
   - **Solution:** `DynamicWorld` it has a precise static geometry of water `bodies->water` (`waterMask = 1u << C_Water`) and `bodies->waterGrid`. Searching for the water level under the frozen cell goes directly through `world->rayCast` over `waterMask` and hard floor (`landscapeMask`) testing – works the same in the game, in headless tests and on the island (`scripts/island.sh`).
2. **Cash `MoveAlgo` (`movePrefetch` and Q `dropRay`):**
   - `MoveAlgo` check-in `physic()->geometryEpoch()`. `CollisionWorld::addCollisionBody` and body removal automatically increment `geometryEpoch`, but when adding/removing ice slabs, we clearly control that `world->bumpGeometryEpoch()` is being (caused or already caused by adding/removing `CollisionBody`).
   - Check in a live bench that the hero standing on ice falls into the water during `elemental clear` (melting).
3. **Hot files (`scripts/debt.py`):**
   - `world.cpp`, `dynamicworld.cpp`, `npc.cpp` — hotfile.
   - **Solution:** we put all the new physical logic into a new file `Jivat/common/physics/dynamicworld_elemental.cpp`eh RPG- binding (classification of spells `World::applySpellElemental`, `World::tickElemental`, save/load) - in `Jivat/common/world/world_elemental.cpp`.  `world.cpp` and `dynamicworld.cpp`: Minimum strings (calls only).
4. **Backward compatibility and no vanilla regression/e2e:**
   - Vanilla scenes without fire/ice in `ElementalField` have `0` active cells → game behavior, physics and FPS do not change to 0%.
   -  `elemental-field` is only written when `!field.empty()`.
   -  `ai_bridge` remains in `v68` without changing the message pattern.

## 4. Acceptance procedure

1. **Modular and physical contracts (`gothic-elemental-test`):**
   - `ElementalField` save/load roundtrip (a non-empty field preserves and restores cells and values; empty field doesn't write anything; the broken magic/version is safely ignored).
   - Elemental helpers `FractureMesh` (classification of combustible bonds, multiplier of fragility in frost).
   - Classification of spell tags (`Fire` / `Ice` / `Water` / `None`).
   - Headless Jolt- `DynamicWorld` ice plate test: above the water plane `C_Water`, a frozen cell creates a static plate (`iceSlabCount() > 0`), vertical `ray` hits the ice on `waterY + 2 см`, after melting (`clear()` / `addFire`), the plate disappears (`iceSlabCount() == 0`) and `ray` passes through the water again to the bottom.
2. **Live visual gameplay bench on Mac Metal (`NEWWORLD.ZEN`):**
   - ** 1 Scene – Ice Bridge in Khorinis Harbour:** he stands by the water, freezes the water area in front (`elemental frost`), walks on ice over deep water (frame + check `ice_slabs > 0`, `is_swim == false`), then melts the ice (`elemental clear` / `fire`) and is in the water (`ice_slabs == 0`, `is_swim == true`).
   - **Scene 2 - spontaneous combustion and collapse of a wooden barrel / box:** fire (`elemental fire` /fire spell) next to the shattered box/barrel drives the prop to decay into Jolt debris and GPU spark/sliver (`burned_breaks > 0`, frame before and after the collapse).
   - ** 3 scene - Ice icing of the prop and split with ice shards (`DebrisIce`) + save/load field check.**
3. **Integration audits:**
   - Selected `pytest` by `scripts/check.py plan`.
   - `scripts/island.sh` on Ryzen (layer `platform`).
   - `SCENARIO=load_rewind scripts/e2e.sh` on Mac.
   - `scripts/debt.py check`, `scripts/engine_layers.py check`, `scripts/commit_identity.py check`, `scripts/large_files.py check`, green CI `tests`.

## 5. Results of the audits (2026-12-03)

### Contracts and assembly

- `gothic-elemental-test`: **72 passed, 0 failed** (zero price at rest, spread of fire by wind, melting of ice with steam, quenching with water, 2,4× acceleration of freezing of wet, clipmap `EnvField`, switches binary roundtrip `SaveArchive` + blank recording skip, spontaneous modifiers `FractureMesh`, classification 15 spell tags headless Jolt `DynamicWorld` ice crust above water with `waterY + 2 см` support and melt removal).
- `engine-platform-link`: 25 mixed objects, all in layer `platform`.
- `engine-rpg-link`: 26 mixed objects, all in layers `platform`/`rpg`.
- Engine layer guard: 503 platform  318 RPG files from 1216 are checked, none touches script VM.

### Live bench in `NEWWORLD.ZEN` (Mac, Apple M1 Pro Metal, `1280×720`)

 `.bench-out/stage4-live.bench` → `.bench-out/stage4-live-run3/` (complete PNG and `events.jsonl` outside git).

| Phase | `active_cells` | `ice_slabs` | `burned_breaks` | `tick_us` / `phys_tick_us` | `hero_on_ice` | `hero_swim` | `hero_y` (cm) |
|---|---:|---:|---:|---:|---|---|---:|
| Peace (until fire) | 0 | 0 | 0 | `0` / `0` | `false` | `false` | `128.06` |
| Spontaneous combustion of a box and barrel in the Coragona Tavern | 537 | 0 | **2** | `59` / `104` | `false` | `false` | `128.06` |
| The Real Spell The Fireball (`spell 23`, `Effect::onCollide`) | 60 | 0 | 2 | `13` / `67` | `false` | `false` | `128.06` |
| Freezing of the water area of the harbour of Khorinis (at the dock) | 281 | **230** | 2 | `15` / `278` | `false` | `false` | `-669.97` |
| The hero walks to the ice bridge over deep water | 281 | **231** | 2 | `13` / `268` | **`true`** | **`false`** | **`-699.88`** |
| Melting the ice under the feet of a standing hero (`elemental clear`) | 0 | **0** | 2 | `0` / `0` | `false` | **`true`** | **`-841.88`** |

![To the fire - a whole box and a barrel in the tavern of Coragon](01_prop_before.jpg)

![Spontaneous burnout and breakage of a wooden box and barrel on Jolt-burst and GPU-charcoal](02_prop_burn_collapse.jpg)

![Khorinis Frozen Harbour – 230 Jolt-Ice Plate Ready to Exit](03_ice_bridge_frozen.jpg)

![The hero walked on the ice bridge over the deep water of the harbor (dry step, hero_on_ice=true, hero_swim=false)](04_hero_on_ice_bridge.jpg)
