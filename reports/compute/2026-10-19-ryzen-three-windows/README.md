# Three e2e windows on Ryzen – a replay after a review #246

## October 19 Outcome: orders, calm and bandits Divide Slots

**Measurement method.** Three `scripts/ryzen.sh e2e` in parallel, in the first attempt did not cross: in the common queue waiting for strangers quiet- both exclusive applications and general games went one at a time in the slot 0. So all the rounds below went as measured #246one quiet- general queue reservation (12 streams 15 GB, 6 GB VRAM, all slots,)inside it the games were launched immediately through a private queue. Now it's `scripts/ryzen-round.sh`. `LLM=fake`, FPS —  `mean_fps` average `game.log`.

**orders.** The reason for the falls is the arrangement, not the waiting by the clock: the wolf Cavalorna stood behind the fold of the field (section below, #258). On `main` after #258:

| Run | orders | FPS |
| --- | --- | ---: |
| mixed-round 1 (c bandits and calm) | 13/13 | 93,4 |
| mixed-round 2 | 13/13 | 107,7 |
| mixed-round 3 | 13/13 | 88,1 |
| test-round `scripts/ryzen-round.sh` | 13/13 | 100,8 |
| quietly | 13/13 | 107,2 |

Plus 6/6 triple copies and 1/1 single on the branch #258.

**calm.** The code hasn't changed. Repeat the single failure from the first measurement #246 it failed: it did not start an attack `ZS_STAND_ARMSCROSSED`addressee `partner`. There are no lairs of that failure.

| Run | calm | FPS |
| --- | --- | ---: |
| mixed-round | 5/5 | 86,3 |
| three copies | 3 × 5/5 | 79,2 / 78,7 / 78,6 |
| mixed-round 1–3 | 3 × 5/5 | 79,6 / 80,7 / 79,2 |
| test-round `scripts/ryzen-round.sh` | 5/5 | 80,4 |
| quietly | 5/5 | 111,8 |

**fight_reactions_bandits came out `e2e_display_exclusive`.** The reasons for the flap are static in the previous direction of the battle and the stop race: server auto protection managed to start a swing before the battle H. After moving the arena to open ground and confirming idle ahead of H — 6/6 in two triple rounds, the singles `bandits` and `flee` passed.  3000 threshold of gaming MS saved; rundown.

Twice in a day, the game killed SIGKILL in the first seconds: status 137, `oom_kill=0`, kernel records and `systemd-oomd` no. Of the three games in the round, one died, so it's not a `pkill` by name. Source not found, similar to 18 cases of October.

## bandits: open arena and response window

 `codex/bandits-window` branch - from `origin/main`, without transfer #264. Causes of falls: statics closed the previous battle line, and server auto defense launched Cavalorne swing between surveillance and the stop. Now the arena in the center of `FARM1_FIELD`, check the placement - native beam and 150 cm in both fighters. After stop is confirmed, the script waits for idle and the open line, then gives the H.  H time is synchronized to receive Result before restarting coroutine; auto protection is disabled only until the window closes and returns in the border packet;  `[H−100,H]` or H swings are a preparation error.  3000 threshold of game MS, front of retaliation and clean window saved.

Commands: `scripts/ryzen-round.sh bandits-idle-{a,b} fight_reactions_bandits fight_reactions_bandits fight_reactions_bandits`, `scripts/ryzen-round.sh bandits-idle-solo fight_reactions_bandits`, `scripts/ryzen-round.sh bandits-idle-flee fight_reactions_flee`. Quiet Armour, `LLM=fake`, Triple Games Divide Slots Through Themselves `ryzen-round.sh`. FPS —  `mean_fps` average `game.log`.

| Run | Checks | Code | FPS | Slot |
| --- | --- | ---: | ---: | ---: |
| a-1 | 6/6 | 0 | 72,1 | 0 |
| a-2 | 6/6 | 0 | 76,2 | 1 |
| a-3 | 6/6 | 0 | 75,3 | 2 |
| b-1 | 6/6 | 0 | 74,0 | 0 |
| b-2 | 6/6 | 0 | 75,4 | 1 |
| b-3 | 6/6 | 0 | 75,0 | 2 |
| bandits single | 6/6 | 0 | 101,0 | 0 |
| flee single | 2/2 | 0 | 80,1 | 0 |
| bandits corrective F3 | 6/6 | 0 | 106,1 | 0 |
| bandits  30 FPS, triple round | 3 × 6/6 | 0 | 28,0 / 27,8 / 26,9 | 1 / 0 / 2 |
| flee limit-bound 30 FPS | 2/2 | 0 | 27,8 | 0 |

Totally: **6/6 under load and both singles passed;  F3 — 50/50 checks done**. All right 16 H - with a quiet Cavalorne, an empty target and an open line;  0–1025 game responses, all windows clean. No errors in preparation and no SIGKILL/137. `bandits` stripped off the exclusive window. **73 module and Ruff test passed**;  pytest and e2e regression did not start. After fixing F3, `scripts/ryzen-round.sh bandits-review-f3 fight_reactions_bandits`: 6/6 is executed 0, 106,1 FPS. Regression test checks Result → front defender → contact before resuming waiting coroutine: self-defense is called exactly once. Logs outside git: `.ryzen/round/bandits-idle-{a,b,solo,flee}-*/` and `.ryzen/round/bandits-review-f3-*/`.

While the task was going on, in `main` limit e2e `E2E_MAX_FPS=30` (his acceptance `bandits` left out). Therefore, after the merger of `main` into the branch, `scripts/ryzen-round.sh merged-30fps` (three `bandits` at once) and `scripts/ryzen-round.sh merged-30fps-flee`: **3/3  26,9–28,0 FPS and `flee` 2/2  27,8 FPS** were executed, all codes were executed 0. Logs: `.ryzen/round/merged-30fps*-*/`.

## orders: kavalorn

19 october, branch `codex/fps-orders`. The reason for the falls is the arrangement: `story_spawn` put the wolf in the direction of the hero, without checking the ground or visibility. After `follow`, this direction changed; the wolf was behind the fold of the field, and increasing the waiting did not help.

Now the training selects the regular support points in 13–16 m from Cavalorne, one per direction. Creating via `story_spawn` saves the wolf tag: it is needed to confirm the killing between packets `beasts`. The script waits for `threaten` to be the new wolf, takes the hero away and lets Cavalorne turn around. Failed attempt removes its wolf via `kill` and tries the next point. In the log are the coordinates of the point of creation, the position of Cavalorne, the visible wolf and the native ray. Before the body stops, the script waits until the asynchronous retreat order actually turns on the following.

Checks saved: wolf further 10 m from companion and 15 m from hero, beam clear, automatic protection until order no. `wolf_ready`, `attack_without_focus`, `attack_before_bite`  `wolf_unheard` retains its original meaning.

Two triple rounds are executed with a given `ryzen-round.sh`: one quiet reservation of the general queue per round, inside three games at once. Single launch – ordinary `scripts/ryzen.sh e2e` with `LLM=fake`, in prepared copy `orders-1`. FPS — the average `mean_fps` from the game log, according to Helper.

| Run | Checks | Medium FPS | Slot | Seconds e2e |
| --- | --- | ---: | ---: | ---: |
| a-1 | 13/13 | 81,0 | 0 | 63 |
| a-2 | 13/13 | 80,5 | 1 | 46 |
| a-3 | 13/13 | 82,0 | 2 | 54 |
| b-1 | 13/13 | 76,3 | 0 | 46 |
| b-2 | 13/13 | 44,1 | 1 | 103 |
| b-3 | 13/13 | 78,6 | 2 | 47 |
| single | 13/13 | 110,7 | 0 | 64 |

Total: **6/6 under load and 1/1 individually**, all codes 0. In the triple rounds, the wolf was in 13,64–14,94 m from Cavalorne and 18,33–19,79 m hero; rays 6/6. Different points are used: `NW_FARM1_FIELD_05`, `NW_FARM1_OUT_12`, in single — `NW_FARM1_OUT_04`. Hero saved 5000 HP in all seven checks of the attack.

Ruff passed; `test_beasts.py` and `test_talk.py` — **57 passed  5,21 with**.  `scripts/ryzen.sh` Temporary Editing Restored to Single Launch and Not Into Commite. Raw logs off git: `.ryzen/fps/orders-{a,b}-{1,2,3}-orders/`, `.ryzen/fps/orders-solo/`. No active or pending applications for this task after verification.

## Frozen after the revue #246

Both remarks corrected: Co-start requires `--display --display-shared`, old bids take up all slots; `story.json` it is kept in `$state/data` under lock and key worktree. Inworld-the cache remains separate for each run. Bench and non-standard e2e windows run exclusively.

Three final triple rounds completed: `orders` — 1/3, `fight_reactions_bandits` — 2/3, `calm` — 3/3. The condition for the removal of both combat exceptions is not fulfilled, so they are retained; `orders` added to the list due to wolf training. The scripts haven't changed.

Screen — 1920×1080. Tempest now the `TEMPEST_WINDOW_SIZE` is observed and `Maximized`; `TEMPEST_WINDOW_POS` is applied via `XCreateWindow`, `USPosition` and transfer after `MapNotify`. The wrapper sets (100,100), (800,100), (100,560). Actual client areas: 640×360 in (100,137), (800,137), (100,597); shadow frame: 690×447 in (75,75), (775,75), (75,535).  36 counts `xwininfo` with three games — **0 customer intersections and frameworks**.

Launches: `LLM=fake`, `TIMEOUT=600`, three different `RYZEN_WORKTREE`. Used a copy of the new `gq` in the task directory. The general queue issued for each round of reservations **quiet, 12 streams, 15 GB RAM, 6 GB VRAM, all slots**; inside were three shared applications on 4 stream / 5 GB / 2 GB with life check armor. For measurement, the previous exceptions forced to divide slots only in the local SSH helper. This is three games in a quiet machine; the rules of `gq` classes have not changed.

Duration – time of game order without downloading source, assembly and queue. FPS — sum of frames/sum of time of full 10-second intervals from the existing `JIVAT_FPS_LOG=1`  AppCadence; includes loading and time after completion of shorter adjacent games. Single launches below - on the same final binary. `memory_peak` — all cgroup, including page cache, in GB.

| Scenario | Mode | Result (code) | Seconds | Medium FPS | `memory_peak`, GiB | `oom_kill` | Application/slot |
| --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| `orders` | singly | passed (0) | 45,1 | 111,7 | 0,978 | 0 | `3243ab79b5b5` / 0 |
| `orders` | threesome, round 1 | fell (1) | 38,2 | 80,8 | 0,973 | 0 | `0830208d7529` / 1 |
| `orders` | threesome, round 2 | fell (1) | 38,1 | 82,2 | 0,953 | 0 | `a907f9029a51` / 1 |
| `orders` | threesome, round 3 | passed (0) | 45,4 | 92,6 | 0,944 | 0 | `07e737a0c4e0` / 1 |
| `fight_reactions_bandits` | singly | passed (0) | 29,2 | 101,2 | 1,024 | 0 | `6e51e75b6149` / 0 |
| `fight_reactions_bandits` | threesome, round 1 | fell (1) | 33,1 | 77,4 | 1,016 | 0 | `77155d65a25b` / 0 |
| `fight_reactions_bandits` | threesome, round 2 | passed (0) | 30,9 | 76,6 | 0,973 | 0 | `4502fda38162` / 2 |
| `fight_reactions_bandits` | threesome, round 3 | passed (0) | 31,1 | 76,7 | 0,983 | 0 | `357e10fc622c` / 0 |
| `calm` | singly | passed (0) | 27,1 | 108,4 | 0,997 | 0 | `50f9d02bba8b` / 0 |
| `calm` | threesome, round 1 | passed (0) | 27,9 | 80,2 | 0,982 | 0 | `fee7246e2829` / 2 |
| `calm` | threesome, round 2 | passed (0) | 28,1 | 81,1 | 0,951 | 0 | `4e6177932298` / 0 |
| `calm` | threesome, round 3 | passed (0) | 27,9 | 78,9 | 0,946 | 0 | `0d50297f54c5` / 2 |

 `orders` in the first two rounds: `wolf=None`, beam to wolf closed, 1931–1934 cm. This failure of preparation was in the preliminary single launch. First round fight: `BDT_1014_BANDIT_L_fights_3s failed`, no response for 3. The previous `npc_idle` timeout did not repeat itself in these rounds. The fall was preserved by visible windows and FPS 77–93. To separate the influence of the layout, the corrected window size and quiet armor, this measurement does not allow.

All nine `oom_kill=0` peaks 0,944–1,016 GiB: limit 5 GB not reached, memory did not increase. The result code refers to the script; the game was then stopped by the sleeves SIGTERM/143.

The load was taken off every time 2 through `nvidia-smi --query-gpu=utilization.gpu,utilization.memory,memory.used --format=csv,noheader,nounits`, `uptime` and `xwininfo -root -tree`. The table contains only counts with three working applications and three windows:

| Round | Countdowns | GPU, % | VRAM max, MiB | Load average: 1 / 5 / 15 min |
| --- | ---: | ---: | ---: | --- |
| 1 | 12 | 5–46 | 3201 | 4,74–7,24 / 5,00–5,54 / 7,68–7,81 |
| 2 | 12 | 6–52 | 3201 | 6,12–9,72 / 5,45–6,36 / 7,69–7,94 |
| 3 | 12 | 13–97 | 3201 | 7,24–9,51 / 6,13–6,75 / 7,81–7,97 |

Example `uptime`: `03:05:57 up 2 days, 20:23, 11 users, load average: 4.81, 5.01, 7.70`. Slots and ports were not repeated: 0 → 47827/47829/47840; 1 → 47927/47929/47940; 2 → 48027/48029/48040.

Preparation of the assembly waited for memory: the first application was waiting for 210,7 and worked 192,5 with (assembly of the 191 engine with), re-assembly - 45,8 with and 6,7 with (assembly of 6 s). The three original quick rounds of `08f005ec53c4`, `042956c8a4d5`, `4c35d023df31` cancelled **prior** after 628,7–629,1 with the old general queue processes continued to allow games and subsequent learning phases.  `gq status` saved before armour replacement:

```text
c20207ed14c4 nav-ppo          batch running 9t 11G gpu=0G окно=0
08f005ec53c4 claude-ryzen-thr quick queued 12t 15G gpu=6G окно=все
d39f29b80019 claude-crime-mee quick running 4t 8G gpu=2G окно=все
```

The sum of other people’s applications – 19 from 20 GB; we need 15 GB.  `quiet` mode, known to the old queue, allowed to wait for the end of the phase and complete rounds. Two unused quiet armors were canceled: `fa980039d4c9` managed to keep the 2,1 machine with no games, `6dff46f2abaf` did not start. Cancellation everywhere via `gq cancel`, other people’s processes didn’t stop.

| Code check | Result |
| --- | --- |
| pytest `scripts/tests/test_gq.py` | 166 passed, 17,41 s |
| pytest `scripts/tests/test_ryzen.py` after-outcome | 26 passed, 44 subtests passed, 59,01 s |
| pytest `test_gq_job.py`, `test_ryzen_lifetime.py`, `test_ryzen_lock.py` | 53 passed, 8 subtests passed, 113,94 s |
| Build the engine on Ryzen through gq | 191 c and 6 c, code 0 |
| `bash -n scripts/e2e.sh scripts/ryzen.sh`, `git diff --check` | code 0 |

Five files in total: 245 tests and 52 subverted. Full pytest server and full e2e regression were not launched on the mission.

Raw local data – `.ryzen/three-windows/` (outside git): total `solo-5-*`, `triple-{7,8,9}-*`, `triple-{7,8,9}-telemetry.jsonl`, `metrics/`, `review-journal.jsonl`, `review-before-quiet-status.txt`; script files contain `launcher.log`, `server.log`, `game.log`. There are no active or waiting applications after the measurement.

<details>
<summary>Preparation of remeasuring</summary>

The first binary already complied with 640×360, but the early transfer of the GNOME window was ignored: the client was in (67,69) at the time of the first reading requested (0,0). Transfer over `MapNotify` applied position, but the panels and frames left the 47 pixels overlapping the grid (0,0)/(660,0)/(0,400). Triple check of this grid passed 3/3, but not included in the final three rounds. Then added indentation from the panel and gaps under the measured frame. This is a debugging of the placement, without changing the scenarios.

| Scenario | Preparatory launch | Result (code) | Seconds | Medium FPS | `memory_peak`, GiB | `oom_kill` | Application/slot |
| --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| `orders` | first-time | fell (1) | 41,2 | 90,3 | 1,056 | 0 | `9345d05c9b67` / 0 |
| `fight_reactions_bandits` | first-time | fell (1) | 26,3 | 72,2 | 1,020 | 0 | `95f893876c68` / 0 |
| `calm` | first-time | passed (0) | 29,2 | 73,7 | 0,984 | 0 | `310be86e7a18` / 0 |
| `orders` | geometry | passed (0) | 71,2 | 102,6 | 1,050 | 0 | `eed22c963424` / 0 |
| `fight_reactions_bandits` | geometry | passed (0) | 31,9 | 83,6 | 1,145 | 0 | `5c38d6e101c5` / 2 |
| `calm` | geometry | passed (0) | 32,2 | 68,1 | 1,184 | 0 | `93d05fee5b2d` / 1 |

In the first single `orders`, wolf training also fell (`wolf=None`, 1860 cm); in battle - preparation of the returned defender (`returned defender is not visibly in range`). Repeats on the final binary were held and are given in the main table.

</details>

<details>
<summary>First freeze before revue #246 - A preserved history</summary>

Measurement stopped after two broken triple rounds on the condition of the task. The third round did not start. `fight_reactions_bandits`  `calm` after successful single launches added to `e2e_display_exclusive`  `scripts/ryzen.sh`; the scripts haven't changed.

The code gives three window slots, separate ports, e2e 640×360 window and 5 GB RAM on the game bid. Exclusive bid awaits release of all slots, overlapping next games; class priority retained. Settings, saves, storygraph, memory, tracks and Inworld voice cache isolated by running. Responses- `websocket` script server opens both listeners on port 0. In the logs added code/signal of the game, `memory_peak` and `oom_kill` applications. The engine, the limit of one game on Mac, `body-*` and `nav-*` did not change.

Launches: `LLM=fake`, `TIMEOUT=600`, `SCENARIO=<имя> scripts/ryzen.sh e2e`, three separate names `RYZEN_WORKTREE`. The new copy of `gq` was only in the task folder; the established general queue was not replaced. Singles were taken `--display-exclusive`. For each triple round, the general queue issued one exclusive 12 streams/ 15 GB RAM / 6 GB VRAM; inside it, a new copy of the queue launched three 4 stream/ 5 GB/ 2 GB applications, with a check on the life of the armor and cancellation of its games if it was lost. The queue was not allowed.

Duration below – time of game order, without downloading source, preparation and waiting. `memory_peak` — memory of all cgroup, including page cache, in GIB. The result code refers to the script: after it, the wrapper stopped its game through the SIGTERM/143.

| Scenario | Mode | Result (code) | Duration, with | Application/slot | `memory_peak`, GiB | `oom_kill` |
| --- | --- | --- | ---: | --- | ---: | ---: |
| `orders` | single 1 | passed (0) | 47,7 | `cf506d119daf` / 0 | 0,994 | no data¹ |
| `orders` | single 2 | fell (1), wolf training² | 37,8 | `1d19dd188409` / 0 | 0,969 | 0 |
| `orders` | single 3 | passed (0) | 44,0 | `aa89331bbd13` / 0 | 0,988 | 0 |
| `fight_reactions_bandits` | single 1 | passed (0) | 29,8 | `86f4f0fbbf77` / 0 | 1,039 | 0 |
| `fight_reactions_bandits` | single 2 | passed (0) | 28,8 | `663d02593123` / 0 | 0,992 | 0 |
| `calm` | single 1 | passed (0) | 30,1 | `ac5a18e15e0e` / 0 | 1,022 | 0 |
| `calm` | single 2 | passed (0) | 26,8 | `37e8338822c1` / 0 | 1,032 | 0 |
| `orders` | threesome, round 1 | passed (0) | 46,4 | `cf9c364de830` / 0 | 1,185 | 0 |
| `fight_reactions_bandits` | threesome, round 1 | fell (1), `npc_idle`³ | 36,1 | `3d216c6b58c2` / 1 | 1,171 | 0 |
| `calm` | threesome, round 1 | fell (1), `attack` and `addressed`⁴ | 62,9 | `446d99f6a677` / 2 | 1,135 | 0 |
| `orders` | threesome, round 2 | passed (0) | 64,1 | `38d71b2e7237` / 0 | 0,981 | 0 |
| `fight_reactions_bandits` | threesome, round 2 | fell (1), `npc_idle`³ | 32,9 | `1ef866a78b08` / 2 | 0,981 | 0 |
| `calm` | threesome, round 2 | passed (0) | 28,1 | `f84bfa34ac81` / 1 | 0,974 | 0 |

¹ First peak recovered from the field `MEMORY_PEAK` journal systemd: 1 066 962 944 byte. The `oom_kill` counter of this application was not kept by the old established queue; after removal of cgroup, it is impossible to restore it. For the remaining single applications, the counters are removed inside cgroup; in the triple rounds, they are also in the magazine `gq`.

² `orders Cavalorn attack preparation: wolf=None; ray={'distance_cm': 1834.22, 'center_clear': False, 'head_clear': False}; automatic=False`. It's been over; failure to attempt is left in the table.

³  `fight_reactions setup: Cavalorn idle timeout: no npc_idle`: Waiting for 15 seconds. ⁴ `attack failed (state ZS_STAND_ARMSCROSSED)`, `addressed failed (partner)`; final `5 checks, 2 failed`. Reasons are recorded in a single list of wrapping exceptions. The limit 5 GB is not reached by any game, there is no reason to increase it.  GPU saturation measurements did not show; the exact reason for the sensitivity of the scripts to neighbors is not established.

During the simultaneous operation of all three applications each 2 seconds off `nvidia-smi --query-gpu=utilization.gpu,utilization.memory,memory.used --format=csv,noheader,nounits` and `uptime`:

| Round | Number of counts | GPU, % | VRAM max, MiB | Load average: 1 / 5 / 15 min |
| --- | ---: | ---: | ---: | --- |
| 1 | 18 | 0–52 | 3500 | 10,59–12,73 / 8,94–9,20 / 7,31–7,39 |
| 2 | 14 | 0–49 | 3553 | 7,27–8,36 / 8,43–8,63 / 7,26–7,34 |

Example of `uptime` first round: `02:04:10 up 2 days, 19:21, 11 users, load average: 12.71, 9.14, 7.33`. Slots and ports were not repeated: 0 → 47827/47829/47840; 1 → 47927/47929/47940; 2 → 48027/48029/48040.

Preparation was previously cancelled to admission due to pool memory. In the saved output `scripts/gq status`: `nav-ppo batch running 9t 11G` and our `build e2e orders quick queued 12t 12G` is the sum of 23 GB at a 20 GB. Another snap: Other people's 10 + 8 GB bids, our 12 GB.  `82ca3ed39261` and `e1b12a1cd65a` Cancelled via `gq cancel` before Launch, After 43,1 and 84,2 with Waiting. Later preparations were awaited for admission. Separately fixed wrapper error: stderr `uv` check could come after the service line; now the conclusion is combined to her. This debugging is not considered an attempt to measure. After the suspension of their own active and pending applications are not available; freely 106,4 GB.

| Verification | Result |
| --- | --- |
| `uv run --no-project --with pytest python -m pytest -q scripts/tests/test_gq.py scripts/tests/test_gq_job.py scripts/tests/test_ryzen.py scripts/tests/test_ryzen_lifetime.py scripts/tests/test_ryzen_lock.py` | 234 passed, 45 subtests passed, 207,89 s, code 0 |
| `bash -n scripts/e2e.sh scripts/ryzen.sh`, `git diff --check` | code 0 |

Previously separately checked code 7, SIGKILL/137, SIGTERM/143 and forced stop of the suspended TERM play 2,32 c-save script code. Full pytest server and e2e regression not running on task.

Raw local logs: `.ryzen/three-windows/` (outside git): `solo-*` and `triple-*` contain `launcher.log`, `server.log`, `game.log`; metrics — `metrics/`, `sampled-metrics/`, `private-finished.jsonl`, `first-unit-journal.jsonl`; load — `triple-{1,2}-telemetry.jsonl`; turn — `queue-wait-status.txt`, `calm-preparation-wait-status.txt`, `triple-reservation-wait-status.txt`, `after-two-rounds-status.txt`.

The acceptance plan of three triple rounds is not completed. No saved single launch for the first single launch `oom_kill`. Additional games after the stop rule was triggered did not start.

</details>
