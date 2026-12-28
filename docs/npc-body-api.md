# Combat API and NPC body control arbiter

Stage 4 [plan GRU](npc-body-control-plan.md). Common CPU `BodyController` used headless runner common AI bridge. According to the user's decision 2026-11-03 P30 by default turned off until full retraining: the fight leads to a new game native `FightAlgo`. For the experiments, `--neural-body` includes a pilot; with v54, it defaults to `policy:"engine"`, and primitives select P30 in the engine. External provider remains a backup mode. Real NPC, physics, animation windows and damage calculations do them.

The stage has passed a full server run `stage4-v5`: [results and limits of verification](../reports/npc-body/2026-10-13-body-api/validation-notes.md), [37 scenario](../reports/npc-body/2026-10-13-body-api/body-api.md), [machine-report](../reports/npc-body/2026-10-13-body-api/body-api.json).

## Possession and boundaries of the first version

There is one for NPC  body lease. Without lease source — native AI. Acquire requires `body_control=true`, the observed script participant, a live visible current target, and a secure boundary. The first version of the war requires drawn 1H/2H sword. Bridge  acquire is prohibited from attached NPC during conversation and soft action.

This version controls melee primitives in relation to **existing native target**. `body_goal` increases the version of the goal; selecting another NPC and strategic objectives are not included in the API. Native change of target completes lease through secure transfer of control.

Under lease native routines/perceptions and conventional body queues do not choose the following primitives. `npc_act`, attach/action and conversational commands that change the body are deflected. The /native story changes go through delayed takeover: they disable the team, wait for the protected segment to complete, and apply after the return native. Current attack doesn't lose animation/wait gates due to queue clearing.

Reconfiguring `body_watch` in a conventional v45 bridge is permitted with a valid lease or pending `acquire_pending` application if the new list contains all such NPC and retains the current frequency. The limit remains 4 NPC, frequency 10 or 20 Hz; frequency change, exclusion of busy NPC or blank list with owners rejected. All the rest of us NPC persist lease, `session_epoch`, `world_epoch`, `entity_id`, `control_generation`, pending application and increasing `observation_seq`;  lease teams are still being accepted. New NPC receive lines from the nearest tick, remote free NPC they don't get it anymore. Without lease and applications, the same behavior is maintained: the reconfiguration completely resets the observation and management, an empty list turns off the subscription. Headless runner maintains the old reconfiguration rule.

World load/reset completes the episode, clears the control and changes IDs. Reconnect first completes the old possession at the safe border and only then changes observation epoch.

## Common wire API

Headless uses the JSONL field `cmd`; bridge — the same value in `type` and its transport request ID. Both adapters call one parser. Runner retains the exact general encoder in `body_reply`And he adds his own around status envelope.

| Operation | Purpose |
|---|---|
| `body_acquire` | Get lease: actor, provider, current goal, `body_control`, mode, timeout;  v54 optional `policy:"engine"` |
| `body_goal` | Increase `goal_version` for current native melee target |
| `body_action` | Transmit the selected primitive with the full context of observation |
| `body_heartbeat` | Update wall watchdog without changing the action |
| `body_release` | Request native returns at a secure border |
| `body_disconnect` | Loss of a specific lease/provider; required identity |
| `body_control_status` | Read owner, pending execution, masks and the Admissibility of the Solution |
| `body_events` | Take a limited series of events with a clear loss counter |

Lease identity: `session_epoch`, `world_epoch`, `entity_id`, `control_generation`, `provider`. The team carries `goal_version`, `target_entity_id`, `observation_seq`, `issued_game_ms`, `command_id`, `action_id` and `ttl_ms`. Runtime entity ID signifier copy NPCnot script symbol.

`command_id` it is positive and growing inside lease. The latest 64 receipts is cached: exact repeat returns the previous answer from `duplicate=true`, modified repeat is rejected, too old ID is not executed. Pending command slot single; during execution, the new action is rejected and `continue` retains the same action execution ID.

Snapshot this should be the last NPC, with the exact game timestamp;  realtime of a conventional bridge – the last one sent to the provider, the lines it has not yet been sent do not become obsolete. After acquire and goal change, a new one is needed sample; the previous supervision cannot be assigned to the new management. TTL 1–1000 ms is checked at acceptance and again before the actual start.  realtime takes into account game age and wall age  engine snapshot.  lockstep TTL is defined as game time,  wall loss of provider separates the emergency episode.

 lease mode is tied to runner mode; in a normal game, only allowed realtime. Timeout provider — 100–5000 wall ms, measured locally `steady_clock`.  Mac and server clocks are not compared.

