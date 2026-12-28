# Implementation plan for GRU-based NPC body control

Status: P30 is by default turned off until full retraining (2026-11-03 user decision) and is not taken into account in the following plans. Fights in a live game lead native `FightAlgo`; `gothic-ai serve --neural-body` includes the former pilot for experiments. This mode uses P30 in the engine via `body_acquire` with default `policy:"engine"` (v54); TCP-the service remains a backup and is manually run. Pilot leads to four NPC single-handed; for several battles – engine protocol ≥45 in `hello`. Previous phases — in [plan](#plan-and-log).

## How it works now

Without `--neural-body`, the server does not create `BodyPilot`, writes `neural body: policy=off …` and leaves battles to the native AI. `--no-neural-body` this regime clearly maintains. The following are the saved P30 capabilities when explicitly enabled for experiments.

### Drawing P30 to C++

 P30 output in C++ is connected to `BodyController`. `Jivat/common/game/bodypolicy.*`
loads a separate `.bodynet` v1, checks circuitry and weights, packs and rations
184 the JSON input is used to use a mask and GRU-256. Immutable network common
for NPC; `BodyPolicyRuntime` it stores their memory and repeats gates, resets, memory-only
and arbitration of the NumPy standard. Dense layers, sigmoid and GRU, and reading float32 tensors
carried out `common/nets/smallnet.*`; navigation is still using the previous code.

When starting, the engine downloads a file from `JIVAT_BODY_NET` once, by default
`~/.local/share/gothic-ai/body/nets/p30.bodynet`. Error is recorded with cause,
the game continues to work without the network. `hello.body_net` loading, SHA-256
checkpoint mistake. `body_acquire`  `policy:"engine"` requires a loaded network
(`body_net_unavailable` when not);  `policy` lease is working without it.
Each periodic string of this NPC is fed into `BodyPolicyRuntime` in the same JSON,
what `body_observations`. Weights are common, GRU memory is separate for each lease.
Rows that only need memory, repeats and resets after `observation_too_old` are repeated
server-rule `BodyFight._row`. The teams are undergoing previous checks and
`FightAlgo::resolve`  `ttl_ms:100` from line time. Policy refusal ends fight
at the safe border of `reason:"native_restored"` and
`release_reason:"policy_fallback:<reason>"`.
Once per second and when release is requested, the server receives `body_policy` with the counters
decisions, failures for reasons and p50/p99 step time in microseconds.
Optional `selected_actions` / `accepted_actions` counts as selected by the network /
actions taken by the engine by names from `.bodynet`, `hidden_reset` - memory resets
interval, including new lease. Without fields, the server receives empty counters and 0;
complementarity v54. The interval counters are summed up in `FightSummary`;
 `neural-body end …` format is retained; `engine_max_interval_p50_us` high-point
median. Combat summary keeps interval maximums p50/p99,
since individual steps are not transmitted to the server.
`body_observations` keeps going. With `--neural-body`, the server requests `policy:"engine"` by default
 `body_heartbeat`: Local lease solutions do not extend. In this mode
no `PolicyClient`, server `body_action` and timeout watchdog service.

The limit of stagnation: P30 can wait indefinitely for a passive opponent (`wait_200` in a row
step-by-step). If 4 from game time (`BodyEnginePolicy::StallGameMs`) is not
no (`target.attack_anim`)or loss of HP by either party, the decision is taken
 `approach`, `turn_to_target` and three strokes: the one that allows the same
mask with the largest logistic network. The blow already tried in this stagnation is waiting,
until the remaining permitted strikes have been tried. Own swing without damage
stagnation does not remove: the right stroke of the physical blade often does not reach the limit
range. If the mask does not allow any of these actions, the choice of network remains.
Damage to any side or target swing removes limit.  GRU inputs and memory are unchanged.
There's only a limit in the engine; the `service` does not apply it.

When `--neural-body` is on, the flag `--body-policy engine|service` (`GOTHIC_BODY_POLICY`,
 `engine`) by default selects a path for the current connection.  `hello.body_net.loaded:true` uses an engine;
without a network (including without a `body_net` field) `--body-url` / `GOTHIC_BODY_URL`,
if the address is given, otherwise native AI. The reason for `hello.body_net.error` is written once
plug-in. Explicit `service` requires an address. Unit `gothic-body` on dev-ubuntu
 2026-10-28 is stopped and turned off by the user; service lifted manually
only for experimentation and comparison. `--no-neural-body` shut off.
The launcher does not transmit `--neural-body`, so it runs the game without P30. Save
 `llm.body_policy` is only valid when the server is running from `--neural-body`.
Optional `llm.body_net` transfers the game `JIVAT_BODY_NET`; without him
default-engine.

`check-bodypolicy` creates a random NumPy fixture from 1280 steps and compares inputs
(1e-5), logistics and Memory (1e-4), Actions, Causes and Resets (Exactly).
Mask with `continue` only checks `no_available_primitive`; record
`arbitrate` check the missing condition, age and mismatch of the anchor,
lockdown. The anchor comparison repeats the equation Python for
numerals; the mask itself still requires Boolean elements.
Real weights check `gothic-bodypolicy-contract MODEL.bodynet GOLDEN.jsonl.gz`;
`--benchmark` adds the step time of p50/p99 on a single core. `gothic-body-engine-test`
checks the sequence of actions, new counters of the summary in comparison with the direct
`BodyPolicyRuntime`, validation, cause of fallback and limit of temporary failures on fixture
`scripts/body_net.py fixture` no-asset. `gothic-body-watch-test` check
acquire networkless, application of true NPC, watchdog of the owner and return native.

### Training fee

PPO he is also involved in lockstep: [`scripts/body_rl_collect.py`](../scripts/body_rl_collect.py) and `gothic-body-runner`
with `--fork-reset`. The world outside the arena is frozen (`JIVAT_FREEZE_WORLD=1` and other flags `TRAINING_ENV`);
each episode - fork of the loaded world. Wednesdays take the next duel from the overall queue. Samples come from streams
duel itself (sampling grain and seed duel), so the lines do not depend on the number of workmen.
Runner does not copy the database to the storage: the fork template needs one thread.  Ryzen 1024 duels at 24 workers `main`
28 october – 165 s, about 4800 tics/s and 240 solutions/s; machine hits the processor. CPU tick - about 1,3 ms
runner and 0,6–0,9 ms Python on the workman. How to profile —
[`scripts/body_lockstep_cpu_profile.py`](../scripts/body_lockstep_cpu_profile.py),
analysis — [ 28 Report October](../reports/npc-body/2026-10-28-collect-speed/README.md).

### Combat pilot

- The server leads to four NPC at once, each with his own leasememory GRU and summary;  `service` in backup mode – also TCP connection. A free man with one-handed weapons who is already fighting a hero or his companion; the pilot does not carry the companions. The limit is `--neural-body-max` (1–4, default 4). Fifth candidate remains native AI until vacated.
- The engine transmits observations with a frequency of 20 Hz. P30 in the engine (or remote policy in `service` mode) selects the following combat primitive; animation, movement, collisions and damage performed by the engine.
- In realtime, a conventional bridge, `body_action` becomes obsolete relative to the last line of its line sent to the provider NPC; the line that has not yet been removed does not become obsolete, TTL retains the game and wall clocks of the original line. Runner, arena, lockstep and gate use the previous rule.
- In `service` mode, after taking action, the pilot waits for an existing `accepted` event and skips lines of earlier `sim_step` only in policy memory the next command requires observation of the step of acceptance or newer, so the line taken before acceptance does not create an unnecessary `command_busy`. The 250 ms single waiting timeout is temporary: the next line is solved as usual, `accept_wait_timeouts` is saved in the summary and the next line is the second line `neural-body end`. When unconfirmed commands are sent, no new ones are `accepted` longer `LEASE_TIMEOUT_MS` (2 s) completes the fight with `acceptance_timeout`; without waiting teams, silence does not end the fight.
- Capture and return to native combat take place at the safe border of action. Overdue commands are not executed; A mistake, a conversation, or the end of a fight releases only one of them NPC. Loading, changing sessions or the world, turning off the bridge and turning off the pilot complete all fights.
- In release, unenambed `approach`, `strafe`, `turn_to_target` and `jump_back` stop no later than the next tick: the transition of running animation does not in itself hold the key lease. Protected segments of attack, block and rebound, fall, hit, air and other physical blockages are retained.
- With long-range NPC and the actual removal of the hero from 30 m release and realtime watchdog return native no later than the next tick, cancelling the combat posture and expectations; physical reactions are retained for native, the near protected segments are played out. It's testing `gothic-body-watch-test`; its diagnostic `body_control_status` shows simulation mode, segment residue, gates and `interruptible`, the usual wire status retains the previous circuit.
- The `body_watch` subscription contains NPC for all combat, including surveillance and capture. Multiple fights are allowed only after `hello` with protocol ≥45. If the version is lower or `hello` is not yet available, the new candidate will be denied `watch_busy` during the ongoing fight: no subscription request is sent, current fights are saved. The refusal is written only in the log and counter `watch_busy` dispatcher; `summaries`  `last_summary` contains only completed combats. If the engine with the ≥45 protocol still refused to `body_watch`, the reason for the new fight — `watch_refused`. Repeatedly possible after `REACQUIRE_INTERVAL`.
- `GameLink.body_watch` allows you to change subscriptions when waiting for capture applications if all of them are NPC remain on the new list. When confirmed with the previous generation clears the cache of free actors, saving lines of actors with lease and waiting to be captured; this frees up space in the cache for new ones NPC.
-  release NPC is removed from subscription. If the clearing of the battle does not meet 2 s, the dispatcher retains the unreleased owner in `body_watch`, including when starting new fights.  `native_restored`/`body_control_status` survey continues every 150 ms; only confirmed `native` removes retention. If you start release passed lease timeout + 3 s (now 5 s), the dispatcher removes his account, writes a log and increases `release_orphan_timeout`. Failure to compress is delayed and repeated separately; it doesn't finish the other fights.
-  `neural-body end` ’s summary and log retain the original cause in `end_trigger`, even when the `reason=finish_deadline`. The confirmation later publishes a new, unchangeable summary of `release_late_seconds`, the time from the start of release to the actual confirmation of the return; previous image of the report does not change.
- Late release after `target_changed` puts recapture in line. After `REACQUIRE_INTERVAL` pause, the controller checks the live target and then removes the ban on the previous fight. For `target_lost`/`npc_unavailable`, orphan timeout also allows the completion of the account of the old contraction when NPC leaves radius or full time roster;  release confirmation in the summary is not forged. Policy mistakes and falling target retain former recapture ban.
- Active interlocutor can switch to P30 when roster is already showing native `ZS_ATTACK`
  with `fight` activity or current lease `body`. The status of the interlocutor does not block
  fight; true `attach`, vanilla dialogue and inaccessible body still block it.
- Causes of `loading`, `session_changed`, `world_changed` and `disconnected` persist,
  if there is a waiting error after them RPC; unconfirmed cleaning after expiration
  common deadline remains `finish_deadline`.
- After `npc_unavailable`/`target_lost` confirmed, NPC output is out of full roster
  or radius 20 m completes the previous fight for the dispatcher. Returning attacker
  gets new lease and memory even if your routine is out of sight roster.
  Policy mistakes and fallback still prevent us from recapturing the same scrum.
- After `hero_down`/`target_down` NPC remains in `_claimed_fights`
  roster will not show `down` or schedule out of order `ZS_ATTACK`. Native robbery and retreat
  `fight/ZS_ATTACK`, events of attack do not create a new fight or subscription.
  It doesn't cancel recapture after hero escape.
- Before you get lease, a fresh string with a NPC drop or a loss of target completes the
  observe and withdraw subscriptions before the capture window expires. Goal drop to lease
  ignored: alive `NPC_GETTARGET` it may be a sign of another, healthy NPC.
  `hero_down`/`target_down` are accepted only for `entity_id` purposes of the confirmed
  lease after live inspection and capture. A fallen target does not set claim
  and does not interfere with the direct switching of NPC to the hero without an intermediate schedule.
  The new live combat can get a separate lease and `reset`.
- If the entire capture window is occupied only by talking or soft action, the new roster
  the QuoQ allows repeating through 2 s Other failures, policy mistakes and fallback
  repeat the re-capture of the same contraction.
- A conventional bridge with v45 it allows you to expand and reduce `body_watch` four NPC at the same frequency, and retaining all NPC bottom lease or with a claim for capture. Identity, lease, applications and sequence of observations of the remaining NPC continue without resetting; ownerless reconfiguration still performs full reset.
- After the game hangs, the accumulated lines pass in order only in memory GRU; the last line may not be older than 100 gaming MS. Single `observation_too_old` skipped, after resetting the next line begins a new episode.
-  `body_events` timeout for lease temporarily skips string processing, the next survey is via `EVENTS_INTERVAL`, heartbeat is independent; more 2 with no successful wall clock survey, another bridge error or loss of lease give `lease_lost`.  `loading`/`world_changed` is written as info; summary `neural-body end` contain `ownership_poll_timeouts` and `ownership_poll_max_gap_ms`.
-  `body_heartbeat` (500 ms) timeout also does not end the fight: the engine extends lease when taken, its watchman waits for `LEASE_TIMEOUT_MS` on the wall clock. Heartbeat repeated at a normal interval, `lease_lost` occurs through 2 with no successful response; each timeout is written with a `neural-body heartbeat timeout` warning with a pause from the last extension. So the battle survives the retained footage - for example, the assembly of the near pieces of the world after the hero's teleport (0,6–0,7 with the help of the squirrel Ryzen).
-  P30 Preparation Allows 500 ms on TCP connect and  `reset` with one repeat `reset` at timeout; `step` retains 100 ms. Lost capture response is checked to the end of the window: lease from event or status continues the fight, native without a request allows a new capture via `ACQUIRE_INTERVAL` even before the update roster; after `finish_deadline`, the undefined application is automatically cleared by the Manager, saving the subscription and the NPC place until confirmed. Summary and `neural-body end` contain `setup_timeouts` and `acquire_uncertain_recovered`.
- There is a separate arena and [windowless](../Jivat/game/bodyrunner.cpp) for recording fights, training and evaluation; in a normal game, the pilot works in real time.
- The duels recorded with `--keep-journals` are shot by `scripts/body_replay_film.py`: `prepare` builds the scene, `render --size 1920x1080` on macOS uses Metal, combat sound without music and background sounds and writes `duel.mp4` + `duel.wav` (48 kHz). Jolt it works without background streams, like runner; Linux retain Xvfb/lavapipe. For shooting, each take is checked through `scripts/body_schedule_equivalence.py`: you need `identical_commands=1`, `same_outcome=1`, zero rejected commands and the same HP and battle time. `same_outcome` compares only the reason for completion, so HP and `elapsed_game_ms` are tested separately. Small numerical differences in Linux x86 and macOS arm64 physics are permissible; strict coincidence of observations and coordinates is not required ([number](../reports/npc-body/2026-10-19-replay-mac/README.md)).
- `prepare --track-head` adds `track <primary> head` before recording. `labels DIR --output actions.json` reads repeat logs and builds data for signatures: `fps`, `frames`, `size`, head coordinates `track` (pixels, pixels, etc. `null` out of frame), HP of both `hp` participants, `actions` actions with frame, time from the beginning of the video, name from `gothic_body.schema` and `command_id`. The beginning of the action is taken from `started`, not from the `accepted`; playtime is compared to the frames `metrics.csv`. Linux-track can be used on top of the Mac-cream after checking the number of frames and playing time of each frame. [Reconciliation of eight duels P30](../reports/npc-body/2026-10-19-replay-track/README.md).
-  Mac live combat shoots `scripts/body_live_capture.py`: scenes `live-takeover`, `live-group` (three bandits) and `live-passive` (hero without punches). It's a native assault in the ordinary world and the usual `GameServer` + `BodyPilot`; the hero's answers are set by the player's keys.  P30 address reads from `[llm].body_url` normal settings, service and weights do not change. LLM/ASR/TTS  `fake` must be used, and no clients are created for these models. By default, 25 is removed from 1920×1080/30 FPS with a separate WAV 48 kHz, only the sound of the game (`SOUND=1 MUSIC=0 WORLD_SOUNDS=0`). Hero is given immortality and 100000 HP, bandits — 1800 HP. Before launching, the tool checks that there is no other game on Mac. [Running](../scripts/bench/README.md#live-p30-capture-on-mac).
- Live combat tools are only enabled by `bodylive on` (default switched off): `body_live_control` events save controller decisions, `body_live_sample` — HP of each frame. `track A,B,C head` tracks NPC. `scripts/body_live_film.py labels DIR --npc SYMBOL` format `fps`, `frames`, `size`, `track`, `hp`, `actions`; `actions` —  P30 (`accepted`) decisions taken, including `continue` and commands cancelled prior to execution. The frame is taken from the capture of the engine, `t` - its time in the video; having a solution does not mean the beginning of animation. Exports compare all session decisions with a single `neural-body end … decisions=` string of their NPC, and the file includes only decisions within the record. In the group, the export is launched separately for each bandit.  `--min-decisions` and `--consecutive-wait` thresholds check the number of solutions and successive ones `wait_200`. Limits: one lease per NPC per session, full logs and frame metrics; joint mode with the arena or repetition is prohibited.

When shooting, the pilot is launched after NPC preparation and `rec` event: `fight` production commands cannot cancel lease issued before recording begins.

**Modules:** [bodypilot.py](../server/src/gothic_ai/bodypilot.py), transportation of subscriptions and lease — [game.py](../server/src/gothic_ai/game.py), [BodyController](../Jivat/common/game/bodycontroller.cpp), [BodyObservations](../Jivat/common/game/bodyobservations.cpp), [body-service](../body-service/src/gothic_body/runtime.py).

**Libra:** the engine loads `.bodynet` on the way up; checkpoint SHA-256 visible `hello.body_net`. Spare [service](../body-service/deploy/run.sh) on dev-ubuntu use CPU and `BODY_CHECKPOINT`by default `~/gothic-ai/body/models/working/best.pt`. Weights are not included in git.

**How to turn it on:** `gothic-ai serve --neural-body` for experimentation until complete retraining P30. In engine, a pilot is created without URL; `--neural-body --body-policy service` demand `--body-url` / `GOTHIC_BODY_URL`. Without `--neural-body` pilot no, `--no-neural-body` remains a working clear switch; flag-taking [cli.py](../server/src/gothic_ai/cli.py).
 `gothic-body serve-net`: Checking the age of the strings for memory only returns `--no-allow-stale-memory-only`;  runtime, gate, arena and collection retain the same checks.

**Checks:** `scripts/e2e.sh` explicitly includes `--neural-body --body-policy "$BODY_POLICY"` for `neural`, `neural-companion`, `neural-group`, `neural-talk`, `neural-load`, `neural-soak` and `neural-still`;  `GOTHIC_SOAK_CONTROL=1` control and all other scripts are controlled `--no-neural-body`. `gothic-body-watch-test` checks the change of subscription under lease and with the application for capture; scenario `neural`, `neural-companion` and `neural-group` in [scripts/e2e.sh](../scripts/e2e.sh) and [scenarios/companions.py](../server/src/gothic_ai/scenarios/companions.py). `neural-group` launches three bandits with different symbols against the passive hero and the swordsman companion: checks three simultaneous lease, ≥10 solutions and 0 fallback for each release ≤2 s from the observed end of each fight p99 step engine ≤2000 μs (service — p95 service ≤20 ms) and empty subscription after the battle; outputs separate reports with failures for reasons and step time.  engine URL is not required, service without `GOTHIC_BODY_URL` scripts are completed with 2 code before the game launches. Modular checks — [test_bodypilot.py](../server/tests/test_bodypilot.py), [test_body_control.py](../server/tests/test_body_control.py), [test_body_observations.py](../server/tests/test_body_observations.py).

Transitions are checked by `neural-talk` (`companions.py`, `LLM=fake`) and `neural-load`
([neural_load.py](../server/src/gothic_ai/scenarios/neural_load.py), `LLM=auto` → `off`). The first one starts with
squabbler [neural_knockout.py](../server/src/gothic_ai/scenarios/neural_knockout.py):
A `AR_NONE` attack, a real knockout without death, a NPC routine and a hero’s rise.
The bandit then goes on the attack after the words, the hero flees and returns to routine in the distance
hero. When the hero returns, a second `GIL_BDT` attack or a response in conversation is expected
new attack; both branches are checking the new lease. After ≥20 solutions or 20 with repeated
battle hero runs away. `fight_end_clean` requires `target_lost`/`npc_unavailable`, release ≤2 s
and through 2 with no lease, `body` and subscription. The victory of the bandit and the death of the hero in this
no-segment required; the bandit's hostility doesn't change.
The second one loads a peaceful save with three active saves lease,
checks three reasons for `loading`, clearing subscriptions and new fight after download. Lines
the results contain the number of decisions, the reasons for the end and time release; re-fight
separate connection and confirmed `reset` policy. After the end of the battle or loading
 lease and `body` activity are separately checked after two seconds.
Verification `body` read roster locally fight and lease: leftover
 NPC fails to perform release even when the client is already cleaned.
In `neural-talk`, animals near the site are removed, and the swordsman after knockout and the rise of the hero
move beyond 60 m. The checks relate to the fight against the hero; refusal
`target_not_allowed` when watching other people fight, they do not enter the reception. After 15 with no damage
the script once strikes the usual hero punch (`debug player_hit`), writes the author
`stall_broken`, time and last ten decisions P30. The result contains a number and a sum
stagnation as a Diagnostic of Policy Quality. Only a separate swordsman knockout requires
`hero_down` following 30 s; repeated fight with the bandit ends with a flight on the limit.
P30 and the pilot doesn't change that bypass.

Long work checks `neural-soak` (`neural_soak.py`, `neural_soak_capture.py`, `neural_soak_metrics.py`,
`LLM=auto` → `off`):  `--body-policy engine` without `GOTHIC_BODY_URL`, new game
with the living world, hero and swordsman companion, waves from 3–4 bandits
approximately once in 90 with Cavalorne and in the open area under the tower. After 75 with a hero
and the companion goes away; survivors and corpses are removed, four symbols are used again.
Before each wave, the hero is treated and preserved with the removed weapon; snatch him
post-save. Downloading a 7 peace slot does not pose a threat to the neighbor
during the restoration of the count. The death of a hero or companion causes
downloading this save, with `hero_death` and `companion_death` counters as a result.
No teams are sent to a dead companion. Planned boot saves combat shot to 8 slot and rolls back the world
to a peaceful save before the wave in the 7 slot, as `neural-load`. Cleaning of the old is being checked
world and new lease purely memory-wise (service - a separate connection and `reset`). Between waves NPC responds
via fake model. The world, P30 and the rules of the pilot are not changed.
The hero's readiness to change weapons is checked by repeating `debug player_weapon`, without
changes to the pilot's overall subscription. Direct `body_watch` scripts only work in control without a pilot.
When a hero dies, the test allows for a natural `hero_down` of the old fight before the battle is over
loading; at the death of a companion, `target_down` combat `companion`.
 `native_restored` with `target_changed_or_lost` is also allowed for known
dead-end. Cleanup checks old objects and generations, keeping the ban on the lease,
/release and `body` uncompleted lease; fresh passive observations of the new world
permitted. `load_check` retains the results of individual sub-checks and found remains.
For scheduled loading remains `loading`. First scheduled load
the previous death of the hero does not allow you to spend this mark in pause.
`GOTHIC_SOAK_SECONDS` the duration (of the 1800 by default); short-run
the schedule loads are proportionally compressed. The collector writes every 10 s
`$LOG_DIR/neural_soak.jsonl`, all combat reports are saved until the pilot is expelled from deque;
bottom-line — `neural_soak_result.json`. Separately counts stagnant intervals
no damage, one `stall_broken` per fight, `wait_200` and number of simultaneous attackers
same-goal. `FightSummary`  service contains p50/p95/p99 service; in engine —
number of decisions, failures for reasons, p50/p99 step, counters selected and accepted
actions and resetting of memory from `body_policy`.  `WAIT_200` remains a diagnostic component;
percentage of received commands, net recapture memory, zero fallback, ends
 release and combat keep the same thresholds.  engine is tested by the p99 step ≤20 ms;
in service — p95/p99 ≤20 ms.
`GOTHIC_BODY_POLICY=service`  `GOTHIC_BODY_URL` chooses the previous service path
and its data, without forced switching of the script to service.
The denominator of capture - live people no further than 2000 cm with one-handed weapons in `ZS_ATTACK`,
whose goal is a hero or a companion, if there is a free slot. `capture_result` keeper
omission and exclusion with cause, capture window and failure attempts.
Capture of a suitable NPC confirms and the summary with lease of its wave, if the fight had time
poll out; delay capture - upper limit for detection time.
Confirmed late release after `finish_deadline` – separate diagnosis;
`release_orphan_timeout` — failure.
Liberation is considered from the first event of the fall or entry into the end of the battle, to cleanup.
`release_seconds` and `release_late_seconds` more 2 flunk off `release_clean`even
if lease has already disappeared by the time of the survey. Confirmed late release does not become fallback.
Terminal `acceptance_timeout` fails the failure threshold, including when cleaning
substituted `finish_deadline`; the original `end_trigger` keeps the failure.
 `accept_wait_timeouts` single timeouts with subsequent confirmation remain diagnostic.
Full launch on Ryzen: `BENCH_CLASS=quiet RYZEN_MAX=40m SCENARIO=neural-soak
TIMEOUT=2400 scripts/ryzen.sh e2e`; URL  engine is not required. Staffed bench writer 25 first wave with support from the usual
playtime (`cadence normal`); the record doesn't freeze the world.
Getting into the common cache of the Ryzen engine saves the record: for published runtime
you don’t need your own `CMakeCache.txt` in the new worktree.
For comparison, `GOTHIC_SOAK_CONTROL=1` switches off the pilot (`--no-neural-body`),
preserving world preparation, waves, treatment, conversations and downloads after the hero's death.
Native AI ends the fights on its own;  `body_watch` subscriptions remain passive.
In the reference result there are no metrics and thresholds of the pilot: RSS, downloads remain,
ticking and diagnostics of the bridge. In both modes, each 10 is written with
`observation_wall_gap_max_ms` and `bridge_reply_wall_gap_max_ms` by monotonic watch
server, number of messages and age of last message; pause-in-wait
maximum. Bridge answers — `Result`, `ActionResult`, `Pong`, `RoutineInfo`,
`Snapshot`, `NpcActResult`; the period includes the time when there are no requests/subscriptions,
that doesn’t prove the game stops by itself. Before downloading and through 2,1 s
after the world is ready, an additional RSS; before the waveform is formed, and
after cleaning it, too. RSS squirt `/proc` on Linux out `proc_pid_rusage` on macOS (same reader as in the `memprobe`); thresholds. Starting Control: The Normal Command is Higher Plus `GOTHIC_SOAK_CONTROL=1`.
According to the decision of the user from **19 october 2026 **, the RSS threshold of the game is an increase in the latter
20 minutes divided by the number of save downloads in the same window, no higher than control without P30
**182,8 MiB/load + 10% = 201,08 MiB/load**. As a result, measurement is maintained,
control, tolerance and number of downloads. The old threshold of the game ≤5% removed; server-side ≤5%.
Acceptance user run on `edc32749` — **done**, 19 October 2026:
 0 failures, 71/73 capture, accepted 98,4% commands, RSS game 26,5 MiB/download.
[Report, graphics, metrics and video](../reports/npc-body/2026-10-19-p30-group-soak/README.md).
Step 5 accepted; live battle at Cavalorne (6 step) remains open.

**Limitations:** two-handed weapons, bows, magic, monsters and combat with outsiders NPC remain native AI. Multiple fights require `hello` with protocol ≥45; old or unknown versions of the new candidates are waiting for the end of the current battle. You need a downloaded `.bodynet` or an available backup policy service; no weights are stored in the repository. P30 waiting for a passive opponent: `wait_200` series to 4 s are possible, then the stagnation limit operates in the engine (above);  `service` series is not limited to. A single hit by a hero does not guarantee a retaliatory attack; this is the quality of the policy for a long run, not the criterion for transition in a second fight `neural-talk`.

## Plan and log

2026-11-03: by user decision P30 is turned off by default until full retraining and the following plans do not take into account. `gothic-ai serve` flagless and launch from launcher leave fights native `FightAlgo`; `--neural-body` includes the former pilot for experiments. E2E explicitly includes the network in only seven `neural*` scenarios, except for control `neural-soak`; other scenarios work without P30. Engine, weight and training did not change.

2 november 2026: No more staff retained. Their reason is not the synchronous construction of pieces of the world, but the reassembly of all PSO frames to Vulkan with each growth of bindless arrays ([world-streaming.md](world-streaming.md#twisting-frame-on-vulkan-from-the-growth-of-bindless-arrays-2026-11-02)). Pilot and combat didn't change.  `neural`, `neural-group` and `neural-soak` on Ryzen shots in combat - 34–81 ms `body_watch_timeout` and `lease_lost` no. Remains defects of the pilot and combat ([e2e.md](e2e.md#known-defects)): third fight `neural-group` ends `target_lost` near knockdown, capture in the `neural-soak` — 11/13.

1 november 2026: heartbeat survives held frame. After #581 nearby pieces of the world are built synchronously after the teleport of the hero, and on the Ryzen the engine's responses were delayed 0,6–0,7 c (the break in wall time between the lines of the body 50–83 playfulms). The first heartbeat timeout in 500 ms ended the `lease_lost`: `neural` — 5 solutions, `neural-companion` — 1, both reproduced and on the Internet `d73a55aa7`. S `JIVAT_STREAMING=0` same `neural` pass 7/7 (129 decision-making).  heartbeat now abandons lease only via 2 with no successful answer like a possession survey;  `test_bodypilot.py` tests – single delay 0,7 with and 2 with no response.

1  2026: `neural-soak` runs on `off` with a one-time line of a traveler between waves; `soak_talk` checks on delivery.  Mac checks add native RSS reading of the game and server without a separate surveillance process; thresholds maintained.

28 october 2026: Limit of stagnation P30.  `surrender_live` Bandit Under P30 Sometimes Over 30
I never beat a standing hero.  `neural-still` (booth stage preparation `surrender_live`
no model, Ryzen, 11 downloads) before editing: P30 kept the body in 9 runs and hit in one;
 8 — 0 beats per 30 s, from ~95 solutions 71–78 `wait_200`. The distance was on 194 or 263 cm
at impact range 190 cm. The network is deterministic, so the scene is almost always repeated.
The first limit option (4 with no swing and damage → only approach, turn and strikes) gave
 17 from 20 with a median of 15,7. Reason for delay: `attack_right` (`T_1HATTACKR`)
missed 37 from 37, the magnet did not find contact, and his swing was removed by stagnation. Bottom line
the stagnation does not relieve, the tried blow awaits the rest. 20 downloads: P30 hit
 19, median 6,2 s, maximum 7,5 s; in one native battle hit before capture, P30 lost
target directly through 1,25 s (`target_lost`). Right-strike misses are a physical challenge
close-quarters, not P30.

 28 October 2026 review: 7 peace slot saved until weapons bare.
The previous order existed in `main` from 19 October: after downloading armed
the hero called the interlocutor's pre-combat watch simultaneously with the recovery NPC
count. The search for the symbol has the previous limit 250 ms;  soak thresholds and processing
the real mistakes haven't changed. Combat, including native control, begins with armed forces.

28  2026: `neural-soak` is switched to engine by default without URL.
 v54 `body_policy` Compatible Add-on Relays Selected and Accepted Actions
and resetting memory over time; `FightSummary`  soak thresholds use this data
pre-numerical. Explicit service with URL and native control retained.
 `gothic-body` unit on dev-ubuntu stopped and turned off 2026-10-28 by decision
user; it is manually run only for experiments and comparison.

 28 October 2026 Review: Repeated Action Failures in `body_policy` Remain
in the full map of causes, but do not increase `FightSummary.fallbacks` as in the service.
The end of `policy_fallback:*` is also counted without a final summary; maximum
the median interval is clearly called `engine_max_interval_p50_us`. Scenario
`memprobe` forcedly shuts down the pilot to measure native combat.

28  2026: Server and Launcher Transferred to `engine` by Default.
The choice is made by `hello.body_net` of the current connection; without a network
using a given TCP service or native AI. Pilot supports heartbeat,
 release without server actions.  `body_policy` reports are only counted
for lease; `policy_fallback:*` ending the battle as a policy rejection.
E2e `neural`, `neural-companion`, `neural-group`, `neural-talk`, `neural-load`
work without URL in the engine; `neural-soak` they are being left behind because they
thresholds of individual actions and confirmations are not presented in `body_policy`.

28 october 2026: P30 output connected to engine behind explicit `body_acquire.policy:"engine"`
(v54). Added a single download `.bodynet`, network status in `hello`, memory to lease,
generalization primitives `body_policy`. Server Selection of this Mode,
launcher and default inclusion remain next challenge.

 28 Review: Local Solutions Don't Update Owner's watchdog; fallback
 release is requested and native is transmitted at the next boundary of the simulation,
field-of-surveillance. Added checks of these boundaries and acquire failure without network;
without Python, the subscription test keeps the previous build without network fixture.

- 28 october 2026: Autonomous C++ output `.bodynet` v1 with contract added NumPy,
  synthetic fixture and speed measurement; connecting the network to the game is the next step.
  According to the F1 revision, the fixture is supplemented by a `no_available_primitive` failure and individual
  NumPy- `arbitrate` records, including five reasons for refusal/blocking.

**19 october 2026: Live photography tools P30.**  `body_live_capture.py` with single, group and passive hero scenes and `body_live_film.py labels` for signature data. The test bench explicitly saves the events of the conventional controller and HP, supports several head tracks and file readiness waiting.  `accepted` solutions tied to capture footage; the full number of them is checked with the pilot's log. The tools do not run or reconfigure P30 service and do not address speech and language models. Double counts only finished: one pair `rec`/`rec_stop` for `shot`, `duration × 30` staff, not empty `shot.mp4` and `shot.wav`; disabling the game after that is permissible, before it is an error even with a zero exit code. Format, staging and contract checks – 86 tests in `scripts/tests/test_body_live_*.py` and `test_body_replay_film.py`. Three takes of 25 s: 63 recording of takeover, 67/47/37 in the group and 78 in the passive hero (17 in a row `wait_200`). [Files, pilot matching, sound and nine PNG](../reports/npc-body/2026-10-19-live-film/README.md).

**19 october 2026: Acceptance checks `neural-soak`.** `acceptance_timeout` included
failure; late native-return doesn't hide him if he's only left in the `end_trigger`.
Wave recording works when it enters the general cache of the engine without local assembly.
Both cases are covered by spot tests; the pilot and P30 did not change.

**19 october 2026: Obsolescence in the 30 FPS.** A conventional realtime bridge correlates a command with the last successfully sent string of its NPC and its initial times; the newer sample does not queue up `stale_observation`. Checking this boundary is added to `gothic-body-watch-test`;  runner path and pure gate track retained.
The pilot maintains the `sim_step` causal boundary of the existing `accepted` event: the lines before the acceptance update only the memory, the new actions wait for the observation of the result of the adoption without changing the P30 and the controller checks.
After the review, the single loss of `accepted` became temporary: the `accept_wait_timeouts` counter, continued on the next line and completed only after 2 with silence with unconfirmed commands; the event later saves the filter `sim_step`.

**19  2026: Preparation of P30 in slow operation.** One-off connect and initial `reset` are separated from the combat step limit; the initial `reset` is repeated once. An indefinite capture no longer ends the fight immediately: status restores the lease issued or allows a replay after confirmation of no application. While condition unknown, no recapture; after the window, the previous cancellation and cleaning is performed.

After the review, three recovery races were fixed: the dispatcher continues to clear the application after `finish_deadline` without manual questioning the outdated roster `body` does not prohibit repetition in the remaining window, and the confirmed lease event triggers the policy and heartbeat even when unavailable status.

**19 october 2026: release away.** In a test bench without a window, the hero is removed to 90 m as an observer and as a real target NPC. In the observed NPC the animation continues to be updated beyond radii `AiNormal` (30 m) and `AiFar` (60 m) but the return was waiting for the end of the protected segment by the game clock 1122 play-load Mac occupied 4913 wall-ms release and 6921 with watchdog. The long-range handoff now cancels the team, clears the battle line, movement, combat posture and its FAI/animation waits without waiting for the segment;  `native_restored` event retains the original `release_reason`. Falls, hits, water, interactions and magical states are shifting to native with their posture and expectations. For outdated long-range mode, the current distance of the hero is additionally checked: his return is kept close by a protected segment. Added border readings to status and release/watchdog checks and hero return.

**19  2026: Head and Action Track for Mac Duels.** `prepare --track-head` includes the track of the primary actor, `labels` exports `actions.json` with head and HP on each frame and commands on each frame `started`. Eight previously filmed Mac videos were replayed in dev-ubuntu (Xvfb/lavapipe, the same engine `main`, camera and 1920×1080): 3163/3163 frame maximum difference in the game time of the 0 ms frame, all 138 actions coincided with the original received commands in order and ID. The start time and HP of each frame matched the Mac logs. Six frames of two Mac videos have head points checked; synthetic checks and comparison of schedules — 22/22. The game on Mac did not start. [Table, files and PNG](../reports/npc-body/2026-10-19-replay-track/README.md).

**19 october 2026: shooting repeats on macOS.** `body_replay_film.py render` the game is run directly through Metal, and the sound is set to (`soundVolume=1`, `musicVolume=0`, `worldSounds=0`), loopback 48 kHz and retains a separate WAV near MP4. For the filming 1080p used `--size 1920x1080`: window size at points is calculated by screen scale through AppKit; `vidResIndex=0` does not allow sequential grips to reduce the buffer again. Linux- Xvfb/lavapipe path saved. Checking the environment of both platforms and mandatory WAV on Mac is included in the `test_body_replay_film.py`; with schedule comparison checks – 12 tests, including displays 1×/2×.  Ryzen recorded eight fresh P30 duels, wins 8/8. All eight takes are filmed on Mac in 1080p with WAV and accepted for the roller 414/414 team events matched, teams rejected 0;  HP and the time of the battle coincided 8/8. The coordinates of Mac and Ryzen physics differ by fractions of a millimeter (maximum spatial displacement of the actor - 0,107663 cm, rotation — 0,001198°); strict equivalence 0/8. The shooting criterion allows for these numerical differences and requires the same commands and outcome with HP and time; engine didn't change. [Summary and files](../reports/npc-body/2026-10-19-replay-mac/README.md).

Status: ** 1–7 steps ready;  8 stage – gate combat completed (gate v16, 15 October 2026, Ryzen 9 3950X)**: known scenarios  4 NPC and fresh screening on 20 seed passed all combat thresholds; the service budget on this host was not measured and remains a separate report. [Outcome gate v16](../reports/npc-body/2026-10-15-gate-v16/README.md), [post-stop](../reports/npc-body/2026-10-15-stage8-resume/README.md), [stop-over](npc-body-stage8-stop-report.md).  gate release on 100 seed not started.

 37 completed physical demonstrations including turn, bounce, wait300 and wall; GRU/MLP trained on a general periodic dataset with 11 classes. The first checkpoint passed the 12/12 micro-tasks but 0/6 duels native perception loss and back to native AI. Further training on the 207 body and known verification are described below; final admission is also not passed. No new launches scheduled.

**First result, one NPC with a melee weapon that chooses the next combat primitive through GRU and fights in a reproducible headless stage `dev-ubuntu`.** The engine saves motion, collisions, damage, animations and interrupt limitations.  LLM and Strands set the intent and mode; GRU receives a numerical task and a state of battle.

First, we fix the contract and allocate headless runner from the engine. Then we create observations, the general performer and the correct dataset. Trajectories, duels, reset, BC/PPO and mass evaluation are performed on the server. Global deployment comes after management, delay and quality checks. Local navigation is the next wave on the same interface.

## Size of first version

- A duel of two people, one selected group of weapons, fixed characteristics and an explicitly defined goal `fight`.
- Initial 20 Hz observations for selected participants; battlefield. Frequency is specified by real windows of protection.
- Actions: approach, turn, side step, bounce back, permissible options for impact, block, waiting and continuing the current primitive.
- Total weights of actor, a separate hidden state each NPC; one layer of GRU-256 and a small layer of MLP. Size calculate after fixing the features, the reference point is 0,5–2M parameters.
- Headless runner  `dev-ubuntu` is mandatory before collecting the training dataset. It considers the world to be CPU without a window, graphical context, and a scaling-up renderer VRAM; actor and training run on the CPU of this server or RTX 3090 on budget.
- All models, including MLP, work only on the `dev-ubuntu`. There's recorder in there, and training/evaluation orchestration.  Mac – development, normal game and its gateway; only short integration checks, no series of training simulations.

Full joint control, a new physics engine, neural global pathfinding, monsters, long-range combat and mass training of the entire island are not included in the first version. These tasks are not necessary to check the main layer.

## Stages and dependencies

 1–7 stages completed, gate phase 8 combat completed (gate v16). The next step is the 9 step according to the user’s decision from 15 October 2026: first the simulation speed (9.1), then selecting the best runs and the best ones PPO.  10–11 steps are described but not assigned.

| Stage | Result | Dependence |
|---|---|---|
| 1, ready | Contract of Action, baseline and Delay Budget | Beginning |
| 2, ready | Headless runner engine dev-ubuntu | 1 |
| 3, ready | Frequent numerical observations in a general simulation | 1–2 |
| 4, ready | Combat API and single body owner | 2–3 |
| 5, ready | Headless arena, reset and Measurement of the Speed of the Environment | 2–4 |
| 6, ready | Proven recorder and server dataset | 4–5 |
| 7, implementation | GRU service, MLP baseline and BC; checkpoint quality gate passed | 6 resource budget |
| 8, combat gate passed | Gate v16: known,  4 NPC load and fresh load screening; services - separate report | 7 |
| 9, work | Stronger than the teacher: speed of simulation, selection of the best runs, PPO, new actions and situations, comparison MLP/GRU/Mamba. 9.1–9.2 ready, the first run of 9.3 gave a working model P30 | 8; begin 9.1 |
| 10, work | Integration with intent and limited inclusion in the world: P30 leads a battle NPC hero and his companions in a live game; the first version (1–4 steps) is ready for 18 in October manager up to four NPC (5.2) and group e2e (5.3) — 19 October; then there are the half-hour walk and half-hour walk | 8 common release gate |
| 11, not started | Local navigation, obstacles and multiple goals | After the first version is ready and resumed |

Numerical budgets are lower – **starting-point**, not the promised results. At the 1 stage, we check their realism and fix them before training. If the budget changes, the report explains the reason; the criteria are not suited to the selected checkpoint.

## General rules of the interface

### Source of decision and executor

`native`, `scripted`  `neural` selects the next primitive at one point and uses the same set of actions, mask and performer.  `scripted` provider software is needed for testing API; it's not a neural network.

Now native `FightAlgo` chooses instructions, and `Npc::implAttack` can first rotate NPC instead of hitting, delay the start or turn the wait into a bounce. Before training, we share **intent**, **primitive**, **acceptance** and **beginning**. Transformations are made in general resolver, and not left only inside the path native AI. When recording, we record all of these stages. Refactor maintains native queue/combo order, `nextFromQueue`/`consumeAction`, delays and number RNG calls. Normalized primitives do not pass the second semantic transformation only in the neural path. [FightAlgo](../Jivat/common/game/fightalgo.cpp), [combat](../Jivat/common/world/objects/npc_attack.cpp).

The request for frequent primitive does not go through the current `NpcController::action`: this path is designed for long actions and can clear the queue. GRU replaces the source of the next combat solution, retaining the execution of the current animation. [NpcController](../Jivat/ai_bridge/npccontroller.cpp).

### Identifiers and time

| Field | Rule |
|---|---|
| `session_epoch`, `world_epoch` | Changes with appropriate reconnect/load/world change; the old messages are invalid |
| `entity_id` | The world's unique runtime ID; script symbol stored separately. Two NPC one species not divided ID |
| `control_generation` | Changes when you change owner, reset and restore after an uncertain service state |
| `observation_seq` | It's growing in the framework generation; repeated hidden state does not update twice |
| `goal_version` | Version of a Structured Problem; the old task is not applied |
| `t_game_ms`, `dt_game_ms` | Game time and playtime; units and phases of the image recorded |
| `valid_for_ms` | The maximum age of observation for the team is checked by the engine by the saved local time of its creation |
| `command_id`, `decision_id` | Link choice, confirmation and execution; the duplicate does not start the action again |

`tickCount` the game is saved and loaded, can go backwards and depends on the scale of the game time. It is not a common monotonic clock for the server and Mac. TTL the watchdog on the local `steady_clock` engine and the monotonic measurements of each service are set separately. You can’t compare the monotonic timestamps of different machines. [GameSession](../Jivat/common/game/gamesession.cpp).

In a regular game and realtime evaluation, the engine checks the relevance in the game scale and by the local age of the shot. Pause doesn't create new solutions; when resumed, a fresh picture is requested and waiting teams are disabled. Load always starting a new generation of management.

For headless training from the outset lockstep: runner gives out surveillance and waits for action until simulated time advances. CPU/GPU the expectation does not consume the window of protection and does not become a game penalty;  wall watchdog interrupts the suspended job as infrastructure failure. If you want to simulate the delay of the reaction, it is specified explicitly in the game substeps and recorded in the game manifest. You can’t speed up the game by increasing `timeMul` or just stretch it TTL. Realtime evaluation checks the same actor with real-world deadlines; accelerated learning does not replace it.

### Proposed communications

Names and fields are specified at the stage 1; the new version number is selected when implementing the project, taking into account the remaining changes.

| Message | Purpose |
|---|---|
| `body_watch` | Subscription for compact observations with frequency and limit of actors; it doesn't take over the body by itself |
| `body_observations` | Observation Package, masks, `can_decide`, current primitive and latest actual result |
| `body_control` | A clear change of ownership and lease; answer generation |
| `body_action` | One primitive for a specific actual observation and task |
| `body_action_result` | `accepted`, `rejected`, `started`, `completed` or `cancelled`; reason and effective primitive |
| `body_event` | Smash, hit, lock completion, loss of target, death; frequency-bound |

`accepted` means that the arbitrator has accepted the command; it is not synonymous with `started` or damage. Before `started`, age, goal/generation, owner and admissibility are re-tested. An outdated waiting command gets `cancelled` with cause, not run after lock. Every refusal has a reason stale, expired, invalid mask, owner changed, target gone or incompatible state. The next solution is limited to one element;  backlog is not allowed to continue.

##  1 Stage Contract and Initial Measurements

Artifacts of implementation: [battle-contract](npc-body-combat-contract.md), [configuration melee-v1](../evals/npc-body/melee-v1.json), [scripture](../scripts/bench/body-melee.bench), [launcher](../evals/npc-body/README.md) and [server-side launcher](../scripts/body-baseline-remote.sh). Trace it is only used in combination with bench and `JIVAT_BODY_TRACE=1`; stage 1 it does not add external management NPC.

**Completed:** seeds 17/29/43, duration of 14 133 / 17 234 / 9 800 gaming MS terminal without timeout; all six participants have native choice/consume, animation hooks full and guard snapshots. p95 maximum interval of images - 66 ms, additional edges are present.  `complete` report, original trace/manifest stored on server and in ignored `data/`. Renderer lavapipe  Xvfb gave about 8% realtime  CPUQuota 200%; this is the original mechanics of the headless refactor, not the throughput of the future runner or latency model.

**Do it:**

1. Choose one melee duel in an isolated location with fixed weapons, HP, defense and skill. Existing `npc-fight.bench` mostly checks archers and a still hero; new melee script needs to be developed separately.
2. Measure the windows of swing, impact, block, recovery and interruption; determine when native AI really chooses a new primitive.
3. Record action vocabulary, masks and native Intent Transformation. `RUN_BACK` while TODO; A short `MoveBack` is not considered a complete escape.
4. Select a single phase of the image.  bridge is now being processed before gaming update; you cannot mix the state before the action with label after it without explicit timestamp/decision boundary.
5. To fix the method of obtaining reference trace standard simulation and baseline on the server: duel outcomes, damage, duration, decision intervals and phase order. Save reference to refactor with build/asset hashes: The coincidence of two modes after the same erroneous editing is not enough. In the 2 phase, it is used for comparison. Survey the team path and determine the workload – first one controlled NPC, then four active.

**Readiness:** there is a table of fields and units, a list of primitives with start/complete/interrupt conditions, a diagram of the phases of the tick and a report baseline. For each field, it is known whether it is NPC or privileged telemetry for analysis only. Adopted budgets and evaluation scenarios;  action space has no primitive without a performer.

**Verification:** one short reference melee script without a model and reading the actual phases in engine trace; automatic series on Mac are not running.  reference on `dev-ubuntu` is fixed without changing the sales services. The result is the first report in `reports/npc-body/`, the configuration of the script in the Git.

##  2 Headless runner step on dev-ubuntu

**Completed:** Linux target `gothic-body-runner`,  simulation step of the regular game and runner, CPU resources/world/audio adapters, JSONL `reset/advance/status/close`, lockstep and realtime. On `dev-ubuntu` assembled executable and the series is over `stage2-v3`; [runtime launch](npc-body-headless-runner.md), [configuration parity](../evals/npc-body/headless-parity-v1.json), [results](../reports/npc-body/2026-10-13-headless/headless-report.md).

Full rendered/headless trace coincided for seeds 17/29/43 in lockstep, lockstep with customer delay and realtime; there were also two comparisons of the regimes runner. The baseline saved to refactor passed the strict replay 17 recorded random variants of block clips AI, movement, damage and outcomes calculated by the engine. The variants of the block originally shared `std::rand` with sounds, so a direct comparison of the historical RNG and the new benchmark `isolated` naturally diverges; diagnosis retained. [Method and limits of verification](npc-body-headless-runner.md#reproducibility-of-animation-options)  historical trace is not replaced by the coincidence of two new modes.

 lockstep measured 64,61 substeps/s and 2,14 game seconds per wall second, peak RSS 562,60 MiB. 100 resets: p95 910,14 ms, warmed RSS +0,43 MiB, FD/thread span 0. Sight/occlusion, sound lifecycle, native perceptions  IPC probes passed. Graphics/window/audio device not created; ASR/TTS units left active/running. Their latency wasn't measured. Policy transitions/s  provider and recorder are not yet available; measured native choices/s. Readiness is limited to human 1H melee-v1 and individual sensory probes.

**Scope achieved:** a separate Linux executable `gothic-body-runner` that uses real engine simulation and game data it does not create a `Tempest::Device`, window, swapchain, renderer or audio device. Hidden window, minimised game and `xvfb` do not close this stage.

Runner it uses a general simulation of the engine. Do refactor graphic resources were created at the start `World` created vieweh simulation/animation updates were associated `MainWindow::render`. CPU the resources and functions of the world are now separated from GPU allocation and presentation. [Start of the game](../Jivat/game/main.cpp), [Resources](../Jivat/common/resources.cpp), [World](../Jivat/common/world/world.cpp), [MainWindow](../Jivat/common/mainwindow.cpp).

**Work accomplished:**

1. Select a total simulation step for a regular game and runner with the previous script/world tick, animation update, root motion, animation tags, hit/block/damage events and perceptions. One `GameSession::tick` call is not enough: Update animations separately, and animation tags is involved in the damage.
2. Share CPU loading skeletons, animations meshes for collision/hit geometry and weapon attachments from textures shaders and GPU buffers. Turning off the picture should not turn off the pose, root motion or hitboxes.
3. Add headless world/view/audio adapters. Remove playback and visuals while retaining game audio events, perceptions, callbacks and required durations. You can not change the conditions of the battle without an audio device.
4.  arena focus and active participants with the same AI LOD semantics as in the reference arena. The absence of a hero/camera should not translate fighters into `AiFar` and disable perceptions.
5. Make the minimum env API: `reset(scenario, seed)`, `advance(substeps/until_decision)`, `status`, `close` and the connection point of the future `step(actions, substeps)`  4.  simulation substeps is separated from the policy period; the first value and order of phases are taken from reference.  body API is running native AI in scripted scenarios.
6. Implement lockstep and realtime modes in one simulation. Lockstep  wall clock does not wait for substeps to progress and stops the world from moving forward policy; realtime reproduces normal speed and timeouts. In both modes, the same game mechanics are maintained.
7. Prepare user-local Linux build/toolchain, paths to assets and save/setup, own runtime directories and CPU/RAM/threads/disk budgets. User game data is not included in Git. Dependencies and services are placed in `~/gothic-ai/`; system packages and Docker configurations are not changed.

**Linkage to learning:** runner, recorder, collector  `body-service` is working on the same machine. Start with localhost/Unix socket IPC with the same feature/action schema and resolver, without ChatGPT, ASR/TTS and Mac gateway  training loop. These models continue to operate independently; shared host resources still counted.

**Readiness:**

- Binary on `dev-ubuntu` launchless DISPLAY/Wayland graphical backenddoes not create graphics device and doesn't renderer VRAM. No dependence on the running game or process Mac.
- Native reference and headless use the same assetssettings seeds common simulation step. Trace it is also compared to the refactor record: primitives /consume, animation hit/block timings, HP/damage root motion, collisions and terminal outcome. There are no significant differences in setup; allowances are set before the estimate. Reference receive the method selected in the 1 step on the server. Parity masks is added at the 4 step when the total resolver/API is ready.
- The test separately confirms that CPU animation update and damage events continue to work; combat does not turn into AI calls without executable mechanics.
- Arena participants retain the expected perceptions and AI LOD regardless of the camera. Invisibility and audio perceptions are checked by events, not by picture.
- Lockstep gives the same trace game with different wall policy response delay if simulated delay is the same. Realtime delays are recorded separately; operational watchdog is not issued as a terminal defeat.
- Reset does not leave the old targets, queues, effects, leases, and event/reward state; 100 short consecutive episodes show no unexplained growth of RSS, files, threads, or freezes.
- The report contains CPU/RAM, actual substeps/s and transitions/s, reset latency and the impact on current services. Acceleration beyond realtime measured or explicitly stated that runner does not yet provide it; a specific multiplier is not promised.

**First launch: one runner and one simulation at a time.** Process pools/multiple arenas are not included in this phase and are not automatically triggered; this is a separate subsequent solution, taking into account the rules of the project and the measured server stock.

**Code:** the new CMake target/entry point,  simulation driver and CPU/headless adapters in total `Jivat`; scripts build/run on the server. Check out one `body_headless_parity` series with scripted/native episodes on `dev-ubuntu`. Before the next steps, headless and regular build must be collected, and existing gameplay and save/load must be retained.

##  3 phase Frequent observations

**Completed:** general CPU builder [BodyObservations](../Jivat/common/game/bodyobservations.h), passive `body_watch/body_observations` in runner and ordinary bridge,  cache Python transport types/limited, numeric journal, validator and server series `stage3-v1`. [Scheme and launch](npc-body-observations.md), [configuration](../evals/npc-body/body-observe-v1.json), [measured-up](../reports/npc-body/2026-10-13-observations/body-observe.md), [checks and restrictions](../reports/npc-body/2026-10-13-observations/validation-notes.md).

For 600 633 game MS realtime received 52 812 shots four copies 48 008 periodic and 4 804 additional. The 20 Hz period is quantized by 30 Hz substeps: p95 66 gaming MS and 67,76 wall MS maximum wall of the 91,30 ms. No dropped rows/events, sequence gaps, missed period buckets and invalid numbers. Each NPC selected native actions and attacked in all ten minute intervals; real loss of HP confirmed trace. Events delivered in a picture of the same substep.

Added work of the four NPC: p95 0,273 wall limit 2 ms. Three pairs of identical scenarios gave medians 69,41 / 70,19 substeps/s off/on; no speed decrease detected, negative measured difference does not mean acceleration from subscription. Native ordered melee trace seeds 17/29/43 coincidentally off/on. The real overflow has an exact match to dropped count and sequence gaps; four-four privacy cases filtering Hidden Features by Independent Truth of the Same Phase. 64 target-tests passed.

**Scope achieved:**  compact numeric stream without inventory and long text `snapshot`. Initial frequency 20 Hz for selected participants, observations are maintained and animation lock.

The first circuit contains relative position/speed of the target, distance and angle, HP, weapons and skill native flags of the attack and the observed attack interruptibilityprevious result native goal and `dt`. The range of weapons and phase methods are taken from the performer. `availability_mask[12]` informational semantics; `can_decide/control_allowed/action_mask_valid=false`  lease and the total resolver stage 4. `native_decision_eligible` separately read-only gates. The LLM goals and execution IDs are also in the phase 4.

 16 Landscape/Object rays are added, limits four NPC, 256 line 32 pending events on actor and 4096 live runtime IDs. Current information about the invisible target is equal `null`; the last known position and age. Debug oracle stored separately. Explicit fixture teleports and first visibility after skipping are disabled derivative velocity.

Periodic and event data are combined by a single sequence. The images have a `post_simulation_post_animation` phase after the world update and poses before the end of the day benchmark mutations. Line limited, losses marked. Network memory  policy can be updated with the `can_decide=false`; external commands are not executed at this stage.

**Readiness:**

- 10 minutes of passive observation without body capture: correct ID, sequences, units, masks; no NaN and unlimited buffers.
- In normal realtime scenarios, the p95 image interval is no larger than 100 ms at a given frequency; pass-throughs frame quantization reported.
- The swing/hit event enters the stream no later than the next available sample tick; limit play-frame.
- For four active NPC supplementation simulation thread - target p95 up to 2 ms, fall headless substeps/s up to 5%; the effect on the realtime step is measured relative to baseline. These are the initials budgets fixed in the stage contract 1measured after readiness headless;  frame time client is further verified during integration. If the rays are more expensive, reduce their budget and repeat the same scenario.
- Subscription is turned off without changing behavior native AI; invisible goals do not give actual privileged features actor.

**Code:** total builder observations for headless and `Jivat/ai_bridge/`; types in [protocol.py](../server/src/gothic_ai/protocol.py), transport of the usual game [game.py](../server/src/gothic_ai/game.py), local env API for runner.  schema/unit tests and one server script `body_observe`.

##  4 Combat API and Body Arbitrator

**Completed 13 October 2026 of the year.** [API and runtime](npc-body-api.md), [report](../reports/npc-body/2026-10-13-body-api/validation-notes.md), [37 independent](../reports/npc-body/2026-10-13-body-api/body-api.md). The common arbitrator is located in `Jivat/common/game/bodycontroller`, headless and bridge use one parser/resolver/executor. Native-off this is the same as the 3 archive seeds 17/29/43. The first version controls melee for the current native target; strategic goals and other goals are still planned.

**Do it:**  resolver/mask and source selector are shared near `FightAlgo`/`Npc::implAttack`; separate body controller in bridge. First, the commands are set scripted provider.

The arbitrator admits one owner. Native AI, soft `npc_act`, conversation control and new policy do not have to choose the movement or clean each other’s queues at the same time. Possession is allowed according to `body_control`, script limitations and purpose. /native takeover 's storyline completes neural generation.

Mask it describes the really acceptable primitives. The contractor re-validates them at the current state. Teams during unauthorized lock do not interrupt the strike. In a normal game and realtime evaluation at timeout or disconnection, the next choice is returned to native AI at the safe boundary; current admissible animation ends normally. V lockstep wall watchdog concludes/marks the episode as infrastructure failure with final observation, if possible; the collector does not continue it as a normal duel after a failure policy.

**Readiness:**

- Scripted provider launches every primitive of the first version; trace links Choice, Acceptance, Beginning and End.
- Native and scripted use the same resolver and executor. Seeded primitive/queue traces before and after refactor confirm the order consume and RNG calls; with recording and API turned off for control, baseline is kept within the initial variability.
-  duplicate, out-of-order, stale goal/generation, late checks unknown purpose, death, load, disconnect, and pause/resume. No such request will re-run the action and create a second owner.
- After losing provider, there is no perpetual freeze: in realtime watchdog returns native at the next permissible boundary maximum - set timeout plus remaining uninterrupted primitive;  lockstep ends emergency episode. The meaning and mode are visible in trace. A command accepted before lock, but no longer relevant to launch, does not receive a command `started`.
-  body mode connection does not bypass weapon/animation/collision checks and does not replace `npc_act` with frequent long commands.

**Verification:** pure protocol/arbiter test fake; one `body_api` e2e on a runner server with a scripted sequence and fault injection. Resolver  masks common to env API and bridge. Changes to existing [bodies.py](../server/src/gothic_ai/bodies.py), [npccontroller.cpp](../Jivat/ai_bridge/npccontroller.cpp) and [npcobserver.cpp](../Jivat/ai_bridge/npcobserver.cpp) are checked for owner conflict.

##  5 Headless Arena and runner episodes

**Completed 13 October 2026 of the year.** [Arena and API episodes](npc-body-arena.md), [outcomes and limitations](../reports/npc-body/2026-10-13-arena/validation-notes.md), [report-in-law](../reports/npc-body/2026-10-13-arena/body-arena.md). Full `stage5-v2`: 100 recovery from real damage/movement /active wait, 130 arena snapshots/episodes, microepisodes 12 paired and 12 throughput episodes.  2,471 measured real policy transitions/s with reset and local provider; p95 reset 1,168 s The budget for collecting 32768 such solutions for 6 hours passed by simulator-only forecast; model inference and optimizer has not yet been measured. `control_lost` completes an unsuccessful candidate episode, is excluded from actor updates and does not count as a victory.

**Do it:** episode orchestration over headless runner on `dev-ubuntu`, reset from save/setup control with re-setting participants, characteristics, position, goal and seed. Add a series of short tasks: distance, block scripted attacks, own kick and native duel.  Mac episodes are not going to be.

The existing fixed test bench with 30 fps and `seed` step is the source of scripts and reference, but remains a graphics game in itself. Use compatible commands/shared script data and new headless API; check the actual throughput with local provider and without video. [TestBench](../Jivat/common/testbench.cpp), [bench tools](../scripts/bench/README.md).

`terminated` means death/disablement or a terminal goal achieved; `truncated` — time limit or `control_lost` for loss of scripted target. Load, crash, disconnect the unsuccessful setup has a separate infrastructure status. Timeout loss of control is not marked by victory.

**Readiness:**

- 100 successive resets one-way runner return the test HPequipment, positions, goals, queue and initial state of management; no trace of a past duel.
- One seed/setup is repeated with verification initial state; the remaining indeterminacy is described. No need to promise the identity of the whole game.
- Terminal state drop off reset; generation changes, recurrent state is cleared.
-  paired evaluation: Same setup/seed for native and Candidate, with Side/Position Changes.
- The report contains episodes/s, the real policy transitions/s, reset latency and `число шагов / фактический throughput` Prediction for Training.
- Decided whether the actual headless runner speed is enough for a small PPO run. If not, server runner optimization becomes a challenge before a lot of learning; transferring series to Mac is not a circumvention of this gate.

**Code:** general melee scenario/setup, headless episode runner and reference adapter [testbench.cpp](../Jivat/common/testbench.cpp); reuse [scenarios/companions.py](../server/src/gothic_ai/scenarios/companions.py) and [bench_report.py](../scripts/bench_report.py) where they are suitable without GUI. Verification – one server series `body_arena`, pytest and simulation sequentially.

##  6 Stage Trajectories and Dataset

**Completed 14 October 2026 of the year.** [Contract recorder and loader](npc-body-trajectories.md), [outcomes and limitations](../reports/npc-body/2026-10-14-trajectories/validation-notes.md), [report-in-law](../reports/npc-body/2026-10-14-trajectories/body-trajectories.md). Full `stage6-v1`: 23 episode, 16 421 observation 1 236 solutions/transitions and 681 suitable BC label. Raw causal joins, masks, lifecycle, group train/eval/test/OOD splits, train normalization and ordered loader with reset/burn-in tested; OFF/ON and the historic native baseline matched. Train contain 455 labels. Coverage gate first BC **not yet passed**: `turn_to_target` 14/20, `jump_back` 0/20, `wait_300` 0/20; no-show. The optimizer and model were not launched at this stage.

**Do it:**  body recorder on `dev-ubuntu` signed to headless observations/decision/execution events. Semantic trace conversations are not used as a primary frequent journal. Write compact files with subsequent packaging for training; JSONL suitable for the first diagnostic episodes.

| Recording level | Contents |
|---|---|
| Manifest | Schema, build/commit, hashes assets/save/setup, scenario, seeds, action/feature versions, teacher/model, simulation mode/dt/delay profile, conditions split group |
| Observation | Epoch/generation/entity/seq, image phase, `t`, `dt`, signs, mask, `can_decide`, goal/style |
| Solution | Source, decision/command ID, native intent, if available normalized chosen action, accepted command |
| Enforcement | `started/completed/rejected/cancelled`, effective primitive, reason, playful reason timestamps |
| Transition | Next observation, damage/target events, duration, terminal/truncation/infrastructure flags |

Native teacher log in a common point of selection. Current animation is not considered a new action on every frame. Lock ticks they are stored for memory, but have `decision_valid=false` and do not fill the entire BC loss class `continue`. If the selected intent has been converted to resolver, expert label refers to normalized action;  intent remains for diagnosis.

Start with 10–20 full duels and protective micro-episodes. Next, the volume determines the coverage: for each action and essential condition, there are successful and unsuccessful examples, including a wall, loss of purpose and poor distance. The target minimum set for the first diagnostic BC is at least 20 of the decision labels of each class included; this is a coverage check, not a guarantee of sufficient training.

Splits — whole groups of episodes, for example 70/15/15. Both sides of the same duel and related repetitions of the same setup remain in one split. Separate OOD set – new starting positions/geometry/adversary. Normalization  class weights is calculated only by train; test not involved in the selection checkpoint.

**Readiness:** validator pass through; no silent gaps, duplicate decisions, episode mixing, labels outside recorded mask or future events in features. Number of decisions, confirmations and completions are verified, unfinished ones are marked. There's coverage report, manifest splits, list of underrepresented states and the ordered sequences bootloader with reset/burn-in.

Replay here checks the journal and the connections, rather than promising to accurately reproduce the world without simulation. The record does not block game thread and does not change the selection native AI.

**Storage:** configs, manifests and reports in Git;  trajectories and checkpoints — `~/gothic-ai/body/data/` on the server.  Mac returns small manifests/reports and selected records for analysis, without a mirror of the entire dataset.  Git does not commit weights, gaming assets/saves and large raw magazines.

## Step 7 Service and behavioral cloning

Implementation: [workflow](npc-body-bc.md), [body-service](../body-service/README.md), [remote launcher](../scripts/body-bc-remote.sh). Results: [validation notes](../reports/npc-body/2026-10-14-bc/validation-notes.md), [free-standing audit](../reports/npc-body/2026-10-14-bc/body-bc.json). `implementation_ready=true`, `checkpoint_ready=false`: numerical and runtime invariants passed; duels require debriefing. Six saved training runs and eval-selected weight GRU/MLP server-side.

**Do it:**  `body-service/` package with `serve`, dataset, BC training and evaluation; separate `uv` environment in `~/gothic-ai/body/`. The service does not load the language model.

Actor: self/goal/geometry features → MLP → GRU-256 → masked categorical primitive head. For the first duel, target is fixed. For multiple purposes, save per-entity embeddings and use scorer for each entity;  pooling is not enough to select ID. Critic will be required PPO.

Comparison: GRU and MLP with the 4–8 observation stack, the same features/actions/BC dataset. First-time sequence chunks — 32–64 observation prefix/burn-in; terminal/reset memory-clear. Supervised loss  expert decision opportunities and locked observations are involved in memory updates.

The service stores the state by epoch/entity/generation, processes the surveillance once and caches the response to the retry. On the first NPC, one consecutive query in the work. Gateway it has a bounded latest-observation mailbox, according to the report gap/`dt`;  timeout with unknown outcome starts a new one generation. The old answer doesn't change the new state. Checkpoint episode-film.

Recorder it also notes what observations the model actually processed. BC  runtime uses a single sampling/coalescing semantics: `gap/dt` does not restore lost history. For the first version, unexpected gap causes a clear reset generation/fallback; healthy the load must be handled without such passes. Later, drops resistance is trained on the same pass mode with a separate assessment.

**Readiness for implementation:** step and sequence forward agree resets work, inadmissible logits disguised normalizer is fixed and schema version is checked. Small overfit on selected trajectories proves performance pipeline. All model forward checks are performed on the `dev-ubuntu`.

**Readiness of the first BC checkpoint:**  held-out per-action precision/recall, confusion matrix, whole-episode results in the arena and comparison with native/MLP. A closed cycle goes through all tasks without softlock. For admission to further learning, primary task success is not lower than native by more than 15 percentage points in the diagnostic set; this is a preliminary gate, without a statement of statistical intransigence. If you fail, first check labels/features, then expand it demonstrations.

**Resource gate:** fresh `nvidia-smi`, measured CPU/GPU runtime and sufficient stock training batch/optimizer/activations. Select CPU or GPU **server** by measurement.  ASR/TTS/Strands services continue to perform their tasks; Docker and the containers are not changed. If training doesn’t fit, reduce batch/length, use a CPU server for a small experiment, or delay GPU training to an affordable budget; resource deficits prior to launch.

##  8 Stage Management in the headless Arena and Error Analysis

**Outcome (15 October 2026): gate v16 — PASS** on Ryzen 9 3950X;  screening GRU 20/20 in all four tasks (native: 0/20 block, duel 9/20); load 4 NPC — neural control ≥ 0,989; p95 models ≤ 1,3 ms. [Report](../reports/npc-body/2026-10-15-gate-v16/README.md). Below is the story before this admission.

**Status: STOPPED_AT_PREFLIGHT.** The only additional SafePeer calibration closed: six episodes with and without HP  infrastructure failure; approved action2/5/11 =0/2/0 demand-on2/2/2. Therefore, the 72, child279, new training and new combat gate were not launched. Fresh screening never-start. [Outcome of the standstill](npc-body-stage8-stop-report.md).  child `stage8-defence-bc-v2` confirmed in 72/72 complete complete blocks (9): 36 train and 12 eval/test/OOD. Combined Dataset – 207 Episodes (148 train, 20 eval, 19 test, 20 OOD); train contains 1104 tags, including 36 new blocks, eval — 169 tags, and five classes of 11. CPU verification  tiny overfit GRU/MLP passed; overfit accuracy — 1,0.

All six CUDA jobs completed on a fixed profile 120 epoch / patience25; GPU unit — 23 min 7,662. Monitor saved 681 sample: peak of our 472 MiB processes, minimum free VRAM 4646 MiB; the four services have retained active/running and PID. Selected GRU seed 11 / epoch 25 and MLP seed 11 / epoch 14, weight-fixed 2026-10-14 11:15:23.540769 UTC.  GRU accuracy on stored tags: eval 164/169, test 74/92, OOD 117/156; block recall 12/12, 17/18, 15/18 without false positives. Warm CPU p95 — GRU 0,132028 ms, MLP 0,117020 ms. Independent [numerical audit](../reports/npc-body/2026-10-14-combat/defence-v2/README.md) passes 3867 file bindings.

Gate-v1 passed; gate-v2 stopped infrastructure `rng_state`. Gate-v3 registered known matrix: 3 shadow, 24 ordinary, 6 reaction. [Known audit R2](../reports/npc-body/2026-10-14-combat/gate-v3/README.md) — PASS: plethora GRU preserved HP300, neural control 1 and fallback 0; physical start of 66 gaming MS at 166 ms. First reader failure saved; external correction change-over predicate `shadow` for native comparator empty controls. Numerical audit, selected weights and normalizer former; there is no overall combat PASS.

Compact/startup/dispatch hooks connected, eight CPU runtimes warmed up to reset. The subsequent [gate-v4](../reports/npc-body/2026-10-14-combat/gate-v4/README.md) completed known 3/24/6 but failed to pass the control threshold in one distance case physical success, 2/3 of decisions made strict stale rejection and one fresh retry, without fallback. The old launch does not have tick BEGIN/native READ, so the upcoming observation EMIT does not set the start of the tick.  API refusal does not receive an exception or a credit.

[Motor-v14](../reports/npc-body/2026-10-14-combat/motor-v14/README.md) (`ac2dfe…5263`) passed full native parity 17/29/43, API37, realtime4, visibility8 and compact10. Its queue probe with zero real priority admissions saved as FAIL. [Queue15](../reports/npc-body/2026-10-14-combat/motor-v15-queue/README.md) the same binary confirmed 13 heartbeat admissions, one post-tick read request and two accepted/started wait11 fail; six-six tests passed. This is not 13 priority combat. Delivery uses paced heartbeat, bounded fresh retries and explicit compact transport with `discard_hidden`; rejected commands fail to get credit.

Gate-v5 declaration passed for 17,487 with bindings Motor14/queue15, failed gate-v1/v2/v4 and known-v3.  focused tests — 58 PASS and two fixture failure;  fixtures only passed 2/2 with unchanged producer. Known 3/24/6  [audition gate-v5](../reports/npc-body/2026-10-14-combat/gate-v5/README.md) is completed but has not passed latency: second memory-only GRU step 18,962995 ms at 5 ms. First control step 1,243341 ms; both real blocks, HP300, control 1 and fallback 0. CPU/thread samples no steps, cause of the spike is not proven.

[Gate-v6 known audit](../reports/npc-body/2026-10-14-combat/gate-v6/README.md) — PASS  42,099 s: 3/24/6 closed, issues empty. Frozen CPU profile tests48  final evaluation tests63 passed. Private PyTorch intra-op1 confirmed 2205 real forwards (802/1387/16); interop12,  normalizer and quality thresholds formerly. GRU maximum case model p95 — 1,440461 ms observation→arbitration9,690933 ms collector→send5,542793 ms; healthy neural control minimum1. Both true reaction blocks: start66 game MS at window166, HP300, damage0, fallback0.

Subsequent [load gate-v6](../reports/npc-body/2026-10-14-combat/gate-v6/load-failure.md) — FAIL: 10/12 cohorts (native4/GRU4/MLP2). After receive→process gap169,008339 the first actor and maximum171,622080 ms next stream MLP gave observation_too_old everywhere4; body_release completed the arena at 367 ms unexpected_control_loss:released. HP all four 3000, damage0, visibility are saved. Gemma  p95 protected has grown from 108,032685 up to 147,864559/149,453219 ms at native/GRU (+36,87%/+38,34%), budget10%. GRU control0,99515/1/1/0,98710  fallback does not cancel these refusals. Individual [GC profiles](../reports/npc-body/2026-10-14-combat/collector-gc/README.md) we measured the real pauses, but the reason for the old ones169 ms is not proven.

[Gate-v7](../reports/npc-body/2026-10-14-combat/gate-v7/README.md) gave startup infrastructure failure: shadow0, preexisting frozen ownership375 private UV Python3.12.13. It exists before imports and after 8warm, mutator calls does not exist. Exact version/path/executable SHA bootstrap opt-in passed actual375→0/freeze8891/close0 and pure tests28preserved GC enabled/thresholds700/10/10;  nonzero ownership is not removed. Gate-v8 frozen: preregistration PASS50,177 s, targeted runtime76/final70 PASS.

[Known audit gate-v8](../reports/npc-body/2026-10-14-combat/gate-v8/README.md) — PASS  62,755 s: 3/24/6 closed, issues empty, both GRU reaction blocks HP300/damage0/block1/fallback0. Maximum case model p95 GRU2,209114 ms; repaired population control minimum1. Neutral block diagnostic8/9 preserved separately. All right2518 forward CPU intra-op1; dynamic GC enabled, bootstrap375→0/static freeze183578/183641/close0 tested.

[Load gate-v8](../reports/npc-body/2026-10-14-combat/gate-v8/load-failure.md) — FAIL: 5/12 cohorts (native0–3 and GRU0), partial GRU1 stopped after current masked action8 failure at moving target. Source mask  true, the current physical false; no strike received/not started, owner saved. Native20/20 protected p95: ASR −0,97253% PASS, TTS +10,02641%, decider +24,24811%, Gemma +51,08487% FAIL budgeted10%. GRU5/20 not valued.

[Motor16](../reports/npc-body/2026-10-14-combat/motor-v16/README.md)  a1695d…bc0c2 has passed full native parity 17/29/43 with zero differences realtime4, visibility8, compact10 and API37; full-stage4 issues empty. [Queue17](../reports/npc-body/2026-10-14-combat/motor-v17-queue/README.md)  FAIL: `body_control_status` 8/81/153 queries received answers before the next tick expired when running and not suspended realtime. For request8 reply stayed step17/game16327eh Tick18 scoot step18/game16361 it only started after him;  native timestamps is saved in the report. Gate9 targeted runtime101/final78/combat-reader82 tests passed, quality cases/model forwards — 0. [Motor18](../reports/npc-body/2026-10-14-combat/motor-v18/README.md)  [Queue19](../reports/npc-body/2026-10-14-combat/motor-v19-queue/README.md) on runner `681a1704364e07836f839c3e4382b16ae43b28ae3bf75fb46f7884e2b10a1359` passed full native parity 17/29/43 without distinction API37/realtime4/visibility8/compact10 and four unchanged stringent queue checks. Queue19  18 WRITE admissions (all heartbeat), 10 fresh query chains three wait11 accepted/actual started without failure; six-six reader tests passed. This is not 18 combat teams; failed Queue17 unchanged. Gate10 known collection completed with FAIL before load/reaction/fresh. Guarded masked refresh  opt-in actual native-deadline polling retain physical masks and freshness. /normalizer and thresholds weights are former, fresh screening did not start, 8 stage is not completed.

[Gate10](../reports/npc-body/2026-10-14-combat/gate-v10/README.md) completed shadow3 and ordinary22; partial `realtime-native_duel-223-1-gru`  145 actual forwards and one age fallback  146 model inputs. Control — 12/13 = 0,9230769: one stale failure  oldest observation337/game23561 s age166 then triggered hidden reset/release6046, `native_restored` on game23761 and `unexpected_control_loss:released`. Process wall p95/max — 2,591128/9,772362 ms. RPC observations187,74668 ms/action78,658525 ms/events81,912808 I'm a match  native steps70–103 ms at normal9–10; packet p95/max0,420/1,96 ms and neighboring GC0,349 ms do not explain delays. Masked budget not exhausted, cause not proven. A separate native CPUv2 diagnostics kept 606 response attestations: CPU −23,31%, but tics are slower;  diagnostic run does not prove the cause Gate10 FAIL. Weights, normalizer, masks and quality thresholds formerly.  load, reaction, fresh and Gate10 are not on the way; at that time, the 8 phase was IN_PROGRESS.

[Motor20](../reports/npc-body/2026-10-14-combat/motor-v20/README.md) and [Queue21](../reports/npc-body/2026-10-14-combat/motor-v21-queue/README.md) on serial-native runner `a83efa28236ff9917b7e7d60a4a508de6feedd31d8d9ff4bc69adeb20ab777b7` completed full native parity 17/29/43 without distinction API37/realtime4/visibility8/compact10 and four stringent queue checks PASS. Queue21 ready admissions — 20, everything `body_heartbeat`; fresh query chains — 7, four-four wait11 accepted and actual started, rejected — 0; six-six reader tests passed. Counts Queue19 bearable. Header `worker_execution`: `serial=true`, `mode=caller_serial`, `worker_pool_created=false`, `native_task_parallelism_cap=1`; manifest `native_serial_workers=true`. All of them 2107 real response packets Queue21 profile; it's a attestations, not a number proof cases. This is native worker pool, not the entire process with one thread. Gate11 frozen: preregistration PASS per 26,768 s, targeted runtime101/final94 PASS.  known audit closed 3/24/6: PASS over 39,393 s, issues empty, reader508cf... checked actual serial worker profile. Load  17:47 UTC began after the completion of the physics-disabled regression linux-v8 and release lock, unit `gothic-body-bc-stage8-final-gate-v11-load`. Baseline written to any engine lease/tick: 80 s baseline, then 12 cohorts (native4/GRU4/MLP4),  protected20 before/during, budget 10% unchanged. [Closed load Gate11](../reports/npc-body/2026-10-14-combat/gate-v11/README.md) — FAIL, exit2: unit wall3:52,841/CPU1:38,928/memory5,6G. Native0–3 finished `time_limit`; GRU0/2/3 — `control_lost`, GRU1 — `time_limit`; partial MLP0 after explicit release finished infrastructure `unexpected_control_loss:released`. [Causal report](../reports/npc-body/2026-10-14-combat/gate-v11/load-failure.md) linked GRU0/2/3 target_visibility_lost to completed RightStrafe4/Idle/no lock; control19/24,32/35,75/78, healthy GRU1 —153/158. Fallback0 lets handoff credit. Partial MLP target_invalid/all masks false at the same lease, receive→send4,848299 ms snapshot→send6,709377 ms/RTT19,703637; explicit release finished infrastructure. Native20/20 ASR/TTS −1,24908%/+8,36735% PASS, Decider/Gemma +10,59663%/+31,21631% FAIL; everything GRU16/15/20/20 populations invalid. Actual4PID before/after matched, the real restart is not claimed; partial run does not receive gate credit. The previous attempt only yielded lock refusal without the launcher-load/service baseline/output/requests; it is a historical expectation, not a quality failure. Fresh never-start. No combat clearance; current status of 8 — STOPPED_AT_PREFLIGHT, all previous failures saved.

Optional realtime transport header `next_tick_wall_monotonic_ns` it stores the actual Linux CLOCK_MONOTONIC deadline, future or past, only in the active/unpaused realtime. `native_deadline_polling`  slices≤5 ms is required  actual overshoot and full periodic/event stream  latency counts. The 184 pattern of the former model.

For baseline/load cadence is given to  4×5 measured +2 warmup, nominal 20 s / actual 20–25 s; count 20 and the 10% budget is maintained. Models and simulations are only performed on dev-ubuntu.

**Do it:**  shadow inference at native run on runner server – check circuitry, time and memory. Then enable GRU as the owner in the headless arena, retaining fault injection and native fallback. Response rate checks are performed in realtime mode, a series of behaviors – also in lockstep with explicit simulated delay. Shadow does not show the quality of behavior after making mistakes learner.

Initial loading is one NPC; after the passage, four active. Consider `neural_control_fraction` only among the decision opportunities. Success achieved mainly native fallback,not attributed GRU.

**Readiness:**

-  healthy run at least 95% eligible decisions is really controlled policy; invariant violations — zero in proven scenarios.
- Own model step: Target warm p95 to 5 ms. In realtime mode local collector from the finished shot to sending the runner: target p95 to 20 ms, including local IPC. Networked Mac gateway checked separately at the stage 10.
- From creating in-game surveillance to arbitration result: target p95 to 100 ms at normal realtime test bench. Start/end of animation is measured separately: animation lock cannot be hidden in latency model.
- On defense microepisodes, observed swing → actual onset of a permissible block/rebound, including sampling, RPC and game tick is measured. Where protection is permitted, this path shall be placed in the 1 measured combat window. Fast arbitration with late gate block fails.
- With duplicates, delay, skip and reconnect, there is no repeat hidden update, second owner or use of the old command generation.
- No hovering, endless escaping, wall-shocking and cyclical primitive switching; failures recorded.
- At a joint fixed load, the degradation of p95 of the selected ASR/TTS/Strands metrics is no greater than the initial budget 10%; measured relative to baseline of the same run, not historical numbers.

**Correction of conduct:** add targeted demonstrations to the learner states visited. DAgger use only if you have teacher oracle without side effects. `FightAlgo` stateful  RNG: A simple second teacher call can change the real battle.  clone of /RNG or independent observer scripted oracle. Gate oracle — markup request does not change game trace. If it is not, DAgger is delayed, PPO remains the next possible step.

##  9 Stage Stronger than Teacher: Reinforcement Learning

Imitation elevates the network to the level of native AI, along with its mistakes: for example, it pulls out a weapon when it is already beaten. To make NPC smarter, the network is trained on the award in the same headless arena of the real engine. What's learned in the arena works in the game without transferring between the simulator and the engine. Starting point – BC weight of the stage 8 (gate v16).

**Working model of the phase 9 — P30** (`edcb77c3…`, first run of PPO with self-play) instead of BC gate v16,  17 user decision of October 2026 after gate and realtime duels. The following comparisons and runs are considered from it. Libras with a critic and a record of origin lie in `~/gothic-ai/body/models/p30` on Ryzen and dev-ubuntu, reference `~/gothic-ai/body/models/working` indicates a working model. Simulations are going Ryzen 9 3950X (16 nuclei, no neighbors; dev-ubuntu shares CPU with CI and services). Update the scales of a small network – on CPU Ryzen or on 3090 dev-ubuntu, by measurement. Each sub-step ends with a report and a user's decision on the following.

### 9.1 Simulation speed

**Completed 15 October 2026 of the year:**  90 solutions/s with 16 parallel runner  Ryzen; tick one runner 2,0 ms instead of 21 with `JIVAT_FOOTIK_WATCHED_ONLY` and `JIVAT_ANIM_SKIP_FAR`, native parity Arena Full. Then `--fork-reset`: the episode goes to fork loaded world, reset 0,27 with instead of 1,23, the initial state and the entire native trajectory of tick to tick coincide with a full reboot; 16 runner — about 150 decisions/s/. Bottleneck now - collector. [Report](../reports/npc-body/2026-10-15-sim-throughput/README.md).

**Step to Decision (15 October):** runner it goes to the tick where NPC can solve (`arena_advance`), the collector makes one exchange for the solution. Episodes are the same (64/64 vs. realtime, 96/96 on short tasks). With model: 116 solutions/s on 16 work sites (was 92), ceiling around 120 on 24; further limits the tick of the world at parallel load and memory (0,7 GB per workman). Next Steps: Several Duels in One World and a Trimmed World. [Report](../reports/npc-body/2026-10-15-advance-to-decision/README.md).

**The Frozen World (15 October):** the rest of Khorinis went about 85% tick. Simple freezing changed the fights: Combat AI, damage throws and `Hlp_Random` all NPC take numbers from one generator. Now the participants of the arena have their own flow (`JIVAT_BODY_SCRIPT_RNG=isolated`), and the rest of the world stands (`JIVAT_FREEZE_WORLD=1`, with the preparation of the arena). Episodes match the realtime of the living world with the same generator (64/64, short tasks 96/96). With model: 309 solutions/s on 16 workmen (was 116), about 340 on 24. Now limits Python: dual feature packaging, provenance hashes and copies torch. This is the next step, not multiple arenas in one world. The assessment that is compared to the training goes with the same generator. [Report](../reports/npc-body/2026-10-15-frozen-world/README.md).

**Light Python (15 October):** the string features are packed once, by a fast packer (`scripts/body_fast_features.py`, bitwise equal to gate: 168 706 strings without discrepancies,) runtime in `lean` mode does not count hashes. Episodes (64/64 vs. realtime) and training data (64/64 files) are the same. 420  16 workspaces (was 309), 431 on 24. Now half the time of the episode is reset: 132 ms from ~135 go to the beginning of the script of the test bench (`set time` recalculates the schedule of the whole world). It should be done once in a template. [Report](../reports/npc-body/2026-10-15-lean-python/README.md).

**Start of the script in the template (15 October):** `--fork-prefix` the episodes play the beginning of the script once, the episodes do fork before `bodyarena` with the same step counters. The episodes are the same (64/64 vs realtime, 96/96). Reset in runner — 2–3 ms instead 136. In the established 688 decision/s mode on 16 workers (577 without it) and 786 on 24: one million decisions per 21 minute.  Python: one driver for several runner with packet inferencing. [Report](../reports/npc-body/2026-10-15-fork-prefix/README.md).

**Multiple process environments (15 October):** `--envs-per-worker` and `--inference exact|batched`. Episodes (64/64 vs. realtime) and training data (192/192 files) are the same. Package step GRU non-bitbitile up (to 7,6·10⁻⁶ in logites,)but no modified action. On this host, slower than one medium per process (742 vs. 788 solutions/s on 24 environments) GIL brings Python process environments into one thread, packets are small, and the host rests on CPU, not in memory. Default: one environment per process. The ~790 ceiling of decisions/s; next – less work on the solution (only the necessary lines, compact format). [Report](../reports/npc-body/2026-10-15-multi-env-driver/README.md).

RL hundreds of thousands or millions of solutions are needed. At the 5 stage, the arena gave about 2,5 decision/s along with reset, the runner tick costs about 20 ms: almost all the time goes to the rest of the world of Khorinis. Without acceleration, an experiment on a single skill takes weeks.

**Do it:** measure on Ryzen lockstep-throughput one runner (decisions / s, episodes / h, reset, memory) and decompose the tick: world, combat NPC, observations, diagnostics, IPC. Then, in turn, and with measurement after each step:

- N  lockstep runner in terms of number of cores and memory, each with its own world and memory seed;
- disabled in training mode heavy diagnostics (visibility trace, body trace, journals IPC); she stays in evaluation;
- cheaper world of the arena (freezing or removing far NPC and objects, smaller area) only with the native parity arena unchanged;
-  reset without fully restarting save if it reproduces the same initial state.

**Readiness:** total not less than 50 solutions / s on Ryzen with native parity stored and previous results of 4–5 steps checks on accelerated runner; time forecast report for 1 and 10 million solutions. If the goal is unattainable, the report says what limits (CPU tick, memory on runner, reset), and the decision is made by the user.

### 9.2 Award and selection of the best runs

**Completed 15 October 2026 two (rounds):**  448 delayed duels round 2 vs BC - 6 instead 17 (McNemar p=0,035), +12 HP, 2,3 fight with shorter; distance and attack unchanged, no exploits found. All in lockstep. [Report](../reports/npc-body/2026-10-15-self-imitation/README.md).

**Repeat on the corrected test bench (15 October):** protocol as worse BC (round 1: 424 victory 439, p=0,008). The reason is that the weights of BC classes in the loss function on policy's own samples pulled it to rare actions. With `--self-weighting none`, two rounds are stronger than BC in 448 duels: 445 wins vs. 439, HP +40 ± 8,  +0,105 ± 0,039, 12,0 against 14,8.  realtime 64/64 wins (BC 63), tick in tick with lockstep. No sign of victory yet; style narrowed down - you need a video. [Report](../reports/npc-body/2026-10-15-self-imitation-v2/README.md).

**Realtime- 15 check in October - winnings not confirmed.** By procedure gate v16 round-trip 2 it passes all the thresholds, but stronger BC never. On 64 delayed duels in realtime, he has 59 wins against 64 against BC,  28 HP is smaller, 2 fights with longer;  screening: One duel at the wall apparently broke off. The delay has nothing to do with it: realtime and lockstep have different decision schedules, and episodes diverge from the first team. RL-the collector reproduces the lockstep driver gate step by step, so that the rounds were learned in the lockstep schedule. Weights are not advancing, working model — BC gate v16. [Report](../reports/npc-body/2026-10-15-stage9-realtime/README.md).

**Schedule corrected by 15 October.** There are two reasons lockstep start 2 tics instead 1 slalat TTL team 1000 instead 100 ms. With `--start-substeps 1` and `--command-ttl-ms 100`, the collector repeats the realtime driver gate team to team (64/64 duel BC, 63/64 at 2 round, discrepancy - late team realtime). Reassessment on 448 duels with this schedule BC 444 wins round 1 — 442,  2 — 426 (round worse BC, p=0,0005). [Report](../reports/npc-body/2026-10-15-schedule-equivalence/README.md).

**Round Three and Video (15 October).** On 2048 fresh duels (seed 100000+) defeats in BC 40,  R2u 11, y R3u 3; both rounds are significantly stronger than BC (McNemar p < 0,0001), R3u is stronger than R2u (10 vs. Q 2, p = 0,039), HP 218 → 258 → 271.  realtime R3u 64/64, HP 275, tick in tick with lockstep. With each round, fewer strips, blocks and bounces. Fights are filmed in a game with a render re-record (`bodyreplay`, `scripts/body_replay_film.py`), the replay coincides with the recording of ticks in ticks.  lavapipe needed to protect the LUT from the sky NaN. Weights do not advance to the full procedure gate. [Report](../reports/npc-body/2026-10-15-round3-film/README.md).

**R3u  gate (16 October).** All gate v16 thresholds have been passed, and no phase is worse than BC:  p95 delays to 1,3 / 1,7 / 3,0 ms neural control 1,0 (0,993 bottom load 4 NPC), block through 66 ms in the 166, screening duels 20/20 s HP 251 vs 232, four duels against the wall 4/4. In 64 duels against the wall in realtime 63 victory against 61 against BC, HP 272 against 261. One duel at the wall broke off after R3u lost 210 HP. On the thresholds of gate it can be promoted, but the user postponed the promotion until the duels are debunked by the wall. [Report](../reports/npc-body/2026-10-16-r3u-gate/README.md).

**The duel at the wall (16 October).** R3u lost track of going sideways after missing a punch: the wall is streaked in 2% cases (42% in the open arena, BC in the wall 29%). Instead, it bounces back into the obstacle and attacks again from the same place.  self-imitation rounds were played only in the open arena, and in BC demonstrations the walls were played in the open arena. The next round is on a mixture of geometries (`--geometry near_wall` at the collector), with an assessment on both. [Report](../reports/npc-body/2026-10-16-wall-duel/README.md).

**Round on a Mixed Geometry (16 October).** R3m — from R2u, half duels against the wall, selection of the best in each half. The sliding back to the wall after the slam came back (21% against 2% at R3u), repeated interruptions less frequently (15% against 24%). On 2048 duels against the R3m wall, slightly stronger than R3u (+2,7 HP, 3 win-win 5)It is slightly weaker in the open arena (−5,5 HP, 6 against 3); the difference is not significant, both models are much stronger BC.  realtime 128 from 128 (R3u 127, BC 124), tick to tick with lockstep. According to the full gate R3m procedure, it passes all thresholds, screening duels with 20/20  HP 254. For one number in the load had to expand the tolerance of serialization to 3 ULP. [Report](../reports/npc-body/2026-10-16-mixed-geometry/README.md), [gate](../reports/npc-body/2026-10-16-gate-r3m-p30/README.md).

**Do it:** episode count: problem outcome, damage done and received, time; fines for getting stuck and going abroad. Collect K episodes of current policy with controlled action scatter (temperature), leave the best in the account, add to the BC dataset and retrain (self-imitation, filtered BC). Repeat a few rounds.

**Readiness:** improved BC score on fresh seed without losing success; exploit checks (endless waste, block spam, wall punch, out of the arena) passed; fights viewed on video test bench. This step tests the reward and pipeline to a more capricious PPO.

### 9.3 Recurrent PPO

**First run (16 October 2026 year), dev-ubuntu.** PPO  R3m: Criticism of -MLP on the basis of
 GRU, rewards score 9.2 on solutions, KL fine to 0,02  BC. Opponents are native
AI and a pool of own versions: the arena received `opponent_owned`, where both fighters are controlled by the network.
The role of the two networks in the duel is unequal: the opponent ticks earlier, and on the common tick his team is not equal
cancel primary. The role of the learning network is chosen by chance. Before everyone
update the recalculated log-probabilities coincide with the recorded (≤ 9·10⁻⁶). 40 iteratively 1024
duels - 73 minutes. Best seed qualifiers iteration of 30 (P30, `edcb77c3…`) on 2048 fresh
 2048/2048 and HP 294,5 duels in the open arena 2048/2048 and HP 281,4 on the wall (R3m: 2042 / 265,4,
2045 / 270,5). Against R3m and R3u — 2047 from 2048 both-part. After the 30 iteration, the game against the wall
 KL to BC increased to 0,8. Sideways after a blow in P30 disappeared: strokes are less often interrupted, after which the
he's getting closer to me. The gate P30 passes all thresholds without any
deviations: screening duels 20/20 s HP 280 (BC — 232).  realtime 128 from 128, HP 294 open
arena and 282 at the wall, ticking in tick with lockstep in 127 duels. 17 in October, the user made a P30
working model of the stage 9. [Report](../reports/npc-body/2026-10-16-ppo/README.md),
[gate](../reports/npc-body/2026-10-16-gate-r3m-p30/README.md).

**Merger with main (17 October 2026 year).** V main came Jolt: NPC they walk physically next to the hero
character (`npc_character_virtual`, enabled by default, as in the game). Arena repeats that physics,
therefore, the previous duel records are no longer reproduced: tick-to-tic matched 13 from 64 open and
8  64 on the wall. The strength of the models has not changed: on 2048 duels P30 — 2048/2048 and HP 294,7 in the open
 2048/2048 and HP 284,1 at the wall; R3m — 2035 and 2044; P30 vs. R3m — 2046 of 2048. Runner
considers the physics of Jolt in its stream (`JIVAT_PHYSICS_THREADS=0` by default), otherwise fork-reset
impossible. New runner the scoring is determined by the fact that the scoring is the same fork coincides with
restart. Lockstep makes the same decisions as realtime: none of 128 postponed duels P30
not gone without realtime, the outcome was the same in all.  runner 's pitch to realtime is longer than ~4,6 ms
(median 25,3 ms vs 20,7 ms, first second 29 ms). A window for the team until the next step
compressed 2–4 ms. and 100 team 2361 they were rejected as obsolete (was 1 from 2194). Tick to tick matched
25 from 64 open-minded duels and 15 from 64 wallside (was 64 and 63).  Jolt streams do not shorten the step. Po Po Po
 gate (`stage9-rt-eval-v5`) P30 on the new engine passes all thresholds, except load 4 NPC:
the proportion of neural control 0,918 at the threshold 0,95. Native-the episodes coincide with the old engine in 46 from the
95, so we have a new native base: the benchmark native-off
`~/gothic-ai/body/data/native-base-v1` (repeat coincided) and native episodes run v5. Next Next post
 gate procedure is compared to (`--baseline stage9-rt-eval-v5`). Next: runner step profile, remove
repeat the realtime and gate; threshold.
[Report](../reports/npc-body/2026-10-17-merged-engine-recheck/README.md).

** runner step after Jolt (18 October 2026 year).** Time profile CPU
([`body-runner-cpu-sample.c`](../scripts/body-runner-cpu-sample.c),
[`body_runner_step_profile.py`](../scripts/body_runner_step_profile.py)) he showed that he had too much time to walk —
 +1,7 ms are foot IK rays that every NPC in the world sends to the ground every step of the way,
+0,6 ms - pose (of which 0,4 ms - sight NPC), +1,0 ms - world (step physics, living bodies, objects). Jolt
it was assembled under SSE2, and the rays of the tree were traversed through software plugs. Edit: option CMake `JIVAT_JOLT_X86=x86-64-v3`
(AVX2, F16C, BMI1, LZCNT, without FMA). The runner (`body-api-remote.sh`) build includes it if the host is a
skillful; default remains `portable`. Jolt it is built with `CROSS_PLATFORM_DETERMINISTIC`, so
the result is the same 128 from 128 lockstep- The episodes matched the previous one runner bit-to-bit native-off coincident
native-base-v1, native- gate episodes coincided with v5 in 95  95.  Jolt code per step is 6,1 ms instead of 8,4 (
Bullet  7,7)was the step of 22,9 ms CPU instead of 25,3 (before the merger 21,7). On 64 + 64 postponed
 P30 duels p5 window after first second – 8,1 ms (was 4,8–5,1, before merger 9,4–10,0). Rejected
2  2188 teams (was 100 from 2361), tick to tick with lockstep — 62 from 64 open and 63 from 64 at the wall.
 gate (`stage9-rt-eval-v6`) P30 passes all thresholds, including 4 NPC load: share
neural control of 0,985 (on the v5 — 0,918). [Report](../reports/npc-body/2026-10-18-runner-step-jolt/README.md).

**Collection rate after impact physics (28 October 2026).**  1024 duels at 24 Ryzen workers held
166 s, three times slower than October.  runner step almost did not rise in price: 1,38 ms CPU on tick against 1,33.
Duels are 2–2,5 times longer: due to physical hits and balance, P30 misses 33–40 % of strokes
against 1,8 %. Python tick has doubled in price because the fights of the network against the network have lengthened the most.
Workers were idle because duels were given out evenly in advance. Editing:
- duels and samples from the streams of the duel itself;
- `Cloth::setEnabled` no longer counts all the canvases of the world every tick (0,16 ms per tick, and in the game too);
- frozen World does not update NPC return anchor outside the arena (0,14 ms).

In the same duels, the collection accelerated from 201,5 to 165,0 s the. Lockstep-before and After Magazines Coincided in 64 Episodes
 64, results are independent of the number of workmen. Runner no longer copies the database to the vault, and `--fork-reset`
working with empty storage. Tick to tick with realtime lockstep on `main` no longer match: realtime step in the first second
the fight grew to 29,5 ms from 33 and the first team is late for ticking. On 16 duels P30 same with and without the corrections.
Ticked in tick 0 pair, outcome - 15 from 16. [Report](../reports/npc-body/2026-10-28-collect-speed/README.md).

**Do it:** actor/critic, masked distribution, synchronous rollout collector and recurrent updater parallel runner from 9.1. Start with 9.2 scales or BC; KL- BC policy fines deter Gothic "behaviour". Opponents: first native AI, then a pool of own past versions (self-play) and mixed opponents, so that the network does not learn only from the weaknesses of native AI. The score is always against deferred opponents and on fresh ones seed.

**Schedule of decisions.** Lockstep-the collection makes decisions at the same time as realtime: it is verified (`scripts/body_schedule_equivalence.py`, cm. 9.2). Repeat the check whenever the collector changes, runtime or runner. Failures of realtime (team late to tick) before the merger with main were rare – 1 on 3,5 thousand solutions; after the merger, they became about 4 %, mainly in the first second of the fight, and from Jolt to x86-64-v3 they are again rare - 2 at 2,2 thousand (see above). They can be added when collecting. Final Weights Selection – realtime Driver Assessment gate; the score includes duels against the wall (`near_wall`).

**Rules of collection** (from the original)plan: one frozen checkpoint collects batch in lockstep, the update occurs after collection; new weights are included between episodes. Before the new on-policy batch, complete current episodes of the old version and reset control/hidden state; extra episodes are included in the previous batch. Do not mix the unfinished rollout of the old scale with the new one behavior policy. Start with short distance and defense tasks, then native duels. Increase rollout/complexity after a stable small experiment, without automatically running multiple games.

In rollout, save sampled action, its log-probability, value, mask, behavior-policy version, initial hidden state fragment rewards and terminal semantics. **Factually native fallback action is not substituted sampled action in PPO ratio.** Rejection/delay either modeled as part of the original action environment, or affected fragment is excluded from actor update by an explicitly defined rule.

GAE cross-over resets. Death /terminal success not bootstrap;  time-limit truncation value is taken from the final observation to reset. Change of ownership, crash and loss of communication not to be passed off as a normal terminal defeat; for the first version rollout fragments separately label and not to use in actor update. The `dt` variable is counted in rewards/discounting or collected on a fixed grid with a separate lock feature without mixing the two modes silently.

Rewards: Problem outcome, HP normalized damage, useful protection in a reliable event, timeout/stuck cost. Do not reward an attack attempt or every tick lived so that it is profitable to stand / run away indefinitely. Individual checks - block spam, infinite kite, wall attack, animation exploits, Violation of Target and Arena Boundary.

**Mechanical readiness:** no-update ratio about 1, masks are the same for sampling and recomputation, sequence/reset/value targets undergoes meaningful tests;  rollout → update → New episode ends without state leak. All numerical/model tests are on the server.

**Quality readiness:** comparison of native, BC GRU, PPO GRU and MLP on a shared evaluation server configuration; the final release set is checked in realtime headless mode with fixed delay profile.  debug is enough 5–10 paired seeds for the script; screening checkpoint — 20–30. For release, start with 100 paired seeds for each main scenario and show 95% intervals; if not accurate, extend to a pre-selected target. Separately show lockstep throughput and realtime quality, do not mix them.

** release gate for BC or PPO:** lower limit of task success difference with native above −10 percentage points on the main tasks;  stability/latency/coverage/OOD criteria and tests passed exploits. This gate is applicable to PPO.

**Additional gate promotion PPO checkpoint:** at least one pre-selected core metric is improved relative to BC without compromising the rest over budget; the effect and intervals are shown in the report. If PPO does not improve BC, maintain better BC, and disassemble the environment/rewards, completing PPO job does not prove readiness PPO policy.

For a meaningful architectural/algorithmic comparison, three training seeds budgeted. Each on-policy model builds its own model rollouts; scripts are recorded and interaction budgetnot common PPO dataset. Style and readability of behavior are evaluated separately from win rate.

### 9.4 New actions and situations

Now the network turns on when the sword is in hand and the battle is underway. The "getting weapons in advance" tactic is not available until there are no such actions and episodes beginning before the fight.

**Do in turn, each item with tests and gate as in the stage 8:**

1. Get, remove and change weapons; the episode begins with the opponent's approach.
2. Bow and crossbow: shot and change to near weapons when approaching. Teacher is: native AI archers and ArcherAi project.
3. Memory Tasks in melee: the target is out of sight and back, two opponents, a fight against a wall or a cliff, a wolf with a different rhythm of attacks.
4. Potions and objects in battle. If native AI doesn't, there's no teacher: just a reward (9.2–9.3). Separately, decide the balance: who drinks, how many potions, character limitations.

Obstacles and lasagne remain in the stage 11.

### 9.5 Comparison of architectures

MLP, GRU  Mamba (state-space) with the same budget and three training seed on 9.4 tasks, where memory is needed. On 8 tasks, all three give 20/20, so the comparison doesn’t distinguish between the two. The winner is determined by the quality, step delay and stability of learning.

### Strength and character

 NPC is not always good for playing. The power of the policy is regulated: temperature, KL to BC, character traits (coward, berserk) as part of the task, difficulty levels. Style and readability of behavior are evaluated separately from the percentage of victories, according to the video.

##  10 Stage Integration into the world

### First version: P30 fights a hero in a live game (October 17 plan 2026)

**Before the pilot.** When the hero attacked the free NPC or NPC on the hero, the battle was fought by the scripts of the game
(`ZS_ATTACK`). Threats from the hero bridge does not delay, the server planner considers them a matter of scripts
(`brain/stimuli.py`, `npcobserver.cpp`). API  v41 bodies in the bridge used only arena and tests.

**Pilot.** NPC, the server is already fighting with the hero with a sword in one hand, and takes the bodies under lease,
and the next primitive chooses each time P30. Animation, Damage and Physics Are Still the Engine. If something
it goes wrong, the body returns to the scripts at a safe border, and the fight continues as before.

- **Where is the network counted.** The current `gothic-body serve-net` service is on dev-ubuntu near
  with other models, 47835 port, 0–1 cores (from 27 October, user decision: all models
  single-machine; with 18 in October, he had been working on Ryzen). The pilot only gets the address
   `--body-url` or `GOTHIC_BODY_URL`. Map of machines and measurements in [compute.md](compute.md).
  Budget "Observation → Action" - 20 ms p95. The server to Mac only forwards observations and decisions.
- **Who.** People with one-handed weapons who fight a hero or his companion
  (he goes with the hero, stands on his orders or is marked with `party`): this is the closest thing to what he is on
  studied P30. Two-handed weapons, bows, magicians, monsters and the companions of the hero themselves - the native AI. First, one
  NPC at once, then to four.
- **Flag.** `--neural-body` in `serve`, enabled by default; `--no-neural-body` return
  script. The address of the service is `--body-url tcp://host:47835` or `GOTHIC_BODY_URL`; empty-addressed
  pilot is not made.

**Steps.**

1. **Politics service Ryzen.** Network version of `gothic_body serve` on top of the same
   `PolicyRuntime`:  lease episode, observation line → decision, journal. Unit and deploy like that
   `decider-service`. Ready when a replay of the recorded realtime- Episode gate and it's doing the same thing over the network
    runtime is in process and Mac is in service → Mac is in 5 ms p95. U Ryzen
   one network gives 3,5–4,7 ms p95, so the target is on edge. Before the acceptance of the stage - run through
   10 minutes on Ryzen (near lockstep-collection) and dev-ubuntu (near assembly CI). If Ryzen does not hold
   p99 ≤ 20 ms, service moves to dev-ubuntu.
   **Run made 18 October 2026 year**
   ([report](../reports/npc-body/2026-10-18-p30-service-load/README.md)): four-stream Mac.
   Ryzen  24 Workshops – p99 17,3 ms, no response older than 100 ms. The service is working
    Ryzen, `body_url` launcher points there. Single fight - p95 3,8–5,4 ms; four-four NPC immediately —
   9–10 ms., they're waiting for each other at the inference castle.
2. **Body pilot on server – made by 17 October 2026 **
   ([bodypilot.py](../server/src/gothic_ai/bodypilot.py)). One man with a one-handed sword against
   hero, out of conversation and attached, not companion: `body_watch`, fresh periodic observation,
    `body_acquire` attempt realtime. The hero’s goal is confirmed by the existing `story_eval`
   (`NPC_GETTARGET`  `NPC_ISPLAYER`), watch remain `[npc]`.
   Roster  `fight`/`ZS_ATTACK` also launches surveillance: single attacker NPC
   no need for heroic events or witnesses.  roster repeats do not restart the attempt.
    lease `control_allowed` is not required; the safe border checks the engine. Pilot transmits
   `await_boundary_ms=1500`, limiting the application to the remaining portion of the capture window in 5 seconds,
   and waiting for a ownership event. Expired applications are repeated no more than 150 ms; request
   not yet lease. After confirmed capture, establishes a TCP connection
   and it does `reset`, and then all of its periodic strings, without repackaging, go to the TCP service.
   Solutions are transferred to `body_action` with TTL 100 ms. Separate task sends out
   heartbeat every 250 ms from the time of sending; lease timeout — 2000 ms. Policy responses and
   `body_events` they do not delay the extension. Roster  `activity: "body"` marks NPC as busy
   for other users of the server while the pilot holds it lease.
   Capture in the middle of native `ZS_ATTACK` is allowed at a safe border: only labeled
   the operation of the combat cycle itself (`Attack`, `Wait`, `GoToNpc`, `TurnToNpc`) and the transition to the same
   goal. When they're captured, they're cleaned; lines, storyline, someone else's goal and physical
   blockages give separate reasons for refusal. Empty arena queue retains former capture path.
   TCP-connection and `reset` are prepared immediately after acquire, under operation heartbeat.
   ** 18 Update October:** delayed application is executed at the first secure border
    NPC tick, without changing the frequency of the survey; there's a native battle going on.
   Window expiration, change of target, fall, talk, release, disconnect, pause and load
   cancel the application with a reason. ID the application links the receipt and ownership event to the actual event
   seq capture;  ID cancellation closes race with lease issue and loss of response.
   The summary contains the number of orders/takes and p50/max of time from sending to confirmation lease.
   Refusal `stale_observation`, `expired`, `expired_wall`, `command_busy`, `target_invalid`,
   `masked`  `locked` misses the line: the living state changed after observation.
   Ten such waivers in a row, including a mixed series, end the fight; accepted action
   resets the series, the line without action saves it.  lease/identity errors, protocol,
   infrastructure and weapons change end the battle immediately. The summary keeps the failure counter
   for each reason, the total series of `transient_rejections_consecutive` and p50/p95 stages
   "receiving the package → request policy → answer → sending action,"without time ACK bridge.
   **The game's hangovers (18 October):** from the pack under lease all lines, except the last, go with `memory_only: true`; the latest is older than 100 gaming MS - too. Numbers and order maintained; `serve-net` by default, old strings are allowed for memory only, regular runtime is not (`--no-allow-stale-memory-only` returns validation).
   `observation_too_old` it is part of a series of temporary failures up to ten;  `process.hidden_reset` is followed before the next line `reset`. Summary stores memory-only lines, age-only failures, memory resets and maximum row number/package lag.
   Pilot requests `include_capabilities` on `reset`, new service announces `memory_only_step`; the old `step` format remains the same, and the pilot suppresses the actions of the accumulated lines himself.
    `step` response expected 100 ms; after a timeout, the line is passed without action.
   The fight ends after five consecutive timeouts or a second without response when expected `step`,
   even if new observations do not come. Timely response, including a line without action,
   timeout. Late response with old ID confirms link, but does not give
   action, is not responsible for a new request and does not reset the series. The summary keeps the number of timeouts,
    p95 waiting before timeout and duration of no response. Previous service metric
   includes expectations of requests that have ended in timeout; her threshold hasn't changed.
   Invisibility of the target under lease does not end the fight itself: the engine gets time to turn
   goal-wise. `present/current_valid=false` the fight is completed only after 1000 ms in a row in time
   observation; valid line resets the countdown. Hidden HP is not considered a fall.
   Non-zero ID target change, fall and weapon change remain immediate causes of end.
   Only the event of the lease `native_restored` with `release_reason=target_visibility_lost`
   is displayed in `target_lost`.  acquire still needs a visible valid target.
   Summary and log save the last and maximum intervals of invisibility in the game MS
    wall Seconds, Cause of release and Recent 10 Decisions with seq, Time, Action
   and the result of sending. The game interval for native release is fixed `t_game_ms`
   events; wall-the interval is considered from the processing of the first invisible string to the receipt of the event.
   When completing, changing the target or owner, talking, downloading, breaking, fallback, error,
   exhaustion of timeout budget or five minutes of combat: `body_release`, `end_episode`, cleanup watch. In the lairs —
   reason for Ending, Decisions, fallback and Delays p50/p95. Tests with fake bridge and TCP service
   check capture, commands, string filtering, NPC restrictions and script returns.
3. ** e2e `neural` script on Ryzen – made by 18 October 2026 .**
   In the new game, a separate `DIR_NPC_NEURAL_BANDIT` is created according to the template `BDT_1002_BANDIT_L`
   single-handed. After training, he attacks a hero with a 300 HP through a slew of slews `B_ATTACK`;
   the complete pilot report is available through `last_summary`.
   Specific tests: lease of this NPC, ≥10 solutions, fallback 0, `npc_down`/`hero_down`
   ≤90 s, confirmed by release for ≤2 s after the fall, p95 service ≤20 ms, free pilot
   and a withdrawn subscription. Without `GOTHIC_BODY_URL`, the launch ends before the game code 2.
   **Measurement of the first step (18 October).**  Ryzen made 30 fresh connections to active
    `GOTHIC_BODY_URL`: In each `reset` and the first 10 steps of a recorded episode.
   Used `NetworkClient` and `replay_requests` from `scripts/body_policy_net_check.py`;
   measured under a common lock, 2–9 streams, without changing the service.

   | Group | Number | p50, ms | p95, ms | max, ms |
   |---|---|---|---|---|
   | First step of the connection | 30 | 1,216 | 1,812 | 20,416 |
   | Other steps | 270 | 1,087 | 1,347 | 4,518 |
   | Reset | 30 | 1,033 | 1,396 | 5,054 |
   | Connection | 30 | 0,642 | 0,775 | 3,633 |

    300 answers `ok`, ID matched; 240 `locked`, 60 `decision`, fallback 0.
   Longer 100 ms – 0/300, longer 20 ms – one request: the first step of the first connection.
   Systematic slow first step of new connection not replicated;
   warming and temporary service were not added, live unit was not restarted.

   After the approval of the restoration of visibility, three green e2e team-up
   `SCENARIO=neural RYZEN_LOCK_WAIT=3600 scripts/ryzen.sh e2e`
   with the address of the existing service from the external variable `GOTHIC_BODY_URL`:

   | Run | Decisions / fallback | p95 service, ms | Outcome | Fight, with | Release after the fall, with |
   |---|---|---|---|---|---|
   | 1 | 17 / 0 | 11,120 | `hero_down` | 13,331 | 1,187 |
   | 2 | 20 / 0 | 3,584 | `hero_down` | 18,125 | 0,430 |
   | 3 | 71 / 0 | 3,209 | `hero_down` | 27,069 | 0,842 |

   All three completed with exit 0: 7/7 checks, total 21/21. Each one is captured
   one-handed thug, release confirmed, pilot free, subscription withdrawn.
   timeouts of politics 0. The first two missed one temporary `locked` failure, then
   accepted team reset series; there is no third failure to act. Applications/seizures:
   1/1, 1/1, 2/1; in the third, the first application is cancelled with `target_invalid`, the next one received the following application lease.
   Waiting for capture p50/max: 600,49/600,49; 613,25/613,25; 568,14/568,14 ms.
    e2e — 24, 28 and 38. There was no goal in these invisibility and loss runs;
   recovery from invisible strings and native release tested by modular tests.

   Breakdown of delays, p50/p95 in MS:

   | Stage | Run 1 | Run 2 | Run 3 |
   |---|---|---|---|
   | Reception | 0,067 / 6,018 | 0,081 / 6,064 | 0,067 / 5,898 |
   | Service | 2,872 / 11,120 | 2,697 / 3,584 | 2,583 / 3,209 |
   | Reception | 2,985 / 11,699 | 2,804 / 8,972 | 2,694 / 8,623 |
   | Answer → sending the action | 0,015 / 0,053 | 0,017 / 0,032 | 0,014 / 0,035 |
   | Reception → sending action | 3,146 / 11,571 | 3,069 / 3,983 | 2,748 / 8,319 |

   Waiting for capture is measured by server hours before confirmation lease.

   Tests of the modified pilot: `uv run pytest -q tests/test_bodypilot.py` — 109 passed, 13,79 s
   Checked recovery after several invisible strings, 999/1000 threshold gaming MS,
   reference, constant causes of fall/target/weapon change, scoped native release and
   separate last/maximum invisibility intervals with 10 immutable solutions.
   Checked one and three late answers without end of battle, five in a row with completion, second
   without response without new observations and protection from old ID. Verifications of seven temporary refusals,
   mixed series with received commands and immediate output in case of lease/identity errors saved.
   Ruff passed. The engine didn't change; the previous build of the game and runner passed for 29 s;
   resolver — 15  2828 inspections, including
   execution at the border, expiry and cancellation of the application.  P30 Arena before/after, seed 100000, 64 episode,
   temperature 0:  64/64 total, 1094/1094 action and tick decisions, all 512 arrays matched
   with 12515 periodically. In both runs of 64 wins, fallback 0, timeout 0.
   Previous Modular Tests of the Pilot and Body Adapter: 142 passed, 11,04; post-adjustment
   cleaning Remote Actor – 2 Targeted passed, 0,29. Ruff passed.
4. **Release- P30 report and Mac check – done by 18 October 2026 **
   ([report](../reports/npc-body/2026-10-18-p30-release/README.md)). Gate v6 pass through,
   load 4 NPC — 0,985;  Ryzen service under load - p99 17,3 ms. The user played two games
   live-fight. The first showed that the pilot did not take a fight with the companion (corrected to the #186),
   the second is that the game has been broken (corrected in the #231). Review: the fight is lively and interesting.
5. **Multiple NPC and transitions (October 18 2026 plan of the year).** Four NPC bottom P30 immediately,
   the transitions "talk → threat → battle → return" and half-hour run of the full world on the road to the world Ryzen.

   **Initial constraints.**
   - Before the 2 step, the pilot was leading one `self.npc` and did not start a new fight until the bridge had any of them lease.
   - Before v45, the bridge changed `body_watch` only without body owners and reset observations.
     Subscription to four NPC; copies of a single script symbol are rejected.
     With v45, it can be changed at the same frequency, keeping all NPC under lease or with a request
     capture without resetting their observations and control.
   - P30 one-on-one duel. Three on one and allies next to him new: gate v6
     four-meter NPC double-due.

   **Steps.**
   1. **Subscription grows under lease (engine, protocol).** `body_watch` adopts a new list if
      everything NPC bottom lease or with a claim for capture remain in it. Their epochs, `observation_seq` and
      lease they don't change, new ones NPC receive a stream from the nearest tick. You can only remove free ones
      NPC; the frequency change of owners is rejected.  v45 (19 October) Protocol: A Normal Bridge
      saves identity, lease and requests when changing list; without owners, there is a complete reset.
      Testing: A bridge or common controller test shows:
      lease A lives watch [A, B] A continues to receive lines and actions B grabbing;
       `neural` script is green on Ryzen.
   2. **Pilot conducts multiple battles (server) - done, 19 October 2026 .** `BodyPilot` — dispatcher. Every fight —
      individual object: its lease, its TCP connection to the service (separate episode and memory GRU),
      heartbeat, timeouts. General – Subscription, roster and selection of candidates. Limit —
      `--neural-body-max`, default 4. The end of one fight doesn't affect the rest; loading,
      shutdown and shutdown of the pilot completes all. Ready when `test_bodypilot.py` with fake
      bridge and service passes: three fights at once, independent end, growth of subscription, refusal to fifth;
      old-fashioned green tests.

      Realization: the battle has separate heartbeat, watchdog, capture window, queue of observations, series
      timeouts. The observation packets are distributed by NPC; the overflow only completes
      fight. The Manager stores the general subscription and selection of candidates; `handles(npc)` consider
      surveillance and capture. `last_summary` retain final report, `summaries` —
      last 32. Multiple fights require `hello` with protocol ≥45; old or unknown
      new candidate gets `watch_busy` without changing subscription; the refusal is reflected only in the log and counter, not in the reports of battles. Refusal `body_watch`
      the engine with the ≥45 protocol remains `watch_refused`. In both cases, the existing lease
      and the connections are retained, repeat is allowed after `REACQUIRE_INTERVAL`.

      ** 19 Upgrade October 2026 .** Replacement of NPC in full
      subscription: generation `GameLink.body_watch` removes free cast cache,
      keeping actors with lease and pending capture bids. Subscription changes are allowed,
      if everything NPC with pending applications remain on the list. Failed subscription compression
      delayed and repeated separately without blocking re-capture after a change in target.
      Fixed the wait for the first action in the fake TCP booth.
       Ryzen: `uv run pytest tests/test_bodypilot.py -q` – three consecutive checks
      205 passed (24,10 / 23,44 / 23,44 s)without increasing timeouts.  fake TCP service
       loopback numerical address and explicit synchronization `reset`;  heartbeat overlap and survey
      events are checked by a controlled order of answers, without delays at the deadline RPC.
      Transport and observation tests — 133 passed; Ruff the modified Python files have passed.
       `SCENARIO=neural scripts/ryzen.sh e2e` — 7/7 done: 54 solution, 0 fallback,
      `hero_down`, p95  2,09 ms, return to native AI confirmed for 0,88.
      Single run engine — v43; polybytes checked by fake bridge with `hello` v45.

      **After the 19 review of October 2026 .** Branch merged with `main` conventional merge:
      the engine and server use the protocol 45; fake-bridge `PROTOCOL_VERSION`,
      some checks of the old engine keep the protocol 43. Reconstituted initial test
      heartbeat with 200 ms and `body_events` 240 ms response delays and interval limit
      0,400 s; checking the overlap of requests left separately. Control substitution
      the test is based on the response: 9 heartbeat, maximum
      interval 0,452 s  `watch_busy` failures now go only to the log and counter;
       40 Failure Test Retains a Summary of the Real Fight. Three consecutive runs
      `scripts/ryzen.sh pytest tests/test_bodypilot.py -q` — by 210 passed
      (25,95 / 25,89 / 25,90 s); Ruff all eight modified Python files have passed.
      `SCENARIO=neural scripts/ryzen.sh e2e`  v45 — 7/7 done on first attempt:
      120 solutions, 0 fallback, `hero_down`, p95 3,47 ms, return to native AI
      confirmed for 0,87 s; after the fight there is no lease, active combat and subscription.

      **Timeout of the Ownership Survey, 19 October 2026 .** Single timeout `body_events`
      no longer completes the fight: the survey is repeated at a normal interval, lease is extended
      independently. Limit without a successful response: 2 with monotonous time, including pause
      playtime; in the summary and log, the number of timeouts and the maximum pause are retained.

      **Unconfirmed release, 19 October 2026 .** After `finish_deadline` fight
      closes the TCP episode, but the controller keeps the owner in a shared subscription prior to the event
      `native_restored` status `native`. The new fight expands the same list;
       NPC is one of four unissued slots. Through lease timeout + 3 s
      without confirmation, the record is removed with a log and a counter `release_orphan_timeout`.
      `end_trigger` it preserves the cause of the fight `release_late_seconds` - late return.
      The later confirmation also retains the clearance for a new fight after NPC has left the radius.

      The delay was found: the stop itself waited for `safeBoundary` and `interruptible`
      transition `T_1HRUN_2_1HRUNL`. In live combat P30 last accepted `approach`,
      the hero's escape to 65 m and release gave 424 gaming MS (0,432 with prior to receiving the event):
      segmented, FAI/animation/AI/output waits — 0, `interruptible=false`.
      Exceeding 2 from short soak in a single playback did not happen again.
       release now interrupts unsealed motion no later than the next tick.
      In a live run after editing, the first observation of the native owner came through
      22 playfulms; pilot's report confirmed release, subscription removed.
      In the engine test, the approach to editing was 462 ms, after which — 0; turn-off strafe —
      too 0, own FAI wait strafe 760 ms off. Protected rebound, kick and block
      preserved: 561→561, 1121→1122 and 601→627 game MS. Assemblies with `-Werror` on Mac
      and Ryzen passed; `gothic-body-watch-test` —  9 cases / 118 checks.
      `test_bodypilot.py`  `test_neural_transitions.py` on Ryzen — 264 passed over 30,30 s
      `SCENARIO=neural-group scripts/ryzen.sh e2e` — first-time 30/30 done,
      four episodes of three NPC, 0 fallback, maximum release after 0,831 drop.
      `SCENARIO=neural-talk scripts/ryzen.sh e2e` — first-time 19/19 done:
      release after two 0,655 / 0,203 run with, lease and subscriptions withdrawn.

      **After the revue F1–F4.** Two ways of recapturing are corrected: late release
      after the change of purpose and timeout of the orphan after the loss of the goal / care NPC. Dispatch again
      checks live target before capture; before or after the timeout, the old
      fight-off `routine`. Prohibition after policy error and goal fall
      save, unconfirmed release remains unconfirmed in summary.
       Ryzen — 277 passed per 32,31 s, including 13 new regression cases:
      late event/status, leaving before/after timeout and keeping closed combat bans.
       `neural-talk` replay after editing - 19/19 done on first attempt over 68 s
   3. **E2E `neural-group` — finished, 19 October 2026 of the year.** Three bandits with one-handed weapons simultaneously attack the hero and the hero
      companion. Checks:
      - all three of them under P30 simultaneously;
      - each of them has at least a 10 solution, fallback 0;
      - release confirmed by all at ≤2 after the end of their fight, pilot free, subscription withdrawn;
      - p95 service ≤ 20 ms.

      `companions.neural_group_scenario` creates `DIR_NPC_NEURAL_BANDIT_1..3` through `own_npc`
       `BDT_1002_BANDIT_L`: different characters, regular swords. The Sword Companion was created through
      `story_npc` and `party`. Each NPC is prepared in turn and frees up waypoint for the next one.
      HP hero/Companion/Every Bandit — 1200 / 900 / 1800; one trigger causes
      `NPC_CHANGEATTRIBUTE` first for maxHP (1 slot), then for HP (0 slot) and removed before combat.
      Preparation is checked against real `snapshot.hp/hp_max`, again - before the attack.
      When setting up one check through expressions was not enough: it converged with the real
      maxHP hero 40 and NPC 160after the first blow HP limited to this maximum.
       600 HP reserve of the hero was small for ten solutions with a quick outcome, 1800 - excessive
      stand-limit; the final series below is executed with 1200 HP and waiting to 192 s

      One trigger launch three `B_ATTACK` one tick: two per hero, one per companion;
      the subsequent selection of scripts allows for any of these purposes. Simultaneousity is checked
      three confirmed lease, one-handed weapons - according to observations under each lease.
      The script collects all episodes before the release of `handles(npc)`, summarizes the decisions and fallback
      bandit; release, natural end and p95 checks for each episode separately,
      binding session/world/entity/control generation. The reports contain capture failures
      and actions for reasons, outcome, duration, p50/p95 service.

      **Three consecutive runs on Ryzen:** `SCENARIO=neural-group scripts/ryzen.sh e2e`,
       45, `LLM=fake`, `GOTHIC_BODY_URL` protocol from external settings. Bandits in the table —
      suffix `_1..3`; duration is considered from lease, release - from the observed drop
      before the final summary, including termination of the connection and withdrawal of the subscription.

      | Run | Bandit | Decisions / fallback | Outcome | Fight, with | p50 / p95 service, ms | Release after the fall, with |
      |---|---|---|---|---|---|---|
      | 1 | 1 | 19 / 0 | `hero_down` | 21,646 | 3,688 / 5,182 | 1,199 |
      | 1 | 2 | 89 / 0 | `hero_down` | 22,800 | 2,747 / 4,468 | 0,192 |
      | 1 | 3 | 36 / 0 | `hero_down` | 22,064 | 1,828 / 2,484 | 0,594 |
      | 2 | 1 | 488 / 0 | `hero_down` | 135,794 | 3,622 / 6,591 | 0,894 |
      | 2 | 2 | 484 / 0 | `hero_down` | 136,292 | 3,571 / 6,855 | 0,894 |
      | 2 | 3 | 182 / 0 | `target_down` | 101,902 | 2,280 / 4,614 | 0,895 |
      | 3 | 1 | 304 / 0 | `hero_down` | 105,818 | 3,690 / 4,916 | 0,976 |
      | 3 | 2 | 386 / 0 | `hero_down` | 106,329 | 2,873 / 4,629 | 0,369 |
      | 3 | 3 | 346 / 0 | `hero_down` | 105,159 | 1,901 / 2,795 | 0,875 |

      All three ended with exit 0, and 23/23 `done` (69/69);  2334 solution, minimum
      19 on NPC, fallback 0. In each run three are active simultaneously lease; post-fight
      active Fights, lease and Observed 0 Actors, Subscription Confirmed.
      Maximum p95 — 6,855 ms, release — 1,199 s Refusal to capture: the bandit 3 two
      `native_queue_busy`, in the second run, another cancellation `target_changed`. Failure to act:
      in the first run of the bandits 1/2 one by one `stale_observation`; second-hand 1
      two-way `masked` two `stale_observation`The bandit 2 two-way `stale_observation`The bandit 3
      seven `stale_observation`; in the third, the bandit 2 one `masked`. timeouts of politics 0.
      Identifiers of runs: `20261018T224215Z-88823`, `20261018T224322Z-91647`,
      `20261018T224621Z-96237`. `test_bodypilot.py` — 210 passed (32,58)c Ruff of three
      the modified Python files have passed. Without a service address, CLI and `e2e.sh` return the code 2
      play-off. Engine, pilot, service and weights did not change; full pytest and regression did not start.

      **After the 19 review of October 2026 .** The branch is combined with `origin/main` (`fe7f80cc`)
      common merge Committ without Conflict: Save `CrimeReact`, `CrimeMemoryRuntime`,
       `crime_react` script, engine support and baseline crime tests. Engine,
      the body service and the pilot are the same `main`. `_news_levels` use again `memory_value`,
      settled-out. Added three straight tests for Hilda:
      `forgiven`, `silenced`, `absolved` they remove the charge, preserve knowledge and do not hide it
      stealing. On Mac, target five files: 344 passed, 2 fake timeout service
      only in the unaltered `test_bodypilot.py`; repeat the module through `gq`  Ryzen —
      210 passed  27,14 s Ruff four Python files passed; CLI take both scenarios.
       `neural-group` control after merge (`20261018T225745Z-55618`) Ryzen:
      exit 0, 23/23 `done`,  36 / 102 / 44, fallback 0, all `hero_down`.
      Maximum p95 — 7,279 ms, release — 1,209 s; three-way leaseafter the fight
      active Fights, lease and Observed Actors 0. Complete regression has not started.
   4. **E2E `neural-talk` and `neural-load`, transitions** (`LLM=fake`). After each end of the battle
       2 s lease, no `body` activity and no subscription; NPC parental AI.
      - **Conversation → attack.** A conversation with a bandit ends with his attack, the fight leads P30.
      - **The hero's escape.** The hero runs away, the goal is lost, the body returns to the native AI.
        While the hero is far away, NPC is in routine. When the hero returns, the bandit attacks again
        or responds in conversation; the next fight gets a new lease, connection and `reset`.
        After ≥20 decisions or 20 with the hero running away again; `fight_end_clean` check-in
        `target_lost`/`npc_unavailable`, release ≤2 c and purification through 2 c.
      - **Knockout hero.** A separate non-bandit with a one-handed sword attacks after saying with
        `AR_NONE`, P30 fighting to `hero_down` without death. Then NPC under native AI
        he's back in order, the hero gets up. This period passes before the fight with the bandit.
      - **Download in the middle of a fight.** Three active lease it all ends with a cause `loading`
        leakless; after loading, the fight is under P30.

      **19 october 2026 .** Knockout delivered in front of the bandit to a separate swordsman
      `GIL_VLK`: `AR_NONE`, `ZS_UNCONSCIOUS=1`, `NPC_ISDEAD=0`, self-lift.
      The bandit's hostility doesn't change; the schedule is checked away from the hero,
       `native_reattack` or conversation with a new attack is expected when returning.
      Preparing the first conversation with the bandit uses `attach` and waits for confirmation
      `_attack_hero` before fleeing; return for close combat - on 250 cm, as in `neural`.

      After `hero_down`/`target_down`, `_claimed_fights` is restored
      if the roster schedule has been in place release. New roster Combat and Events
      attacks do not create a subscription until the next `down`/Out of schedule `ZS_ATTACK`;
      post-flight repetition saved. After clarifying F1, the fall of the target to lease does not complete the
       claim: The old 8 goal line doesn't apply to a healthy hero,
      which has already switched NPC.  3 with roster combat without intermediate
      the system is designed to produce exactly one acquire and reset. Falling in battle checks with
      `lease.target_entity_id`. Checking `body` in both
      the area is independent of locally cleaned fight/lease. Ryzen: 252 passed  28,39 s
      (244 pilot-test 8 check-up release), Ruff two-fold Python- Files are gone.

      `neural-load` passed Ryzen twice in a row 8/8 `done`three lease simultaneously,
      all `loading` solutions, 0/3/2, fallback 0, release maximum 0,251/0,252 s
      via 2 with /lease/`body`/subscription 0; after downloading, new lease, connection,
       `reset` and 5 confirmed solutions. After the release 1,110/0,613 control flight with.

      The test bench cleanses animals before talking and after knockout; swordsman
      hero is set aside for 111,82 m. Only battles against the hero are checked. P30 passive
      after 15 with no damage to the target, the script once beats NPC with a hero's punch,
      the last ten decisions are made. For a separate knockout waiting for `hero_down` to 30 s;
      repeated combat with a bandit is limited to 20 decisions or 20 with and ends with flight.

      With a new end, `neural-talk` has passed on Ryzen twice in a row (`20261019T020342Z-595`,
      `20261019T020516Z-1346`):  19/19 `done`, knockout/first fight/re-fight —
      12/5/20 and 48/5/20, fallback 0. After `return_to_second_fight`, the sample was taken
      3,686/3,720 s; HP hero doesn't go down 1. Then the hero runs away: `fight_end_clean`
      in both cases, `npc_unavailable`, release 0,015/0,192 s; via 2  lease,
      `body` and subscription 0. New lease, connection and `reset` confirmed, branch —
      `native_reattack`; A separate live knockout, the order of the swordsman and the rise of the hero passed.
      `stall_broken` — 0/0, sum 0 s; the last ten decisions of the re-fight —
      `wait_200`, this is a P30 quality diagnostic for long run.
      Without the CLI and e2e service address, both scenarios were previously given the 2 code before the game was played (4/4).

   5. **Half-hour run - finished, 19 October 2026 of the year.** `neural-soak` on Ryzen
      he passed all the thresholds in the ordinary world after merge `main` (`edc32749`).
       **0** failures, **71/73** capture, accepted **98,4%** commands,
      RSS game **26,5 MiB/loading**.
      [Acceptance report, thresholds, graphs, metrics and video](../reports/npc-body/2026-10-19-p30-group-soak/README.md).
      Causes of previous failures and corrections in the section of the report "What was found on the way".
   6. **Live battle at Cavalorne - open.** User plays;  `server.log` checks the lines
      `neural-body start/end`: crooked P30. Update "How it works now", the registry features and
      map.

   **User Solutions (18–19 October 2026).**
   - Four NPC immediately.
   - Three to one P30 leads as is, without separate training. We measure quality in the run;
     if not, then training in groups in a separate step.
   - In the `neural-talk` scenario, all four transitions: talk → attack, flight, knockout,
     mid-fight.
   - A run is a wave of bandits in the ordinary world, without an outsider's fee on the Ryzen.
   - **19 october 2026 :** RSS the game is compared by the increase in downloads over the last
     20 minutes with no P30 (182,8 MB/load), tolerance 10%; game threshold ≤5% removed.
     RSS the server ≤5% remains. Growth of engine memory during boots and spawning - a separate work.

    1 and 2 are parallel steps: the pilot allows multiple combats only on protocol ≥45
   in `hello`. With an old engine or before `hello`, a new candidate gets a `watch_busy` without a new one
   subscription changes; the engine failure ≥45 remains `watch_refused`. Ongoing fighting persists.
    3–5 steps await acceptance of both.


**Do it:** explicit feature flag, allowlist NPC/combat types and active actor limit. Strands and `set_intent` is given typed goal; new policy doesn't get free text and doesn't call LLM in every tick. Start with one NPC, then expand to four active in the hero zone.

Arbitrator supports transitions conversation → threat → fight → return, change of purpose, story takeover, death and load. When the flag is turned off, native returns to the source of the following primitives, hidden state is disabled. Checkpoint rollback — change of version between episodes, without mixing the scales and the old hidden state.

**Readiness of the first version:**

- Passed gates 2–8 and total release gate for selected checkpoint. For PPO, an additional stage has been passed 9;  BC release does not require PPO completion. The report clearly indicates the type of training.
- One integration scenario with fake semantic models goes through conversation/threat/fight/return transitions and downloads. Live LLM is only needed to verify its intentions, not to verify its intentions acceptance.
- 30  headless realtime full world scenario on the server with fixed load: no new softlocks, invariant violations, memory leakage and owner conflicts; observed latency/resource budgets.
- A short Mac check of a regular game confirms visual and network integration. Mac gateway from receiving the image to sending action: target p95 to 20 ms Tailscale; observation-to-arbitration  event-to-defense is tested with a real game tick. Long series of evaluations are performed on the server; the impact of frequent bridge on frame time client is in the budget phase 1.
- There is a release report with model/dataset/schema versions, coverage, held-out/OOD results latency, fallback shares and known limitations.
-  native return and previous checkpoint tested in same scenario; feature flag default is only included in the past evaluation area.

##  11 Navigation and several objectives

This step extends the finished melee layer, does not block the first version.

Add waypoint candidates and local geometry; goal `move/follow/protect/retreat`, several visible entities and target scorer with stored embeddings. Staff graph search remains in the engine. Policy selects local position/bypass/recovery after getting stuck; A long retreat gets a full-time performer instead of one jumpback.

First, individual skills and scenarios: open route, angle, narrow passage, moving NPC, loss/impossibility of goal. Then combine with the combat, checking that the navigation training does not destroy the already trained one duel skill. If the general GRU impairs skills, uses task heads or small-sized policy.

**Readiness:** on held-out route success worse native beyond the predetermined tolerance; stuck/collision rate the length/time of the path has separate metrics. In a dead end, NPC terminates the infinite command and reports upwards `goal_unreachable`. Changing the target and target IDs does not damage hidden state, the track keeps distance, OOD scenes covered by the report.

## Implementation structure and artifacts

New paths below – proposed locations, final names are selected before the code of the corresponding stage.

| The Domain | Place |
|---|---|
| Headless engine | New `gothic-body-runner` CMake target/entry point, general simulation driver, CPU resource/view/audio adapters |
| Headless env and collector | The new env/runner modules in `body-service/`, localhost/Unix socket IPC, common scenario/setup configs |
| Body observation/controller | New `Jivat/ai_bridge/bodyobservation.{h,cpp}`, `bodycontroller.{h,cpp}` |
| Common primitive resolver | Near `common/game/fightalgo` and `Npc::implAttack`; engine-assembly |
| Gateway/body loop | New `server/src/gothic_ai/body/`; transport through existing `GameLink`, coordination with `Bodies`/talk/planner |
| Remote inference/training | New package `body-service/`; `schema`, `dataset`, `model`, `bc`, `ppo`, `serve`, deploy scripts |
| Dataset/evaluation configs | New `evals/npc-body/` with README, manifests, seeds, scenario matrix and coverage reports |
| Simulation scenarios | Total setups in `evals/npc-body/`; headless scenario entries and reference `scripts/bench/body-*.bench` |
| Summary of phases | `reports/npc-body/` — Markdown/JSON squirrel logs |
| Runtime server-side | `~/gothic-ai/body/`,  `uv`, engine binary/build, paths to assets/save/setup, user units/jobs;  runner, inference and training teams |

Checkpoint bundle includes weights, feature/action schema, train normalizer, model config and dataset/code versions. Env manifest additionally fixes engine/asset hashes, phase order, simulation substep and delay profile. Gateway does not import PyTorch and does not load weights on Mac. Weights and shared training buffers should not be included in the game's working repository.

## Audit procedures and resource expenditure

During implementation after editing - pytest only modified module and **single** corresponding e2e/bench scenario, with variants inside it. Body/headless simulation and model testing – on `dev-ubuntu`; local tests use fake and small data. Before PR – complete pytest and regression of general e2e once: the layer affects the engine, protocol/game and conversation management. A regular Mac game is needed for short integration checks, not for training/evaluation series.

Check before the regular game `pgrep -fl Gothic2Notr`; before headless run on the server, check the presence of `gothic-body-runner` and runner job/lease. If the simulation is busy with another session, wait for it. One /runner game at a time, pytest and e2e sequentially. Large evaluation series are executed for the selected checkpoint, not after every file change.

 runner/training/inference to compare CPU/RAM/threads/disk and GPU budgets. A historic snapshot with roughly 2 GiB free VRAM does not guarantee availability now. Headless release renderer VRAMBut still competing for CPU/RAM; set measured limits and do not occupy all the cores of the server. ASR/TTS/Strands do not stop the containers for the passage gate; GPU training it does not run without a known budget. The model uses a separate venv and user units;  Docker configuration and system packages not to be changed.

## Shutdown

The work is stopped by restricting the user after one SafePeer preflight FAIL. Repeated attempts, private CPU/placement diagnostic, collection 72, child279, no new training, combat gate and fresh screening assigned. Pipeline279 not implemented or implemented. WIP `f17e5d625fea643ed463b9f2aab10b3498c2b4f6` stage-conserve4–8; the final documentation is included in the subsequent WIP. Selected weights 207, normalizer, strict masks/freshness/visibility100 and combat thresholds unchanged. Motor20/Queue21  known3/24/6 PASS is the proof of its existence scope; Gate11 visibility/handoff FAIL and the previous rejections are preserved. Protected service FAIL considered separately from the previous 10% budget and does not replace the combat assessment. [Final report](npc-body-stage8-stop-report.md). Renewal is possible only at the new user's direction.
