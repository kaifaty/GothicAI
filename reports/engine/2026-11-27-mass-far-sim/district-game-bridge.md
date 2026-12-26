# Docking `ResidentDistrict` with game simulation: inventory, seat reservations and long-range battles

30 november 2026. Continuation [autonomous interregional migration](auto-migration.md). Now, a two-way pool of bodies `ResidentDistrict` (`OPENGOTHIC_SOCIETY_DISTRICT_BODIES`) transfers between logical resident and native `Npc` just the position `HP` death. Three gaps prevent the use of the residents of the district as full-fledged characters of the world:
1. Changes in inventory (trade, loot, transferred items, flow of arrows) are lost during dematerialization.
2. When the materialization of the resident in the class (`ZS_SIT_*`, `ZS_SLEEP`, `ZS_COOK_*`, `ZS_STAND_GUARDING`) are not natively associated `Interactive` and `FpLock`.
3. Ready in `common/society/` event engine ranged combat `Society::Combat::Encounters` is not connected to `ResidentDistrict`: distant residents can not fight without the spawn of bodies, and live combat of two residents of the area is cut short when the hero leaves beyond 75 m.

## 1. Standard and limitations

| axis | Reference/acceptance criterion |
|---|---|
| Inventory | **0 B** pristine; delta `(symbolName, signedDelta)` in `ResidentOverride`. The transfer/removal of an object from a materialized resident undergoes dematerialization (`> 75 м`), save/download `v8`, and rematerialization (`< 60 м`) 1-in-1. |
| Arrangements of seats/furniture | In the case of a non-resident with `actObject`/`routineTarget` (mobsi) or `actPoint`/freepoint: free-flowing `Interactive` linking `World::availableMob` + `Npc::setInteraction(mob, true)`free `FP_*` through `World::findFreePoint` + `Npc::attachToPoint`; there is no dual landing for native NPC. In dematerialization, `Interactive` is released explicitly before the body is removed. |
| Long-range battles of the area | `Society::Combat::Encounters` connected in a separate `residentdistrict_combat.cpp` module ( `hits_v3` calibration, no spawning bodies). 0 sn't in the absence of fighting; 100 concurrent < 5 battles in total; live combat of two materialized residents when the hero > 75 m leaves is transmitted to `Encounters`, and when the hero < 60 m returns in the middle of the fight, it turns back into the native one `ZS_Attack`. |
| Determinism and save `v8` | Checkpoint `ResidentDistrict` **v8** (reads v1–v7) saves `inventoryDelta`, basic inventory of active bodies and snapshots of active combat through built-in `Society::Combat::save/restore`. |

## 2. What is already in the engine and how to dock

- **Inventory:** `Npc::inventory().iterator(Inventory::T_Inventory)` + `Npc::addItem(cls, count)` / `Npc::delItem(cls, count)` ([`inventory.h`](../../../OpenGothic/common/game/inventory.h)).  `ActiveBody` captures a `baseItems` image immediately after `owner.addNpc`, then superimposes it `overrides[id].inventoryDelta`;  `dematerializeResident` is calculated by the delta relative to `baseItems`.
- **Furniture and dots:** `Society::State` stores `actObject`/`actPoint` ( `Mode::Chosen`) and `routineTarget` ( `Society::TargetPoint`),  `Society::World::objects.scheme` gives the name of the circuit (`BEDHIGH`, `CHAIR`, `BENCH`, `STOVE`, etc.).  `World::availableMob(*npc, scheme)` is already testing `reservations.isFree(i, *npc)` `World::findFreePoint(*npc, fpName)` — `FpLock`.
- **Long-range fighting:** [`common/society/combat.h`](../../../OpenGothic/common/society/combat.h)  [`common/society/encounters.h`](../../../OpenGothic/common/society/encounters.h) is already implementing the `Encounters`, damage calculation, `sealAttacks`, `withdraw`, `save`/`restore` and pass the contract `1 000 боёв за 4,12 мс`. Bring the adapter to the new `OpenGothic/common/world/residentdistrict_combat.cpp` (file without inflating the hot one `residentdistrict.cpp`).

## 3. Acceptance procedure

1. **Inventory + save v8:** materialize the resident of the area, add him an object (`ITFO_APPLE` / `ITMI_GOLD`), move > 75 m (dematerialization), save the `v8`, download without `OPENGOTHIC_SOCIETY_DISTRICT`, return < 60 m (rematerialization) – item and exact quantity saved.
2. **Armor of seats/furniture:** materialize the resident of the area in a sitting/working occupation at the furniture or on `FP_*` — `reservations_bound > 0`, the resident is tied to `Interactive` or `FpLock` without double employment; after leaving `Interactive` free.
3. **Long-range battles + transfer live↔far + save v8 + 100 battle:**
   - launch a long-range battle of two logical inhabitants (`society fight <idA> <idB>`) without spawning bodies → combat is allowed, `HP` / death is fixed in `overrides` and `Society::syncActor`, `resolved_encounters >= 1`;
   -  `v8` save and loading in the middle of active combat give the same outcome;
   -  < 60 's approach in the middle of the battle translates live participants into native `ZS_Attack`;  > 75 's departure from the fighting materialized residents puts them back into the `Society::Combat::Encounters`;
   - 100 simultaneous long-range combat is allowed without spawning bodies for < 5 ms on the main stream.
