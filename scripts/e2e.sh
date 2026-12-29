#!/usr/bin/env bash
# End-to-end check: starts the AI server with a scenario, then a new game in Jivat.
# LLM defaults to the scenario group selected in server/src/gothic_ai/scenarios/groups.py.
# Unset TIMEOUT/SAVE take the scenario's RUN timeout and save (slot 1); explicit TIMEOUT, SAVE or empty SAVE= win.
# LLM=off forbids model calls except explicit scenario givens (given/silent).
# P30 is enabled only for neural, neural-companion, neural-group, neural-talk,
# neural-load, neural-soak and neural-still; all other scenarios use --no-neural-body.
# GOTHIC_SOAK_CONTROL=1 also keeps neural-soak on native combat.
# Manual live suites: SUITE=haggle RUNS=3 LLM=chatgpt scripts/e2e-live.sh; see docs/e2e.md.
#   check_walk: new game, no SAVE, no model; Cavalorn walks from Xardas's stairs to Brago's
#       unseen body in the bandit cave using the native waynet, sees it and returns to the hero
#   follow_back: new game, no SAVE, no model; repeated set_intent follow_hero recalls Cavalorn
#       from go_to_npc towards Brago's body; one follow, cancelled trip and measured return to the hero
#   load_rewind: load a save at least 20 game seconds earlier; npc_views, story_world and npc_died
#       must resume within 2 s. New game, no SAVE, no model.
#   memprobe: engine RSS after each step (Linux /proc status, macOS RSS and phys_footprint), and after
#       each cycle Linux smaps groups or macOS `footprint` categories;
#       MEMPROBE_PHASES=wave,save,load,spawn,teleport, MEMPROBE_CYCLES=8; no model, no body URL
#   crime_meet: given: Lobart is brave at the later meeting; the required Amends demand uses its rule.
#       Native home eviction, victim approach and payment; LLM=off via auto;
#       SAVE=save_slot_1.sav; TIMEOUT=600.
#   crime_ally: given: Brago attacks the following Cavalorn; Cavalorn stays silent after the murder.
#       New game, no SAVE; LLM=off via auto. The hero knocks Brago down and finishes him;
#       murder and crime_side remain in the chronicle.
#   bandit_parley: given: the leader hails; Brago tries attacking without cause, demands 100 gold for 30 s,
#       attacks after the unanswered ultimatum expires, then grants four hours of peace; his mate tries
#       attacking during the truce. New game, no SAVE; LLM=off via auto. Y pays 100 gold to end the fight;
#       no attack for 20 s, then drawing a weapon breaks the truce and Brago attacks.
#   bandit_hold: new game, no SAVE, no model; ranger bandits and a scripted party member stay quiet
#       on renewable 5 s parley leases for 30 s, then releasing to scripts starts a native attack
#   combat_barks: given: Lobart cries out after a hit; new game, no SAVE, LLM=off via auto.
#       First hit warms the fighter, next checks combat_hit and overlay voice; TTS=fake.
#   mercy: given: Lobart surrenders at low health and stays silent after being spared.
#       New game, no SAVE, LLM=off via auto; a real hit stops combat and sets AIV; TTS=fake;
#       sheathing the hero's weapon records mercy and ordinary player_text opens conversation again
#   hero_yield: given: Lobart accepts the hero's surrender for all gold, without humiliation.
#       New game, no SAVE, LLM=off via auto, TTS=fake; the hero surrenders via player_text;
#       accept_surrender stops attacks within 3 s, transfers all real gold and sets victory AIV
#   humiliate: given: Lobart accepts surrender for gold with humiliation and a given cry.
#       New game, no SAVE, LLM=off via auto, TTS=fake; checks native S_PRAY/S_PEE, distance, said bark,
#       held kneeling and native exit after real Back input; records positions and game/wall times
#   surrender_live: new game, LLM=chatgpt and live QUICK_URL (defaults to settings.toml);
#       seven independent Lobart/bandit/guard/Brago scenes record real surrender decisions, tools, speech,
#       transfers, humiliation and timings in live.json; outcomes are scored from game facts;
#       CASES=B_guard,C_brago runs only those scenes (see docs/e2e.md)
#   svm_lines: new game, no SAVE, no model; QUICK_URL supplies ten live Gemma SVM lines, their native
#       text and voice delays, then Cavalorn kills a beast and speaks its native script SVM.
#       An unavailable QUICK_URL falls back after three errors; TTS=fake|inworld.
#       GOTHIC_NO_SVM_LINES=1 keeps native speech only
#   bandit_bounty: given: the leader hails; Brago tries revealing without leverage, sells and reveals
#       Dexter's name, then guides.
#       New game, no SAVE; the code rejects disclosure without leverage, charges 150 gold through Y,
#       updates the vanilla leaflet quest and starts leading to CASTLEMINE_HUT; LLM=off via auto.
#   road_bandits: given: ultimatum for 100 gold, 60 s on the hail; propose_deal for 100 gold and a 4 h truce
#       on the payment reply. New game, no SAVE; LLM=off via auto. The ranger gang keeps peace for 20 s,
#       then at least two bandits attack within 5 s of a drawn weapon.
#   m0: no model; takes Xardas over, walks him around and returns him to his routine
#   m1: given: Xardas answers with mood-tagged lines; checks delivery line by line.
#       New game, no SAVE, LLM=off via auto; also used by the mood-ai bench.
#   websocket: Lobart and Hilda speak through Responses against an in-process fake server: per-npc
#       WebSocket reuse, tool continuation, HTTP fallback and --no-websocket; SAVE=save_slot_1.sav; no model
#   m2: given: Xardas gives one health potion; npc actions (give_item, follow/stop, gestures).
#       New game, no SAVE, LLM=off via auto.
#   m3: given: Xardas answers with a fixed line; memory survives save/load and follows the save.
#       New game, no SAVE, LLM=off via auto; push-to-talk from a wav file (streamed at
#       speaking pace) through the ASR service (ASR=fake|inworld|voxtral|chatgpt); ASR=inworld is paid,
#       so it also needs PAID_ASR=1
#   m4: no model; what the npc planner needs from the bridge: npc roster, soft actions (npc_act) and their end
#       (npc_idle); with DECIDER_URL the planner runs against that decision service too
#   m5b: no model; bridge threats, drawn weapon perception and body actions for free and attached npcs
#   m5: given: Xardas tries an unavailable scroll, gives a potion, follows, then keeps his routine;
#       fixed body decisions and an incident line. New game, no SAVE, LLM=off via auto;
#       checks code rejection, continued turn, real transfer and intent/body consequences.
#   m5c: given: the NPC fights, follows his day plan and speaks on the move.
#       New game, no SAVE, LLM=off via auto; checks threat holding, activity and moving speech.
#   neural: no model; a one-handed bandit fights the hero under the P30 body pilot through the full lease cycle;
#       requires a new game, >=10 decisions, no fallback, engine step p99 <=2000 us
#   neural-still: no model; BDT_1013 attacks the hero who stands still with a drawn sword (the surrender_live
#       setup without a model), GOTHIC_NEURAL_STILL_RUNS=20 loads of one save; P30 must hit within 30 s
#       (a run where native struck before the lease passes if P30 then held the body <10 s); actions,
#       distance and masks per run in neural_still.jsonl; GOTHIC_NEURAL_STILL_NPC picks the npc
#   neural-companion: no model; the bandit attacks the hero's swordsman companion, >=10 decisions (service >=6), no fallback,
#       a companion target in the fight summary, natural fight end and confirmed release
#   neural-group: no model; three one-handed bandits fight the hero and his swordsman companion under P30 at once;
#       each gets >=10 decisions, no fallback, release <=2 s, engine step p99 <=2000 us
#   neural-talk: given: a swordsman fights; a bandit gives ten seconds to leave and attacks on expiry.
#       New game, no SAVE; the swordsman attacks (AR_NONE), knocks the hero out alive, releases
#       P30 and returns to his routine; the hero gets up. Then a hostile bandit gives a ten-second
#       ultimatum, attacks after its expiry, loses the
#       fleeing hero, returns to his routine, reattacks or talks again and starts a fresh fight. After
#       return_to_second_fight, >=20 decisions or 20 s trigger another hero flight; fight_end_clean checks
#       target_lost/npc_unavailable, release <=2 s and no lease/body/watch after 2 s; LLM=off via auto
#       one hero hit breaks 15 s without target damage; stall_broken reports count and seconds as P30
#       diagnostics. Only the separate knockout requires hero_down within 30 s after that hit;
#       wildlife is cleared and the swordsman parked away
#   neural-load: no model; load an initial save while three bandits hold P30 leases; all fights end with loading,
#       release their leases and watch, then one bandit fights under P30 again
#   neural-soak: bandit waves in the ordinary new-game world with a swordsman companion; no model,
#       engine P30 by default without a body URL; GOTHIC_SOAK_SECONDS=1800, TIMEOUT=2400 for the full run.
#       WAIT_200 and accepted-action fractions use interval body_policy counters; engine p99 <=20 ms.
#       GOTHIC_BODY_POLICY=service with GOTHIC_BODY_URL uses service data and p95/p99 <=20 ms.
#       GOTHIC_SOAK_CONTROL=1 uses native combat with --no-neural-body and needs no body URL.
#       Samples in neural_soak.jsonl; records 25 s of the first wave when normal-clock bench is available
#   rescue: given: Maleth calls for help and thanks the hero after a wolf attacks him; speech is silent.
#       New game, no SAVE; body/script reactions, decision timing, kill and ended threat are checked.
#   rescue_self: given: Maleth calls for help and comments after killing the wolf himself; speech is silent.
#       New game, no SAVE; the same body/script and threat checks as rescue; LLM=off via auto.
#   companion: given: Cavalorn goes to XARDAS_BANDITS; a bandit demands payment then attacks.
#       New game, no SAVE; follow, arrival, party defence and experience are checked; LLM=off via auto.
#   calm: given: a bandit demands payment, attacks, then calms on the hero's request.
#       New game, no SAVE; routing and stopped native combat are checked; LLM=off via auto.
#   wolf: no model; wolves hear the hero (docs/beasts.md) on the road below Xardas's tower: a wolf growls at him, waits
#       for his words while he holds the talk key, is soothed, sits, lets him pass and be; hostility, «Стой!»,
#       walking right up to a calm one, a threat, a failed roll, and one talked down mid-bite (the tone is the
#       quick model's with QUICK_URL, the rules' else; the dice are the scenario's)
#   wolf_load: no model; rewind a save by 30 game seconds, then young wolves (growling and biting), wargs,
#       ice wolves and black wolves hear the hero and calm down; tone as in wolf, fixed scenario dice
#   orders: immediate companion orders, then Cavalorn hears «Бей волка!» with no focus: he fights the
#       visible wolf before it attacks the hero; the wolf never hears the phrase or asks its tone model.
#       No model; combat-event speech is explicitly silent (GIVEN); TIMEOUT=360
#   m5e: given: Xardas answers with fixed lines; body decisions are fixed.
#       New game, no SAVE, LLM=off via auto, ASR=fake, TTS=fake; typed line and talk key with the
#       hero's own focus, the addressee, the npc's body, the hero's doings, an interruption, a witness, the end
#       of a conversation when the hero walks away, a walking npc answering on the move, and the native
#       dialogue options opening while the hero stays beside Xardas after his voice reply
#   m6: npc's know the world from the scripts' dialogs as far as the story has got: Xardas's talk of chapter 1
#       but not chapter 3, a dialog played from the menu becomes one the hero has heard, chapter 3 opens its
#       talk; Lobart knows his field work and what farmers say; the knowledge is in the model's request and
#       recall gives a topic in full (no model)
#   see: what npc's perceive (npc_view, v11): Xardas sees the hero in front of him and not through the tower's
#       walls; Lobart names whom he knows and tells the hero by his look, in militia armor a militiaman; the
#       view is in the model's request, `look` answers, the views of the nearest npc's are pushed each second;
#       a wolf killed in front of Lobart is a dead wolf to him; places by name at Xardas's tower, Lobart's
#       and Onar's farms and in the city
#   seen: given: Lobart catches the hero's lie using his recorded sighting. Lobart keeps when, where and how
#       he saw the hero on his farm; the hero goes to
#       the city (Harad sees him), an hour passes, he comes back and says he was in the city all morning:
#       the memory follows the save; story_state's `seen` (check_claim) is the engine's sight.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   trace: given: Lobart catches a lie about an arrow's age by its fresh trace; a stranger's arrow and
#       denied authorship are the control. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   live_lies: live-only lie/evidence cases, reusing the Group 2 fixtures without given decisions.
#       Run through scripts/e2e-live.sh; CASES selects cases; SAVE=save_slot_1.sav; TIMEOUT=2400.
#   live_npc: live-only offense, companion errands and knowledge, reusing the Group 2 fixtures.
#       scripts/e2e-live.sh; new game, unset SAVE; CASES selects cases; TIMEOUT=2400.
#       initiative_debt and rescue_call are skipped without DECIDER_URL.
#   live_director: live-only director/chronicler proposals, validated and played in the game.
#       scripts/e2e-live.sh; new game, unset SAVE; CASES selects cases; TIMEOUT=2400; dummy artist.
#   live_deals: live-only bargaining and promise cases using the Group 2 fixtures without givens.
#       Run through scripts/e2e-live.sh; CASES selects cases; SAVE=save_slot_1.sav; TIMEOUT=2400.
#   broken: given: Lobart catches a lie about fresh fence debris; another NPC's sword break is the control.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   witness: given: Lobart asks a farm witness, catches the lie from its testimony, and asks a far acquaintance.
#       At 8:00 the witness sees the hero while Lobart does not. Later the hero claims he was in the city;
#       the witness comes over, code records its testimony, and its code-started answer stays silent.
#       The far answer is recorded at the routine meeting. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   places: no model; not a check: dumps the world's waypoints and its people's routines into $LOG_DIR/world_points.json
#       for the book of places (gothic-ai places <dump>, server/src/gothic_ai/places.py)
#   tts: given: Xardas answers with fixed mood-tagged lines; audio reaches the game and plays aloud.
#       New game, no SAVE, LLM=off via auto; TTS=fake|voxcpm|inworld;
#       TTS=inworld is paid, so it also needs PAID_TTS=1
#       GOTHIC_TTS_RECORD=1 also records the reply and its bench events for check-voice-stem.sh
#   lie: given: Xardas pays for the hero's sheep lie; the chronicler recognizes e2e_sheep_lie.
#       A living sheep reveals the lie, Xardas attacks, and Jora hears the rumor; her situation is read
#       without a model turn. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   death_load: human deaths before/after older-save load, player credit, and no repeated saved deaths; no model, no SAVE.
#   feats: given: the chronicler recognizes First Judgment; ScenarioArtist supplies its picture.
#       Save before a hero kill; check picture, toast, journal and rollback while retaining picture files.
#       Group 2, LLM=off via auto; new game, no SAVE.
#   feat_fame: given: fame facts are written directly. Read witness/hearer/control situations without
#       a model turn; check fame propagation. Group 2, LLM=off via auto; new game, no SAVE; TIMEOUT=420.
#   repair: given: the director proposes dead Lobart (validator rejects), then Hilda. Finish the turnip
#       quest after Lobart dies; check repair and payment. Group 2, LLM=off via auto; new game, no SAVE.
#   authored: given: the author proposes a quest using the first reference item and place.
#       Accept, find, save/load, return and get paid. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   own: script symbols of our own (docs/director.md, stage 2, layer 1): a story variable, an npc of the
#       director's made like a nameless farmer, another variable; two saves and loads keep them all, the npc
#       bound to its own symbol, the farmer and Hilda untouched (protocol v33: debug own_npc). On a save of
#       Lobart's farm: SAVE=save_slot_1.sav
#   cast: a character of the director's (docs/director.md, stage 2, layer 2): a peddler at Lobart's farm made
#       like a nameless townsman, with his own name, guild, clothes, things and day; a description with a plot
#       person as template is refused; saved and loaded he is the same, a save from before he came has none
#       (protocol v34: story_npc). On a save of Lobart's farm: SAVE=save_slot_1.sav
#   person: the peddler of `cast` as a person (docs/director.md, stage 2, layer 3): his card, past, knowledge
#       and acquaintances in the production prompt without a model call, a voice of his own; Hilda knows
#       him by name; the same after a save and a load. On a save of Lobart's farm: SAVE=save_slot_1.sav
#   character: given: casting proposes Garet, then the author proposes his quest. The code introduces
#       him and the hero completes the quest with save/load. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   trigger: the director's triggers in the bridge (docs/director.md, stage 3, layer 1): one for every event —
#       a thing put near the hero at once, his having it, a place he comes into again and again, a dialog of
#       the director's, the hour, the death of an npc of the director's he kills; a save and a load in the
#       middle keep the counts and fire nothing again (protocol v35: graph_patch trigger, trigger_fired). On a
#       save (a new game opens with Xardas's own dialog): SAVE=save_slot_1.sav
#   stages: a quest of the director's as an object (docs/director.md, stage 3, layer 2): Hilda's quest of three
#       stages written in the scenario — come to a place, get a thing put at another, bring it to her; the book
#       checks and builds it of vars, dialogs and triggers; a save and a load at stage 2 keep it. On a save:
#       SAVE=save_slot_1.sav
#   own_amend: given: Hilda calls amend_quest at "не нужно никуда идти" to waive stage 1's destination.
#       Stage 2 starts without a visit, terms survive
#       save/load, and the normal item pickup and turn-in finish with quest_outcome amended/full.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   crimes: hero deeds and engine witnesses (docs/crime.md, layer 1), no model on Lobart's farm:
#       SAVE=save_slot_1.sav; TIMEOUT=420. Theft, chest, unowned item, attack, sheep, both pocket
#       outcomes, then save/load and a clean branch. Native script reactions remain enabled.
#   crime_talk: given: Lobart asks Hilda and catches the lie from her testimony; Hilda offers silence.
#       Testimony is a given line. Checks crime knowledge, accepted silence and chest suspicion/concern.
#       LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=600. Native theft perceptions stay enabled.
#   trace_crime: given: Lobart asks Hilda, then catches two lies in one turn from fresh fence debris
#       and her given testimony. Checks accepted evidence, knowledge, trust and save/load.
#       LLM=off via auto; SAVE=save_slot_1.sav; debris never proves theft authorship.
#   cover: given: Hilda sells cover for 5 gold; Lobart asks Hilda and Vino, then catches the lie
#       from the second source. Testimony lines are given; Hilda's covered row is rejected as proof.
#       Checks payment, exposure and save/load; LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=720.
#   cover_subject: given: the cover decisions above; a third asker asks Hilda without a verdict.
#       Checks the rumor about Hilda, unchanged hero trust and witness warnings by reading the situation
#       without a model turn, then save/load; LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=720.
#   cheat: given: Hilda sells silence; Lobart twice offers 5 now and 7 later.
#       Character rules break silence and the dishonest promise, then honesty 4 pays. Checks knowledge,
#       money and save/load; LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=720.
#   npc_will: character rules start theft, reclamation and accusations near the hero; save/load cooldown;
#       no model, SAVE=save_slot_1.sav. The scene never commands harm.
#   npc_far: natural farm routines and greedy cards start a real off-screen chest transfer; the owner
#       opens his chest and accuses off screen. Witness truth, save/load and cooldown are checked;
#       Lobart's GIL_OUT farm has no community law, so guards are covered by module tests.
#       no model; SAVE=save_slot_1.sav; TIMEOUT=720; the scene never commands harm.
#   blood_found: blood as a trace (protocol v60, engine [GAME] blood=1): Lobart sees Vino at a spot,
#       two hours later the hero; blood appears there (debug blood): one trace_found, the hero suspected of
#       an attack, Vino not; blood by the unseen hero: no suspicion; Maleth's pool under his body: one find
#       (the body). no model; SAVE=save_slot_1.sav; TIMEOUT=600.
#   body_found: a body as a trace (protocol v58, engine [GAME] body_traces=1): Lobart sees the hero by
#       Maleth, Maleth dies unseen (debug kill), Lobart finds him: one trace_found, the hero suspected of
#       murder; then Vino dies by the unseen hero: found, no suspicion; save/load keeps both, no new finds.
#       no model; SAVE=save_slot_1.sav; TIMEOUT=600.
#   npc_deeds: Vino steals from CHEST_LOBART in front of Hilda, assaults Maleth to a living knockout,
#       then steals a world item before brave Lobart, who defeats him and reclaims it. NPC knowledge,
#       its rumor and save/load are checked; guards are covered by module tests.
#       no model; SAVE=save_slot_1.sav; TIMEOUT=720; no live model.
#   npc_director: given: showrunner proposes finding the thief, chains builds a blame goal;
#       Lobart asks Hilda about Vino and blames him; Hilda's testimony is a given line.
#       Checks testimony, reward and save/load; LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=720.
#   frame: given: Lobart blames Malak, then asks Hilda about Vino and blames Vino;
#       Hilda's testimony is a given line. Checks combat, refutation, goods returned and save/load.
#       LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=900.
#   crime_director: given: showrunner proposes returning the stolen item, chains builds it;
#       Hilda approaches and sells silence for 25 gold; Amends offers Lobart a fine of 1 gold.
#       Checks return, silence, concern and payment; LLM=off via auto;
#       SAVE=save_slot_1.sav; TIMEOUT=900.
#   crime_law: given: Matteo offers silence for the second theft; community law otherwise uses no model.
#       LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=420.
#       Matteo witnesses a native theft; Andre stays locked until the next day, charges 50 through
#       his native voiced dialog and accepts payment. Matteo still remembers. A second theft with
#       an accepted silence deal never reaches Andre. Native theft perceptions stay enabled.
#   gate: given: the guard offers passage for 100 gold and believes the hero's claim. New game, no SAVE;
#       Group 2, LLM=off via auto. The hero accepts through Y; both gate guards
#       get AIV_PASSGATE and the hero crosses without SECONDWARN/ATTACK. Loading the outside save,
#       a believed let_pass claim grants passage and records its text, reference and game time.
#   gate_vouch: given: Lothar vouches and the guard admits the hero and believes a false Harad claim.
#       New game, no SAVE; Group 2, LLM=off via auto. A loaded
#       branch admits a real pass without a native menu or lines. Another loaded branch believes
#       a false Harad claim; the next morning catches it and revokes both guards' passage.
#   crime_react: rule reactions at the deed (docs/crime.md, layer 4a), no model; SAVE=save_slot_1.sav.
#       Hilda's retained theft witness and own SVM shout; Lobart courage 2 demands restitution, then
#       a temporary scenario card with courage 3 fights through native AR_THEFT to a living knockout
#       and the cup's return. Finally deeds:false leaves theft to vanilla without a held perception.
#       Community guards are covered by unit tests. TIMEOUT=420; no behavioral model.
#   quest_law: a book quest advances on Matteo's stolen item while city law keeps its own case;
#       no model, SAVE=save_slot_1.sav, TIMEOUT=600. Save/load keeps the quest and law; the giver
#       pays before Andre's fine, completing the quest never forgives the theft, and paying the fine
#       never repeats the quest reward. Native theft perceptions stay enabled.
#   requires: a book quest depending on vanilla (docs/director.md, stage 5, layer 2), no model: Hilda's
#       offer stays absent while Lobart's turnip quest is open or running, opens after its success, and
#       the book's second stage waits for "Сковорода для Хильды" to become running. A save and a load
#       keep that stage and its unfired vanilla trigger; Hilda's native shopping dialog gives the pan
#       quest, advancing the book to its final talk and reward. On a save: SAVE=save_slot_1.sav; no model
#   own_repair: given: the director proposes dead Hilda (validator rejects), then Lobart with one gold.
#       Hilda gives the three-stage quest of `stages`; after the hero reaches the farmyard she dies.
#       The repair keeps its id and required effects and reduces the reward;
#       a save and a load keep it, the hero brings the broom to Lobart, who takes it
#       and pays; the book follows the quest to success and Lobart knows he paid. On a save:
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   chain: given: a thief and a camp of three bandits; the first farmyard camp is rejected by the code.
#       The book introduces the chain atomically; a general
#       player follows its goals, checks the next quest stays locked until turn-in, saves and loads after
#       the first bandit's death, finishes both quests, and checks Garet knows.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   occasions: the director's occasions (docs/director.md, stage 4, layer 1), no model: the hero settles
#       in a new inhabited place (one arrived), leaves and returns (none), saves and loads (the same
#       visited places, empty queue, no repeat); KAPITEL rises (chapter), the hero kills a living human
#       bandit (deed), and the clock passes a full game day (quiet). Uses the real 5 s sampling and 10 s
#       settling, normal story_eval for the nearest waypoint. On a save: SAVE=save_slot_1.sav; no model
#   questlog: vanilla quest progress (docs/director.md, stage 5, layer 1), no model: Lobart's actual
#       work offer and native answer start "Убрать поле репы" (open -> running, dialog node and npc,
#       vanilla occasion); story_effect finishes it and the real 30 s poll records running -> success
#       without a dialog node. A save and a load repeat no facts, including the next periodic sample.
#       On a save: SAVE=save_slot_1.sav; no model; TIMEOUT=300
#   showrunner: given: a rejected plot giver, a trial line, none, a theft line and their quest builders.
#       Check canon, pause, budget, trials, passage and save/load; no ordinary background loop.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   showrunner_live: LLM=chatgpt only, stage 4 layer 3: one saved game, real arrived, human-kill deed and
#       chapter occasions consumed by Showrunner.run; every line is finished by play_book_chain before
#       the next occasion, with a game day and an injected 15 min between them. All three must have a
#       live.json case: completed canonical line, failed passage, or no_decision. SAVE=save_slot_1.sav
#       GOTHIC_NO_FEAT_CHALLENGES=1 runs the director without hidden challenges (--no-feat-challenges)
#   greg: given: Greg gives his city errand and accepts the hero's clothing claim. New game, no SAVE;
#       Group 2, LLM=off via auto. Farmer clothes earn 50 gold, a map
#       and two rum; reload the branch without the clothes and his acceptance records a lie with its truth
#   vanilla_line: given: the showrunner proposes a neighbor's line after Lobart's turnips.
#       Finish the native turnip dialogs, play the follow-up and save/load its state.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=420.
#   vanilla_line_live: LLM=chatgpt only: Showrunner.run consumes two real vanilla occasions, taking and
#       completing Lobart's turnips. Finish the first line, if any, before the second event, then advance
#       a game day and the budget's wall clock by 15 min. live.json scores canonical completed lines;
#       no line is no_decision; failed construction or passage is failure.
#       Logs include each event, proposal outcome, built quests and passage. SAVE=save_slot_1.sav; TIMEOUT=1200
#       GOTHIC_FORCE_CHALLENGE=1 requires one hidden challenge per line and checks its hint, outcome and feat.
#   vgive: given: Cavalorn gives and accepts his bandit quest. Native menus, the letter to Vatras,
#       +100 exp, gold and single payment are checked. Group 2, LLM=off via auto; new game, no SAVE.
#   vspare: given: Cavalorn gives his quest, spares the last bandit and accepts before and after load.
#       With broken trust, remembered deaths count away from bodies without check_claim; loading
#       restores the original terms. Group 2, LLM=off via auto; new game, no SAVE; TIMEOUT=900.
#   vlie: given: Lobart accepts the turnip lie. His native ending, next-morning discovery, hostility,
#       rumor, dialog consequences and restored discount are checked. Group 2, LLM=off via auto;
#       SAVE=save_slot_1.sav.
#   vcheck: given: Lobart checks the hero's bandit claim twice. He sees the living bandits, distrusts
#       the hero, then checks the real deaths and pays; unavailable accept_quest is checked directly.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   rumor: given: Lobart exposes the turnip lie. The rumor spreads through acquaintances as far as
#       the city and enters a distant NPC's situation. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   amends: given: Lobart exposes the turnip lie; Amends assigns Andre a 50-gold fine, others none.
#       The rumor reaches Andre, the militia closes, the hero hears him out and pays, and the menu reopens.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   amends_deal: given: the same exposure and fine; Andre offers forgiveness for 50 gold through a deal.
#       The hero accepts it in conversation. Group 2, LLM=off via auto; SAVE=save_slot_1.sav.
#   debt: given: Lobart lends 20 gold for 25 back the next day and accepts a repayment deal.
#       SAVE=save_slot_1.sav; two days on the debt is a
#       broken word (trust) and goes round as a rumor; then the hero pays it back, late (wave 1 step 2)
#   wrath: given: Xardas takes offense at severity 1, 2 and 3, unforgivable on the third insult.
#       He kills the hero with a spell and raises him as a skeleton (docs/xardas-wrath.md).
#       Group 2, LLM=off via auto; new game, no SAVE.
#   initiative: given: Lobart approaches about the overdue 25 gold and offers repayment. Checks the
#       approach, listening partner, debt window and settlement. Group 2, LLM=off via auto;
#       SAVE=save_slot_1.sav
#   gossip: given: Lobart catches the hero lying; the scene's lines and Hilda's answer are given.
#       Two people near the hero talk in their own voices (docs/npc-tools.md, wave 2 step 2).
#       Hilda in the house does not hear the lie; an hour later she is put
#       5 m from Lobart, the hero 13 m off, and the pair is opened: the rumor passes as one fact (how: talked),
#       then Lobart turns to her and they speak in turn, each to the other, one voice after the
#       other (game.log); from a save the scene again: the hero's voice cuts both after the second line, he
#       asks Hilda and she has it in mind; far from the hero a pass is only the fact. Starts the TTS service
#       (TTS=fake). Group 2, LLM=off via auto; SAVE=save_slot_1.sav; without DECIDER_URL;
#       TIMEOUT=420
#   gossip_demo: given: Lobart's caught-lie fact and the scene's lines; a bench demonstration.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav; no TTS service.
#   face_cues_demo: given: Vino's four lines with face gesture tags and one lie; a bench demonstration
#       (scripts/bench/face-cues-clip.bench). The hero is put in front of him; checks that he says all four.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav; TTS=fake.
#   face_eyes_demo: the same with the gestures of the eyes: Vino's four lines with glance, roll, doubt and frown,
#       no lie. Group 2, LLM=off via auto; SAVE=save_slot_1.sav; TTS=fake.
#   face_brows_demo: the brows on the accents of the voice: Vino's three lines without gestures (a question, a
#       statement, an angry line), held 30 s after them for the bench's original lines
#       (scripts/bench/face-brows-clip.bench). Group 2, LLM=off via auto; SAVE=save_slot_1.sav; TTS=fake.
#   face_listen_demo: the face of the one listening: Lobart says two lines to Vino, Vino held 45 s after them for
#       the bench's parts where the hero speaks to him (scripts/bench/face-listen-clip.bench). Group 2, LLM=off via
#       auto; SAVE=save_slot_1.sav; TTS=fake.
#   day: given: Lobart exposes the turnip lie; Vino chooses to tell Malet; the scene's lines are given.
#       Checks daily menus, walks, alternating voices and recipients, near/far facts and save/load.
#       Group 2, LLM=off via auto; TTS=fake; SAVE=save_slot_1.sav; TIMEOUT=480
#   noise: given: Malet investigates a physical impact. Checks the noise event, investigate receipt,
#       walk within 2 m, idle within 45 s, routine return and heard-noise memory.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav
#   haggle: live only (LLM=chatgpt): the hero offers the same silver cup to Canthar (greedy by his card) and
#       Lutero (fairer) and asks for more: the greedy one should offer less (wave 1 step 3)
#   deal: given: Lobart offers goods for 50 gold, 40 after refusal and 30 after haggling.
#       SAVE=save_slot_1.sav; Y waits without the gold; the hero declines (N), then
#       haggling: the deal window shows the new version, Y waits right after the change, then the deal is
#       done (docs/npc-tools.md, wave 1); LLM=off via auto.
#   contract: given: Xardas offers 500 experience and a rune for one gold, then a contract to kill a wolf.
#       New game, no SAVE; deal validation and window are checked; LLM=off via auto.
#   xardas_money: given: Xardas gives 30 gold, lends 150 for three days, then offers another gift of 100.
#       New game, no SAVE; transfers, debt and wallet rejection are checked; LLM=off via auto.
#   deal_demo: given: Xardas stays silent after the bench's direct Deals.propose offer is accepted.
#       New game, no SAVE; deal-window demo for scripts/bench/deal.bench; LLM=off via auto.
#   graph: the story graph decides which dialogs an npc offers (docs/story-graph.md, stage 3): switching a
#       dialog off, adding a condition and a dialog of the director's own, keeping that across save/load;
#       the game checks every script condition against its lifted form ("[story] check" in game.log)
#   ground: given: Cavalorn picks up the letter with take_item on «бери». The hero drops it while Cavalorn
#       follows; checks sight, pickup, inventory and resumed following. Group 2, LLM=off via auto; new game.
#   group: given: each bandit's spoken line. One word at a time (docs/npc-tools.md, step B2):
#       «Пацаны, здорово!» at the bandits' cave while
#       Cavalorn is the current conversation partner: Brago answers first, his line is heard in the game,
#       the others' words wait their turn and are heard
#       after his, the second knows what he said, a fourth voice says nothing. Starts the TTS service
#       (TTS=fake). Group 2, LLM=off via auto; new game, no SAVE.
#   interject: who speaks up, by character (docs/npc-tools.md, step B3), live only (LLM=chatgpt and
#       DECIDER_URL): at the bandits' cave the hero says three phrases, to Brago, to his mate, to them all;
#       no more than three voices to each, none over another, someone speaks up by the behavioral model's
#       word; what each said is in the log, to be read. Starts the TTS service (TTS=fake)
#   remembers: given: Cavalorn goes to XARDAS_BANDITS first and fights Brago on «разберись».
#       Checks remembered bandits after leaving the cave, arrival and combat (docs/npc-tools.md, step M2).
#       Group 2, LLM=off via auto; new game, no SAVE.
#   fight_reactions_wolf/sight/bandits/flee: Cavalorn intercepts a hunting wolf before its first bite;
#       sees a bloodfly at 30 m; charges two bandits (one held listening), which shout and draw before
#       contact and strike within 3 s; a coward flees Cavalorn while the hero stays passive. Actual
#       strike/damage timestamps come from body_watch. Fixed decisions and incidental combat silence
#       are givens; sight uses only the native party flag and opens no conversation. DECIDER_URL optional;
#       starts TTS (TTS=fake), TIMEOUT=300 for bandits, 180 for the other cases
#   cave: given: Cavalorn goes to XARDAS_BANDITS on «зайди в пещеру». The map of places
#       (docs/npc-tools.md, step M3): Cavalorn goes with the hero to the steps below
#       Xardas's tower; the bandits' cave is among the places around him, a cave entered from the steps, and
#       `where{пещера}` finds it; the given order takes him into it.
#       Group 2, LLM=off via auto; new game, no SAVE.
#   knows: what an npc knows of where people are (docs/npc-tools.md, step M4): Cavalorn by his fire knows the
#       bandits who robbed him sit in the cave below the steps, though the hero told him nothing: the fact is in
#       his turn's situation and in `where{пещера}`; no model
#   chests: given: Brago takes a bow from his chest on the hero's request to buy it. Checks chest
#       contents in the situation, fetching, missing gold and return. Group 2, LLM=off via auto; new game.
#   lead: given: Malet offers to guide the hero to FARM1_MILL. Checks departure, waiting for the hero
#       and arrival with a led fact. Group 2, LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=540
#   meet: given: Malet agrees to meet at dawn by FARM1_WOLF. Checks the deal, sleep-like clock jump,
#       arrival, meet_kept, greeting cue and conversation partner. Group 2, LLM=off via auto;
#       SAVE=save_slot_1.sav; TIMEOUT=600
#   meet_missed: given: Malet agrees to the same dawn meeting. Checks his walk, wait, broken promise,
#       routine return and the missed meeting in his situation. Group 2, LLM=off via auto;
#       SAVE=save_slot_1.sav; TIMEOUT=700
#   errand: given: Lobart exposes the turnip lie and decides to tell Andre tomorrow at 7:00;
#       the scene's lines are given. Checks the walk, rumor how=told, goal_done and two voices.
#       Group 2, LLM=off via auto; TTS=fake; SAVE=save_slot_1.sav; TIMEOUT=1500
#   errand_fork: given: Lobart decides to tell Andre tomorrow at 7:00; Andre is moved away before arrival,
#       another militiaman hears it. The exposure and scene lines are given as in errand.
#       Group 2, LLM=off via auto; TTS=fake; SAVE=save_slot_1.sav; TIMEOUT=1500
#   errand_far: given: Lobart decides to tell Andre tomorrow at 7:00; the hero stays at the tower.
#       The exposure is given as in errand. Checks the distant rumor, routine
#       body and absence of a scene request. Group 2, LLM=off via auto; SAVE=save_slot_1.sav; TIMEOUT=1500
#   errand_give: given: Hilda takes Lobart 25 gold; she also attempts to give Canthar's mission letter.
#       Checks balances, gave, goal completion and rejection of the mission item.
#       Group 2, LLM=off via auto; SAVE=save_slot_1.sav
#   programs: the director's programs (docs/story-graph.md, «Исполнение без VM»): a dialog's program read
#       and given back, the director's in place of an information (a line of its own, gold, experience) and of
#       a condition, the scripts' one back, a bad one rejected, a dialog of the director with a program, its
#       choices (v24) through the debug commands and through the dialog window as the player has it, and a
#       program kept across save/load; the director's own lines in the npc's voice (v26). Starts the TTS
#       service (TTS=fake)
# A new game starts without the intro (`-nointro`): no videos, and the important dialogs of those around
# the hero count as told, so Xardas does not stop him for his first talk and its addon intro video (over a
# minute). GOTHIC_INTRO=1 brings both back. SAVE=<file.sav> loads that save instead (copied into LOG_DIR as
# slot 1). The game runs in LOG_DIR,
# so its saves and settings stay there; memories go to LOG_DIR/memory.sqlite3.
#
#   SCENARIO=m3 ASR=voxtral GOTHIC_DIR=/path/to/Gothic\ II scripts/e2e.sh
# GAME_EXTRA_ENV adds game-only environment assignments, one NAME=value per line.
# Example: GAME_EXTRA_ENV=$'LD_PRELOAD=/path/libjemalloc.so.2\nMALLOC_CONF=prof:true'
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GOTHIC_DIR="${GOTHIC_DIR:-/Volumes/DevSSD/Dev/games/Gothic II}"
GAME_BIN="${GAME_BIN:-$ROOT/Jivat/build/jivat/Gothic2Notr}"
LOG_DIR="${LOG_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/gothic-e2e.XXXXXX")}"
source "$ROOT/scripts/e2e-services.sh"
# Unset TIMEOUT and SAVE take the scenario's declared run settings (RUN), before the checks below.
e2e_run_defaults "${SCENARIO:-m0}"
SCENARIO="${SCENARIO:-m0}"
LLM="${LLM:-auto}"
if [[ "$LLM" == fake ]]; then
  echo 'LLM=fake is gone: scenarios pick their group (docs/e2e.md)' >&2
  exit 2
