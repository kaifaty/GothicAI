#  NPC 's close-up fight away from hero

Pre-editing study, 2026-11-02. Defect found ranged combat calibration ([`reports/Дальний бой NPC.md`](../../Дальний%20бой%20NPC.md), PR #743;  `npcduel` run on 240 duels). Project Rule: The New Begins with Research.

**Goal.** Two NPCThose who fight each other, decide the blows equally at any distance from the hero. The outcome of the battle does not depend on whether the hero is in 12 m or in 40 m.

## What's broken: run numbers

Run `npcduel`, 7605 swings. Distance calculated from the center of the arena, the hero stands in 12 m from him.

| The striker's swing | Number | The old check would have counted | Physical hit | Block | Magnet shifted, cm |
|---|---:|---:|---:|---:|---:|
| nearer 15 m from the centre | 5499 | 0,37–0,39 | 0,46–0,52 | 0,09 | 26 |
| 15–35 m | 599 | 0,38 | 0,24 | 0,04 | 7 |
| further than 35 m | 1507 | 0,28 | **0,04** | 0,01 | **0** |

The old check and physical hit match only in 28 % of swings next to the hero. These are two different impact models, not one with noise.

## The reason is that the magnet lives on `CharacterVirtual`

The calibration hypothesis – contact binding (`Npc::prepareLivingBody`, 20/22 m) – was only partially confirmed. Code shows:

- **Getting caught isn't looking for a tie.** Attacker's Blade (`Npc::updateMeleeShadow`) sweeps at target-point capsules (`CollisionWorld::shadowBodies`, `MdlVisual::hitZonesPosed`). Capsules publish every NPC at any distance, postures count everywhere.  `living` binding is only necessary for body reactions (`queueMeleeReaction`) and mass for balance (`physicsMass`).
- **The impact magnet only works on `CharacterVirtual`.** `MoveAlgo::implTick`  `npc.meleeStep(dt)` only takes `virtualWalking`, and `MoveAlgo::useCharacterVirtual` turns it closer to 20 m from the hero and turns off 22 m. The magnet delivers the attacker to 120 cm forward to contact (2 physical combat phase). Without it, the blade from the native distance of the approach is not enough: the preview sees the gap of the torsoes 70 cm instead of 50, the shift 0 cm.
- **Defender fails to respond before first strike** (`B_AssessDamage`): he leaves on schedule, the couple leaves on 100–150 m and the fight ends on time. So one missed first strike turns into a timeout.
- Native AI fights at any distance. Up to 30 m – `AiNormal`, further `AiFar`/`AiFar2`, but animations, `ZS_ATTACK` and impact windows go everywhere; they only miss screenless body training (`JIVAT_ANIM_SKIP_FAR`).

 20/22 m ring delivered for price: 10 live NPC near - p95 step physics no greater than 2 ms ([`docs/physics.md`](../../../docs/physics.md), step 5, step 2 and binding of living).

## How other projects solve this

- **Levels of detail from the player.**  Creation Kit has four levels of AI processing: high, middle-high, middle-low, low. High — usually actors in the same cell with the player, distant updates are less frequent ([GetProcessLevel](https://cs.uesp.net/wiki/GetProcessLevel)). In Unreal Significance Manager gives objects an assessment of importance from the player’s point of view, and the object decides what to turn off or count less often ([documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/significance-manager-in-unreal-engine)).
- **The trap of these rings** — different behavior on different sides of the border. In S.T.A.L.K.E.R. offline combat was solved by an abstract randomness, and according to modders, it was actually turned off ([range-length](../../Дальний%20бой%20NPC.md#how-other-projects-solve-this)). Total War  Bannerlord: Players choose to fight by car or by hand where they are more profitable.
- Ready recipe "to raise a fighter in a full simulation while he fights" in the found sources. It's a schema on top of the importance score.

## Options

1. **A fighter in a full near simulation at any distance (recommended).** NPC, he's fighting in close combat, and his target gets what NPC gets next to the hero: a `CharacterVirtual` with a magnet and a contact bandage. The 20/22 m ring does not work for them while the battle is going on, and another 3 with the following. One pattern of strike everywhere: the outcome does not depend on where the hero is. The price is two bodies per pair, and NPC fights with NPC are far away at the same time units. The same conclusion in terms of v2"calibration: The test bench keeps both fighters in full simulation at any distance.".
2. **The old test when there is no magnet.** Cheaper, but in the distance remains another model: 0,38 hits on swings instead of 0,50, no blade block, contact multiplier, equilibrium from contact. Went to 25 m and the fight was decided differently.

The 2 option remains an insurance only for the fighter who cannot be raised: the `npc_character_virtual=0` or `living_bodies=0` flags, interaction with the subject, flight, swimming. Then NPC swing is solved by an old test, not a physical hit without a magnet. The hero stays on the same path.

## Acceptance

- The pure rule of "who is a fighter" and "what to solve a swing" is a contract with examples on 12, 25 and 40 m.
- Stand: Couple NPC with the same non-fatal beginning  `npc_act fight{deed:true}`, hero in 12, 25 and 40 m, 8 grains.
  -  25 and 40 m share of physical strokes within ±20 % of 12 m;
  - magnetism;
  - timeouts no more than on 12 m, plus one;
  - no duels without hits.
- Price: `physics_ms` pairs per 40 m vs 12 m.

## Results

Tested 2026-11-02 in the branch `codex/far-melee`. Accepted option 1;  2 is only used as NPC swing insurance without an available magnet. The hero retains the previous choice of hitting.

The fighter is defined by the existing **`Npc::isAttack()`**, not by the posture of a single stroke: not the hero, but the hero `W1H`/`W2H`, the current target of NPC is not `isDown()` and closer to 1500 cm horizontally. Clean `MeleeFighter` both participants are listed before moving NPC, updates the retention on 3000 ms and only bypasses the ring 20/22 m `MoveAlgo::useCharacterVirtual` and `Npc::prepareLivingBody`. Flags and other restrictions are retained. At the beginning of the new window, `shadow.physicsHits` captures the current availability of the ground `CharacterVirtual` through the general traffic `characterVirtualReady()`; it's not the flag of the last move. Without it, NPC uses it `commitDamage → takeDamage`. `decision.hero_distance_cm` fixed in the same place.

Stand: two set pairs (`SLD_826_SOELDNER → SLD_815_SOELDNER`, `MIL_322_MILIZ → SLD_824_SOELDNER`), distances 12/25/40 m, ** 6 grains by steam and distance**, as in the brief (in the original note above suggested 8). Each pair is created anew on `NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02` with a distance of 300 cm; `fight actor target deed` repeats the non-lethal beginning of `npc_act fight{deed:true}` without a bridge. The hero test benchs sideways from the attacker's initial position without movement commands; maximum range of its coordinates within the duel - 2,99 cm after setting on the point. `where` confirmed initial 1200/2500/4000 cm.  `waitdown` — 60000 limit for any player; after stopping the 2000 ms AI, the last window of the journal is closed.  `npcduel` command not added.

| To the hero | duell | Knockouts | timeouts | Physical hits/blinds | Magnet, cm/smack | physics_ms mean | physics_ms p95 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 12 m | 12 | 12 | 0 | 67/126 (53.17%) | 15.97 | 1.044 | 1.564 |
| 25 m | 12 | 12 | 0 | 95/180 (52.78%) | 17.48 | 1.123 | 1.610 |
| 40 m | 12 | 11 | 1 | 84/158 (53.16%) | 18.84 | 0.990 | 1.175 |

Physical hit – swing with `decision.physics_hits=true` and at least one `physical.targets[].result=hit`; the denominator is all the swings of both participants started. Total **246 hit on 464 stroke**, swings on the legacy-way - **0**, duels without physical hits — **0/36**. All **35/35** knockouts are non-lethal: the loser HP=1. In the cumulative pictures of magazines deleted repeated lines; swings are selected by the participants and the `fight_start.t_game_ms … waitdown_end.t_game_ms` interval of each segment, including the recording of the last window after the duel.

In the table, the magnet is the `estimated_moved_cm` average: the existing estimate of the received motion along the feed minus the forward movement of the root (`accepted_projection_minus_forward_root`). A single controller request does not separate these components exactly. The average `offered_cm` command actually submitted is also positive: **15,90 / 17,40 / 19,04 cm**. `physics_ms` — `physicsStats().stepMilliseconds` from the beginning of the battle to `waitdown_end`, without post-war waiting; 6080/8899/7683  p95 at the nearest top rank. The run is completed in `gq quick`; it's the cost of a full step of the world, including a magnet, not an isolated microbench couple.

At 25 and 40 m the relative change in the proportion of hits to 12 m is **−0,75% / −0,02%**, the limit ±20% is passed.  **0/0/1** timeouts at a maximum of 1 at long distances. The only timeout is `40m-p2-s3`: **13 hit on 28 swing** over 60 s All four acceptance criteria are met from the first full run of the mechanics.

Running: `BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN TIMEOUT=2700 RYZEN_MAX=75m scripts/bench.sh melee-far <absolute-out>`.  **0** exit code, Ryzen **359 with** game, window waiting separately **120 with**. Linux-pre-game assembly - 98 s; all Mechanical Criteria Passed From First Full Launch.

The original `events.jsonl`, `metrics.csv`, `bench.log` and 36 images of shadow: locally `.bench/melee-far/`, a permanent copy — `/mnt/shared/gothic-ai/far-melee/20261102T065315Z-6424/`.

Light `gothic-meleefighter-contract` on Ryzen — PASS with `-Wall -Wconversion -Werror`: 12/25/40 uh, both of you viewer, 3000 ms retention, flags off and hero. `python3 scripts/check.py run` I chose only the existing `test_body_live_bench_contract.py`: **4 passed  0,94 with**. Complete Build and Contract Team – `~/.codex/checks/gothic/engine-targets.sh . gothic-meleefighter-contract` (Ryzen Contract and Game Mac).
