# Gothic AI threat model

What we protect, from whom, where the boundaries of trust are, what protections already exist and where the gaps are. People read the document and automatic security check Codex: the path to it is indicated in its settings. Vulnerability reporting policy and short list of rules for review [`SECURITY.md`](../SECURITY.md).

The document describes `main` as 2026-10-31. PR, which adds a listening port, bridge command, secret, file uploader, download, model tool or deletion of files in scripts, rules and this document.

The roller tool lives in a private repository `kaifaty/gothic-shorts`.

## System short

Gothic AI — single-play.  Jivat engine with AI bridge and Python services work on the player’s computer, models – from external providers or on their GPU machine. Detailed map — [`docs/README.md`](README.md).

| Part part | Where does he work | Connection |
|---|---|---|
| Game `Gothic2Notr` (Jivat + `ai_bridge/`) | player |  WebSocket client to AI server, `ws://127.0.0.1:47817` (`GOTHIC_AI_URL`) |
| AI server `gothic-ai serve` (`server/`) | player | listener WebSocket `127.0.0.1:47817`; it is available for LLM, ASR, TTS and GPU services |
| `asr-service/`, `tts-service/` | player | listen to WebSocket `127.0.0.1:47819` and `:47820`; clients to Inworld and OpenAI |
| `libs/chatgpt-auth/` | player |  ChatGPT: OAuth PKCE, listens to the entrance `127.0.0.1:47818` |
| Launcher `launcher/` (core on Python, window on the Tauri) | player | port fails; the window speaks to the kernel with JSON strings through stdin/stdout |
| Decider, Gemma, Voxtral, VoxCPM, `body-service` | GPU-machine | HTTP, WebSocket  TCP JSONL without encryption, the address inside VPN |
| Ryzen, network storage, queue `gq` | machine-building | ssh, rsync, file-file |
| GitHub: repository, Pages, Windows issues and Linux | GitHub | `pages.yml`, `release.yml` |

The player on Windows and Linux comes archive from the `release.yml`. The player does not need a compiler. Python and the wheels put `uv` strictly on `uv.lock`.

## What we protect

1. **Player and Developer Computer.** Alien code must not be executed. Files outside the game folders should not be read outward, changed or deleted.
2. **Secrets:**
   -  ChatGPT entry tokens `~/.config/gothic-ai/chatgpt.json`;
   -  API (Inworld, OpenAI) keys in the `~/.config/gothic-ai/secrets.toml` launcher or in the `.env`;
   - ssh-access to development machines.
3. **Quotas and player money:**  ChatGPT subscription, Inworld TTS paid subscription and STT.
4. **Player privacy:** voice from microphone, lines, memory NPC (`memory.sqlite3`), stroke tracks (`traces/`), magazines.
5. **Public repository.** It should not be private: VPN addresses and machines, mail, tokens, `AGENTS.local.md` content, personal paths.  Piranha Bytes files should not be in it either: it is a license issue, but it is checked by the same review.
6. **Integrity of issuance:**  Windows archive and then content packs ([`content-delivery.md`](content-delivery.md)).
7. **Development infrastructure:** data and weights on Ryzen and in network storage, GPU machine services.
8. **State of play:** world, preservation, plot. Below all: single player.

## Who's attacking

| Whoa | What can |
|---|---|
| Web page in the player's browser | open WebSocket to `127.0.0.1` to service ports: The browser allows such connections from any site, but always sends `Origin` pages |
| Author of a foreign file | give the player a save, mod, content pack, GLB, texture or scale file |
| Network between player and provider | listening or subtracting traffic without TLS |
| Member of VPN Development | refer to GPU machine services: they do not have authentication |
| External author of PR, hacked addiction or GitHub Action | change code, agent rules, scripts for development machines or release assembly |
| The model (LLM) | give away anything: an error, fiction or the result of prompt injection from the player's lines and stored memory. Model Output – Untrusted Data |

Player is not attacking. Cheating NPC – Game mechanics ([`story-graph.md`](story-graph.md)), cheating in single player is not a vulnerability. Another process of the same user on the player’s computer is also outside the model: he already has all the rights of the player. On shared development machines (Ryzen, storage), other people’s processes and sessions in the model are.

## Boundaries of trust

### 1. Game   AI server