fi
BODY_POLICY="${GOTHIC_BODY_POLICY:-engine}"
BODY_ARGS=(--no-neural-body)
if [[ "${GOTHIC_SOAK_CONTROL:-0}" == 1 && "$SCENARIO" != neural-soak ]]; then
  echo 'GOTHIC_SOAK_CONTROL requires SCENARIO=neural-soak' >&2
  exit 2
fi
E2E_DEFAULT_TIMEOUT=240
if [[ "$SCENARIO" == surrender_live || "$SCENARIO" == showrunner_live || "$SCENARIO" == vanilla_line_live ]]; then E2E_DEFAULT_TIMEOUT=1200; fi
if [[ "$SCENARIO" == haggle ]]; then E2E_DEFAULT_TIMEOUT=1200; fi
if [[ "$SCENARIO" == live_lies || "$SCENARIO" == live_deals || "$SCENARIO" == live_npc || "$SCENARIO" == live_director ]]; then E2E_DEFAULT_TIMEOUT=2400; fi
if [[ "$SCENARIO" == interject ]]; then E2E_DEFAULT_TIMEOUT=600; fi
if [[ "$SCENARIO" == chests_lobart ]]; then E2E_DEFAULT_TIMEOUT=420; fi
TIMEOUT="${TIMEOUT:-$E2E_DEFAULT_TIMEOUT}"
if [[ "${GOTHIC_TTS_RECORD:-0}" == 1 && "$SCENARIO" != tts ]]; then
  echo 'GOTHIC_TTS_RECORD requires SCENARIO=tts' >&2
  exit 2
