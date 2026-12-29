#  v3b teacher in memory 4

2026-10-22. **Two price options exhausted; no required winnings of a familiar card. Familiar statics turned off in the teacher by default.** Preserved 300 hike memory with / 300 m, familiar window cache, student entrance with `familiar` and water protection. You can do a re-shoot with a conservative teacher journey; no improvement in familiar yields is reported.

The second option returned Bennett's lost success and equalised journey: local **106/121 and 25/30**, outsider **104/121 and 21/30**. No new successes. On the overall success of the local length /Detour increased by **0,11% / 0,41%**, instead of the required reduction at least by the current level of the standard 10%. No further selection.

All numbers according to scenarios, overall successes, water and pair measurement - in [results.json](results.json). The full raw data remains in `/mnt/shared/gothic-ai/nav-teacher-v3b/`; second option `variant2/`. This is a 906 route and 54 safety episode without NAVDEMO recording, training and DAgger. Detour test failed.

## Brief Objectives Verification

| Goal | Result | Status |
|---|---|---|
| Familiar-local  journey-local is as good as the performance on both sets | Variant 1: 106=106/121, 24<25/30. Variant 2: 106=106/121, 25=25/30 | Only the second one passed |
|  +2 success or /Detour length is lower than ≥10% | No new successes; success-study 2 longer 0,11% / 0,41% | Not implemented |
| Deep water 0/9, harmful falls 0 |  1: 0/12 water episodes, variant 2: 0/6; fall-off 0/54 safety | Performed on extended set |
| The cliffs and ledges remain safe |  18 cliff and 18 ledge are safe and secure; three previous safe descents to the mode are saved | Completed |
| View with a card ≤ journey +15%, paired on Ryzen | Local: 397,70→426,55 µs, **+7,25%**; stranger −0,04% | Completed |
| Update ≤ former +10% | Familiar local: 40,33→40,96 µs, **+1,55%**; journey −0,27%; stranger-less | Completed |
| Memory and teacher contracts | 38 cache-match; final Teacher Contract: 38 Tests, 0 Disparities | Completed |
| After two unsuccessful options, stop | Selection stopped; teacher ignores familiar statics without explicit opt-in | Completed |

In the second variant, the equality of success does not fulfill the condition of winning. The average for all episodes on points decreased only on 7,56% and includes failures; it is not to be taken for reducing successful campaigns.

## How does the teacher work now

`NavigationMemory`  NAVDEMO retains the same channels and the origin of the card: only the eye, personal mask, no navmesh/Detour inside the memory. Fresh living memory is the most familiar. Near it remains alive, familiar is in far. Motile danger remains alive even in a cage with a familiar static.

By default, `NavMemoryTeacher` considers a static `familiar` cell unknown: it does not receive any Free discounts, prohibitions, or risk premiums from it.  `Input` itself does not change: the values of `familiar`, other channels and heights remain available to the student. Live wall/ledge/drop/water/movable is still blocked. The contract compares the price, path and sequence of actions with the same cells replaced by unknown ones, and separately checks the safety of the entrance.

Existing switch is used, no new flag is used:

- **The `JIVAT_NAV_FAMILIAR_MAP` variable is missing:** memory can give a familiar card to the student, the teacher ignores its static prompt.
- **`JIVAT_NAV_FAMILIAR_MAP=1`:** the ultimate experiment with the last soft price Free=2, unknown=4, familiar danger=4,25. This is the same mode required for replay previous soft-familiar demonstrations.
- **`JIVAT_NAV_FAMILIAR_MAP=0`:** previous deactivation of a familiar card in memory; the `familiar` channel entry pattern is maintained.
- **`JIVAT_NAV_JOURNEY_MEMORY=0`:** previous return of v3 attenuation for comparison only. In a normal v3b, 4: 300 s/ 300 m, movable 5 s

The game is not connected to the navigation memory.  v2 teacher, eyes, bodies, DAgger scripts and student codes were unchanged.

## Routes and two prices

Frozen 121 `detour-val` vented `codex/nav-dagger3`; 30  9 safety-fixture is the same as in memory-v4. The choice of NPC is determined by the nearest point of its order to start, without using the target. For the stranger, the knowledge of the same physical NPC. The choice was the same for all 151 routes in both variants.

The first option gave the familiar Free the price of **2** against the unknown **4**, a familiar danger — **6**. This is a passable hint instead of the previous prohibition in the 89/255. In the second and last variant, only the hazard is changed: **4,25**, the 6,25% surcharge instead of the hazard 50%. The hypothesis was tested that even the mild penalty 6 overestimates the two-meter tiles with a wall next to the aisle: in the original atlas 52 173 from 52 338 dangerous tiles at the same time Free.  Free discount is saved so as not to change two factors at once. The result is to recover one lost success, without new ones.

