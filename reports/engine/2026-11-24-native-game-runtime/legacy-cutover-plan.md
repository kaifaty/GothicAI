# Complete removal Daedalus

Transition for the regular "Night of the Raven" on the base `main` `9b60b9008`. Goal - the game, server and launcher are launched on native data, and the new save save saves the state of the engine. Support for old saves ends when you switch to a new format. For the ready base and saves need separate versions.

## What else has to do with it Daedalus

| Location | What is required in `main` |
| --- | --- |
| Start of the game | `Gothic` requires in the manifest `program-symbols.json` and `program-symbols.symbols`. The session collects the state of all 74 648 characters. Separately, the session uploads a complete catalog of names and types `symbols.json`. [Checking the base](../../../Jivat/common/gothic.cpp#L71) · [Creation of a session](../../../Jivat/common/game/gamescript_items.cpp#L25) · [Generation of both tables](../../../Jivat/common/import/stockstoryprograms.cpp#L264) |
| Story and director | The general performer uses the table to verify signatures, search for nested calls, and access state. Bennett's pilot already fulfills condition and response via `NativeInterpreter` with ready-made tethers. [General route](../../../Jivat/common/game/gamescript_programs.cpp#L98) · [Pilot](bennet-ore-plan.md#result) |
| Conservation | `game/daedalus` write meanings and references, bypassing all symbols. `game/symbols` stores ads for dynamic variables and NPC director templates. [Circumvention](../../../Jivat/common/game/gamescript.cpp#L554) · [Loading order](../../../Jivat/common/game/gamesession.cpp#L215) |
| Assembly and installation | Binary Binaries Are Already Coming Without a Bytecode Manager. Direct and transitive dependence on `gothic-script-state` and `gothic-script-data` remain. Launcher gets base through `content-convert`. [Engine targets](../../../Jivat/CMakeLists.txt#L230) · [Linkowka StoryGraph](../../../Jivat/ai_bridge/storygraph/CMakeLists.txt#L37) · [Launcher](../../../launcher/core/src/gothic_launcher/commands.py#L399) |

## Transitional arrangements

1. **Take the state and turn on a new save format.** Determine by readers and writers what values are really needed by the rules. Keep that state in the engine. Use the new version of the archive and reject the old slots until the creation of a world with an understandable message in the download menu. "Continue" in the launcher selects only the slot of the new format. Remove reading and writing `game/daedalus` and `game/symbols` when switching. The new save save saves a magazine and flags, famous dialogues, director data and references to instances of objects. Dynamic NPC and variables are created before objects load, and connections are restored after they are completed. For reference to the subject, the owner and a specific copy are retained. The verification includes two NPC single-ore. Current version of the archive — 55. [Archive format](../../../Jivat/common/savearchive.h#L25) · [Inventory](../../../Jivat/common/game/inventory.cpp#L154)
2. **Switch the staff StoryGraph and the director to the common native path.** Use existing prepared programs and `NativeInterpreter`. Allow dependencies and compare types when preparing content. During the game, appeals go to the engine fields and recorded operations, and references to the speaker, hero and subject are transmitted explicitly. Maintain priority substitution and order of effects. Transfer common operations and family inputs. The catalog already has 11 798 of prepared programs, so manual transfer of each branch is not necessary. [Programme catalogue](../../../Jivat/common/game/definitions/stockstoryprograms.h#L20) · [Interface of the performer](../../../Jivat/ai_bridge/storygraph/nativeexec.h#L46)
3. **Remove the table from the creation of the world and the rest runtime.** Prepare specific entries for dialogs, subjects, NPC, routines, chapters, and triggers. Save the current ID numericals where the content links to them and fix them to the typed directories. Translate the settings, constants and calls of the AI bridge to the data of the corresponding subsystems.  2 and 3 can be performed in parallel after the state fields are agreed upon ID. The first through slice is Bennett’s entire chain from issuing an order to handing over, a new save and reboot.
4. **Release the base of the new format and remove the compatible mode.** The prepared database contains game data and graphs. The build removes both full directories, `gothic-script-state` and `gothic-script-data` dependencies, old `JIVAT_LEGACY_DAEDALUS` profile and spare branches. Launch verification requires native directories. The launcher takes the ready base and the regular delivery starts without the DAT installed and the built-in old importer. Mods with their own scripts will require a transition to a native format.
5. **Remove the last Legasi source from the supported pipeline.** The initial data preparation from the existing installation can be performed by a separate offline converter. To completely remove Daedalus from the project, transfer authoring and database assembly to native data sources, then remove DAT import, lifter and old VM from the active tree. Verify the behavior on the archival tracks of the original.

## Acceptance

- CI rejects delivery with full tables or bytecode DAT. Link checks for both full-time binary options further exclude state and data libraries Daedalus. A clean start from a prepared database goes through a menu and a new game with physically missing table files. The old slot is deflected before the world is created, its file is saved to the disk. [Ongoing link check](../../../scripts/engine_link_census.py#L199)
- One Native Contract Up to 12 Minutes Ryzen verifies the issuance and delivery of ore, dialogue prominence, preservation and reloading of flag and inventory. The contract also checks dynamic NPC, director variable and exact subject references from two owners.
- One `load_rewind` with a new save and one `p18b-base` to 4 minutes of a Ryzen window each. Check the regular download menu, the status of the AI bridge after rollback and all four worlds. One windowless day of Khorinis on seed 73106 to 20 minutes are checked with the saved standard. Starting after a clean installation from a prepared base takes one run to 4 window minutes. A separate fresh import, if the preparation tool changes, takes one run to 15 minutes without a window.

## First slice

2026-11-24. The state game and runner take a prepared base without executable programs. Gaming interpreter build and DAT spare downloaders removed. `content-convert resolve` prepares the base of the verified "Night of the Raven" separately from the game. Transfer of DAT Modes is Planned as a Separate Tool After Transition.

The game takes saves v56.  `game/bennet` section records two engine fields, commission flag and forging training.  `game/director` section restores director's ads before creation NPC.  `game/state` saves the values and links of other programs. The inventory link uses the owner and the instance index in the stored inventory. Menu rejects previous versions before the creation of the "world, and Continue" chooses a slot v56.

The contract is issued an order, a tip, an ore threshold, delivery and training after delivery. Checks reload of active and completed branches, two inventory options, links to ore of different owners and restoration of NPC and variable director. The ready-made staff base still contains complete metadata for combining other game programs with a new save. Deleting these tables completely will require the transfer of other consumers to native catalogs.

### First-slice checks

- On Linux `3587b8293`, the new game has passed the issuance of instructions, a hint, a change and training. Under contract protection were 0 accesses to the full table and 0 instructions Daedalus.  v56 save restores `LOG_RUNNING` before delivery and `LOG_SUCCESS` after delivery. When creating stacks returned 2 units of ore from the hero and 3 from Bennett. When the stacks are replenished, 3 and 4. The staff contract also restored the saved exchange of Larez and the posture of the placed item.
-  v55 Saving Rejected Before World Creation. In the window `load_rewind` on the Bennett v56 file, all 4 checks were passed, including the state of the world and the AI bridge after the rollback.
- The assembly rejected the previous switch of the game interpreter. Runner rejected the mod with its own DAT and a full base of executable programs. The match was checked for the game and runner. Offline tool base preparation passed self-test. Ready-made databases used with the previous format print. Daily run and fresh imports were not launched.

Journals on the general repository in `gothic-ai/bennet-dat-cutover/`. Negative checks and checks are in `proof-3587b8293/`window `load-rewind-3587b8293/`, staff save with Larez in `stock-save-3587b8293/`.

## Shared StoryGraph and AI Bridge

2026-11-24. Staffing conditions, responses and dialogue options use common `NativeInterpreter`. The changes and new lines of the director pass through the same performer. For the requests of the director, a prepared graph of conditions remains. Bridge protocol and v56 save retain the same pattern.

At launch, the session once links the prepared programs with the state and operations of the engine. The catalog reconciliation covered 11 798 programs 4 139 topics and 8 278 links to staff terms and answers. For each nested call of the scripting function there is an entry in the directory. Selected common operations use prepared records of subjects and routines, live NPC fields and log bindings, experience and learning prices. References to common variables are read at the time of use.

The session stopped downloading a separate catalog of names and types `symbols.json`. He's still in the production line. Full `program-symbols.json` and `program-symbols.symbols` are needed for initial binding, world creation, some engine operations inside quests and saves. Among these operations there are also NPC transitions to the state with the first resolution of its phases and the purchase of lessons. Confirmation of the catalogue confirms the availability of programs. The game contract checks specific routes.

Acceptance includes Cavalorne’s secure contract, Bennett and Larez’s existing contracts, and one windowed `programs` with a server without a model. Native call adapter changes the format fingerprint. Fresh imports of the staffed "Crow's Night" took 11 minutes 1 second. The print of the prepared base begins with `456326ee9151`.  `programs/` is the only index left.

On Linux `2bc235f1e`, Cavalorne's contract passed. He confirmed the condition of the ambush with live NPC, change of routine, the price of the lesson in 2 LP and the options of the director's response. During these calls, the counters showed 0 references to the full table and 0 instructions Daedalus. Rebooting v56 restored the fame of the regular theme, variable and log entry, as well as ID and the director's NPC template. Bennett's contracts and Larez's staff exchanges have passed. Check link confirmed the absence of a bytecode manager in the game and runner.

Window `programs` on the same build passed 21 from 21 check. The script passed the regular menu of Xardas, the substitution of conditions, lines and options of the director, the issuance of gold and experience and downloading the preservation of the film. At the time of checking the counters, the bridge registered 4 616 launches of regular programs, 65 substitution and 45 launches of the director's programs. There were no VM errors or calls on this counter.

Journals on the general repository in `gothic-ai/native-storygraph/`. The results of the import are in `fresh-import/`contracts with preservation and information about linking in `contracts-code-2bc235f1e/`, window scenario in `programs-code-2bc235f1e/`.

## Playing base without full table

2026-11-24. For new game, regular dialogues and download v56 game profile is used v2. In its `game-bindings.json` catalog lie named fields and used string literals. References retain numerical ID objects, dialogs, states, and call parameters. Sparse positions retain the original ID range for saves and director ads. Bytecode displacements and information about source lines in game bindings are not included.

Offline converter builds a game profile from a full prepared base, reusing the import of world, resources and finished products StoryGraph. The fingerprint of the new profile depends on the source and selection rules. The game profile still has an index of programs. The engine rejects the full-table profile, including extraneous copies outside the manifest. Full import is available for offline tools.

Acceptance criteria. With the physically missing `program-symbols.*` and `symbols.json`, start a new game. Accept Bennett's assignment, restore the active order from the new save, surrender the ore and load the completed assignment. Check also Cavalorne and one window scenario with an AI bridge.

 Linux `0c786eb8e`: full import with the same print reused. Converter prepares `ca0657c420f8` profile in 16 seconds.  `game-bindings.json` has 31 851 from 74 648 source records. Catalog size 1 787 378 byte. The bindings occupy the original numerical positions, and the range for new ID preserved. Old v1 game profile rejected.

On the new base were contracts Bennett, Cavalorne and staff exchange Lares. Bennett issues an errand in a new game. Downloading fresh v56 returns `LOG_RUNNING`, after the delivery of the ore, `LOG_SUCCESS` returns and the inventory of both participants is stored. Cavalorne has restored the regular routine, ambush flags and the state of the director. Bennett's file calling track registers seven discoveries `game-bindings.json` and no discovery `program-symbols.*` or `GOTHIC.DAT`. Both full-time binaries have passed the link check.

Saves, track and logs of game contracts are in common storage in the `gothic-ai/native-base-without-symbols/proof-code-0c786eb8e-game/`.

 BaseStore Check Passed Profile Selection, Fingerprint Check and Failure to Mix Old Files. Additional full BaseStore set stopped on re-initial imports. The scenario of a separate island ended successfully, the 835 approvals of the program passed, there are no appeals to prohibited ways.

 `programs` window on the same base passed 21 from 21 check. The script started a new game, performed the plot actions and downloaded the save. Journal `gothic-ai/native-base-without-symbols/programs-code-0c786eb8e/`.

Automatic Ryzen selection compares profile recipe. If only the full base is compatible, the converter prepares a game profile from it with a separate application without a window. The script gets a way to the ready base. The calculation of the recipe gives the same bytes as the assembly used for game runs.


## Playroom division StoryGraph

2026-11-25. [PR #1780](https://github.com/kaifaty/GothicAI/pull/1780) entered `main` by commmittee `1cc637059`. `StoryGraphRuntime` contains serialization of programs and verification of prepared predicates. Offline tools save bytecode lift and read full metadata. Game and runner reject eight switches to previous controller before world load.

 Linux has both `Gothic2Notr` targets and `gothic-body-runner`. Link check detects elevator, dispatcher, offline codecs, their archives and symbols. Both game goals have passed. Converter passed self-test, synthetic contract images NPC on Mac — 6 458 checks. Comparing serialization with the old library yielded the same bytes for 14 expression forms and programs with all kinds of steps.

New training staff base and video took 11 min 18 s  `515d2c18f2cd` game profile does not contain a complete character table. Cavalorne passes game contract with reload v56.  `programs` window passes 21 from 21 checks. Journals with prints of binary and database are in `gothic-ai/finish-native-runtime/stage1/` on a shared storage.

## Typed operations StoryGraph

2026-11-25. [PR #1781](https://github.com/kaifaty/GothicAI/pull/1781) entered `main` by commmittee `737660edc`. Training purchases, change of routines, access to NPC inventory and phases and some designers go through the fields and operations of the engine. In the trained 11 759 calls are compared to 14 typed operations. At this stage, the v2 game profile and save were used v56.

On Linux `a1bc35013`, Cavalorne's contract passed on a staff base. Price, LP balance, LP shortage failure, recovery of active state with Init, Loop and End phases and references to instances of items of the same type in two hosts are verified. Fake VM handlers would stop the contract if they got on the previous path. Both game goals passed link check. Journals are in `gothic-ai/finish-native-runtime/stage2/contract-native-storygraph` on a shared repository.

## Conservation v57

2026-11-25. [PR #1782](https://github.com/kaifaty/GothicAI/pull/1782) entered `main` by commmittee `d44668636`. Saves store values and object references in `game/runtime` by numerical ID.  v56 Slot Rejected Before World Creation. As before, the continuation in the launcher selects only the save version of the current game.

Linux- `0c9f0396e` build and v2 `37744be2b726` profile pass Bennett contract and Larez staff contract. After issuing a New World errand and downloading v57, Bennett kept the `LOG_RUNNING`. After delivery and re-download, `LOG_SUCCESS`, inventory in both transfer options and access to the lesson were preserved. During the testable steps, the journal showed 0 accesses to the full table and 0 instructions Daedalus. Larez's contract restored the exchange, the state of the plot and the saved pose of the subject on a moving support.  `load_rewind` window passes 4 from 4 checks. Both gaming binaries have passed the link check. A separate island passed 835 statements on the same version of the platform. Journals are in `gothic-ai/finish-native-runtime/stage3/` on a shared repository.

## Offline base check v3

2026-11-25. [PR #1783](https://github.com/kaifaty/GothicAI/pull/1783) entered `main` by commmittee `3609f55a9`. Both game goals passed link check. Extended windowless contract StoryGraph passed on Linux `e44160193` with v2 game profile and save v57. He checked Cavalorne's script, phase saving, direct engine operations and document text. The journal is in `gothic-ai/finish-native-runtime/stage4/contract-native-storygraph` on a shared storage.

`content-convert native-base-v3` prepared a `ab56faa4b1c8` profile from the full base of the staff of "the Night of the Raven". The manifest includes 37 356 files. The package is assembled without `programs/`, `game-bindings.json` and full character tables. SHA-256 all files transferred without conversion matched the original base.

 `definitions/native-catalog.json` contains language, tactics directory ID and 313 states NPC. All ID, names and phases are matched to the source data and the v2, including three-phase 102 states, `ZS_DEAD` with Init and Loop, and five single-phase states. The converter reads menus, cameras, sound, music, particles and visuals with standard codecs. The v2 control assembly reproduced `ca0657c420f8`.

The next version of the directory adds 3 682 to the initial state string ID and 1 002 NPC, 897 subjects and 4 139 dialogues  3 638 is also called the constant. On the standard data, types, values and initial ID. A separate check uploaded the changed value to a new instance of the state through the archive v57. Peace Launch Verified Separately.

Prepared loaders are checked with the staff base.  1 156 's are the same 6 213 strings in original order and 55 ID states. For 896 items, all 44 fields matched, including the owner and ID actions when outfitting and applying.  4 139 topics are stored in ID order, eight fields and five computable training signatures. These checks relate to recording downloads and compatibility paths.

Assembling from draft [PR #1784](https://github.com/kaifaty/GothicAI/pull/1784) prepared Mac offline `c17bcd2091fb` from the same base as used in the audit v57. The v7 catalog also stores the first ID director, `74649`, 445 ID of object actions, 24 field and 20 constructor signatures NPC. Downloaders checked the definitions of objects and documents, routines and designers when assembling the package. Hashes of all 37 355 reused files matched.  37 356 profile files, no `programs/` files, `.DAT`, `game-bindings.json` files, and full character tables. The working copy of the result is in `.bench-out/native-cutover/stock-v3-v7`.

 Linux `4062a8c0d` has passed a windowless contract StoryGraph with a supported base v2 `37744be2b726`. Cavalorne transitions and v57 download, opening a staff letter and searching for NPC and its items through an AI bridge are checked. Both game goals passed link check. Converter assembly on Mac passed self-test and 6 668 synthetic claims.  Linux journals are in `gothic-ai/finish-native-runtime/readers/contract-native-storygraph` on a shared repository.

The launch of v3 depends on the completion of the transfer of game bindings, constructors and remaining engine calls. The in-house downloader is now checking the v2 profile and rejecting v3 on the version check.  `p18b-base` checks, daily parity and running a clean pack are tied to switching the game profile.

## Supply of games and tools

In the draft [PR #1785](https://github.com/kaifaty/GothicAI/pull/1785) separate archives of the game and offline tools for Linux and Windows. For the game archive there is a small reader of lines `storygraph --ou-messages`. On Mac both readers were given a profile v3 `c17bcd2091fb` same 20 826 lines as well as v2. SHA-256 conclusion `4e47c65a48da1e73a4d95d869653bf461f94e13d04e28fbad04afed7b13ace00`. Checked shared base lock and failure in the wrong print, absence of an index or the entry of lines in the manifest. Checking the linkage of the small reader excluded the importer, the lifter and the VM. Seven Linux Packaging Tests Verified Executable Files, Manifestoes and Archive Hashes. A separate island for base selection path, Windows packaging and first launch from a clean archive await acceptance. No release published.

## Playing the switch v3

2026-11-25. [PR #1786](https://github.com/kaifaty/GothicAI/pull/1786) switches the game and windowless runner to a prepared profile v3. New game, routines and perception of NPC, world events, objects, spells and dialogues use native recordings and StoryGraph.  v57 save stores the same ID numericals and restores references to NPC and specific instances of items.  `--check-native-v3` test passed for both Linux and macOS binaries on the build `3f2d75307`. It checks source objects, link libraries and symbols of the finished file.

Fresh imports of the verified "Night of the Raven" took 735,5 s Final profile print `f320cf33c2194858be917a55c0966d94defe015f27c1550658424458c14da6fe`. In the 37 357 manifest, records. The v8 catalog contains 1 002 of the NPC, 897 subjects, 4 139 dialogues 3 682 status string and 54 ID perception handlers. Reconciliation of the database composition excluded `programs/`, DAT and files of full character tables. Small reader line brought 20 826 lines with the previous SHA-256 `4e47c65a48da1e73a4d95d869653bf461f94e13d04e28fbad04afed7b13ace00`.

Windows-free contract for Ryzen passed on `3f2d75307` with an empty folder and a ready base v3. Bennett issued an errand. The download returned the active quest, and after the delivery and re-download returned `LOG_SUCCESS`, inventory of participants and access to the lesson. Both ore transfer options, exact references from two owners and refusal in case of no dependence without transfer of items are checked. In the same task, the Cavalorne branch, the author's effects and the director's fields were restored.  v56 save rejected before world was created. The magazines and saves are in a shared vault in the `gothic-ai/e2e/native-v3-run/acceptance-3f2d75307/`.

A separate island has passed `3f2d75307`.  835 checks performed, 1 487 tracks and zero prohibited calls. After this build, the changes affected the order of game calls during the NPC arrangement and the preparation of archives.

The first daily check was stopped through 70 c after detection of a gap in the starting damage. In 36 855, the early lines differed from the reference by the coordinates of one rat at the portal temple and the string name of the empty queue argument. The first 530 events coincided. Starting damage, transfer and change routines again go through the floor setting. The comparison saves the name `$INSTANCE_HELP` for an empty argument. Reference fields and tolerances retained.

On `10406f547` daily check-up seed 73106 passed 675 s  304 317 state strings NPC and 12 236 events coincided. `p18b-base` passed five world checks, played 325 footage of LOGO2 and returned music. `load_rewind` passed 4 from 4 checks with fresh v57 saving and restored the time and condition of the AI bridge. Mac re-passed a strict link check of both binaries. Journals are in `gothic-ai/e2e/native-v3-run/acceptance-10406f547/` on a shared repository.

Granular comparisons from the old game set are taken into account in [#1787](https://github.com/kaifaty/GothicAI/issues/1787).

## Point contracts v3

 `gothic-native-story-contract` has four scenarios for Irdorat's head and team change, NPC behaviour, inventory and spells. Each is run by a separate process. The script creates a full-time session, calls game handlers and records and downloads normally v57. Offline comparisons of the original DAT remain in import contracts.

```bash
cmake --build /absolute/build --target gothic-native-story-contract
export GOTHIC_DIR=/absolute/empty-game-settings
export JIVAT_BASE=/absolute/ready-v3-base
export JIVAT_BASE_CACHE=/absolute/case-cache
export JIVAT_VIDEOS_FINGERPRINT=''
(
  set -e
  for mode in chapter-ship npc-behavior npc-inventory spells; do
    /absolute/build/jivat/gothic-native-story-contract "--$mode" "/absolute/results/$mode"
  done
)
```

25  2026 in November, all four modes and previous contracts of Bennett and Cavalorne passed on Ryzen. Used the ready-made base `fab0e9d2b263` and an empty folder of the game. `--check-native-v3` confirmed the pure linking of the test binary.

Checked seven branches of the chapter and four crew members, saved links to NPC and items of the two owners, position and queue after loading the lesson owner of the post of the same name in a competitive transition, reaction to noise and regional crime counters. Separate scenarios restored the trader, equipment and trophies, matched the phases of spells, mana consumption, exact conscription positions and continuation of statuses.

Logs, saves and checksums are in common storage in the `gothic-ai/e2e/native-v3-contracts-1787/proof/acceptance/`.