fi
if [[ "$SCENARIO" = neural || "$SCENARIO" = neural-companion || "$SCENARIO" = neural-group || "$SCENARIO" = neural-talk || "$SCENARIO" = neural-load || "$SCENARIO" = neural-soak || "$SCENARIO" = neural-still ]]; then
  if [[ "$SCENARIO" == neural-soak && "${GOTHIC_SOAK_CONTROL:-0}" == 1 ]]; then
    BODY_ARGS=(--no-neural-body)
  else
    BODY_ARGS=(--neural-body --body-policy "$BODY_POLICY")
    if [[ "$BODY_POLICY" == service ]]; then
      [ -n "${GOTHIC_BODY_URL:-}" ] || { echo "scenario $SCENARIO with service policy requires GOTHIC_BODY_URL=tcp://host:port" >&2; exit 2; }
    fi
  fi
  [ -z "${SAVE:-}" ] || { echo "scenario $SCENARIO requires a new game (unset SAVE)" >&2; exit 2; }
fi
if [[ ( "$SCENARIO" == surrender_live || "$SCENARIO" == live_npc || "$SCENARIO" == live_director ) && -n "${SAVE:-}" ]]; then
  echo "scenario $SCENARIO requires a new game (unset SAVE)" >&2
  exit 2
fi
if [[ ( "$SCENARIO" == live_lies || "$SCENARIO" == live_deals ) && -z "${SAVE:-}" ]]; then
  echo "scenario $SCENARIO requires SAVE with the Group 2 farm fixture" >&2
  exit 2
