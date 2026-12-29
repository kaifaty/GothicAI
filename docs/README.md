# Project map

Gothic AI connects Jivat to an AI server and model services so NPCs can speak, remember events and make decisions.

Start here to find a component, see how it connects to the rest of the project and follow links to detailed guides. Read the root [agent instructions](../AGENTS.md) and any additional `AGENTS.md` in `server/`, `Jivat/ai_bridge/` or `mods/` before working there. See the [project overview](../README.md), [build instructions](development.md), [Luau modding guide](modding.md) and [standalone SDK v4 reference for external agents](../sdk/v4/llms.txt).

The map describes the current system. A PR that adds a module, service, flag, scenario or document should update the corresponding row under `docs/map/`.

Read [Engine, Mod Kit and games](architecture.md) to decide where a mechanic belongs and how to propose a missing capability.

Explore the engine through its [overview and layers](map/engine.md), [rendering](map/engine-render.md), [base and streaming](map/engine-streaming.md), [physics and modules](map/engine-physics.md) and [navigation](map/engine-navigation.md). Other sections cover the [server and services](map/server.md), [hosts](map/machines.md), [tests and runs](map/tests.md) and [documentation](map/documents.md). The [feature registry](features.md) lists capabilities and their switches.

**Research and design notes**

- [Navigation, research and training](map/engine-navigation.md#navigation-research-and-training)
- [NPC dialogue and memory](map/server.md#dialogue-and-memory-research)
- [Physics and engine modules](map/engine-physics.md#physics-and-engine-modules)
- [Movement architecture](movement-architecture.md) covers the six-layer design (Option I) and the canonical X-SOMA skeleton. `BIP01` is deprecated.

## Components and hosts

The game and AI server communicate over WebSocket. The AI server calls the model services.
The [components and hosts map](map/machines.md) shows the connections, the workload on each host and notes on game content.

## How the game processes a line of player dialogue

1. The player holds the talk key. On Mac, `voice.py` captures microphone audio and streams it to `asr-service`, which forwards it to Inworld STT (`inworld/inworld-stt-1`) with a ChatGPT subscription as fallback. The game immediately displays partial transcripts. The ASR service accepts name hints in `start.hints` and reuses the connection when the language and hints match. Sometimes Inworld returns the hints themselves in response to laughter or a sigh. If it returns two consecutive hints in order, the service retries the same recording without hints on a separate connection. It keeps the original connection open and returns the result without waiting for the retry connection to close. In parallel, `laughter.py` sends four-second audio windows at two-second intervals to the `gothic-laughter` HTTP service on dev-ubuntu (:47838). It runs `zencastr/laughter-detection` on CUDA. The `laughing` field in `final` takes the maximum `clip_prob` for the recording. After transcription, the client waits up to 0.15 s for a score and returns `null` if none is ready. Detection is enabled by default. Use `--no-laughter` to disable it. Set the address with `--laughter-url` or `GOTHIC_LAUGHTER_URL`. The launcher uses `voice.laughter_url` or the host from `llm.decider_url` on port 47838. The client defaults to `http://127.0.0.1:47838`. The GPU service downloads and warms up the model. HTTP failures leave the text without a score. With `laughing` ≥ 0.9, an empty transcript or laughter alone (“Ха-ха-ха”) becomes `(смеётся)`, and spoken words become `(смеясь) <текст>`. Without a score, the text-based rule still applies. Inworld profiles carry recent audio across utterances, so the service avoids them. Reconnecting for every utterance slows recognition, and a second STT stream increases cost. See [current behavior](MVP.md#the-voice-of-the-hero-asr) and [the study](../reports/Смех%20героя%20в%20голосовом%20вводе.md). Voxtral on dev-ubuntu remains available through provider selection.
2. `talk.TalkDesk` selects the addressee using `talk.addressee`.
3. `commands.py` recognizes short companion orders such as “Follow me!” and “Stop!” from the transcript. `orders.py` executes them without the dialogue model.
4. `brain/reflex.Reflexes` handles immediate physical reactions through the fast loop in about 0.1 s.
5. `dialogue.DialogueManager` generates the reply. The turn rules live in `turn.py`. The model is gpt-6.1-sol via `llm/openai_responses.py`. Context comes from `persona.py`, `memory.py`, `npc_tools.render_situation` and the knowledge modules below. In combat, Gemma (the quick model) supplies the first words and the dialogue model continues.
6. `npc_tools.TOOLS` defines the model tools. `executor.py` validates calls and turns intent into game actions.
7. The server splits the text into sentences with mood tags and sends them to `tts-service` (Inworld TTS-2, no fallback). The game receives `say`, `say_audio` and `say_end`. [v62](protocol.md#time-for-words-v62) adds asynchronous Inworld word timings. Audio starts without waiting for timestamps. Use `inworld:timestamps=false` to disable them or `fake` for synthetic timings. [v63](protocol.md#face-by-sound-v63) adds a `say_face` track generated from speech by Audio2Face (`face_track.py`, `--a2f service|fake|off`). Playback waits for the full audio and track. A service failure does not hold up the line.
8. The engine animates lips, facial expressions and hands in sync with speech (`common/graphics/mesh/lipsync.*`, `talkgestures.*`).
9. `trace.py` records the turn in `~/.local/share/gothic-ai/traces/`. Use `replay.py` to replay it with another model or prompt without starting the game. `replay --after-step N` resumes after N recorded steps, for example to check the response to a rejected tool call. Run `gothic-ai replay-first-words <traces.jsonl> [--hint-file F] [--runs N] [--temperature T] [--quick-url URL] [--npc ID] [--out FILE.jsonl]` to replay Gemma's first words in response to the player. See [request details and results](npc-agent.md#face). Use `gothic-ai replay-svm-lines <traces.jsonl> --svm-file F [--npc ID] [--hint-file F] [--history] [--runs N] [--out F]` to check SVM paraphrasing in the context of the NPC's last turn. See [15 sample inputs](../server/src/gothic_ai/svm_lines.jsonl) and [the rules](npc-agent.md#how-it-works-now).

## The two NPC decision loops

| Loop | Model | Decisions | Integration |
|---|---|---|---|
| Fast behavioral loop | Strands Decider 2B (`decider-service`), Gemma 4 12B for combat dialogue | Reactions, poses, fleeing, plans for the next hour, who joins a conversation and whether to approach the player | `brain/` (`DeciderClient`, `NpcPlanner`, `Reflexes`, `GameApplier`), `--decider-url`, `--quick-url` |
| Slow dialogue loop | gpt-6.1-sol via a ChatGPT subscription | What to say, intent, trades, assignments and promises | `dialogue.py`, `llm/`, `--llm`, `--model`. The initiative limit lives in `budget.py`. |

Combat control is a third layer. By the user's decision on 2026-11-03 it stays off until P30 is fully retrained. Native `FightAlgo` handles combat. For experiments, `--neural-body` enables `bodypilot.py`, which leases up to four NPCs from the engine. With the pilot active, the default `--body-policy engine` (`GOTHIC_BODY_POLICY`) requests `body_acquire.policy:"engine"` if `hello.body_net.loaded:true`. The engine runs P30 with a shared `.bodynet` and separate GRU memory for each lease. If the network is missing, `--body-url` or `GOTHIC_BODY_URL` selects the fallback TCP service. Without an address, native AI stays in control. The server logs the reason from `hello` once. Use `--body-policy service` to explicitly select the older address-based path. In engine mode, the server maintains the heartbeat, targets and release, and receives `body_policy` without sending `body_action`. Set the lease limit with `--neural-body-max` (1–4, default 4) or disable the pilot with `--no-neural-body`. The launcher omits `--neural-body` and starts the game without P30. The setting `llm.body_policy` applies only when the server starts with that flag. Optional `llm.body_net` passes `JIVAT_BODY_NET` to the game. See [NPC decisions](npc-agent.md), [body control plan](npc-body-control-plan.md) and [body API](npc-body-api.md).

Watching multiple fights requires protocol version 45 or later in `hello`. With an older or unknown version, a new candidate gets `watch_busy` without a subscription change. This produces a log entry and a counter increment but no fight summary. An engine refusal on version 45 or later remains `watch_refused`. When a subscription changes, `GameLink.body_watch` retains leases and pending acquisitions if every pending NPC stays on the list. For the same generation it clears the cache of available actors. A failed attempt to shrink the subscription retries separately so the pilot can reacquire a target after a change.

After a game stall, the pilot uses buffered rows only to update memory. Only the latest fresh row can trigger an action. This is the default in `gothic-body serve-net`. Use `--no-allow-stale-memory-only` to restore the age check for memory rows.

## Facts and beliefs

The code tracks facts. NPCs act on their beliefs. The player can lie, and those lies must have consequences.

- **Facts.** `chronicle.py` records deaths, appearances, quests, lies, discoveries and rumors for each save branch. Loading a save rolls these facts back with it.
- **NPC beliefs.** `knowledge.py` tracks what NPCs learn from conversations and chapter events. `sightings.py` records firsthand observations and evidence. `found_traces.py` handles body traces (v58) and blood (v60), producing a `trace_found` stimulus and suspicion of murder or assault under the same rule as chest discoveries. `trust.py` tracks the player's honesty (lied, caught, kept). `social.py` tracks acquaintances and rumors about the player and NPCs. `people_knowledge.py` derives knowledge of other NPCs and beliefs about guilt from the chronicle. `concerns.py` derives concerns about the player from facts. Exposed cover-ups, unpaid deals and witnessed NPC crimes become knowledge and rumors about the culprit. This knowledge identifies witnesses during questioning and adds a short situation summary. See [third wave, layers 1–6b](npc-wave3.md#how-it-works-now).

### How an incident becomes known

1. **The engine reports a deed and its witnesses.** `crimes.py` receives the player's action and the actual witnesses. For cases held at the scene, `crime_react.py` applies personality and role rules. The model gets context only. At later encounters, `crime_meet.py` uses personal knowledge and the community's legal record. Victims can approach for `Amends`, people who heard about a murder may refuse to interact or flee, and guards can fight. Entry control in v46 lets informed household members expel a thief even from the public entrance to a house.
2. **A witness remembers the event** through `sightings.py`.
3. **Acquaintances spread rumors** through `social.Rumors`. `gossip.py` stages a conversation and `errands.py` carries news on assignment. Rumors about NPCs currently travel as facts without a live scene. Only rumors about `PLAYER` affect the player.
4. **Community law reads the branch chronicle.** Law officers and guards report immediately. Other witnesses report after a delay in `crime_law.py`. Vanilla law enforcement dialogue reads the project's law system through graph patches in `crime_law_graph.py` and `crime_law_runtime.py`. See [crime and reputation](crime.md).

**NPC crimes.** `npc_crimes.py` accepts `npc_deed` (v47) only from tagged server commands. It handles theft or a nonlethal hit by an NPC, human witnesses with active perception handlers, a server-side guild recheck before SVM, a shout, intervention by a guard or brave owner, the `npc_crime_defense` outcome and return of the item after victory.

`npc_will.py` uses the character profile to choose whether to reclaim property, accuse someone on suspicion or steal from another person's chest in ordinary locations. A detailed scene requires both participants and the site of the theft to be near the player. The bridge checks `AiNormal` before transferring anything. An interrupted approach keeps the motive without a cooldown and waits one game hour. `chests.py` produces a separate `npc_crime_suspected` only after someone opens the chest. Suspicion alone is insufficient evidence.

`npc_far.py` resolves the same motives at a distance using actual positions or the current routine as a fallback. It uses `chest_take` (v48) and checks for awake human witnesses within `theft_range` without a line-of-sight requirement. `npc_far_fight.py` calculates how many blows it takes to bring someone down using G2 damage, a seed derived from the case and coefficients from `gamedata/far_fight.json`. Fights have a 120 s limit and apply `knockout` or `wound` (v59) immediately.

`npc_crime_law.py` reports NPC cases to community law and settles them when a guard encounters the offender. The separate events `npc_crime_known` and `npc_crime_settled` stay out of the player's legal record. `storyguard` protects story progression. Readers of player cases ignore `npc_crime` and `npc_crime_seen`. Preparation of `npc_deeds` checks `npc_view.others_damage_ready` and `others_damage_range` and waits for the actual assault witness callback. The atomic `story_effect give` checks the thief's inventory when returning an item.

**Accusations.** `blame.py` keeps the truth separate from the victim's belief. The dialogue model selects `blame{who, crime}`. A victim who saw the real culprit cannot be persuaded to blame someone else. `ask_witness{about}` provides truthful testimony about another NPC. Belief triggers an attempt to recover property. A `no_goods` response or an absent item in a distant encounter disproves it. A false accusation based on the player's word exposes the lie. While the belief holds, `amends` and `crime_meet` do not demand restitution from the player for that case.

**Lies.** The game stores the player's claim alongside the truth. Physical evidence such as a trace or debris, a witness (`witnesses.ask_witness`) or a fact check can expose a lie. `amends.py` handles consequences in director storylets and `consequences.py` handles them in the deceived character's vanilla dialogue.

**Perception.** Each turn the bridge sends `npc_view`. `perception.py` interprets it for both models and shows names only to acquaintances. `places.py` supplies locations. `whereabouts.py` and `lore.py` answer questions about locations and knowledge.

## Story and director

- **Story graph.** The `Jivat/ai_bridge/storygraph` converter reads the program and OU data from the prepared base indexes without mounting the installation. On the server, `gamedata/base.py` (re-exported from `libs/gothic-common`, shared with `tts-service` and `launcher/core`) selects an explicit base or the `base` portion of the game directory pointer. It validates the manifest and the files it reads. `gamedata/ou.py` gets dialogue through `storygraph --ou-messages`. `gamedata/storygraph.py` writes `story.json` atomically. Freshness depends on the base fingerprint, algorithm version and tool SHA. Vanilla nodes and memory stay unchanged. See [story graph behavior](story-graph.md#how-it-works-now).
- **Director edits.** SQLite memory keeps an operation log per save branch (`story.StoryPatches`). Before sending edits, `validator.py` checks a closed set of effects, a variable allowlist and limits. Messages include `graph_patch`, `story_program`, `story_npc` and `story_effect`. The C++ bridge determines which lines are visible.
- **Quest creation.** `triggers.py` and `occasions.py` supply a story opportunity. `showrunner.py` checks budget, canon and chronicle. `authoring.py` creates a quest, `chains.py` creates a chain, and `casting.py` and `cast.py` create a character. `questbook.py` represents the quest as an object. It passes through `validator.py` and `story.py` to the game. NPC deeds can trigger stories. Broken NPC promises remain background information for other stories. The summary distinguishes facts from personal knowledge. The `blame{crime}` objective waits for acceptance of the quest giver's accusation regardless of its truth. `questlog.py` tracks scripted quests, `quests.py` tracks director quests and `director.py` repairs quests after a death. `storyguard.py` limits how NPC initiative can affect the story.
- **Vanilla content.** Dialogue and topics live in the script VM. The graph can disable a node, add a condition or offer a new line. See `vanilla.py` and `programs.py` for dialogue functions represented as programs without the VM.
- **Achievements.** In `feats.py` the chronicler writes an achievement from facts the player knows. The code verifies evidence and budget, records a `feat` and sends a quiet notification (`feat_toast`, v53). Achievements roll back with the save branch. `challenges.py` handles hidden director challenges. A condition in a storyline is monitored against the chronicle, and completion gives the chronicler a new prompt. When a lie behind an achievement comes to light, the game adds an epilogue and displays it when the player meets someone who knows. Public achievements with witnesses and no lies spread as rumors. NPCs who hear them recognize the player.
- **Chronicle and endings.** `fates.py` reads the current branch and alternate paths through the same playthrough, including illustrations and only previously displayed epilogues. `chronicle_get` → `chronicle` (v55) sends the data to the game. The bridge refreshes `Gothic::chronicle()` after connecting, loading and each notification. The Chronicle tab in the journal (`common/ui/gamemenuchronicle.cpp`) displays it. Use `fates` in the server console. Checks include `test_fates.py`, the bridge contract `chronicle_contract.cpp`, the `feats` e2e scenario and tab captures with the `diary` test command. With `--no-feats`, the response is empty.
- **Fate cards.** `fatecard.py` handles `fate_end` → `fate_card` (v56). The chronicler summarizes the fate and selects up to three achievements. A `fate_end` fact stores the response in the branch. Either `--no-fate-card` or `--no-feats` returns `off=true`. `chronicledata.cpp` parses the card and `AiBridge::requestFateCard` calls back on the main thread, returning `off=true` when disconnected. `ai_bridge/fateend.cpp` detects the player's death, Xardas's wrath or the final `exitsession` and displays the card. Checks cover `test_fates.py`, `test_protocol.py` and the `Gothic2Notr` build. See [achievements](achievements.md). `feat_art.py` creates bold woodcut illustrations in the style of `server/src/gothic_ai/assets/feats/` with `codex exec`, `image_gen` and post-processing. Files live under `~/.local/share/gothic-ai/feats/`.
- See the [story graph](story-graph.md) and [director](director.md) guides for details.

## Server modules

The [server module map](map/server.md#server-modules) explains how the AI server handles conversations, NPC decisions, memory and world events and how the modules work together.

## Engine subsystems

The engine connects the game to the server and manages bodies, world memory and rendering. See the [overview and layers](map/engine.md#engine-subsystems), [rendering](map/engine-render.md), [base and streaming](map/engine-streaming.md), [physics and modules](map/engine-physics.md) and [navigation](map/engine-navigation.md) for module responsibilities and guides.

## Services

The [service list](map/server.md#services) explains which services provide speech recognition, speech synthesis and model access, how to start them and how they connect to the game.

## `gothic-ai serve` flags

Most features are enabled by default. Use `--no-X` to disable a feature. For the full list, run `gothic-ai serve --help` or see `cli.py` near line 2200. The [feature registry](features.md) lists switches, modules and checks.

- **Voice and output.** `--no-voice`, `--no-tts`, `--no-console`, `--no-trace`.
- **Models.** `--llm auto|chatgpt|openai|local|off`, `--model`, `--reasoning-effort`, `--no-websocket`, `--no-brain` (fast loop planner), `--no-quick`, `--no-hold-threats`. With `--llm off`, only calls declared in advance as scenario givens are allowed (`llm/off.py`, `scenarios/common.py`). Unexpected calls and unused givens fail the scenario. E2e defaults to `LLM=auto`. The group selector in `scenarios/groups.py` uses `off` for `OFF` and `GIVEN`, requires a live model for `LIVE` and rejects ungrouped scenarios. Explicit modes are validated against the group. Only scenarios can use `auto`. See [behavior and history](ryzen.md#how-it-works-now).
- **NPC world.** `--no-wrath`, `--no-apply-threats`, `--no-beasts`, `--no-chests`, `--no-lead`, `--no-meet`, `--no-errands`, `--no-interject`, `--no-free-bandits`, `--no-bounty` (knowledge of the hunt, `tell_secret` and the `secret` deal), `--no-apply-day`, `--no-knowledge`, `--no-crimes`, `--no-cover` (cover-up deals and witness fear), `--no-npc-cheat` (NPCs breaking deferred promises) and `--no-npc-crimes` (motives, commands for harm by NPCs, incident tracking, `blame` and the `about` parameter of `ask_witness`). The `--no-crimes` flag also disables the last two.
- **Story.** `--no-director`, `--no-questlog`, `--no-occasions`, `--no-showrunner`, `--no-gates` (talking your way through gates), `--story-graph PATH`.
- **Body control.** `--neural-body` enables P30 for experiments. It stays off by default until full retraining. Use `--no-neural-body` to explicitly retain native `FightAlgo`. With the pilot enabled, use `--body-policy engine|service` (`GOTHIC_BODY_POLICY`, default `engine`), `--body-url` and `--neural-body-max` (1–4, default 4).
- **Scenario.** `--scenario <name>`, `--exit-after`.

## Tests and runs

The [tests and runs map](map/tests.md) covers core, CI, PR gates, queues, Modkit and native migration checks, with thematic sub-pages for [animation and IK](map/tests-animation-ik.md), [physics and combat](map/tests-physics.md), [world and performance](map/tests-world-perf.md), [rendering](map/tests-render.md), [foliage and world editing](map/tests-foliage-world.md) and [e2e and society](map/tests-e2e-society.md), including the tools used to run them.

## Data locations

- Working data lives under `~/.local/share/gothic-ai/`.
  - `game/` contains saves, `Gothic.ini` and `log.txt`.
  - `memory.sqlite3` stores NPC memory and story edits.
  - Other entries include `traces/`, `story.json`, `saves/original`, `hd-textures/`, `fracture/`, `voices/`, `music/`, `brand/`, `explain/` and `body/`.
- E2e logs go to `LOG_DIR`, which defaults to a temporary `gothic-e2e.*` directory.
- Ryzen tasks run under `~/gothic-ai/<task>/`. The engine and `storygraph` share `~/gothic-ai/engine-cache/`.
- Run reports live in `reports/<area>/<date-topic>/`.

## Other directories

- The video tool lives in the private `kaifaty/gothic-shorts` repository.
- **`site/`** contains the GitHub Pages site and development journal. Nuxt 4 generates static pages without client-side Vue. Use Bun for `bun run dev`, `generate` and `test`. See the [site guide](../site/README.md).
- **`evals/`** contains reference evaluations for combat (`npc-body/`) and decision model selection (`npc-decisions/`).
- **`reports/`** contains research results and run reports. [Navigation demonstrations v4 with memory 3](../reports/navigation/2026-10-21-demos-v4/README.md) covers 821 episodes (13.189 GB), 602 suitable for nav-bc3, the original train/validation/test manifest and Ryzen paths. The student was not trained during data collection. `scripts/monster-character-virtual-videos.sh` records paired monster CV videos in independent OFF and ON runs using `scripts/bench/monster-character-virtual-videos.bench`. Both use the same camera behind the monster, including `SCENE=wolf_stairs` by the slope. The [step 4 report](../reports/physics/2026-10-18-monster-character-virtual/validation-notes.md#4-step-part-of-2---paired-videos) lists usable pairs and gaps. `scripts/monster_character_virtual_videos.py` assembles videos and contact sheets. Use `monster-character-virtual-attacks.bench` for numerical attack checks and `monster-character-virtual-performance.bench` for a 30-second Mac benchmark.
- **`research_notes/`** contains research notes on models and providers.
- **`.github/workflows/release.yml`** manually packages Windows x64 and Linux x64 archives in a single GitHub release. Linux build and packaging scripts live under `scripts/linux/` (`build.sh`, `package.sh` and `common.sh` for entry points). Windows uses `scripts/build-engine.ps1` and `scripts/windows/`. See the [release guide](development.md#release).

## Documentation

The [documentation index](map/documents.md) describes the scope and status of each guide, plan and research report.
