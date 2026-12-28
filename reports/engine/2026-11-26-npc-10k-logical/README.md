# 10k NPC in the logical world: architecture and phase 0

Date: 2026-11-26. Status: Architecture proposed, user approved phase 0 (diagnosis). Code `main` `f0954ceba`.

User’s goal: "Build an architecture to allow 10000 NPC simulation without problems; we have society, it can handle it calmly; can we simulate characters in the most simplistic world if we know they're not in the frame". Answer: Yes – out of the frame the character lives in a logical world (event schedule + graph movement + query capsule, without posture / physics / animation), the native engine owns the near zone, combat, interactions and awakenings.

## What is already (there by code and documents)

- **Society-nucleus** (`common/society/`, [docs/society-sim.md](../../../docs/society-sim.md)): world of events, not tics; loses the day 1053 NPC, parity with the engine 99,76% marks; teacher-day 370 folks <0,5 s In the game - a permanent pilot (`JIVAT_SOCIETY_PILOT_WIDE=1` + `EARLY=1`): owns standing / sitting / waiting around the map, skips the native tick and posture outside the frame further than 60 m; byte-parity; awakening by frame, approach, events, timing, release of a point; maintaining/downloading restores possession.
- **Levels and movement** ([docs/world-streaming-npc.md](../../../docs/world-streaming-npc.md)): Full/Simplified piecewise 64 m; graph motion Simplified (WayPath + WayHeights) with fallback into native physics with unconfirmed support (`npc_graph_fallback_*`); logic (`NpcLogicalState`); cadence long-range ticks (`NpcSimTick`, grid on the clock of the world); LOD out-of-frame animation with Dogon `catchUpAnimation` up to the first visible frame; sleep/waiting without collision in the distance (E3).
- **Measurement of scale** ([npc-scale](../2026-11-26-npc-scale/README.md)): 10k the average person, hero one - ~20 s / frame in the established phase; Simplified- 17,4 s (87%), graph fallback `Simplified ground`, queues for common points; memory ≥150 KB/NPC (for 10k ~1,5 GB fits in).
- **Verdict D** ([D4](../2026-11-26-society-profile/README.md)):  8 ms D negative (overhead binding 0,093 ms > saves 0,008 with ~69 sleep). **It's not against the project**: with 10k long-term savings ~17 s/frame overhead binding linear over sleeper (~0,16 μs/sleep/frame → ~1,6 ms per 10k). The same mechanism on scale is positive on 3–4 order; the only positive case of D (valley, −8,5% tics) is this scenario.

## Targeted architecture

One source of game state — `Npc`. Outside the frame and near zone, NPC belongs to the logical world:

| Subsystem | Outside the (frame logical world) | Awakening by the native engine |
|---|---|---|
| Scheduling and classes | Society-kernel: event queue, timing, reservations and point capacity | deadline, event, team, release point |
| Movement | graph: progress along the edge, profile height, without physics | obstacle, loss of support, impact, interaction, near zone |
| Conflict | request capsule (reach, detection) | precise hit, fight, reaction livingBody/Ragdoll |
| Pose and animation | pass-through; clock of world | frame/shadow/bone reader → catch up to the first display |

Native engine owns: hero and near zone (Full), combat, pursuit, mobsi transitions, everything visible. Awakening contracts have already been proven in Society pilots and LOD; lacks **garment** (today the pilot owns the standing/seated, and the bench crowd is all going) and **scale** (queue for points leads the core, not frame-by-frame native repeated attempts).

## Phase

| Phase | What | Acceptance | Budget |
|---|---|---|---|
| **0. Diagnostics** | (a) Society- Stand on 10k:unloading `society export` after `npcscale 10000`,  `gothic-society-day` (policy routine) measured wall vs. 1053. (b) Decomposition ~20 s/frame 10k zonewise frameprofile (`society-npc-scale.bench`, build-up FRAME_PROFILE=On by the name of the script) | numbers: test bench holds 10k (Yes/no, wall); share of fallback movement, armor / queues, perception, sorting in the price of the frame → the choice of the first lever | 1  dev-ubuntu ~20 mins + light Mac runs (export, test bench) |
| **1+2. Event ownership of the entire distant population** | expand permanent Society ownership to those coming and waiting in queues; armour/capacity drives core; graph motion holds the support abstractly (confirmation upon awakening), physics only in the near zone / combat / strike | npcscale 10k ≤33 ms/frame (real time); daily parity; awakening contracts (frame, strike, command, term, release point, loss of support); town-couple; overhead pendant 10k | separate batch (by user decision after phase 0) |
| **3. Memory (if 100k+)** | parsing ≥150 KB/NPC; reset posture/animation in Society -savvy people with recovery upon awakening | for 10k don't | decidedly |

##  0 phase: method