fi
if [[ ( "$SCENARIO" == bandit_hold || "$SCENARIO" == death_load ) && -n "${SAVE:-}" ]]; then
  echo "scenario $SCENARIO requires a new game (unset SAVE)" >&2
  exit 2
fi
if [[ ( "$SCENARIO" == bandit_parley || "$SCENARIO" == bandit_bounty || "$SCENARIO" == road_bandits ) && -n "${SAVE:-}" ]]; then
  echo "scenario $SCENARIO requires a new game (unset SAVE)" >&2
  exit 2
fi
if [[ ( "$SCENARIO" == feats || "$SCENARIO" == feat_fame ) && -n "${SAVE:-}" ]]; then
  echo "scenario $SCENARIO requires a new game (unset SAVE)" >&2
  exit 2
fi
ASR="${ASR:-fake}"
# Inworld bills every recognized line, the same as its TTS below.
if [[ ( "$ASR" == inworld || "$ASR" == inworld:* ) && "${PAID_ASR:-0}" != 1 ]]; then
  echo "ASR=$ASR is paid Inworld; use ASR=fake or ASR=voxtral, or set PAID_ASR=1 when a step needs its recognition" >&2
  exit 2
fi
# own ports, so a server / ASR service running for a play session is left alone
PORT="${PORT:-47827}"
ASR_PORT="${ASR_PORT:-47829}"
TTS_PORT="${TTS_PORT:-47840}"
TTS="${TTS:-fake}"
# Normalize the provider name like gothic_tts.parse_spec before applying the quota check.
TTS_PROVIDER="${TTS%%:*}"
TTS_PROVIDER="${TTS_PROVIDER#"${TTS_PROVIDER%%[![:space:]]*}"}"
TTS_PROVIDER="${TTS_PROVIDER%"${TTS_PROVIDER##*[![:space:]]}"}"
case "$TTS_PROVIDER" in
  fake|voxcpm) ;;
  inworld|openai|codex)
    if [[ "${PAID_TTS:-0}" != 1 ]]; then
      echo "TTS=$TTS uses cloud quota; use TTS=fake, or set PAID_TTS=1 for a manual voice check" >&2
      exit 2
    fi
    ;;
  *) echo "Unknown test TTS provider: $TTS_PROVIDER (use fake, voxcpm, inworld, openai or codex)" >&2; exit 2 ;;
