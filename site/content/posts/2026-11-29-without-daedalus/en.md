+++
title = "Gothic II without Daedalus: how we replaced the scripts and what it unlocks"
summary = "Stock Night of the Raven boots, loads an old save, and runs through all four worlds without the Daedalus interpreter: three new layers, 54,955 parity checks, and the path to one trilogy-wide campaign."
date = 2026-11-29T10:30:00+03:00
cover = "cover.jpg"
youtube = "Eq3Qk0slZvY"
wide = true
+++
We removed the built-in Daedalus script interpreter from Gothic II: Night of the Raven. The game runs on Jivat Engine, loads an old save, and goes through all four worlds with zero original script programs in its data. The seven-minute video above walks through the whole picture (Russian narration with English captions); here is the summary with links to the code.

![Frames from the video (labels in Russian): Daedalus code and the Ikarus/LeGo/Union ecosystem; the three layers replacing the interpreter; 54,955 dialogue parity checks; the Lobart turnip lie comparison; two ways to play; Thorus's branch from the Old Camp to Trelis](sheet.jpg)

## Why drop Daedalus

Gothic's routines, city guards, shops, dialogues, loot drops, music, and main menu all ran on Daedalus. When the scripting language wasn't enough, the modding community built Ikarus, LeGo, and Union on top of it — plenty for classic mods.

The limit shows up once the world has to react to unexpected player choices. In scripts, logic is spread across thousands of files and isolated flag checks: the interpreter executes code line by line, never seeing the story as one connected map. For the same reason, the three Gothic games remain three separate games with separate scripts and saves.

## Three layers instead of the interpreter

We split Night of the Raven's rules into three layers built once when importing the game data:

1. **StoryGraph.** All 199 quests and 4,139 dialogue topics — with their conditions and effects — live in one graph. Both the engine and AI can see which conversations depend on the same quest or event.
2. **Prebuilt rule tables.** Trading (50 merchants), loot, chapter changes, journal updates, music, and the main menu are extracted ahead of time instead of being interpreted during play.
3. **The engine.** When the graph or a table asks to hand over an item, check inventory, or add a journal entry, the engine does it directly and writes the same save format. When Lares hands you a piece of the ornament in the harbor, the graph triggers the transfer and the engine puts the item in your inventory without a single Daedalus instruction.

Going from the first StoryGraph commit to a build without the interpreter took just over six weeks. To make sure nothing broke across four thousand dialogues, we fed the old interpreter and the new graph identical starting states and compared inventory, saved variables, and engine calls. Across **54,955 execution pairs**, every single one matched. After that, the VM-free build opened an old save and ran through all four worlds with zero Daedalus programs in the data.

## What it unlocks in practice

- **General rules instead of patching scripts by hand.** When the hero lied to Lobart about harvesting his turnips and got caught the next morning, the original scripts still gave the clothing discount based on the old quest flag. In StoryGraph, one general rule for a deceived NPC found every Lobart dialogue checking that quest, raised the clothes price back from 70 to 80 gold, and restored the discount once the hero brought real turnips — without paying twice.
- **Two ways to play.** First, a fixed, pre-written story (the base game or a mod) with no AI running at all: already today you can turn the model off and talk to Night of the Raven's NPCs straight from the graph, and the same layer can catch bugs like unobtainable items before launch. Second, a living story run by an AI director that rebuilds a quest if a key character dies and remembers quest terms renegotiated mid-conversation.

## What we keep honest

- Lobart's lie branch and the first agent-made two-quest chain were tested before the interpreter was removed — StoryGraph was already handling the rules.
- Full parity and the VM-free build cover stock Night of the Raven today. Gothic I and Gothic III worlds and scripts are not ported yet.
- The narration is the author's own voice. The music is Gothic II's (Kai Rosenkranz). All footage is captured in-game on Jivat Engine, based on [OpenGothic](https://github.com/Try/OpenGothic).

## Next

The long-term goal is all three Gothic games running in one engine as one continuous campaign where player choices carry forward — from meeting Thorus at the Old Camp gate to Jharkendar and Trelis. Ahead are porting the worlds, unifying Gothic I and Gothic III rules, and building story authoring and validation tools that don't require coding.

Not playable yet: it runs from source on macOS and needs your own copy of Gothic II: Night of the Raven. Details of the VM-free runtime are in the [migration report](https://github.com/kaifaty/GothicAI/blob/main/reports/engine/2026-11-24-native-game-runtime/README.md) and [`docs/story-graph.md`](https://github.com/kaifaty/GothicAI/blob/main/docs/story-graph.md); the graph executor is in [`storyruntime.cpp`](https://github.com/kaifaty/GothicAI/blob/main/Jivat/ai_bridge/storyruntime.cpp), lie consequences in [`consequences.py`](https://github.com/kaifaty/GothicAI/blob/main/server/src/gothic_ai/consequences.py), and the AI director in [`director.py`](https://github.com/kaifaty/GothicAI/blob/main/server/src/gothic_ai/director.py). The project is open source — ideas, bug reports, and pull requests are welcome on [GitHub](https://github.com/kaifaty/GothicAI).
