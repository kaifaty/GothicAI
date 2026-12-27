# Getting into the census cache without temporary bodies — 2026-11-05

Next step after [census-caches](census-cache.md#next-steps). There, when hit, the placed items NEWWORLD stage on Ryzen cost 273,3 ms. Of these, 252,8 ms went to the preparation of temporary bodies, which are needed only for census requests, and when requests are received, there are no requests.

## Work completed

- **Bodies are created only for live census.** This is a miss, off cache (`JIVAT_PLACED_CENSUS_CACHE=0`) and reconciliation (`JIVAT_PLACED_CENSUS_CHECK=1`). Then the way is the same: body for each candidate, census, removal of bodies in order of candidates.
- **The key without bodies.** `placedItemCensusInputs` he no longer reads the body of the candidates. For each candidate, what his body is built of (`addDynamicObj`) is hashed: the Item matrix, his material (`ItemMaterial`) and the `bboxMesh` mesh. The initial shell vertices (`ProtoMesh::appendItemVertices`) are hashed once on visual in the upper case as a shell cache key. Moving vob hashing as before. Now the body building code itself (`itemHullShape`, `addDynamicObj`, `CollisionWorld::addBody`) does not fall into the key. So his editing, changing the body at the same inputs, raises `PlacedCensusCache::RulesVersion` -- now he's doing it 2. This is a recorded debt [#904](https://github.com/kaifaty/GothicAI/issues/904): outdated cache after such editing catches only `JIVAT_PLACED_CENSUS_CHECK`.  1 files miss `version` and are counted once. The key is considered faster 4,8 ps vs. former 6,7because the shapes Jolt no longer serialized.
- **Side effects of temporary bodies** and how each one is saved when hit:

| Temporary body effects | Who depends on him | When hit |
|---|---|---|
| Download the mix (`proto`) if it is not already available | body Item later, key | Save: `Item::physicsProto()` loads the messes the same way, for all candidates |
|  `itemHullShape` shells in cache `DynamicWorld` (153 visual) | the bodies of Item allowed near the hero, abandoned Item | They are built only for 77 visual from 227 admitted: their bodies `tickPlacedItems` creates next to the hero, up to 4 per frame, and the shell should not be built in the frame. Shells of excluded items when hit are not built; Item with this visual, discarded later, will build a shell when creating a body (~1,5 ms once per body visual) |
| ID  Jolt: 2331 is issued and returned to the list of free (LIFO, sequence number +1) | all bodies created later: Jolt sorts `BodyID` contacts (`SortContacts`) and active bodies |  `CollisionWorld::cycleBodyIds(n)` creates and removes n empty static stub bodies (1 sphere cm) in the same order.  broadphase is not included, `n` is the number of candidates with a mesh. 0,34 ms |
|  broadphase nodes from adding and removing bodies | collision-pair | Not saved and not needed: `CROSS_PLATFORM_DETERMINISTIC` Jolt arranges contacts itself (key and `BodyID`), the order of broadphase pairs does not affect the result. This is confirmed by the test benchs below |
| `invalidateVobIndex` |  vob search by index | Save: One call at the end |
| `CollisionWorld::bodies`/`rigid`, active bodies, mass, `setItem`, sleep | — | Temporary bodies are removed at the end of the step in both ways: after the step, the bodies placed in Item do not have, they create `tickPlacedItems` |
| `placedAllowed`, `validation`, linkage Item with ZEN-ID | `tickPlacedItems`, save | No changes: taken from the census |

- **Body-level comparison** (`WorldObjects::physicsDigest`). Three SHA-256:
  -  Jolt: ID with sequence number, type of motion, layer, sensor, activity, complete shape geometry via `SaveWithChildren` (common shapes once as in `placedItemCensusInputs`), posture, AABB and speed in (kinematic shapes without posture and speeds);
  - according to the owners of mobile vob: ZEN-ID, visual, `broken`, ID body and query-body;
  - for each Item of the world with the body: index, instance, ZEN-ID, ID of the body, sleep, matrix.

  The `placed-items census` booth command and the end of `placed-items probe` add a line to the `placed-items-digest.jsonl`. `JIVAT_PLACED_CENSUS_DIGEST=1` writes the same prints to the journal immediately after the save is restored, at the end of `World::load` before the first tick.
- **The name of the world in the file - in the upper case.** Save calls the world `newworld.zen`, a new start — `NEWWORLD.ZEN`. On Linux, this gave two files (`newworld.placed-census` and `NEWWORLD.placed-census`) and an unnecessary miss. Now `PlacedCensusCache` brings the name to the upper case both on the way and in the identity. New Start Files (`NEWWORLD`) are still valid.  `censusCache` Contract Verifies that the `contract` Key Reads the Key File `CONTRACT`.
- The `physics_prepare` counter now counts candidates and bodies separately on the live track `count=4662` (2331 + 2331), when hit – `2558` (2331 + 227 shells). Time is the same in meaning: preparation without native body.

## Conditions

Ryzen 3950X / RTX 3080, `scripts/loadprobe.sh ryzen orig:NEWWORLD:par` → `gq quiet`, original (`JIVAT_CONTENT=`, `JIVAT_TEXTURES=`). Base – `032e902a…b14b` from local cache (`JIVAT_BASE`). Derivative caches isolated in `/home/kaifaty/gothic-ai/census-bodies/cache`: run `prep` built `.collision` and `.wayheights`, then they are warm everywhere. Order - five laps off, cold, warm; before cold file `.placed-census` remove. median [minimum], n=5 in each group. LA1 — `[loadprobe-host] load_1` early, load — `session_begin` → `session_end`.

## Ryzen, fresh-start NEWWORLD

| | off (cache off) | cold (no file) | warm (file is) |
|---|---|---|---|
| LA1 | 3,48 [3,10–6,89] | 3,55 [2,93–4,12] | 3,32 [1,97–4,02] |
| Stage placed items, ms | 861,1 [857,5–878,5] | 865,4 [860,1–880,2] | **124,0 [120,9–131,7]** |
| Census (`placement_queries`), ms | 602,3 [595,8–606,0] | 593,8 [589,0–601,3] | 0 |
| Physics preparation (`physics_prepare`), MS | 251,2 [246,9–263,6] | 251,6 [249,6–260,6] | **117,3 [114,5–119,5]** |
| Creation of native body, ms | 2,89 [2,79–3,18] | 3,00 [2,86–3,15] | 0 |
| Removal of bodies/ ID cycle upon hit, MS | 8,42 [7,51–8,90] | 8,66 [7,53–9,56] | **0,34 [0,32–0,38]** |
| Residue (`other`: key, reading, writing), MS | 0,34 [0,32–0,36] | 6,43 [6,32–6,56] | 6,08 [5,97–14,04] |
| — print of entrances and key, MS | — | 4,88 [4,75–5,04] | 4,84 [4,74–4,88] |
| — file reading, MS | — | 0,01 (no file) | 0,89 [0,86–8,93] |
| — file recording, MS | — | 1,17 [1,16–1,20] | — |
| Load, with | 5,25 [5,00–5,73] | 5,08 [5,04–5,73] | **4,68 [4,28–4,99]** |
| Allowed items | 227 from 2331 | 227 | 227 |

Warm saves **737 ms** stages against off (median) and **149 ms** against the previous warm 273,3 ms from [census-cache.md](census-cache.md). Load during this time, it became shorter and off (6,38 → 5,25 s) due to other edits `main`, this is why it is only compared in the series: off − warm = 0,57 s The residue of the stage upon hitting is the 77 shells of the visual (~1,5 ms each; on the live track 153 visual give ~251)ms, key 4,8 ms and reading 0,9 ms.  8,9 ms Reading Ejection – One Start (warm-2), the remaining 0,86–1,04 ms; the same single release was in the last series. Lines — [census-bodies.csv](census-bodies.csv).

## Ryzen, save

Save is the same `session-placed-items.sav` test bench `placed-items` (NEWWORLD, 10 071 510 bytes) `scripts/bench.sh loadprobe-idle` with `SAVE=…`, `gq quiet`, same isolated cache. One launch n=1, the spread is not estimated. Time - up to `world_end` from the first tag of the probe.

| | cold (no file) | warm | warm + reconciliation |
|---|---|---|---|
| Cache status | `absent`, recorded 2331 | `cache` | `cache`, reconciliation passed |
| Stage placed items, ms | 861,5 | **121,7** | 884,1 (cross-reference) |
| Census (`placement_queries`), ms | 593,7 | **0** | 587,3 |
| Physics preparation, MS | 250,5 | 115,4 | 262,8 |
| Removal of bodies/cycle ID, ms | 8,02 | 0,30 | 7,44 |
| Key/read/write, ms | 4,69 / 0,01 / 1,18 | 4,84 / 0,89 / — | 4,67 / 0,86 / — |
| To `world_end`, ms | 2537,0 | **1766,4** | 2514,0 |

## Equivalence

- **Test setup `placed-items-census`** (NEWWORLD, 126 areas of 12 m, ≥300 native steps for each) with `JIVAT_PLACED_CENSUS_CACHE=0` and with warm cache.  `placed-items-census.jsonl` (2331 string, `sha256 bbc63a23…`), `placed-items-probe.jsonl` (227 lines `3da79ec6…`) and `placed-items-digest.jsonl` (`37456d55…`, first version of the print - without the geometry of shapes and owners). In digest after the 7730 census, Jolt, 4 spaced Item with the body; after a 7824 sample of the body. ID, the postures, sleep and speed of all bodies coincided, including those created after the step.  141 events differ only from `classification_ms` and `world_load_ms` (848,0 → 129,5 ms and 2450,7 → 1733,8 ms).
- ** ID cycle is needed.** Control run: same test bench on hits, but in assembly without `cycleBodyIds` call (temporary worktree, removed). `placed-items-census.jsonl`  `bodies_sha256` is different immediately after the census (`84f485c0…` vs. `8874c494…`), with the same number of bodies 7730.  `placed-items-probe.jsonl` 29 from 227 subjects settled differently, differing 57 fields ZEN 25565 moved to 0,644 → 0,673 cm ZEN 25345 – on 1,434 → 1,433 cm. So others `BodyID` change the order of the solver Joltand with a cycle ID it's the same.
- **Geometry of shapes** (replay; the same body, a series of time was not reshooted). Stand `placed-items-census` off/warm: `placed-items-census.jsonl` (`bbc63a23…`), `placed-items-probe.jsonl` (`3da79ec6…`) and `placed-items-digest.jsonl` (`0e5ffa5e…`) coincided. After the census: 7730 bodies (`758c3066…`), 917 Motile vob (`1b153e76…`), 4 Item with body (`88b212cb…`). After the test, the body's 7824  (`fda87ce5…`).
- **Recovery of the save without reconciliation, off against warm.** Used saved 7 `load_rewind` (10 125 338 byte, written in the script on this branch) and for control `session-placed-items.sav`. Each one is loaded through `loadprobe-idle` with `JIVAT_PLACED_CENSUS_DIGEST=1`once with `JIVAT_PLACED_CENSUS_CACHE=0`, once on a warm cache (`hit, 2331 items`without `CHECK`). The fingerprint at the end of `World::load` matched completely:

| Save | Bodies Jolt | Mobility vob (owners) | Item body-bound |
|---|---|---|---|
| slot 7 `load_rewind` | 7702, `ec04fb8b…` | 917, `1b153e76…` | 0 |
| `session-placed-items.sav` | 7702, `a2735acd…` | 917, `1b153e76…` | 0 |

  Body prints from two saves are different: the table test bench is shifted. So the print sees the restored state. At the time of recovery, no Item owns the body in either way: the related spaced objects enter the world as dormant objects without a body, the body creates a `tickPlacedItems` next to the hero. Body ownership Item compares the test bench above (4 body after census, 227 per sample). Warm hit save with `newworld` world reads `NEWWORLD` file: this checks register fix.
- **Reconciliation at a new start:** `JIVAT_PLACED_CENSUS_CHECK=1`, probe NEWWORLD warm-cache — `hit, 2331 items`, `check: passed, 2331 items identical`, exit 0.
- **Saving reconciliation** (`session-placed-items.sav`): `hit`, `check: passed, 2331 items identical`, exit 0.
- **`load_rewind` check-in** (isolated cache, file deleted before launch). New start — `miss (absent), recomputed 2331 items`. Download the 7 — `hit` and `check: passed, 2331 items identical`. Scenario – 4 checks, 0 failures, exit 0.
- **`load_rewind` how** (`SCENARIO=load_rewind scripts/ryzen.sh e2e`,  e2e folder)cache: The new start was a 1 version file, so `miss (version), recomputed 2331 items`. Loading slot - real hit without reconciliation, `hit, 2331 items`, stage 192,3 ms. 4 check, 0 failures, exit 0. After editing the review (print, name register) e2e did not repeat: repeated standing in the Ryzen queue for batch applications longer than 10 minutes and was removed. The path of getting out of the save with the world `newworld` on the new code is checked by the recovery runs above.
- **Test setup `placed-items`** (numerical test bench of step 5 of step 8) red on `main`  [#851](https://github.com/kaifaty/GothicAI/issues/851). Off and warm branches both fall at the same pitch: `ragdoll arena failed: placed Item owned table preparation requires admitted owned and excluded authored Items on one native table`, exit 1. Before the failure, all 14 events of `placed_items_*` coincided between off and off warm; it's only `classification_ms`, `world_load_ms` and save archive size (`bytes` 10 071 943 / 10 072 700as in #850). The sleeves are compared to the sleeves `main` from #850 (`9a72c18c3`): `placed-items-census.jsonl` coincided by byte, 13 shared events - with the same three exceptions. New `placed_items_digest` event in both runs of the branch is the same. So the edit doesn't change the output of the test bench before the failure.

## Mac

Admission - `pgrep -fl Gothic2Notr` is empty and LA1 ≤8. During work LA1 on Mac was 230–695So the game measurements Mac never-started (n=0). Mac I just built the game (`engine-targets.sh`, Apple clang, no errors).

## Next steps

The next step, not this PR: store the shells in a derivative cache. From 124 ms stage when hit by ~110 ms - construction of 77 shells of approved visual. They can be stored in a derivative cache next to the census result: Jolt can `SaveBinaryState`/`sRestoreFromBinaryState` for the data `ConvexHullShape`. Then the hit will cost about 10 ms, and the hash of the builder’s output will close the debt [#904](https://github.com/kaifaty/GothicAI/issues/904). Another way is to build shells lazily at the first awakening. But then, when the hero approaches, the frame will get to 4 × 1,5 ms, so here he is not selected.

## Data

[census-bodies.csv](census-bodies.csv) — 17 line (prep, off/cold/warm ×5, check-1). Raw Journals - `/mnt/shared/gothic-ai/census-bodies/raw/`: `series/` (probe) `bench/` (`census-{off,warm}`, `census-warm-noid2` without ID, `census-warm-noid` - his failed attempt at miss, `save-{cold,warm,check}`, `items-{off,warm}`, after the revue `census-{off2,warm2}`, `restore-{off,warm}` (slot 7 `load_rewind`He's a `load_rewind_slot7.sav`), `restore2-{off,warm}`), `e2e-check/`, `e2e-plain/`.
