# Backstroke is a step 5 NRFTW

2026-11-01. The mechanics and switches are checked for Mac; the balance was not adjusted, the matrix of duels was not launched.

## Result

`[GAME] melee_backstab=1` default: A person with Fist/1H/2H inflicts ×3 of final damage from behind on the stunned without talent or on the one who does not notice it with the help of the scissor `TALENT_SNEAK>0`. Sleeping with talent is allowed either side. A huge beast — ×1,5. The bonus replaces ×1,5 stunners; HP, KO and death goes the same way as Gothic.

The net rules are in `common/game/meleeimpact.*`, the state and application are in `Npc`. Awareness is stored separately for each attacker on 10000 ms, checked before the perception of damage and updated with successful hits if the vulnerability does not work. Memory is temporary, not added to the save. Sleep does not cancel the memory of a recent hit. The switch is independent of `melee_stagger`; the conditions of the stunning remain the same.

## Stand and damage

[`melee-backstab.bench`](../../../scripts/bench/melee-backstab.bench), `NEWWORLD.ZEN`, seed 73013 before each test stroke. Hero: 100 power, one-handed `ITMW_1H_COMMON_01`; sneaking talent switches on occasion. Each target is inserted again, frozen by external control and received by the 100000 HP. `watch` + `place` they use one specific purpose; `pair` confirm. Sleep is a regular `ZS_MAGICSLEEP` before hitting; the training deliberately does not wait for his animation. `stun ... posture` uses existing game-based stunner input.

Numbers – loss of HP, which coincides with the `damage.net`. The eight major hits pass through normal `strike → takeDamage`, without geometrical impact `meleeScale`; a separate real swing below checks the path of the blade. Both final launches ended with exit 0 per 11 with each, by 57 frame recording metrics.

| Chance | ON, HP | OFF, HP | ON `backstab_mult` | ON `stun_bonus` | View on |
|---|---:|---:|---:|---:|---|
| A: Bandit from behind, 1 talent, not in combat | 33 | 11 | 3 | 1 | `unaware` |
| B: Bandit from behind, talent 0 | 11 | 11 | 1 | 1 | — |
| C: front-line thug, talent 1 | 11 | 11 | 1 | 1 | — |
| D: Sleeping in front, talent 1 | 33 | 11 | 3 | 1 | `sleeping` |
| E: `posture` at the back, talent 0 | 33 | 17 | 3 | 1 | `stunned` |
| D: `posture` front, talent 0 | 17 | 17 | 1 | 1,5 | — |
| e immediate second impact after a | 11 | 11 | 1 | 1 | — |
| troll from behind, talent 1 | 8 | 5 | 1,5 | 1 | `unaware` |

In all eight cases, OFF `backstab_mult=1`; the previous `stun_bonus=1,5` remains at both strokes on the stunned.  HP is rounded once after the multipliers: `lround(11 × 1,5)=17`, `lround(5 × 1,5)=8`. Therefore, the HP loss ratio for low baseline damage differs from the exact coefficient.

True `T_1HATTACKL`: The blade hit the forearm with the same point, speed, fraction of length and surface angle in the ON/OFF. `meleeScale=0,5`, `backstab_mult=3/1`, `stun_bonus=1/1`, loss HP **17/6**: `lround(11 × 0,5 × 3)` / `lround(11 × 0,5)`. Angle from the back of 179,080719°, view `unaware`. The field is in `physical.targets` magazine blade and in `defence_result`.

Marvin `toggle melee_backstab` inverts mode without restart: a separate fresh bandit from the back received **11** HP in ON-run after switching off and **33** in OFF-run after turning on. At the end, the test bench returns the original value.

## Journal and heroic deed

 `JIVAT_BODY_TRACE=1` saves the previous event envelope:

```json
{"kind":"body_combat","phase":"backstab","backstab":{"kind":"sleeping","angle_deg":0,"sneak_talent":1,"mult":3}}
```

 `backstab` object is required so that the impact field does not overlap the top `kind` of the journal. He gave five events: a, d, d from behind, and a real swing. OFF gave one event only after explicit inclusion Marvin. Checked all **20 damage strings, 20 `defence_result`, 6 events `backstab` and 2 blade recordings**. In all cases, the loss of HP coincided with the `net`; the targets remained alive, without `down`.

The code tested the previous path: `Npc::takeDamage` calculates the ratio to `HeroDeed::capture(other,"attack",this)`, then transmits the same picture to `PERC_ASSESSDAMAGE`, takes HP and sends it to the computer `PERC_ASSESSOTHERSDAMAGE`; `WorldObjects` drop-in `Gothic::onHeroDeed`, `AiBridge::Impl::onHeroDeed` sends out `hero_deed` victim. No new channel. In Smoak, the bridge is off (`GOTHIC_AI=0`), so it's a path check by code, without server-side crime logging.

## Testing and repetition

- `cmake --build Jivat/build --target gothic-physics-contract && Jivat/build/jivat/gothic-physics-contract` — exit 0; added 16 checks 119,9°/120Talent/sleep/stupidity, awareness 9900/10000 ms, x3/×1,5 huge and replacing the stun bonus.
- `scripts/build-engine.sh` — exit 0; final contract repeated after editing the journal format, exit 0.
- `python3 scripts/check.py run` — 38 + 137 + 2 = **177 passed**, still **124 subtests passed**, exit 0.
- `bash -n scripts/bench.sh scripts/ryzen.sh`, `git diff --check` — exit 0.

For repetition, `BACKSTAB_BASE` indicates a ready base. The explicit path used to bypass the re-copying of the database to the network storage:

```bash
BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 GOTHIC_AI=0 \
  JIVAT_BASE="$BACKSTAB_BASE" JIVAT_BODY_TRACE=1 \
  MELEE_STAGGER=1 MELEE_BACKSTAB=1 \
  scripts/bench.sh melee-backstab "$PWD/.bench/melee-backstab-on-2"
BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 GOTHIC_AI=0 \
  JIVAT_BASE="$BACKSTAB_BASE" JIVAT_BODY_TRACE=1 \
  MELEE_STAGGER=1 MELEE_BACKSTAB=0 \
  scripts/bench.sh melee-backstab "$PWD/.bench/melee-backstab-off"
```

Local raw data: `.bench/melee-backstab-on-2/` and `.bench/melee-backstab-off/` — `events.jsonl`, `game.log`, `run/melee-blade-shadow.jsonl`. They're not added to git.

Before the final pair, one base preparer was stopped manually through approximately 150 s (exit 143, the game has not yet started): he copied the finished local base to the base NAS. The first diagnostic ON run ended with exit 0, but was not suitable for reception `near` chose the first eponymous NPC in the whole world, while `put`/`strike` worked with the nearest. This is corrected in the preparation of the test bench through `watch` + `place`; final ON/OFF performed once after correction, failures of mechanics with proper preparation — 0.
