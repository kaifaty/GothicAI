# Damage to living physical bodies - stage 8step 4

## How it works now

Acceptance by the user from 2026-11-01 is performed: **11/11 cases ON, 11/11 OFF**, 32 native duels per mode, one Mac pair and four native contracts on the final code.

- `[GAME] body_impact_damage=1` default. Shutdown: `=0`, Marvin `toggle body_impact_damage`, `BODY_IMPACT_DAMAGE=0` in `scripts/bench.sh` / `scripts/ryzen.sh`.
- Physical ragdoll takes into account the pelvis, spine and head. Limbs excluded. Contacts with `C_Landscape`, `C_Object`, and `C_MovableVob` give the normal relative speed component at the point of contact before the decision is made Jolt.
- The cast of the standing NPC spell remains animated. His capsule impact and existing landing use one window with ragdoll: 300 ms on NPC, one damage on top speed. When the vanilla `emitSoundSVM("SVM_%d_AARGH")` and `clearState(true)` are performed immediately after the previous check HP; only change is postponed in the window HP. For moving furniture, the speed of the point of its surface is taken into account.
- Damage counts unchanged `DamageCalculator::damageFall`: Guild, `falldown_height`, `falldown_damage`, `PROT_FALL`.  `.12` Ragdoll Attenuation, Integrators, Balance and Weapons Damage Haven't Changed. Ordinary animated falls keep the old path.
- Deafened, Dead and `IMMORTAL` excluded. The culprit is the source of the triggering push, saved by a weak link. Death exposes `lastHit/currentOther` and goes through a normal change of HP, `PERC_ASSESSMURDER` and deed `murder`. New non-lethal capsule and ragdoll contacts don't add AI response or perception.

Modules: `common/physics/{collisionworld,dynamicworld,ragdoll}.*`, `common/world/objects/npc.*`, `common/game/movealgo.cpp`. Stand - [`body-impact.bench`](../../../scripts/bench/body-impact.bench), contract — `gothic-physics-contract`.

## Falls in 2, 5 and 10 m

Decision of the leading session (Claude): **body speed ±10% from `sqrt(2gh)`**, damage - measured speed. HP ragdoll and animated NPC are given a number of references, without the parity threshold.

Both men are `BAU_904_BAUER`, 8, 75 kg, 500 threshold see 20 HP/m, `PROT_FALL=0`. Real knockdown is created through damage/equilibrium; after subsidence, the body rises to a given height with zero initial speeds. Control slowly descends from the same height. Support - flat native static geometry of the test bench. Quest return is turned off only in preparation and restored during cleaning.

| Height, m | Contact of the hull, m/s | `sqrt(2gh)`, m/s | Deviation | HP ragdoll | HP animated | HP ragdoll |
|---|---:|---:|---:|---:|---:|---:|
| 2 | 6.124722 | 6.260991 | 2.176% | 0 | 0 | 0 |
| 5 | 9.518928 | 9.899495 | 3.844% | 0 | 7 | 0 |
| 10 | 13.240813 | 14.000000 | 5.423% | 78 | 113 | 0 |

At 10 m, the equivalent height of the measured speed is 8,9446 m, the vanilla formula gives 78 HP.  `.12` resistance maintained.

## Walls and lethal attribution

Every case is the same live knockdown. The test bench separately writes the launch speed and the measured contact speed. Initial impulse compensates only for the first step of the regular attenuation: `v_launch = v_contact / (1 - .12/120)`. This provides the required 6/10/14 m/s in contact; engine parameters do not change. Check the stop in front of the wall and the deviation of speed is no more 1%.

| In contact, m/s | Launch, m/s | Measured, m/s | HP ON/formula | HP OFF | The culprit is a hero |
|---|---:|---:|---:|---:|---|
| 6 | 6.006006 | 6.000000 | 0 / 0 | 0 | yes |
| 10 | 10.010010 | 10.000000 | 2 / 2 | 0 | yes |
| 14 | 14.014014 | 14.000000 | 100 / 100 | 0 | yes |

Fatal: **14 m/s**, HP **20 → 0**, estimated damage to 100, actual withdrawal HP 20. The killer and the culprit is a hero; received **1  `murder`, 1 perception of murder, 1 new death**. OFF: **20 → 20**, new deaths, deeds and perceptions — 0.