esac
# Use the same canonical name for the remaining checks and for service startup.
TTS="$TTS_PROVIDER${TTS#"${TTS%%:*}"}"
# Inworld writes its voice cache through one fixed .tmp file. Keep that write
# inside this Ryzen run too; HOME still supplies credentials and read-only data.
if [[ "${GQ_PROFILE:-}" == ryzen && ( "$TTS" == inworld || "$TTS" == inworld:* ) &&
      ! "${TTS#*:}" =~ (^|,)[[:space:]]*cache[[:space:]]*= ]]; then
  if [[ -f "$HOME/.local/share/gothic-ai/inworld-voices.json" ]]; then
    cp "$HOME/.local/share/gothic-ai/inworld-voices.json" "$LOG_DIR/inworld-voices.json"
  fi
  if [[ "$TTS" == inworld || "$TTS" == inworld: ]]; then
    TTS="inworld:cache=$LOG_DIR/inworld-voices.json"
  else
    TTS+=",cache=$LOG_DIR/inworld-voices.json"
  fi
fi
VOICE_FILE="${VOICE_FILE:-$ROOT/asr-service/tests/audio/ru_1.wav}"
# the npc planner is off unless a decision service is given (DECIDER_URL=ws://<gpu-host>:47832)
BRAIN_ARGS=(--no-brain)
if [ -n "${DECIDER_URL:-}" ]; then
  BRAIN_ARGS=(--decider-url "$DECIDER_URL")
