# Deposit of ore to Bennett without full symbol table

Pilot for the verified "Night of the Raven". The `DIA_BENNET_BRINGORE` display condition and response work through the prepared StoryGraph and engine state. Issuing instructions, other dialogues and loading the world continue to use the current path. The format of the saves remains compatible. The basis is `main` on `192e87c98` and [transfer Daedalus](README.md).

## What does the original branch do

The chain is checked by ready-made `story-programs.json`, `storygraph/story.json`, `symbols.json` and `dialog-infos.json` from the base with a fingerprint `309f56cad534329f…`. The program has been verified SHA `a1918ecb7239b6f48cb98dda5e6ff7eb7ab8099085b3d7adec603c1431de641c`.

| Recording | Value |
| --- | --- |
| NPC | `SLD_809_BENNET`, ID 11668 |
| Dialogue | `DIA_BENNET_BRINGORE`, ID 23822,  9 order, single, ordinary |
| Conditions | `DIA_BENNET_BRINGORE_CONDITION`, ID 23823. Instruction in `LOG_RUNNING` (1) state, the hero has at least one 5 `ITMI_NUGGET` |
| Action | `DIA_BENNET_BRINGORE_INFO`, ID 23824. Two lines, transmission 5 bennett, two more lines, return 2 one by one hero, then `LOG_SUCCESS` (2) |

The result for inventory - the hero on 3 has less ore units, Bennett has more on 3. Effects are limited to lines, transmissions and flag changes. In the quest catalog of this variable `topics=[]`. The only nested assistant is `B_GIVEINVITEMS`, called twice.  `DIA_BENNET_WANNASMITHORE` is not a pilot's order. She can still record the condition `LOG_RUNNING`.

## Transfer

