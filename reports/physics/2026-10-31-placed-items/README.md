#  Item spaced: physics, 8 stage, step 5

**PASS: gate sample with three accepted exceptions, functional ON/OFF, both cold cycles, old main save, Mac price and four Linux contracts.** Adjusted daughter pass Item bottom mover recovery of the catalogue: all **2331/2331** starting-point Item census and comparison available. Old main save restores all 2331 connections; new saves after beer selection retain all **2330/2330** recorded relationships in both cycles. No duplicates; position error during cold loading ≤**0,00007079 cm**. The rules of admission and trigger initialization have not changed.

## Sample with accepted exceptions

Reading the four worlds again gave **exit 0**: **636/660 (96,363636%)** shift <5 cm. All three exceptions are included in the. The initial maximum of **123,417038 cm** and **2 return** is maintained; exclusive maximum **74,7259445 cm**, returns **0**. No new simulation and new admission rules were added. The full 5130 table of candidates, causes, gaps and time of the census is saved below.

| Peace | ZEN-ID | Shift, cm | Returns | Accepted explanation |
|---|---:|---:|---:|---|
| NEWWORLD | 18261 | 123,417038 | 0 | Sloping the vial 12,6° |
| OLDWORLD | 1644 | 4,011675 | 1 | A thin long body passes through the support; back-step |
| ADDONWORLD | 6863 | 5,868164 | 1 | A thin long body passes through the support; back-step |

In the sample, [known-exceptions.csv](known-exceptions.csv) contained exactly these three lines. In the [slash-blade](../2026-10-31-thin-blades/README.md) branch, two swords are removed from the current file; recensus corrected yielded 637/660 (96,515%) and 0 returns. In that sample, reader excluded them only from a maximum of ≤1 m and zero returns; the excesses of others still give FAIL.

```bash
python3 scripts/placed_items_report.py \
  .bench/placed-items-rule3-census-{NEWWORLD,OLDWORLD,ADDONWORLD,DRAGONISLAND} \
  --known-exceptions reports/physics/2026-10-31-placed-items/known-exceptions.csv
```

## Functional ON/OFF — PASS

Ready-made training uses existing techniques of physical test benchs: removal of NPC within a radius of 20 m as in `item-wake`, checking the corridor at altitudes 20/100/170 see as in `furnitureWalk`, priority of ordinary food on the floor. Arrow aiming at the center of natives `collisionBounds`how `itemWakeBegin`and preserves the body already created by walking in OFF. Theft is checked on the native property of the room through `HeroDeed::snapshot`. Owners, flags and Item numbers are not rewritten. Thresholds of result not extended. Errors of individual final checks are recorded and subsequent independent actions are continued.

**Two processes, 2/2 exit 0, 10/10 final checks PASS.**  Mac uses the same starting point **NEWWORLD 17648**, `ItFo_Booze.3DS`: start **(30117,7461; 3143,26587; 29944,3223)**, target **(30117,7461; 3143,26587; 29584,3223)** cm. In both modes deleted 2 NPC. Actual pathways: `.bench/placed-items-food-on-clean/`, `.bench/placed-items-food-off/`.

| Verification | ON | OFF | Criterion |
|---|---:|---:|---|
| Time of passage | 1167 ms | 1200 ms | ≤2500 ms |
| Maximum lateral deviation | 8,171875 cm | 9,017578 cm | <25 cm |
| Shift Item during passage | 89,119537 cm | 97,084526 cm | ON >0,1 cm; OFF fixes the old one CharacterVirtual |
| Shift from the arrow | 21,698448 cm | 22,289209 cm | >0,1 cm in both modes |
| Tavern: table 15869 | 4 let-out | 4 shift | The "Dead Harpy Table", `NW_TAVERNE_IN_05` |
| Mixed table 21934 | 3 the allowed moved, the 2 excluded are immobile | 3 the 2 and the Excluded have moved | ON retains excluded; OFF - former awakening |
| Selection of shifted beer 21908 | Inventory 0 → 1 | Inventory 0 → 1 | Native selection, count=1 |
| Theft | 1 `take_item`, 3 witness, 3 of the recipient `PERC_ASSESSTHEFT` | Same thing | The reaction coincided |

A before/after comparison of ZEN-ID confirmed the immutability of instance, visual, owner, owner_guild, flags and count in **2330** remaining Item linked in each mode. Only the chosen ones are removed from the world **21908**.  ON/OFF 's start and goal matched exactly.

Table in tavern 15869 moved to **14,679341 / 14,532049 cm** (ON/OFF). It has 4 allowed by Item and no exceptions. Therefore, the real mixed 21934 table was separately tested: its shift **96,888969 / 11,788799 cm**. Shifted Item **21908 / ITFO_BEER** taken in room `S:LEOMAR_NW_CITY_INSIDEFLOOR_11`, **room_guild=3**; explicit owner/owner_guild remain 0. In both modes, **MIL_316_WAMBO, PAL_208_PALADIN, PAL_214_RITTER** witnesses, receivers of perception **11097, 11281, 11295**.

The former 4433 axe route remains a separate observation: without NPC, ON/OFF **2067/2233 ms** time, lateral deviation **64,962891/65,933594 cm**. Returning to the start after waiting didn't change that; before it was only vertical settling 0,024 cm. The engine and the behavior of the axe were not corrected. For a conventional test bench, a product is selected, as in other Item test benchs. The previous sight in visual `midPosition` and removal of the body in front of the arrow also proved to be inappropriate preparation; the final numbers are obtained with native boundaries and a preserved body.

First successful Food-ON replayed unchanged after discovered simultaneous start of someone else's game. The final control ON has **0 repetition**, exit 0 and the same numbers. The alien processes did not stop; no pictures or pictures were used.

## Savings – PASS after catalog correction

All three game runs are executed on Ryzen via `scripts/bench.sh placed-items-reload` and `gq`, each by a separate process, **3/3 exit 0**. The fresh catalog of each process contains **2331** starting-point Itemincluding **2839** bottom mover **2838**; census completed before using saved postures. Initial images taken at `initial_dt=0`, before the first native step. After 3 with a conventional simulation, each process saves a complete archive and is completed.