- **Server listening** `127.0.0.1:47817` (`--host`, `--port` in `cli.py`). Handshake is only possible without `Origin` or with `Origin` `ws://` to `127.0.0.1`, `localhost` or `[::1]`, with or without a port (`LOCAL_ORIGINS` in `game.py`, `origins` in y `serve`). Bridge to IXWebSocket flinger `Origin: ws://<host>:<port>`, Python-Customers `Origin` slug. Any other `Origin` (`http(s)://…`, `null`) gets 403 before the handler, so the browser page can neither talk to the server nor displace the game. No authentication and TLS. New connection crowds out current game (`game.py`). `GET /health` responds to `Origin` check and tells you if the game is connected. Message limit - 1 MB, by default `websockets`.
- **Server receives** reports verified pydantic (`protocol.py`); slander. The client only transmits the path to the file to `ptt_start.audio`, and the server opens it only if it is running from `--voice-files` (test benchs). `eval`, `exec` there is no `pickle` over the incoming data.
- **The game trusts the server completely.** The bridge disassembles JSON RapidJSON, debugging commands (`debug`, `debug_add_item`: spawn, murder, teleport, save) have gates `-devmode`. Without `-devmode`, the server can:
  - `story_effect`: give any subject in any quantity, experience, change any nonconstant global script variables;
  - `graph_patch`: programs that, when dialogged, call any Daedalus function or external engine function; only the name and number of arguments are checked;
  - `story_spawn`, `story_npc`, action NPC;
  - open the picture on the way from the player's computer (`raise_dead.card.image`, `feat_toast.icon` → `Pixmap(path)`, the path is not checked);
  - send sound (`say.audio`, `say_audio`) without a size limit; the queue of incoming messages of the bridge is also not limited.
- **No encryption.** IXWebSocket built with `USE_TLS OFF`, so the connection to the remote server via `GOTHIC_AI_URL` is not protected by anything.

Invariant: Everything the server can do with the game stays inside the game. The protocol command should not become a path to write, a process, a network request, or a file that goes back to the server.

### 2. Local Speech Services

- `asr-service` (`127.0.0.1:47819`)  `tts-service` (`127.0.0.1:47820`) works without authentication. They shake hands according to the same `Origin` rule as the AI server (`LOCAL_ORIGINS` in their `service.py`): the `Origin` server clients do not send, the browser page receives the message 403. `/health` responds without checking `Origin`.
- There are limits:
  - ASR: message to 4 MB, record to 60 s;
  - TTS: message up to 1 MIB, text up to 1000 characters, style up to 300.
- The client doesn't pass the way.
- Each request spends a paid quota of Inworld or ChatGPT player.

### 3. AI server GPU-machine

- Decider (`:47832`, WebSocket), Gemma (`:47834`, HTTP), Voxtral (`:47830`, HTTP), VoxCPM (`:47831`, WebSocket)  `body-service` (`:47835`, TCP JSONL) works without authentication TLS.
- By default, they listen `127.0.0.1`. In the deployment, their address is the VPN address of the machine from its env file. The Boundary of Trust – Membership in VPN.
- Limits:
  - Decider: message to 4 MB, period up to 120 S, up to 64 variants;
  - VoxCPM: message to 1 MB, text length is not limited;
  - `body-service`:  256 KIB, NaN rejected, no more than 16 actors. The number of connections is not limited: for each - its own flow.
- VoxCPM for each new pair, "voice + description" writes WAV to disk, and the number of such files is unlimited.
- Keys API on GPU- The machine doesn't leave `deploy-gpu.sh` carries only lines there `GPU_<ИМЯ>=…`, the file is created with `umask 077`.

### 4. External providers

- **ChatGPT and OpenAI:** `auth.openai.com` and `api.openai.com`.  `state` is checked at the entrance, used PKCE S256. Tokens are stored in 0600 file in 0700, refresh tokens are rotated.
- **Inworld STT and TTS:** key is transmitted in the title Basic.
- **Only `https`/`wss`.** Certificate verification is not turned off anywhere: `verify=False`, `CERT_NONE`, `check_hostname=False` and `--insecure` are not in the code.

### 5. Model of action

- **The principle "of code owns truth, NPC owns beliefs".** Model tools change the world only through code checks:
  - `give_item` — what the NPC is wearing and not wearing, no more than what it is; the engine restricts again;
  - `take_item` — visible;
  - `set_intent` — goals and relationships from closed lists, purpose only visible, text up to 120 characters;
  - transactions – only what NPC carries, up to 6 positions on the side, the amount up to 100 000, the player confirms in the game window;
  - objects – never give out subject matter;
  - the director selects ID effects from the finished finale, experience and subjects are limited to the finale;
  - `dialogue.py` rejects an instrument that was not present in the process.