1. **Gather links when setting up a session.** For SHA, take from existing C_INFO directories, both StoryGraph, ID NPC and ores (`ITMI_NUGGET`, 6928), subject fields, notification settings and immutable line data. Save a narrow branch record with ready ID and proven dependencies. For the pilot, the current database files and their manifest are enough.
2. **Transfer the flag to the ownership of the engine.** Store `MIS_BENNET_BRINGORE` as `int32_t` in `GameScript` by once binding to the old name. The condition and answer read and change this field directly. Issuance of an order, bridge requests and `game/daedalus` codec continue to see the same value through binding. `game/quests` it retains the former ID hero pair and famous dialogue. [Binding pattern](../../../Jivat/common/game/gamescript_activities.cpp#L12) · [Conservation codec](../../../Jivat/common/game/gamescript.cpp#L648)
3. **Connect the condition and response to the regular choice of dialogue.** For this entry, after selecting a candidate for ID, use explicit references to the speaker and hero. In `dialogChoices()` and `exec()`, select a native handler before searching for a function and registering knowledge through symbols. The well-known dialogue uses ready-made ID. Keep the menu order, the line of lines and the priority of an explicit change of director. When checking zero calls, a regular dialogue with `GOTHIC_AI=0`. When the bridge is switched on, compatible filters, substitutions and selection notifications remain at their boundary. [Entry into dialogue](../../../Jivat/common/game/gamescript.cpp#L825) · [Performer template](../../../Jivat/common/game/gamescript_preparedprograms.cpp#L37)
4. **Perform both transmissions through a typed host.** Use `NativeInterpreter`, explicit `Npc&` for `SELF` and `OTHER`, `AI_OUTPUT` queue with current sequence number and common algorithm `InventoryTransfer`. Allow two consecutive calls with finished ID ore. For an empty stack, add an instance from a prepared `ITMI_NUGGET` record with the same ID and fields as the staff designer. For a filled stack, use the previous merger. Leave the general factory of objects for the rest of the ways. Save both transmission notifications and compatibility data of `GIVER`, `TAKER`, `ITEM` and `InventoryTransfer::Variables`. Prepared narrow bindings for these values are created when initialization. Before the first effect, check the presence of two programs, valid calls and prepared ore recording. Refusal to execute leaves inventory and flag unchanged. [Transfer of subject matter](../../../Jivat/common/game/gamescript_inventorytransfer.cpp#L8) · [Creating with an empty stack](../../../Jivat/common/game/inventory.cpp#L251)

The ban on accessing the full table is valid during the condition check, registration of known dialogue, execution of response and both transmissions, including the creation of empty stacks. Initial binding assembly, loading world and saving use the current full state. In the contract build for Linux, search by name, index and address is intercepted in both overloads. Positive testing calls all six paths and confirms that each is prohibited. The host receives links to members, flag, finished fields and anchors. The host does not have access to `DaedalusScript`, `DaedalusVm` or character listing. Zero Daedalus instructions are fixed separately.

## Conservation and acceptance

**Entrance A, historic save.** Unmodified v55 archive from [`load_rewind`](README.md), `native-game-runtime/load_rewind-cf8df3e53/run/save_slot_1.sav` on shared storage. SHA-256 `c2852f4c009f23225e1c9c70f564ca36b4c12e8220736d1c72a1dbfce8d3372f`. Checked by reading the archive.  `NEWWORLD` world, head of 1, Bennett present, `MIS_BENNET_BRINGORE=0`, `game/daedalus` section is, `game/symbols` missing. Download the original bytes via `GameSession(Serialize&)` and check for world, flag and no offer to surrender. Use the source file only for reading.

** B entry, save of the previous active-order scheme.** On the pre-pilot game part of `192e87c98` in the `JIVAT_LEGACY_DAEDALUS=ON` profile download a copy of A. Fixture sets the hero `GIL_SLD`, the talent of the blacksmith and exactly 5 units of ore through the staff inventory. Start an order with a regular `DIA_BENNET_WANNASMITHORE` and check `MIS_BENNET_BRINGORE=1`. Remove the ore from Bennett with a regular inventory operation for the case of empty stacks. Save via `GameSession::save` to a separate slot. This fixed preparation creates a save with an old game build and gives a non-zero string to check the bootloader. Entrance A is stored by by byte.  B entry is written by a staff serializer. To launch, you can transfer to the pre-pilot revision only the test fixture of preparation and reconciliation, saving the game code of the standard.

| Verification | Expected output |
| --- | --- |
| Original VM on the copy B | Run the condition and response in `GOTHIC_AI_STORYEXEC=0` and `JIVAT_ACTIVITY_RECORDS=0`. The positive track must confirm the execution of both initial calls `B_GIVEINVITEMS`. Keep the order of lines, notifications, inventory changes and flag as a reference |
| Native assembly on the same B | Upload the file through the ordinary reader, see `LOG_RUNNING` in the typed field and select the answer in the standard way. Check intermediate amounts `0 / 5` after the first transfer and the result `2 / 3` for the hero and Bennett, the same order of effects and `LOG_SUCCESS`. Both issues go through the creation of an empty stack. Within the 0 boundary of table and 0 instructions |
| Stack fusion | In the case of the same contract, the hero begins with 6 ones, Bennett with 1. Contrast `1 / 6` after the first transfer and `3 / 4` at the end. Check the preservation of the characteristics of filled stacks when replenishing |
| Post-delivery retention | Create a new slot, destroy the session and download it.  `LOG_SUCCESS` restored, ore quantity, known dialog and transmission links. Re-check menu hides offer, number and notification queue are saved |
| Condition and priorities | The contract checks the `0/1/2` flag, the amount of `4/5`, the ID dialog mismatch and the failure to effect without the dependence. Separate inspection confirms priority of explicit director switch |

Add a sighting to an existing [`gothic-placed-items-contract`](../../../Jivat/tests/placed_items_contract.cpp#L3818) with a clear path to the unchanged file A and the task work folder. One windowless run of a compatible profile for B and benchmark preparation, one windowless run of a full-time profile for a contract and a reboot. The reference uses a ready-made full base with the same SHA program, the staff profile - a ready-made base without a bytecode. Up to 12 minutes Ryzen profile via `gq`. One full-time `load_rewind` on the same copy of A, up to 4 minutes of the Ryzen window, separately checks the normal input and download through the game. The matching of the branch is performed by the contract. Budget for fresh imports and daily runs — 0.  CI uses `scripts/check.py plan/run`, `tests` verification and previous linking checks for standard targets if dependency composition changes.

## Result

2026-11-24.  `192e87c98` pre-pilot game and `bb3b1fb8e` staff build downloaded the same historic save v55. The pre-pilot game launched the original order and recorded a save B with the `LOG_RUNNING`. Both builds checked the change on B bytes with SHA-256 `a417357927685f7ee60104a3aaff9be92046557f0c52ec5d9b0cd034ec782c9d`.

| Chance | Hero/Bennet after the broadcast 5 | After 2 return and after download | Staff profile |
| --- | --- | --- | --- |
| Creating empty stacks | 0 / 5 | 2 / 3 | 0 table references, 0 instructions |
| Stack fusion | 1 / 6 | 3 / 4 | 0 table references, 0 instructions |

The tracks of both assemblies coincided by byte, including four lines, two notifications and transmission links. After downloading, `LOG_SUCCESS`, inventory and dialogue knowledge were restored. The change line was no longer shown. Checks of the threshold of ore, ID and substitution of the director passed. Absent dependency left the old inventory, flag, queue and fame of dialogue. This check revealed an outdated linking object in the first incremental run. For the final run, SHA of the source codes were checked and dependent goals were reassembled.

A typical `load_rewind` window on the same original save passed 4 from 4 checks.  Linux link check confirmed the absence of Daedalus interpreter in `Gothic2Notr` and `gothic-body-runner`. There were no fresh imports or daily runs.

Journals on a shared repository under `gothic-ai/bennet-quest/`. The benchmark is in `legacy/contract-control/`, the final contract in `native/contract-exact-bb3b1fb8e/`, the script with a window in the `load-rewind-bb3b1fb8e/`. SHA-256 coincidental — `2b68c253a101ea2befa6863acd3e555af445b9b058ea617e4b71e0adb10a5f7b`.
