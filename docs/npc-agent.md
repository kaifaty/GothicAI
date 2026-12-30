# Fast and slow NPC decision loops

Status: Two Contours, Live Conversation, Orders, Perception, and Knowledge Work; there is a schedule and initiative NPC. [Plan and log](#plan-and-log).

## How it works now

- After a voice response, the action key transmits the NPC held by the bridge to the regular dialogue, if it is free from speech, action and follow. The appearance of options on the menu checks `m5e` at Xardas.

- **Two contours and a conversation.** `server/src/gothic_ai/brain/` choose reactions, gestures and activities; `dialogue.py` responds and calls instruments, `turn.py` limits the course to three steps. `talk.py` selects the addressee, conducts a conversation on the move and gives an interruption of the answer; `commands.py` / `orders.py` carry out orders to companions. `dialogue.py` filters the service text, saves what was said after the tool failure and reports a move error. Native human SVM (v50) replaces Gemma via conventional TTS and subtitles; `--no-svm-lines` return. The server transmits facial gestures and solves the breakthrough of feeling when it knows the lie (`say.cues` / `say.leak`, v61); ready-made lines sends out immediately. Contracts, deadlines, SVM warming up and limitations [talk-book](npc-agent-dialogue.md).

-  Gemma 's first words to a hero's phrase are a reaction in terms of up to eight words, `temperature=0.6`. The short summary contains the relation to the hero and the string "Forces: ..." from `parley`, counted synchronously from the pictures and data in memory; if they are not enough, the last calculation for this is NPC. I/O and waiting for extensions are not. The pure sound is not repeated in the next four moves of NPC to the hero's phrase; the original word repeating does not sound like either. Each attempt is recorded by the `first_words` event, including failures.  `gothic-ai replay-first-words` test benchs repeat such requests on track without playing. [Details](#face).
- Gemma warms up to the first reference to NPC in focus to 8 m inclusive and on the talk button with focus on the new NPC. Sources – Existing reviews, roster and snapshots; new conversation opens only to people from roster or reviews.  `Conversation` discovery doesn't trigger movement, speech, and history records. Up to three candidates are selected: focus and the nearest others, focus is the last; repeat reviews do not re-read the unchanging history after successful warming up, and after the request error repeat the attempt. Warming up after the response and in battle is preserved, during its turn NPC does not warm up. Checks — `test_dialogue.py`, `test_talk.py`; switcher — `--no-quick`. [Warm-up rules](#remarks-in-battle-a-fast-model).

- **Perception and life.** `perception.py` it transmits what it sees to both models, `knowledge.py` gives the story-permitted knowledge, `vanilla.py` checks the words of the hero. `daylife.py`  `initiative.py` allows you to speak first, `concerns.py` gives witnesses to crimes. Situation and `take_item` use one view of the course. Modules and limitations — in [description of perception and occupation](npc-agent-world.md).

- `recall` searches for old lines in meaning through `gothic-embed` (FRIDA), and if the service is unavailable or error - by the previous search according to the words of the search engine. Vectors common to branches, encoded in background; messages of meetings and the end of the conversation are excluded only from the search. Disable switch — `--no-embeddings`; [details and checks](#meaningful-memory-search-recall).

- **Negotiation and hunting.** `parley.py` holds `GIL_BDT` vanilla attack on hero and squad (`threat_control.bandits`, v49), extending `parley` lease to pretext for battle; ringleader calls once in a meeting. `ultimatum`, `propose_deal`  `truce` sets demands and truce, companions keep quiet. `bounty.py` he is a hunter and he is testing the `tell_secret`; effects follow the save branch. Important native dialogues and Dexter camp remain scripts. Detailed conditions, exclusions and GIVEN checks [negotiation](npc-agent-parley.md).

Shutdown ([cli.py](../server/src/gothic_ai/cli.py)): `gothic-ai serve --no-brain` removes fast circuit and initiative, `--no-knowledge` – knowledge from scripts, `--no-quick` – fast lines. `--no-apply-day` returns the previous class menu, and the new only records.
`--no-crimes` remove new evidence from witnesses. `--no-parley` sends `bandits:false`, disables retention, call and server negotiation rules: attack at a meeting again decide native scripts. `--no-bounty` removes the levels of knowledge about hunting, `tell_secret` and the terms of the deal `secret`. There are no separate switches of orders and perception; `GOTHIC_AI=0` shut off [bridge](../Jivat/ai_bridge/aibridge.cpp).

### Remarks in battle

`combat_barks.py` turns `combat_hit` (v51) into a short line of Gemma via `DialogueManager._say` with `overlay:true` without stopping the body. One Combat Voice in the World, pauses 5 with on NPC and 1,5 with in the World; term of the finished phrase 1,2 s. Without a model, silence, `--no-combat-barks` shuts down the subsystem. Reasons, warm-up, track, fake tests and e2e `combat_barks` - in [battle-remark](npc-agent-combat.md#remarks-in-battle).

### Mercy

`mercy.py` records defeats in `Chronicle`, offers the injured or losing person `surrender` and gives the hero mercy for 20. The hero can also give up the words: a separate test Gemma suspend the fight until a decision is made `accept_surrender`but at most 30 s; the decision of the bandits can pass to the leader. Redemption, humiliation, memory, and pliability depend on the save branch. `--no-mercy` switch off. Conditions, restrictions and inspections - in [mercy-book](npc-agent-combat.md#mercy).

Checks: `test_dialogue*.py`, `test_talk.py`, `test_orders.py`, `test_knowledge.py`, `test_perception.py`, `test_daylife.py`, `test_parley.py`, `test_bounty.py`; e2e `m5e`, `orders`, `m6`, `see`, `initiative`, `day`, `noise`, `road_bandits`, `bandit_parley`, `bandit_bounty`, `bandit_hold`. Complete list, preparation of scenes and checks of retaliatory strike - in [scripting](npc-agent-checks.md); inspection of battle and mercy - in [battle-subsystem](npc-agent-combat.md).

Limitations: Fast circuit requires `--decider-url` or `GOTHIC_DECIDER_URL`, knowledge requires a loaded plot graph. The schedule changes only in NPC from the engine list; story characters and posters save space, sleepers do not get new classes.
Battle body — [plan-by-plan](npc-body-control-plan.md).

## Plan and log

2026-12-30, #2419. A companion waits for people in a door, goes round a passage that stays closed and stops with a reason where there is no way. Before, it stood at a taken door for good and ran back and forth at a shut one. Walking along the points where it had seen the hero did not help at a closed door and was not kept ([report](../reports/npc-agent/2026-12-30-follow-door/README.md)).

2026-11-28, #1102. The action key releases NPC before processing `PERC_ASSESSTALK`. Terms and options of dialogue determine game scripts.

2026-11-10, clip of gestures and lies in the game. Debugging `serve --debug-leak [upper|lower]` makes a breakthrough true for shooting: each `[felt:…]` breaks through without known deception and lot, the probability formula is untouched. Demonstration of `face_cues_demo` (2, `off`): Wine with four specified lines with booth tags `face-cues-clip.bench`. [Details](npc-agent-dialogue.md#face-gestures-and-feeling-when-lying-v61).

2026-11-10, face-over. The finished line is sent as soon as main. A gesture or feeling after the end anchors itself to the first word of the next line; the label without subsequent words is dropped from `debug` at the final stream reset.

2026-11-10, face gestures and feeling when lying, server v61. `MoodTags` nine gestures and `[felt:…]` without cutting the line; `face_cues.py` allows leaks only when covered by a witness, hunting secret or dishonest intent of the transaction. Anchor - words cleared line, the probability depends on the rate and `lie_skill`;  NPC and id lines give the same result.  `say.cues` / `say.leak` fields are optional, but the bridge is only accepting them; reproduction is a separate task. [Conduct and verification](npc-agent-dialogue.md#face-gestures-and-feeling-when-lying-v61).

2026-11-09, code failures in history NPC. The v3 mind in the test bench repeated the deal that was already offered by the recorded Sol ([report](../reports/npc-agent/2026-11-02-sol-mind/README.md#next-steps-1)). Check such a repeat in `propose_deal` is with 2026-10-12: the same conditions when the window is open for the second time is not shown, and the open offer is in the environment NPC. Another deal was repeated - rejected by the code. 2026-10-14 Cavalorne twice asked the hero for "ITWR_CAVALORNLETTER", and there is no such object; the code understands things from the same day. The reason for the repetition is the story between the moves: only words remained in it, and the code response to the call disappeared. In 249 live moves of five tracks, 3 fails 104 calls, one repeated by the same call. Now the refusal is recorded by a note after the words of the move.

2026-11-05,  Sol on all moves, offline, 138 moves 11 conversations and 69 samples. The user selected the "Sol thinks, Gemma says" circuit for all moves Sol.  `gist.py`: Sol writes the essence, Gemma says the first words (reaction or reflection), then voices the essence. Three circles of clues in a small sample. A hint of voice after the phrase of the hero and the line "hold on to the essence" removed the voice from the essence: decisions with loss became 2 from 27 instead 19. The recap of the first words was removed by repetition: 1 instead of 11. Complete run: tests about the past - 54 faithful from 69 (Sol itself - 52), invented 2. On solutions to real 3–4 losses from 77, voice is heard via 4,1 with median. But 41% first words cut off the game filters, and silence longer than 5 s - in 13% moves at the threshold 10%. Before embedding: Cut the first words, not throw them away; erase the challenges of history Gemma; refuse vote-in; check if the block is not cutting off "[Voice]"action Sol. [Report](../reports/npc-agent/2026-11-05-sol-gist/README.md#conclusion-vs-acceptance).

2026-11-05,  Sol, Voice Gemma: Offline, 69 Tests of the Past. User decision: Sol writes the essence after the hero phrase, Gemma voices it, and while Sol thinks, Gemma recalls aloud ("let me recall"this)is the user's idea. Bottom line: 45 faithful from 69 vs. 52 when Sol answers itself. Voice via 5,4 with after phrase in median now Sol starts with 2,3 s. Thinking sounds like 0,4 c, but the first option of the prompt is uniform (all 69 begin with "Hmm...") and in 8 cases gives the beginning of the answer. Silence from thought to voice – 3 in median.  Sol is now in the game, and the "Sol only thinks" scheme does not work on any move. The user decides whether to turn it on in all Sol moves or only on questions about the past inside the hybrid. [Measurement and design](../reports/npc-agent/2026-11-05-sol-gist/README.md).

2026-11-05, general character memory, check "can Gemma voice ready", offline, 69 phase samples 1. The user objected to the conclusion of the 2 phase "the case in the model": Sol we only think, and ready-made Gemma should be able to say. The audit confirmed him right. The answer is the answer given by the block "answer solved, tell him" Gemma level-voicing Sol: standard-- 53 loyal 69ooh Sol — 52.  Sol response she saves in 44 from 52 samples where Sol was correct. The same data, filed as "thoughts, only you hear them", together with the prompt of the samples "don’t agree and do not refuse, you will decide later", give 35 and the following 38.  Gemma cannot answer itself from memory: with an honest hint, it is 29 from 69 and with a memory in question, and without it.  `items_for` searches only give it the right fact in 18 samples. From the selected, she adds outcomes and events and reads the end of the conversation as the present. Ways, decision by the user: Sol writes the essence after the hero's phrase, and Gemma voices it;  Sol is answering itself. Search code without Sol is not yet suitable. [Report](../reports/npc-memory/2026-11-05-shared-memory-phase2/README.md#check-can-gemma-voice-ready-made).

2026-11-05, the general memory of the character, the 2 phase, offline, stopped after a small run: the mind course of v3 writes the same memory points, and at a new meeting the opening move of Sol writes Gemma "Voice". The train of mind holds the price of v3: 162 token, 6,0 s 89% moves keep up with the phrase obsolete 1 vs 1  v3. But on the record Gemma he answers questions about the past no better than he does without it 7 loyal 16without memory 8ooh Sol 14. I attributed it to the model: questions about the conversation that both models have in their history Sol sure 36 from 50, Gemma - 16. Check above clarified the conclusion: Gemma does not know how to choose the right from memory, and the finished voices at the level Sol. [Report](../reports/npc-memory/2026-11-05-shared-memory-phase2/README.md).

2026-11-05, general memory of the character, 1 phase, offline: after a conversation, Sol turns it into memory points with one call NPC. The item has a source, conversation lines, game id and expiration date, and the old one closes the code: on the slot, in truth chronicles and on the hearing chain. On 11 conversations Cavalorne and Xardas convolution costs 238 output tokens and 6,7 s There are no false facts, outdated 1 vs 3 points in the mind v3. Cavalorne through meetings remembers theft, bandits and a letter, the hero’s lies lie lies with the source of "the hero". Gemma the card and memory items answer the questions of the following meeting no better than without them: 26 faithful from 69 and there and there, at the Sol — 52.  Gemma bottleneck is drawing, not memory access. A blind page awaits the user.  AriGraph and other memory research – [report](../reports/Общая%20память%20NPC%20для%20Gemma%20и%20Sol.md), pilot — [report](../reports/npc-memory/2026-11-04-shared-memory-phase1/README.md).

2026-11-03, hero names are corrected to models. Recognition writes "Covalorn", "Sardas", "Braga", and the user pronounces the names correctly. The code already knew the name to choose the addressee, but the text did not change, and the distorted name reached Sol, Gemma, mind, memory and search for knowledge about people. Now `fix_names` replaces it with the correct one: in addressing someone who is nearby, with recognition, inside the phrase, only a consonant letter. Measuring: on 447 live phrases - 19 of 23 distorted names, no incorrect replacements; on the texts of the original dialogues - 0,33 replacement with 1000 words, almost all - the same name in another spelling ("Andre" → "Andre"), incorrect 14 from 207 thousand (" Wolf "→ Wulf,"Thigh" → "Pedro"). 6 sms on the median. [Report](../reports/npc-agent/2026-11-03-hero-names/README.md).

2026-11-03, mind Sol v3, offline: the mind stores the code, and Sol writes only edits - add an event with importance, feel with time, close the thread. Little things are forgotten after a conversation, feelings cool down on game time. On the same 11 conversations: 153 output token per move instead of 1027, the entire 7,1 move with and time to the character in 91% moves (v2 — 62%), the mind is no longer than 1708 characters, "the hero confused the name" – never once. The first round left obsolete (39 marks referee vs 14 in v2), the second — 18. Cavalorne remembers theft, help and letter at next meetings. The tape is read by the user. [Report](../reports/npc-agent/2026-11-02-sol-mind/README.md#mind-v3-edits).

2026-11-03, mind Sol v2, offline: the mind holds events between NPC and the hero, feelings with power, desires for three terms, faith with the source, opinions about others and moves from meeting to meeting along the chain of saves from the memory base. Cavalorne at the next meetings remembers theft, help with bandits, a letter and anger at the hero. But the mind is rewritten entirely and inflated: up to 1439 output tokens and 14 with on the move; 6 the mind writes "the hero confused the name" by taking over the corrections of the recorded name Sol. The next step is to edit your mind instead of rewriting and replace the distorted names with models. [Report](../reports/npc-agent/2026-11-02-sol-mind/README.md#v2-richer-and-between-meetings).

2026-11-03, audit of the debt ([A.json](../reports/infra/2026-11-02-tech-debt/audit-2026-10-26/A.json)) revealed the loss of the redemption upon refusal after the winner’s package. If the ally fails to calm down or the hero strikes, the ransom is returned to the vetted `story_effect/give`; after downloading another save, the return is not performed.

2026-11-02, mind Sol, offline pilot of stage two: 11 recorded conversations of Cavalorne and Xardas, 138 moves. Before each phrase of the hero Sol writes a thought to the voice and mind NPC: opinion about the hero, faith, doubts, desires, threads, mood. Thoughts can reach the phrase in 94% moves, there are no false facts in the mind, Sol calls in 1,64 are times more. The first prompt of the mind did not act itself: where it spoke GemmaHe repeated the action Sol in 1 case 14. Second circle (the mind decides and does, the voice only speaks) 10 from 14;  9 calls from 10 cover the places where Sol promised with words without a call. User ratings - on pages of mind feeds and blind evaluation. [Report](../reports/npc-agent/2026-11-02-sol-mind/README.md).

2026-11-02, checking replays from different characters, offline: 10 characters from tracks, 12 simple hero phrases, Sol, Gemma without thought and Gemma in thought Sol. There is no trouble in the hybrid: the turns that coincided with an unrelated character on the same phrase, 1,9–3,6% vs. 2,5% in the game Sol. Gemma without thinking says the model stamps: "You dare talk to me like that" in 6 characters, including in response to praise, only 18 stamps against 2 in the game Sol. Everyone has repeats inside one character, Sol has the most, it is character stability. In the Gemma hybrid, `[sol]` 128 is in vainly tagged from 360 simple answers. [Report](../reports/npc-agent/2026-11-02-repeats/README.md).

2026-11-02, NPC they don't change names anymore. Recognition writes "Kovalor", "Devolor", "Sardas", and Sol corrected the hero: in 123 recorded moves of Cavalorne and Xardas - five times. Users pronounce names correctly, they are annoyed by the changes. In `RULES` added the rule: words of the hero records recognition, distorted name – a recording error, correct pronunciation can not be. Check - same moves through Sol with written instructions: with the old rules, the name is corrected in 8 answer 9with the new ones in 0 from 10. To the nickname "Hey, cat" Xardas still responds with a barbing.

2026-11-02, hybrid entirely with route classifier, offline, same 123 of the course of Cavalorne and Xardas. The classifier (Gemma "yes/no" in the hero's phrase) gives the Sol decision, the simple Gemma responds by a short thought Sol and can still give way to the tag `[sol]`; tool calls removed from her history. Outcome:
-  68 solutions reached Sol: 65 gave the classifier, 3 gave its pass in the fight Gemma gave itself;
- Gemma  34 is answered from 55 simple phrases (28% of all moves), the line begins via 0,47 with after the hero versus 3,0 phrase with the recorded Sol;
-  Gemma made one commitment: "give" to the hero’s answer inside the bargaining for money. The rule "after Sol with a question – again Sol" closes it, but you need to check it on fresh tracks;
- no text of the calls in the lines.

Sound not decided. Blind evaluator Claude put Gemma not below Sol in 9 moves from 34, but on the first pilot’s sheet he dispersed with the user (10 from 30 vs 22 from 30), so that the item on hearing assessment is left to the user. [Report](../reports/npc-agent/2026-11-02-hybrid-gated/README.md).

2026-11-02, route classifier for hybrid: offline, on 447 phrasing 11 NPC from 7 live tracks (Mac and Ryzen). I put the tags on Sol, I checked them against the recorded calls and manually disassembled: 199 phrases with a solution, 248 without a solution. Gemma 4 12B, answering with one token "yes" or "no" for one phrase of the hero, checked with the removal of the track:
- finds 95,5% solutions and keeps 71% simple phrases;
- responsible for 0,09 s;
- transactions, items and money are not missed; misses directions to the enemy in the fight, "yet" and one report on the made quest.

FRIDA with logistic regression, only 40% is simple. Isa 9 promises that Gemma in a hybrid, the classifier would take over Sol 8. The next step is a hybrid whole, where the stroke distributes the classifier. [Report](../reports/npc-agent/2026-11-02-route-classifier/README.md).

2026-11-02, hybrid "Gemma speaks, solves Sol", first stage, offline, 123 moves Cavalorne and Xardas. Scheme: Sol before the phrase of the hero writes a short thought, Gemma on it either answers itself, or starts with `[sol]`, briefly responds and gives a move. The thought in ~110 tokens has time to phrase in 96% moves, the first sentence of Gemma — 0,41 s The Gemma route does not hold:
-  9 from 70 left to herself answers she agrees;
- transactions and quests are given by Sol in 7 from 10;
-  19 from 53 phrases before transfer already agrees;
- squawks the call text three times `propose_deal`.

The next step is a route by a separate classifier of the hero phrase. The second stage, the Sol background mind with the NPC opinion and state, is described but not built up prior to the user's decision. [Report](../reports/npc-agent/2026-11-02-gemma-sol-hybrid/README.md), [second-stage](../reports/npc-agent/2026-11-02-gemma-sol-hybrid/mind.md).

2026-11-02, "Sol thinks Gemma says" pilot: on 30 recorded moves by Cavalorne and Xardas. Gemma 4 12B he says the whole line of thought that Sol wrote before the hero's phrase. The user rated the blind: Sol 13/16/1 ("good", "dead", "bad"), Gemma by thought in advance 12/16/2.  Gemma is as good as Sol in 16 moves from 21, first sentence 0,58 instead ~2 s. It doesn't work like it does:
- Gemma without tools, promises in words that no one has solved: 4  30;
- thought is written 11 with and has time to catch the hero phrase in 79% moves;
- in moves with Sol commitments better.

We don’t build a thought layer until the user chooses the next step. [Report, test bench and prompts](../reports/npc-agent/2026-11-02-sol-thinks/README.md).

2026-11-02: eliminates the overlay of votes when passing the change to the leader, found in the live `C_band`: his current move reserves a place immediately behind the addressee in the same round `GroupTalk`; the leader thinks after the text of the addressee and sounds after his first words. Without `GroupTalk`, the way is the same. The live run didn't happen again.

2026-11-02,  F1 review: before encoding, the text is trimmed to 4000 characters, the hash remains from the full line. Known model and dimensionality are used without repeating `health`; the shift resets them until the next check. The service error includes a `recall` and background coding pause of 60 s The presenter tested the real path on live FRIDA: a retelling of own 47/50, mixed 45/50, same 25/25, form 8/8 - Acceptance passed.

2026-11-01: after a positive test of passing the gang, the decision is transferred to a live participant of the pause with a strictly high `talk.lead`, with the choice of the first maximum rank. The addressee saves the first words and receives a note about the leader, and the real move with the original phrase and `accept_surrender` gets the leader without a new test; the pause and the initial limit of 30 followed by its course. `gold` with an empty wallet without `fine`, things are taken as before, an empty ransom is allowed with the result "the hero has no gold.". Added live case `C_band`: ask to Brago's henchman, take only Brago and stop both; humiliation is being observed. Live set didn't start.

2026-11-01: `recall` connected to `gothic-embed`: asynchronous client, general table of float16 vectors, background filling and rollback to search according to the words. Launcher transmits `llm.embed_url`; `recall_eval.py --embed-url URL` check-in path `MemoryStore`. Live FRIDA testing is performed after separate deployment.

2026-11-01,  Sol warming up: warming up according to the Gemma Sol scheme does not accelerate, do not build. WebSocket-warming up `generate: false` the subscription gateway accepts (0,58 c, counts 6 367 input tokens), but the model prompt does not give the present request after it takes from the 128 cache tokens from ~8,7 thousand, as well as without warming up. On 20 alternating pairs along the Cavalorne, the first word is the median 2,01 with no warming up and 1,93 with it  −0,45…+0,39 pair difference with (95%), warming up faster in 12 from 20. Server partition from `responsesapi.websocket_timing`: ~0,7 from to model, ~0,8 from model to first token, ~0,4 with delivery; the Cash Prompt is almost unaffected by this. [Report and `probe.py`](../reports/npc-agent/2026-11-01-sol-prewarm/README.md).

2026-11-01: in the Ryzen game, Brago and his assistant stopped responding after the payback dialogue (`amends`): `parley.negotiable` read `node` for each edit of the plot as a string, and `add_node` has a dictionary. `AttributeError` he dropped every move of the bandit, and the chat stayed "on Brago thinks...". Fixed reading of edits, failure of expansion no longer drops the move, failure of move completes the status by mistake. The step flow is now closed in the turn problem (`aclosing`): after `break` the fast model was closed by the finalizer of the cycle in a foreign context, and the reset was `QUICK_SLOT` fall off `ValueError`.

2026-11-01: background ringleaders are turned off in `off` scenarios, except for explicit `bandit_parley`, `bandit_bounty`, `road_bandits`, `companion` with announced call. The usual game and live backends retain the same behavior; the rent of silence and ultimatums do not depend on the switch. Checks: `test_cli.py`, `test_parley.py`.

2026-11-01,  F1 re-review: check for the aging `_dead` mark removed when recording the defeat. The existing three-fall test no longer sends intermediate recovery messages and checks the meter 3.

2026-11-01,  F1 review: NPC recovery is also counted for live impact and native activities `NpcRoster`; repeated drop outside `NpcViews` radius increases the counter again. The existing test separately checks both sources of recovery without any `NpcViews`.

2026-11-01 — added daytime memory of defeats from the hero and companions in `Chronicle`: the counter of falls, notes of witnesses, time lines of the full situation and hint of battle screams. The moves of mercy are excluded from the total limit of the group's votes, so the offer of surrender is not lost to the first and next participant of the fight. The switch is the old one `--no-mercy`; the engine, protocol, crime and humiliation scene didn't change.

2026-11-01: the hero's knee position is retained when turning the mouse, talking and chatting, including `startDialog`. The player’s explicit actions and system resets take it off with one line of reason in the game `game.log`; `heropose check` checks the mouse, `ptt_start` and `Forward`.

2026-11-01: after the merger of `main`, the gangster `road_bandits`, `bandit_parley` and `bandit_bounty` were transferred to `GIVEN`: `LLM=auto` choose `off`Decisions and silence are declared through `model_off(dialogue).given/silent`; unannounced challenges fail the script. In both cave scenarios announced the ringleader;  `bandit_parley` retains 30 ultimatum c, attack after unanswered deadline and checks for termination of combat pay. `road_bandits` declares the claim of 100 Gold on 60 C and Pay the Armistice on 4 H, checking the consequences in the game.

2026-11-01: live surrender decisions transferred to a common manual runner `scripts/e2e-live.sh`. The mistake of chance does not stop the others; model selection and execution facts are stored separately, requests are considered by the steps of the track, the summary contains the shares of decisions. Automatic regression does not start this set.

2026-11-01: the independent intention of the companion is different from the response to the direct request of the hero on the already existing source of the course.  `set_intent fight` is accepted as an order in response to the hero; events, overheard, initiative and care still require a reason. In the production of `companion/defend` increased the reserve of distance before the companion stop: the occult shifted the bandit to 3,90 m, and the previous tolerances did not guarantee 12 m after the approach of the hero.  12 m check threshold and `pace` point retained.

2026-11-01: checking the reason for `set_intent fight` bandit extended to the companions of the hero; detention releases the accepted attack on a particular companion, without replacing the target with a hero. Non-bandits, Dexter's camp and their unturned important dialogues keep the rules. `crime_ally` it is launched with `--no-parley` as it checks for crimes and sets Brago's attack on Cavalorne without a negotiable reason. Tests - unit tests `test_parley.py` and `test_executor.py`; e2e after this edit, they haven't been driven yet.

2026-10-31: server enabled v49 retention by default and extended negotiations to road gangs. Verdict without model prolongs silence until the occasion, the leader cries out once per meeting; after leaving beyond 30 m from the entire gang on 60 with a possible new call. The agreement and ultimatum also protect the companions, their model can not start a battle without a reason, the hero's order and protection from the blow are preserved. Their important dialogues, Dexter camp and native fees remain scripts. `--no-parley` shut off hold and negotiate. Checks: `test_parley.py`, `test_orders.py`, `test_initiative.py`, `test_dialogue.py`; e2e `road_bandits`, `bandit_parley`, `bandit_bounty`.

2026-10-31: correction of the review of road negotiations: active ultimatum keeps silence after the hero's answer, the approach is tried once per meeting, extensions do not request pictures after the attempt, the composition of the meeting does not roll back after the approach. The care count doesn't clog the chronicle; the independent intention of the companion model is checked before execution, direct orders are preserved. `bandit_hold` the tester responds to the hold, and `fight_reactions_bandits` / `fight_reactions_flee` checks the native response: these test benchs are run from the base `--no-parley`. Cave scenario also tests expired ultimatum and post-term assault.

2026-10-28, late sample at the gate: in live B_guard sample twice met the deadline 2,0 with no single token; the answer was not 1,92 with the header.  `gothic-gemma` magazine revealed that the server is taking time to parse the prompt: with `--cache-ram` default (8 GB) llama.cpp on each new task copies all idle slots with new content (`cache-idle-slots`) into RAM, and the slot that is changed by the prompt - again. In a gate fight, three slots had just filled in the fighting cry and SVM of a nearby guard, and a try on someone else's NPC slot was waiting for those copies. Measurement on a temporary server (4 slot, f16 KV, three NPC ~1,2 thousand tokens then the classifier, by 3 repeat:)as now - your 464–644 ms slot, someone else's 507–526 ms;  `--no-cache-idle-slots` - your **73–87 ms** slot, someone else's 504–664 ms;  `--cache-ram 0` - your 71–77 ms, someone else's 128–205 ms but NPC returns to its prompts go up from 0,43–0,74 to 1,08–1,15 s. Selected its fourth slot classifier and `--no-cache-idle-slots`: return NPC from the cache is saved, the slot when changing the prompt is still stored in memory. `run.sh`: `-np 4 -c 65536 --no-cache-idle-slots`; the server learns the number of slots from `/props` and without the fourth slot works the same way.  `dev-ubuntu` also returned KV cache q8_0 instead of f16, left from the measurement after unlocking the graphics card: the difference there was within the margin of error; video memory is used 13,4 GB instead of 14,0. After restarting live B_guard still late: the response headers through 2,7 with when parsing the prompt for 85 ms. With `PYTHONASYNCIODEBUG=1`, there was a stoppage of the AI server event cycle immediately after the phrase: `_situation` 4,9 c inside – `Knowledge.prepare` (1,35–1,46 from the processor to each move of the guard, fake scene `gate`). `Partial.value` the guard `B_GETGREATESTPETZCRIME` 64 has tens of thousands of times and `C_NPCBELONGSTO*` under it, 1,39 million calls; `Atoms.add` re-route the body functions for each condition.  `Partial` now remembers the value of a function by argument and depth if it didn’t ask for the course of the conversation (`flow`), and `prepare` bypasses the body of each function once. Outside game guard 6081 → 14 ms; `brief` all 1176 species (392 NPC × 3 random states) matched the old code. Because of the cycle stop, the test time did not work: the cancellation that came while httpx opened the connection was lost, and the sample returned "yes" to 2,97 with the test. Reproduced on a local HTTP server, fixed by a separate query task. The `surrender_live` scene, after accelerating, lost focus twice on the `MIL_309` neighbor over 1,5 with T holding: the key is now clamped once, then the focus is returned up to five times by teleport right before the phrase. Live `SURRENDER_CASES=B_guard` after all the edits: a test of "yes" for **139 ms**, pause in `MIL_310` 165 ms and `MIL_309` 238 ms, 0 strokes after pause `accept_surrender` started on 6,315 s, his words sounded on 10,602 with  25 → 125, Native `FIRSTWARN` No.

2026-10-28, silence after adoption: in live `surrender_live` B_guard after adoption opened native `DIA_MIL_310_STADTWACHE_FIRSTWARN`, and the engine rejected the tail of Gemma and `words` (`say: npc cannot speak now`). The dialog condition checks `Npc_RefuseTalk`, so acceptance adds the addressee and `refuse_talk` allies to 30 with the same packet `calm`. `SURRENDER_CASES`  `surrender_live` only runs the scenes named; the hero’s focus is checked again after holding the conversation key because he was intercepted by the neighboring one `MIL_309`.  `SURRENDER_CASES=B_guard` live on Mac — done: `accept_surrender` on 5,374 c, `words` sounded on 13,543 c `FIRSTWARN` and `cannot speak` no, after taking 0 hits. The guard's change test is `late` again (Gemma 1,92 response c), the pause did not apply - this is not included in the editing.

2026-10-28, only tools in parallel Sol: at the end of the full situation, the exact instruction not to write the text and immediately call the tool is added. If Gemma is silent and the first Sol response is empty, one additional step with normal speech without this instruction and with `tool_choice="none"` voices the response before a single execution of the source tools. Previous fallback buffer retained. Fake-the checks fix the blank/erroneous Gemma response, the lack of instruction in non-combat, event, serial combat and `mercy` moves, and single `words` after Gemma at Sol without text. Target set – **254 passed  82,29 with**, Ruff of three Python files and `git diff --check` passed.  Mac `surrender_live` — **7/7 done, exit 0**, all **5/5 accept_surrender** accepted, Sol without text in **5/5 B/C**. Median started the **4,699 with** tool instead of **7,979 with** (−3,280 s; −41,1%), step Sol **3,609 with** instead **5,482 with**; output **295 instead 545** token. Acceptance not completed: **4/5** pause – B_guard test expires **2000,4 ms**;  `FIRSTWARN` rejected its `words` after adoption, the other four sounded once after the adoption Gemma. Decisions were not overplayed, the trial, pause, models and engine did not change. [Table and limitations](../reports/2026-10-26-surrender-live.md#sol-parallel-textless--2026-10-28).

2026-10-28, continuation of parallel Sol on Mac: Ryzen SIGKILL played on pure `main` (`9095f9c7d`), it's a test bench failure, not a mechanical attempt. After a separate base import and waiting for `personas.warm` before the Mac `mercy` preparation, 7/7, `hero_yield` — 5/5, both with 0,56 combat stoppage. Due to the ray-query shader compilation hanging, the further test bench used the existing `-rt 0` and the disabled publication of the database to the network, without engine edits. One set of seven live solutions in two launches: the first four scenes of done, B_guard completed Sol via fallback after Gemma error and mistakenly stopped by the previous criterion, then only two remaining performed C, 2/2 done. The criterion allows for successful fallback; A/B never overplayed. All seven tools adopted, 5/5 and 0 hits pause after application before solution. Median of the beginning of `accept_surrender` — 7,979 s for the goal ≤5,0 s; single-handed 7/7 done no, y B_guard the control window is not completed after acceptance. The track shows open pre-connections, 0 with waiting, first 0,175–0,389 event with, 4,623–7,330 step itself with and zero cache with 4/5 B/C.  B_guard 4,963 delayed from Sol context preparation returned to sample; this latest edit passed the 251 fake test for 83,01 c and Ruff, live responses were not re-requested. [Tables and limitations](../reports/2026-10-26-surrender-live.md#parallel-kick-off-sol--2026-10-28).

2026-10-27,  Sol parallel start: in the course of the battle on the phrase of the hero Sol waits only for a test of surrender and then works simultaneously with Gemma, without her words in the request. When Gemma is empty, the first answer buffer is voiced Sol; no request. The step track stores the start and end, the state and time of opening WebSocket, the connection wait, the sending, the first response event and the input/cached tokens; `tool_start` marking out. `surrender_live` before B/C sends real `PttStart` to the existing `debug ptt start` command over 1,5 from before the phrase, cancels the record without ASR and keeps the actual advance. Checks 251 fake- Test 15 track-test/WebSocket and Ruff; `hero_yield`  Ryzen — 5/5 `done`, 0,54 from stop to stop. Two `mercy` launches are interrupted by SIGKILL games (three kills with internal replay in total), both exit 1; checks are stopped under the two-failure rule. Living solutions of the new path - 0, median ≤5 s and pause 5/5 not confirmed. [Details and times of failure](../reports/2026-10-26-surrender-live.md#parallel-kick-off-sol--2026-10-28).

2026-10-27,  P2 F1 review - second phrase during the pause: the cancellation of the old move by the new hero's line keeps the pause of the addressee and allies and binds its completion to a new move. The original 30 timer is not recreated; no Gemma retest is required. Fake-regression sends both phrases through `say_as_player`, delays the conversational model, checks for no attacks and the previous deadline, then resumes the fight after the end of a new move without taking the. Targeted check — 246 passed, 1 deselected; Ruff passed. Fake-e2e `hero_yield` on Ryzen — 5/5 `done`, exit 0 for 17 s.

2026-10-27, revue P3 F1/F2The stroke that interrupts the pause no longer comes out `_hit` pre-recording `Battle`, `_betray` check-up `_offer`.  `_resume_hold` Error Removes `_hold_used` from Participants; the next fight is a test again. Fake-regression checks for the first strike with normal and low HP, the subsequent strike without a second attack, and a new pause after a failed resumption. Targeted check — 245 passed, 1 deselected; Ruff passed. Fake-e2e `mercy` — 7/7 `done`, exit 0, stand-off 0,58 s

2026-10-27, full live run of sequential sample: **7/7 `done`, exit 0**, one run without repeats. The pause triggered **5/5**, 0,868–1,554 s sample, confirmation of 0,874–1,561 pause with. After the pause and after the adoption – 0 hits all attackers.  B_guard also stopped at `MIL_309`, in the C_brago — `BDT_1015`. The first words of Gemma regarding the previous full table are +99/+147/+341/−386/−547 ms maximum 341 ms within the 400 ms. All seven decisions taken; ransom and humiliation chose Sol. [Table and diagnosis](../reports/2026-10-26-surrender-live.md#complete-run-with-successive-break--2026-10-27).

2026-10-27, sequential test: the first words of the combat move according to the phrase of the hero wait for the completion of the classifier; the term is extended to 2,0 s Slots and cancellation of background generation are saved. Taking the change, even without pause, reassures the closest allied strikers of the same gang/guild with `ATT_FRIENDLY` and intent `wary`; the truce preserves this native relationship, the ransom is received only by the addressee. Fake-checks confirm the order of requests, the ally stop without pause and the absence of transfer of ransom. Target set — 295 passed, 1 deselected; first 2 drop expected for previous `ATT_NEUTRAL`, wait updated. Recognition – 16/16 and 0/15, median 102,3 ms; consecutive addition of the first words - median 449,1 ms, p90 983,0 ms without assert. Fake-e2e  Ryzen: `mercy` 7/7 per 17 s `hero_yield` 5/5 per 15 s, both exit 0.

2026-10-27,  F1 review: Repeated hits of the hero after the break no longer start `_resume_hold` again and do not bypass the usual accounting of the battle. An immediate return interruption from `_hit` is only valid for an active pause; late impact still cancels the surrender if it is performed. Regression checks the second hit to the end of the turn: update HP/ `Battle` time, offer NPC surrender at low HP and exactly one native attack on the participant. Narrow checks along with acceptance races — 9 passed; target set: 240 passed, 1 deselected per 41,54; Ruff passed. Fake-e2e `mercy` on Ryzen — 7/7 `done`, exit 0 for 20 s

2026-10-27, full authorized start after fixing RPC focus: **7/7 `done`, exit 0**, no repeats; all five B/C phrases sent with the right game focus. C_bandit: " 1,290 s → `_calm` 1,299 confirmation with → `ZS_ATTACK` 1,365 exit with, hits before and after pause 0. In the remaining 4/5 samples, the 1,5 period expired with: there was no pause, before the adoption of Sol, 1/2/3/8 hits were registered.  B_guard neighbor `MIL_309` continued to beat after stopping the addressee (even 7 hits); the usual acceptance without the beginning of the pause did not change. Allies pause tested by fake test, live C_brago test expired. Expectation values of the /lock classifier slot - 0/0 ms; mainstay HTTP Gemma. The rapid stop of all five fights by this run is not confirmed. [Full table and diagnosis](../reports/2026-10-26-surrender-live.md#full-run-with-pause-to-30-s--2026-10-27).

2026-10-27, authorized launch after term change: 2 A – `done`, then B_lobart pre-quote error, exit 1; others B/C untested. The reason is the wrong treatment of `Snapshot.player.focus`. Focus is checked by existing `link.npc_view([npc]) → NpcView.hero.focus`; API corrected without changing the engine and protocol. Fake-checking of the real RPC-decoding and predicate with foreign and target focus passed, Ruff passed. The 7/7 live acceptance remains incomplete; the second launch without a new permit was not carried out. [Data and preparation error](../reports/2026-10-26-surrender-live.md#permitted-launch-with-30-limit-c--focus-schema-error).

2026-10-27, long-distance solution: pause is held until the end of the conversational course, the limit timer is increased from 15 to 30 s. Acceptance, end of move without acceptance, error and hit of the hero are processed in the same way. Fake-check shifts the clock: at the 20 second of the incomplete move, the pause is maintained and the change is taken from it; after 30, the fight resumes with still active progress. By user decision, first-word supplements remain in the output of a live assert test for total delay GPU; the recognition checks all 16 "yes" and 0 false "yes". New measurement: 16/16, 0/15, median of 100,1 ms; supplementation on ten alternating pairs - median 109,7 ms, p90 914,8 ms, maximum 1276,0 ms. Previous p90 836,4 ms preserved as known tail of previous measurement. The target fake set is 265 passed, 1 deselected for 44,35 s; Ruff nine files passed through. Fake-e2e  Ryzen: `mercy` 7/7 per 23 c `hero_yield` 5/5 per 16 c  exit 0 on first attempt.

2026-10-27, live launch with full-time logs: 4 `done`, 1 `failed`, 2 cases not run, exit 1. B_lobart: "yes" 1,311 c.confirmation `_calm` 1,350 s exit `ZS_ATTACK` 1,384 s; B_bandit: 0,935 → 0,945 → 0,982 s. In the current pause of 0 hits in both. Lobart’s decision came on 23,489 s: after the stipulated expiration of 15 from the battle again there was a 4 hit, so there are no zero hits before the decision in this case. B_guard untested: the phrase went to the neighboring `MIL_309` instead of `MIL_310`, the expected move did not appear for 120 with the. In the preparation added focus check after the actual impact and the restoration of the position / turn existing `teleport`; before the phrase requires a focus on the addressee. The engine and protocol were not changed, the replay of live play without a new permission was not performed. `mercy` on Ryzen — 7/7 `done`, exit 0 per 20 c battle-fight 0,84 s. [Table and diagnosis](../reports/2026-10-26-surrender-live.md#live-run-with-staff-magazines---2026-10-27-focus-error).

2026-10-27, new delay criterion: the user has replaced a maximum of three pairs with a median of at least ten pairs ≤200 ms with a sample/sample "alternation". One live test on ten pairs passed: median supplement 134,2 ms, p90 836,4 ms, maximum 890,2 ms. Recognition – 16/16 true "yes," 0/15 false, median 105,6 ms. Two fake priority checks are added: active fighting scream is canceled before the break, new /SVM warm-ups / combat screams during it are not triggered. Target set of mercy, conversation, incidents and combat lines - 263 passed, 1 deselected over 43,97 on the first attempt; Ruff passed. [Ten pairs](../reports/2026-10-26-surrender-live.md#acceptance-with-median-ten-pairs--2026-10-27).

2026-10-27, after PR #492: in the branch `origin/main` single-read OU ahead event loop; preliminary reading bypasses in scripts removed. For old B_lobart/B_bandit, OU locking in the recognition window is not confirmed: Lobart still has about 1,09 after the phrase worked fighting scream generation; the server query of the bandit classifier was 1,090 c, and its `prompt_ms + predicted_ms` — 405 ms. Added priority of the classifier over background generation and diagnosis: `quick_request` keeps the waiting slot / lock, `surrender_probe` - background cancellation, sending, first token, completion and server /client timings, `surrender_hold` - sending and confirmation `_calm`; the script saves these records near the exit from the `ZS_ATTACK`.

Two new live recognition tests: both 16/16 true "yes," 0/15 false; medians 98,8 and 114,7 ms. The first words were added to 654,3/87,6/109,0 ms and −117,4/508,4/121,6 ms, so the limit of 300 ms is not exceeded twice. Under the two-failure rule, the checks are stopped; new live game hasn't started. The cause of the additional delay in the parallel request has not yet been eliminated, new changes in priority fake tests have not yet been verified. [Numbers and server diagnostics](../reports/2026-10-26-surrender-live.md#continuation-after-pr-492).

2026-10-27, continuation of the pause of the battle: recognition is made in a separate Gemma request with a system instruction of the classifier without a persona; entry – the hero’s phrase and the opponent’s optional last real words in the current battle. Format of response — GBNF `да`/`нет`, `max_tokens=4`, `temperature=0`, `thinking=false`. The request goes simultaneously with the first words on the unsecured idle slot or displaces someone else’s idle LRU slot with the removal of its binding and cache marks; the speaker slot and busy slots do not touch.  1,5 period from the phrase and previous move in the absence of a slot, failure or failure saved. Address and closest native allied strikers await a decision on the spoken model; `accept_surrender` works from a pause, and the end of a move without taking, 15 with or hitting the hero returns the native fight. Pause available once per fight. `surrender_live` measures `ZS_ATTACK` output and hits after a phrase;  NPC itself, Sol launch order relative to Gemma, humiliation, engine and protocol have not changed.

Continuation acceptance: 235 fake talk/spares/incident tests, Ruff, game builds and storygraph passed.  Gemma: 16/16 true "yes," 0/15 false, median 103,1 ms; first-word addition 9,6/83,6/129,9 ms. In fake-e2e, the preparation reads the original lines of the addressee and the closest witnesses outside event loop in advance: a cold synchronous reader tore off RPC and on a clean basis `main`. The only run with live solutions stopped after 4 `done` on B_guard due to further blockages of this reader in rumors. For B_lobart deadline Gemma the way out of battle 7,122 s;  B_bandit hold — 1,747 s. The hits after stopping both are 0, but the limit of 1,5 c is not passed, B_guard and C are not completed. [Table next to the old one](../reports/2026-10-26-surrender-live.md#battle-pause-acceptance--2026-10-27-not-completed); live reception remains unfinished.

Previous attempt with a question on the addressee’s slot stopped by the rule of two failures: live test on 30 phrases in both runs got 0/15 true "yes" and 0/15 false "yes". The answer started with a mood tag;  JSON restriction ""with" four tokens yes/no line also failed to pass. Additional delay of first words: 289–336 ms and 433–541 ms at 300 ms. At that stage, the fake set of conversation, mercy and incidents passed 227 tests until the latest edits to the response format and acceptance races; they were only passed after them Ruff. E2E the only live `surrender_live` was not launched yet, and there was no new measurement table for the game; the mechanic wasn't ready to take it.

2026-10-26,  P3 F1/F2: `surrender`/`accept_surrender` only suppresses the spoken model’s own sounding text, not the spoken model’s own Gemma. Accepting the hero's surrender also exposes native `ATT_FRIENDLY` separately from the saved one `wary`;  `surrender_live` both surrenders are observed with 20 with re-attack checks. Existing fake tests check the order "Die!" → "OK, live", the absence of repetition after the model’s own text and native `calm` with a guarded intention. Checks: 181/181 `test_mercy.py` + `test_dialogue.py`, Ruff; Mac fake-e2e `mercy` — 7/7 (combat stopped for 0,59)c, `hero_yield` — 5/5 (0,54 c), both from the first run. The live run didn't happen again.

2026-10-26,  F1: `ATT_FRIENDLY` separate from the surrender intention NPC. In memory and in the environment, it remains `wary`; native `calm` gets separate attitude to prevent gun warnings. The existing fake test tests the effect, intent, memory and text of the environment at the same time. Checks: 180/180 `test_mercy.py` + `test_dialogue.py`, Ruff; e2e `mercy`  Mac with `LLM=fake TTS=fake` — 7/7 from first run, 0,58 fight ending with.

2026-10-26, live change correction: re-voicing of `words` after the move text is removed; the surrender uses existing `ATT_FRIENDLY` to prevent the native gun warning chain from bringing Lobart back into battle. New strike keeps urgent move NPC. Combat route takes native `ZS_ATTACK` into account before preparing expansions. Only Brago persona and `humiliate` selection description are specified, prohibitions and effects are saved. `surrender_live` adds Brago in the cave asking for humiliation and 100 gold, fixes the speech pattern and observes the surrendered NPC still 20 s a silhouette. Selecting a fast model address in e2e uses `llm.quick_url()`. Checks: 180 point pytest, Ruff, assembly Mac; live run after one repeat unchanged due to Gemma — 7/7, first words Gemma 1,010–3,082 s, Lobart without re-fight 20 s, Brago took gold and sword and chose humiliation.  [report](../reports/2026-10-26-surrender-live.md) has both launches saved.

2026-10-26: e2e `surrender_live` he observes six independent decisions of real conversational and fast models: surrendering the wounded Lobart/bandit, surrendering the hero to Lobart/bandit/guardian and asking for humiliation to the bandit. Models and tools are not substituted, the script writes calls, words, ransom, fight and delays in the game `surrender_live.json`; any final choice is passed. [Live run](../reports/2026-10-26-surrender-live.md).

2026-10-26, type of humiliation: distance 100 cm by frames of the test bench; native jet `PEE` in front of the kneeling hero is replaced by a directional `PFX_GAI_PEE`. Found on the road: the effect of the model without the `pps` scale lives one frame (`MdlVisual::tick` deletes it at zero time), so `PFX_GAI_PEE` has one key point on 100 s, and stops it `tickPeeStream`. The test bench received `ani` and `heropose`.

2026-10-26, strict delivery scheme: `humiliate` is included in `required`; the description requires explicit `false` transfer for routine delivery. Fake-test calls and scripts updated, waiting for protocol version — 52.

2026-10-26,  F1 clarification: the exact radius and mandatory free beam are limited to an explicit `go_to_npc.close:true`, which only sends a humiliation scene. All other approaches again use native `GT_Way`, the previous stop threshold and the `done` total by distance with an empty queue, as in the case of a queue main.  48/48 `test_mercy.py`, Ruff and Mac assembly completed;  Mac `humiliate` — 11/11 and `chests` — 5/5 from the first run of each. In `chests`, the usual `go_to_npc` Brago to the hero ended with `done` (21,7 cm, 101 ms).

2026-10-26, humiliation review: F1 – stopping native `go_to_npc` at a given radius and the result of `done` require a free beam, like an early bridge stop. F2 —  `player_goto` removed posture; e2e uses the existing `bodylive wait`/`hold back` test bench, passes through `PlayerControl::onKeyPressed` and requires real movement after native standing. No new messages, options and input handlers.  48/48 `test_mercy.py`, Ruff, `bash -n` and Mac assembly completed; e2e `humiliate` — 11/11 from the first run after fixes, 68 shots, moving the 57,4 hero cm after entering Back, 0 errors.

2026-10-26 —  `accept_surrender.humiliate` outcome added: Law and guild restrictions, native knees/urination, cycle retention and return to routine; v52 post-armour #474.  `humiliated` fact, NPC/witness notes and constant lines of full setting live in the save branch.  fake and e2e `humiliate` with positions and times added; without visual adjustment and new effects. Checks: 203 passed in `test_mercy.py`, `test_combat_barks.py`, `test_dialogue.py`; after the final stage, 48/48 `test_mercy.py`, Ruff and Mac assembly were completed. E2E `humiliate`  Mac — 11/11, 67 images, `S_PEE` on 68,5–70,8 cm `said` via 4,7 ms on fake, native `T_PRAY_2_STAND` output confirmed. First e2e — 10/11: Preparatory strike used the same fake phrase, corrected by disabling screams from strikes only in the preparation of the script.

2026-10-26 — added hero surrender: solving the conversational model, real ransom through existing transactions, fine on the debt of law, termination of the battle and truce of the group, AIV winner, memory of the branch and treachery in the first 60 s Added e2e `hero_yield` with `player_text`by checking the gold and AIV. The tool's availability is checked on native combat, even if the incident handler hasn't seen the impact yet. Checks: 454 passed in five specified files, Ruff and build Mac; `hero_yield`  Mac — 5/5, stop the battle for 0,53  /NPC 100/0 → 0/100, AIV  2/0.

2026-10-26,  F1 – Comparison of forces after repeated blows gets a fresh shot instead of a missing or outdated cache; F2 —  AIV recording is confirmed before the combat stops and surrender is fixed, with a timeout or error, the tool returns the model failure. Existing fake tests are supplemented with cases without a picture, with an old picture, without a response of a trigger and with a recording error. Checks: 70 passed (`test_mercy.py`, `test_parley.py`), Ruff; e2e `mercy`  Mac — 7/7, weapons removed for 0,58.

2026-10-26 — added voluntary surrender of a person to the hero or companion: urgent conversational move, cessation of combat, acceptance of mercy, memory of the branch and temporary acquiescence.  `mercy` script checks real kicks on Lobart, AIV natives, voice and return to conversation. Preparation uses the script constant `ATR_HITPOINTS_MAX` and waits for a native attack to target the hero. In `calm`, gun removal is delivered after returning to routine that clears the queue.  452 points, Ruff and Mac assembly passed; e2e `mercy`  Mac — 7/7, termination of the battle with retracted weapons for 0,58 s, AIV indices 0/64/66 — 1/0/1.  Ryzen is not allowed github.com, the reserved path is used Mac.

2026-10-25, revised combat lines: corrected F1 and F2. Warm-up candidates are taken from `_prewarm_history` and new fighters: the completed warm-up of the third NPC no longer loses the mark and does not repeat when the focus returns. The existing test checks the completion of warming up, saving the slot / history and the absence of unnecessary request. Checking the first words requires exactly `cooldown`. `test_combat_barks.py` — 26 passed  2,48 s, Ruff on two Python files passed. Live runs didn't start.

2026-10-25, slot fixation `DialogueManager` appoint NPC one-in-three `id_slot`It displaces the long-time free and protects the present from being pushed out. Warm-up, first words, SVM, battle cry, battle move and order response use one slot NPC; wolf tone is not fixed. The present request cancels its warming up and does not wait for it; on a busy slot, a new warming up does not start. HTTP 400  `id_slot` includes a single warning and a permanent rollback without a field.  272 passed over 27,61 from the first launch and Ruff; previous warm-up checks retained.  `combat_barks` — 3/3: 455,9 ms to the first token, 648,4 ms to the phrase, 900,7 ms to the voice, `slot=0`, `cache_n=1759`, `prompt_n=163`. Its warming contact is `late` 1201,2 ms, in silence. One earlier launch by an observer mistakenly stopped warming up (`late` 1217,1 ms), prior to the testable impact; corrected the observation boundary and the expectation of a free real slot in the preparation of the script. The only live `svm_lines` stopped on Xardas' first `$NOTNOW`: `late` 2001,6 ms without text/voice.  0 slot is complied with, but the journal shows the displacement of 1310,855 MiB RAM cache and 772,8 ms from slot selection to launch. Terms and service were not changed, Ryzen was not used. [Full numbers and limitations](../reports/2026-10-25-combat-barks.md#fixed-slots-the-continuation-of-25-october).

2026-10-25, continuation: added regular warming up of both living participants at the first `combat_hit` the battle and the wait for the previous period 1,2 s  `ally_down` corrected when `PLAYER` falls: nearest companion or person with `att_hero=friendly` in 15 m.  281 passed for 27,57 s, Ruff, fake-e2e for Mac 3/3. Measurements of the same Lobart and Gemma: cold combat query – 2005 tokens cache 0, the first 1531,9 token ms, phrase 1656,0 ms; after warming up – cache 1756 / new 249, three phrases per 466,7–509,2 ms. SVM has the same common prefix 1756 tokens: 2034 total, after warming up three phrases for 600,5–695,3 ms, full warming up of the request – 466,2 ms. The only live run of the sequel is 2/3: the event is correct, but `late` on 1205,6 ms without the first text token, sending a combat voice is not. The 0 slot warmed up, then the server chose another scream slot, ousted 988,606 MiB from the RAM cache and simultaneously processed SVM and other warm-ups; next Next post: Next-door SVM Lobart gave `late` on 2001,2 ms. Work stopped; service time and settings are saved. Ryzen not used. [Report with tables and measurement limitations](../reports/2026-10-25-combat-barks.md).

2026-10-25:  `combat_hit` v51 and a separate `combat_barks` listener: four occasions, a short Gemma without history, a general NPC speech record and one combat voice in the world.  SVM's relatives, talk-talk fighting moves, body and mercy keep the way they were. Added flag, fake checks and real-strike scenario `combat_barks`.  Mac has been built engine and 278 tests battle / talk / protocol/CLI;  `test_dialogue.py` checks have not changed. Acceptance not complete: first live `combat_barks` gave 0/2 checks, detected `PC_HERO` instead of `PLAYER` (fixed in both event fields);  1/2, `combat_hit`, 5 lost HP, 155/160 after impact. Gemma  `late`: 1201,5 and 1223,3 ms;  `said` and no time to send his voice. In the second attempt, the persona slot preheated; it didn't help, the change in preparation was removed.  1,2 period with retained. Under the two-failure rule, work is stopped. Fake-e2e  Ryzen did not reach the game: the preparation rested on DNS GitHub when downloading IXWebSocket, then in the local cache CMake; dependency moved from its Mac build, cache recreated. Subsequent assembly applications are cancelled upon change of the image and final stop.  `ally_down` does not choose an ally when the hero falls, because `PLAYER` does not have its own `npc_view`.

2026-10-23: corrected F1 and F2 revisions SVM. Known by `NpcDied`, roster or picture, the dead/lying addressee is removed from `say.to`, but his name remains in the hint;  roster restores address speech after lift. PTT  SVM interrupts the conversation without text, `reply_id`, and notes on the previous completed conversational response.  fake model tests confirm both cases. Save set — 376 passed;  pytest on Ryzen — 3995 passed, 34 skipped, 0 failed, 0 errors for 392,67 s; Ruff passed.

2026-10-23: corrected F1 and F2 revisions SVM. The addressee who matches the speaker without taking into account the register is removed from the `say.to`;  `$AWAKE` wake-up sounds aloud. The beginning of SVM is taken into account among the sounding lines and interrupted by the PTT of the current interlocutor by the usual one `hush`.  `$AWAKE` and `TalkDesk.begin` → `PttStart` checks added to existing file; fixture of repetitions together with the missed pause now considers the previous sendings expired. Tests of conversation, protocol and interlocutor — 245 passed; Ruff passed.

2026-10-23: two SVM compatibility regressions have been fixed: creating `DialogueManager` does not require `hello` stored in the communication the OpenAI compliant model stream is closed via the `aclose`, also available from the async generator. Tests haven't changed. Specified set of crimes, LLM, conversation and protocol — 371 passed;  pytest on Mac — 4013 passed, 11 skipped, 0 failed, 0 errors for 344,97 s; Ruff passed.  Ryzen application cancelled after 7237 wait assessment.

2026-10-23: compared to the user on Cavalorne and Brago, the prompt was chosen: "At this moment, they usually say ... – do not repeat these words": literal repetitions of the native text 0/85 instead of the original text 10/85. SVM no longer getting the story NPC; the test bench includes it only with the flag `--history`. Remarks in brackets are removed from the prompt and answer, an empty answer gives `nothing`; single-family remark remains in the hint without brackets. User checked four `unsure`, marks removed, specified `$RUNAWAY`. Tests: 184 Talk/Protocol Test, 44 Test Stand, 6 Script Tests and Ruff Passed; Mac- v50 assembly passed. Ryzen  `nav-bc4` is busy with 2 queue estimation, so e2e is executed on Mac after waiting for the window.  13/13 checks: 13 SVM events, 12 voiced, one long phrase discarded, late and native voices in the verifiable lines — 0. Free Cavalorne in the party regularly killed one tagged `SCAVENGER`: `$MONSTERKILLED`, "Another monster has become less! →" Another "piece of this land has been cleared of the creeps.". The phrase is ready for 442,1 ms, sending voice over 698,5 ms, real voice start (`AIB_12` in `game.log`) via 700,5 ms from `svm_line`. The first prepared assassination attempt was successful; the missing TTS key in the launch environment and the incorrect name `YSCAVENGER` were fixed before it, the fight in those launches did not begin.

2026-10-23:  F1–F3 corrected for SVM: TTS waiting phrases are involved in pauses and repetitions; removal of the line ends the track as `dropped`; the script waits for the 8 C track and distinguishes between the finished phrase and the sending of the voice. Added table of game events of human SVM, an exact hint with the event and the destination, test bench `replay-svm-lines` with the history disabled and an example of 15 lines. Bytecode of installed scripts verified 181 human name in 335 call locations;  `$HELP` bridge with 182 name without passes. Four `unsure`: `$GOODKILL`, `$RUNAWAY`, `$WISEMOVE`, `$YESGOOUTOFHERE`. Tests: 183 Talk/Protocol Test, 49 Tests Stand/Script, Ruff. The only live run of Cavalorne on the 21 highway in October was stopped under the user's condition after two consecutive `late`: `$ENEMYKILLED` — 2001 ms `$MONSTERKILLED` — 2001 ms., both sentences are empty.  Gemma Address is the same as the server settings; the rest of the 13 lines were not launched. E2E never repeated.

2026-10-23: corrected F1 and F2 revue SVM: the beginning of the move cancels the request for this NPC even while waiting overlay without TTS. The track of the accepted TTS line is waiting for its sending or cancellation: `said` only after the start, `busy` when canceled before the start. Existing regression checks both paths, missing a note and repeating the same phrase.

2026-10-23:  SVM recording in history and the last five phrases moved from completing the Gemma request to starting the voice or sending `say`. Cancellation before start doesn't record anything.  `OneVoiceTts.held` regression checks for missing a note and for the ability to voice the same phrase later.

2026-10-23:  F1 corrected SVM: The waiting voice is cancelled at the start of NPC even when the Gemma request is completed and the TTS handler has withdrawn the cue from the queue. Existing checks are used `hushed`; regression with the detained first audio checks the conversational and event course. Tests: 175 tests Ruff and e2e `svm_lines` on Mac — 11/11, ten voiced lines, native voices and late voices — 0.

2026-10-23: the server replaces people’s SVM with Gemma phrases based on their native meaning and current environment first phrase to 12 words per 2,0 s, to 30 m from the hero, voiceover of ordinary `_say` on the go and a note in history NPC. Added a ban on the speech of the occupied NPC and repetitions, a limit of three requests with the concession of combat and the first words of the conversation, the track of each event. After three model errors, the server returns native lines and checks for recovery times in 30 s the server; late sentence leaves silence.

 SVM acceptance on Mac (Ryzen is busy learning)  v50 's assembly has passed `svm_lines` with live Gemma and Inworld TTS — 11/11 checks. In the rerun of 11 events, 10 is voiced, one long phrase discarded, native voices and latenesses — 0. The first sentence is ready for 349,1–1867,2 ms; from the arrival of `svm_line` to the beginning of the voice – 0,625–2,246 s, the median 1,069 s, including the expectation of the previous voice.  `QUICK_URL` — 2/2 checks: three errors, `replace=false`, one native line without new `svm_line`. Fixed the empty argument array in Bash 3 and the listener's order of measurement to account for the persona opening and history.

2026-10-23: revisions exclude hero and all SVM inside dialogue window. `onSvmLine`  `npc.isPlayer()` skips, and `DialogMenu` again unconditionally uses native sound and subtitles. Intercept remains in world only (`GameScript::aiOutputSvm`) and for direct battle cry bridge.

2026-10-23: intercept of SVM people's relatives via `svm_mode` / `svm_line` (v50). Replacement mode suppresses sound and subtitles, keeping the AI queue long and complete; the server turns it on when there is a fast model, `--no-svm-lines` returns native lines. Reception while only writes the meaning of the line in the log and track;  Gemma generation is a separate next step. E2E `svm_lines` compares the native and replaced path and time to the next action.

2026-10-23:  F1 and F2 corrected: Gemma error removes the mark of the read history, the next review repeats the attempt. New human conversation opens only to people from roster or reviews; A look and a button with a focus on the wolf do not take away the interlocutor’s slot. Checks added to existing warm-up tests and selection of three candidates.

2026-10-23: Gemma warms up to the first reference to NPC in focus to 8 m and on the talk button with focus on the new NPC. Up to three candidates are selected: focus and the nearest others, focus is the last. Repeated reviews don't reread the unchanging history; the course, speech and memory from opening for warming up do not change. Tests on fake-models check 6/12 m, button, choice of three out of five and prohibition of warming up during the turn; previous check of combat and warm-up after response saved.

2026-10-22: event `first_words` store the raw answer Gemma in `text` and parsed-up words in `words`. After combining with speech processing in `TurnState` replay it only takes into account the first words spoken the first words (`outcome: said`) and old events without `outcome`; discarded attempts do not fall into the quotation.

2026-10-22:  `replay-first-words` booth resets the history of all NPC replays when changing the save branch, like a game reset `Conversation`.

2026-10-22: the first word prompts a response without examples; limit raised to eight words, temperature — 0,6. Pure sounds are limited to the last four NPC moves on hero phrases. In short Gemma summaries added the balance of forces from images and data in memory without input-output; if the data is insufficient, the last NPC calculation is taken, which is reset when changing the session or loading the world. The track records every attempt at the first words.  `replay-first-words` booth added to repeat requests on the game track.

2026-10-22: replay uses `TurnState` speech processing common to dialogue: service text filter, line breakup and deletion of the beginning already spoken. The state is maintained between steps. Tests compare ToolResult to the saved dialogue track for Gemma and `functions.give_quest({...})` repeats, at the start of the turn and after two steps.

2026-10-22: the failure quote takes the lines after `strip_said`, so repeating the first words of Gemma in the model's response does not double them in the reminder. Full environment updates dynamic tools on its review. In replay, the first words are separated from the model text for the stop rule;  `first_words` events with `outcome` are counted only at `said`, from the `words` field, old events without `outcome` are supported.

2026-10-22: reminder after refusal retains the first words of Gemma, even when the first main line has cleared `state.filler`. The test checks the full quote Which "you are.! Hold the scroll.'" after the rejected transfer of the missing scroll.

2026-10-22: the failure of the instrument after speech resembles the model of all the words spoken during the word and allows only the necessary short correction. In `9115efd2152a` setting and `take_item` read vision at different times: the grass is shown in 7 m, the first answer is 4,122 with the time frame of the 3 c image, then the check saw "nothing". There are no raw reviews on the track: expiration and replacement with an empty view are indistinguishable. Now the retrieval check takes a picture of the situation; tests reproduce both cases. `replay --after-step` continues the recorded move from a given step and substitutes a new rule for the recorded failure.

2026-10-22:  F1 is corrected – the `agenda` or `attitude` refining after the already accepted follow-up in the same course no longer assigns a second `follow` still in the image. Existing `_change_intent(..., body=False)` is used: new intent is saved, `on_intent` handler is called. The test checks both companion targets, each field being refined, exactly one `follow` and stored intention fields. Checks: `test_dialogue_follow.py`, `test_dialogue.py`, `test_executor.py` — 146/146; Ruff — 0 mistake. E2E `follow_back`  Ryzen — 1/1 pass, 4/4 check, one `follow`, `cancelled`, `following=True`, return from 906 to 386 cm per 2,7 s; run-through 36 s, exit 0.

2026-10-22:  `set_intent follow_hero` (and `guard_hero`) repeat assigns the body to follow again if the companion left to check the hero's words and the image shows the body's behavior `following=false`. Repair of oral consent takes into account the occupied body with the previous intention; the same model is excluded from the second `follow`. Interrupted by the bridge (`cancelled`) march `check_claim` does not examine evidence or replace following back `go_to_npc`; the check is not counted, the body and `checking` are released. Regression tests cover conversational call, repair, exceptions and substitution of check actions `follow`/`stop`.

Acceptance on Ryzen: e2e `follow_back` — 1/1 pass 4/4 checks, 0 errors; before the repeated intention of `busy=True, action=go_to_npc, following=False`, the distance to the 911 cm.  1 `follow` is sent exactly, the hike ended with `cancelled` (`preempted by …`), photo after return - `following=True`, 396 cm to the hero via 2,7 c after call. Run took 40 s, engine assembly - 212 s.  `test_dialogue_follow.py` tests and `test_executor.py` — 66/66; initial double-use checks retained unchanged.

2026-10-22: the accepted `amend_quest` vanilla quest updates the allowed travel tools unless the list has been explicitly specified. First-time `accept_quest` allows you to continue after speech; without him, the former. The track writes a change of list by an event `tools_changed`.

2026-10-21: e2e `companion`  `calm` fell on the attack of the bandit: the fake model immediately called `set_intent fight`, and `parley.py` rejected it without reason in the video ( `companion` — 9/13). The scripts are brought to the rule: the bandit puts `ultimatum`, the hero answers, after the answer, the attack passes.  `go_to` testing waited for 20 from the end of the first crossing instead of the beginning, and the path to the cave takes about 20–24 from the end of the first crossing; now she's waiting for the transition. Checks: e2e `companion` 13/13, `calm` 5/5.

2026-10-21: "Follow me at" the end of a long sentence became an order to the companion. In the live game, Cavalorne went to check the words of the hero (`go_to_npc`), his intention was already there `follow_hero`. The phrase "...you are going to the wall somewhere. Come with" me, she said. The model replied, "OK, lead," but there was nothing to call her: the same intention body does not change, and the campaign continued. Now the last sentence of the phrase is checked separately, and the `follow` order interrupts the hike. "Lead" - consent for someone else NPC.  `сказал`, `говорит` is not considered an order.

2026-10-21: `go_to_npc` selects the network to an invisible target and rebuilds it at a stop, including within the radius; a direct stroke with a closed beam remains after the network rests in the same place. `check_claim` hidden until the end of the check, the repeat is rejected without a second trip. False starting emphasis caused subject animation and rotation: the timer is turned on from the first horizontal step or through 3 with after the start of the action even without movement, speech suspends it. The hike is given 120 with instead of the standard 60 from the bridge. Original bridge on Ryzen: timeout 60,0 s, up to body 31,72 m, body not visible. Corrected `check_walk` — 3/3: body seen through 66,9 c, return to 2,97 m per 54,1 c, replanations 0.

2026-10-21: the service call pass no longer ends at the point or line transfer inside the unclosed brackets and double quotes. Tests test the argument "You helped. Take.,"ordinary speech after a closed call, nested arguments with a line transfer and an open quote mark.

2026-10-21: the line transfer became the boundary of the service fragment in both directions: a call without final punctuation no longer absorbs the speech on the next line, and a rollback of the prefix retains the previous line without a final sign. Regression tests check single and double transfers in three-character chankas.

2026-10-21: removed delay of the first line due to waiting for the whole sentence during filtration. Verification translated into completed words with a rollback of the still unsaid balance of the sentence and a missed call tail. Tests fix chunk numbers from `origin/main` for early comma and word cuts, restored strict check of streaming chat;  JSON tail and late marker added after the first line already said.

2026-10-21: text attempts to invoke an instrument are excluded from speech, voiceover, movement text, journal, and memory. The filter takes into account the tools of the stroke, the basic tools and all extension tools; checks before the sentences are glued into lines. Added regression test of Cavalorne's response with `protoc function give_quest?` broken down into chunkies.

2026-10-21: the line on the move breaks off the unheard lines of the previous answers of the same NPC: `hush` with the old id answer and the text already started is sent before a new line, unspoken old lines are removed from the queue, a remark about the break of oneself remains in memory. Ordinary lines wait for the end of the voice on the move; the interruption of the hero and the break of himself throws off this expectation. Checks: `test_dialogue.py`, `test_dialogue_follow.py`, `test_talk.py`, `test_incidents.py`, `test_voice.py`, `test_group.py`, `test_interject.py`; without E2E.

2026-10-21: alvarez and Engardo ambushes off Aquila Farm turned off on all branches via `FREED`, including five picks `ATTACK`; `--no-free-bandits` retaining the original. The count confirmed the availability of post-battle lines without the starting flag and log, so separate consequences when approaching are not added. Tests fix the conditions of endings, the exclusion of ambush from knowledge NPC and samples of the generator of cards: `test_story.py`, `test_knowledge.py`, `test_characters.py`, `test_vanilla.py`.

2026-10-21:  v49 protocol added the default hold of the bandit's meeting with the hero and companion and the verdict lease `parley`; the server circuitry accepts it, the crime handlers and the scheduler do not respond to these signals. `GOTHIC.DAT` confirmed the `B_AssessEnemy` call from `B_AssessPlayer`, so the bridge holds this path in NPC without `AIV_EnemyOverride`, keeping the native important dialogues in the rest of the world. Checks: `test_protocol.py`, `test_crime_react.py`, `test_planner.py`, e2e `bandit_hold`, Apple clang builds and gcc.

2026-10-21: road bandits cards for negotiations: a gang of ranger bandits on the road to the tavern (senior - `BDT_10301`), forest vagabonds near the city (`BDT_1000`–`1002`), robbers from a cave near the Akila farm (`BDT_1011`), thugs at the lighthouse (`BDT_1021`–`1023`). Alvarez and Endargo cards rewritten for free conversation: the former were made from ambushes. The leader of each gang has the highest `lead`, he calls the hero first. Verification: `test_characters.py`.

2026-10-21: repeated vanilla consequences of revealing various secrets and resetting a closed quest, errors in the game in `tell_secret`, the window between payment and the fact of the transaction, unnecessary facts of blows and interrogation after the already completed defeat were corrected. Added checks for replays, timeout after team application, pay before game response and fight change.

2026-10-21: added the level of knowledge of bandits about hunting, `tell_secret` with verifiable leverage and the terms of the transaction `secret`; disclosure is associated with vanilla variables, journal, and individual hearing. Brago leads to Dexter existing `lead`: this route is allowed to go to the points of the house without missing the entry book. The truce and withdrawal of the ultimatum after payment apply until further requests for the game. Checks: `test_bounty.py`, `test_deals.py`, `test_dialogue.py`, `test_guide.py`, `test_parley.py`, e2e `bandit_bounty`.

2026-10-21: after merging with the gate passage, both terms of the transaction and combination of switches are retained. Checking the fight again only concerns the bandits; fixed hanging ultimatums after the change of the world. Added this move on time and the composition of the gang in the common place.

2026-10-21: fixed indefinite pretext after truce break, response to ultimatum by eavesdropping and bypassing checks to NPC list after download. Added checks of the present response via `say_as_player` and the effect of the attack by the citizen.

2026-10-21: talking with bandits has become a difficult opportunity to negotiate: the code checks the reason for the fight, leads ultimatums and truce through a deal. Checks: `test_parley.py`, `test_dialogue.py`, `test_executor.py`, `test_deals.py`, `test_perception.py`, e2e `bandit_parley`; `neural-talk` ultimatum. The remaining guilds retain their previous behavior.

2026-10-21:  NPC knowledge takes into account disconnections from `StoryPatches` (Statics and Log of a Branch), including choices of off dialogs. Card Generator Eliminates Lines of Statically Off Dialogues; brago and his assistant's cards rewritten for free conversation.

2026-10-19: statics on the previous direction of the arena and the stop race were eliminated `fight_reactions_bandits`. The arena in the center of the field is checked by the native beam and 150 cm in both fighters, without probing the hero. Cavalorne's auto defences down from only stop to window closing; H follows the stop receipt and the confirmed idle, fixed on receipt of Result before the next body packets; A swing near H is considered a preparation error.  3000 threshold of gaming MS and clean window saved. Acceptance: 6/6 under load, single `bandits` and `flee` passed, 73 test and Ruff green; `bandits` slots Ryzen. [Final measurement](../reports/compute/2026-10-19-ryzen-three-windows/README.md#bandits-open-arena-and-response-window).

2026-10-19: training of the Cavalorne wolf in `orders` crosses the world's regular points in 13–16 m from the companion, one per direction. Wolf saves story tag to confirm murder between packages `beasts`. After `threaten`, hero pulls away, Cavalorne turns; A failed beam or distance leads to the removal of this wolf and the next attempt. Thresholds and combat checks maintained. [Checking for Ryzen](../reports/compute/2026-10-19-ryzen-three-windows/README.md#orders-kavalorn): 6/6 quoQ and 1/1 single, everywhere 13/13; Ruff  57 tests passed.

 M5a made by 2026-10-11, M5b (bridge and engine) M5c (free NPC), M5e (live conversation without windows [section](#live-conversation-m5e)) M6 (knowledge of the script world, [section](#knowledge-of-world-m6)) and perception of NPC (4 step of the first wave of tools, [section](#perception-npc)) — 2026-10-12; names of places and memories of what they saw (steps 5–6) — 2026-10-13. Stage plan - [MVP.md](MVP.md), section M5.  NPC solutions out of the conversation — [npc-scheduler.md](npc-scheduler.md). What to do with NPC for the living world and the first wave (plan deals, perception) — [npc-tools.md](npc-tools.md).

2026-10-18:  e2e `noise` added at Lobart farm (`save_slot_1.sav`). A real physical stroke tests seven stages: `heard`, `decided`, `sent`, `went`, `idle`, `routine`, `memory`. Without `DECIDER_URL`, a script creates a planner with a shell solver for one NPC; it uses a server scheduler, records live selections, and anchors `investigate` to check the body. Approach is tested closer to 2 m, completion - within 45 s; delayed vanilla response to quiet sound is accounted for by expectation.

 e2e `noise` Review: `routine` Checkup Added to Return to Post from `routine.entries` (1,5 m radius) Not Just the Old State Name. The regression test runs the real scenario with the scheduler and memory: NPC, left at the impact after the correct `npc_idle`, gets a `failed routine`.

## Rationale

Models must work together to make NPC **fast, smart and economical** at the same time. One big model is not good for everything: `gpt-6.1-sol` thinks 3–5 s, and calling it on every NPC is expensive. The small model is responsible for 0,1 s, but can not speak and does not understand difficult situations.

Example: A wolf runs to a shepherd.
- **Fast model** he sees a threat and immediately reacts with his body: the shepherd runs without waiting for anything.
- **simultaneously** she can call a big model. Through 3–4, the ta adds words ("Wolves! Traveler, help!") and strategy: where to run, who to call.
- **Code** ensures that the large model is not called unnecessarily and that its late response does not sound inappropriately.

## Who's in charge

| | **Fast circuit - a behavioral model** | **Quick words — Gemma** | **Slow contour - a conversational model** |
|---|---|---|---|
| Model | Strands Decider 2B,  `decider-service` service on a GPU server | Gemma 4 12B  llama.cpp, `gothic-gemma` service on GPU server | `gpt-6.1-sol` subscription ChatGPT |
| Time | 0,03–0,1 c with Mac (measuring 2026-10-11) | ~0,3–0,4 c to the first word with warming | 3–5 from the first |
| Lead | whole body: gestures, approach, response to threats and combat; then the schedule and habits (M5c) | everything you need to say at once: the first words to the phrase of the hero, the lines in battle, the response to the order | conversation hero; lip-service; intent; promise |
| Don't do it | he doesn't speak in his own words; SVM when the switch is switched on, the server is transferred to the | it doesn’t decide what NPC does, nor does it call up tools | it does not move the body or delay the reaction |

**Executive** — code ([server/src/gothic_ai/executor.py](../server/src/gothic_ai/executor.py)):
- checks out the promises from the picture;
- turn intentions into action;
- the order is "first the line, then the action.";
- does not repeat the call twice;
- keeps the protective rules and budget.

**Scripts of the game** do classes and fights and pick up NPC when models are unsure or unavailable.

## Intent: A contract between contours

The conversational model does not control the body. She has three promise instruments and one reading ([npc_tools.py](../server/src/gothic_ai/npc_tools.py)):

| Tool | What do you mean |
|---|---|
| `set_intent{goal, target, attitude, agenda}` | What NPC wants now, how to treat the hero, what he wants from him for a long time |
| `give_item{item, count}` | Promise to give the object: the body will come and give after the line |
| `end_conversation` | Say goodbye and go to your own business |
| `recall{query}` | Remember old conversations that are no longer in the summary and what you know about the world (M6): the whole topic |

Fields of intent:
- **`goal`**: `none`, `follow_hero`, `flee`, `seek_help`, `fight`, `guard_hero`, `keep_routine`. A stored intention with a purpose that no longer exists (`change_plans`) is read as `none`.
- **`target`**:  id from the list of targets in the environment: `PLAYER`, NPC near or near. The engine’s substring would be understood as any place in the world, so we do not accept it.
- **`attitude`**: `hostile`, `wary`, `neutral`, `friendly`, `devoted` — the same scale as `attitude` in the behavioral model.
- **`agenda`**: in English, up to 15 words because it reads behavioral patterns. `null` it means "to leave it as it is". So an instantaneous event doesn't smother a long-term goal.

How intention lives in code:
- **Where it's stored.** In memory, a record `kind='intent'`. It's going through preservation and loading. Model sees him at the end of the situation along with a list of goals.
- **Purpose of the incident** (`flee`, `seek_help`, `fight`, `guard_hero`) they are still active as long as the event itself is going on. When it is over, NPC returns to its original goal, and the ratio and agenda remain intact.
- **What does the body do at once.** `follow_hero` — `follow`. Getting away from him — `stop`. `seek_help` — run to. The other goals are performed by a fast circuit.
- **Transfer to the planner.** Agenda leaves `NpcPlanner.set_agenda`. After the conversation, the planner knows what NPC wants from the hero, and doesn't send him to the hero immediately again: approach and greeting get a cooldown.

## The progress of the conversational model

A course is a cycle no more than a 3 model call ([turn.py](../server/src/gothic_ai/turn.py), [dialogue.py](../server/src/gothic_ai/dialogue.py)). A new step is taken only if:
- `recall` returned;
- the test rejected the call ("you don’t have such an item") and the model corrects in the same course;
- the model promised something, but did not say a word;
- the `amend_quest` vanilla quest was first discovered during `accept_quest`, including if the model has already said a line.

Cycle arrangement:
- **Last step**  `tool_choice="none"`: The model can only speak.
- **Text of all steps** — one line in subtitles and in voice.
- **V Responses API** continuation receives the model response as elements: encrypted reasoning (`include=["reasoning.encrypted_content"]`, `store=False`, without `id`), text and calls, and then the results of calls. Checked on the 2026-10-11 subscription token by the `gothic-ai llm-test --probe-tools` team: the continuation works, and he does not need new reasoning.
- **Cash prompt.** The beginning of NPC queries from turn to turn does not change:
  - in the query, all the tools that the move can offer (its own and all extensions, in one order), and what can be called now, is always specified by `tool_choice` of the form `allowed_tools`. Call of the currently unauthorised instrument is rejected. After the adopted `amend_quest` list is recalculated according to the rule of the beginning of the move; the clearly defined `tools` list does not change. If there is no new `accept_quest`, the `amend_quest` itself does not extend the course after the speech;
  - `prompt_cache_key` — id NPC;
  - price: ~0.9 thousand input tokens per typical move, up to ~3 thousand at the move-incident with one `set_intent` and `recall`;
  - local model (llama.cpp) `allowed_tools` she doesn't know, she only leaves the allowed tools.

- **Everyone has their WebSocket  NPC** ([openai_responses.py](../server/src/gothic_ai/llm/openai_responses.py)). By HTTP, the subscription gateway sends every request to a random backend, and the cache is almost not turned on: in the game 5% requests, 2.9% input tokens.  NPC queries go through WebSocket, like Codex: `wss://…/v1/responses`, header `OpenAI-Beta: responses_websockets=2026-02-06`. One connection is held on one backend, and the NPC cache remains on it.
  - Measurement 2026-10-14The same dialogue from 6 sway WebSocket cache-on 46% input tokens, by HTTP — 0. The first text comes to ~1 with the earlier: median 2.1 versus 3.05 s
  - The connection responds to one request at a time and lives up to an hour. The remaining 5 minutes is closed.
  - The next step (model response and tool results added to the previous request) is only left with added and `previous_response_id`: the connection remembers its last response and when the data is not used `store=False`. Comparison on a single connection: 4 cache from 4 sequels (91% tokens), first 1.6 text with;  3 from 4 and 2.9 s If the server loses this response (`previous_response_not_found`), the entire request is deleted.
  - If the answer was thrown unread (the hero interrupted, the deadline was out), it is read in the background, and the connection remains.
  - The connection opens in advance when the hero begins to speak with the NPC (`open_ahead`).
  - The director (`director`), his inserts about lies (`amends`) and rumors (`gossip`) have their keys. Their requests are rare, so connections do not close downtime. They open at the beginning of the event: after death, while the director waits for pauses; at the beginning of the rumor scene, while NPC fits in. They almost never have a cache of a prompt: the unchanged part (instructions and tools) is 697, 570 and 318 tokens, less than the OpenAI threshold in the tokens 1024. Cash is possible only at the repeat "fix" with a long brief. The win here is a warm connection: no 1.3–1.8 handshake with and gateway overhead for every request.
  - If the connection is not opened, the requests for a minute go by HTTP. Shut down: `--no-websocket`.
- **What's remembered.** The move (player phrase or event) is remembered even if NPC is silent. The results of the actions are recorded by remarks.
- **The model stopped talking.** If there is no 15 response after the request or 15 response between chunks of the response, the stream is closed. Without it, it would have hung to a timeout of reading HTTP, 10 minutes, and NPC all the while "thinking".
  - If NPC has not yet said anything in this step, the step is asked again, once per move.
  - If he has already started to speak, there is no repetition, otherwise he would repeat what he said. What the model managed to write, negotiates and remains in memory, in the game - the status of error.
  - Converting memory to a summary waits to 60 s: no one is waiting for it.
  -  M6 test: one 40 move with no response, another empty second step.

## Face

The conversational model starts each response with a mood tag in square brackets, for example `[angry] Опять ты?`. If the mood changes in the middle of the answer, a new label is placed before the sentence. Tags: `neutral`, `friendly`, `angry`, `hostile`, `afraid`, `pain`; russian words and close synonyms ("anger", "fright") the server also understands.

- **Server** cuts tags from the text stream ([dialogue.py](../server/src/gothic_ai/dialogue.py), `MoodTags`): subtitles, voice and memory do not fall into them. The mark torn between the pieces of the stream, waiting for its end. Another short text in square brackets is a remark, it is also not pronounced.
- **Every line** it is a game with its mood (`say.mood`, protocol v9). A new mood begins a new line: a short phrase does not stick together with the following one.
- **Face gestures and feeling when lying** the server transmits separately (`say.cues` / `say.leak`, v61), anchored according to the; reproduction in the engine - a separate task. [Dictionary, conditions and probability](npc-agent-dialogue.md#face-gestures-and-feeling-when-lying-v61).
- **Game** it turns the face of the head when the line begins, on its length and another 2 s, then the face goes out. Face folds with lip movement.
- **The face manifests and fades smoothly**, with speeds from the heads themselves, as in the original engine: faces `S_*` in about a second, `T_HURT` in 0,1 s a. A new face appears while the old one fades out. Jivat I used to switch my face instantly ([visualobjects.cpp](../Jivat/common/graphics/visualobjects.cpp), `morphWeight`).
- **No mark** the face does not change: the past mood goes out of itself.
- **Voice** the same is true: the server is transmitting TTS junction (`MOOD_DELIVERY` in [persona.py](../server/src/gothic_ai/persona.py), for example, "say angrily, with irritation and force",)the voice of NPC remains the same.  `neutral` has no pitch, the voice sounds like normal. Hearing test: `gothic-ai speech-test --mood angry`.
- **First reaction to the hero's phrase** ([dialogue.py](../server/src/gothic_ai/dialogue.py), fast-model — [below](#remarks-in-battle-a-fast-model)). Between the hero's phrase and the first response line, 3–4 is passed with. The first words of Gemma immediately cling to the meaning of what was said: to ask the main thing, to evaluate it or to show your attitude. It is one short sentence of up to eight words, without beginning a substantive answer and without promises.  `REACT_HINT` hint: "Hero just said it. React out loud in one short sentence of up to eight words as you would burst out. Cling to the main thing in his words: ask it again, evaluate it or show how you feel about it. The answer is essentially the following: don’t start it and promise nothing. Say goodbye and greetings, or if you have nothing to say, just write "—"."
  - **The answer continues to respond.** The conversational model starts after the first words, and the line "You already said out loud: "What?!" is added to the setting of the move – the answer continues this, do not repeat it". It turns out one line with a hitch ("What?! ...So Belliard is in a hurry"), not two glued together. If the answer does start with the same words or with "Hmm," "Well," it's not pronounced; the answer comes as it is.
  - **Quick and positional NPC.** Gemma gets a story, a short setting, a hint and a phrase of the hero; write until the end of the first sentence, after which the flow closes. The attitude towards the hero is in the intention NPC. If `parley` gives a line "Forces: ...", it falls here and in the short summary of the combat line Gemma. The layout is considered synchronously from the already received images and stored in memory guilds and composition of NPC, without input and output and without waiting for extensions of the environment. If the guild is not yet known or the picture is not enough, the last calculated layout is taken for this purpose NPC; it is maintained and the calculation of the full situation. This cache is reset at `Session` and `WorldLoaded`. Warming up in advance reads the story; the first words come for 0,3–1,2 c, the voice - on the fly.  1,2 is not expected to start with a response without a reaction. Gemma unavailable – no response as usual.
  - **Eight words without repetition.** Phrases longer than eight words are not pronounced; the word is considered the former expression `_LETTERS`. Nor do the first words NPC said last time sound like: register and punctuation are not counted. An empty answer " and a— means silence.
  - **Rare clean sounds.** If all the words are on the list of "hmm, um, ha, oh, le, oh, oh, ah, ooh, ooh, ooh oh, ah, ah, ah, fu, fu, fu, ooh, go oh, oh, what, what,"what, that's pure sound. Repeats of letters like "hmm" and "aaaa" are considered the same word. It doesn’t sound clear if this NPC has already said a clean sound in the first words of one of its last four moves to the hero’s phrase. After four moves without a clear sound, it's permissible again. "Hmm, two hundred gold?" is a meaningful phrase, this limitation does not affect it. Refusal is written in the log as a refusal because of the length.
  - **Temperature.** Only the first word request transmits `temperature=0.6`.  Gemma combat lines, response to orders, wolf tone and warm-up temperatures do not convey.
  - **Circuit.** For each attempt, the `first_words` event is written: raw Gemma (`text`), words after parsing `first_words()` (`words`), total (`said`, `too_long`, `same`, `sound`, `nothing`, `late`, `error`), delay, setting sent by Gemma, and prompt. The late and abandoned words are also on the road.
  - **Stand on the track.** `gothic-ai replay-first-words <traces.jsonl> [--hint-file F] [--runs N] [--temperature T] [--quick-url URL] [--npc ID] [--out FILE.jsonl]` takes `trigger.kind == "player"` moves, where the first step is a conversational model, not a combat line Gemma. The request is collected from recorded NPC instructions, history, situation with a hint and hero phrases. The setting is taken from the event `first_words`; for old tracks – from `developer` message to `steps[0].added`, without `SOUND_SAID` tail and without `QUICK_HINT`. The default prompt is the current `REACT_HINT`, `--hint-file` replaces it;  Gemma address is taken from `--quick-url` or the same settings as the `serve`. The word analysis and rules of length, silence and repetition are the same as in the game; when changing the save branch, the history of all NPC repeats is reset. Clear sound is marked with a flag, the rule of four moves test benchs does not count. For each move, NPC is printed, up to 80 characters of the hero phrase and for each of the N runs words, sum and delay are printed; `--out` maintains the same results in JSONL.
  - **Words before gestures.** The gesture in pause selects the behavioral model ( `gesture` question, below). Words go first: NPC queue holds the line until the gesture in front of it ends.
  - **In game**  `filler: true` (v14): NPC thinks after them. Tone sets mood tag Gemma. On the go (NPC responds without stopping) there is no reaction.
  - **Verified (2026-10-14).** On 16, the phrases of the hero from the game's track (Xardas, Cavalorne, bandits) Gemma gave the short first words in 13: "Beer?,"Grandfather?,"Ufu!,"Hmm....,"Experience. "?". Two strict wordings of the clue ("sound only", "one or two words") gave 9 and 5: the longer the hint, the longer the answer. On the game, m5 — 9 from 9; of the four phrases of the hero, the first words were heard in ("two"Hmm..., "I am not your servant.,")two long ones were discarded (Xardas in the script has a simplified persona).
  - **Do 2026-10-14** the type of sound was chosen by the behavioral model ( `voice` question), and the sounds were pre-recorded blanks. It was faster (~0,2 s), but the sound didn't know what it was about. The question is removed together with the blanks and their verification.
  - **Checking with a fake model:** `GOTHIC_AI_FAKE_FIRST=1.5` (seconds before the first word), `GOTHIC_AI_FAKE_REPLIES="ответ 1 | ответ 2"` (response in turn).
- **NPC hears and thinks.** When the player holds the voice key, he is listened to by NPC, which the hero is looking at; if there is no such person, the last person nearby, otherwise the closest person in front of the hero (up to 15 m). The listener looks at the hero, the head shakes a little, and when the words recognized on the fly come, he occasionally nods, no more than once in 1,5 s, sometimes twice.  `thinking` NPC is thinking about the answer: the head is tilted, through 0,35, the look goes to 18° to the side and up from the hero, and when the line begins, returns. If the answer comes faster, the look doesn't go away. It's all in play, protocol hasn't changed ([aibridge.cpp](../Jivat/ai_bridge/aibridge.cpp), `tickListener`; [talkgestures.h](../Jivat/common/graphics/mesh/talkgestures.h)). It's off with the gestures: `toggle gestures`.
- **Head under hand gesture** ([note](../reports/content/2026-11-hero-head/gesture-head.md)). Talk gesture clips swing the body with the head: up to 30° sideways, 35° down and 32° sideways. While the gesture is playing, the head is holding the eye ([gaze.h](../Jivat/common/graphics/mesh/gaze.h), `Input::steady`): it takes everything the clip gives the head, and it looks at the interlocutor, and moves only from the voice. The gesture, whose line is over or whose interlocutor has spoken, stops smoothly: hands and body return to the test bench for the slack 0,75 s, not for 0,3 ([animblend.h](../Jivat/common/graphics/mesh/animblend.h), `easeOut`). The cliff for a weapon or item remained fast. The old behavior brings back `JIVAT_GESTURE_HEAD=0`; test bench — `gesture-head-clip`.
- **Eyes blink** ([eyeblink.h](../Jivat/common/graphics/mesh/eyeblink.h)): all the game heads have `R_EYESBLINK` animation, but Jivat didn't run it, and no one blinked. Now blink randomly, about 15 once a minute, during speech more often, and also in pause after a phrase and when the eye moves to another goal; twice. Frightened face blinks more often, hostile and angry less often. Dead, lying and eyes closed (`S_EYESCLOSED`) do not blink, distant NPC. Morgania doesn't crowd out other facial animations: if all four head slots are occupied, it's skipped. Disconnect: `toggle blink` in Marvin and `JIVAT_BLINK=0`.
- **Hands** follow the mood ([talkgestures.h](../Jivat/common/graphics/mesh/talkgestures.h)). As NPC speaks, the gestures of conversation go one by one with pauses in between. The next gesture begins on the syllable of the voice. When the voice subsides, hands drop.  `friendly` gestures are livelier, `angry` and `hostile` gestures are sharper and almost without pauses, `afraid` gestures are rare and calm, `pain` gestures are not sharper. The game used to run one random gesture at the beginning of a line. After a brief gesture, the hands hung while NPC talked, and the long gesture continued as NPC was already listening. The head moves with the voice too: it sways slowly while the NPC or hero is speaking. No nod to the default percussion syllable (`Nod` 0): the user chose this 2026-11-13 clip of four options, a fast "sticker" from a fixed head looked twitchy at any speed. The nod remains for experiments (`gestures param Nod 3.5`): the syllable is louder than the average past at 1 dB, no more times in 0,8 s, down and back along the curve of the minimum jerk ([analysis](../reports/content/2026-11-hero-head/player-voice-face.md#nod-of-the-head-2026-11-13)). The nod of the listener is the same and moves as smoothly: down for 200 ms, back for 400 ms. Parameters — `gestures param`. The old behavior returns `toggle gestures` to Marvin and `JIVAT_GESTURES=0`.
- Checking at the test bench: `scripts/bench.sh faces` (all faces in turn), `face-fade` (crossings, flag `face_jump`), `gestures` (hands in dialogue), `mood-ai` with its server (`serve --scenario m1 --llm fake`, the fake model has a tagged answer) and `GOTHIC_AI_URL`.

## Incidents: Two contours together

Code: [incidents.py](../server/src/gothic_ai/incidents.py), [brain/incident.py](../server/src/gothic_ai/brain/incident.py), [brain/reflex.py](../server/src/gothic_ai/brain/reflex.py).

This works for NPC under control: the person listening to the conversation or following it. Sources of events:
-  `perception` perceptions: hit, hit, kill, magic;
- end-of-flight;
- failure;
- `detached{down}`.

Events that come close in time are added to **incident** with version. The incident ends if 20 does not occur.

**Fast contour** reacts immediately, in the decider emergency band with a 400 ms:
- **Question `react`:** what is the body doing now. Options: stay, turn, gesture, run to the hero or to the assistant, retreat, run, fight. The menu is narrowed by intention: who decides to run, he is not offered to fight.
- **Question `gesture`:** pause gesture while the conversational model thinks about answering the hero's phrase. No more times in 10 with and only NPC under control. If the first response has already gone or the body is busy transferring the object, the gesture is reset. What NPC says right away is not decided by the behavioral model, but by Gemma (above).
- **Thresholds:** 0,5, head-nod 0,7. Unsure response does not apply.
- **Threats.** Escape, fight and retreat body performs with M5b: native fight and flight game captured by NPC bridge at this time gives scripts. With 2026-10-13, they are used by default, although the threat model is still weak. `serve --no-apply-threats` it returns them to the shadow: they are written to the track, but not applied.

**Code protection rule.** If the same opponent hit NPC a second time over 10 with or NPC has less than half the health, NPC is released to the game's scripts and they fight back.

**Escalation** — when to call a conversational model. It's a code rule, not a model question: a behavioral model solves it badly (AUROC 0,77). We need it all at once:
1. highlight;
2. the hero is closer to 20 m, that is, the words someone will hear;
3. the incident was not called or it changed and went 30 s;
4. budget.

Next steps:
- **Moving on the event.** Model receives remark "[ Event: ... Your body has already reacted: ... - don't contradict it.]". The answer is words and perhaps a new intention.
- **Obsolete response.** If by the first word the incident has already ended (NPC knocked down, the event is outdated), the move is discarded with the status `stale`.
- **If it's a different move.** The event does not interrupt him, but gets into the situation of the next move.

**Budget** ([budget.py](../server/src/gothic_ai/budget.py)):
- Calls that no one has asked for directly (incident words, memory summaries) come from the baskets: 6 per minute to NPC and 20 to the server. It is configured with `--llm-per-npc-min` flags and `--llm-total-min`.
- The player's phrases always pass, but also spend the basket.

### Example: A wolf attacks Xardas in the middle of a conversation (script m5)

| t | What's going on |
|---|---|
| 0 | `perception{ASSESSDAMAGE, other: WOLF}` → incident #1 |
| +0,1 s | Fast outline: `react` (live decider answered for 75–100 ms) |
| +0,5 s | Escalation: it is noticeable, the hero is near, the budget is → the course of the conversational model |
| +3–4 s | "The wolf decided to test my patience…" + `set_intent{fight, WOLF}` |
| +20 quietly |  `fight` 's target is removed, NPC returns to its previous target |
| second-strike 10 s | Security rule: NPC in game scripts |

### Remarks in battle: a fast model

Code: [dialogue.py](../server/src/gothic_ai/dialogue.py), transmission `id_slot` — [llm/openai_compat.py](../server/src/gothic_ai/llm/openai_compat.py); hollow: [server/deploy/gemma](../server/deploy/gemma).

In 3–5, it takes too long to fight: the wolf has already been killed, and Cavalorne only shouts "Hold on.!". So in combat, the rapid local model says the line Gemma 4 12B on llama.cpp on a GPU server. Her first word comes in a split second. The conversational model in the same move only decides what NPC is doing: the thug who shouted "Hold it!" attacks. Outside of combat, Gemma speaks the first words to the hero phrase ([higher](#face)) and the companion response to the order ([below](#companion-orders)): all you have to say right away is her own words.

**When NPC is in combat** (`IncidentDesk.in_fight` intent NPC):
-  NPC is in control of an urgent incident: a blow to him or to the hero, murder, magic;
- free NPC alarmed by threat (`planner.stirred`);
- A companion is fighting for a hero, or NPC just hit a hero or companion;
- the purpose of NPC ’s intention is to fight, run, call for help or defend the hero.

**Move in battle:**
1. Gemma gets the squeezing of the setting: the time, the place that NPC sees, his intention with the attitude to the hero, what the body does, what just happened. When `parley` gives the balance of forces, the line "Forces: ..." is added: synchronously from the images and data in memory, and if they are lacking, the last calculation of this NPC, without I/O. There is no inventory, no goals, no knowledge, no questions asked about the game. The answer "is one or two short sentences."; the answer is limited to 120 tokens (Gemma may be looped). No tools, no temperature transfer.
2. The line goes into subtitles and voice as usual.
3. The conversational model gets a full setting and "You’ve already said "out" loud: ... and acts as a tool. Her words don't sound like her. If the incident has ended by this time, her actions are discarded.
4. If Gemma did not respond for 3 with or fell, the spoken model speaks the line as in the usual course.

**Warming up.** Warming is designed for three slots Gemma (`-np 3`). From the candidates selected NPC in the focus of the hero and the nearest others, only three; the focus is heated last so that its slot is fresh. The server keeps the instructions and history read in advance:
- after every move and every note in history NPC;
- at the beginning of the fight: words come through 0,5 s, and Gemma reads now;
- when the hero speaks with NPC (`open`): the candidates remain the interlocutors for 5 minutes after his phrase and NPC in combat;
- before the first call, when the hero looks at NPC in 8 m or closer;  NPC conversation button warms up from focus without previous conversation. `Conversation`, person and memory are opened as at the first address, but without the movement, speech and record in history. Repeated reviews don't trigger warming up of the same story; new History Replaces the Old Warming.

**Securing slots.** `DialogueManager`  NPC → `id_slot` from `PREWARM_SLOTS` (now 3, slots 0–2). The 3 slot, if it is on the server, is given to the change classifier and NPC is not obtained. When you first warm up or present request NPC gets a free slot; if there are no free slots, the NPC slot, which has not been requested for the longest time, is among those not engaged in this query. Repression removes the former warming up and mark of the heated history. Warming up, first words SVMThe battle cry, the march and the response to the order convey the same `id_slot` speaking `/v1/chat/completions`. Tone of wolves - a real query without fixing to NPC and without `id_slot`.

As long as NPC is moving or its slot is occupied by a real request, the warming up is not started. This request removes the warming up of your slot and **he's not expecting him**; two real NPC queries go consecutively. Slots occupied and reserved by these requests are not replaced. If all three are busy, the new real request awaits release within its own term, and warming up is not put in line. `_yield_to` extraordinary warming up of others NPC waiting SVM forewords or forewords; what's read stays in the cache. The card is cleared when changing the game line.

If the server responds to 400 with the `id_slot`, HTTP adapter repeats this request once without the field, remembers the lack of support and does not transmit it; warning is written in the log once. Other mistakes don't include this rollback. Combat stream gathers `cache_n` and `prompt_n` from intermediate `timings` llama.cpp into the track; lens 1,2 c unchanged. Without warming up, Gemma reads the prompt in 3–4 thousand tokens around 1,2 s, with warming up - only the situation and the player line.

**Verified (2026-10-13):**
- **Models on 10 combat moves from the track.** Cavalorne and wolves, bandits.  `gpt-6.1-sol` has the first word in 3,7 s Gemma without heating - 1,2 s; smack-in-the-mouth Sol. GigaChat 3.1 Lightning was faster (0,4 s), but confused in mood tags and contradicted the situation, so not taken. Claude Haiku 5.5  CLI — 2,25 s: He thinks even `low`.
- **Warming up on a live server** (same moves, full environment:)first word through 0,80 with no warming up and 0,39 with it. Without `--swa-full`, the Gemma sliding window cache does not roll back beyond ~512 tokens, and warming up only adds to the end, so it works and so on.
- **At play** `SAVE=… SCENARIO=m5 QUICK_URL=http://<gpu>:47834/v1 scripts/e2e.sh` — 8 from 8. Wolf bites Xardas, first word Gemma via 0,37 from the start of the turn, first line via 0,62 s.
- **Found on a live model.** Gemma, seeing in history challenges tools, sometimes writes such a call text after an empty line. The line ends on the first empty line.

**Service** `gothic-gemma` on dev-ubuntu, port 47834: Google QAT Q4_0, three NPC slots over the 16 384 token (was 6144 and one slot A long conversation with Cavalorne didn't get in  NPC replaced each other, 2026-10-23), and the fourth slot of the change classifier (2026-10-28), `--no-cache-idle-slots`, KV cache q8_0, without reasoning, about 8,3 GB of video memory.  `scripts/deploy-gpu.sh gemma` (address for server settings – `GOTHIC_QUICK_LLM_URL` in `.env`). Default enabled: server searches for it in the same place as decider on port 47834. `--quick-url` it sets a different address, `--no-quick` turns off; in the launcher, it's `llm.quick_url` and `llm.quick`. If Gemma is not available, the lines speak the spoken model as before. On the track, the Gemma step is marked `llm`, the silent pitch of the spoken model — `silent`.

## Free NPC (M5c)

Before M5c, the fast circuit only led NPC in chat or following a hero. Now - and all free NPC hero. Code: [brain/planner.py](../server/src/gothic_ai/brain/planner.py), [brain/day.py](../server/src/gothic_ai/brain/day.py), [incidents.py](../server/src/gothic_ai/incidents.py), bridge [npcobserver.cpp](../Jivat/ai_bridge/npcobserver.cpp).

**Threats: model one, scripts - stock.** The game's scripts respond to perception in the same frame, and the model's response comes via 0,1 s a sensing of the game. Without interception, the model was always late: NPC had already fought on scripts. Therefore:
1. Engine asks for bridge before giving threatening perception to scripts (`Gothic::interceptPerception`). The bridge delays him and sends it to the server `perception_held`.
2. Planner asks g5 in emergency lane. Menu: Fight, run, call for help or guard, turn around, continue.
3. Verdict:
   - model confidently took the body - scripts do not receive a threat. These are `fight` and `flee` (Native Combat and Escape Game, M5b) and call for help NPC shouts "Help!" on the go (`say_svm` with `overlay`) and runs away from the threat. Your cry of flight ("Damn, I'm leaving here!") the game at this time does not play: the lines on the move she sounds one at a time.  NPC does not run to the hero: approaching him, NPC with an unplayed important dialogue turns him (`ZS_Talk`), even though the wolf is nearby. It happened at the game with Maleth;
   - while the body is busy with this solution (up to `npc_idle`), an uncertain answer or "continue" does not threaten the scripts either: NPC runs further;
   - otherwise (remark, uncertainty, answer did not come for 0,6 s) – get, and NPC is protected as in the original.
4. The actions of the hero himself (weapons, theft, attack on NPC) remain with the scripts: this is a crime system, its reworking is separately.

Before the call for help was only a line, and the threat went to scripts. So the shepherd Malet shouted "I can’t do it!", and the scripts immediately led him to fight the wolf.

**Words.** After responding to a threat, the scheduler asks `escalate` how much the moment demands its words (0–4). With the same background request, it goes `attitude`.
- **When he speaks.** From the average 2,5 level, the conversational model speaks for NPC on the go (`overlay`). The average level does not reach 3, even when the reference says "calling": at the threshold of 3 calls were 3–4 times less than the required ([decider-service/tuning](../decider-service/tuning/README.md)). There are three rules of code that need to be followed:
  - he is closer to 20 m or sees NPC;
  - about the same thing - no more than once in 30 s, about the new one (the wolf that was shouting about was killed) - through 5 s;
  - budget.
- **What's getting.** What happened The wolf is ("coming at you and what") the body has already done You've ("entered the battle").
- **Tools.** Free NPC has only `set_intent` and `recall`. Only NPC can be transmitted under control.
- **Intent moves the body.** The goal of the moment that the conversational model sets is the scheduler (`NpcPlanner.take_body`) as his choice while the threat is alive:
  - "Flight" – the last threat to escape;
  - " fighting her;
  - "seeking help" is also a flight: they ask for help.

  The answer of the fast model, which is still on the way, is outdated. Words and body no longer separate. Intent after the end of danger does not move the body. When there are no threats left, the target is removed, like NPC under control.
- **Move after move.** If NPC is still talking, the new move is waiting for it to be finished, otherwise the event would be waiting for the next move, and no one will give it to a free NPC.

**The End of the Threat.** Bridge reports monster killed (`monster_killed`): who killed - hero, another NPC or himself NPC.
- **Threat lifts.** Planner removes threats from this monster. In a state remains what it was for NPC: "The hero killed Wolf, which attacked you; the danger is over."
- **Menus.** If you kill a hero, you will "be thanking the hero". The question of the hero’s attitude is asked again.
- **During the fight.** While NPC has a gun in his hands, the planner does not rule his body: it is a battle on scripts. But events are piling up. Once the weapon is removed, the first decision is made immediately, in an emergency lane: NPC reacts to what happened in combat, for example, thanks the savior.
- **The end.** If NPC was talking about a threat and it ran out within a minute (the wolf killed anyone), the conversational model gets another move, even when `escalate` is below the threshold. She is given one clue: respond with one short phrase. She remembers her ("former words I can't handle") it!, so she will answer the situation And ("the wolf was not so terrible after all").
- **My victory.** If NPC killed the monster himself, his scripts end the fight with their line (`B_Say_AttackEnd`: "Another monster has become less than one!"). So "letting go" after your victory adds nothing: the standard phrase `GOODMONSTERKILL` is only needed when someone else has killed you.

**Day.** Once in a game hour (≈4 min real time), the quiet NPC chooses what to do in the next hour.
- **Menus:**
  - keep up;
  - another activity from your day - `routine` request to the game, protocol v6;
  - personality-stuff.
- **Why only these.** Other options are not offered: they are plot (ritual, death).
- **Enforcement.** The choice becomes `start_activity` for an hour, then the order goes by itself.
- **In the state of the model** —  agenda and Time: What NPC Wants After Last Talk.

| Alive g5 | Solution |
|---|---|
| A peasant is bitten by a wolf | call for help (0,51) |
| Militiaman sees wolf biting hero | fight (0,93), `escalate` 3,3 |
| Mercenary sees an orc | fight (0,97) |
| The wolf goes to the shepherd Maleth, the hero next to him | g5: runs (0,42–0,54), `escalate` 1,3–1,5 silently; g7: call for help (0,68), `escalate` 3,8 |
| The wolf attacked Maleth | g5: call for help (0,3), `escalate` 3,5 |
| The hero killed the wolf that attacked Malet | g5: thank you (0,64), `escalate` 2,4attitude 2,8 (was 2); g7: thank you (1,00), `escalate` 2,9, attitude 3,8 |
| Malet killed the wolf he was screaming about | g7: `escalate` 1,3–1,7 — short-cut |
| peasant in 15:00 | fieldwork (0,93) |
| Peasant in 19:30, habit of "'beer by the fire'" | beer-drinker (0,88) |
| Intern at 23:30 | sleep (0,79) |

**Tested at the game: `SAVE=… SCENARIO=rescue scripts/e2e.sh`** (and `rescue_self`). The hero at the shepherd Malet at Lobart's farm, a wolf attacks from behind. The hero catches up with the running Malet, and the wolf is killed by him (`rescue`) or by Malet himself (`rescue_self`). Malet’s important dialogue with the hero is marked in advance as told (`debug skip_important`): otherwise, it begins as soon as they are close and calm, and on top of the dialogue, the lines on the move do not go.
- **With live g7 and gpt-6.1-sol — 8 from 8 in both variants, two runs in a row after the latest edits:**
  -  0,3 s - Call for Help (0,68), `escalate` 3,8: "Help!" on the run and run. The threat from scripts is retained, weapons Malet not get;
  -  5–6 s - words on the run: "To help! Wolf! Don't let him get to me, I can't handle him!";
  - hero Killed Wolf: Malet Nod (1,00) and Relation to 3,8 (Hero Was Appreciative 2), `escalate` 2,9. Through 5 "praise Innos, you killed the wolf, now both I and the sheep are safe!";
  - malet killed the wolf: `escalate` 1,3–1,7, below the threshold, but this is the denouement of the threat he was talking about. Through 6 s: "Thanks Innos, still coped with himself, and I thought that without help I would"disappear!, "Glory to Innos, he coped, and I thought – he would bite.!".
- **What's been revealed on the road:**
  - the wolf that ate the sheep was the end of danger: now the end is only a dangerous monster killed by a man;
  - the run to the hero started a native dialogue in the middle of the attack, so the call for help is flight;
  - the repeated call for help with a new threat (blood fly after wolf) rested on a pause for repetition: the pause is now its own for each threat;
  - the event that came while NPC is still talking was waiting for the next move, which is not the case with free NPC: now the new move is waiting for the end of the current one (up to 12 s, the hung move is reset).
- **Alive g5** (before these edits), the body was correct, but `escalate` 1,4–2,5 did not reach the threshold, and there were no words.

## Live conversation (M5e)

Made 2026-10-12, protocol v7. Chat window no more: conversation is not a regime, but events in the world. The window was a replay of the original game's limitation, where dialogue is a separate mode because there is no other way to communicate. With a voice, such a regime is not necessary. Code: [talk.py](../server/src/gothic_ai/talk.py), milestone — [MVP.md](MVP.md).

### What the window did and what came in its place

| What did the window do | What now |
|---|---|
| He took the keyboard and mouse, so the hero stood there | Holding T anywhere is a voice; all keys except T are in the game. The short T opens the input bar, the keyboard is occupied only while it is open |
|  NPC: the schedule is turned off, NPC stands and looks at the hero | NPC free. The body in conversation chooses a quick contour; capture – only as long as the body has something to do to talk about |
| Identify the interlocutor, the beginning and end of the conversation (T … Esc) | The addressee chooses the code rule, the conversation is a soft state on the server, ends itself |

Push-to-talk the bridge sends `ptt_*` with the focus of the hero, not with NPC from the window.

### Design

1. **The Hero's Speech - A World Event.**  T pinched on the run, in combat, without a goal in focus – the phrase is recognized and goes into the world. The line you typed goes the same way. The phrase is subtitled "You -> Xardas: …".
2. **Who's told, the code decides**, orderly:
   1. name in a phrase, in any case ("Lobart, ...", "tell Lobart"), up to 40 m: the name is shouted out. The name that is called (in a separate word between commas or on the edge of a phrase) comes before the name of which it is said: "Brago, I am looking for the one who robbed Cavalorne." (2026-10-14). In the address, in a single word between commas or at the edge of a phrase, and in the way that speech recognition could hear "it: Sardas," ... "instead of"Xardas,"Xardoz, "Labart". The tolerance depends on the length of the name: in the names of 4 letters - only a similar sound ("Anar" → Onar, but not "she"), in the names of 5–7 letters - one error, in longer - two. Similar sounds (a/o, e/i, d/s, d/t...) are considered half-mistakes. Inside the phrase, a similar word is common: "in the city" does not call Garada, "militia" - Oplos, "cake" - Torus, "Yes, master." - Buster. The best of the best of the best of the most well-known names, then the nearest ([talk.py](../server/src/gothic_ai/talk.py), `named`). With 2026-11-03, the name that is recognized is replaced by the correct name in the text of the phrase (`fix_names`); "Brother,""boyfriend "-" addresses, not distorted names. On 5478, the hero's lines from the game's dialogs against 172 names: false 22 calls against 247 under the old rule "begins with the first letters of"the name, and those are almost all real case ("forms"Sare, "Andre");
   1a. the phrase to (several the "call Boys," ... - before the mentioned)"name:"boys, "boys,"men, "everyone,"you"all, "you"all "Hey, you two" (one "you" - polite to one, does not count), when around in 15 m at least two and no one fights with the hero. That's the whole conversation. The first responds the one who looks at the hero, otherwise the main character card (courage + annoyance: Brago in his bandits), otherwise the closest. Companions respond first only if no one is near them. The rest receive in memory "The hero told you all, and you too: ...", the first - the line "you answer first" (2026-10-14, step B2);
   2. NPC in the hero's focus, up to 25 m;
   2A. the one who fights next to the hero (in the attack of scripts, closer to 10 m, except for his companions): in the fight "Wow, what are you doing?" - the attacker, wherever the hero looks (2026-10-14);
   3. current interlocutor is closer to 15 m;
   4. one of two people who just talked next to him about a character ([rumor](npc-tools.md)): while their scene is going, and if the hero interrupts them, another 10 after his phrase (`GRACE_S`). The nearest of those whom the hero sees is chosen, otherwise the one who spoke last. Name is more important than scene, even heard with error;
   5. the closest NPC in front of the hero, up to 12 m.

   The ranges are raised by 2026-10-13 (were 20, 15, 8 and 8 m): words on the run did not reach the companion a few steps behind, and a call by name - to the straggler.

   No one is heard in the air, only witnesses can hear it.
3. **Conversation – a soft state on the server**: who is the interviewer and when was the last time you said something. The conversation ends with NPC (`end_conversation`) farewell or when the hero is further away from 15 m and 20 from silence. Esc needless. A new conversation with the same NPC is celebrated in his memory as a new meeting.
4. **The body in conversation leads a fast contour** —  `posture` with options:
   - **listen** — NPC he stops and turns to the hero. The bridge takes NPC with ordinary `attach` and releases it at the end of the conversation or when switching to a regular dialogue;
   - **keep up** — NPC he turns his head (`look_at`) and answers without leaving;
   - **sideways** — NPC he follows the hero while the conversation continues;
   - **quit** — NPC he turns away and goes about his business.

   If the model is not sure, decides the code: stands or sits idle — listens, walks or works — continues. Choice is in the context of the conversational model ("Your body now: ..."), and it does not contradict it.
5. **How the answer sounds depends on the body.** Listening is a common gesture. Coming, working, fighting – a line on the go (`say` with `overlay`), NPC does not stop.
6. **The only time they will be captured is for what they promised.** To a free NPC that promises to give the item away or follow it, the server takes the body (`take_body`) and releases it when it is done. Follow-up holds the body until the intention of `follow_hero` is changed or the follow-up is over.
7. **The actions of the hero are part of the conversation.** Retrieved a weapon, instructed him, hit him, sorcerers, left without listening - all this is written in the memory of the interlocutor and can be seen in his next course.
8. **NPC can be.** The hero pressed T or sent a line while NPC says: `hush` team cuts off voice, unspoken lines and subtitles. In memory there is only what was said and the remark "The hero interrupted you". A line on the move (an urgent event) also breaks off the usual lines of the same NPC that have not yet been "heard, with the remark You cut yourself off in mid-word."; the usual line doesn’t start while it’s on the move: NPC has one voice at a time.
9. **Who will wedge - by character** ([step-block3](npc-tools.md#done-b3who-will-wedge-on-character)). When the addressee answered, the other people are asked by the fast model (`interject`): keep silent, insert a word, intervene. Say one or two of the most willing.
10. **One word at a time** ([step-block2](npc-tools.md#done-b2one-word-at-a-time)). Everything that NPC says next to the hero after his phrase, stands in one turn: first the addressee, then the rest an (urgent cry of a fast contour, an event that has come up). The next one thinks when the text of the previous one is ready, and sounds after it. No more 3 votes for a hero's phrase. The hero's voice cuts off everyone.
11. **Witnesses.** Only the addressee receives a response through a conversational model. All the others closer to 10 m receive a memory record of "You heard the hero say to the interlocutor (Lobart): ...", without a call LLM. It works on the back of a "deception": lying in front of witnesses – they know it. The quick outline of witnesses also receives a phrase (`player_speech`) and may, for example, turn around.
12. **While NPC is in conversation,** the planner doesn't touch his body except threats: they follow the rules M5c.
13. **We do not touch the game's quest dialogues.** Action keys and response options are scripts, they remain modal. Later, their options can be chosen by voice.

### Example: Lobart and the Wolf on the Road to the Field

| What's going on | Who decides |
|---|---|
| Hero and Lobart go to the field. Lobart tells on the go | Fast contour: "to walk close by". Remarks on the move |
| The wolf runs out. Lobart's backing off | Fast contour, threat by rules M5c |
| The hero on the run pulls out a sword and "shouts, Lobart, for me!" | Code: In a phrase, the name means the addressee of Lobart |
| "I'm behind you"  `set_intent{seek_help → PLAYER}` | The conversational model |
| Heroes never lose control for a second, there are no windows | — |

### Verified (2026-10-12)

- **Autotests:** 137, of which 9 for conversation: the addressee rule, the default body, listening and working NPC, interruption, witnesses, end of conversation, hero actions, capture only to transfer the subject.
- **Game, `SAVE=… SCENARIO=m5e scripts/e2e.sh` — 7 from 7.** The phrases went the player's way: across the bridge, with his own focus.
  - the line went to Xardas on the hero's trick; body - "to listen", Xardas is taken for the duration of the conversation;
  - (WAV via ASR) "service:" Hello, Xardas;
  - the hero took out a sword in the middle of the conversation - in the memory "of Xardas pointed a weapon at you";
  - interrupting: 315 characters say 78, after no line breaks;
  - the witness (called Yora) remembered the phrase of the hero Xardas;
  - the hero left for 16 m - the conversation ended, Xardas returned to routine;
  - the walking Xardas answered on the move and did not stop.
- **Live g5 on the question `posture`:** 23–87  6 from 8 scenes as expected. Xardas at the counter listens (0,86), the blacksmith at the anvil continues to work (0,83). Model pulls to "listen": the peasant in the field stops (0,53), the peasant walking to "let's go, show" does not go next. The Guardian and the Evil Lobart are uncertain (0,34–0,36), then decide the code. This is material for M5d.
- **Not checked on the game:** type of input string and subtitles (game window in the background), break streaming voice TTS.

### It's complicated

- **The wrong answer NPC.** That's the biggest risk. So name and focus are more important than distance, and in the subtitle you can see who is told.
- **Scripts lead NPC in the middle of a phrase**, if he does not listen, but continues to study. Sometimes it's right (I"gotta go").
- **Quotas don't grow.** Every sentence is still a clear keystroke, witnesses do without it LLM. A microphone that listens constantly is not made: noise in the room would waste quotas.

## Companion orders

Implemented on 2026-10-13. The dialogue model takes 3–5 seconds to respond, and an NPC normally moves only after finishing the line. In combat, “Stop!” must take effect immediately. The game matches a small set of recognized phrases and acts without calling the model. [commands.py](../server/src/gothic_ai/commands.py) contains the vocabulary and parser. [orders.py](../server/src/gothic_ai/orders.py) executes orders.

| Order | Recognized Russian phrases (plural forms also work) | Response |
|---|---|---|
| follow | `за мной`, `иди за мной`, `следуй за мной`, `пошли`, `пойдём`, `идём` | Follows the player. |
| come | `ко мне`, `сюда`, `иди сюда`, `подойди` | Abandons the current activity and follows the player. |
| halt | `стой`, `стоять`, `замри`, `погоди`, `подожди`, `постой` | Stops for 20 s, then resumes following. |
| wait | `жди здесь`, `подожди здесь`, `оставайся здесь`, `стой здесь`, `жди тут` | Waits for the next order for up to 10 min. |
| attack | `в атаку`, `атакуй`, `бей`, `бей его`, `убей`, `убей его`, `мочи его`, `взять его`, `помоги`, `на помощь`, `защищай меня` | Targets the person the player looks at or names, for example `Убей бандита!` (Kill the bandit!). Otherwise targets whoever just hit the player, then resumes following. |
| retreat | `отступай`, `отступаем`, `назад`, `беги`, `уходим`, `отходим` | Leaves combat and follows the player. |
| draw | `к бою`, `к оружию`, `оружие к бою`, `доставай оружие` | Draws a weapon while continuing to follow or wait. |
| sheathe | `убери оружие`, `спрячь оружие`, `отбой` | Puts the weapon away and ends combat if it began on command. |
| dismiss | `свободен`, `свободна`, `можешь идти`, `иди по своим делам` | Returns to normal activities and leaves the party. |

1. **Match the whole utterance.** After stripping forms of address such as “hey”, “guys” or a name and urgent modifiers such as “quickly”, one command must remain. Repetition is allowed, as in “Gorn, follow me, now!” or “Stop, stop!” The recognizer may join words (`Замной`) or miss a letter in a longer command (`Оружия к бою`). “Don’t just stand there”, “He shouted stop!” and “Over here?” still go to the dialogue model. Follow requests can include a destination or question, as in “Follow me into town” or “Are you coming?” The last sentence of a longer utterance can also qualify, as in “You’re walking into a wall. Follow me.” This requires no reported speech or quotation marks.
2. **Who listens - companions:** NPC, whose intention is to follow the hero or defend him (he agreed in conversation), or who stands by his orders. The name says, Lobart, "wait here.!". Without a name, all companions listen to whom the cry reaches: 70 m along the way of voice (c 2026-10-15, [below](#hearing-and-protection-from-afar)). The rest of us are saying, "Follow me!" to a stranger, and the conversational model decides, and he can agree. "Attack!" when the hero is not looking at anyone and nobody has beaten him, there are models too: NPC will ask who it is. The name of the alien in the order of the attack is the target, not the addressee: "Kill the bandit!" listen to the companions. "Stop!", "Wait!", "Free!", told to the person who just hit the hero (he is in focus), the words to him, not the order to the companion.
3. **A couple of words in your voice** from Gemma: "Eat!", "Stand.", "I'm going!" on the situation, on the move. The order is already in memory NPC, Gemma sees him and is responsible for ~0,3 s If you put a response in line, it would wait for NPC to go and hold the order. Without Gemma, there is no response.
4. **Memory.** The order is written in memory of NPC ("The hero ordered "you to" stop! – stop. You obeyed.’’,")failure, too. We don’t ask the model for an answer: she will learn about the order on the next turn. Witnesses, other than the performers, are written as usual.
5. **The new order replaces the previous one**: bridge interrupts current operation. Only the weapon does not change the state: the waiting NPC pulls out the sword and continues to wait.
6. **Bridge:** while NPC follows the hero, the "to arms" is performed immediately, not after the current step to the hero.

### The way after the hero

[followway.cpp](../Jivat/ai_bridge/followway.cpp) leads a companion while it follows. The bridge decides it alone, the server only orders `follow` and `stop`.

- **Straight** at the hero while that brings the companion nearer. Out of sight for 0.5 s, or for 2 s within 4 m, it takes the road network if the way there is at most twice the straight distance or 10 m.
- **Stuck** means less than 75 cm in 2 s, or 3 s without coming nearer to the next point. The people on the next 3 m of the passage, or else the passage itself, then count as closed, and the way is looked for past them. People also count after 4 s within 2.5 m, because they throw it about.
- **Somebody in the way.** The companion waits up to 6 s for them to go, then goes round. A way round that is at most 10 m longer is taken at once.
- **No way at all.** It stays where it is and keeps the order. It goes on when a passage within 15 m is open again or the hero has moved 10 m. A solid passage out of sight is tried again after 60 s, one where nothing was found after 10 s.

`ai status` shows the reason: `goes round`, `somebody is in the way` or `no way: the passage is shut`. `game.log` holds each change.

**Off:** the logic has no switch of its own, `GOTHIC_AI=0` turns off the bridge. **Check:** [`follow-door.bench`](../scripts/bench/follow-door.bench), results in the [report](../reports/npc-agent/2026-12-30-follow-door/README.md).

**Limitations.** A closed passage is found by running into it, so the companion may go round to a second closed door first. At a shut door it slides a few meters along the wall before it stops. The server does not learn the reason. Walks by order (`go_to_waypoint`) keep their old handling.

### Companions in combat and the “go there” command

Made 2026-10-13 after the game user: Cavalorn followed the hero step, half a minute watched as the bandit beats the hero, and only promised to help, and "enter the cave" did not understand.

- **Tempo.** The bridge holds the lead's step all the way, not only when leaving: the hero runs - the companion runs, goes - goes, steals - steals. The laggard is more than 8 m running to catch up. Previously, the companion was walking up to 12 m, and the running hero almost never broke off further.
- **Protecting himself, without orders**, companion-like. It beats the person who hit the hero, his or her companion, and the beast or monster that came closer to 10 m. It's a game fight (`ZS_ATTACK`). After the fight, he takes on the next enemy, if he is nearby, then he goes after the hero again. Models are not waiting: the conversational only recognizes the event ("you fight with: Bandit") and screams on the go. Neither the behavioral model nor the rule of "second strike – give scripts" does not touch the body of a companion in battle: the scripts would let him go, and he would stop following the hero.
- **Exceptions.** After "Get Back!" 15 with doesn't step up for the hero, only fights back himself. The "Wait Here" is only used if the hero is closer to 15 m. Whom he beats on the order of "Stand" / "Wait", after the fight remains there.
- **"Fighting with X"'s conversational model**  [orders.py](../server/src/gothic_ai/orders.py) also performs for the companion: it beats and returns to the hero, the intention "to again go after the hero". Previously, the change of intention first let the body go to the scripts, after a second, the "event is over" returned the follow-up, and there was no fight. The purpose of the fight is only someone close, not the point: the model tried to "fight" with the `NW_XARDAS_BANDITS_01`.
- **"Defending a hero"** he no longer lets go of the companion: he follows the hero, as he does when "he follows him".
- **"Go there" - tool `go_to`.** The companion is shown the places near (up to 80 m, six closest, from [book-book](npc-tools.md)): "XARDAS_BANDITS - a cave of bandits under the stairs to the tower of Xardas, 20 m". `go_to` — go there first and wait for the hero until 3 min; when he came, he said. Who is there is now for his purposes for the fight. The bridge goes to the nearest point to the middle of the place (`go_to_waypoint` with `pos` and the bridge is located in the middle of the place `points`). The book called this cave a "parking place": manually corrected.

Verified 2026-10-13:
- **Autotests:** 12 new in `test_orders.py`, plus tests for `test_incidents`, `test_dialogue`, `test_story` and `test_places`.
- **Game, `SAVE=… SCENARIO=companion scripts/e2e.sh` — 9 from 9, three runs in a row.** Cavalorne at his campfire (goblin script removes).
  - "Cavalorne, follow" me! – followed the hero.
  - Hero suddenly in 15 m: Cavalorn caught up to 5 m for 3,5 s, running (together with delays - 2,9 m / s).
  -  8 hero stands at the bait of bandits: the ambush did not begin.
  - "Cavalorn, go to the cave first" → `go_to XARDAS_BANDITS` (screenplay model) → `NW_XARDAS_BANDITS_03`. Brago and the second bandit didn't touch him.
  - "Cavalorn, follow me!" from the cave, with 30 m, - back.
  - Model bandit decided to attack (according to the script) → attack scripts `AR_SuddenEnemyInferno` → through 2,2 with the words Cavalorn without orders beats the bandit, kills and again goes after the hero.
- **`SCENARIO=orders` — 7 from 8.** The tower falls to me, "then"the attack.
  - "To me:"Xardas rests against the wall of the tower on 9 m. With a bridge from main - also 2 from 2.
  - Attack: in the runs where he came, the wolf appears elsewhere, and the fight rests on 60 s the.
  - It's a script place, not orders. "Without a model" sometimes catches Xardas' words in battle (event), as it has before.

### Hearing and protection from afar

Made 2026-10-15 after a user's game at the gangsters' cave. Previous state:
- At the campfire Cavalorne phrase "... help you with the bandits" went bandit 35 m: the word "bandits" coincided with his name "Bandits".
- Cavalorne waited in the cave aisle while the bandits in 20 beat the hero, and only intervened when he was called.
- For the killed Cavalorne bandits, the hero did not get experience.

What happened:
- **The voice doesn't go through a stone.** The bridge counts how much the hero's voice goes to each NPC: in a straight line if there is nothing between the heads, otherwise bypassing the network of (paths protocol v30, `npc_roster.npcs[].heard`, [protocol.md](protocol.md#hearing-the-heros-voice-v30)). By this length, it is decided who the hero addresses, who overheard, who is in conversation, who hears the order. From the staircase to the fire of Brago - 37 m in a straight line, 62 m bypassing.
- **The plural name is not a reference.** "With the bandits,"the bandits" are not called NPC by the name "Bandit"; "Hey,"bandit, stop!" - call.
- **He who hears not hears, he cries out to no one.** "Brago, come out!" from behind the rock does not get Cavalorne near: he only hears.
- **Orders shout out.** The companion hears it on the 70 m path: in the open place - everything in the roster, in the cave - around the turn.
- **Defending after hearing a fight.** A hit on a hero or block is heard by a companion beyond 30 m ( `ASSESSFIGHTSOUND` perception), not only visible beyond 10 m. If NPC decides to attack the hero himself (his spoken model), companions in 30 m rush at him immediately, even before the first strike. The companion runs straight behind the attacker, and does not first bypass the place where he was seen.
- **"Wait," the order to stand.** It used to be a model line, and Cavalorn decided he didn't need it anymore.
- **Go first, wait for the hero to come.**  5 m is closer, the companion is following it again.
- **Script squad.** While NPC is with the hero, it has `AIV_PARTYMEMBER` as it is set by the companion dialogue (effect `party`, v30). Scripts give hero experience for his murders (`ZS_Dead`). The order for murder counts them, too (`hero_kill`). Only your mark is removed. If NPC marked the dialog of the companion (Cavalorne in his quest, [vanilla.py](../server/src/gothic_ai/vanilla.py)), then the scripts are removed, otherwise he would have fallen out of the squad in the middle of the quest.
- **The conversation is interrupted only by the one who hears the hero.** The words of the hero to the bandit in 20 m no longer interrupt the course of Cavalorne.

Verified:
- tests: plural name, voice across a rock, cry for a turn, call of the unheard; companion hears strike from afar; attacker hit before the first strike, in 40 m - no; the first person to walk with the hero when he comes; flag of the squad is placed and removed; "Wait, "- order;
- e2e `SCENARIO=hearing` — 5 from 5: the fire has a voice up to Cavalorne 1,6 m, to the bandit at the stairs 36,6 m in a straight line; the line about the bandits goes to Cavalorna; in the cave, the bandit at the stairs can not hear; from the aisle to Brago 32 m instead 20;
- e2e `SCENARIO=companion` — 13 from 13: "Cavalorn, follow me!" from the cave comes; Cavalorn in the squad; "Cavalorn, wait." in 22 m from the bandit - stands; the bandit attacks the hero, and through 0,1 s Cavalorn already runs to him, kills him; heroism 0 → 30.

Not done: Cavalorne's quest ("Gangsters of Cavalorne") is not counted from free conversation - it took a plot session.

### Soothe yourself with words

 2026-10-14 made at the request of the user. He was attacked by a bandit, he tried to talk to him, and the game replied, There's "no one nearby to answer.". The bandit was in 10 m, but not in focus or in front, and the attacker was not considered the addressee.
- **I can hear the attacker.** The phrase in the fight goes to the one who fights next to the hero (closer 10 m, except for his companions), wherever the hero looks. "Stop!" to him - these are words, not an order to the companion.
- **The Fighter Responds Without Stopping Fights.** He is not stopped from "listening": to stop or not, decides his conversational model, by character and according to the hero. In the setting, he has a line on how to stop the fight.
- **The truce holds.** If the model chooses the "goal not" to fight and the attitude is not hostile, then the `calm` (effect disappears after its words v20). It treats the hero like the scripts themselves (`B_SetAttitude`): neutral (or friendly), and scripted `B_AssessEnemy` no longer sees the hero as the enemy. The fight ends: NPC removes the weapon and returns to its routine. Without this, the scripts would have pounced again: `B_Attack` removes the ban on the bandit to attack when meeting, and the guild of bandits is hostile to the hero.
- **Companion releases calmed:** he stops beating him and follows the hero again.
- **Hostile words** ("Calm down? I will show you!'"the) fight is not stopped.
- **Verified:** tests (the addressee in a fight, the fight is not stopped, the truce and its refusal, the companion releases); e2e `SCENARIO=calm` — 5 from 5. Bandit at the stairs attacking; the hero, without looking at anyone, says, Whoa, "whoa, what are you doing? Calm down!"and the phrase goes to the attacker. The model from the script chooses the world, the bandit removes the weapon and stands, cross-arms, and 15 with no longer attacks: the health of the hero 40 → 40.

### Bandits at Xardas Tower - without script

 2026-10-13 made at the request of the user. Three: bait by the stairs (`BDT_1013_BANDIT_L`), Brago and another in the cave. In the original, they are conducted by four important dialogues: "Where are you going?" ends with an attack or leads the hero to a cave, in a cave – an ambush. They do not attack the guild themselves; they are held by the guild `AIV_EnemyOverride`. These Cavalorne "Let’s Get It Done" dialogues (he lifts the ban) are now off on any save branch (`story.FREED`, `--no-free-bandits` returns the script). With 2026-10-31, the trio enjoys the same [rules of negotiation](#how-it-works-now) as road gangs: at a meeting, the leader comes up and calls out while the silence rent is in effect;  `ultimatum` or `truce` demand selects model.  `parley.py` allows `set_intent fight` against the hero and his companions only on verified grounds. If the target is not yet selected, the server sends an attack on the hero by the retained signal; the model objective is to maintain. Intent causes the attack of the scripts themselves (`B_Attack`), despite the fact that the `AIV_EnemyOverride`; `--no-parley` turns off hold, call and check the occasion, and release from ambush is turned off separately through `--no-free-bandits`. The bandit has `AR_SuddenEnemyInferno`: to death, and the gang pulls up to the noise. Any other NPC hits before the hero falls (`AR_NONE`). As in the game, the struck bandit fights back, and those who heard the fight come to the rescue.

### Verified (2026-10-13)

- **Autotests:** 9 — parsing phrases (forms, handling, repetition, recognition errors, non-orders) and execution: stop and return to follow order to a non-companion, target attack in focus and no-target attack, name of two companions, weapon while "waiting, free".
- **Game, `SAVE=… SCENARIO=orders scripts/e2e.sh` — 8 from 8.** Xardas is a companion. Phrases go over the bridge with the hero's focus. Time from phrase to game response to first action:

  | Orders | Time | Outcome |
  |---|---|---|
  | "Xardas, come here!" | 22 ms | came up on a 4,6 m |
  | "Stop!" | 12 ms | hero left, Xardas stayed in 9 m |
  | "Follow me!" | 14 ms | 9,1 → 6,4 m per 15  |
  | "Arms!" | 133 ms | got a gun on the move |
  | "Attack!,"focus wolf | 1,7 battle-to-fight | he killed the wolf and went after the hero again |
  | "Put the gun away." | 145 ms | — |
  | "Freed." | 13 ms | let go, the intention is to do |

  The language model is never called up.  NPC "response" Okay! – immediately after the (phrase then the blank;  2026-10-14 says it's Gemma).
- **All the way to the voice - about 0,2 after release T:**  Voxtral ~0,15 recognition with (11 measurement October) and 10–20 ms. Through the spoken model, 3–5 was with and more time until NPC reached the final word.

### It's complicated

- **Tower walls.**  `go_to_npc` used to lead Xardas straight to the hero in the wall. Now, when the beam is closed, the bridge selects the network of tracks, then the last straight segment, and replans at an end even within the radius. The stop timer is activated from the first horizontal step or through 3 with after the action begins even without movement and pauses during speech; A direct stroke with a closed beam remains the last chance after re-emphasizing the network in the same place. The passability depends on the author’s network, and the `check_claim` check is given by 120 with a hike ([navigation](navigation.md#how-it-works-now)).
- ** Voxtral hears a short phrase worse than a long one.** On synthetic voices (VoxCPM) he correctly heard 68% orders. The rest went into another language ("Zamri".,)into a void or into a question ("Come on.?"). With 2026-10-14, the language is patched with audio.cpp, and the Latin no longer passes ([voxtral_memory.md](../research_notes/voxtral_memory.md#language-2026-10-14)), but the misheard word remains incorrect. Order recognition from sound (EmbeddingGemma 2) picked up more than half of these misses, but more often confused similar phrases with orders. Decided not to complicate the system: the experiment is remote.

### Beasts

The same quick way for wolves: a phrase to a wolf that growls at a hero or attacks is not a conversation. The wolf hears her tone and misses the hero, runs away or throws himself, without a spoken model. Detailed — [beasts.md](beasts.md).

## Knowledge of world (M6)

Done 2026-10-12. NPC he knows the world from the original scripts and only to the extent that the plot has come to this. Code: [knowledge.py](../server/src/gothic_ai/knowledge.py), milestone — [MVP.md](MVP.md).

Rationale:
- Previously, the biography was only Xardas, and only for the head 1. The rest knew one thing about themselves: the "inhabitant of the island of Khorinis".
- AI-NPC I didn't know what was in the vanilla dialogues.
- `gpt-6.1-sol` knows the story of Gothic 2 from training, and nothing prevented Xardas in the chapter 1 to tell about the chapter 5.

### Where does knowledge come from

 [plot-line](story-graph.md): all 4 139 `C_INFO` dialogues with terms, lines (Russian subtitle from `OU.BIN`), journal entries and quests. For each NPC, it is taken from it:
- **dialogue** — no exit, pickpocketing and menu trading; the answers go together with the dialogue;
- **quest**, who are these conversations moving or reading;
- **jostle** — ambient dialogues that scripts distribute to nameless residents: "What’s new?,"Who’s "the main one here??". Which of them is his, the code decides the same way as `B_AssignAmbientInfos`: by guild, voice and world. The nameless man gets the dialogues of his voice, the name one gets the whole guild: he heard this.

### Filter: What has already happened, what can be said that is not yet

The state of the plot server takes from the game before each move, two requests of the plot graph:
- `story_state`:  `KAPITEL`, quests and other variables from the conditions, which dialogues the hero has already heard, who is dead;
- `story_eval`: guild and voice NPC, hero guild.

The terms of the dialogue are considered **on the subject, not the situation**, a three-digit logic:
- **known**: variables, chapter, is anyone dead, has the hero heard someone else's dialogue;
- **I don't know, I don't hide anything**: objects, distances, time, `aivar`, chance;
- ** NPC dialogues are the course of the conversation, not the plot.** Lobart knows about the turnip field before the hero says hello. But the subject that awaits his own dialogue from the future chapter is hidden with him.

Each NPC dialogue falls into one of three groups:
- **was** — hero heard him;
- **can be told** — story. If the theme is waiting for the hero’s items ("Here’s your turnip!") or if NPC starts by seeing something ("Give me my clothes!"), the block is just its name: its beginning is a response to an event that has not yet happened;
- **concealed** — the future: The late chapter, the reward for the quest that hasn't started.

Lines inside the dialogue also pass the filter according to their conditions: the ambient "What’s new?" lines are divided into chapters.

### What the model sees

- **Every move is a block of "What do you know?"** in a setting of about 1,5–3 thousand characters:
  - the chapter "and what happens next, you don’t know.";
  - who he is in the guild;
  - what the hero has already heard - the topic and the beginning of the answer;
  - what to talk about - the topic and the beginning of the answer except (for those that are waiting for events);
  - business: quest, his condition and record of the log from the heard;
  - what they say around you - 2 lines of his circle on this chapter.
- **`recall`** he seeks to speak in the knowledge and in the knowledge. Old conversations are searched for [meaningfully](#meaningful-memory-search-recall), when the service is unavailable - by the roots of words. Knowledge is still sought by roots ("repa,"repa,"turnips"); the topic comes in its entirety, with lines of both and options for answers.
- **In the rules of the person:** what you know, in the setting, in the details — `recall`; you don’t know the future, even if you think you know; don’t tell me what the character didn’t know at the time.
- **Biography of Xardas** — now it's just the person and the past. The story comes from filtered dialogues.

The knowledge is gained and free NPC, which says in the incident: the block is added to any move. The `serve --no-knowledge` flag turns them off, the `know [npc] [запрос]` console shows the block and what it finds `recall`.

### Verified (2026-10-12)

- **Game:** `SAVE=… SCENARIO=m6 scripts/e2e.sh` — 5 from 5.
  - Xardas in 1 knows the subject of Innos' Eye and no chapter topics 3.
  - The dialogue from the menu "becomes hero heard it".
  -  3 opens with the opening "line: I'm back from the Valley of the Rudnikovs".
  - Lobart knows the turnip field and what the residents of the surrounding area say.
- **Alive `gpt-6.1-sol`:**
  - with knowledge, Xardas and Lobart answer according to the canon of the game: what to do next, how much they will pay for turnips. Without knowledge, make up;
  - the future was not revealed with or without a block.

  Details - in [MVP.md](MVP.md).

### It's complicated

- **Where the boundary "is situation or situation".** The theme that awaits the hero’s items ("Here’s your turnip!"), and the theme that NPC begins when it sees something ("Give me my clothes!") are only shown by the title. Their beginning is a response to an event that has not yet happened.
- **The model still knows Gothic 2 from the training.** The rule and filtered knowledge help: the tests of the future are not revealed. But there is no guarantee, it is worth checking on each new model.
- ** `recall` backup search says doesn't catch retelling.** [Measurement 2026-11-01](../reports/npc-memory/2026-11-01-recall-eval/README.md): on the same questions 24 from 25And in a retelling without common roots 22 from 50. The True Way Through `scripts/recall_eval.py --embed-url URL` and Live FRIDA Tested: A Retelling of own 47/50, mixed 45/50, same 25/25, form 8/8 - Acceptance passed.
- **`recall` model-step**, about 4 s The model calls it when you need the details of the topic. The block gives the beginning of the answer so that frequent questions can be avoided without this step.

### Meaningful memory search (`recall`)

`DialogueManager._recall`  `MemoryStore.semantic_search`: Up to 2000 the last lines of this NPC in the current branch, no newer than the boundaries of old memory (`before_seq`). Query and lines encode `gothic-embed`;  `embeddings.py` client sends bare text, prefixes add service. Six candidates are selected with the largest scalar product of normalized vectors, models they return in the order of writing in the "previous format: …". The search for knowledge of the world does not change.

In `memory.sqlite3`, the `vectors(hash, model, vec)` table stores the float16 vector over the SHA-256 text and model name. It is also installed at the previous base when it is opened; the copy of the vector does not duplicate the. After recording the line, its vector is prepared in the background, when opening the conversation, the same old NPC lines without vectors are put there. Package - up to 256 texts. Before ranking `recall`, one query is supplemented by the missing vectors of candidates, if there are no more of them 256. If there are more 256, this call uses word search until the background fills the vectors; candidates are not discarded.

Before sending the service, the text is cut to 4000 characters; the hash, history and found line keep the full text. If the model and dimension are already known to the client, a repeat `health` is not needed: with ready-made vectors, `recall` makes only one `/embed` request for the question. A response with a different model or dimension causes an error and resets this information; the next attempt after the pause begins with `health`.

 `developer` notes starting with `[Новая встреча с героем`, `[Ты закончил разговор`, `[Герой ушёл`, `[Герой перебил тебя` are excluded from both searches; in history and history, they remain. If the service address is not specified, the service is unavailable or any call within `recall` ended in an error, the previous `MemoryStore.search` is called by the first four letters of words with fresh lines.  `semantic`/`lexical` path and cause of rollback are recorded in one line; repeated background coding errors - no more than once per minute. No repeats of the request, timeout of the request - 2 s, encoding of lines - 30 s

After a service error, the 60 client does not send new requests from `recall` and background coding for seconds.  `recall` is looking for the reason `embeddings backoff`; repeated requests do not extend the pause, after its completion, the next attempt goes back to the service.

The address is given by `serve --embed-url URL`, `GOTHIC_EMBED_URL` or launcher field `llm.embed_url`. Without an explicit address, a `--decider-url` host with a HTTP port is taken 47837. `--no-embeddings` it only leaves a search for words; when starting, the server writes the selected path to the log. Client checks on `httpx.MockTransport`, common table and branches background recording and `recall` with fake vectors are in `test_embeddings.py`, `test_memory.py`, `test_memory_dialogue.py`, settings in `test_cli.py` and tests `launcher/core`. This service is deployed 2026-11-01, acceptance of quality is passed by the leading; you can repeat it with the `scripts/recall_eval.py --embed-url URL` command with the previous `--messages` and `--queries`. Without a new argument, the measurement works as before.

## Perception NPC

 2026-10-12, v11 protocol, 4 step of first wave [tool NPC](npc-tools.md). Code: [perception.py](../server/src/gothic_ai/perception.py), bridge - [npcview.cpp](../Jivat/ai_bridge/npcview.cpp), format — [protocol.md](protocol.md#perception-npc-v11).

**Previous state.** Both models saw the world through the eyes of a know-it-all:
- conversational - "Near: Diego (6 m)" about everyone in the 15 m, even behind the wall, and the real hero guild;
- fast – only the distance to the hero and the event.

**What now.** The code collects what NPC sees itself, and both models read the same thing.
- **The vision of the engine is like scripts:** head-view. You can't see behind the wall or through the ceiling.
- **Names are familiar only.** Familiar: by routine and business ([social.py](../server/src/gothic_ai/social.py)), his order.  NPC 's hero knows if they've spoken or if the hero has heard his dialogue.
- ** NPC describes a stranger by appearance, by armor.** The table is the same as the scripts. In the armor of the militia, the hero for the stranger is in "the form of a militiaman". A friend of NPC can see what the hero is wearing, and his real guild.
- **One species** the line is: "Sheep ×6 (6–14 m)".

**The conversational model** instead of the previous lines of the situation:

```
Время: день 1, 08:05, утро.
Ты на пастбище у входа на ферму Лобарта, под открытым небом. Ты стоишь, скрестив руки.
Герой в 3 м, смотрит на тебя: ты его не знаешь, по виду ополченец; на нём: Легкие доспехи ополчения.
Видишь: Овца ×6 (6–14 м).
```

Details about who is visible, gives the tool `look{who}`: "Hero, 3 m: on it: Light armor of the militia; talking to you". He won't show you the invisible. Free NPC in an incident that had no setting before now sees at least this.

**Fast model** gets up to 5 lines in English after a line about the hero (`NpcContext.view`). Dangerous comes first: creatures and armed.
- **Cost.** The state is longer by about 55 signs (134 → 189). The delay has not changed: median 36 ms g7.
- **Decisions.** We changed the 4 scenes from 6, and everything is in the expected direction:
  - when a stranger, including "in the form of a militiaman", Lobart does not say hello immediately, but looks after him;
  - from armed stranger moves away, 0,76 confidence against 0,48;
  - guard calls out armed "mercenary".

  The Wolf and the Familiar Hero - Unchanged. The design of such scenes is the material for M5d.

**Verified:** `SAVE=… SCENARIO=see scripts/e2e.sh` — 7 from 7.
- **Xardas** seeing the hero in front of him. From points in 17 and 19 m outside the tower walls, it cannot see.
- **Lobart** characterize; in the armor of the militia - in "the form of a militiaman".
- **Employees** they call each other by name on the farm.
- **In the course of a conversational model** the answer is "Near:" no, `look` answers.
- **Push once a second** comes in.

### Place names (step 5)

Done 2026-10-13. The game has only points of the type `NW_FARM1_OUT_01`, so the directory of places is collected once, offline ([places.py](../server/src/gothic_ai/places.py)):
1. **Unloading.** `SCENARIO=places scripts/e2e.sh` unloads points of the world (debugging `waypoints`) and the routines of residents (`story_people`). In Khorinis 5 248 points and 370 residents.
2. **Groups.** The name of the dot tells you where it is in the world: `FP_ROAM_NW_FARM1_SHEEP_02` is Lobart's farm, pasture.
   - The same named points in 25 m from each other - one place; far apart, different.
   - Large parts are divided by the third word: floors of the tower, houses of the city.
   - Single points join to the nearest place of their part.

   Bottom line: 388 places.
3. **Names.** `gpt-6.1-sol` it names places by their dots, by their residents and by their neighbors: `gothic-ai places <выгрузка>`, 16, calling packets in one part of the world. For each place - the name and answer to "where?", in Russian and English. Beasts in the names of points are where they appear, not the name of the place: so it is clearly stated in the model assignment.
4. **Viewing.** Repeats of names five, almost all - one place from two groups of points yard (barracks, the judge's house). Gun counters fixed manually. The directory lies in [gamedata/places.json](../server/src/gothic_ai/gamedata/places.json).

Examples: "in the Garada forge,"in "the Coragon tavern, in"the "chambers of Onar and Maria,"in "the cell of Marduk,"at "the campfire of Leicester in"the "valley, on the road from Lobart farm to Khorinis".

What NPC he knows about places from his dialogues bandits in ("a cave at the steps, lies next to him, in"a)book of facts the bandits in a cave at the steps ([lore.py](../server/src/gothic_ai/lore.py)step M4 in [npc-tools.md](npc-tools.md#done-m4i-know)).

Version 2 (2026-10-15step M3 in [npc-tools.md](npc-tools.md#done-m3-map)): places have a clan (cave, house, courtyard...), entrances and neighbours. This gives the engine's path network and its sectors. The caves were filled with caves, and the places became 384.  `gothic-ai places <выгрузка> --names <прежняя книга>`: Names remain the same, genus confirms model.

Only the points of the network of paths (`Place.waynet`) go to the place: the engine goes straight to the free point (`FP_…`) through fences. Each location has a reference point (`anchor`) – the closest point to its middle network; the place of the free points is the point of the neighboring place.  NPC is waiting for a hero in a meeting ([npc-tools.md](npc-tools.md#done-meetings)). According to this book, NPC leads the hero to the place - a guide, a step 4 of the second wave ([npc-tools.md](npc-tools.md#done-conductor)).

Perception says place instead of a dot: You are "in the tower of Xardas, under the roof. You read at the book counter,"for a fast model, "You are in Xardas's tower, indoors.". If the point is not in the directory (another world), the name of the point remains.

### Memory of what you saw (step 6)

Made 2026-10-13, protocol v12. Code: [sightings.py](../server/src/gothic_ai/sightings.py).

**What's remembered.** Perception says that NPC sees now, and here it remains what it saw.
- **Meeting** — who did NPC see without interruption; 10 no game minutes are visible - the meeting is over. In it: when, in what places on the directory, what a person was dressed in, and the noticeable - weapons naked, blood, fight, body.
- **Whoa.** The hero is anyone who has seen him: the name of the stranger does not know, but the face recognizes. And names that I know. Strangers and beasts - no.
- **Where it's stored.**  NPC events in the memory of the save branch (`seen` in [memory.py](../server/src/gothic_ai/memory.py)): the boot returns exactly what NPC saw before saving. Recording – at the beginning of the meeting, once in 15 game minutes while it lasts, and at the end of the game.
- **Wherefore.** The bridge sends NPC views around the hero once a second, now with game time and the closest point of everyone seen. Faraway NPC they don’t remember: their world is facts.

**The conversational model** get-in:

```
Что ты видел сам, своими глазами (не с чужих слов):
Героя (имени его ты не знаешь, но в лицо узнаёшь):
- В1: сейчас — на пастбище у входа на ферму Лобарта; без доспеха.
- В2: сегодня 08:00, около часа назад — на пастбище у входа на ферму Лобарта; без доспеха.
Знакомых, последний раз:
- Хильда — сегодня 07:55, около часа назад — во дворе фермы Лобарта.
```

Time: Just "that, about"an "hour ago,"yesterday, "evening". `recall` finds meetings by name or place.

**Lies caught from memory.**  `catch_lie{said, seen}`: NPC reveals what it saw. Code checks both halves:
- the meeting is a number from What "did you see yourself?";
- he said it, and the words are in his last words.

Next, as with the convicted lie about the assignment (`quests.caught`): NPC remembers, no longer believes in the word, alert, people around hear. The director and the rumour recount it with the hero’s "words: I told him "‘I was in town all morning’,"which is not true".

**`check_claim` real-eye.** "You have before" your eyes and the rules that find lies, used to be considered in distance: 20 m, even behind the wall.  `story_state` and `story_world` now say if NPC sees target with engine vision.
- Target behind the wall in 10 m: "You can't see from here: you can go and see for yourself".
- When NPC turns to its target, what it sees decides vision.
- While the test is underway, `check_claim` is not offered. Repeated call is rejected: "Discarded: you're already going to see yourself." Second hike doesn't cancel the first one; after the check-up is completed, the tool is available again.
- The goal and return is given by 120 s; the server is waiting for a response to 130. The emphasis is replanned inside the radius until the target is visible to the free beam.

**Verified:** `SAVE=… SCENARIO=seen scripts/e2e.sh` — 10 from 10.
- **8:00, Lobart sees a hero:** "pasture at the entrance to Lobart's farm; armorless".
- **In town** bryan, Pablo and Torben: on the "main street of the lower quarter". Garad doesn't see it in the anvil - it works.
- **An hour later** the hero tells Lobart, "I was in town all morning". Lobart catches him at a meeting "about an hour ago": fact, hearing, alertness, no longer believes the word.
- **Conservation and loading:** meeting-place.
- **Vision `story_state`** it matches the NPC view: three in plain sight - visible, three near out of sight - no.
- **Living model** (`LLM=chatgpt`) he told me, "Don’t try to fool me, boy! An hour ago I saw you here in the pasture, without armor. So you didn't spend all morning in town.'" And called `catch_lie` with a literal quote from the hero.

Not included: notables do not become a fact of chronicle for others ("saw the hero kill") - witnesses learn about this through perceptions of the game (M5b) and rumors.

## Track and reproduction

[trace.py](../server/src/gothic_ai/trace.py) writes each move with one JSON line in `<data>/traces/<дата>.jsonl`: reason, snapshot, steps (query, response, calls and their results, time to the first token, token consumption) and the result. Instructions of the person are written once on the file.

Fast circuit solutions are written with `reflex` records, shadow ones too: state, options, choice, confidence, applied or not. It's a raw material for further education (M5d).

```bash
cd server && uv run gothic-ai replay --llm chatgpt
```

The last move from the fresh track is run again on another model or with today's persona (`--persona-now`). Recorded results of calls are substituted.

The first words of Gemma are repeated separately `gothic-ai replay-first-words <traces.jsonl> --runs 1 --npc BDT_1013_BANDIT_L`. The hint can be replaced by `--hint-file`, the temperature is through `--temperature`the results are saved through `--out`; [how the request is collected and the results read](#face).

`--after-step 1` leaves the first recorded step (words and results of tools) and starts the model with the second one: this is how you can check the response to a particular failure. Added to the rejection is today's rule on spoken words; the speed limit is three steps. JSON-the result saves the original words and the false refusal to check the conditions of the run.

To stop, replay takes into account the text of the model; the first words of Gemma are added only to the quotation. From the events `first_words` it's just taken `outcome: said` or old events without `outcome`; `words` contains the said part, in the absence of this field is used `text`.

The speech is common with dialogue processing `TurnState`: mood tags, filter service text, partitioning into lines and `strip_said`. The state of the beginning of the line is stored between steps, so the deleted repeat or service text does not fall into the reminder of what has already been said.

## Verified (2026-10-11)

- **Autotests:** 113, including:
  - the model will return in the same way;
  - limit 3 step;
  - body reacts before words;
  - run-off;
  - budget;
  - rule-of-war;
  - intent loading.
- **Game, `SAVE=… SCENARIO=m5 scripts/e2e.sh`: 7 from 7, with decider plug and with live decider:**
  - failure due to a non-existent scroll corrected in the same course for a 2 call;
  - potion given after line;
  - `follow_hero` → he's coming after the hero, `keep_routine` stops;
  - body reaction, then words.
- **Regression:** m0 7/7, m2 11/11, m4 10/10.
- **Live decider on chat-NPC** answered for 31–100 ms, but with low confidence: gesture 0,21–0,41, reaction to wolf 0,36. Nothing applied, everything is recorded on the track.
- **Alive `gpt-6.1-sol`** on a fake game, the first 3–4 token with:
  - I gave the potion through `give_item`;
  - I honestly said there was no scroll without a call;
  -  `recall` remembered the name of the hero and brother, which the summary is silent;
  - the wolf answered with words and `set_intent{fight}`.
  
  This run found and corrected three errors:
  - snoop `recall`;
  -  agenda overwriting incident;
  - the targets of the incident were not removed.
