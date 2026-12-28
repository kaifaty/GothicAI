# Verifying headless runner mechanics

Criteria are given before measurement in [headless-parity-v1.json](headless-parity-v1.json). It's a test
the orderly conduct of each participant seed. Same outcome, histogram of primitives
or average damage doesn't replace coincidence native instruction queues, consume, animation hooks,
guard transitions,  HP and terminal events.

Tolerances: one fixed substep (34 ms) for relative time, 2 cm for position, and
numerical vectors, 0,5° for yaw, 1e-6 for numerical vectors animation metadata. All right, lines from the line
six elements, animation acceptance/rejection, collision flags/counts, damage and HP are verified accurately.
After a failed run, the tolerances do not expand: the report stores the first discrepancies, their seq and the data are not available
full counts. The cause is first reproduced on the stored /reference binary or
rendered assembly source. Seed not declared to be a promise of absence native nondeterminism.

`scripts/body_headless_parity.py` it uses strict reader and completeness validator stage 1.
Missing terminal, incorrect settings, rare/incomplete snapshots, missed per-tick
physics events incomplete fields give `incomplete`, not timeout or a match. `diverged` signifier
full measurement that came out of the announced contract. `matched` is only applicable to
in the report profile and comparison.

There are two profiles:

- `archived_reference`: immutable `melee-reference-stage1-v4`. The old trace has
  final positions yaw and CPU animation metadata, but no root-motion deltas and collision internals.
  This profile checks the observed portion of stage 1 and does not close the entire phase 2.
- `full`:  `physics_step` added to each fixed tick for both participants. For evidence
  preserving physics after deleting the reference graphics must be a rendered build of the same source
  new-telemetry. Comparison of two headless runs through this profile tests independence
  mechanics wall-clock pacing; it is marked with `headless_schedule_invariance` and does not give
  `full_stage2_evidence=true`.

`physics_step` it's written in `npc_post_movement`: pure CPU pose root displacement in the world
coordinates to navigation/gravity, the first native MoveAlgo displacement requested, the final
moving, native movement state and call results `MoveAlgo::tryMove`. `movealgo_tick=true` it is a real challenge, it is a challenge `collision_scope`
 `movealgo_trymove`: Direct ground corrections and mobsi moves are not issued for these probes.
Native tick without a call of movement is recorded with `movealgo_tick=false`,
`skip_reason=npc_tick_without_movealgo`, `collision_scope=none`, zero-point applied root/requested
displacement and collision counters. The actual position of /yaw is still measured;
missing tick without such clear evidence is a mistake.
`grounded`  `movement_state==Run`, not a new physical test. Exact names and mandatory
field-fixed JSON. All branches, including early return, must retain the current event tick.

Example after collecting threeseed server-series:

```sh
python3 scripts/body_headless_parity.py \
  data/npc-body/reference/melee-reference-stage1-v4 \
  data/npc-body/headless/headless-lockstep \
  --profile archived_reference \
  --output-dir reports/npc-body/headless-archived-parity

python3 scripts/body_headless_parity.py \
  data/npc-body/reference/rendered-physics-reference \
  data/npc-body/headless/headless-lockstep \
  --profile full \
  --output-dir reports/npc-body/headless-rendered-parity
```

Both directories must contain `events.jsonl` and measured `manifest.json`.  candidate is mandatory
`headless=true`, `graphics_device_created=false`, `window_created=false`,
`audio_device_created=false`, `display=null`, `renderer="none"`. Proof of device creation
 runner/startup instrumentation is not a `DISPLAY` environment. Asset,
scenario/config, save/settings hashes, the simulation frequency and the game version must match.

Reporter  `headless-parity.md` and `headless-parity.json`, exit 0 only `matched`, exit 2
for `diverged`/`incomplete`. Both results persist. Raw traces  private assets remains in place
ignored catalogue. The game itself is played on dev-ubuntu;  Python reporter is not
it runs a game or model and is suitable for easy local verification of data already collected.

Guard windows remain the predicates of the engine. Left/right censoring plainly; terminal-clipped
the interval does not turn into a full window. If guard has not been activated, the report indicates it
 `unexercised`, even when all other tests matched. For example, stage 1 did not exercise
`def_par_window`; the coincidence of these runs does not prove the processing of parry windows.

Focused parser suite (one run by a coordinating agent, no play):

```sh
cd server
uv run pytest ../scripts/tests/test_body_headless_parity.py
```

## Control of a random branch animation clip

Normal mode leaves the original `std::rand()%3` for Gothic II 1H/2H `AttackBlock` unchanged.
 `T_*HPARADE_0`, `_A2`, `_A3` variants have the same tag metadata protections, but differ root
motion. Shared `std::rand` also used by sound: the difference of the variant can change the distance
 hit is the same, even if native intent is the same. For benchmark, two are clearly available
switch-on:

- `JIVAT_BODY_ANIMATION_RNG=isolated`: each participant's xorshift32 stream,
  initial state of `seed ^ (0x9e3779b9 * (side + 1))`, zero is replaced `0x6d2b79f5`. Every one of us
  eligible solve one-step stream.  fresh bodyduel/reset re-starts it.
- `JIVAT_BODY_ANIMATION_RNG=replay` together `JIVAT_BODY_ANIMATION_FIXTURE=...`:
  exact version of the accepted block from the historical trace  `(seed, role, relative_time_ms)`.
  Two continuation/start solves one-way tick get one. This is a reproduction of the recorded
  random branch to isolate performer changes, not new quality assessment native AI.

In all modes, the original shared `std::rand` is still called exactly once in the same place
solver. Only the selected clip is replaced with opt-in, only two participants are active bodyduel.
Native AI intent, queue/mask, guard predicates, collision, hit and HP is not given from fixture. Default,
NPC without context and working outside benchmark returns the original result. Actor context transmitted
clearly `MdlVisual`; references and PRNG state clean terminal, destruction and runner reset.

Fixture JSON: `schema_version=1`, `kind="body_animation_branch_fixture"`, `source_events_sha256`,
`entries=[{seed, role, relative_time_ms, animation, variant, source_seq}]`. role — `actor`/`target`,
variants — 0/1/2;  1H/2H clip names should be appropriate variant. Duplicate JSON keys,
duplicate `(seed, role, time)`  `source_seq`, wrong fields and hash syntax are rejected.
No search for the nearest timestamp or extension of the time tolerance when choosing fixture.

Entry  consumed is only considered after native `accepted=true, pose_changed=true` attempt
`AttackBlock`, if the actual resulting layer, variant and exact timestamp matched. Draw self-indulgence
is not consumption. Unexpected/Duplicated accepted block, unused entries on the
terminal or at the end of the script, you create a `body_duel_error` that rejects the baseline validator.
 trace has `animation_branch_draw`, `animation_branch_accept`, per-seed
`body_animation_control_summary` general `body_animation_control_totals`; launcher checks
linkage accepted attempts. Replay requires a full set fixture seeds; separately
seed need a separate extract subset fixture. Common footer hidelessly entries other seeds.

Restrictions remain strict: replay does not guarantee the recovery of other sources of randomness
state of the world; the inconsistency of any other mechanical event remains `diverged`.
Engine checks for schema and usage fixture; origin of /hash of its contents relative to
 raw reference is confirmed extractor/launcher manifest. Historical replay and
same-source isolated rendered/headless parity it is preserved as different types of evidence.
