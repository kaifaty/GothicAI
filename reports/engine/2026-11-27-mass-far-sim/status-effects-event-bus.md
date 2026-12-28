# Architectural step 3B: sparse status effects system (`StatusEffectSystem`) and typed event bus (`SimEventBus`)

Date: 2026-12-02<br>
Basic committ: `17a0d5443` (after PR #1985, #1988, #1993, #1997, #2000).

## 1. Context and gap in architecture

After the 1A–3A steps, the engine has lightweight `Npc`/`ObjVisual`, SoA tables `NpcSpatialTable`, parallel lock-free pre-pass movement and single event  `WorldScheduler` (`15.4×` faster than `std::set` on 1M timers). However, when adding new game mechanics (burning, frostbite, wetting, poison, bleeding, buffs/debuffs of speed/uron/armor/stamines, element reactions, mod subscriptions and AI) in the engine are still missing two basic layers:

1. **Unified system of status effects and modifiers:** the effects are now either hand-sewn into the Daedalus ZS state or added directly to `Npc` and time-lapse checks. With the **1 000 000 NPC on 120 FPS** goal, any field on `Npc` is multiplied by a million, and the `for (auto& npc : npcArr)` frame-by-frame is unacceptable.
2. **Typed event bus of simulation (`SimEventBus`):** points like damage (`npc_damage.cpp`), death, and life cycle NPC cause `SimHooks`, `ModHost`, and perceptions; new mechanics have nowhere to sign up without editing the hot functions of the core.

## 2. How it's solved and the traps

### Part A: `SimEventBus` (`common/world/simeventbus.{h,cpp}`, layer `rpg`)
- Typed event channels:
  - `DamageAppliedEvent` (`victim`, `attacker`, `amount`, `spellId`, `critical`, `killed`, `unconscious`, `tick`);
  - `StatusChangedEvent` (`target`, `source`, `statusId`, `tagMask`, `stacks`, `kind`, `tick`);
  - `NpcLifecycleEvent` (`npc`, `kind: Spawned | Died | Unconscious | Destroyed`, `tick`).
- **Zero price without subscribers:** each channel checks for `has*Listeners()` (`!listeners.empty()` is one predictable `~0.3 нс` transition, zero allocations).
- ** 1 Trap – Subscription/Unsubscribe during the `emit`:** in active `dispatchDepth > 0`, the unsubscribe marks the tombstoned (`active = false`) record, and the vector seal is performed after leaving the external `emit`; new subscribers receive an index after the current iteration boundary.

### Part B: Sparse `StatusEffectSystem` (`common/world/statuseffects.{h,cpp}`, layer `rpg`)
- **0  `Npc` byte at rest and 0 n/frame for unaffected NPC:**
  - On `Npc` add only 1 `bool hasStatusEffectsFlag = false` (includes existing ones padding boolean fields `+0 B` to `sizeof(Npc)`).
  - The active status state is stored sparsely in `WorldObjects` (`std::unordered_map<Npc*, ActorState>`) only for NPC with ≥ 1 active effect.
  - Aggregated modifiers (`StatusModifiers`: `damageOutgoingScale`, `damageIncomingScale`, `moveSpeedScale`, `staminaRegenScale`, `armorFlat`) cached in `ActorState::cached` and recalculated only at overlay/stack/removal/expire - read in combat/walking/stamin **O(1)**.
- **100% event-performance `WorldScheduler`:**
  - Expiry of duration (`durationMs`) and periodic tics (`tickIntervalMs` for DOT/HoT and user-generated `onTick`) planned directly in `WorldScheduler` (`IndexedDeadlineHeap`) — **frame-free** even 100k–1M NPC.
- **Declarative tags and interactions of the elements (`StatusTag : uint32_t`):**
  - Bitmask tags (`Buff`, `Debuff`, `Fire`, `Frost`, `Poison`, `Bleed`, `Wet`, `Electric`, `Stun`, `Slow`, `Haste`, `Shield`, `DoT`, `HoT`, `Magic`, `Alchemy`).
  - `blockedByTags` (immunity, such as `Wet` blocks `Fire`) and `dispelsTags` (auto-removal when applied  `Wet` is a `Fire`, `Fire` is a quencher `Frost`).
  - 4 ^ Cuper Policy: `Refresh`, `Stack` (up to `maxStacks`), `ReplaceStrongest`, `Independent`.
- ** 2 Trap – Hanging timers when deleted `Npc`:**
  - `Npc::~Npc()`  `hasStatusEffectsFlag == true` causes `owner.statuses().forget(*this)`, cancelling all handle in `WorldScheduler` and clearing the record.
- **The 3 Trap is a strict 24 parity h:**
  - All integration points (`evaluateCombatHit` to `npc_damage.cpp`, `MoveAlgo::animMoveSpeed`, `Npc::tickMeleeStamina`) protected by `if (hasStatusEffects())` (for vanilla NPC  0 is performed without statuses, save/load does not write anything with empty storage).

## 3. Implementation plan

1. `Jivat/common/world/simeventbus.{h,cpp}` — typed event bus.
2. `Jivat/common/world/statuseffects.{h,cpp}` —  `StatusDef` declarative registry, sparse storage, tag interactions, `WorldScheduler` scheduling, cache `StatusModifiers`, `forget(Npc&)`.
3. Integration into `WorldObjects` / `World` (`World::events()`, `World::statuses()`), `Npc` (`hasStatusEffects()`, `~Npc()`), `npc_damage.cpp`, `movealgo.cpp`, `meleestamina.{h,cpp}` + `npc_melee_moves.cpp`.
4.  `gothic-mechanics-contract` (`Jivat/tests/mechanics_contract.cpp`) contract: complete verification of `SimEventBus`, all 4 glass politics, tag element interactions DOT/HoT, `forget`, Modifiers and Scale `100k` Test of Unaffected NPC + `1k` Active Statuses.

## 4. Acceptance criteria

- **100% parity:**
  - Mac A/B (`day30`, `city`, `tower`, `city_scale`): `0` non-timed `FrameProfile` discrepancies, byte-to-byte `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`), without regression `world_logic_ns`.
  - 24 `npc-day-parity` (`dev-ubuntu`): byte-byte `npc-day.csv` (`5dcf93ad69210be0`) and `npc-day-events.csv` (`7c700f8a7530de76`).
