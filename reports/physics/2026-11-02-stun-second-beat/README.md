# Second stroke of stunning by equilibrium

2026-11-02. A person who has lost balance (`startMeleeStun(attacker, "posture")`, 1500 ms), according to the plan of the 4 step, the transfer of the NRFTW combat must play two bars: stagger backwards and then catch the balance forward. Measurement PR #761 it shows that the second bar does not play in humans 0 from 10 sample ([report](../2026-11-02-knockdown-launch/README.md#second-bar)). Here is a view study, engine editing, drift measurement and a question to the user: is it necessary to step forward if it carries the root to the stunned one.

## Design intent

Committ `12c8d18a6` (PR #641) and `docs/physics.md`:
- first cycle – `T_STUMBLEB` at 0,5 (~720 ms) the body is inferior to the low (`Flinch` 0,85 at 0,55), chest and arm with weapons thrown away on a living body;
- second cycle with 700 ms – `T_STUMBLE` at 0,6 (600 ms): body catches balance forward, weapon lowered to the end of stunning.

In animals, the same second bar works with the PR of animals: the attempt is repeated every tick until its recoiling back does not finish.

## Real-world appearance

- A person who has been pushed back more than he can hold standing takes compensatory steps back. With the force of the push, the length of the step increases, and the step time in young people almost does not change. The back is less stable than the forward, so the response should be faster ([Hasegawa etc., 2021](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC8319606/)).
- After squeezing the speed with steps, a person returns the body above the foot. That's what it "means to catch balance.". Step forward to push for this is not mandatory: enough to transfer the body. This is an unmeasured observation, and I didn't find a source with numbers.

## How other projects solve this

- Stagger – a short action block in which the goal is staggered ([Fallout wiki](https://dev.fallout.wiki/wiki/Stagger)). In Valheim, its duration is set by animation, so it floats from the transitions and the speed of the clip ([Valheim wiki](https://breezewiki.discard.no/valheim/wiki/Stagger)).
- Root movement gives a stunner "out of the box", but the distance is hard, and the acceleration of the clip looks bad. Frequent alternatives – clip on the spot and offset by the code ([forum Unreal](https://forums.unrealengine.com/t/stagger-stun-mechanic-implementation-options/2148977), [still](https://forums.unrealengine.com/t/animation-help/403912)).
- In Sekiro and Souls (memory, no source) the broken rack holds the target in place open to finish.  NRFTW was only a discussion of players, without description of the type ([Steam](https://steamcommunity.com/app/1371980/discussions/0/599651516483147327), [forum](https://forum.norestforthewicked.com/t/stagger-mechanic/17925)).
- The trap we have already seen: the target, which during the finishing window moves to the attacker, reduces the distance and pushes the body. In the 002 duel, the target after the stunning approached 157 cm, and a knockdown on 34 cm gave birth to a ragdoll inside the attacker's tying (#761).

## Our engine's capabilities

- Clips of the original (`HUMANS.MDS`, base): both 9 frames at 25 k / s = 360 ms, flag of the movement of the root, the next animation is not available.  3 and 7 each have a step sound: two steps. Root by `scripts/content/anim/gothic_anim.py`:

  | clip | Root forward on frames, see | Outcome |
  |---|---|---|
  | `T_STUMBLEB` | 0, −5, −10, −17, −32, −44, −44, −41, −43 | 43 backwards |
  | `T_STUMBLE` | 0, 9, 17, 27, 38, 44, 37, 29, 30 | 30 see ahead, peak 44 |

- `Pose::startAnim` refuses until the clip of the same layer has finished playing and allows interruption. `T_STUMBLEB`  0,5 ends at 720 ms, and the first attempt of the second cycle ends at 700 ms.
- `Npc::tickMeleeStunLook` after the failure, he gave the person a `meleeStunBeat=true`, and the second attempt was not. The beast was not flagged after the refusal.

**Waiting for clips.** From rest, the first bar leads the target to 43–48 cm, the second returns to 30 cm. The result is on 13–18 cm further from the stunned than it stood. The second bar adds no more than 30 cm (44 cm in peak) to the convergence, so it does not explain 157 cm duels of 002.

## Approach

Man like a beast: if `setAnimAngGet(Anim::StumbleA)` refuses, no flag is placed, the attempt is repeated in the next tick. The second bar starts in the tick when the first has finished playing.

## Acceptance

- `knockdown-drift`: the second clip in 10 from 10 samples.
- Drift to stunned at 1000 and 1500 ms and gain from 700 to 1500 ms — in the report. Waiting - about +30 cm to it in the second stroke.
- View - by video [`melee-stun-posture-look`](../../../scripts/bench/melee-stun-posture-look.bench), 1H and 2H. The second bar should read as "caught the balance": without a jerk at the attacker, without slipping the feet, the weapon is lowered.
- The user decides: leave the step forward with the root, play it on the spot or remove the second bar.

## Result

### drift, `knockdown-drift`

Same test bench as in #761: 5 flat-sample 5 duel-side 002, stun hero from rest, slices every 100 ms. Run on Ryzen `20261102T163155Z-drift`, code 0, 170 from 170 slices. Plus, moving to the hero, counting down from the stun point. Median, see; sample-scattering:

| Group | Second clip | 700 ms | 1000 ms | 1500 ms | Growth 700→1500 | Peak growth | To the hero: kickoff → 1500 ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| Exactly, until it's edited (#761) | 0/5 | −47,9 | −47,9 | −47,9 | 0 | 0 | 120 → 168 |
| Exactly | 5/5 | −47,9 | −16,2 | −21,6 | +26,4 | +31,7 | 120 → 142 |
| Slope of duel, before editing (#761) | 0/5 | −17,6 | −17,6 | −17,6 | 0 | 0 | 117 → 135 |
| Slope of duel | 5/5 | −17,6 | +21,9 | +27,3 | +44,9 | +44,9 | 117 → 90 |

- The second clip in each sample is first seen on the cut 800 ms, on 1300 ms it is still going, on 1400 ms — `S_RUN`. Stunning ends in 1500 ms.
- No Slip and Flight: `slide` and `in_air` — 0 from 170 slices.
- On the slope of the second bar goes downhill (height −33 cm per clock) and passes 45 cm, more clip (30 cm): the reverse part of the clip, 44 → 30 cm, there did not play. The target ends at 27 cm closer to the hero than it stood.

### Type, `melee-stun-posture-look`

A one-handed bandit attacks the hero and loses his balance (`stun ... posture`), the camera on the side follows him. Run on Ryzen `20261102T163357Z-look`, code 0. The `posture-2h` segment was again taken out by a one-handed (in `S_1HATTACK`, `S_1HRUN`) and repeats `posture-1h`: −41,5 / +39,2 cm vs −41,7 / +39,4 cm.

| Time | Root to hero, see | clip |
|---|---:|---|
| 700 ms | −41,7 | `T_STUMBLEB` |
| 1000 ms | −1,5 | `T_STUMBLE` |
| 1500 ms | −2,3 | `S_1HRUN` |

Half-speed clip - [`posture-1h-half-speed.mp4`](posture-1h-half-speed.mp4), frames via 100 ms — [`posture-1h-strip.jpg`](posture-1h-strip.jpg).

What you see on the clip:
- 0–300 ms: body thrown back, sword hand thrown behind head. 400–700 ms: body settled, legs wide, sword lowered.
- Changing the clip to 700–767 ms without jumping pose: mixing 0,1 s
- 800–1300 ms: Two short steps forward, body slightly tilted, sword hanging at the thigh, free hand swaying. Reads as "caught balance," no jerk at attacker. The feet are placed on the steps of the clip, no slide is visible.
- 1400–1500 prank; after the end of the stunning, the bandit raises his sword and beats.

Limitation: The camera test bench follows the bandit, so the root path on the ground in the clip is only visible from the distance to the hero. The path itself - in the tables above.

### Coming together in duel 002

The 002 duel was edited, the second bar did not play in it. Its convergence on 157 cm is not explained to them, the cause is still not found. With editing at the same point, the second bar will add to the convergence of about 45 cm and leave the target in 90 cm from the stunner, if it is standing.

### User decision

2026-11-02: a step forward leave as is, with the root of the clip to the stunned. Options to "limit to the stun point" and "remove the second bar" rejected. The target after the stunning remains within reach of a heavy blow. Ragdoll's birth close to the attacker closes the defense from #761.

### Raw and repeat

Raw materials: `/mnt/shared/gothic-ai/stun-second-beat/20261102T163155Z-drift/` and `.../20261102T163357Z-look/`. The runs were run with the base `032e902a…`: the index base Ryzen `~/gothic-ai/game-base.json` looks at `0c959283…` of the previous format of import, and the game from this branch with it does not start. S #780 `ryzen_game.py` choose the appropriate format, and `export` below is no longer needed.

```bash
export JIVAT_BASE_FINGERPRINT=032e902aee6fef6ccc54fd01fdc4f018e0a2cb80ed470cdae2e79d5ee150b14b
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN RAGDOLL_BIRTH_GUARD=1 GOTHIC_AI=0 JIVAT_BODY_TRACE=1 JIVAT_PHYSICS_THREADS=0 scripts/bench.sh knockdown-drift "$PWD/.bench/stun-second-beat/drift"
python3 reports/physics/2026-11-02-knockdown-launch/analyze.py --drift "$PWD/.bench/stun-second-beat/drift"
BENCH_HOST=ryzen WORLD=NEWWORLD.ZEN GOTHIC_AI=0 JIVAT_BODY_TRACE=1 scripts/bench.sh melee-stun-posture-look "$PWD/.bench/stun-second-beat/look"
```