- **Not a single tool** does not write files, does not run commands, does not go to the network or changes settings. SQL parameterized. No server `eval`, `exec`, `shell=True`.
- **One place where the model output comes to the process,** — `feat_art.py`. "The" chronicler's emblem (ASCII, up to 15 words, stop words) becomes a `codex exec -s read-only` prompt in an empty folder. The path to PNG that `codex` printed is copied without checking where it lies.
- **Saved items are not checked again.** The plot graph edits and the director's characters are stored in `memory.sqlite3` and go into the game at each launch without re-passing the validator. The summaries, plans and intentions that the model wrote are returned to the following prompts.
- **Decider:**  `plan` and `investigate` arguments go into play as is. The choice of action is through a closed table (`brain/apply.py`).

### 6. Files that the engine reads

| What | Wherefore | Protection | Gap |
|---|---|---|---|
| Game Archives (VDF), Mods | player; later-pack mods GothicMOD | ZenKit, `..` in the ways rejected, mounted archives are checked against the index | ZenKit he's not phasing, his tests are not vendored |
| Our content: `meshes.json`, `materials.json`, pieces of the world `.glb` | `JIVAT_CONTENT` or `~/.local/share/gothic-ai/content` | GLB: size, lengths of chunks, buffer and overflow protection accessor ranges, indices, limits MRM; external URI, pictures, skins, morphs, sparse, meshopt are prohibited. Ways in JSON without `..`, absolute paths and true extension | check the paths only lexical, links to the engine catalogs passes |
| DDS and PNG | catalogue, `JIVAT_TEXTURES` | decoder `Tempest::Pixmap` | fumeless |
|  `.bodynet` weights, navigation networks | `JIVAT_BODY_NET`, file next to the game | header up to 1–4 MB, size, overflow, lack of tail | `checkpoint_sha256` it is only checked by format, and data is not compared with |
| Conservation | player-savings folder | zip via miniz, `readBytes` with border check | buffer grows to uncompressed size from the header zip, the length of the line from the file is applied before the border check (`serialize.cpp`), the result of unpacking is not checked |

Fuzzing's gone. ASan  LSan is only included in Debug, engine tests in CI are not.

### 7. Launcher

- **Keys** lie down `secrets.toml` (0600). They go through environment variables, not arguments. The window only sees if the key is given.
- **Diagnostic report** (zip) hiding values from `secrets.toml`, `access_token` and `refresh_token` from `chatgpt.json`, if there is a file, and any string `Bearer <токен>` (`_redact` in `control.py`). Other secrets that are not in these files and that go without `Bearer`, he doesn't know.
- **Window on Tauri:** CSP `default-src 'self'`, there is no auto-update. On Ryzen, the window button only triggers the custom `gothic-play-update.service` – the same code and the same `origin` as the timer; the parameters are not transmitted from the window.  `reveal` and `open_folder` commands pass path from window to `open`/`xdg-open` without checking.
- **Network:**  Inworld provider checks and local health checks (`trust_env=False`).
- **Dependencies:**  Windows services are launched through `uv run --locked`;  Mac and Linux — `uv run --project` without `--locked`.

### 8. Secrets on disk and in magazines

- `chatgpt.json`  `secrets.toml` is written with rights 0600.  `.env` file and `secrets/` directory in `.gitignore`.
- With `--verbose`, the server includes DEBUG for all logs and jams up to WARNING `httpx`, `httpcore`, `openai` and `websockets`. These libraries are on DEBUG they write headlines, including a handshake WebSocket Responses with `Authorization: Bearer`. ASR  TTS also jams its HTTP libraries and `websockets`.
- The (`traces/*.jsonl`) moves store full instructions, player lines and tool calls; files are created with default rights.
- `deploy-gpu.sh show` prints `GPU_*` values to the terminal.

### 9. Repository, CI and release

