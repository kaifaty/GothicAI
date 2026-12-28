# Interregional travel of residents in `ResidentDistrict`

30 november 2026. After [ 1 000 500 residents 1440p](million-at-120.md#the-stairs-10k--100k--1m-and-120-fps-windows-on-ryzen) region-by-region `ResidentDistrict` considered as independent `Society::Sim` (unit of parallelism for `PrepPool` and `bgWave`). This should not prevent residents from moving freely between regions: a merchant, pilgrim, courier or refugee with a permanent ID must pass from city to other region, on the way to use real taverns / beds of transit regions and if you wish to return home.

## 1. Standard and numbers

| Parameter | Landmark |
|---|---|
| Migration flow | 0,1–1 % the population at the hour of play (~1 000–10 000 intersections  1M = 0,3–3 migration per game second). |
| Memory stable ID | **0 B** for non-removing residents (region base range) + rarefied `moved` (~24 B only for those who have changed region). |
| Memory of an active guest | **~225 B** (profile `Guest` ~72 B+ SoA-slot `State` ~153 B); **0 B**, if there are no guests in the region. The slots of the freed guests are reused (`freeGuests`). |
| Barrier price `flushBorders()` | **≤ 0,10 ms** mainstream: only active travelers (`activeJourneys`) and queue (`inTransit`) are checked, without bypassing a million residents. |
| Determinism and armor | Transitions are applied in strict `(t_cross, residentId)` order: two runs and a save load in the middle of the path give the same result. When leaving Region A, reservations are released immediately; in the B region, the guest honestly participates in the `PlaceIndex` region B. |
| Seamless near the hero | If the inhabitant has already materialized into a native body (≤ 60 m), the boundary does not teleport him - he continues to walk with a living body; when the hero leaves (> 75 m), `dematerializeResident` returns him to the actual region. |

## 2. How Other and Major Traps Solve It

In multiregional DES simulations (Dwarf Fortress, Mount & Blade, distributed cell engines) independent regions exchange agents via **outbox/inbox rare-barrier** with deterministic sorting:

1. **Position trap ID.** If ID = `regionOffset + localSlot`, the move changes the ID of the resident breaking `bodies`, `overrides`, Quests, Dialogues and Savings. *Solution:* `ResidentId` life-long; the current position of `(regionIdx, localSlot)` for the moved is stored in a rarefied table `residentLoc` (and for non-moving coincides with the home one `homeLocate(id)`).
2. **The immutable trap `const World`.** The `WorldTemplate` (`const Society::World`) pattern is divided between tens/hundreds of regions – you can not mutate `w.npcs` when a guest arrives. *Solution:* the static properties of native residents (`slot < w.npcs.size()`) are read from `w`, and the visitors (`slot >= w.npcs.size()`) are read from `State::guests[slot - w.npcs.size()]` in `Sim` itself, through single short helpers (`npcWalk`, `npcGuild`, `npcPerson`, `npcHasNeeds`, `npcIsDecider`, `npcNeedActive`, `npcBaseDecay`).
3. **The Slots and Doubles "Leak Trap".** When returning home (`A → B → A`), you can not start him a second guest slot in his native region A. *Solution:* when leaving the home region, the native slot is transferred to `NeedInactive` (discarded), and when returning home, `Society::returnHome()` awakens its original native slot with updated needs and returns to its native routine. Guest slots when leaving a foreign region are folded into `freeGuests` and reused.
4. **Trap `PrepareLead`.** If the B region has already started preparing a massive shift in `PrepPool`, and a traveler has arrived in it, the background image of B does not know about the guest. *Solution:* `importTraveler` / `exportTraveler`  `prepared`/`readyNext` is dropped only in the affected region (as it already does `dematerializeResident`).

## 3. What our core and engine can do – and the gaps

| Component | What's there | The gap that we close |
|---|---|---|
| `society-core` (`State`, `Sim`) |  SoA flat arrays `153 Б/жит.`, `syncActor`, `SharedCaches` + L1, checkpoint v2. |  `w.npcs.*` indexation strongly suggests `slot < w.npcs.size()`. No `guests`/`freeGuests`, `exportTraveler`, `importTraveler`, `returnHome`, `setTravelGoal`. |
| `ResidentDistrict` | Multiregionality (`society-regions` v1), `PrepPool`, `bgWave`, bilateral bodies, saves v5. | `locate(id)` hard-thinking `idOffset + localId`.  v1 Manifest Does Not Describe `name` and Joints `links`. No macrograph, `activeJourneys`, `inTransit`, `flushBorders`. |
| Test setup (`testbench_society_export.cpp`) | `society status`, `society resident`, `society nearby`, `society bodies`. | No command to run interregional transition (`society travel <id> <region> [point]`) and the `region` field in `society resident`. |

## 4. Implementation plan and acceptance

1. **The core `society-core`** ([`society.h`](../../../Jivat/common/society/society.h), [`core.h`](../../../Jivat/common/society/core.h), [`sim.cpp`](../../../Jivat/common/society/sim.cpp), [`decide.cpp`](../../../Jivat/common/society/decide.cpp), [`snapshot.cpp`](../../../Jivat/common/society/snapshot.cpp)):
   - `State::guests` + `State::freeGuests` (0 B, when there are no guests), single helpers access the slot profile (native vs guest).
   - `Society::setTravelGoal(Sim&, uint32_t slot, uint32_t point)` — direct the resident to a border point or target in the current region (with the release of old armor and walking on the graph).
   - `Society::exportTraveler(Sim&, uint32_t slot) -> Traveler` — remove the needs for `now`, free up reservations, deactivate the slot (guest slot return to the slot `freeGuests`).
   - `Society::importTraveler(Sim&, const Traveler&) -> uint32_t slot` — to allocate/reuse a guest slot in the target region, transfer needs and start moving to `goalPoint` with full participation in the solutions/armor of the target region.
   - `Society::returnHome(Sim&, uint32_t nativeSlot, uint32_t entryPoint, const Traveler&)` — return the native to his original slot without doubles.
   - Checkpoint `Society::serialize` v3 (reads v1–v2 unchanged;  `guests.empty()` - without extra bytes).
2. **District `ResidentDistrict`** ([`residentdistrict.h`](../../../Jivat/common/world/residentdistrict.h), [`residentdistrict.cpp`](../../../Jivat/common/world/residentdistrict.cpp)):
   -  `society-regions` v2 (`name` for regions + `links: [{from, from_point, to, to_point, transit_sec, bidirectional}]`; v1 works as before).
   - Stable `ResidentId` with sparse `migrated` (`residentId -> {regionIdx, localSlot}`) rollover table and reverse `guestResidentId` guest slots map in the region; `locate(id)` and `homeLocate(id)`.
   - Macro router (`shortestPathRegions`), `travel(id, targetRegion, targetPoint)`, `activeJourneys`, `inTransit`, deterministic `flushBorders(now)`.
   -  `ResidentDistrict` v6 save (reads v1–v5) `regionNames`, `links`, `migrated`, `activeJourneys`, `inTransit`.
   - Seamless work with bodies: the materialized body does not teleport when it reaches the boundary and is correctly synchronized when dematerialized.
3. **Acceptance:**
   -  `gothic-society-core-contract`: Export of a resident with a need from `Sim A` → import to `Sim B` (checking the safety of needs, movement, participation in `PlaceIndex` and teacher decisions in `B`)  `returnHome` return to `Sim A` ( `freeGuests` reuse check, no doubles) + serialization/deserialization of v3 checkpoint with active guests.
   -  `gothic-body-runner` (2–3 region with `links`, `society-regions` v2): A `id` resident goes `A → B → C → A`, preservation in the middle of transit (`IN_TRANSIT`) and after arrival in `B`, downloading v6 with matching `region`, `key`, coordinates and route, as well as materialization / dematerialization of the guest in the `B` region with the `society bodies 8`.

## 5. Implementation and verification results (2026-11-30)

1. **`gothic-society-core-contract`** (new [`society_travel_contract.cpp`](../../../Jivat/tests/society_travel_contract.cpp)): **passed 100%** (including all previous contracts):
   - `A → B`:  `T1` resident on `setTravelGoal` reached `BORDER_A`, exported (`exportTraveler`, native slot moved to `NeedInactive`), the teacher was imported by a guest to `Sim B` (`importTraveler`) where the teacher selected a real `BED_B` bed via `PlaceIndex` and restored sleep (`0.197 → 0.733`).
   - Checkpoint `Society::serialize` **v3** (with active guest in `B` and `travelGoals` + retired native slot in `A`): 2 hours of simulation after recovery matched byte-bytes on `place`, `mode`, `state` and `needLevel`.
   - `B → A`: guest export withdrew `BED_B` (`objectUse[0] == 0`) reservation and put the slot in `freeGuests`; the next guest reused the same slot (`guests.size() == 1`); `returnHome` awakened the native slot in `A` without duplicate (`guests.empty()`) with a transferred sleep, and the resident returned to his native routine `HOME_A`.
2. ** `gothic-body-runner` (lockstep, `NEWWORLD.ZEN`, 3 of `farm_a ↔ farm_b ↔ farm_c`, 6 003 Resident, Teacher + 7 Needs):**
   - `society travel 0 farm_c NW_CITY_WAY_TO_SHIP_FISCHER_02` launches 2-Hop Route `farm_a → farm_b` (`transit_sec: 120`) → `farm_c` (`transit_sec: 180`).
   - In the middle of the first transition (`now=29017`, `depart=28933`, `arrive=29053`): `society resident 0` gave `region: "farm_b"`, `in_transit: true`, `state: "IN_TRANSIT"`, `in_transit: 1` in `society status`.
   - **Save and load v6 in the middle of transit** (`session-travel-mid.sav`, loading `JIVAT_SOCIETY_DISTRICT`): after continuing on 65 real-world `0` (`a:BAU_904_BAUER#0`) arrived in `farm_c` at the same second (`began: 29481`) and the same coordinates (`[-8559.900391, -275.172302, -5758.299805]`) as in a continuous run without a save (`migrations: 2`, `in_transit: 0`).
   - **Materialization and dematerialization of the guest `farm_c`:** when the hero approaches `NW_CITY_WAY_TO_SHIP_FISCHER_02` with `society bodies 8` `society nearby` found the guest (`nearest: 0`), the pool lifted the bodies (`active_bodies: 8`, `native_npcs: 1053 → 1061`), and after leaving for the tower Xardas returned all the bodies back (`active_bodies: 0`, `materialized: 8`, `dematerialized: 8`, `native_npcs: 1053`).
   - **Return home (`society travel 0 farm_a`):** passed back `farm_c → farm_b → farm_a` (`migrations: 4`, `in_transit: 0`), returned to his native `farm_a` slot and went to his native routine `NW_BIGFARM_KITCHEN_09`.
3. **Repository fences:** `scripts/debt.py check --base origin/main` — purely; `scripts/engine_layers.py check --base origin/main` — 0 newer; `scripts/check.py run` — 51 pass.