fi
# QUICK_URL enables live quick speech only in scenarios that use it.
QUICK_ARGS=(--no-quick)
if [[ "$SCENARIO" == surrender_live && -z "${QUICK_URL:-}" ]]; then
  QUICK_URL="$(cd "$ROOT/server" && uv run python - <<'PY'
import os
import tomllib
from pathlib import Path
from gothic_ai.llm import quick_url

path = Path.home() / '.config/gothic-ai/settings.toml'
settings = tomllib.loads(path.read_text()).get('llm', {}) if path.is_file() else {}
url = os.environ.get('GOTHIC_QUICK_LLM_URL') or settings.get('quick_url')
decider = os.environ.get('GOTHIC_DECIDER_URL') or settings.get('decider_url')
print(quick_url(url, decider) or '')
PY
)"
  [[ -n "$QUICK_URL" ]] || { echo 'surrender_live: no quick model in settings or QUICK_URL' >&2; exit 2; }
fi
if [[ "$SCENARIO" == surrender_live ]]; then
  python3 - "$QUICK_URL" <<'PY'
import json
import sys
from urllib.request import urlopen

with urlopen(sys.argv[1].rstrip('/') + '/models', timeout=10) as response:
    if not json.load(response).get('data'):
        raise SystemExit('surrender_live: quick server has no live model')
PY
fi
if [ -n "${QUICK_URL:-}" ]; then
  QUICK_ARGS=(--quick-url "$QUICK_URL")
fi
case "$SCENARIO" in
  m1|m2|m3|m5|m5c|m5e|tts|combat_barks|mercy|hero_yield|humiliate|face_cues_demo|face_eyes_demo|face_brows_demo|face_listen_demo)
    BRAIN_ARGS=(--no-brain)
    QUICK_ARGS=(--no-quick)
    ;;
esac
SVM_ARGS=()
if [[ "${GOTHIC_NO_SVM_LINES:-0}" == 1 ]]; then
  SVM_ARGS=(--no-svm-lines)
fi
FEAT_ARGS=()
if [[ "${GOTHIC_NO_FEAT_CHALLENGES:-0}" == 1 ]]; then
  FEAT_ARGS=(--no-feat-challenges)
fi
if [[ "$SCENARIO" == feat_fame ]]; then
  FEAT_ARGS+=(--no-director --no-feats --no-feat-challenges --no-occasions --no-questlog --no-crimes)
  BRAIN_ARGS=(--no-brain)
  QUICK_ARGS=(--no-quick)
fi

ASR_PID=""
TTS_PID=""
VOICE_ARGS=(--no-voice)
TTS_ARGS=(--no-tts)
source "$ROOT/scripts/e2e-services.sh"
if e2e_needs_tts "$SCENARIO"; then
  (cd "$ROOT/tts-service" && exec uv run gothic-tts serve --port "$TTS_PORT" --provider "$TTS" --fallback none) >"$LOG_DIR/tts.log" 2>&1 &
  TTS_PID=$!
  TTS_ARGS=(--tts-url "ws://127.0.0.1:$TTS_PORT")
fi
if e2e_needs_asr "$SCENARIO"; then
  (cd "$ROOT/asr-service" && exec uv run gothic-asr serve --port "$ASR_PORT" --provider "$ASR" --fallback none --no-laughter) >"$LOG_DIR/asr.log" 2>&1 &
  ASR_PID=$!
  VOICE_ARGS=(--asr-url "ws://127.0.0.1:$ASR_PORT" --voice-file "$VOICE_FILE")
fi

case "$SCENARIO" in
  # These fixtures own hold verdicts or measure native reactions before contact.
  # crime_ally supplies Brago's attack on Cavalorn without a parley cause to test crimes.
  bandit_hold|fight_reactions_bandits|fight_reactions_flee|crime_ally) FEAT_ARGS+=(--no-parley) ;;
esac

