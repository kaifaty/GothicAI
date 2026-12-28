# How much does a render in e2e cost on Ryzen

Date: 19 October 2026. Sources: `bf0a2e6d743f1537836848f03ec7b251228974c7`. Engine, server, scripts and queues did not change. The result is measurements and code census.

## 1. Measurement

**Partial result: two conventional `stages` and one with a limit passed through the 7/7.** Limit 30 FPS cut-off CPU play **2,34 kernel- 0,99  (−57,8%)**, GPU maps **27,7 up to 21,7%**. It is a comparison of two ordinary and one limited `stages`; repeat the limit is still needed. On instructions to complete the move, the second restricted `stages` is cancelled before admission; `crimes` no limit was set, the condition of two successful 7/7 not yet completed. Below are the main runs separately. Fights have not been repeated: the previous two falls on the retaliatory strike for 3 s - known instability, their data loads are preserved ([failures.json](failures.json)).

### Conditions

Ryzen 3950X, RTX 3080 10 GiB, NVIDIA 615.71.09;  **640×360**, RelWithDebInfo, ray query/meshlets/GI/AA window included. `BENCH_CLASS=quiet RYZEN_DISPLAY_EXCLUSIVE=1 JIVAT_FPS_LOG=1 SCENARIO=<имя> LLM=fake TIMEOUT=600 scripts/ryzen.sh e2e`. All measurement applications were passed through a common gq, without OOM and intersections with other applications ([queue-runs.json](queue-runs.json)).

 `stages`, `crimes` and runner have one `save_slot_1.sav`, the world `NEWWORLD.ZEN`; SHA-256 and settings — [environment.json](environment.json). Fights are a regular new game. In limited **before the game** launches, only local `Gothic.ini`: `[ENGINE] zMaxFps=30`; the total `SystemPack.ini` already had `FPS_Limit=0` ([settings and results](followup-runs.json)). Engine, server, scripts and queues did not change.

[sample.py](sample.py) reads the CPU/RSS process once per second and `/proc/<pid>/task/*/{stat,comm}`. **1  = 1 CPU-second/second core**. CPU/GPU averaged after the first download of the world, including subsequent downloads; RSS/VRAM — life-span. Server – the main `gothic-ai`, without auxiliary fake TTS/launcher. Raw intervals — [process.csv](process.csv), [threads.csv](threads.csv); calculation — [summary.json](summary.json).

`nvidia-smi pmon -s um -d 1` grant SM/VRAM **process**; `--query-gpu` — loading the entire map with the desktop. `-`  pmon is saved as a pass, not a zero; average SM - only according to known calculations, the coverage is shown. Two initial pilots `stages-1/2` they had an observer error and did not SM/VRAM; they are stored in raw materials, full repeats are used below. FPS — time/frames of full 10-second log windows, **in short stages, this includes downloading**.

### CPU, GPU memory

CPU and RSS: **game/server**. SM: average, in brackets known counts / all intervals after loading.

| Run | CPU, nucleus | FPS den | GPU map, % | SM game, % | VRAM games, MiB | RSS, MiB |
|---|---:|---:|---:|---:|---:|---:|
| stages-normal-1 | 2,34 / 0,16 | 68,08 | 28,9 | 22,4 (7/9) | 973 | 1757 / 237 |
| stages-normal-2 | 2,34 / 0,15 | 66,70 | 26,4 | 10,0 (7/9) | 845 | 1763 / 238 |
| stages-cap30-1 | 0,99 / 0,12 | 26,59 | 21,7 | 15,2 (4/10) | 973 | 1747 / 236 |
| crimes-1 | 0,58 / 0,04 | 21,73 | 16,7 | 16,1 (35/103) | 1223 | 3382 / 245 |
| crimes-2 | 1,74 / 0,09 | 68,44 | 19,5 | 16,4 (33/42) | 1223 | 3297 / 242 |
| fight_reactions_bandits-1 | 2,86 / 0,08 | 100,62 | 28,1 | 17,6 (21/21) | 845 | 1412 / 239 |
| fight_reactions_bandits-2 | 2,88 / 0,13 | 102,49 | 26,1 | 16,7 (19/21) | 845 | 1423 / 238 |
| runner realtime idle 60 s | 1,00 / — | — | 11,2 | 0, no context | 0 | 549 / — |

U `crimes-1` six full windows (61,5) c gave 0,95–0,99 FPS; cause not established. Therefore, its average CPU is not considered the normal cost of the render. On the FPS ≥30 windows, the game occupied the 1,73 core in the first `crimes` and 1,80 in the second. Raw data from this release is retained.  runner GPU cards have a desktop background; there is no context and no VRAM.

### Download and result

