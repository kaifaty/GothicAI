# Autonomous interregional trips of residents to `ResidentDistrict`

30 november 2026. Continuation [interregional travel](inter-region-travel.md). Manual transition `society travel` (`A → B → C → A`, `flushBorders`, `freeGuests`, v6 save) already in `main`, but the trips are manually run a Current `flushBorders` and `hasTraveler` `advance()` have a O(R × M), fitful 100k–1M resident.

## 1. Reference and target numbers

| Parameter | Reference/acceptance criterion |
|---|---|
| Migration flow | 0,1–1 % population at game hour (~5 000 departures/h at 0,5%/h on 1M = ~1,4/game with). |
| Memory for the planner | **0 B** on inactive resident; ~64 B on `(правило × регион)` + ~225 B on active guests only (`guests` + reuse `freeGuests`). |
|  `flushBorders()` price on the main stream | **≤ 0,10 ms** (`max_border_ns`) on 10k / 100k / 1M migration-prone. |
|  `23:00:20` shifts during migration | `publish_ns ≤ 0,25 мс`, `wait_ns = 0`, `missed_deadlines = 0`: autonomous shipments do not reset the image of the region prepared in `PrepPool`. |
| Determinism and preservation |  `ResidentDistrict` **v7** save (with reading v1–v6): Repeat and load in the middle of the journey/stay give the same meters and the states of the inhabitants. |

## 2. Traps and bottlenecks in current code

In a parsing [`residentdistrict.cpp`](../../../Jivat/common/world/residentdistrict.cpp):

1. **O(R × M)  `hasTraveler` check in `advance()` (line 1383–1391).** Every step of the way for each `R` all regions have moved `M` record `activeJourneys`The presence of a traveling traveler turned off the background wave `bgWave` regionwide. *Solution:* the region stays on the main stream only when it really has expired the term of crossing the border (`borderDue <= now`); the passengers in the middle of the road are counted in parallel in the `bgWave`.
2. **Linear bypass in `flushBorders()` and repeated `collectMassArrivals()`.** The current `flushBorders()` bypasses all `activeJourneys` and `inTransit` on each tick and calls `collectMassArrivals()` (for each traveler separately). *Solution:* three min indexes (`borderDue`, `transitDue`, `returnDue`) with difficulty O(log M) and batch update of affected regions once per round.
3. **O(V × E) Dijkstra in `shortestLinkPath()`.**  500 regions with 1 000 links linear scan `links` each top gives 500 000 iterations to the route. *Solution:* contiguity-list `linksFrom` → O((V + E) log V).
4. **Resetting `PrepPool` before a mass shift `23:00:20`.** Autonomous sending inside the `PrepareLead` (300 game c) would reset the prepared shot. *Solution:* autonomous stream delays sending for `r.due + 1` if the region is already preparing or ready a picture `PrepPool`.

## 3. Architecture

- **Module allocation:** internal structures (`WorldTemplate`, `Timeline`, `Region`, `BgWave`, `PrepPool`) is carried out in [`residentdistrict_internal.h`](../../../Jivat/common/world/residentdistrict_internal.h) and the routing logic O(log M) `flushBorders` and autonomous migration – to [`residentdistrict_travel.cpp`](../../../Jivat/common/world/residentdistrict_travel.cpp) (reduces hot `residentdistrict.cpp`).
- ** `society-regions` v2 (Manifest backwards compatible):**
  - optional `"link_topology": {"kind": "ring"|"grid", "point": "...", "transit_sec": 120}` block for generating connections in dozens and hundreds of regions;
  - optional `"migrations"`: `from` (name or `"*"`), `to` (name `"*"` or Empty – Deterministic `linksFrom`), `to_point`, `prefix` (Filter by Name/Guild, e.g. `"BAU_"`), `rate_per_hour`, `dwell_min`, `dwell_max`, `min_hour`, `max_hour`, `max_away_pct`.
  -  `society migrate <rate_per_hour> [dwell_min]` bench command to quickly enable migration in scenarios.
- **Trip cycle:** flow `MigrationStream` (with his own `SplitMix64` RNG) by `migrationDue` choose a free living resident without  `startTravelInternal` → crossing the borders on `borderDue`/`transitDue` → upon arrival, the guest lives in the city of Kyodo target region (teacher and `PlaceIndex`) `returnDue` time-limit `now + dwell` after expiration `dwell` the resident automatically goes back to his native region and wakes up in his native slot through the `Society::returnHome()`.
- **Save v7** retains `streams`, `returnDue`, `autoDepartures`, `autoReturns` and `returnDwellSec`/`streamIndex`  `JourneyPlan`;  v1–v6 is read unchanged.