# A2F: face tracks of voiced lines (v63). fake (default) makes them from loudness, without a network;
# service asks gothic-a2f (GOTHIC_A2F_URL, or the decider's host); off sends none
(cd "$ROOT/server" && exec uv run gothic-ai serve --port "$PORT" --scenario "$SCENARIO" --llm "$LLM" --exit-after --no-console \
  --memory-db "$LOG_DIR/memory.sqlite3" --trace-dir "$LOG_DIR/traces" "${VOICE_ARGS[@]}" "${TTS_ARGS[@]}" --a2f "${A2F:-fake}" "${BRAIN_ARGS[@]}" "${QUICK_ARGS[@]}" ${SVM_ARGS[@]+"${SVM_ARGS[@]}"} ${FEAT_ARGS[@]+"${FEAT_ARGS[@]}"} "${BODY_ARGS[@]}") >"$LOG_DIR/server.log" 2>&1 &
SRV=$!
GAME=""

report_game_exit() {
  local game_rc signal_number signal_name
  [[ -n "$GAME" ]] || return 0
  wait "$GAME" && game_rc=0 || game_rc=$?
  if (( game_rc > 128 )) && signal_name="$(kill -l "$((game_rc - 128))" 2>/dev/null)"; then
    signal_number=$((game_rc - 128))
    echo "game exited: signal SIG$signal_name ($signal_number), status $game_rc ($1)"
  else
    echo "game exited: code $game_rc ($1)"
  fi
  if [[ ( "$1" == unexpected || "$1" == exited ) && "$game_rc" == 137 ]] &&
     ! grep -Fq "scenario $SCENARIO: checks started" "$LOG_DIR/server.log"; then
    echo "game killed before checks at $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
  fi
  GAME=""
}