| Verification | Item worldly | Links during download → resaving | Cold-load posture |
|---|---:|---:|---|
| The first cycle of functional ON-save | 2460 | **2330 → 2330** | 7 shifted, 2323 unmoved; error ≤0,00007079 cm |
| The second cycle from the reconservation of the first | 2460 | **2330 → 2330** | Same ones 7 / 2323; error ≤0,00007079 cm |
| Old main save without a `/placed-items` | 2461 | **2331 → 2331** | All 2331 source is related; 130 others remained the same way |

The new archive only lacks the previously selected **21908** beer: therefore, 2330 links are the full expected set after selection, not the loss of the catalogue. Ordered unique pairs index → ZEN-ID are saved in both resaves. Binary instance, visual, owners, flags, count and other serialized properties are the same; there are no instance+ duplicates. The world version remains **55**, the **1**, size `/placed-items` — **18 670 byte** for 2330 connections **18 678 byte** for 2331. In the initial image, there are no bound bodies yet; then the proximity budget makes them sleepy.

The maximum binary comparison error for all three initial images is the **0,000070789 cm** position, the **0,00005 cm** (matrix rounding JSON). This is a comparison of the saved archive with the initial posture of the next process. After the usual 3 simulation, the **21913** cheese and **21914** soup on the previously shifted table continue to move: a maximum of **4,16659 cm** in the first cycle and **2,57645 cm** in the second. Their cold initial poses pass the same tolerance; the remaining **2328** matrices of the Item -related between the input archive and the resave of each cycle are bitwise matched.

Old main save from **11.10.2026**, **9 277 540 byte**, SHA-256 `c2852f4c009f23225e1c9c70f564ca36b4c12e8220736d1c72a1dbfce8d3372f` has no communication record. Comparison of instance and initial posture yielded **2331/2331**, including **2839 / instance 6845**; maximum difference from fresh ZEN posture **0,002287007 cm**, less than the tolerance of 0,01 cm. All 2461 records and properties are the same as the original archive; reconservation adds a full set of connections without backlashes.

Cause of the old `Unknown placed item save identity` eliminated narrowly `AbstractTrigger` still `Static`but `Vob::load` registers each child `oCItem` regardless of the inherited flags.  `Startup`/`Static` flags and trigger initializations were unchanged. The catalogue no longer loses **ZEN 2839**, the child **zCMover 2838 / EVT_TROLL_GRAVE_MOVER_01**. The new case in `placed_items_contract` shifts this Item before saving, checks the `/placed-items` record, then restores the communication, the previous verdict and the exact matrix when booting without taking takes. Shift eliminates accidental passage through the old matching in the original pose.

Data: `.bench/placed-items-food-on-clean/` → `.bench/placed-items-reload-fixed-1/` → `.bench/placed-items-reload-fixed-2/`; save-off — `.bench/placed-items-legacy-fixed/`. Full numerical reconciliation — `.bench/placed-items-checks/fixed-save-verification.json`, **exit 0**. Waiting for a window Ryzen: **81 / 1138 / 159 with**; the 20 limit was not exceeded. New simulation of four worlds did not start: accepted admission rules did not change.

##  Mac M1 Pro — PASS, three pairs

One scene: center **(32195,8027; 3442,37085; 771,210388)** cm, **45** source Item in 20 m, **6** allowed. Observer **(32195,8008; 3425,04053; 771,210388)** cm.  **640×360** window, fresh NEWWORLD, `RYZEN_CLEAN_IDLE_HOURS=0`, 301 native countdown after 2 warm-up (**903 regime**).

| Pair/order | OFF p95, ms | ON p95, ms | ON-OFF, ms | Worst frame of OFF/ON entry, MS | Download OFF/ON, ms |
|---|---:|---:|---:|---|---|
| 1, OFF → ON | 2,340959 | 1,394707 | −0,946252 | 34,602 / 32,007 | 3983,422 / 3994,782 |
| 2, ON → OFF | 3,628002 | 1,581916 | −2,046086 | 43,355 / 31,394 | 3810,339 / 4297,484 |
| 3, OFF → ON | 2,100749 | 1,402624 | −0,698125 | 33,431 / 30,725 | 3712,870 / 3482,456 |

**3/3 budget-wise:** in all ON p95 ≤2 ms and increase ≤+0,2 ms. In neither pair did both modes exceed 2 ms; no additional pair on pure main was required under the last condition of the user.

Maximum OFF/ON **7986/7963** bodies bound Item **29/6**; maximum of the bodies in the 0–2 entrance window **7959/7939**. Closeness budget abandoned **4 frame-making**: 6 bodies appear as **4  33 ms + 2 at 67 ms**then 0. It's confirmed by three runs on;  `item_wake` 's budget has not changed. Worst frame of the entire first OFF interval outside the entrance window — **1059,461 ms**; other full OFF maximums **43,355/33,431 ms**, ON **32,007/31,394/30,725 ms**. All footage retained in CSV.

Median download NEWWORLD with census: **OFF 3810,339 ms**, **ON 3994,782 ms**, difference **+184,443 ms**. Median of the census itself **OFF 708,627 /ON 717,022 ms**. Used `World::loadMilliseconds`; the census is also calculated in OFF for the subsequent toggle, so ON-OFF does not allocate its full total price.

Each pair is recorded with `uptime` and `pgrep -fl '[G]othic2Notr' || echo absent`; stranger's game expected. Load average before the first admission of pairs: **11,350 / 174,479 / 10,849**. Before the accepted processes, the 2 pairs are recorded **179,65 (ON) / 205,01 (OFF)**; the background load has changed between processes. For the 2 pair, the observation window took **2104 with**, including a pause for assembly and independent checks; there was no additional waiting after the resumption.  1 and 3 pairs waited for 12 to be released after **240 / 120 with** release. Our assemblies were not carried out at the price. One simultaneous start of someone else’s game in the ON pair 2 is detected, its own process is closed and the result is discarded; clean-up exit 0. After that, the process check continued during the launch, so as not to accept the imposed run.

