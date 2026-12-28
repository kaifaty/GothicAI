#  9 Stage: A Frozen World and Its Generator at the Arena

15 october 2026, Ryzen 9 3950X. You don’t need all of Khorinis for training: it took about 85%
tick. Now the rest of the world is standing still, and the participants in the arena have their own stream of random numbers. Episodes
**exactly the same**,  realtime on the living world with the same generator. **Collection in 2,7 times faster:**
309  16 workspaces instead of 116, ceiling around 340  24.

## Where did the tic go

Sampling profile: `gdb` takes off the runner stack every few milliseconds because `perf` is on the same scale Ryzen
closed. Native duels with 9.1 learning flags, arena steps only:

| What | Tick share |
|---|---:|
| `Npc::tick`  NPC: Movement and collisions (`MoveAlgo`) | 38% |
| — walking (`implGoTo`) | 18% |
| — scripts, schedules, animation tags | 12% |
| Interactive objects: tick and animation | 16% |
| Animation NPC | 3% |
| Observations for the model | 3% |

Two arena participants. Almost everything else is Khorinis, which the arena does not need.

## Why Freezing Changed the Fights

The prototype of "ticking no one but the arena and the hero" produced twice as many decisions per second. But 64
the duels diverged from the living world after about half a second, and BC won 61 instead of the second 64.
The first to change the choice of native AI of the enemy (`queued_primitive` 10 vs. 4 to 16 827 ms).

The reason is a common generator `GameScript::randGen`. It takes combat AI (`FightAlgo`), damage throws
(`DamageCalculator`) and `Hlp_Random` in all NPC scripts in the world – in order of tick. arena
it is transferred during preparation and at the start, but then other people's NPC spend the flow before the participants.
The battle in the arena depended on the whole world.

## Design

- **The generator at the participants of the arena** (`JIVAT_BODY_SCRIPT_RNG=isolated`). `GameScript`
  it maintains a separate stream for each registered NPC. `rand()` the NPC stream is the one whose code is
  executed: Owner of `FightAlgo`, attacking in damage calculation, NPC in its methods.
  `Hlp_Random` takes the `self` stream from the script. The rest of NPC, as before, take the overall flow.
  `BodyArena` sowing streams of participants from the seed arena and roles in the same three points where the common is re-exposed.
  Without the flag, the behavior is the same: on 64 duels, tick-to-tick with the old realtime standard.
- **A Frozen World** (`JIVAT_FREEZE_WORLD=1`). While the arena is set up, ticking and
  animated only its participants and hero. Other NPC, interactive objects and the sound of the world stand.
  Geometry, collisions and NPC itself remain in place. Freezing is effective from the beginning of preparation
  arenas, so the dumping has become cheaper.
- **The collector** ([`body_rl_collect.py`](../../../scripts/body_rl_collect.py)) includes both flags
  default and write environments in `collect.json`.

An isolated generator changes specific episodes, but not distribution: randomness is a factor
chance. In the same 64 duels, BC wins 64 with a common generator and 63 with an isolated one. Therefore
the assessment that is compared to the training should be carried with the same flag. For example,
[`body-stage9-duels.sh`](../../../scripts/body-stage9-duels.sh) with
`DUELS_SETENV=JIVAT_BODY_SCRIPT_RNG=isolated`. The gate configuration has not changed.

## Equivalence test

[`body_schedule_equivalence.py`](../../../scripts/body_schedule_equivalence.py): commands, all lines
observations and final shot of the arena, tick in tick. New benchmark – 64 realtime duels BC driver gate
 **lively** world with an isolated generator (`~/gothic-ai/body/rl/rt-duels-iso`).

| Lockstep-run-through | Against what | Coincided |
|---|---|---:|
| Living world, isolated generator | realtime, isolated | **64/64** |
| The world is frozen after the observation | realtime, isolated | **64/64** |
| The world is frozen from the arena's preparations | realtime, isolated | **64/64** |
| Collector with new default settings | realtime, isolated | **64/64** |
| Distance, attack, block (T=1) frozen | living world, isolated | **96/96** |
| No flags, new runner | old realtime, common generator | **64/64** |
| Freezing without insulation (prototype) | realtime, generator | 0/64 |

## Speed

[`body_collect_scale_probe.py`](../../../scripts/body_collect_scale_probe.py), sample-due
(T=1, BC), 16 work-hop. Runner `9a62a227…`.

| Workshops | Decisions/c (living world) | Episodes/min | Host loading | Free memory |
|---:|---:|---:|---:|---:|
| 1 | **33** (14) | 66 | 5% | 21,5 GB |
| 8 | **200** (79) | 380 | 25% | 15,6 GB |
| 16 | **309** (116) | 636 | 48% | 10,1 GB |
| 24 | **339** (120) | 683 | 72% | 4,1 GB |
| 32 | 303 | 596 | 88% | 2,2 GB |

With a million-solutions model – about 50 minutes on 16–24 workmen (was 2,3 h). At 32, the workmen
the memory runs out and the collection slows down.

## What is limiting now

Frozen World Tick Profile: Arena Participants and Hero - near 31%, Observations Collection — 23%,
animation - 10%, world sound - 13% (now also off). Runner ceased to be the main.

- **CPU — Python.**  16 Worker Python Spends 168 with CPU vs 130 with QQ runner. Profile of one
  (16 duels:)Packaging features - 9,8 s Each periodic row is packed
  twice, inside runtime and in the training manifold, by 0,94 ms: 6,6 million limb checks
  numbers and counting of the signs for each call. Hashes of provenance in runtime (`json.dumps` on
  line) - about 1 s  GRU — 0,23 ms a step further.
- **Memory.** PSS at 16 workmen: runner 4,1 GB Python 4,8 GB – 0,26 and 0,30 GB on the workman.

Therefore, Python is more profitable than several arenas in one world:

1. Pack a line once: the collector takes the signs already collected runtime.
2. Quick packer with the same features broken (check on recorded lines) and easy mode
   runtime hashless. The packer is included in the frozen bindings of gate, so the next one is the
   gate we need new hashes.
3. One process-driver for several runner with packet inferencing – fewer copies torch.

Multiple arenas in one world would save only runner memory (0,26 GB per workman). But
you need edits of placement, AI (activity and perception of NPC is only within 30 m of the hero) and isolation
pair. Deferred.

## Limitations

- `near_wall` and problems with prepared equivalence response were not tested.
- Realtime-standard with isolated generator - one run of BC in a 64 duel.
-  native parity `melee-reference-stage1-v4` standard on new runner not restarted.
  The immutability without flags is shown by the coincidence of 64/64 with the old one realtime.

Data on Ryzen: `~/gothic-ai/body/rl/{iso-full,iso-frozen,fz-duel,fz-tasks,iso-tasks-full,default-bc,noflags-bc}`
(journals and `equivalence.json`), `rt-duels-iso` (reference), `scale/z*` (scaling),
`profile/` ( `gdb` profiles and cProfile).