## 4. Acceptance procedure

1. **Functional cycle and save v7 (3 of the `farm_a ↔ farm_b ↔ farm_c`, 6 003 Resident, Teacher + 7 Needs):** autonomous departures (`auto_departures > 0`), border crossings (`migrations > 0`), staying in a foreign region and automatic home return (`auto_returns > 0`), plus exact matching when saving/downloading v7 in the middle of active migration.
2. **A ladder of scale 10k → 100k → 1M** (5 → 50 → 500 regions, `link_topology`, `rate_per_hour = 0.005`, passage through `23:00:20`): `max_border_ns ≤ 0,10 мс`, `publish_ns ≤ 0,25 мс`, `wait_ns = 0`, `missed_deadlines = 0`, stable RSS.
3. **Regression and guards:** `gothic-society-core-contract`, `debt.py check`, `engine_layers.py check`, `commit_identity.py check`, `check.py run`.

## 5. Implementation and measurement results (2026-11-30)

### Resolved problems on 100k–1M (on first measurement of the ladder)
1. **"Thundering herd" in `due + 1` clock-leap `set time`:** the initial transfer of all delayed dates by one second, `due + 1` collected hundreds of streams and arrivals per tick; added deterministic spread (`due + 1 + rng/id % 60`), resynchronization of `resyncMigrationStreams(now)` streams after clock jump and limits per tick (`MaxStreamFiresPerTick = 4`, `MaxAutoOpsPerTick = 8`).
2. **Synchronous waiting for `bgWave` and `prepared.wait()` on the main stream:** autonomous operations in `flushBorders` no longer cause `syncBgWave()` (if the region is in `inBgStep`, the record remains in line until the nearest `pollBgWave()`) and resetting of obsolete images `discardRegionPrepared` translating `future` in `retiredPreps` without `wait()`. On 1M, it reduced `max_border_ns` to **162,00 → 2,48 ms** (**65×**) total `total_border_ns` per 55 with **4 262,9 → 40,13 ms** (**106×**, mean **24,3 μx/frame**).

### Final audits
1. **`gothic-society-core-contract`** (Mac): **PASS** ( `society_travel_contract.cpp` and 7 days of the teacher).
2. **Functional cycle + save/load v7 (3 of the `farm_a ↔ farm_b ↔ farm_c`, 3 159 residents, teacher + 7 needs, 120 s):**
   - run-through: `auto_departures=148, migrations=30, auto_returns=2, in_transit=2, border_ns=18,1 мкс`;
   -  `v7` save loading in the middle of active migration (no `JIVAT_SOCIETY_DISTRICT`): `auto_departures=148, migrations=30, auto_returns=2, in_transit=2, border_ns=15,5 мкс` — **100% match-up**.
3. **A ladder of scale 10k → 100k → 1M** (`5 / 50 / 500`  `farm-2001`, `link_topology`, `rate_per_hour = 0.005`, `dwell = 60..120` min, teacher + 7 needs `22:50 → 23:02` through the mass shift `23:00:20`, ~1 650 frames, Mac):

| Step | Regions/streams | Departures/transitions/on the way | `border_ns` (setting.) | `max_border_ns` | `total_border_ns` (midframe) | `state_bytes` / resident | Peak RSS |
|---|---:|---:|---:|---:|---:|---:|---:|
| **10 005** | 5 / 5 | 8 / 4 / 1 | **0,0022 ms** (2,2 µs) | **0,0812 ms** | 0,323 ms (0,2 µs) | 222,1 B | 1,39 GiB |
| **100 050** | 50 / 50 | 75 / 37 / 10 | **0,0385 ms** (38,5 µs) | 0,2510 ms | 7,367 ms (4,5 µs) | 236,3 B | 1,52 GiB |
| **1 000 500** | 500 / 500 | 562 / 136 / 293 | **0,0665 ms** (66,5 µs) | 2,4829 ms | 40,132 ms (24,3 µs) | **196,3 B** | 2,46 GiB |

4. ** `society migrate` command and manual `society travel`:**  `society migrate 0.3 5 BAU_` + manual `society travel 0 farm_b` and shutdown `society migrate 0`.
