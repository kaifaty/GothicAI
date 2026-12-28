# One million inhabitants with 120 FPS: Achievable conditions

29 november 2026. Purpose of the user — **1 000 000 individually NPC worldly 120 FPS player**. 8,33 ms **full-frame**. 33 ms took from [phase-out 1+2 for 10k](../2026-11-26-npc-10k-logical/README.md#phase), Committ `e5b60ba58`. The plan recorded approval of the phase 0 - diagnostics. A separate user decision to select 33 ms simulations is not there. Old measurements retain value for comparisons of implementations, but reaching that threshold does not automatically bring us closer to a million.

## How much work is actually done

| What do we know | What does this mean |
|---|---|
| [Clean couple in town in 09:00](next-step.md#check-the-lock-at-the-step-of-the-new-corner): 11 053 NPC, 114,72 → 91,55 ms for full **screenless** at `dt` 33–34 ms. | Acceleration of native bypass will be useful to active bodies. As long as every resident needs a native object and its slot, this path is not suitable for scale. From this measurement, you can not output FPS with a render or the price with another `dt`. |
| [Window Market, 25 November](../../performance/2026-11-25-cpu-city-wild/README.md#frame): common-population, Ryzen 3950X / RTX 3080, 1440p;  p50 7,01 ms frame, p99 10,07 ms. | Average 137,5 FPS they were already hiding the slow pictures. For sustainable 120 FPS will have to be budgeted and the local scene itself; A million-dollar bill will not fix that. |
| [Test setup Society](../2026-11-26-npc-10k-logical/README.md#phase-journal-0): 11 053 resident, day orders for 0,311 s, 120 058 records after initial placement. | With the same schedule, ×14,5 and linear growth of *record* million would give 10,86 million records per game day, on average **1 823 real-time**. It's not the metering of a million, the number of tasks a scheduler has, or the cost of a full AI. |
| In the same stored journal in **23:00:20** — **8 108  4 085 residents** is per time stamp 4 083 starts classes, 4 023 goes on the road and two arrivals.  **2 001** outputs with the same pair of dots `957 → 1323`. It's after the start, not the download price. | If you synchronized the same routines per million would be about **734 thousands of records with one label**. This is a stress scenario, not a forecast for any world. Average bandwidth does not solve peak. For a 2 001 person, you can once prepare a common path, but the speed, consequences, armor and queue for each remain their own. |

Source of peak: `~/.local/share/gothic-ai-main/npc-10k-logical-bench/stand-10k/society-day.journal`, SHA-256 begins with `f1a0e4b7d426b48a`.  `time`, unique `npc` and record type [journal v2](../../../Jivat/common/society/journal.cpp); first 08:00 tag is excluded. This is `routine` policy, without needs, decisions or fights. Game measurements for this note were not launched.

## How should I live alone NPC

1. **The permanent resident, not the body.** Each has a stable ID, routine, current occupation or section of the clock route, place/armor and changed personal condition. General schedules, models and routes are stored once. Inventory, relationships, quest changes, and memory belong to a specific person, but do not require a hot object for each frame. There is no instance of `Npc`, VM, Jolt capsule, skeleton or model task per person. The request "Where is he now?" is answered by the state for the requested playing time. This allows you to lead to a **same** hero after a few days of play.
2. **The world is changing for reasons.** Getting to work, arriving, releasing the stove, the appearance of an opponent or changing the task - reasons to do the job. Between them, sleep is worthless; walking stores the path section and the rule for calculating the position, the need - the value, speed and deadline for crossing the threshold. The region has a queue of the nearest dates, at the place - the index of suitable waiting in the same order. No round-up of the population, including "checking if he is sleeping". The original [Society `refill`](../../../Jivat/common/society/decide.cpp) when vacating the place was overtaken by **everyone** residents; replacement of the index checked below.
3. **The frame reads only what can affect the player.** For the street ahead of the movement and turn of the camera in advance preparing performances; A far-flung visible crowd can have cheap rendering without a full playing body. The full engine serves the hero and those for whom accurate collision, combat, conversation or scripting dependency are now important. Selection – by spatial index, floor, visibility and causal relationships: the quest order or flying projectile are important and abroad. Before the first visible frame, hitting or reading the script, the posture, support, direction and state are already correct. Long-range combat can be [catch up](far-fight.md), rather than getting the result backdated. The budget of the number of bodies is derived from the price of the most difficult necessary scene; the nearest enemy cannot be turned off due to a filled pool.
4. **Mass event does not become a barrier to rendering.** Independent regions are preparing changes in parallel. A known schedule change can be prepared in advance or presented by one general immutable entry for a period with individual exceptions. Changing the door, ordering the hero or taking a seat invalidates only dependent calculation. When two NPC claim one furnace, the right is decided once, in a game order; the following observers are already reading the results. The frame gets a consistent shot and only changes to the visible area, not a copy of a million records. Do not shift the clock, do not miss decisions and do not show outdated NPC for the sake of the FPS. If the work cannot be prepared or grouped equivalently, it is included in the measured peak load.
5. **Transfer has a single owner and a verifiable result.** When materialization is transmitted ID, site / floor, state of action and its clock, purpose, armor and effects; when leaving - change back. Interregional events and total RNG are seen in the same order relative to the rest of NPC, including readings before and after the original slot. The allocation of independent RNG streams would be a game changer. Saving captures agreed moment, deadlines and unfinished actions; after the loading, the same world continues. [City checks](next-step.md) I have already shown why the coordinates of the ends of the route are not enough: the graph has put his feet on the wrong floor in the NPC part. Until the exact continuation of the action is proven, it requires native work. Massive pullback on physics means budget failure, not a lethal hidden backup path.

**The principle limitation:** the total number can be scaled at a limited *local* density and a limited number of interdependent events. A million residents can have names, history and daily decisions. To promise the same gland a million simultaneously visible full-fledged bodies in one area, arbitrary scripts "for each frame" or a million simultaneous individual contacts cannot be. The real world needs places and places of commensurate capacity; overcrowding at one furnace is checked separately, without passing it off as a typical life.

## Proposed budget and acceptance

This is **design limits**, not achieved. The standard for the first comparison Ryzen 3950X / RTX 3080, 2560×1440, the same graphics settings, time, camera and local density. AI mode is fixed: cheap long-distance rules are staffed; conversational models serve individual interactions and do not block the frame. Final check includes full-time gaming services.

| Resource | What is proposed to be required |
|---|---|
| The frame shown | In each window of movement, market and mass change schedule p99 frame interval ≤8,33 ms. Separately show the average FPS, worst frame, number of excesses of 8,33 and 16,67 ms, CPU/GPU and expectations. To approve "without a single pass" a maximum of ≤8,33 ms per declared route is required; p99 that doesn't prove it. |
| The work of residents, on which the frame depends |  **≤1,50 ms** Startup Budget, including **≤0,25 ms** for Long-Distance Communication (area selection, publication, reading and awakening); the rest is local NPC. This is wall-time on a critical path, including waiting for workers. The remaining CPU jobs remain 6,83 ms; GPU should be independently completed on time. |
| Background workers | As you grow 10k → 100k → 1M with the same local scene the number of far-flung visitors is increasing NPC and number of complete bodies. Measure core-seconds, queue by game timing, age of oldest change and spikes separately from the frame. In a stable mode, the queue does not increase, and at the time of the observed effect of overdue dependencies **zero**. |
| Memory | The first benchmark is **≤256 byte of a hot individual state** (256 MB per million), **≤2 GB of increase in peak RSS per population** along with queues, indices, cold data in memory, pools and temporary copies. Check the peak when saving/loading. For comparison, the [old measurements of native bodies on 10k/30k](../2026-11-26-npc-scale/README.md#result) slope was of the order of 150 KB on the added NPC, including run costs. It's different representations. |

**First prototype:** one district and one mass order. Take a recorded shift in 23:00:20, create distant residents directly in Society **without creating `Npc` at start**, then let the hero down and materialize the chosen resident in the middle of the route.

**Acceptance of body appearance.** While the resident is far away, his position is Society. By the first visible frame or interaction, the body is standing on an accessible support, on the desired section of the route and floor; the capsule does not cross the wall, furniture or other character. Position can be locally corrected by geometry before display. The hero must see the same resident: the walker continues to his goal without a jump, the waiter continues to wait for the chair. Check this out when the hero approaches and after downloading the save in the middle of the way. Coincidence of coordinates with a separate native run is not required.

The order of observed parishes, armor, scripting effects and total RNG relative to native slots is checked separately. Repeat the peak of the schedule with conflict in one place. Time success – zero visits to unchanged long-range in the frame, limited peak publication and no overdue mandatory events.

After that, the proposed budget of the first ladder: **3 screenless run one on 10k/100k/1M**, up to **30 minutes of execution in the test environment** in total on the finished assembly; stop at the first stage. To prove FPS separately, **2 window-drive** on the finished assembly, up to **15 minutes** total: small control population and a million, with the same local composition. In each route - empty terrain, a populated market, a synchronous change, a quick turn / transition of the hero to a new area. Measure frame and volume of materialization, not just the speed of the day Society. Budgets are indicated without waiting for a queue; this is a plan for future inspection, not a result.

## First district in the engine

29 november. `JIVAT_SOCIETY_DISTRICT=<farm.json>` uploads additional population directly to Society when a new game starts. ID in the area - the source line index and the unalterable key. The data does not depend on the order of the native array.  `worlds/<имя>/resident-district` is written with the source data and the checkpoint with the queue; when downloading the area file is not required. Without this parameter and section in the save area is not created.

**What's running.** From the above journal, all selected ID with `time=82820`, `kind=TravelStarted`, `from=957`, `to=1323`; from the v3 upload, their source lines are taken in the same order, the graph and objects are left entirely. It's **2 001 additional resident, 1 053 native NPC in the game**. The `BAU_904_BAUER#1000` key in the area has ID 1000. People start the day in different places. Completely matching schedule inputs with the exception of the key gave 1 206 individual hours. They are separated only in schedule, without decisions, armor and throws RNG. When several groups travel the same path at the same time, the cell query checks the position once. When there is no deadline in the queue, tick does not visit residents. The processing of the deadlines is synchronized; the 0,25 limit is not proven by this.

| Verification | Result |
|---|---|
| Search 60 m from hero | Before approaching the farm: 0 groups tested, 0 residents found. Midway through the route by the farm: 1 group checked, 2 001 resident found. These are logical positions, without the appearance of bodies. |
| Save in the middle of the road | The final `clock` / `clock-resume` pair starts replay before the first step of the game. The game matches milliseconds (82 942 522 in the meeting 82 946 379 in eight steps 83 569 879 at the end), ID, rib, position, leg height and class hours. At the end, three `game/session` watch fields and all 1 956 943 byte section of the district coincided, SHA-256 `5510299cff8697fc692dc593e67b33e8eeb27a6f73223d91a1e952456d285f53`. |
| One place, individual solutions | The same `farm.json` at the core with `decisions=true`, `config.json`, seed 73106, foreign policy chooses to continue the routine.  23:00:20 is all in 2 001. V 23:12:21 one took up the No323, 2 000 wait. The log through reset, download and the next morning coincided with `694968608`: **147 021 record**, SHA-256 `4e9dcbb5bc32a35d5e344cc8dbb71d2e59494b3729ae379b1e6122c291990a50`; matched the queue. This is a separate core test: in the game, the area does not yet book a native chair. |

**Meeting.** Support check uses the game profile of the `NW_BIGFARM_PATH_021 → NW_BIGFARM_PATH_02` rib: in the `clock` pair, the height of the 3218,36 network cm, the legs - 3162,81 cm. Search in the vicinity uses the same support and distinguishes guilds for which the permissible step and slope may differ. Distance to the same name staff peasant in the small world - 11,48 cm, after eight steps - 14,34 cm. By the end, the native peasant performs the 5 stage at the furniture, at 1,73 m from the waypoint. The staff peasant here is a test of geometry, not a witness for the ID 1000.

For reproduction on the finished assembly: `WORLD=NEWWORLD.ZEN JIVAT_SOCIETY_DISTRICT=<путь на машине игры> scripts/bench.sh society-npc-district <выход>`; later `SAVE=<выход>/session-district-mid.sav scripts/bench.sh society-npc-district-resume <выход-повтора>`. Native control — `WORLD=NEWWORLD.ZEN scripts/bench.sh society-npc-district-native <выход-контроля>`. He finds **starting-point** `SYMBOL#ordinal` just as the population was created and continues to observe the same object, not the nearest surname.

**Individual solutions in the game.**  Society configuration: 2 001 residents have their own clocks and teacher decisions. On the way, the query found 1 970 residents by checking 160 groups; ID 0  1000 was waiting for the place to arrive. This is a different set of actions than in the experience with forced routine choices.  23:00:20 in the game stream processed **2 004  37,796 ms** (included solutions and updates spatial index). This is a single screenless measurement, not a p99 frame. The budget 0,25 ms already in the area is not sustained. After the continuation with the same configuration matched 2 837 550 byte section of the area, SHA-256 `716d74fc5636fd077e32acda06f8bc43ca69418b98e8abbfb449553322d41ddc`.

**Native run for diagnosis.**  `BAU_904_BAUER#1000` found in the original arrangement: **1943 before the first sort** slot, starting point `NW_FARM3_PATH_11_SMALLRIVER_08` matched.  `dev-ubuntu` for allotted 480 with control did not graduate from `set time 22 59` after insertion 10 000 NPC; there is no countdown of this body in the evening. `set time` rearranges the entire population in the order of the array: the occupied point is replaced by the nearest free one, then `fixNpcPosition` checks the support and collisions (up to 41 radius × 12 directions). [Bridging](check_district.py) rejects incomplete control if it is explicitly transferred. To check the appearance of the body in the Society world, this run is not necessary.

 `origin` 's short check traced the same actor's pointer through sorting: **1943 → 5723**. Already at the start, its native position of `[41642,09; 2686,18; −17053,49]` at 2,17 m horizontally differs from the point of the district. In the already saved `91c35c063-warm-city-10k/run/session-warm-city.sav`, 09:00:22,578, the 5723 slot is a peasant with the goal `NW_BIGFARM_KITCHEN_OUT_01`: `[53660,34; 2678,25; −27571,73]`, turn −53,12°. Reading Society on the same millisecond gives `[41425,93; 2756,82; −16990,56]`: the difference **161,75 m horizontally**. In the next archive save, 09:01:28,307, the difference is 166,16 m. The first divergence precedes the evening shift: `npcscale` puts a person on real coordinates, v3 writes a waypoint, and `Society::reset` begins an active lesson on it, without an initial approach. This is the distance between two runs, not the body jump seen by the player.

**Synchronous control.** For clean routine, 23:00:20 processed 1 206 terms per **0,316 ms**, for the teacher, 2 004 for **37,796 ms**. This is a **together** promotion with publication. [Preparation in the background](#mass-shift-in-230020) this is only a change in the way of known mass-times. Effects depending on the native place, slot or overall RNG game require a separate order check.

The source data, both dispute logs, saves and logs lie in `~/.local/share/gothic-ai/mass-far-sim/694968608-resident-district/`. The isolated core contract passed, including seven days of decisions, separate speeds and reading intraseconds; window `check_walk` with the area off went to Ryzen. Checks on the order of the total RNG game, body transfers and million frame remain open.

Repeat without starting the game (from the root of the repository, after assembly `gothic-society-core-contract`):

```sh
d="$HOME/.local/share/gothic-ai/mass-far-sim/694968608-resident-district"
python3 reports/engine/2026-11-27-mass-far-sim/check_district.py "$d/clock" "$d/clock-resume"
c++ -std=c++20 -O2 -IJivat/common "$d/warm-read.cpp" \
    Jivat/build/common/society/libsociety-core.a -o "$d/warm-read"
python3 "$d/warm-witness.py" "$d/warm-read"
```

 `JIVAT_SOCIETY_CONFIG=<путь к fixture/config.json на машине игры>` is used for the game run with the teacher at start and boot.  `publish_ns` time includes advances to `last_due`; `queue_pops` — the number of deadlines in this call, not the number of unique residents.

## Body on the route

The starting point is already saved `clock/session-district-mid.sav` with 2 001 logic resident. The test bench takes the hero away from the farm and chooses `society meet 1000`. When the hero returns to a 60 m radius, the game tick puts `BAU_904_BAUER#1000` on its current edge. Checked floor profile rib, living support, slope, capsule and place for neighboring bodies. If seat is occupied, a short shift along or across the rib is allowed before the display. After transfer, search and read ID use native position.  v3 district section saves ID and **same** save slot; old-fashioned v1/v2 they read like areas without bodies.

**Checking with rendering, Ryzen.** Before approach - 1 053 native NPC, on the first frame of the meeting — 1 054. In this frame, `#1000` has no intersection, the difference between foot height and ground contact **0,07 cm**. From the last logical countdown to the place of appearance **46,6 cm**; there's a regular farmer of the same kind walking down the path. In the first implementation, their silhouettes overlapped: the usual collision of motion ignores the simplified neighbor, who will become physical in the same frame. In the course of the inspection, such neighbours are also taken into account. On the frame of the meeting, both stand separately; the camera is looking at the body of the chosen person ID. Through 0,67 it moved on 33,5 see, the target changed with `NW_BIGFARM_PATH_02` on `NW_BIGFARM_KITCHEN_09`; for the next 2, it passed 1,45 m.  45,67 from the distance from the first position - 19,65 m.

Verification files: `~/.local/share/gothic-ai/mass-far-sim/3623df11f-district-body/`.  `clear-render/` — `encounter.png`, `walking.png`, coordinates, purpose and sign of collision in `events.jsonl`.

**Continuation after download** (`clear-live/` and `restore-initial/`, dev-ubuntu). Before the first step, both ID and the native body are read: the same coordinates, the 225 slot, the 82 954 600 ms time and the target. Native NPC still 1 054. For 2 with in the straight and restored world, the body passed 145,24 and 145,19 cm to the kitchen. Through 45 with the state and the goal in two runs coincide, both positions on the support and without intersection, the distance between them **19,95 cm**. This is a divergence of the two sequels, not a shift in booting. The beat repeatability of native walking is not established: the save is shot on the 833-th ms of the test bench cycle, the phase of the 33/33/34 steps is reset when restarted. Window `check_walk` with the area off passed on Ryzen (3/3), local choice `scripts/check.py` — 34 test.

```sh
SAVE="$start/clock/session-district-mid.sav" scripts/bench.sh society-district-body "$out/live"
SAVE="$out/live/session-district-body.sav" scripts/bench.sh society-district-body-resume "$out/resume"
python3 reports/engine/2026-11-27-mass-far-sim/check_district.py --body "$out/live" "$out/resume"
BENCH_HEADLESS=0 SAVE="$start/clock/session-district-mid.sav" scripts/bench.sh society-district-body "$out/render"
```

**The boundary of the prototype.** One clearly chosen walking man in a clean routine; to check the dimensions of the native skeleton of its template is taken. If there is no space available, ID remains logical. After successful transfer, the body is playing native game, it does not return to the distant simulation. Selecting places before inserting now uses a search of the native population, not a million logical inhabitants. Transfer of individual solutions and armor, mass publication price and 120 FPS windows – separate checks.

## Mass shift in 23:00:20

On the load, the district finds the seconds of the schedule, common at least for 128 separate hours: a change of recording and the end of the class with a delay `StartDelay`. Threshold selects the amount of work to be transferred, not the shift participants. The second copy of the state with its own queues, RNG district, cache and spatial index passes until the next such period. The game continues to read the first. In the first step, which has reached the deadline, the game stream takes the prepared version as a whole and gives the old one for the next shift. If the employee is late, the game is waiting; if the clock has jumped over the prepared period, the remaining interval passes synchronously. Save writes only the now visible state. Background copy does not apply to native NPC, VM, physics or general RNG games.

**The result on the farm, dev-ubuntu.** With teacher, price for game stream in 23:00:20 drops from **37,796 before 0,050 ms**, wait — **0 ms**. The employee processed the same 2 004 events: 42,677 ms for the shift itself, 43,405 ms for the entire task. The full **screenless** step took 2,489 instead of 42,997 ms. In the 63 step window around the shift (4,0–6,1 from the script), the maximum was 3,955 instead of 42,997 ms. It's a single run on the mode, not a window run FPS.

 `BAU_904_BAUER#1` for 250 game MS is still `ZS_SAW`, first step after the term - own `ZS_SMALLTALK` and the path to `FP_SMALLTALK_NW_BIGFARM_HOUSE_SLD_02` with the beginning exactly in 82 820 s the. The farm is still there 1 970 residents within radius 160 groups checked, nearest ID 1422. In the middle of the way and after the arrival of **full-screen Society** coincided with synchronous: status, goals, reservations, counters, four words of the district generator and a queue with the order of events. For comparison of the shell of the save, the connection with the native body added to v3 is taken into account.

**Clean schedules:** 1 206  0,316 → **0,032 ms** game stream, preparation of the 0,366 ms shift itself, all 0,515 ms task, no waiting. Both checkpoints coincided by a stroke.  2,697 → 3,233 ms: Reducing the time of publication does not mean that each step of the game has become faster.

On the final assembly, a separate reading of the save with the `#1000` body before the first step and immediately after the clock is translated in two the change to 09:01 gave in both cases a 2 001 of the resident at the farm, the nearest one being `#1000`, the only body of this ID in the slot 225. The other one had a morning outlet 09:00:20.  `check_walk` without an area on Ryzen passed 3/3 in a separate window; the first attempt in the general window rested on the restriction around the 1 frame / s and timeout. Selection of `scripts/check.py` — 34 test.

Decision price – two sets of variable data, repeating events between deadlines and employee time. The new population at the time of publication is not enough. Unplanned mass arrival and exchange of armor with native game this mechanism is not covered. Before the memory check and other peaks, the result cannot be carried over to a million.

For memory, there is already a lower limit on [massif `State`](../../../Jivat/common/society/snapshot.cpp): with seven needs per inhabitant, there are 55 bytes of routine, 24 bytes of needs hours, `7 × 25` bytes of levels and speeds, 70 bytes of solutions and armor. Total **324 byte by version, 648 byte by two** - before queues, solutions and indices. With a million of these inhabitants, only these arrays would occupy 618 MiB. This is the calculation of the real allocated fields, not frozen RSS.  256 bytes target for permanently stored hot state requires changing data representation.

The next specific date is already visible in the saved queue: **23:12:21** arrives 1 834 walking resident with a teacher; in net routine – 1 206 watches representing 2 001 resident. The numbers are taken from `arrive` moving into `places/session-district-mid.sav` and `clock/session-district-mid.sav`, not from a single farmer sample. It's coming to a place and the potential competition for it, not another schedule change.

Checking at the previous entrances, without repeating 10k. `publish_ns` — all call on the game stream, including waiting, receiving a state and starting the next preparation; `wait_ns` — expectation. `worker_ns` — the whole job of the employee, the `worker_batch_ns` inside him is only a second of shifting. These durations cannot be added: preparation is carried out before publication. The `teacher-scenario/society-npc-district.bench` scenario differs from the regular one by one pause after the shift (`8466` instead of `8433` ms): so both control points are removed on the same steps as in the archive `places`.

```sh
d="$HOME/.local/share/gothic-ai/mass-far-sim"
before="$d/694968608-resident-district"
after="$d/b9085838d-district-shift"
check=reports/engine/2026-11-27-mass-far-sim/check_district.py
python3 "$check" --shift "$before/places" "$after/teacher"
python3 "$check" --shift "$before/clock" "$after/routine"
```

## Arrival in 23:12:21

**Game stream: 1,192 → 0,044 ms, employee waiting – 0 ms.** This is the price of one call to the area in the first step after arrival, including publishing and running the next preparation. Control and new version on `dev-ubuntu` downloaded one `teacher/session-district-mid.sav` in 82 943 000 gaming MS. In both cases, **1 841 deadline** was removed per second of arrival, **1 834 squatter** came in, the number of native NPC remained 1 053. The worker spent 0,891 ms on the very second of arrival and 5,189 ms with promotion from the save and search for the next peak. Two screenless runs took 10 and 8 seconds of execution on finished assemblies. This is not a measurement of the frame shown: in the same step, the test bench retains the state for reconciliation.

**Who got the chair.** Before arrival No323 already busy `BAU_904_BAUER#1737`; in the 5 area waiting.  1 834 came to `NW_BIGFARM_KITCHEN_09` 1 795 wanted to sit down 39 came with another occupation (`ZS_PEE`). No one has supplanted `#1737`: after the arrival of 1 800 waiting.  83 540 879 ms `#1000` is still going  83 541 357 ms is already on target and waiting without armor. It is the state that changes at the right time, not only its time in the journal.

The entire kernel snapshot in the first second of arrival (997 811 byte, SHA-256 `48a898d15cd0165e70b2685e9b3728aa4b2adc03305c119c8659d7f4e91b2232`) coincided with the independent synchronous image calculation from the archive save: all ID, reservations, signs of waiting, RNG area and the sequence of events. After the next 2 seconds, the test bench section of the district coincided with the old straight run. A new Mac game has also been tested: after residents entered 23:00:20, the clock was switched to 23:12, the arrival gave the same shot without an intermediate download.

**What changed.** In the area with mass shifts at loading and at the end of each background training, already passing hours by the second of arrival are considered. The search is carried out by groups of routes: unrelated routes with one term are summed up, one general routine remains one hour. For ≥128 hours, the time period competes with the next schedule change; on the game stream, the nearest term is selected from the ready-made lists, residents do not move over. It is only a choice of the moment of preparation: the previous queue loses real events and takes places in the same order. A new crowd that has arisen between two such views can be processed synchronously. The locals and the locals don’t share a chair and RNG; competition is tested inside Society.

Verification from the root of the repository:

```sh
d="$HOME/.local/share/gothic-ai/mass-far-sim"
a="$d/e0b75c957-district-arrival"
teacher="$d/b9085838d-district-shift/teacher"
# Convergence of saved runs without starting the game:
python3 reports/engine/2026-11-27-mass-far-sim/check_district.py \
  --arrival "$a/prepared" "$teacher" "$a/sync"
# Repeat: .bench-out/district/fixture/ in the source stand - the archived configuration of the teacher.
SAVE="$teacher/session-district-mid.sav" BENCH_HOST=dev-ubuntu \
  JIVAT_SOCIETY_CONFIG=../../../source/.bench-out/district/fixture/config.json \
  scripts/bench.sh society-npc-district-arrival "$a/repeat"
```

 `$a` also contains `reference.txt`, `arrival-reference.cpp` and raw synchronous core images in 83 540, 83 541 and 83 570 s

## Area memory during loading and change

** 2 001 Resident with Teacher Has Largest Measured Expenditures – Decision Buffers.** After the change, both versions of the area have already finished the calculation and do not contain active menu bars, but their buffers are still holding **30,99 MiB**.  **26,18 MiB** is the `own` and `options` traits that [teacher](../../../Jivat/common/society/decide.cpp) does not read. For comparison, all the permanent individual `State` arrays in the two versions are taken together **1,24 MiB**.

**Controlling.** Two screenless runs on `dev-ubuntu`, build `7e89a65d5` with time meters, 5 and 7 run seconds. Both loaded the farm into 22:59 with the same 1 053 native NPC. Only a section has been removed from the control save `resident-district`; the contents of all other 28 042 records matched the ZIP.  RSS — `VmHWM` Linux process: Reset meter at start of boot, before shift and immediately after publication. In the peak difference table **two processes in the same interval**, not the sum of the area allocations.

| Interval to the reference point | No neighborhood, MiB | With the neighborhood, MiB | Growing, MiB |
|---|---:|---:|---:|
| Saving loading complete, 22:59:00 | 649,20 | 659,39 | **10,20** |
| Countdown to shift, 22:59:59,929 | 687,80 | 695,95 | 8,14 |
| Preparation and publication, prior to 23:00:20,229 | 688,06 | 718,31 | **30,25** |
| After publication, before 23:02:23; the second copy has already prepared the arrival | 689,15 | 734,52 | **45,37** |

Before reading the section itself, the difference in RSS was 0,016 MiB. Once published, the former visible copy itself goes through a shift while preparing the result for 23:12:21: this explains why the large buffer remained with **both** copies. In 23:02:23, the section of the district coincided with the previous run by the teacher byte (2 881 869 byte). Last countdown is made by **record** of this save: the peak of the record itself is not measured.

**What's highlighted.** Below are array capacitances (`capacity × sizeof`), not self-measurements RSS. Sparse indices of places and routes, allocator overhead and total world data were not distributed to residents.

| Data | Size on the farm | Lifetime |
|---|---:|---|
| Individual `State` arrays, both versions | 1 296 648 byte, **648 byte/resident** | Constant: 55 byte routine, 199 needs, 70 solutions per version.  256 byte benchmark has already been exceeded without queues and menus. |
| ID, schedules, features, table of conformity of residents | 943 348 byte, **471,4 byte/resident** | One common copy of these arrays and rows, measured on the same upload and configuration. Area source code (1 839 831 bytes) is stored separately. |
| Timelines and event logs, both versions | 985 152 and 1 048 576 byte | Capacity to end of measurement; number of live records changes. |
| The output decision buffers, both versions | **32 492 368 byte** | Including 27 451 200 bytes of features 5 008 400 byte of the usual menu with masks and ID, 32 768 byte of selected actions. |
| Internal core menu and teacher assessments | 2 699 264 and 243 200 byte | The largest game on one version; not included in the previous line. |

Biggest party — **1 900 decision-making**.  [coder](../../../Jivat/common/society/encode.cpp) writes 78 numbers about the inhabitant and 54 for each of the 32 possible actions: exactly `1900 × (78 + 32 × 54) × 4 = 13 725 600` bytes per copy. Teacher evaluates a regular menu and mask based on simulation state. Therefore **first change before 10k Do not build these two arrays of characters for the built-in teacher of the district**. Menu order, RNG and application of choice need not be changed; consumers of signs still need them. The 26,18 MB potential refers to dedicated buffers on this farm, not guaranteed falls RSS. Even after their removal, there will remain a separate task to reduce the 648 byte of the hot state.

Convergence without starting a game:

```sh
d="$HOME/.local/share/gothic-ai/mass-far-sim/7e89a65d5-district-memory"
python3 "$d/memory-report.py" "$d"     # оба пика, ёмкости, сверка сейва с архивом
cat "$d/static.log"                    # неизменяемые данные жителей
```

There are also saves, scripts, magazines and `probe.patch`. Measurement inserts are not included in the engine. To check the change, one repeat with the area from the same save is enough: compare the containers and peak with this pair, and the contents of the section with the archive. Recalculating the native control and extrapolating the result of two thousand per million is not required.

### Area Solutions Without Network Signs

**After the change, the peak RSS process decreased from 734,52 to 708,10 MiB (−26,42 MiB).** To choose a class according to the rules, the district now requests only a menu and a mask of acceptable actions (`advanceToMenu`). A conventional `advance` uses the same menu and then encodes the old features, including for neural networks and recording training data.

One screenless replay on the `dev-ubuntu` borrowed 8 seconds: same save in 22:59, script configuration and measurement inserts, 2 001 resident and 1 053 native NPC. Controls taken from [previous](#area-memory-during-loading-and-change). The difference in the last column is relative to the saved run with the same native NPC, but without the area.

| Peak RSS before countdown | District to, MiB | District after, MiB | Growth to a world without a district, before → after, MIB |
|---|---:|---:|---:|
| Loading a save | 659,39 | 659,23 | 10,20 → 10,04 |
| Publication of the shift, 23:00:20,229 | 718,31 | 705,16 | 30,25 → 17,10 |
| The next arrival is prepared, 23:02:23 | 734,52 | 708,10 | **45,37 → 18,95** |

Both versions of the district passed the same largest batch of 1 900 solutions. Capacity `own` and `options` in this batch and at the end of the run **zero-version**; all weekend decision buffers together reduced by 32 492 368 up to 5 041 168 byte. In 23:02:23, all **2 881 869 byte** sections of the area coincided with both previous runs, including states, armor, RNG and queue; SHA-256 `26f1a6476dc8de0283b7b16d744371b1020541592d6114efbacefc6b13e3c701`. For a permanent individual state, you still need 648 bytes per resident at the reference point 256.

Build checks without measurement inserts: 34 test and `gothic-society-core-contract` passed. On Ryzen, the contract checked the signs for the network bytes into bytes and lost seven days with decisions. In window `check_walk`, frame rate dropped from 30 to 1, and Cavalorne's return journey interrupted the server timeout. Repeat to Ryzen with no display (640×360, 30 FPS limitation), without changing the script and timeout: **3  3 checks passed**.

Repeat the reconciliation of saved results:

```sh
d="$HOME/.local/share/gothic-ai/mass-far-sim"
r="$d/6a31f59b3-menu-only"
python3 "$r/check-menu-memory.py" "$d/7e89a65d5-district-memory" "$r"
```

## Compression of state and regions to a million

29 november 2026. By the decision of the user, full `.socnet` training is postponed to C6; work order `память/регионы → двусторонние тела → лестница 10k/100k/1M`.

### What's changed

1. **Hot `Society::State` compressed from 324 to 153 B/resident per version** (while maintaining `double` for `needLevel` and byte parity with the engine):
   -  `needDecay` and `needRate` (−112 B/resident) arrays are removed both are calculated on the fly from `World::npcDecay`, `seed`, `needState` (2 B) and flags `NeedMoving`/`NeedInactive`;
   -  7 need zones are packed in 2 bits in `needZones` (2 B instead of 7 B);
   -  `State` timestamps translated to `SimTime` (`int32_t`, up to ~68 game years)  `Seq` (`uint32_t` with renumbered before overflow), `Pending` recording compressed from 24 to 16 B;
   -  `Society::serialize` checkpoint received 2 version, while `deserialize` kept reading the old version 1;
   -  `SimConfig::movementEventsOnly` mode for the area is added (only change of position events are written in the journal, the buffer is reset after `compact`).
2. **Common flow-safe caches `Society::SharedCaches`:** with 80 regions (100k the) first measurement showed +461,5 MiB RSS due to 80 copies of `Nearby`/`Paths` (~5,8 MB `Sim`). Removal of `Paths` and `Nearby` into one shared `SharedCaches` on `WorldTemplate` (lock-free reading `Nearby` by `atomic`, `shared_mutex` for `Paths`) removed duplication and accelerated multi-regional run in the **9,1 once**.
3. **The spatial index and regions in `ResidentDistrict`:**
   - `std::map`/`std::set` replaced by an intrusive list in flat arrays (`groupOf`, `prevInGroup`, `nextInGroup` — 12 B / resident), a pool of groups, `unordered_map` cells and a visit stamp in the `nearby()`;
   -  `DecisionBatch` peak buffers are released after step (`batch_bytes` = 0 at rest);
   - the original JSON template is compressed via `miniz` with `shrink_to_fit`, and with `decisions=true` it is not duplicated `rows.key`;
   - `ResidentDistrict` supports independent regions (`format: "society-regions", version: 1`) with general `WorldTemplate`, limited training pool `PrepPool`, lazy `PrepareLead` preemption window (1 copy of `State` stored in a calm state per region) and global threshold `nextWake`;
   - the district save is updated to v4 (multi-regional, with compressed templates), with `load()` reading old ones v1–v3.

### (Mac M1 Pro, teacher with 7 needs)

Autonomous core test bench with `SharedCaches` (`movementEventsOnly=true`, running 1 game hour after start, real RSS process through `mach_task_basic_info`):

| Regions | Residents | Hot `State` | The rise of RSS to the world | B/resident (all RSS) | Initialization |  1 h run (10 streams) |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 253 | 153 B | 6,08 MiB | 5 087 | 0,4 ms | 0,1 ms |
| 8 | 10 024 | 153 B | 10,72 MiB | 1 121 | 2,5 ms | 4,9 ms |
| 80 | 100 240 | 153 B | 42,09 MiB | 440 | 23,2 ms | 36,9 ms |
| **800** | **1 002 400** | **153 B** | **276,22 MiB** | **289** | **232,1 ms** | **348,1 ms** |

In the game runner `gothic-body-runner` (windowless on Mac, `NEWWORLD.ZEN`, 1 053 native NPC):
- **Backward compatibility v3:**  `b9085838d-district-shift/teacher/session-district-mid.sav` (2 001 resident  v1 checkpoint in v3) shell loaded and passed `society-npc-district-arrival` with the same  `BAU_904_BAUER#1000` coordinates and expectation in 23:12:21 (`state_bytes` 318 657 B = 159 B/resident `index_bytes` 54 536 B `batch_bytes` 3 986 B).
- **50 (100 050 of individual residents with a teacher):** full run through the 23:00:20 mass shift and v4 (`22 МБ` to the world with native Khorinis) kept 15 with the; download v4 and continue – 7 with the coincidence of states and routes in different regions (`state_bytes` 15,57 MiB = 159–163 B/resident `index_bytes` 2,50 MiB = 26 B/resident, `batch_bytes` 0).
- **The kernel contract:** `gothic-society-core-contract` the game was completely passed on these data (including a new check of the byte match of `SharedCaches` with local cache and `sizeof(Pending) <= 16`).

*Next phase of the plan:* bilateral body life cycle in `ResidentDistrict` (automatic radius materialization with state/armor transfer and dematerialize back to the logical resident as the hero leaves,)then complete staircase 10k/100k/1M windowy 120 FPS on Ryzen.

## Bilateral life cycle of bodies

29 november 2026. Step 2 of plan (`память/регионы → двусторонние тела → лестница 10k/100k/1M`).

### Implemented features

1. **`Society::syncActor(Sim&, uint32_t npc, ActorSync)`** ([society.h](../../../Jivat/common/society/society.h), [sim.cpp](../../../Jivat/common/society/sim.cpp), [decide.cpp](../../../Jivat/common/society/decide.cpp)):
   - returns the dematerialized resident to an event simulation at his actual waypoint (`World::points`), releasing old armor (selected occupation and routine), updating the segment of needs and launching the continuation of the path to the current goal of the routine;
   - when the body dies, the slot is inactive (`state=NoState`, `stateEnd=NeverSimTime`, `NeedInactive`) without resurrection or unnecessary events; both outcomes are validated in `snapshot.cpp` and fixed in `gothic-society-core-contract`.
2. **Automatic double-sided pool in `ResidentDistrict`** ([residentdistrict.h](../../../Jivat/common/world/residentdistrict.h), [residentdistrict.cpp](../../../Jivat/common/world/residentdistrict.cpp)):
   - it is enabled via `JIVAT_SOCIETY_DISTRICT_BODIES=<N>` or `society bodies <N>` booth command (by default 0 – compatibility with old test benchs); `society meet <id>` preserved as a fixed body;
   - **materialization (≤ 60 m, up to 4 tel/tic):** it works for walking and standing people, including with individual decisions of the teacher (`Mode::Chosen` transfers `actEnd`); used stored `hp` from a sparse table `overrides`;
   - **dematerialization (> 75 m, shutter speed ≥ 1 s, out of frame and visible shadow by `World::societyVisibilityBlocker`, not in combat/talk/knockout):** save the altered `hp` or sign of death in a sparse `overrides` (0 bytes for untouched residents), synchronize the point back through `Society::syncActor`, reset an outdated background copy of the region, and remove the native body through the `World::removeNpc`;
   - `nearby()`  `resident()` counts living bodies and dead without double counting; saving updated to **v5** (active bodies + `overrides` + `autoMaxBodies`) with reading **v1–v4**.

### In-game check (Mac, `gothic-body-runner`, Onara Farm with Teacher, `society bodies 8`)

| Scenario point | `active_bodies` | `materialized` / `dematerialized` | `native_npcs` | `nearby` (`residents` / `nearest`) |
|---|---:|---|---:|---|
| Start (at Xardas's) | 0 | 0 / 0 | 1 053 | — |
| After the 23:00:20 (shift far away) | 0 | 0 / 0 | 1 053 | — |
|  1 approach to farm + save v5 | **8** | 8 / 0 | **1 061** | 1 967 / `#1424` |
| Care to Xardas (> 75 m) | **0** | 8 / **8** | **1 053** | 0 / `null` |
| Repeated approach (+72 games) | **8** | **16** / 8 | **1 061** | 1 963 / `#625` |
| Downloading the v5 save → departure | 8 → **0** | 0 / **8** | 1 061 → **1 053** | 1 967 → 0 |

 `farm.json` in RAM after `shrink_to_fit` — **185 727 B** (instead of 2,02 MB).

## The stairs 10k / 100k / 1M and 120 FPS windows on Ryzen

29 november 2026. Step 3 of plan (`память/регионы → двусторонние тела → лестница 10k/100k/1M`).

### What is improved by measuring the stairs

1. **The deadline miss in the first step 100k** (`wait_ns = 389,9 мс`, `missed_deadlines = 1`) two-fold:
   - `82800` (`23:00:00`)  `82820` (`23:00:20`, `StartDelay = 20 с` latency) is separated by just 20 game seconds (`1,38` real second  lockstep `~160 мс`), and the preparation of `82820` only started after publication `82800`;
   - `SharedCaches::length()`/`route()` they took `std::shared_lock` on one mutex on each call from the pool  Linux (`pthread_rwlock`) slowed down the `23:00:20` batch in 5× (`42,7 → 211 мс` per region).
   - **Correction:** `thread_local` L1-cache before `SharedCaches::length()`/`route()` (key `(cacheId, key)`, without mutex hits), chain preparation of a close deadline (`follow - target ≤ 120 с`, i.e. `82800 + 82820` in one `PrepareLead`)window, take out the `Timeline` build/remove to `PrepPool` and parallel rewind regions at large clock hops (`> 600 с`).
2. **Analysis of `frameprofile.csv`  1M** it is shown that between ~200 mass shifts of individual decisions/games  across 500 regions was performed synchronously on the main stream (`+4,8..11,8 мс` every 69 ms).
   - **Correction:** non-blocking `bgWave` background wave on `PrepPool` (`in-place`, without extra copies and RAM) for the usual step-by-step promotion of distant regions without active bodies; when `nearby`/`resident`/`save`/materialization is applied, the wave is synchronized (`syncBgWave`).
3. Team of the `society status` booth (works with and without the area) and the `rss_bytes`, `peak_rss_bytes`, `max_advance_ns`, `total_wait_ns`, `missed_deadlines` added to the `testbench_society_export.cpp`.

### Screenless staircase (`dev-ubuntu`, `gothic-body-runner`, teacher with 7 needs, `JIVAT_SOCIETY_DISTRICT_BODIES=8`)

Screenplay [`society-npc-district-ladder.bench`](../../../scripts/bench/society-npc-district-ladder.bench) (`NEWWORLD.ZEN`, `1 053` native NPC,  `set time 22 55` → `23:00:00` and `23:00:20` → Farm approach → 75 m care). Budget `dev-ubuntu`: 3 run (10k and 100k before editing L1/chain 1M after editing).

| Step | Regions | Residents | `state_bytes` (B-bit.) | `index_bytes` | Peak RSS process | `23:00:20` `publish_ns` | `wait_ns` / slip-up | Pool bodies (`active` → care) | `native_npcs` |
|---|---:|---:|---:|---:|---:|---:|---:|---|---|
| 10k | 5 | 10 005 | 1,56 MIB (163 B) | 0,25 MiB | 756,3 MiB | **0,020 ms** | 0 / 0 | 0 → **8** → **0** | 1 053 → 1 061 → 1 053 |
| 100k (up to L1/chain) | 50 | 100 050 | 15,57 MIB (163 B) | 2,53 MiB | 906,2 MiB | 390,0 ms (clean swap **0,099 ms**) | 389,9 ms / 1 | 0 → **8** → **0** | 1 053 → 1 061 → 1 053 |
| **1M (after L1/chain)** | **500** | **1 000 500** | **155,7 MIB (163 B)** | **25,3 MIB (26,6 B)** | **2,20 GiB** (growth **~1,52 GiB**) | **0,114 ms** (`1 001 614` events) | **0 / 0** (`ready_at_due=true`) | 0 → **8** → **0** (`nearby` 984 771) | 1 053 → 1 061 → 1 053 |

### Windowed 1440p on Ryzen (control vs 1 000 500 additional residents)

Stand Ryzen 3950X / RTX 3080, Vulkan (RT/GI according to card rule), `2560×1440`, `BENCH_VID_RES=0`, `RYZEN_BENCH_CLASS=quiet`, `cadence normal`, [`society-npc-1m-windowed.bench`](../../../scripts/bench/society-npc-1m-windowed.bench). Two runs on one cached `93e2436f1288` build (59 control with, `+1M` 70 control with).

- **Memory (full process 1440p):** control of peak **1 830,2 MiB**, `+1M` peak **3 362,6 MiB** → net gain RSS per **1 000 500 individual** (including 7 needs  `PrepareLead`) — **+1 532,4 MIB (+1,50 GiB)** at limit `≤ 2 ГиБ`. At the start (up to the `PrepareLead` window) increase **+410,2 MiB** (`430 Б/жителя`).
- ** `23:00:20` in the live market (`1 001 614` events across 500 regions):** `publish_ns = 0,250 мс`, `ready_at_due = true`, `wait_ns = 0`, `total_wait_ns = 0`, `missed_deadlines = 0`.
- **Poole bodies on the farm:** `0 → 8 → 0` (`native_npcs`: `1 053 → 1 061 → 1 053`).

Frame intervals shown (`begin_ns` in `frameprofile.csv`, MS; GPU 3,34–4,10 ms mean, `fence_poll` 0,011–0,017 ms – frame limited CPU):

| Window | Mode | Staffing | FPS | Mean | p50 | p95 | p99 | Max | >8,33 ms | >16,67 ms | CPU mean / p99 | GPU mean / p99 | `tick − subzones` mean / p99 |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `quiet` (forest, 22:57) | control | 1 095 | 182,5 | 5,48 | 5,42 | 6,00 | **6,75** | 8,18 | 0 | 0 | 5,47 / 6,73 | 3,34 / 4,00 | 0,095 / 0,137 |
| `quiet` (forest, `PrepareLead`*) | **+1M** | 960 | 158,8 | 6,30 | 5,95 | 7,31 | 9,31 | 78,95 | 15 | 3 | 6,28 / 9,29 | 3,48 / 4,29 | 0,587 / 1,523 |
| **`market-shift` (market + 23:00:20)** | control | 1 820 | 182,0 | 5,49 | 5,40 | 6,11 | **6,81** | 19,29 | 7 | 1 | 5,48 / 6,80 | 4,05 / 4,71 | 0,099 / 0,142 |
| **`market-shift` (market + 23:00:20)** | **+1M** | 1 715 | **171,5** | **5,83** | **5,71** | **6,77** | **7,69** | **14,96** | 10 | **0** | 5,82 / 7,67 | 4,10 / 4,76 | 0,222 / 1,325 |
| `farm-approach` (farm + 180°) | control (1 053) | 1 269 | 157,7 | 6,34 | 5,61 | 8,28 | 9,64 | 19,29 | 59 | 3 | 6,33 / 9,63 | 3,96 / 4,65 | 0,102 / 0,167 |
| `farm-approach` (+8 living bodies) | **+1M** (1 061) | 1 156 | 143,8 | 6,95 | 6,34 | 8,87 | 9,97 | 19,29 | 211 | 1 | 6,95 / 9,96 | 4,06 / 4,69 | 0,133 / 0,296 |
| **`after-leave` (forest)** | control | 1 121 | 186,6 | 5,36 | 5,33 | 5,83 | **6,21** | 8,00 | 0 | 0 | 5,35 / 6,19 | 3,40 / 3,91 | 0,095 / 0,144 |
| **`after-leave` (forest)** | **+1M** | 1 079 | **179,7** | **5,57** | **5,52** | **6,14** | **6,37** | **7,08** | **0** | **0** | 5,56 / 6,37 | 3,43 / 4,12 | 0,126 / 0,196 |

**Honest review of reservations:**
- \*  `quiet` `PrepPool` (8 streams) is still in the process of completing the preparation 500 regions of `82800 + 82820` within the 4 stream quota of `gq` (`--threads 4`), which caused the main stream to be displaced (`p99 9,31 мс`, one cgroup burst 78,95 ms). After the completion of the preparation window (`market-shift` and `after-leave`), the frame holds **171,5–179,7 FPS** at the end of the frame **p99 7,69 and 6,37 ms (≤ 8,33 ms)**;  `after-leave` is generally **0  > 8,33 ms** (`max 7,08 мс`), and the price of the area by average frame is `+0,031 мс` (`+0,123 мс` in `market-shift`).
- In `farm-approach`, even control (without area) has `p99 9,64 мс` on a sharp reversal on the 180°;  `+0,33 мс` p99 difference in `+1M` (`9,97 мс`) – the work of 8 additionally materialized live native NPC in the frame (`wl 2,16 → 2,40 мс`, `finish_step 1,36 → 1,52 мс`), while the contribution of the area itself — `+0,031 мс` mean.
- The raw outputs of all 5 runs are saved in `~/.local/share/gothic-ai/mass-far-sim/step3-1m-120fps/`.

Reproduction of window pairs on Ryzen (if `data/society/{farm.json,regions-1m.json,config/*}` is present in the `~/gothic-ai/e2e/mass-far-sim/`):

```sh
BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet TEMPEST_WINDOW_SIZE=2560x1440 BENCH_VID_RES=0 JIVAT_BENCH_VISIBLE=1 \
  WORLD=NEWWORLD.ZEN scripts/bench.sh society-npc-1m-windowed .bench-out/step3-windowed-control
BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet TEMPEST_WINDOW_SIZE=2560x1440 BENCH_VID_RES=0 JIVAT_BENCH_VISIBLE=1 \
  WORLD=NEWWORLD.ZEN JIVAT_SOCIETY_DISTRICT=../../../data/society/regions-1m.json \
  JIVAT_SOCIETY_CONFIG=../../../data/society/config/config.json JIVAT_SOCIETY_DISTRICT_BODIES=8 \
  scripts/bench.sh society-npc-1m-windowed .bench-out/step3-windowed-1m
```
