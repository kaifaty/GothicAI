# Gothic II without Daedalus in the regular game

This report describes the transition of `Gothic2Notr` and `gothic-body-runner` staff to a native profile. Support for DAT modes and previous saves completed next stage. [Current transition](legacy-cutover-plan.md).

## Census of entrances

The source tree — `733c85bfc`. Khorinis’ daily check, hero’s cold action chain, and window check menus and downloads already gave zero instructions on the relevant scripts. The census below also includes reading instructions without executing them and using VM as a storage facility.

| Input | The current path | Work for full-time assembly |
| --- | --- | --- |
| Launch of the session, language, menu | [Creation of a session](../../../Jivat/common/game/gamescript_items.cpp), [baseline](../../../Jivat/common/game/definitions/basescripts.cpp), [menu](../../../Jivat/common/ui/menuroot.cpp) | Select profile and directories on verified metadata, create a game state without a program |
| First Entry, Chapters, Triggers, and the Changing World | [Placement](../../../Jivat/common/game/gamescript_placement.cpp), [runtime](../../../Jivat/common/game/placementdefinitionruntime.cpp) | Import all remaining tables and roots, remove the parsing of instructions when downloading |
| NPC, perception, routines, combat, distant bodies | [State Manager](../../../Jivat/common/game/gamescript.cpp#L1121), [routine](../../../Jivat/common/game/routinedefinitionruntime.cpp), [constructor](../../../Jivat/common/game/npcdefinitionruntime.cpp) | Transfer the appeals to the symbols to the state of the engine, check all realistically achievable standard phases and assistants |
| Dialogues, embedded options, interactive objects | [StoryGraph](../../../Jivat/common/game/gamescript_programs.cpp), [dialogue-maker](../../../Jivat/common/game/gamescript_records.cpp), [interactant](../../../Jivat/common/world/objects/interactive.cpp) | Download ready-made programs and descriptions, check the chain before the first effect |
| Hero, objects, magic, keys | [Objects and magic](../../../Jivat/common/game/gamescript.cpp#L1180), [rules](../../../Jivat/common/game/gamescript_itemroutines.cpp) | Remove the remaining game rules and state from VM, check the order of write-offs and issues |
| Recording and downloading | [Loading order](../../../Jivat/common/game/gamesession.cpp#L213), [symbolism](../../../Jivat/common/game/ownsymbols.h) | Save ID and previous records, restore links after the world, re-tether the hero |
| AI Bridge and Story Tools | [Bridge](../../../Jivat/ai_bridge), [performer](../../../Jivat/ai_bridge/storygraph) | Separate import and interpretation of the graph, connect the bridge to the same state and engine calls |
| Camera, sound, music, particles, VFX, tactics | [Finished catalogues](../../../docs/asset-migration.md#how-it-works-now) | Make staff records mandatory, make spare VM downloaders in the compatibility assembly |
|  spawn debugging and arbitrary DAT calls | `ITEMHOSHI`, interactive teams and diagnostic branches | The Old Way in Compatibility Assembly |

## Working arrangements

1. Census, strict observer, records without reference to the packaged `MENU.DAT`.
2. Typed state and old preservation format. The first through count - Lares, `DIA_ADDON_LARES_PATCH_INFO` → `B_GIVEINVITEMS`. Comparison with the original VM includes ornamentation, notifications, and three stored values of different types.
3. The remaining entry points, ready-made programs and chapter data, a single performer for a regular story and an AI bridge.
4. Two game binary without VM link and a staff base without executable program records. Launcher switches after checking both artifacts. The old set remains a way of rollback.

## Implementation and verification

- The staff menu selects a catalogue by metadata. The converter prepares 11 798 programs for StoryGraph, 4 139 dialog definitions and 37 line bindings by default to 147 themes. All unique dialogue roots, 260 object handlers, 46 interactive object states and 61 triggers have the completeness of the call chain checked. The server reads the finished graph from the verified manifest of the base.
- The import includes the placement of the heads of Khorinis, the Rudnikov Valley and Yarkendar, the three initial groups of Irdorat, regional premises, the rules of 50 merchants, 123 issuing trophies and 206 appeals to the magazine. For missing records of old databases, compatibility is valid.
- `placement.json` v7 contains 90 placements for 39 triggers. The order of inserts in 35 triggers coincided with the original VM, the operands of the other four are verified with the original program. The catalog is loaded with an empty bytecode. Old bases perform the original functions of triggers.
-  `game/daedalus` and `game/symbols` formats serve a typed codec. The engine stores the values of the transfer of objects, five saved throws and dynamic wholes `DIR_*`. The previous symbols refer to the same meanings.  `SaveArchive` validated the order and ID 201 dynamic variable when writing with the NPC template and loading into a new session.
- `StoryGraphRuntime` reads the finished graph and executes it through a typed interface without objects VM. The server reads the prepared graph from the verified database without executable programs. The `program-symbols` projection reproduces all the fields and order of the 74 648 characters and contains a 0 byte of instructions. Test profile does not update active base index.
- The controller and error handler are placed in a separate linking object. Build with `JIVAT_LEGACY_DAEDALUS=OFF` uses character state, native handlers and ready-made data. Checking the linkage of two Linux-binary `a5a3c16fe` found 0 archive Daedalus, 0 objects VM and 0 characters. The offline converter of the same assembly passed `--self-test`.

First accurate shot `5c2548aaa` fresh-import Ryzen borrowed 8 min 53 s SHA-256 the graph catalogue coincided with independent local reconciliation. Full `gothic-placed-items-contract` passed 8 min 53 s Lares’s dialogue performed the prepared transmission of the ornament without executing instructions and restored the transmission parameters after the usual download. The journals are in a shared repository in `gothic-ai/native-game-runtime/`.

In the same image, `gothic-basecontent-contract` passed 3 min 00 with `gothic-npc-day-contract` performing 89 checks. `hero-script-probe` completed 11 with a rigorous audit included and past game checks of the map, treatment and exchange with Halvor. The run contained 6,034 from game time. The installed catalog contains `MENU_MAIN`, total 14 screens and 273 element, as well as verified sections of tactics, camera, sound, music, particles and visual effects.

On `a5a3c16fe`, the second fresh import, including rollers, ended beyond 11 min 21 s. In the main database with the `309f56cad534329f…` print, the 0 of executable records and the 1 index file remained `programs/programs.json`. Native `gothic-placed-items-contract` over 12,7 c checked the ornament and stored variables of Lares, 2 331 placed object and restore the exact posture of the subject with `zenId=2839`. Window `programs` passed 21 from the 21. A regular launcher opened the visible `MENU_MAIN` and gave the game a native base selected by the converter. The mode used to check the menu `--llm off`. The launcher now transfers it to the server for the existing parameter `--smoke`.

Daily run `a5a3c16fe` on `dev-ubuntu` borrowed 9 min 43 loaded. Seed 73106, fresh `NEWWORLD`, general generator, 289 samples. All 304 317 state strings and 12 236 events coincided with archival control `3d6ab7ced`. Strict verification confirmed 100% matching orders, states, coordinates, health and inventory 1 052 NPC without a hero. The sample registered 0 instructions, the process was started without a window, video device and audio device. Reconciliation archive — `gothic-ai/native-game-runtime/day-73106-a5a3c16fe/`.

Both link checks were done on macOS and Linux for the shot `cf8df3e53`.  `content-convert --self-test` test passed on Linux.  Linux Control Build with `JIVAT_LEGACY_DAEDALUS=ON` contains a Manager in both binary. Platform "island" passed the route under `strace`, four transitions between the chunks and 1 486 track checks without access to game resources.

First `p18b-base` on `a5a3c16fe` passed Khorinis, Yarkendar and Rudnikov Valley. Upon entering the Irdorat Palaces, a strict audit stopped `B_CHECKLOG` due to the fact that the delayed production of NPC disabled the native journal. `load_rewind` he picked up a save from October, recorded a new slot and downloaded it. When checking death notice, bridge called `B_GETCURRENTABSOLUTIONLEVEL` across common old path. In a non-dispatch build, log check is now available inside a head change, and the bridge pre-selects the current native handler. According to the agreed repeat on `cf8df3e53`, the `p18b-base` route for 47 with passed all four worlds, the reverse transition to Khorinis and 325 frames `LOGO2`. Census recorded 0 readings of source files and 0 downloads of programs. `load_rewind`  4 passed 4 checks with old and new saves. Play time rolled back to 30,014 s, server restored NPC views and world state, bridge received death notice NPC. Archives - `p18b-base-cf8df3e53/` and `load_rewind-cf8df3e53/`.

On `86101eece`, learning through an AI bridge uses full-time native handlers or trained StoryGraph. For five rules from the catalog, the signatures, the order of arguments and the completeness of the enclosed calls are checked. Synthetic contract performed 93 checks, including transferring arguments to prepared graph without dispatcher. There was no game check of these five actions.

## Acceptance

Two imports by 15 minutes, two contracts of items by 12 minutes, base contracts and days by 4 minutes. One short windowless hero script up to the minute and one game day on seed 73106 to 20 minutes with verification against the archival standard. Window checks: `programs`, `load_rewind`, `p18b-base` over 4 minutes and normal menu start up to 2 minutes. The assembly and waiting of the queue are considered separately.

Results are based on two independent reviews. Linking maps show the absence of VM objects, and exact full-time binarys are loaded with a valid base without programs, undergo story checks, changing worlds and old and new saves.

## Base game checks v3

Scripts use a proven v3 base of the same directory as the build. `day_base`  `ryzen_base` sets its absolute path to dev-ubuntu and Ryzen. `day_cache`  `ryzen_cache` – individual task caches on these machines. To check the video, put the finished part of `videos/<отпечаток>` in `ryzen_cache` in advance and specify its fingerprint in the video `videos_fingerprint`. Both test benchs use a settings folder with two INI. It's not `Data` and `_work`.

One day of Khorinis takes up to 20 minutes without a window. Controlling `a5a3c16fe` lie `/mnt/shared/gothic-ai/native-game-runtime/day-73106-a5a3c16fe` (on Mac — `/Volumes/shared/gothic-ai/…`). The tables are the same as the `3d6ab7ced` control of the `npc-fight-tactics/day-final-verified`. Take the archive script with seed 73106 and `npcday 1440 5 shared probe`.

```bash
baseline=/Volumes/shared/gothic-ai/native-game-runtime/day-73106-a5a3c16fe
out="$PWD/.bench-out/native-v3-checks"

JIVAT_BASE="$day_base" JIVAT_BASE_CACHE="$day_cache" JIVAT_BASE_STORE= \
  JIVAT_VIDEOS_FINGERPRINT= JIVAT_NPC_SIM_TIER=auto BENCH_HOST=dev-ubuntu \
  RYZEN_BENCH_CLASS=batch TIMEOUT=1200 RYZEN_MAX=20m \
  scripts/bench.sh "$baseline/npc-day-parity.bench" "$out/day"

cmp "$baseline/npc-day.csv" "$out/day/npc-day.csv"
cmp "$baseline/npc-day-events.csv" "$out/day/npc-day-events.csv"
python3 scripts/npc_day_parity.py "$baseline" "$out/day" \
  --tolerances scripts/bench/npc-day-parity.tolerances.json \
  --out "$out/day/parity.md" --json "$out/day/parity.json"
```

Two window launches on Ryzen take up to four minutes each. `p18b-base` checks four transitions, five checks of the current world, music and video `LOGO2`. `load_rewind` starts a new game, creates a v57 save and checks for clock rollback and recovery of AI bridge events. We warm up the assembly before the submission of window applications, since the `RYZEN_MAX` restriction also applies to the preparation of the product.

```bash
JIVAT_BASE="$ryzen_base" JIVAT_BASE_CACHE="$ryzen_cache" JIVAT_BASE_STORE= \
  JIVAT_VIDEOS_FINGERPRINT="$videos_fingerprint" WORLD=NEWWORLD.ZEN MUSIC=1 \
  BENCH_HOST=ryzen TIMEOUT=225 RYZEN_MAX=4m scripts/bench.sh p18b-base "$out/p18b"

JIVAT_BASE="$ryzen_base" JIVAT_BASE_CACHE="$ryzen_cache" JIVAT_BASE_STORE= \
  JIVAT_VIDEOS_FINGERPRINT= SCENARIO=load_rewind SAVE= LLM=off ASR=fake TTS=fake \
  LOG_DIR="$out/load_rewind" TIMEOUT=225 RYZEN_MAX=4m scripts/ryzen.sh e2e
```

Transitions and loads in the previous native profile are recorded in `/mnt/shared/gothic-ai/native-game-runtime/p18b-base-cf8df3e53` and `load_rewind-cf8df3e53` near the. For a new result, write SHA builds, base print, exit codes and logs of each check.