The body control time is taken from a single `BodyClock` source over the top `steady_clock`; tests replace it with a controlled clock.

### Politics in the engine (v54)

`body_acquire` with optional `policy:"engine"` gets the usual lease, and the choice is
the operation is performed by P30 in the engine. Without it, the fields are external `body_action` work
beforehand. The server owner still supports the `body_heartbeat`; watchdog lease
change. In the absence of a loaded `.bodynet` acquire deviates from
`body_net_unavailable`. The engine loads the network once at start from
`JIVAT_BODY_NET`, by default, from
`~/.local/share/gothic-ai/body/nets/p30.bodynet`; `hello.body_net` report
`loaded`, `checkpoint_sha256` and `error`. The download error does not stop the game.

One `BodyNet` common to all NPC, `BodyPolicyRuntime` and GRU memory lease.
 `common/game/bodyenginepolicy.*` Adapter Gets New periodic JSON Strings
`body_observations` post-capture. Identity, sequence and gates of old;
memory-only  `observation_too_old` repeat and reset after `hidden_reset`
correspondently `BodyFight._row`. Tenth consecutive temporary waiver
finish; the rest of the policy failures end it immediately.
The solution is the same validator and `FightAlgo::resolve` as the external one
`body_action`,  `ttl_ms:100` from line time. The usual observations continue to go on.

If NPC fails, it returns to its native AI at a safe border: an event ownership
has a `reason:"native_restored"` and `release_reason:"policy_fallback:<reason>"`.
Once per second, the wall-time engine sends a separate message `body_policy`
 identity lease, `decisions` (solutions applied), `fallbacks` for reasons,
`steps` (number of steps measured) and `p50_us` / `p99_us`
interval; in the absence of percentile steps equal 0. Right at the end of the rejection
 `final:true`: runtime fallback has a new version `reason:"policy_fallback:<reason>"`,
