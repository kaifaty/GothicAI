# How the director creates quests, characters and events

Status: Your quests, characters, chains and occasions work; author is enabled by default, responds to vanilla quest events, hero crimes and cases NPC. [Plan and log](#plan-and-log).

## How it works now

- [Reasons](../server/src/gothic_ai/occasions.py) — chapter, arrival, lull, hero acts, including crimes, NPC (`npc_crime`) cases and vanilla quest events; event, which the quest closed, bears the outcome (`outcome`: how the customer closed, what he removed, his words, payment — [story-graph.md](story-graph.md#sixth-iteration-the-quest-is-solved-by-any-means---the-project-2026-10-21)). There's one reason for this.  NPC -broken hero promises (`npc_broken`), `exposed` and `betrayed` are only the context of related people working on other issues. [Director-writer](../server/src/gothic_ai/showrunner.py) chooses an errand, chain, new person, or pause.
- [Author of commissions](../server/src/gothic_ai/authoring.py)  [chain-writer](../server/src/gothic_ai/chains.py) offers a story and a story; [questbook](../server/src/gothic_ai/questbook.py) builds stages, dialogues, awards and [triggers](../server/src/gothic_ai/triggers.py) that the bridge performs.
- [Character maker](../server/src/gothic_ai/casting.py) make up new people; [cast.py](../server/src/gothic_ai/cast.py) checks the appearance, things, routine, character, voice and acquaintances.
- Descriptions and edits are stored in a branch, the state of quests is in preservation. [Repairs](../server/src/gothic_ai/director.py) transfers a ragged quest to a live NPC or closes it; [quests.py](../server/src/gothic_ai/quests.py) he is the one who lies and lies about the things that are being done. The director's quest customer removes stage goals (`amend_quest`) and cancels the assignment (`drop_quest`) in conversation — [story-graph.md](story-graph.md#sixth-iteration-the-quest-is-solved-by-any-means---the-project-2026-10-21).
- [Validator](../server/src/gothic_ai/validator.py) checks the limits and limits of awards; [storyguard.py](../server/src/gothic_ai/storyguard.py) does not allow self-initiative NPC to lead plot people, guards on the post and script guides.
- [Payback](../server/src/gothic_ai/amends.py) allows the victim to claim compensation for theft or hitting; the chain can return the stolen. Returning a thing does not remove guilt by itself.
-  NPC 's summary separates truth, current holders of things and law from personal knowledge: seen, heard, suspected, blamed on the source's words.  `blamed.truth` does not become human knowledge. `propose_line.crime` accept id `npc_crime`; the defendant is the one who knows or blames the person, except the person who is guilty. The builder allows the thing to do for the purpose and the purpose of `blame{crime}` is to convince the customer who is the thief. The accusation ends it regardless of the truth: the reward for lying remains, `no_goods` reveals it later. Employment, story protection and priority of vanilla quests remain; `line_none` — routine.
-  `npc_broken` summarises the promise, the breach and the hearing when it comes to people of another cause; all the reasons of the group and participants of the case are taken into account NPC. The violation itself does not cause the showrunner: the claim belongs to the hero, who cannot be the customer.

How to turn off: `gothic-ai serve --no-showrunner` disables automatic line creation; `--no-occasions` —  `--no-questlog` – Tracking Vanilla Quests. `--no-director` disables the entire author and repair circuit. New causes and requirements for crimes turns off `--no-crimes`; singularly NPC — `--no-npc-crimes`. `--no-npc-cheat` turns off new violations of promises in the game and does not manage the occasions of the director. The recorded changes to these flags are not deleted.

Tests: scenarios `authored`, `chain`, `own_repair` in [scripts/e2e.sh](../scripts/e2e.sh) and [scenarios/story.py](../server/src/gothic_ai/scenarios/story.py); [test_showrunner.py](../server/tests/test_showrunner.py), [test_questbook.py](../server/tests/test_questbook.py), [test_chains.py](../server/tests/test_chains.py), [test_amends.py](../server/tests/test_amends.py).

The junction of the book and the law checks [quest_law](../server/src/gothic_ai/scenarios/quest_law.py): stolen from Matteo thing advances the quest, save and download save the stage and the case. The change gives one award, preserving Andre's penalty and Matteo's memory; payment of penalty leaves quest complete.

Limitations: Automatic cycle needs a graph and a place book; scripted it doesn't run. At the same time, no more than two lines are open, four lines and eight new people are open per head; between the lines – game day and 15 minutes by the hour. Chains are linear, the goals and appearance of characters are limited by code sets. Reparation is not required on suspicion alone; the customer of the crime line must know about the case, blame the NPC case or notice the missing of his belongings.  `npc_broken` claims a hero who cannot be a customer; the summary remains context without a special line of recovery. Structural hostility from free `PersonTie.how` is not used.

## Plan and log

**2026-10-19 — revue 6b `npc_broken` only in context.** Broken promise is ruled out of the question and no longer calls showrunner. His summary is saved for related people of another cause, including the reasons of one group and participants in the case NPC;  `--no-npc-cheat` game flag saved. Details - in [layer](npc-wave3.md#plan-and-log).

**2026-10-19 — affairs NPClayer 6b third wave.** Added the `npc_crime` pretext, a separate summary of truth and personal knowledge, the customer canon and the purpose of `blame{crime}` with completion regardless of the truth of the accusation. After the review, the broken promise remains only the context of the hero’s claim without a separate reason and an artificial customer. `npc_director` he passed three times on **21/21**, five neighboring scenarios - **143/143** on successful runs; full pytest  Ryzen — **3021 passed, 14 skipped**. One live move gave `line_none`: petty theft of one coin model left the usual conversation. Preparation of test benchs, the first timeout `frame`, exact quote and logs - in [layer](npc-wave3.md#plan-and-log).

Status: 1 stage – your quest from the existing NPC – done, 2026-10-14;  2 stage – new character – done, 2026-10-15: his script characters, character in the world, character as a person and the director who enters it;  3 stage – events and chains – done, 2026-10-16: triggers, quest book, repair your quests and chain author.  4 stage – director-author – done, 2026-10-16: enabled by default, three live occasions have outcomes, two lines have been debugged; after the review, hostile customers are excluded. At the 3 stage, the live model has already passed the chain as a whole, including with a new character (layer 4).  [plot-line](story-graph.md) sequel: there the director fixes and changes what is in the game, here - creates a new one. Stage 5 – weaving into vanilla – done, 2026-10-17: script quest events, opening conditions and response line; two live occasions were reached, the line was built.

## Goal

The director not only repairs quests and builds the consequences of the hero’s actions, but also writes the plot himself:
- new quests and quest chains;
- new characters with their own name, appearance, voice, character and life in the world;
- history and events: raid, foreign trader, disappearance, rumor that turns out to be true.

For this, the whole plot is owned by our code, not scripts.

## Border: Who owns what

- **The story layer (ours).** State of the plot, quests, magazine, dialogues, events, characters as individuals. The director rules and fills it up. It is performed by our program performer ([story-graph.md, level 1](story-graph.md#1-level-dialogs-performed-by-graph--34-of-the-week)).
- **Engine (Jivat, C++, also ours).** Body: physics, animation, combat, drawing, sound, preservation.
- ** Daedalus Scripts Are the Source of Vanilla, Not the Owner of the New.** Vanilla story is not rewritten. They raise it to the count and perform it themselves, as has already been done with dialogue. The scripts remain a reserve performer of what the count does not yet understand. New is created immediately and does not require scripts.

 3 level from the calculation (without Daedalus at all: AI states, spells, combat) is not needed for this purpose. The body of the living NPC takes over the behavioral model ([npc-agent.md](npc-agent.md)), and scripted `TA_*` and `ZS_*` are suitable for new characters.

The principles are the same as the plot graph:
- **The truth of the code, the convictions of NPC.** The Chronicle knows what happened. The new character only knows what he was told to know and what he saw.
- **Model proposes, code builds, validator checks, game executes.** So already arranged quest repair ([director.py](../server/src/gothic_ai/director.py)) and pay for the lie ([amends.py](../server/src/gothic_ai/amends.py)).
- **Everything that is created is saved and loaded.**
- **DAT patchy.**
- **Fashion is not the goal.** Mode compatibility (Ikarus and others) is not supported and is not built under it. We take only ideas from mods, and we make them in our own way, on our stack: by agents, count and our executor (solution 2026-10-14).
- **Included by default**, flag-off `--no-…`.

## What's there

| What | Location |
|---|---|
| Dialogues are executed by graph programs: conditions, functions, response options | [story-graph.md, step 1](story-graph.md#step-1-programs-and-executor--2026-10-14) |
| The director’s dialogues with programs, answers and voiced lines | `graph_patch` `add_node` (v23), `choice` (v24), `line_voice` (v26) |
| Correct vanilla dialogs: turn off, add a condition, replace the program | `graph_patch` `off`, `condition`, `program` (v23) |
| The edits are stored in the log of the save branches and returned when downloaded | [story.py](../server/src/gothic_ai/story.py) |
| Effects on NPC: give, experience, variable, journal, end, attack, refusal to speak, routine, truce | `story_effect` (v8, v20) |
| Creatures of scripted instances under the label, distances to them | `story_spawn`, `story_watch` (v8) |
| Director's quests to kill creatures, with the disclosure of lies | [quests.py](../server/src/gothic_ai/quests.py) |
| Tasks "kill" and "bring" to the deadline, the reward is paid by the code | [contracts.py](../server/src/gothic_ai/contracts.py), [contracts.md](contracts.md) (v17) |
| The storyline of the Director: the payback for the lie | [amends.py](../server/src/gothic_ai/amends.py) |
| Chronicles, beliefs, witnesses, rumors of acquaintances | chronicle.py, trust.py, witnesses.py, social.py |
| Character cards, personas, voices NPC | characters.py, persona.py, tts.py |
| Knowledge of NPC from graph, place by name, day NPC | knowledge.py, places.py, daylife.py |
| Who can't be touched by the plot | validator.py, storyguard.py |

The engine keeps NPC whole: field of the instance (name, guild, attributes), appearance and records of the schedule ([npc_save.cpp](../Jivat/common/world/objects/npc_save.cpp), `Npc::save` and `Npc::saveAiState`). So, the character, remade from the template, will survive the download without editing the save format.

## What's missing

### 1. My fortune plot stage 1

The director reads and writes only script variables. Your quest needs your own: stage, flags, counters.
- **Director's Variables** — name-space (`DIR_…`). In terms and programs, they are read in the same way as scripts (`["var", "DIR_Q1_STAGE"]`).
- **Where do they live.** In the bridge, next to the globals VM, and written to save the game. The server reads them through `story_state` as scripting. The source of truth is one – preservation, as for the rest of the state. The menu is considered in the frame, so the bridge needs values at home, not on request. The graph itself remains in the branch journal, as it is now.
- Protocol: a new type of variable in `graph_patch` and `story_state`.

### 2. Events

The director's nodes are only working in dialogue. Stories need triggers "event → program":
- death of NPC or all beings under the label;
- the object of the hero appeared, left or used;
- the hero came to a place (point and radius, or place from the book of places);
- day or hour;
- the variable of the plot has changed, the quest has changed stage;
-  NPC conversation is over.

Trigger – New `graph_patch` Operation: Condition, Event and Program. He considers the bridge: he has both the engine events and the program performer. The server learns about the operation and writes it in the chronicle. How it works — [stage 3](#3-events-and-chains).

That’s not the entire 2 level calculated. Vanilla events (`Use*`, `EVT_*`, `B_ENTER_NEWWORLD_KAPITEL_*`) are only raised when the director needs to change them.

### 3. Quest as an object

Now the quest of the director is creatures under the label and the reward ([quests.py](../server/src/gothic_ai/quests.py)), and the task of the contract is the purpose and term. We need one quest model:
- customer, the subject of the magazine, entries by stage;
- stages, each has goals that the code checks: kill (tag, instance, guild), bring (item and number), walk (place), talk (NPC or)node, wait (day);
- chapter-end;
- failure: deadline expired, customer died. The death of the customer repairs, but he must be taught the quests of the director: now he is looking for endings in the nodes of scripts and in his programs.
- the chain is the stage that opens the next quest.

The director does not perform the quest himself: the code translates it into the primitives of the graph - variables, dialogues with programs, triggers, journal entries. There is no separate quest artist. How it works — [step 3, layer 2](#3-events-and-chains).

### 4. New characters

The character has our data, and the body gives the engine:
- **who:** name, guild, attitude to the hero, level, attributes, combat techniques, inventory;
- **looks like:** body, head, skin, face, armor – from what is in the game;
- **speak:** voice from TTS voice bank, character card (written by the director), background that he knows;
- **live:** home and routine from `TA_*` to world points, the rest is NPC ([daylife.py](../server/src/gothic_ai/daylife.py)) day and behavioral model;
- **familiar:** rumor-link ([social.py](../server/src/gothic_ai/social.py)).

The engine needs a new command: put NPC from the template instance to the point and rewrite it fields, appearance, inventory and schedule. Template - nameless script copy of the appropriate kind: peasant, citizen, mercenary. Our id character is the name of his own script symbol, so that after downloading it, we can link it to our data. How it works — [stage 2](#2-new-character).

### 5. Director-writer

You need a cycle that decides when and what to enter:
- **motive:** the hero first came to the place, next to nothing happens for a long time, the consequences of his actions (chronicle);
- **modelling:** where the hero, the head, who is next to, what was, what quests are open, cards of people around, places;
- **reply:** storyline with one challenge - quest or chain, new characters, events. The code builds it from the edits of the count, as now builds repairs;
- **pace and budget:** no more than N open quests of the director, awards on the head, new characters - on the account of the chapter;
- **canon:** do not touch the NPC story (the same rules as the validator and `storyguard`), the chapters do not advance, the new character does not take an alien role in the canon.

### 6. Created Validator and Trial Run

The validator is checking the vanilla corrections now. New checks are needed for what is created:
- **passability:** the customer is alive and reachable, objects and creatures exist, there are places in the world;
- **completeness:** there is a way forward in every stage, none of them waiting for something that can't happen;
- **reward** no more than the limit of the chapter: experience, gold, the value of objects;
- **vanilla doesn't break:** script variables director only reads, story NPC does not touch;
- **trial:** before using the quest is held in a fake game with a hero script, as in the tests of the director. Failed - failure with a reason, and the model offers again, as in repair.

## Stages

Protocol: v29 - director variables (step 1), v33 - their script characters (step 2,  1), v34 - director character (2,  2), v35 - triggers (3 step, layer 1).

### 1. Your quest at the existing NPC ✅ 2026-10-14

The director himself comes up with a quest for a living NPC: he lost a thing, it lies in a place nearby, the hero finds it and brings it to the house. Code - [authoring.py](../server/src/gothic_ai/authoring.py), protocol v29 ([protocol.md](protocol.md#directors-variables-v29)).

**My fortune.**  `DIR_Q<n>` Variable is a Real Global Script Variable.
- It is started by `vars` operation in `graph_patch`: the bridge adds a symbol to the VM. To do this, ZenKit has `DaedalusScript::add_int_symbol`, the place under the characters is left when scripts are loaded, so no character is shifted.
- Terms, programs, effects and `story_state` see it as scripted: there is no separate storage.
- The game saves it along with script variables. When downloading, `GameScript::loadVar` re-runs it with a value from the save; the initial value is only given when the variable is not yet available.
- Values like vanilla quests: 0 - not issued, `LOG_RUNNING`, `LOG_SUCCESS`.

**Quest.**
- **Model summary:**
  - who asks, his card where he lives the place (where he spends the most day, according to the schedule);
  - head;
  - things from a short list: saw, hammer, broomstick, rakes, rings, etc. are common things that no scripted dialogue asks for;
  - up to six places near the book of places (except his own), with a distance;
  - reward-limit;
  - his previous quests, so as not to repeat.
- **Model responds** one `propose_quest` call: magazine topic, thing, place, both conversations, award, journal entries.
- **Code builds:**
  - dialog issuing – the quest is launched, the entry in the journal, the thing is placed at the point of the selected place (`Wld_InsertItem`), so that it will always be found;
  - quest dialogue – offered while the quest is going and the hero has a thing: NPC takes it and pays, the quest is completed, the topic of the magazine is closed.

  The conversation opens the hero line from the menu, as in scripts, if the model did not start it with the words of the hero.
- **Award:** experience no more scripting `XP_AMBIENT` - so much the game gives for a small business in this chapter; gold is not more than the same number.
- **Checks.** First, the code checks the sentence itself (thing and place from the summary, theme, magazine, award), then the validator checks everything: names, plot NPC, conditions, limits. Failure to leave models with reasons, attempts two.
- **Conversation NPC.** NPC he knows what is missing and where it is. His conversational model knows at what stage of the quest.
- **Chronicle:** facts `authored`, `authored_given`, `authored_done`, `authored_rejected`. Editing - in the magazine branches, like the rest of the director's edits. After the load, everything is where it was.
- Console: `author <npc>` - to come up with a quest; without NPC - list of quests.

**In game** (`SCENARIO=authored`,  1, Hilda) - 9 from 9:
- the quest has passed the validator, `DIR_Q1` in the game is equal to 0;
- there is a dialogue of issuance in the Hilda menu, there is no dialogue of surrender;
- quest issued, `DIR_Q1` = 1;
- the thing lies in the point of place, the hero picks it up (`player_take`);
- after saving and downloading `DIR_Q1` = 1 (from the save), and the delivery dialogue is offered;
- Hilda takes the thing and pays: gold and experience as suggested; `DIR_Q1` = 2;
- neither of the two dialogues is offered;
- her conversational model knows the hero brought the thing.

**With a live model** (`LLM=chatgpt`) — 9 from 9 in two runs, both times from the first sentence. Both times Hilda lost a broomstick: in the barn ("Swept in the stable of Lobart's farm, and there she left") and at the mill.  5 and 10 Gold and 25 Experience Award. In the first run, Hilda began the conversation herself, without a line of the hero from the menu. So now the code puts this line first.

**Tests:** in [test_authoring.py](../server/tests/test_authoring.py):
- summary;
- abandonment and repetition;
- editing;
- stage `dialog_chosen`;
- know NPC;
- loading;
- second-quest;
- there are no quests for the dead and plots;
- director variables in validator.

V test_protocol.py — v29.

**Next steps:**
- goals "kill" (creatures under the label, `story_spawn`) and "take to another" – with stage triggers 3;
- more diversity: things and places from the world, not from a short list;
- repairing the director’s quests when their customer dies;
- reason for the quest: while only the console and e2e, the cycle of the director-author is a stage 4.

### 2. New character

The director introduces a wandering merchant on the road to the farm: his name, appearance, voice, card and routine. The quest from the first stage is given out by him.

Verification:
- the trader stands where he is placed and lives according to his own routine;
- he speaks with his voice and his card;
- persistence loading;
- he's known to his neighbors.

**Device (solution 2026-10-15).** Not one command to "put NPC" but four layers. Each layer has its own correction, with its own tests and its own e2e. The lower layer knows nothing about the upper layers. The same mechanism will then carry its objects, camps and events, not just characters.

**Layer 1. Their script symbols (engine).**
- **Register.** The engine has a register of our characters (`OwnSymbols` next to VM in the engine `GameScript`). It has two kinds of symbols:
  - variable;
  - template-type NPC.

  Later, a copy of the subject. The names of all our symbols begin with `DIR_`.
- **NPC director** — A real instance of `DIR_NPC_…` scripts with its own symbol. The class and initialization code he takes from the template. The engine treats it like any other NPC:
  - world-maker (`World::addNpc`);
  - retain;
  - combat, perception and routine work like everyone else;
  - scripts find it by `Hlp_GetNpc`.

  Nothing is taken from the template. His dialogues and the vanilla NPC itself are tied to the template symbol, not to the new one.
- **Conservation.** The engine writes NPC with its symbol index, and the world is read before the variables when loaded. Therefore, the registry has its own entry in the save, `game/symbols`: the view, name, template and index of each character in the order of creation.

  When downloaded, the registry rewinds them before the world loads, and the indexes match. If the index did not match, then the scripts are not the same as when saved, and a loud error goes into the log.
- **The `DIR_Q…` variables of the stage 1** register. Old save without registry record reads as before: `loadVar` enters variable, but through the registry.
- **The template code names its instance.** `self` in the body of the specimen, it is its own symbol. So while the template code creates the director’s NPC, the template symbol indicates a new one NPC (`GameScript::initializeInstanceNpc`). The engine does this for the template itself. Without this, the body, clothes and things go to the vanilla NPC template, and the new one is left without a body, and the game falls on its perception.
- **Debugging** `own_npc`: build NPC on the template and put it in a point. NPC without a body, the bridge does not let the world. The real team is in the layer 2.

**The 1 layer is made ✅ 2026-10-15** (protocol v33, [protocol.md](protocol.md#their-script-symbols-v33)). In-game (`SCENARIO=own`, 1 save, Lobart Farm) - 5 from 5:
- **made:** NPC `DIR_NPC_E2E` modeled on the nameless peasant `BAU_901_BAUER` stands in 3 m in front of the hero, his name is "Peasant", a kind of symbol `npc`;
- **like:** he has a peasant's routine and the same armor. The peasant's code clothed him, not the peasant himself. The peasant in the world is still alone;
- **after_load, again:** after each of the two NPC downloads in place, exactly one, `Hlp_GetInstanceID` gives its own symbol. The before and after variables (`DIR_E2E_A`, `DIR_E2E_B`) store values at the time of saving. The value changed between saves also survived the loading;
- **vanilla:** Hilda and the peasant are the same.

Characters are re-introduced with the same indexes at each download (74649–74651, just behind the script characters).

**Layer 2. Character in the World (Bridge and Protocol).**
- **Team team `story_npc`.** Fields:
  - id;
  - pattern;
  - name;
  - external appearance: body, head, skin, face, armor;
  - guild;
  - level and attribute;
  - stock;
  -  `TA_*` at points of the world;
  - where.
- **Repeat safe.** If the NPC is not present, the bridge will start it. NPC, the one who came from the save remains as it is: the save remembers what happened to him.
- **Storage.** The description lies in the log of the branch, like editing the graph, and goes into play in each session.
- **Validator** check out:
  - permit-pattern;
  - points, objects and appearances exist;
  - level and equipment within the head.

**The 2 layer is made ✅ 2026-10-15** (protocol v34, [protocol.md](protocol.md#directors-character-v34)).
- **Bridge** ([storycast.cpp](../Jivat/ai_bridge/storycast.cpp)).
  - First, check the entire description, then do it NPC:
    - the 1 layer registers the symbol and puts NPC at the `at` point, not the template ordering point;
    - name and guild;
    - dresses through `B_SetNpcVisual` scripts, and the pattern clothes removes and removes;
    - add up (`CreateInvItems`);
    - replaces the template with `ZS_*` records on points (`Npc::clearRoutine`, `addRoutine`).
  - If NPC the bridge is already in the save, the bridge does not change anything and responds `there`, `dead` or `absent`.
- **Server.**
  - [cast.py](../server/src/gothic_ai/cast.py): `Cast` checks the description (`problems`), enters the character and writes the fact of the chronicle `cast`.
  - Description is in the log of the branch by entry `npc` ([story.py](../server/src/gothic_ai/story.py)). In each session, the characters of the branch leave the game before the edits of the count.
  - Console: `cast` - Branch characters.
- **So far from the template:** level, attributes and techniques of combat; the pattern remains with the character.

**In game** (`SCENARIO=cast`,  1 save, Lobart farm) - 8 from 8. Character - Gareth's merchant modeled on a town dweller `VLK_4000_BUERGER`:
- **rejected:** description with Lobart in the template and Lee's face rejected for two reasons, NPC did not appear;
- **made, at:** Gareth in the world, in 2 cm from his point;
- **look:**
  - guild `GIL_BAU`;
  - on dress-up `ITAR_BAU_M`;
  - he has 40 issued gold (together with his 17 template – 57) and 5 apples;
- **day:** the order is exactly what the city is, not the city;
- **again:** repeated `story_npc` responds to `there`, Gareth still single;
- **after_load:** after downloading the save made with Gareth, it is the same: one, with the same name, guild, clothes, things and routine;
- **before:** after downloading the save made before him, Gareth is neither in the world nor in the wicket.

**Tests:** [test_cast.py](../server/tests/test_cast.py):
- check-in;
- the character comes once and follows the saves: in a new session he is requested before the count, the save branch before him without him;
- rejected.

V test_protocol.py — v34.

**Layer 3. Character as a person (server).** The director's character registry keeps it:
- card;
- voice-poll;
- prehistory;
- he knows;
- familiar.

It is read on id NPC by the same modules as for vanilla: persona, knowledge, rumors about friends, trust. The director’s character is the same NPC for them, only the data about him is not from scripts.

**The 3 layer is made ✅ 2026-10-15** (server, no protocol).
- **Personality** — `Person` ([cast.py](../server/src/gothic_ai/cast.py)):
  - card like vanilla NPC: `ru` ("You - ..."), `en` and scales 1–5;
  - `voice` — english description, where it is said that he is male or female;
  - `past` — where he came from and why he's here;
  - `knows` — he knows;
  - `ties` — who knows and how.
- **Storage.** The personality lies in the same log entry of the branch as the body. `Cast` re-assemble personalities only when changing the journal (`StoryPatches.version`).
- **Verification** (`person_problems`):
  - scale 1–5The card begins with "You";
  - voice in English and corresponds to the sex of appearance or pattern;
  - no more than 10 facts and 8 acquaintances, acquaintances are living people of the world.
- **Who reads it:**
  - **card:** `characters.Cards` — one live card of `characters.json` cards and branch characters. It is read by the person, the deals, who is the first answer in the group, the author of quests and the behavioral model (`Traits`);
  - **persona:** `PersonaProvider` builds the persona of the character from his card, background, knowledge and acquaintances. The persona is cached along with the persona, so another character under the same symbol on another branch is another persona;
  - **voice:**  id for TTS – symbol plus description hash (`DIR_NPC_1~4ce617ae`). Otherwise TTS, which keeps the voice on idI'd be confusing two different `DIR_NPC_1` branch-wise;
  - **linkage:** the description of the relationship becomes the connection `social.py` (`Tie.bonds`). News on them go once a day, as on common quests, and friends call each other by name. The new character gets in touch immediately, not in the next session (`Rumors.people_changed`).

**In game** (`SCENARIO=person`,  1) — 6 from 6. Gareth from the 2 layer comes with a personality:
- **persona:** in his person card, background, knowledge and familiar, voice `DIR_NPC_1~4ce617ae`;
- **talk:** the hero spoke to him and his model had it all in front of his eyes;
- **tie:** Hilda and he are familiar from the description (milk and cheese);
- **knows_hilda:** she calls him Gareth next "to him,"and no one calls him "a stranger";
- **after_load:** after saving and downloading, he is the same person with the same voice.

**Tests:**
-  [test_cast.py](../server/tests/test_cast.py): Identity verification; personality in cards, person, voice and connections;
-  [test_social.py](../server/tests/test_social.py): acquaintance from the description and the fact that without him Hilda sees a "stranger", and with him – Gareth.

**Not yet, I'm reading characters:** `lore.json` and finding people by name in `whereabouts.py` is a static list from the world's unloading.

**Layer 4. Director.** The director introduces the character through the 1–3 layers, and the 1 stage quest is already given by him.

**The 4 layer is made ✅ 2026-10-15** ([casting.py](../server/src/gothic_ai/casting.py)).
- **Model summary** — place-book:
  - point;
  - who lives and works there in (accordance with the rules);
  - head;
  - what kinds of species can be introduced: peasant, town dweller, town dweller, mercenary - those for which there is an unnamed pattern in the world, and the clothes of each kind;
  - heads and names;
  - what he's doing: standing, guarding, eating, drinking;
  - and the food (and drink) of the gold 100;
  - who the director has already introduced so as not to repeat.
- **Model responds** single-challenge `propose_character`:
  - who he is, name, appearance;
  - where and what is done day and night;
  - what;
  - card, voice, background that knows which people of the place know.
- **Code builds a character** (`build`):
  - the pattern is an unnamed NPC of this species from the world;
  - guild-like;
  - skin (`FACE_L_…` → `BODYTEX_L`);
  - day from 06:00 to 21:00, night - rest of the time;
  - gold comes first.

  First, the code checks that everything is taken from the summary, then `Cast` checks the description and enters the character. Failure to leave models with reasons, attempts two. The facts of the chronicle: `cast`, `cast_reason`, `cast_rejected`.
- **Quest for a new character** the author of the 1 step is given, without modification. To do this, the validator now asks the game whether NPC, which the edit calls (`Director.with_symbols`), is alive: the director’s character is not in any graph dialogue, and before he was considered not "in the world".
- **Console:** `character <место>` — enter the character and give him a quest.

**In game** (`SCENARIO=character`, preservation 1; the place is the pasture where Lobart spends the most of the day):
- the script model is 10 from 10;
- with a live model (`LLM=chatgpt`) — 10 from 10, with first sentence and character, and quest.

Checks:
- **cast** — character in the world, with his card;
- then nine checks of the 1 stage quest, where the customer is: the quest is made, proposed, issued, the thing found, after downloading the quest on the spot, the hero was paid, the dialogues are no longer offered, the customer knows that the thing was brought.

With a live model, the director invented Brenk - a farmhand in Lobart pasture:
- appearance: bald, with a beard, in peasant clothes;
- day: Day guarded, night - crossed hands;
- you came to "Lobart to ask for work: gold ran out, but I wanted to eat. He agreed to look after the sheep for food and a small fee";
- lobart: Lobart "gave you a job; you talk to him about the payment without swearing, but every time you count the gold you get".

The author gave him the quest "Branck’s Hammer": the hammer fell out when Branck drove the sheep away from the field, and he himself did not move away from the sheep.

**Tests:** in [test_casting.py](../server/tests/test_casting.py):
- summary;
- abandonment and repetition;
- what the code takes on;
- identity and facts;
- quest of the author of a new character.

**Next steps:**
- **reason:** the character is currently introducing the console or e2e. When and where to enter it yourself, the director decides at the stage 4;
- **variety:** more types and conditions of the day (shop, work at the workbench), and for the merchant - trade in his goods;
- **name-search:** `lore.json`  `whereabouts.py` so that the character can be found by naming him.

Protocol: v33 – 1 layer ( `own_npc`), v34 – layer 2 (`story_npc`).

### 3. Events and chains

Triggers in the bridge and the quest stage. Chain from 2–3 quests: the merchant stole the goods → find the thief → his camp.

Verification:
- each trigger is triggered by its own event;
- chain goes through;
- the death of the customer in the middle repairs.

**Device (solution 2026-10-15).** Like in 2, four layers. Each layer has its own correction, with its own tests and its own e2e. The lower layer knows nothing about the upper layers:
- bridge triggers don't know about quests;
- the Quest Model Does Not Know About the Language Model.

**The example we check is the Gareth chain of the merchant** (stage-piece 2):
1. **"Stolen goods".** Gareth's goods were stolen. Three stages:
   - finding a thief is going to the place where he hides;
   - return the goods - the goods of the hero: killed the thief, took or bought;
   - gareth takes the goods and pays for them.
2. **"Camp".** The thief said where he came from. Gareth asks to clear the camp before they come back. The quest opens when the first is handed over. Target: All the gangsters in the camp are dead.

**Layer 1. Triggers in the bridge (engine and protocol).**
- **Programmes without dialogue.** Now the programs are performed only in the hooks of dialogues (`DialogGraph`). It's the general part of it — `StoryRuntime`:
  - VM current session;
  - interpreter;
  - scripting;
  - testing expressions and programs when receiving;
  - director-variables.

  Dialogue and triggers use it in the same way. `self`  `other` is set for the duration of the program and then returned.
- **Trigger** — new operation `graph_patch`, `trigger`:
  - `id` — name `DIR_…`;
  - `on` — event;
  - `npc` — who will be `self` (optional);
  - `when` — condition count;
  - `steps` — program like a director's dialogue;
  - `repeat` — run off; default trigger is a one-off.

  `steps: null` removes the trigger.
- **Events** (`on`):
  - **`state`** —  4 is checked once per second. `self` — NPC trigger or hero, `other` is a hero. It's covered:
    - hero (`Npc_HasItems`);
    - hero in or near a place NPC (`Npc_GetDistToWP`, `Npc_GetDistToNpc`);
    - day (`Wld_GetDay`, `Wld_IsTime`);
    - plot-stage;
    - death NPC (`Npc_IsDead`).
  - **`death`** —  `self` is dead, `other` is a killer if there is one. This is for the purpose of "kill five wolves anywhere": the condition looks at the guild or specimen of the deceased and at the one who killed the wolf. The source is the same bypass of the world that sends `npc_died`.
  - **`dialog`** — dialogue or response worked, vanilla or director: `node`, `self` — NPC, `other` – hero. This is the entrance to the vanilla weave (stage 5).

  A new event is a new spring in the bridge and a new name in the bridge `on`. The format of the operation remains the same. Later added: item used (`use`), change of chapter, entry into the world.
- **Counter and preservation.** Each trigger has its own variable director with the same name: how many times it worked. It is set up by the 2 (`OwnSymbols`) symbol registry and the game saves it like the rest of the game `DIR_…`. Therefore:
  - **single-time** the trigger is triggered when the condition is correct and the counter is equal 0. After downloading the save, where it has already worked, he is silent. If you don’t have time to work, it will work;
  - **repeatable** it works on the transition from "false" to "true". What was before loading, does not count: the bridge does not consider news of the death of a busy world;
  - conditions and programs read the counter as a variable: "trigger worked" is `["var", id]` ≥ 1.

  There is no separate repository: the truth is in the save, edits in the log of the branch, like everything else. Each trigger takes up one registry symbol. The reserve in 1024 symbol will be enough for hundreds of quests, but you will need more - the stock rises.
- **Peace.** Trigger lives in the world it was made for (`world`). In another world, his condition is not checked.
- **Checking at the reception** — the same as the director's programs: names, number of arguments, writing only in variables. `choice`  `clear_choices` is not accepted outside the dialogue: there is nowhere to stand the answer option.
- **Error of execution** log-and-server. The counter is still growing: otherwise, the half-executed program would repeat 4 once per second.
- **Game → server: `trigger_fired`** (`id`, `count`, `npc`, `other`, `error?`). The server writes it in a chronicle (fact `triggered`). But the truth about the stage is in the save variables: after downloading or breaking the connection, the server reads them through `story_state`, rather than relying on messages.
- **Server:**
  - [protocol.py](../server/src/gothic_ai/protocol.py) — operation;
  - `triggers.py` — triggers as data and ready conditions: hero at the point or at NPC, hero subject, NPC dead, day has come;
  - the validator accepts the operation with the same checks as the programs: story NPC, `KAPITEL`, reward limits.
- **Debugging** `triggers` — trigger list: condition now and counter.
- Protocol v35.

In-game verification (`SCENARIO=trigger`):
- the trigger for each event: object (`player_take`), place (`teleport`), hour (`time`), death of one’s NPC (`kill`), dialogue (`choose`);
- one-time after downloading does not repeat, and did not have time to save the work;
- repeatable activates at each entrance to the place.

The performer is removed from `DialogGraph`, so you need to regress the dialogues: `authored`, `graph`, `programs`.

**The 1 layer is made ✅ 2026-10-15** (protocol v35, [protocol.md](protocol.md#directors-triggers-v35)).
- **Bridge:**
  - [storyruntime.cpp](../Jivat/ai_bridge/storyruntime.cpp) — `StoryRuntime`: VM, interpreter, uplift, checks, director variables and `Bind` for `self` and `other` outside of dialogue. `DialogGraph` he's using it now;
  - [storytriggers.cpp](../Jivat/ai_bridge/storytriggers.cpp) — `StoryTriggers`:  `state`, `death`, `dialog`, counters, `trigger_fired`, debugging `triggers`;
  -  `DeathScan` ([deathscan.h](../Jivat/ai_bridge/deathscan.h)) is now used by `StoryWorld` to find the dead `npc_died`;
  - `graph_patch` disassemble the bridge: `trigger` operations – triggers, the rest — `DialogGraph`. Triggers are considered without a server.
- **Server:**
  - [triggers.py](../server/src/gothic_ai/triggers.py): trigger as data, ready conditions, fact `triggered`;
  - validator: operation `trigger`, its counter is a variable, its program writes variables with a "nobody" record that does not die with the NPC. What the program gives to the hero, is considered to be `hero`not only through `other`;
  - console `triggers`.

**In game** (`SCENARIO=trigger`,  1) — 8 from 8, from the first run:
- **start:** trigger without a condition worked immediately and once and put the saw on a point next to;
- **item:** the hero picked up a saw, the trigger "saw the hero", his `self` is a hero worked;
- **place:** the repeatable place trigger worked at the input, didn't work while the hero was at another point, and worked again at the second input (1, 1, 2);
- **dialog:** hilda’s dialogue trigger worked when choosing his `self`;
- **after_load:** after saving and loading all counters and marks are the same. The first trigger didn't work again, although the condition is correct. The trigger of the place did not work, although the hero loaded inside. All six are in place, not one broken;
- **place_again:** entering the place after loading is considered further (2 → 3);
- **hour:** the trigger for the time of day went off when the clock hit 14:30;
- **death:** the hero killed the director's NPC, triggered the trigger for his death: `self` - deceased (symbol 74649), `other` - hero.

**Regression of dialogues** save 1: `authored` — 9 from 9, `graph` — 13 from 13, `programs` — 17 from 17.

 `graph` falls on `main` on new game: Xardas begins his important dialogue and stays "in dialogue". Therefore, e2e is racing on preservation.

**Tests:**
- [test_triggers.py](../server/tests/test_triggers.py): operations and conditions, validation checks, fact `triggered`;
- in test_protocol.py — v35.

**Layer 2. Quest as an object (server).** One quest model from which code builds graph primitives. There is no separate quest artist: the bridge and the count are performed.
- **Quest** (`questbook.py`):
  - id `DIR_Q<n>`;
  - customer;
  - journalism;
  - stage;
  - reward;
  - deadline;
  - after which quest it opens.
- **Stage:**
  - journal;
  - goal;
  - what the customer knows.

  All goals are achieved – the next stage begins. The last one closes the quest.
- **Goals** — code-checker:
  - **`bring`** — bring the NPC item to the customer or another: his dialogue is offered while the subject is in the hero’s possession;
  - **`talk`** — talk to NPC: His dialogue at this stage;
  - **`reach`** — get to a place from the place book or to NPC: the trigger `state` distance;
  - **`have`** — get an item by any means (kill, take, redeem, find): the `state` trigger `Npc_HasItems`;
  - **`kill`** —  NPC director dead (thief, camp gangsters): trigger `state` over `Npc_IsDead`. It is their own: their symbols are loaded, and the creatures under the tag (`story_spawn`) the bridge does not recognize after loading;
  - **`wait`** —  N days passed: `Wld_GetDay` trigger and start day.
- **Failure:** deadline. Trigger by day puts `LOG_FAILED` and makes a log entry.
- **Code builds from quest:**
  -  `DIR_Q<n>` – status as in vanilla quests; `DIR_Q<n>_S` — stage; `DIR_Q<n>_DAY` — stage-day;
  - issuance, stages and delivery dialogues;
  - triggers of goals and stages;
  - journal.

  The completed goal is the counter of its trigger (or stage, for the dialogue goals). The stage closes its trigger when all its goals are achieved.
- **Storage.** Description of the quest lies in the log of the branch with the entry `quest`, next to the edits that are built from it. The character is also on record `npc`. Only edits are left in the game. The built is not rebuilt: the game goes according to what is already in the branch, even if the code of construction then changes.
- **Pre-application verification** — beyond the current validator:
  - **passability:** customer and NPC targets are alive, items and places are in the world;
  - **completeness:** the code passes the quest itself - each stage is achievable and leads to the next, the latter closes the quest;
  - **reward** for the entire quest within a chapter.
- **What the customer knows:** what I asked for and what I saw myself, the change. How the hero progresses, he knows only from his words: the truth is in the code, the convictions of the characters NPC.
- **The quest of the stage 1** ("find and bring"is) built through this model: one stage, the goal `bring`. Quests of already running branches are read on the facts of `authored`, as now.

Verification:
- e2e `authored`  `character` is unchanged and is unchanged;
-  e2e `stages` is a three-stage quest from the script: reach, get, bring. After downloading in the middle, the quest is at the same stage.

**The 2 layer is made ✅ 2026-10-16** (server, no protocol; [questbook.py](../server/src/gothic_ai/questbook.py)).
- **Description** — `Quest`, `Stage`, `Goal`, `Talk`:
  - quest: customer, theme, issue dialogue, stages, award, term, after which quest it opens;
  - the quest has two more texts for the customer’s conversational model: `knows` – what he knows from the beginning (his trouble), `asked` – what he asked for;
  -  `remember` Quest – What NPC will remember after it.
- **Delivery.** The last stage ends with a conversation: there is exactly one goal-dialogue (`bring` or `talk`). Her dialogue is the end of the quest: it is offered when the remaining goals of the stage are fulfilled, pays and closes the quest. So the ending is NPC dialog, and repairing the 3 layer will understand it as the end of a script quest.
- **What's building `build`.**
  - Variables: `DIR_Q<n>` (status), `_STAGE`, `_DAY` (if there is a purpose to "wait"), `_DUE` (if there is a term), variables of goals-dialogues.
  - Dialogues: `_GIVE`; stage-goal `_S<k>G<j>_D`; surrender `_DONE`.
  - Triggers (Layer 1): Goals of the World `_S<k>G<j>`; stage `_S<k>`; deadline `_LATE`.
  - Log entries: Stages begin with `B_LogEntry` entry, goals can add their own.
  - The thing with the dot is put there when its stage begins (`Wld_InsertItem`).
- **Pre-application verification** — `problems`. Code goes quest like a hero:
  - who has been killed by now;
  -  `bring` without a point requires `have` before it is available;
  - killing to "kill," then not talking;
  - you can only kill your characters (`DIR_NPC_…`);
  - the NPC storyline is not touched;
  - point placebook;
  - award, term and subject matter within.

  Then the built edits are checked by the validator. It is aided by the 1 layer: trigger programs write the stage and goals, so the stage "dialogues can be suggested".
- **Storage.** `StoryPatches.make` sends all the edits to the quest by one `graph_patch` and writes to the log branch record `quest` and edits. If the game refused one, it receives the twig edits again: nothing remains from the quest.
- **`QuestBook`.**
  - He's leading a `dialog_chosen` quest and `trigger_fired`. The facts of the chronicle: `story_quest`, `_given`, `_stage`, `_done`, `_failed`.
  - If the message is lost (the server was unavailable), before talking to the customer, the book is checked with the save variables (`settle`).
  - The customer knows what he asked for and what happened.
- **Author of the stage 1** builds your quest as `Quest`: one stage, the goal of `bring`, the thing with the point. Quests made before the book remain in the branch as they were (`OldQuest`, in fact `authored`).
- **Console:** `author` — book quests, their state and stage.

**In game** (preservation 1):
- `SCENARIO=stages` — 7 from 7, from the first run. Hilda saw a stranger in the yard:
  - **made, given:** the book accepted the quest, its status 0, the dialogue of the issue in the menu; issued - status 1, stage 1;
  - **reach:** he came into the yard, stage 2, and the broom lay at a point elsewhere (`FARM1_SHEEP`);
  - **after_load:** after saving and loading the 2 stage, trigger counters 1, 1, 0, 0;
  - **have:** hero picked up a broomstage 3;
  - **done:** she brought Hilda - she took the broomstick, paid 10 gold and 20 experience;  2 status, no Quest dialog is offered;
  - **knows:** her model knows the hero did the job and she's paid.
- `authored` — 9  9, `character` — 10 from 10: 1 stage quest now builds book.

**Tests:**
- [test_questbook.py](../server/tests/test_questbook.py):
  - build the quest in three stages and goals of all kinds;
  - checks;
  - the book makes the quest and leads it;
  - save-check;
  - drop-back;
- test_authoring.py and test_casting.py in the book.

**Layer 3. Repair of the director's quests (server).**

**The 3 layer is made ✅ 2026-10-16** (server, no protocol; [questbook.py](../server/src/gothic_ai/questbook.py), [director.py](../server/src/gothic_ai/director.py)).
- **Dead end looking for a book** by the description of the quest, not `Story` by the values of the variables. Triggers write stages and don’t die, so value analysis doesn’t see the order of the goals.
- **Dead end** —  `LOG_RUNNING` quest, in which an early unmade dialogue goal (`bring`, `talk`, including surrender) of the current or future stage belongs to the deceased person NPC. `kill`, `reach`, `have`, `wait` cul-de-sacs. One dialogue, the first dialogue, is repaired; after the book is over, he looks for it again.
- **Renovation summary** — theme, the deceased and the murderer, the journal of the stages passed, the current stage and the remaining goals in words, the dialogue of the deceased and his remarks. The model chooses only the reward: E1 – gold, E2 – experience. Mandatory effects are not included in the choice.
- **Candidates** — live non-story NPC of other targets of this quest and the deceased's neighbors (`story_nearby`), including the director's characters.
- **Transfer** — `add_node` with the same id (`_DONE` or `_S<k>G<j>_D`), new NPC and model words. The code saves the condition, the transfer of things, and the variables; changes the text of the journal, retaining its status, and leaves the selected award within the original. Validator allows id replacement only when repairing its quest (`repairs=quest`).
- **Storage** — new `quest` record with the same id and new node via `StoryPatches.make`: description and dialogue are applied together, game failure rolls back editing. The last entry of the description wins; the repair list stores the purpose, deceased, successor and cause. When loading, the edits are applied in order, so the successor dialogue remains.
- **Closure** — `LOG_OBSOLETE` or `LOG_FAILED` and recording `journal_now`. The book checks the status with the save via `settle`, writes the fact of the chronicle and shows the state of `obsolete` or `failed`. Triggers require `LOG_RUNNING` and will no longer work.
- **Who knows** — successor remembers the work accepted; `situation` he reminds me of what he is waiting for, and after the change – what the hero did and who paid for it.
- **Connection** — `Director(book=...)` checks the book after death and download.  `dead_end`, `repair_rejected`, `repair`, `unrepaired` facts are the same as in `quest` — `DIR_Q<n>`. Model and repair of scripts former; the book is the quest of the same id and variables.

**In game** (1 saving, finished v35 build, scripting model):
- `own_repair` — **18 from 18**. Hilda gives a quest of three stages; hero reaches the courtyard (`FARM1_OUT`), begins the 2 stage, Hilda dies. The offer to give the change dead is rejected, Lobart takes it:
  - same `_DONE`, condition, broom transfer and variables; reduced from 10 Gold and 20 Experience to 10 Gold;
  - after saving and loading the 2 stage, Lobart still has the change;
  - hero takes a broomstage 3; Lobart takes her and pays her, `LOG_SUCCESS` status, stage 4;
  - quest dialogues no more, book shows `done`, `situation` talks about errands completed and fees paid.
- `repair` — **13 from 13**: script repair works as before.
- `stages` — **7 from 7**: the book quest without repair goes as before, including downloading at the stage 2.
- E2e re-checks the absence of the game and `pytest` right before the game launch: during the start of the server, the game could take another session.

**Tests:**
- [test_questbook.py](../server/tests/test_questbook.py): drop-off; `bring` mid-stage; goals, including the dialogue heard; `kill` deadlock; save-and-record; transmission with previous id and mandatory effects; closing in `obsolete` and `failed`, checking with save; drop-back.
- [test_director.py](../server/tests/test_director.py): refusing the dead and passing it on to a living neighbor;  NPC among candidates; reward E1 or E2; knowledge of the successor and completion; two dialogues of one deceased are repaired in order; repair after loading and reproduction of the last node;  id is only allowed to repair your quest.
- Two files are **44 test-passed**, of which **16 new**.
- Full `pytest` before PR — **710 passed, 11 missed**; `ruff check` pure.

**The 4 layer is made ✅ 2026-10-16** (server, without changing the protocol and engine; [chains.py](../server/src/gothic_ai/chains.py)). **Step 3 done.**
- **`ChainAuthor`** asks one model for one `propose_chain` tool: `cast`, 2–3, and QQ `reason`. Two attempts; failure with causes returns to models.
- **Summary** uses the card, items, chapter and award limits of the average author. To its places nearby are added uninhabited places within 200 m, only up to ten: 40 m short assignment at Gareth's house contained only residential spaces. Place type and employment patterns are visible. The award is limited to each quest separately.
- **Before installing characters** code checks the structure, roles, places, things and source of the goods.  `bandit` is prohibited from `house`, `yard`, `street` and any place where someone’s routine is. Quests go `questbook.problems` with live NPC stubs of roles; the previous quests are already in `ground.quests`. `npc` allowed only from a summary, role or as a customer; `kill` the role is played by all characters, the place points select the code.
- **casting** A person with a name gets a given look, place and `about`, and his model comes up with a personality, appearance, voice and routine. `carries` code.  `bandit` Group is built without a model: nameless template `BDT_…_BANDIT_…`, `GIL_BDT`, `ITAR_BDT_M`, no one's head and face, the name "Bandit", different points of the same place day and night. The roles already assigned, including part of the group, are re-run along with their roles id; they're not re-installed.
- **Book** gets all quests via `QuestBook.make_chain`: one `graph_patch` and one `quest` entry for each. The game's failure rolls back the entire package; there is no chain in the book. Customer One, `after` puts the code in order.
- **Console and chronicle:** `chain <npc>` creates and displays a chain; `author` sees it as a regular book quest.  `chain` facts store roles → id characters, id quests and the reason; `chain_rejected` — number of attempt and cause.

**In game** (1 preservation, finished assembly v37):
- `chain`, `LLM=fake` — **17 from 17**. "Camp:" "separate `propose_chain` and `propose_character` scripts, a thief with a saw, three bandits; first camp in the courtyard rejected, repeated accepted. The first quest is completed, the second opened only after surrender. Save and download after the death of one bandit kept the stage, all variables and trigger counters; the other two survived. Second quest is over, Gareth knows how to complete both. The hero survived.
- The [play_book_chain](../server/src/gothic_ai/scenarios/story.py) Common Pass reads the book's goals: moving, picking, killing, dialogue and time. To obtain goods from the corpse, the available v37 means are used: transfer from the inventory of the deceased with a check of quantity, then `player_drop`/`player_take` with waiting for animation. Hero's health boosted by debugging team; there is no need to approach the murder camp.
- **`LLM=chatgpt`, run-off** (`gpt-6.1-sol`): proposal accepted on the first attempt, both quests passed by a common passage, the second opened after the first delivery. But the model did not have new people (`cast: []`: Mallet and hammer at the mill), so he did not check the live casting.
- **`LLM=chatgpt`, second run - 12 from 12.** Author can now ask new people: `chain(npc, new_people=True)`, in console `chain <npc> new`. Then the summary says that the chain needs a new person or camp, and an empty `cast` - a refusal with a cause.  `chain` script always asks for this.
  - **Role of the role:** buyer (`townsman`, `FARM1_SHEEP` pasture), to whom Gareth sold forceps with a cracked sponge; he's got a forceps `carries`. The casting model made him Brenka, a city dweller with a card and routine.
  - **"Fair price":** talk to the customer and give the answer to Gareth. 10 gold, 25 experience.
  - **"Replacement tongs":** take spare forceps from the mill → take the buyer → take the cracked ones from him and return Gareth. 25 gold, 50 experience.
  - Accepted on the first try, Branck is in world with forceps, second quest closed until the first, both passed, Gareth knows about the execution.
- Regression on the same save and build, one start: `stages` — **7 from 7**, `own_repair` — **18 from 18**, `character` — **10 from 10**.

**Tests:**
- [test_chains.py](../server/tests/test_chains.py): analysis; refusals on roles, places, living places of bandits, things and their sources, reward and strangers NPC; live stubs, previous quests and `after`; repeat with already assigned roles and partially set group; chain existing folks.
- [test_casting.py](../server/tests/test_casting.py), [test_cast.py](../server/tests/test_cast.py): the given role and things, the bandit, the group at different points, the continuation after partial refusal.
- [test_questbook.py](../server/tests/test_questbook.py), [test_story.py](../server/tests/test_story.py): one package of all quests, rejections before sending, game rollback, book recording and closed to the success of the predecessor.
- Full `pytest` before PR, one launch — **824 passed, 11 missed**; `ruff check` pure. Prior to game runs, target files — **96 test-stopped**; additional Chain Case Without New Roles Enters Full Launch.

**Not in the stage 3:**
- the order to kill creatures ([quests.py](../server/src/gothic_ai/quests.py)) and the task ([contracts.py](../server/src/gothic_ai/contracts.py)) remain as is. They will be transferred to the quest model when the author needs them. Lies about fulfillment will become a property of giving "at word" – this is the stage 5;
- your items (letter, stolen goods as a separate thing): a copy of the item from the template in the register of symbols, later;
- reason for the chain - stage 4.

Protocol: v35 - layer 1 (`trigger`, `trigger_fired`).

### 4. Director-writer done, 2026-10-16

The cycle decides when and what to enter: on occasions, within the budget and the canon. Quest, chain and character can also be entered by a team from the console (`author`, `chain`, `character`). Builders already have: `Author`, `ChainAuthor`, `Casting`, book and repair stages 1–3. Stage 4 it just decides **when**, **whom** and **what**.

**Device (solution 2026-10-16).** Like 2 and 3, each has its own edit, tests and layers e2e. The lower layer knows nothing about the upper layers:
- reasons don't know about the model;
- the director’s decision does not build quests by itself, but calls for stage builders 1–3.

The protocol doesn't change: the bridge already gives everything you need. Where the hero is `Npc_GetNearestWP` via `story_eval`, the head is `KAPITEL` via `story_state`, the actions are chronicle.

**The example we're checking on** (1 save, Lobart farm, head 1). The hero comes to the pasture for the first time. The director sees the reason, the budget allows, and the model decides that there is a need for a chain from one of the people of the pasture, and comes up with a plan. Code builds it through `ChainAuthor`. The second reason awaits the opening of the budget while it remains fresh. After downloading, the director doesn't see the pasture as new.

**Layer 1. Reasons (server).** `occasions.py`,  `Occasions` class: follows the world and writes occasions in the chronicle. The model doesn't know about them yet.
- **Where's the hero.** Once in 5 seconds, the nearest point of the hero (`Npc_GetNearestWP`), according to it, the place is from the book of places. Place changed and lasts 10 seconds - the hero in it.
- **Types of reasons:**
  - **`arrived`** — the hero for the first time on this branch came to a place where someone lives (someone's routine), or to a place of the type `camp` or the other `cave`. Where it has been, it stores the fact of `visited`, so after downloading the place is not new;
  - **`chapter`** — `KAPITEL` grew. Check once in 30 seconds and after download;
  - **`deed`** — the hero’s act from the chronicle: he killed a man (not a beast), his lies were revealed, he surrendered the director’s quest or scripts. What facts are considered an act - a list in the code;
  - **`quiet`** — the hero’s game day was not happening next to him: no reason, no director’s line.
- **The reason** — chronicle `occasion`:
  - look;
  - place, point and who is nearby;
  - game-day;
  - for `deed`, the very fact.
- **queue.** The reason is waiting for the director to be free and the budget open. Obsolete are discarded: the hero left the place `arrived` or `quiet` further than 50 m, the occasion was a game day. The queue collects close events: the collection is completed after 10 seconds without new reasons and lasts no more than 30 seconds. Leads the best in seniority `deed`, `vanilla`, `chapter`, `arrived`, `quiet`; the rest of the fresh go with him one solution.
- **While there is a dialogue or screensaver,** no reason to be checked: same check as repairs (`Director.busy`).
- **Console** — `occasions`: where the hero, the reasons in line and the latest occasions.

Checking – e2e `occasions` on saving 1:
- the hero came to a new place - one reason `arrived`;
- I left and came back, there's no reason;
- preservation and loading – the places where he was, the same, there is no reason;
- `KAPITEL` polished — `chapter`;
- hero killed — `deed`;
- clocks moved forward day — `quiet`.

**The 1 layer is made ✅ 2026-10-16** (server, without model, protocol and engine changes; [occasions.py](../server/src/gothic_ai/occasions.py)).
- **Observation:** the closest point of the hero through the usual `story_eval` times in 5 seconds, the place from `PlaceBook`, the shutter speed of 10 seconds.  `SELF` Context: A Specific Symbol of a Person Cached for a Session `story_people`; self-expression `HERO`. This same package returns a real hero symbol for distances to live residents. Chapter and game clock read from `story_state`, `KAPITEL` – once in 30 seconds and after download.
- **Facts of the branch:** every first-time visitor gets a `visited`; `arrived` it arises only at places with the orders of people, camps and caves.  `chapter` facts keep the original chapter for no reason and subsequent growth. `occasion_clock` keep the beginning of the day quiet; new `story_quest`, `chain` or former `authored` resets the countdown, including when saved until the next survey.
- **Acts of action:** `found_out`, `story_quest_done`, previous `authored_done` confirmed by `claim` (`truth=True`, `believed=True`) after successful scripting quest. False surrender is not an excuse. For the murders, the chronicle transfers the `monster` trait from an already existing `hero_kill` to `died`: people are counted, animals are not, including under the label of the director.
- **The reason** contains a view, place, point, living inhabitants nearby, game day, hour and minute; act preserves the original fact. `await occasions.next()` waits for fresh occasions to be collected without dialogue and screensaver, returns the presenter with the rest to `also` and removes the whole group from the queue. Any reason lives less than a game day; local causes are discarded outside 50 m from points of place (`NPC_GETDISTTOWP`). Before issuing time and distance are checked again.
- **Downloading** clears the queue and restores visits, chapter and clock from the chronicle. The response of the request from the previous branch is discarded; the pre-recorded reasons are not returned to the queue.  `occasions` console shows the hero's place, queue and final reasons. Surveillance is enabled in `serve` by default, `--no-occasions` is turned off regardless of repairs.

**In game** (`SCENARIO=occasions`, `LLM=fake`,  1 preservation, finished assembly v38) — **6 from 6**:
- he came to Cavalorne (`XARDAS_GOBBO`), withstood real 10 seconds - exactly one `arrived`;
- he went to the tower of Xardas and returned, there is no second reason;
- save and download saved both `visited`, the number `arrived` remained 2, the queue is empty;
- debugging `KAPITEL` from 1 to 2 yields one `chapter`;
- the killing of `BDT_1015_BANDIT_L` by the hero's hand gave one `deed` with the original `died` fact and `monster=False`;
- transfer of the clock to 1441 game minute gave one `quiet`.

**Tests:** [test_occasions.py](../server/tests/test_occasions.py)  `fake_game.py`: Exposure and change of points of one place; visitation and save; housing, camps and caves; baseline chapter, growth and survey period; deeds and beasts; day of Silence and New Quests; priority, 50 m and day limits, dialogue and screensaver; freshness before issuance, temporary game error and downloading during the request. Targeted tests together with [test_chronicle.py](../server/tests/test_chronicle.py) — **37 passed**.  `pytest` before PR, one run - **872 passed, 11 missed**, 202,58 s; `ruff check` pure. The full set was executed in Mac after the 75 ("Ryzen is busy"), the game and `pytest` were launched in turn after waiting.

**Layer 2. Director's decision (server, model).** `showrunner.py`,  `Showrunner` class: Takes the occasion, decides whether a line is needed, and if so, which one and who has it. It's being built by stage builders 1–3.
- **Budget - before the model.** Clean Code Rules, Chronicle and Book:
  - open lines of the director (quest or chain, not yet surrendered or closed) – no more 2;
  - lines per chapter - no more 4, new characters per chapter - no more 8, bandits are considered piecemeal;
  - between the lines – at least a game day and 15 minutes of real time;
  - one customer has one open line of director.

  When the limits of open lines or lines of the head are filled and during pauses, automatic occasions remain in the queue with the usual freshness period. `story_state` this test is not read more than once `poll_s`; the real pause is calculated by the hour. Failure dependent on the cause (e.g., no free live customers) and explicit `pitch` still get `line_skipped` with cause without model.
- **Model summary:**
  - theme: View Where, When, for `deed` - What the Hero Did;
  - "at the same time": the rest of the fresh reasons of the group, their places, events and prescription; the whole group is retained in the fact of the outcome and is considered to have been used;
  - where the hero: the place and his appearance, who lives there (cards), places nearby;
  - chapter, day and hour;
  - open quests: scripts (journal topics) and director (theme, stage);
  - the Last Acts of the Hero in the Chronicle;
  - what the director has already done on this thread: themes, customers, his characters — so as not to repeat themselves;
  - how much budget is left;
  - candidates for customers: live, not plot, near the place of the occasion, without an open line of the director.
- **The answer is one challenge `propose_line`:**
  - `kind`: `quest` (one assignment, `ChainAuthor`), `chain` (chain, `ChainAuthor`), `stranger` (new person in place and his errand `Casting`, then `ChainAuthor`), or `none`, now you don’t need anything;
  - `giver` — candidate;  `stranger` - a place;
  - `new_people` —  `quest` and `chain`, including bandits; `stranger` he only creates his own customer;
  - `premise` — what happened and why now, 2–3 phrase;
  - `reason`.
- **The plan goes to the builder.** `ChainAuthor.chain` and `Casting.character` get `premise` in their summary ("Director's Plan: ...") and write a quest around it. Their checks and attempts remain.
- **Canon - after the model, before the builder:**
  - the customer from candidates, the story NPC director does not touch (`Rules.plot_npc`, as a validator and `storyguard`);
  - heads do not get ahead: the customer and places are those that are now;
  - the new character does not take the name of the man of the world.

  Failure to leave models with reasons, attempts two. If the builder failed, it is a `line_failed` fact and the occasion is considered used.
- **Chronicle:** `line` (reason, view, customer, plan, quests, characters), `line_none`, `line_skipped`, `line_failed`, `line_rejected`. The budget reads them.
- **Console:**
  - `lines` — line and budget;
  - `pitch` — the reason for "now" in the hero's place, past the queue, but not past the budget.

Check – e2e `showrunner` on saving 1, scripting model:
-  `arrived` - `quest` or `chain` line with the idea, quests in the book, its customer is a candidate summary;
- explicit `pitch` during pause is `line_skipped` ("early");
- hours ahead, the new `arrived` waits for a real pause in the queue without an outcome and a model;  901 second of budget hours – model responds to `none` `line_none`;
- canon failure - story NPC in `giver`, second attempt passes;
- save and Load – Budget and Lines Same.

**The 2 layer is made ✅ 2026-10-16** (server, without changing the protocol and engine; [showrunner.py](../server/src/gothic_ai/showrunner.py)).

- **Solution:** `Showrunner.run` checks the budget before issuing a `Occasions.next` group, asks for one `propose_line` on its `showrunner` connection, checks the canon and calls the builder. Closed budget leaves reasons in line and writes a line in the log. After the Canon Rejects, the Model Gets Reasons; two-way. Download cancels unfinished solution of the previous branch. Reprocessing any used occasion of the group returns its last result without the model and builder.
- **Branch budget:** limits - Module constants. `line` stores chapter, game day, hour and minute, `wall_time`, id quests and characters. Openness is `QuestBook.progress`: a line is closed when all of its quests are surrendered, failed or closed. Open lines and pauses move between chapters; number of lines and new people counted in this chapter. People left behind after the failure of the builder are included in the budget through the `line_failed`; each bandit is a separate id. At zero free places for people, orders of existing customers remain available.
- **Summary and canon:** the occasion with the initial act, places and their types, residents with cards, current time and chapter, open script and own quests, recent actions, previous topics and customers, their characters and the rest of the budget. Candidates are alive, near and without an open line; story-people excluded. Their characters are also involved without a schedule. Unknown customers, locations, incorrect structure and budget overruns are rejected to builder. `Cast.introduce` checks the matching of the name with the people of the world and their characters; unnamed bandits remain.
- **Builders:** `Author.quest`, `ChainAuthor.chain` and `Casting.character` accept optional `premise` and add "Director's Plan: ..." to the summary. The chain conveys the idea to its nominal roles. `max_people` limits the total number of roles before casting, including bandits and already ready retry roles. `stranger` first he creates a man by design, then his commission.
- **Inclusion and console:** at the time of the 2 layer, the automatic cycle was switched on by a separate flag. The 3 layer below includes it by default;  `lines` (lines, openness and budget) and `pitch` (the reason is now in the hero’s place, past the queue, with a regular budget are available).

**In game** (`SCENARIO=showrunner`, `LLM=fake`,  1 preservation, finished assembly v38) — **13 from 13**:
- real `arrived` in a new residential area `XARDAS_GOBBO`; Cavalorn selected from candidates;
- first sentence with `PC_PSIONIC` storyline rejected, reasons came in second attempt;
- `quest` the author has a plan, the idea is in his summary, `DIR_Q1` is in the book, the line is open;
- the second occasion on the same day gets `line_skipped` ("early") without a new model call;
-  1440 game minutes and 901 second fake hours — `line_none`;
- preservation and loading keep line, openness, quest and budget balance.

Regression on the same preservation, in turn: `occasions` — **6 from 6**, `chain` — **17 from 17**. The engine was not going, the live model was not used.

**Tests:** [test_showrunner.py](../server/tests/test_showrunner.py) — **37 passed**: budget constraints and rejection without a model, the boundaries of both pauses, openness on the book, summary and candidates, failures of the canon and the second attempt all kinds of design and `none`, builder failure and remaining people, budget recovery and boot cancellation, `pitch`. Author, chain, casting and name tests – **70 passed**, including the plan in the summary and the bandit limit. `ruff check` server-clean.

 `pytest` before PR, one run - **915 passed, 11 missed**, 200,89 s After the code 75 ("Ryzen is busy") is executed on the Mac; each game and the full set are launched after waiting for the processes, in turn.

**Layer 3. The director is on and live runs - done ✅ 2026-10-16.** Server, without changing the protocol, engine and agreed budget limits.

- **A normal game:** `serve` starts `Showrunner.run` by default, turns off `--no-showrunner`. Previous `--showrunner` flag removed.  `--scenario` suppresses the normal cycle; the director’s scripts manage their own challenges.
- **Mistake doesn't stop the game:** unexpected exception when issuing a reason, reading the world, answering a model or building falls into the log with the track. The associated cause gets `line_failed` with the cause, the cycle takes the next. Temporary `GameError` when given a reason, leave him in line. `CancelledError` when the server is stopped, it goes up, including simultaneously with the loading.
- **Loading in the middle of a building:**  `Loading` processor synchronously writes `line_failed` to an older branch, before asynchronous cancellation and before `Session`. Characters and quests - the difference of registers before and after the beginning of construction. People take people's budgets; created quests take up the line budget, open spaces and both pauses. Cancelled corutina does not re-write, late error of the old builder does not fall into the new branch. The test switches the branch without a single `await` after `Loading`, checks the empty new branch and the old budget when returning to the old one.
- **Live script:** `SCENARIO=showrunner_live LLM=chatgpt`, save-game 1. It creates real `arrived`, kills a person and changes `KAPITEL`, launches production `run()` and waits for the outcome in the chronicle. `decide()` doesn't call. Every `line` passes through `play_book_chain` until the next occasion; then the game clock goes for a day, the director's embedded clock goes for 901 second. During the debugging passage and preparation of the next occasion, the consumer is stopped, the observer continues to work; the place manages to settle, the official reasons for training are cleared before a new stimulus. Recording the outcome stops the consumer immediately so that he does not take an extra reason and did not spend a live model.
- **Chronicle and book:**  `line_none` has the entire model answer, including the design and cause. The order of the line quests is maintained from the builder, including the `DIR_Q9 → DIR_Q10` transition, so that the common pass starts at the first part of the chain.

**Repeat 2026-10-31:** five runs on Ryzen, with and without a hidden call field - 0 lines on 15 occasions; director responds to `none` on all three occasions ("no new concern"), `at_least_one_line_completed` check drops ([record](achievements.md)).

**The first and only attempt to run live is the first, 2026-10-16.** ChatGPT, finished engine of current `main`, protocol v39, specified saving 1. **14 checks of the test bench, 0 errors: 3/3 outcome, 2/3 line, both passed by debugging.** The review found that the customer of the second line is hostile to the hero: the usual issuance of this order run has not confirmed. After the selection correction, the live run at the user's direction was not repeated.

**1. `arrived` — hero came to the fire of Cavalorne.**  0, 08:09, new `XARDAS_GOBBO` residential area, dot `NW_XARDAS_GOBBO_01`; near-living unstoried Cavalorne.

- **The model response:** `quest`, customer (`BAU_4300_ADDON_CAVALORN`). **Design intent:** "In the morning Cavalorn found that the fire almost no dry wood left: the last he burned overnight. Seeing the traveler from the side of the tower, he asks to bring some dry branches from the steps, while he himself guards the belongings; for the trouble of sharing fried meat". **Reason:** a small peace commission for the first meeting, introducing Cavalorne to the direct temper of the; without interfering with bandits, new people, and a long chain at the beginning of the first chapter.
- **Built:** `DIR_Q1`, topic **"Saw Cavalorna"**. One stage: find the saw left at the steps (`ITMI_SAW`, `FP_ROAM_XARDAS_TOWER_3_03`) and bring Cavalorna. The author linked the available object with firewood: without a saw dry bitches not to saw. Award – 10 Gold and 25 Experience. No new characters.
- **Common passage:** `play_book_chain` I took an errand, took a saw, and handed it over;  `done` book status, line closed.

**2. `deed` — hero killed.** After the first line closed, 1440 game minutes and 901 budget hours passed.  1, 08:16, hero killed `BDT_1015_BANDIT_L` with a fatal blow: chronicle confirms `killer=PLAYER`, `monster=False`.

- **The model response:** `none`, no-one. **Design intent:** one of the traffic bandits is dead, but Brago and his henchman are still alive; let the hero deal with the rest first, without a new assignment in the middle of a fight. **Reason:** "Cavalorne's assignment just finished; another request right after the bandit's murder would be a stretch. This fight alone does not yet give rise to a separate line".
- **Built:** `line_none` for this reason; there are no quests, stages and new characters.
- **Common passage:** no need to open the line, no open line.

**3. `chapter` — chapter raised from 1 to 2.**  1440 minutes and 901 seconds of budget hours; day-day 2, 08:25. `KAPITEL` changed by debugging, the observer himself recorded the change of the chapter and the occasion.

- **The model response:** `quest`, customer thug (`BDT_1013_BANDIT_L`). **Design intent:** "After the death of the bandit, his shy comrade decided that he had enough of this cave, but left inside a purse with his share. He asks the hero to take his wallet before Brago takes the gold in his hands; some coins will give for help, just so as not to return under the hot hand". **Reason:** the previous order is completed, there are no open cases; another customer picks up the recent brawl without repeating Cavalorne's worries or demanding new people.
- **Built:** `DIR_Q2`, topic **"Bandit's share"**. One stage: take the gold ring (`ITMI_GOLDRING`, `NW_XARDAS_BANDITS_05`) in the cave and return it to the customer. There is no wallet among the available things, the author presented the share with a ring. Award – 20 Gold and 50 Experience. No new characters.
- **Common passage:** `play_book_chain` took an errand, took the ring and handed over the debugging choice of dialogue;  `done` book status, line closed. **In a normal game, this errand is impassable:** `BDT_1013_BANDIT_L` — hostile bandit of a cave near Xardas, attacking at the meeting. The reserve of the hero’s health and debugging choice of dialogue concealed the failure of the issuance.

**Eye-to-eye analysis.** Builder transferred wood to saw, wallet to ring, keeping the reason for the request. But the second line is not available to the player: a hostile bandit could not give it out by ordinary conversation. Previous "14/14"scores only reflected mechanical debugging pass and missed this failure.

**Post-review correction PR #117.** In `Showrunner._brief`, customers now pass a general selection for personal attitude to the hero (`NPC_GETATTITUDE`) and the ratio of the guilds (`WLD_GETGUILDATTITUDE`, NPC Guild → hero guild). These readings are supported by live `story_eval` and collected by a single request for all candidates; the protocol and engine didn't change. Personal neutrality does not abolish the prohibition of hostile guilds.  `DIR_NPC_…` characters with `GIL_BDT` are also excluded, even if they are neutral or friendly.  `ChainAuthor` summary does not include hostile people to talk to or pass on things; hostile customer is rejected, new `bandit` roles banned from targets `talk`/`bring`. Murders are still only allowed for chain roles. Therefore, `BDT_1013_BANDIT_L` can no longer become such a customer after the correction; what other line will the model offer, not re-checked.

The words "just finished" in the `deed` refusal are also inaccurate: the game clock has already passed a day; the history of the summary lists the previous lines without the time of completion. The summary and instructions of the director after the run did not adjust, the live model was not launched for the second time.

**Checks of corrections after review:** `test_showrunner.py`  `test_chains.py` — **119 passed**, 94,25, including 17 new cases of personal and guild hostility, neutral and friendly people, their bandits, general request and prohibition of impossible conversations.  e2e `showrunner` Script on the same save and finished engine v39 — **13 checks 0 mistake**. `ruff check` servers and formatting modified Python files clean. Live run and full `pytest` were not repeated after this fix.

**Layer checks 3:**

- point `pytest` (`test_showrunner.py`, `test_occasions.py`, `test_cli.py`) — **86 passed**, 2,62 s; continuation after errors, server cancellation, partial people/quests on the old branch and its budget, late error after changing the branch, chain order, flags CLI;
-  e2e `showrunner` scripting on the same save and engine v39 — **13 checks 0 mistake**;
- live `showrunner_live` — **14 checks 0 mistake**, one launch;
- complete `pytest` before PR, one run on Mac — **944 passed, 11 missed**, 199,44 s; `ruff check` entire server and formatting modified Python files clean;
- each game and a full set of tests are run after a set process wait; engine wasn't going to.

**Not in the stage 4:**
- events without quest (ambush at the entrance to the place, hearing without an assignment) – when needed, this is a new kind in `propose_line` and a builder on stage triggers 3;
- weaving into vanilla quests and responding to the hero’s actions in them is a stage 5;
- trial run in a fake game before entering - while it is replaced by `questbook.problems` and the general pass in the game e2e.

### 5. Vanilla weave

The director’s lines rely on vanilla people and quests: they read script variables, give work to vanilla NPC, respond to the hero’s actions in vanilla quests.

**What's there:**
- director's quests give vanilla unstory NPC (stages 1, 3, 4);
- the graph knows all the script quests: the variable, the journal topics, and the dialogues that give them away, move and close them;
- the bridge reports each selected vanilla dialogue (`dialog_chosen`);
- the server monitors the states of the script quests, writes their changes in the chronicle and gives the director a reason `vanilla`;
- book quests open on a vanilla state (`requires`) and wait for it to be completed `vanilla`;
- validator allows book quests to only read script variables; repairs retain the right to change them;
- the director sees vanilla quests and events, responds with a separate line from the neighbor and opens it on the vanilla state (layer 3).

**Device (solution 2026-10-16).** As in 4, three layers, the bottom layer knows nothing about the top layers. The protocol doesn't change.

**The example we're checking on** (1 save, Lobart farm). The hero takes and passes the quest of Lobart "Remove the field of turnips". The server sees that the quest is surrendered, and that is the reason. The director answers the line at the neighbor: someone heard that the hero helped Lobart, and asks for his own help. His errand opens only after the turnip quest is handed over.

**Layer 1. The progress of vanilla quests (server).** `questlog.py`,  `QuestLog` class: The server knows where each script quest is worth.
- **What's reading:** variables of the graph quest (`graph.quests`) through `story_state`:
  - after every vanilla `dialog_chosen`The one who writes them the (count knows what they are);
  -  30 seconds: They are written and scripted outside of dialogs;
  - post-load.
- **After loading** on a branch without records, the first reading values become a base without facts. For a `vanilla_quest` fact quest, base is the last state in the chronicle of this branch, to the head of preservation. If the save is different, you write a missed shift. Readings and postponed dialogues of the previous session are discarded.
- **Fact fact `vanilla_quest`:**
  - variable quest and its theme;
  - `from` and `to` — `running`, `success`, `failed`, `obsolete`;  0 — `open` (not yet issued). The constant 0 does not give facts;
  - play-time;
  - `node`  `npc` if the change is made by the selected dialog or response; `giver`, if the graph gives one NPC.
- **The reason `vanilla`**  `Occasions` – Every `vanilla_quest` fact, with the fact and the hero’s current location and people. Seniority — `deed`, `vanilla`, `chapter`, `arrived`, `quiet`; play-day. `Showrunner.decide` it is accepted without changing logic.
- **Console** — `questlog`: open script quests and last shifts.
- **Running** — it is included by default, including with `--scenario`; `--no-questlog` switch off. No model in the layer.

Checking – e2e `questlog` on saving 1:
- the hero takes the quest of turnips with Lobart’s dialogue – the fact of `running` and the reason;
-  `story_effect` is the `repair` scenario: `success` is the fact that it is caught by a survey, not a dialogue;
- preservation and uploading – no new facts.

**The 1 layer is made ✅ 2026-10-16** (server, without model, protocol and engine changes; [questlog.py](../server/src/gothic_ai/questlog.py)).
- Observation of 199 graph quests: selected dialog and its answers, survey once in 30 seconds, download.
- [test_questlog.py](../server/tests/test_questlog.py) — 26 checks: base and inheritance of facts, missed shift, all states, graph writers and answer options, single customer, survey, download during reading, saving the cause until the effects are applied; integration with `Occasions` and `Showrunner.decide`.
- In-game (`SCENARIO=questlog`, 1, `LLM=fake`) — **5 from 5**: Preparation of Lobart's proposal `open → running` through its dialogue and "response" to `node`, `npc`, `giver`, cause `vanilla`, `running → success` through this periodic survey without `node` and `npc`, storage and loading. After the download and the next fact-check, there are still two.
- Regression on the same save: `occasions` — **6 from 6** (coming, returning, downloading, chapter, deed, silence).
-  `pytest` — **991 passed, 11 missed** (worktree does not have a `storygraph`), `ruff` is pure. Complete run on Mac after 75 "Ryzen is busy".

**Layer 2. The director's quest relies on vanilla (server).** In the book of quests there are conditions for vanilla state, `requires`. It is a small dictionary from which the code builds the expressions of the graph:
- `quest` —  `running`, `success`, or QQ scripts `failed`;
- `knows` — the hero is known for vanilla dialogue (`Npc_KnowsInfo`);
- `chapter` — lesser n.

Where they work:
- **quest-opening:** condition of the extradition dialogue, next to `after`;
- **new-purpose `vanilla`:** the scripting quest has reached the desired state. This is a `state` trigger on its variable.

Checks:
- names are in the graph, variables are read only;
- condition can still be true (`Story.possible`, values of variables): you can not demand the success of the quest, which has already failed;
- the director’s line does not move the vanilla quests: no dialogue or quest trigger of a book writes variable scripts and does not give or take their quest things. This is a (`problems`) book test with tests. Repairs can still finish the script quest - it's his job, not the lines.

 e2e `requires`: the quest of the director at Hilda opens only after the turnip quest is surrendered. Before - it is not on the menu, after - there is. The second stage `vanilla` target is closed when the script quest is issued. After loading everything in place.

**The 2 layer is made ✅ 2026-10-16** (server, without model, protocol and engine changes; [questbook.py](../server/src/gothic_ai/questbook.py)).
- `requires` stored in the description and log of the branch: all conditions are added to the issue dialogue next to the `after`.  `vanilla` target awaits script quest state through trigger `state`.
- The book checks the names, states, chapter boundaries and achievability of conditions through `Story.possible` and the state of the game. Constructed dialogues and triggers can only write their own variables `DIR_…`.
- On Mac: [test_questbook.py](../server/tests/test_questbook.py) — **70 check-up**, [test_validator.py](../server/tests/test_validator.py) — **7**; assembling conditions and goals, failures, achievability, log of a branch and prohibition of writing variable scripts.
-  Ryzen (`LLM=fake`, 1) `requires` — **9 from 9**: Hilda gives an instruction after the success of "Remove the turnip field"; the second stage is loaded and waiting for the issuance of the "Plan for Hilda" with a real dialogue Hilda, then the surrender and reward are available. Regression `stages` — **7 from 7**.
-  `pytest` on Ryzen — **1049 passed, 3 missed**, 263,01 s; `ruff check` whole server clean.

**Layer 3. Director responds to vanilla (server, model).**
- **In the director's summary:**
  - open script quests and recent events quests: variable, state, theme, single customer (if any), hero log entries from the issue, like `Director._told`, without future denouements;
  - layer's latest vanilla events 1;
  -  `vanilla` is the event itself; his quest is listed by NPC, which issue or close it by graph.
- **V `propose_line`:**
  - `follows` — quest of scripts to which the line responds;
  - `requires` — when the line opens.

  They go to builders: `Author.quest` and `ChainAuthor.chain` put `requires` in the description of the quest, and `follows` and the idea in its description `knows`. The customer knows what he's responding to.
- **Canon**, step-by-step 4:
  - the line does not continue or end the quest of scripts for the hero;
  - it doesn’t require something that can’t happen anymore;
  - `follows` name-quest vanilla count;
  - the customer does not issue or close this quest of scripts by graph, even if it is not plotted;
  - `requires` is checked by the same 2 layer validator to the builder; the exact reason for the failure is returned to the model when repeated.
- **Chronicle:** `line` store `follows` and `requires`.

Verification:
- e2e `vanilla_line` with a script model: Quest turnips handed over → reason `vanilla` → line from a neighbor with `requires` on the success of the Quest turnips → general passage it passes → saving and downloading;
- live runs with `LLM=chatgpt` on two vanilla events – the quest is issued and the quest is surrendered. Lines accepted, passed, plans recorded in the document.

** 3 layer and 5 step made ✅ 2026-10-17** (server, without changing the protocol, engine and budget limits; [showrunner.py](../server/src/gothic_ai/showrunner.py), [authoring.py](../server/src/gothic_ai/authoring.py), [chains.py](../server/src/gothic_ai/chains.py)).

- `follows`  `requires` is not required for previous builder calls. The chain conditions receive the first quest, the rest open on the `after`. In `knows` of the customer get the theme of the vanilla quest words and design, without its script variable.
-  Mac: [test_showrunner.py](../server/tests/test_showrunner.py) — **69 check-up**, builders - **70**, [test_scenario_vanilla_line.py](../server/tests/test_scenario_vanilla_line.py) — **4**, observer regression — **26**. Checked summary and events, field analysis, unknown `follows`, customer issuance and separate NPC closing, unattainable `requires` with a cause in the repeated request model, transfer to builders and preservation of the chronicle.
- On Ryzen, preservation 1, `LLM=fake`: `vanilla_line` — **15 from 15**, **125 with**. Turnip taken via `DIA_LOBART_WORKNOW_OK`, delivered through `DIA_LOBART_RUEBENRUNNING`; the scripts themselves recorded the journal and success. Malet received a separate line "Lost: Saw" with `follows=MIS_LOBART_RUEBEN` and `requires=[{kind: quest, quest: MIS_LOBART_RUEBEN, state: success}]`. Issue opened, `play_book_chain` passed it, save and download saved the entire line and description of the quest. Regression `showrunner` — **13 from 13**, **27 with**.
-  `vanilla_line_live`: **12 from 12**, **single-launch**, `LLM=chatgpt`, `gpt-6.1-sol`, preservation 1. On Ryzen no credentials ChatGPT- provider, therefore, the specified ready-made binary is used for Mac; records were not carried forward. The real `Showrunner.run` and staff observers worked.
- Complete `pytest` on Ryzen — **1070 passed, 3 missed**, **273,08 with**one run; `ruff check` whole server clean.

**Live reason 1 - the hero took turnip.**

- **Event:** `MIS_LOBART_RUEBEN: open → running`, `DIA_LOBART_WORKNOW_OK`, day-day 0, 08:28; reason `vanilla` in `FARM1_PATH` in 08:29.
- **The model response:** `kind=quest`, customer `BAU_954_MALETH` (Malet), `follows=MIS_LOBART_RUEBEN`, `requires=[{kind: quest, quest: MIS_LOBART_RUEBEN, state: running}]`. Malet heard "how the stranger agreed to remove Lobartov turnip: apparently, hands do not save. Overnight, a peg of tethers turned out at the farm entrance, and Malet asks to beat him tighter while he keeps the sheep away from the road".
- **Built:** `DIR_Q1` "Malet's Hammer:"find `ITMI_HAMMER` on pasture at the farm entrance (`FP_ROAM_FARM1_SHEEP_18`) and bring Maleta; 10 gold, 25 experience, no new people. The builder kept the idea with the peg through his usual search for a lost hammer: the peg is driven by Malet himself. Issue and `knows` directly link the request to the work of the hero on Lobart.
- **Passage:** `play_book_chain` he took the quest, picked up the hammer and handed it over;  `done` book, line closed. Malet is not hostile to the hero and does not issue and close the quest turnips on the count.

**Live reason 2 - the hero passed turnip.**

- **Before the event:** the first line is fully completed, **1440 play-minute** passed, budget hours shifted to **901 second-second**, as in the previous year `showrunner_live`.
- **Event:** `MIS_LOBART_RUEBEN: running → success`,  `DIA_LOBART_RUEBENRUNNING` native dialogue, day 1, 08:34; then cause `vanilla` in `FARM1_PATH`. The side vanilla commission "Take Hilde's turnips" is also visible in the events.
- **The model response:** `kind=none`, clerk, `follows=MIS_LOBART_RUEBEN`, `requires=[]`. Malet has already received help with a tether, the hero has finished collecting turnips and must take it to the house; there's no new case around yet. Reason: Re-order from Malet will repeat the man of the previous line, and Lobart issues and closes the original quest.
- **A passageway is also built:** no new line, in the `line_none` chronicle with cause. Both events have been completed (**2/2**), one line is built and passed (**1/1**); no second launch was required.

**Not in the stage 5:**
- **crime and reputation.** This is a separate stage: remake pickpocketing, `PETZ` and reactions in AI states to graph, chronicle and belief; plan — [crime.md](crime.md);
- **editing the vanilla dialogues themselves under the director's line** — for example, a new answer from Lobart. The mechanism is there (corrections to the repair and lie graph), but for lines it will be needed later;
- **quest-stuff** filmmaker.

**After a half-hour game with the showrunner - an assignment of any form (2026-10-17).** Single lines `quest`
 `stranger` now builds `ChainAuthor` as one book quest: talking, path, receiving and
passing things, fighting or waiting. Goals play themselves out `premise`; disappearance is a possibility when the plan is
missing-out. `quest` it can get new roles within budget and `stranger` is worth it
his new employer. Ordinary things for the builder are selected from the extended set with the exception
all things called script dialogues. `Author.quest` it is still available for console and stage scenarios 1.

## Open questions

- **Templates for new characters.** What unnamed copies of G2 are suitable: by body image, guild and without plot dialogues. The nameless receive their guild’s shared dialogue via `B_AssignAmbientInfos_*` ("What’s new?:"leave)it to the new character or turn it off.
- **Voices.**  NPC ’s voice is now based on its original lines, but the new character doesn’t have any. Take the voice of a secondary NPC that you can’t find next to you, or do a new one.
- **Faces and clothing.** From what the director chooses appearance and how not to repeat the recognizable vanilla character.
- **Objects.** So far, only existing. Your items (a letter from a merchant, stolen goods) is a separate question: a copy of the item is also from the template.