Data: `.bench/placed-items-price-{1,2,3}-{on,off}/`, `placed-items-performance.csv` files and `events.jsonl`; preflight `.bench/placed-items-checks/price-pair-{1,2,3}-load.log`. All **6/6** accepted processes — exit 0. Images and species assessment were not carried out.

## Assembly and contracts — PASS

- **Mac:** `cmake --build Jivat/build --parallel 2 --target Gothic2Notr gothic-placed-items-contract`, exit 0; new contract separately **exit 0**, 2331 catalog/ 2461 world, communication and mover-child Item matrix recovered. Logs: `mac-mover-catalogue-build.log`, `gothic-placed-items-contract-mover-mac.log`.
- **Linux:** reassembled `vob.cpp`, `testbench.cpp`, `placed_items_contract.cpp`, library and all four native contracts; **4/4 exit 0**, general exit 0. Comparisons of `int32_t` with `Guild` in the test bench are clearly shown; `-Werror=sign-compare` no longer arises. Game build `Gothic2Notr` also passed before cold downloads, **exit 0**, 126 s
- Used the same configuration and `~/.codex/checks/gothic/engine-targets.sh` targets, via `gq quick` with **2 streams / 4 GiB**, `cmake --build ... --parallel 2`: `gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract gothic-placed-items-contract`.  `engine-targets-mover-catalogue.log` Log, **3ca98f540ea4** Application, Execution **198,334 with**, `oom_kill=0`.  16 and 6 GB requests cancelled prior to launch due to busy memory limit; helper and the applications of others didn't change.
- As before, external fracture cache is not available (`Destruction cache unavailable`); the previous section was missed and all four contracts were successfully completed. Complete regression has not started.
- **No mandatory inspections remain.** Three accepted sample exceptions are listed above; long, thin hulls remain a separate task. `docs/physics.md` unchanged.

The previous tables and the history of preparation are preserved below. They do not replace the total numbers above. In the end, the initial analysis of the three falls and [fall-traces.csv](fall-traces.csv); 15 finished-sample emissions — [outliers-rule3.csv](outliers-rule3.csv).

## History before the three exceptions

**NEEDS_DECISION.** After the adoption **2 cm penetration** and **`no_ground`** four-world repetition **636/660 (96,363636%)** shift <5 max **123,417038 cm**, **2 return**. The share passes ≥95%;  1 m limit and zero returns are not passed. Of the three items, only a bolt is excluded **NEWWORLD 5671**; both swords remain allowed with initial **1,003852 / 0,981992 cm** penetration and return again. Under the condition "no more passes – stop" functional checks, saves and the price of Mac were not launched. No new rules have been added beyond the adopted ones; PR not ready for merger.

All right **15** current developments >10 see listed in [outliers-rule3.csv](outliers-rule3.csv):world ZEN-ID, starting position, visual, maximum/final shift and admission conditions. The exact movement of these 15 objects was not separately removed; the conditions of support are not declared as a proven cause.

## Repeat after 2 decisions cm and `no_ground`

Penetration into statics, furniture or a neighboring Item **>2 cm** excludes an item with the same priority of causes. The gap to the foothold remains **4 cm**. `no_ground` goes after `irregular`, to `on_excluded`: for support `C_Object` / mobile furniture vertical beam  COM skips the selected support body and searches for landscape/another `C_Object` to the mark ** 5 m below the bottom point of the shape**. Landscape and reliance on Item this additional beam does not run;  Item chains take into account the exclusion of support through `on_excluded`.

### How many previous admissions excluded the threshold 2 cm

Comparison base: Census after `irregular`, up to the threshold of 2 cm and `no_ground`: **981** admitted Item. Comparing the same ZEN-ID; for DRAGONISLAND, the original sample did not contain unknown static slopes.

| Peace | Admitted earlier | New static | furniture | neighbour | Totally excluded the threshold of 2 cm | Allowed now |
|---|---:|---:|---:|---:|---:|---:|
| NEWWORLD | 426 | 173 | 18 | 8 | 199 | 227 |
| OLDWORLD | 229 | 38 | 0 | 6 | 44 | 185 |
| ADDONWORLD | 268 | 67 | 1 | 5 | 73 | 195 |
| DRAGONISLAND | 58 | 3 | 0 | 2 | 5 | 53 |
| **Totally** | **981** | **281** | **19** | **21** | **321** | **660** |

`no_ground` in these four censuses — **0**. Bolt on skeleton is eliminated earlier, as `neighbour` at 2,828779 cm; the rule of the earth is verified by a separate native contract on a static and mobile support over the void.

### Census of the Four Worlds

Times below filmed on Mac M1 Pro during tolerance check, **they are not a measurement of price ON/OFF**. Causes mutually exclusive; lower `rooted`/`slope`/`irregular` is explained by earlier `static` at a new threshold.

| Peace | Totally | quest | hangs | static | furniture | neighbour | rooted | slope | irregular | no_ground | on_excluded | Allowed | Check, Ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| NEWWORLD | 2331 | 77 | 380 | 1261 | 26 | 70 | 276 | 11 | 3 | 0 | 0 | 227 | 704.082 |
| OLDWORLD | 940 | 26 | 59 | 542 | 1 | 16 | 93 | 13 | 5 | 0 | 0 | 185 | 262.245 |
| ADDONWORLD | 1751 | 13 | 101 | 653 | 2 | 82 | 691 | 10 | 3 | 0 | 1 | 195 | 332.670 |
| DRAGONISLAND | 108 | 11 | 7 | 20 | 0 | 8 | 9 | 0 | 0 | 0 | 0 | 53 | 32.269 |
| **Totally** | **5130** | 127 | 547 | 2476 | 29 | 176 | 1069 | 34 | 11 | 0 | 1 | **660** | — |

