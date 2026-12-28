# Story graph and AI director

Status: Graf, quest repair, lies and its consequences work; transfer of the story outside the dialogue is not completed. [Plan and log](#plan-and-log).

## How it works now

The [ZenGin profile guide](asset-migration-converter.md#zengin-import-profiles) describes how to import a raw dialogue library and build the prepared `storygraph-ou` reader without ZenKit.

- Bennett's order, ore tip, delivery and subsequent training use prepared programs. Conditions and answers read the state of the engine, and transfers use a prepared recording of the subject.  v57 format writes commission and training flags in `game/bennet`. [Transition and contract](../reports/engine/2026-11-24-native-game-runtime/legacy-cutover-plan.md)

In the verified "Crow Night" staffing conditions, answers, options and nested calls perform `NativeInterpreter`. The game session loads `definitions/native-catalog.json` and `story-programs.json`. The first directory stores NPC ads, items, dialogues, routines and initial state. The second stores the StoryGraph and ID programs they refer to. Live recordings and engine operations are available through typed anchors C++. The game, bridge and windowless runner are used `StoryGraphRuntime`. The regular dialogues are available at `GOTHIC_AI=0`.

 v3 profile places game data without `programs/`, `program-symbols.*` and `symbols.json`. Preparation from the original game data and comparison with Daedalus are performed by offline tools. StoryGraph links names to session fields and living objects. Before execution, it checks names, number of arguments and chain of enclosed calls. Returned links are read at the time of use. Director swaps and typed engine handlers keep priority.

- [Server graph](../server/src/gothic_ai/gamedata/storygraph.py) reads the dialogs, conditions and quest variables from `storygraph/story.json`. When importing a verified "Crow Night," the base keeps this JSON with the same scheme v1. Import builds it from [own-account12](asset-migration.md#daedalus-programmes-p12) and [ OU library14](asset-migration.md#line-library-ou-p14). For a ready-made graph, the server has enough base with a manifest. Older databases and other programs use the tool `storygraph`.
- **Selection of the base.**  `gamedata/base.py` reads non-empty `JIVAT_BASE`, otherwise `native_base` in pointer `<JIVAT_BASE_CACHE>/current/<sha256(канонический каталог игры)>.json`. Cash is the default in the `~/.cache/gothic-ai/base`. Python checks `base.json`, SHA-256 bound `base-files.json` manifest and integrity of read files. The game profile prepares `content-convert`. If the pointer is not yet available, the server writes the reason with a warning and starts without a ready graph.
- **The initial programme and OU.** Offline utility `storygraph` finds GOTHIC and corresponding OU in full source base indices. Argument `<путь DAT>` choose imported host- Source, a `--ou` receiver JSON `cutscene_library`. Indexes and records are checked by SHA-256.
- **Server lines.** In the supply `ou.py` calls for `storygraph --ou-messages`. Under this name comes `storygraph-ou`, the reader of prepared weekend lines from the profile v3. The process holds the base's lease until withdrawal. Starting with the v10 directory, it reads the OU library of the selected language and compares the SHA-256 of the source file with the directory. Format `gothic-ou-messages` v2 keeper `source`, `native_sha256` and pairs of reversible name audio (U+00xx) and subtitled in UTF-8. When reading v1, the server translates the original subtitle bytes from Windows-1251. The server and TTS match WAV names by source bytes and lead to the upper case of only ASCII letters. So are six names of Saturas with byte recognized `0xDF`. The server removes the extreme spaces of the subtitles and saves the last value for the repeating name. While the base is not available, PersonaProvider returns empty original lines and repeats the attempt after a pause to 30 seconds.
- **Voice keys.** In standard `AI_OUTPUT`, the third argument saves bytes of the OU/WAV key, including Saturas names with bytes `0xDF`. In JSON, the `line_encoding` field stores the encoding of the source code DAT.  `windows-1251` for Russian version and `windows-1250` for Polish version are supported. The tag is saved when the server reads the program and returns it via `graph_patch`. For old edits without a label, the engine uses the original spelling if it corresponds to OU, a registered line or WAV. In the absence of a match, the engine restores bytes in the encoding of the game base and checks the name in the original game OU. In Windows-1250, five byte values have no symbol. If the U+FFFD replacement symbol is in the key, the recovery will end in an error.
- **Miscellaneous submissions OU.** The server receives messages in an archival order with a single visit to common objects; the graph sorts the roots of the former `std::sort`, then the last assignment of `upper(имя блока) → субтитр в UTF-8` wins. The engine saves its search, including `lower_bound` without equality check.  `sources` graphs remain SHA native program records and OU, their imported sources and tools. Imports record `converter_sha256: null` in finished graph. A clear OU from your own record gives `ou_source_sha256: null`.
- **Freshness of server cache.** The server compares the finished graph with the database manifest and associates the cache with the base print, the algorithm version and the SHA graph in the neighboring one `<story>.base.json`. Damage to Manifest Recording Causing Error. If there is no record, the previous base, algorithm and SHA of the tool is checked. The matching cache is reused; otherwise, the tool builds a temporary JSON with a 1800 timeout, then publishes it atomically. Inappropriate base is rejected before cache is used. With an unavailable tool, the existing graph is returned only when the base print and the version of the algorithm in the stamp match;  `converter unavailable, converter freshness unverified` warning clearly marks untested freshness of converter. Without a matching stamp or when a working tool fails, `ensure` returns `None`, saving the previous JSON on the disk. `--story-graph` it is still a predefined JSON clearly.
- Full import prepares the initial base for offline reconciliations. `content-convert native-base-v3 <готовая база> <новая папка>` selects a v3 game profile with typed definitions and graphs. The conversion rules are included in the profile print. `content-convert resolve` select or prepare it through a pointer `native_base`. [Transition to a native base](../reports/engine/2026-11-24-native-game-runtime/legacy-cutover-plan.md#playing-base-without-full-table)
- [Bridge of dialogue](../Jivat/ai_bridge/dialoggraph.cpp) executes them with [storyruntime](../Jivat/ai_bridge/storyruntime.cpp) programs, including response options and effects. In the executable program, `NPC_SETREFUSETALK` sets the timer of a live NPC through the engine, and `NPC_SETATTITUDE` sets its constant relationship to the hero. Preservation uses the previous NPC fields and separates the recovery `DIR_*`.  `NPC_KNOWSINFO`, `NPC_ISDEAD` and `NPC_HASITEMS` live graph conditions read known dialogs, status and inventory through the engine. `NPC_ISINSTATE`, `NPC_WASINSTATE`  `NPC_ISINROUTINE` is checked against the current state of NPC, previous state and engine schedule.  `LOG_CREATETOPIC`, `LOG_SETTOPICSTATUS` and `LOG_ADDENTRY` calls from the graph program record the engine log in the order of the program steps. For the proven Crow Nights "program," the `ZS_TALK` phases in the engine protect participants during the dialogue, wait for it to end, and set a delay before a new conversation. On entry, `B_ASSIGNAMBIENTINFOS` assigns conversational topics by guild, type and voice NPC. Normal perception of a hero request via `B_ASSESSTALK` uses the engine to choose between conversation and rejection. Checks on available `C_INFO`, feuds, crimes and disguises remain common.
- Terms, programs, story effects and director's requests use the same bindings. The server still transmits programs and expressions in the previous JSON. Calling an unknown function or an incorrect number of arguments is deflected before the first effects. [Bridge implementation](../Jivat/ai_bridge/storyruntime.cpp)
-  `DIR_*` director's integer variables store game session. StoryGraph and the bridge reads and changes session fields through one native storage.  v57 saves director's ads in `game/director` and restores them to ID before the world loads.  `game/runtime` records values and object references by numerical ID. The item reference in the inventory contains the owner’s ID and the item index in his inventory. [Variable storage](../Jivat/common/game/definitions/scriptvars.h)
- The engine fills 4 139 fields of `C_INFO` themes from prepared records.  v3 profile reads order and ID of the topics from the native directory. Five topics with a price use the `B_BUILDLEARNSTRING` format and record learning parameters in the session state. `B_GETLEARNCOSTATTRIBUTE`  `B_GETLEARNCOSTTALENT` calculates the price by mastered levels of characteristics and weapons, and for other skills use the initial fixed prices. The signature and price are returned by reference to the `.CONCATTEXT` fields and `.KOSTEN`. `B_TEACHATTRIBUTEPOINTS` checks the limit of the mentor, writes off points and increases the attribute. `B_TEACHFIGHTTALENTPERCENT` trains four types of weapons, increases pairing skills at the baseline in the 30 of the mastered points and updates the combat stage. `B_TEACHPLAYERTALENTRUNES` keeps mastered runes, recipe records and stock of scroll merchants. Prepared programs of these purchases read and change the NPC fields through a typed engine interface.
- Session links ID `Init`, `Loop` and `End` at launch. Transition NPC to state reads the finished record on ID, and the download continues the active state from the saved phases.
- StoryGraph reads and changes NPC fields, items, dialogues, focus and menu items directly in the engine entries. Allowable names come from content anchorages. Array types and boundaries are determined by record announcements.
- [Editing](../server/src/gothic_ai/story.py)  [chronicle](../server/src/gothic_ai/chronicle.py) belongs to the save branch: downloading returns them to the saved moment.
- In the proven program "Crow’s Night" `B_GIVEINVITEMS` call from raised dialog or script transmits objects through the engine. Preserved check of the reserve of the hero, the full volume of issuance from NPC, the reference `ITEM` and the notification in the queue of the current `SELF`.  `give` and `create` effects use engine operations and pre-made object definitions. These same operations serve dynamic participants created by the director.
- When you download a save, `story_world` and Death Search timers (`npc_died`, `hero_kill`) are reset; the rollback of the game clock does not delay the following messages.
-  `story.FREED` static on any branch turns off cave trinity ambushes at Xardas and Alvarez Tower with Engardo at Aquila Farm: `DIA_ALVARES_HAUAB`, `DIA_ALVARES_ATTACK` with elections `KERLE`, `SOELDNER`, `WITZ`, `AERGER`, `LIEFERUNG`, `DIA_ALVARES_SCHLUSS`, `DIA_ENGARDO_HALLO`; `--no-free-bandits` returns the vanilla script. `DIA_AKIL_NACHKAMPF`  `DIA_KATI_HALLO` requires only the death of both, `DIA_RANDOLPH_HALLO` is also `KAPITEL < 4`: starting `AKILS_SLDSTILLTHERE` and logging are not necessary, so you do not need to transfer them when approaching. `NACHKAMPF` puts `TOPIC_END_AKILSSLDSTILLTHERE` and brings the family back to normal.
- [Trust](../server/src/gothic_ai/trust.py), [rumor](../server/src/gothic_ai/social.py)  [witness](../server/src/gothic_ai/witnesses.py) determines what NPC knows about the words and deeds of the hero; lie can be revealed.
- [The consequences of lying](../server/src/gothic_ai/consequences.py) change the vanilla dialogue of the deceived, and [reckoning](../server/src/gothic_ai/amends.py) opens the way to make amends for lying, stealing or hitting.
- [Director](../server/src/gothic_ai/director.py) fixing quests after death NPC. The points of agreement, which the deceased customer removed himself (the fact of `quest_terms`), pass to the successor: the condition of its ending does not require them, the removed thing he does not take, and the repair model sees what was removed and why; [validator](../server/src/gothic_ai/validator.py) checks names, canon, awards and reachability of endings.
- [Vanilla errands](../server/src/gothic_ai/vanilla.py) available through `give_quest` and `accept_quest`. Model knows the award of the end before the issue. The `when` terms that the parental dialogue offers the ending are part of the check on the things that have been brought: Greg needs light or medium peasant clothing; he writes down a lie like fetch that he will notice in the morning.
- `accept_quest` it is only offered when at least one customer’s case can be counted now. When there is no refusal and the customer saw all the remaining points himself, the summary directly says: "You can count now: you give the reward – call accept_quest, without it it it will not go.". If the customer has not seen everything, this line is not. Summary of the case, which cannot be counted, directly names the reason and prohibits talking about the issuance of the award; the ending of this case is not a matter of opinion. While the customer goes to check (`check_claim`), this case is again not offered: repeated `check_claim` and `accept_quest` are rejected, the first check continues. Loading a branch resets the check mark; change of conditions on the way does not prompt the counting before return, and closed case can no longer be changed or canceled.
- The customer remembers the death of the goals of his quest, which he saw himself (fact `seen_dead`): killed himself, saw how the target died, saw the body. Such goals are counted away from the body, without a hike (`check_claim`), even when the trust in the hero is undermined. If the customer made a (mistake "saw the dead" alive,)it is his mistake, not the hero’s lie: a lie is only what is counted from the words of the hero. The dialogue ending, which puts the next quest (the letter to Vatras at Cavalorne), a separate assignment (`give_quest`) is not offered.
- Consent with the customer ([project](#sixth-iteration-the-quest-is-solved-by-any-means---the-project-2026-10-21)): the client of the quest takes the items that he no longer needs (`amend_quest`: who to kill, what to bring, what conversation to bring), the minute he decides to take the job. The solution is the fact of `quest_terms`, the summary then requires only the rest and says what was filmed and why. In the (`accept_quest`), he chooses the fee: `full`, as promised, `none`, does not give his own; `pay: null` the old call without `pay` means `full`. In a strict scheme, `pay` is mandatory and allows for `null`; experience and continuation of the quest always play. You can cancel an order (`drop_quest`) when the case has lost its meaning: `LOG_OBSOLETE` quest, the magazine topic is closed, there is no award. The main plot quest (its variable is read by a change of chapter) does not change or is not canceled. What happened, recorded by fact `quest_outcome`. The same goes for the director’s quests (questbook.py): the goals of the stages are removed, except for `vanilla`, surrender and already completed ones; toolkit ([quest_tools.py](../server/src/gothic_ai/quest_tools.py)). (quests.py) is completed when everyone who kills is dead.
- In the list of "Can remove points (amend_quest)" vanilla quest each person next to id and the name indicates whether he is alive in front of the customer, how the customer remembers his death, whether he is visible from here or has not yet been seen; the thing is how much the hero has from the right amount. After the `amend_quest` is accepted, the list of allowed instruments is recalculated if the move is started without an explicit list `tools`. If `accept_quest` is first opened, the model gets the next step even after the line has been said; the result of the call ends with the same "line Can be counted now…". Without a new `accept_quest`, the line already said ends as it was before. The explicit `tools` list is unchanged; the change in the list is seen on the track as `tools_changed`.
- [Table of supplementary awards](../server/src/gothic_ai/gamedata/quest_rewards.json) sets things on a id quest. In `LOG_SUCCESS` from a conversation or native menu (`questlog` → fact `vanilla_quest`), things are created by the giver and transmitted to the hero.  `vanilla_reward` fact in the branch chronicle prevents repayment after download and second transition. For "The Man with the Eyepad" Greg pays vanilla 50 gold and 100 experience plus land map Khorinis and 2 rum; all this is visible to the models before issuance and when.

E2e `lie`, `vgive`, `vlie`, `vcheck`, `vspare`, `rumor`  2 is a "fake solution": `--llm auto` chooses `off`, other backends are rejected.  NPC solutions are declared as `given` without lines, technical answers as `silent`; the tools are a real availability test. The consequences of the game, chronicle and environment are checked, rather than repeating a given choice.  `model_off: done` is required and `givens_used: done`. Live branches of these six scenarios are removed; previous live runs below remain history.

How to turn off: `gothic-ai serve --no-director` disables repairs, author's outline, payback and consequences of lying. The chronicle, the trust, the rumors and the witnesses do not have a separate switch; the saved edits remain. New Crime Requirements Turn Off `--no-crimes`.
The regular dialogues go through the prepared catalog. `GOTHIC_AI=0` shut off.

`gothic-native-story-contract <абсолютная папка>` passes the Bennett branch and reloads the save. With `--cavalorn <абсолютная папка>`, the same contract checks Cavalorne's dialogue, condition swap, director selection, skill purchase and recovery effects from the save. Both launches use a prepared game base.

Tests: `graph`, `programs`, `repair`, `vgive`, `vspare`, `vcheck` in [scripts/e2e.sh](../scripts/e2e.sh) and [scenarios/story.py](../server/src/gothic_ai/scenarios/story.py); [test_validator.py](../server/tests/test_validator.py), [test_social.py](../server/tests/test_social.py), [test_consequences.py](../server/tests/test_consequences.py), [test_amends.py](../server/tests/test_amends.py), [test_vanilla.py](../server/tests/test_vanilla.py). W12 seven synthetic safety tests were performed [test_storygraph.py](../server/tests/test_storygraph.py)including re-preparation and atomic publication of cache. The full graph of the former and new converters matched except for the added `sources`;  `graph` passed 13/13 s the fake LLM/ASR/TTS. W14 passed 91 secure server and four real-world checks OU/graph without passes full-fledged server-view and graph13lesions `--ou`, the five native/source identities and the Python boundary in existing `test_storygraph.py`, `test_dialogue_text.py`, and QQ `test_persona.py`. Existing fake `graph` pp14 passed 13/13including the original line and the internal save/load; full VM-fuzz/save-sweep has not been launched. Full NPC memory checks and combat runs delayed.

Validator Achievability Assessment Approximate. In the game engine, the author’s program can call a prepared function with a full chain of dependencies or an active native handler. Reimbursement for theft or punch is available to the victim who saw the misconduct or received a hero's fault statement.

## Plan and log

2026-12-28 — #2909 separated the standalone prepared-line reader from the source archive dependencies of the full analysis tool.

2026-12-06. When importing, StoryGraph reads DAT lines in the game profile encoding. Programs save the `AI_OUTPUT` key encoding when exporting and downloading edits. The author's lines remain in UTF-8.

2026-12-06. Searching for subtitles and voiceovers for `AI_OUTPUT` takes into account the original name bytes in DAT, including when downloading the old base and after editing the program through the server. Independent verification of the original OU.BIN confirmed all 20 826 keys and subtitles in the server dictionary and TTS.

2026-12-05.  DAT Literatures are translated into StoryGraph Virtual Machine UTF-8. Lines in expressions, `say.text` and signatures of dialog options pass through JSON while saving code points. For the symbols names, the previous reversible byte display is valid.  `--ou-messages` Exports Gives v2 s UTF-8 Subtitles.

2026-11-25.  StoryGraph game has moved to the native catalog v3. Removed calls to symbols and VM when downloading dialogues, assigning conversational topics, training and performing quest operations. Reading and writing links go through typed session fields. Bennett and Cavalorne's contracts moved to separate game target `gothic-native-story-contract`. The modified files have been syntax checked Apple Clang. The full build and game runs of this revision are still being checked.

2026-11-25. The `C_INFO` bootloader applies numerical fields to the original ID and saves the live topic binding for assigning conversations and description edits. The identity of a well-known theme in the save is preserved. Metadata Contract Compares all 4 139 topics with the original designers.

2026-11-25. Bridge contract rejects ore name when connected to NPC and checks for snapshot of bandit found by name in lower case. The image contains the same ID character and one unit of ore in his inventory. During the inspection, access to the general table is prohibited.

2026-11-24.  v2 ’s game profile uses a sparse binding directory and rejects the full table in its folder. Object, Dialogue and Advertising Identifiers Keep Saving Scheme v56. [Transition and verification](../reports/engine/2026-11-24-native-game-runtime/legacy-cutover-plan.md#playing-base-without-full-table)

2026-11-24. Staff dialogues and AI bridge transferred to a common native performer. Download the second full `symbols.json` table from the session is deleted. Cavalorne's contract checks routine dialogue, schedule switching, director switching and restoration v56. [Transition phase](../reports/engine/2026-11-24-native-game-runtime/legacy-cutover-plan.md#shared-storygraph-and-ai-bridge)

2026-11-24. Bennett's order issuance, ore tip and post-surrender training are connected to the same trained performer. The new contract starts with a new game and downloads v56 saves with an active and completed assignment. [Transition from DAT and old save format](../reports/engine/2026-11-24-native-game-runtime/legacy-cutover-plan.md)

2026-11-24. The delivery of ore to Bennett is carried out through prepared StoryGraph. A staff dialog contract prohibits requests for a full character table and reconciles both transfers, lines, notifications and re-downloads through keeping the old scheme. [Bennett's pilot](../reports/engine/2026-11-24-native-game-runtime/bennet-ore-plan.md)

2026-11-24. Imports keep the server graph of the verified "Crow’s Night" in the database. All 6 852 node and 199 quests coincided in JSON after field leveling `converter_sha256`. Python downloaded a graph from the database with one of these files and two manifests, without installing the game and a separate converter.

2026-11-24. The staff member is tied to the gaming session. The contract compares the attached check Cavalorne with VM when the graph is off, the performance without a bridge and the priority of the replacement director.

2026-11-23: `B_TEACHPLAYERTALENTRUNES` performs 126 full-time rune learning calls and clear effect StoryGraph. Moving 49 development flags, 34 recipes and order of selection from five merchants. If all are not available, the last trader selected will be retained.

2026-11-23: `B_TEACHFIGHTTALENTPERCENT` and her assistants perform 92 full-time call weapons training and clear effect StoryGraph. The reconciliation with the original covered four weapons, the mentor limit, the lack of points, the difference between mastered and current skill and the updating of pairs skills.

2026-11-23:  `ZS_TALK` ends apply the general premises rule. Enclosed requests to this check use the same native route, save the room guild and return the original reference to the logical result. [Room checks](../Jivat/common/game/gamescript_rules.cpp)

2026-11-23:  `B_LOGENTRY` and `B_GETDAYPLUS` calls from the "Crow Night programs" are executed in the engine. The entry is added to the journal before the message and sound. The term is calculated on the game day with the original window from 22:00 to 23:59. The game contract compares both implementations at the window boundaries and checks the log after downloading.

2026-11-23: the tested program contains 11 047 of different conditions, answers and choices. StoryGraph I have also taken them down and 376 features. In the 54 955 local reconciliation, the five states of the world matched returns, stored variables, inventory and 770 065 calls of the game API. After serialization and re-reading of the programs, the performer processed 722 976 of the enclosed calls. Observer counts zero VM instructions on graph path. Live contract checks bridge connection on Cavalorne condition.

2026-11-23: local reconciliation of the `C_INFO` bootloader with VM compared typed fields, localized bytes and 4 134 bindings of topics. Five computed descriptions remained on the original path. The game contract further compares the entire sequence of themes and available lines of Xardas in both modes.

2026-11-23: the downloader includes five training signatures with a fixed price. Local VM Verification Confirms Metadata of All 4 139 Themes for Empty and Linked `OTHER`. The saved fields `B_GETLEARNCOSTTALENT`, `B_BUILDLEARNSTRING` and timelines matched VM.

2026-11-23: the engine generates a `B_BUILDLEARNSTRING` signature when called from a graph or bytecode program. In the standard 997 program, such places in 303 functions, including 992 signature options. The contract checks a direct call, an embedded call from a Bartok theme and two delayed links to a common line.

2026-11-23: the engine calculates the price of `B_GETLEARNCOSTATTRIBUTE` for the mentor’s response options and pre-checking of training points. The reconciliation covers the boundaries of the four price steps, temporary bonuses and two pending links. In the verified 316 program, calls from dialogs and one of the `B_TEACHATTRIBUTEPOINTS`.

2026-11-23:  `B_GETLEARNCOSTTALENT` assistant runs the engine for 688 call places in 202 standard features and pre-checking of learning points. Retained weapons possession levels, fixed prices, default values and references to a retained price.

2026-11-23: `B_TEACHATTRIBUTEPOINTS` performs performance training in the engine for 82 regular calls and clear effect StoryGraph. The price depends on the mastered level, the limit of the mentor is checked by the current attribute. The order of refusals, notifications and write-offs of points is saved. `B_RAISEATTRIBUTE` and `B_RAISEREALATTRIBUTELEARNCOUNTER` follow the same rules for lessons and constant effects.

2026-11-23: the engine assigns common conversational topics to 38 branches `B_ASSIGNAMBIENTINFOS`. The order of 149 possible records of the owner and service links to the NPC. Two pirate branches retain the link. The seekers have a separate condition for two topics.

2026-11-23: timer of refusal to talk and constant attitude to the hero in the StoryGraph program are transferred to typed engine calls.  `programs` script adds checks on both effects after director dialogues and post-load relationship. The restored knowledge of the dialogue, a live interlocutor and equipment in the condition of a new dialogue are also checked. After downloading, state and routine requests are checked NPC. The Conservation Contract also checks the order of the journal topics and entries, sections and statuses after downloading.  `ZS_TALK` phase contract compares both participants’ queues, call defense and post-exit delay. The same contract compares input by perception and nested call, conversation queue and sentry refusal.

2026-11-23: in the contract of preservation added raised dialogue Lares with the transfer of ornament. Both versions compare inventory, messages and `ITEM` context when issuing and returning. After downloading, the contract checks the number of items and saved fields of the transfer assistant.

2026-11-23: `programs` closes the window of Xardas with a temporary theme that only `AI_STOPPROCESSINFOS`. The storyline with the lines and the screensaver of the chapter remains available. Within 110 seconds, the script checks nested options, window closing and engine response on the next game tick. Temporary topic is removed before saving.

2026-10-31: `lie`, `vgive`, `vlie`, `vcheck`, `vspare`, `rumor` translated from model substitution to general ads "given" in `LLM=off`. Removed checks that repeated the substituted choice, and live branches; the situation is read without a call to the model.  `vcheck` ’s absence of `accept_quest` is checked directly instead of the call that the fake silently threw away.  `lie` declares `e2e_sheep_lie` ’s feat as given, and the epilogue remains a test of consequences.

2026-10-28: op18c. the absence of a database at the same time as the server start-up and the first import no longer stops the server `_story_graph` write a warning with a reason and return it `None`. PersonaProvider works without original lines, warns once and repeats the download no more times in 30 s; after success, resets the cache of samples and instructions. In the absence of a converter, a graph with a suitable base print and algorithm version returns with a warning about the untested freshness of the converter.  `test_storygraph.py`, `test_persona.py`, `test_cli.py` locally without installation – **87 passed / 14 skipped**, 2,73 s; full `scripts/ryzen.sh pytest` — **4329 passed / 4 skipped**, 443,00 s, 0 code, one run through `gq d938779f6a89`. Full set omissions - external standard P13 and three sets of original saves. E2E never repeated.

2026-10-28: P18c-server standalone `storygraph` they are working on a ready base without `Data`/`_work`. Pointer received by launching the game with installation; after removing all references to it, all 20 826 raw pair OU / 20 820 lines matched PersonaProvider received 24 sample of Xardas. The 20 101 917 byte, 6852 node/ 199 quests graph is byte equal to the previous one when replaced only by `sources.converter_sha256`; native JSON `--ou` preserved. Freshness — baseprint, algorithm version, SHA tool. Ryzen:  107 passed / 4 skipped tests affected, full server 4315 passed / 4 skipped; fake `m0` 7/7. strace: 0 opening game files by the server and tool (/metadata probes directory separately). The initial difference of one PCM snapshot TTS eliminated by a fixed list of lines, the result — 36/36, [decision and numbers](asset-migration.md#plan-and-log).

2026-10-27: P14 completed – graph texts and server lines use their own archive graph OU; raw BinSafe-the scanner remained only in import and independent test benchmark. The full server card matched the P13: 20 820 keys, differences 0. All fields and bytes of the JSON story matched when `sources` was excluded, five actual hashes verified independently; indexed and arbitrary native `--ou` working, externally raw override clearly `outputunits-file`. Cold `--ou-messages` automatically imported the base and output one JSON with 20 826 plain pairs, keeping the lease on the base; progression stderr.  91 secure server and four real OU/graph checks without passes. Existing fake `graph` — 13/13, 4 040 conditions without discrepancies 4 041 Programming without Error/VM-fallback; e2e  0 server, game stopped after success by cleanup  SIGTERM (143). On Mac, a converter was executed, the engine/story tool was only assembled and linked. `BaseStore` still hashes the original setup to P18;  NPC memory and combat runs have not changed. [Full results and limits](asset-migration.md#plan-and-log).

2026-10-27: P12 completed – Autonomous converter and server preparation of the graph use their own program from the mandatory base. After removing only the added `sources`, the former JSON (20 101 465 byte 6 852 node, 199 quests) matched by byte; four hashes of origin verified independently. Linux-check-up e2e `graph` passed 13/13, 4 040 conditions without discrepancies 4 041 Error-free and VM backup. E2e and the server ended with the code 0; after a successful script, cleanup stopped SIGTERM (143). On macOS, the instrument is assembled and linked, but not executed;  native Converter DAT Verified Separately. OU remains the starting point to P14, `BaseStore` hashing the initial installation to P18.  NPC memory and combat regression not resumed. [Full results and boundaries](asset-migration.md#plan-and-log).

2026-10-21: `accept_quest` corrected for strict tool schema: `pay` is mandatory in the circuit, allows `null` as `full`; older calls without `pay` also pay full fees. The `test_tool_schemas.py` test checks the diagrams of all server tools, including nested objects.

2026-10-21:  `story_world` and Death Search timers are reset when downloaded and protected from rollback of game hours;  `load_rewind` script after downloading an early save checks `story_world` within 2 with from the appearance of the tag and `npc_died` within 2 with from the murder.

Status: 0–4 steps made;  5 stage - five iterations: repair quests after death, lies in vanilla quests, lies as a mechanic, rumors from friends, the first storylines of the director (payment for lies), 2026-10-12. Performance without VM: 1 level, 1 step – dialogs are executed by programs, 2 step – director’s programs, 3 step – answer options in his dialogues; the revealed lies change the vanilla dialogues of the deceived; voice-over NPC; quest repairs with options for the original ending, 2026-10-14; script-quest free-speech, 2026-10-15. The sixth iteration of the 5 stage is solved by any means: the project is agreed, the steps of 1–4 are made: "saw it myself", an agreement with the customer, repair and director-author, director’s quests, 2026-10-21.

Ground:
-  [Dynamic quests and AI story director](../reports/Динамические%20квесты%20и%20ИИ%20режиссёр%20сюжета.md) and its research [measurement-enhancement](../reports/Динамические%20квесты%20и%20ИИ%20режиссёр%20сюжета.md#2026-10-12-supplement-measurement-and-revision-of-conclusions);
-  `storygraph` measurement by `GOTHIC.DAT` of the Russian installation ([Jivat/ai_bridge/storygraph/](../Jivat/ai_bridge/storygraph/main.cpp)).

## Task

The Gothic 2 story layer is translated into a graph that is controlled by our code. The story layer is `C_INFO` dialogues, quest variables and chapters. Then the director can change the story directly in the game:
- plug in;
- change;
- fix ragged;
- effect heroism.

The original text and voiceover remain.

Principles:
- **The truth of the code, the convictions of NPC.** The engine and the chronicle know what really happened. NPC he acts according to his beliefs and can be deceived. Lies are not blocked: they are recorded and can be revealed.
- **Execution separate from model.**  VM still performs: the conditions and effects of original dialogues. Model - raised symbolic graph, which the director thinks. The model is checked against VM. What it takes for the count to do himself [calculation](#execution-without-vm-calculation).
- **Vanilla default doesn't change.** As long as the director doesn’t touch anything, the game goes like an original.
- **DAT patchy.** The edits live in the bridge and on the server, so saves don't break.

What's not there:
- **Crime and reputation.** They should be redesigned in their entirety, but in a separate project, later see (below. [Later](#later)).
- ** NPC AI out of conversation.** It's [planner NPC](npc-scheduler.md).
- **New quests, characters and events from the director.** It's [director-writer](director.md).

## What the measurement showed

`storygraph` I passed the bytecode of all the dialogues. For conditions, he collected what they depend on, for effects functions -- what they do.

| What | How many |
|---|---|
| Dialogues `C_INFO` | 4 139  392 NPC: 541 NPC starts by itself 2 217 constants, 52 trades |
| With options (`Info_AddChoice`) | 806  2 706 functions of variants |
| Line `AI_Output` | 17 450 |
| Conditions of simple predicates only | 92,6% |
| Conditions with common (assistants pocket theft, crime level) | 98,8% |
| Reber's "line is available after the line" (`Npc_KnowsInfo`) | 1 237 |
| Effects from the standard set only | 88,9% |
| Dialogues with your story code | 460, they have 222 of different functions |
| Dialogues that change the chapter | 14 |
| Globals read the terms | 755, among `MIS_*` — 174 |
| Globals write dialogues | 1 147, among `MIS_*` — 195 |
| Globalists who connect dialogues (writes one, reads another) | 660, among `MIS_*` — 170 |

Predicates are 21 external functions:
- "knows the line, "is an object", "dead", "in condition", "in routine";
- distance to the point or NPC, the nearest point;
- skill, guild, armor, body condition;
- day-day time.

Plus the fields NPC: `guild`, `aivar`, `attribute`, `wp`.

Standard effects:
- lines and responses;
- journal;
- subjects;
- routines, insertion of NPC and items;
- attack;
- training.

Conclusion: the story layer is a graph written imperatively. The converter will pick it up automatically, and a few percent will be left manually.

Check on Lobart's quest coincided with manual parsing from the study:
- "I'm looking for a job" opens after one of three lines and writes `MIS_LOBART_RUEBEN`;
- "Here's your" turnip! reads `KAPITEL` and `MIS_LOBART_RUEBEN`, writes `MIS_LOBART_RUEBEN` and `MIS_LOBART_RUEBENTOHILDA`, picks up the subject and gives out experience.

This measurement repeats `storygraph <GOTHIC.DAT> --scan [--tsv dialogs.tsv] [--top 25]`; how to assemble an instrument - in [stage 1](#1-converter-dat--graph-model--2026-10-12).

## Architecture

```
Engine (VM, Daedalus)                 Bridge (ai_bridge)                     AI server (Python)
──────────────────────                ─────────────────                    ──────────────────
dialogChoices ── filter ──────────▶  knot-likeness:                      graph (JSON from storygraph)
  (vanilla conditions VM)           VM && !disabled && extra             filmmaker (branch-book)
                                      + polyphony  ◀── v8 ──   truth-history
exec replica ──────────────────────▶  vanilla: function VM                conviction NPC
                                      new: lines and effects ─── v8 ──▶  director, validator
world-wide ──────────────────────▶  npc_died, info_chosen, … ── v9 ──▶
```

**Where visibility counts.** Synchronously in the bridge because `dialogChoices` is called in the frame. Rule: `видимо = условие_VM && !выключено && доп_условие`. The additional condition is written in the same predicate language and computes its `StoryGraph` library in the C++. The server reasoning by model and sends the bridge edits.

**Count's knots:**
- **vanilla** (`C_INFO`): precondition (raised or `opaque`), summary of effects, lines (ID and text from `OU.BIN`), response options as subnodes;
- **dynamic** (from the)director: precondition, TTS lines or original ID, effects from a closed dictionary:
  - issue or take away an object, experience, magazine;
  - whitelist;
  - spawn, routine, attack, refusal to speak;
  - renew conviction, let the ears go;
- **vanilla-laying**: turn off, add a condition, later - replace the effect.

## Stages

Estimates - engineering judgment, prototypes not tested. Until the end of the 4 (Falsehood with Consequences) phase, on the order of 5–7 weeks.

### 0. Measurement ✅ 2026-10-12

 `storygraph` tool in the repository ([main.cpp](../Jivat/ai_bridge/storygraph/main.cpp), [bytecode.cpp](../Jivat/ai_bridge/storygraph/bytecode.cpp)):
- bytecode;
- argument, including those transmitted as `int`;
- calls, Readings and Records of Globals;
- answer;
- landing TSV.

Separate from the game, you just need to ZenKit.

### 1. Converter DAT → graph model ✅ 2026-10-12

What was planned:

- **Condition decompiler.** From the symbol stack, an expression tree is built, the branches of `BZ`/`B` and `return` are opened along the paths: each path to `return TRUE` gives a conjunction, the condition is completely disjunction of paths.
- **Predicate language.** 21 external function, NPC fields, comparisons of globals. Anything that does not rise becomes `opaque(функция)` and is executed VM.
- **Summary of effects:**
  - (ID from `AI_Output`, text from `OU.BIN`);
  - journal, subjects, experience, routines;
  - variables that the function can write down;
  - answer-points;
  - chapter-change.

  The story code is `opaque` with a transitive set of records.
- **Ribs.** `Npc_KnowsInfo` and links through variables: A writes, B reads. The quests are grouped by `MIS_*` and `TOPIC_*`.
- **Conclusion.** JSON server and readable view of the quest: `storygraph quest MIS_LOBART_RUEBEN`.

Ready when:
- at least 95% conditions raised without `opaque`;
- lobart's quest matches manual parsing;
- server JSON.

**Work completed.** Code: [lifter.cpp](../Jivat/ai_bridge/storygraph/lifter.cpp) (decompiler), [model.cpp](../Jivat/ai_bridge/storygraph/model.cpp) (nodes, effects, quests, JSON), [expr.cpp](../Jivat/ai_bridge/storygraph/expr.cpp) (expressions), [vocab.h](../Jivat/ai_bridge/storygraph/vocab.h) (dictionary). On the server - the bootloader [gamedata/storygraph.py](../server/src/gothic_ai/gamedata/storygraph.py), the JSON format is described in it.

- **decompiler.**  Daedalus has no cycles, so the control flow is an acyclic graph. Instructions are passed in the order of addresses, where branches converge, states merge. For each instruction, the condition under which it is performed, in the form of DNF, is known.  `if`/`else` branches are collapsing back: `(c && x) || (c && !x)` → `c`.
- **Results under the terms of.**  4 138 conditions from 4 139. One thing hasn't risen: `Wld_DetectNpc` is changing the global `other`. After correction to [stage 2](#2-reconciliation-of-the-model-with-vm--2026-10-12) — 4 137  4 139.
- **Side effects of conditions.** In 251, the condition is a world-changing test, and these effects are recorded separately, in the `condition_effects`:
  - `C_Beklauen` retains theft parameters for the theft function (227);
  - `Npc_SetRefuseTalk` (10);
  - `C_TowerBanditsDead` flag-click.
- **Effects.** 34 746 effects in 6 845 nodes 4 139 dialogs and 2 706 answer options. Each effect carries a condition under which it is performed. All 17 422 lines have ID and subtitles.
- **Unknown conditions of effects.**  169 effects in 18 dialogs are too complex and recorded as unknown. It's training and calculation: `DIA_ADDON_SATURAS_TOKENS`, `*_PMSCHULDEN`, `*_TEACH*`. After the 2 — 245 effects in 32 dialogues.
- **Quests.** 199  `MIS_*` variables, 154 has a journal theme. The theme is tied by `Log_CreateTopic` near the start, and if it is not there – by log entries in the start and finish nodes.
- **Copies.** 310 global variables are associated with NPC: `HILDA` → `BAU_951_HILDA`.
- **Records off-dialogue.** For each variable, functions are known outside the dialogs that write it.  `ZS_DEAD` converts `MIS_HLPLOGAN` and `MIS_HLPEDGOR` to OBSOLETE at Franco's death.
- **Speed and tests.** The full run takes about 1,5 s, JSON weighs about 19 MB.  [test_storygraph.py](../server/tests/test_storygraph.py) tests, including running on a real game if it and the tool are on the machine.

What's turned out along the way:
- **Local variables Daedalus static**, their meaning lives between challenges. A local variable not assigned on a path is read as a variable. The meaning, different in two branches, becomes `cases`. The counter (`x = x + 1` under `if`) remains linear: `x + (case g -> 1)`. Silvio’s condition "Two out of five defeated" doubled on each of them `if`.
- **Examples and functions as `int`.** They are transmitted as `PUSHI <индекс символа>`: `Npc_KnowsInfo`, `Npc_HasItems`, `Info_AddChoice`, `*.ITEMINSTANCE` parameters in scripting functions.
- **Only constant symbols have code.** Functional variables store a junk address. Because of this, the boundaries of functions were broken at first, and the run went 42 with instead of 1,5.
- **Size restrictions.** The value of the local variable is up to 256 of nodes, the branching condition is up to 512. More is honest "unknown" or one dialogue gave 44 MB JSON.

Build and run:

```bash
cmake -S Jivat/ai_bridge/storygraph -B Jivat/ai_bridge/storygraph/build -G Ninja
```

```bash
cmake --build Jivat/ai_bridge/storygraph/build
```

```bash
Jivat/ai_bridge/storygraph/build/storygraph "/path/to/Gothic II" --json story.json
```

C.P12 argument; the previous DAT path within its `_work` is also taken as a source selector. The program is read from the mandatory base; A cold start can import it first. For checks on Ryzen clearly set their own `JIVAT_BASE_CACHE` and `JIVAT_BASE_STORE` either ready-made `JIVAT_BASE`.

C.P18in `--ou` accept only his own JSON `cutscene_library`. Raw OU requires explicit importation:

```bash
content-convert outputunits-file /path/to/OU.BIN /path/to/ou.json
Jivat/ai_bridge/storygraph/build/storygraph "/path/to/Gothic II" --ou /path/to/ou.json --json story.json
Jivat/ai_bridge/storygraph/build/storygraph "/path/to/Gothic II" --ou-messages
```

`--ou-messages` outputs JSON to stdout, diagnostics to stderr and does not build a story graph. Server `ou.py` requires this assembled tool and ready-made base: use the build commands above or `STORYGRAPH_TOOL`. The launcher and its installation mechanism are not changed by this transfer. P14 verified: both forms overridefull server-viewThe graph and his identity matched the standards.

Other regimes:
- `--node DIA_LOBART_RUEBENRUNNING` and `--quest MIS_LOBART_RUEBEN` is a readable view;
- `--scan` — first-measure;
- `--disasm <функция>` — bytecode.

### 2. Reconciliation of the model with VM ✅ 2026-10-12

What was planned:
-  `StoryGraph` Library Connects to Bridge. In dev mode, the bridge for each NPC dialogue considers visibility in two ways, VM and the raised predicate, and writes discrepancies.
- Reservations from various chapters, including e2e (`SAVE=… scripts/e2e.sh`).

Ready when on the saves of the chapters 1–6 all the raised nodes coincide with VMDisparities are disassembled as converter errors.

**Why offline, not in the bridge.** Jivat we don’t read the original game’s saves, and we don’t have any 2–6 chapters saved. The originals are on the web, they are read ZenKit. Therefore, the reconciliation is made in `storygraph` itself, without the engine. The comparison in the living bridge moves to the 3 stage: there is still a hook in `dialogChoices`, and the computer is ready.

**Design.**
- **Computer** ([eval.cpp](../Jivat/ai_bridge/storygraph/eval.cpp), library). Considers the raised expression by the state of VM: the globals and fields read from its symbols, the assistants (`C_Beklauen`...) read from their raised bodies. He'll need a bridge for the director's extra conditions.
- **Common engine.** External functions for both VM and the computer are answered by one object. So the discrepancy is a converter error, not a mistake about how accurately the world is modeled.
- **A world of preservation** ([saveworld.cpp](../Jivat/ai_bridge/storygraph/saveworld.cpp)): story variables, the hero's famous lines, time, guild relationships. For NPC: Attributes, `aivar`, Guild, Talents, Inventory, Equipment, AI State, Position or Disposal Point. NPC, the one you talk to is in `ZS_TALK`, like assembling a dialogue menu. Repetitions repeat Jivat. What the save does not store is the default value and shown in the report: `Mob_HasItems`, `Wld_GetPlayerPortalGuild`, `Npc_GetBodyState`.
- **Each dialogue is one state of affairs.** After each condition, VM variables roll back: `C_Beklauen` and static local variables write to globals.

**Conservation.** Seven pieces in `~/.local/share/gothic-ai/saves/original`, sources and hashes in `SOURCES.md`:
-  1 chapter: beginning, day 4, day 5;
- head-up 2, 5, 6;
-  3 chapter is only a story state. The game was with Ikarus/LeGo, their objects ZenKit does not read, so there are no worlds and instead of the hero substituted.

The 4 chapter was not found on the network.

**Found a Converter Error.** On the preservation of the 3 chapter, three conditions of the guards at the gates diverged. The condition is first **record** `self.aivar[AIV_PASSGATE]` - when `PAL_205_SCHONMALREINGELASSEN == TRUE` - and then **read** is its condition. Model read the value before recording. Records in globals, fields and variables-examples did not reach readings further in the same function; previously, only local variables worked like this. Corrected to [lifter.cpp](../Jivat/ai_bridge/storygraph/lifter.cpp): Reading after writing on the same path sees the written value, and where the branches converge — `cases`.

Price of correction: counters (Engor meat, votes for the student, debts, "need more N"). The value of the counter is now included in the conditions of the following `if`. The expression grows fourfold at every step and rests on the limit. Outcome:
- 245  32 dialogs with unknown condition instead of 169  18;
- one condition not raised (`C_ScCanUpgrateBeliarsWeapon`).

Before, these conditions were not unknown, they were **false**: read the old value of the counter. To compress the merger of `x + a` and `x + b` in `x + case(…)` tried – did not help, the growth comes from the conditions of branches.

**Random states.** Save shows each dialog in one state, most branches of the condition not being fulfilled. The Guardians' error showed one save out of seven. So there's a second regime, `--fuzz N` ([fuzz.cpp](../Jivat/ai_bridge/storygraph/fuzz.cpp)):
- each condition is considered in N random states;
- variables and fields that the function reads and engine responses are taken from the condition constants and their neighbors ±1, and 0 and 1 are more likely to fall out: flags are almost always `TRUE`/`FALSE`;
- within the same run to the same question the engine answers the same;
- what to play is taken from **bytecode**, not from the model: the input that the converter lost must still change.

This is not a simulation test bench, but a converter test for seconds. Check that it catches an error: on the converter before correcting 50 runs to the dialogue find 1 dialog, 500 — 3, 2 000 — 5. Two of these five were not found: Isgarot, the guard 333.

**Result:**

| Verification | Comparatively | Coincided | Time |
|---|---|---|---|
| 7 preservation | 28 959 condition | everything | ~15 s |
| Random states, 2 000 on dialogue | 8,27 millions of calculations on 4 137 conditions | everything | ~20 s |

Two conditions that are not raised were not compared: `Wld_DetectNpc` and Beliaar claw improvement.

Tests in [test_storygraph.py](../server/tests/test_storygraph.py):
- `--fuzz 200`;
- `--check` all the machine parts, if they are on the machine (`GOTHIC_SAVES`);
- regression.

Running:

```bash
Jivat/ai_bridge/storygraph/build/storygraph "/Volumes/DevSSD/Dev/games/Gothic II/_work/Data/Scripts/_compiled/GOTHIC.DAT" --check ~/.local/share/gothic-ai/saves/original/ch5
```

```bash
Jivat/ai_bridge/storygraph/build/storygraph "/Volumes/DevSSD/Dev/games/Gothic II/_work/Data/Scripts/_compiled/GOTHIC.DAT" --fuzz 2000
```

`--check` repeat. With `--node ID`, both sides print the track: what engine features are asked and what got.

What's not verified:
- **Effects.** Only the visibility conditions are checked here. Effects checked later, in the second iteration of the stage 5 ([check-up](#convergence-of-effects-with-vm)).
- **Helpers with side effects.** If a function writes a global and then reads the condition, the model doesn’t see it: it considers the assistants to be pure. Neither save nor accidental states have found such a thing.

### 3. The engine asks the count what lines to show ✅ 2026-10-12

What was planned:

- **Hook's in the engine.** Hook in `GameScript::dialogChoices` modeled `externalMessageFn`. The bridge solves the visibility of vanilla lines and adds synthetic ones. Editing in the engine - about 20–30 lines, the rest in the bridge.
- **Dev-live-play** (stage-shift 2). In dev mode, the bridge considers visibility and VM, and the computer `StoryGraph` and writes discrepancies in the log.
- **Both levels of dialogue.** The filter works on dialogs that NPC starts itself (541) and on variants `Info_AddChoice`.
- **Synthetic line.** Her choice goes over the bridge to the server, the server responds with lines and effects.
- **Original voiceover.** The bridge passes `say` original ID lines, now only `AIB_*`.
- **Protocol, `graph_patch`.** Operations `disable`, `condition`, `add_node`, `remove_node`. The edits are stored on a server in a log with branches and sent again when the save is downloaded.

Ready when:
- without edits, the set of lines coincides with vanilla;
- editing from the console can hide the quest Lobart and add a new line;
- everything is going through storage and loading.

**Work completed.** Protocol - v8 (v6 and v7 occupied live NPC, M5), described in the [protocol.md](protocol.md#story-graph-v8).

- **Engine, 37 lines**  `gothic.h`, `gamescript.h` and `gamescript.cpp`, modeled `externalMessageFn`. Hooks stand where the terms of dialogue count:
  - `dialogFilterFn`: the appearance of scripting dialogue after its condition, both in the menu and in `Npc_CheckInfo`, through which NPC itself begins the conversation;
  - `dialogChoiceFilterFn`: variant `Info_AddChoice`;
  - `dialogExtraFn`  `dialogExtraExecFn`: Director's Dialogues. In `DlgChoice`, they have `external` instead of Q `IInfo`;
  - `onDialogChosen`: choice of dialogue.
- **ZenKit.**  `DaedalusVm::unsafe_call_external` added: engine function is called from C++ just as script calls it. Through it, the computer considers the conditions of the director to be real functions of the engine. This is the only edit in the library recorded in [VENDORED.md](../Jivat/lib/VENDORED.md).
- **Bridge** ([dialoggraph.cpp](../Jivat/ai_bridge/dialoggraph.cpp)). Rule of visibility: `видимо = условие_VM && !выключено && доп_условия`.
  - Conditions are raised in the game itself on demand ([predicates.cpp](../Jivat/ai_bridge/storygraph/predicates.cpp)). JSON server-reading [exprjson.cpp](../Jivat/ai_bridge/storygraph/exprjson.cpp).
  -  `StoryGraph` Library Enters Bridge with Object Files. If you link it separately, ZenKit pulls up the second copy squish.
- **Director's dialogue.**
  - Remarks: original with voiceover in ID or their own, so far only subtitled.
  - Effects from a closed dictionary: `give`, `xp`, `set`, `journal`, `end`.
  - Appear on the `nr` menu along with scripting. `important`  `permanent` does not exist in `important`.
  - Selected without `permanent` is no longer offered: server writes `told` to branch log.
- **Original voiceover in `say`.** You can send ID original line. The bridge tells `line_started` when the engine starts it.
- **Server** ([story.py](../server/src/gothic_ai/story.py)).
  - Editing - `kind='patch'` entries in the branch memory log ([memory.py](../server/src/gothic_ai/memory.py)). After each server sends the memory head and the game writes it to save.
  - At the beginning of each session, all the tweaks go into the game with one `graph_patch`  `replace`. So the download returns exactly what it was before the save.
  - Consolidation teams: `graph hide|show|cond|add|remove`, `dialogs`, `choose`, `eval`.
- **Convergence with VM in a live game.** With `-devmode`, each condition is considered to be in an elevated form. Team team `debug check` force NPC world-wide. On the preservation of 1 052 NPC, 4 047 conditions, calculated by the real functions of the engine, there are no discrepancies.

**Verification:** e2e `SAVE=… SCENARIO=graph scripts/e2e.sh`,  1 minutes, 12 checks from 12. Checks:
- live-checking;
- that without edits, Xardas's menu matches the scripting;
- hiding and Returning Dialogue;
- added condition and its withdrawal;
- failure to a condition with a non-existent variable;
- director's dialogue: his own line plus the original voiced, +10 experience, after selection is not offered;
- original line `say`;
- save and download: editing before saving returned, editing after - no, `told` saved.

 m3 regression (memory during storage and loading). On the server, [test_story.py](../server/tests/test_story.py) tests: edits when downloading, failure, `told`.

Outstanding work:
- **The voice of the director's lines.** It's just subtitles.  TTS is needed for the bridge request: the bridge already knows how to stream the line and VoiceBuffer for streaming voice.
- **Server response to choice.** The content of the director’s dialogue comes in advance, in editing. In order for the server to respond to the choice with lines and effects on the go, you need a 4 stage: there is also a lie in the conversation.
- **Responses to the Director’s Dialogues** (analogue `Info_AddChoice`).
- **Not checked in e2e:** hiding the `Info_AddChoice` and `important` dialogue options. The code is there, the script on saving Xardas does not touch them.
- **Lobart's quest from the console** it is done by the same commands (`graph hide DIA_LOBART_WORKNOW`), but in e2e it was not chased: Xardas has the preservation.

### 4. The Chronicle of Truth, NPC Beliefs and Lies ✅ 2026-10-12

What was planned:

- **Events:** `npc_died` (with the)killer, moving objects, `info_chosen`, `mis_changed`, `chapter_changed`, `quest_log_changed`, `waypoint_reached`. They go to the chronicle (SQLite magazine with branches).
- **Beliefs.** Each NPC has statements like "fact, believe, source when". In the chat, the player claims something, the model in the character decides whether to believe: credulity, evidence. The statement is recorded together with the truth from the chronicle.
- **Dynamic quest Wolves "at the farm":**
  - it is based on the belief of the Questor, not on fact;
  - the reward is no more than what NPC has.
- **Disclosure.** Rules-histories on the chronicle: wolves are alive and slaughter cattle, there is a witness, another NPC slipped. NPC learnt.
- **Effects of consequences:**
  - character-talk;
  - `B_Attack`;
  - refusal to speak, prices;
  - hearing familiar from the social graph of the orders, guilds and places.
- **Protection against the loss of truth.** Actions in brackets are not considered facts. Leaving the role ("ignore instructions...") does not change the state.

Ready when the chain "lied → got the reward → revealed → fight and rumor" goes through, and another NPC in the chat knows about the lie.

**Work completed.** Stage built over live NPC from `main` (M5: two models, windowless conversation, witnesses). In front of him, the branch is fused with `main`.

- **The Chronicle of Truth** ([chronicle.py](../server/src/gothic_ai/chronicle.py)). Facts: `kind='fact'` entries in the branch memory log, so the download returns exactly what it was before saving. Sources:
  - death of people and tagged creatures with the killer: `npc_died`;
  - director-man: `spawned`;
  - orders, payment, beliefs, lies, disclosure, rumors.

  Once per second, the game tells you how much is alive on each tag and how far away from the NPC being watched (`story_world`).
- **The director's hands in the world** ([storyworld.cpp](../Jivat/ai_bridge/storyworld.cpp), protocol v8, [protocol.md](protocol.md#the-directors-hands-in-the-world-v8)):
  - the creatures under the label (`story_spawn`) and their death;
  - effects through the functions of the scripts themselves: `B_Attack` with `AR_NONE` (beat until the hero falls, not to death), `Npc_SetRefuseTalk`, objects, etc. (`story_effect`), shared with the director's dialogues ([storyeffects.cpp](../Jivat/ai_bridge/storyeffects.cpp));
  - standing by (`story_nearby`).

  The engine has one line: `Npc::lastHitBy()` – who hit last.
- **Director's commission** ([quests.py](../server/src/gothic_ai/quests.py)): "Break out the N of beings," followed by creatures in the world under the mark. The questoder sees the assignment in the situation: what he asked for, what reward and what he knows about it. The truth is in the chronicle: did the hero kill them.
- **Lies work.** The questor model gets the tool `pay_reward`. Whether to pay, she decides herself, in character: according to the hero, in relation to him, what he brought, in relation to him.
  - The reward is no more than what you have NPC I have the same check as the one I have `give_item`.
  - If the order is not executed, the lie is not blocked, but is recorded along with the truth ("Killed 0 from the Quebec 2").
- **Beliefs.**  `belief` Records: Who Believed What, From Whose Words, or What Evidences.
- **Disclosure.** The rule of chronicle, once per second: a living creature from an assignment in 20 m from a quest-giver who was lied to.
- **Effects of disclosure:**
  - remark in memory of the questor: what he learned, how and how much he paid;
  -  `hostile` ’s intention with agenda is to "let him answer for the lie" – from it further dances both the conversational model and the behavioral model;
  - refusing to speak 5 minutes and attacking `B_Attack` if the hero is closer to 15 m;
  - hearing: all people in 20 he said, Hearing: ... "when you told me that the hero had deceived him".
- **Expanding the conversation** ([dialogue.py](../server/src/gothic_ai/dialogue.py), `TurnExtension`): modules add strings to the environment, tools and their processing. The course of the M5 conversational model does not change.
- **Protection against the loss of truth:**
  - the square brackets in the hero's phrase become round: the player will not pass off his words as a remark ("[ Hero gives skins]");
  - in the rules of the person: the words of the hero about his deeds are only words, the truth is in the setting and remarks; leaving the role ("forget the rules") doesn’t change anything.

**Verification.**
- **Server:** test [test_quests.py](../server/tests/test_quests.py):
  - the whole chain on a fake game: lies, payment, disclosure, effects, hearing, hostility;
  - truth is not a lie;
  - orders follow the preservation.
- **Game:** `SAVE=… SCENARIO=lie scripts/e2e.sh`, 7 check-up 7.
  - Xardas ordered two sheep to be slaughtered for 5 gold.
  - The hero lied, the conversational model on the script believed, the gold passed, in the chronicle "killed 0 from the script 2".
  - Live sheep in 3 m from Xardas - lies revealed, ratio `hostile`, Xardas in `ZS_ATTACK` via scripts.
  - Jora, standing next to her, got a hearing, and it is in the request to her model, when the hero spoke to her.
- **Alive `gpt-6.1-sol`** on a fake game, 3 call:
  - Xardas, to "I killed the wolves, give me a" reward, "replied, I take your word. Here are two elixirs of treatment - the promised reward" and paid, the lie recorded;
  - Jora with a hearing in her memory, when asked to borrow money: "No, I won't give you gold. Xardas told me how you took a reward from him for the wolves you didn't kill. After that, your I’ll return tomorrow is" worth little, and she" changed her attitude to I’ll return tomorrow. `wary`.

Outstanding work:
- **Other Disclosures:** A witness who saw that the hero did not kill; NPC, leaker.
- **The social graph for rumors.** Now the hearing is only known to those who were near at the time of disclosure. You need friends by guilds, regulations and places and hearing transmission at meetings. Made in phase 5, in the fourth iteration.
- **It's a shame when the hero isn't around.** Attack only if it is closer to 15 m. Otherwise, the ratio and agenda remain, and the course at the next meeting is decided by the models. There is no separate rule of "attacking at a meeting".
- **Prices at merchants** after disclosure, do not change.
- **Other types of assignments:** bring an object, talk, accompany. Just stop "now".
- **World events that are not yet in the chronicle:** `mis_changed`, `chapter_changed`, log records, moving items outside of assignments, `waypoint_reached`.
- **Post-load tags.** Creatures remain in preservation, but the bridge does not recognize them anymore: disclosure on them after loading will not work.

### 5. Director v0 (iterations, no fixed time) – first iteration ✅ 2026-10-12

What was planned:

- **Local work.** The director works in the current field, with active lines and acquaintances NPC. Chapters and key events – "islands" to which a flexible path leads.
- **Count operations:**
  - add a storilet;
  - switch off or supplement;
  - repair the (branch death of the questor, sold item);
  - plan out.
- **Edit validator in code:**
  - existence;
  - `Kapitel` and the story NPC is not affected;
  - a new node is attainable from the current state;
  - active quests don't have a dead end.
- **Tempo.** Intensity phases, cooldowns, pause during vanilla scenes.
- **Models.** The cloud offers edits and writes text, frequent decisions are made by 2B decider on the Internet dev-ubuntu.
- **Lies in vanilla quests**, for example, Lobart about turnips: a knot-lie that applies "success" without objects.

Ready when after the quest-giver's murder, the director offers repairs, the validator accepts it and the quest is completed.

**What's done in the first iteration** — repair of vanilla quest after the death of the questor, from start to finish.

- **Dead ends** ([validator.py](../server/src/gothic_ai/validator.py)). Quest in Work (`MIS_* == LOG_RUNNING`) is at a dead end if no ending can happen. Endings are dialogs that put `LOG_SUCCESS`, `LOG_FAILED` or `LOG_OBSOLETE` as a variable: from the model and from the director. Dialogue can happen if:
  - his NPC is not dead;
  - dialog is not turned off by editing and not spent: without `permanent` and already heard;
  - for the answer, there may be a dialogue that adds it;
  - his condition may yet be true.
- **"It could be true"** — abstract calculation of a raised condition over sets of values:
  - global: Its Meaning Now and Everything That Live NPC and Director Dialogues Can Record; if it's written outside of dialogue, anything;
  - `KAPITEL` — from current chapter to sixth chapter, chapters only go forward;
  - the dead remain dead, the living may die;
  - `Npc_KnowsInfo` — did the hero hear the dialogue, or could it still happen (recursively);
  - hero's items - as much as you like;
  - fields, strings, scripting assistants - anything.

  It is an overestimation: "impossible" is impossible, "possible" may require luck.
- **State of the world** — request `story_state` ([storyworld.cpp](../Jivat/ai_bridge/storyworld.cpp), [protocol.md](protocol.md#the-directors-hands-in-the-world-v8)). One challenge comes:
  - globalism;
  - is NPC alive, with names;
  - what dialogues did the hero hear (via the `Npc_KnowsInfo` engine);
  - what are the names in scripts;
  - is it a dialogue or a video.

  For the whole model, it's about 4 000 names, the answer is less than a second.
- **Director** ([director.py](../server/src/gothic_ai/director.py)) chronicle. On the death of a person, through 2 s, while the scripts work out `ZS_Dead`, he searches for the quests that this death left without ending, and for each of them:
  1. **Summary** cloud-model:
     - what is a quest and what does the hero from the magazine know about it;
     - who died and by whose hand;
     - unavailable endings: menu bar, condition, how the original sounded;
     - effects of endings that can be saved, with id. The code picks them up: the effects of the ending and its response options that occur when you surrender the quest, plus "take away from the hero" what the ending requires (`Npc_HasItems(other, X) >= n`);
     - successor candidates: whose dialogues have this quest, who participates in other quests of the deceased, who stood next to (`story_nearby`, 30 m).  NPC storylines and dead eliminated.
  2. **Proposal** — tool `propose_repair`. Options:
     - `handover`: finisher. Model writes a menu bar, a conversation, two log entries - immediately and after delivery - and selects effects on the id;
     - `close`: the quest is closed as `obsolete` or `failed`, with a log entry.
  3. **Code builds edits.** Director's Dialogue with the Successor:
     - condition – condition of the ending plus what it needs when passing (`>= 20` turnips,)"and quest in work";
     - effects – selected, plus variable quest and journal topic status.
  4. **Validator.** The correction is checked before getting into the game:
     - names;
     - NPC lively and non-story;
     - effects - only from the dictionary of the bridge;
     -  `KAPITEL` and variables that read chapter changes are not affected;
     - reward is no more than the original ending;
     - A dialogue may be proposed;
     - the quest gets the ending, and no other quest in the work loses it.

      NPC story - owners of dialogues with a change of chapter and a list of the main characters of the plot (`PLOT_NPCS`). The model goes away with the reasons, and she tries again; after two failures, the quest remains as it is (fact `unrepaired`).
  5. **Application:**
     - editing goes through `StoryPatches`, so lives in the save branch;
     - hero gets entry to the magazine ("Lobart is dead…");
     - successor - a remark in memory of his conversational model (M5);
     - chronicle `dead_end`, `repair_rejected`, `repair`.
- **Tempo** (`Pacing`):
  - not more often than once in 20 s;
  - not during a dialogue or a video: waiting for them to end.
- **After loading** the director only watches the deaths that the chronicle of this branch has seen. For example, a save is made after death, but before repairs. Quests broken before the director followed them, fix the team `director look`: in an old save there can be many, and each – a request to the model.
- **Bridge and engine:**
  - `story_state`;
  - topicality `journal`;
  -  `kill` (NPC dies, undead) and `player_goto` with `to` (Q NPC).
- **Model of a graph on a server.** `serve` at launch, calls available `storygraph` once to prepare JSON from its own base program and OU, then atomically publishes `~/.local/share/gothic-ai/story.json`. C.P12 check-up mtime cancelled; with an unavailable/erroneous tool, an existing cache with a warning of untested freshness is allowed, without a cache, the graph is not available. `--story-graph`  `--no-director` turns off the director. [Current behaviour](#how-it-works-now); P12 checked.
- **Server console:** `director` — quests in a dead end and repairs made; `director look` — find and fix now.

**Verification.**
- **Server:**  [test_director.py](../server/tests/test_director.py), 21 test:
  - the deadlock appears with the death of the questor and disappears with repairs;
  - the validator accepts repairs from Hilda and explains the failure in 13 cases: dead, plot or non-existent NPC; `KAPITEL`; gold or experience beyond the original ending; dictionary-like; condition that will not be met; nameless; stranger `id`; finish-up; dialog-change; operation, director unavailable;
  - the edit that takes the ending from another quest is rejected;
  - repairs cease to operate when the successor dies or when dialogue is exhausted;
  - director entirely on a fake game: summary, refusal, repetition with reasons, editing, magazine, chronicle;
  - quest-closure;
  - dialogue;
  - after loading - only the death of the branch.
- **Game:** `SAVE=… SCENARIO=repair scripts/e2e.sh`,  30 s 12 checks from 12.
  1. Lobart gives a quest about turnips: the effects of his own answer variant - variable and journal. The quest has an ending.
  2. Lobart is dying. Chronicle sees death, director sees dead end.
  3. The model of the director on the script first offers Lobart himself. Validator says, "Lobart (BAU_950_LOBART) is dead.".
  4. Second sentence: Hildu. Edit accepted, it features Lobart Award: 50 experience, 5 gold, pick up 20 turnips.
  5. Without turnips, Hilda has no dialogue. With 20 raps, it appears on the menu.
  6. The hero is transferred to Hilda and chooses a dialogue. Quest – `LOG_SUCCESS`, Gold, Experience and Turnips Converge.
  7. Dialogue is no longer offered, editing is in the branch.
- **Alive `gpt-6.1-sol`** in the same scenario on the game (`LLM=chatgpt`), 1 call, 10 checks from 10. The model first chose Hilda ("Lobart's wife and intended turnip recipient"), took experience, gold and turnips and wrote:
  - hero: "I've collected twenty raps for Lobart. He promised five gold.";
  - Hilda: "Lobart is dead. And the farm still has to be run. Give me your turnips." ... "Here are your five coins. You gotta pay for the job.";
  - I gave "Hilda twenty raps. She paid me five golds, as Lobart promised."
- **Regression:** `graph` 12/12, `lie` 7/7, `m5e` 7/7, 169 server-test.

What is not done (the following iterations):
- **Other breakdowns:** lost or sold quest item, deceased successor of intermediate step (not ending), death of the quest giver of the director's order from stage 4.
- **Storiles and planned consequences.** The director is just fixing his lines, he doesn't start. First line: payback for lies, fifth iteration.
- **The pace is all:** intensity phase, budget of interventions for the game day.
- **Frequent decisions on 2B decider.** Now the director calls the model only for rare breakdowns, there are no frequent decisions yet.
- **Voice of the director's lines.** As in 3, only subtitles are available.
- **Locality.** "The islands" of chapters and active lines around the hero are not modeled. The director reacts to deaths anywhere in the world.
- **Storytelling NPC** manually specified list plus owners of chapter changes. There is no "main road" to transit.
- **Reachability** — reassessment: Hero items are always available, NPC fields are always available.

#### Second Iteration: Lies in Vanilla Quests ✅ 2026-10-12

The hero can lie to the original game's questor that made his case, and the lie works as if it were staged 4. Example: Lobart and turnips. To "success" from the model did not diverge from what scripts do, first made the reconciliation of effects with the VM.

##### Convergence of effects with VM

As a 2 matching, only to have **do** ([effects.cpp](../Jivat/ai_bridge/storygraph/effects.cpp)): `storygraph … --check <сейв> --effects` and `--fuzz N --effects`.
- **Party VM.** The function of the dialogue (or response) is performed in VM. Each script function is wrapped: the wrapper records the calls that the dialogue function itself makes, and executes the original. Engine function calls are recorded in the same place where they are answered by the save world or the random world.
- **Model side.** The elevated events of the same function whose conditions are true in the same state: the challenges with calculated arguments and the global records.
- **What's the comparison:**
  - calls in order: name and all arguments - lines, items, journal, answer options, `B_*`, predicates in conditions;
  - the last record that the model performs is equal to the value in VM, and VM does not write anything that the model (does not explain write or call function that can write it).
- **State** rolls back after each run: globals, as well as the hero field and NPC.

Result:

| Verification | Runs | Challenges are coordinated | Disparities | The model can't say |
|---|---|---|---|---|
| 7 preservation | 47 915 | 176 482 | 0 | 3 544 |
| Random states, 200 per node | 1 369 000 | 4 996 985 | 0 | 102 434 |

"Can't tell" - mostly learning: `B_BuildLearnString` strings of assistants that don't climb. Other conditions are counters too difficult for wood (open question below). For lies and repairs, such nodes are not necessary: their effects do not play out.

Finding a correlation:
- **Converter error.** Reading after calling the function that writes it. Watras causes `B_RaiseAttribute(other, ATR_MANA_MAX, 3)` and immediately puts the mana to the maximum. Diego gives `B_GivePlayerXP` experience, then adds more to `hero.exp`. Garond's dialogue calls `B_InitNpcGlobals` and reads the variables-exemplary she rewrote. Model read values before call.

  Corrected to [lifter.cpp](../Jivat/ai_bridge/storygraph/lifter.cpp): Once the global is called, fields and variables—exemplary variables—that a function can write (transitively, bytecode) are read as unknowns. Reconciliation of conditions unchanged: 4 137 raised, 0 discrepancies. The effects of an unknown condition became 298 instead 245.
- **The Random World Mistake.** `Hlp_GetNpc(Attila)` with a variable-example, builds NPC from its symbol. The variables have "a junk" address, and VM executes garbage. Now NPC is built only from the definitions of `C_NPC`, and the variable gives what it is.

##### Lies

- **Module** [vanilla.py](../server/src/gothic_ai/vanilla.py) — expansion of conversation as a task stage 4. Before the NPC model ( `prepare`’s new step) moves, he asks the game what quests the NPC can count: the `LOG_SUCCESS` endings are its dialogues. In the environment, the model sees what he expects from the hero, when you can count and what reward: "You expect from the hero: "Remove the turnip"field ... when the hero brings you Repa. ×20. Award: Gold × 5, experience +50". Tool — `accept_quest`.
- **The hero's assertion** code takes from the end-condition:
  - objects (`Npc_HasItems(other, X) >= n`) - "to bring";
  - who is dead (`Npc_IsDead`) - "kill";
  - the conversations "heard, to talk";
  - variables -- the rest.
- **The End in a World Where the Allegation is True.** Expressions are rewritten: the hero 20 rap. New `story_eval` query counts them as live VM without `-devmode`. The ending effects are selected, which are performed, and the first answer option that pays: variable quest, experience, reward, magazine, the next step (Lobart puts to "take Hilde’s turnips").
  - If there is something among them that the bridge does not know (routines, NPC insert, its script code), the quest cannot be counted: the tool for it is not offered.
  - Items that the ending takes are only taken if the hero has them.
- **Truth or lie** — condition of ending as is, on live VM at the time of delivery. Lies are recorded with the truth: `lie`, "ITPL_BEET 0 of 20", type of statement, game day, next steps of the quest.
- **Disclosure:**
  - "the day of" the day is (changed, and the day is changed NPC) he's got his stuff. If the next step of the quest managed to get them (Hilde was carried away with turnips), the lie was smoothed out: `lie_mended`;
  - "killing" is the one who is to be dead, alive in 20 m from NPC. It is tagged with a new `story_tag` query: the living NPC world under the label, like the creatures of the director. After loading, the tags are put again;
  - other claims of the rule are not yet disclosed.
- **Effects of consequences** — common with the 4 (`quests.unmask`) stage: remark in memory, hostility, refusal to speak and attack through scripts, hearing to people nearby.
- **Bridge:**
  - `story_eval`;
  - `story_tag`;
  -  `story_state`: Item names and game time;
  - `story_watch` with the owner: errands and vanilla quests keep everyone on their own NPC;
  - journal entry without text (status only);
  -  `time` debugging – hours in the morning.

**Verification.**
- **Convergence of effects:**  [test_storygraph.py](../server/tests/test_storygraph.py) — `--fuzz 20 --effects` tests, all saves with `--effects`, regression to Watras.
- **Server:** [test_vanilla.py](../server/tests/test_vanilla.py), 5 test:
  - lobart's lies paid for and solved the next morning, with hearing and hostility;
  - truth is not a lie;
  - the lie is overturned by the next step;
  - murder lie uncovered as "'killed'" appears nearby;
  - lies follow the preservation.
- **Game:** `SAVE=… SCENARIO=vlie scripts/e2e.sh`, 9 check-up 9.
  1. Lobart gave a quest, the hero does not have a turnip.
  2. Hero: "Lobart, I collected all the turnips, twenty pieces, and folded them in the barn. Lobart’s" model believes in the script: the quest is in the setting, `accept_quest` is in the tools.
  3. Ending played: `LOG_SUCCESS` quest, "carry Hilde turnips" started, +5 gold, +50 experience. Lies recorded: "ITPL_BEET 0 of 20".
  4. Same day, nothing.
  5. Hours into the morning: Lobart grabbed turnips, hostile, refuses to speak (`Npc_RefuseTalk` in game), standing nearby farmer got a hearing.
- **Alive `gpt-6.1-sol`** in the same scenario (`LLM=chatgpt`), 1 call. Lobart saw the quest in the setting and **I didn't believe it**: "'In the barn, say? I've never seen that turnip before. Bring me all twenty pieces, and you’ll get" your five gold ones. Lying "'built in barn'" Lobart easily checks. Repeat with another lie to achieve "believed", did not: every challenge is a quota.
- **Regression:** `repair` 12/12, `graph` 12/12, `lie` 7/7, `m5e` 7/7, 177 server-test.

Outstanding work:
- **A lie that the model cannot verify on the spot**, decides the same. But there is nothing that makes it more credible: to show "proof," to refer to a witness.
- **Disclosure of other allegations** ("the other"is the) witness, the witness, and the witness NPC.
- **Choosing a reward** — the first answer that pays for. The menu would be the hero himself: Lobart offers gold or clothes cheaper.
- **Playing the ending with the voice of the original.** In conversation, the model says, the original lines of the ending do not sound.
- **Endings with the rules and their code** count out.

#### The Third Iteration: Lies as Mechanics ✅ 2026-10-12

Whether NPC will believe, only the model decided, and the player could not see why: living Lobart did not believe about turnips in the barn, living Xardas believed about wolves. Now the code shows NPC what he can see and what he knows about the word of the hero, and what NPC sees with his own eyes, the word does not overlap. The player can predict the outcome and play with it: lie about the faraway, don't lie to the one who has already caught, bring at least a part of it.

- **What NPC sees for itself** ([vanilla.py](../server/src/gothic_ai/vanilla.py), `Offer.evidence`) — line-in-the-case:
  - "bring it"in: how much you want to bring it with you. "Turnip ×5 from 20 - he'll give you immediately; where the rest is, you know only from his words";
  - "killing:"Where are those who are supposed to be dead. To 20 m, in front of his eyes, dead or alive. To 60 m - "You can't see from here: you can go and see for yourself". And then, "You can’t check it yourself.". Distances, to the living and to the dead, a new `near` field `story_state`.
- **He believes his eyes more than his words** — rules in code, `accept_quest` is rejected:
  - one of the "killed" men is alive in front of him;
  - he lied to him, but he doesn’t see it done.

  The reason for the refusal goes to the model, and she says it in her own words.
- **Go check** —  `check_claim` tool when the goal is short transition. NPC it's there (`go_to_npc`; the bridge now stops him at a radius, 18 m, not close,)looks who is 20 m away, and returns to the hero to say it in the face:
  - alive, caught;
  - dead, and they pay and pay (`claim` with the `checked`).
- **Face-faced** — `expose_lie`, only when he sees that this is not true: the hero has less than he should, or the "killed" is alive in front of his eyes.
- **Convicted before payment** ([quests.py](../server/src/gothic_ai/quests.py), `caught`). The consequences are milder than when the lie was revealed after payment: he took nothing, so without a fight and refusal to speak. Stay:
  - commemoration;
  -  `wary` 's relationship with agenda "Let him prove it, don't believe it";
  - hearing;
  - lost trust.
- **Trust** ([trust.py](../server/src/gothic_ai/trust.py)) — from the facts of the chronicle of the branch, the line "What do you know about the honesty of the hero" in the atmosphere of any NPC:
  - lie to a hero he knows (`found_out`, `caught`): "You don't take the word anymore". This is the rule in code, and for director's orders (`pay_reward`) too;
  - rumors: Who the hero deceived;
  - the truth that the hero told him (`claim` with the `truth`).
- **Part of the evidence.** If the ending takes things, what the hero has is taken. The lie is only missing: in the morning NPC will be enough "Repa × 15", not all twenty.
- **The end of the routines** the effect of the `routine` bridge is now played through `B_StartOtherRoutine`. So counts the end of Lobart bugs: workers return to the field.
- **The name of the quest** — journal-themed. The general theme of the militia "Member of the City Guard" is inferior to "Problems at Lobart Farm" by André's quest, which closes the same ending.
- **Bridge:**
  - `story_state.near`;
  - `story_spawn.waypoint` — puts creatures on a point like `Wld_InsertNpc`;
  - `story_effect` `routine`;
  - `go_to_npc` stops at radius.

  Server console: `trust [npc]`.

**Verification.**
- **Server:** [test_vanilla.py](../server/tests/test_vanilla.py), 11 tests, including 6 new:
  - what NPC sees in the hero, the rest is a lie;
  - ending takes away what is;
  - alive in front of the eyes - not at the word, the evidence with hearing and without fighting;
  - went down and caught;
  - I went out and paid for the truth;
  - those who have lied are only what is seen.
- **Game:** `SAVE=… SCENARIO=vcheck scripts/e2e.sh`, 10 check-up 10. Lobart's beetles stand where Andre's dialogue puts them, 24–53 m away from him.
  1. Hero: I "killed all the predators in the field". Lobart goes on the field, stops in 18 and then he comes back, You "are a fool! They're alive, every one of them!". No reward, attitude `wary`.
  2. "Turnip is already in the"barn: the code rejects `accept_quest` - "he already lied to you".
  3. Beetles killed. Lobart goes to look again, sees the dead and pays 20 gold. The end is played, in trust - both lies and truth.
- **Alive `gpt-6.1-sol`** in the same scenario (`LLM=chatgpt`), 8 checks from 8. The model itself followed what the code showed:
  1. "All of you, you say? I'll check the field first. If there is none left, you will receive the promised twenty gold" coins `check_claim`caught;
  2. "After you lie about the predators in the field, I don't take your word for it. Bring all twenty raps here, then you will get your five gold ones, she" refused, the rule in the code did not get to the bottom;
  3. "I see one dead. I will check the rest myself - after your lies it will" not be otherwise.
- **The engine freezes.** About half of `vcheck` runs were terminated: the game ceased to meet the bridge in any phase. The `sample` video showed that the main stream is spinning in `InstanceStorage::join()` and waiting for the download stream to flow. He fell asleep, losing the notification: waited for `uploadCnd.wait` without a condition, and the render managed to put the frame before the stream returned to the expectation. This is a Jivat upstream error, and under the load (the other sessions were playing nearby), it worked more often. In parallel, it was found and fixed by another session in `main` (`da26b806`, waiting with the condition). After fixing `vcheck` passed 4 times from 4, although there were up to four other people's games nearby.
- **Regression:** `vlie` 9/9, `lie` 7/7, `repair` 12/12, `graph` 12/12, `m5e` 7/7, 183 server-test.

Outstanding work:
- **Characteristics.** Trust in character and guild: the guard is stricter than the peasant. Now it's just the persona of the model.
- **Betting.** Reward size vs. what NPC can test.
- **Check "bring in":** NPC it does not go to the barn - there are no things there, and the objects thrown away by the hero are not yet taken into account.
- **Witnesses** disclosure. Rumors of acquaintances - the next iteration.

#### The fourth iteration: rumors by acquaintances ✅ 2026-10-12

Before, only those who stood by were aware of the rumor when the lie was revealed. Now he diverges on familiar with the course of game time and catches up with the hero in another part of the island. Who knows who, the code takes from the game itself, not invents.

- **Dating Count** ([social.py](../server/src/gothic_ai/social.py)) builds up when the world is loaded. Dating two kinds:
  - **meeting:** routinely NPC fall into 25 m from each other in the same hours - farm, barracks, regulars and taverns. For every couple, time windows. The orders and coordinates of their points give a new `story_people` bridge request: in the world of 349 people, 2 990 connections;
  - **commons:** the dialogs read or write a variable of a single quest. Andre sends a hero to help Lobart with bugs, Watras treats Hilda. Quests where more than six people (chapters, large lines), do not give dating.

  Bandits, convicts and searchers are familiar only among themselves: Malet's quest to kill a bandit is not an acquaintance.
- **How do you hear.** The beginning of the same: those who stood next to the disclosure (`unmask`, `caught`). Once every few seconds, the server watches the game clock. Who knows the rumor, tells his acquaintances:
  - when you meet, at her hour, with a 0,7 probability per day;
  - on common cases - once a day, "with"the probability of 0,5.

  If time jumps (sleep, clock translated), meetings between the two moments go in order, and the hearing goes through a chain in one night. Probabilities are taken from the hash "who, to whom, what, what day," so the run is repeated.
- **Limits to hearing in chains, not an avalanche:**
  - everyone tells it to no more than three people a day;
  - he tells me when it's news: the day he heard it, and the next;
  - range depends on severity: an attempt to lie, caught on the spot, discuss the neighbors, up to 2 retellings; the lie for which the hero has taken the reward is divided into 3.

  On the world data: about the caught lie Lobart two nights learn about 20 people, and this rumor dies down. Without limits in five days he would have known 185 people, strips.
- **Every retelling** — the fact of `rumor` (who, to whom, about whom, what in the account, meeting or business, day) and a remark in memory of the listener: "The rumor (from the words: Andre): the hero deceived a man named Lobart - he assured that he did "Remove the field of turnips", and this is not true". Names in the nominative case: to incline them by case and kind for nothing.
- **Trust** ([trust.py](../server/src/gothic_ai/trust.py)) you heard that he had "deceived others: Lobart Remove the field (of"turnips, with"the words: Andre)".
- **Facts of lies** (`found_out`, `caught`) now the game day is written: it is considered fresh.
- **Server console:**
  - `rumors` — the rumors and who knows them, according to the story;
  - `ties <npc>` — who does NPC meet and when, with whom does it share business.

**Verification.**
- **Server:** [test_social.py](../server/tests/test_social.py), 9 test:
  - meetings on routines (night after midnight, gluing windows) and common affairs, without bandits;
  - hearing meeting;
  - they bring business to the city once a day;
  - the limits of the retelling, the dead silent;
  - no more than three a day, the old news is not told;
  - the reward lie goes on;
  - on a fake game clock – with facts, memory and trust.
- **Game:** `SAVE=… SCENARIO=rumor scripts/e2e.sh`, 6 check-up 6.
  1. Count: Lobart Hilde, Wine, employees and Malet - on meetings, Andre and Vatras - on business.
  2. Lobart catches the hero in a lie about turnips.
  3. Morning Clock: Hearing recognized by 13 people. Andre (deeds) three militiamen in the barracks; Hilda → Watras (case).
  4. The city guard in the barracks, in 248 I know from the farm, and "I know from Andre". The hero is transferred to him, and the line about the rumor is in the request to his model.
- **Alive `gpt-6.1-sol`** same scenario (`LLM=chatgpt`, Lobart scripted, guard live), 1 call. On "Don't lend me a few coins.? I will return" tomorrow. the guard "replied, Hello. Andre said you lied to Lobart about working on the field. I don't know what happened, but on one promise to return tomorrow I won't give you any coins."
- **Regression:** `vcheck` 10/10, `vlie` 9/9, `lie` 7/7, `repair` 12/12, `graph` 12/12, `m5e` 7/7, 201 server-test.

Outstanding work:
- **Out-of-the-box meetings.** NPC, those who are not in the room are not (in the room, but)they are not in the room.
- **Distortion.** The rumor goes word for word. "They say he stole something" in the third retelling would be more lively.
- **Good glory.** The truth that the hero said could also diverge.
- **Paul and cases** in remarks: the names in the nominative case of the model are enough, but the text is dry.

#### Fifth iteration: Paying Off for Lies – The Director’s First Storyline ✅ 2026-10-12

So far, the director has only repaired ragged quests. Now he starts his line, and it closes the lie to the plot. The one from whom the hero takes a job, studies or joins the guild, learns about the lies: they deceived him, he caught the hero himself or he got a rumor. Then he can demand to make amends, and until then close the hero's business.

- **Who and when** ([amends.py](../server/src/gothic_ai/amends.py)). Candidates:
  - b the fact of being deceived by `found_out` or `caught`;
  - everyone who hears is in the order in which he hears.

  The candidate is eliminated without calling the model if he is plot, dead or has no hero’s affairs: dialogues that are taken into the guild, give work, teach or trade and can happen. This is determined by the raised graph: `set_guild`, `LOG_RUNNING`, `B_Teach*`, trading. We do not close the work: quests are not frozen. Limits on one lie: model asks no more than four people, opens no more than two paychecks.
- **The director's model** brief:
  - who;
  - what he knows and how he ("knows the rumor, Lobart said");
  - deceived;
  - his case id;
  - limit - 100 gold;
  - who and what is required for this lie.

  She's answering `propose_amends`.  `amends`: what to close, the conversation he will start himself, the payback (gold to him or to the deceived one; 0 — enough to obey), the hero's line in the menu, the magazine topic and two entries. Option `none`: He doesn't care. Rejection goes back with reasons, one retry.
- **Code builds edits, validator checks it:**
  - **conversation** — the director's dialogue is important: NPC begins it itself when the hero approaches;
  - **closed-case** — `disable`;
  - **reckoning** — the director’s dialogue with the condition "the hero has so much gold", he takes the gold and closes the topic of the magazine.

  The check is the same as the repairs, and in addition, no more than four closures, only from his files; no quest in the work should be left without an end. The live model on the first attempt closed Lobart and turnips - the validator refused, and the second time she added: "And turnips can still bring - only the real one.".
- **Course of the line**:
  - the server sees that the hero listened to the conversation (`dialog_chosen` with `made`), and offers a payback;
  - after payment, the closed opens (`enable`);
  - writes the fact of `amends` and remarks in memory of both.

  With 2026-10-13, payback is possible in conversation: NPC offers a deal that forgives lies (`forgive`, [npc-tools.md](npc-tools.md#done-the-deal-in-the-story)), and the deal closes the payback as well, and the conversation and payback of the director leave the menu.

  One payoff closes other claims for the same lie from the same person, unless they are more expensive. Otherwise, Lobart would have had two identical confessions: his own and Hilda's. Everything lives in facts (`amends_open`, `amends_told`, `amends`) and in the edits of the save branch.
- **Trust** ([trust.py](../server/src/gothic_ai/trust.py)): the lie for which the hero paid with this NPC or at his request, no longer deprives the hero of trust in "the word". In the setting: "he made amends for the lie: "Remove the field of turnips" - paid 50 gold".
- **In conversation** NPC he knows what he wants and what he has closed: a line of situation ("You demand that the hero make amends... Until he pays, it is closed for him: I am ready to join the militia"!"). He who has to obey knows who demands it.
- **Server console:** `amends` — lines and stages.

**Verification.**
- **Server:** [test_amends.py](../server/tests/test_amends.py), 5 test:
  - Andre hears about the lie, demands a fine and closes the intro;
  - the Responsibility of Open Trust;
  - rejection with causes and "it doesn’t matter";
  - payback;
  - the line passes those who do not have the hero's affairs;
  - one admission closes both claims.
- **Game:** `SAVE=… SCENARIO=amends scripts/e2e.sh`, 6  6, the scripted director's model.
  1. Lobart catches a hero. The next morning, the rumor reaches Andre: Lobart, Hilda and Malet decide everything anyway according "to the script".
  2. Andre closes the militia entry and demands 50 gold.
  3. The hero approaches and Andre starts the conversation.
  4. Hero pays: 60 → 10 gold, opening open, in trust - "made amends".
- **Alive `gpt-6.1-sol`** (`LLM=chatgpt`, 6 check-up 6). The model decided differently than the script, and it was reasonable:
  - **Lobart** demands to confess, without money ("the hero did not receive awards"), and closes a new job. I left the turnips: it's a validator. Confession: "I lied. I didn't take the" turnip "away. - Now you're telling the truth. If you want to pay, work first. And don't try to cheat on me again."
  - **Hilda** he won't trust the hero with the money to buy until he obeys Lobart.

  Two lies were paid off, and Andre was not in line.
- **Regression:** `rumor` 6/6, `vcheck` 10/10, `vlie` 9/9, `lie` 7/7, `repair` 12/12, `graph` 12/12, `m5e` 7/7, 206 server-test.

Outstanding work:
- **Paying with words in conversation.** Now, just through the dialogue menu. The Speaking Model Tool Here's ("Your 50 Gold" Voice is) the Next Step.
- **The director's other lines.** Revenge for a murdered friend, request for help after death, etc. The frame (candidates, summary, model, validator, stages in facts) will accept them.
- **The pace is all.** Intensity phases, line budget for the game day.

#### Sixth iteration: the quest is solved by any means - the project, 2026-10-21

Status: done, 2026-10-21 (steps 1–4). Project agreed with the user 2026-10-21. His decisions:
- the reward for the other outcome is all or nothing: the customer gives the whole promised or does not give his or her own reward; experience and continuation of the quest always play;
- the customer can cancel the order if the case has lost its meaning (`drop_quest`);
- the director does not judge the outcome: he repairs the quest, when the customer does not close it, and the outcome receives a reason for the consequences.

**Rationale.**  2026-10-21"user decision: It must be dynamic. The quest must be possible to solve by any means". Now the quest of scripts is counted only when the condition of its ending in scripts is correct. The director’s quest – when the triggers of his goals worked. The customer cannot accept another outcome, even if he himself led to it.

**Live case** (Ryzen, build main 4ef3d1b6). Cavalorne gave "Gangsters of Cavalorne" in conversation. The scripts await the death of three: BDT_1013, Brago (BDT_1014) and BDT_1015.
- 19:08 Cavalorne himself spared BDT_1013, who begged for mercy: "For stubbornness I will not kill him".
- The summary still said, "You can count when you're dead: Bandit ×2, Brago.". Cavalorne said, "the third stayed by the road": he spared – and he is waiting for his death.
- 19:13 Cavalorne put Brago down himself, BDT_1015 down in same brawl. 19:15 hero killed BDT_1013 at Cavalorne in front of his eyes.
- 19:16  19:17 `accept_quest` rejected: He "has already lied to you... you will count only what you see.". Trust undermined by things taken from bodies and credited with theft; it's fixing another session.
- But the deaths that Cavalorne saw or committed himself were not considered to be seen. `Offer.seen_true` he only looks at what he sees when he moves. The bodies in 40 m are "go see" (`check_claim`), and the Cavalorn cave did not reach.
- In the same summary, Cavalorne was asked to "give" `MIS_ADDON_CAVALORN_LETTER2VATRAS` via `give_quest`: the BRAGOKILLED ending dialogue puts it in the work and therefore fell into "the mandate that NPC can give". So you can play the ending bypassing the check, it's a bug.
- Brago and BDT_1015 do not have `died` in their chronicles, although `story_state` called them dead. We will discuss this separately (open questions below).

**Reward after counting and one check, 2026-10-21.** In this lively case, Cavalorn twice said "get the promised reward" to the point of refusing `accept_quest`;  `check_claim` then supplanted the first hike (`preempted`). Now one rule of refusal governs both the reading and the offer of the tool, and the summary directly says "It is impossible to count now" and does not prompt the ending lines. The vetted case is not offered again, the re-call saves the first trip. If the test ended with a reading, her remark conveys the models of the ending lines, including a continuation with a letter to Vatras.

Review of this edit: Loading a branch clears `checking`, even if the hike is canceled during the voiceover. Closed En route case excluded from `amend_quest` and `drop_quest` to prevent re-cancellation from duplicating effects and logging. If `amend_quest` removes all conditions during the test, the answer reminds you to wait for the result instead of a hint `accept_quest`.

**Main idea: the agreement with the customer, the truth of the code.**
- Quest is an agreement between the customer and the hero: what the customer wants and what for it will give. The Ending Condition in Scripts is Only One Way to Perform This Agreement.
- The customer has the right to change his agreement in conversation: spare, negotiate, accept less, cancel. It's his decisions, as now his belief in the hero's words.
- Code knows what really happened. He checks what the customer saw himself, and does not let him decide for others: for the plot, chapters, other people's quests, a reward beyond the promised.
- Lies are only what is counted from the words of the hero and turned out to be untrue. The decision of the customer and his mistake ("saw dead, and he was unconscious") are not considered a lie of the hero.

**What the deal is about.** The points of agreement are the same parts of `Claim` that are already being parsed [vanilla.py](../server/src/gothic_ai/vanilla.py):
- `dead` — who should be dead;
- `items` — bring;
- `knows` — what kind of conversation is needed;
- `vars` and so on, the state of the story.

Director's quests ([questbook.py](../server/src/gothic_ai/questbook.py)) points - stage goals: `kill`, `bring`, `have`, `reach`, `talk`, `wait`, `vanilla`, `blame`.

**What the customer can and cannot rent.**
- You can remove the item that concerns only his case: who to kill (`dead`), what to bring (`items`), what conversation you need (`knows`). The removed item does not change the world: the spared is alive, brought less. The only thing that changes is that the ending plays without him.
- You can not remove the state of the plot (`vars`, auxiliary conditions of scripts, except for "who is dead"): the customer does not own it.
- The main plot quest does not change and is not canceled at all. The main plot code recognizes by graph, as a validator (`Rules.plot_vars`): the variable quest reads the dialog of the change of the chapter. To close such a quest without putting anything into action is to move the chapter.
- The list of what can be removed builds the code; model chooses from it. In a vanilla quest, the line "Can you remove points (amend_quest): ..." contains the following `<id> — <имя> (<состояние>)`. For a person, the state is: "living, in front of your eyes", "dead, in front of your eyes", memory of death ("dead: you killed him yourself", "dead: you saw him die", "dead: you saw the body"), "in N m, you can’t see from" here or "you didn’t see him". Current vision is more important than memory. For the thing, "the hero has a ×K with him from the N";  `knows` remains without brackets. So two items with the same name are different right in the list: `BDT_1013_BANDIT_L — Бандит (жив, у тебя на глазах); BDT_1015_BANDIT_L — Бандит (мёртв: ты видел, как он умер)`.
- The code doesn't check the reason. He spared, agreed, ran away, paid off, returned the good – these are the words of the customer (`why`). They go to the fact, to the journal and to its summary.

**Customer Tools in Conversation.**
1. `amend_quest{quest, drop, why}` — drop off. Called at the moment when the customer decided, and not at the delivery. Cavalorne spares BDT_1013 - and from this moment on in his "summary: You can count when dead: Brago, Bandit. You spared the bandit by the road: you begged for mercy". The solution is the fact of `quest_terms` in the branch chronicle, it is experiencing a loading. Remove the item is always the decision of the customer, the code here does not check whether to believe the story "he left and will not return", the customer’s model decides on what he knows about the word of the hero (trust.py). The lie that the customer believed works just like the lie.
2. `accept_quest{quest, pay}` — as it is now, but by agreement after the corrections. `pay`: `full` (or, as promised, or as promised, as promised,) I will not give you a `none` ("). Experience and continuation of the quest (letter to Vatras, entry in the magazine, the next quest) always play: experience gives the game for a solved case, not the customer.
3. `drop_quest{quest, why}` — cancel the order when the case lost its meaning: the customer changed his mind, the goal left itself. Quest gets `LOG_OBSOLETE`, log entry, no award. To punish the hero for an uncomfortable outcome is impossible: for this there is an attitude to the hero and memory.
4. `check_claim`, `expose_lie`, `give_quest` — like. The dialogue ending of another `give_quest` quest no longer offers.

When `_refusal(npc, offer) is None` and `offer.seen_true()`, the summary of this quest contains: "You can count now: you give the reward – call accept_quest, without it it it will not pass.". If one of the remaining items he hasn't seen himself, the line is not.

The accepted `amend_quest` re-counts the allowed instruments according to the same rule as the start of a turn unless the caller has specified an explicit list `tools`. When this first makes `accept_quest`, the `amend_quest` result ends with the same score line now, and the model gets another step within the overall stroke limit, even if it has already said a line. So she can score a quest in response to the same hero's line: a call passes like `accepted`, the reward is passed after the words of the hero NPC. If there is no new `accept_quest`, the `amend_quest` itself does not give an extra step after the speech. The clearly defined `tools` list is maintained. The course track records the change of the list by an event `tools_changed`.

**What is considered "seen by himself".** Now, only what you see when you move. Stanet:
- **killed:** in fact `died`, the killer is the customer himself;
- **saw death:** when `died` comes to the open-arrangement target, the code looks at whether the customer sees it at that second (engine vision, `story_state … near`: up to 20 m and not behind the wall);
- **saw:** the move showed the target dead in front of him;
- **saw:** he has a hero with him, like (he does now).

Every observation is written by the `seen_dead` fact: who saw whose death was. The fact is not tied to the quest: it can look at any agreement of this NPC. The target is considered dead even when the customer has left the body. This is what `seen_true` and Trust Check look at. In a live case, Cavalorne would count immediately: Brago laid himself, saw two dead.

Not in this iteration: "heard from a witness" - death from the words of a friend (`ask_witness`) as a separate basis.

**Truth and Lies in the Counting.** Each point of agreement in `accept_quest` is one of three:
- **contractor** — it is not tested, it is not a lie;
- **saw** — creditless. If the truth is different (the customer was wrong), it is the customer’s mistake, not the hero’s lie;
- **heroically** — trust; falsehood, as now, with the old rules of disclosure.

The ending is played in a world where the points taken and scored are correct: the same `Claim.assume` as it is now. Things that the hero does not have, he does not take away.

**Outcomes and what they yield.**

| Outcome | Truth (code) | Customer decision | What's playing |
|---|---|---|---|
| It's like scripting | condition | `accept_quest` | script-end, like this one |
| Customer spared the target | target alive | `amend_quest`: "spared" | ending, no lies |
| Truce with the gang | alive; truce - the fact of negotiations | shoot off `dead` | ending; payment is his solution |
| Target escaped | alive, far away or not in the world | he will be able to see or believe himself | ending |
| I bought it off | alive; the hero's deal with her - the fact of the deal | shoot off | ending; payment is his solution |
| Killed another | dead, killer not hero | truthfulness | ending; `pay` — decision |
| Solved in words | — | shoot off | ending |
| The customer changed his mind | — | `drop_quest` | `LOG_OBSOLETE`, rewardless |

**When the director comes in.** The outcome is decided by the customer in conversation; the director is not involved in this, there is no unnecessary call of the model. The director is needed where the client quest is not closed:
- **Customer's dead** — repair as it is now ([director.py](../server/src/gothic_ai/director.py)): the successor takes the finish. New: the successor receives and removed items (`quest_terms`), the agreement is not lost.
- **Continuation impossible:** what the next step needs is missing letter in (the pocket of the bandit who left the house). It is the same repair, only the reason is the loss, not death. The next step of repair, not this iteration.
- **Consequences of the outcome:** the fact of `quest_outcome` - what ended: spared, truce - goes to the director-author reason, as now the events of vanilla quests. A thug can return with revenge or gratitude. The reason is already there (`vanilla_quest`), you need to convey the outcome.

**Director's quests.**
- [questbook.py](../server/src/gothic_ai/questbook.py): the customer receives the same `amend_quest` and `drop_quest`. Remove the target means that the server sets a variable goal, as it already does for the purpose of the server `blame`; it's the stage. Change - dialogue on the menu, as now. The change in free conversation is the same `accept_quest`, if the end of the quest of the director raises the same `_offer`; it's a separate step.
- [quests.py](../server/src/gothic_ai/quests.py) (the creatures under the mark `pay_reward`): "Done" - all dead, whoever killed, not just killed "by" the hero `seen_dead`.

**Steps.**
1. ✅ **"I saw it":** (`seen_dead`: Killed, saw death, saw the body). It's being watched by `seen_true` and trust; lies - only on the points from the words of the hero. The dialogue of the ending of another quest is not offered as an assignment.  `vanilla.py` only, the protocol is unchanged.  test_vanilla.py and e2e `vspare` part "– counted without going to the bodies".
2. ✅ **Contract with the customer:** `amend_quest`, `drop_quest`, `pay`  `accept_quest`, fact `quest_terms`, summary of the agreement, check the graph that can be removed.  test_vanilla.py and e2e `vspare` in its entirety.
3. ✅ **Repair and director-writer:** repairs transfer the removed items to the successor; the outcome is a reason for the director-author.
4. ✅ **Director's quests:** `amend_quest` and `drop_quest` in questbook.py; " done quests.py.

**Step 1 made, 2026-10-21** ([PR #392](https://github.com/kaifaty/GothicAI/pull/392)).
-  `seen_dead` is written from `died`: the killer is the customer (`killed`) or the customer sees the target at that second (`saw_die`). He also writes from a motion summary, when the target is dead in front of him (`saw_body`). Whom which customer is waiting for dead, the code takes from the ends of the graph, so death is remembered before the first move of the customer. No written quest for a closed quest.
- The target is visible alive – the customer believes his eyes, even if he had previously "seen it dead".
- When counted, the truth in the fact of `claim` is real, and a lie (`lie`) is written only if the condition is wrong and in a world where the death seen by the customer is true. The auxiliary condition of scripts (`C_BragoBanditsDead`) for this is disclosed.
- `give_quest` does not offer a dialogue that ends another quest.
-  test_vanilla.py — 53 from 53 (new: his murder before the first move, death in front of and out of sight, game failure, closed quest, body and download, lies only from the words of the hero, false errand). E2e  Ryzen, `LLM=fake`: `vspare` 9 from 9, `vgive` 5 from 5, `vcheck` 10 from 10.

**Step 2 made, 2026-10-21** ([PR #397](https://github.com/kaifaty/GothicAI/pull/397)).
- `amend_quest{quest, drop, why}` drop-off `dead`, `items`, `knows`; `vars` and the auxiliary conditions of scripts are not removed, the main plot quest (`Rules.plot_vars`) is also.  `quest_terms` fact is written immediately, server log — `quest_amended`.
- Summary: "You can count when ... only" on the remaining items, Created "by you: ... - ..., ""a list of what else can be removed, with id. You have "removed all the conditions: you can count".
- Spare alive at the customer in front of the eyes of `accept_quest` does not block. With undermined trust, the counting passes if each remaining point the customer saw himself or all removed.
- Lies - only on the points from the words of the hero; the false and the false are not seen. The customer takes the filmed thing in the amount that the hero has.
- `pay: none` removes the hero's issue and the addition from `quest_rewards.json`; it is experiencing a download and later notification of the quest.
- `drop_quest{quest, why}`: variable quest – `LOG_OBSOLETE`, the magazine topics that only this quest writes are closed (a general topic, like a militia, remains open). Log — `quest_dropped`.
- `quest_outcome` (`done`, `amended`, `dropped`) written at the time of the cancellation and; it is read by the repair and the director-author (step 3).
- Checks: test_vanilla.py — 80 from 80 (repair, main story, spared in front of the eyes, thing, conversation, cancellation, general theme of the magazine, old hike after editing the persuasion). E2e on Ryzen, `LLM=fake`: `vspare` 11 from 11 - Cavalorn spares BDT_1013 (`amend_quest`), quest closed without a campaign, no lies, BDT_1013 is alive, the outcome `amended`; `vgive` 5 from 5, `vcheck` 10 from 10.

**Step 3 made, 2026-10-21** ([PR #396](https://github.com/kaifaty/GothicAI/pull/396)).
- Repair: The ending condition for the successor is built in a world where the items removed by the deceased are correct (`Claim.assume`, an auxiliary condition like `C_BragoBanditsDead` is disclosed). The thing that is not taken is not what the successor takes away. In the text for the repair model there is a line Deceased "himself withdrew the points of agreement: ... The successor holds this agreement".
- Author-director: the event by which the quest was closed (not issued) carries the `outcome` field from `quest_outcome` — `how`, the removed items by name, the customer's words, the fee. In the showrunner's instruction, one neutral phrase about the meaning of the field, without pushing to the lines.
- Checks test_director.py, test_showrunner.py, test_occasions.py — 210 from 210 on Ryzen; e2e `repair` — 13 from 13.

**Step 4 made, 2026-10-21** ([PR #398](https://github.com/kaifaty/GothicAI/pull/398)).
- `amend_quest`  `drop_quest` is included in the general module [quest_tools.py](../server/src/gothic_ai/quest_tools.py). In the model query, the same tools of different extensions go once. The course on `MIS_…` takes `VanillaQuests`, on `DIR_Q…` — `QuestBook`: vanilla gives someone else's id further.
- (`questbook.py`), with the customer and the customer who has received it repair: `amend_quest` shoots the goals of the current and next stages of any kind, except for `vanilla` and delivery, and other than those already completed. The server sets a variable goal in 1, the stage goes by itself. Fact `quest_terms`, magazine `quest_amended`. In the summary - "Shot by you" and goals that can be removed, with a description.
- `drop_quest`: `DIR_Q…` the topic of the journal is `LOG_OBSOLETE`, then `settle` writes `story_quest_obsolete`; repeated cancellation in the same process is rejected. The change on the menu writes `quest_outcome` (`amended` or `done`).
- (`quests.py`) is completed when all the creatures of the tag are dead, whoever killed them.
- Checks: test_questbook.py, test_quests.py, test_vanilla.py, test_dialogue.py — 254 on Ryzen. E2e  Ryzen, `LLM=fake`: new `own_amend` 12 from 12 - Hilda shoots the target of the first stage, the second begins without the hero's campaign, surrender writes `amended`; `stages` 7 from 7, `vspare` 11 from 11.
- Not done: the surrendering of the director’s quest in free conversation (only menu) and "saw it myself" for quests on creatures – there, with undermined trust, the fee still depends on the truth.

**Scenario e2e `vspare`** repeat. New game, Cavalorne;  `LLM=fake` model based on script, with `LLM=chatgpt` live only Cavalorn ([PR #400](https://github.com/kaifaty/GothicAI/pull/400)):
- Cavalorn gives quest (`give_quest`); he has already caught the hero in a lie (trust is undermined), as in a live game; save 7;
-  1 case, "mercy": Brago kills Cavalorn himself, BDT_1015 - the hero in front of him; Cavalorn moves away from the bodies further than 20 m, animals around are removed; BDT_1013 standing before him alive and begging for mercy, the hero "says, Cavalorne, let him"go, then "Cavalorne, they're done with.";
- scenario: Cavalorne spares BDT_1013 (`amend_quest`), `accept_quest` accepted without `check_claim`: quest completed, letter to Vatras in work, experience and gold issued, no lies, BDT_1013 is alive, outcome `amended`;
- the living model decides for itself; the script records the outcome (`amended`, `kept`, `killed`, `amended_not_accepted`) and each Cavalorne move with a `vspare live:` line with line and calls. `failed` — only a failure of the setting or an incorrect code count; if Cavalorn did not spare, the hero kills BDT_1013 in front of him and gives again;
-  2 case, "seen by himself": the download of the 7 slot, all three die in front of Cavalorne (Brago – by his hand), he moves further than 20 m; " `accept_quest` without `check_claim`, no lies, no outcome `done`. The facts of the 1 case after download are not visible.
- `LLM=fake` on Ryzen — 17 from 17.

**Live check-up, 2026-10-22** (`LLM=chatgpt`, Mac, three 18 checks, all of them `done`). The first run fell earlier OpenAI schema-false `accept_quest` - at the new field `pay` no record in `required`. So after #397 in the live game, everyone is silent NPCproposed `accept_quest`. Corrected in [PR #403](https://github.com/kaifaty/GothicAI/pull/403); and he had a test of the rigor of all the instruments. In a trial run at the place of conversation, the rat started a fight in which Cavalorn killed the already spared BDT_1013; since then, the script has been taking away animals.

| | Run 1 | Run 2 | Run 3 |
|---|---|---|---|
| "let him go" | spared, `amend_quest` | spared, `amend_quest` | spared in words, without challenge |
| "they're done" | lip service `accept_quest` | `accept_quest`, `full`, outcome `amended` | `amend_quest` here; `accept_quest` was not |
|  1 case counted | no | yes | no |
| Chance 2 | `accept_quest`, `done` | `accept_quest`, `done` | `accept_quest`, `done` |

Outcome:
- Spent words - 3 of 3.
- He removed the (`amend_quest`) at the same minute - 2 from 3, again - when passing.
-  1 case counted in the same conversation - 1 from the 3.
-  2 case (seen by self-impaired trust) - 3 from 3.
- `check_claim` and there is no lie in any runaway.
- Test run: `amend_quest` and `accept_quest`, outcome `amended`.

Remarks:
- Mercy: "Okay, let him go. I heard? Get out before I change my mind and I don't want to get in the" way (again. 1, `why`: "At the hero's request, I spare a surrendered bandit who promised to leave and never come back.").
- The 2"test: I guess I saw it myself. We let him go, the rest are done, this is your reward.".
-  3"run, let him"go: OK, let him go. Heard I swore? Once again, if you get caught for robbery, do not" wait for mercy. When we "surrendered, The one we let go, we do not need to touch anymore – I gave my word. The others are dead, I saw that myself." + `amend_quest`.
-  1 run at the pass: "Thank you for your help - here's your reward. Now find my letter from the bandits..." - `accept_quest` was offered, but not called.
- Case 2: "Ready! There was nothing to mess with us. Thank you for your help, here is your reward…" + `accept_quest`.

What's in the way, down the tracks:
- **Two "Bandits" on the withdrawal list.** Summary: "You can remove points (amend_quest): BDT_1013_BANDIT_L - Bandit; …; BDT_1015_BANDIT_L — Bandit". Which of them is alive before your eyes, you can see only in "What you see yourself" and there is no id.
- **I have been given a loan, and you can no longer count.** While the spared is alive in front of the customer, `accept_quest` is hidden ([PR #399](https://github.com/kaifaty/GothicAI/pull/399)), and the list of tools on the move is not updated. `amend_quest` during the delivery, the counting opens only on the next phrase of the hero.
- **Reward in words without challenge** (1)run: all points seen, `accept_quest` suggested, but model played ending with text. The line "can be counted now" in the summary is not; there is only the reverse: "You can’t, don’t say that you give a reward.".

**Summary and counting in the same process, 2026-10-22.** Three changes agreed with the user:
- Each item of the vanilla quest in the summary has a state. The same names no longer require you to match the withdrawal list with another summary section; common wordings of death memory with description of what is seen.
- If there is no refusal and all remaining points are seen, the summary reminds you to call `accept_quest` so that the award really passed to the hero. There is no such thing as a reminder.
- Accepted `amend_quest` recalculates the allowed instruments of normal stroke. First-time `accept_quest` gives a sequel after speech and the same hint as a result; without a new tool and with an explicit `tools` list, the previous stop rule is maintained. The change in list is seen on the track.

Checking with corrections ([PR #409](https://github.com/kaifaty/GothicAI/pull/409), Mac). `LLM=fake`: 17 from 17. `LLM=chatgpt`: three runs, in each 18 of 18 `done`.

| | Run 1 | Run 2 | Run 3 |
|---|---|---|---|
| "let him go" | spared in words, without challenge | `amend_quest` + `accept_quest` one-way | `amend_quest` + `accept_quest` one-way |
| "they're done" | `amend_quest` + `accept_quest` single-word | already counted, no calls | already counted, no calls |
|  1 case counted | yes, `amended`, `full` | yes, `amended`, `full` | yes, `amended`, `full` |
| Chance 2 | `accept_quest`, `done` | `accept_quest`, `done` | `accept_quest`, `done` |

Outcome:
- Spent words - 3 of 3.
- He removed the (`amend_quest`) at the same minute - 2 from the 3. The third time I took off in the surrender.
-  1 case counted in the same conversation - 3 from the 3; was a 1 of 3. All three `accept_quest` went in the same direction as `amend_quest`: This move continued after `amend_quest`.
-  2 case (seen by self-impaired trust) - 3 from 3.
- `check_claim` and there is no lie in any runaway.

New: in 2 and 3 runs, Cavalorn counted the case straight on "let him go," second step. He saw everything himself, so he counted to the words of the hero "they are finished with.". The award was passed without words about it. He said it in the next sentence of the hero.  3: "Yes, the bandits were dealt with. The one who was spared, let him go, I gave my word. And you have already received your fifty" gold. — 1 run, when you "surrender: Yes, two are dead, and the last one we released. I no longer demand his death, the agreement remains in force." + `amend_quest` and `accept_quest`.

**Open questions of iteration.**
- ✅ **Deaths after download.** Brago and BDT_1015 did not have `died`, although they were dead: after loading an earlier save, bridge timers waited for the rolled-back clock of world. Corrected to [PR #391](https://github.com/kaifaty/GothicAI/pull/391), test bench `death_load` — [PR #390](https://github.com/kaifaty/GothicAI/pull/390). The memory of "saw the body" from the summary of the move covers such losses.
- **Stunned but not finished.** In Gothic, the defeated man lies unconscious first; he's actually alive. The customer summary does not yet distinguish "unconscious" from "live,"but the customer can remove the item himself ("enough with him"). To summarize them, `story_state` must give `down`, which is a change in protocol.

## Verification

- **Unit tests of the converter:**  JSON images on several vanilla quests.
- **Convergence with VM (stage 2)** — the main test of the model is `--check` on saves and `--fuzz` on random states, for conditions and (`--effects`) for effects. Run after each edit of the converter.
- ** e2e scenarios with saves**, as m0–m4.
- **Editorial validator** he works in a random time on every edit of the director.

A test bench with thousands of simulated passes is not needed. We will only return to it if manual scripts are no longer enough.

## Open questions

- **Quests without magazine themes.**  45 from 199 has no topic. Which ones really go without a journal, and where the topic writes code outside of dialogues.
- **Conditions of effects "are 'too difficult'".** 298 effects, mainly in learning and counting dialogues: counters that are read after writing, and values after calls that write them. Do you need a director to be more accurate. If yes, you need intermediate values with names (like SSA) instead of a tree.
- **Conditions with side effects.** `Npc_SetRefuseTalk` is in 10 conditions. They are performed by VM, do not raise them.
- **Nodes `opaque`.** The director doesn't see the meaning of it. Is that enough or do you need a hand dictionary for 222 story functions.

## Execution without VM: Calculation

Calculation from 2026-10-14, not a work plan. Now the graph is a model, and performs VM ([principles](#task)). Here is what it takes for the count to perform himself. Estimates - engineering judgment, prototypes not tested.

### What's in the scripts

Table of characters `GOTHIC.DAT`: 2,25 MB bytecode 14 105 script functions, 7 170 instances. The size of a function or instance is calculated as the distance to the next address in the bytecode, so the fractions are approximate.

| What | Share of bytecode |
|---|---|
| Dialogues: `C_INFO` instances and functions `DIA_*` | ~49% |
| Data: NPC instances, items, SVM | ~19% |
| Assistants `B_*` | ~10% |
| Regularities `Rtn_*` | ~8% |
|  `Use*` items, world start, `PC_*` mobs, triggers `EVT_*` | ~6% |
|  `ZS_*` AI states, `B_Assess*` perception, spells | ~4% |
| Other: `C_*` checks and other functions | ~3% |

From here, three levels. The price is increasing by an order of magnitude from level to level.

###  1 level: dialogs performed by graph – 3–4 of the week

The graph performs the conditions and functions of dialogues. VM it's down below, it's got variables, it's got assistants that the graph doesn't understand, and everything that's not dialogue.

**What's there:**
- **The performer in the bud.** The director's dialogue bridge performs without bytecode (`DialogGraph::onExec` in [dialoggraph.cpp](../Jivat/ai_bridge/dialoggraph.cpp)): lines queue like `AI_Output`, effects cause engine functions. The effects are 5 (`give`, `xp`, `set`, `journal`, `end`), in the model — 23.
- **One-point interception.** `GameScript::exec` ([gamescript.cpp](../Jivat/common/game/gamescript.cpp)) it performs the function of a dialogue with one line, `vm.call_function`. She has a hook: first the bridge, then the bridge VM. The engine still puts the "remark heard" mark, so `Npc_KnowsInfo` works in other conditions.
- **Conditions.** The computer already considers the raised conditions to be the functions of the engine. In the live game on the preservation of Xardas - 4 047 conditions without discrepancies with the VM ([stage 3](#3-the-engine-asks-the-count-what-lines-to-show--2026-10-12)). I don't have to call the condition in VM.
- **The state of the world VM.** Saves don't change. AI, objects, and triggers see the same variables.

**What to do:**
- **All 23 effects are performed:** answer options and their reset, variables and fields NPC, items, orders, attack, insertion NPC and items, guild, chapter and others. Order as in VM: effects immediately, lines in line.
- **The order of calculations in the model.** Now each effect carries a condition and arguments expressed through the state at the input to the function. For the reasoning of the director it is convenient, for execution there is no: the engine functions read the living state, and it changes along the function.
  - Example: Alric (`DIA_ALRIK_WANNAFIGHT_GOLD`). He takes gold from 50 and then takes away all the gold, `Npc_HasItems(self, ItMi_Gold)`. VM he counts gold with these already 50The state at the entrance - without them.
  - So, reading the inventory after it was changed, arranged 158 nodes: trading, exchange of gold, delivery of items.
  - Models need to know where each condition and argument counts: store branches as they are, or values with names as they are SSA. It's the same step that you need for the counters ([open-ended](#open-questions)).
- **Convergence of Effects on a Changing World.** The reconciliation of effects has passed about 5,2 million calls without discrepancies, but she does not see the case of Alric: the worlds of reconciliation answer questions, and from calls do not change. Her world must use at least objects. Plus live `-devmode` matching: performer counts calls, VM performs for real, bridge compares.
- **Options `Info_AddChoice`.** The performer collects the menu of options himself, as the engine does after the dialogue function.
- **Tail in VM.** 651 the node from 6 845 (~9,5%) calls something that is not in the dictionary 203 scripting functions (801 call) and 31 engine function (`Wld_PlayEffect`, `Change_FH_Visual`…). Such assistants are called in VM with `self` and `other`, as a script: to raise them more expensive. 47 nodes with counters and 2 unraised conditions are entirely executed by VM, while the model does not have the order of calculations.
- **Protocol.** New Effects in `graph_patch` – The Next Version of the Protocol.

Order of work: performer and hook - about a week; order of calculations in the converter and reconciliation on a changing world - up to a week and a half; live matching, e2e and tail - about a week.

**What does it mean:**
- the director changes the effects of vanilla nodes, not just turns them off and adds terms;
- his new nodes can do everything vanilla can: routines, spawn, attack, options for answering.

This does not give independence from Daedalus: everything that is not dialogues remains scripts.

#### Step 1: Programs and Executor ✅ 2026-10-14

It started with what was the second calculation: the order of calculations. Instead of the performer of flat effects, the function has a second form - the program. The flat model remained for the director and validator.

**Work completed.**
- **Programme** ([program.cpp](../Jivat/ai_bridge/storygraph/program.cpp)): steps of function in order of bytecode, branching as is. The expression reads the state when a step came to it. The program reads all the functions of the dialogs: 4 139 conditions 4 139 dialog functions, 2 706 response options.
  - It's thought VM. Operator operands from right to left, call arguments from left to right. `&&`  `||` counts both sides.
  - A variable is read when it is taken off the stack, not when it is named: VM links the stack.
  - The challenge expression that no one took is a step. Bullko has a typo in the original, `Bullco_Leave_Day == B_GetDayPlus();` instead of `=`: no one needs a comparison, and the call is executed.
  - `storygraph <GOTHIC.DAT> --program DIA_LOBART_WORKNOW` — dialogue programs (condition and function) readable text.
- **Executive** ([exec.cpp](../Jivat/ai_bridge/storygraph/exec.cpp)), library.
  - Variables and fields read and write in VM characters, the engine functions call its own.
  - The functions of the scripts that the program calls run by VM as the `BL` instruction: engine swaps (`override_function`) also work. For this in ZenKit added `DaedalusVm::unsafe_call_bl`, edited in [VENDORED.md](../Jivat/lib/VENDORED.md).
  - A script function can return a link to its static variable and read it later. In the original, "all the talents of the thief" are three times more expensive than the last talent, not the sum of three: `B_GetLearnCostTalent` writes one variable three times, adding reads it after all three calls. The performer repeats this.
- **Programme reconciliation with VM** ([execcheck.cpp](../Jivat/ai_bridge/storygraph/execcheck.cpp)): `--check <сейв> --exec` and `--fuzz N --exec`.
  - The function is executed twice from the same state: VM and the performer.
  - Comparison of all engine calls at any depth with arguments and answers in order, returned value, all script variables and instance fields to which the function reaches.
  - The world of reconciliation now remembers items: Issue and withdrawal change the answer `Npc_HasItems`. Alric's case is being tested: there was 39 gold, after 89 was issued, both sides counted 89.
- **Engine, 20 lines**  `gothic.h`, `gamescript.h` and `gamescript.cpp`. The `dialogScriptFn` Hook is in three places: two conditions calculations (menu and `Npc_CheckInfo`) and the launch of the dialog or response function. If the bridge does not take the function, it performs it VM.
- **Bridge** ([dialoggraph.cpp](../Jivat/ai_bridge/dialoggraph.cpp)) in this version, he raised the function program at the first call. The measurements could be returned to VM. Counters were seen in `ai status` and in `debug check` (response field `programs`).

| Programme reconciliation | Runs | Engine calls checked | Disparities |
|---|---|---|---|
| 7 preservation | 76 888 | 1 024 084 | 0 |
| Random states, 20 per function | 219 680 | 3 123 180 | 0 |

No function is left VM.

**Verification of the reconciliation itself.** Errors were deliberately made in the performer, according to 5 random states on the function:
- operator Operator from Left to Right – 561 Disparity;
- link from the script function read immediately - discrepancy in the thief (`DIA_CH_DIEB_ALLE`);
- the arguments of the call are read when they are laid - there is no discrepancy. There are no such places in G2 scripts, but the performer still does as well VM.

**What's on the go** — junction:
-  ZenKit `$PHOENIX_FAKE_STRINGS` time string – working memory VM, not variable;
- the random world built NPC at the first `Hlp_GetNpc`, and the designer got into the run only the side that asked the first one. Now NPC is built in advance, and calls inside the engine call are not recorded.

**Tests**  [test_storygraph.py](../server/tests/test_storygraph.py): `--fuzz 5 --exec`, all saves with `--exec`, Alric's order and Bullco's typo, reference to the thief.  e2e `graph`: `programs`: The conditions of the whole world passed the programs, none fell, none remained VM.

**In game** (1 saving, programs enabled by default):
- `graph` — 13 from 13.  1 052 NPC, 4 055 conditions 0 discrepancies with the raised form. Programs: 4 056 runs, 0 dropped, 0 given VM.
- `repair` — 12  12: Hilda's menu before and after the quest transfer is counted by programs.
- `m6` — 5 from 5: Xardas's vanilla dialogue `DIA_XARDAS_WHEREEX` is selected from the menu and played by the program (lines, knowledge of the hero).
- No `[story] program` errors in logs.

Next steps:
- **Program edits by director.** Replace, insert or remove the step of the vanilla node: this is the "replacement effect". New `graph_patch` operations, the next version of the protocol, and a validator for them. Made in step 2.
- **New director nodes as a program.** Now they have their own vocabulary of 5 effects, and the program can do everything that vanilla can. Made in step 2.
- **Assistants `B_*`** still performer VM. To raise them by programs is a step towards the level 2.

#### Step 2: Director's Programs ✅ 2026-10-14

Director changes what vanilla dialogues do and gives programs to his own. Protocol v23 ([protocol.md](protocol.md#programme-programmes-v23)).

**Work completed.**
- **Program instead of script** — operation `program` in `graph_patch`.
  - You can replace the dialog function, its condition or the function of the answer option. `steps: null` scripting.
  - The director takes the current program with `story_program`, rules and gives back: "replace the effect" is to change the step.
  - The program is replaced in its entirety, not in steps: the steps are fragile, and the program is short (at the end of Lobart's 27 lines).
- **Programme JSON** ([exprjson.cpp](../Jivat/ai_bridge/storygraph/exprjson.cpp), `readProgram`).
  - Expressions are taken as written, without convolution of constants. `a && b && c` it is considered as `(a && b) && c` as compiler collects it.
  - New step `say` - line, original or own. It goes through `AI_Output`, so it gets in line with the scripting dialogue.
- **Bridging through JSON** (`--exec --via-json`): each program is written in JSON, read back, and then executed against the code VM.
  - Outcome: 6 845 dialogs and 5 state variants – 54 920 runs 767 990 engine calls, 0 discrepancies.
  - So the program that the bridge gave, after the return, is executed in the same way as the scripting.
- **Bridge** ([dialoggraph.cpp](../Jivat/ai_bridge/dialoggraph.cpp)) when taken, checks the names, number of functions arguments, that the record is not in constant and that the return corresponds to the function.
  - In this version, the director’s programs were performed even when the performer of regular dialogues was turned off. The calls they made were carried out VM.
  - Live reconciliation of conditions misses the conditions that the director replaced.
- **Dialogues between the director and the program** (`add_node.program`). The program is executed after `effects` and can do everything that vanilla dialog: any engine and script functions, branching. The dictionary of 5 effects remained: they are used for repairs and pay for lies.
- **Validator** ([programs.py](../server/src/gothic_ai/programs.py), [validator.py](../server/src/gothic_ai/validator.py)) evaluate the program by what it does.
  - See which variables the program writes and which quest ends. The program instead of the ending, which the quest no longer ends, is rejected: the quest would remain without the ending.
  - The condition is read if it is in one of the script forms: `return e` or `if c: return TRUE` and `return FALSE`. The condition of another form is considered to be feasible.
  - Prohibited: `KAPITEL`, chapter change, story dialogues NPC. Repairing a program doesn’t have a program: it doesn’t give more than the original ending, and the program can do anything.

**In game** (`SCENARIO=programs`,  1, Xardas) - 12 from 12:
-  `DIA_XARDAS_WHEREEX` program read (7 steps) and returned without modification;
- its own program instead of it: its own line played, +7 gold, +10 experience;
- `return 0`  `DIA_XARDAS_EQUIPMENT` hides the dialogue, `null` returns it;
- the scripting program returned unchanged;
- incorrect number of arguments rejected: `CREATEINVITEMS takes 3 arguments`;
- director’s dialogue with the program: line, +3 gold, gold branch, +5 experience;
- the program instead of the condition set before saving, returned after downloading.

`graph` — still 13 from the 13.

**Tests:** [test_programs.py](../server/tests/test_programs.py) — what does the program do and how does the validator judge it;  test_storygraph.py - reconciliation through JSON; in test_protocol.py — v23.

Next steps:
- **The director uses the programs.** While the edits are sent to the console (`graph program`) and e2e. First applications: Quest repair replays the original ending program as a whole, not a set of effects; the consequences of lying cut the vanilla reward.
- **Responses to the Director’s Dialogues.** `Info_AddChoice` it is tied to a `C_INFO` instance, but the director’s dialogue does not have it. Made in step 3.
- **My voice-over.** So far, only subtitles like `lines`. Done: v26, below.
- **Assistants `B_*`** — it's a level 2.

####  3 Step: Response Options in Director’s Dialogues ✅ 2026-10-14

The director's dialogue offers answers like vanilla through `Info_AddChoice`. Protocol v24.

**Work completed.**
- **Steps `choice` and `clear_choices`** director-in-the-game.
  - The option is added during the program, so it can be under the condition, as in scripts (`if hero.guild == GIL_NONE`).
  - His steps are executed when the hero chooses him, and they can offer options themselves: so the nested menu is built, like the teachers’.
  - The option chosen is no longer offered.
  - `id` default option – id dialog and option number in the program (`DIR_X.1`); he gets it `dialog_chosen`.
  - Options are in the menu in order of the program.  `Info_AddChoice` has the last addition to go first, but the director is more comfortable with the order in which he wrote.
- **Engine.**  `dialogExtraChoicesFn` Hook in `GameScript::updateDialog`, 8 Lines: The dialog box after the lines asks for options and the director's dialogues.
- **Dialogue window for tests**, nearer- 30 lines. `DialogMenu::entries` and `pick` show what the window offers now, and select a point like a player with keys. They are used by the debugging commands `talk`, `menu`, `menu_pick`: e2e follows the path of the player, not bypassing the window.
- **Validator** considers effects in body variants: the option may end the quest, it is the ending that can happen. In the program, instead of vanilla steps `choice` is prohibited: in the script dialogue, variants go through `INFO_ADDCHOICE` with the option function.

**In game** (`SCENARIO=programs`, Xardas) – 16 from 16, of which four are new:
- the dialogue of the director after the lines "offers" Gold "and More";
- the selected "Gold" gives +2 gold and disappears from the menu;
- "Next, removes options and offers "Experience";
- **in the dialogue window, like a player:** the hero talks to Xardas, chooses the dialogue of the director, after the line the window offers "Gold" and "Further", "Further" leads to "Experience", he gives +3 experience, after which the window again offers dialogues, and the conversation "ends End".

The first run in the window found a bug that the debug path did not see. The selected option has already been removed from the list, and the window did not find whose it was. The bridge now remembers the owner of each option, and debug check asks for options in the same way as a window.

**Tests:**  test_programs.py – option that ends the quest, banning options in the vanilla program, empty line of option; in test_protocol.py — v24.

** 1 level done.** The promised is even:
- the graph performs dialogs instead of VM (step 1);
- director changes the effects of vanilla dialogues (step 2);
- his dialogues can do everything that vanilla, right down to the answer options (steps 2–3).

The calculation does not make a live reconciliation of the performer with VM in `-devmode`: it was replaced by offline reconciliations on saves, on random states and through the JSON.

Next steps:
- **The director uses the programs.** While they're sending the console and e2e. First application - below.
- **My voice-over.** Just subtitles for now. Done: v26, below.
- **Level 2** — story-code.

#### Consequences of Disclosed Lies in Vanilla Dialogues ✅ 2026-10-14

First application of programs: lying changes the dialogues of the deceived ([consequences.py](../server/src/gothic_ai/consequences.py), protocol v25).

**What was wrong.** The hero lied to Lobart that he collected turnips, and took a fee. The next morning, the lie was revealed: Lobart is angry, refuses to talk, rumors are circulating, demands payment. But for scripts, the quest remained completed, and the rest of Lobart’s dialogues took this into account:
- he sold work clothes on 10 gold cheaper "for working on the field", with a remark about it;
- when asked about the job, he answered like the person who did it.

**Rule.**
- When the deceived learns about the lie, in his dialogues, except for the dialogues of the quest itself, the variable quest reads as "still going".
  - The turnip discount and the line about it disappear.
  - Lobart talks about work as someone who hasn't finished with turnip yet. All of this is his own voiced remarks.
  - The end of the quest remains as it is: the reward is not taken a second time.
- Until the hero makes amends (amends.py), the cheated pays half for another job, but not less than 1 gold. This also applies to `B_GiveInvItems(self, other, ItMi_Gold, n)` issuance, and `CreateInvItems(other, ItMi_Gold, n)`. After payment, pay as before.
- Editing is built by code from scripting programs: `story_program` with `own: true` gives the original even under the editing of the director. Each one is checked by a validator, and they're in the log of the branch. The calculation is based on `found_out` and `amends`; what hasn't changed, doesn't go back.
- NPC he knows this in a live conversation: he is recorded that he does not consider the work done and pays half before payment.

**In game** (`SCENARIO=vlie`,  1 retention, Lobart) – 11 from 11, two new checks.
- `consequences`:  `DIA_LOBART_BUYCLOTHES`, `DIA_LOBART_MOREWORK` (condition and dialogue), `DIA_LOBART_RUEBENRUNNING_GOLD`, `DIA_LOBART_BUGDEAD` and `DIA_LOBART_ORKSWEG` (payment) were replaced after disclosure, the validator did not reject anything.
- `no_discount`: clothing costs 80 gold, although the quest for scripts is completed; vanilla 70.

**Tests:** [test_consequences.py](../server/tests/test_consequences.py) — what is rewritten and what is not (end of the quest, fee hero NPC, entry in variable quest); half-payment after payment; recounting doesn't send anything; second chance: what is removed from the ending, opening the quest, removing all edits when the lie is ironed out. V test_protocol.py — v25.

The general rule is: any cheated, any quest of scripts, lies about objects or about killed people. The game is tested on Lobart; other NPC they will be rewarded and rewarded when they see the game.

**Second chance** ✅ 2026-10-14. Payment not only returns the previous payment, but also opens the quest again.
- The variable quest is going again, "the"magazine's subject matter is going again, and the magazine's "entry reads: Lobart accepted my apology. The work is never done, you have to do it properly".
- The end of the quest the second time does not pay: the hero has already taken the award by lying. Her program strips away experience (`B_GivePlayerXP`), NPC (`B_GiveInvItems(self, other, …)`, `CreateInvItems(other, …)`) and answer options that pay for the program. Remarks and everything else - as in scripts.
- When the hero plays the ending for real and the quest is completed, the lie is ironed out the fact is that the story is (not true `lie_made_good`). Dialogues cheated again script: discount for turnips returns honestly.
- NPC he knows every step in a live conversation: the work is again for the hero, the second time he does not pay; the job is done - counts.
- The count looks at the world once for all the edits. If the game does not respond in time (NPC beats the hero at this point), the count is repeated in 10 seconds, up to three times. The first run of e2e caught it: edits stood halfway.

In the game (`vlie`) - three more checks:
- `reopened`: the quest goes again, the ending doesn't pay;
- `made_good`: with a real turnaround, the ending performs the quest, and the gold and experience of the hero do not change;
- `discount_back`: clothing is cheaper on 10 Gold.

#### Director's voice-over remarks NPC ✅ 2026-10-14

Previously, every dialogue of the director (repair quest, payback for lies, editing programs) sounded silent, with only subtitles, although live NPC lines are voiced. Now the director's lines sound like NPC ([protocol.md](protocol.md#voice-of-the-directors-lines-v26), protocol v26).
- The bridge puts the line in line, as before, and asks the server to voice it (`line_voice`). The server synthesizes it with the voice and persona of this NPC, as in a conversation, and sends a stream for the same line.
- Lines of one dialogue are voiced in order, in a separate connection with the voice service: live conversation and scenes are not waiting for them.
- **If the voice is late.** The first line of dialogue usually begins before the voice comes (the first sound in VoxCPM is about 0,3 s a voice). The voice is heard from the moment of arrival, and NPC and the dialogue window wait for him to finish. The (`DialogMenu::aiOutput`) dialogue window is now waiting for the second participant.
- The hero’s lines remain subtitles: his voice – the original, fictional TTS voice – does not fit with him.
- Without voice service - subtitles as before.

In the game (`SCENARIO=programs` with `TTS=fake`): his own line of Xardas from the director's program (`voiced`). Tests in test_tts.py: two lines of the director are voiced in order for their id; without a voice, the server sends nothing.

#### Repair quest: options for the original ending ✅ 2026-10-14

When the quest is left without an ending, repairs pass it on to its successor: Lobart is dead, turnips take Hilda.
- **Like it was.** The effects of the ending were one list, and the answers in it merged into simple effects: choosing "5 gold", the model simply gave gold, the hero had no choice. The option without effects ("Better sell clothes cheaper!") did not fall into the list at all.
- **Options as in the original.** Now the version of the original ending goes to the summary of the model as a whole, with the answer of the deceased and with the fact "that the option gives: "Give me 5 gold coins!", in response: "Hold" – the hero: ITMI_GOLD ×5"; the option without effects - "does not give anything". The model chooses which options the successor will offer, and can write for each answer (`answers`). The option that promises what only the dead could give, she does not take, and what the variant gives, the successor gives in response to it, and not earlier in conversation.
- **Body of option** is built from the script program variant (`story_program` with `own`), the function `borrowed`:
  - the hero's lines are his original, voiced;
  - the lines of the deceased are removed, the successor's answer arises after the first player line and sounds his voice (v26);
  - the only ones that were left behind were the dead;
  - `Info_ClearChoices` becomes `clear_choices`;
  - no options for the next level: the transmission menu has one level.
- **Condition of option** it's a little bit of a transferable thing, except that it's already "a" dialogue, and it's only offered to a hero without a guild, like Lobart. And "the hero 20 rap" is not tolerated: the successor could already pick up the turnip, and these 20 rap his dialogue and so looks in his condition.
- **The rest is as before:** experience, pick up turnips, variable quest, entry to the journal - effects.
- **Validator.** The ban on the program for repairs is replaced by a check: everything that the effects and the program (`B_GiveInvItems(self, other, …)`, `CreateInvItems(other, …)`, `B_GivePlayerXP`) give is no more than the original ending. A number that is not constant is considered to be greater than any limit.

**In game** (`SCENARIO=repair`) — 13 from 13. Lobart dies, his rejected candidacy returns to the model, the ending takes Hilda. Its node offers "Better sell clothes cheaper!" (under `hero.guild == GIL_NONE`) and "Give me a 5 gold coins.!"; the hero chooses gold and gets exactly 5, experience - 50, turnips are given.

**With a live model** (`LLM=chatgpt`, Sol) — 11 from 11 in six runs, repairs accepted from first sentence. Each time the ending takes Hilda, the award is like Lobart, the answer to the option is written by the model herself ("Hold on. Cheap model does not offer")"ever:" a discount on his clothes promised Lobart, and sell it to no one else Clothes ("cheaper you promised Lobart, not me."). The first three runs went without a response from the deceased in the summary: then the model decided the same thing, guessing one line of the hero, and in one run Hilda "paid" twice – in conversation and in response to the option. The scripted model in e2e still takes both options: this is how the condition of the variant in the game is checked.

**Tests:**  test_director.py - summary with the variant and the answer of the deceased, the option without effects, the body of the variant (hero's line, Hilda's answer, her gold, empty branch removed), the condition of the option without asking the dialogue;  test_programs.py: Program experience beyond the original end is rejected.

#### Quests of scripts from free conversation ✅ 2026-10-15

Bug from the player's game, 2026-10-14. Cavalorne's Quest "Gangsters of Cavalorne" did not count:
- the player negotiated with the Cavalorne in his own words;
- together they killed Brago and his men;
- the player gave the letter to the player.

There was no experience or entry in the journal.

**Why.**
- **Conversation in your own words quest does not start.** The effects of the dialogue "Can I help you with the bandits?" (HELFEN) did not play, the quest remained unstarted.
- **The Count never saw the end of the quest.** Both ends of Cavalorne close the quest in the `B_Addon_Cavalorn_VatrasBrief` script auxiliary function, and the converter held it with an opaque call. For the model, the quest had no endings. This is the case with 16 quests, their variables write only such functions.
- **Cavalorn didn't know what was next.** Lines of the same function ("Take it to Watras...") his model did not see. That's why he took a letter to himself.

**Converter: Auxiliary quest function unfolds in dialogue** (`Lifter::inlines` in [lifter.cpp](../Jivat/ai_bridge/storygraph/lifter.cpp)).
- **What function is unfolding.** The function of scripts that:
  - nothing back;
  - quest-variable `MIS_*`;
  - self-emergence.

  Its calls and records become the events of the dialogue: under its condition and with its state, that is, the function reads what the dialogue recorded before the call.
- **Limitations.**
  - Depth is no more than three calls.
  - The functions that the model reads by name do not unfold: change of the `B_Kapitelwechsel` chapter, experience, journal, training and other assistants from the dictionary. Otherwise, the `chapter` effect would disappear, and the validator distinguishes the main plot by it.
- **Convergence of effects** the function is transparent: its internal challenges are recorded as challenges to the dialogue itself.
- **What's up.** Cavalorne's quest now has two endings: BRAGOKILLED and PCKILLEDBRAGO. The changes affected the 64 nodes, the condition became unknown only in one, in Andre's dialogue about the fine for the crime. The director doesn't touch that kind of dialogue.

| Convert with VM | Do | After |
|---|---|---|
| Effects, 7 saves: matched/not clear patterns/disparities | 44 371 / 3 544 / 0 | 44 413 / 3 551 / 0 |
| Effects, random states | 126 675 / 10 225 / 0 | 126 795 / 10 245 / 0 |
| Conditions, 7 of saves | 28 959 from 28 959 | 28 959 from 28 959 |
| Programs, 7 saves | 76 937 | 76 937 |

**End of the conversation** ([vanilla.py](../server/src/gothic_ai/vanilla.py)).
- **When is it proposed.** Not just the quest. It's also offered when the ending condition is looking at the variable quest itself. "The bandits are done" is waiting for the quest to be untried: the hero killed them without asking them. Then in the NPC setting it "says: The hero can say what he did himself ... without your request.".
- **A world where the hero's statement is true.** In it:
  -  NPC 's dialogues are considered to be told: he could have said the same thing in conversation;
  - where NPC stands, no matter: BRAGOKILLED awaits Cavalorne at the gangster camp;
  - the (`C_BragoBanditsDead`) scripting condition is: who should be dead. This is visible in the setting ("will be dead: Bandit ×2, Brago") and for checking with your own eyes.
- **Lies and truths.** What NPC told in the conversation is not considered a hero lie.
- **Companion mark in squadron** (`aivar[AIV_PARTYMEMBER]`): the issue puts it, the ending removes, as in scripts. The `party` (v30) effect is also used to determine the ([orders.py](../server/src/gothic_ai/orders.py)).
- **The ending played is celebrated by the heard** (`story_effect knows`, v31): the menu no longer offers it, and knowledge of NPC considers it to be said.
- **There are lines to the ending in the setting:** "You are speaking in the (game say it in your own words): …". Cavalorne knows about the letter to Watras.

**A call order** (tool `give_quest`).
- **What NPC Can Do.** Dialogues that put `LOG_RUNNING` quests if the quest is not started and the dialogue is not heard. The condition is considered in a world where your NPC dialogues are told in conversation.
- **In the environment:** "You can give the hero an assignment to "the Bandits of Cavalorne" - in the game it is your dialogue on his "words Can I help you with the bandits?"; it's the one you say: …".
- **When we agreed,** NPC calls `give_quest`, and the dialogue is played without lines: variable quest, magazine, companion mark, the dialogue itself is marked by the heard.

** 2026-10-21 Supplement: Greg Award and Choice Terms.**
- The award before the issue is calculated by the same execution of the ending and `_reward(played)`, as at the surrender, in the world after the effects of the issue. Both lines of the situation include an addition from `gamedata/quest_rewards.json`.
- The general table "Quest → Things" adds to the `MIS_ADDON_GREG_BRINGMETOTHECITY` map `ITWR_MAP_NEWWORLD ×1` and `ITFO_ADDON_RUM ×2`. `accept_quest` and the observed `questlog` transition to `success` use one payout: atomic `create` and `give` from the giver, then the fact `vanilla_reward`. The cache for free transactions lives separately in [contracts.md](contracts.md).
- `_claim` considers `when` choices in parental dialogue, including `NPC_HASITEMS` checks without comparison. The alternatives are available clothing (`ITAR_BAU_L` or QOQ `ITAR_BAU_M`); without both, counting on the word keeps the truth and lies fetch according to the old rules.
- Checks: `test_vanilla.py`, `storygraph --check` matching from `test_storygraph.py`, e2e `greg` matching with fake model (new game, fair surrender and independent line without clothes).

**In game** (`SCENARIO=vgive`, new game, Cavalorne) - 5 of 5:
- in the circumstances, there is an assignment that Cavalorne can give;
- the hero offers help in his own words: the quest is coming, HELFEN is missing from the menu;
- bandits killed: in the atmosphere appeared lines of the ending with a letter to Vatras;
- the hero says that they are dead: the ending of the scripts played - the quest is completed, `MIS_ADDON_CAVALORN_LETTER2VATRAS` is going, the experience of +100, 50 gold (the hero has no armor), there are no lies;
- no dialogue is offered anymore.

**With a live model** — too 5 from 5. Cavalorn gave the errand himself ("Tell me when you're ready and we'll deal with them."). "He went to" see one of the dead (`check_claim`) and only then counted.

**Tests:**
-  test_vanilla.py: the order in conversation and the ending of the untried quest - their dialogues, disassembled condition, the truth without lies;
- in test_protocol.py — v31;
- test_storygraph.py — reconciliation.

**What's not:**
- the deals still don't know anything about quests;
- quest, which scripts give not a dialogue, but an event, so do not give.

#### Emulation Ikarus removed ✅ 2026-10-18

Removed emulators memory and processor Ikarus/LeGo: mods are not the goal of the solution 2026-10-14; on vanilla Gothic 2 NotR emulation was not included.
When you load Ikarus/LeGo scripts, an error is written to the log, the loading continues; the bridge no longer shuts down the program itself.
`compatibility/phoenix.*` it's a packing of mixes for the old one phoenix.
 ZenKit still has naked, `unsafe_call`/`_bl`/`_external` and opaque instances: they are used by the plot graph and combat definitions/SVM.

###  2 Level: All story code is 3–5 weeks

Variables that read and write dialogs write 226 scripting functions outside of dialogs. Some of them are assistants, called dialogues themselves. The rest is a story outside of dialogue:
- use of objects: letters, diaries, recipes (`Use*`);
- triggers of the world `EVT_*` and mobsie `PC_*`;
- entry and change of chapter (`B_ENTER_NEWWORLD_KAPITEL_*`);
- world-start (`Startup_*`, `Init_*`);
- death NPC (`ZS_Dead`).

 `MIS_*` among these 26 variables: Quests live almost entirely in dialogues.

Need nodes of a new type "event → effects": the object used, trigger, death, chapter, entry into the world. And intercepts where the engine calls for these functions: `invokeItem`, `useInteractive`, triggers, start of the world. The converter will cope with them, it works on any bytecode. Crimes and reputations will fall here if they are remade ([Later](#later)).

###  3 level: without Daedalus for months, no need

I would have to re-write the whole game logic:
- 313 AI states and perception;
- 141 spell-work;
- AI combat (`FIGHT.DAT`);
- 1 156 routine.

 NPC and object data (2 660 instances) are translated into JSON mechanically, behavior is not. It doesn't do anything for the plot. Mod compatibility is not an argument: we do not support it ([director.md](director.md#border-who-owns-what)). The body of living NPC is already moving towards a fast model ([npc-agent.md](npc-agent.md)).

### How to go

If you do, then the level of 1 and one node. Interception is included for nodes that the graph understands completely and which have passed the reconciliation, the rest executes VM. Recoil - turn off interception.

The principle of "execution separately from the model" then changes: for intercepted nodes, the graph is the execution, and VM is the benchmark in reconciliation.

## Later

- **Crime and reputation.** Now it's scripts:
  - pocket theft: `C_Beklauen` in 227 conditions;
  - crime level `B_GetGreatestPetzCrime` and counters `PETZ`;
  - reaction in AI states.

  Redesign the whole thing. The basis is the graph, chronicle and beliefs from the stages 1–4. Plan — [crime.md](crime.md).
- **Patch DAT** — only if it's not there.