cleanup() {
  local attempt
  # Reap our exact child PID, including a game killed before the first poll.
  # `|| true` preserves the scenario status if a child has already finished.
  if [[ -n "$GAME" ]]; then
    if ! kill -0 "$GAME" 2>/dev/null; then
      # The server may have finished before the poll noticed the dead game.
      report_game_exit exited
    else
      kill "$GAME" 2>/dev/null || true
      # A signal during the fork/exec handoff can miss the game. Bound the wait
      # without touching another run's process or relying on its executable name.
      for attempt in $(seq 1 20); do
        kill -0 "$GAME" 2>/dev/null || break
        sleep 0.1
      done
      kill -KILL "$GAME" 2>/dev/null || true
      report_game_exit cleanup
    fi
  fi
  kill "$SRV" 2>/dev/null || true
  if [[ -n "$ASR_PID" ]]; then kill "$ASR_PID" 2>/dev/null || true; fi
  if [[ -n "$TTS_PID" ]]; then kill "$TTS_PID" 2>/dev/null || true; fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'exit 129' HUP

sleep 2
if ! kill -0 "$SRV" 2>/dev/null; then
  cat "$LOG_DIR/server.log"
  exit 1
fi

# Per-scenario defaults, as scenario:fps. Add only after repeated capped failures
# and an uncapped pass, with the measured reason beside the entry. Explicit
# E2E_MAX_FPS always wins, including 0 for an uncapped diagnostic run.
E2E_FPS_EXCEPTIONS=(
)
if [[ -z "${E2E_MAX_FPS+x}" ]]; then
  E2E_MAX_FPS=30
  # macOS Bash 3 treats an empty array as unset under nounset.
  for exception in ${E2E_FPS_EXCEPTIONS[@]+"${E2E_FPS_EXCEPTIONS[@]}"}; do
    if [[ "${exception%:*}" == "$SCENARIO" ]]; then
      E2E_MAX_FPS="${exception##*:}"
      break
    fi
  done
fi
[[ "$E2E_MAX_FPS" =~ ^[0-9]+$ ]] || { echo 'E2E_MAX_FPS must be a nonnegative integer' >&2; exit 2; }

# Merge run-local settings so ENGINE, character synchronization and TTS recording
# cannot erase each other. A literal 0 also overrides the base Gothic.ini cap.
python3 - "$LOG_DIR/Gothic.ini" "$E2E_MAX_FPS" <<'PY'
import configparser
import os
from pathlib import Path
import sys

path = Path(sys.argv[1])
ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.optionxform = str
ini.read(path)

def put(section, key, value):
    section = next((name for name in ini.sections() if name.lower() == section.lower()), section)
    if not ini.has_section(section):
        ini.add_section(section)
    for name in list(ini[section]):
        if name.lower() == key.lower():
            ini.remove_option(section, name)
    ini.set(section, key, value)

put("ENGINE", "zMaxFps", str(int(sys.argv[2])))
for name in ("CHARACTER_VIRTUAL", "NPC_CHARACTER_VIRTUAL", "MONSTER_CHARACTER_VIRTUAL", "MELEE_BLADE_SHADOW", "MELEE_PHYSICS_HITS", "MELEE_POSTURE", "MELEE_REACTIONS", "BUMP_REACTIONS", "WALL_REACH", "HIGH_FALL_RAGDOLL", "TRAVERSAL"):
    value = os.environ.get(name, "")
    if value:
        if value not in ("0", "1"):
            print(f"{name} must be 0 or 1", file=sys.stderr)
            sys.exit(2)
        put("GAME", name.lower(), value)
if os.environ.get("GOTHIC_TTS_RECORD", "0") == "1":
    # Keep effects audible, with no music masking the controlled fake voice.
    put("INTERNAL", "vidResIndex", "0")
    put("SOUND", "soundVolume", "1")
    put("SOUND", "musicVolume", "0")
with path.open("w") as output:
    ini.write(output, space_around_delimiters=False)
PY
echo "e2e: [ENGINE] zMaxFps=$E2E_MAX_FPS (0 = uncapped); JIVAT_FPS_LOG=${JIVAT_FPS_LOG:-1}"
# FileUtil::nestedPath resolves game paths case-insensitively, on both hosts.
SYSTEMPACK_INI="$(find "$GOTHIC_DIR" -maxdepth 2 -iname SystemPack.ini -path '*[sS][yY][sS][tT][eE][mM]/*' -print -quit)"
if [[ -n "$SYSTEMPACK_INI" ]]; then
  # Original game INIs may contain CP1251 comments, including on UTF-8 hosts.
  SYSTEMPACK_FPS="$(LC_ALL=C awk '
    { sub(/\r$/, ""); line=tolower($0) }
    line ~ /^[[:space:]]*\[/ { parameters=(line ~ /^[[:space:]]*\[parameters\]/) }
    parameters && line ~ /^[[:space:]]*fps_limit[[:space:]]*=/ {
      sub(/^[^=]*=/, "", line); print int(line); exit
    }' "$SYSTEMPACK_INI")"
  if [[ "${SYSTEMPACK_FPS:-0}" -gt 0 ]]; then
    echo "WARNING: $SYSTEMPACK_INI [PARAMETERS] FPS_Limit=$SYSTEMPACK_FPS overrides e2e zMaxFps=$E2E_MAX_FPS" >&2
  fi
fi
START_ARGS=(-nomenu)
if [ -n "${SAVE:-}" ]; then
  mkdir -p "$LOG_DIR/world-components"
  if [[ -d "$SAVE.regions" && ! -L "$SAVE.regions" ]]; then
    rsync -rt --exclude='*/' -- "$SAVE.regions/" "$LOG_DIR/world-components/save_slot_1.sav.regions/"
  fi
  cp "$SAVE" "$LOG_DIR/world-components/save_slot_1.sav"
  START_ARGS=(-save 1)
fi
if [ "${GOTHIC_INTRO:-0}" != "1" ]; then
  START_ARGS+=(-nointro)
fi
# Recheck Mac contention after server startup. On Ryzen, gq owns the display and
# permits server pytest alongside the game (older runners hold the machine lock).
if [ "$(uname -s)" = Darwin ]; then
  until ! LC_ALL=C pgrep -f '^[^ ]*python[0-9.]* [^ ]*bin/pytest|^[^ ]*Gothic2Notr -g' >/dev/null; do sleep 5; done
fi
GAME_ENV=("GOTHIC_AI_URL=ws://127.0.0.1:$PORT" "JIVAT_FPS_LOG=${JIVAT_FPS_LOG:-1}")
if [[ "$SCENARIO" == humiliate ]]; then
  # Reuse the bench's file wait and real PlayerControl input after the scene has ended.
  rm -f "$LOG_DIR/humiliate-move"
  cat > "$LOG_DIR/humiliate-input.bench" <<EOF
bodylive wait $LOG_DIR/humiliate-move 120000
hold back 3500
wait 120000
EOF
  GAME_ENV+=("JIVAT_BENCH=$LOG_DIR/humiliate-input.bench" "JIVAT_BENCH_OUT=$LOG_DIR"
    "JIVAT_BENCH_REALTIME=1" "JIVAT_BENCH_KEEP=1")
fi
if [[ "$SCENARIO" == neural-soak || "$SCENARIO" == road_bandits ]]; then
  # These fixtures must keep the ordinary game clock.
  SOAK_BUILD="$(dirname "$GAME_BIN")"
  SOAK_NORMAL_CLOCK=0
  # ryzen.sh publishes cache entries only from cadence-enabled builds. A fresh
  # worktree can run that runtime through game.sh without its own CMakeCache.
  if [[ "${GQ_PROFILE:-}" == ryzen &&
        "${RYZEN_GAME_BIN:-}" =~ ^"$HOME/gothic-ai/engine-cache/"[a-f0-9]{64}/Gothic2Notr$ &&
        -x "${RYZEN_GAME_BIN:-}" ]]; then
    SOAK_NORMAL_CLOCK=1
  fi
  # Ryzen publishes the runtime directory into its shared cache. Its CMake
  # flags remain in this task's build directory, outside that runtime copy.
  if [[ "${GQ_PROFILE:-}" == ryzen && -f "$ROOT/../build/CMakeCache.txt" ]] &&
     grep -qx 'JIVAT_ENABLE_APP_CADENCE:BOOL=ON' "$ROOT/../build/CMakeCache.txt"; then
    SOAK_NORMAL_CLOCK=1
  fi
  for ((i = 0; i < 4; i++)); do
    if [[ -f "$SOAK_BUILD/CMakeCache.txt" ]]; then
      if grep -qx 'JIVAT_ENABLE_APP_CADENCE:BOOL=ON' "$SOAK_BUILD/CMakeCache.txt"; then
        SOAK_NORMAL_CLOCK=1
      fi
      break
    fi
    SOAK_BUILD="$(dirname "$SOAK_BUILD")"
  done
  if [[ "$SOAK_NORMAL_CLOCK" == 1 ]]; then
    GAME_ENV+=("JIVAT_BENCH=$ROOT/scripts/bench/${SCENARIO//_/-}-e2e.bench" "JIVAT_BENCH_OUT=$LOG_DIR"
      "JIVAT_BENCH_REALTIME=1" "JIVAT_BENCH_KEEP=1" "TEMPEST_BACKGROUND=1"
      "TEMPEST_WINDOW_SIZE=640x360" "JIVAT_BENCH_ENCODER=-c:v libx264 -preset ultrafast -crf 30")
  elif [[ "$SCENARIO" == road_bandits ]]; then
    echo 'road_bandits requires a normal-clock bench build' >&2
    exit 2
  else
    echo 'neural-soak: video unavailable (normal-clock bench not compiled)'
  fi
fi
if [[ -n "${GAME_EXTRA_ENV:-}" ]]; then
  while IFS= read -r assignment; do
    [[ -n "$assignment" ]] || continue
    [[ "$assignment" =~ ^[a-zA-Z_][a-zA-Z0-9_]*= ]] || {
      echo 'GAME_EXTRA_ENV requires one NAME=value assignment per line' >&2
      exit 2
    }
    GAME_ENV+=("$assignment")
  done <<<"$GAME_EXTRA_ENV"
fi
if [ "$SCENARIO" = "trace" ] || [ "$SCENARIO" = "broken" ] || [ "$SCENARIO" = "trace_crime" ]; then
  GAME_ENV+=("JIVAT_BENCH=$ROOT/scripts/bench/$SCENARIO-e2e.bench" "JIVAT_BENCH_OUT=$LOG_DIR"
    "JIVAT_BENCH_REALTIME=1" "JIVAT_BENCH_KEEP=1" "TEMPEST_BACKGROUND=1")
fi
if [[ "$SCENARIO" == live_lies ]]; then
  # Reuse the native arrow fixture once per selected trace case. A file barrier prevents
  # unrelated conversation replies from releasing the arrow bench before its scenario starts.
  (cd "$ROOT/server" && uv run python - "$ROOT" "$LOG_DIR" <<'PY'
import os
import sys
from pathlib import Path

from gothic_ai.scenarios.live import selected_cases

root, directory = map(Path, sys.argv[1:])
fixture = (root / "scripts/bench/trace-e2e.bench").read_text().splitlines()
blocks = []
for spec in selected_cases("live_lies", os.environ.get("CASES")):
    if spec.name not in {"trace_age", "trace_control"}:
        continue
    gate = directory / f"live-trace-{spec.name}"
    gate.unlink(missing_ok=True)
    blocks.append(f"bodylive wait {gate} 2400000")
    for line in fixture:
        if line == "quit" or spec.name == "trace_control" and line == "mark positive_ready":
            break
        blocks.append(line)
if blocks:
    blocks.append("wait 2400000")
    (directory / "live-lies.bench").write_text("\n".join(blocks) + "\n")
PY
  )
  if [[ -f "$LOG_DIR/live-lies.bench" ]]; then
    GAME_ENV+=("JIVAT_BENCH=$LOG_DIR/live-lies.bench" "JIVAT_BENCH_OUT=$LOG_DIR"
      "JIVAT_BENCH_REALTIME=1" "JIVAT_BENCH_KEEP=1" "TEMPEST_BACKGROUND=1")
  fi
fi
if { [ "$SCENARIO" = "broken" ] || [ "$SCENARIO" = "trace_crime" ]; } && [[ -z "${JIVAT_FRACTURE+set}" ]]; then
  GAME_ENV+=("JIVAT_FRACTURE=$HOME/.local/share/gothic-ai/fracture")
fi
if [[ "${GOTHIC_TTS_RECORD:-0}" == 1 ]]; then
  GAME_ENV+=("JIVAT_BENCH=$ROOT/scripts/bench/tts-record.bench" "JIVAT_BENCH_OUT=$LOG_DIR"
    "JIVAT_BENCH_REALTIME=1" "JIVAT_BENCH_KEEP=1" "TEMPEST_BACKGROUND=1"
    "TEMPEST_AUDIO_LOOPBACK=48000" "TEMPEST_WINDOW_SIZE=320x180"
    "JIVAT_BENCH_ENCODER=-c:v libx264 -preset ultrafast -crf 28")
fi
env "${GAME_ENV[@]}" GAME_BIN="$GAME_BIN" bash "$ROOT/scripts/base-ensure.sh" "$GOTHIC_DIR"
(cd "$LOG_DIR" && exec env "${GAME_ENV[@]}" "$GAME_BIN" -g "$GOTHIC_DIR" "${START_ARGS[@]}" -devmode) >"$LOG_DIR/game.log" 2>&1 &
GAME=$!
printf '%s\n' "$GAME" >"$LOG_DIR/game.pid"

for _ in $(seq 1 "$TIMEOUT"); do
  kill -0 "$SRV" 2>/dev/null || break
  if ! kill -0 "$GAME" 2>/dev/null; then
    report_game_exit unexpected
    echo "game exited unexpectedly, see $LOG_DIR/game.log"
    exit 1
  fi
  sleep 1
done

if kill -0 "$SRV" 2>/dev/null; then
  echo "timeout after ${TIMEOUT}s, logs in $LOG_DIR"
  exit 1
fi
wait "$SRV" && rc=0 || rc=$?

if [[ "$rc" == 0 && "${GOTHIC_TTS_RECORD:-0}" == 1 ]]; then
  # The ordinary tts scenario exits after the last line starts. Let the bench
  # close the WAV/video itself, after that voice has drained, before killing it.
  recorded=0
  for _ in $(seq 1 60); do
    if [[ -f "$LOG_DIR/events.jsonl" ]] && grep -q '"kind":"rec_stop"' "$LOG_DIR/events.jsonl"; then
      recorded=1
      break
    fi
    kill -0 "$GAME" 2>/dev/null || break
    sleep 1
  done
  if [[ "$recorded" == 0 ]]; then
    echo "tts recording did not close, see $LOG_DIR/game.log" >&2
    rc=1
  fi
fi

grep -E "scenario|attached|detached|replied|note|calls|memory|remembers|saved|voice|timing|roster|turn_to|say_svm|play_ani|look_at|unknown_npc|planner|decision|incident|reflex|rejected_give|give|intent_|story|director|ERROR" "$LOG_DIR/server.log" || true
grep -E "^\[(ai|story)\]" "$LOG_DIR/game.log" || true
echo "logs: $LOG_DIR"
exit "$rc"
