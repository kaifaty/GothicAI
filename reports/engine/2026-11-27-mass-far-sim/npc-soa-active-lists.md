#  1B: `NpcSpatialTable` (SoA) and Compact Active Subsystem Lists

Date: 2026-12-02<br>
Basic commit `2d33dfce2` (after PR #1985 and PR #1988).

## 1. Audit of remaining `O(N)` bypasses `npcArr` (code reference)

After compression of the structures `ObjVisual` (`320 B`), `MdlVisual` (`1 056 B`) and `Npc` (`4 768 B`) audit all cycles `WorldObjects::npcArr` has identified 7 bottlenecks that are on each frame or on each query still linearly bypassed all `N` NPC with pointer-chasing by `std::unique_ptr<Npc>` (which is a scale to 1M NPC at 120 FPS / 8.33 ms per frame is not fundamentally scalable):

1. **`WorldObjects::detectNpc(x, y, z, r, f)`:** linear bypass of all `N` NPC with reading of fields within 4.7 `Npc` KiB for each perception request `Attention::tick`, `Wld_DetectNpc` / `Wld_DetectNpcEx`, `AI_LookAtNpc`, spell fields, physics noise and `ModKit`.
2. **`WorldObjects::syncRagdolls()`:** every frame bypasses everyone `N` NPCeven when in the world `0` ragdoll.
3. **`WorldObjects::prepareRagdolls()`:** each frame bypasses all `N` NPC, demarcating the pointers of sleeper (`societySleeping`) going to `walkInterval` and fighting in the distance (`farOpponent`) NPC.
4. **`WorldObjects::pinAnimationLodTargets()`:** every frame bypasses everyone `N` NPC for the units of the `weaponState() != NoWeapon && (target() != nullptr || hasMeleeWindow())`though `npcCombat` it already supports everyone NPC with `target() != nullptr`.
5. **`WorldObjects::isTargeted(Npc& dst)`:** espoused `WorldSound::tick()` musical music and every time it is played `Workers::parallelFor(npcArr, ...)` everywhere `N` NPC, though `isTargetedBy()` demand `processPolicy() == AiNormal`That's it `AiNormal` NPC guaranteed `npcNear` (~10–40 NPC).
6. **`AnimationTail::loop` (`animationtail.h` / `worldobjects_animtail.cpp`):** 4 per frame (`Face`, `Shadow`, `Contacts`, `Logic`) scans `tailPlan[0..N-1]`, even when NPC does not require this step (e.g `Contacts` or `Face`).
7. **`findHero()`, `findNpcByInstance()`:** perform linear `O(N)` pointer-chasing over `npcArr`. (`npcId` and `validateNpc` can be called with old/released ones signposts as a membership check, so left secure by `npcArr` scan without being identified `ptr`.)

## 2. Final Decision (v2) and Lessons v1

First prototype Photo (v1) gave 100% parity, but it showed `+5.67 с` on 24h `npc-day-parity` (`191.52 → 197.18 с`). The study identified four specific reasons:
1. `findNpcByInstance`, `detectNpc` and `pinAnimationLodTargets` caller `refreshNpcCells()` mid-tick, dropping `npcCellChanges` dozens of times per frame and calling for a recount `bodyBounds` / `npcCells`.
2. `npcCells` stored in `std::map<NpcCellKey, NpcCell>` (red-black tree): for `N = 1053` NPC 9–25 searches in `std::map`  `hits` + `std::sort` vector allolocation was slower than a dense L1 scan.
3. 6  `NpcSpatialTable` vectors were related to 6 cache lines for each `updateNpcCell`.
4. `std::atomic<uint8_t> tailAnyStep` was in the same cache line with `tailPlan` (false sharing between work streams) a 8-byte cycle in `AnimationTail::loop` with non-zero word went through all 8 bytes one by one.

The v2 architecture eliminates all four problems:

- **`NpcSpatialTable` (`Jivat/common/world/npcspatialtable.h`):**  2-stream SoA-mirror compact `npcArr`, indexed `societyDispatchIndex` and reassembled directly inside `refreshSocietyDispatch()` (0 languish `updateNpcCell()`):
  - `pos`: dense array `PosEntry { float x, y, z; uint32_t walkInterval; }` (16 bytes 4 NPC on cache line, 16.8 KiB on 1053 NPC in whole L1); updated by a single 16 byte record in `noteNpcCellChange()` (after `x, y, z` writing in `Npc::setViewPosition` / `implSetPosition`),  `updateSocietyDispatch()` (at start/end `walkInterval`) and `CellChange` drainage after `inAnimPass`.
  - `instanceSymbol`:  `uint32_t[]` (4.2 KiB in L1, read-only in a regular game; updated only in `noteNpcInstanceChange` from `transformInto` / `TransformBack::undo` / `Npc::load`).
- **`WorldObjects::detectNpc`:** up to `4096` NPC (or at `reach ≥ 256 м` / `inAnimPass`) scans densely 16-byte `npcSpatial.pos` strictly in order `npcArr` (0 `refreshNpcCells`, 0 `std::map::find`, 0 allocations, 0 sorting 0 pointer-chasing in `Npc` for non-matched); above `4096` NPC during `reach < 256 м` switch `npcCells` match-sorting `societyDispatchIndex` (scaled to 100k–1M NPC).
- **`WorldObjects::findNpcByInstance` and `findHero`:** `findNpcByInstance` scanning `npcSpatial.instanceSymbol` (0 `refreshNpcCells`, 0 pointer-chasing); `findHero` caching `heroCache` (`O(1)`, dropped in `invalidateNpcOrder`/`takeNpc` check `processPolicy() == Player`).
- **`WorldObjects::isTargeted`:** round-about `npcNear` with `!npcPoliciesRebuild` instead `Workers::parallelFor(npcArr, ...)`.
- **Active lists and bitmask:**
  - `syncRagdolls()` bypasses intrusive `activeRagdolls` (`Npc::inActiveRagdolls`, `O(|ragdolls|)`, `societyDispatchIndex` sorting at `> 1`, iteration by copy).
  - `prepareRagdolls()` bypasses only the installed bits `nativeNpcMask` via `std::countr_zero` (+ guard `npc.living != nullptr` in `planWalkInterval`).
  - `pinAnimationLodTargets()` supports `npcCombat` directly via `noteNpcCombat` (`setTarget`, `resetNavigationEpisode`, `holdFarFighter`, `stopFarFight`, `takeNpc`, `~Npc`), and `activeMeleeWindows` (`npc_melee_shadow.cpp`); no fight returns for ~2 NS without a challenge `refreshNpcCells()`.
  - `npcSpatial`, `activeRagdolls`, `activeMeleeWindows`, `heroCache` declared to `npcArr` in `WorldObjects` to ensure you survive `~Npc()` when unloading the world.
- **`AnimationTail::loop`:** `alignas(64) std::atomic<uint8_t> tailAnyStep` (0 false sharing) it instantly skips empty steps (`(anyStep & step) == 0`), and the non-empty ones scan `tailPlan` by 8 bytes (`uint64_t`) and jump straight to the first matching slot with instructions `std::countr_zero(bits) >> 3`.
- **Cleanliness `worldobjects.cpp`:** `prepareRagdolls`, `syncRagdolls`, `pinAnimationLodTargets`, `detectNpc` transferred to `worldobjects_walk.cpp` (`worldobjects.cpp` decreased).

## 3. Audits and contracts

- `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test` (`35 233` asserts) `engine-platform-link`, `engine-rpg-link` - Green.
- `scripts/debt.py check --base origin/main` — hot files and "How it works now" sections have not grown.
- `scripts/engine_layers.py check --base origin/main` — `2 → 2` (`+0`),  `platform` files with VM `0 → 0`, other people's definitions `3 → 3` (`+0`).
- `scripts/check.py run` — `51 passed`.
- `JIVAT_ANIM_TAIL_CHECK=1` on `day30`: `[anim-tail-check] checked=13087085 mismatched=0`.

## 4. Measurement results

### Mac A/B (v2 against the exact base of `2d33dfce2`, 2 alternating passage, `NEWWORLD.ZEN`)

| Scenario | Naiming differences | `sync_ns` | `melee_contacts_ns` | `melee_shadow_ns` | `logical_body_sync_ns` | `prepare_ns` | `parallel_animation_ns` | `world_logic_ns` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `day30` (3726 staff) | **0** (`csv` `2ffbfc2987d0ec49`, `ev` `05b2ec40e6a58e1d` byte-byte) | `11.20 → 0.09 мс` (**−99.2%**) | `3.40 → 0.68 мс` (**−80.1%**) | `25.72 → 21.81 мс` (**−15.2%**) | `13.48 → 11.30 мс` (**−16.2%**) | `104.05 → 93.54 мс` (**−10.1%**) | `1029.94 → 984.94 мс` (**−4.4%**, tail pass **−30.3%**) | `2022.44 → 2053.50 мс` (+1.5%; p2  clock: `full −0.1%`, `simp −0.4%`, total step **−1.46%**) |
| `city` (241 frame) | **0** | `0.74 → 0.01 мс` (**−98.7%**) | `0.25 → 0.08 мс` (**−66.8%**) | `3.53 → 3.45 мс` (**−2.1%**) | `3.12 → 3.19 мс` (+2.1%) | `29.52 → 31.95 мс` (+8.2%) | `130.37 → 152.05 мс` (noise P/E-core: `pass +20.4%`) | `606.34 → 654.45 мс` (noise P/E-core) |
| `tower` (241 frame) | **0** | `0.82 → 0.01 мс` (**−99.3%**) | `0.24 → 0.06 мс` (**−76.0%**) | `2.34 → 1.87 мс` (**−20.2%**) | `3.37 → 2.84 мс` (**−16.0%**) | `23.87 → 20.99 мс` (**−12.1%**) | median `393.0 → 358.6 мкс` (**−8.8%**) | `603.62 → 548.77 мс` (**−9.1%**) |
| `city_scale` (241 frame, 5k+ NPC) | **0** | `11.29 → 4.77 мс` (**−57.7%**) | `0.61 → 0.13 мс` (**−78.4%**) | `7.44 → 5.00 мс` (**−32.8%**) | `16.40 → 11.13 мс` (**−32.2%**) | `125.79 → 76.72 мс` (**−39.0%**) | `560.11 → 394.94 мс` (**−29.5%**) | `2376.11 → 1911.52 мс` (**−19.6%**) |

### 24 h `npc-day-parity` on `dev-ubuntu` (`NEWWORLD.ZEN`, 1 053 NPC, 178 759 tics)

| Run | `wall_s` | `full_tick` | `simp_tick` | `other` (`wall - full - simp`) | `npc-day.csv` | `npc-day-events.csv` | Differences `npc-day.json` |
|---|---:|---:|---:|---:|---|---|---:|
| Base (`142759`, up to PR #1989/#1990) | `191.515 с` | `36.938 с` | `28.611 с` | `125.966 с` | `b33fe7f9dc15f308` | `be8cefbe4093e9b7` | — |
| 1B v1 (`165907`) | `197.181 с` | `38.441 с` | `30.377 с` | `128.363 с` | `b33fe7f9dc15f308` | `be8cefbe4093e9b7` | **0** |
| **1B v2 (`172022`)** | **`191.919 с`** (`−5.26 с` to v1, `+0.21%` to `142759`) | `37.321 с` | `29.372 с` | **`125.226 с`** (**−0.74 with**) | **`b33fe7f9dc15f308`** | **`be8cefbe4093e9b7`** | **0** |
