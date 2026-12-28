# Three test benchs falling on main (2026-11-09)

 `placed-items`, `physics-traces` and `melee-posture-npc` equally fell on the clean `main` 05c2dfaf9 and on the branches
third wave of monoliths (#1057, #1066, #1068). All runs — Ryzen, `BENCH_HOST=ryzen scripts/bench.sh`,
one-on-one. No `WORLD` the test environments start from `save_slot_1.sav` the main checkout (not changed from the 2026-10-11); with
`WORLD=NEWWORLD.ZEN`, like in the reception, the same failure.

| Test setup | Reason | What's the failure | Fixing |
|---|---|---|---|
| `placed-items` (`owned-table`) | game: the target room on the furniture is not defined |  Ryzen has already fallen on the acceptance commite #604; slack-up Mac | `HeroDeed`: room - from the floor of the world under furniture |
| `physics-traces` | test bench: the wall of the fixture is stone, the arrow from it bounces off |  Ryzen fell from the first commit where it can be run there (10-17); acceptance 10-16 — Mac | wall which thump |
| `melee-posture-npc` | the test bench is outdated: new rules of the knockdown threshold | with #546 (`a97cd9d6c`, 2026-10-29) | fighter skills, `melee_stagger` turned off for the duration of fixture |

## placed-items: `owned-table`

The check is looking for a real table, which contains the admitted things in a private room and excluded things.
Census unchanged: on the 21934 (`NW_CITY_TABLE_RICH_02`, Leomard's house) table 3 admitted and 2 excluded subject.
Refused affiliation. `HeroDeed::snapshot` with the target position leads the beam down from the point on 50 cm above
(`landRay`: world, statics, radial bodies of furniture). The first he meets the countertop on 990,37 cm: this is a radial
furniture body, sector he has no.  `World::roomAt` 's BSP backup path for these points gives an empty string. Bottom line: "room, guild −1, thing draw.
The same beam only statically passes the table and finds the floor `S:LEOMAR_NW_CITY_INSIDEFLOOR_11` on 900 cm —
flat-room 2026-10-31.

The goal path doesn’t just use the test bench: it’s how the NPC (`HeroDeed::capture` for non-hero cases are defined)
check-up `npcsteal`. The thing on the table or shelf and the chest in a private house for them were also a draw.
Repair: If the first hit has no sector, the beam repeats one pod of the world (`DynamicWorld::floorRay`):
the rooms are only in the material. BSP it's the last escape route. The hero's path
(`hero.portalName()`) change.

When it broke: on the Commite of Acceptance #604 (4693099c8) with the basis of its format on Ryzen drop-in
equally (`placed-at604`).  2026-10-31 was filmed on the Mac (`.bench/placed-items-food-on-clean/`); why
the beam did not touch the tabletop, these runs are not installed. Post-regression #604 no: on a standard host
never been tested.

The rest of the NPC: e2e `npc_deeds` on the (branch trench in Lobart's house, cup, witnesses, return,
save and load) - **32 check, 0 failures**, as in receiving the layer 4. Python-tests related to these files,
`scripts/check.py plan` choose.

After repair (`fix1-placed-items`, NEWWORLD): all PASS checks, 21934 table selected, 3 shifted
 0 excluded, selected beer 21908, witnesses MIL_316_WAMBO, PAL_208_PALADIN, PAL_214_RITTER - as in the acceptance.

## physics-traces

Preparation looks for the first vertical wall along 96 directions from the center of the 21132 table at a height of +120 cm and
shoots her. The first is the direction 0: stone wall of the basement of the tavern
(`S:STADTKNEIPE_NW_CITY_FACHWERKBASEMENT_EMPTY_01`,  2, normal (−0,55; 0; −0,84)). The material in the database is equal
starting-point. From stone and metal, the arrow according to the native code `moveBullet` reflects, flies away and sticks into the tree
normally y=0,703 > 0,7, that is, "in the floor" - such a trace in perception does not go. There's one footprint left (table),
 `visible` requires two.  `NW_CITY_DECO_SHADOWHEAD_01` trophy on this wall with in-place collision:
rays at a height of 330–380 cm fall into it, on 291–300 cm pass under it.

When it broke down: never went through the Ryzen. Acceptance 2026-10-16 (72a484852) filmed Mac: `bench.sh` then
I haven't yet Ryzen. First Commite with Ryzen Stand and `gq` — dff1f9d62 (2026-10-17): Same Wall
(8981; 291; 1415), same-bounce (9155,35; 249,07; 1010,95) with n.y 0,703, same failure. So did the first commmittee
with a a52308a84 (2026-10-26) base and on `main`. There is no regression in the game: the fixture depended on where it lay
flounder.

Repair test bench: the wall of fixture is not stone or metal. The new wall is a tree (8762; 291; 1558),
thrusts in the sight; `visible`, `blocked`, `tilted` and saves pass (`fix1-physics-traces`, exit 0).

## melee-posture-npc

Stage fixture 3 knockdown PAL_255_RITTER bandit 60 c and preserve it for
`melee-posture-reload`. The scale threshold has since risen:

- #546 (`a97cd9d6c`, 2026-10-29): threshold depends on skill; knight against bandit ×1,696;
- #641 (`28500b219`, 2026-11-01): `melee_stagger` turns a full scale into a stunner, knockdown only gives
  heavy blow to the stunned, heavy armor adds ×1,3.

Comparison on the same impacts (NEWWORLD, acceptance environment 2026-10-28):

| Committ |  20,3 / 21,2 / 22,1 impacts with | Outcome |
|---|---|---|
| ba6c344f3 (up to #546) | 0→45,5→75,0→100 | knockdown on 22 s, exit 0 |
| 62a96e03c (#546) | 0→26,8→44,2→62,0 | no knockdown for 60 s, exit 1 |
| main |  1,70×1,30 multiplier, impact 13–20 | no knockdown, exit 1 |

These are new rules of battle, not regression. Fixture left to stage 3: `melee_stagger` switched off for battle
(stunning checks `melee-stagger.bench`), paladin 1h/2h 0 skills, bandit 1h 100. After the repair
(`fix2`): knockdown at 26 second of battle, HP 99974→99974, unconscious, lift not forced, save recorded.
`melee-posture-reload` in this case, in a new process dt=0 no knockdown HP 99974 same, exit 0 —
reception 2026-10-28.

## How to drive old Commites

The old engine needs a base of its format. The format is considered to be `cmake/BaseImport.cmake` (up to 2026-11-01)
 `cmake/BaseFormat.cmake` in the same way as in the assembly; base searched for `format_sha256` in
`/mnt/shared/gothic-ai/base/*/base.json`, and her print is transmitted as `JIVAT_BASE_FINGERPRINT`
(old scripts let it into the game). Without this, the old engine goes beyond 1 with exit 0 and
`base importer format differs` in `game.log`.  2026-10-17…10-25 Commits Read Archives Without a Database and Launch
the game is (called `~/gothic-ai/game` the game is played on the Ryzen); `bench.sh`  10-17 Ryzen did not know and would have run the game Mac.
Old `bench.sh` returned exit 0 and if the error test bench: the outcome read `ragdoll_error` in `events.jsonl`.