- **Contracts and layers:** `gothic-mechanics-contract`, `gothic-scheduler-contract`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-workers-test`, `engine-platform-link`, `engine-rpg-link`, `debt.py`, `engine_layers.py` (`+0`), `commit_identity.py`, `scripts/check.py run --all`.

## 5. Measurement results

### Contract and large-scale test (`gothic-mechanics-contract`)

- **Event bust `SimEventBus`:** zero fast path without subscribers, reenterable unsubscribe (`tombstone`) and subscription within the callback without double/extra positive.
- **Status and interactions of elements (`StatusEffectSystem` on the `WorldScheduler`):**
  - All 4 cup policies (`Refresh`, `Stack` to `maxStacks`, `ReplaceStrongest`, `Independent`);
  - Auto-stop (`dispelsTags`: `Fire` removes `Frost`, `Wet` quenches `Fire`) and immunity (`blockedByTags`: `Wet` blocks re-runs `Fire`);
  - Periodic DOT-tics on `WorldScheduler`, caching `StatusModifiers` (`damageOutgoingScale`, `damageIncomingScale`, `moveSpeedScale`, `staminaRegenScale`, `armorFlat`), resetting the `hasStatusEffects()` flag at the end of the last effect and safely canceling all timers when the last effect is over `forget(Npc*)`.
- **Large scale measurement (world on 100 000 NPC, 1 000 active `poison` DOT × 620 frames @ 120 FPS, `9 000` tics):**
  - Overlaying 1 000 statuses: **`0.21 мс`**;
  - All 620 frames (5 from @ 120 FPS): **`1.04 мс` summarily = `1.68 мкс/кадр`** (`0.02%` from 8.33 ms);
  - 99 000 intact NPC: **`0` byte depository, `0 нс/кадр`**.

###  Mac `day30` and 24 h parity `npc-day-parity` (`dev-ubuntu`)

- **Mac `day30` (3726 staff, `--game-parity`, `lockstep`):** `0` non-timed discrepancies `FrameProfile`, **100% byte-byte** (`npc-day.csv = 2ffbfc2987d0ec49`, `npc-day-events.csv = 05b2ec40e6a58e1d`).
- **24 h `npc-day-parity` (`dev-ubuntu`, 6 vCPU):**
  - `wall_s`: `191.36 s` (`main` `17a0d5443`) → **`191.24 s`** (`230002`, `npc_full_tick_ms 37 625 → 37 356 ms`, `npc_simplified_tick_ms 29 022 → 28 659 ms`);
  - **100% byte-byte:** `npc-day.csv = 5dcf93ad69210be0`, `npc-day-events.csv = 7c700f8a7530de76`.

### Contracts and guardians

- `gothic-mechanics-contract`, `gothic-scheduler-contract`, `gothic-workers-test` (`9`), `gothic-archery-contract`, `gothic-render-rig-test` (`38 233`), `gothic-physics-contract`, `engine-platform-link`, `engine-rpg-link` — green-eyed.
- `debt.py`, `engine_layers.py` (`2 → 2 (+0)`, `0` platform-file VM), `commit_identity.py`, `scripts/check.py run --all` (`57 passed`).