## The real fist of wind: a capsule

The hero really does equip and apply WindFist. Target: ordinary `GOBBO_GREEN`, full-time **18 kg**, 19 Guild, scale 1; distance to 230 hero cm, to the wall of 80 cm. High HP training allows you to survive direct damage spells. Mass, guild and power of spells do not change. For a person 75 kg, the standard horizontal impulse does not reach the threshold of falling 5 m, so a positive case uses the monster provided by the brief.

ON: normal speed capsule **18.878567 m/s**, **131 HP** from `spell_capsule`, the culprit is the hero. Late landing, more 59 HP; two applications separated by 334 ms, outside of one window. Sum of body common window events - 190 HP: new 131 capsule impact and existing landing 59. Direct damage to the spell - 30 HP, total removed 220 HP.

OFF: `capsule_wall_damage=0`, `body_damage=0`. The previous 30 HP spells and 59 HP vanilla landings remain  89 HP, as required by the old path. The test bench checks the damage of the capsule separately from the landing.

 F1 Test: Repeated full test bench yields **11/11 ON and 11/11 OFF**, 0 code for both launches. The time track after vanilla sound calls and `clearState(true)` recorded **one-way reaction of the landing experience** in both modes, in the same mode `t_game=34901`; AI status cleared, estimated landing damage 59 HP. In ON, the change in HP occurred through 300 ms, in `t_game=35201`; the damage to the capsule remained 131 HP, the final HP ON/OFF — 49780/49911 from the 50000. Track removed before final assembly and four contracts. Data: `.bench/body-impact/f1-trace-{on,off}/`.

## Exceptions from height 10 m

| State | HP ON | HP OFF | New deaths in surveillance |
|---|---:|---:|---:|
| `unconscious` | 1 → 1 | 1 → 1 | 0 |
| `dead` | 0 → 0 | 0 → 0 | 0 |
| `immortal` | 50000 → 50000 | 50000 → 50000 | 0 |

Dead body prepared before observation; his initial death is not considered new. Acts and Perceptions of Murder in All Excepted Cases — 0. All of them **11 in cases of OFF added damage — 0**; animated control falls remain vanilla.

## Common fight: 32 ON vs 32 OFF

Used standard `BodyArena::native_duel` balance scores: 16 single-handed and 16 two-handed duels, seed 100000–100031, identical initial profiles and isolated RNG. The `body-impact duel <seed> <1h|2h>` command is calling for the same native setup; model and controlled impacts are not used. Launching `scripts/bench.sh` on Ryzen via `gq`.

| Weapons | Duels for the regime | Main side wins ON/OFF | ON/OFF defeats | Average time ON/OFF, with |
|---|---:|---:|---:|---:|
| 1h | 16 | 11 / 11 | 5 / 5 | 16,670813 / 16,670813 |
| 2h | 16 | 8 / 8 | 8 / 8 | 12,243750 / 12,243750 |

Differences in outcomes – **0/32**, maximum difference in duration of paired duels – **0 ms**, timeouts — 0. Knockdowns: **2 ON / 2 OFF**, seed 100017 and 100024. Zero damage — **2/2 (100%)**. When ON recorded 11 events damage from contact, all zero; FF event 0.

All events ON below; `t_game` — playtime. Seed the identifiers are taken from the current `body_impact_duel_start` as the identifiers of the observation change as the duel progresses.

| Seed | `t_game` | Body | Maximum window speed, m/s | HP |
|---|---:|---|---:|---:|
| 100017 | 291134 | `PAL_255_RITTER` | 4.202308 | 0 |
| 100017 | 291434 | `PAL_255_RITTER` | 0.327863 | 0 |
| 100017 | 291734 | `PAL_255_RITTER` | 0.137478 | 0 |
| 100017 | 292034 | `PAL_255_RITTER` | 0.080103 | 0 |
| 100017 | 292334 | `PAL_255_RITTER` | 0.082746 | 0 |
| 100017 | 292634 | `PAL_255_RITTER` | 0.083299 | 0 |
| 100024 | 375734 | `BDT_1003_BANDIT_M` | 3.395127 | 0 |
| 100024 | 376034 | `BDT_1003_BANDIT_M` | 0.378541 | 0 |
| 100024 | 376334 | `BDT_1003_BANDIT_M` | 0.085440 | 0 |
| 100024 | 376634 | `BDT_1003_BANDIT_M` | 0.082225 | 0 |
| 100024 | 376934 | `BDT_1003_BANDIT_M` | 0.081118 | 0 |

