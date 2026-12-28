# NPC as data: their format of recording, routine and classes

Study, 2026-11-14, `main` on `855d3d83d`.  2026-11-14 user says start D1; D1 the same day, the final part is in the section ["Summary D1"](#summary-d1). D2 done 2026-11-17The bottom line is in the section ["Summary D2"](#summary-d2). D3 started 2026-11-17, the plan - in the section ["Plan D3"](#plan-d3). The rest is not the solution.  2026-11-14 asked if it is possible to transfer characters from the Gothic bytecode to their formats: to transform what is transformed, and the general AI, if necessary, to write again. And he said to start with research. The note answers what exactly lies in the scripts, what has already been transferred from this, what format is needed and in what order to transfer.

Numbers count [`census.py`](census.py) in this folder. He reads the basic script program from the ready-made base:

```bash
python3 reports/engine/2026-11-14-npc-data/census.py
```

Related Notes: [frame RPG without VM](../2026-11-14-rpg-records/README.md) (Step 7 of the Layer Plan), [community-test bench](../../../docs/society-sim.md), [plot-line](../../../docs/story-graph.md).

## Summary

- **About 79% bytecode – data or already transferred.** The game is already playing dialogue (38%) from its graph.  NPC, Objects and Dialogue Theme (30%), Daytime (8%) and World Arrangement (2%) designers are direct lists of assignments and calls without a single branching.
- **Real AI is small.** 108 states occupy 2% bytecode. Together with everything they directly call, 7%: 532 functions.
- **Data is transferred by the image at import.** Import is performed by the designer in VM, records the result and compares it with the original field in the field. So have already moved programs, lines and dialogues.
- **We have half the stuff we need, but in three places.** The order as data can test bench society and their characters director. The catalog of classes lies in the setting of the test bench. Character cards - on the server. The format should be reduced to one source.
- **Definition and state separately.**  NPC is an immutable record in the database. State - a record in memory in which the game and scripts are written (step 7.2). The designer becomes a copy of the first into the second.
- **VM stays bypass.** What is not transferred, she performs. The transfer is one kind of data and one state, with parity at each step.
- **Your AI sits on top.** Recording the schedule - anchor of the day. The worries, needs and mind on the model choose what to occupy their free time. This layer is already being built; the format gives you data without it VM.

## How other projects solve this

Open source overview. Where the original source is not opened, it is noted.

- **Bethesda (Oblivion, Skyrim) — packet.** A package is a time window, terms, flags, and a procedure template. The list is read from top to bottom, the first suitable. In Skyrim, the layers go like this: scene, quest, your character list, default lists ([reference Skywind](https://handbook.tesrskywind.com/dev/Scheduling)). No need for counters: food and sleep are normal packets by the clock.
- **Trap Oblivion.** Free needs broke the author’s plot: according to the retelling of the developers, drug addicts killed the quest merchant before the arrival of the player, and the behavior had to be deliberately cut ([GamesBeat](https://gamesbeat.com/dimming-the-radiant-ai-in-oblivion/); primary interview not verified).
- **OpenMW — packet small-field.** `Wander` (distance, duration, chances of downtime), `Travel`, `Escort`, `Follow`; character has a packet line with one active ([documentation](https://openmw.readthedocs.io/en/openmw-0.49.0/reference/lua-scripting/aipackages.html)). Trap: wandering NPC they left their place and disappeared, breaking quests ([issue 3130](https://gitlab.com/OpenMW/openmw/-/issues/3130)).
- **RimWorld — the schedule shifts the thresholds, not the commands.** The hour has a view: work, sleep, rest, anything. The view changes only the threshold from which the need interrupts the business: at work only food below 30% is interrupted, during sleep hours rest is sought already from the beginning of the day 75% ([wick](https://rimworldwiki.com/wiki/Schedule)). Behavior itself is a priority tree in XML ([tree](https://raw.githubusercontent.com/RimWorld-zh/RimWorld-Defs-Templates/master/CoreDefsProcessed/ThinkTreeDefs/Humanlike.xml)).
- **The Sims – Objects Declare What Needs They Can Satisfy.** The character evaluates the proposals of objects according to his needs and chooses among the best. It's known from the descriptions; project documents have not been opened.
- **Kingdom Come: Deliverance — smart objects and areas.** The object or area adds behavior to the NPC tree, with behavioral layers having fixed priorities. A paper with a co-author from Warhorse calls a return to interrupted behavior unresolved: it must re-check the condition NPC. Ibid.: deep nested trees are difficult to debug, occupied objects gather queue ([Černý et al.](https://ar5iv.labs.arxiv.org/html/1508.00377); play in the article unnamed). The second part was about 2400 NPC, and it took levels of AI detail ([report GDC](https://gdcvault.com/play/1035718/Supporting-Thousands-of-NPCs-in)).
- **S.T.A.L.K.E.R. — two-mode simulation.** Next to the player NPC lives completely. In the distance he has no animation, he moves along the common graph, the fight is considered a formula; boundary - about 150 m ([interview](https://www.gamedeveloper.com/game-platforms/interview-inside-the-ai-of-i-s-t-a-l-k-e-r-i-)).
- **Generative Agents — model.** The day is divided into 5–8 chunks, then into hours, then into 5–15 minutes. At each step, the model decides whether to continue or react; reaction to re-engineer the plan from now on. Noted failures: agents went into closed shops and two in a single bathroom. 25 agents cost thousands of dollars in two days ([Park etc.](https://ar5iv.labs.arxiv.org/html/2304.03442)).

What do we take from this:

1. **Need does not command, but shifts the threshold** inside the order line, as in RimWorld. The author’s day does not break down.
2. **Regulatory schedule** — window, occupation, place, view and sign "bring to the end". Conditions added later.
3. **After the interruption, the class begins again**,  NPC and object testing, not the middle.
4. **Physical limits lie in the catalog data:** capacity of the facility, working time. The model cannot choose occupied or closed.
5. **Long-range NPC is considered simplified according to the same data.** We already have the core of the test bench of society doing this.

## What's in the scripts

Main program: 74 648 characters, 2 248 339 bytecode.

| Family | Functions | Share of bytecode | Purpose |
|---|---:|---:|---|
| Dialogues (`DIA_`, `PC_`) | 10 823 | 38,4% | conditions and effects of the themes; already up in the story line |
| Designers of copies | 6 118 | 30,4% | dialogue topics, NPC, objects, spells, voices |
| General behaviour (`B_`) | 579 | 10,8% | story-and-reaction assistants |
| Regularities (`RTN_`) | 1 156 | 8,3% | tables "time, occupation, period" |
| Use of objects | 484 | 3,5% | potions, books and letters |
| The state of AI (`ZS_`) | 313 | 2,1% | 108 condition cycling |
| Start of world (`STARTUP_`, `INIT_`) | 76 | 1,9% | who and what is in the world |
| The rest | 749 | 4,6% | spells, `C_` checks, events, prototypes |

### Definitions

- **NPC — 1002 designer**, men and beasts. None of them are branching. Median - 8 assignments. Directly they cause 11 engine functions: appearance and physique (`Mdl_SetVisual`, `Mdl_SetVisualBody`, `Mdl_SetModelFatness`, `Mdl_SetModelScale`, `Mdl_ApplyOverlayMds`), things (`EquipItem`, `CreateInvItems`), Talents and Battle Mode.
- **General assistant designers.** Almost everyone has five functions: `Npc_Default` (710), `B_SetNpcVisual` (696), `B_SetFightSkills` (692), `B_GiveNpcTalents` (690), `B_SetAttributesToChapter` (666). They only branch on their arguments, so the result is unequivocal.
- **Random inventory.** `B_CreateAmbientInv` (615 NPC) picks things up `Hlp_Random`. The picture should not bake one outcome: the record remains a reference to the table, the throw makes the game.
- **Subjects - 897 constructors.** Without branching and without engine calls, median – 13 assignments. It's pure data.
- **Use of objects - 484 function**, 284 branchless. Most books and letters here: about 2100 calls `Doc_*` set pages and font. That's the data too.

### Scheduling and placement

- **Routines - 1156 functions, 6213 lines.** No branching, no challenge, except for the class. Median – 2 lines per order, the longest — 144.
- **Class 55** (`TA_*`). Each is a wrapper of one function of the `TA_Min` engine with a state name.
- **Modalities.**  NPC has several different names. What works, decides the plot: `Npc_ExchangeRoutine` finds the function `Rtn_<имя>_<номер>`.
- **Start of the World – 76 Functions**, 69 branchless: 2417 calls `Wld_InsertNpc`, 241 `Wld_InsertItem`, 113 `Wld_AssignRoomToGuild`. It's a list "of who to put and where".

### Behavior

- **Conditions 108**, the biggest ones are human-animal fights (`ZS_Attack`, `ZS_MM_Attack`), conversation, loss of consciousness, death.
- **Directly from the states, the 532 functions, 163 KB, 7,3% bytecode are achievable.** This is the top estimate of the core of AI: perception responses are not included in all, because they are transmitted as references to functions, not calls.
- **AI engine knows through 170 functions** from 317 declared for scripts: 70 `Npc_`, 46 `AI_`, 18 `Wld_`.

## What we already have

- **Dialogues.** The `storygraph` converter raises conditions, variants and effects into its graph, the bridge executes them without the need to VM. Not raised by 2 conditions from 4137 ([plot-line](../../../docs/story-graph.md)).
- **Engine routine** — table. `Npc::Routine` stores the beginning, end, state function and point (`world/objects/npc.h`). Lines add a single `ta_min` function, the current engine selects by time of day. The table is written in preservation.
- **Timetables for data** two-seat:
  - the director's characters get it with a JSON "list of state, beginning, end, point." (`ai_bridge/storycast.cpp`);
  - the company’s test bench unloads the routines of all 1053 NPC and loses a day without the engine. The condition coincides with the mother day in 99,76% marks ([community-test bench](../../../docs/society-sim.md)).
- **Catalogue of occupations** — [`data/society/config.json`](../../../data/society/config.json): 57 states with the view ("anchor" or free), 32 type of objects (bed, chair, anvil) and 7 needs with what occupation quenches which.
- **Character and care.** 198 character-card `gamedata/characters.json`. The server takes the preservation branch from the chronicle. The planner chooses the occupation from routine or habit.
- **Transfer of management.** `NpcController::attach` remove NPC from the routine, `release` returns. Free NPC can be given a N minute lesson or changed schedule.

What's not:
-  NPC and the subject matter outside VM;
- one source of routine: the three forms above are not related;
- states and reactions as data or code;
- long-range NPC schedules: Script state cycles run at any distance.

## Format

Format: JSON in the database, as in programs and lines. Other formats are tied to their engines, and half of our fields are already coded.

### Definition and status

| | Definition | State |
|---|---|---|
| Location | base, section NPC | play-memory |
| Who writes | import, our instruments, the director | play, scripts, AI |
| Changes in play | no | yes |
| Type in code | new-record `common/records/` | `NpcRecord` step 7.2 |

Creating NPC – Copying a definition into a state. Now it's the designer in VM.

### Sections

1. **NPC.** Name, guild, voice, level, attributes, defenses, talents, battle tactics, feelings. View: body, head, skin, armor, physique, animation sets. Things: Weared, list, link to the table of random things. Name of starting order.
2. **Subject matter.**  `C_ITEM` fields and action when used: effect or pages of text.
3. **Schedule of arrangements.** Named tables y NPC. Line: beginning, end, occupation, point, type of line, sign "bring to the end".
4. **Placement.** For each world: who and what is at the start and where. Rooms and their guilds.
5. **Class.** One directory instead of the table of the test bench and `TA_*` functions: state, object view, view ("anchor" or free), which quenches.

Example of recording, conditional values:

```json
{
  "id": "VLK_0000_EXAMPLE",
  "name": "Горожанин",
  "guild": "VLK", "voice": 9, "level": 4,
  "attributes": {"strength": 30, "dexterity": 20, "hitpoints": 120},
  "look": {"body": "hum_body_naked0", "head": "Hum_Head_Bald", "face": 67, "armor": "ITAR_VLK_L"},
  "inventory": {"equip": ["ITMW_1H_VLK_DAGGER"], "items": {"ITMI_GOLD": 20}, "ambient": "citizen"},
  "start_routine": "START",
  "routines": {
    "START": [
      {"from": "08:00", "to": "20:00", "activity": "stand_armscrossed", "at": "NW_CITY_EXAMPLE_01", "kind": "free"},
      {"from": "20:00", "to": "08:00", "activity": "sleep", "at": "NW_CITY_EXAMPLE_BED", "kind": "anchor"}
    ]
  }
}
```

### Where does your AI sit

- **The schedule is the anchor of the day.** Work, fasting and sleep are interrupted only by critical need: this is already the way society test benchs.
- **Free time** take care, needs and mind on the model. They choose an activity from a catalog or an action through `NpcController`.
- **Need shifts the threshold, not cancels the line.** The type of line specifies from what level need can interrupt it.
- **The catalogue maintains the physical limits:** the capacity of the object is already in the test bench setting (`capacity`). The choice of model is checked by catalog.
- **Return after interruption** — the lesson is started again with the inspection of the place and object.
- **There are no rules for the first version of the order.** The weather, day of the week and the plot are a separate step: first the format must repeat the original.

Reactions to perception, combat and conversation are not included in the format of the first version. These are programs, not tables.

## Mode of transfer

1. **Photo.** Import loads the program into VM and performs a constructor, a routine function, or a world start function. The engine functions at this moment do not change the world, but write down their arguments.
2. **Bridging.** The second team builds a copy from the record and compares it to a copy from the constructor, a field in the field. The rules are compared to what you receive `ta_min`.
3. **Accidental and game-dependent.** If the function calls `Hlp_Random` or reads a plot variable, the result is not baked. The record stores a link to the table or is marked "remains in VM". Number of such records is part of the image report.
4. **Game reads the tape.** NPC is created from definition. As long as VM executes the state, the instance is filled from the same record.
5. **Classes are rewritten one by one.** Instead of 55 almost identical routine states, one performer of the class, which is given by the object, animations and duration by the catalog. Each class is checked with the original and switched separately.

Imports are already in the category that is allowed VM. The VM game no longer calls for this data.

## Workflow

| Step | What | Depends on | Change the game |
|---|---|---|---|
| D1 - done 2026-11-14 | Picture and reconciliation: NPC, objects, routines, placement. Output to a separate folder | nothing | no |
| D2 - done 2026-11-17 | Section of the database and reading items from records |  7.2 step, consent to change the baseprint | source |
| D3 | NPC, scheduling; one source for the test bench of the society and the director | D2 | source |
| D4 | The performer of classes instead of states of routine, one by one | D3step 7.3 | parity |
| D5 | Reactions, combat, conversation and your AI | D4 | [D5.1 - quiet noise](d4-event-executor.md#d51-peoples-reaction-to-quiet-noise), [D5.2 observation](d4-event-executor.md#d52-status-of-hero-surveillance), [D5.3 - entrance](d4-event-executor.md#d53-entrance-of-the-hero-into-the-room) |

D1 you can start right away: he doesn't touch the game or the format of the base, and his report will show how many records are not being removed. Step 7.2 it's worth looking at D1: `NpcRecord` must be filled out from the definition.

### Summary D1

Done 2026-11-14, PR [#1372](https://github.com/kaifaty/GothicAI/pull/1372).  `content-convert npc-snapshot <база> <папка>` and `verify-npc-snapshot <база> <папка>` commands read the basic pre-built-base program and write five JSON files off-base. The game does not use the library picture.

| Type | Totally | Cut | Not taken |
|---|---:|---:|---:|
| NPC | 1002 | 1002 | 0 |
| Objects | 897 | 896 | 1 |
| Regularities (6213 lines) | 1156 | 1156 | 0 |
| Placement functions | 76 | 40 | 36 |

- **Convergence - 0 of discrepancies.** It reads files from the disk, builds instances from records and compares with the designer in fresh VM for each record. Two pictures in a row match by byte. The image is 43–52 s, the reconciliation is 36 s
- **Random function one** — `B_CreateAmbientInv`: 644 delayed call, 615 direct and 29 via assistants and prototypes.
- ** 37 recordings not taken:**
  - 33 depending on the state of the game: 32 layout functions branched on the chapter `KAPITEL`, one object (`ItMi_InnosEye_Broken_Mis`) reads the variable plot;
  - 4 the engine is called `Game_InitGerman` and `Hlp_GetNpc`.
- **Settlement numbers.** It was recorded 4287 challenge `Wld_InsertNpc`, 433 `Wld_InsertItem` and 88 `Wld_AssignRoomToGuild`. The census counted the instructions and gave 2417, 241 and 113. The difference is that the shot deploys assistants for each entry point and repeats the nested calls, and after branching on the head stops.
- **Verification.**  `gothic-npc-snapshot-contract` Contract: Invented CI Program and Entire Enclosure Where There Is a Base. Substitution of the attribute, order of calls and order line drops reconciliation. The list of fields is taken from the ads `INpc` and `IItem` during assembly, so the new field without writing also drops it.
- **VM received non-compulsory observers** readings and instructions. The game doesn't put them on.

What it changes for the next steps:

1. **NPC, the whole of the orders and objects are removed.** D2 j3 you can plan for them without exceptions, except for one subject.
2. **The placement needs a condition for the chapter.** 32  76 functions put people according to their `KAPITEL`. In the format it is either the field "from which chapter" of the line, or the arrangement remains the effect of the plot graph. It's solved in D3.
3. **The recording is not format yet.** NPC written in `C_NPC` fields and engine call list in order. For the base, the challenges must be folded into the fields of appearance, things and talents and remove the repetitions of the placement.
4. **Texts are stored bytes of source encoding**, reversibly, without language choice. The format of the database should decode them by the language of the program.

### Plan D2

Begin 2026-11-15 (User: "Yes, start D2"This is also the consent to change the base print). The facts below are collected by code exploration before brief.

**What do we know:**
- **Programme one in all languages.**  8 Programs and 72 Selection (Eight × Nine Language Modes); all `GOTHIC.DAT` elections lead to one program. The format allows different programs in languages, but we do not have such installations.
- **Item designers clean.** 897  8 Prototypes: External functions are not called, all 12 766 assignments go to `C_ITEM` fields, global variables are not written. One subject reads a plot variable — `ItMi_InnosEye_Broken_Mis`.
- **VM can select a copy without a designer:** `allocate_instance` binds it to the symbol, `init_instance` additionally puts `SELF` and executes bytecode. Downloading the save is already the first way.
- **Preservation is self-sufficient:** it has all the fields of the subject, the definition when loading is not necessary.
- **Strings - bytes of source coding.** The game font takes the byte as the glyph number; the image stores bytes reversibly as symbols U+0000…U+00FF.
- **Volume:** about five thousand creations of the subject for a new start `NEWWORLD`.
- **Photo D library1 bed-layer** (`scripts/convert/npcsnapshot.*`); importing the base can not call it from there.

**Decisions:**
1. **Section of the database `definitions/`**, program: `definitions/<sha программы>/items.json`. So the language is solved by the same choice of the program that the game already does. NPC, the schedule and the schedule will be in the same section on D3.
2. **Recording of the subject - `C_ITEM` field as in picture D1.** Items have no engine calls, so there is nothing to fold. Fields and the owner are stored by the names of symbols; the number is substituted by a layer of Gothic when loading. Strings remain reversible bytes, the encoding is named in the file header; translation into text in language - a separate step along with the question of languages.
3. **Imports remove and verify.** A new step after the programs: perform constructors in VM, record, read from the disk and compare with the designer in fresh VM. Image library moves into import layer. The database print includes it, VM (`common/daedalus/`) and records (`common/world/records/`): import now executes bytecode, and editing any of them can change the partition.
4. **The game creates an object from the recording:** selects a VM instance without a constructor and copies the definition into it. Scripts still read the boxes of the instance, the record lies inside it (step 7.2). Reading section doesn't know VM; symbol-numbers `GameScript`.
5. **The backup path - the designer in VM:** for an object that has not been removed, and for all objects in `JIVAT_ITEM_RECORDS=0`. By default, enabled.
6. **What the designer leaves behind** in addition to fields (e.g. `SELF` or global `ITEM`), the path from the record must repeat: scripts can rely on this.

**Acceptance over and above total:** for each 897 item, the instance from the record is equal to the instance from the constructor in the field, in the game itself, not just in the picture; arrow track and battle log coincide with `main` byte arms (and arrows - objects); number of VM -executed object builders before and after the new `NEWWORLD` start.

### Summary D2

Done 2026-11-17, PR #1438 (objection Codex four-way). The game creates objects from the database records; the designer in VM remained a spare way.

**Design:**
- **Section of the database** `definitions/<sha программы>/items.json`: 897  896 of the recorded and 1 marked (`ITMI_INNOSEYE_BROKEN_MIS`, reads the plot variable), 2 586 323 byte.  Mac and Linux sections and two consecutive imports coincided byte; previous 37 348 database files unchanged.
- **Imports remove and verify** (`common/import/itemdefinitions.cpp`, image library – `common/import/npcsnapshot.*`): the recorded file is read from the disk and compared with the designer in fresh VM.
- **Reading section without VM** — `common/itemdefinitions.*`, frame-layer. The character numbers are substituted by `game/itemdefinitionruntime.*` once when downloaded; creation - `allocate_instance` and copy `ItemRecord`. Same path for currency and AI bridge name queries no (download samples).
- **Fixed object** — not only the one who reads the global variable, but also the one who writes it: for this purpose VM has an observer of records. There are no such things in G2 scripts.
- **Base prints** now includes the image library, `common/daedalus/*`, `common/world/records/*` and generated field lists. New `ItemRecord` field without writing stops settings CMake.
- **Disable switch** `JIVAT_ITEM_RECORDS=0` returns the designer for all items. Decision "'whether and for what program'" checks contract.

**Figures:**
- designers of items executed by VM for a new start `NEWWORLD`: 5390 → 0; their time 13 ms → 0; category of items `LoadProbe` 8,8 → 6,0 ms;
- import step: 22–54 s; all imports of Ryzen 90 → 129–140 s;
- equality contract on this basis: 57 805 checks, all 896 items equal to the constructor field in the field, including function numbers.

**Behavior as before:** `npc-day-parity` (304 318 status lines, 13 293 events,)arrow track (1272 lines) and melee log (7716 lines) matched `main` byte; the arrow track coincided with the `JIVAT_ITEM_RECORDS=0`.  `main` Saving is loaded; and the record of the record, except for the time and UUID. E2e `m5b` 14/14, `load_rewind`, `see`, island - passed.

**Duty #1494:** the observer of records is only verified on `MOVI` in the entire global; download sample in `placed_items_contract` silently skipped without `JIVAT_LOADPROBE=1`; parameter `verifyOnly`. Convenient to close at the beginning of D3D3 rely on the same observer.

**Lessons for D3:** check the list of fields to set independent from the first (move regular expression missed the field with the initializer); the switch is checked with the same code as the game calls; e2e on an overloaded test bench (about 1 frame per second) - not a branch failure, first control of the system `main`.

### Plan D3

 2026-11-17 (is started User: "Yes, start D3"). Facts gathered by code exploration before briefs.

**What do we know:**
- **Creation NPC** (`Wld_InsertNpc → World::addNpc → GameScript::createNpc`): the engine pre-sets `id`, point and binding, then `init_instance`, then the starting schedule of `daily_routine` with its `SELF`, then auto-equipment, guild and perception. 266 the designers are not assigned `id`, so a copy of the entire record would erase what the engine put in. The Director’s Bridge (`storycast`) is the same designer on a template.
- ** NPC Constructor – Fields and Engine Chain:** 11 direct, 14 with assistants view, (body, armor, animation sets, things, talents, combat mode, relationships, `TA_Min`). Order is important: equipment applies characteristics and performs `on_equip` of the subject, `CreateInvItems` changes the global `ITEM`. The final list of things does not replace the chain.
- **One chance:** `B_CreateAmbientInv` makes one `Hlp_Random(7)` and selects a table by guild. The generator is common to the fight, so the number and place of throws should remain the same.
- **Schedule of arrangements:** `daily_routine`  `Npc_ExchangeRoutine` ( `Rtn_<имя>_<номер>`) clears the table and performs the function;  `TA_*` wrappers are reduced to `TA_Min`, which resolves the point and sorts the table at the beginning. The society’s test bench reads a living table, the director sets his own – their new source does not break.
- **Conservation** stores all `NpcRecord`, engine status and live schedule table; no need to determine when loading. But the VM characters are also written in preservation, including the function parameters: the skipped wrappers will leave other values there.
- **Placement:** when entering the world of `STARTUP_GLOBAL → STARTUP_<мир> → INIT_GLOBAL → INIT_<мир>` for the first time, when re-entering the world, only `INIT`.  36 non-removable functions 28 branched by chapter (cumulatively, `KAPITEL >= k`, and again when changing the chapter), 4 - according to the status of tasks, 4 asked engine. One field "from the head" is not enough.

**Decisions:**
1. **Three tasks, each with `npc-day-parity` parity byte:** D3a - records; D3b- NPC note-book; D3c the arrangement, after the user's decision (below).
2. **Schedule (D3)** —  `definitions/<sha>/routines.json`: `Rtn_*` function → strings in order of calls `TA_Min`. The game builds a table from a record through the same `addRoutine` (same sorting and spare point name) for both start and for start `Npc_ExchangeRoutine`; A function that is not in a section goes through VM. Disable switch `JIVAT_ROUTINE_RECORDS=0`. At the beginning of D3and the debt is closed #1494.
3. **NPC (D3b)** —  `definitions/<sha>/npcs.json` section: assigned fields (only those that the designer writes) and a chain of engine calls in order, with name arguments. The game selects an instance without a constructor, superimposes fields on top of what the engine puts, and plays the chain through the same engine functions. `B_CreateAmbientInv`  VM is executed in its place of the chain – so the roll remains the same. The director's templates go the same way. The Equality Contract compares the final NPC of both paths in the game itself: recording, appearance, things, put-on, talent, relationships, routine, global `ITEM` and generator state.
4. **Conservation:** saving the branch should differ from saving with the switch only by the values of the parameters and local symbols of the missed functions - each difference is named.  `main` Saving is loaded.
5. **Arrangement (D3in).** Accepted by 2026-11-17 user: `STARTUP_*` (first arrangement, almost all removable) goes into the record, and `INIT_*` with chapters and tasks remains in VM until the plot conditions become the data of the graph.

### Summary D3

Done 2026-11-17, PR #1499 (objection Codex double-play). The game builds daily routines from database records;  `Rtn_*` function in VM remains a backup.

- **Section** `definitions/<sha программы>/routines.json`: 1156  6213 lines, all removed, 2 348 610 byte. Reading without VM — `common/routinedefinitions.*`; substituting the characters and filling the table – `game/routinedefinitionruntime.*`, through the same `addRoutine` that calls `TA_Min`.
- **Both ways** — starting `daily_routine` and `Npc_ExchangeRoutine`. Disable switch `JIVAT_ROUTINE_RECORDS=0`.
- **Figures:** the functions of the schedule executed by VM for a new start `NEWWORLD`, 327 → 0;  +33–74 import step with (Ryzen 163 → 211 s).
- **Behavior as before:** `npc-day-parity` on `main`, with the recordings and with the switch coincided byte; `load_rewind` 4/4, `m5b` 14/14. Save with and without records differ in time, UUID and 126 parameters 39 wrappers `TA_*`.
- **Duty #1494** closed in the same PR.

### Summary D3b

Done 2026-11-18, PR #1508 (objection Codex in nine moves, two of them are cut off by the net). NPC the game creates a database; the designer in VM remained a spare way.

**Design:**
- **Section** `definitions/<sha программы>/npcs.json`: 1002  1001 is removed, `ITEMHOSHI` remains on VM. The 1 version field and call sequence is still being read. Recording – Ordered Steps: Assigned Field Elements and Calls. Before each call, the accumulated fields are dropped into the chain, so the order relative to the equipment is maintained, and the unassigned `id` and point are not erased.
- **Game** (`game/npcdefinitionruntime.*`) selects an instance without a constructor, sets `SELF` and the context of VM as `init_instance`, and the steps are: field — write to instance engine call – via the same registered external function, delayed call – execution of assistant in VM in its place. The path is common to `Wld_InsertNpc`, the hero and the director’s templates (the template takes the recording of the original NPC, the symbol remains its own).
- **`Npc::transformInto`** always goes through the VM constructor: it reuses the instance with the previous fields.
- **Disable switch** `JIVAT_NPC_RECORDS=0`.

**What is left on VM and why:**
- **`ITEMHOSHI` whole.** Designer transmits `CreateInvItems` prototype `ITWR_ADDON_LPBOOK`. VM misses the error and continues to issue. A debugging character can be created manually by a team `insert`. [Team team insert](../../../Jivat/common/marvin.cpp)
- **Deferred assistants.** The first import had 2045 calls to the program. 644 — casual `B_CreateAmbientInv`. More 1401 Assistants who read the field NPC after calling an engine that can change it. Reason: The picture is with the engine plugs and does not see that `on_equip` sword-increase 10 a skill from which he then counts `B_SetFightSkills` (found a live contract on Jora 40 against 30).
- **Rule `engine_state_read`** for fields that the engine puts before the constructor (`id`, `wp`): reading before self-assignment leaves NPC on the map VM. There are no such things in G2 scripts.

Retesting seven `PC_*` debuggings on the original program confirmed the `game_state_write` in the body of each designer. All 337 assignments record `TRUE` in four global `PLAYER_TALENT_*` arrays in one continuous block in each constructor.  2 version uses a separate integer assignment step. It is allowed for these seven constructors and only for the four known arrays of the verified program.

| Designer | First assignment | Recordings in the arrays | The remaining import steps |
|---|---|---:|---:|
| `PC_BANDIT` | `SMITH[9]` | 4 | 80 |
| `PC_E3MAGE` | `ALCHEMY[0]` | 53 | 94 |
| `PC_E3PALADIN` | `SMITH[0]` | 22 | 68 |
| `PC_ITEMFELLER` | `ALCHEMY[0]` | 62 | 635 |
| `PC_MAGETEST` | `ALCHEMY[0]` | 72 | 55 |
| `PC_LEVELINSPEKTOR` | `ALCHEMY[0]` | 62 | 45 |
| `PC_ROCKEFELLER` | `ALCHEMY[0]` | 62 | 455 |

Imports take talent records at the `MOVI` run-off site and keep order of fields and calls. The engine executes these steps through the previous variables `PLAYER_TALENT_*`. The same variables read the other scripts and saves. [Reproduction of the recording](../../../Jivat/common/game/npcdefinitionruntime.cpp) · [Withdrawal of steps](../../../Jivat/common/import/npcdefinitions.cpp)

 `ITEMHOSHI` recheck on the source program recorded 727 calls `CREATEINVITEMS` and 89 calls `CREATEINVITEM`. One call transmits the prototype `ITWR_ADDON_LPBOOK`. The instance selection ejects `DaedalusVmException`, and `Inventory::addItem` only intercepts `std::runtime_error`. Error interrupts call before assignment `ITEM`. In the check with registered issuance functions, the `BE` instruction was continued by the designer with the previous `ITEM`, leaving the program counter at the failed call address after returning. Return takes an unclosed frame of `CREATEINVITEMS` and leaves the frame of the designer in the stack VM. When you try to play the same call from the NPC record, the error interrupts the further issuance. `ITEMHOSHI` remains on the original constructor. [Import of definitions](../../../Jivat/common/import/npcdefinitions.cpp) · [Reproduction of the recording](../../../Jivat/common/game/npcdefinitionruntime.cpp)

**Figures:**  NPC builders in VM for a new start `NEWWORLD` 1055 → 0; scripting calls when creating NPC 2767 → 2335;  `npc_init` 898 → 766 ms. Import step around 43 s on Ryzen and 118 s on Mac.

**Behavior as before:** the live contract compared 994 NPC, the director’s template and 681 starting schedule – 0 discrepancies (save state NPC, type, things in order, talents, relationships, global `ITEM`, generator, timelines VM). `npc-day-parity` with the recordings and the switch, the shooting and close-up matched the `main` byte.  `main` Saving is loaded; save with and without records differ in three parameters (`B_GIVENPCTALENTS.SLF`, `B_SETATTRIBUTESTOCHAPTER.SLF/KAP`), time and UUID. E2e `m5b` 14/14, `load_rewind` 4/4, `cast_person` 6/6.

**Lessons for D3oc4:**
- Import reconciliation comes with engine plugs and does not prove equality in the game. The only reason the hole found was a live contract on a real base, and that's because it compared everyone NPC; it should collect all the discrepancies, not fall on the first.
- Most of the script when creating NPC is still executed (2335 calls): to remove the postponed assistants, you need a picture with a real engine or transfer the assistants themselves to the data. It's a D question4The behavior is accurate now.
- The "just in case" rule is expensive: reading any pristine field as a refusal led to a VM hero and nine more NPC. The refusal is only needed where the engine actually writes the field before the script.
- C++- CI PR contracts are not available; they're being chased by a saved task check.  Mac check imports the branch base into the shared cache and may face another session.

### Summary D3in

Done 2026-11-18, PR #1528 (objection Codex three-way). The first world order game loses from the recording base; `INIT_*` stays in VM until the plot conditions are transferred to the plot graph.

**Design:**
- **Section** `definitions/<sha программы>/placement.json`: 5  `STARTUP_GLOBAL` and `STARTUP_<мир>` from the catalog of worlds of the base; 4 removed, 1 remains on VM; 2529 steps, 1 243 424 byte. The parts of the worlds (`STARTUP_CITY` and the like) are deployed within their roots, they have no separate records.
- **Three-species steps**, in order of execution: call the engine (2522: `Wld_InsertNpc` ×2283, `Wld_InsertItem` ×234, `Wld_SetTime` ×2, `PlayVideo` ×2, `Game_InitGerman` ×1), a constant value to global (4: `KAPITEL=1`, `HERO_HACKCHANCE=10`, `ENTERED_ADDONWORLD=1`, `CURRENTLEVEL=4`) and delayed VM (3 × `B_KillNpc`: its `Hlp_GetNpc` asks the living world).
- **Game** (`game/placementdefinitionruntime.*`,  `GameSession::initScripts`) calls are made step by step through the same registered engine functions. Creation NPCObjects and orders within these challenges - the path D2D3? j3b.
- **Disable switch** `JIVAT_PLACEMENT_RECORDS=0`.

**What is left on VM and why:**
- **`STARTUP_DRAGONISLAND` missing.** The static positioning image does not take into account the flags of the ship's crew. When you first enter Dragon Island, the engine of the proven program selects the captain and the team on the live story flags. For example `DIA_JORGEN_BEMYCAPTAIN3_INFO` record `JORGENISCAPTAIN`and the exact meaning 1 grant `VLK_4250_JORGEN_DI` on `SHIP_DECK_01`. Then there are two flasks on the ship, three internal groups of 109 NPC and 5 items, a video, a log entry and a move to Chapter Six. The data of the internal groups are read from the original package and pass through the same performer of the placement steps. Changing the schedule of a single member of a couple through `B_STARTOTHERROUTINE` and transitioning the chapter through `B_KAPITELWECHSEL` go through the engine. `INIT_DRAGONISLAND` each input passes through the engine in the original order, including both global NPC bindings and the removal of one ship key if available. In `JIVAT_PLACEMENT_RECORDS=0`, the original `STARTUP_DRAGONISLAND` and `INIT_DRAGONISLAND` are executed again in the VM. The format of the base remains the same. [Irdorat's placement](../../../Jivat/common/game/gamescript_placement.cpp) · [First Entrance to the World](../../../Jivat/common/game/gamesession.cpp)
- **Three `B_KillNpc`**  `NEWWORLD` - Deferred calls.
- **Reading the Changable Global** remains a failure, even if the same chain previously recorded a constant value in it: the state values are not calculated in advance.

Local reconciliation with the original program and recording substitutions of external functions gave the order and arguments of 122, 127, 128 and 138 calls for the four teams.  `gothic-placed-items-contract` also checks the complete map of the island, the state of the world and zero inputs to the four removed features. Its result has not yet been measured. [Contract](../../../Jivat/tests/placed_items_contract.cpp)

**Figures:**  VM positioning functions for a new start `NEWWORLD` 13 → 3 (three remaining `B_KillNpc`). The step time has not changed (about 1,6 s): it is the creation of NPC, not the script. Import step - 0,3–0,5 s

**Behavior as before:** the live contract on this base compared the 4 function tracks (35 198 engine calls) and the state of the world after the the first `NEWWORLD` setting from the record against VM (1053 NPC, 2461 subject, 30 530 state records) – 0 discrepancies. `npc-day-parity` with the recordings and the switch, the shooting and close-up matched the `main` byte.  `main` saves, branches and branches with a switch do not differ by any symbol VM. E2e `m5b` 14/14, `load_rewind` 4/4, `cast_person` 6/6; island.

**Lessons:**
- The second move passed the green pass, in which the main world was compared to itself: the root `NEWWORLD` was rejected entirely due to two permanent assignments, and from the record there was one call. Green checks don’t show that the goal is achieved: the "ready when" is the number taken for the main path, not just equality.
- Refusal of "function writes global" is too crude for placement: constant appropriation is the same data as a call. Reading the state is the real border.
- Duty #1529: global non-zero index and type float contracts are not checked there are no (such contracts in the body).

### Plan D4

 2026-11-18 (Codex, read only; the census according to the ready-made base program and `routines.json`). Slicing accepted by the user 2026-11-18.

**How the class is being performed now.** The order line gives a status symbol and a point. The engine calls `ZS_X` once, then `ZS_X_Loop` with a perceptual period while the action line is empty, and `ZS_X_End` with a line change. The script only selects commands (`AI_GotoWP`, `AI_UseMob`, `AI_PlayAni`) and puts them in a queue; engine-driven. The boundary already passes through `GameScript::invokeState` (`World::rules()`, step 7.3): there you can choose "your own performer or VM" for each phase, without touching the cycle NPC.

**Census of people's occupations:** 55  6213 strings, 1156 orders.

| Form | Conditions/strings | Examples |
|---|---:|---|
| Named object of the world (MOB) | 19 / 1332 | anvil, shop, stove, saw, throne |
| Free dot named (FP) | 21 / 4068 | guard, arms crossed, conversation, fire |
| No object, no point | 15 / 813 | sleep, following the hero, guide, training with the sword |

- **20  55 is included in the overall scheme** "go → take an object or point → animation timer → release" with standard perception: 14 classes on objects and 6 on points.
- **The rest of 35 needs its own:** things in the hands (food, drink, joint, broomstick), another NPC (talk, meeting), transition to another state (`GOTOBED → SLEEP`), special perceptions (`STAND_DEMENTOR`, following), plot.
- **Everybody has one:** `B_ResetAll` and the `Perception_Set_Normal` (15 processor) perception set, or `Minimal` (6). The handlers remain in VM, which is the reaction5.

**Beasts**  `routines.json` is not hit: they have a `ZS_MM_AllScheduler` Manager and windows by clock in the boxes of the instance (751 window in the 701 starting NPC Khorinis; `ROAM` 400, `REST` 154, `WUSEL` 103).

**What's keeping parity out:**
- **Accident.** 23  `Hlp_Random` positions in 17 states, generator common to combat. The contractor must call the generator at the same points with the same limit, otherwise the magazine of the day will disperse. Only the lines of the conversation give at least 62 thousand throws per day.
- **Stand doesn't see everything.** `npc-day-parity` verify five-minute marks (state, place, queue, bodystate, object schema, things) and state changes. Accurate animation, a specific object, perceptions and restarting the same state between marks he can skip - for the lesson you need another track of the queue teams.
- **Conservation** store Init/Loop/End character numbers and queue; the loading in the middle of the class goes straight to Loop. The symbols remain the same.
- **Scripts ask for condition:** 313 place `Npc_IsInState`, 154 `C_BodyStateContains`. NPC under its performer remains "in a state" with the same symbol and the same bodystate.
- **There is no VM daily counter for families** — he needs to be accepted.

**Proposed cutting:**

| Task | What | Acceptance |
|---|---|---|
| D4.0 | Counter VM calls and generator throws per day by family; check-day; loading mid-day | number " |
| D4.1 | Trial lesson - a blacksmith by the anvil (`ZS_SMITH_ANVIL`, 362 lines): a catalog of classes in the database, performer, switch, VM by spare way | the magazine of the day by bybyte, the track of the teams of the queue is equal, a couple of clips of Harad |
| D4.2 | The rest of the 19 simple classes one at a time; first without accident, then the shop and the guard | same, plus the order of throws |
| D4.3 | Classes with things, couples and transitions (food, joint, conversation, sleep) | individually, individually |
| D4.4 | The dispatcher and six animal classes | [Moved and verified per day](d4-event-executor.md#d44-the-dispatcher-and-the-orders-of-the-animals) |

**Deferred Creation Assistants NPC** (2045 call) – a separate task after a trial session, with byte parity. Five Assistants (1401 call: `B_SetFightSkills` 706, `B_SetNpcVisual` 674) – Pure functions from NPC arguments and fields at the call point; you can take them when the picture knows the field after `on_equip`. `B_CreateAmbientInv` (644) — one `Hlp_Random(7)` roll and guild selection: expressed by the "table guild × outcome → list of things in order".

**User decision 2026-11-18** ("Yes, start"): the bar for simple classes - by-byte parity of the day; clips "original | yours" are needed for a trial blacksmith and where timings change consciously. Order: D4.0 D4.1Then the other assistants, then the other classes.

### Summary D4.0

Done 2026-11-18, PR #1543 (Codextwo moves). Merilot for D4The behavior of the game does not change; stand-key `npcday … probe trace=<NPC>`. Numbers and paths to raw data — [d4-baseline.md](d4-baseline.md).

- **Counter script per day by family.**  3,75 million VM calls are 55 percent, along with the assistants called in — 77 %. The most expensive is the instructions of the guard, conversation, fire, arms crossed.
- **Generator throws:** 361 a thousand per day, of which 245 thousand — from the occupations of people.
- **Class track** written from the engine side (input and result of phase, queue command, throw, bodystate, occupation of the object and point) and does not depend on who completed the phase.
- **Properties of the test bench found along the road:** two runs of pure `main` diverge in 1–3 lines from 304 thousand to 0,1 cm, events coincide; loading in the middle of the class differs from continuous ticking due to the rounding phase of the frames of the test bench (33/33/34 ms) and recalculation of the simulation level. Duty of observers — #1550.

### Summary D4.1

Done 2026-11-19, PR #1577 (Claude from the pool  Codex review, one move). The Anvil Forge (`ZS_SMITH_ANVIL`) is executed from the base recording, not a script.

**Design:**
- **Template "for on-site occupation"** (`common/asset/activitydefinitions.h`) — one on the form, without a special case under the name.
- **Section** `definitions/<sha программы>/activities.json`: 55 record. Import executes three phases in VM with engine plugs in all template branches (67–79 positions) and compares call flow with template bypass. The same pattern recognized 8 classes: four blacksmiths, book music, stampede of herbs, frying a scavenger, hookah. The rest of 47 is with cause (32 is called an unfamiliar function of the engine, 10 is written in the NPC, `ZS_SIT_THRONE` diverges).
- **Executive** `game/npcactivityhost.*` — without VM;  `Perception_Set_Normal` perceptions remain a challenge to VM in place. Choice "recording or VM"- in `GameScript::invokeState`,symbols Init/Loop/End at NPC former.
- **Listing:** `acceptedStates`  `game/activitydefinitionruntime.cpp`, now one class; acceptance of a new one does not require re-importation. `JIVAT_ACTIVITY_RECORDS=0` — VM  `=all` is all recognized (measurement only).

**Figures:** a blacksmith during the day of VM calls in the state of 13 819 → 342, instructions 240 599 → 15 219;  VM calls per day −13,5 thousand (0,4 %). The generator's throws are old.

**Behavior as before:** day-night `shared` both CSV casually `main`; the 11 of the blacksmiths (51 173 string) track with the record and with the switch is equal to byte; staff profile - within the known noise of the test bench. The loading in the middle of the class is transferred to both sides. Write and non-record saves are distinguished by `B_STOPLOOKAT.SLF`, `B_RESETALL.SLF` (assigned before reading), time and UUID. E2e `m5b` 14/14, `load_rewind` 4/4, `person` 6/6; island.

**Duty #1591:** contract does not drive the real perception and change of the order line (they are covered by the track of the day), reconciliation of imports softer than the game reader.

**Clips:**  `scripts/bench/smith-anvil-clip.bench` script captures the yard of the forge from 10:08 to 10:23 with a still camera: Harad comes from the horn, forges, leaves at the end of the line. With `JIVAT_ACTIVITY_RECORDS=0`, the same through script.  2026-11-19 (Ryzen, one run): frames match by eye, average PSNR of two 48 dB videos - the difference is only in smoothing noise. User has accepted 2026-11-19 ("Accepted, furthermore").

### Bottom line: creation assistants NPC

Done 2026-11-19, PR #1602 (Codexthree moves). The six deferred assistants that NPC designers called via VM are executed from the database data at the previous place in the chain.

**Design:**
- **Section** `definitions/<sha программы>/helpers.json` (99,5 The CB) stores the parameters of six templates extracted from the program. Previous sections remain unchanged.
- **Imports** compares field records, engine calls, throws and local symbols with fresh VM: 3927 reconciliation positions, failures 0.
- **Game** reads live NPC fields after equipment, calls the previous engine functions in the same order and drops the generator at the same points. Unremoved assistant remains in VM. `JIVAT_NPC_HELPER_RECORDS=0`  VM returns to everyone.
- **Common code JSON** section `common/definitionjson.h`. The old ones are the old ones: the debt #1575 closed.

| Assistant | Challenges in the programme |
|---|---:|
| `B_SetFightSkills` | 706 |
| `B_SetNpcVisual` | 674 |
| `B_CreateAmbientInv` | 644 |
| `B_AddFightSkill` | 17 |
| `B_SetVisuals_Skeleton_Lord` | 3 |
| `B_SetAttributesToChapter` | 1 |

**Figures:**  NEWWORLD starts with VM calls by assistant names 2335 → 1. Remainder - `B_AddFightSkill` from Jora's `on_equip` sword: Item handlers remain script. All Script Calls When Creating NPC: 5520 → 143.

**Behavior as before:**
- The live contract compared 994 NPC, director and 681 routine in three modes – 0 differences.
- Two fresh worlds, with script and data assistants, matched: 1053 NPC, 2461 subject, 45 276 state records, including `GI`/`SELF`/`OTHER`/`ITEM`.
- Days `shared` matched with D4.1 casually.
-  `main` Saving is loaded.
- E2e: `load_rewind` 4/4, `person` 6/6. The island passed.

**Duty #1618 script `m5b`.** It falls or passes depending on the assembly. At the initial assembly of the branch, he fell twice, with the helpers turned off. He was on the assemblies with debugging output with assistants, without them he fell. The reason is the wolf’s choice of target: when the wolf goes to the hero instead of Xardas, the fight drags on for a minute, and the script does not find room for a third wolf. Fluid with this risk by the user's decision 2026-11-19 ("Yes, Pluy").

### Summary D4.2a: six sessions at facilities

Done 2026-11-19, PR #1625 (Claude from the pool  Codex review, one move). Six occupations that import D4.1 already recognized, included in the game: cooling, horn and sharpening in the forge, book puppet, stampede of herbs, hookah. There are seven classes on the record. Import, section, template and base are the same – re-import is not necessary. Isa 19 simple-work4.2 closed 6.

- **`ZS_ROAST_SCAVENGER` recognized but not accepted:** in NEWWORLD days it is not performed once, parity it is not checked.
- **pot-hole** — first accepted lesson with a range approach (threshold 500). The contract checks exactly 500 and 501.

**Numbers per day** (`shared`, " before: control after assistants):

| State |  VM instructions before the |
|---|---:|
| `ZS_SMITH_COOL` | 83 379 → 5 073 |
| `ZS_SMITH_FIRE` | 159 764 → 9 790 |
| `ZS_SMITH_SHARP` | 387 160 → 890 |
| `ZS_READ_BOOKSTAND` | 1 293 104 → 1 424 |
| `ZS_STOMP_HERB` | 502 650 → 712 |
| `ZS_SMOKE_WATERPIPE` | 83 670 → 178 |

 `Perception_Set_Normal` in Init: Perceptions remain in VM to D5. Total VM calls per day 3 796 259 → 3 653 045 (−3,8 %). The generator's throws are old: 393 174.

**Behavior as before:**
- Days `shared` both CSV are equal to control with records and with `JIVAT_ACTIVITY_RECORDS=0`.
-  32 NPC, which has one of six classes (413 651 string), with a record and with a switch is equal to byte.
- Live contract for real NEWWORLD objects, for each of seven occupations: object, far away, object occupied (all objects of the scheme in reach), already at object, interruption through queue and return of tick routine, end of line. Plus one save, where all seven in the middle Loop. Total 1428 events equal to VM.
- E2e `load_rewind` 4/4. `m5b` no, no, no, no #1618.

**Duty #1591 supplemented** three contract gaps left by the second review:
- the real processor of perception does not cause the contract to;
- without game data, five new classes are checked by name only;
- approach is considered by notification of the queue, not by its contents.

Days cover them. Extinguish - with the following pattern.

**Next in the D4.2:** template "occupation on a free point" (guard, arms crossed and the like, throws - next). Then the classes that rest on the unfamiliar template of the engine function: `Npc_GetStateTime`, `Npc_IsOnFP`, `AI_AlignToWP`.

**Study 2026-11-19:** on the user's question about thousands of calls to the engine — [event-taker instead of interviewer](d4-event-executor.md). Offers to stop the bypass transfer of other classes and change the bar of acceptance; waiting for the user's decision.

## Acceptance

- **D1.** Verification is performed for each 1002 NPC and 897 items. All 6213 lines of routine are the same. Every record that hasn't been filmed is named with a reason.
- **D2D3.** Only the data source has changed, so `npc-day-parity` is the same byte. Save with `main` is loaded. E2e `m5b` pass.
- **D4.** For every class:
  - markings of state and place in `npc-day-parity` - in the thresholds of the test bench of the society;
  - A pair of clips "original | your own", which the user’s eye accepts: the movement on the stop frame is not judged.
- **Counter VM.** Number of VM calls per game day by family. Every step reduces it, the rollback is visible immediately.

## Price and risk

- **Base prints.** The new section changes the format of the base, which means that one re-import of all the goods is not available. This is the user's decision, so D1 file-write.
- **Languages.**  NPC names and object texts are in script programs, and 9 has language variants. You need either language records or text keys.
- **Conservation.** Older saves keep character numbers VM. As long as VM is running, the numbers remain; you can only remove them by changing the format of the preservation.
- **Dependence on the state of play.** D1 he showed me NPC and there's no order, there's only one case, there's no place 32 function 76.
- **Script reactions read instance fields.** As long as they are in VM, the copy must match the record. This holds the 7.2 step method: writing inside the instance.
- **Hot files.** D3 j4 they're on the same file NPCthat step 7 and combat work.

## Outside the box

- Translating bytecode states into your scripting language: the same Gothic logic would have been obtained in another entry.
- New model of characteristics.
- The plot outside the dialogue: it carries the plot graph.
- Gothic 1 and 3: the format does not exclude them, but the picture is made for the purpose of the project Gothic 2.
-  VM removal: only possible after D5.

## User decisions

1. **Principle:** determination in the database, state in memory, image at import, VM - spare path. Proposal.
2. **Start with D1**, output to a separate folder, without changing the base. Adopted by 2026-11-14: "Yes, start D1".
3. **Change of base print to D2** — separate consent when D1 show the composition of the section. Adopted by 2026-11-15: "Yes, start D2".
4. **We will re-write the rules of our classes (D4)**, reactions and Combat – A Separate Study. Proposal.
5. **Concerns and needs** remain as decided before: concerns - from the chronicle, needs - in the test bench of society. The format gives both data, not choose between them.

## Gaps

- **Reactions to perception.** Direct registrations counted. For each transfer, you still need to confirm the actual execution and the attached calls in the game. [Census of entrances NPC](#census-of-npc-entrances-to-daedalus)
- **Classes.** All 55 forms of human routine are disassembled in D4. For the remaining plot states, a targeted verification is needed. [Transfer of human routines](d4-event-executor.md#transfer-of-the-remaining-human-routines)
- ~~**Tables of random things** ~~ not studied – shot in `helpers.json` along with `B_CreateAmbientInv` (the result of assistants, 2026-11-19).
- **Link to plot graph** for changing the order and appearance of NPC chapters described only by the names of functions.
- **Beasts.** The controller and six everyday forms are already going through the engine. Reaction, hunting and fighting remain separate jobs. [D4.4](d4-event-executor.md#d44-the-dispatcher-and-the-orders-of-the-animals)

## Census of NPC entrances to Daedalus

On `main` post-5.3 (`9c4e61da3`) in the verified "Night of the Raven" 108 name-name `ZS_*`, if you combine `Init`, `Loop` and `End`. In the v5 database with a `5863bffb25af…` 24 fingerprint of the captured template, more 40 states are registered in the native controller. Beyond two paths 44 state. In the 137 bytecode of call places `NPC_PERCENABLE`. Each of them has a literal argument of the function.  52 of different processors and 20 perceptions are obtained.  `B_ASSESSENTERROOM` call comes from other handlers and is accounted for among nested dependencies.

The team builds Markdown with the phase route, direct `BL` targets and the number of other symbols that are led up to the nested characters `BL`. For a new report, specify the ready-made base of the current version and run the tool from the current version checkout. The version of records and SHA program report shows next to the counters. After room migration, `ZS_CLEARROOM` moves from `script to audit` to native controller. [Census tool](census.py)

```sh
python3 reports/engine/2026-11-14-npc-data/census.py "$JIVAT_BASE"
```

| Path NPC | What's tested | What else to check when transferring |
|---|---|---|
| Phase, Perception and Actions of the Bridge | Census sees phase registration, calls from them and purpose `NPC_PERCENABLE`. `start_activity` you can select the `ZS_*` state by name. `catalog_only` includes additional catalogue checks | Address scenarios are needed for bridge calls, old saves, direct perception, sleep and interruption. [Dispatcher](../../../Jivat/common/game/gamescript.cpp#L1076) · [Bridge team](../../../Jivat/ai_bridge/npcobserver.cpp#L691) |
| Creating, Transforming, Starting the World and Downloading | Constructors, `RTN_*`, `STARTUP_*` and `INIT_*` are visible in the census. In game mode, recordings and previous `INpc` instances are involved in the creation and restoration of the game NPC | Confirm nested assistants, `B_RefreshAtInsert`, `initPerceptions` and start branches with `floorDefer`. Check the registration of dynamic `DIR_*` before downloading links NPC. [Creation and downloading NPC](../../../Jivat/common/game/gamescript_records.cpp#L9) · [Launching world](../../../Jivat/common/game/gamesession.cpp#L607) |
| Conversation, equipment, objects, interactions and magic | Named groups are included in the static sample. In the random, individual inputs allow `ScriptFn` and name functions, including object conditions, mana, caste and hitting | Track goals from subject fields and mobsies, `StoryGraph` conditions and effects, direct call, nested assistants, and choice of the original script branch. [Challenges of objects and magic](../../../Jivat/common/game/gamescript.cpp#L1144) · [Story programmes](../../../Jivat/ai_bridge/storyruntime.cpp) |

**Verification of execution.** Call counter takes into account `BL` with native substitution. In the targeted game contract, read the instructions themselves and check the initial behavior on the same scene and RNG. For the accepted game, separately record which inputs are confirmed by the game and which are found statically. Entrance `B_ASSESSPORTALCOLLISION` j5.3 I've already given one challenge `B_ASSESSENTERROOM` both tracks, and the instructor only recorded the entry into the body from the original. [Counters VM](../../../Jivat/common/game/gamescript_daystats.cpp) · [Test D5.3](d4-event-executor.md#d53-entrance-of-the-hero-into-the-room)

**Archival priority.** In Khorinis's day on `077b185a7`, seed `73106`, was 442 993 call VM. `Loop`  `ZS_MM_ATTACK` states are performed 60 100 times  360 600 in nested calls and 15 514 281 instruction. These numbers refer to the control days with a still hero. In the same journal there is no `ZS_CLEARROOM` observation, so an address setting is used for the room. The meter is in `/mnt/shared/gothic-ai/monster-routines-d44/day-73106/npc-day-script.json`.

## Transfer of the entire circuit NPC

 `140c0ae7c` in `main` has engine paths for all 108 states tested by the "Crow Night". Controller leads 84, records of v5 base 24. Census confirms 137 of 52 perception processors registration locations. Registry reconciliation counts names. Game reconciliation of each game checks phases, queue, perception and preservation. Complete exit from VM requires checks on executed instructions in embedded functions. [Source census](#census-of-npc-entrances-to-daedalus) · [Sample of symbol instructions](../../../scripts/bench/README.md)

| Party | Additional conditions | Verification |
|---|---:|---|
| Reactions of room owner and witness | 1 already `main` | D5.4 j5.5 have completed a full contract and `noise`. [Report](d4-event-executor.md#d54-requirement-to-leave-private-premises) |
| Fight, hunting and special orders of animals | 9 already `main` | The game contract passed 7 min 39 s `wolf_load` gave 5 from 5 to 75. [PR #1746](https://github.com/kaifaty/GothicAI/pull/1746) |
| Combat of people, perceptions and interruptions | 10 already `main` | The full contract passed for 7 min 48 with the `7f023f1bd`.  `m5b` window passes 14 from 14 to 36  `883e1c0db`. [PR #1753](https://github.com/kaifaty/GothicAI/pull/1753) |
| Death, knockout, treatment and equipment | 3 already `main` | Full contract passed for 8 min 33 s `death_load`  4 from 4 to 56. After correcting the posture parameters, `npc_will` passed 72 from 72 to 153. [PR #1751](https://github.com/kaifaty/GothicAI/pull/1751) |
| Bandit Guard, Deep Sleep and Prayer | 6 already `main` | The full `c50800f2d` contract passed for 8 min 1. Window `road_bandits` on `028b9cb9c` passed 7 from 7 for 50 c Checking the removed weapon before the meeting. [PR #1750](https://github.com/kaifaty/GothicAI/pull/1750) |
| Dialogue and StoryGraph | 1 already `main` | The full `a8a188498` contract passed for 7 min 52. Window `programs` on `b21a0c198` passed 21 from 21 for 23 s Confirmed nested responses, saved attitude and refusal timer. [PR #1749](https://github.com/kaifaty/GothicAI/pull/1749) |
| Magical states | 14 already `main` | The full `5f3e4130c` contract passed 7 min 47 s including application, damage, re-hit and normal phase loading. Window `load_rewind` I've been in the same picture 4 from 4 for 45 s [PR #1754](https://github.com/kaifaty/GothicAI/pull/1754) |
| Appearance, transformation, removal and global links NPC | 0 | V `main`. Game contract passed 7 min 35 s confirmed 310 bindings. `load_rewind`  4 from 4 to 46. [PR #1747](https://github.com/kaifaty/GothicAI/pull/1747) |
| Data on combat tactics | 0 | V `main`. The contract checked everything 50 tactician, window-driven `wolf_load` gave 5 from 5 for 88 s [PR #1748](https://github.com/kaifaty/GothicAI/pull/1748) |
| Placement and entrance to the island of dragons, change of routine | 0 | The full `1f77c96a8` contract passed for 8 min 8. Four team members, layout, native `INIT_DRAGONISLAND` and `B_STARTOTHERROUTINE`. The normal download was 4 from 4 to 46 from `4cac9e90b`. Already in `main`. [PR #1759](https://github.com/kaifaty/GothicAI/pull/1759) |
| Combat perceptions of animals | 0 | Candidate covers eight `B_MM_ASSESS*` and appeal to the beast called. The full `85ba07b89` contract passed for 7 min 40. `wolf_load`  `14c527f5` passed 5 from 5 to 76 s Already in `main`. [PR #1760](https://github.com/kaifaty/GothicAI/pull/1760) |

In the consolidated branch, the usual input branches of all 52 handlers have a native route. Some of the functions they cause and debugging calls still require Daedalus. In the same branch are the queues of reaction to the door, guides, witnesses to the fight and murder, 20 armor handlers, 28 interactive object handlers 62 of 62 inputs of `SPELL_CAST_*`, including nine calls and ten teleportation assignments, and 77 of 77 tolerance identifiers by manne. A separate release call of a charged spell has been moved and all 71 food and potions handler has been moved. For the last eight handlers, 294 pairs of executions on the original VM and the native path were compared with game features stubs. With the same caveat, the reaction to the sneaking hero passed 96 480 comparisons, the appointment of the Seeker's conversation — 1 206. The trading manager and all 50 resupply handlers passed 6 723 comparison lists with the original issuers VM. All 4 139 `C_INFO` records are VM -correlated with empty and given `OTHER`, including five learning signatures. Chapter, current story world, eight chapter entry flags, 19 crime counters, five forgiveness levels, 15 death variables and eight ghost variables are stored in the engine and read through the old names in saves. The consolidated branch code published. [Branch](https://github.com/kaifaty/GothicAI/tree/codex/npc-daedalus-integration)

Import of `b2e11ad70179…` base is completed. It has 994 from 1002 constructors NPC. The census of literal operations of creation, arrangement and transformation found no regular call to any of the eight remaining designers. Seven are available as `PC_*` debugging, one as `ITEMHOSHI`, including through explicit creation. The first full contract of the consolidated branch on the new base passed magical tests and stopped at the check of Beliaar's Claw. Both versions updated the symbol of the weapon itself, the test was waiting for an update to the global version `ITEM`. Corrected check check checks both saved parameters and weapon symbol. The `e61408421` replay passed this test and stopped in a regular fight. New bytecode counter replaces observer of return of external functions. Two tests now use a common observer. On `7e6635f45`, the debugger found reading the already filmed result in the common tracer. Four productions record phases, queue, instruction counter and RNG without reading the external result from the stack. A new full contract is launched `521176633`. [ NPC inputs and execution verification](#census-of-npc-entrances-to-daedalus)

 `521176633` contract passes combat, magic and escape checks. Companion response test required notification of VM entry in native mode. Now the test counts the entrance addresses to both functions.  `450dbcb16` companion response coincided with initial VM. Next rejection reveals outdated wait in steal test. Notification of gold goes to NPC, experience is shown immediately. Contract checks both places. Checking the audience of the fight takes into account a separate queue of lines.

The consolidated branch includes all 18 entrance handlers to the chapters of Khorinis, Yarkendar and the Valley of the Mines. Local pairs with the original VM compared the first three chapters of Khorinis and the fork of the Valley, the positional entries of the 4–5 chapters of Khorinis are checked against the original table. For the last chapters, the game contract checks the saved world, re-entry and late movements NPC. For equipment transferred the remaining 135 functions of 70 items. Now covered all 219 bindings of putting on and removing. Five parties gave 143 962 local comparisons with the original VM. [Combined PR #1761](https://github.com/kaifaty/GothicAI/pull/1761)

Census of action 4 139 found 11 047 conditions, answers and choices, and more 376 role-play. StoryGraph disassemble all 11 423 functions. In 54 955, local comparisons on the five states of the test world matched returns, variables, inventory changes and 770 065 calls of the game API. After serialization and re-reading of 722 976 programs, the enclosed calls were given zero VM instructions in the path of the graph. Staff calls to weapons and rune lessons, crime inquiries and the start of combat also use explicit engine handlers. [Verification StoryGraph](../../../docs/story-graph.md)

Four crypt triggers in Khorinis are run through the 27 engine of the layout calls in the original order and save the flags of a single trigger. `JIVAT_PLACEMENT_RECORDS=0` return baseline. Three entry triggers have no registered names in the program. [Setup performer](../../../Jivat/common/game/gamescript_placement.cpp)

In Khorinis, five more triggers put Kavalorn's goblins, opponents in the burial ground and ornament guards, and also transfer Agon and change his routine. 160 the pairs with the original VM matched in order of action, flags and context. First entry triggers to Valley and Yarkendar keep 37 NPC order and re-check Bilgot's departure. These branches passed 216 pair comparisons.

In Irdorat, the same performer leads 26 triggers of skeletons and keychambers and three undead dragon traps. In 718 offline comparisons with Daedalus, the 31 position record, the response limits and the values of the stored counters after each call matched. [Trigger performer](../../../Jivat/common/game/gamescript_placement.cpp)

The engine also leads the first arrival on the Irdorat, the attack on the ship and the completion of the crew's orders after the death of the dragon. The one-time conditions and actions prior to the flag installation coincided with the VM. The consolidated branch covers 50 functions of the world triggers that place NPC, change routines, give out items, voice characters or apply the rule of death.

The engine also performs five triggers of Yarkendar. The awakening of the guards at the temple and in the Radamest trap, the death of two bandits, the reaction of the beast in the library, the consumption of the focusing stone and the teleport journal are preserved. The common station handler saves the transitions in Khorinis and a single appearance of six stations NPC pirated journey. The same flags and counters are read from old saves. Local reconciliation of 4 825 variants with the original VM covered the order of actions, re-operations, distance boundaries and log entries. Death touch triggers and lines at temple door take advantage of existing context `SELF`. Touching conveys the `SELF` symbol index to the old rule of death, and the line uses it as a speaker and listener.

Window `programs` on `3d5f501de` passed 21 from 21 for 177 s Confirmed normal saving and loading, selection of nested lines, saved attitude and failure timer. World Check After Download Compared 4 033 Conditions for 1 052 NPC Without Discrepancies.  StoryGraph counter recorded 4 622 execution without errors and rollback to bytecode.

Full `ff0fd322c` contract reveals chapter five error. The engine missed 17 unconditional placements in the absence of the Hangar.  `b6e18774f` fix highlights single hangar placement. After 60 editing, the local pairs with the original VM matched the calls, arguments, and values of the flags. Live verification of 4–5 chapters on corrected assembly passed for paladin and magician.

 Ryzen `219d259af4…` Import Removes 1001 from 1002 Designers. For seven NPC debuggings, local playback confirmed all 337 entries in the talent arrays and their order relative to the rest of the actions. `ITEMHOSHI` keep up. His erroneous call leaves a reference to the copy. When re-explicitly created, this affects the composition of the save.

In 84 archive tracks, all 13 actually called MOBSI handlers are covered with a consolidated branch. For 16, the additional handlers matched 2 466 call pairs with the original one VM. The lever of the main gate of the Old Camp passed 800 pairs, including the order of 31 appearance NPC and 10 death rule calls. Daily reconciliation after integration considers actually executed instructions on symbols. [Passages from the engine and bridge](#census-of-npc-entrances-to-daedalus)

### A composite playful acceptance

The full `3d6ab7ced` game contract passed for 8 min 37 with a base `219d259af4…`.  1 156 schedule functions and 6 213 schedule lines are verified seven classes at objects (1 428 events), approach interruption and normal loading. For Diego in the Valley of the Mines matched the area codes at the borders, clearance during the dialogue and a line asking to wait. The latest inspections in Yarkendar compared the start, load and completion of six routines. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/contract-integration-r13/`.

During one game day Khorinis on `3d6ab7ced` with seed `73106` compared 304 028 record 1 052 NPC and 5 226 state launches with archive `077b185a7`. The control hashes of both journals matched. The routines, states, coordinates, health and inventory matched in all the records. Both builds gave 382 874 phase NPC. In these phases, the number of instructions executed Daedalus downgraded 15 695 021 up to 0. Over the entire observed interval, the sample also gave 0 instructions, including nested calls. Call Counter registers 1 117 notifications for VM functions with native substitution. The run was performed without a window and video device.  `/mnt/shared/gothic-ai/npc-fight-tactics/day-final-verified/` archives and `/mnt/shared/gothic-ai/monster-routines-d44/day-73106/`.

At this revision, VM remained for import, modification programs, save compatibility, and debugging `ITEMHOSHI`. The scripts of the hero and interface were still being executed. [Executive NPC](../../../Jivat/common/game/gamescript.cpp) · [Base and preservation sections](../../../docs/asset-migration.md)

## The transfer of hero behavior and menu

 `28302c041` Control Audit Completes Transfer NPC. A census of calls from the hero's actions on the same program found 13 direct key inputs and notifications 188 candidates among 260 tied functions `ON_STATE[0]`, 36 hero branches at objects and 11 triggers of the four worlds.  97 functions are directly called `DOC_*`.  `MENU.DAT` tested 14 screens, 273 element and four bindings `EXECUTE`. [Hero's entrances](../../../Jivat/common/game/gamescript.cpp) · [Menu actions](../../../Jivat/common/ui/gamemenu.cpp)

Hotkeys and feedback use engine rules. Documents and definitions are read from the database. Objects with live conditions, objects actions, triggers and dialogues trigger StoryGraph from the game session. Menu entries use full-time widgets and engine commands. [StoryGraph](../../../docs/story-graph.md) · [Sections of the database](../../../docs/asset-migration.md)

Acceptance standard is the original VM of the same program. The order of external actions, saved symbols, the state of objects and the hero, the pages of documents, the menu settings and the result after downloading are verified. The time counter measured the executed `GOTHIC.DAT` instructions from the session creation, and `MENU.DAT` from the VM menu creation. After measurements, the counter is removed from the working code so that it does not change the observer of the daily check NPC. A windowless script goes through the usual hero keys. The window check goes through the regular menu. [Scenario](../../../scripts/bench/hero-script-probe.bench)

The transfer covers the proven Crow "Nights program". The format of old preservations is maintained. The original VM remains for modified programs, explicitly selected compatibility mode, import and individual programs camera, sound, music, PFX and other software VFX.

### Standard and paired checks

On `bdb2d3062`, an observer and a script are connected to the old performer. From cold start through Halvor card, treatment and subject performed 6 687 instructions without unidentified addresses. The initial definitions were 5 165 instructions. Keys and items given 200 with map assistants and treatment. Xardas's greeting condition at `GOTHIC_AI=0` yielded two more. Potion boosted health from 700 to 750 and was spent. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/hero-probe-reference/`.

| Group | Pair reconciliation |
|---|---|
| Item handlers | 2 080 comparison of all 260 roots and 33 663 calls API. The order of action, variables and inventory coincided. |
| Import of documents | 38 record-keeping 2 640 overlapping. For the broken Eye of Innos, all fields matched with three living meanings of the text. |
| Actions at objects and triggers | All 47 roots passed 3 008 comparisons and 97 346 matching calls API. Of the 103 880 enclosed graph calls, none executed bytecode. |
| Spells, focus, guilds and voice | 78  7 458 of the same values, zero instructions for reading the records. For voice tables, the wait for the first request is checked. |
| Menus | All 14 screens, 273 elements and four actions. Two imports of the same source gave the same files. |

### Playing acceptance

 `092b4cab9` audit passed full `gothic-placed-items-contract` for 8 min 38 with fresh base import `9138fa2522…`. The contract checked in-game alchemy queue, rune book, library trigger, both potions modes, card selection, hero feedback and exact game definition fields. `gothic-npc-day-contract` passed 85 statements. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/hero-accept-integrated/`.

The same candidate repeated the script of the keys without a window and video device for 7,1 s Health rises from 700 to 750, potion consumed once. In portable paths, the number of executed instructions decreased from 5 367 to zero. The entire session counter showed 1 320 instructions in 18 characters. Their distribution coincided with the reference before the instruction: this is the previous NPC starter gear, including the `B_ADDFIGHTSKILL`. There were no unidentified addresses in both runs. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/hero-probe-candidate/`.

A regular menu on the same binary opened the settings and switched the subtitles, started the game in the Valley of the Mines, recorded the named save and downloaded it from the slot 1. After downloading, the feature window and the log opened. `MENU.DAT` executed zero instructions, the loaded `GOTHIC.DAT` session also. Successful pass took 18 s The first two passes stopped at entering the name and returning to the main menu in Khorinis. To complete, the key is corrected for the name dialog and the Valley of Mines is selected, where the starting line of Xardas does not affect the menu. The window took less than five minutes. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/hero-menu-smoke-oldworld/`.

## Starting equipment NPC

With a delayed launch arrangement, the verified "Crow Night" uses the existing rules of armor kits and weapons skills to NPC. Basic protection applies to inventory. Bonuses of ordinary blades gets the hero. Alric's sword invokes `B_ADDFIGHTSKILL` through an assistant's record and retains the argument and sequence of skill assignments. External `EQUIPITEM` passes through the previous alignment barrier. Other processors use the VM. `JIVAT_ACTIVITY_EVENTS=0`, `JIVAT_ACTIVITY_RECORDS=0` and the other program returns the original gear. In `JIVAT_NPC_HELPER_RECORDS=0` or no record of an assistant, Alric's sword is used VM. [Item Manager](../../../Jivat/common/game/gamescript.cpp) · [Game contract](../../../Jivat/tests/npc_recovery_world_fixture.h)

On `e85625af8`, a full `gothic-placed-items-contract` passed 8 min 43 s The pair check checked slots, defense, skills and order of calls on Mickey's armor, a conventional sword and Alric's sword while active delayed alignment. From the save with the original gear, Jora's sword, his rank and assistant arguments were loaded. The sword lifted the bonus once. The overall reconciliation of the first Khorinis arrangement gave 0 discrepancies in 30 530 save records and global state. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/startup-equipment-contract-e85625af8/`.

One cold `hero-script-probe` took 6,6 with lockstep without window and video device. Used the base `9138fa2522…` and seed script `73106`, as in the archive `hero-probe-candidate`. In 18 characters, the number of instructions dropped from 1 320 to zero. During the entire run, the `GOTHIC.DAT` counter showed zero for both other symbols and unidentified addresses. The results of the scenario coincided with the 181 step. The counter was connected in a separate assembly of the test bench. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/startup-equipment-cold-e85625af8/`.

Window `load_rewind` regular-assembly `e85625af8` passed 4 from 4 check-up 56 s. The game clock rolled back to 30,033 s. `npc_views`, `story_world`  `npc_died` returned to less than 0,5 after download. Archives `/mnt/shared/gothic-ai/npc-fight-tactics/startup-equipment-load-rewind-e85625af8/`.