| Peace | Gap 0–1 / 1–2 / 2–4 cm | Verified | <5 cm | Maximum, cm | Returns |
|---|---|---:|---:|---:|---:|
| NEWWORLD | 220 / 4 / 3 | 227 | 216 | 123.417038 | 0 |
| OLDWORLD | 181 / 3 / 1 | 185 | 179 | 34.853962 | 1 |
| ADDONWORLD | 191 / 3 / 1 | 195 | 188 | 74.725944 | 1 |
| DRAGONISLAND | 53 / 0 / 0 | 53 | 53 | 3.968770 | 0 |
| **Totally** | **645 / 10 / 5** | **660** | **636** | **123,417038** | **2** |

All right **660/660** admitted **300–301 home-step**less 5 s; **370 plot**. Reader considers posture before reset: ADDONWORLD 6863 has moved to 5,868164 cm, although the usual post-tic state hides this shift. NPC-contact is only observed with OLDWORLD 1861 (0,002238 cm); neither the maximum shift nor both returns are associated with NPC.

Maximum **NEWWORLD 18261**, `ItPo_Health_02.3ds`, ZEN **(26925,0293; 4403,98486; −3834,28955)** cm, **123,417038 cm**. Original support `NW_HARBOUR_CRATEBROKEN_01.MRM`, slope **12,633838°**, penetration **1,373902 cm**; the rules are in place to allow it.

### Repeat three diagnostic cases

| Peace / ZEN-ID | Source static / neighbour, cm | Verdict | Result |
|---|---|---|---|
| NEWWORLD / 5671 | 1,981815 / 2,828779 | `neighbour` | No body; wake  activate didn't create a body |
| OLDWORLD / 1644 | 1,003852 / 0 | `ok` | Admitted; 1 reset, shift before reset 4,011675 cm |
| ADDONWORLD / 6863 | 0,981992 / 0 | `ok` | Admitted; 1 reset, shift before reset 5,868164 cm |

Outcome of the required exclusion — **1/3**. An important difference in the measurement moments: the 2 threshold cm is applied to ** ZEN posture prior to simulation**, where swords have about 1 cm. Large penetrations in the previous track appear after waking up and rotation. Census doesn't overestimate decision after movement starts.

### Checks and stops

- **PASS:** Mac-build, exit 0; four contracts for Ryzen through the gq — **4/4 exit 0**. The new contract checks the inclined thin shape with 1,5/3 cm penetration into statics, furniture and Item, pair symmetry, support over the void and over the lower landscape / other `C_Object`.
- **PASS fulfillment:** three diagnostic processes and four census/sample processes — **7/7 exit 0**. **FAIL tolerance:** reader exit **1**, 636/660, maximum 123,417038 cm, 2 return.
- **PASS:** Python/shell syntax and `git diff --check`.
-  physics-contract: External fracture cache check missed: `Destruction cache unavailable`; final exit 0.
- **NOT RUN:** functional ON/OFF, pick-up/steal, both cold cycles and old main save, new three pairs Mac. General clearance failed.

First, Ryzen is used via `scripts/bench.sh` and gq: the first 169 build with, contracts and NEWWORLD 5671 ended there. The wait for game bids exceeded 20 minutes in total;  OLDWORLD 's pending bid cancelled with exit 143, before gameplay. The remaining two diagnostics and four worlds were performed on Mac **single-player**, after testing the processes before each launch. `RYZEN_CLEAN_IDLE_HOURS=0`; other people's processes were not affected. `docs/physics.md`, item_hulls, return, division of statics and furniture census did not change.

Current repeat data: `.bench/placed-items-rule3-diagnose-{NEWWORLD,OLDWORLD,ADDONWORLD}/`, `.bench/placed-items-rule3-census-{NEWWORLD,OLDWORLD,ADDONWORLD,DRAGONISLAND}/`, reader `.bench/placed-items-checks/census-rule3-result.json`; build-up `.bench/placed-items-checks/{engine-targets-rule3,mac-build-rule3}.log`.

A decision must be made to admit the remaining cases: two swords with initial depth <2 cm and vial 18261which is subject to current restrictions. The next diagnostic run is not offered; new criteria were not introduced independently.

Previous tracks saved in [fall-traces.csv](fall-traces.csv): **1806 condition**, real solver contacts and rays. Below are the previous numbers and parsing marked as historical; old 31 ejection — [outliers.csv](outliers.csv).

## Implementation

- Census of fresh ZEN after vob and `furniture_parts` tree, before simulation and save poses. Every Item is tested by a real shape of the path `item_hulls`. The decision is valid until the end of the loading world.
- Mutually exclusive priority `quest` → `hangs` (>4 cm to support)  `static` (>2 landscape/C_Object) → `furniture` (>2) cm `neighbour` (>2 cm; exclude both) → `rooted` → `slope` → `irregular` → `no_ground` → `on_excluded` → `ok`.
- `rooted`: visual `ItPl_*`, registerless, based on the landscape/C_Object. On furniture or Item allowed, the plant undergoes routine inspections. Selection removes the link with ZEN; re-ejection remains the usual discarded Item.
- `slope`: tilt of the static face under the bottom of the real shell >15°. The bottom point is taken from the native convex shape taking into account the scale / rotation; with a flat lower edge, its center is used. The vertical beam passes the existing range ±4 cm, including fine penetration allowed.  overlap is stored separately and is not used for the decision on bias.
- `on_excluded`: chosen support - excluded Item; the rule is repeated to a fixed point for the entire chain. Initial geometric causes retain priority.
- `irregular`: the beam below the bottom of the shape did not find a static facet. When the rule was introduced, 17 was excluded from previous cases of unknown static bias: 7 NEWWORLD, 6 OLDWORLD, 4 ADDONWORLD; after lowering the threshold of penetration, the part receives an earlier cause `static`. The `on_excluded` rule takes into account this reason; contract checks the exclusion of the entire stack to a fixed point.
- `no_ground`: for support C_Object / movable furniture, the COM beam down passes the support itself; without landscape/other C_Object to 5 m below the bottom Item is excluded. When relying on the landscape, the inspection is not performed.
- In 20 m from the hero, the allowed Item receives a sleeping body, then 22 m only the sleeping body is removed, with the preservation of the pose. Intimacy budget - 4 creation per frame; previous separate `item_wake` 8 budget per step saved. Price of new sample after failure of admission is not yet accepted.
- `[GAME] placed_items=1` default; shutting down `=0`, Marvin `toggle placed_items`, `PLACED_ITEMS=0` in both launchers. In ON, excluded persons do not receive the body through CharacterVirtual, direct incorporation, or `item_wake`. The OFFs are the old ways.
- At the end of `World::save` added a separate optional ZIP-record `worlds/<world>/placed-items`: the index of saved Item → ZEN-ID. Previous records and **55** version saved. Save's moving the connection; the verdict is taken from the fresh census. Old save without a record connects only instance and the original pose with a tolerance of 0,01 cm at eight corners of the size; the rest of Item remains the same.
- `item recovered`  ZEN-ID is added when there is a connection. The physics of returns hasn't changed. Owners, flags, counters and the path of discarded items did not change. `docs/physics.md`, `item_hulls`, furniture census, `furniture_parts`, static face division, P30, navigation and combat are not affected.

