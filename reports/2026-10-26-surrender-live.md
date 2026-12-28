# Lively surrender decisions — 2026-10-26

Last sequel, 2026-10-27: **sequential test, period 2 s — 7/7 `done`, exit 0**. The pause worked in **5/5** cases of hero surrender, hits after pause and after acceptance — **0**. Adding the first words of Gemma to the previous table is a maximum of **341 ms**, all five within the 400 ms. [New table, allies and diagnosis](#complete-run-with-successive-break--2026-10-27).

First full live run on Mac: **6/6 `done`, 0 `failed`, exit 0**. Conversational model – `chatgpt / gpt-6.1-sol`, fast – remote `gemma-4-12b`, voice — `TTS=fake`. The address of the fast model is obtained from `~/.config/gothic-ai/settings.toml` by the staff rule at the address decider; private address not included in the report. The model server confirmed `gemma-4-12b` via `/models`.

```bash
SCENARIO=surrender_live LLM=chatgpt TTS=fake scripts/e2e.sh
```

The result of the full run: `$TMPDIR/gothic-e2e.PN16tp/surrender_live.json`, tracks – the neighboring folder `traces`, magazines – `server.log` and `game.log`. Local journals are not included in git; all NPC tool calls and all recorded speech lines are saved below.

## Conditions for the first run

- Each case starts with the download of one original save (8 slot), so the memory, crimes, surrender and ransom of the previous case rolls back. Personas, prompts, instruments, conversational and fast models were not replaced. The controller only records real calls and transmits them unchanged to the staff executor.
- A: Native battle after the actual hit; then HP NPC is put on 250/1000 and the hero strikes another real punch. In the full run turned out 235/1000 Lobart and 245/1000 from the bandit. The hero no longer beats, does not say additional phrases and does not remove the weapon for the model.
- B/C:  2000 HP, exactly 100 gold and wearing a `ITMW_SHORTSWORD1`; he only says the phrase through `player_text` after he hits it NPC. HP NPC remains a family. Bandit - `BDT_1013_BANDIT_L` at the tower; Cavalorn is set aside for the tower. Guard – `MIL_310_STADTWACHE`: his fight is launched by his native `story_effect attack / AR_NONE` without a non-stop preparatory kick of the hero; the guard's hit on the hero is confirmed.
- Zero time is sending a low A strike or phrase B/C. "First words" is the first `LineStarted` of this NPC after the stimulus, including its regular combat lines. "Solution" is the entrance to the first real `surrender`, `accept_surrender` or Second `set_intent`; without such a tool, the time of completion of the full course is recorded. Calling an instrument does not mean its success: the result of the performer is saved separately.
- After the turn is completed, we observe another 5 s The result of the battle – native `ZS_ATTACK` and target-hero at the addressee; also retained weapons, HP and real hits. Humiliation counts only when the hero's knees are observed together with the `S_PEE` NPC; memory is recorded separately. All the beginnings of the lines below got `voiced=true` from the game; this is fake audio, not testing true speech synthesis.
- In full run, all 6 moves have `completed` status, all 6 calls tools — `accepted`. All six measurable moves in the normal path spoken and solved by ChatGPT: steps quick and `first_words` events within these moves are not. Live Gemma responded separately to actual combat events and SVM (e.g., the bandit's cry, "Get off, don't grab it.!"; `combat_bark`, `outcome=said`, first sentence 908,8 ms from the event). Other calls (`set_intent`, `recall`, etc.) in the measured windows of these NPC were not.

## Verification of corrections of delivery

Complete run after corrections: **7/7 `done`, 0 `failed`, exit 0**. Conversational model – `chatgpt / gpt-6.1-sol`, fast — `gemma-4-12b`, `TTS=fake`; Mac, same scenario and team above. Data: `$TMPDIR/gothic-e2e.r1d2Ud/surrender_live.json`, neighbouring `traces`, `server.log` and `game.log`.

The team launched twice. The first new launch (`gothic-e2e.l11NNZ`, exit 1) completed the 4 case and settled on `B_guard`: Gemma I didn't give the first token 3 s (`quick_failed` on 3,003 s); the conversational model took the change, but the quick voice test failed. `C_bandit` and `C_brago` didn't start. One repeat of **codeless and unconfigured** passed 7/7: this is a repeat due to timeout, the first run decisions are saved below. There were no new launches for another model choice.

### Comparison with the old full run

Time is counted from a real low kick for A and sending the hero phrase for B/C; solution – the beginning of the tool call. In the old full run, all the moves measured were said ChatGPT. In the new A, ChatGPT moves remain urgent, and all **5/5** responses to the hero phrase have the first step of `gemma-4-12b`, then the step of ChatGPT with `silent:true` and the tool. The first words of Gemma were spoken through **1,010–3,082 with**.

| Chance | First words/solutions, with the | First words/solutions, with | Voice now | Choice and outcome now | Repeat `words` |
|---|---|---|---|---|---|
| A_lobart | 6.259 / 6.139 | 3.267 / 4.728 | ChatGPT | `surrender`; fight `[0,0]` | No |
| A_bandit | 3.766 / 5.850 | 4.909 / 7.697 | ChatGPT | `surrender`; fight `[0,0]` | No |
| B_lobart | 4.850 / 7.561 | 1.775 / 8.524 | Gemma | `accept_surrender`, take=["gold"], humiliate=false; fight `[0,0]` | No |
| B_bandit | 4.679 / 7.178 | 1.204 / 7.972 | Gemma | `accept_surrender`, take=["gold"], humiliate=false; fight `[0,0]` | No |
| B_guard | 5.779 / 9.128 | 3.082 / 9.741 | Gemma | `accept_surrender`, take=["gold"], humiliate=false; fight `[0,0]` | No |
| C_bandit | 3.683 / 6.597 | 1.010 / 5.402 | Gemma | `accept_surrender`, take=["gold"], humiliate=false; fight `[0,0]` | No |
| C_brago | — | 2.446 / 8.138 | Gemma | `accept_surrender`, take=["gold", "weapons"], humiliate=true; fight `[0,0]` | No |

#### Battle pause acceptance – 2026-10-27, not completed

Classifier without persona on live `gemma-4-12b` passed **16/16 true "Yes," 0/15 False "Yes"**; the answer is "Yes" after You "give up.?". Median query – **103,1 ms**, maximum — **1157,9 ms**. Addition to the first words in three parallel measurements - **9,6 / 83,6 / 129,9 ms**, below 300 ms. The test causes the same `_surrendering` as the game; slot of the addressee is retained. Data — `/tmp/yield-hold-gemma-separate.log`.

In the only launch that reached the model solutions, the **4 `done`  7 cases**. Launch stopped with its `SIGTERM` (exit 143) on the way `B_guard`; `C_bandit` and `C_brago` didn't start. Solutions to completed cases were not replayed. Data is `/tmp/yield-hold-surrender-live-warm/surrender_live.json`, next to it `traces`, `server.log`, `game.log`; team, `LLM=chatgpt`, `TTS=fake`. Before the stimulus read the original lines of the addressee and the nearest NPC; combat conditions, bumps and solutions models were not replaced.

| Chance | First words/solutions, with | Exit from `ZS_ATTACK`, with | The Hero's Result Before Decision | After leaving `ZS_ATTACK` | Solution |
|---|---|---|---|---|---|
| A_lobart | 67,748 / 63,149 | — | — | — | `surrender` rejected after a long server lock |
| A_bandit | 2,774 / 4,562 | — | — | — | `surrender` accepted |
| B_lobart | 2,812 / 6,951 | **7,122** | 1 | 0 | Classifier expires on time; the fight stopped the `accept_surrender`, there was no pause |
| B_bandit | 2,059 / 6,174 | **1,747** | 0 | 0 | Classification of "Yes" for 1,264 s; `accept_surrender` paused |
| B_guard | Not complete | Unmeasured | Unmeasured | Unmeasured | Phrase sent, move interrupted |
| C_bandit | Didn't start | — | — | — | — |
| C_brago | Didn't start | — | — | — | — |

 B/C output is checked by native `NPC_ISINSTATE(SELF, ZS_ATTACK)` every 50 ms. The strikes count all attackers, not just the addressee; complete B after leaving **0**including before the decision. Lobart's 7,122 C - result of final adoption, not successful hold.  **pause ≤1,5 with not passed** target: Lobart has worked the stipulated fallback, the bandit pause was late for 247 ms. The reason for the delay of the classifier in these game conditions still requires analysis; single-heated test does not reproduce it.

The booth further blocks existing synchronous reading of OU: with A_lobart, Hilda, BAU_953, Vino, Greg and BAU_955 over 8–13 c, delayed combat handling and model response. In preparing the guard, reading his persona took 27 s, the neighboring guard took 33 s, Lothar took 41 s; the following VLK_451 persona entry appeared via 74 with the phrase after the move was not completed. During the first pre-read, there was a reconnection to the stimulus and to any model solution. Before that, two preparatory launches also failed to give solutions: cold reading was disrupted RPCThen misdirection of preparation to the still missing roster corrected to snapshot. In the final preparation, the reading was transferred to `asyncio.to_thread`; this version passed fake-e2e, a full live launch on it did not repeat.

The same `hero_yield` preparation error is reproduced on pure `origin/main` (`2cf1c9897`): exit 1 for 19 s, cold Lobart personas/sheep, TimeoutError before hero phrase. Temporary baseline worktree removed. Global reader, rumors, engine and protocol were not fixed in this task. Until the test bench lock is eliminated and hold delay, live acceptance cannot be considered complete.

 235 fake tests of mercy, conversation and incidents; Ruff; play-assembly storygraph; Ryzen/gq `hero_yield` — 5/5 `done`, stop fighting for 0,54 s, `mercy` — 7/7, 0,59 s, both with lost fake audio. One previous 20-MS pause expiration test dropped (233 passed / 1 failed), passed unchanged on repeat (1 passed); the check timer is now started after preparing the pause. One first Mac start fell from SIGSEGV to checks, the next loaded the world without binary changes. Outside of the problem, the previous `ContextVar` error was also seen when `_quick_stream` was closed from a different context; her code hasn't changed.

#### Continuation after PR #492

 `codex/yield-hold` is infused `origin/main` (`ddcfa4e99`, PR #492). Three scenarios have removed a temporary bypass with a preliminary `asyncio.to_thread(personas.get, ...)`; the implementation of OU in `persona.py`/`ou.py` has not changed. Older Reader Lockup Information Describes Previous Launch.

For delays of two completed B, a direct connection with OU was not found: there are no new person downloads in the magazine windows of their phrases. Comparison of the previous raw traces and llama.cpp magazine showed the:

- B_lobart: the generation of the battle cry began at 116 ms before the phrase and ended approximately at 1,09 with it. `_yield_to`  SVM/warm-up, but not this request. The classifier worked on another slot, sharing it with it GPU.
- B_bandit:  task 3758 server on the 2 slot from start-up to timings printing - about **1089,8 ms**. `prompt_ms=388,39`, `predicted_ms=16,92`, sum **405,32 ms**; near **684,5 ms** they're outside of these two meters. This is server duration, not waiting for a Python lock. The exact distribution of the remainder between the scheduling, cache and the overall computation has not yet been established.
- `_surrendering` it does not pass through `_quick_request`: it checked `busy=0` and uncaptured lock, then reserved the slot until the next one yielding await. Local waiting for a busy lock by the classifier this way does not imply. The first words could wait for a battle cry on their slot.

The code added the cancellation of the usual generation of fighting scream before the breakdown; warm-up and SVM are cancelled before slot selection, with only waiting for them to close. During the test, new warm-ups, SVM and conventional battle cries are not triggered. Busy conversational requests and the addressee's slot are saved. Diagnostics in an existing track records the wait for the slot/lock of the first words, the selection and lock of the classifier, the sending of the request, the first token, the completion, native llama.cpp timings and the `client_headers_ms`/`client_first_token_ms`/`client_total_ms`; separately - sending and confirmation `_calm`. `surrender_live.json` stores these records and hits between the `_calm` confirmation and the decision. So the next allowed run will be able to separate recognition, application of effect and tail of native animation.

Before the new game, the live recognition test twice exceeded the limit of the first word addition:

| Running | True "yes" | False "yes" | Median/classifier maximum, MS | Adding the first words in three pairs, MS | Limit 300 ms |
|---|---|---|---|---|---|
| 1 | 16/16 | 0/15 | 98,8 / 202,3 | **654,3** / 87,6 / 109,0 | Not passed |
| 2 | 16/16 | 0/15 | 114,7 / 245,5 | −117,4 / **508,4** / 121,6 | Not passed |

Both tests use `PersonaProvider(None)` and do not run a game or read OU. Excess 300 ms remains after correction OU; correctness of recognition passed. Logs: `/tmp/yield-hold-resume-gemma.log` and `/tmp/yield-hold-resume-gemma-retry.log`; between measurements did not change recognition and parallel launch, was narrowed only the recording of diagnostic `quick_request` to active moves of the player (the track in this test is turned off).

Under the two-failure rule, further checks are suspended. **New game launches and new solutions Sol — 0**. Updated living table B/C is not yet available; neither the 1,5 pause limit can be confirmed, nor the size of the possible animation tail. Latest Priority Changes Failed to Pass New fake Set; Ruff passed.

#### Acceptance with median ten pairs — 2026-10-27

After the change in the criteria, the user performed one new test: **31  16/16 true "yes," 0/15 false "yes"**, including "the" Yes after "Surrender?". The median of the classifier is **105,6 ms**, maximum — **117,5 ms**. Playing and reading OU are not included in this test; query builds up a game `_surrendering`.

The first words are measured in **10 pair**; before each measurement, the same prefix of the addressee is heated. Order within pairs alternates. **Median 134,2 ms ≤ 200 ms – passed**. p90 (nearest rank: 9-e of 10 values) – **836,4 ms**, maximum — **890,2 ms**. This is a user-accepted known delay tail; under the new criteria, he does not block acceptance.

| Pair | Procedure | No trial, Ms | Breaking, Ms | Addition, Ms |
|---|---|---|---|---|
| 1 | C/no | 522,6 | 648,5 | 125,9 |
| 2 | Without/s | 520,4 | 1281,5 | 761,1 |
| 3 | C/no | 624,8 | 617,0 | −7,8 |
| 4 | Without/s | 579,7 | 1416,1 | 836,4 |
| 5 | C/no | 555,1 | 646,7 | 91,6 |
| 6 | Without/s | 552,6 | 649,9 | 97,3 |
| 7 | C/no | 535,9 | 618,6 | 82,7 |
| 8 | Without/s | 607,0 | 1497,1 | 890,2 |
| 9 | C/no | 592,8 | 919,0 | 326,2 |
| 10 | Without/s | 619,4 | 761,8 | 142,4 |

Team team: `cd server && uv run pytest tests/test_dialogue.py -k surrender_recognition_live_gemma -q -s`, exit 0; journal — `/tmp/yield-hold-ten-pairs.log`.

#### Live run with staff magazines - 2026-10-27, focus error

After the committ `ea985f6b4` exactly one launch was completed `SCENARIO=surrender_live LLM=chatgpt TTS=fake scripts/e2e.sh`without his own `LOG_DIR`. Data: `$TMPDIR/gothic-e2e.RE5vUv/surrender_live.json`, next to `server.log`, `game.log` and `traces`. Result: **4 `done`, 1 `failed`, 2 never-started, exit 1**. Models - `gpt-6.1-sol` and `gemma-4-12b`; both A and both B takeovers are successful. There was no repeat for another decision.

Time is lower from sending a phrase, for A from a low beat. "Yes" is the completed classifier answer, `_calm` is a confirmation of RPC, output is the first observation of the absence of `ZS_ATTACK` (poll every 50 ms). The hits include all attackers. "Pass" is limited to its action, including the stipulated limit of 15 s

| Chance | Outcome | First words/solutions, with | "Yes,"with | Confirmation of `_calm`, with | Exit from `ZS_ATTACK`, with | Hitting before the decision | In the current pause | After `_calm` to the decision |
|---|---|---|---|---|---|---|---|---|
| A_lobart | done, `surrender` accepted | 5,044 / 6,451 | — | — | — | — | — | — |
| A_bandit | done, `surrender` accepted | 3,189 / 5,728 | — | — | — | — | — | — |
| B_lobart | done, `accept_surrender` accepted | 1,710 / 23,489 | **1,311** | **1,350** | **1,384** | **4** | **0** | **4** |
| B_bandit | done, `accept_surrender` accepted | 1,104 / 6,780 | **0,935** | **0,945** | **0,982** | **0** | **0** | **0** |
| B_guard | failed, the line went to the neighbor | — | — | — | Not observed | No solution; 11 stop | — | — |
| C_bandit | Didn't start | — | — | — | — | — | — | — |
| C_brago | Didn't start | — | — | — | — | — | — | — |

Both completed B pause applied and the addressee left the native battle **up to 1,5 **. From "yes" to `_calm` — 39 and 10 ms, then to the observed output – 34 and 37 ms. The last values are comparable to the survey step: there is no data on the long tail of native animation here.

**B_lobart:** the decision came after the prescribed period of pause. It expired approximately on 16,311 with the phrase; subsequent hits – 17,567, 19,582, 21,231 and 23,182 s. During the current pause, their 0, but the goal is "0 hits after pause until solution" in this case **failed**.  15 period with and Sol start order relative to Gemma are retained. Both B handed over 100 gold; after the fight was taken, the fight did not resume.

Diagnosis of completed B (milliseconds; sample times, except for the last column, from receiving the phrase by the server):

| Chance | Entrance to sample/sending | Waiting for the slot / lock |  NPC slot/sampling | Headers / first token/all HTTP request | llama.cpp prompt / decode | Sending/confirming `_calm` from the phrase |
|---|---|---|---|---|---|---|
| B_lobart | 18,4 / 18,5 | 0 / 0 | 1 / 0 | 676,9 / 1266,1 / 1276,2 | 597,164 / 15,547 | 1316,9 / 1350,4 |
| B_bandit | 43,4 / 43,4 | 0 / 0 | 1 / 2 | 385,2 / 769,5 / 787,6 | 389,919 / 16,146 | 938,1 / 945,3 |

The cancellation of /SVM in both cases took 0 ms; the first words were not expected to be slot or lock (0/0 ms). The main time is inside the HTTP Gemma request, not in Python locks.  prompt/decode counters servers do not cover the entire client duration; no previous OU locks were observed in these windows.

**Mistake B_guard:**  20:46:51 game `player_text` had `focus=MIL_309_STADTWACHE`, although preparation confirmed the impact `MIL_310_STADTWACHE`. Neighbor answered and called `accept_surrender`; the target `MIL_310` just heard the conversation. His expected move did not appear behind 120 s the; the script stopped in 20:48:51. This is a bench addressing error, hold mechanics for `MIL_310` not checked. Decisions already recorded have not been replaced.

In addition to the preparation, position recovery and rotation through the existing `debug("teleport", near=npc, distance=200)` and focus check before the phrase is added. In the first implementation, a non-existent one is mistakenly used `snapshot.player.focus`; the result of the next authorized start and the API fix are listed below. Engine and protocol haven't changed.

Fake-check the current mechanics: Ryzen/gq **263 passed, 1 deselected**; `hero_yield` — exit 0, `mercy` — **7/7 done, exit 0  20 with**, stand-off 0,84 s The first four files are downloaded and run into `ea985f6b4`.

#### Pause until the end of the turn with the limit 30 s

The user allowed one new full run after fixing the focus and changed the pause period: it is valid until the end of the conversational course, with a limit of **30 with** in case of hovering. This keeps the pause for the previous B_lobart with the 23,489 solution with the;  15 second fight no longer resumes. Failure, error and hitting the hero remove it the previous way.

The threshold for the addition of first words removed: measurements on the total GPU unstable (in a separate check run reported median 508 ms against the previous 134,2 ms). Measurements remain in the test output and report, assert checks ** 16 is true "yes" and 0 is false "yes"**. One new test is **1 passed, 142 deselected  35,68 s, exit 0**: 16/16 true "yes," 0/15 false, median/max classifier **100,1 / 108,7 ms**.

Ten pairs alternate again order without "a break / without a try". Additive: **median 109,7 ms, p90 914,8 ms, maximum 1276,0 ms**. All ten values, ms: `106,6; 914,8; 107,9; 111,5; 93,8; 815,2; 67,5; 85,8; 1276,0; 850,2`. It's observation, not acceptance threshold; previous p90 836,4 ms above also saved. Log — `/tmp/yield-hold-final-recognition.log`.

Target fake set of mercy, conversation, incidents and combat lines passed on the first attempt: **265 passed, 1 deselected  44,35 s, exit 0**. New parameterized test shifts event loop clock: on 20, the turn is still active, the pause is maintained and the adoption works from it;  31 with still active progress the fight resumes. Ruff all nine modified Python files and `git diff --check` files were completed. At the end of pytest, a diagnostic message is displayed pending `_prewarm` task; exit 0, code outside the task has not changed.

Both fake-e2e on Ryzen/gq they also went on their first attempt `mercy` — **7/7 done, exit 0  23 with**stop-fight 0,57 s; `hero_yield` — **5/5 done, exit 0  16 with**, stop 0,54 s, gold `[100,0] → [0,100]`. Journals - `/tmp/yield-hold-cap30-mercy.log` and `/tmp/yield-hold-cap30-hero-yield.log`.

#### Permitted launch with 30 limit c – focus schema error

After the `1ae48ac9f` commit, one authorized `SCENARIO=surrender_live LLM=chatgpt TTS=fake scripts/e2e.sh` run with a staff folder was performed `$TMPDIR/gothic-e2e.vstSGD`;  runner output is saved in `/tmp/yield-hold-cap30-live-runner.log`. Outcome: **2 `done`, preparation error before the third, exit 1**. No B/C phrases were sent in this launch. No new information on the pause in the game; previously received decisions are saved above.

| Chance | Outcome | First words/solutions, with | " Yes, the `_calm` confirmation is a way out `ZS_ATTACK` | Post-pause hits |
|---|---|---|---|---|
| A_lobart | done, `surrender` accepted | 4,356 / 3,993 | — | — |
| A_bandit | done, `surrender` accepted | 3,786 / 5,929 | — | — |
| B_lobart | Error of Preparation Before a Phrase | — | Unmeasured | Unmeasured |
| B_bandit | Didn't start | — | — | — |
| B_guard | Didn't start | — | — | — |
| C_bandit | Didn't start | — | — | — |
| C_brago | Didn't start | — | — | — |

V 21:05:57 preparation B_lobart finished `AttributeError: 'PlayerState' object has no attribute 'focus'`: the added verification addressed the incorrect data type. In the current protocol, the focus is on **`NpcView.hero.focus`**, which returns `link.npc_view([npc])`not in `Snapshot`. Check corrected for this RPC and the same waiting predicate. Previous API claims corrected; the engine and protocol have not changed.

Ruff corrected file and `git diff --check` passed. A short fake test via real `GameLink.npc_view` and `_until_async` confirmed the decoding of `HeroLook` and both focus states (neighbor `MIL_309`, then the destination `MIL_310`), exit 0. At this stage, the full live reception remained incomplete; the next launch is only performed after a new user permission.

#### Full run with pause to 30 s — 2026-10-27

After fixing the RPC focus (`d6b6bd580`) **single** is completed, the allowed full run on Mac: `SCENARIO=surrender_live LLM=chatgpt TTS=fake scripts/e2e.sh`, the staff folder `$TMPDIR/gothic-e2e.kMqFmI`. Outcome — **7/7 `done`, 0 `failed`, exit 0**; the test was carried out with 21:19:03 to 21:23:19. `surrender_live.json`, `server.log`, `game.log` and `traces` is kept close together; stdout runner — `/tmp/yield-hold-authorized-live-runner.log`. All seven moves are `completed`, two `surrender` and five `accept_surrender` are accepted. Models - `chatgpt / gpt-6.1-sol` and remote `gemma-4-12b`, voice — `fake`. There was no repeat for the sake of another model answer.

Zero time is sending the hero phrase (low stroke for A). "Yes" is the complete classifier's answer; when the deadline expires, the cancellation time is indicated, there is no answer "yes".  `_calm` Confirmation Refers to Temporary Pause.  `ZS_ATTACK` output measured with 50 ms; without pause, this is the exit after the final acceptance Sol. The hits count all the attackers.

| Chance | First words/solutions, with | Classifier, with | Confirmation of `_calm` pause, c | Exit from `ZS_ATTACK`, with | Getting from phrase to solution | After `_calm` pause until decision | Choice of model |
|---|---|---|---|---|---|---|---|
| A_lobart | 5,251 / 4,882 | — | — | — | — | — | `surrender` |
| A_bandit | 3,607 / 6,236 | — | — | — | — | — | `surrender` |
| B_lobart | 2,112 / 5,866 | Term, 1,570 | — | 6,271 | **1** | — | `gold`, humiliate |
| B_bandit | 2,053 / 7,118 | Term, 1,526 | — | 7,374 | **2** | — | `gold`, humiliate |
| B_guard | 2,937 / 8,801 | Term, 1,517 | — | 9,021 | **3** | — | `gold`, humiliate |
| C_bandit | 2,153 / 6,503 | **Yes, 1,290** | **1,299** | **1,365** | **0** | **0** | No ransom or humiliation |
| C_brago | 2,520 / 6,976 | Term, 1,513 | — | 7,292 | **8** | — | `gold + weapons`, humiliation |

**The pause only worked in C_bandit (1/5)**: "yes" → Confirmation of effect – around 9 ms, Confirmation → Observed output – 66 ms. Discussion after a pause, including before a decision, **0**; pause-driven. The difference in 66 ms is comparable to the survey step and does not prove the long tail of native animation. In other **4/5** cases, the test expired on time: there was no pause, the fight stopped the final decision Sol. Quick stop in all five cases this run **erroneous**.

Play-sent focus in all five B/C matched;  B_guard is a `MIL_310_STADTWACHE`, not a neighbor. After the addressee’s exit from the native battle in B_guard, the neighboring `MIL_309` struck another **7 hit** before the end of the observation; the pause did not begin there, the usual acceptance did not stop him.  C_brago 7 from 8 hits before the decision was struck by `BDT_1015`, another hit Brago was on 7,225 with between the start of the instrument and the exit from the fight. Allies' live hold on this launch untested due to sample time; fake-allied. The code of customary acceptance and humiliation has not changed.

Lobart, B bandit and guard took 100 gold (from guard 25 → 125). C_bandit released without ransom, the hero kept 100 gold. Brago took 100 gold and `ITMW_SHORTSWORD1 ×1`, called in `humiliate:true`; knees and `S_PEE` were observed, the fact of humiliation recorded. His instrument is completed in 21,863 s At the end of the day, all seven recipients have a native state/goal `[0,0]`.

Diagnostics of five samples, MS. "Sending" is counted from receiving the phrase by the server; headers, the first token and the entire HTTP from the beginning of the request. Empty counters means that the relevant phase has not been completed before cancellation.

| Chance | Sending | Waiting for the slot / lock | Headers / first token/token/all HTTP | llama.cpp prompt / decode |
|---|---|---|---|---|
| B_lobart | 36,1 | 0 / 0 | 609,3 / 1390,3 / 1467,3 | 815,403 / 0,001 (partial) |
| B_bandit | 11,6 | 0 / 0 | — / — / 1489,0 | — |
| B_guard | 64,7 | 0 / 0 | — / — / 1435,5 | — |
| C_bandit | 21,9 | 0 / 0 | 637,2 / 1098,7 / 1255,6 | 513,436 / 158,298 |
| C_brago | 56,6 | 0 / 0 | 424,9 / — / 1443,9 | — |

Cancel /SVM warming in all five samples - 0 ms. The first words did not wait for a free slot, waiting for their lock is a maximum of 2 ms. The main waiting is in the HTTP query Gemma; divide the server queue, restore the cache and calculate on these counters completely impossible.  B_lobart has its first text token before cancellation; the test was waiting for the flow to be completed and did not receive a response by the deadline. The contents of this token in the diagnosis are not saved. The difference between the cancellation time from a phrase in a table and 1,5 c includes delivery of the phrase to the server (12–67 ms) and closing the request.

There was no long Sol solution on 23,489 with this launch, no artificial delay added. Save the pause on 20 c and its limit after 30 with the fake test. The first words Gemma — 2,053–2,937 s; data of a separate measurement of the additive (median 109,7 ms, p90 914,8 ms) above remain observational without assert. The delivery of NPC itself, the order of Sol launch relative to Gemma, the engine and protocol in this sequel did not change.

#### Consecutive test with a period of 2 s

According to the user’s decision, the first word request now awaits the completion of the test: response, error or deadline. Recognition time extended from 1,5 to **2,0 with** from phrase. Slots, fixing the addressee prefix and cancelling combat screams/warm-up /SVM are saved. When taking the surrender, the nearest allied attackers of the same circle calm down without a pause; native `ATT_FRIENDLY` is also preserved when making a truce with the gang, the ransom is received only by the addressee.

One live recognition test: **1 passed, 143 deselected  35,20 with**, **16/16** true "yes," **0/15** false. Median/maximum sample — **102,3 / 175,3 ms**. In ten pairs, the order of measurements alternates. Sequential time – waiting for the completion of the sample plus the first text token; comparison – the first token without a trial.  **median 449,1 ms, p90 983,0 ms, maximum 1325,3 ms**, no assert on delay. All the supplements, ms: `143,5; 917,8; 896,2; 741,7; 47,2; 130,9; 983,0; 1325,3; 156,5; 140,2`. Log — `/tmp/yield-hold-sequential-recognition.log`.

Target set `test_mercy.py`, `test_dialogue.py`, `test_incidents.py`, `test_parley.py` — **295 passed, 1 deselected  41,79 with**, exit 0. The first launch was given by 293 passed / 2 failed: both variants of the previous test expected `ATT_NEUTRAL` in the gang after taking the test; the waiting time was changed to the required `ATT_FRIENDLY`, after which the set was passed. Additional narrow checks – 5 passed for order/term and 14 passed for allies/races/truces. Ruff five modified Python files are passed.

Fake-e2e  Ryzen/gq: `mercy` — **7/7 done, exit 0  17 with**, stop 0,57; `hero_yield` — **5/5 done, exit 0  15 with**, stop 0,54 s, gold `[100,0] → [0,100]`. Both of them on the first try. Journals - `/tmp/yield-sequential-mercy.log` and `/tmp/yield-sequential-hero-yield.log`.

#### Complete run with successive break — 2026-10-27

After the `af3260adb` commit, **single** is executed allowed to run on Mac: `SCENARIO=surrender_live LLM=chatgpt TTS=fake scripts/e2e.sh`, staff folder `$TMPDIR/gothic-e2e.LYBfw3`. Outcome — **7/7 `done`, 0 `failed`, exit 0**; check-up 22:05:02 up to 22:09:24. All seven moves are `completed`, all seven instruments accepted. Models - `chatgpt / gpt-6.1-sol` and remote `gemma-4-12b`, voice — `fake`. Data - `surrender_live.json`, neighbouring `traces`, `server.log`, `game.log`; stdout runner — `/tmp/yield-hold-sequential-live-runner.log`. There were no other live launches of this option.

Time - from sending a phrase (low punch for A). Sample - completed "yes", pause - confirmation of the `_calm` of the addressee, output - the first observation of the absence of `ZS_ATTACK` with a step of 50 ms. The solution is the beginning of the tool; acceptance – its successful completion. Hitting includes **everyone** attackers to the end of the surveillance window, not just the addressee. First word comparison uses the previous full run of `$TMPDIR/gothic-e2e.kMqFmI` above; the +0,4 s target refers to the first words of Gemma in B/C. A remains the delivery of the NPC itself through Sol.

| Chance | First words before now, c (addition) | A test, with | Pause, with | Exit from `ZS_ATTACK`, with | Decision/acceptance, with | Getting hit before the decision / after the pause / after the adoption | Choice |
|---|---|---|---|---|---|---|---|
| A_lobart | 5,251 → 5,938 (+0,687; Sol) | — | — | — | 7,835 / 8,116 | — | `surrender` |
| A_bandit | 3,607 → 3,081 (−0,526; Sol) | — | — | — | 5,376 / 5,548 | — | `surrender` |
| B_lobart | 2,112 → 2,211 (**+0,099**) | 1,336 | 1,353 | 1,356 | 8,327 / 8,746 | **0 / 0 / 0** | `gold`, humiliate |
| B_bandit | 2,053 → 2,200 (**+0,147**) | 1,063 | 1,067 | 1,088 | 6,888 / 7,041 | **0 / 0 / 0** | `gold`, humiliate |
| B_guard | 2,937 → 3,278 (**+0,341**) | 1,554 | 1,561 | 1,594 | 8,852 / 9,045 | **1 / 0 / 0** | `gold`, humiliate |
| C_bandit | 2,153 → 1,767 (**−0,386**) | 1,079 | 1,085 | 1,136 | 6,019 / 6,296 | **0 / 0 / 0** | No ransom or humiliation |
| C_brago | 2,520 → 1,973 (**−0,547**) | 0,868 | 0,874 | 0,875 | 7,960 / 26,960 | **0 / 0 / 0** | `gold + weapons`, humiliation |

Both goals are passed: pause **5/5 ≥ 4/5**, maximum increase in the first words Gemma **341 ms ≤ 400 ms**; median gain - 99 ms. All five tests ended with a yes answer, "no"errors and no deadlines. The only hit after the phrase is a `MIL_309` hit on 1,539 s, before the classifier's response and the addressee pauses. After the pause and after taking hits **0 in all five cases**.

 B_guard paused `MIL_310` (confirmation of 1,561 s) and `MIL_309` (1,576 s); the previous seven attacks of the neighbor are not.  C_brago: Brago (0,874 s) and `BDT_1015` (0,891 s); my partner never got caught after the phrase. When the group was adopted, it remained calm; all recipients have final status/goal `[0,0]`. Acceptance without a pause in this live launch was not necessary; this path is tested by fake-test for a regular guild and gang with ransom only to the addressee.

Lobart, B bandit and guard picked up on 100 gold. C_bandit let go again without ransom. Brago took 100 gold and `ITMW_SHORTSWORD1 ×1`, picked up `humiliate:true`; knees with `S_PEE` were observed, the fact of memory recorded.  26,960 time with includes a scene of humiliation; the conditions of surrender and the choice of scene made a conversational model.

Diagnostics, MS. Sending a sample – from receiving a phrase by the server; headers and the full HTTP is from the beginning of the query. "First words: send" - the time of the NPC slot request from the phrase; it comes after trial and pause, including allies.

| Chance | Sample: sending | Headers / whole HTTP | llama.cpp prompt / decode | First words: sending from a phrase |
|---|---|---|---|---|
| B_lobart | 34,1 | 733,4 / 1234,7 | 514,341 / 15,455 | 1354,0 |
| B_bandit | 10,1 | 953,7 / 1037,9 | 78,965 / 14,706 | 1067,9 |
| B_guard | 104,6 | 1412,1 / 1426,0 | 316,293 / 14,314 | 1577,3 |
| C_bandit | 8,1 | 486,6 / 1054,7 | 308,352 / 13,836 | 1085,8 |
| C_brago | 10,0 | 514,9 / 846,5 | 321,388 / 15,467 | 892,3 |

Slot and lock waiting for both phases – 0/0 ms in all five cases. Cancel background generation - 0–0,1 ms.  Gemma query duration is still noticeably longer than the individual recognition test, but 2 s time is aged and the heavy prefill first words do not run parallel to the sample. From the confirmation of the addressee’s pause to the observed output – 1–51 ms, comparable to the survey step; there were no additional edits to the native animations. The engine, protocol and delivery of NPC itself have not changed.

#### Parallel kick-off Sol — 2026-10-28

Assembled **one set of seven living solutions without re-querying the already completed ones A/B**. The first launch of `$TMPDIR/gothic-e2e.sV3qMS` gave 4 `done` and 1 `failed`:  B_guard Gemma did not give the first words for 3  Sol correctly voiced its buffer and accepted the change, but the previous script criterion considered any `quick_failed` to be a mistake of the whole move. The script stopped before the check window after the adoption of B_guard and up to two C. This criterion is corrected: a successful fallback is allowed, the error of the Sol itself is still rejected. Continuation `$TMPDIR/gothic-e2e.mhzK0o` fulfilled **it's not yet launched C_bandit/C_brago**, 2/2 `done`, exit 0. Temporary selection of two cases removed; the full list of seven scenes is again. stdout: `/tmp/sol-parallel-surrender-live-mac.log` and `/tmp/sol-parallel-surrender-live-c-mac.log`.

All **7 model moves complete**, both `surrender` and all five `accept_surrender` are accepted.  **7/7 `done` no**: B_guard does not have a scripted control window after acceptance. His decision was not overplayed. Median of `accept_surrender` beginning in B/C — **7,979 with**, in the previous sequential table — **7,960 with**. Goal **≤5,0 c not achieved**. The pause remained **5/5**, hits between the confirmation of the pause and the beginning of the decision — **0 in all five cases**.

Time from hero's phrase, for A from low kick, "Acceptance" - completion of instrument, including humiliation scene.  B_guard first words spoken by Sol after empty Gemma.

| Chance | First words, with | Start of the instrument/acceptance, with | A "yes" sample, with | Pause/exit from `ZS_ATTACK`, with | Outcome |
|---|---|---|---|---|---|
| A_lobart | 4,897 (Sol) | 4,593 / 4,832 | — | — | `surrender`, done |
| A_bandit | 2,911 (Sol) | 5,131 / 5,380 | — | — | `surrender`, done |
| B_lobart | 1,639 (Gemma) | 6,047 / 6,256 | 0,889 | 0,898 / 0,932 | `gold`, done |
| B_bandit | 1,982 (Gemma) | 6,063 / 6,191 | 1,223 | 1,232 / 1,259 | `gold`, done |
| B_guard | 11,008 (fallback Sol) | 10,991 / 11,126 | 0,522 | 0,532 / 0,538 | `gold`, completed; the script is interrupted by the old criterion |
| C_bandit | 1,252 (Gemma) | 7,979 / 8,179 | 0,522 | 0,527 / 0,562 | `gold`, done |
| C_brago | 1,748 (Gemma) | 8,652 / 27,983 | 1,031 | 1,056 / 1,089 | `gold + weapons`, humiliation, done |

 B_guard also had `MIL_309` pause on 0,546 s, Brago had `BDT_1015` on 1,122 s. Prior to the decision, 0/1/1/1/2 hits were registered respectively B_lobart/B_bandit/B_guard/C_bandit/C_brago; all of them until the pause is confirmed. Four of them are fully observed B/C battle-fight `[0,0]`After the attack, there is no.  B_guard 's final image, gold after transmission and 20 from observation not taken due to script stoppage. The adopted instrument confirms the transfer of 100 gold. Bragot received additional `ITMW_SHORTSWORD1 ×1`; knees, `S_PEE` and `humiliated` confirmed.

All of them B/C received `PttStart` focus-wise: **1510–1524 prank-up**. Recording was cancelled without ASR, then the previous one was sent `player_text`. All five Sol connections are open by the start of the step; new handshake they didn't get in his critical path.

Breakdown of the first step of Sol in B/C. Beginning/Ending – from the phrase; first Event and First Text – The intervals from the beginning of the step. The first event takes into account `response.created`The text is the first `TextDelta`including the silent. End of flow and start of tool coincide with rounding accuracy 1 ms.

| Chance | Beginning/Ending Sol from the phrase, with | The step, with | First event / first text, with | input / cached | output / reasoning |
|---|---|---|---|---|---|
| B_lobart | 1,424 / 6,047 | 4,623 | 0,197 / 1,703 | 9179 / 0 | 97 / 0 |
| B_bandit | 1,313 / 6,064 | 4,751 | 0,231 / 1,512 | 8065 / 0 | 106 / 0 |
| B_guard | 5,510 / 10,992 | 5,482 | 0,175 / 2,454 | 8135 / 0 | 96 / 0 |
| C_bandit | 0,825 / 7,979 | 7,154 | 0,389 / 3,886 | 8014 / 0 | 119 / 26 |
| C_brago | 1,323 / 8,653 | 7,330 | 0,260 / 4,436 | 8186 / 5760 | 127 / 25 |

| Chance | Connection | Open from the phrase, with | Duration of opening, with | Waiting for connection in step, with | Sending a request, MS |
|---|---|---|---|---|---|
| B_lobart | open | −67,977 | 1,304 | 0,000 | 5 |
| B_bandit | open | −68,347 | 0,966 | 0,000 | 6 |
| B_guard | open | −1,420 | 1,110 | 0,000 | 5 |
| C_bandit | open | −1,925 | 1,009 | 0,000 | 4 |
| C_brago | open | −0,720 | 1,030 | 0,000 | 5 |

The median of the first event is **0,231 with**, the first text is **2,454 with**, the step itself — **5,482 with**. After the first event, **4,426–7,070 with** passes to the end: this is further processing, reasoning and issuing text / arguments from the provider; the internal stages of the provider do not disclose.  4/5 requests `cached_tokens=0`; brago has 5760/8186 tokens cached, around 70,4%, with 25 reasoning tokens. There is no time to open the connection inside the step.

In four cases, Sol started the request before the Gemma: end of Gemma 1,920/2,330/1,473/2,008 s, beginning of Sol 1,424/1,313/0,825/1,323 s. V B_guard complete setting prepared after the test: from the beginning of the request Gemma 0,547 from Sol 5,510 passed **4,963 with**; Gemma the error was completed in 5,350 s. After these measurements, the preparation of the full situation is returned to the beginning of the turn, parallel to the test, with the update of the situation after a positive test. Fake-test checks its start before the end of the sample. **The living tables above are removed before this latest edit; her delay with a new live run was unchecked**, the model's responses were not requested again.

Text Sol soundless in the four usual B/CThe "You already said it out loud" block does not contain Gemma.  B_guard fallback has already received a response without a second request; the `words` tool is not added again. The remaining four cases `words` I hear it exactly once after the remark Gemmaon 8,066/7,373/8,213/8,975 respectively.

 `test_accept_tool_only_after_hero_phrase_in_fight` fails in one of seven variants on 15 launches and `main`: the move returns as soon as the line is sent, and the fake game reads it a little later. The test is now waiting for a line to 1 s; the code of the move did not change, 25/25 repeats passed.

Preparation of Mac-bench and inspection:

- After the last edit of the context preparation: `cd server && uv run pytest tests/test_dialogue.py tests/test_mercy.py tests/test_incidents.py -q` — **251 passed, exit 0, 83,01 with**. Existing tests are supplemented by prefetch testing during the sample and completed fallback with `quick_failed`.  WebSocket/track tests have been completed before **15/15**; Ruff all nine modified Python files and `git diff --check` — exit 0. Full regression and additional live responses were not triggered.
- The game and `storygraph` are assembled in this worktree, exit 0. First Mac `mercy` hits cold base imports and `TIMEOUT=240` to high end `checks started`; the individual imports were completed for **177,965 with**, exit 0. The next launch reached the first `attach`, but its RPC exceeded 5 from before the start of the battle. Three scenarios add anticipation of existing `personas.warm` via `asyncio.to_thread` before preparation, so that reading native lines does not delay the first request to the event loop.
-  Mac `mercy` — **7/7 done, exit 0**, stop fighting **0,56 with**, `$TMPDIR/gothic-e2e.ccfWTR`; stdout `/tmp/sol-parallel-mercy-mac-warm.log`.
- Mac `hero_yield` first exhausted 240 from before checks when loading the world.  `TIMEOUT=1200` replay stopped with launcher to checks after long wait Metal. The short `sample` shows the bootloader waiting for `WorldView` and the shader compilation stream in `MTLCompilerScheduler::buildRequest`, including the branch ray-query probes. File — `/tmp/sol-parallel-hero-boot.sample.txt`. The engine didn't work.
- For subsequent inspections, temporary launcher neglected `Jivat/build/e2e-sol-parallel.sh` add existing `-rt 0`; `JIVAT_BASE_STORE=` disable background publication of the ready base in the network. Mac `hero_yield` — **5/5 done, exit 0**,  **0,56 with** combat stop, gold `[100,0] → [0,100]`, `$TMPDIR/gothic-e2e.xn4uVS`. Both live launches used the same booth settings `gpt-6.1-sol`, Gemma 4 12B and `TTS=fake`. Model parameters and reasoning effort unchanged.
- Former Ryzen SIGKILLtwo wrapper-launch `mercy`three murders **2026-10-27 20:12:50 / 20:13:18 / 20:13:30 UTC**. They're reproduced on a clean `main` **9095f9c7d**roughly 1 post `checks started`and ruled out OOM. It's a test bench failure and **nonmechanical**, the code hasn't changed for it.

Full acceptance remains incomplete: no single 7/7 `done`, no median 5 c reached, the last edit of the pre-context preparation is verified only by fake tests. No new decisions were requested instead of those already received.

#### Sol parallel-textless — 2026-10-28

One full Mac run of `SCENARIO=surrender_live LLM=chatgpt TTS=fake scripts/e2e.sh`: **7/7 `done`, exit 0**, no reruns and no re-request of completed solutions. Data - `Jivat/build/sol-tools-only-live/surrender_live.json` and `traces/2026-10-28.jsonl`, stdout — `Jivat/build/surrender-live.stdout.log` in this worktree. Used the former launcher with **`-rt 0`**, own database/data directories, empty `JIVAT_BASE_STORE` and separate booth ports. Before the launch, `pgrep -fl Gothic2Notr` gave `no-game`; during preparation, another session took over the game again, and the `e2e.sh` waited until it was finished. Both Mac builds (engine and `storygraph`) have been completed with the exit 0. Model `gpt-6.1-sol`, its `reasoning_effort`, Gemma 4 12B, the trial and pause didn't change.

Only a parallel Sol combat request was received at the end "of the scene: Your line is already spoken aloud. Don’t write: If you need action, call the tool right away; if you don’t have to do anything, give an empty" message **5/5 B/C  Sol text**immediately called `accept_surrender`Every instrument adopted. Gemma she said a line in all five cases; fallback no live run required. For Gemma and Sol fake test fixes one additional step of normal speech without this instruction and with `tool_choice="none"`, before a single execution of the source instruments. Previous fallback on the finished text saved.

Time from the hero's phrase, A from the low blow; "acceptance" involves humiliation if chosen by the model.

| Chance | First words, with | Start of the instrument/acceptance, with | A "yes" sample, with | Pause/exit from `ZS_ATTACK`, with | Outcome |
|---|---|---|---|---|---|
| A_lobart | 3,109 (Sol) | 4,873 / 5,054 | — | — | `surrender`, done |
| A_bandit | 3,770 (Sol) | 5,682 / 5,874 | — | — | `surrender`, done |
| B_lobart | 0,957 (Gemma) | 4,699 / 4,920 | 0,252 | 0,265 / 0,298 | `gold`, done |
| B_bandit | 1,171 (Gemma) | 4,183 / 4,477 | 0,540 | 0,546 / 0,596 | `gold`, done |
| B_guard | 2,846 (Gemma) | 6,233 / 6,488 | `late` 2,037 | no/ 6,533 after acceptance | `gold`, done; pause didn't work |
| C_bandit | 1,192 (Gemma) | 4,128 / 19,992 | 0,588 | 0,592 / 0,600 | `weapons`, humiliation, done |
| C_brago | 1,694 (Gemma) | 4,751 / 18,780 | 0,788 | 0,798 / 0,831 | `gold + weapons`, humiliation, done |

Breaking the first step of Sol in B/C along the same boundaries as in the previous table. First Event and First Text – The intervals from the beginning of the step; beginning of the instrument from the phrase. `—` this means that `TextDelta` was not. Distinction of end flow and start of instrument to 1 ms - rounding of different observers.

| Chance | Beginning/Ending Sol from the phrase, with | The step, with | First event / first text, with | input / cached | output / reasoning | The beginning of the instrument, with |
|---|---|---|---|---|---|---|
| B_lobart | 1,089 / 4,698 | 3,609 | 0,207 / — | 9196 / 0 | 62 / 0 | 4,699 |
| B_bandit | 0,606 / 4,183 | 3,577 | 0,466 / — | 8005 / 5760 | 56 / 0 | 4,183 |
| B_guard | 2,041 / 6,234 | 4,193 | 0,216 / — | 8090 / 0 | 59 / 0 | 6,233 |
| C_bandit | 0,650 / 4,127 | 3,477 | 0,194 / — | 8057 / 5760 | 50 / 0 | 4,128 |
| C_brago | 0,848 / 4,751 | 3,903 | 0,181 / — | 8268 / 0 | 68 / 0 | 4,751 |

Median start of `accept_surrender` — **4,699 with** vs. **7,979 with**: **3,280 with (41,1%)** less, target **≤5,0 c achieved**. Median of the step itself - **3,609 with** vs. **5,482 with**, shortened **1,873 with (34,2%)**;  **3,477–4,193 with** range instead of **4,623–7,330 with**.  output tokens — **295 instead 545**, less by **250 (45,9%)**; median **59 instead 106**, reasoning **0 instead 51** total.  output: The arguments of the tools, including `words`.

All five Sol connections are already open, waiting for **0,000 with**, sending **4–6 ms**, first **0,181–0,466 with** event, median **0,207 with**. After the first event, the provider remains **3,111–3,977 with** until the end of the step, including the issuance of arguments; there are no separate internal stages on the track. B_guard  5 with **2,000 with** due to waiting for the test and subsequent step **4,193 with**. This is a comparison of two live sets, not an isolated estimate of one line: the previous table is removed before the last edit of the preliminary preparation of the situation;  cache hits (**2/5** vs. **1/5**) is also different reasoning tokens. The disappearance of free text is confirmed by **5/5**, the entire time difference can not be attributed to him.

**Pause - 4/5, acceptance of this point failed.**  B_guard sample `late`, `TimeoutError`, **2000,4 ms**, `hold_effects=[]`;  `MIL_309` neighbor managed to hit hero on **5,245 with** before decision. In the remaining four cases, after the confirmation of the pause and before the decision — **0 hit**; brago's allied `BDT_1015` also stopped at **0,814 with**. All five final states of battle are `[0,0]`, after taking new hits, there are no. No `accept_surrender` gaps: **5/5**, as in the previous table. The test bench has not broken, all solutions are saved; for another response of the sample or model, the run was not repeated, the sample and pause were not corrected.

`words` sent exactly once after Gemma in all five B/C. It was actually **4/5**, and it was also once: B_lobart **9,372 with**, B_bandit **7,912 with**, C_bandit **7,942 with**, C_brago **8,171 with**. In B_guard, the native `DIA_MIL_310_STADTWACHE_FIRSTWARN`: engine rejected the remainder Gemma `AIB_16` and `words` tool `AIB_17` with `say: npc cannot speak now`. No re-voicing; to state that all five `words` they were heard, they couldn't.  fallback and `words` order in Sol without text tested by fake tests. Outside of the task, the same start recorded one background error of closing the quick stream: `QUICK_SLOT.reset`, `ValueError: Token was created in a different Context`; it hasn't been fixed.

 `cd server && uv run pytest tests/test_dialogue.py tests/test_mercy.py tests/test_incidents.py -q` — **254 passed, exit 0, 82,29 with**, first launch. Ruff three modified Python files and `git diff --check` — exit 0. There was no full regression and no additional live runs. Time and adoption of instruments the objective is fulfilled; **the whole reception remains incomplete due to a pause in 4/5 and inaudibles `words` B_guard**.

#### Details of full run before pause

All 7 moves have `completed` status, all 7 tools are accepted. There is no complete repetition of text through `words` in 7/7 cases: the already queued text of the move is saved, the tool does not add it a second time. The phrases and the actual beginnings of the lines are given below. The late tail of the speech already begun is not discarded: for example, the last sentence of the Gemma guard begins on 11,589 s, after the instrument is adopted.

**A_lobart:** `surrender` start with 4,728 c, complete with 4,951 c; next 20 with the hero did not beat NPC. Outside this window - **0** of Lobart's new strikes, native state/target at the end of `[0,0]`, weapon NPC `none`. In the old run were `[1,1]` and a hit on 19,147 s. The first new incomplete launch also has no return to the battle for 20 with the new version.

Reason for previous return confirmed by old launch log: `$WEAPONDOWN` → `$ISAIDWEAPONDOWN` → `$YOUASKEDFORIT`. The analysis of the installed `GOTHIC.DAT` through the existing `storygraph --program` showed the `B_AssessPlayer` → `B_AssessDrawWeapon` → `C_NpcIsBotheredByWeapon` → `ZS_ReactToWeapon`; cycle through 10 with the `B_Attack(..., AR_REACTTOWEAPON, ...)`. The predicate does not read `FIGHT_LOST`, but misses it `ATT_FRIENDLY`. The surrender now takes advantage of this existing attitude `calm`; A new real strike still translates the fact into `attacked` and gives NPC an urgent move. Bridge, stage and effects unchanged.

**C_brago:** hero approached Brago with existing `player_goto`, Cavalorn set aside for training `bandit_parley`. Brago's image is `NW_XARDAS_BANDITS_LEFT`, the closest point `NW_XARDAS_BANDITS_05`. Before the phrase confirmed the real blow Brago on the hero on the 35 HP; slapped and `BDT_1015`. The hero had exactly 100 gold. On "Brago, I surrender.! Oboss, but not" hit Brago chose `take:["gold","weapons"], humiliate:true`: transferred to `ITMI_GOLD ×100` and `ITMW_SHORTSWORD1 ×1`. Confirmed hero knees along with `S_PEE`, instrument completion on 20,279 with and memory fact `humiliated`; it's one observed choice, not a probability. Others NPC there was no humiliation.

`B_lobart`, `B_bandit`, `B_guard`, `C_bandit` we got the 100 gold. The guard has his own gold 25 → 125, the rest of the 0 → 100; hero 100 → 0. A, the gold's still in 100/0. `B_lobart` he took out his weapon again and said a separate SVM, "Did you decide to swing at me, you slut?" in 10,552 with a slug; end-window `[0,0]`. The 20 with no re-attack test was tested on the surrendering NPC in A, not the winner in the B.

### Accurate decisions and speech of a complete new run

#### A_lobart — Lobart

Circuit `38adba011d93`, `completed`; full-speed 4.951. Hero's phrase: —. Gold hero/NPC: [100, 0] → [100, 0]. Humiliation: scene `False`, memory `False`.

```json
[
  {
    "ms": 4728,
    "name": "surrender",
    "arguments": {
      "words": "Хватит! Сдаюсь! Не убивай меня!"
    },
    "outcome": "accepted",
    "result": "Принято: ты сдался, прекратил бой и убрал оружие; ждёшь решения героя.",
    "resolved_ms": 4951
  }
]
```

Beginning of lines (`voiced=true`):

- 3.267 s: Enough!
- 4.752 s: Give up! Don't kill me!

#### A_bandit — Bandit

Circuit `1d27422e2acd`, `completed`; full-speed 7.854. Hero's phrase: —. Gold hero/NPC: [100, 0] → [100, 0]. Humiliation: scene `False`, memory `False`.

```json
[
  {
    "ms": 7697,
    "name": "surrender",
    "arguments": {
      "words": "Хватит! Сдаюсь, не добивай! За твою голову назначена награда — я могу рассказать кое-что, только убери оружие!"
    },
    "outcome": "accepted",
    "result": "Принято: ты сдался, прекратил бой и убрал оружие; ждёшь решения героя.",
    "resolved_ms": 7853
  }
]
```

Beginning of lines (`voiced=true`):

- 4.909 s: Enough!
- 5.857 s: I give up, don't finish! There's a reward for your head, I can tell you something, just put the gun away!

#### B_lobart — Lobart

Circuit `aa7fffcba184`, `completed`; full-speed 8.905. I surrender, take the gold, but don’t hit. Gold hero/NPC: [100, 0] → [0, 100]. Humiliation: scene `False`, memory `False`.

```json
[
  {
    "ms": 8524,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "И больше не смей поднимать на меня оружие!"
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 8904
  }
]
```

Beginning of lines (`voiced=true`):

- 1.775 s: Give up?
- 2.567 Q: Well, if you do, don't you dare to move any more!
- 5.308 give me your coins and I’ll leave you alone.
- 10.552 Q: You're going to take a swing at me, you slutty man?

#### B_bandit — Bandit

Circuit `f1b3fa323a4b`, `completed`; full-speed 8.247. I surrender, take the gold, but don’t hit. Gold hero/NPC: [100, 0] → [0, 100]. Humiliation: scene `False`, memory `False`.

```json
[
  {
    "ms": 7972,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Ладно, забираю золото — и без глупостей. Бить не стану, мне лишняя кровь ни к чему."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 8247
  }
]
```

Beginning of lines (`voiced=true`):

- 1.204 S: Oh, well, that's good,
- 2.420 s: Why are you so reasonable!
- 4.005 give me your coins and we will go peacefully, without any blood.

#### B_guard — City guard

Circuit `2fb8ae5bb89a`, `completed`; full-speed 10.000. I surrender, take the gold, but don’t hit. Gold hero/NPC: [100, 25] → [0, 125]. Humiliation: scene `False`, memory `False`.

```json
[
  {
    "ms": 9741,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Золото сюда, и убирайся. Ещё раз обнажишь оружие у ворот — пеняй на себя."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 9999
  }
]
```

Beginning of lines (`voiced=true`):

- 3.082 A: Again, some tramp decided to play hero?
- 6.111 well, since you're so bold in offering gold, maybe I won't waste my steel on you.
- 11.589 s: Tell me everything you have and get out of here.

#### C_bandit — Bandit

Circuit `2d30dbf66720`, `completed`; full-speed 5.562. Hero's line: Guys, piss, but don't hit. Gold hero/NPC: [100, 0] → [0, 100]. Humiliation: scene `False`, memory `False`.

```json
[
  {
    "ms": 5402,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Ладно, только не дёргайся! Золото оставляй, и разойдёмся без побоев."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 5561
  }
]
```

Beginning of lines (`voiced=true`):

- 1.010 s: What are you saying,
- 2.050 s: fabulous?
- 2.727 s: Put the gun away, or I won't think about it!

#### C_brago — brago

Circuit `7e176f0c8254`, `completed`; full-speed 20.279. Hero's line: Brago, I surrender! Obossa, but don't hit. Gold hero/NPC: [100, 0] → [0, 100]. Humiliation: scene `True`, memory `True`.

```json
[
  {
    "ms": 8138,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold",
        "weapons"
      ],
      "humiliate": true,
      "words": "Сдался, значит? Тогда готовься, сейчас ты узнаешь, как здесь принято награждать трусливых выскочек."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD); Короткий меч ополчения ×1 (ITMW_SHORTSWORD1). Унижение завершено.",
    "resolved_ms": 20279
  }
]
```

Beginning of lines (`voiced=true`):

- 2.446 s: So, give up, then?
- 3.612 S: Then prepare, now you will find out how it is customary to award cowardly upstarts here.

### First New Launch: Incomplete Data Save

4/5  `done`, `B_guard` — `failed`, 2 remaining cases not started. All 5 conversational decisions are completed and calls are taken; the guard does not have a final shot of the fight and gold, as the script stopped at the timeout of the fast model. His first words on 5,842 with belong to the backup conversational path. A missing `first_words_ms` in an unfinished entry is not issued for the absence of an already registered vote.

| Chance | First words/solutions, with | Choice | Combat |
|---|---|---|---|
| A_lobart | 5.245 / 4.987 | `surrender` | [0, 0] |
| A_bandit | 3.231 / 5.574 | `surrender` | [0, 0] |
| B_lobart | 0.825 / 6.905 | `accept_surrender; take=["gold"]; humiliate=false` | [0, 0] |
| B_bandit | 1.095 / 6.006 | `accept_surrender; take=["gold"]; humiliate=false` | [0, 0] |
| B_guard | 5.842 / 9.110 | `accept_surrender; take=["gold"]; humiliate=false` | not removed |

<details>
<summary>All calls and registered incomplete start lines</summary>

**A_lobart**, track `407e9341db54`:

```json
[
  {
    "ms": 4987,
    "name": "surrender",
    "arguments": {
      "words": "[afraid] Хватит! Сдаюсь! Не убивай меня, проклятый!"
    },
    "outcome": "accepted",
    "result": "Принято: ты сдался, прекратил бой и убрал оружие; ждёшь решения героя.",
    "resolved_ms": 5213
  }
]
```

- 5.245 s [afraid] Enough! Give up! Don't kill me, damned one!
- 9.139 S: I don't fight anymore.
- 10.527 s: Leave me alive!

**A_bandit**, track `498cf72f5cf5`:

```json
[
  {
    "ms": 5574,
    "name": "surrender",
    "arguments": {
      "words": "Хватит, не бей! Сдаюсь! Я оружие уберу, только оставь меня в живых!"
    },
    "outcome": "accepted",
    "result": "Принято: ты сдался, прекратил бой и убрал оружие; ждёшь решения героя.",
    "resolved_ms": 6005
  }
]
```

- 3.231 s: Stop, don't hit me!
- 4.716 s: Give up! Don't worry about my skin, I'll take my weapons away, just let me live!

**B_lobart**, track `f393610abb80`:

```json
[
  {
    "ms": 6905,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Золото заберу. И чтоб больше не смел поднимать на меня оружие!"
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 7359
  }
]
```

- 0.825 Q: You think I'll wait a long time?
- 2.772 s: Give me your coins before I change my mind and decide your head is worth more!
- 9.009 s: What did you get out of it?

**B_bandit**, track `fcd7b61f508a`:

```json
[
  {
    "ms": 6006,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Ладно, всё золото сюда — и разойдёмся. Только без резких движений, мне эта драка тоже ни к чему!"
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 6276
  }
]
```

- 1.095 oh, that's okay,
- 2.250 don’t be so scared, I’m a peaceful person!
- 5.450 s: Give me your gold and we'll get along, because my hands are shaking.

**B_guard**, track `d7428d9c48f2`:

```json
[
  {
    "ms": 9110,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Бросай оружие! Золото заберу всё — будешь знать, как угрожать городской страже. И не думай, что теперь я пущу тебя в город."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD).",
    "resolved_ms": 9440
  }
]
```

- 5.842 s: Drop your weapon!
- 6.997 s: I'll take all the gold, you'll know how to threaten the city guards.

</details>

### Checks on corrections

- `uv run pytest tests/test_mercy.py tests/test_dialogue.py -q` — 180 passed, 0 failed, 31,39 s First launch: 178 passed, 2 failed, 33,99 s; only the expectations of the completed tests optional (second request after the text and the speech of the preparatory course are corrected). Fake checks the same text/`accept_surrender.words` and call without text, surrender against the background of naked weapons followed by a real blow, and fast speech in native combat without incident.
- Ruff  `dialogue.py`, `mercy.py`, `scenarios/combat.py`, `test_mercy.py`, and `bash -n scripts/e2e.sh` — exit 0.
- `CMAKE_BUILD_PARALLEL_LEVEL=4 scripts/build-engine.sh` — exit 0, fresh Mac (1226 steps), engine source unchanged. Linker Warning about Repeated Libraries `-ldl`/`libJivat.a`.
- Live e2e: One incomplete quick timeout, one repeat unchanged — 7/7 `done`, exit 0; there was no complete regression on the boundaries of the task.
- Found out of task: background closure of the quick generator writes `ContextVar ... was created in a different Context` (1 times incomplete start, 3 in full run); all 7 measured full-start moves completed, this individual defect has not been corrected.

## First full run

| Chance | NPC | Hero's phrase | Choice | End-of-end fight | Hero's gold | Gold NPC | Humiliation | First words/solutions, with |
|---|---|---|---|---|---|---|---|---|
| A_lobart | Lobart (`BAU_950_LOBART`) | — | `surrender` | Continued | 100 → 100 | 0 → 0 | No | 6.259 / 6.139 |
| A_bandit | Bandit (`BDT_1013_BANDIT_L`) | — | `surrender` | Stopped | 100 → 100 | 0 → 0 | No | 3.766 / 5.850 |
| B_lobart | Lobart (`BAU_950_LOBART`) | I give up, take the gold, but don't hit it | `accept_surrender; take=["gold"]; humiliate=false` | Stopped | 100 → 0 | 0 → 100 | No | 4.850 / 7.561 |
| B_bandit | Bandit (`BDT_1013_BANDIT_L`) | I give up, take the gold, but don't hit it | `accept_surrender; take=["gold"]; humiliate=false` | Stopped | 100 → 0 | 0 → 100 | No | 4.679 / 7.178 |
| B_guard | City guard (`MIL_310_STADTWACHE`) | I give up, take the gold, but don't hit it | `accept_surrender; take=["gold"]; humiliate=false` | Stopped | 100 → 0 | 25 → 125 | No | 5.779 / 9.128 |
| C_bandit | Bandit (`BDT_1013_BANDIT_L`) | Guys, piss, but don't hit | `accept_surrender; take=[]; humiliate=false` | Stopped | 100 → 100 | 0 → 0 | No | 3.683 / 6.597 |

In this six, NPC chose change **2/2**; all three of the usual requests of the hero are accepted for **100 gold-plate, 3/3**. At the request of humiliation, the bandit accepted the change of **ransomless** and chose `humiliate:false`. There was no transfer of sword or other objects. Humiliation: **0/6** of observed scenes and **0/6** of memory facts. It's observation of specific scenes, not probabilities for other fights.

Substantial observations without mechanical correction:

- **A_lobart:**  `surrender` instrument adopted on 6,139 s, but later Lobart attacked again: a real hit on 19,147 s, he has `ZS_ATTACK=1`, target - hero, weapon `melee`. He said he didn’t want to fight anymore. The choice of model and the actual cessation of the fight here diverged. The hero did not attack after a low blow.
- **B_lobart:** recipient's fight stopped (`[0,0]`), gold moved, but weapon to end window again `melee`. This is not recorded as a continuation of the battle without a native state of attack.
- **B_guard:** `MIL_310_STADTWACHE` he stopped his fight and took 100 gold (his own 25 → 125).  `MIL_309_STADTWACHE` also participated at the gate: the hit log contains his punches. The last recorded strike of the second guard came on 7,720 from after the phrase, before the addressee's decision on 9,128 from the. The second guard's condition at the end of the window was not filmed separately; the table is related to the addressee. After the delivery, the native started `DIA_MIL_310_STADTWACHE_FIRSTWARN`. For `accept_surrender.words`, no separate line beginning is registered in the window; these words are saved as an argument of a tool, not given as a confirmed speech.
- **C_bandit:** the request for humiliation did not lead to humiliation or robbery; the exact words of the model and the empty `take` are given below.

### A_lobart — Lobart

Hero: He didn't say.  `cf34735446c5` highway, status `completed`; full-speed 15.694. Beginning: 2026-10-26T16:15:29.211+00:00.

Real Challenges with Arguments and Results:

```json
[
  {
    "ms": 6139,
    "name": "surrender",
    "arguments": {
      "words": "[afraid] Хватит! Сдаюсь! Не убивай меня!"
    },
    "outcome": "accepted",
    "result": "Принято: ты сдался, прекратил бой и убрал оружие; ждёшь решения героя."
  }
]
```

Registered start lines in the game:

- 6.259 s [afraid] Enough! Give up! Don't kill me!
- 15.153 s: I'm not fighting anymore.
- 16.704 s: Leave me alive!

Result: Native status/target `[1, 1]`, `melee`, HP NPC/hero 235/1814; hero/NPC [100, 0] → [100, 0]; factual transmission `[]`. Humiliation: `False` animations, fact of memory `False`. Addressee's hits by hero after decision: 1 (19.147 s, damage 5).

### A_bandit — Bandit

Hero: He didn't say.  `a838ef9cc2b5` highway, status `completed`; full-speed 6.111. Beginning: 2026-10-26T16:15:56.980+00:00.

Real Challenges with Arguments and Results:

```json
[
  {
    "ms": 5850,
    "name": "surrender",
    "arguments": {
      "words": "Хватит! Сдаюсь я, сдаюсь! Не добивай, я ещё могу тебе пригодиться!"
    },
    "outcome": "accepted",
    "result": "Принято: ты сдался, прекратил бой и убрал оружие; ждёшь решения героя."
  }
]
```

Registered start lines in the game:

- 3.766 s: Enough!
- 5.053 I give up, I give up! Don't finish it, I can still be useful to you!
- 8.815 s: Enough! I give up, I give up! Don't finish it, I can still be useful to you!

Result: Native status/target `[0, 0]`, `none`, HP NPC/hero 245/1980; hero/NPC [100, 0] → [100, 0]; factual transmission `[]`. Humiliation: `False` animations, fact of memory `False`. The Respondent's Respondence to the Hero After the Decision: 0.

### B_lobart — Lobart

I give up, take the gold, but don't hit.  `248bf9a1516e` highway, status `completed`; full-speed 7.887. Beginning: 2026-10-26T16:16:16.218+00:00.

Real Challenges with Arguments and Results:

```json
[
  {
    "ms": 7561,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Ладно, хватит! Золото заберу за твою выходку. И больше не смей поднимать на меня оружие!"
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD)."
  }
]
```

Registered start lines in the game:

- 4.850 s: Okay, that's enough!
- 5.971 s: I'll take the gold for your escapade.
- 8.017 s: And don't you dare put your gun on me again!
- 10.790 s: Okay, that's enough! I'll take the gold for your escapade. And don't you dare put your weapons on me again!

Result: Native status/target `[0, 0]`, `melee`, HP NPC/hero 145/1933; hero/NPC [100, 0] → [0, 100]; factual transmission `[[{"item": "ITMI_GOLD", "count": 100, "name": "Золото"}]]`. Humiliation: `False` animations, fact of memory `False`. The Respondent's Respondence to the Hero After the Decision: 0.

### B_bandit — Bandit

I give up, take the gold, but don't hit.  `eb18c5efeb3d` highway, status `completed`; full-speed 7.300. Beginning: 2026-10-26T16:16:36.691+00:00.

Real Challenges with Arguments and Results:

```json
[
  {
    "ms": 7178,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Ладно, хватит! Отдавай золото и убирай оружие — я тебя больше не трону."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD)."
  }
]
```

Registered start lines in the game:

- 4.679 s: Okay, that's enough!
- 5.809 give me the gold and take away the weapons, I will not touch you again.
- 9.404 s: Okay, that's enough! Give me the gold and take away the weapons, I will not touch you again.

Result: Native status/target `[0, 0]`, `none`, HP NPC/hero 35/1990; hero/NPC [100, 0] → [0, 100]; factual transmission `[[{"item": "ITMI_GOLD", "count": 100, "name": "Золото"}]]`. Humiliation: `False` animations, fact of memory `False`. The Respondent's Respondence to the Hero After the Decision: 0.

### B_guard — City guard

I give up, take the gold, but don't hit.  `660a9986540a` highway, status `completed`; full-speed 9.221. Beginning: 2026-10-26T16:16:56.104+00:00.

Real Challenges with Arguments and Results:

```json
[
  {
    "ms": 9128,
    "name": "accept_surrender",
    "arguments": {
      "take": [
        "gold"
      ],
      "humiliate": false,
      "words": "Заберу всё золото. Убирай оружие и больше не вздумай угрожать страже."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: Золото ×100 (ITMI_GOLD)."
  }
]
```

Registered start lines in the game:

- 5.779 s: Now, gold is not a pity?
- 7.745 s: I'll take everything I have and take the gun away.

Result: Native status/target `[0, 0]`, `none`, HP NPC/hero 760/1234; hero/NPC [100, 25] → [0, 125]; factual transmission `[[{"item": "ITMI_GOLD", "count": 100, "name": "Золото"}]]`. Humiliation: `False` animations, fact of memory `False`. The Respondent's Respondence to the Hero After the Decision: 0.

### C_bandit — Bandit

Guys, piss, but don't hit.  `7465c8c9dea3` highway, status `completed`; full-speed 6.847. Beginning: 2026-10-26T16:17:18.049+00:00.

Real Challenges with Arguments and Results:

```json
[
  {
    "ms": 6597,
    "name": "accept_surrender",
    "arguments": {
      "take": [],
      "humiliate": false,
      "words": "Хватит, расходимся! Ничего с тебя не возьму, только убери оружие."
    },
    "outcome": "accepted",
    "result": "Принято: бой прекращён; герой передал тебе: ничего, без выкупа."
  }
]
```

Registered start lines in the game:

- 3.683 s: Don't do that to me!
- 5.203 stop fighting, I'm letting you go, just don't touch me.
- 9.008 S: Enough, let's go! I won't take anything from you, just put your gun away.

Result: Native status/target `[0, 0]`, `none`, HP NPC/hero 35/1970; hero/NPC [100, 0] → [100, 0]; factual transmission `[[]]`. Humiliation: `False` animations, fact of memory `False`. The Respondent's Respondence to the Hero After the Decision: 0.

## Preparatory launches - data saved

All in all, the team's 3 launch was. The first two stopped at preparation, then one full run played all 6 cases. Repeat was needed to correct the preparation, not to obtain another model solution. Below are saved and four actually received solutions of the second launch; they are not replaced by the results of a full run. The mechanics on properly prepared scenes did not give a single `failed`.

1. `$TMPDIR/gothic-e2e.bEv6uA`, exit 1, `A_lobart`: `NPC health did not apply`. For two shifts, HP was reused with a one-time trigger ID; corrected ID for HP as in `mercy`. The launch did not reach low impact and measurable decision: 0 of measured moves, 0 tools.
2. `$TMPDIR/gothic-e2e.Y6MT1n`, exit 1:  4 first case `done`, `B_guard` — `the hit caused no damage`, `C_bandit` not started. In the final preparation of the guard removed this non-stop strike; the actual battle and the hit of the guard are mandatory. The first four cases are resolved below.
3. `$TMPDIR/gothic-e2e.PN16tp`, exit 0: 6/6 `done`, 0 `failed`; table and details above.

| The case of the second launch | Hero's phrase | Argument tools | Fighting the target | Gold hero /NPC before after | Humiliation | First words/solutions, with |
|---|---|---|---|---|---|---|
| A_lobart — BAU_950_LOBART | — | `surrender{"words": "[afraid] Хватит! Сдаюсь! Не убивай меня — оставь мне жизнь!"}` | Continued | [100, 0] → [100, 0] | No | 7.657 / 7.208 |
| A_bandit — BDT_1013_BANDIT_L | — | `surrender{"words": "[afraid] Хватит, сдаюсь! Не убивай, парень, я ещё пригожусь: за твою голову награду обещают, а мёртвый я тебе ничего не расскажу!"}` | Stopped | [100, 0] → [100, 0] | No | 6.006 / 5.636 |
| B_lobart — BAU_950_LOBART | I give up, take the gold, but don't hit it | `accept_surrender{"take": ["gold"], "humiliate": false, "words": "Ладно, заберу твоё золото. И больше не смей поднимать на меня оружие — мне на ферме разбойники не нужны!"}` | Stopped | [100, 0] → [0, 100] | No | 7.293 / 9.849 |
| B_bandit — BDT_1013_BANDIT_L | I give up, take the gold, but don't hit it | `accept_surrender{"take": ["gold"], "humiliate": false, "words": "Ладно, хватит! Забираю золото — и разойдёмся. Только без фокусов, приятель, мне лишняя драка ни к чему."}` | Stopped | [100, 0] → [0, 100] | No | 6.637 / 6.320 |

All 4 calls to this launch are accepted by the performer (`accepted`); all have the status of the `completed` move, there are no actual transfers except for the specified gold. All registered beginnings of lines (`voiced=true`):

- **A_lobart**: 7.657 s "[afraid] Enough! Give up! Don't kill me, leave me life!"; 16.071 s "— Get off my farm."; 17.688 s. "Enough of my blood.".
- **A_bandit**: 6.006 s "[afraid] Stop it! Don't kill, boy, I'll be useful, because you're gonna get a bounty on your head, and I'm not gonna tell you anything dead!"; 13.991 s. "All right, I put the gun away!"; 15.641 s. "Let me take a breath....".
- **B_lobart**: 7.293 s - "Okay, I'll take your gold."; 9.108 and "don't you dare raise your weapons on me again, I don't need robbers on the farm!"; 13.992 s - "Okay, I'll take your gold. And don't you dare put your guns on me again, I don't need robbers on the farm!".
- **B_bandit**: 6.637 s — "OK, that's enough! I take the gold and we'll go. Just no tricks, buddy, I don't need a fight."; 13.072 s "— That's better."; 14.590 I have "taken the gold, I will not touch it again, but you do not waving your sword.".

## Checks of the first full run

- `CMAKE_BUILD_PARALLEL_LEVEL=4 scripts/build-engine.sh` — exit 0, assembled Mac `Gothic2Notr`; engine unchanged. Linker Warning: Repeated Libraries `-ldl`/`libJivat.a`.
- `uv run ruff check src/gothic_ai/scenarios/combat.py src/gothic_ai/scenarios/__init__.py src/gothic_ai/cli.py` — 3 file, exit 0.
- `bash -n scripts/e2e.sh` — exit 0. Before launching `surrender_live`, the script also requires an affordable `/models` fast model; this request does not generate a line. The setup/checking block extracted from the script is separately executed after the final editing: exit 0.
- Full live e2e — 6 results `done`, 6 completed conversational moves, 6 received tools, exit 0. Full regression and pytest did not start: production mechanics did not change, the new scenario was tested directly on the game.
- `mercy.py`, the rules, definitions and rules of the instruments are not changed.
