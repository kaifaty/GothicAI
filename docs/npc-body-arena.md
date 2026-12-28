# Headless arena and episode runner

Stage 5 [plan GRU](npc-body-control-plan.md). The arena uses a true CPU engine and [combat API phase 4](npc-body-api.md). Simulations are being performed on dev-ubuntu; Mac  SSH orchestration and lightweight tests parser/adapter.

**Ready, 13 October 2026 of the year:** the `stage5-v2` series tested the 100 dirty restorations, microepisodes and mirrored native/scripted comparisons. [Results, throughput and Boundaries](../reports/npc-body/2026-10-13-arena/validation-notes.md), machine report (3,9 MB, not stored in the repository: dev-ubuntu `~/gothic-ai/body-arena/reports/stage5-v2-final/body-arena.json`).

## How it works now

`native_duel` supports `arena.weapon:"1h"` (also by default) and `"2h"`. Single-handed profile and fieldless responses saved; two-handed uses `ITMW_2H_BAU_AXE`, `TALENT_2H=60`, master animations and `W2H` (`hnpc->weapon=4`), the rest of the characteristics are the same. Snapshot sculpting;  `2h` additionally `twohand`/`twohand_talent`. Unknown weapons or `2h` outside `native_duel` are rejected by the reset. Checking - `body_setup_probe.weapon_contract` on the real runner.

[`body_sim_bench.py`](../scripts/body_sim_bench.py) accept `--weapon 1h|2h`. `--checkpoint` allowed only with `1h`; `--policy-only` it runs a P30 series without repeating native. The `vanilla` variant turns off `melee_blade_shadow`, `melee_physics_hits`, `melee_posture`, retaining the environment, fork-prefix/reset, trace and watch variants `posture-on`. This is control of these three flags on the current engine. When logs are included, the blade/equilibrium lines are saved by episode until the common file is rotated. The blade log contains `arena_seed`, animation layers - `is_attack`, damage event - knockdown state before impact and attacker animation; mechanics do not change.

[`melee_balance_report.py`](../scripts/melee_balance_report.py) reads folders with `bench.json`, writes `balance.json` and `balance.md`, displays tables in stdout. Series - variant × native/P30 × weapon; inaccessible metrics have `null` and cause. The complete matrix is run by a single `scripts/melee-balance-remote.sh` command: synchronization of this checkout, Linux build of the /runner game, a separate `gq quiet` request for the series and a report. Default 64 duels, seed 100000, 60000 ms; `--episodes`, `--seed`, `--timeout-ms`, `--series`, `--run-name` run-over. Data – only `~/gothic-ai/melee-balance/` and `/mnt/shared/gothic-ai/melee-balance/`, based on their own cache/storage. The source and assembly in this folder are common to all runs: the branch, which is measured in parallel with other sessions, takes its `MELEE_BALANCE_TASK=gothic-ai/melee-balance-<имя>` (folder series and report then in the file `/mnt/shared/gothic-ai/melee-balance-<имя>/runs/`). Ranner base does not import: with a new base print it responds with a `id`-free error, and `body_sim_bench.py` falls with `runner response schema/ID mismatch` after the base print `base: waiting for store lock`. Then once perform `content-convert resolve-base ~/gothic-ai/body-baseline/assets` with `JIVAT_BASE_CACHE=<папка>/base-cache` and `JIVAT_BASE_STORE=/mnt/shared/gothic-ai/melee-balance` (import or copy from storage). [Short check and complete matrix commands](../reports/melee-physics/2026-10-29-balance/README.md).

The report also counts `body_combat` endurance in `events.jsonl`: the amount of cost, the number of costs per attack and rebound, the series of failures without successfully spending the same fighter in between, the number of exhaustions and the time until the recovery or end of the duel. The duel amounts and values are displayed for each fighter and both together; share of exhaustion – sum of seconds of exhaustion / duration of duels (for both together can exceed the 1). Average margin is the `stamina/stamina_max` average for `phase_snapshot`, the series averages the episode averages of each fighter, then both fighters. Without endurance events and `stamina_max > 0` images, these indicators are not (available including when the flag is turned off); no pictures available medium stock.  `uv run --with pytest pytest scripts/tests/test_melee_balance_report.py -q`, synthetic episodes without play.

