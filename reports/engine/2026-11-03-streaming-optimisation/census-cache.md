# Cash of the census of placed items — 2026-11-04

The 2 line of the list "Where to look for a win" in [streaming-base](baseline.md#placed-items-by-chunk-additional-ryzen-runs):  placed items NEWWORLD at Ryzen — 848,6 ms of which the census (`placedItemCensus`) — 586 ms. In the unchanging world and subjects, the census gives the same result. It is now in a derivative cache next to `.collision` and `.wayheights`.

## Work completed

-  `<JIVAT_BASE_CACHE>/derived/<отпечаток базы>/<WORLD>.placed-census` file stores census result: by writing to candidate with all `PlacedItemCensusEntry` (float bitwise). Code — `common/physics/placedcensuscache.*`. Agreements are the same as collision cache: path and verification of the world name, SHA-256 identity, CRC32 content, writing via temp + rename, empty or inaccessible root – work without cache.
- Key: base, world and content fingerprint (`Resources::wayHeightInputs`, like `.collision`), flags `cloth`, `movable_vobs`, `static_collision_split`, `furniture_parts`, `item_hulls`, `placed_items`, `destruction`, constant `PlacedCensusCache::RulesVersion`,  Jolt, ABI and byte order. This includes the print `DynamicWorld::placedItemCensusInputs`. It counts by what the census actually reads: every candidate has a ZEN-ID, instance, visual, quequest, category, matrix and AABB of the body and form of Jolt via `SaveWithChildren` (general shells are written once). Plus every movable vob: visual, class, tolerance, ZEN-ID, initial posture, body shape, category and posture of each query mesh. Body shape is necessary because the component parts of the furniture (`JIVAT_CONVEX_PARTS`) are not included in the imprint of the base. The version in the file header separates the "version miss" from the entry "miss".
- **The key is one to the world, not the object.** The decision on the subject depends on the neighbors: reliance on another Item (`supportItemIndex`), symmetrical depth of the pair, exclusion on the `on_excluded` chain to a fixed point. So the key for one item is wrong, and the key for "the item and its neighbors" would require the same Jolt queries that we want to avoid doing. The main thing is that the census always follows the initial ZEN poses before the save is loaded: `WorldObjects::load` only then clears `itemArr` and binds the save items on the same page ZEN-ID. So a save with items taken away or shifted gives the census exactly the same inputs as a new start, and reads the same file. The key on the subject wouldn't give a save anything.
- Only requests are allowed when hit (`placement_queries`). Temporary bodies and their removal remain: the same shells are built and cached, the same order of loading. A miss, another version, or damage silently recounts the census and writes one line `placed item census cache: miss (<absent|version|inputs|corrupt>), recomputed N items`. Getting hit writes `hit, N items`.
- Probe: in `placed_items` line, field `census=<off|cache|absent|version|inputs|corrupt>`, separate line `[loadprobe-placed-census] status items key_ms read_ms build_ms write_ms check_ms`. Separate – because Tempest crops the log line in 255 bytes.
- `JIVAT_PLACED_CENSUS_CACHE=0` — non-reading. `JIVAT_PLACED_CENSUS_CHECK=1` when hit, considers the census also live and compares each field of each subject bitwise. When different, he writes a line on the subject and on the field (`cached=… live=…`, float with bits), the `FAILED` string and interrupts the process through the `abort`. Stand, probe or e2e fall.
- Census rules, subject physics, download order and save format did not change.

## Conditions

Ryzen 3950X / RTX 3080, `scripts/loadprobe.sh ryzen orig:NEWWORLD:par` → `gq quiet`, original (`JIVAT_CONTENT=`, `JIVAT_TEXTURES=`), `032e902a…b14b` base locally (`JIVAT_BASE`), derivative caches isolated in `/home/kaifaty/gothic-ai/census-cache/cache`. `.collision`  `.wayheights` is warm at all points ( `prep` warming), so only the census changes. Order - off, cold, warm five times in a row; before cold file `.placed-census` remove. Median [ minimum-maximum ], n=5 in each group LA1 - at the beginning of the session. Load — `session_begin` → `session_end`.

## Ryzen, fresh-start NEWWORLD

| | off (cache off) | cold (no file) | warm (file is) |
|---|---|---|---|
| LA1 | 2,51 [2,18–3,61] | 2,19 [1,82–3,53] | 3,19 [2,45–3,80] |
| Stage placed items, ms | 847,9 [843,4–862,3] | 865,9 [852,9–870,9] | **273,3 [270,5–277,2]** |
| Census (`placement_queries`), ms | 587,7 [585,7–595,2] | 593,5 [585,4–601,5] | **0** |
| Physics preparation, MS | 248,4 [245,9–258,9] | 250,2 [248,0–252,3] | 252,8 [250,3–254,3] |
| Residue (`other`: key, reading, writing), MS | 0,3 [0,3–0,3] | 8,1 [8,1–8,3] | 8,1 [7,9–15,7] |
| — print of entrances and key, MS | — | 6,69 [6,67–6,77] | 6,68 [6,65–6,85] |
| — file reading, MS | — | 0,01 (no file) | 0,94 [0,89–8,82] |
| — file recording, MS | — | 1,18 [1,15–1,20] | — |
| Load, with | 6,38 [6,32–6,47] | 6,36 [6,31–6,43] | **5,78 [5,72–5,92]** |
| Allowed items | 227 from 2331 | 227 | 227 |

Warm saves **574,6 ms** stage (median off − warm) and **0,60 with** loading. Cold more expensive off on 18 ms: 6,7 ms print, 1,2 ms record, the rest - scattering of requests.  8,8 ms Reading Emission – One Start (warm-3), the rest 0,89–0,96. Lines — [census-cache.csv](census-cache.csv).

 NEWWORLD — **231 537 byte** (2331 record, ~99 byte per record);  `.collision` — 31 433 480 byte.

## Ryzen, save

Saving - `session-placed-items.sav` booth `placed-items` (NEWWORLD, 10 071 510 byte) objects moved by passing, arrow and push of the table. `scripts/bench.sh loadprobe-idle` with `SAVE=…`, `gq quiet`, same isolated cache. One launch n=1, the spread is not estimated. In the way of downloading the save probe does not write `session_begin`/`session_end` and LA1; instead of load, the time taken to `world_end` from the first probe mark is.

| | cold (no file) | warm | warm + reconciliation |
|---|---|---|---|
| Cache status | `absent`, recorded 2331 | `cache` | `cache`, reconciliation passed |
| Stage placed items, ms | 888,8 | **272,2** | 881,9 (cross-reference) |
| Census (`placement_queries`), ms | 608,9 | **0** | 592,3 |
| Physics preparation, MS | 251,2 | 251,8 | 253,0 |
| Key/read/write, ms | 15,40 / 0,01 / 1,19 | 6,89 / 1,27 / — | 6,85 / 0,93 / — |
| To `world_end`, ms | 3826,1 | **3115,1** | 3747,9 |

 warm saves **616,6 ms** stage and **711 ms** for the rest of the world. Saves read the same file as the new start because the census is in postures ZEN.

## Equivalence

- **New start, reconciliation mode:** `JIVAT_PLACED_CENSUS_CHECK=1`, probe NEWWORLD warm-cache — `hit, 2331 items`, `check: passed, 2331 items identical`, exit 0.
- **`load_rewind` check-in** (isolated cache, file deleted before launch:)new start - `miss (absent), recomputed 2331 items`, 1,19 ms. Download 7 — `hit, 2331 items`, `check: passed, 2331 items identical` (live census when 592,1 ms). Scenario – 4 checks, 0 failures, exit 0.
- **Bodies and their sleep:**  `placed-items-census` (NEWWORLD, 126 sections on 12 m ≥300 of native steps per step) with `JIVAT_PLACED_CENSUS_CACHE=0` and warm cache. `placed-items-census.jsonl` (2331 line) coincided by chance. All 227 lines of `placed-items-probe.jsonl` are matched in all fields `sleeping` 226/226, `native_steps`, `max_shift_cm`/`final_shift_cm` bit, contacts NPC. All 129 events matched except for the world load time: `world_load_ms` 3998,7 → 3323,3 ms. Summary of the sample in both: 216 from 227 is less than 5 cm, maximum 45,282 cm.
- **Saving with shifted objects, reconciliation mode:** `session-placed-items.sav` → `hit, 2331 items`, `check: passed, 2331 items identical`, exit 0.
- **Test setup `placed-items`** (numerical test bench of step 5 stage 8; e2e-there is no script for) it, the line is over `ragdoll arena failed: placed Item owned table preparation requires admitted owned and excluded authored Items on one native table`, exit 1. Pure `main` (`9a72c18c3`, temporary worktree, census cache missing) falls in the same step with the same text, exit 1. So it's not because of this edit. All 13 events of `placed_items_*` before the failure matched `main`, except for the size of the save archive (`bytes`). `placed-items-census.jsonl` the twigs and `main` matched by byte.

## Mac

Admission - `pgrep -x Gothic2Notr` is empty and LA1 ≤8. For **1809 with** waiting (60 shots once in 30 s, [census-mac-windows.csv](census-mac-windows.csv)) there was no suitable window: no games, LA1 **10,55–132,95**. Game measurements Mac — n=0;  Mac ≤4 with this work is not verified.

## Next steps

After cache, the stage on 92% is the preparation of temporary bodies (252,8 ms from 273,3). When hit, these bodies are needed only to remove the imprint of the shape and immediately remove the body. The next candidate is not to create temporary Jolt bodies when hit and build only shells (the key already holds their shape). Then the stage will be reduced to about the time of the shells. This changes the order of the loading, so this edit is not done. Done 2026-11-05: [census-bodies.md](census-bodies.md).

## Data

[census-cache.csv](census-cache.csv) — 16 line (prep, off/cold/warm ×5). Saving lines - in the table above. Raw journals - `/mnt/shared/gothic-ai/census-cache/raw/`: `series/` (probe), `bench-{off,warm}`, `check-fresh`, `e2e-check`, `placed-items`, `placed-items-main`, `save-{cold,warm,check}` (same save).