## Method and conditions of the previous test up (to `irregular`)

New Census and Test of All Four Worlds Completed **on Ryzen via `scripts/bench.sh` and `gq`**, `RYZEN_CLEAN_IDLE_HOURS=0`. Base - ready-made print `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`; cache/storage output belongs to the task. The first engine preparation took 245 s; the next three launches used a ready-made assembly. The process of the test bench ended with the code 0: NEWWORLD 42 s, OLDWORLD 12 s ADDONWORLD 12 s, DRAGONISLAND 4 s. The waiting time is not included in these values.

The world is divided into 12 m cells. Before the site, the sleeping bodies of all admitted neighbors in 22 m are installed in the initial positions; then the candidates wake up without impulse. NPC frozen, the hero is held over the site. Each Item receives ≥300 of the present fixed Jolt (≥5 s), the maximum measured after each `tick(17)`. After the site, neighbors return to their original positions. Physical rules and furniture are not replaced.  998/998 of all Item, 465 areas are checked. There are no visuals, renders, videos and assessments of the species.

Reader further compare ZEN-Pose coordinate `from` from the native return message: the reset inside the tick should not hide the shift. Conventional measurements gave 948/998 below 5 cm, but ADDONWORLD 6863 before reset recorded 5,868164 cm; sternness — **947/998**. This is processing the same four launches, without replaying, changing rules or thresholds. Even the original 94,98998% did not reach the level of 95%.

## Census of the previous version (before `irregular`)

Time includes the creation of temporary real bodies, requests, classification and removal of bodies. This is Ryzen time under total load, not price measurement Mac.

| Peace | Totally | quest | hangs | static | furniture | neighbour | rooted | slope | on_excluded | Allowed | Check, Ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| NEWWORLD | 2331 | 77 | 380 | 864 | 8 | 92 | 446 | 29 | 2 | 433 | 862.460 |
| OLDWORLD | 940 | 26 | 59 | 408 | 3 | 16 | 169 | 24 | 0 | 235 | 310.480 |
| ADDONWORLD | 1751 | 13 | 101 | 331 | 2 | 99 | 909 | 23 | 1 | 272 | 394.383 |
| DRAGONISLAND | 108 | 11 | 7 | 14 | 0 | 8 | 10 | 0 | 0 | 58 | 44.142 |
| **Totally** | **5130** | **127** | **547** | **1617** | **13** | **215** | **1534** | **76** | **3** | **998** | — |

| Peace | Clearance 0–1 cm | 1–2 cm | 2–4 cm |
|---|---:|---:|---:|
| NEWWORLD | 421 | 6 | 6 |
| OLDWORLD | 226 | 6 | 3 |
| ADDONWORLD | 268 | 3 | 1 |
| DRAGONISLAND | 58 | 0 | 0 |
| **Totally** | **973** | **15** | **10** |

The penetration into the support is recorded as a gap 0. The 4 threshold has not been tightened.

## Awakening of the previous version (before `irregular`)

| Peace | Verified | <5 cm | Share | Maximum, cm | >10 cm | >100 cm | Returns | Sites |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| NEWWORLD | 433 | 405 | 93.53349% | 12160.5146 | 16 | 2 | 0 | 181 |
| OLDWORLD | 235 | 224 | 95.31915% | 30.1936 | 8 | 0 | 1 | 142 |
| ADDONWORLD | 272 | 260 | 95.58824% | 86.9324 | 7 | 0 | 1 | 128 |
| DRAGONISLAND | 58 | 58 | 100.00000% | 3.9094 | 0 | 0 | 0 | 14 |
| **Totally** | **998** | **947** | **94,88978%** | **12160,5146** | **31** | **2** | **2** | **465** |

 95% required a minimum of 949/998 below 5 cm. Separately violated the maximum 1 m and zero returns; rounding of interest does not eliminate the stoppage.

 **51** conditions of an object with a shift ≥5 cm, including the pre-return coordinate:

| Condition of reference support | NEWWORLD | OLDWORLD | ADDONWORLD | DRAGONISLAND | Totally |
|---|---:|---:|---:|---:|---:|
| Static, boundary 0–5° | 15 | 2 | 5 | 0 | 22 |
| Static, boundary 5–10° | 3 | 5 | 1 | 0 | 9 |
| Static, boundary 10–15° | 4 | 4 | 3 | 0 | 11 |
| Static overlap, the beam has not found the edge | 4 | 0 | 3 | 0 | 7 |
| Furniture in motion | 2 | 0 | 0 | 0 | 2 |
| **Totally** | **28** | **11** | **12** | **0** | **51** |