Parrying and protection are considered to be based on events `parry`, `guard`, `guard_break`, `parade_whiff`: the outcome relates to the defender in `actor`, the defense price is only the amount of `cost`  `guard`. The stunners are related to the stunned in `actor`: the number `stun_start` with the causes of `parried`/`guard_break`, time to `stun_end` or the end of the duel and `stun_refused` series between the beginning and end of the stunning. The report shows the amounts, duel values, `parries / (parries + guards)` share and the fraction of stun seconds in the duration of duels for both (fighters together can exceed the ratio of the number of times a day 1). Without parrying, protection and stunning events, these indicators are not available; the `stunned` field in the image does not confirm the flag included. Regardless of `melee_parry`, the known `parade_ms` numbers of the recaptured `defence_result blocked:true` contacts are retained by the fighters; the series combines these measurements for p10/p25/p50/p75/p90 quantiles and fractions strictly below 120/185/250 ms.  `0` value is taken into account, `null` is skipped; an episode without `defence_result` gives an empty list of measurements and does not make the distribution of the series inaccessible. If there are such events, but none of them contain `parade_ms`, the parade time is not available. These calculations are covered by the same synthetic test.

The report considers parrying, defense, empty parades and stunning available throughout the series: if at least one episode has an event of these phases, episodes without them give zero counters, and the amounts and values for a duel take into account all episodes. If there are no such events in the whole series, the indicators remain `null`. Missing durations and other incomplete data retain their reasons for inaccessibility.  `scripts/tests/test_melee_balance_report.py`, mixed series and whole series without events.


## Reset and beginning of the episode

`reset` loads the unchanged save control and executes [body-arena.bench](../scripts/bench/body-arena.bench) to the marker arena. Native `BodyArena` it is the only one that has two deadly fighters: primary `BDT_1003_BANDIT_M` and opponent `PAL_255_RITTER`. Both of them 300 HP, strength/dexterity 60, one-hand chance 60%, master one-hand animations, sword `ItMw_1h_Common_01`, leather armour and edge/blunt protection 30. Statue shall be established after equipment callbacks.

Setup  seed sets before the creation of NPC and again before the fight, separate animation RNG, positions on the real ground, directions, mutual goals, weapons already recovered and empty queues/waits. `side=1` shifting physical positions of roles;  primary/opponent profiles are retained. Snapshot fixes equipment, statutes, poses/control, queues, targets and epochs. To `arena_start`, the simulation of participants does not advance.

For scripted microepisodes, provider acquires both lease;  candidate duel – primary, opponent remains native. After acquire you need a fresh numerical picture. `arena_start`  native source launches a regular `ZS_ATTACK`. After fixtures start and reconfiguration of observations are prohibited; movements, attacks, blocks and damage pass through the staff performer.

| Team team | Behavior |
|---|---|
| `reset` with `arena` | New world from save, setup, canonical initial state and recent observations |
| `arena_start` | Start the episode with `provider=native`, `scripted`, or `native_with_scripted_opponent` |
| `arena_step` | Promote 1–2000 substeps to lockstep, stop at terminal/infrastructure or the prepared reaction boundary |
| `arena_status` | Snapshot episode without time progression |
| `arena_reaction_activate` | Include a defender at the prepared `block` or `reset_stress` boundary with `reaction_hold:true` |
| Normal body API | Lease, heartbeat, primitive, lifecycle events and numeric observations |

`arena` contains `scenario`, `seed`, `side`, `distance_cm`, `timeout_ms` and optional `weapon`. Native bounds: seed uint32, side 0/1, distance 80–2000 see, timeout 33–60000 gaming MS. Runner supports `mode=lockstep` and `realtime` at fixed 30 Hz simulation and time multiplier 1.  realtime after reset is also a success story `arena_start`; wall the delay before the start does not create accumulated tics. `arena_step` permitted only in lockstep. Observations are on 20 Hz; terminal gets an extra real post-simulation sample if the latest periodic sample is older terminal game time.

`native_with_scripted_opponent` it is intended for micro-episodes primary must be lease, opponent c lease. Primary it launches a normal `ZS_ATTACK`, and opponent ’s actions go through combat API. For `native_duel` persist native both participant scripted primary with native opponent.