Countdown - the birth of the process `/proc` starttime; log tags were observed every ≈50 ms ([markers.jsonl](markers.jsonl)). `Мир` — first `onWorldLoaded`: `[ai] session … (load/new_game)` ([aibridge.cpp:634](../../../Jivat/ai_bridge/aibridge.cpp#L634), [696](../../../Jivat/ai_bridge/aibridge.cpp#L696)). `TCP` — `game connected from` server; `мост` — `[ai] connected to` when processing Open in a game tick ([546](../../../Jivat/ai_bridge/aibridge.cpp#L546)). Socket opens before the world's readiness. Application does not include waiting, upload and assembly.

| Run | Peace, S | TCP, with | Bridge, with | Application, with | Result |
|---|---:|---:|---:|---:|---|
| stages-normal-1 | 4,85 | 0,50 | 4,95 | 18,1 | 7/7, code 0 |
| stages-normal-2 | 5,26 | 0,50 | 5,32 | 18,9 | 7/7, code 0 |
| stages-cap30-1 | 5,15 | 0,49 | 5,20 | 19,1 | 7/7, code 0 |
| crimes-1 | 4,78 | 0,43 | 4,83 | 114,4 | 28/28, code 0 |
| crimes-2 | 4,76 | 0,47 | 4,86 | 51,2 | 28/28, code 0 |
| fight_reactions_bandits-1 | 5,93 | 0,50 | 5,98 | 32,2 | 5/6, code 1 |
| fight_reactions_bandits-2 | 5,88 | 0,48 | 5,93 | 31,3 | 5/6, code 1 |
| baseline-1 | 4,47 | — | — | 65,1 | code 0 |

Runner: `--mode realtime --stdio`, same save, hero without input, [idle.bench](idle.bench) — `wait 60000` and `quit`. **60,033 simulated 60,020 with**, maximum backlog of 234 ms; Device/window/audio device not created ([baseline-1-result.json](baseline-1-result.json), [run_baseline.py](run_baseline.py)). Full start 4,47 s; `reset_wall_ms=4324` it does not include initialization.

### Flows and savings

 CPU cores after first boot. Mainstream — TID=PID; `Workers [0..15]` — engine-pool, `Worker 1..30` — Jolt ([JobSystemThreadPool.cpp:300](../../../Jivat/lib/JoltPhysics/Jolt/Core/JobSystemThreadPool.cpp#L300)). All names /TID in raw materials and [threads-summary.csv](threads-summary.csv).

| Run | Mainstream | Workers [0.15] | Jolt Worker 1.30 | Loading | Other/residue |
|---|---:|---:|---:|---:|---:|
| stages-normal-1 | 0,76 | 1,15 | 0,01 | 0,22 | 0,20 |
| stages-normal-2 | 0,76 | 1,17 | 0,01 | 0,21 | 0,19 |
| stages-cap30-1 | 0,37 | 0,25 | 0,01 | 0,18 | 0,18 |
| crimes-1 | 0,19 | 0,13 | 0,00 | 0,13 | 0,13 |
| crimes-2 | 0,63 | 0,50 | 0,00 | 0,35 | 0,27 |
| fight_reactions_bandits-1 | 0,93 | 1,69 | 0,17 | 0,03 | 0,03 |
| fight_reactions_bandits-2 | 0,94 | 1,69 | 0,18 | 0,03 | 0,04 |
| baseline-1 | 0,21 | 0,79 | 0,00 | 0,00 | 0,00 |

Average of two normal `stages` weighed interval CPU and compared with one limited run. Saving the limit: **1,35 game-core / 57,8%**; server-side **2,50 → 1,11 nucleus, −55,4%**. GPU map: **−6,0 p. / 21,6%**; Conditional averages of SM according to known calculations: **16,2 → 15,2%, −1,0 p. / 5,9%**. This is a preliminary comparison of short launches with one capped repeat, without estimating statistical error; SM it has different incomplete coverage and does not give an exact proportion of the GPU process. The indicators of the entire map include the desktop.

Idle runner  **1,00 nucleus** is versus **0,99** in limited `stages`; difference capped−runner — **-0,01 nucleus**.  `stages` runner is cheaper than normal **1,34 / 57,4%**. GPU- VRAM runner and context are equal to zero. This is **lower bound, not net proportion of CPU render**: runner has no bridge, server, dialogue and scripting, 33 step and physics on the caller stream;  Jolt creates 30 streams ([bodyrunner.cpp:336](../../../Jivat/game/bodyrunner.cpp#L336), [collisionworld.cpp:282](../../../Jivat/common/physics/collisionworld.cpp#L282)). Start of new `stages`: normal mode on average 5,06 s, limit - 5,15 s, runner — 4,47 s Cash wasn't cleaned; one capped repeat is not enough to output load time. The CPU limit has almost closed the gap with idle runner, retaining the GPU context and VRAM games.

Existing limiter takes `1000/30 = 33` ms, ceiling ≈30,3 FPS ([mainwindow.cpp:409](../../../Jivat/common/mainwindow.cpp#L409), [1389](../../../Jivat/common/mainwindow.cpp#L1389)).  5 ms `Application::sleep` is actively waiting ([application.cpp:88](../../../Jivat/lib/Tempest/Engine/system/application.cpp#L88)); capped CPU includes. The limit also changes the CPU step frequency ([mainwindow.cpp:923](../../../Jivat/common/mainwindow.cpp#L923)), so the savings cannot be attributed entirely to a GPU renderer.  30 FPS has confirmed one `stages` 7/7. We need a second `stages` and then conditional `crimes`; the stability of 30 FPS combat was not tested here.

### Pool capacity of 28 streams / 20 GiB

| Budget | Simultaneous games | Meaning of evaluation |
|---|---:|---|
| Current 4 stream/ 5 GB application, remove window | up to 4  RAM | window-slots 3; queue parameters have not changed |
| Idle runner + maximum measured main server 1,00+0,16 nucleus; 549+253 MiB |  24 by CPU, up to 25 by Q RSS | optimistic border without bridge/action; 28 SMT-flows are not equal to 28 physical cores |
| Planned headless: 2 stream / 2–2,5 GB on application | **8–10** | load-and-action; you need to confirm this headless e2e |

Code Tests were not started: the code of the project did not change.

## 2. Census of scenarios

 [map](../../../docs/README.md#tests-and-runs) 90 names with deployed `m0`–`m6`; [cap e2e.sh](../../../scripts/e2e.sh#L3) four-fold `fight_reactions_*`. Totally **94 topical**. Now unchanged runner starts **0/94 e2e**: it doesn't AiBridge. Below is the forecast after the overall bridge connection, lifecycle save/load, timers, realtime, console and separation of the UI state from drawing.

Categories correspond to brief: **1** — DialogMenu; **2** — audio; **3** — footage/video; **4** — camera/render; **5** — window. `—` this means that the condition being tested does not need a dependency, not the absence of such code throughout the game. `N` — native/SVM or text-based speech with duration: the runner quiet path is already there. `PCM` — need a quiet streaming sound consumer; `real` — check-out. `CPU` — you need a camera/geometry/focus on CPU, GPU. `inject`, PTT/debug, WAV  bench means a program command or file: **OS-keyboard, mouse and microphone are not required**. `opt` — recording is required only with additional mode of demonstration / recording.

 **B** – enough common adapters; **D** —  DialogMenu without drawing; **Z** — quietly PCM; **And** — separate-checking of real sound; **V** — save video/render. `programs` requires both a menu and PCM, counted once in D. `?` — **I'm not sure**, reason is given in the line.

| Scenario | 1 menu | 2 sound | 3 staff | 4 camera | 5 input | Group | Basis in code |
|---|---|---|---|---|---|---|---|
| m0 | — | — | — | — | — | B | [basics.py:69,91](../../../server/src/gothic_ai/scenarios/basics.py#L69) |
| m1 | — | N | — | — | inject | B | [basics.py:106,118](../../../server/src/gothic_ai/scenarios/basics.py#L106) |
| m2 | — | N | — | — | inject | B | [basics.py:324,357](../../../server/src/gothic_ai/scenarios/basics.py#L324) |
| m3 | — | N | — | — | WAV | B | [basics.py:421,483](../../../server/src/gothic_ai/scenarios/basics.py#L421); WAV server-side |
| m4 | — | N | — | CPU | — | B | [basics.py:499,513](../../../server/src/gothic_ai/scenarios/basics.py#L499) |
| m5 | — | N | — | — | inject | B | [basics.py:566,632,667](../../../server/src/gothic_ai/scenarios/basics.py#L566) |
| m5b | — | N | — | — | inject | B | [basics.py:700,823,871](../../../server/src/gothic_ai/scenarios/basics.py#L700) |
| m5c | — | N | — | — | inject | B | [basics.py:911,971](../../../server/src/gothic_ai/scenarios/basics.py#L911) |
| m5e | — | N | — | CPU focus | PTT/debug | B | [basics.py:1048,1063,1089](../../../server/src/gothic_ai/scenarios/basics.py#L1048) |
| m6 | — | N | — | — | inject | B | [basics.py:1190,1195](../../../server/src/gothic_ai/scenarios/basics.py#L1190); heard_in_menu tested direct choose |
| tts | — | real | opt | — | inject | And | [basics.py:398,405,412](../../../server/src/gothic_ai/scenarios/basics.py#L398); It is a real test of the real loss |
| websocket | — | N | — | — | inject | B | [basics.py:153,157,210](../../../server/src/gothic_ai/scenarios/basics.py#L153) |
| orders | — | N | — | CPU focus | inject | B | [companions.py:1191,1202,1298](../../../server/src/gothic_ai/scenarios/companions.py#L1191) |
| companion | — | N | — | CPU focus | inject | B | [companions.py:1833,1909,1917](../../../server/src/gothic_ai/scenarios/companions.py#L1833) |
| calm | — | N | — | CPU | inject | B | [companions.py:1960,2028,2035](../../../server/src/gothic_ai/scenarios/companions.py#L1960) |
| wolf | — | N | — | CPU | inject | B | [companions.py:1621,1638](../../../server/src/gothic_ai/scenarios/companions.py#L1621); beasts.listen |
| rescue | — | N | — | CPU | inject | B | [companions.py:828,887,934,980](../../../server/src/gothic_ai/scenarios/companions.py#L828) |
| rescue_self | — | N | — | CPU | inject | B | [companions.py:828,934](../../../server/src/gothic_ai/scenarios/companions.py#L828); cli.py:1387, killer=npc |
| neural | — | N | — | — | inject | B | [companions.py:54,591,637](../../../server/src/gothic_ai/scenarios/companions.py#L54) |
| neural-companion | — | N | — | — | inject | B | [companions.py:59,591,734](../../../server/src/gothic_ai/scenarios/companions.py#L59) |
| neural-group | — | N | — | — | inject | B | [companions.py:327,430,524](../../../server/src/gothic_ai/scenarios/companions.py#L327) |
| neural-talk | — | N | — | — | inject | B | [companions.py:198,257](../../../server/src/gothic_ai/scenarios/companions.py#L198); neural_knockout.py:289 |
| neural-load | — | N | — | — | inject | B | [neural_load.py:47,231,313](../../../server/src/gothic_ai/scenarios/neural_load.py#L47) |
| see | — | N | — | CPU | inject | B | [perception.py:544,651,668](../../../server/src/gothic_ai/scenarios/perception.py#L544) |
| seen | — | N | — | CPU | inject | B | [perception.py:702,824,859](../../../server/src/gothic_ai/scenarios/perception.py#L702) |
| hearing | — | N | — | CPU | inject | B | [perception.py:335,385](../../../server/src/gothic_ai/scenarios/perception.py#L335); talk.hear, microphoneless |
| cave | — | N | — | CPU | inject | B | [perception.py:139,201,243](../../../server/src/gothic_ai/scenarios/perception.py#L139) |
| ground | — | N | — | CPU | inject | B | [perception.py:46,108,113,121](../../../server/src/gothic_ai/scenarios/perception.py#L46) |
| places | — | — | — | — | — | B | [cli.py:1704](../../../server/src/gothic_ai/cli.py#L1704); places.py:89, JSON waypoints/people |
| knows | — | N | — | — | inject | B | [perception.py:271,320](../../../server/src/gothic_ai/scenarios/perception.py#L271) |
| remembers | — | N | — | CPU | inject | B | [perception.py:417,491,506](../../../server/src/gothic_ai/scenarios/perception.py#L417) |
| trace | — | N | — | CPU aim | bench | B | [perception.py:907](../../../server/src/gothic_ai/scenarios/perception.py#L907); trace-e2e.bench:27,29,34,37 — CPU camera ray |
| broken | — | N | + | CPU | bench | V | [broken.py:69](../../../server/src/gothic_ai/scenarios/broken.py#L69); broken-e2e.bench:17,29 — two-way rec |
| day | — | PCM | — | CPU | inject | Z | [npc_life.py:1225,1488,1498](../../../server/src/gothic_ai/scenarios/npc_life.py#L1225) |
| noise | — | N | — | CPU | inject | B | [npc_life.py:1006,1153,1173](../../../server/src/gothic_ai/scenarios/npc_life.py#L1006); Physical noise, not audio device |
| initiative | — | N | — | CPU | inject/deal | B | [npc_life.py:664,665,745,772](../../../server/src/gothic_ai/scenarios/npc_life.py#L664); Checks guard for important dialogue and tags told |
| lead | — | N | — | CPU | inject/deal | B | [npc_life.py:137,145,180](../../../server/src/gothic_ai/scenarios/npc_life.py#L137) |
| meet | — | N | — | — | inject/deal | B | [npc_life.py:281,304,353](../../../server/src/gothic_ai/scenarios/npc_life.py#L281) |
| meet_missed | — | N | — | — | inject/deal | B | [npc_life.py:217,330](../../../server/src/gothic_ai/scenarios/npc_life.py#L217); cli.py:1576,1585 |
| errand | — | PCM | — | CPU | inject | Z | [npc_life.py:1632,1674,1689,1716](../../../server/src/gothic_ai/scenarios/npc_life.py#L1632) |
| errand_fork | — | PCM | — | CPU | inject | Z | [npc_life.py:1754](../../../server/src/gothic_ai/scenarios/npc_life.py#L1754); cli.py:1590 |
| errand_far | — | PCM | — | CPU | inject | Z | [npc_life.py:1718](../../../server/src/gothic_ai/scenarios/npc_life.py#L1718); Early lines voiced |
| errand_give | — | PCM | — | CPU | inject | Z | [npc_life.py:1779,1823,1843](../../../server/src/gothic_ai/scenarios/npc_life.py#L1779); TTS enabled e2e.sh:350 |
| chests | — | N | — | CPU | inject | B | [npc_life.py:371,442,455,484](../../../server/src/gothic_ai/scenarios/npc_life.py#L371) |
| chests_lobart | — | N | — | CPU | inject | B | [npc_life.py:371,442](../../../server/src/gothic_ai/scenarios/npc_life.py#L371); cli.py:1547,1551 |
| group | — | PCM | — | CPU | inject | Z | [conversation.py:161,177,188,262](../../../server/src/gothic_ai/scenarios/conversation.py#L161) |
| interject | — | PCM | — | CPU | inject | Z | [conversation.py:279,334,341,360](../../../server/src/gothic_ai/scenarios/conversation.py#L279) |
| gossip | — | PCM | — | CPU | PTT/debug | Z | [conversation.py:593,595,639,810](../../../server/src/gothic_ai/scenarios/conversation.py#L593); Waiting voice starts/played |
| gossip_demo | — | N | opt | CPU | inject | B | [conversation.py:896,904,951](../../../server/src/gothic_ai/scenarios/conversation.py#L896); External gossip.bench requires rendering |
| cards | — | — | — | — | — | B | [conversation.py:848,862](../../../server/src/gothic_ai/scenarios/conversation.py#L848) |
| deal | — | N | — | — | debug deal | B | [deals.py:89,97,102,122](../../../server/src/gothic_ai/scenarios/deals.py#L89); We need a state model ChatOverlay/deal |
| deal_demo | — | N | opt | CPU | debug deal | B | [deals.py:475,486,516](../../../server/src/gothic_ai/scenarios/deals.py#L475); External deal.bench requires rendering; model deal |
| debt | — | N | — | — | debug deal | B | [deals.py:327,334,372,376](../../../server/src/gothic_ai/scenarios/deals.py#L327); Model deal |
| contract | — | N | — | — | debug deal | B | [deals.py:216,223,242](../../../server/src/gothic_ai/scenarios/deals.py#L216); Model deal |
| haggle | — | N | — | — | debug deal | B | [deals.py:438,463](../../../server/src/gothic_ai/scenarios/deals.py#L438); Model deal |
| lie | — | N | — | CPU | inject | B | [lies.py:98,105,130](../../../server/src/gothic_ai/scenarios/lies.py#L98) |
| vlie | — | N | — | — | inject | B | [lies.py:281,336,337,369,379](../../../server/src/gothic_ai/scenarios/lies.py#L281); Direct choose |
| vgive | — | N | — | — | inject | B | [lies.py:462,482,489](../../../server/src/gothic_ai/scenarios/lies.py#L462); Scripted effects ending |
| vcheck | — | N | — | CPU | inject | B | [lies.py:529,586,599,608](../../../server/src/gothic_ai/scenarios/lies.py#L529) |
| rumor | — | N | — | — | inject | B | [lies.py:672,680,715](../../../server/src/gothic_ai/scenarios/lies.py#L672) |
| witness | — | N | — | CPU | inject | B | [lies.py:1047,1051,1108](../../../server/src/gothic_ai/scenarios/lies.py#L1047) |
| amends |? | N | — | — | inject | D? | [lies.py:861,864,867](../../../server/src/gothic_ai/scenarios/lies.py#L861); Not sure: auto important TALK, fallback choose |
| amends_deal |? | N | — | — | debug deal | D? | [lies.py:861,892,898](../../../server/src/gothic_ai/scenarios/lies.py#L861); Not sure: auto important TALK, fallback choose |
| crimes | + | N | — | CPU | debug menu | D | [crimes.py:427,431,437](../../../server/src/gothic_ai/scenarios/crimes.py#L427); The Real Pick of Pickpocketing |
| crime_react | — | N | — | CPU | inject | B | [crime_react.py:441,453](../../../server/src/gothic_ai/scenarios/crime_react.py#L441); Native SVM queued/done |
| crime_meet | + | N | — | CPU | inject | D | [crime_meet.py:578,598,621](../../../server/src/gothic_ai/scenarios/crime_meet.py#L578); Mandatory automatic TALK |
| crime_talk | — | N | — | CPU | debug deal | B | [crime_talk.py:261,324,329](../../../server/src/gothic_ai/scenarios/crime_talk.py#L261); Model deal |
| crime_law | + | N | — | — | debug menu/deal | D | [crime_law.py:222,224,233](../../../server/src/gothic_ai/scenarios/crime_law.py#L222) |
| crime_director |? | N | — | CPU | inject/deal | D? | [crime_director.py:626,648,650](../../../server/src/gothic_ai/scenarios/crime_director.py#L626); Not sure: auto important Amends, fallback choose |
| wrath | — | N | — | CPU | inject | B | [lies.py:174,178,180,213](../../../server/src/gothic_ai/scenarios/lies.py#L174); Closes the possible intro, checks for the spells/raised |
| trace_crime | — | N | — | CPU | bench/debug | B | [trace_crime.py:104,381](../../../server/src/gothic_ai/scenarios/trace_crime.py#L104); trace_crime-e2e.bench:12,16 — without rec |
| graph | — | N | — | — | inject | B | [story.py:131,139,142](../../../server/src/gothic_ai/scenarios/story.py#L131); Choose and original SayCmd |
| programs | + | PCM | — | — | debug menu | D | [story.py:238,247,344,350,360](../../../server/src/gothic_ai/scenarios/story.py#L238); You also need a quiet one PCM |
| repair | —? | N | — | — | inject | B? | [story.py:545,547,550,554,558](../../../server/src/gothic_ai/scenarios/story.py#L545); Not sure: optional native greeting |
| authored | —? | N | — | — | inject | B? | [story.py:935,937,956,988](../../../server/src/gothic_ai/scenarios/story.py#L935); Not sure: optional native greeting |
| own | — | — | — | — | inject | B | [story.py:2134,2165,2216](../../../server/src/gothic_ai/scenarios/story.py#L2134) |
| own_repair | —? | N | — | — | inject | B? | [story.py:1056,1102,1200,1306](../../../server/src/gothic_ai/scenarios/story.py#L1056); Not sure: optional native greeting |
| trigger | — | N | — | — | inject | B | [story.py:2254,2423,2438,2463](../../../server/src/gothic_ai/scenarios/story.py#L2254) |
| stages | —? | N | — | — | inject | B? | [story.py:1102,1184,1200,1306](../../../server/src/gothic_ai/scenarios/story.py#L1102); Not sure: native greeting; their own choose don't ask for a menu |
| requires | —? | N | — | — | inject | B? | [story.py:1355,1357,1483,1525,1536](../../../server/src/gothic_ai/scenarios/story.py#L1355); Not sure: optional native greeting |
| chain | — | N | — | — | inject | B | [story.py:1688,1709,1749](../../../server/src/gothic_ai/scenarios/story.py#L1688) |
| cast | — | — | — | — | inject | B | [story.py:1896,1948,1984,1993](../../../server/src/gothic_ai/scenarios/story.py#L1896) |
| person | —? | N | — | — | inject | B? | [story.py:2081,2105,2109,2119](../../../server/src/gothic_ai/scenarios/story.py#L2081); Not sure: optional native greeting |
| character | —? | N | — | — | inject | B? | [story.py:854,901](../../../server/src/gothic_ai/scenarios/story.py#L854); I'm not sure authored_quest |
| occasions | — | N | — | — | inject | B | [occasions.py:20,84,148,171](../../../server/src/gothic_ai/scenarios/occasions.py#L20) |
| questlog | + | N | — | — | debug menu | D | [questlog.py:72,79,86,91](../../../server/src/gothic_ai/scenarios/questlog.py#L72) |
| showrunner | — | N | — | — | inject | B | [showrunner.py:429](../../../server/src/gothic_ai/scenarios/showrunner.py#L429); Calling story.py:1749 |
| showrunner_live | — | N | — | — | inject | B | [showrunner.py:621](../../../server/src/gothic_ai/scenarios/showrunner.py#L621); Calling story.py:1749 |
| vanilla_line | + | N | — | — | debug menu | D | [vanilla_line.py:138,142,146,150,217](../../../server/src/gothic_ai/scenarios/vanilla_line.py#L138) |
| vanilla_line_live | + | N | — | — | debug menu | D | [vanilla_line.py:138,150,282,295](../../../server/src/gothic_ai/scenarios/vanilla_line.py#L138) |
| fight_reactions_wolf | — | PCM | — | CPU | inject | Z | [scenario_fight_reactions.py:196,399,674,705](../../../server/src/gothic_ai/scenario_fight_reactions.py#L196); TTS enabled e2e.sh:350 |
| fight_reactions_sight | — | PCM | — | CPU | inject | Z | [scenario_fight_reactions.py:498,515,569](../../../server/src/gothic_ai/scenario_fight_reactions.py#L498); Native sight rays, without render visibility |
| fight_reactions_bandits | — | PCM+N | — | CPU | inject | Z | [scenario_fight_reactions.py:188,865,879](../../../server/src/gothic_ai/scenario_fight_reactions.py#L188); Native duration, general TTS setup |
| fight_reactions_flee | — | PCM+N | — | CPU | inject | Z | [scenario_fight_reactions.py:1049,1059,1062,1071](../../../server/src/gothic_ai/scenario_fight_reactions.py#L1049); Voiced and native shout |

`Б?`: seven scenarios allow for side effects native greeting. Our own elections go directly through `choose_dialog`; without checking the state of the save, you cannot exclude automatic `AI_ProcessInfo`. `Д?`: `amends`, `amends_deal`, `crime_director` they are expected to have native TALK, but they are fallback choose. Without a menu, such a fallback can give a green result, losing the check of the planned start of the meeting. These three lines are conservatively left in D.

`tts` formally checks only `LineStarted.voiced` ([basics.py:398–414](../../../server/src/gothic_ai/scenarios/basics.py#L398));  sink will give a green result. The script is a playback test, so it is conservatively left in A.  Ryzen already uses OpenAL null-driver: physical speakers are not checked by this test. SoundDevice/mixer and lack of windows – different dependencies. `GOTHIC_TTS_RECORD=1` adds loopback and video ([e2e.sh:450](../../../scripts/e2e.sh#L450)). Quiet sink is no substitute for checking the real mix and lips from the recorded sound. `deal_demo/gossip_demo` in the staff e2e check the data; external `scripts/bench/deal.bench` and `gossip.bench` – demos with rendering. `broken` really does make two `rec` ([broken-e2e.bench:17](../../../scripts/bench/broken-e2e.bench#L17), [29](../../../scripts/bench/broken-e2e.bench#L29)). The mere presence of `JIVAT_BENCH` does not mean recording: `trace_crime` uses only barriers and physics, and `trace` is the beam of a CPU camera ([trace-e2e.bench:27](../../../scripts/bench/trace-e2e.bench#L27), [trace_crime-e2e.bench:12](../../../scripts/bench/trace_crime-e2e.bench#L12)).

### General Processors on which the Classification is based

| Path | Why You Should Not Need a Window or What to Keep |
|---|---|
| The real menu | `talk/menu/menu_pick` go callback ([aibridge.cpp:1869](../../../Jivat/ai_bridge/aibridge.cpp#L1869), [1883](../../../Jivat/ai_bridge/aibridge.cpp#L1883), [1909](../../../Jivat/ai_bridge/aibridge.cpp#L1909)); now they're tied up [MainWindow:161](../../../Jivat/common/mainwindow.cpp#L161). |
| Direct choose and `AI_Output` | [dialoggraph.cpp:614](../../../Jivat/ai_bridge/dialoggraph.cpp#L614)  `Gothic::dialogExec` directly causes. Initial pipe NPC — GlobalOutput ([npc.cpp:253](../../../Jivat/common/world/objects/npc.cpp#L253), [gamescript.cpp:55](../../../Jivat/common/game/gamescript.cpp#L55), [1362](../../../Jivat/common/game/gamescript.cpp#L1362), [1691](../../../Jivat/common/game/gamescript.cpp#L1691)). Menus-pipe establish `AI_ProcessInfo` ([npc.cpp:4267](../../../Jivat/common/world/objects/npc.cpp#L4267)). Not every choice of line requires DialogMenu. |
| Native/SVM sound | [WorldSound:175](../../../Jivat/common/world/worldsound.cpp#L175), [206](../../../Jivat/common/world/worldsound.cpp#L206) it already holds the duration without the device; native observer retain queued/done ([npcobserver.cpp:623](../../../Jivat/ai_bridge/npcobserver.cpp#L623), [730](../../../Jivat/ai_bridge/npcobserver.cpp#L730)). |
| Flowing PCM | [GameSession:304](../../../Jivat/common/game/gamesession.cpp#L304) deviceless returns empty Sound; PCM/lips current push audio callback ([voicebuffer.cpp:44](../../../Jivat/ai_bridge/voicebuffer.cpp#L44), [54](../../../Jivat/ai_bridge/voicebuffer.cpp#L54)). Without CPU drain `tickVoices` will not complete the empty stream ([aibridge.cpp:2242](../../../Jivat/ai_bridge/aibridge.cpp#L2242), [2280](../../../Jivat/ai_bridge/aibridge.cpp#L2280)). |
| Entering deal | PTT/type bridge-synthesized ([aibridge.cpp:1549](../../../Jivat/ai_bridge/aibridge.cpp#L1549), [1561](../../../Jivat/ai_bridge/aibridge.cpp#L1561), [2049](../../../Jivat/ai_bridge/aibridge.cpp#L2049)). Deal programmatically selected ([1448](../../../Jivat/ai_bridge/aibridge.cpp#L1448), [chatoverlay.cpp:193](../../../Jivat/ai_bridge/chatoverlay.cpp#L193)); you need to keep your model of the state without creating it overlay ([aibridge.cpp:2392](../../../Jivat/ai_bridge/aibridge.cpp#L2392)). |
| Camera and visibility | Focus: [PlayerControl:344](../../../Jivat/common/game/playercontrol.cpp#L344) → [World:748](../../../Jivat/common/world/world.cpp#L748) → [WorldObjects:1259](../../../Jivat/common/world/worldobjects.cpp#L1259): distance, rotation and physical rays. Camera required for left/right ([npcview.cpp:437](../../../Jivat/ai_bridge/npcview.cpp#L437)), listener/range ([worldsound.cpp:225](../../../Jivat/common/world/worldsound.cpp#L225)) and manual aim ([playercontrol.cpp:1077](../../../Jivat/common/game/playercontrol.cpp#L1077)). It's CPU logic. |
| Cut-off and freeze |  AI quality depends on the distance to the hero ([worldobjects.cpp:310](../../../Jivat/common/world/worldobjects.cpp#L310)); separately free-camera freeze ([251](../../../Jivat/common/world/worldobjects.cpp#L251), [npc.cpp:7225](../../../Jivat/common/world/objects/npc.cpp#L7225)). In the e2e-paths tested, there is no dependence of the AI conditions on the GPU visibility. CPU Camera, PlayerControl and TestBench is already in place runner ([bodyrunner.cpp:327](../../../Jivat/game/bodyrunner.cpp#L327), [SimulationStep:42](../../../Jivat/common/game/simulationstep.cpp#L42)). |

### How many scenarios and how many runs

Counted **started** bidder `event=started`The name begins exactly with `e2e `, kick-off time **18.10.2026 00:00–24:00 Europe/Moscow (UTC+3)**. Assemblies, cancellations to admission and waiting are not included; failed and repeated runs are included. This is the number of runs, not the proportion of CPU time, and not the number of unique scenarios. Source — `~/gothic-ai/queue/journal.jsonl`; pressing — [journal-starts-2026-10-18.csv](journal-starts-2026-10-18.csv).  UTC calendar day gets 252 application; they were not mixed with the Moscow day.

| Forecast team | Scripts from 94 | Runs from 183 | Percentage of runs |
|---|---:|---:|---:|
| B: Common headless adapters | 70 (of course, 7 is not sure) | 94 | 51,37% |
| D: DialogMenu without drawing | 10 (of course, 3 is not sure; programs also PCM) | 32 | 17,49% |
| Quiet streaming PCM | 12 | 31 | 16,94% |
| A: A true audit of the audio output, tts | 1 | 4 | 2,19% |
| B: Video recording, broken | 1 | 0 | 0,00% |
| Historical names, dependencies not established | — | 22 | 12,02% |
| **Totally** | **94** | **183** | **100%** |

Historical `calm_companion` (10) and `quest_law` (12) are missing from current CLI/scenarios; strings with them in [test_ryzen.py:140](../../../scripts/tests/test_ryzen.py#L140), [143](../../../scripts/tests/test_ryzen.py#L143) - fictitious arguments of the shell test. **Not sure**, what code did these applications execute; you cannot automatically equate them with `calm/companion/crime_law`.

After all the adapters without rendering/real audio device, **92/94 scripture (97,9%)** is potentially covered and **157/183 launches (85,8%)**. This is the current code prediction. Seven Bs and three Ds require behavioral testing greeting/fallback; they have 5 launches (3 stages and QQ 2 crime_director). Two unknown historical names are not included. If you count only the formal conditions of `tts` and allow it to quiet PCM, you get **93/94 (98,9%) and 161/183 launch (88,0%)**, but the check of the mixer’s previous path will disappear.

Streaming Quiet PCM Needs 13 Scenarios: 12 in Z plus `programs` in D; they gave 39/183 launches (21,3%). No mandatory OS input found among 94; `tts`  audio backend is needed, not the window itself. For the current `broken` video, you need a render and a window.

## 3. What to do in the engine

Evaluation by reading code, without implementation. Day – a working day of one developer with targeted checks; intervals overlap partially.

| Work | Already in the runner | What's needed | Size |
|---|---|---|---|
| AiBridge without Device | The bridge designer does not accept Device ([aibridge.cpp:348](../../../Jivat/ai_bridge/aibridge.cpp#L348)); runner already linking the library ([CMakeLists:280](../../../Jivat/CMakeLists.txt#L280)). | Select headless to API/Device ([main.cpp:137](../../../Jivat/game/main.cpp#L137)) and create `Resources()`;  ChatOverlay/deal-state: `ensureChat` is now unconditionally available in tick ([aibridge.cpp:530](../../../Jivat/ai_bridge/aibridge.cpp#L530), [2389](../../../Jivat/ai_bridge/aibridge.cpp#L2389)). | 4–8 h |
| Lifecycle, save/load, timer | GameSession can create a world/download save without an audio device ([gamesession.cpp:71](../../../Jivat/common/game/gamesession.cpp#L71), [125](../../../Jivat/common/game/gamesession.cpp#L125)); `finishLoading` window-off ([gothic.cpp:512](../../../Jivat/common/gothic.cpp#L512)). | Move handlers out of MainWindow ([69](../../../Jivat/common/mainwindow.cpp#L69), [1091](../../../Jivat/common/mainwindow.cpp#L1091), [1108](../../../Jivat/common/mainwindow.cpp#L1108), [1142](../../../Jivat/common/mainwindow.cpp#L1142)); give a CPU preview save plug and session/world_loaded hooks. `Gothic::save/load` they just give off signals ([634](../../../Jivat/common/gothic.cpp#L634)). Serve deferred save/load and body watchdog on Timer ([aibridge.cpp:398](../../../Jivat/ai_bridge/aibridge.cpp#L398), [1159](../../../Jivat/ai_bridge/aibridge.cpp#L1159)). | 1–2 day-day |
| DialogMenu sketchless | There's a state machine, a choice, and output pipe ([dialogmenu.cpp:66](../../../Jivat/common/ui/dialogmenu.cpp#L66), [200](../../../Jivat/common/ui/dialogmenu.cpp#L200), [275](../../../Jivat/common/ui/dialogmenu.cpp#L275), [549](../../../Jivat/common/ui/dialogmenu.cpp#L549)); menu callbacks no keys required. | Select the state from Widget/InventoryMenu.  paint cannot be missed: SoundDevice is stored by value ([dialogmenu.h:129](../../../Jivat/common/ui/dialogmenu.h#L129)); print/aiPrintScr cause font outside paint ([250](../../../Jivat/common/ui/dialogmenu.cpp#L250), [337](../../../Jivat/common/ui/dialogmenu.cpp#L337)) and headless font banned ([resources.cpp:1041](../../../Jivat/common/resources.cpp#L1041)). | 1–2 day-day; trade expand |
| Quiet sound | Native WorldSound it already stores the duration and saves the RNG of the choice of the option ([worldsound.cpp:175](../../../Jivat/common/world/worldsound.cpp#L175), [206](../../../Jivat/common/world/worldsound.cpp#L206); [gamesession.cpp:316](../../../Jivat/common/game/gamesession.cpp#L316)). | Connect native timing to UI lines; for say_audio make CPU drain PCM with duration, EOF, interruption, barriers and lip-track. Otherwise, voiced/played will not end. Check the real audio mix separately. | 4–8  native/UI + 0,5–1 days streaming/lips |
| A real-time step | Common CPU SimulationStep ([14](../../../Jivat/common/game/simulationstep.cpp#L14), [26](../../../Jivat/common/game/simulationstep.cpp#L26)), deadline/realtime loop ([bodyrunner.cpp:415](../../../Jivat/game/bodyrunner.cpp#L415), [460](../../../Jivat/game/bodyrunner.cpp#L460), [1416](../../../Jivat/game/bodyrunner.cpp#L1416)); CPU Camera. | Connect to headless Gothic2Notr, add tick dialog, pause, lifecycle, transport/timer dispatch. Save PlayerControl and viewport; GPU-rendering not needed. | 4–8 post lifecycle |
| Console ai | Processor ([aibridge.cpp:1987](../../../Jivat/ai_bridge/aibridge.cpp#L1987)), callback ([370](../../../Jivat/ai_bridge/aibridge.cpp#L370)), direct call bench ([testbench.cpp:1411](../../../Jivat/common/testbench.cpp#L1411), [13570](../../../Jivat/common/testbench.cpp#L13570)), PTT with file ([aibridge.cpp:2049](../../../Jivat/ai_bridge/aibridge.cpp#L2049)). | Enter bench/stdin in the main stream; OS-keyboard not needed. | 2–4 h |

Work order: general launch and lifecycle → bridge with UI-state without widgets basic e2e → DialogMenu quiet PCM The remaining groups. Rough total **5–8 workday**, with the risk of rising on the trading menu and maintaining accurate speech semantics. World, VM, AI, physics, animation and realtime need not be rebuilt. Video recording and verification of real audio should be left as separate runs.