Of these, **32** with a support on the landscape, **17** — C_Object, **2** - furniture; **27** visual  ItMw_/ItRw_, 24 of other.  NPC contacts in these 51 subjects **0**. Reliance on excluded Item after fixed point among admitted.

Biggest shift: NEWWORLD **5671**, `ItRw_Bolt.3ds`, ZEN **(67319,4062; 4593,90576; 16646,3457)**, **12160,5146 cm**. Original support `ORC_SKELETON_V2.MRM`, penetration **1,981815 cm**, normal face under the lower point **(−0,0312382; 0,9994594; −0,0102499)**, slope **1,884087°**. This support passes all accepted geometric criteria. Second shift >1 m NEWWORLD **18261**, `ItPo_Health_02.3ds`, **118,0571 cm**, `NW_HARBOUR_CRATEBROKEN_01.MRM`, **1,373902 cm** penetration, tilt **12,633838°**.

CSV groupings the observed conditions: allowed static facet / fine penetration, static contact without a edge under the lower point, movable support. This data does not separately establish rotation, loss of support edge or passage through a one-way face. Such mechanisms are not declared as proven causes or made into new rules.

### Every return

| Peace / ZEN-ID | visual | Initial ZEN position, see | support | Static, see | Slant | Shift to reset, see |
|---|---|---|---|---:|---:|---:|
| OLDWORLD / **1644** | `ItMw_065_1h_SwordCane_02.3ds` | (−12604,3779; 2955,90576; −33644,2891) | `DT_SHELF_V1.MRM` | 1,003852 | 0° | **4,011675** |
| ADDONWORLD / **6863** | `ItMw_050_1h_Sword_Rapier_01.3ds` | (4271,98438; −3254,3125; 25873,4824) | landscape | 0,981992 | 0° | **5,868164** |

Both returns are ZEN -related and are named a new message. NPC-no contact. The previous rules of return are maintained.

## Distribution of the bias of the previous version, step 5°

Angle measured **new-ray bottom-point**, including previous emissions. "Previous emissions" 231 unique Item shifty >10 see first four-world sample; it's not new emissions. For dynamic supports, the static normal is not substituted. The non-access of the beam is accounted for separately.

### Permitted: 998 Item

| Slant | NEWWORLD | OLDWORLD | ADDONWORLD | DRAGONISLAND | Totally |
|---|---:|---:|---:|---:|---:|
| 0–5° | 312 | 136 | 215 | 48 | 711 |
| 5–10° | 47 | 52 | 28 | 7 | 134 |
| 10–15° | 35 | 32 | 20 | 0 | 87 |
| 15–20° | 0 | 0 | 0 | 0 | 0 |
| 20–25° | 0 | 0 | 0 | 0 | 0 |
| 25–30° | 0 | 0 | 0 | 0 | 0 |
| 30–35° | 0 | 0 | 0 | 0 | 0 |
| 35–40° | 0 | 0 | 0 | 0 | 0 |
| 40–45° | 0 | 0 | 0 | 0 | 0 |
| 45–50° | 0 | 0 | 0 | 0 | 0 |
| 50–55° | 0 | 0 | 0 | 0 | 0 |
| 55–60° | 0 | 0 | 0 | 0 | 0 |
| 60–65° | 0 | 0 | 0 | 0 | 0 |
| 65–70° | 0 | 0 | 0 | 0 | 0 |
| 70–75° | 0 | 0 | 0 | 0 | 0 |
| 75–80° | 0 | 0 | 0 | 0 | 0 |
| 80–85° | 0 | 0 | 0 | 0 | 0 |
| 85–90° | 0 | 0 | 0 | 0 | 0 |
| The support is not static | 32 | 9 | 5 | 3 | 49 |
| Static support, no edge in the beam | 7 | 6 | 4 | 0 | 17 |

### Previous emissions: 231 Item

| Slant | NEWWORLD | OLDWORLD | ADDONWORLD | DRAGONISLAND | Totally |
|---|---:|---:|---:|---:|---:|
| 0–5° | 10 | 1 | 2 | 0 | 13 |
| 5–10° | 1 | 6 | 5 | 0 | 12 |
| 10–15° | 22 | 11 | 23 | 0 | 56 |
| 15–20° | 19 | 13 | 46 | 0 | 78 |
| 20–25° | 7 | 7 | 14 | 0 | 28 |
| 25–30° | 3 | 1 | 5 | 0 | 9 |
| 30–35° | 1 | 1 | 3 | 0 | 5 |
| 35–40° | 0 | 1 | 0 | 0 | 1 |
| 40–45° | 0 | 0 | 0 | 0 | 0 |
| 45–50° | 0 | 0 | 0 | 0 | 0 |
| 50–55° | 0 | 0 | 1 | 0 | 1 |
| 55–60° | 0 | 0 | 1 | 0 | 1 |
| 60–65° | 0 | 0 | 0 | 0 | 0 |
| 65–70° | 0 | 0 | 0 | 0 | 0 |
| 70–75° | 0 | 0 | 0 | 0 | 0 |
| 75–80° | 0 | 0 | 0 | 0 | 0 |
| 80–85° | 0 | 0 | 0 | 0 | 0 |
| 85–90° | 0 | 0 | 0 | 0 | 0 |
| The support is not static | 2 | 0 | 0 | 0 | 2 |
| Static support, no edge in the beam | 8 | 4 | 13 | 0 | 25 |

Fate of former 231 ejections: **153 rooted / 44 slope / 2 on_excluded / 32 admitted**. In a new sample 31 subject >10 cm; the initial limitations do not guarantee the stability of all remaining objects on almost horizontal supports.

## OFF, saves and price Mac

OFF retains the code of the previous `MoveAlgo::tickCharacterVirtual`: CharacterVirtual creates the bodies of the nearest Item within the radius of **300 cm** and can push them. When it's connected Item controlled by the census/proximity, excluded remain without a body. The "OFF passes through" requirement is cancelled by the user. Actual OFF walking of this version of **never-started** as the total tolerance has not passed. The test bench records the shift, contact NPC, presence of the body before/after and time of passage.