## Price for Mac

One pair of OFF → ON, the same binary, six native `melee-physics ... game` / `brawl` fighters, on 30 game seconds and 900 countdowns `ph_ms`. It's the existing time counter of native physics; the capacity of the test bench is not given as a normal FPS. There were no live knockdowns in the window; functional contacts checked by the numerical test bench above.

Before OFF: `uptime` **11,12**, before ON **11,25**; after **11,75**. Checked out the absence of someone else `Gothic2Notr`;  `pgrep -fl '[G]othic2Notr'` required is stored in a local journal. To the tolerance expected 361 s; the entire pair ended through 485 with the start of the wait, within 30 minutes.

| Flag | The countdowns | p95 `ph_ms`, ms | Medium, MS |
|---|---:|---:|---:|
| OFF | 900 | 1.685122 | 1.193929 |
| ON | 900 | 1.633042 | 1.178354 |

Δ p95 = **-0.052080 ms**budget **≤ +0,1 ms** done. In the 7777–7921 world of physical bodies. SHA-256 launches: `66b8fdd0073613ed8d3af7ec78cb456cbb47ea4fcfb2c04a1d7c6bddd238d48c`. The pair was made before the F1 correction: after it, the preparation / verification of the numerical test bench and the order of the vanilla landing reactions in the air were changed NPC. The code of native physics has not changed.

## Final checks and reproductions

- Save **on the final code after F1** verification, code 0: `~/.codex/checks/gothic/engine-targets.sh . gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract gothic-placed-items-contract`. Gone **4/4 contract and assembly Mac**. Native body check: 0,734903 cm/ms, gluing 300 ms, limbs, categories, exceptions and OFF.
- Direct selection of `scripts/check.py`: **181 test and 128 sub-cases**, 10 files / 3 group, code 0; the Python/runner files that were related to them were not changed after that.
- `bash -n scripts/bench.sh scripts/ryzen.sh` and `git diff --check`: code 0. `docs/physics.md` unchanged.
- The contract has 11 non-gate diagnostic strings `Compound seam ... FAIL`; final process is over 0. This existing site has not changed.

Main Launch: `WORLD=NEWWORLD.ZEN BODY_IMPACT_DAMAGE=1 scripts/bench.sh body-impact <absolute-output-directory>`, then same launch with `BODY_IMPACT_DAMAGE=0`. Duels: training as `body-arena.bench`, then 32 consecutive commands `body-impact duel`; surroundings `JIVAT_FREEZE_WORLD=1 JIVAT_BODY_SCRIPT_RNG=isolated JIVAT_FOOTIK_WATCHED_ONLY=1 JIVAT_ANIM_SKIP_FAR=1`. Mac: six fighters `melee-physics setup 6 game kinematic 2`, `melee-physics brawl`, `rec ... novideo`, `wait 30000`, `stop`, environment `JIVAT_MELEE_BENCH=fixture JIVAT_RAGDOLL_TRACE=1`.

Local baseline data: `.bench/body-impact/{on-final-4,off-final,duels-on,duels-off,mac-0,mac-1}/`; check-up F1 — `.bench/body-impact/contracts-f1-final.log`. Ryzen-the tracks were archived through `gq` on NAS.  `288c025eee4a271ab0815c62c4c5d2c1cba41050db9f46bd02222884d0e20c1e` base corresponds to importer; total `game-base.json` has not changed.

## Plan and log

2026-11-01: added hull/capsule contacts, common window, exceptions, attribution, flag and native contract. The lead session replaced the HP parity of falls with a ±10% speed test, retaining the attenuation `.12`. In the preparation of the test bench, the orientation of the wall, the duration of the observation of the animated fall and the launch speed to the first step of attenuation were corrected; temporary diagnostics removed. Final ON/OFF, duels, Mac pair and saved check completed. There is no further work on this step.

2026-11-01,  F1 review: Immediate vanilla reactions of the experienced landing are transferred before the branch of the common damage window. New reactions for capsule impacts against the wall and contacts Ragdoll not added.  ON/OFF reruns, temporary reaction check and saved checks on final code passed.
