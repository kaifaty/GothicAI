# Balance of animals in size — 2026-11-01

Second half of the step 4 [carry-over NRFTW](../../Боёвка%20No%20Rest%20for%20the%20Wicked%20на%20рельсах%20Готики.md). First part: `bd78d042c`, then preparation of the snapper `8b9cfbfc9`; continuation punched man-made: `ced707111`. The goal is to test the mechanics, without the duel matrix and balance settings.

`[GAME] melee_beast_poise=1` it is effective at `melee_posture=1` and `melee_stagger=1`. The Beast is `isMonster()` without active weapons. Final `physicsMass()` defines the class <55 small [55, 300) medium, ≥300 huge. The small one retains the former flinch. The medium and the huge keep the attack started completely. The full scale of small and medium is zeroed and stunned standing at 1500 ms; the man's blow on the stunned gets ×1,5. A huge scale doesn't hoard. No animals knockdown. Beast strikes also accumulate a scale for the person and hero by the mass of the attacker: details and verification of the continuation below. Endurance hasn't changed. The kind of stunning remains Claude;  `meleeStunLook` adds only early output for non-humans.

## Masses

The list is derived from the G2NR DAT (74 648 characters installed 216 instances with `MST_DEFAULT`, additionally StoneGuardian) and references to MDS in `_work/Data/Anims`: 39 basic MDS. `Skeleton::name()` retains the name of the downloaded MDS; the base model is used by the base model. The catalog also has a family version of `Dragon_Rock` without a direct link to the instance. Names are compared without registering.

The table operates without a flag and also changes the mass of corpses. These are base kgs and classes at unit scale: the existing `absdet(scale)` volume multiplier is applied after the table and can change the class.

| Model | Kg | Class class | It was, kg |
|---|---:|---|---:|
| Alligator | 250 | middle-class | 75 |
| Blattcrawler | 80 | middle-class | 75 |
| Bloodfly | 5 | petty | 75 |
| Crawler | 120 | middle-class | 75 |
| Demon | 200 | middle-class | 75 |
| Draconian | 100 | middle-class | 75 |
| Dragon | 2000 | huge | 75 |
| DragonSnapper | 120 | middle-class | 90 |
| FireShadow | 250 | middle-class | 75 |
| Giant_Bug | 5 | petty | 75 |
| Giant_Rat | 10 | petty | 75 |
| Gobbo | 18 | petty | 18 |
| Golem | 500 | huge | 75 |
| Harpie | 40 | petty | 75 |
| HumanS (superimposed) | 75 | middle-class | 75 |
| Irrlicht | 1 | petty | 75 |
| Keiler | 100 | middle-class | 75 |
| Lurker | 80 | middle-class | 80 |
| Meatbug | 0,5 | petty | 75 |
| Molerat | 30 | petty | 30 |
| Orc | 150 | middle-class | 150 |
| Razor | 75 | middle-class | 75 |
| Scavenger | 45 | petty | 45 |
| ScavengerGL | 45 | petty | 45 |
| Shadow | 250 | middle-class | 75 |
| Sheep | 50 | petty | 75 |
| Snapper | 90 | middle-class | 90 |
| StoneGuardian | 500 | huge | 75 |
| StonePuma | 80 | middle-class | 75 |
| SwampDrone | 10 | petty | 75 |
| SwampGolem | 500 | huge | 75 |
| SwampRat | 15 | petty | 75 |
| SwampZombie | 75 | middle-class | 75 |
| Swampshark | 300 | huge | 75 |
| Swarm | 1 | petty | 75 |
| Troll | 600 | huge | 600 |
| Waran | 80 | middle-class | 75 |
| Wolf | 40 | petty | 40 |
| Zombie | 75 | middle-class | 75 |
| Dragon_Rock (family-style) | 2000 | huge | 75 |

Overlays `Firewaran`, `Orcbiter`, `Golem_Firegolem` and `Golem_Icegolem` use Waran (80), Scavenger (45) and Golem (500). For the direct name Orcbiter also corrected the previous match with the Orc (150 → 45); mass Scavenger-skeleton Orcbiter remains 45. Previous Warg (60), Skeleton (45) and ShadowBeast (250), which are not separate basic MDS list.

 26 basic models have changed: Alligator, Blattcrawler, Bloodfly, Crawler, Demon, Draconian, Dragon, DragonSnapper, FireShadow, Giant_Bug, Giant_Rat, Golem, Harpie, Irrlicht, Keiler, Meatbug, Shadow, Sheep, StoneGuardian, StonePuma, SwampDrone, SwampGolem, SwampRat, Swampshark, Swarm, Waran;  Dragon_Rock and Altered Families. Armed Orcs and Skeletons No New Rules of Balance.