`placed-items.bench` prepares a regular Item on the floor, an arrow, a real table with spaced things and the selection of a shifted belonging to someone Item. A snapshot of the owner/flags/counter is taken before the action, a full save is taken after selection, including changing the order of the array Item. `placed-items-reload` observes all Item before the first native step and re-saves; reader compares two cold cycles, postures ≤0,01 cm and coupling. **Functional ON/OFF and both cold cycles are not performed** due to the security stop. Old main save (9277540 bytes, no communication record) previously verified only as ZIP input; **playful**.

**There are no new Mac price measurements after these rules.** They require a PASS test. Order: before each pair of `uptime` and check someone else's game; with load average >12 wait 30 minute. If the load remains, three pairs plus the same scene on a clean origin/main in the same window, the main number is ON−OFF;  NEWWORLD download is compared to the median three. On Mac, one game at a time is strictly one. Alien processes don't change.

Historic three pairs before the new rules: OFF p95 **3,799 / 3,696 / 5,506 ms**, ON **2,755 / 2,960 / 3,176 ms**, ON-OFF **−1,044 / −0,736 / −2,330 ms**. Media download OFF **11723,210 ms**, ON **12428,851 ms**. Maximum OFF/ON **7983/7975** bodies bound by **29/21**, proximity-created maximum **4**. Worst shots by OFF **52,126 / 104,953 / 159,776 ms**, ON **45,636 / 60,354 / 70,741 ms**. The vehicle was occupied (load average 566,08 and 0% idle),  2 ms budget not passed, net main was not near.  **not accepted as the price of the new version** numbers: The most saturated area of NEWWORLD in v2 was 45 reference/ 15 admitted Item against 21 admitted **(32195,8027; 3442,37085; 771,210388)** cm.

## Checking a previous diagnostic attempt

| Checking the current code | Result |
|---|---|
| `CMAKE_BUILD_PARALLEL_LEVEL=4 scripts/build-engine.sh` | **PASS**, exit 0, Mac M1 Pro, including the real solver track |
| Build four goals and `gothic-physics-contract`, `gothic-ragdoll-contract`, `gothic-ragdoll-save-contract`, `gothic-placed-items-contract` on Mac | **PASS**, **4/4 exit 0**, re-additional solver contacts |
| New contract `irregular` | **PASS**: smack-out ray-miss bottom-point; two-way Item above excluded through `on_excluded` |
| `git diff --check`, Python syntax, `bash -n scripts/bench.sh scripts/ryzen.sh` | **PASS**, exit 0 |
| Diagnostics of three sites and three controls | **PASS**  **6/6 exit 0**, 300 steps / 5 with each, maximum gap 1 |
| New Census/Sample of the Four Worlds | **NOT RUN** afterstop |
| Functional ON/OFF, selection and theft | **NOT RUN**,  PASS of the total sample is required |
| Two Cold Saving Cycles, Old main Saving Game | **NOT RUN**,  PASS of the total sample is required |
| Three new pairs Mac, main at high load, median load | **NOT RUN**,  PASS of the total sample is required |

First launched `scripts/bench.sh` and `~/.codex/checks/gothic/engine-targets.sh` on Ryzen via `gq`. Preparation found index narrowing `size_t` → Jolt `uint`; type corrected, this is a compilation error before the game. Corrected applications remained in line. After **20 minutes from the first production** pending applications have been cancelled (exit 143), the permitted transition to Mac. Native tests did not start before cancellation on Ryzen; the 0 code above is locally obtained. `RYZEN_CLEAN_IDLE_HOURS=0` fixed. Before each game, a check was made `pgrep`; other people's processes didn't stop. Initial load average Mac 633,45before the transition 205,08 These are diagnostic conditions, not price measurements.

In physics-contract, there is no external fracture cache, so its former outer portion is skipped with a message `Destruction cache unavailable`; final exit 0. There are no new contract failures or re-edited mechanics checks.

Censuses taken in Mac (diagnosis not a new four-world sample):

| Peace | Totally | irregular | on_excluded | Allowed | Gap 0–1 / 1–2 / 2–4 cm | Check, Ms |
|---|---:|---:|---:|---:|---|---:|
| NEWWORLD | 2331 | 7 | 2 | 426 | 418 / 4 / 4 | 5589,865 |
| OLDWORLD | 940 | 6 | 0 | 229 | 222 / 5 / 2 | 3281,979 |
| ADDONWORLD | 1751 | 4 | 1 | 268 | 264 / 3 / 1 | 1694,808 |

Other reasons have not changed from the previous table. DRAGONISLAND failed to launch. The time under the total load Mac is not accepted as a price measurement.

The following section describes the state before the user's decision on 2 cm and `no_ground`. Repeat after this decision is given at the beginning of the report. Normal generation corrections were not introduced.

Previous data: `.bench/placed-items-v2-{NEWWORLD,OLDWORLD,ADDONWORLD,DRAGONISLAND}/`, reader `.bench/placed-items-checks/census-v2-result.json`. Current diagnostics: `.bench/placed-items-diagnosis/{NEWWORLD-5671,OLDWORLD-1644,ADDONWORLD-6863}-{scene,control}-mac/`. In each folder – `placed-items-diagnose.jsonl` (625 records before / after ticks), census, events and game.log.  CSV maintains the initial state and all 300 states after the actual step; repeated states to step and tics without step omitted. All 300 Native Steps and all solver Contacts for each launch are saved. Assembly/contract logs: `.bench/placed-items-checks/mac-build-solver-trace.log`, `mac-contracts-solver-build.log`, `gothic-*-solver-mac.log`. PR it was not opened, there is no merger and calculation.

## Analysis of three falls: the initial tracks and the accepted explanation

