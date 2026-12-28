# Gothic II  Daedalus -free: How it works and what’s next

 Gothic AI development diary, about 6 minutes. Timecodes indicative. Text in citations - voiceover.

**Installation in Gothic Shorts.** Seven chapters are collected in 20 scenes of Remotion `Explainer`,  `wide` (1920 × 1080, 30 frames/s). The first two digits in the name of the scene are the chapter number. The plan is stored in a private repository Gothic Shorts in the `videos/daedalus/plan.json`. In the `~/.local/share/gothic-ai/explain/daedalus/` work folder are the text for the studio and a sheet of reference frames `render/storyboard.jpg`. All diagrams, numbers and signatures are drawn by the composition. [Rules of installation and horizontal format](https://github.com/kaifaty/gothic-shorts/blob/main/explain/README.md)

**Rhythm and sound.** Storyboarding and recording are based on the global skill `explainer`, rhythm and gluing are `beat-sync-editing`. Until the voice is recorded, the times of chapters and staff changes serve as a reference point. When editing, combine the change in the scheme with the word that explains it. Between the chapters is a straight glue. In the scenes with the price and the reward, we keep the same composition so that the eye immediately finds a new meaning.  Gothic Shorts Studio has a text for the phrases. After recording, we mark the words in the selected takes and put gluings and subtitles on them. Under the voice - one musical theme of the game. Accents of paper and wood from the library of the channel. The final sound passes the usual Gothic Shorts volume, peaks and clicks check.

## 0:00–0:36 · Intro, the main news and the full picture

**Installation · 01a–b.** Open with a live flyby of Khorinis with a greeting and release title, then show the result - the regular "Night of the Raven" works without a Daedalus interpreter, opens the old save and passes four worlds - and a short release map.

> Hey! This is a diary of the development of Gothic AI, a project where we bring the world of "Gothic to" life with the help of AI and a modern engine.
>
> We removed from "Gothic 2: Night of the" Crow script interpreter Daedalus. The game starts, opens the old save and passes all four worlds without the original programs. And we didn't do it for the sake of beautiful refactoring. We needed to take the rules of the game from closed code to an open format that both the engine and the AI understand. As long as "Gothic" logic is locked inside old scripts, the world cannot truly respond to the player – and the three parts of the series remain three separate games.
>
> Now let me show you the whole picture: what was the "Gothic" before and what we replaced with Daedalus. What it is changing in practice today. And how the common rule format leads to one end-to-end campaign from the Barrier to the mainland.

[Results of transfer and inspection of assembly](README.md#implementation-and-verification) · [Transition to assembly without an interpreter](https://github.com/kaifaty/GothicAI/pull/1773)

## 0:36–1:26 · How "Gothic" worked before and what it all came up with

**Installation · 02a–c.** Schedule, trade, dialogue - on the line for each rule. Then the modder work cycle from the `.d` file to the in-game validation and community tools (Ikarus, LeGo, Union, VS Code). On the phrase about the limit for the living world with AI, we emphasize the fragmentation of logic by files.

> Daedalus —  Piranha Bytes invented the language "for Gothic". And it was the whole living Gothic thing: "when the"blacksmith goes to the anvil in the morning and to the fire in the evening when the guard does not let the ragman into the city, what the shops sell, what the residents talk about - and even the issuance of trophies, music and the main menu. During the game, these scripts were executed by a built-in interpreter.
>
> So modders for years added to the "Gothic" characters and quests. Open the file, change the condition, collect scripts, run the game and check.
>
> When Daedalus was not available, the community built an ecosystem. The Ikarus library taught scripts to look directly into the memory of the engine, LeGo assembled ready-made modules for the interface and mechanic on top of it, and Union allowed you to write full-fledged plugins to the engine on the computer C++. For the classic mods, that was enough. But for the living world with AI, there's a limit here. In scripts, logic is scattered across thousands of individual files and checks. The game just executes the code line by line, but does not see its plot as a single map of connections.

[Language description from developers](https://mdk.gothicarchive.org/docs/skripte/gothic_skriptsprache.htm) · [The work cycle in the original Gothic MDK](https://mdk.gothicarchive.org/docs/mod/gothic_mod.htm) · [Ikarus](https://github.com/Lehona/Ikarus) · [LeGo](https://github.com/Lehona/LeGo) · [Union](https://union-framework.gitlab.io/docs/gothic-api/concept/) · [Extension to VS Code](https://github.com/kirides/vscode-daedalus)

## 1:26–2:32 · New scheme: graph, tables and engine

**Installation · 03a–c.** Three layers open in turn under the voice: StoryGraph, ready-made tables, engine. Next – a scheme of single import rules in the preparation of the base. Finish with a six-week timeline (12 October → 24 November) and split two steps: first transfer the rules, then delete the interpreter itself.

> So we've broken down the Gothic "rules" into three clear layers. First — StoryGraph. In it all dialogues, their conditions and actions are recorded in the form of a single graph. Now the program can see which conversations depend on the same task or event. The second layer is the ready-made rule tables. Trading, trophies, changing chapters, updating the magazine, music and the main menu we extract in advance from the scripts. The third layer is the engine itself. When a graph or table tells you to hand over an item, check inventory, or update a log, the engine does so directly and saves the state in the same save format.
>
> All these rules and graph are prepared once when importing the base. During the game itself, the engine no longer disassembles scripts - it reads the finished graph and tables.
>
> The journey from the first graph of dialogues to assembly without an interpreter took a little more than six weeks. First, we put the rules in the graph and tables, and at this stage the game was no longer a black box, its behavior could be changed and checked. And then they took down the interpreter. For "Night of the Raven" it became simply not necessary, and without it we are one hundred percent sure that the game is nowhere quietly calls old scripts.

[First graph of dialogues](https://github.com/kaifaty/GothicAI/commit/8ee760c50c4fc6cecf39818d0ed8440b612cc079) · [Deferral of staff dialogues](https://github.com/kaifaty/GothicAI/pull/1772) · [How the engine updates the magazine](../../../Jivat/common/game/gamescript_rules.cpp)

## 2:32–3:34 · Scale and how we checked that nothing was broken

**Installation · 04a–d.** Open 199 Quests, 4 139 Dialogue Tags and 50 Merchants. Then a short scene with Larez: on the word "ornament" appears the transfer of the subject to the hero. On the question "How to make sure?" we move on to the reconciliation of performers, the number 54 955 appears on the words "such pairs". We conclude with the final check of the staff base with zero executable programs Daedalus.

> Only in "the Night of the" Crow had to move one hundred and ninety-nine quests, more than four thousand themes of dialogue and fifty traders.
>
> At first, the count only suggested to the game what lines to show. Then we moved on to the action itself. Remember how Larez in the port gives the hero part of the ornament? It used to be a script. Now the count runs the transfer himself, and the engine puts the ornament in the inventory - without a single instruction Daedalus.
>
> How to make sure that in four thousand dialogues nothing is broken? We gave the old interpreter and the new graph the same data. We watched what the hero had in his inventory, what the game remembered and what commands the engine received. We compared nearly fifty-five thousand of these pairs. The results were consistent in each.
>
> After that, we checked the whole game. The assembly without an interpreter opened the old preservation and in a separate run passed all four worlds - without Daedalus programs in the database.

[Volume of graph and 54 955 pairs of executions](../../../docs/story-graph.md#plan-and-log) · [The old-preservation and four-world runs](README.md#implementation-and-verification)

## 3:34–4:14 · What this gives us in practice is a short example with Lobart

**Installation · 05a–c.** A short example of three scenes: Lobart on the field (`lobart-farm.jpg`), then the StoryGraph scheme, where one rule for a defrauded character finds immediately both the purchase of clothes and the question of work, and the `vlie` (80 → 70 gold, without a second payout).

> Here's a quick example of how to move the rules to the graph. In the early Gothic AI version, we tricked Lobart into believing, the game counted, and the next morning he uncovered the deception. But the old scripts still gave a discount on clothes and considered the field cleaned up, because they just looked at the old mark.
>
>  Daedalus would have to manually search and edit each such dialogue. In StoryGraph, we once set a general rule for a defrauded character, and the program found all of Lobart's conversations with a check on that task.
>
> After exposure, the discount disappeared - clothes began to cost eighty gold instead of seventy. And when we reconciled and handed over the real turnip, the discount returned without repayment. We checked this branch before we removed the interpreter, and it was the graph that worked here.

[Conditions and activities of the dialogue C_INFO](https://mdk.gothicarchive.org/docs/skripte/classes/c_info) · [They usually find and change dialogues](../../../server/src/gothic_ai/consequences.py) · [Test results for Lobart](../../../docs/story-graph.md#consequences-of-disclosed-lies-in-vanilla-dialogues--2026-10-14)

## 4:14–5:08 · Two ways to play and your stories

**Installation · 06a–c.** We are diluting two modes with a visual pair. The first is a ready-made, pre-written plot the (main game or mod without AI during the passage, the column "Crow Nights" already works without a model). Next – how to write such a story yourself with your agent, check the forklifts and pass on to friends (plus the already proven quest chain and validator). Third frame – second mode: a live story during the game under the control of the AI director, including an already working revision of the conditions of the quest.

> There are two ways to play this game. The first is a pre-made, pre-written plot: the main game or mod, without any AI during the passage. Today you can turn off the model and talk to the residents of the "Crow Night" – their lines and rules of the game takes directly from the graph.
>
> By the way, we want to give a simple opportunity for anyone – without any technical knowledge – to make their story with the help of an agent. And if you want to share a ready-made story, and those who will play it, the model will no longer need to be used. We have already done the first test: the model came up with a chain of two quests, and we passed it in the game with the interpreter. Some errors like an item that has nowhere to take, the check catches before starting, and on the same basis you can test branches on saves and make a condition editor.
>
> The second way is a live story that is born right during the game under the control of an AI director. Here the plot will not sew it up: even if the key character is dead, the director knows how to rebuild the task so that the branch does not break off. And even now you can just renegotiate with the one who gave you the order, and remove some of his conditions right in the conversation - he will remember the new agreement and then demand only the remaining.

[Chain of quests in the game run](../../../docs/director.md#3-events-and-chains) · [How an agent describes roles and tasks](../../../server/src/gothic_ai/chains.py) · [Check descriptions, participants and order of quests](../../../server/tests/test_chains.py) · [Execution of a graph with the AI turned off and changing the conditions of the quest](../../../docs/story-graph.md#how-it-works-now)

## 5:08–5:56 · One campaign from Gothic I to Gothic III

**Installation · 07a–b.** Map of the trilogy marked "Campaign Plan": the second part marked the proven "Night of the Raven", the first and third - that the worlds and the plot have yet to move. Further, one preservation passes through three parts on the example of Torus: the branch "divided in peace" (Old camp → Yarkendar → Trelis) and the branch "killed in the Old camp" (it is not in Yarkendar, nor in Trelis, at the gate another person). We close with a letter with a letter.

> So far, all this is working inside one game - the second "Gothic". The main goal is that all three "Gothic" live in the same engine and run as a single campaign. Today we checked out the entire "Crow Night". It is still necessary to transfer worlds, combine scripts of the first part and tasks of the third and connect familiar characters.
>
> Imagine: in the first part you stood in front of Torus at the gate of the Old Camp. If you parted with him in peace, in the second part he will meet you again in Yarkendar. And on the mainland, in the occupied by orcs Trelis, he recognizes an old friend and helps from the inside. But in the first part, you could have killed him in the Old Camp. Then neither in Yarkendar nor in Trelis Torus will be no more. Another man will take his place at the gate, and the whole branch will go differently.
>
> We want to keep all the hero's decisions from the first game to the third. So that in Part Three the world really remembers what you did in the first two – and giving up Daedalus was the first big step to that.
>
> The project is open and we would welcome anyone who "loves" Gothic – come to our GitHub with ideas found by bugs or code. Reference - in the description. See you!

[The idea of the end-to-end campaign and the differences between these characters](../2026-11-14-rpg-records/README.md#summary) · [Differences between the first and second parts](../../../docs/gothic1-differences.md) · [Scripts Gothic I](https://mdk.gothicarchive.org/docs/skripte/gothic_skriptsprache.htm) · [ Gothic III dialogue and quest formats in the guide Genome Lite Edition](https://www.piranhabytesitalia.it/wp-content/uploads/2013/06/guida-al-genome-lite-edition-di-g3.pdf)
