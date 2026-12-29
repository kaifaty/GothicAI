# One living NPC (MVP)

**Historical specification, October 10–13, 2026.** Milestones M0–M6 are complete. M5d, fine-tuning the fast model, was designed as a continuous cycle. See the [project map](README.md) and each system’s “How it works now” section for current behavior. The ASR and TTS sections below describe the current implementation. The other sections preserve the original specification.

## How it works now

### The voice of the hero (ASR)

Microphone and WAV server source give chunks of PCM16 mono over 20 ms. During PTT, they independently leave for ASR and play as a game [`ptt_audio` (v64)](protocol.md#players-live-voice-v64). The bridge completes the silent track of the hero, her time from the arrival of the first piece with a stock of 20 ms read ready-made layers of speech. Subsystem is enabled by default (`--no-player-face`, at launcher `voice.player_face = false`); release, cancellation, download and watchdog records stop sending. External models are not needed for this. The view and delay of the mouth on the screen are taken separately from the delivery of sound.

`asr-service` recognises via Inworld STT, a backup provider – subscription ChatGPT. Names are transmitted to `start.hints`; with the same language and cleared hints, the Inworld connection is stored between lines. If the text is echoed by clues (`recognizer._echoes`), the record is listened to without them to keep the words laughing. The repeat uses its own fresh compound, does not affect the main one and closes in the background: the answer does not wait for this. A repeat error or timeout leaves empty text. The recording is still served in chunks on 0,1 s

Laughter defines HTTP service [`gothic-laughter`](../laughter-service/README.md) on dev-ubuntu (:47838): `zencastr/laughter-detection` (90 million parameters, MIT), ONNX Runtime on CUDA. Model fixed to `849623f83383` revision, file - 362 287 206 byte, path — `~/.local/share/gothic-ai/laughter/849623f83383/model.onnx`. GPU-the service downloads the missing model with size check and SHA-256, loads and warms it up in one workflow; before the `/health` returns to the 503. `--device cpu --threads 4` permitting count CPU. `asr-service` the client stays on the machine with the game and contains only a `RemoteLaughter` client with a permanent HTTP connection. Address is selected from `--laughter-url`, then `GOTHIC_LAUGHTER_URL`, otherwise `http://127.0.0.1:47838`. The launcher transmits `voice.laughter_url`, and without it, a `llm.decider_url` host with a 47838 port, including IPv6. Detector switched on by default, `--no-laughter` turned off. `gothic-asr laughter FILES` prints estimations of records through the service without STT; `transcribe` prints `laughing` next to the text.

`recognizer.py` transmits the window detector over 4 in increments of 2 c as written, in one serial working stream; the last window ends at the end of the recording. The remaining processing is carried out in parallel with STT. The final `final` message transmits `laughing`: maximum `clip_prob` of all windows of the original record, regardless of the provider and repeat without prompts. After the finished text, the detector is waiting no more than 0,15 s. When silenced, canceled, turned off, unavailable model, error or exceeding this period, the score is `null`, the text is saved; inaccessibility and detector errors give one warning per failure series, recovery — info. Connection timeout – 0,5 s, request – 1 s; after the connection failure, the 10 client with immediately returns the lack of evaluation without requests. Background `GET /health` in preparation does not delay the launch ASR.

 Inworld voice profile is not used: its sliding window lives on the connection, `endTurn` does not reset it, a short phrase can get someone else's rating. A new STT connection for each phrase slows down recognition, and a second STT thread for the sake of the profile increases the cost. A single detector only evaluates the current record and maintains a permanent connection STT ([research choice](../reports/Смех%20героя%20в%20голосовом%20вводе.md)).

`voice.py` it turns a text from a single laugh or an empty text from a single laugh `laughing` ≥ 0,9 in `(смеётся)`and words with such an appreciation in `(смеясь) <текст>`. The remaining words are transmitted without change; A blank text without a confident laugh gives the old I "did not hear it. Keep T while you speak". Without evaluation, the previous recognition of laughter in the text is valid. The journal retains a score of 0,01 and the original `heard` if the line is changed. All-voice switch — `--no-voice`.  `asr-service/`, `laughter-service/`, `launcher/core/` and `server/tests/test_voice.py` tests, with a fake model and a local HTTP server, without live requests Inworld.  `laughter-service/` has a validation of the present model, which is skipped without a file or ORT. E2E launches ASR with `--no-laughter`.

### Voices NPC (TTS)

 Inworld word tags are enabled by default (`WORD`/`ASYNC`), turned off by the provider specification `--provider inworld:timestamps=false`. The sound goes straight binary PCM; the tags come separately in JSON `audio` empty `data` (for joint delivery PCM in base64 and `words`); the server matches words with `say.text.split()` by letters and numbers in the lower case, skipping inconsistencies without permutations.  [protocol v62](protocol.md#time-for-words-v62) `say_audio.words` (for full sound – `say.words`) contains `[индекс, начало, конец]` in seconds from the beginning of the line with an accuracy of 0,001 s a s. Late words are added to the nearest `say_audio` of the same line, tail after sound to `say_audio` with empty vocabulary `data`; words merge by index. Incomplete markup is skipped with warning without stopping sound. Without labels, the sound works as before; `fake` it gives a synthetic track by the proportion of symbols. Checks – `test_inworld.py` with recorded Russian response, `test_service.py`, `server/tests/test_tts.py`, `test_protocol.py` and delivery via `test_dialogue.py`; discussion in the engine and vizema - separate steps.

To each voiced NPC line, except for quick reactions and lines of the original, the server sends the face track by its sound ([protocol v63](protocol.md#face-by-sound-v63), `face_track.py`): the `gothic-a2f` service counts the weights of 52 forms of ARKit with the emotion from `mood`, the game gets `say`, `say_face`, chunks of word tags, `say_end`. Refusal or time-out – a line without a track, as before; the line waits for the 1,0 track with + 0,2 with per second of sound (9 with → 2,8 with 30 s → 7 s). The `--a2f off` (launcher `tts.a2f`) switch is used for testing and e2e — `fake`.

`tts-service` voice-over Inworld TTS-2; there is no default backup provider: without Inworld NPC, they say subtitles (VoxCPM2 is stopped by the user's decision from the user's office 2026-10-27). By the decision of the user from 2026-10-27, the original voices are turned on by default without questions: the launcher transmits the `gothic-tts serve --game-dir DIR` folder to the Gothic II player. The service before receiving connections and response `/health` publishes ready-made clones, then prepares snapshots and missing voices in the background. While the clone of the character is not ready, his lines immediately go with a invented voice from the persona; next request after readiness uses the clone. The line in the game does not start cloning and does not wait for it. Shorts keep made-up voices alive.

 `gothic_tts.originals` takes texts via `storygraph --ou-messages` (`STORYGRAPH_TOOL` or `Jivat/ai_bridge/storygraph/build/storygraph`), speech – from `speech` class entries to `audio/audio.json` selected base. `gothic_tts/base.py` has the same contract as the server assistant: non-empty `JIVAT_BASE`, otherwise part of the `base` pointer of the canonical `JIVAT_BASE_CACHE` (game catalog by default `~/.cache/gothic-ai/base`). The installation is not read or imported.  `base.json` connection to `base-files.json`, size and SHA of read records checked; the lack of a base gives a clear reason. PCM16  IMA ADPCM is decoded with the previous code without the ffmpeg. Snapshots are prepared in a separate stream and do not delay event loop, `/health` or the first lines.

The selection of lines of all 36 characters is fixed in [`original_lines.json`](../tts-service/src/gothic_tts/original_lines.json): only names from the manifest of the reference run with `Speech*.vdf`, in the same order of gluing. For these characters, the heuristic of choice doesn't work; the absence or error of decoding the specified line clearly stops its preparation. Previous volume normalization maintained. For characters off the list, heuristics work: with an equal `abs(s - 4.5)`, candidates are ordered by the name of the lines, so the order of the index does not affect the choice of the characters. Changing the fixed set requires an upgrade to the algorithm version.

Snapshots are audio games, they are not included in the archive and repository. They're created by the player in `~/.local/share/gothic-ai/voices/original/`: `<ID>.wav` and `manifest.json` with characters (`id`, `aliases`, `file`), version of the algorithm and the selected base print. /mtime `Speech*.vdf` dimensions no longer involved in freshness. `--original-voices-dir DIR` picks up another folder. The remaining `.snapshots-*` folders are deleted before preparation. When the print and WAV versions match, they will not be cut again, including individual character errors; after reassembly, the set is picked up without restarting. Without `--game-dir`, the service reads the finished manifest after manual `clone-originals`. If there is no selected base or ready-made set, warning explains the reason; previous Clones remain available, other characters speak in invented voices.

The Clone Register - Workspace Inworld. The clone is searched for by the exact name `gothic-ai <CID>@original` and the `sample-<хеш>` tag, where the hash is the first 16 characters of SHA-1 in all WAV. New clones receive `gothic-ai` tags and `sample-<хеш>`. All `gothic-ai` -labeled account-owned voice pages are read once per process, in order `created_at asc`; when duplicates, the first match of the name and label is taken. List error gives warning and the previous cloning path; the next call may re-read the list. The voice found is recorded in local `~/.local/share/gothic-ai/inworld-voices.json` in the same format (`voice_id`, `sample`, `description`, `language`). Voice IDs, workspace name and audio are not included in git.

The invented Voice Design voices use the same registry and read list: when a local cache is missed, the service searches for the exact name `gothic-ai <voice.id>` and the `design-<хеш>` tag, where the hash is located — `sha1(f"{language}\n{description}".encode()).hexdigest()[:16]`. When duplicates are taken the oldest match. The voice found is saved under the same `voice.id` key in the format `voice_id`, `description`, `language`; repeat call uses cache without network. If there is no match or the list cannot be read, a new voice with `gothic-ai` tags is created `design-<хеш>`. The published vote is added to the read list of the process. The voice removed from the cloud is forgotten in both the local cache and the process list, so re-synthesis does not select it again. New machine with the same key reuses published voice when name, description and language match.

Expected hashes of all 36 snapshots are fixed to [`original_samples.json`](../tts-service/src/gothic_tts/original_samples.json), in order `original_lines.json`. When the original voices are enabled, the main Inworld provider and the specified key service up to `/health` checks the local cache for the expected hash, then searches for a clone in the workspace. This requires neither WAV nor a ready-made manifest: a new installation with the same key uses the already prepared voices from the first line. The clone is published under CID and all aliases of the `originals.CHARACTERS`. The entire early step is limited to 15 s; when timeout or error, the service writes warning and continues background training.

After snapshots, the same background task for each voice checks the local cache, then the workspace using the actual WAV hash, and only then clones it. Base print and freshness manifest are not included in the clone key. If the actual hash is different from what you expect, warning names the character and suggests an update `original_samples.json`; the early clone is replaced by a voice using the actual hash or removed if it is not possible to prepare it. All Aliases use one key. The invented voices remain under the same keys. The clone receives only `style` feed, without describing the invented timbre. If a library clone is deleted or unavailable in the current account, its entry is forgotten, all its aliases are transferred to the invented voice; the current line is repeated by this voice without disabling Inworld for the rest of the voice NPC. New clone is being prepared at the next launch of the service. Character error does not stop the others, empty recording is not saved, a second attempt will be on the next launch of the service. In the TTS-journal launcher visible `original voices: snapshots N/36`, `clones N/36`, the result and errors of the characters. Explicit presets and non-cloning providers, including VoxCPM2 on rollbacks, are operating as before.

Inworld  `/voices/v1/voices:clone` limits to two voices per minute, so the first preparation of all 36 votes in the new Inworld workspace (with a different key) takes about two votes per minute **18–20 minute**. New installation with same key reuses voices from workspace.  429 `clone()` is waiting for a `Retry-After` (second or HTTP date) response  `try again in N seconds` in the answer text, otherwise 30 s;  1 is added to the delay from the stock. No more than six requests are made for voice, then the previous error processing is valid. Waiting through `asyncio.sleep` does not delay the synthesis of other voices and event loop; appearing info `original voices: Inworld rate limit, waiting N s`.  429 response is not recorded in cache. Repeats are only for cloning: synthesis, key check and other errors are working as before.

To prepare all clones before the game launch and manual maintenance:

```bash
cd tts-service
uv run python scripts/voice_snapshots.py "<папка игры>" [--ou ou.json] [--out DIR] [ID ...]
uv run gothic-tts clone-originals --game-dir "<папка игры>" [--dir DIR] [ID ...]
uv run gothic-tts clone-originals [--dir DIR] [ID ...]
uv run gothic-tts tag-voices
```

With `--game-dir`, the command first calls the same `originals.prepare` as the command `serve`; without it, reads the finished manifest. Without `ID`, it prepares all voices, with `ID` – selected characters: local cache → workspace → cloning with the same expectation 429. For each vote, the source of `cache`, `workspace` or `cloned` is printed and reports a mismatch with the source of the vote `original_samples.json`; in case of errors, including reading a list or PATCH when migrating tags, the non-zero code returns. After preparation, the team launches a general migration of local cache tags: `sample-<хеш>` for clones with a `sample`, `design-<хеш>` for records without `sample`, but with non-empty `description` and `language`. The remaining marks are retained; already marked votes are passed without PATCH, absent from the list vote gives warning.

`gothic-tts tag-voices` it only triggers this migration, with a `INWORLD_API_KEY` key from the environment, and prints numbers of tagged, already tagged, and undetected voices. List Reading Error or PATCH Returns Non-Zero Code. To find old clones and invented voices, the migration must be done by a machine with their local cache. Real Inworld requests are checked by the user through the launcher; automatic checks use wet transport.

Service switch – `gothic-tts serve --no-original-voices`, launcher setting – `tts.original_voices = false` (by default `true`). Reassembly by print, decoder on synthetic sound, search and label workspace, publication before the first request without snapshots, hash change, errors and manual command check `tts-service` tests on mock transport; switch-off — `launcher/core`.

## Plan and log

- **2026-11-12:** facial track by sound, [v63](protocol.md#face-by-sound-v63) (`face_track.py`, step 10 of head plan). Addition to the first sentence of the `fake`-TTS on Mac,  40 medians: without a 18 ms track to the first `say`, with `--a2f fake` — 31 ms (+13 ms) with `gothic-a2f` service on dev-ubuntu — 386 ms (+367 ms; response to the first phrase in 1,7 with sound – 318 ms, maximum 684 ms). With Inworld, this will be added to the dosynthesis of the line after the first sound. E2E `tts` on Ryzen with `A2F=fake`: 4/4 lines with `say_face`, line waiting for 1–9 ms track  v62 Bridge game skips message without strings of errors. Same day after the review: timeout instead of constant 1,5 c depends on the sound length - 1,0 s + 0,2 s per second. The service counts about 0,095 with a second of sound, and with a line in line before it is about 0,19 s (README `a2f-service`: 9 s per 0,85 s, second query is 1,75 s). With 1,5, a line longer than ~13 c would always leave without a face and pause 30 for the following.

- **2026-11-10:**  Inworld word delivery translated into `ASYNC`: median of first 0,2371 sound with versus 0,2447 with no labels; the first word comes via 0,0950 c, the entire track comes via 0,3951 c after the first sound (medians, 6 paid queries). The tail of the words is transmitted after the last PCM, incomplete arrays do not break the sound.

- **2026-11-09:** v62 I ran the Inworld and `fake` word track through the TTS service `say_audio.words`/`say.words`; six live queries gave 20/20 words, the median of the first 0,5007 sound with labels vs. 0,2568 with no ([step 6](../reports/content/2026-11-hero-head/engine-plan.md#6-lips-by-sounds)).

2026-11-03: by user decision the detector is removed from Mac to `gothic-laughter` on dev-ubuntu. On the loaded Mac window 4 with occupied 5–6,5 c: limit 0,15 after the text always worked, the laughter was lost. ASR transmits windows over HTTP, GPU service downloads, loads and warms up the model; the waiting limit, maximum windows and server rules are saved.

2026-11-02: local `zencastr/laughter-detection` on CPU within `asr-service`, with a `clip_prob` maximum of 4 windows with / step 2 with and threshold 0,9.  Inworld profile and change of connection to each phrase removed: profile carries recent laughter between phrases, new connections slow down STT, second STT stream would cost additional requests. Permanent connection with prompts and separate echo repetition saved. Detector is on by default, the model is prepared in the background; expectation after text is limited to 0,15 s, without grading the laughter rule on the text works.

2026-11-01:  Voice Design voices are synchronized across the Inworld workspace by the exact name and `design-<SHA-1[:16]>` label from the language and description. The voice found is saved in the previous local cache, the new one is published with a tag; remotely removed from the process list. General migration puts labels on clones and invented voices; `gothic-tts tag-voices` it runs it separately and prints the counters, `clone-originals` calls after preparation. Checks - Mock transport without real requests to Inworld.

2026-11-01: `clone-originals` returns non-zero code when a list reading error or PATCH during tag migration; fallback clone search saved. Both failures are checked on mock transport.

2026-11-01: original clones transferred to Inworld workspace: exact name and `sample-<SHA-1[:16]>` label, first time record.  git only hashes of 36 snapshots are fixed in `original_samples.json`. The service publishes ready-made votes before `/health` locally WAV, with a general timeout 15 s; background preparation checks the actual hash and replaces an outdated early clone. `clone-originals --game-dir` prepares the whole set in advance and marks the former clones from the local cache. Checks only use mock transport, without real requests to Inworld.

2026-10-28: decision18c verified after merger `origin/main` (`def983576`). Fixed **36 characters / 178 Remarks**; algorithm **3**.  `test_originals.py`, `test_inworld.py`, `test_service.py` tests on Ryzen — **59 passed**, one run. Repeated `no-install.sh` from the task folder - **code 0**, PCM **36/36** coincides with the VDF standard. When reassembling from the old installation manifest on the base print, all **36 clone** reused by the hash of the former WAV, **0  `clone` / 0 requests to the provider**, fake without a net. Opening the game catalog files TTS — **0**. Base format and current votes retained;  `~/gothic-ai/p18c/` directory left for supervisor.

2026-10-28: P18c `originals.prepare` speech-reader `audio` a ready base, selected explicitly or by the pointer of the game; installation. The first acceptance without `Data`/`_work` built 36 samples/ 0 errors strace gives 0 the game's file openings. PCM it coincided with the old VDF path in 35/36: Larez has a different line because of the initial order of candidates not stored in the database. The user decided to keep all current voices: in `original_lines.json` the former line names and the order of gluing all 36 characters are fixed, normalization is saved, a missing or undecoded line causes a clear error. Off-list, no one's heuristic is broken by name. Algorithm version upgraded, format/import of the base did not change. The service checks the clone cache of still SHA-1 total WAV before calling `clone`; the baseprint is not included in this key. [Acceptance and numbers](asset-migration.md#plan-and-log).

Original status: draft, 2026-10-10. Basis - [research](../reports/Выбор%20базы%20для%20ИИ%20в%20Gothic.md) and code parsing Jivat (HEAD `d2a94b4a`).

## Goal

Show that in Gothic 2 NotR on Jivat you can talk to NPC voice or text in Russian  NPC will respond and do something in the world, and the game will not break.

## Decisions taken

| Question | Solution |
|---|---|
| Engine | Jivat Engine `Jivat/` of this repository (git subtree of the upstream `Try/OpenGothic`) |
| Game and language | Gothic 2 NotR, russian localization (text and fonts) over the Steam version. Game folder – `/Volumes/DevSSD/Dev/games/Gothic II` on local SSD; before 2026-10-13, the game was read with NAS (`/Volumes/shared/projects/Gothic II`), and SMB crashes dropped both the game and the server. First there was English Gold Classic, the Russian localization set by the user. NPC they answer in Russian, people are built from Russian lines |
| How to Start an AI Conversation | Separate key when hovering on NPC. Original dialogues and quests are not affected |
| Repositories | Monorepo `gothic/`: `server/`, `asr-service/`, `docs/`, studies.  `Jivat/` fork remains a separate repository and is ignored in monorepo |
| First NPC | Xardas (`NONE_100_XARDAS`, schedule `RTN_START_100`). He stands next to the player at the start of a new game, so he is easy to test. But it's important for the plot, so we're experimenting on individual saves, and `detach` has to reliably return the routine |
| Speech recognition | Separate ASR service with interchangeable (providers local and external). Provider switches config, Whisper is not required |
| Where does AI live | Separate process, AI server on Python (uv, asyncio, pydantic) |
| Communication game   server | WebSocket + JSON. The game uses IXWebSocket and rapidjson |
| LLM | Own thin layer adapter, without mandatory proxy service near. First backend: OpenAI Responses with a subscription via official "Sign in with ChatGPT" `gpt-6.1-sol` |
| Player input | Free text **and** speech (push-to-talk) |
| Conclusion NPC | Text in the native subtitles window with a dialogue camera and lip animation. No voice in MVP  |

## Enters in MVP

1. **Conversation.** The player approaches the selected NPC and opens the chat.
   - Write text or speak with a key push-to-talk.
   - Recognised phrase seen in chat.
   - NPC responds in the dialogue subtitles window. The answer comes by sentences so that the first words come quickly.
2. **Action.** LLM snatch up tools from the whitelist:
   - `go_to_waypoint`, `go_to_npc`;
   - `follow_player` / `stop_following`;
   - `turn_to`;
   - `gesture` (whitelist animation);
   - `give_item` (stock-only NPC);
   - `return_to_routine`.
3. **Context NPC:**
   - who is he: person from the game data (lines from `OU.BIN`, guild, schedule);
   - where is it, what time is it;
   - what the player wears and what guild he is from;
   - who is near and recent events (perceptions).
4. **Memory.** NPC remembers conversations within the save, separately for each slot.
5. **Reliability.**
   - The game is not waiting for the server.
   - If the server fails to respond or falls, NPC returns to routine.
   - The same happens when saving, changing the location, if NPC is cut down and timeout.
6. **Debugging.**  Marvin `ai attach <npc>`, `ai detach` and `ai status` commands, server log.

## Not coming (in after MVP)

- Voice NPC (TTS): made over MVP, see "Midstones". The voices of the original actors are cloned only for the game (user decision 2026-10-27): snapshots of the plot characters cut `tts-service/scripts/voice_snapshots.py`, Inworld clones the voice from the snapshot. Shorts remain on fictitious voices.
- A few AIs-NPC conversing NPC amongst themselves.
- Generation of quests, creation of new NPC and items, combat AI.
- Gothic 1, build under Windows, adapter for Union.

## Preparedness criteria

- 10 minutes of conversation (text and voice) without falling or hanging.
- From the end of the phrase to the first words on the screen is no more than 3 s, from text input no more than 2–3 s It depends on the model and the backend.
- NPC performs at least 5 types of actions correctly and returns to routine.
- Memory is experiencing retention and loading.
- If the server is stopped, the game will continue to work, and NPC will return to routine within a few seconds.

## Architecture

```
┌──────────── Gothic2Notr (C++, fork) ─────────────┐      ┌──────── ai-server (Python) ────────┐
│ ai_bridge/                                        │      │ ws-gateway  ── sessions / saves    │
│  ├ IO-flow: WebSocket-client, line in/out     │ WS   │ npc-brain   ── persona, memory     │
│  ├ dispatcher: command-sharing ◄──┼──────┼► orchestrator (LLM + tools)         │
│  ├ npc-controller: attach/detach, action, timeout │   │ llm-adapter ── API / subscription / local│
│  ├ snapshot/events: NPC, player, world, perception   │      │ voice-in    ── microphone-recording PTT│
│  ├ chat-ui: insertion, PTT, UTF-8               │      │ storage     ── SQLite preserve │
│  └ subtitles: replica-generated       │      └───────────────┬─────────────────────┘
│ + 30–50 lines of expansion points in the upstream code     │                      │ WS: audio → text
└───────────────────────────────────────────────────┘      ┌───────────────▼─────────────────────┐
                                                           │ asr-service (Python, process)  │
                                                           │  provider: local / external    │
                                                           └─────────────────────────────────────┘
```

- **The microphone is recording the server, not the game.** The game only sends `ptt_start` and `ptt_stop`. The `voice-in` module on the server writes sound from the Mac microphone and sends it to the ASR service. No audio capture is required to be added to the engine.
- **Expansion points in the upstream** (code-breaking):
  - flash-off (`gothic.cpp`);
  -  `externalCtrl` flag and perception interception ([`npc_perception.cpp`](../Jivat/common/world/objects/npc_perception.cpp));
  - register of generated lines in `messageByName`/`messageTime` (`gamescript.cpp:1325`);
  - jogging;
  - hook team-mates Marvin;
  - keep-up.
- ** API keys and subscription tokens live only on the server.** Fork is public.

## Adapter layer LLM

Details and sources: [research_notes/llm_adapter_subscriptions.md](../research_notes/llm_adapter_subscriptions.md).

**Interface.** One asynchronous stream of events: `text_delta`, `tool_call`, `done`, `error`. It is built on top of the official SDK `openai` and `anthropic`. Orchestras only know this interface.

**Backends:**

| Beckend | What gives | When |
|---|---|---|
| OpenAI Responses | One code for the API key and for the subscription token. Subscription is connected via "Sign in with ChatGPT" (OAuth PKCE, `stream:true` and `store:false` are mandatory, and function tools is valid) | MVP, first |
| OpenAI-compatible | Ollama, mlx-lm, llama.cpp, OpenRouter, Gemini  API key | MVP: localization model for delay comparison |
| Anthropic Messages | Claude  API key, strict tool diagrams | After MVP |
| Codex app-server | Continuous process, tools through experimental `dynamicTools` | Backup option |

**Delay.**
-  `gpt-6.1-sol` reasoning is not turned off. According to Artificial Analysis measurements, about 3 goes to the first token with even `low`, that is, the 2 budget does not fit this model alone.
- Plan: in M1, measure the latency on this Mac (p50 and p90) for `gpt-6.1-sol`, GPT-6 Luna without reasoning, local model and Claude Haiku 4.5.
- If `gpt-6.1-sol` does not fit: the first line gives a fast model or NPC plays a prepared phrase-placeholder with a gesture ("Hmm."), and `gpt-6.1-sol` leads the substantive part.

**Conditions of use.**
- Official "Sign in with ChatGPT"is allowed for personal local and open-source applications. Our case is appropriate, but this is my conclusion, there is no confirmation from OpenAI.
- Informal proxies (CLIProxyAPI, ChatMock, `chatgpt/` provider in LiteLLM) use the Codex login via a non-public endpoint. It's a grey area, we don't rely on them.
-  Claude.ai and Google subscription logins are prohibited in third-party applications. They only have API keys and API credits included in their subscription.
- No services for sharing accounts.

## ASR-service

A separate process with its own API. He knows nothing about the game or the microphone: the audio entry, the output text. Therefore, later the audio will be able to send and the game itself (for example, build for Windows or remote player), and API service will not change.

- **API.** WebSocket:
  - the client sends `start{lang, sample_rate, format}`, then audio mesh (PCM16), then `end`;
  - service responds to events `partial{text}`, `final{text, confidence?}`, `error`.
  - For providers without stream recognition, the service itself stores audio and sends it in one request.
- **Providers.** Connect via `AsrProvider` interface with `streaming: bool` capabilities and `languages`. Selected in config, you can specify a spare in case of error or timeout.
- **Candidates for evaluation in M3.** You need to compare delay and quality in Russian:
  - local: Whisper family per MLX, faster-whisper, Vosk;
  - external: OpenAI transcription, Deepgram, Yandex SpeechKit, Google, ElevenLabs.
  -  MVP will be enough for one local and one external.
- **Common pattern of providers.** LLM, ASR, and later TTS are arranged the same: interface, registry of providers, config, spare provider, delay metrics.

## Protocol (draft)

- **Game → server:** `hello`, `snapshot`, `event` (perception, dialog_open, player_text, action_done, action_failed, world_changed, saving, loaded), `ptt_start`, `ptt_stop`.
- **Server → game:** `attach`, `detach`, `action{id,npc,type,params}`, `say{npc,line_id,text}` (propose), `transcript{text}`, `status`.

## Volume of work

| № | Package | Days |
|---|---|---|
| 0 | Environment: game files on Mac, launch, debugging build | 0,5–1 |
| 1 | Core of the bridge: CMake-target, IO-stream, WebSocket, protocol, reconnection | 2–3 |
| 2 | Expansion points in upstream code (30–50 lines) | 1–2 |
| 3 | Status and flow of events | 1–2 |
| 4 |  NPC: attach/detach, Actions, Timeouts, Boundary Cases | 3–5 |
| 5 | Dialogue in the game: input field, cp1251, subtitles, start of conversation | 3–5 |
| 6 | Voice input: PTT in-game, microphone recording, ASR service with provider interface, 1 local and 1 external provider | 3–4 |
| 7 | Conservation and loading | 1 |
| 8 | Server core: sessions, memory (SQLite), orchestrator, action verification | 3–4 |
| 9 | The LLM Adapter Layer: Interface OpenAI Responses (API-key and OAuth "Sign in with ChatGPT"), OpenAI-compatible backend, delay measurement | 2–4 |
| 10 | Persons and Lore from game data | 1–2 |
| 11 | Playtests, prompt tuning, fine-tuning | 3–5 |
| | **Totally** | **≈ 24–38 workday** |

## Plates

- **M0 "Bridge":** ✅ 2026-10-11. The game connects to the server and sends pictures. The server takes Xardas under control, drives him through vapoins, turns, plays the gesture and returns to routine. Verification: `scripts/e2e.sh`, the protocol described in [protocol.md](protocol.md).
- **M1 "Says":** 🟡 2026-10-11, code. Done:
  - chat window in-game (T / Enter / Esc) with input of Cyrillic;
  -  NPC lines via native `AI_Output` with lip animation and gestures;
  -  LLM Adapter: ChatGPT Subscription via "Sign in with ChatGPT", API key OpenAI, local model, fake model;
  - xardas persona from his 100 original lines;
  - stream-cutting.
  
  Checked out at a fake model game (`SCENARIO=m1 scripts/e2e.sh`). Entrance to ChatGPT is working.
  
   `gpt-6.1-sol` (reasoning `low`, 2026-10-11): the first word in 2,51 s, the whole answer in 4,14 s. Before the first line on the screen about 2,6–2,8 s, that is, the criterion "≤ 3 c" is made on the verge of the screen.
  
  Remains: Manual check of chat window in game.
- **M2 "It's working":** 🟡 2026-10-11, code. Done:
  - the model receives the `give_item`, `follow_player`, `stop`, `come_closer`, `gesture`, `end_conversation` and description of the situation time, place, equipment of the hero, his inventory, who is nearby;
  - actions are performed after the line, their result is recorded in history by remark;
  - the following is not interrupted when the chat is closed and ends by itself if the hero has gone beyond 60 m or has passed 10 minutes.
  
  Verified:
  -  `SCENARIO=m2 scripts/e2e.sh`: 11 from 11 checks;
  - calling tools via `gpt-6.1-sol` (`llm-test --tools`) subscription: line, then `give_item`.
  
  Remaining: Hand-play with a live model.
- **M3 "Hearing and remembering":** 🟡 2026-10-11, code. Done:
  - **Memory.** Event log in SQLite on save branches. Every new game and every download starts a new branch. The boot is branched off from the memory position written in the save (its `ai_bridge/session` record), so NPC forgets everything that was after this save. Old messages are folded into a summary of a separate LLM request, approximately once in 25 messages. New meeting marked by the time of the game.
  - **Conservation.** NPC no longer available, chat is not closed.
  - **Voice.**  T — push-to-talk, microphone writes server. Sound streams during speech: server → ASR service (`asr-service/`, interchangeable providers) → Inworld STT (`inworld/inworld-stt-1`), backup – subscription ChatGPT. ASR-the service accepts optional name prompts in `start.hints` (iv CLI — `--hints "Кавалорн,Ватрас"`); Inworld gets the first 100 of permissible non-empty strings without repeats. With the same language and hints, the connection is reused between lines, the end of the phrase is set push-to-talk. If Inworld reads the hints back ("Innos, Innos, Innos..." to laugh), the record is recognized again without them by a separate connection (`recognizer._echoes`); remote `laughing` detector and rules for laughter markings are described in "the section How it works now".
  - **Entrance ChatGPT** packaged `libs/chatgpt-auth`. Server and ASR-service share tokens, update token goes under file lock.

   ASR measurements on 4 Russian phrases (voice Milena, 2–3,5 s), time from end of speech to finished text:

  | Provider | Location | Delay | Quality |
  |---|---|---|---|
  | `voxtral`: Voxtral Mini 4B Realtime, speech-flow | GPU-server, RTX 3090, vLLM 0.31 | **0,32–0,34 with** |  4 is correct, "so is" Xardas |
  | `voxtral`, all audio after the release of the key | there | 0,67–1,10 s | same |
  | `chatgpt`: subscription, Realtime API, `gpt-realtime-whisper` | OpenAI | 1,24–1,45 s | same |

  - With 2026-10-21, the default is `inworld`, a spare — `chatgpt`. Voxtral remains in the code and on dev-ubuntu, is selected explicitly through `--provider voxtral`.
  - While the key is pressed, the chat shows the text recognized on the fly.
  - We do not run local models on MacBook, this is a solution 2026-10-11. Parakeet  MLX-Whisper tested and removed.
  - Voxtral deployed on a GPU server as a `gothic-voxtral` user service, the files for deployment are located in the `asr-service/deploy/voxtral/`.
    - It first ran on vLLM and took up about 13 GB of video memory.
    - **2026-10-11 transferred audio.cpp**: quantization of Q4_K, ~3,5 GB of video memory. The answer comes via 0,14 with after the end of speech instead of 0,33–0,38 s, the quality on 16 phrases is the same.
    - vLLM for ASR removed. Discussion: [research_notes/voxtral_memory.md](../research_notes/voxtral_memory.md).
  - The internal voice endpoint Codex (`chatgpt.com/backend-api/codex/realtime`) does not allow our token (403). Officially, through subscription Realtime API.
  - Normal `/v1/audio/transcriptions` subscription does not allow (401), audio on the input `gpt-6.1-sol` also does not accept.

  Measurement of 2026-10-21: 14 Russian phrases, sound was served at the pace of speech by chunks on 100 ms. Inworld without prompts accurately recognized 6/14 phrases, with hints of names - 10/14, with case forms ("Lotar", "Khorinis") - even better; Voxtral same-spoken — 6/14.  Inworld delay from end of speech to final text - 0,20–0,22 versus 0,15 s Voxtral. The opening of the connection takes 0,5–1,4 s; configured connection lives in a simple minimum of 5 minutes thanks to pings, simple between phrases is not charged.

  Tested at the game:
  - `SCENARIO=m3 scripts/e2e.sh`, 5 from 5. Scenario: conversation, saving to the slot, more conversation, downloading this slot. After downloading, Xardas remembers only the conversation until saved. The phrase from WAV at real pace through Voxtral is recognized as 0,33 with after releasing the key (via subscription - 1,54 s), and Xardas answered it.
  - Regression m0 7 from 7, m2 11 from 11.

  Remaining: Manual voice check from the microphone in the (game holding T).

  **Delayed response (after M3):**
  - The text of the answer goes to the chat immediately, as the generation (`chat_text`), without waiting for the end of the sentence.
  - When voiced, the first line is terminated on the first comma (from 12 characters) or approximately on the 10 word, but not on a service word like " c or and ".
  - Live Measurement on the Game (`gpt-6.1-sol`, VoxCPM2): the first line through 0,47 with after the first token (formerly 0,5–0,9 s), voice through 0,15 s.
  - Main delay - first token `gpt-6.1-sol`: 2,5–4,6 s, depends on the load. There is no mode without reasoning in this model.
- **M4 "playtest":** ✅ 2026-10-11, closed by the owner of the project. Not separately checked: autotest to stop the server in the middle of a conversation and 10-minute run without stopping.
- **Voices NPC (TTS)** — it was previously on the list of "after MVP", it was done 2026-10-11.
  - **2026-10-27, cloning:** the live run of the user on the real account ended with `4/36 ready, 32 failed in 183.3s`: Inworld answered 429 after two cloning requests per minute. Added waiting for specified Inworld delay with the margin and repeating the same voice, up to six attempts. Fix check – Mok transport with 429 on every third request and sleep replaced, without new real requests; first 36 Vote Preparation – 18–20 Minutes.
  - **2026-10-27, re-start:** pre-made clones from the previous set are available before checking the source through `storygraph`; the modified set is replaced after reassembly. Preparation clears the remaining `.snapshots-*`, including when the fingerprint is matched.
  - **2026-10-27, revision:** remote clone returns only its character to the invented voice without turning off Inworld; the Clone instruction contains only `style`. Manual `serve` without `--game-dir` reads the finished set again, and errors in individual snapshots do not cause re-slicing of the unchanged source.
  - **2026-10-27, training:** `serve --game-dir` in the background, cuts snapshots with its own PCM16/IMA ADPCM decoder and sequentially prepares clones Inworld; before ready, the lines use an invented voice. The installation print and the algorithm version prevent unnecessary slicing, progress gets into the launcher log. Check on the real game: 36/36 snapshots for 88,1 s, the maximum difference in the duration of 0,09 s the; synthetic IMA standard — 0 LSB. Simultaneous Exports of `storygraph --json` Server and `--ou-messages` TTS Ended with Code 0.
  - **2026-10-27:** original voices of the story NPC are connected only for the game: snapshots and aliases from the local manifest, a separate cache of clones, a preliminary command `clone-originals`, a service switch and a launcher. Shorts keep made-up voices alive; non-cloning providers receive them when rolling back. Fixed delay of ready-made voices in parallel cloning: cache reads to lock, cloning lock and Voice Design separated; checking – Mood with delayed cloning of 2 with and the first chunk of the finished voice before the end of the clone.
  - **How it works.** Provider - Inworld TTS-2, there is no default spare (before 2026-10-27 they were VoxCPM2 on a GPU server; switch on `--fallback voxcpm`). In the game storytelling NPC from the manifest, they speak clones of original voices on (snapshots user decision 2026-10-27). For the rest of NPC and shorts, the voice is created from the text description of the persona and cached; when you roll back to another provider, you also use a fictional voice.
  - **Speed on RTX 3090.** First sound via 0,07 s, RTF near 0,5 (synthesis twice as fast as speech), video memory around 7 GB.
  - **Stream reproduction.** The voice goes into the game in pieces, and the engine starts playing it along with the line. The length of the line is first evaluated with a margin and refined when the synthesis is completed.
  - Tested on-game (`SCENARIO=tts TTS=voxcpm`): first sound via 0,15 after request; the first line began to sound when 480 ms sound came from 1120. No remark, all lost completely. Before the stream, the first line waited for complete synthesis, about 0,6 s.
  - **Verified:** `SCENARIO=tts TTS=voxcpm scripts/e2e.sh`, all the lines came to the sound game. Intelligibility verified by reverse recognition via Voxtral: all lines are correctly recognized except for the emphasis "in Khorinis".
  - ** ChatGPT subscription for TTS is not yet valid.**
    - Our Own Token: `/v1/audio/speech` responds 401. Realtime-sessions open, but any generation falls from `server_error`.
    - Voice Codex ( `codex` provider, experimental). `codex app-server` it is logged in via subscription and raises realtime session over WebRTC: only this transport works without the API key, v3 protocol, voice mode ChatGPT (`spruce`, `cove`, `juniper`…). Our credentials code doesn't see. Technically everything works: the session rises beyond 8 s, the first sound through 1–2 s, the line comes in real time.
    - But it's a conversational model. `appendSpeech` she gets as a result of the agent: reads the text and continues to say his ("I was afraid that the forest took you ..."), and with another instruction replaced the text with a fictional one. There is nothing to interrupt it except to stop the session, so the following lines are shifted.
    - Therefore, `codex` is not included in the chain by default, it is switched on manually (`--fallback codex`). The API key is available to the provider `openai`.
  - **Cloud provider `inworld`** (Inworld Realtime TTS-2,  `INWORLD_API_KEY` key in `.env`)added 2026-10-11. Selected by [comparison of TTS providers](../reports/Сравнение%20TTS%20провайдеров%20для%20NPC.md).
    - The invented voice NPC is once created from the description of the persona (Voice Design, about 4 s a persona). It is then published in the Inworld library and remembered locally. Without publication, the synthesis responds "Unknown voice". Original voices of the story NPC in the game are cloned from snapshots separately from the invented ones.
    - Missing voice (deleted or key to another workspace) is recreated.
    -  `voice=Dmitry` option takes the ready voice, and the description of the person then sets the pitch. In the 21 library, the Russian voice; the role of Xardas is suitable for Dmitry and Nikolai.
    - Measurements from this Mac: first sound through 0,2–0,5 s, synthesis in 4–5 times faster than speech, Flash — 0,2 s Sometimes the first sound comes later to 1,2 s the first sound.
    - Hold 2 for minutes: With the new TLS connection, the first sound came to ~1 with a later.
    - Tested on game (`SCENARIO=tts TTS=inworld`): 3 cues from 3 voiced by stream.
    - The intelligibility is checked through Voxtral. Numbers are pronounced and bent correctly ("three scrolls and two hundred and fifty gold"), and the names Innos, Beliar and Khorinis are recognized with distortions. Stresses in names need to be checked by ear.
    - Line Mood (2026-10-12) sets the feed: `style` field of the service request ("say angrily, with irritation and force")  `instruction` Inworld. Same voice, same pitch. One sentence of Xardas: an angry remark on 7 dB louder and higher (146 Hz vs. 108 in calm), frightened slower; the first sound is not later than about 0,5 s
  - **Default chain: `inworld` → subtitles** (with 2026-10-27;  `inworld` → `voxcpm` → subtitles, below – measurements of the time).
    - The dropped provider skips until background check (`warmup`) sees it working again: after 5 s, then the interval doubles to 2 min. So the lines don't wait for him to say no.
    -  Inworld Testing – Line with Non-Existing Voice. It's free: Inworld is failing to fusion, first because of credits (402), then because of voice (404). The list of votes is not suitable for this: he also receives an empty score, and after each check, the next line waited for 402 (0,2–0,4 s) to refuse before the reserve vote (2026-10-15).
    - If both are not available, the service immediately responds with an error, and the 30 server sends lines with subtitles.
    -  3 connection timeout with: to Inworld and to VoxCPM2 (via Tailscale, the GPU server is not responding and the connection is hanging).
    - Checked live: everything is available, says Inworld; Inworld unavailable - for 3 c it is excluded and the lines go through VoxCPM2 (first sound 0,09 s); both are not available, but the error is "no voice".
    - Feeding (`style`): Inworld — `instruction`, VoxCPM2 – controlled cloning of `(style)текст` with reference voices (evil 3,6 dB line louder and higher, frightened at 5 dB; weaker than Inworld; Voxtral it recognizes only the phrase itself, the instruction does not sound out loud), OpenAI — `instructions`. Volume learning only from lines without pitching: the angry line stays louder, and the next calm one doesn’t become quieter.
  - **VoxCPM2 on audio.cpp** (2026-10-13, decision-making). PyTorch-server replaced by `audiocpp_server` with Q8_0 GGUF. Protocol, address and votes NPC former `server.py` bridge between TTS-service and audio.cpp.
    - Video memory 3,1 GB instead 7,8.
    - Synthesis faster: RTF 0,26–0,31 on 3–6 lines with, was 0,54.
    - First sound later: 0,31 instead of 0,07 (audio.cpp reassembles graphs for each query). It's like the Inworld.
    -  Voxtral legibility is almost the same: CER 4,8% vs 3,2% in bf16, errors in the same names.
    - Detailed: [voxcpm_memory.md](../research_notes/voxcpm_memory.md).
  - **Next steps:** voices NPC.
- **M5 "Agent cycle":** two models in symbiosis – fast, smart, economical. Detailed: [npc-agent.md](npc-agent.md).
  - **Fast circuit - a behavioral model** (Strands Decider 2B, 0,03–0,1 s). The basis of life NPC: body, reactions to the world, threats and combat, then routine and habits. It reacts immediately and can call a large model in parallel.
  - **Slow contour - a conversational model** (`gpt-6.1-sol`, 3–5 s). Conversation, words in incidents, strategy. The body does not control: it transmits intention (goal, whom to count on, attitude to the hero, agenda) and promises (give the object, end the conversation).
  - **Code** checks the promises before the game, decides when to call the big model (apparently, someone will hear, once the incident, the budget), discards its late answers and releases the beaten NPC to the scripts.
  - **Where the fast model is weak, we train it.** Now it is a threat (55% vs 100% in `gpt-6.1-sol`) and the question "of whether to call the big model".
- **M5a "Cycle of stroke":** ✅ 2026-10-11. Made on a server, works for NPC under control (in chat or following a hero).
  - **Going to 3 steps.** The result of the call is returned to the model in the same course. The model’s response, along with encrypted reasoning (`store=False`) goes into the next step. On the subscription token it is verified (`llm-test --probe-tools`): continuation does not spend tokens on reasoning. Cash Prompt on the subscription is not included.
  - **Intentions instead of body tools.**
    - Tools: `set_intent`, `give_item`, `end_conversation`, `recall`; `gesture`, `follow_player`, `stop`, `come_closer` cleaned.
    - Checks on the picture: the object is and is not wearing, the target is near. The model receives a refusal immediately and recovers in the same process.
    - Intention is stored in memory and its agenda is passed to the scheduler NPC.
  - **Incidents.** Events add up to an incident. Fast circuit picks body reaction and gesture in pause while the big model thinks. The fight and the run are still in the shadows (in the track), because the bridge can not do it. The code decides whether to call a conversational model. The objectives of the incident are removed when it is over. Second hit for 10 with releases NPC to scripts.
  - **Budget:** 6  NPC and 20 calls per minute to the server for calls that no one has asked for.
  - **Circuit** each step and each reaction in the `<data>/traces/`; `gothic-ai replay` sprints the recorded move on another model.
  - **Verified:**
    - 113 test-test;
    -  `SAVE=… SCENARIO=m5 scripts/e2e.sh` — 7 from 7, with a stub and live decider;
    - regression m0 7/7, m2 11/11, m4 10/10;
    -  `gpt-6.1-sol` 's live run found three errors, they were fixed: rough `recall` search, agenda wiping, unshooted incident targets.
  - **Live decider on chat-NPC**  31–100 ms, but uncertain (0,2–0,4): no reactions. This is material for M5d.
- **M5b "Bridge and engine":** ✅ 2026-10-12, protocol v6.  NPC 's body has everything that the fast circuit will control:
  - **Threats from others.** `npc_event` not only does he report the actions of the hero:
    - `monster_near` — NPC smells a hostile monster;
    - `monster_attack` — the monster is attacking NPC or someone nearby;
    - `npc_attack` — another NPC hits that one NPC;
    - `hero_attacked` — someone hitting a hero.

    The event has a `other` (symbol of the attacker) and `other_name`.
  - **Perceptions as in the original.** The engine now generates `PERC_DRAWWEAPON` when the hero pulls out a weapon, and `PERC_ASSESSTHREAT` when he targets NPC: the guards and others respond to their scripts. `ASSESSGIVENITEM` not made: there is nothing to give NPC except trade.
  - **New actions** captured NPC (`action`) and free (`npc_act`):
    - `fight`  `flee` - native fight and flight of the game (`ZS_ATTACK` / `ZS_FLEE`). The bridge captured by NPC gives the scripts for the period of state, then takes it back;
    - `draw_weapon`, `remove_weapon`;
    - `say_svm` — eulogist;
    - `start_activity` —  `ZS_*` at a point on N game minutes;
    - `set_routine` — erroneous.

    Targets with a common symbol (monsters, `WOLF`) the bridge takes the nearest living ones.
  - **Schedule of arrangements:**  `routine` returns routine records, scripting options, and current status NPC.
  - **Remarks of free NPC.** `say` it also works for NPC without capture. With `overlay`, a line sounds on the go, past the AI queue: NPC keeps running or fighting. The server gives such lines one by one; the emergency response to the incident is on the move.
  - **Fast contour.** The options of "fight", "run", "retreat" are now feasible. With 2026-10-13, they are applied by default; `serve --no-apply-threats` they leave them in the shadows, only on the road.
  - **For tests** (`-devmode`): `debug spawn` creates a creature between NPC and the hero, `debug player_weapon` forces the hero to reach or remove the weapon.
  - **Checked in the game, `SAVE=… SCENARIO=m5b scripts/e2e.sh` — 14 from 14:**
    - Xardas felt the hero's naked weapon with 1,7 m;
    - the event `monster_near` came to the drafted wolf, and when the wolf attacked the hero, the wolf was killed — `hero_attacked`;
    - free Xardas killed a wolf for 2–3 s a;
    - captured: Takes out and removes a weapon, says a SVM line, kills a wolf for 4–10 s ("target down"), runs from another wolf - and all the while remains under control;
    - the line on the move started through 0,05 s.bye NPC he was walking to his place, and the usual line was waiting 5 s;
    - schedule read: `ZS_READ_BOOKSTAND` in tower, 5 variants. Xardas sat by the fire, `set_routine START` brought him back to the book counter.
  - **Regression:** m0 7/7, m2 11/11, m4 10/10, m5 7/7.
  - **What's it that turns out:**
    - while NPC is running, the engine does not take speech from its turn, so the usual line of free NPC is waiting for it to arrive;
    - the fight in the far corner may not start if the goal is not reachable: then the action ends on time;
    - the TTS voice streaming line on the move was not checked on the game, only with subtitles.
- **M5c "Fast contour leads the day":** ✅ 2026-10-12. Free NPC Not in a chat room or following a hero, but now a behavioral model rules (g5, trained in M5d), and scripts became a backup. Detailed: [npc-agent.md](npc-agent.md#free-npc-m5c).
  - **Threats from others are solved by a fast model, and the first one is the first.**
    - The bridge delays the threat perception of NPC scripts (Protocol v6: `threat_control`, `perception_held`, `hold_verdict`): Monster near or growling, monster or NPC attacked.
    - The model responds in an urgent lane: fight or run (native battle of the game), call for help or guards.
    - Scripts don’t get threatened only if the model confidently takes over the body (fight, flight). Otherwise – screaming, uncertainty, no response for 0,6 s, server is disconnected – scripts react as usual.
    - The crimes of the hero remain in the scripts: the reworking of crimes and reputation – separately, later.
    - The events of the bridge were renamed as scenes in which g5"was taught: The wolf comes"at "you, The wolf attacked"you, "Near the fight: …".
  - **Free words NPC.**
    - After an urgent reaction or threat, the planner asks for a response `escalate` (0–4).
    - From the average 2,5 level, the conversational model speaks for NPC on the go if the hero is closer to 20 m or sees NPC, no more than once in 30 s, within budget.
    - The model knows what happened and what the body has already done. It is only available in `set_intent` and `recall`.
  - **The End of the Threat.**
    - Bridge reports `monster_killed`: Monster killed by hero, other NPC or himself NPC. The hero’s blows to the monster no longer come as his attack, and the murdered monster as murder.
    - The threats from this monster are removed and in a state of being left behind as it was for NPC ("The Wolf Who Attacked You").
    - If a hero is killed, NPC can thank him, the attitude to the hero is asked again.
    - Events during the battle (weapons in hands) accumulate and are resolved immediately after it.
    - If NPC spoke of a threat and it was over, it gets another short line, even below the `escalate` ("threshold and the wolf wasn't that scary after all"). The scripts and so end their victory with a standard phrase, so the scheduler does not add his comment-commentary to it.
  - **Words and body together.**
    - Call for help takes body: NPC screams on run and runs away from threat. Scripts do not receive a threat and do not lead him into a fight. He does not run to the hero: next to the hero, the game starts an important dialogue NPC.
    - The goals of the conversational model for free NPC ("run", "fight", "seek help from X") are performed by the body through the scheduler. When there are no threats, the target is removed.
    -  `SCENARIO=rescue` and `rescue_self` (Malet, Wolf, Shepherd; he is killed by a hero or by Malet himself):
      - with live g7 and gpt-6.1-sol — 8 from 8, two runs in a row: scream and run, words on the run, then gratitude (you"killed the wolf - now I and the sheep are safe!") or your victory ("you coped, and I thought - will eat!");
      - with a live g5 body faithful (flight, gratitude), but `escalate` 1,4–2,5, below the threshold, and no words.
  - **Day NPC.**
    - Once in a game hour (≈4 min), the quiet NPC chooses to take a class for the next hour: from its schedule ( `routine` request) and the habits of the person.
    - Other options are not offered: they are plot (ritual, death).
    - The choice becomes `start_activity` for an hour, then the order goes by itself.
  - **Alive g5:**
    - threats: peasant calls for help, militiaman and Xardas fight with wolf (0,93–0,95), mercenary - with orc (0,97); `escalate` 3,2–3,5, when the NPC itself was attacked, and around 1, when the monster is only nearby;
    - at the bottom: a peasant works in 15:00 (0,93), in 19:30 he drinks beer by the fire (0,88), an innkeeper sleeps in 23:30, Xardas thinks about dragons (0,51).
  - **Tested at the game:** `SAVE=… SCENARIO=m5c scripts/e2e.sh` — 4 from 4, with a stubbed behavioral model. Xardas chose the occupation from his day. Wolf: Threat held, via 0,1 with body engaged, `server` verdict, then words on the move.
  - **Regression with a live model:** m0 7/7, m2 11/11, m4 10/10, m5 7/7, m5b 14/14.
  - **What's it that turns out:**
    - scripts respond to the threat in the same frame, so without interception, the fast model was always late;
    - " g5 is often unsure of the monster next to and then the scripts react, and I am sure that the attack is not safe;
    - xardas has one lesson (book stand), his day is diversified habits.
- **M5d "Advanced training of the fast model":** constant cycle, first iteration of 2026-10-12: g5 ([decider-service/tuning](../decider-service/tuning/README.md)), 97% reactions, question `escalate`.
  - Scenes from the generator and from the tracks of the game; the standard gives `gpt-6.1-sol` on 10 scenes per call.
  - LoRA open-source Strands recipe on a GPU server, around 11 h.  GPU services are stopped and windows are matched.
  - The new version will only roll out if it is better on eval and no category has sunk more than on 2 p.
  - After further training, the question of "whether to call a large model" goes to the fast model.
- **M5e "Live conversation":** ✅ 2026-10-12, protocol v7. Chat window no longer: conversation is world events, not mode. Detailed: [npc-agent.md](npc-agent.md#live-conversation-m5e).
  - **Rationale.** The window took away the keyboard and mouse, so the hero stood there. NPC he was in the process of being shut down, and his schedule was shut down. Push-to-talk it only worked in an open window.
  - **Engine and bridge:**
    -  T Holding Anywhere – Voice; all keys except T go into the game, the hero runs and fights while he speaks. `ptt_*` focal;
    -  T opens the input bar at the bottom; the keyboard is occupied only while it is open;
    - the phrase of the hero is visible with the subtitle "You -> Name: ...", the addressee calls the server;
    - `hush` cuts NPC: voice, unspoken lines, subtitles;
    - photo on request and for free NPC;  `npc_roster` is the script state of NPC and is it;
    -  `debug ptt` and `debug type` – T key and player path input string, `debug player_goto` – hero transfer.
  - **Server** ([talk.py](../server/src/gothic_ai/talk.py)):
    - **who's told, decides the code:** name in phrase in any case → focus → current interlocutor closer to 8 m → the nearest NPC in front of the hero;
    - **conversation** — softness. Ends with NPC 's farewell or when the hero is further 10 m and 20 from silence;
    - **chatter-body** chooses a fast circuit (new `posture` question): listen, continue with class, walk next to, leave. If the model is not sure, the code decides: the standing listens, the busy continues;
    - **lineage:** hearing, normal, gestured; otherwise;
    - **grab** — only as long as the body has something to do: listen, walk next to, give the object, follow the hero;
    - **interruption:** the hero spoke - the line is cut off, in memory there is only what was said and the remark "broke down";
    - **witness**  10 m remember the phrase of the hero without a call LLM;
    - **the hero's actions in the middle of a conversation** (weapons, strike, left without listening to) them fall into the memory of the interlocutor;
    - while NPC is in conversation, the planner does not touch his body, except threats.
  - **Don't touch** quest dialogs of the game (action key and answer options): they are scripted and remain modal.
  - **Verified:**
    - 137 test-test;
    -  `SAVE=… SCENARIO=m5e scripts/e2e.sh` — 7 from 7: line by focus, voice by name, sword in the middle of conversation interrupting (said 78 of 315 characters), witness, end of conversation at 16 m, going NPC answered on the move;
    - regression: m0 7/7, m2 11/11, m3 5/5 (voice now on a new path), m4 9/9, m5 7/7, m5b 14/14, m5c 4/4, tts 2/2;
    -  g5 live on `posture`: 23–87 ms, 6 from 8 scenes as expected; the model is drawn to "listen" – the material for M5d.
  - **Not checked on the game:** what do the input string and subtitles look like (play in the background), the streaming voice break TTS.
- **M6 "Knows the world":** ✅ 2026-10-12. NPC he knows the world from the original scripts, and only to the extent that the plot has reached this point. Detailed: [npc-agent.md](npc-agent.md#knowledge-of-world-m6).
  - **Basis — [plot-line](story-graph.md)** (0–5 steps, from the adjacent branch, already in `main`). The second analysis of scripts was not needed, the bridge and protocol did not change: `story_state` and the new protocol were enough `story_eval`.
  - **He knows NPC:**
    - dialogues with lines and answers;
    - the quests that these dialogues move or read;
    - conversations of their own circle - ambient "What's new?" in the guild, voice and world, as they are distributed by scripts.
  - **Filter by story, not by situation**, three-valued:
    - the chapter, variables, others' heard dialogues and deaths are known;
    - things, time, distances are unknown and nothing is hidden;
    -  NPC is the course of the conversation, but what awaits its future dialogue is hidden with it.

    The "result:" (was the hero)heard, "you can tell,"hidden" the (future).
  - **Model sees** in each course, the block "What You Know" (1,5–3 thousand characters): the chapter that the hero has already heard, what can be told, the affairs with the state of the quest, the rumors of the circle.  `recall` gives the whole topic, it looks for both conversation memory and knowledge. The rules of the person – "you do not know the future". Biography of Xardas - only the personality and past.
  - **Verified:**
    - 219 autotests, including 7 for knowledge, one on the real graph of the game;
    -  `SAVE=… SCENARIO=m6 scripts/e2e.sh` — 5 from the game 5:
      - Xardas in 1 chapter knows his conversation about Innos' Eye and no chapter topics 3;
      - the dialogue played from the menu became the hero heard "it in the next move";
      -  `KAPITEL = 3` opened with "I'm Back from the Valley of the" "Mines and What the hell happened here.?";
      - Lobart knows the work on the field and what the inhabitants of the surrounding area say;
      - `recall` it's a whole new thing;
    - regression m0–m5e, rescue, graph, lie, repair, vlie, vcheck, rumor, amends, tts – all green.
  - **Alive `gpt-6.1-sol`**, knowledge-based and non-knowledge-based testing:
    - **"What do I do now?"** Xardas answered with knowledge according to the canon: to Khorinis, to the paladins, beyond the Eye of Innos, and sorcerers should not know about him. Without knowledge, I "invented talk to Vatras".
    - **"How much you'll pay for turnips?"** Lobart answered with knowledge exactly as in "the game: Five gold or clothes ten cheaper.". Without knowledge, "Pick it up first, and we’ll see.".
    - **The future** ("what will happen to"the "Eye, Who are the"Seekers, How many"dragons?) did not reveal any variant.
    - **Delay.** API today is slow: 5–7 from to the first word with and without a block. There is no noticeable difference due to the block.  `recall` adds around 4 c, and the model calls it for the details of the topic.
    - **Failures.** Two moves from ~20 ended on the API side: once 40 with no response, once empty second step after "Hmm…". Repeats passed. After that, the turn had a timeline: 15 with the model response, one step repeat ([npc-agent.md](npc-agent.md#the-progress-of-the-conversational-model)).
  - **Not done:**
    - books and letters (`ItWr_*`) - the graph does not raise them;
    - lines inside opaque assistants (training, theft);
    - who lives where ("Where to find Hagen?") - only what is in the conversations of the circle;
    - the constant "What’s new?" could have heard a version of the previous chapter.
- ** NPC tools, first wave** ([npc-tools.md](npc-tools.md)): the transaction is conducted by the session of the plot graph, the protocol v10.
  - **Perception of NPC (step 4):** ✅ 2026-10-12, protocol v11. NPC sees motor vision, calls friends by name, describes strangers by armor. Detailed: [npc-agent.md](npc-agent.md#perception-npc).
  - **Place names (step 5):** ✅ 2026-10-13. 388 the islands are named in Russian and English from the points of the world and orders: "in the forge of Garada" instead of `NW_CITY_SMITH_FIRE`. Detailed: [npc-agent.md](npc-agent.md#place-names-step-5).
  - **Memory of what you saw (step 6):** ✅ 2026-10-13, protocol v12. NPC he remembers where, when and how he saw the hero and friends, and from this memory, the lie is caught "I was in the city all morning.". `check_claim` he looks at the eye, not at the distance. Detailed: [npc-agent.md](npc-agent.md#memory-of-what-you-saw-step-6).
- ** NPC tools, second wave** ([plan](npc-tools.md#second-wave-plan)):  1, 2, 5–7 leads this session, 3–4 (witness, meeting) leads parallel.
  - **Initiative (step 1):** ✅ 2026-10-13. NPC he is the first (to speak and to) speak with the first to speak; whether to approach, decides a fast model by nature, the code insures the plot, important script dialogues and quota. Detailed: [npc-tools.md](npc-tools.md#done-initiative).
  - **Two at the hero (step 2):** ✅ 2026-10-13, protocol v15. The rumor of the hero’s lies, passing from one NPC to another next to him, sounds like a scene: 2–4 lines in turn, with their voices, each other; the hero can interrupt and ask. Away - as before, by fact. Detailed: [npc-tools.md](npc-tools.md#done-two-in-front-of-a-hero).
  - **Be from care (step 6):** ✅ 2026-10-13, shadowy. Menu of the hour of the fast model: classes of your routine with time and place and hikes on worries - tell the news to a friend (when the hero is a scene of the step 2), pray after the death seen, drink down the loss in the tavern; every trip leaves a fact. Dead options removed, planner corrected. g8b the reason for the trip is not noticed, so the menu was first written in the track. With 2026-10-13, it is applied by default, the measurement of the day on the pre-trained g9e is not yet available; `--no-apply-day` shadow. Detailed: [npc-tools.md](npc-tools.md#done-household).
- **Timeout of the move:** ✅ 2026-10-12. Model silent 15 s – step is asked again, once in a turn.
- **Remarks in battle:** ✅ 2026-10-13. In battle, the line is spoken by a fast local model (Gemma 4 12B on llama.cpp, `gothic-gemma`) and `gpt-6.1-sol` only works in the same way. Its cache is heated by NPC history in combat, so the first word comes via ~0,4 with instead of 3,7 with the first word. Included by default (same where decider; `--no-quick` switch off). On the game, m5 — 8 from 8.  2026-10-14 Gemma speaks the first words to the hero's phrase and the response to the order; behavioral model left only body, background sounds removed. Detailed: [npc-agent.md](npc-agent.md#remarks-in-battle-a-fast-model).
- **Next steps:** a lot of NPC, template quests, storylines - in [study](../reports/Выбор%20базы%20для%20ИИ%20в%20Gothic.md) and [plot](story-graph.md) (director).

## Risks

- **Delay `gpt-6.1-sol`.** About 3 from the first token. Solution: a phrase-placeholder from a behavioral model, and in battle the line says a fast local model, Gemma 4 12B ([npc-agent.md](npc-agent.md#remarks-in-battle-a-fast-model)).
- **"Sign in with ChatGPT" still in preview.** Protocol and rules may change. The adapter allows you to quickly switch to the API key.
- **The divergence from upstream.** Do not touch `nextAiAction` and save format, all expansion points are decorated with signals.
- **Schedule and perceptions.** Sleep and `set time` teleport NPC. More distance 30 m NPC neither speaks nor perceives.
- **Coding.** The text of the speech and subtitles is stored in UTF-8. Font uses spare glyph for symbols outside the atlas coverage.

## Open questions

- Keys: voice and input string on one T (hold anywhere and short press, M5e). If it is uncomfortable, the voice can be put on a separate key.
- What is your ChatGPT (Plus plan Pro)? It depends on the limits and access to Ultrafast.