`placed-items diagnose <ZEN-ID> [control]` it reproduces the same 12 m area as the total sample, wakes it up with Item and leaves admitted neighbors dormant. NPC frozen, hero over the precinct. `tick(16)` eliminates packing: **maximum gap of native states 1**. Control the others Item moved far and devoid of bodies, moving furniture moved to 1 mile. Landscape and `C_Object`, including original static support, are retained. Removed native Item / moving furniture: NEWWORLD **4 / 558**, OLDWORLD **15 / 295**, ADDONWORLD **2 / 84**.

`contacts` — geometric narrow-phase image in radius 2 cm; `solver_contacts` —  manifold from `OnContactAdded/Persisted`, normal is focused on pushing the selected Item. This is different data: the image itself does not prove what normal the solver applied. `recovery_sweeps` shows every ray, including miss, no movement and budget. The triangle contains the source index and native subshape, normal, world tops and rib lengths.

| Peace / ZEN-ID | Maximum scene / control, cm | Returns scene / control | Solver-contact scene / control | Checked rays scene / control |
|---|---:|---:|---:|---:|
| NEWWORLD / 5671 | 12159,9619 / 12159,8457 | 0 / 0 | 644 / 652 | 300 / 300 |
| OLDWORLD / 1644 | 4,011675 / 4,011675 | 1 / 1 | 26 / 26 | 7 / 7 |
| ADDONWORLD / 6863 | 5,868164 / 5,868164 | 1 / 1 | 17 / 17 | 7 / 7 |

Maximum includes `from` from `item recovered`: reset inside the tick hides it from a regular post-step state. Without it, OLDWORLD would show 0,620786 cm, ADDONWORLD 4,074995 cm. For both cases, the initial returns JSONL they match up after replacing only the field `control`. The number of bodies removed differs in a particular training event, outside the track of the chosen body Item.

### NEWWORLD 5671 — ItRw_Bolt.3ds

ZEN `(67319,4062; 4593,90576; 16646,3457)` cm. Initial COM `(67316,4219; 4593,91895; 16646,3457)`, speed 0. Support census — `ORC_SKELETON_V2.MRM`, penetration of 1,981815 cm; the beam below the bottom of the shape found the slope of 1,884087°, so `irregular` does not exclude it.

During contact, the faces of the skeleton have ribs of the order of **1,8–20,7 cm**, not a multimeter face of the floor; maximum rib **718**.  scene also has contacts with neighboring bolts. Vertical speed after the first step −12,5402 cm / s, to nativeStep 13 (0,2 s) - −173,6235 cm / s. Then there's no contact. To 5 s COM `(67356,2891; −7565,79199; 16625,668)`, speed `(7,8563; −4877,5977; −4,3009)` cm/s. **All 300 recovery rays are misses**, no surface crossing by COM is recorded.

Control gives the same fall pattern and maximum differing only by 0,1162 cm. The user’s explanation is accepted: the bolt slides off the skeleton, and there is no ground below the 121 m. Added `no_ground`; when repeated, this particular bolt is excluded earlier, by 2,828779 cm penetration into the neighboring Item. The physics error has not been corrected.

### OLDWORLD 1644 — ItMw_065_1h_SwordCane_02.3ds

ZEN `(−12604,3779; 2955,90576; −33644,2891)` cm. Static shelf `DT_SHELF_V1.MRM`; triangle **9**, horizontal, ribs **163,960632 / 36,003292 / 156,2061 cm**. Tops: `(−12662,5645; 2952,96582; −33685,8516)`, `(−12550,6016; 2952,96582; −33566,0703)`, `(−12533,5527; 2952,96582; −33597,7812)` cm.

On the nativeStep 7 COM_y **2953,33081**, speed _y **−44,45823 sm**, solver normal approximately `(0,04302; 0,99881; 0,02313)`, penetration **5,119813 cm**.  nativeStep 8 is normal `(0,185044; −0,944605; −0,271073)` at normal `(0; 1; 0)` face and depth **7,203362 cm**.  COM ray actually crosses the plane: **+0,364876 → −2,452660 cm**, fraction **0,129529**. The intersection point lies inside the (boundary barycentric coordinates 0,398847 / 0,128654 / 0,472499). After reset, the object sleeps in the original position.

The scene and control reproduce one return. The user explanation is accepted: the ejection of one end of a thin long object causes rotation, after which the other end and COM pass under the edge. No error in normal generation; physics hasn't changed. However, the new census of the original pose still measures 1,003852 cm, so the 2 cm threshold does not exclude this sword. Refund accepted by the user as a known exception OLDWORLD 1644; Item remains allowed, further analysis of the thin body is a separate task.

### ADDONWORLD 6863 — ItMw_050_1h_Sword_Rapier_01.3ds

ZEN `(4271,98438; −3254,3125; 25873,4824)` cm. Landscape, triangle **271060**, horizontal, edges **363,357056 / 290,692841 / 248,222534 cm**, all within the current limit 4 m. Tops: `(4245,82031; −3258,76465; 25742,9688)`, `(4087,59204; −3258,76465; 26070,0645)`, `(4358,33301; −3258,76465; 25964,2266)` cm.

On the nativeStep 7 COM_y **−3258,02393**, speed _y **−66,32296 sm**, normal up, penetration **3,266665 cm**.  nativeStep 8 normal solver stays up, depth **4,873638 cm**; contact points are concentrated at one end of the sword (X≈4204–4209 cm, COM_x≈4256 cm). The beam really crosses the floor: **+0,740814 → −0,599289 cm**, fraction **0,552662**. The point lies inside the (edge barycentric coordinates 0,494337 / 0,171112 / 0,334551). After reset, the object sleeps, error of the initial posture 0,000488 cm.

The scene and the control give the same return. Accepted is the same user explanation about the push of the end and rotation of a long thin object; there is no inverse normal, 4 m or false return. Physics hasn't changed. The initial depth of 0,981992 cm remains below 2 cm, and the `no_ground` test for landscape does not apply. In the accepted sample, the object was again admitted and returned; the user left it as a known exception ADDONWORLD 6863. No new admission rules added; further analysis of the thin body - a separate task.