## Separate check of response to the attack

Optional `reset.arena.reaction_hold:true` is only allowed for `scenario=block` or `reset_stress`, without load fixture, and `reset.mode=lockstep`. The missing parameter saves the normal start. Reaction check separate from conventional `block`: In all Native/GRU/MLP variants, the defender is given control for the first time after the opponent’s real windup.

 `reset_stress` is used to collect trajectories: successful reflection of the impact does not stop the world, so collector can wait for the actual `completed` block (`action_id=9`). Collector limits such macro episode timeout to 2000 game MS and ends collection after the present team completion. This source of learning does not receive combat-quality credit.  `block` retains the previous terminal at present blocked hit; the animation of the block is not extended artificially after terminal.

Driver acquires both normal lease and causes `arena_start` with `provider=scripted`.  `held` phase does not allow `body_action`, `body_goal`, `body_release` or `body_disconnect` to be primary; heartbeat, reading and explicit reset/close are available.  opponent is allowed true `AttackFront` (`action_id=6`) through a common performer. Preparations are progressing through `arena_step`; the limit is 1000 of the game MS or timeout episode if it is less than.

Runner transfers to `armed` on the first suitable **natural periodic** shot after the world and animation update. Both lease must be preserved primary Be without a team, in an accessible state and see opponent in native weapon range. U opponent must coincide with the real `started` for `action_id=6`, command/execution IDs current `attack_anim` / `prehit`. Both of them remain 300 HP; the boundary must not be hit attempt, damage or block. A forced event-only image does not become the model's input. If the preparation is damaged or failed, the result — infrastructure.

In `armed`, the simulation stops: the next `arena_step` returns `advanced_substeps=0`. Activation requires:

| Field `arena_reaction_activate` | Value |
|---|---|
| `session_epoch`, `world_epoch` | Current uint64 Era of Observations |
| `primary_entity_id`, `opponent_entity_id` | Real ID of relevant participants |
| `primary_control_generation`, `opponent_control_generation` | Current uint64 generation of both lease |
| `observation_seq` | Sequence  periodic -produced image primary |
| `issued_game_ms` | Its game time is equal to the current prepared boundary |
| `provider` | `native` or `scripted`; default `scripted` |
| `mode` | `lockstep` or `realtime`; default `lockstep` |

The team re-checks actual ownership, availability of primary, visible target, windup, HP and freshness of periodic source. For `native` the general arbitrator expressly releases idle primary with `release_reason=reaction_activation`After which the usual `ZS_ATTACK`.  `scripted` lease primary is retained. Opponent continues the attack already launched. Transition to realtime Updates mode and heartbeat Save lease appoint scheduler deadline current wall clock; no accumulated tics of preparation. No new masks, FOV or synthetic attack flags are introduced.

Successful response is the usual status-shell runner topical `arena.reaction`not `body_control_result`. Incorrect or repeated activation returns normal RPC error and scheduler. `arena.reaction` contain `enabled`, `phase` (`held`, `armed`, `active`), `held_game_ms`, `preparation_max_game_ms`, `game_ms`, `sim_step`, `observation_seq`, `periodic`, `opponent_command_id`, `opponent_execution_id`, `opponent_started_game_ms`, `opponent_started_sim_step`, `opponent_started_event_seq`, `activation_game_ms`, `activation_sim_step`, `activation_provider`. `game_ms` / `sim_step` / `observation_seq` here is a prepared source;  activation fields record transitions at the same physical boundary.

Native journal saves `reaction_held`, `reaction_armed`, `reaction_active` and present control events. Explicit native restoration upon activation refers to the preparation of this scenario; it can only be separated from fallback by matching proof activation. The outcome and window protection are set on real `hit_attempt`, `defence_result`, HP and game timestamps. Prepared windup it does not in itself mean successful block.

## Scenarios and outcomes

| Scenario | Native condition |
|---|---|
| `distance` | Enter the set distance and hold it 200 game MS |
| `attack` | Apply positively melee damage; HP target really diminished |
| `block` | Native `defence_result blocked:true` at the current impact, HP primary did not decrease |
| `native_duel` | One down/dead member has either expired the time limit |
| `reset_stress` | Lively change HP and position, leave owned active wait beforehand reset |

