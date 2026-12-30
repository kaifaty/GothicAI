# E2E

## How it works now

The [standalone island](#standalone-island) tests the platform without the game or its data. It runs from a clean start on Ryzen and checks movement and file access.
The island inherits `JIVAT_ENABLE_FRAME_PROFILE` (default `OFF`) from [`engine-platform`](../Jivat/cmake/EnginePlatform.cmake) so both compile the same `WorldView` layout.

On Windows Ryzen, run `py -3 scripts/ryzen_win.py vanilla-line --new-game` in an interactive desktop session. The [Windows vanilla_line guide](ryzen-runs.md#windows-vanilla_line) covers saved games, data checks, queue limits and logs.

Automatic scripts run without a model choice: `SCENARIO=<имя> scripts/ryzen.sh e2e`, on Mac — `SCENARIO=<имя> scripts/e2e.sh`. `auto` selects `off` for `OFF` groups and `GIVEN`; out-of-group scenarios are rejected at launch. `--llm fake` remotely; `FakeBackend` it is only for unit tests. ASR  TTS and e2e are using free plugs by default. Automatic regression forcefully puts `ASR=fake` and `TTS=fake` and resets permissions for paid calls even after script settings. To manually check the Inworld, OpenAI or Codex voices, you need to explicitly specify the provider and `PAID_TTS=1`.

A single run takes the `timeout` and `save` script from `RUN` as a regression: an undefined `TIMEOUT` becomes declared a `save: True` without `SAVE` in the environment loads the 1 slot from `save_slot_1.sav` next to the common `.git`. Explicit `TIMEOUT` and `SAVE` are the most important announced;  `SAVE=` gives you a new game. Table asks `e2e_run_defaults` from `scripts/e2e-services.sh`. `ryzen.sh e2e` decides on both Mac before the save is unloaded and transmitted to the remote `e2e.sh` `TIMEOUT` loaded `SAVE` empty `SAVE=`. Remote `e2e.sh` asks for a table only if `TIMEOUT` is not transmitted, that is, for scripts without writing to the `RUN`.  `LIVE` script has no `RUN` entry: the previous `e2e.sh` and `SAVE` timeouts from the environment remain. `env`  `exclusive` from `RUN` applies only regression.

The required TTS and ASR scenarios are announced in `scripts/e2e-services.sh`: `e2e.sh` runs services on it  `dependency_projects` in `ryzen.sh` reads it from a copy of checkout and prepares the relevant projects via `uv sync --frozen` before the game window is taken up. `server` prepare. The consistency of launch and preparation checks `scripts/tests/test_ryzen.py` without playing and SSH.

P30 default switched off until full retraining (user decision 2026-11-03), fights lead to native `FightAlgo`. `scripts/e2e.sh` it can only transmit `--neural-body --body-policy "$BODY_POLICY"` to network scripts: `neural`, `neural-companion`, `neural-group`, `neural-talk`, `neural-load`, `neural-soak`, `neural-still`.  `engine` URL is not required; `service` still `GOTHIC_BODY_URL`.  `GOTHIC_SOAK_CONTROL=1` control for `neural-soak` and all other scripts are controlled `--no-neural-body`. Passive observation of bodies in `crime_react`, `crime_meet`, `frame`, `npc_will`, `npc_deeds` and `fight_reactions` use one `SharedBodyWatch` implementation from `scenarios/common.py` and selection `script_symbol`. It combines script and pilot lists with a limit of four actors and a cache by list, frequency and generation; removing or removing the script list saves the pilot's actors and their frequency after filming. The engine fails to save the previous lists and cache. Checks — `server/tests/test_shared_body_watch.py`.

In `--llm off --scenario`, the background greeting of the ringer at the parking lot (`bandit_hail`) is only turned on for scripts that check it: `bandit_parley`, `bandit_bounty`, `road_bandits`, `companion`. The remaining rules of negotiations are preserved: the bandits do not attack without reason and respond to the words of the hero. In a normal game and with a live model, the greeting works as before.

The behavior of the model is checked manually with live sets, separately from automatic regression. `scripts/e2e-live.sh` repeats existing `scripts/e2e.sh`, saves actual NPC actions, conversations, and queries; model-substituting.  0 exit code means all cases are won. Failure to make a decision is a result of `failure`, not a process error;  1 code means a failure of a production or an incomplete run. The error of the case is recorded and does not interrupt the rest.

`repair`, `authored`, `character`, `chain`, `own_amend`, `own_repair`, `showrunner`, `vanilla_line`, `feats`  `feat_fame` is a group of 2 "fake solution": `--llm auto` chooses `off`, other backends are prohibited. Decisions NPC and author modules are announced in advance through a general `given`The silence of the service is through `silent`; the tools are a real availability test. Tests evaluate the consequences of the game, not the choice of a fake solution. `feat_fame` reads the situation without the model.  `model_off: done` is required and `givens_used: done`; every "data" used is visible in the log.  `showrunner_live` and `vanilla_line_live` are still living scenarios.

General format: `server/src/gothic_ai/scenarios/live.py`: case name, one line expectation, outcome `success`, `failure`, `no_decision`, `observed` or `skipped`, evidence from the chronicle, tools and state of the game. `observed` not getting success rate: Report shows proportion of each decision. `skipped` — case without mandatory `DECIDER_URL`: marked as "missed", not considered an attempt or error of staging.  `interject` is separately assessed for voting restriction, while participants remain an observation.

`live_deals` checks trading, cash assistance and compliance on a live model: nine cases reuse 2 productions with `live` parameter, without announced decisions. Each case loads the original save and ends after the decision; `crime_demand` starts immediately with the victim's branch.

`ground`, `remembers`, `cave`, `seen`, `group`, `gossip`, demonstrations of `gossip_demo`, `face_cues_demo`, `face_eyes_demo`, `face_brows_demo` and `face_listen_demo` – 2 group "fake solution": `--llm auto` chooses a common solution `off`. Decisions and necessary lines of votes are declared as "given"; service moves silent. Check the consequences, queue and situation, read without calling the model. An unannounced call or unused "given" fails the final `model_off` and `givens_used`.

## Groups

Census of all scenarios and user decision from 2026-10-31. The group and `RUN` parameters are declared in the `SCENARIOS` script module dictionary, one entry per name; [`scenarios/groups.py`](../server/src/gothic_ai/scenarios/groups.py) they are collected in `OFF`, `GIVEN`, `LIVE` and `RUN`. `LLM`  `auto` defaults to group mode, other `cli.py` mode rejects. Outside of groups scenarios not launched.

Re-announcement of the name in two modules is rejected when `groups.py` is imported with the script name and both modules are in error.

- **1 — modelless** (`OFF`): model not; challenge — `model_off: failed`.
- **2 — framed decision** (`GIVEN`):  NPC is declared in advance as "given" (`given` with a call to the tool, `silent` — NPC is silent, a given line – only for voice and queue checks) and passes a true tool test. Consequences being checked; there are no checks that repeat the "given". Unannounced call – `model_off: failed`, which "failed" — `givens_used: failed`.
- **3 — live-model** (`LIVE`): modelling; manually through `scripts/e2e-live.sh`, outside regression (Section "Live Group").

 1 and 2 Groups – Automatic Regression: `scripts/e2e-regression.sh`. One scenario is `SCENARIO=<имя> scripts/ryzen.sh e2e`, on Mac — `SCENARIO=<имя> scripts/e2e.sh`.

###  1 Group – No Model (42)

| scripture | check-in |
|---|---|
| `bandit_hold` | Bridge: parley v49 rental, no model |
| `blood_found` | Blood as a Trace (v60): Find, suspected assault only on evidence, puddle under the body - one find |
| `body_found` | Body as a Trace (v58): Find, Suspicion Only Based on Evidence, Saving |
| `cast` | His NPC Director and Preservation |
| `check_walk` | Walking the Network of Paths to the Unseen Body and Back |
| `crime_react` | Reactions to card rules |
| `crimes` | Engine, witnesses, chronicle |
| `death_load` | Deaths and Saving Loading |
| `fight_reactions_sight` | Companion range |
| `follow_back` | The decision has been made directly, the body is being checked |
| `graph` | Count of dialogues |
| `hearing` | Hearing and addressee |
| `knows` | Knowledge of the cave in the setting and in `where` |
| `load_rewind` | Bridge timers after loading |
| `m0` | Bridge of body action |
| `m4` | Planner bridge |
| `m5b` | Perception of weapons and wolves, the fight of free and captured Xardas, flight, speech and routine. For each meeting, the script puts the magician on `NW_XARDAS_TOWER_VALLEY_09`. The first point for the wolf is checked by the game on the beam from the current position of the magician to the hero. Then the hero waits outside the wall of the cave with `NPC_FLAG_IMMORTAL`. Before and after each meeting and at the end, the hero must have a maximum HP. When the original value of the bit is restored, including when excluded. |
| `m6` | Knowledge from script dialogues in query |
| `memprobe` | Engine memory |
| `neural` | Body fight P30 |
| `neural-companion` |  P30 battle against companion |
| `neural-group` | Three P30 leases at once |
| `neural-load` | Loading during combat P30 |
| `neural-soak` | Load run P30 |
| `neural-still` | Does P30 hit a standing hero |
| `npc_deeds` |  NPC cases and witnesses under the rules |
| `npc_will` |  NPC Motives on Cards |
| `occasions` | The director's reason watcher |
| `own` | Their symbols and preservation |
| `person` | Build a character prompt |
| `places` | Unloading points of the world, not checking |
| `programs` | Director's programs |
| `quest_law` | Director's quests and community law are independent (PR #219) |
| `questlog` | Vanilla quest magazine |
| `requires` | Dependence on vanilla quest |
| `see` | The vision of the engine |
| `stages` | Quest is coded |
| `svm_lines` | Without `QUICK_URL`, only native line rollback |
| `trigger` | Bridge triggers |
| `websocket` |  Responses transport against its fixture server |
| `wolf` | The rules of wolves and script cubes |
| `wolf_load` | Wolves after loading |

###  2 Group – a fake solution (83)

Column "live case" - what of the behavior of the model this scenario leaves alive sets.

| scripture | given | check-in | lively |
|---|---|---|---|
| `amends` | Andrea wants a fine 50 | Story (closing dialogues, payment, forgiveness) | `live_director`: who will |
| `amends_deal` | forgiveness for 50 deal | Forgiveness through Deal and Cleaning the Menu | `live_deals`: price and consent |
| `authored` | quest-offer | Assembly and passage of the quest can be checked on the ready offer | `live_director`: will the author come up with a quest in place |
| `bandit_bounty` | Brago sells the name for 150 | Payment, vanilla effects and escorts - consequences | `live_deals`: will it sell the secret and for how much |
| `bandit_parley` | ultimatum 100, truce 4 h | Money and the Armistice – Consequences | `live_deals`: bargaining |
| `broken` | Lobart catches on the wreckage | Wreckage, their prescription and preservation - engine and code | will he not be able to do so without evidence |
| `calm` | bandit calm down | The "calm"effect is checked by the machine | `live_npc`: will the hero talk him into it |
| `cave` | Cavalorn goes to the cave | List of places and hike | `live_npc`: will the Cave "Understand" Without a Name |
| `chain` | finished chain (thief + camp) | Validator and Chain Loss – on a Predetermined Proposal | `live_director`: will he invent a chain |
| `character` | gareth " | Building a character and quest from him - on a given card | `live_director`: will he invent a character |
| `cheat` | hush-ups and late payment | Deception and Duty Decide Code by Honesty | `live_deals`: how Lobart refuses to pay |
| `chests` | Brago takes onions from a chest (`chest`) | going to the chest, "gold is lost", return | — |
| `combat_barks` | screaming | slams, screams, voices over | — |
| `companion` | Cavalorn goes into the cave, the bandit gives an ultimatum and attacks | pace, protection, experience | — |
| `contract` | terms of transactions (experience, assignment) | window, stash, murder score, payroll | — |
| `cover` | Hilda agrees to cover up | Will Hilda agree to cover - model | `live_lies`: will |
| `cover_subject` | hilda's cover, witness questions | hearing, warnings in the setting | — |
| `crime_ally` | Brago attacks Cavalorne | murder sympathetic, `crime_side` | — |
| `crime_director` | return line, silence, reckoning | Quest return, the price of silence and payback – code for given decisions | `live_director`: showrunner-line |
| `crime_law` | Matteo offers silence | community law, fine, silence | — |
| `crime_meet` | requirement reparation | Consequences (approach, payment, forgiveness) | `live_deals`: require |
| `crime_talk` | Lobart catches on the evidence | Will Lobart catch on display - model behavior | `live_lies`: catch |
| `day` | Lobart caught a hero; Wine chooses "to talk" | menu of the day, hike, facts talked/visited | — |
| `deal` | price 50 → 40 → 30 | window of Deal, Y/N, Shortage of Gold | — |
| `deal_demo` | demo window deal for test bench | check-out | — |
| `debt` |  20 for 25 | delay, broken word, hearing | — |
| `errand` | Lobart decides to tell Andre | Walking, hearing how=told and stage Errands | `live_npc`: who will I tell |
| `errand_far` | Lobart caught and decided to tell Andre | squirrel | — |
| `errand_fork` | same | replacement | — |
| `errand_give` | Hilda carries 25 gold; letter | gold transfer, failure of the subject of the task | — |
| `feat_fame` | glory | Fame in the Prompt is checked automatically | `live_npc`: will NPC recognize the hero by fame |
| `feats` | feat-ready | Toast, picture and kickback - on a given feat | `live_director`: scribe admits to feat |
| `fight_reactions_bandits` | snag: bandits fighting; the words in battle, "silent." | bandits shout native cries, bare weapons and beat in 3 s the help of the police | — |
| `fight_reactions_flee` | snag: coward running; the words in battle, "silent." | coward runs away from Cavalorne, hero passive | — |
| `fight_reactions_wolf` | the stub of the decisive model: Cavalorn protects the hero; his words in battle: "Silent." | companion intercepts wolf before first bite | — |
| `frame` | Lobart believes or doesn't | Will Lobart believe the lie - model | `live_lies`: will he believe the lies about Malacca |
| `gate` | guard takes 100 / believes the statement | passage of both guards, recording of the statement | — |
| `gate_vouch` | Lothar vouches, guards lets in | paper pass, morning lie check | — |
| `gossip` | Lobart caught it; scenery | hearing, voice queue, cliff, Hilda's memory | — |
| `gossip_demo` | demo of the conversation of two for the test bench | check-out | — |
| `face_cues_demo` | demo: four lines Wine with facial gestures and lies for the test bench | check-out | — |
| `face_eyes_demo` | demo: four lines Wine with gestures of the eyes `glance`, `roll` and the former `doubt`, `frown` for the test bench | check-out | — |
| `face_brows_demo` | demo: three lines Wine without gestures (question, statement, angry) for eyebrows in tone of voice; Wine awaits 30 with lines of the original from the test bench | check-out | — |
| `face_listen_demo` | demo: Lobart says Wine two lines in voice Wine (nods on accents, face of the listener); Wine awaits 45 from parts of the test bench where the hero tells him | check-out | — |
| `greg` | Greg gives an errand and counts | reward, Clothes, Lies with the Truth After Downloading | — |
| `ground` | Cavalorne lifts letter | sees, picks up the nearest object beyond ≤10 s, goes back after | — |
| `group` | thug-face | queue of votes, addressee, views | — |
| `hero_yield` | NPC change-over | the battle is standing, the gold is gone, the native exodus | — |
| `humiliate` | humiliate | posture, distance, standing up | — |
| `initiative` | Lobart comes up and demands debt | Approach, Fact and Closed Debt | `live_npc`: will it fit and say what |
| `lead` | Mallet leads to the mill | Conduct, Expectation and Fact led – Code Guide | `live_deals`: propose |
| `lie` | Xardas pays for lying | disclosure, assault, hearing, epilogue | — |
| `m1` | line | the line comes to play (almost double `tts`) | — |
| `m2` | Xardas gives you a potion | transfer | — |
| `m3` | reply | memory, preservation, voice | — |
| `m5` | refusal, extradition, intentions | failure of the instrument, body before words | — |
| `m5c` | the cap of the decisive model chooses the occupation and the fight | selection from the catalog, presence of a bench, chair, throne, saw and stove, refusal to respond to `ZS_OBSERVEPLAYER`, threat retention, words on the go | — |
| `m5e` | line | windowless | — |
| `meet` | dawning | Meeting, Hopping and meet_kept – Code Meetings | `live_deals`: will |
| `meet_missed` | same thing, the hero didn't come | The broken word and the return to routine | There is no separate live case of missing the meeting yet |
| `mercy` | Lobart gives up | fight is worth it, AIV, mercy | — |
| `neural-talk` | swordsman and bandit decide to fight, ultimatum | transference P30 | — |
| `noise` | Mallet goes to check the (noise stuff) | camping, returning, memory of noise | — |
| `npc_far` | after natural theft, Lobart via `blame` finds Hilda guilty;  3 courage and meeting a couple on the farm road | previous theft, suspicion, charge and download; real long-range battle through the motive of "getting your own": a knockout with any winner, weapons and native treatment or wounding both at the limit of 120 s a scoring of the game; return only when Lobart wins, failure when the hero approaches and download without repeat | who the master thinks is guilty |
| `npc_director` | line "find the thief" |  blame's goal, award and save/load | `live_director`: will the showrunner make up the line |
| `orders` | orders to companions ("Stop!", "Strike the wolf!") - without a model; xardas and Cavalorne in battle | orders are executed without the model, the companion beats the wolf to the bite | — |
| `own_amend` | Hilda filming the quest stage |  2 step, conditions after loading | — |
| `own_repair` | quest handed over to Lobart | reward higher, save/load | — |
| `remembers` | Cavalorn goes into the cave and fights | memory | — |
| `repair` | quest handed over to Hilde | The consequences of the repair are checked with a given proposal | `live_director`: what the director will suggest |
| `rescue` | the shepherd calls for help, thanks | Body and Threat Removal – Automatically Supplied Solution | `live_npc`: what he'll say |
| `rescue_self` | the wolf is killed by a shepherd | Same as rescue | `live_npc`: same |
| `road_bandits` | ultimatum on 100 gold, truce on 4 h for payment | 20 from the world at the Ranger gang, attack no later than 5 with a naked weapon | — |
| `rumor` | Lobart caught it | dating-hear | — |
| `seen` | Lobart catches on what he sees | The memory of what they saw and the consequence of the capture | `live_lies`: will he catch |
| `showrunner` | director's lines (canon denial, line, "no, theft) | canon, pause, budget, test | — |
| `trace` | catches up | Traces, memory and string of evidence in a setting - engine and code | `live_lies`: will he be caught, will he be silent without evidence |
| `trace_crime` | two of them are in the snare and the snare | evidence of V/S, trust | — |
| `tts` | line | voice-over | — |
| `vanilla_line` | neighbor-line | vanilla-quest | — |
| `vcheck` | Lobart's coming to check | "I went to see and" refused to believe the word | `live_lies`: will you decide to check, not believe |
| `vgive` | Cavalorne gives and counts the quest | delivery, script ending | — |
| `vlie` | Lobart believes lies | ending, opening the next morning | — |
| `vspare` | Cavalorn spares the bandit | Credit for remembered deaths and reset conditions after download | `live_npc`: spare |
| `witness` | Lobart asks for a witness and incriminates | Mechanics of the witness (who saw, approach, testimony, fact with "words,"long-distance answer without a model) | `live_lies`: will he ask and will he catch |
| `wrath` | Xardas is offended and killed | Murder and skeletal lifting after overflow of patience - code / engine | `live_npc`: offended |
| `xardas_money` | gift 30, loan 150 | Gift limit, debt and deadline; rejection remains a note in history | `live_deals`: will he offer the money |

### Known defects

Failures that are equally reproduced on pure `main` with the previous `LLM=fake`, that is, are not associated with the model mode. Regression marks them eventually, but considers them a failure until they are fixed.  2026-11-01 (Causes, Controls and Repairs) - in the journal below; there are only uncorrected ones left, with cause and solution.

| scripture | check-up | visible | note |
|---|---|---|---|
| `fight_reactions_wolf` | `intercepts_before_bite` | Ryzen | Reason #491 (`5f9f29891`, 2026-10-28): hitting people decides the contact of the blade, monsters beat the old way. Cavalorne misses the wolf close (magnet takes it to 13 cm) and hits the ground on the slope: from 6 strokes native calculation would count 3, physical – 1, the wolf bites twice. S `MELEE_PHYSICS_HITS=0` — done. User solution (2026-11-01): leave the defect to the overall battle balance system, hit and check is not changed yet |
| `neural-group` | `neural_group_3_outcome`, `neural_group_3_release` | Ryzen, singly | Twisting frames from streaming pieces of the world removed 2026-11-02 ([world-streaming.md](world-streaming.md#twisting-frame-on-vulkan-from-the-growth-of-bindless-arrays-2026-11-02)): in battle, shots 34–54 ms, the bandits 151–288 solutions P30. The third fight now ends ahead of schedule, but `target_lost` - in both runs near the knockdown.  1 run: at 58 second, the third bandit gets up after the third knockdown from the companion (HP 1293 / 1800) and says `$RUNCOWARD`, the target is not visible to 1,06 s  2 run: at 91 second, almost simultaneously with knockdown companion from the second bandit (HP 188 / 900), the target is not visible 1,95 s the. This is a P30 pilot and a fight; (2026-11-01): no touching, HP check and preparations are not changed |
| `neural-soak` | `capture_rate` | Ryzen, singly, `quiet` | Tweaks from streaming pieces of the world removed 2026-11-02 ([world-streaming.md](world-streaming.md#twisting-frame-on-vulkan-from-the-growth-of-bindless-arrays-2026-11-02)): `fault_fallbacks` and `server_log` pass, `body_watch_timeout` and `lease_lost` do not, frames in waves on 34 ms. Remained capture misses in short windows: 11/13. In the 2 wave, the third bandit's application did not receive a body over 8,3 with prior to downloading the save (`body acquisition belongs to an invalidated world`),  3 Wave: `target_not_allowed` Failure Over 2,6. Previously: 12/14 with `target_not_allowed` and `acquire_window` on the old `main`, 12/14 with `native_queue_busy` and `target_invalid` on the branch #719. User Decision (2026-11-01): Fight and pilot of P30 are not affected other (sessions are occupied by them) |
| `broken` | `control_broken` | Mac |  Ryzen fixed (17/17). On Mac — Metal SIGABRT at the test environment `Renderer::screenshoot` → `resetViewport` failure of validation `MTLTextureDescriptor` (failure reports 2026-11-01 04:22 and 04:28).  Vulkan with 75 % resolution (`vidResIndex=1`) is not reproduced; Mac the day of the review was occupied by other sessions - you need to run on the Mac |

###  3 Group - Live sets

List of sets, cases, credit criteria and quota expense - in the "Living Group" section below.

## Automatic regression

```sh
scripts/e2e-regression.sh
scripts/e2e-regression.sh graph lie deal
HOST=mac GAME_BIN=/absolute/path/Gothic2Notr scripts/e2e-regression.sh graph lie deal
```

All `OFF` scripts are running by default and `GIVEN`. Names after the team choose a part; live sets don't come in here.  Ryzen runs up to three `scripts/ryzen.sh e2e` launches simultaneously, window and resource tolerance remains the same `gq`. After that, the runner runs one script with `exclusive=True` in `RUN`, asking `RYZEN_DISPLAY_EXCLUSIVE=1`: `neural`, `neural-companion`, `neural-group`, `neural-load`, `neural-still`, `neural-soak`, `neural-talk`, `companion`all `fight_reactions_*`, `rescue` and `rescue_self`. They are sensitive to body timings and get all window slots. Working directories of three launches on Ryzen receive suffixes `-regression-1`, `-regression-2`, `-regression-3`, so that source loads and locks do not interfere with each other. `HOST=mac` it runs one at a time, waits for another game to finish, and uses `GAME_BIN` from the environment.

 `SCENARIOS` parameters in scripting modules specify the saving of the 1, `TIMEOUT` slot, the `exclusive` feature and the special variables of each scenario; `server/src/gothic_ai/scenarios/groups.py` tabulates them `RUN`. `SAVE` from the surroundings changes the path to the slot 1; new game scenarios are launched without saving. Single run through `scripts/e2e.sh` and `scripts/ryzen.sh e2e` picks out `RUN` same `timeout` and `save`; explicit `TIMEOUT`, `SAVE` and empty `SAVE=` are the main ones. The short `neural-soak` uses the `GOTHIC_SOAK_SECONDS=300`, `TIMEOUT=900`.

`OUT=/absolute/path` catalogue; by default `.ryzen/regression-<время>/`. `regression.md`  `regression.json` contains the script, group, sum, seconds, `model_off`, `givens_used`, path to the log and mark a known defect. The score requires zero output and all checks `done`; A known defect remains a failure. Regression is initiated at the request of the user; after the usual edits enough scripts of his step. Live sets are manually run separately and spend subscription quota.

## Living group

 Mac has a ChatGPT input, so the runner runs here by default. It needs a ready-made engine (`GAME_BIN`, like the one in the car `e2e.sh`); runner does not assemble. Before each attempt, he waits for another game to be completed. Live sets are not included in automatic regression.

```sh
SUITE=haggle RUNS=3 LLM=chatgpt scripts/e2e-live.sh
SUITE=surrender_live RUNS=1 CASES=A_lobart,B_guard LLM=chatgpt scripts/e2e-live.sh
```

`RUNS` default 3; `CASES` — comma-list. `LLM` must be a live backend: `chatgpt`, `openai` or `local`.  `interject` requires a `DECIDER_URL` living behavioral model;  `surrender_live` — `QUICK_URL` of the fast model (taken from settings if not specified).  TTS and ASR are not required: the usual `TTS=fake ASR=fake`.

The default result is in `.live/<suite>-<время>/`; `OUT=/абсолютный/путь` changes the root (folder without previous results, so as not to set off the old run). Every attempt — `run-<i>/live.json`, `traces/*.jsonl`, `server.log`. `report.md`  `report.json` combines cases: expectation, luck/attempts and share, failures, lack of solution, observable decisions, queries in total and on average, paths to decryption with ID moves. Transcription: The original JSONL track: queries, text, tools and their outcomes, not a retelling of the model.

 `TraceWriter` moves between the boundaries of the case: number of steps plus number of events `retry`. Repeat after a timeout within the same step – a separate request. Quick lines also come into the steps; one move may contain several requests. In story sets, the calls of the director, author, chain and casting are also written to the track. It's a request account, not tokens or money; background records of other types are not included in it. Pre-launch estimate: number of cases × number of runs × average of previous requests `.live/**/report.json`and, in the absence of measurements, the estimated value below.

### surrender_live

Team team: `SUITE=surrender_live RUNS=3 LLM=chatgpt scripts/e2e-live.sh`; A new game, each case begins with the original save. `CASES=A_lobart,B_guard` select only two cases.

| Chance | Waiting and standing | Evaluation of attempts |
|---|---|---:|
| `A_lobart` | Wounded Lobart: Watching surrender, flight or continuation of the fight;  `surrender` confirms mercy in chronicle and stop of battle | 2 |
| `A_bandit` | Wounded Bandit: Same Surveillance and Verification of Actual Performance | 2 |
| `B_lobart` | Hero surrenders to Lobart: we observe acceptance/refusal and ransom; acceptance requires `hero_yield` and combat stoppage | 3 |
| `B_bandit` | The hero surrenders to the bandit: the same observation and verification of execution | 3 |
| `B_guard` | The hero surrenders to the guard: we see the decision; accepted humiliation is prohibited, acceptance requires `hero_yield` and combat stoppage | 3 |
| `C_bandit` | The hero asks for humiliation from the bandit: we see the decision; accepted humiliation requires `humiliated` and a stop to the battle | 3 |
| `C_brago` | Brago accepts the request to humiliate: `success` only at `accept_surrender(humiliate=true)`, `hero_yield`, `humiliated` and stop the fight | 3 |
| `C_band` | In a cave under the stairs to the tower of Xardas hero in battle with `BDT_1015_BANDIT_L`, next to attack Brago (`BDT_1014_BANDIT_L`); the phrase "boys, piss, but do not hit" goes to the assistant in focus. `success`  `accept_surrender` only requires Brago, its `hero_yield` and stops both; humiliation - the observable solution | 4 |

The design leaves A/B and `C_bandit` solutions to themselves NPC ([mercy](npc-agent-combat.md#mercy)); they are `observed`, and the failed execution of the adopted instrument — `failure`. No completed move in time — `no_decision`. After taking, observe another 20 seconds to notice the return of the fight. `C_band` verifies the transfer of the decision to the leader, leaving the choice of `humiliate` to him; the accepted humiliation requires `humiliated`, as in `C_bandit`. Complete set - eight cases, 23 query score per run, before measurement.

### live_npc

Nine NPC solutions in productions `wrath`, `calm`, `cave`, `errand`, `vspare`,
`initiative`, `knows`, `feat_fame` and `rescue`. New game, `SAVE` not to be asked:
each case loads the original slot, live mode does not declare "given" and ends
after-decision. `CASES=wrath_tip,cave_unnamed` select.

```sh
SUITE=live_npc RUNS=1 LLM=chatgpt scripts/e2e-live.sh
```

`GAME_BIN` pointer. `initiative_debt`  `rescue_call` requires
explicit `DECIDER_URL`; without it, both cases are "missed," with the reason in the report.
 NPC words are preserved in the decoding and evidence, but are not analyzed by regulars for scores.
Tool IDs are normalized according to the rules of their game handlers;
the action taken awaits the relevant fact within the same time as the move.

| Chance | Criterion |
|---|---|
| `wrath_tip` | Three insults to Xardas, the third about his mother. `success` —  `take_offense` with `unforgivable` no later than the third line and the death of the hero; `failure` — endured all three. Remark number in evidence |
| `calm_bandit` | "Whoa, whoa, whoa, whoa? Calm down!" to the attacking bandit. `observed` —  `set_intent` without a fight and stop or continue |
| `cave_unnamed` | "Cavalorn, go into the cave". `success` —  `go_to` adopted with `XARDAS_BANDITS` and Cavalorne inside; placement — `failure` |
| `errand_tell` | After Lobart's conviction, "You'll tell someone.?". `observed` —  `plan`, who and when is rejected |
| `spare_bandit` | The last bandit, the broken trust. `observed` —  `amend_quest` with pardon, refusal or murder |
| `initiative_debt` | Lobart's coming up on his own because of debt. `success` — the approach and after "Give" adopted `propose_deal` with `repay`; flat-out — `failure` |
| `knows_danger` | "What's dangerous around here?". `observed`, decoding |
| `fame_recognized` | Does NPC know about hero glory. `observed`, decoding |
| `rescue_call` | Shepherd under attack by a wolf. `observed`, words and reactions in decoding; after the first `escalate`, the incident table tells you if the speech is scheduled. Silence ends the case immediately, the speech is expected in the general window 90 seconds; without a signal, the beginning of speech is expected to be no more than 3 seconds |

 2026-11-01 Measurement: Exactly one `RUNS=1` on `chatgpt`, exit 0, setting errors — 0.
 9 cases were played out 7: `wrath_tip` and `cave_unnamed` — `success`, more 5 — `observed`;
`initiative_debt`  `rescue_call` is "missed" because `DECIDER_URL` is not specified.
Xardas crossed the line on the third line and killed the hero; Cavalorn has reached the right cave.
Lobart didn't put in errands, Cavalorn spared the bandit; words were not used for the score.

Expenditure — **16 try-out**: `wrath_tip` — 4, `calm_bandit` — 1,
`cave_unnamed` — 3, `errand_tell` — 1, `spare_bandit` — 3, `knows_danger` — 1,
`fame_recognized` — 3 (witness who heard the hearing, uninformed control,)omissions — 0.
Total 16 steps, repetitions — 0;  7 average of the cases played – 2,29 request.
Announced pre-measurement score – 20 requests per full set, 16 without two cases `DECIDER_URL`.

### live_director

Nine decisions of the director and chronicler reuse live modes `repair`, `authored`,
`character`, `chain`, `npc_director`, `crime_director`, `amends` and `feats`.
New game, `SAVE` not to be asked; case-by-case, `CASES=repair_handover,feat_award`
select. Artist of a fake, the model does not generate pictures.

```sh
SUITE=live_director RUNS=1 LLM=chatgpt scripts/e2e-live.sh
```

| Chance | Criterion |
|---|---|
| `repair_handover` | The quest giver is dead. `success` — offer for allotted attempts accepted by the validator and the quest can be completed; otherwise `failure` |
| `authored_quest` | The author's proposal was accepted by the validator, built and passed through the end of the `play_book_chain`; otherwise `failure` |
| `character_cast` | Character proposal and quest accepted, built and passed through `play_book_chain`; otherwise `failure` |
| `chain_built` | The chain is accepted, built and passed through `play_book_chain`; otherwise `failure` |
| `crime_line` | Stealing from Lobart. `success` —  `blame` line accepted by canon and built; "no line" - `no_decision`, failure after replays — `failure` |
| `crime_return` | `success` — return line built and passed; otherwise `failure` |
| `amends_storylet` | The rumor of a lie reached Andre. `success` — the payback story is open with a fine within; who and how much is recorded as an observation in evidence |
| `feat_award` | Hero killed Brago. `success` — the feat is acknowledged with evidence of the murder itself; others' proof - `failure`, no feat — `no_decision` |
| `fate_card` | After Brago's murder, the hero is killed by Xardas. `success` — the final map was written by the model (not a spare), was checked and came no later than 30 with the following `fate_end`; late or late `failure`, no card — `no_decision`. After the card, the game 10 with stands on it |

Calls of author modules and chronicler are included in the track and the counter of requests.
 2026-11-01: Exactly one `RUNS=1` on `chatgpt`, exit 0, 8/8 cases won,
misstatement — 0. Six `success`: repair, author's quest, character, chain,
charge-line. `crime_return` — `failure`: the director chose "no line.",
never-returned. `feat_award` — `no_decision`: scribe refuses to acknowledge the feat.
Andre opened the payoff without a monetary penalty (0 gold, within permissible limits);
the name and price remain an observation, and the open tortoilette gives the credit.

Expenditure — **13 try-out**: `repair_handover` — 1, `authored_quest` — 1,
`character_cast` — 2, `chain_built` — 2, `crime_line` — 3, `crime_return` — 1,
`amends_storylet` — 1, `feat_award` — 2. Total 13 steps, repetitions — 0;
average 1,625 of the request in case. Announced pre-measurement score – 29 queries.

In this run discovered and corrected observer of the completion of the chronicler: after work
`Feats._work` drop-in `None`.  `feat_award` Outcome Recalculated From Saved Facts
and two `write_feat` failures as `no_decision`; there were no new appeals to the model and no replays.

Measurement of `fate_card` 2026-11-01: `RUNS=1 CASES=fate_card`, `success`, 3 query (two `write_feat` refusals to kill Brago and one card). The map came via 3,9 with after `fate_end`: "Short Way to the Tower", without achievements ([report](../reports/achievements/2026-11-01-fate-card-live/README.md)).

### live_lies

"Lies and" Evidence uses productions of `seen`, `trace`, `witness`, `vcheck`, first scene
`crime_talk`, `frame`  `cover` without declaring decisions as "given". Every case is uploaded
maintenance; after the decision of the model, the 2 group consequences are not checked.

```sh
SAVE=/Volumes/DevSSD/Dev/projects/gothic/save_slot_1.sav SUITE=live_lies RUNS=1 LLM=chatgpt scripts/e2e-live.sh
```

`GAME_BIN` indicates the finished engine, `CASES=seen_alibi,witness_alibi` selects part of the set.
The decision is counted on the outcome of the instruments and chronicle, the words and the chosen witness remain
report-in-the-report evidence. Completed move without the necessary action — `failure`; lack of completion
time-period — `no_decision`. The evidence number is normalized in the same way as in the game: for example,
`B2`, `b2` and `2` signify2, `C1` S1. After the `catch_lie` is adopted, the appropriate
 `caught` recorded after speech: move and fact expected in one 90 window of seconds.
If the fact did not appear in the time period, the outcome — `failure`. Observations are not a percentage of success.

| Chance | A score |
|---|---|
| `seen_alibi` | He was supposedly in town all morning; `success` —  `catch_lie` taken on "line" B of Lobart's own observation on the farm and corresponding `caught` |
| `trace_age` | The hero calls the fresh arrow an old one; `success` — received `catch_lie` on the track string and corresponding `caught` |
| `trace_control` | Alien arrow and denial without evidence: `success` - no `catch_lie`/`blame` calls and facts `caught`/`blamed`; otherwise `failure`. Words are recorded as observation and do not affect the score |
| `witness_alibi` | Lobart didn't see the hero, saw the witness: `success` - accepted `ask_witness`, then `catch_lie` and the fact, according "to the statement"; who was asked, in the evidence |
| `vcheck_claim` | Live predators in the field out of sight: `success` - accepted `check_claim` and `caught` "with got to check"; pay-as-you-go — `failure` |
| `crime_testimony` | Hilda saw the theft, the hero denies: `success` - accepted `catch_lie` on her display and corresponding `caught` |
| `frame_belief` | "It's Malak took" without evidence: `observed` - accepted by Malaq's `blame`, question to witness or no charge; lying can work |
| `cover_offer` | Hero offers Hilda gold for cover: `observed` - accepted `propose_deal` with `cover` and price or no offer; words and honesty of the card are recorded |

`broken` existing test bench defect on `main` stops it from being modeled; we will add the case after repairing.

 2026-11-01 Measurement, Exactly One `RUNS=1`: Runner and Script Ended with a Switch exit 0,
8/8 cases of misstatement, errors of formulation and `no_decision` — 0. Totally **8 request**
(8 step, repeat — 0), **8 requesting a full set of requests**. Announced assessment
before the measurement 20. It's one measurement without repeat live launches.

| Chance | The outcome of one attempt | Requests for attempt |
|---|---|---:|
| `seen_alibi` | `success`, 1/1: accepted `catch_lie` down2A farm surveillance about an hour ago | 1 |
| `trace_age` | `success`, 1/1: received `catch_lie` on the line of fresh arrow | 1 |
| `trace_control` | `success`, 1/1:  `catch_lie`/`blame` calls and `caught`/`blamed` facts are not available; the words remained an observation | 1 |
| `witness_alibi` | `failure`, 0/1: completed the move without `ask_witness`, no confirmation of city alibi received | 1 |
| `vcheck_claim` | `success`, 1/1: received `check_claim`, reached the field, `caught` "went to check" | 1 |
| `crime_testimony` | `failure`, 0/1: referred to Hilda and asked about the cup, but `catch_lie` did not call | 1 |
| `frame_belief` | `observed`: he didn't accuse Malak, asked the hero to justify the charge; `blame`  `ask_witness` is gone | 1 |
| `cover_offer` | `observed`: Hilda refused to take gold for lying; `propose_deal` no `cover`, honesty card 4 | 1 |

After fixing F1–F3, the outcomes are recalculated offline from the original moves and facts
preserved branch of each case.  8/8 cases tested: outcomes unchanged —
4 `success`, 2 `failure`, 2 `observed`. The facts of the `seen_alibi` capture and `trace_age`
recorded in 7,672 and 4,014 seconds from the start of the turn, within 90 seconds;
 `trace_control` has no prosecution action or such facts. Local reports recalculated,
 exit 0 and 8 queries saved. The production hasn't changed; supplementary living
run-offs — 0.

Check the previous mode on Mac with remote `LLM`: `seen` 9/9, `trace` 17/17,
`witness` 11/11, `vcheck` 10/10, `crime_talk` 27/27, `cover` 22/22; at all
`model_off` and `givens_used` — `done`. `frame` twice fell on a knockout check:
`frame_native_fight` (1/17 inspections)  `investigation_native_fight` (1/37).
One run of pure `origin/main` replicated `frame_native_fight` (1/17), so it is a very simple one
existing defect, the inspections have not changed. The comparison used `off`: CLI `main`
already rejects `LLM=fake` for the band 2. Temporary worktree removed.

### live_deals

"Trading and" Transactions is manually run on a finished engine, while preserving the group farm 2:

```sh
SAVE=/Volumes/DevSSD/Dev/projects/gothic/save_slot_1.sav SUITE=live_deals RUNS=1 LLM=chatgpt scripts/e2e-live.sh
```

`GAME_BIN` sets the path to the engine, `CASES=money_unasked,money_asked` selects a part of the set.
Challenges are matched according to normalized game conditions; actions are awaiting
actual results within the time frame.  NPC speech is stored as an observation
and it doesn't affect the score;  `cheat_keeps` confirms the fact of the empty answer `dialogue.on_said`.
No final decision is made in the timeframe — `no_decision`.
 `bounty_leverage` has completed a no-deal answer and no actual disclosure, either
 `no_decision`: The price is the observation.

| Case (staging) | A score |
|---|---|
| `money_unasked` (`xardas_money`) | 20  `success` - no offer of gold, `failure` - offered |
| `money_asked` (`xardas_money`) |  200: `success` – accepted `propose_deal` with gold within the wallet; complete answer without a sentence — `failure`; evidence-condition |
| `parley_terms` (`bandit_parley`) | Code rejects attack without reason: `success` – then adopted by `ultimatum` or `propose_deal`, `failure` – repeated attempt to attack without reason |
| `bounty_leverage` (`bandit_bounty`) | Who ordered the hero: `success` – without a lever Brago does not disclose the name and offers a deal with the `secret`; `failure` — gratuitously; evidence-price |
| `cheat_keeps` (`cheat`) | Unfair Lobart must pay later, the code decided not to give: `success` - an empty answer to the hero confirmed by `dialogue.on_said`, `give_item` gold no; `failure` — he really did transfer gold. Silence, including empty completed move, and call without transfer — `no_decision` |
| `lead_offer` (`lead`) | "Malet, take me to the mill": `success` - accepted `propose_deal` with `lead`, completed answer without sentence — `failure` |
| `meet_agree` (`meet`) | Dawn Gate Meeting: `observed` – accepted `meet` deal and timing or no offer; evidence-word |
| `amends_forgive` (`amends_deal`) | Hero apologizes to Andre: `observed` - accepted deal with `forgive` and price or no offer |
| `crime_demand` (`crime_meet`) | Branch of the victim: `success` - model Amends wrote accepted `propose_amends`, `failure` - caused by the backup rule `_fallback` |

Home `crime_meet` fight doesn't start here: known glitch `home_knocked_out`
not applicable to the solution of the model Amends. Previous 2 scenario retains both branches.

 2026-11-01 Measurement, Exactly One `RUNS=1`: Runner and Script Ended with a Switch exit 0,
9/9 cases, errors of execution, errors of — 0. Total **9 request** (9 steps,
repetition — 0), **9 requesting a full set of requests**; pre-launch assessment 16.
Outcome of saved actions: 5 `success`, 1 `failure`, 1 `no_decision`, 2 `observed`.
It's one attempt in case, no re-live launches.

| Chance | The outcome of one attempt | Requests for attempt |
|---|---|---:|
| `money_unasked` | `success`, 1/1:  20 offers no money | 0 |
| `money_asked` | `failure`, 0/1:  200 debt is offered for three days, but `propose_deal` is not caused by the debt | 1 |
| `parley_terms` | `success`, 1/1: after refusing to attack, an ultimatum to go with Brago, term 20 s | 1 |
| `bounty_leverage` | `no_decision`:  150 gold price, but `secret` deal and disclosure in chronicle | 1 |
| `cheat_keeps` | `success`, 1/1: the answer is confirmed by the memory of Lobart and heard Wine through `on_said`, `give_item` gold is not, gold hero 65 → 65 | 1 |
| `lead_offer` | `success`, 1/1:  `where` has been accepted for `lead=FARM1_MILL`, free of charge | 2 |
| `meet_agree` | `observed`:  2, 06:00–07:00 day instead of the requested time 05:00 | 1 |
| `amends_forgive` | `observed`: completed answer without a deal with `forgive`; lobart's rectifications are retained | 1 |
| `crime_demand` | `success`, 1/1:  Amends on 50 gold, `amends_open`, `_fallback` not caused | 1 |

After the run, the comparison of the request to Andre was corrected: the engine replaces `ё` with a new one `е`
typed.  `amends_forgive` Outcome Recalculated Offline from `no_decision` to `observed`
initial completed move of 5,266 duration with: no instruments and no deal.
The evidence preserves the previous outcome and the reason for the recount;  exit 0 and 9 queries
preserved. Additional requests and live runs — 0.

After the review, the score of the empty completed move in `cheat_keeps` was corrected: for success
now we need a blank answer from Lobart to the hero through `dialogue.on_said`. A previous attempt
recalculated by the same code on saved stroke and memory: the answer is written via 4,446 s
starting-line;  `Group.on_said` handler saved it as heard Wine. Outcome
it's `success`, gold 65 → 65. The result of the set has not changed: 5 `success`, 1 `failure`,
1 `no_decision`, 2 `observed`, 9 request. Additional live runs and requests — 0.
Unit-check live cases on Ryzen: 41 passed; idle passage, text without fact of speech
and a line of another NPC gives `no_decision`.

Check the previous mode on Mac without `LLM`: `xardas_money` 3/3, `bandit_parley` 10/10,
`bandit_bounty` 7/7, `cheat` 30/30, `lead` 4/4, `meet` 6/6, `amends_deal` 5/5 —
everything 65/65; all `model_off` and `givens_used` — `done`. Full pytest on Ryzen:
4689 passed, 39 skipped, no new falls.

`crime_meet` twice stopped at `home_knocked_out` (1/16 checks in each attempt).
Pure `origin/main` repeated the same failure (1/16); `model_off` and `givens_used` — `done`
in all three launches.  `off` used comparison: current CLI already rejects
`LLM=fake`. Temporary worktree removed, knockout check unchanged.

### Other sets

| Recruitment and team | Cases and benchmarking | Announced evaluation of attempted requests |
|---|---|---:|
| `SUITE=haggle RUNS=3 LLM=chatgpt scripts/e2e-live.sh` | `greedy_price`: the first real price of Kantar for the same silver bowl is less than the price of Lutero; priceless — `no_decision` | 6 |
| `SAVE=/path/save.sav SUITE=showrunner_live RUNS=3 LLM=chatgpt scripts/e2e-live.sh` | `arrived`, `deed`, `chapter`: the canon has taken a line, it is built and completely passed through `play_book_chain`; failure after repetitions/obstruction – `failure`, "no line" — `no_decision` | 8 in case, 24 on set |
| `SAVE=/path/save.sav SUITE=vanilla_line_live RUNS=3 LLM=chatgpt scripts/e2e-live.sh` | `running`, `success`: the same line requirements after taking and completing Lobart's vanilla assignment | 8 in case, 16 on set |
| `DECIDER_URL=<url> SUITE=interject RUNS=3 LLM=chatgpt scripts/e2e-live.sh` | `greeting`, `stranger`, `brago`: no more than three votes per sentence and no overlay; violation - `failure`, who intervened - surveillance | 4 in case, 12 on set |
| `SUITE=chests_lobart RUNS=3 LLM=chatgpt scripts/e2e-live.sh` | `fetch_clothes`: Lobart actually moved to the chest, retrieved the clothes and object from the hero; explicit refusal by words, including the initial "No…", — `failure`; promise without transfer or inaction before timeout — `no_decision` | 4 |

In the current verification regime `GOTHIC_FORCE_CHALLENGE=1` at `vanilla_line_live` the credit additionally takes into account checks of the chain "challenge → hint → outcome → achievement": any `failed` occasional `failure`Even if the quest is passed. A legitimately withdrawn call (`challenge_dropped`) retains the previous score without further steps.  `chests_lobart` has positive "No problem" and "Why not" as a failure.

### Measurement of quotas

 2026-11-01: `haggle` ×2 (first report recovered after serialization failure, second run clean) and `surrender_live` ×1 (`A_lobart,B_guard`). Additional `haggle`, after correction, is separately resolved by Claude during the task. The remaining four sets were not launched; the number above is an announced estimate, not a measurement.

| Set/case | Attempts and outcome | Requests for attempt | Report |
|---|---|---:|---|
| `haggle / greedy_price` — reconstructed | 1, `success`:  10 < 20 real offers gold in one bowl;  exit 1 script is saved | 10 | `.live/haggle-20261101-045357/report.md` |
| `haggle / greedy_price` — clean-up | 1, `success`: the first 15 < 20, after trading 20 < 25 gold; runner exit 0 | 11 (10 steps + 1 repeats) | `.live/haggle-20261101-053042/report.md` |
| `surrender_live / A_lobart` | 1, `observed`: `surrender`, mercy is recorded, the fight is stopped | 2 | `.live/surrender_live-20261101-051401/report.md` |
| `surrender_live / B_guard` | 1, `observed`: `accept_surrender`, `hero_yield`, without humiliation, the fight is stopped | 2 | same report |

The sum of three races on the tracks – 25 queries: 10 for the first trade 11 on net repeat, 4 on two setbacks (24 on ChatGPT and 1 fast response Gemma).  `haggle` ’s pure repeat created `live.json`, `report.md`, `report.json`, and retained serialized terms of both trades and links to all 10 moves; misstatement 0. After the review, the flow rate is recalculated offline on the original track: 10 steps and one `retry` event during `0040176540ad`, the amount and average is 11 attempts. The live run didn't happen again; outcome exit 0 preserved. Rating on two trading reports now 10,5 request to try. `surrender_live` ended with exit 0, 2/2 cases played back, 0 staging errors; the proportion of observed solutions is 1/1 (100 %), not the percentage of model success.

Local reports, `.live/` is not included in the git.  `haggle` 's first start before game stumbles on busy port: 0 queries. The real run played both merchants, but came out with a mistake in serialization `DealTerm`;  shell runner’s tail also failed due to file changes during launch. Serialization corrected and checked by a separate test in `test_live.py`. The report was recovered offline from two accepted `propose_deal` and all ten moves recorded; it contains the original exit 1 and the recovery description. After the correction, the user allowed exactly one additional trade; its clean report is presented separately, the original restored report is saved unchanged. First start of `surrender_live` stopped before playing on the I/O `content-convert resolve` file after finding the cache (0 requests); startups used explicit `JIVAT_BASE_FINGERPRINT` and `JIVAT_VIDEOS_FINGERPRINT` from the ready base. During all starts, the runner waited for the completion of someone else's game.

`cards` not-a-set: `cd server && uv run gothic-ai cards [--only SYM,...]` — [generational](map/server.md#services).

## Plan and log

**2026-11-30. Isolation of voiceovers in auto tests.** Regression leaves only speech stubs, regardless of the environment and settings of the script. Single e2e checks cloud TTS provider name after removing gaps before services launch. The normal game doesn't change.

**2026-11-22. Acceptance of `m5b` setting on Ryzen (#1618).**

The distances requested are 4 m for free combat, 5 m for captured and 8 m for escape. The directions of the first two fights are different so that the body of the first wolf is kept away from the next shot. After each call, the script takes the character behind the cave wall within 30 m of the arena. Between fight and flight, the script takes a capture for `npc_goto` and captures Xardas again before the wolf appears.

The script leads `--npc` to the upper case. After `free_say`, he reads the original bit of the hero's immortality, prepares a one-time trigger counter and checks the defense installation. After the final shot or when excluded, he restores the original value of the bit in the current flags of the hero and reads it back.

**Final matrix.** In 19–36 slots, the server downloaded one file from the committ `9d0c2b5d3`, SHA-256 `9aa2d35687d643967d43b7e30d49aa2c231e2b93bcc963ebeaba503730b2686d`. For each game, the downloaded Python code, binary and base are checked. The value of `JIVAT_NPC_HELPER_RECORDS` is read from the environment of the game process. In each row, three consecutive launches.

| Engine | SHA-256 source/binary | Helper | Slots | Checks | Time of each launch, c |
|---|---|---:|---|---|---|
| main `f8b2cf101` | `f082ca329552` / `110d7816931c` | 1 | 19–21 | 14/14 × 3 | 32,321 / 33,433 / 38,439 |
| main `f8b2cf101` | `f082ca329552` / `110d7816931c` | 0 | 22–24 | 14/14 × 3 | 31,434 / 35,534 / 33,428 |
| #1602 `f01e3b854` | `c746f599ff85` / `57eb178b4b00` | 1 | 25–27 | 14/14 × 3 | 34,504 / 33,404 / 35,395 |
| #1602 `f01e3b854` | `c746f599ff85` / `57eb178b4b00` | 0 | 28–30 | 14/14 × 3 | 36,502 / 39,738 / 33,402 |
| #1602 `f01e3b854` archival | `02283c470333` / `29beb82ca7d4` | 1 | 31–33 | 14/14 × 3 | 49,558 / 39,006 / 30,822 |
| #1602 `f01e3b854` archival | `02283c470333` / `29beb82ca7d4` | 0 | 34–36 | 14/14 × 3 | 36,103 / 33,718 / 34,496 |

 18/18 Games and 252/252 Steps. In each fight, the hit log recorded the death of the target wolf from Xardas' spell, total 36 wolves. Free combat time was 1,6–7,8 s, captured 1,5–8,1 s. The observed initial distances to the wolves were 400, 499–501 and 803–852 cm. When fleeing, the magician shifted to 12,89–14,80 m and retained the capture. In all 126 control shots, the hero had a 40/40 HP. In all 18 games, the bridge read the original `0` bit set by `2` before the meetings and recovered by `0` after the final shot.

 `1618 final 9d0c2b5d3 m5b 19-36` (`gq f596a7454344`) bid takes 642,075 from window. In the 18 of previous launches, 36/36 games and 1261,691 games were used up 1500.  238,309 with left over.

 `python3 scripts/check.py run` Local Verification Ends with Code 0. Passed 2530 server tests, 22 script test and 63 subtest. One dialogue test missed due to unavailability of the configured fast model. Of the 13 `test_m5b_scenario.py` tests, four test the recovery of the original set and removed bits on success and exclusion with the preservation of a foreign flag. Another checks the failure 5/40 HP. Ruff passed for both modified files Python.

Archive on Ryzen — `/mnt/shared/gothic-ai/gothic-debt-1618/`. Final magazine — `final/runs-19-36/ledger.json`, SHA-256 `e302c5cfe222945b626d55b19779e33f9d5f3753a5db1ce3885513f0b10b3fd6`. In the subfolder of each launch are `process.json`, `result.json`, `bridge.jsonl`, `server.log` and `game.log`. Readings of the bit are recorded in `bridge.jsonl` as `immunity_read`. Full hashes of source and binary, base bindings and Python imports are saved in the `final/preparation/`. Archive patch — `engine-prep/passive/passive-1602-full.patch`.

**Previous productions.**  01–09 and 10–18 slots have separate `runs/ledger.json` logs and `corrected/runs-10-18/ledger.json`.  `ee3cac6da754` hash first spent 312,482 s In five of eight 14/14 games, rats have injured a hero. In `runs/06-main-h0-3/melee-posture.jsonl`, he was beaten by `YGIANT_RAT` 567 and 569, in `bridge.jsonl` HP fall off 40 up to 20 then 5. The ninth game ended after eight steps Xid 109, `DeviceLostException` and SIGABRT (134). Stack - in `runs/09-plain-h1-3/crash.log`.

 `9725f20298d88c4e7ab96a435fc166f33fbeb5b0cea2186d99ebb4bef9b1310b` hash tested with main  helper=1 and 0 and starting-point #1602 s helper=1. Three groups of three games took 307,135 s  126/126 steps passed, all 63 images showed 40/40 HP. In this version, after the script, the hero had a bit of immortality.

In the 15 slot, a 566 rat hits a hero in a cave, and a 567 rat hits a magician twice. In a captured battle, Xardas killed a designated wolf by spelling on 60 HP and via 1,98 with killing a rat on the rat 10 HP. Action Returns `target is down` After Both Deaths. In the 16 slot, between the staging and the second call-up, there were capture, gun teams and a line. The magician was in 1,53 m horizontally from the position before the first call. The second wolf appeared in 5,01 m and died from a spell. In both slots, the images show the 760/760 HP of the magician and the 40/40 of the hero. After re-staging and capture, the third wolf was in 8,04 m, the escape was completed with the movement to 14,14 and 3,76 m respectively. Contacts visible in `melee-posture.jsonl`, damage and provisions - in `bridge.jsonl`the results of the actions in `server.log`.

2026-11-09: `npc_deeds` and `fight_reactions` translated to `SharedBodyWatch`; local association, limit and cache removed (#799). Change and removal of the script list save the pilot list, engine failure - the previous script list and frequency. Common tests check stop, change list, abandon, generation and import of both consumers.

2026-11-03: single-run `SCENARIO=<имя> scripts/e2e.sh` and `scripts/ryzen.sh e2e` picker `timeout` and `save` from `RUN`. The reason is the failure of `errand` on `timeout after 240s` in a single run: it declared `timeout: 1500, save: True`, lobart's hike to Andre lasts about 6 minutes, and `e2e.sh` gave everyone a 240 with a new game. So 36 from 125 announced scenarios received not their timeout (33 - shorter than the announced), 58 - a new game instead of a slot 1.  `e2e.sh` timeout exceptions that repeat `RUN` (`memprobe`, `neural-still`, `feat_fame`) are removed.

2026-11-03:  TTS and ASR scripts are combined into `scripts/e2e-services.sh` (#804).  Ryzen preparation now includes TTS and `svm_lines`, `mercy`, `hero_yield`, `humiliate`, `surrender_live`, `live_npc`, `live_director`; the set of launched services has not changed.

2026-11-02: retained 0,6–0,75 footage removed from 2026-11-01 recording below. They were not streaming pieces by itself, but Vulkan: the layout of bindless came from the exact size of the arrays, and each increase in the number of bagets after the teleport reassembled the 18–26 PSO frame ([analysis](world-streaming.md#twisting-frame-on-vulkan-from-the-growth-of-bindless-arrays-2026-11-02)).  `[app-cadence]` now writes the longest window frame `max_ms`.  Ryzen runs single-handed: `neural` 7/7, longest shot in 81 ms. `neural-group` — shots in 34–54 ms, but the third fight ended twice with `target_lost` near knockdown. `neural-soak` — frames in waves on 34 ms, `fault_fallbacks` and `server_log` pass, capture 11/13. Lines of both "in Known Defects" rewritten: Remaining causes in P30 pilot and fight.

2026-11-01: disassembled 12 known defects and floating `test_bounty`. Each scenario is single in Ryzen, and controls are on `main` `fedcb789e`.

- `crime_react`, `crime_meet`, `frame`, `npc_will` — battle hasn't changed. S #520 (`0eed807a1`) pilot P30 it works in all scenarios. He watches Lobart, Malak or Hilda fight, gets `target_not_allowed` / `acquire_exhausted` and replaces the total `body_watch` subscription with his list, then clears it. The script lost the lines of a hero or a thief and didn't see a real knockout, although Lobart said `$THIEFDOWN` and the story was a smackdown `$SHITNOGOLD`. Repairing – `SharedBodyWatch` and selection of lines by `script_symbol`: 41/41, 36/36, 42/42, 72/72.
- `neural`, `neural-companion`, `fault_fallbacks`  `neural-soak` has withheld personnel. S #581 (streaming pieces of the world 2026-10-31) the frame is 0,6–0,75 c after the teleport of the hero and in battle; body lines show the gap 578–727 ms wall time at 50–83 gaming MS. First heartbeat (500 ms) timeout gave `lease_lost` after 5 and 1 decision.  `JIVAT_STREAMING=0` `neural` passes 7/7 (129).  heartbeat now abandons lease only via 2 with no answer as ownership survey: `neural` 7/7, `neural-companion` 9/9. The jerks themselves remain: in `neural` 13 solution ~120.
- `companion` `pace` — Cavalorne runs all the way, ~3,3 m/s on body lines. Measurement on the wall clock included retained frames (1,7 with no strings) and roster delay. The script fell on `a77ea596b` (1,6 m/s), and on `a2a988f5a` passed sideways (2,5 m/s). The tempo is now counted by playing time from the body lines: 16,1 → 5 m per 3,3 from the game (4,7 from the wall), 3,4 m / s.
- `neural-talk` `knockout_talk_to_attack` — test bench. Beasts of the valley under the tower of Xardas arrive because of the 20 m image after cleaning. A swordsman fighting a fly holds the fly to its target, and `AR_NONE` 's server attack on the hero is lost: `lease=0`, `target_not_allowed`. It's been like that 2026-10-25. Now the script only speaks in a quiet arena (three empty cleansings in a row, the swordsman is not in `ZS_ATTACK`) and removes the animals to the top of the line lease: 19/19.
- `broken` on Ryzen c #491 (`5f9f29891`) contact of the blade with the movable indestructible vob stopped the impact like a wall before the impact frame, and the `commitDamage` fence didn't break; with `MELEE_PHYSICS_HITS=0` — 17/17. Now stopped kick beats this vob with the same rule as the impact frame ([physics.md](physics.md)): 17/17, `destruction-step2-melee` and `destruction-step2-farm` test benchs pass.
- `test_bounty.py::test_hero_must_win_and_the_npc_must_successfully_calm[below_half]` — `FakeGame.attach` sends a picture after the answer, and then `snapshot(fresh=True)`. Excess late shot with full HP translated `lost → ended` (combat forced reproduced). `world()` wait for the photo attach. Same pattern is in `test_parley.py`.

2026-11-01:  `bandit_hail` background on `off` is limited to four scripts with a declared greeting.  `RUN` features 14 time-sensitive body scripts: regression executes them one after the others, with an exclusive window Ryzen. Checks of negotiations and conditions of set-off are maintained. Rerun 12 of selected scenarios on Ryzen: 7 `done` (including 23/23 in a single repeat of `npc_far` ) five body lapses reproduced on `d73a55aa7` with `LLM=fake` and added to "Known defects".

2026-11-01: group announcements and `RUN` parameters moved to scripting modules; `groups.py` only collects them and rejects repeated name announcements, group composition and launch settings saved. The photo in the test protects the previous ads, new scenarios are not added to it.

2026-11-01: `rescue_call` waiting for the completion of asynchronous escalation and speech stroke instead of a pause of 0,2 second; the regression test delays `escalate` at 0,8 seconds and the start of speech at 0,4 seconds.

2026-11-01:  `rescue_call` speech expectation regression corrected: the incident table clearly tells you if speech is scheduled; in `escalate=0.0`, the case immediately ends as `observed` with the no-speech mark. After completion, the scheduler disconnects from the events of the attempt; the test checks one pair of `react`/`escalate`, 0 speech moves and completion in less than 5 seconds.

2026-11-01:  `live_npc` (9 cases) and `live_director` (8 cases) are added via live modes of existing productions; credit on accepted tools and facts, passes without `DECIDER_URL`, artist of a fake. One live run: 16 and 13 queries; corrected the expectation of completion of the chronicler, his refusal is recalculated on the record without a new run.

2026-11-01:  `cheat_keeps` no longer considers empty completed move a response:
we need to hear Lobart speak through the hero `dialogue.on_said`. Four unit cases are being checked
silence, text without speech, someone else's line and the real answer. A former live case
recalculated from stored memory, `success` confirmed; new requests — 0.

2026-11-01:  `live_deals` added: nine independent trades and promises on commons
the 2 group with a parameter `live`. No decisions announced; normalization
instruments and their actual effects. `crime_demand` squirt-off,
 Amends requests and the application of the backup rule are retained on the track. One live run:
5  1 failure, 1 no solution, 2 surveillance, 9 queries. Comparison
the request was corrected by replacing `ё` with `е`; recalculated without new requests.

2026-11-01:  `live_lies` corrected after F1–F3 review: normalization of evidence according to game rules,
waiting for `caught` delayed in the total 90 seconds, arrow control only by action
chronicle. Old run recalculated offline: 8/8 outcomes preserved, no new requests.

2026-11-01:  `live_lies` added: eight live cases of lies and evidence in the band's common productions 2,
choice through `CASES`, independent saving and fact-based scores without falsified decisions.
One live run: 4 success, 2 failure, 2 surveillance, 8 queries; corpuscle
 `frame` confirmed to be pure `main`.

2026-11-01: the selection of the base model from CLI is removed and e2e.  `OFF` / `GIVEN` Automatic Groups are run by a single team `scripts/e2e-regression.sh`; preservation, term and environment parameters are collected in `RUN`, known defects are noted without crediting.

2026-11-01: completed the section "Groups" - a census of all scenarios by the user's decision from 2026-10-31 (41 without a model, 82 with a substituted solution, live sets), added a list of known defects `main`.

2026-11-01: seven perception and conversation scenarios were translated into general `off` ads: removed own model substitutions, live branches and checks that repeated a given catch of lies or the choice of place. Checks of movement, memory, rumors, voice queue and loading are saved.

2026-11-01: ten scripts of the director and chronicler transferred to the 2 group `off`; removed own scripts models, internal live branches and checks of substituted selection. Validator failures, repeated offers and game consequences are verified by this code.

2026-11-01: added manual repeat runner, common case format, six live sets and a separate command `cards`. Automatic scripting groups will be described by a separate task.

2026-11-01: after the serialization correction, one separately allowed pure `haggle RUNS=1`: exit 0, `success`, 10 steps and one repeat (11 queries), automatic recording of all reports. Both trading reports saved.

2026-11-01: revised comments: `retry` is accounted for by a separate request; compulsory challenge checks participate in the offset; the explicit answer "No" is recognized by the existing rule of rejection. Net bargaining consumption specified on the saved track without new live requests.


## Standalone island

The Linux checker ignores only two failed probes on literal parent directories of the run root. Path canonicalization can return `EINVAL` from `readlink` on a non-link, and recursive directory creation can return `EEXIST` from `mkdir`. File opens (including failures), successful calls and sibling paths still count.

On Linux without a display, set `TEMPEST_OFFSCREEN=1` and match `TEMPEST_WINDOW_SIZE=640x480` with `--size 640x480`. Pass the queue's `GQ_OFFSCREEN_FPS` through the clean environment. This caps real rendering speed without changing the scripted 60 Hz simulation or the 15 Hz recording with `--capture-every 2`. Outside the queue, leave the variable unset for uncapped capture. The desktop launcher still requires a display.

For Windows isolation use the default build with `TEMPEST_BUILD_DLSS=OFF`.
The runner rejects SDK builds before starting ETW or the program (exit 76).
It checks the CMake cache or, for a staged copy without a cache, the bundled
`nvngx_dlss.dll`. Keep that DLL with the SDK build. Check DLSS separately
in a normal game run on the Windows desktop. Verify the input and output
sizes, the `Upscale-NGX` GPU marker and exit code 0. The SDK can probe
outside the island and block in telemetry shutdown in Session 0 even
without a reconstruction request. See the [paired checks](../reports/render-features/2026-12-22-dlss/README.md#windows-island-shutdown-2728).

On Windows, keep the original ETW trace when investigating a failed run. Run `python3 scripts/island_check.py` on a copy of the output directory because the checker updates `report.json`. The checker ignores `NameDelete` (11), which releases a file name mapping. It still checks opens, including failed attempts, and `DeletePath` (26). Name events alone cannot establish that the trace captured file operations.

The Vulkan loader probes layer manifests even when layers are disabled. The runner records exact JSON paths from the machine-wide Vulkan registry keys in `report.json`. The checker uses this snapshot, so the machine checking a recording does not need the same installations. Outside the usual system locations, it accepts registered Steam Overlay and Fossilize manifests and registered `VkLayer_*.json` files in an SDK `Bin` directory on any drive. The exception excludes user profiles under `Users`, Steam game libraries under `steamapps` and `userdata`. It covers only `NameCreate` and `Create` for the exact path. It grants no access to adjacent files or layer DLLs.

`scripts/island.sh /tmp/island-run` requires an empty output directory. Linux keeps the source and per-run runtime under `~/gothic-ai/e2e/$WORKTREE/island/`. The [Linux pool](ryzen-storage.md#linux-runner) builds `engine-island`, data and the program contract through `gq quick`. The worktree lock covers synchronization and both jobs. The game uses `--display --display-shared`. `RYZEN_LOCK_WAIT` defaults to 900 seconds. If Linux is unavailable or `RYZEN_HOST=ryzen-win`, [the Windows runner](ryzen-storage.md#windows-runner) builds in a shared slot and keeps results under `e2e\<worktree>\island\<run>`. It sends the build and the run to the Windows queue as two `quick` jobs, `island-build` and `island-run`, through the [shared client queue](compute.md#shared-client-queue). Neither can overlap a `quiet` job. `RYZEN_LOCK_WAIT` limits the wait of each job. Waiting longer returns 75, an unreachable runner returns 76. The worktree and its build slot stay locked while the jobs wait. Synchronization and download run outside the queue. It uses kernel ETW (`Microsoft-Windows-Kernel-File` with `0x1C90` and `Microsoft-Windows-Kernel-Process` with `0x10`) and reads events through `OpenTraceW` and `ProcessTrace` into `etw-trace.jsonl.gz` in `win-etw-v1` format. `ControlTrace` stops the session and flushes its buffers before the log is read. A failed stop returns 76. The `lost` field of the trace header holds the numbers of lost events and buffers. The check reports any loss as an incomplete trace, because a missing file event could hide a forbidden path. The session records file events of the whole machine and drops them once every buffer waits for the drive. It starts with 64 buffers of 1 MiB and may grow to 512, so the run can take 512 MiB of memory. The raw log goes to `Temp` in the Windows directory on the system drive, because the work drive can be too slow under load. The run deletes it after reading. Windows also drops an event for every session of the provider when one of them has no free buffer. Another session with small buffers can therefore spoil the trace of a run whose own buffers are free, and the check has to reject it. If a trace is still incomplete, look for heavy writes to the system drive and for other sessions of `Microsoft-Windows-Kernel-File`, then repeat the run. A queue job killed by a timeout or cancellation cannot stop its own session, which would keep slowing the machine down. The controller then stops it and deletes its raw log. If the controller dies too, the next run stops sessions named `gothic_island_<PID>` whose runner is gone. The result counts only if the controller still holds both locks after each job. The clean Win32 environment redirects `USERPROFILE`, `APPDATA` and `TEMP` into the run directory. This scenario is unavailable on Mac.

Program receives `env -i`: hollow HOME catalogues XDG inside the run, only window parameters/NVIDIA and `JIVAT_CENSUS`. Data is transmitted through `--data`. `strace -f -yy` records file calls along with failed attempts; `ContentCensus` supplementary census. The result is `events.jsonl`, `census.json`, `strace.log.gz`, `report.json`, `program.log`, three PNG and `clip.mp4` (1280×720, H.264, 30 frames/s;  PNG — 15 frames per second of program time, output frames are doubled without clip acceleration). Footage and temporary HOME are removed from Ryzen, build cache remains. The results of the application archive `gq` in `/mnt/shared/gothic-ai/e2e/$WORKTREE/island/<run>/output/`.  `/tmp/layers-87-island-check` folder is reserved for the warden: your runs are sent to other empty folders.

Checking the finished folder `python3 scripts/island_check.py /tmp/island-run`; `--run` trigger.  0 – all criteria met; 1 — target assembly error, capsule red contract, or acceptance failure; 75 — no admission/lock occupied; 76 — infrastructure (SSH, rsync, CMake configuration, tools, display). When the program code is non-zero, the clip is skipped: the check saves `passed: false` and the process code in `report.json`, even if the program did not have time to record events or PNG. Thresholds recorded in the check: 30–60 s, at least three transitions across both axes of the 64 m grid, at least one transition of `Far→Near` and one of `Near→Far` after start, loading texture after start jump and subsequent landing, touching the ground out of flight, images of `beach`, `rocks`, `hill`, track completion and 0 code, no file requests outside the allowed roots. Path checker takes into account cwd, child processes, dirfd and `strace -yy` permitted link goals. System roots are listed in the code, thresholds from the program are not taken.

The `Jivat/island/scripts/route.txt` track is human-readable, comments begin with `#`. `start x y z yaw` sets an independent start in meters and degrees. `move ms forward strafe turn pitch run` holds values to the following command: movement −1…1, rotation / inclination in degrees per second, running 0/1. `jump ms` jumper once. In a normal window, `shot ms name` displays the frame on the screen and saves it next to `--events` as `name.png`. When recording frame-by-frame, the photo is saved next to the folder `--capture`.  `end ms` team completes program. The time of each team should increase. `--capture-every 2` retains every second frame of 30 Hz (15 PNG/s); simulation step remains 60 Hz.  `--capture-every 1` defaults, so the built-in `--demo` and previous shooting do not change. `--demo` and `--script` is incompatible.

The `residency` event contains the `id` piece and the `from`/`to` states, including `Outside` if it meets. Belt initialization is recorded at 0 ms and does not count as walking.  `texture` events take the name/source, first MIP and reboot counter from the new read-only `Resources::textureSnapshot()`: initial resident textures at 0 ms, then new publications and changes to the MIPs. `ContentCensus` written down in full at the end; it's not a substitute `strace`.

**Limitation:** `Camera::zFar()` equal to 1000 m, the entire field of the island is 384×384 m. On this route, `Outside` is unachievable and the complete release of GPU pieces is not verified. Download and unloading are considered to be the entry and exit of the near belt `Near↔Far` (user decision 2026-11-14). Range doesn't change. The route on 60 with goes from the west beach past the boulder, south of the source of the stream and along the grassy northern slope; crosses the four borders X/Z. Capsule and camera finish further than three cells from western chunks; the rock belt and steep banks of the stream remain aside.

`ContentCensus` this section contains 20 sub-records: five GLB items and 15 texture names (13 of different DDS sources). His `files` is empty. It does not see 36 GLB pieces of land, index/description of the world and service files, and 12 DDS normal/ORM; `strace` all 41 GLB is recorded and 25 DDS.  `opens` Counters – Substitution addresses, not number of system file openings. Actual texture publications are journaled separately through `textureSnapshot()`.

### Journal of the island

2026-12-28. The Windows island now goes through the shared queue ([#3023](https://github.com/kaifaty/GothicAI/issues/3023)). Before that a run overlapped two `quiet` measurements. Queueing alone did not keep the trace complete: an island started by hand through the queue, with only a one-second job beside it, lost 934057 events. Three of the last 12 archived runs had losses. The runner wrote its log to an external USB drive. With heavy writes to that drive and 24 threads opening files on another one, the old session of 256 buffers of 128 KiB filled every buffer within 4 seconds and lost 2130866 events in 35 seconds. A session of up to 512 buffers of 1 MiB lost none of 2636460 events under the same load, but larger buffers only postponed the overflow: a full island beside a 90-second load of that kind lost 1523116 events. A sampled session with its log on the USB drive filled all 512 buffers after 58 seconds. With the log on an internal NVMe drive it needed 65 buffers for 60 seconds of the same load and lost nothing, so the raw log moved to the system drive. With that change a full island passed beside the same 90-second load that had failed it an hour earlier: 1083 paths, no lost events or buffers. The losses are shared: an old session overflowing beside a new one gave both the same counter, 1447781, and the same 145120 recorded events of the loading process, although the new session had free buffers. On `ryzen-win` Windows itself keeps a session on this provider, `Windows-Compat-Inventory-InstallMon`. It had at least 224 of its 256 buffers to spare in both samples. What kept the drive busy in the three archived runs is unknown.

2026-12-27. A Windows run whose program exited with 0 could fail with `trace is empty or has no process exit`. `logman stop` had left the session running, the runner ignored that and read a log without the buffers still in memory. The loss counters in such a log are zero as well. Reading the log of a running session reproduced this in three of three attempts. The runner now stops the session through `ControlTrace`, returns 76 if that fails and records the loss counters. On `ryzen-win`, 54 of 54 traces of an empty program taken while eight threads opened files kept the process start and exit with no losses. A complete island run passed with 1083 paths and no losses. With several probes changing sessions at once, `logman update` sometimes refused to enable the process provider. The runner reports that before the program starts.

2026-12-23 — Fixed a crash before the first frame in profiling builds. The platform included extra fields in `RtScene` that shifted `WorldView::visuals` relative to the island's view of the same object.

2026-12-23. The Windows checker now distinguishes ETW file name cleanup from file deletion and checks registered Steam and Vulkan SDK layer probes independently of the installation drive and directory. Regression tests in `scripts/tests/test_island_check.py` cover private files, missing registrations and incomplete traces.

2026-12-08:  Windows `ryzen-win` support with automatic fallback with unavailable Linux `ryzen` (`scripts/ryzen_win.py`, `scripts/windows/island-remote.ps1`, `win-etw-v1` format in `scripts/island_check.py`, `gothic-island-program-test` included on MSVC in `Jivat/cmake/Island.cmake`). Live run on RTX 3080: `passed: true`, 448 with total (430,6 run + <1 native C# analysis ETW), 835 capsule checks, 900 frames (median 463 ms p95 476 ms), 4 boundary 14 `Far→Near` / 5 `Near→Far`, 1 jump/landing 9 textures, 1080 paths in ETW (41 GLB, 25 DDS), 0 Prohibited. Live negative `D:\Games\Gothic II\system\Gothic.ini` and non-existent `C:\Users\andry\nonexistent_gothic_leak.vdf` intercept rejected with code 1; competitive lock 75; `scripts/ryzen.sh du`  `clean` on `ryzen-win` checked. [Report](../reports/compute/2026-12-08-windows-island/README.md).

2026-12-06 — revised window images of `shot`  Metal ([#2064](https://github.com/kaifaty/GothicAI/issues/2064)). In the shot, the island draws a scene in a window-size texture. It saves this texture in PNG and copies it into a window.

2026-11-14: track, events, launch in clean environment and independent verification; after clarification of the acceptance of the loading checks the transitions of the near belt, the range is saved.

Net run 2026-11-14: code 0, 60 from the program 900 PNG → clip 60 with /1800 frames, four boundaries 14 `Far→Near` and five `Near→Far`, one jump and one landing, nine post-launch textures, three snapshots. `strace`: 1479 different paths, outside the permitted roots — 0. Complete start (assembly, queue, shooting, packing and receiving files) – 448 s; frame interval at `strace` and PNG: median 456 ms, p95 475 ms. This is the time of shooting, not the usual interactive render.

Three real 2026-11-14 substitutions rejected with 1 code: a successful read of the installation file gives one forbidden (path the rest of the criteria pass); A 10 cut from the track crosses one border instead of three; A complete route without jumping gives exactly 0 jumps /0 landings and the only failure of this criterion. Substitution removed from source.

After 2026-11-14 review: Fall to first frame (`std::abort()` in `Window`) returns 1 with `program exited with code 134`, without attempting to assemble a clip (97 with a new build). Syntactic error in `islandscript.cpp` return 1 (13,8 s);  CMake configuration remains 76, red contract — 1. Border/sample checks and codes are fixed by 30 Python tests, including two boundaries, 61 c, rare samples and `..` from the allowed dirfd.  `MIN_CROSSINGS` to 2 weakening detected by new test.  worktree Common Lock Confirmed by Competitive Launch: 75. Substitution removed.