policy error – `policy_fallback:policy_error`, final refusal to apply —
`policy_fallback:body_action_rejected`.
The usual summary contains `final:false`, `reason:""`.
When release is requested, the last interval is sent with `final:true` and the cause
release  `reason` to avoid losing short-fight counters.
Optional `selected_actions` interval dictionaries and `accepted_actions`
contain counters of actions selected by the network and taken by the engine. Keys are fine
`actions` file `.bodynet`: `continue`, `approach`, `turn_to_target`, `strafe_left`,
`strafe_right`, `jump_back`, `attack_front`, `attack_left`, `attack_right`, `block`,
`wait_200`, `wait_300`. The choice is considered before application, therefore includes refusals;
sum equal `decisions`. The optional `hidden_reset` integer is considered
memory resets, including the creation of new lease memory, and `observation_too_old`.
After the interval counters are reset. The missing fields mean
`{}`, `{}` and `0`; old servers ignore the add-on, the version remains v54.
[Complete diagram](protocol.md#the-politics-of-fighting-in-the-engine-v54).
 `BodyPilot` is created only with `--neural-body` and then by default
use `--body-policy engine` (`GOTHIC_BODY_POLICY`). No pilot without a flag,
log — `neural body: policy=off …`. V engine `--body-url` not necessary, but the fight begins only when
`hello.body_net.loaded:true`. The absence of a field is equivalent to a non-loaded network:
 `--body-url` / `GOTHIC_BODY_URL` includes a backup service, no address
remains native AI. The reason for hello is logged once on the connection.
Explicit `--body-policy service` requires an address; `--no-neural-body` shut off.
In engine, the server supports watch, lease, heartbeat, goal and releasebut not creating
`PolicyClient`, does not launch the service guard and does not send `body_action`.
`body_policy` it only gets into a matching `entity_id` fight and
`control_generation`; interval meters, including selected/accepted actions
and resets of memory (`policy_memory_resets`), are summed up in `FightSummary`.
Because individual steps are not passed, `engine_max_interval_p50_us` / `engine_p99_us`
maintain the maximum interval percentiles, not the percentile for the entire battle.
`policy_fallbacks` retains all the reasons from the reports; `fallbacks` includes
repeated action failures (`command_busy`, `stale_observation`, and others
`TRANSIENT_ACTION_REJECTIONS`). Completion on `policy_fallback:*` is always considered
at least one policy rejection, even without a final summary.
In service, the same counters of action are collected from policy responses and `body_action`.
The end log retains the format `neural-body end … decisions=… policy=engine|service`
field-free.
Launcher transmits `llm.body_policy` server, but this setting only works when
server running `--neural-body`. The launcher itself does not transmit the flag and launches the game
without P30. The optional `llm.body_net` path is passed to the game as `JIVAT_BODY_NET`.

### Waiting for a secure border (v41)

`body_acquire` takes optional `await_boundary_ms`: an integer from 0 to 2000.
By default, 0 saves immediate capture or relinquishment, including in the arena. Pilot of the live game
transmits 1500 ms, limiting the wait to the remaining portion of the overall capture window in 5 seconds.

If only a secure border is hindered, and the target, native `ZS_ATTACK`, is the origin of the combat
queues and transition to the enemy are checked, the engine accepts one delayed application
caster. Queue, transition, animation and native AI until lease release continue to work.
Repeat does not extend the application period; the application for the same actor does not displace the owner of the application.

Receipt `accepted: true`, `reason: "acquire_pending"` means only the accepted application:
owner of `native`, `control_generation` is equal to 0. Positive `acquire_request_id`
links receipt, Execution and Cancellation; the customer can ask for it in advance to cancel
claim even if it is lost receipt. ID it is tested with provider, actor and process/world epochs.

At the first safe boundary inside the NPC tick, until the next choice of native combat,
`BodyController` re-checks the conditions, clears only the proven battle line and
pass-through lease.  `phase: "ownership"`, `reason: "acquired"` Event Carrying ID Applications,
 identity lease and `observation_seq` at the time of capture. Only after that, the customer
considers his body; the first step requires a new observation generation.
In case of immediate successful capture with `await_boundary_ms > 0` receipt also contains
`acquire_request_id` and `observation_seq`.  `body_control_status` line waiting application
it is designated `acquire_pending: true`, its ID and its native owner; the lease is still issued ID
bidder. The missing additional fields have the values of `false` and 0.

Cancellation comes with `phase: "ownership"`, `reason: "acquire_cancelled"` with ID application event
and `acquire_cancel_reason`.  wall window expiration, change of target, NPC drop, conversation,
 release, disconnect and download do not leave a claim for future capture.
Reasons include `expired`, `target_changed`, `actor_down`, `talking`, `native_combat_ended`,
`native_queue_busy`, `native_overlay_busy`, `goto_busy`, `released`, `disconnect`, `destroyed`,
`loading` and `pause`; the rest of the checks return their reason for refusal acquire.
Pause cancels application. When downloading, the cancellation is sent in the former world epoch before the
the event of loading and stored in the journal; the server completes the expectations of the old world.

For cancellation before issuance lease `body_release` or `body_disconnect` transmits the same
provider/actor/epochs, `acquire_request_id` and `control_generation: 0`. If the application is already
such request shall release only lease of this application; it doesn't affect him
possession.  `body_watch` change is allowed on a conventional bridge and until the application is completed
release lease:all NPC with `acquire_pending` or lease should remain on the list,
and the frequency is the same. Remaining applications retain ID, term and terms of seizure; change-list
does not cancel or extend the waiting period. To remove this NPC from the subscription, you must first
confirmed completion of the application and release lease.

The pilot repeats the expired request in the remaining capture window, without making attempts.
Summary contains the number of submitted and executed applications, p50/max time
"submission of the application → Confirmed seizure". This is the local wall server time;
it includes delivery of confirmation and does not mix the clocks of different machines.

## Primitives, masks and Events

| ID | Action |
|---|---|
| 0 | `continue` |
| 1 | `approach` |
| 2 | `turn_to_target` |
| 3, 4 | `strafe_left`, `strafe_right` |
| 5 | `jump_back` |
| 6, 7, 8 | `attack_front`, `attack_left`, `attack_right` |
| 9 | `block` |
| 10, 11 | `wait_200`, `wait_300` |

Pure `FightAlgo` resolver gets a numerical /boolean state and does not cause RNG, does not move the queue or start animations. Native normalization  policy masks uses general rules; performer `Npc::implAttack`. Masks consider sword/target, gates, animation availability, angle, range and collision ray. Complete native consume/skip order is maintained when external control is off.

`wait_200` retains native conversion to jump back at a close distance and focus. Therefore, intent, effective primitive and physical execution are recorded separately. Mask  range/focus/collision is not tested again, including native damage commit.

 observations schema 1 is added to authoritative `action_mask`, `action_mask_valid`, `control_generation`, `goal.version`, `control_allowed`, and `can_decide`. Passive availability mask is stored separately. Without lease or lock, the new solution is not available; observations they continue to act for the future recurrent memory.

The events link command and execution: `accepted`, `started`, `continued`, `completed`, `rejected`, `cancelled`. Start is determined by the actual change of pose/segment, movement, rotation or native wait deadline; consume by itself start. Completion  engine follows the motion/waiting condition or completion of a specific animation segment. Early segment replacement — cancellation.

Visibility is required for a new decision and the start of the team. A brief loss of visibility due to the direction of the gaze in strafe animation does not interrupt the already started protected segment. After completion, NPC returns to the Idle; if the target remains hidden after posture update, the control is returned native AI. Hidden signs of purpose and new actions are not available. Death, removal or change of target disables the team regardless of visibility.

Events have process/world/control epochs, goal/actor/target/command/execution IDs,  `event_seq`, game/wall timestamps, effective primitive and cause. The queue is limited to 512 events; pending native mutations — buffer-bound. Old ones epoch events are maintained in durable journalbut not in the new IPC packet after reset.

## Loss of loss provider

 realtime watchdog or disconnect cancels the administrative command and prohibits the following external selection. The continuous physical part ends normally; the next safe border is back at the native. The log records the loss detection, remaining lock and actual transmission ownership.

 lockstep timeout/disconnect puts in `infrastructure_failure`; `advance` ends with the appropriate `stopped_on`. This episode doesn't continue as a normal native duel. Watchdog it also works with a fixed game time and pause. `advance` during pause is deflected; resume does not speed up simulation to compensate for wall pause.

## Verification of Subscription Changes

`gothic-body-engine-test` no need for gaming assets: on fixture
`scripts/body_net.py fixture` check the sequence of decisions regarding `BodyPolicyRuntime`,
primitive Validation, Cause of fallback and Limit of Successive Temporal Failures.
`gothic-body-watch-test` checks the `body_acquire` response without a network,
application of solutions to the present NPC, watchdog of the owner and return native.
Without uv and Python, it's going with previous body checks, no network fixtures.

`gothic-body-watch-test` near resolver- the test runs two real ones NPC no window or sound: the growth of subscriptions leaseformerly identity and teams capture of new NPC, owner exclusion and frequency change failures, shorten list and keep pending application until issuance lease.

 `AiFar`/`AiFar2` and current distance  30 m release and realtime watchdog return native no later than the next tick, clearing the combat posture and its waits; physical reactions persist for native, cause remains in `release_reason` event `native_restored`. The test bench checks the removal of the hero at 90 m as an observer and as a real target, as well as his return near the recalculation of the long-range mode. Its C++ `statusJson(&actor,true)` call adds to `body_control_status` the `process_policy` (0 is the player 1 - ordinary, 2 - far from 30 m, 3 - from 60 m), `segment_remaining_ms`, `fai_gate`, `ani_gate`, `ai_gate`, `output_gate`, `interruptible`;  wire status retains the same pattern. Learning actors can keep a full update away.

Build: `cmake --build Jivat/build --target gothic-body-watch-test`. Starting from the root of the repository: `Jivat/build/jivat/gothic-body-watch-test -g "$GOTHIC_DIR" -devmode --scenario "$PWD/scripts/bench/body-api.bench"`. We need a game assets; retention. On Ryzen, assembly and launch go through `scripts/gq`.

 melee AI reaction block requires `JIVAT_CONTENT=<content-staging/anim-strikes>`. Without the `T_1HDASHB` clip, he writes `melee AI fixture skipped: needs JIVAT_CONTENT with anim-strikes` and skips; the remaining phases of the test are performed.

## Launch on dev-ubuntu

Separate mutable runtime: `~/gothic-ai/body-api/source`, `build`, `runs`. Assets/save  baseline steps of 1–3 are used from archives. Mac perform SSH orchestration.

```sh
scripts/body-api-remote.sh preflight
scripts/body-api-remote.sh sync
scripts/body-api-remote.sh build
scripts/body-api-remote.sh run stage4-validation
scripts/body-api-remote.sh collect stage4-validation
```

Assembly includes CPU resolver/arbiter test executable. The server script is executed by transient user unit with CPUQuota 200%, MemoryMax 12G, TasksMax 128 and wall watchdog 2400 s  simulation lock allows for one engine process. Product containers, Docker and ASR/TTS are not changed.

`body_fixture` and `body_self_test` — test-only headless endpoints. Fixture establishes real-world /weapon/pose/HP/locks positions and checks the legacy/native path; the attacks, attacks and damages remain in engine. Geometric scenario seeks out real barrier through world rays rather than substitute boolean collision.

Full validation and independent report use [body-api-v1.json](../evals/npc-body/body-api-v1.json): all 12 primitives fault injection, masks/purity, ownership, realtime native fallback, lockstep infrastructure failure and strict native-off traces for the seeds 17/29/43. Smoke not considered to be the stage readiness. Large journals and binaries remain on the server; the repository retains compact results and a re-run code.