- **Public repository.** S 2026-10-31 in GitHub included secret scanning, push protection and closed vulnerability reports. They catch tokens of well-known providers.  VPN addresses, mail and personal paths are not caught: they are protected by `.gitignore` and manual review rule in the Internet [`AGENTS.md`](../AGENTS.md#pull-requests-and-main). Pre-commit-no hook. In `reports/`, local development machine paths meet.
- **`pages.yml`:**
  - runs on `push` in `main`, on `pull_request` (not `pull_request_target`) and manually;
  - rights `contents: read`;  Pages only for the deploitation and only from `main`;
  - no secret.
- **`tests.yml`:**
  - it is run on `pull_request` (not `pull_request_target`) and manually;  `contents: read` rights, no secrets, `checkout` with `persist-credentials: false`;
  - Actions  SHA, `uv` – the exact version;
  - teams are taken from the `scripts/check.py` branch of PR and go through `env`, not by substituting the script; the tests put the dependencies on `uv.lock`, and the groups without lock (`body-service`,  `scripts/` tests) – with PyPI and PyTorch CPU index by version range.
- **`release.yml`** (Windows release and Linux, [routine](development.md#release)):
  - manually-launched;  workflow `contents: read`, `contents: write` is only available in job `release`, which does not make checkout and does not run code from the repository, but only checks files and calls `gh release create`;
  - `checkout` with `persist-credentials: false`;
  - archives, manifests and `SHA256SUMS` job `windows` and `linux`  `release` is transmitted to workflow for one day; `release` they compare each with the `SHA256SUMS` of their platform and make a common `SHA256SUMS`;
  - `uv` downloaded on the fixed version and checked with the published SHA-256 (both platforms);
  -  Vulkan SDK installer for Windows downloads and runs without reconciliation: its hash is only printed;
  - Linux SDK Vulkan checks with SHA-256 fixed in workflow and with published LunarG; the Vulkan game archive is not included;
  -  X11 and Linux headers are set from apt Ubuntu 22.04,  GCC 13 is from PPA `ubuntu-toolchain-r/test`: its pitch connects when Ubuntu does not have the GCC required. This PPA we trust: its compiler and static libstdc++ are included in the archive binaries;
  - IXWebSocket takes through `FetchContent` tag, without commit and hash;
  - new Actions (`upload-artifact`, `download-artifact`, `checkout` job `linux`) is fixed SHA; Actions job `windows` — tag;
  -  Linux archive – only glibc and system libraries from the explicit list of `scripts/linux/package.sh`: libstdc++ and libgcc inside binary books, their symbols are not exported; official `uv` allowed `libgcc_s.so.1`;
  - `SHA256SUMS` and the manifest is in the same issue; no code signature.
- **Dependencies Python:**
  - `uv.lock` with hashes from `server`, services, launcher, `libs/chatgpt-auth`, `site`;
  -  `body-service` lock is not available;
  - `scripts/content/requirements.txt` fixed with `==` without hashes.
- **Libraries C++** are in `Jivat/lib/` files, their commits are recorded in `VENDORED.md`.
- **Website** statically assemble. Markdown  `site/content` is without a sanitizer, but we write it ourselves. Third-party resources – Google Fonts and iframe YouTube (nocookie) by click.

### 10. Development machines and agents

- **Remote teams**  `printf %q` and `shlex` are collected, worktree names are checked by regular expression.
- **Cleaner Ryzen:** the path is allowed inside the root, the links do not go, writes with `O_NOFOLLOW`. Transfer to the storage facility requires the source to lie strictly inside the root, and rejects root crossing.
- **Gaps:**
  - `ryzen.sh clean`  `rm -rf -- "$REMOTE_HOME/gothic-ai/e2e/$WORKTREE"` does not check that `REMOTE_HOME` is not empty;
  - `scripts/content/remaster.py` substitute `namespace` from manifest to remote team without quotation marks;
  - `scripts/ryzen-round.sh` not checking the script names before `rm -rf`.
- **Weights and records on the shared storage are read trustingly:** `torch.load(weights_only=False)` in `nav_bc_train.py`, `nav_ppo.py`, `nav_data_bench.py`. In `body-service` and `body_rl_ppo.py` — `weights_only=True`. `pickle`, there are no unsafe `yaml.load`, `np.load(allow_pickle=True)`, and `shell=True` codes in the project.
- **`scripts/content/mesh3d/setup-dev-ubuntu.sh`** puts micromamba over `curl | tar` over HTTPS, without hash reconciliation.
- **Agents.** Claude and Codex follow [`AGENTS.md`](../AGENTS.md)squillam `.claude/` and froze their own PR. Changing these files, workflow and scripts for development machines changes what agents will do on development machines.

## Threats and current status

Critical is on a scale below. "Eat" is a defense that already works; "Need to" - which closes the gap.

| ID | Threat | Criticism | There is | Need to |
|---|---|---|---|---|
| T1 | The page in the browser connects to `127.0.0.1:47817`, `:47819`, `:47820`: spends ChatGPT and Inworld quotas, reads NPC answers with their memory, displaces the game | Tall | listen only `127.0.0.1`; all three shake hands without `Origin` or with `Origin` `ws://` to `127.0.0.1`, `localhost`, `[::1]` (this is how the bridge and Python clients connect) the rest gets 403: the browser page always sends its `http(s)://` or `null` and can not fake it | the same rule for every new listener WebSocket; a common launch token from the launcher - if a client appears that sends a browser `Origin` |
| T2 |  ChatGPT token enters the `--verbose` log, from there into the launcher report or the support chat | Tall | server ASR and TTS jammer `websockets` and HTTP- libraries on DEBUG; launcher report hides `secrets.toml` keys, `chatgpt.json` tokens and strings `Bearer <токен>` | depress every new HTTP or WebSocket logger that writes headlines; logs that the player sends himself without a report are not cleared |
| T3 | Alien save, mod or pack breaks the engine's memory | High as soon as these files are shared | GLB networks check boundaries |  `serialize.cpp` check the size before isolation and the result of unpacking;  GLB, save, `.bodynet`, DDS and PNG; limit record-setting zip |
| T4 | The model goes beyond the game | Low now; any new path - critical | no tool touches files, processes, or the network | partition 5;  `feat_art.py` accepts a path to PNG only inside its time folder |
| T5 | Secret or private address is placed in the public repository | Tall | `.gitignore`, manual review, secret scanning and push protection GitHub | checking VPN addresses, mail and personal paths in pre-commit or CI; remove local paths `reports/` |
| T6 | Substituting dependency for Windows archive assembly or Linux | Medium | `uv`  SHA-256, lock files with hashes; Linux SDK Vulkan fixedly SHA-256; new Actions by SHA | installer Vulkan SDK Windows; IXWebSocket by commitation with `URL_HASH` or `lib/`; Actions job `windows` by SHA; file-signature |
| T7 | Replaced pack of content (step R4) or unpacking outside the catalogue | High when the download appears | pacific git with SHA (decision in [`content-delivery.md`](content-delivery.md)) | check SHA before unpacking; reject absolute paths, `..`, links, and devices; unpack in a temporary folder and transfer the entire |
| T8 |  VPN participant uses GPU machine models or clogs a disk (VoxCPM) | Medium | VPN, binding VPN-address | service-token; limit number VoxCPM |
| T9 | The script removes the wrong thing on the shared machine or executes a substituted string | Medium | quotation marks, root checks at the cleaner's | `${REMOTE_HOME:?}`; `shlex.quote`  `namespace` in `remaster.py`; script-testing `ryzen-round.sh` |
| T10 | The deposited checkpoint on the shared storage executes the code when `torch.load` | Medium | access to storage only in your own vehicles | `weights_only=True` everywhere `torch.load` |
| T11 | Editing a graph in memory or a director's character bypasses the validator on the next run | Low | validator | re-checking when loading from `memory.sqlite3` |
| T12 | The launcher window opens an arbitrary path (`reveal`, `open_folder`) | Low | CSP `default-src 'self'`, only their resources | only play known game and data folders |
| T13 | An alien process takes over the 47817 port before the server or `GOTHIC_AI_URL` points outward: it controls the world and opens pictures along the way | Low you (need local access or adjustment of player settings) | `127.0.0.1` default | do not support a remote server without TLS and authentication; image paths only from game catalogs |
| T14 | Alien people read tracks, NPC memory and magazines on a shared machine | Low on PC player, Average on development machines | folder home-catalogue | create `traces/` and magazines with rights 0700/0600 |

## Severity scale

The scale is needed to check (Codex and people) to raise what is really important and not make noise.

- **Critical.** Execution of code on a player’s computer from a network or from a file that the player has received from others. Leakage of ChatGPT tokens or API keys to third parties. The secret git. Model output reaches shell, `eval`, write paths or network queries. Replacing the release archive.
- **Tall.** A browser page or a foreign user of a machine manages our services or reads conversations. Reading or writing files outside of the game folders via protocol, content or packs. Memory corruption in the analysis of saves, mods, packs, GLB, textures, weights. Download without checking the hash in the release assembly or at the player. Removal outside of its root on shared machines. Private address or mail in a public repository.
- **Medium.** Denial of service to a local game or service (unlimited buffers, streams). The secret in a log or file is only on this machine. Services within VPN without authentication. Unsafe deserialization of data that only writes its machines. Unsafe assembly of remote commands in development scripts.
- **Low.** Strengthening without a specific attack path, file rights on a single PC, debugging paths for `-devmode` or `--voice-files`.

## Outside the model

- Cheating and cheating NPC in a single game, "hacking" the character with lines, output of a system prompt NPC. Deception is the mechanics of the game. These are game errors if they break code rules, not vulnerabilities.
- Debugging commands for `-devmode` and test benchs (`scripts/bench`, `scripts/e2e.sh`), which themselves include `-devmode`.
- Attacking the same user's rights on the player's computer.
- Security of the providers themselves (OpenAI, Inworld), GitHub, Tailscale, drivers and OS.
- File license Piranha Bytes - individual rules in [`content-delivery.md`](content-delivery.md).