The values from the brief are kept exactly. The rest - game scores on the animal of a comparable body, without selection according to the results of the battle: alligator 250; dragon 80;  80–120 pig/boar for the Keiler/Crawler/Blattcrawler; gorilla 200 for Demon;  75–100 man for Zombie/Draconian; rhino 2000 for Dragon; ostrich 120 for DragonSnapper; cashier 40 for Harpie; goose/swan 5–10 for Bloodfly/SwampDrone; turtle 5 for Giant_Bug; rodent 10–15 for Giant_Rat/SwampRat; cancer 0,5 for Meatbug; sheep 50; kou 80; seal 300 for Swampshark.  Irrlicht/Swarm lungs received 1 kg over small bird; stone and fire family variants inherit the mass of the base beast/golem. Guidelines: Smithsonian — [komodo dragon](https://www.nationalzoo.si.edu/animals/komodo-dragon), [gorilla](https://www.nationalzoo.si.edu/animals/western-lowland-gorilla), [alligator](https://nationalzoo.si.edu/animals/american-alligator), [porcupine](https://www.nationalzoo.si.edu/animals/north-american-porcupine).

## Checks of the first part

- `cmake --build Jivat/build --target gothic-physics-contract` — exit 0; `Jivat/build/jivat/gothic-physics-contract` — exit 0, `Physics contracts passed`, first attempt. The existing contract has been added to the 54,9 / 55 / 299,9 / 300, prohibition of accumulation of huge, Shadow 250 and Golem 500 without register.
- `CMAKE_BUILD_PARALLEL_LEVEL=6 scripts/build-engine.sh` — exit 0, first-assembly.
- `bash -n scripts/bench.sh scripts/ryzen.sh`, `git diff --check` — exit 0.
-  `scripts/bench/melee-beast-poise.bench`, Mac, ON/OFF – both exit 0, team errors 0. By 3 segment, 481 recorded frame (101 + 249 + 131), 40 human hits on animals. Local Journals, not included in git: [ON](../../../.bench/beast-poise-on-ready/) and [OFF](../../../.bench/beast-poise-off-ready/).

```sh
BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 MELEE_POSTURE=1 MELEE_STAGGER=1 \
  MELEE_BEAST_POISE=1 JIVAT_BODY_TRACE=1 \
  scripts/bench.sh melee-beast-poise "$PWD/.bench/beast-poise-on-ready"
# Repeat the same command with MELEE_BEAST_POISE=0 catalogue beast-poise-off-ready.
```

| Measurement | ON | OFF |
|---|---:|---:|
| Time of the game | 20 s | 19 s |
| Events / `body_combat` | 2871 / 2723 | 2924 / 2769 |
| Wolf: hits (16 `strike` + 1 real 1H) | 17 | 17 |
| Wolf: `T_STUMBLEB` after `strike` | 16/16 | 16/16 |
| Wolf: `stun_start posture` from scale | 1 | 0 |
| Wolf: hits from `stun_bonus=1.5` | 13 | 0 |
| Wolf: Real contact blade, damage / `stun_bonus` | 8 / 1,5 | 5 / 1 |
| Snapper: human hits | 7 | 7 |
| Snapper: `super_armor`, `size_class=medium` | 6 | 0 |
| Snapper: straight `stun ... posture` | 1 × 1500 ms | refusal |
| Snapper: Solutions native FAI | 10 | 15 |
| Snapper bites, total damage to the hero | 3 / 180 HP | 5 / 300 HP |
| Troll: hits / maximum scale | 16 / 0 | 16 / no-fly |
| Troll: `stun_start`, straight `stun ... posture` | 0 / refusal | 0 / refusal |
| Knockdowns of animals | 0 | 0 |

All times further - `t_game` in MS. Wolf: 0 → 27,832 → 55,664 → 83,496 → 0,  1901–3401 stunning (exactly 1500), the subsequent hits inside the window keep the scale 0. `melee-posture.jsonl`: 40 `hit`  1 `stagger`, each event of the beast has a `target_kind="beast"` and `size_class`; knockdown 0. There is no scale of animals in OFF events.

Snapper started native `S_FISTATTACK` via `do_attack` in 6267 in both modes. At ON, six hits in 6401–6901 saved that animation and queue; first bite in 6601 removed 60 HP. The scale has grown to 74,219. In OFF, the first hit on 6401 replaced the same attack with a new one `T_STUMBLEB`; the bite of this attack did not reach the hero, the next attack began in 7067 and hit the hero 7401.

Direct stun ON: 8401–9901 (1500 ms), extra kick in 8501 has a 1,5 bonus and scale 0. Inside the window of launched attacks and hits of a snapper 0; 44 the next step of the movement until the end of the stunning is used `WaitMove`. After the end of native, the fight continued: bites in 10267 and 12834, first via 366 ms. OFF direct stunning is denied, bites in 7401, 8401, 9501, 10501 and 13067. It's a mechanical smock, not a balance score.

## Preparation of the test bench

Two preliminary ON runs (`.bench/beast-poise-on`, `.bench/beast-poise-on-native`) were completed by exit 0, but not checked for bite: in each 0 solution, FAI and 0 bites. In the first forced `ani` was launched with `BS_STAND`; in the second state change interfered with `AI_REMOVEWEAPON` left by the human team's `ZS_ATTACK_END`  `fight`. Snapper with Fist can't complete this command and `ZS_MM_ATTACK` stayed `waiting_for_state`. The reason is disassembled by DAT and queue, the game code has not changed. The final test bench after the goal setting clears the remainder twice through `freeze`, starts `ZS_MM_ATTACK` and removes external control. Valid preparation confirmed by `native_choice`, `do_attack`, `S_FISTATTACK` and real damage in both final runs. These two runs are about debugging preparation, not about trying to make mechanics with proper preparation.

## The impact of animals on man - continuation

Behind the same flag `melee_beast_poise`, an unarmed beast hitting a person receives an impulse `min(60, 0,1 × physicsMass() × 5)` N·s horizontally from the beast to the target. `MeleeImpact::beastImpulse` gives the wolf 40 kg 20 N·s snapper 90 kg 45 N·s, darkoris 250 kg 60 N·s. In `beastSkillThresholdScale`, the attacker's side is equal to the 1; the former talent of the purpose, armor and mass of man remain. With the talent of the goal 0 multiplier 0,96, therefore, for the purpose 75 kg 60 N·s give the 52,0833 scale (≥40), and 45 N·s — 39,0625 (<40).

Full scale stuns man on 1500 ms. Bite on the stunned get ×1,5; only an increase of ≥40 makes the bite heavy and drops the target with the cause `heavy_on_staggered`, `heavy=posture`. Two-handed weapons and vertical speed are not applied to the bite.  `FLY` strikes pass the previous throw without accumulating the scale; unarmed animals cannot be blocked. Old `Npc::meleeImpulse` left for previous body reaction; the new vector is used internally `applyMeleePosture`. Fighting people among themselves, parrying, endurance, armed orcs / skeletons and P30 unchanged.

Re-checking of current implementation:

- `CMAKE_BUILD_PARALLEL_LEVEL=6 cmake --build Jivat/build --target gothic-physics-contract`  `Jivat/build/jivat/gothic-physics-contract` — exit 0 on first attempt. Added three pulse values, neutral multiplier for the talent of the target 0/100 and the boundary of the severe bite 60/45 N·s.
- `CMAKE_BUILD_PARALLEL_LEVEL=6 scripts/build-engine.sh` — exit 0 first-time.
- The same local test bench is supplemented by the `beast-hits-human` (segment g). ON and OFF – exit 0 on first try, team errors 0.  4 segment and 791 recorded frame: the former 481 + new segment 310. Local Journals: [ON](../../../.bench/beast-bite-on/) and [OFF](../../../.bench/beast-bite-off/).

```sh
BENCH_HOST=local WORLD=NEWWORLD.ZEN NO_BUILD=1 MELEE_POSTURE=1 MELEE_STAGGER=1 \
  MELEE_BEAST_POISE=1 JIVAT_BODY_TRACE=1 \
  scripts/bench.sh melee-beast-poise "$PWD/.bench/beast-bite-on"
# Repeat MELEE_BEAST_POISE=0 catalogue beast-bite-off.
```

Before the new segment, the environment is cleared, the previous stunning and four-second limit of the scale are waited out (8 s), the hero is disarmed and receives the 100000 HP. The wolf plays his native `ZS_MM_ATTACK`/`fight_tactic`Two real bites, then ten `strike player WOLF` filling the scale through the same damage path.  `strike player SHADOWBEAST` checks for a heavy bite inside the stunner. The strength and talent of the attacker were not selected; the hero keeps his parameters. Actual target multipliers from the magazine: 1,032 talent, armor 1,0.

| Measurement | ON | OFF |
|---|---:|---:|
| Time of the whole game | 45 s | 42 s |
| Events / `body_combat` in its entirety | 4548 / 4264 | 4923 / 4632 |
| New segment: developments / `body_combat` | 1557 / 1474 | 1879 / 1796 |
| Wolf: real bites + `strike` | 2 + 10 | 2 + 10 |
| Wolf: momentum | 20 Nh | scale not maintained |
| Wolf: `stun_start posture` in the hero | 1,  7 hit | 0 |
| Wolf: hits from `stun_bonus=1.5` | 5 | 0 |
| Wolf: Total damage in the segment | 435 HP | 360 HP |
| Mrakoris: hits/impulse | 1 / 60 Nh | 1 / scale not maintained |
| Mrakoris: Damage / `stun_bonus` | 225 HP / 1,5 | 150 HP / 1 |
| Knockdown hero `heavy_on_staggered`, `heavy=posture` | 1 | 0 |
| HP post-bite | 99340 | 99490 |
| Hero: Death/Unconsciousness | 0 / 0 | 0 / 0 |

Two real wolf bites in both modes occurred on `t_game=28267` and `29134`, animation `S_FISTATTACK`, and the following are the two 30 HP. At ON, seven hits gave the scale 0 → 16,14987 → 32,29974 → 48,44962 → 64,59949 → 80,74936 → 96,89923 → 0. Stunning started in 29667 s `reason=posture` attacking WOLF, duration 1500 ms. Five subsequent wolf bites inside the stunner have a 1,5 bonus and leave the scale 0.

Mrakoris hit 29901, via 234 ms after start of stunning. Journal: `attacker_kind=beast`, `beast_mass=250`, `size_class=medium`, 59,999996 pulse N·s, `knockdown=true`; A separate knockdown event has `cause=heavy_on_staggered`, `heavy=posture`. `stun_end` got `reason=knockdown`. `knockdown_health` retain 99340 → 99340 HP, `unconscious=false`: knockdown of health does not remove. The climb started in 31734 via 1833 ms (`forced=false`), concluded in 35167; duration of 3433 ms rise, no NPC return to anchor.

The entire run contains 56 `hit` scale: 40 human strikes on animals  16 of the animal by hero (3 of the snapper in the former segment and 13 in the new one). All right 16 brute-force `attacker_kind=beast`, `beast_mass` and attacking class; 40/90/250 kg give 20/45/60 N·s. In OFF `melee-posture.jsonl` is not created: with the same composition of hits scale from animals does not grow, stuns and knockdowns are not. In the previous segments of ON retained stun wolf, six `super_armor` snapper and zero scale troll.

Additional preparatory runs were not required in the continuation. The duel matrix didn't start; balance sheet numbers are not selected.

## The sight of stunning

Made on the beast's own animations, in two strokes, like humans (`Npc::meleeStunLook`, `tickMeleeStunLook`). First bar `T_STUMBLEB`, stretched to about 700 ms (speed = length/ 700no lower 0,5); head and body give way from impact through `Flinch`. The second is `T_STUMBLE` to the end of the stunning at the rate of the rest of time.

The beast does not interrupt its recoiling (`canInterrupt` is false, and `interrupt()` does not remove the `BS_STUMBLE` layer). The first version put the second bar exactly on 700 ms: the launch refused, and the beast stood in a battle stand. Now the second bar tries to start each tick and begins as soon as the first has finished playing.

Test setup [`melee-beast-stun-look`](../../../scripts/bench/melee-beast-stun-look.bench), Mac:

| Beast | First bar | Second bar | The shift from hero, (see max. back → end) |
|---|---|---|---|
| Wolf | `T_STUMBLEB` 600 ms × 0,86 = 700 | `T_STUMBLE` 840 ms × 1,0 | +134 → −81 |
| Snapper | `T_STUMBLEB` 640 ms × 0,91 = 700 | `T_STUMBLE` 640 ms × 0,84 | +110 → −87 |
| Mrakoris | `T_STUMBLEB` 640 ms × 0,91 = 700 | `T_STUMBLE` 640 ms × 0,83 | +70 → −8 |

In the footage, the beast twitches back, head and body from impact. From the second bar, he pecks his head first to the ground, to 900 ms, the snapper almost falls down his face. Stunning ends about a meter from the attacker, exposed to attack. The scene stands in the shade of a tree, the footage is dark;  `cam two` camera at the dark color on the first and last frame comes for the beast.