- New bench command `society export <name>` (tools): `SocietyExport::build(w)` writes v3 c the output folder is the same upload as the `--society-export` runner, but the living world with 10k NPC. It is also necessary for future Society A/B on scale (pilot checks list NPC).
- Scenario `scripts/bench/society-npc-scale.bench` (`# @headless`, the name gives the assembly with FRAME_PROFILE=ON `ryzen.sh`): hero One in the Valley, `npcscale stats start`, `npcscale 10000`, `wait 1500` (~45 frames of the established phase), `npcscale stats end`, `society export world.json`. `bench.sh` this scenario includes `JIVAT_FRAME_PROFILE` for this scenario.
- Mac: export 1053 (`gothic-body-runner --society-export`) and 10k (short version of the script)  `gothic-society-day --world … --out …` (policy routine) on both unloads – wall days. The test bench is light, counted as Mac.
-  frameprofile.csv parsing: `NpcFullTick/NpcSimplifiedTick`, `NpcPreTick`, `NpcSort`, `NpcPolicy`, `NpcPerception`, `CollisionZones`, `InteractiveTick`, `TriggersTick`, `Physics`, `WorldLogic` – share in the price of the frame;  `NpcSimplifiedNative` (native path instead of graph) and `npc_graph_fallback_*`  stats.

## Phase journal 0

- 2026-11-26, booth Society (Mac, policy routine, seed 0):  1053 NPC ( `--society-export`, 7,3) c – day **2,32 ms**, 8890 events;  11 053 NPC (`npcscale 10000` + `society export`,  Mac) spacious day - **310,74 ms**, 120 058 events, 12 914 search paths (6478), ~490 thousand events/s. The price of the event increased ~10× against 1053 (queues for seats, search for a way), but absolutely cheap: **day-night 10k lives = 0,31 with**. Extrapolation to 1M: ~11 million events → ~23–30 s / day. For comparison: the engine on 10k ~20 frame → day ≈ 2,62 million frames × 20 s ≈ 600 days wall.  ~1,7 mlnx gap – the wall is not in the logic of simulation, but in the native frame-by-frame execution.
- Artifacts: `/Users/kaifat/.local/share/gothic-ai-main/npc-10k-logical-bench/` (`export-1053/world.json`, `export-10k/world-10k.json`, `stand-1053/`, `stand-10k/` – journals of the day and the day `stand-summary.txt`; `zones-10k/` — frameprofile.csv, stats, discharge, logs). Marks CSV test bench (425 MB) removed as recoverable: `gothic-society-day --world <выгрузка> --out <папка>` recreates for 0,3 s
- 2026-11-26, price range (dev-ubuntu, `society-npc-scale`, build FRAME_PROFILE=ON, 46 personnel 971 s wall, exit 0; the first entry fell on `-Werror=sign-compare` in `societyexport.cpp:344` – the file moved from the runner to the library with strict flags, editing the caste `int32_t(GIL_*)`):

| Zone | ms/frame | Share |
|---|---:|---:|
| world_logic | 20 886 | ~100% |
| — npc_simplified_tick | 18 191 | 87% |
| — npc_full_tick | 2 687 | 13% |
| parallel_animation (pose) | 7,0 | <0,1% |
| npc_policy | 6,7 | <0,1% |
| physics (step Jolt) | 1,4 | <0,1% |
| npc_animation_catchup | 1,8 | <0,1% |
| npc_pre_tick / interactive_tick / world_misc | 0,4 / 0,4 / 0,3 | <0,1% |

Counters per frame: `npc_simplified_ticked` 9085 (all, cadence does not postpone anyone at this step) `npc_simplified_native` **3256 (36% home-way)**, `npc_full` 1750, `npc_anim_deferred` 9318 (almost all postures on pause), `npc_native_combat_ticks` ~482. Delta stats Outside the Window: `npc_graph_fallback_ground` 3090 Events `npc_graph_fallback_ticks` 129 750 cumulatively; life: SMALLTALK 4056, STAND_GUARDING 2056, SIT_CHAIR 2007, COOK_STOVE 2006.

**Phase withdrawal 0.** The price of the frame is entirely `Npc::tick` (movement + routine / armor + perception inside the tick), not the step of physics and not postures: existing LOD postures and body parking work (7 ms poses, Jolt 1,4 ms poses on the scenic floor 11k NPC). 36% the distant ones go their native physical way (fallback) but also the graphs are far away ~MS to tick due to time-lapse checks of routine / queues. Society-the kernel loses the same lives for 0,31 per day → **decisive lever - 2 phase: event ownership of the entire distant population with the skip of the native tick**, not just fallback repair (1 phase would remove ~ third Simplified price, leaving ~10 s/frame). The phase order is specified: the 1 phase (confirmation of the support of a graph without fallback) becomes a subtask of the 2 phase awakening contracts, a separate batch does not go. Full- 1750 NPC in the ring of pieces of the hero (~200 m) - secondary price 2,7 s; the narrowing of the ring changes the visible behavior and is not included in the project.

## Limitations

- Cheap - Meaningful 10k content-based ~1000 NPC queue up; architecture makes simulations cheap, "life" 10k it requires content scaling (a separate task).
- Urban 8 ms project does not cure (D verdict in force): near active Full-tier native. The goal is a margin of scale.
- Invisibility by construction: simplification only outside the frame, the pose catches up to the first visible frame; visible LOD (N4) remains rejected.
- Unloading 10k for the test environment: spawn out waynet it gives the same position as in the bench; the test bench simulates routines according to its rules (graph, capacity) - its price does not include native binding.