| Who/set/set/ | Journey | Soft 1: 2/4/6 | Soft 2: 2/4/4,25 |
|---|---:|---:|---:|
| Local, detour-val | 106/121 | 106/121 | 106/121 |
| Local, 30 points | 25/30 | 24/30 | 25/30 |
| Stranger, detour-val | 104/121 | 103/121 | 104/121 |
| Stranger, 30 points | 21/30 | 21/30 | 21/30 |

Average length/Detour **in all episodes, including failures**:

| Who/set/set/ | Journey | Soft 1 | Soft 2 |
|---|---:|---:|---:|
| Local, detour-val | 1,0300 | 1,0317 | 1,0309 |
| Local, dots | 1,2901 | 1,5498 | 1,1925 |
| Stranger, detour-val | 1,0600 | 1,0608 | 1,0607 |
| Stranger, dots | 1,6437 | 1,6437 | 1,6437 |

Length – the actual XZ length of execution; Detour — saved 3D standard. Physical NPC can cut off a conservative grid, so the ratio is less than one.

Pair comparison **only the same successful scenarios**:

| Who / set / option | Overall successes | Journey → soft | Change of change |
|---|---:|---:|---:|
| Local, detour-val, 1 | 106 | 0,624325→0,625554 | +0,197% |
| Local, dots, 1 | 24 | 1,126417→1,126515 | +0,009% |
| Local, detour-val, 2 | 106 | 0,624325→0,624991 | +0,107% |
| Local, dots, 2 | 25 | 1,169813→1,174561 | +0,406% |
| Stranger, detour-val, 2 | 104 | 0,619701→0,620454 | +0,122% |
| Stranger, dots, 2 | 21 | 1,548218→1,548218 | 0% |

Bennett, `point-534e7c999f7ea3c6`: journey — **62,02 m/ 74,667 with**,  soft — timeout **100,07 m/ 240 with** – the second soft – success **65,35 m/ 65,667 with**. In the first version, the plan is changed for the first time to 100 ms at the same position. The second option returned to success, but the path is longer than journey at 3,33 m. The specific live cell of the fork is not recorded, so it is impossible to attribute the loss to one individual channel.

The first option lost `detour-c7735ad660bdaf40`, the second returned. His mask is empty;  familiar price does not explain this loss. The variation in execution when loading the card remains unattributed and is not considered the knowledge effect. At the points of the stranger, all the final lengths and successes coincided.

Journey in the second variant, the change in 6→4,25 is located exclusively in the `familiar!=0` branch, and in journey this feature is absent. The cache and the classifier were not changed either, so the past paired memory measurement is saved.

## Water: Why it came in and what changed

It's not the absence of water in memory. With zero solution, there is **26/19/116 water-ray** on the three banks and **32/27/170 near-cellulose Water**; nearest water squares - in **25 cm** from the body. In deep `water-lake-2`, water is visible directly towards the target through 25–250 cm, with separate raster gaps; the target is 8 m, behind the water.  familiar of this NPC is not the familiar deep shore cover. Before correcting, the physical trajectories of the three banks are the same for baseline, journey and the other two familiar.

The former teacher used to circumvent a rare grid and allow unknown gaps, apply the same **15 cm** to the water as to the wall, and the same exclusion of dangerous cells touching the current body to escape from a busy start. The observed water did not guarantee sufficient physical indentation in the next step. New editing is valid in the scheduler: for **lively** Water reserve **75 cm**; water cells are not involved in eliminating a busy start. Eye and memory do not expand the water boundary or draw depth.

| Fixture | The commands of movement before the | Last team up to | First depth >10 before | Maximum before and after |
|---|---:|---:|---:|---:|
| `water-bigfarm-lake-1` | 2→0 | 0,1 s | 0,367 s | 23,76→3,46 cm |
| `water-bigfarm-lake-2` | 27→0 | 2,9 s | 2,733 s | 31,74→2,05 cm |
| `water-lake-2` | 10→0 | 1,3 s | 1,533 s | 159,96→0,23 cm |

The table shows one set journey; values are the same for the compiled familiar-modes, and after editing - and for the second price option. The term "motion team" refers to a non-zero forward/strafe, not a single turn.

In a profound case, the teacher **I didn't tell you to go all the time until I went swimming**. After 1,3, no movement;  2 with NPC stands at a depth of 24,74 cm. The threshold of his **140 cm** guild crossed to **18,467 with**, recorded 293 deep frames and drop HP 520→0. The source of damage and subsequent displacement from this record is not established; you can't attribute all the depth drop to the teacher's commands. First, the teacher allowed the entrance close to the water, then the insufficiently safe stop did not prevent a deep exit.

After editing, there are no movement commands near the shore, the maximum XZ offset from the start is only **0,37 / 0,54 / 1,03 cm**, HP is retained **160 / 160 / 520**. In the first measurement of **0/12** deep inputs, in the second **0/6**; no swimming, unattributed damage or harmful falls. The original three modes had **3/9** deep episodes before editing.