`terminated` means native task success or death/down. `truncated`  time limit or `control_lost`: A live scripted participant lost sight of the target and the referee began returning the target native. This episode ends in ownership event after simulation step and is not considered a victory candidate;  native is not used to improve its performance. Watchdog/disconnect provider, unexpected causes of takeover, interrupted running episode and load/setup/transport failure are related to the infrastructure. End actors and game time remain in place cleanup/reset. After terminal new acquire/action/goal forbidden.

[EpisodeEnv](../scripts/body_arena_env.py) provides reset/step/action and purifies observation cache, processed sequences, leases, command IDs and recurrent token new resetincluding the failure reset. Token include process/world/runner generation; GRU hidden state appear 7. Provider receives only fresh visible numeric features and masks. Full arena snapshots used to check the test bench.

## Verification and throughput

[body-arena-v1.json](../evals/npc-body/body-arena-v1.json) the criteria are set before full evaluation. Suite executes 100 dirty reset cycles in one process and an additional canonical reset after a hundredth modified duel. Before reset NPC strikes a real punch, makes jump back and starts wait. Rebound keeps target in sight; strafe short-distance can normally end with a return to native due to sustained loss of visibility.

 seed/setup is repeated and semantic initial states are compared; runtime IDs and epochs changes. The check doesn't promise the beat-up identity of the entire game. There are microepisodes, paired native/scripted duels for seeds 17/29/43 and both sides, a separate throughput series. Legacy native-off trace check-in 3.

Independent reporter reads IPC with wall timestamps, native arena/control/mechanics journals and observations. It checks both sides of damage/block counters, the real HP/positions, completion/pending execution, final sample, mirrored setups and shift generations. Driver pass flag not establishes.

Policy transition — a unique non-continue received command with fresh valid observation, actual native start and associated command/episode outcome. Locked observation ticks, heartbeats  status queries is not considered a solution. Separately measured by substeps/s, provider-loop transitions/s, end-to-end transitions/s with reset, episodes/s and reset p50/p95.  32768/100000/1000000 solutions predictions relate to environment harvesting; model inference, optimizer and the dataset record is not measured.

Initial feasibility budget — 32768 decision-making 6 hours, that is, at least 1,517 transitions/s end-to-end. The availability of the environment and speed sufficiency for small PPO are reflected separately. If the speed is not enough, you need to optimize server runner before a large collection; transfer of simulations to Mac is not applicable.

## Server launch

```sh
scripts/body-arena-remote.sh preflight
scripts/body-arena-remote.sh sync
scripts/body-arena-remote.sh build
scripts/body-arena-remote.sh run stage5-validation
scripts/body-arena-remote.sh collect stage5-validation
```

Runs/provenance and the Python layer is in `~/gothic-ai/body-arena/`. For this purpose, worktree is reused private incremental engine cache `~/gothic-ai/body-api/source` and `build`; previous runs keep in mind source archives and binary. The new run gets its own immutables binary/source copies.

Transient user unit use CPUQuota 200%, MemoryMax 12G, TasksMax 128, Nice 10 and RuntimeMax 2400 s Shared simulation lock allows a single engine server process. ASR/TTS and the containers are not changed. Compact returns to Mac  manifests/reports; large journals, assets, saves and binary remain on the list dev-ubuntu. Smoke checks launch and basic scenarios, but does not replace the full gate.

## Plan and log

- 2026-10-31: availability of paring and stunning metrics is determined by series; eventless episodes give zeros if there are events in another episode of the same series. The completely empty series remains unavailable.

- 2026-10-31: matrix report is supplemented by the outcome of parrying and protection, the price of protection, time and failures in stunning; parade time distribution is available without events `melee_parry`. Episodes without `defence_result` do not hide the measurements of the rest of the episodes of the series. Testing - synthetic episodes, the matrix of duels was not launched.
- 2026-10-31: matrix report supplemented with endurance indicators and synthetic tests; old recordings and images with the flag off (`stamina_max=0`) retain the same metrics and mark endurance as unavailable.
- 2026-10-29: added two-handed duel profile, completely turned off control of three flags, metrics report and matrix launcher. The short check is described in [report](../reports/melee-physics/2026-10-29-balance/README.md); the full matrix and conclusions about the balance are executed separately.