4. **Regression and guards:** `gothic-society-core-contract`, `debt.py check`, `engine_layers.py check`, `commit_identity.py check`.

## 4. Measured results (30 November 2026)

Since [#2417](https://github.com/kaifaty/GothicAI/issues/2417) `society fight` checks that the two have met. To repeat the runs below with residents who are apart, add the word `training`: `society fight 493 496 lethal training`.

Implementation: [`residentdistrict_combat.cpp`](../../../OpenGothic/common/world/residentdistrict_combat.cpp) (new module), [`residentdistrict.h`](../../../OpenGothic/common/world/residentdistrict.h), [`residentdistrict_internal.h`](../../../OpenGothic/common/world/residentdistrict_internal.h), [`residentdistrict.cpp`](../../../OpenGothic/common/world/residentdistrict.cpp) (abbreviated from 1757 to 1735 strings) [`world.cpp`](../../../OpenGothic/common/world/world.cpp) ( `view.visible` test procedure before `mustUpdateAnimation` test in `societyVisibilityBlocker`  exact differences between `camera_visible` and `native_pose_needed`) and [`testbench_society_export.cpp`](../../../OpenGothic/common/testbench_society_export.cpp) (`society fight`, `society item`, fields `reservations_bound`, `overrides`, `active_encounters`, `resolved_encounters`, `combat_events`, `live_to_far_combats`, `far_to_live_combats`, `combat_ns`, `max_combat_ns`).

| Verification | Conditions | Result |
|---|---|---|
| **Test A - Inventory + save `v8`** | 1053 resident, `society bodies 16`, Khorinis Market `402` (`KDF_511_DARON`) gets `+7 ITMI_GOLD` (`live_count=19`) and `+3 ITFO_APPLE` (`live_count=4`) → the passage to the tower of Xardas (`dematerialized=16`, `overrides=1` - the rest of 15 intact = 0) B `character save inv_v8` downloads `session-inv_v8.sav` without `OPENGOTHIC_SOCIETY_DISTRICT` returns to the market | `402` rematerialized with preserved deltas (`override_delta=7 / 3`); `+1 ITMI_GOLD → live_count=20`, `+1 ITFO_APPLE → live_count=5` (**1-in-1**) |
| ** B – Furniture / `FP_*` Armour** | `data/society/config.json` + `society bodies 32`, market → Barracks → Exit to Xardas Tower (`dematerialized=32`) → Return to the Market | `reservations_bound: 5 → 5 → 7` (recapture of vacated places without leaks and double landing) |
| ** C1+C2 Test – Offscrine combat + `v8` parity in the middle of the fight** | `society bodies 0`, `society fight 493 496 lethal`,  `session-combat_mid.sav` save on `t=4033` (`active_encounters=1`, `combat_events=16`, `hp=263 / 275`), continue and download without `OPENGOTHIC_SOCIETY_DISTRICT` on 60  | Both branches of ** 1-in-class-1**: `resolved_encounters=1`, `combat_events=58`, `493` = `ZS_STAND_GUARDING` (`hp=203`), `496` = `DEAD` (`hp=0`), `native_npcs=1053` (0 bodies supplanted) |
| ** C3 Test – Complete cycle `Far → Live → Far`** | `society fight 493 496 0` (non-lethal) → `t=4033` (`16` events, `hp=263 / 275`, `active_bodies=0`) → The arrival of the hero on the market → `t=5533` → the departure of the hero to the tower of Xardas → `t=9033` → finishing up to the game `t=49033` | `far_to_live_combats=1` (both in `ZS_ATTACK`, `is_attack=true`, accurate `hp=263 / 275`) → `live_to_far_combats=1` (`dematerialized=16`, combat returned to the `Encounters`, `combat_events=32`) → `resolved_encounters=1`, `combat_events=44` (`493 hp=1`, `496 hp=126`) |
| ** C4 — 100 Test of Simultaneous Offscrine Fights** | 100  `society fight` (200 residents), `society bodies 0`, 60 s (`1801` tick) | `resolved_encounters=89`, `active_encounters=11`, `combat_events=7344`, `native_npcs=1053` (0 tel), **`max_combat_ns = 0,169 мс`** ( `< 5 мс` threshold, **30×** stock), established tick `4,1 мкс` |