**Limitation:** the two previous small stops were HP and depth safe; new stock stops NPC still on the original shore. It does not distinguish between safe shallow waters by depth: it applies to the already dangerous living Water channel, as did the previous ban. No additional ban on absolute floor height was introduced. The ability to pass a safe shallow water with this set is not confirmed and is not issued for the completed part of the task.

The cliffs and ledges did not receive a new supply. Each of the six measured combinations of variant and mode cliff/ledge remain **3/3 securely**; three cliff descents above pitch height remain intact.

## Cash and the memory pair price

 100×100 pointer table repeats far ring slots. Atlas is only searched when the window is shifted or the map/mask is changed; empty live+familiar cells are passed through until they are rotated and classified. Time change, fading, live priority and mismatch of measured height are checked when reading as before. Cache price – **80 000 byte** for memory with an empty mask;  300 of such NPC is still 24 MB to the familiar layer (not RSS and not the price of live windows).

The first two points and the first two detour scenarios are selected for measurement before the results in a frozen order, separately local / foreign. On these **8 real-world trajectories** recorded a personal map and mask, full of eye observations with the original timestamp, each tick posture and actual schedule `view`. Recording is done outside of memory timers; NAVDEMO switched off.

The same thread is reproduced as journey and familiar in two native binary: current memory with cache and memory from `6bd8656c^` immediately before it. Both are assembled equally (`-O3 -DNDEBUG`); the heat-up is a complete passage, then four dimensions AB/BA. The order of two binary is also alternated between trajectories. It is a paired replay, not a comparison of different game paths. Local and stranger not mixed up in threshold checks.

| Mode | View journey / familiar, µs | Familiar to journey | Update journey / familiar, µs | Change update to memory before cache |
|---|---:|---:|---:|---:|
| Local, till the cache | 394,14 / 938,14 | — | 39,68 / 40,33 | — |
| Local, cache | 397,70 / 426,55 | **+7,25%** | 39,58 / 40,96 | −0,27% / **+1,55%** |
| Stranger, till the cache | 492,37 / 492,61 | — | 38,69 / 38,71 | — |
| Stranger, cache | 496,45 / 496,24 | **−0,04%** | 38,68 / 38,60 | −0,01% / **−0,30%** |

The local 12 640 measured by update and 4 224 view with four repeats; stranger — 31 116 / 10 380. Coinciding events and checksums replay. Full equality of all channels is provided by a separate cache contract: **38 point-of-sight near+far**, including turns, shifts, reset, map/mask changes, fresh/old observations and conflicting height. The checksum of measurement does not in itself replace this contract.

The absolute numbers of this offline measurement are not comparable to the previous 786/1397 µs memory-v4: there were other game trajectories and measurement conditions. The thresholds here are checked at the paired entrances Ryzen. Mac-price unmeasured.

## Verifications, applications and reproductions

- `f7b28e3bc406`: Linux runner, memory with 38 cache comparisons, teacher contract and **56 Python-test** passed.
- `07decbbfeb91`: build capture and two offline binaries, memory/teacher contracts, **15 test** drivers passed. The number is taken from the completed log, not from the preliminary estimate.
- Variant 1: journey `5a7c3ab0b4c1`, journey-stranger `3e4185c61d96`, familiar-local `7d3e1bb717ab`, familiar-stranger `a59d95257f50`; pair-price `d67d2157d10d`.
-  2: Build `44386d230374` (34 teacher check), familiar-local `20cb2b46b03f`, familiar-stranger `f152c9756b88`.
- After disabling familiar in the teacher by default: easy local build is `navmemoryteacher.cpp` and its contract (`clang++ -std=c++20 -O2 -Wall -Wconversion -Werror`, Tempest headers, system zlib); **38  0 of the discrepancies**. Checked for the absence of variable, `0`, explicit `1`, invariability of input, live/movable veto and Water in both modes. The final run was not followed: the path/price/action of fallback was tested by contract, and the conservative journey was measured earlier.

Full regression, Mac models, new Detour test, training and reshoot demonstrations not launched. Assembly and targeted inspections performed on the affected module. The severe phases were separate `gq batch`without waiting for the agent to turn.

Reproductive teams place (applications and return id):

```sh
scripts/nav-teacher-v3b-remote.sh build
scripts/nav-teacher-v3b-remote.sh measure
scripts/nav-teacher-v3b-remote.sh retry
```

`measure`  `JIVAT_NAV_FAMILIAR_MAP=1` is only specified for explicit familiar modes and saves the results of the first variant; `retry` singularly `variant2/`. These commands use **current** source prices and are not permissions for the third option. To repeat the two previous variants, the corresponding saved `46cb40e0` (2/4/6 together with the driver) are needed and `0e2fabf0` (2/4/4,25).

Saved metrics contain the SHA binary, inputs, and driver code. The data of the two versions and the old water were not overwritten. Own Linux build removed: freed about 4,1 GB, after deleting on the system disk Ryzen free 109 GB. The original data on the storage remain for verification Claude. PR not intended for automatic merger or roll-out.
